/* SPDX-License-Identifier: MPL-2.0 */
/* What the knobs, keys and buttons do on MiniTraxFM 0.6's performance pages (perf.c draws them). Included by ui.c. */

static void knob(int k, int32_t e);
static void arrange_knob(int k, int32_t e);
static void song_knob(int k, int32_t e);
static void slot_turn(int pg, int j, int32_t e);
static int32_t accel(int role, int32_t s);
static void track_select(int t);
static void pattern_pick(int trk, int p);
static void perf_mute(int t)                         /* a track off, or back however it was muted (its scene's or the Mixer's) */
{
    if (!perf_muted(t) || ui.solo)
        toggle_mute(t);
    else {
        if (seq.mute >> t & 1u)
            set_mute(t, 0);
        if (proj.mixm[t] == MIX_MUTE)
            mix_put(t, MIX_ON);
        say_bs(S_UNMUTED, trk_name(t));
    }
}

/* ---- scenes */
static void pj_hold(void)                            /* a scene picked by hand while projects wait: they wait on */
{
    if (playing() && pj_next() >= 0 && !pj.go)
        pj.wait = 1;
}
static void scene_by_hand(int n)
{
    if (playing())
        pj_hold();
    else
        sc_pick = (uint8_t)(n + 1);
}
static int scene_left(void)                          /* the bars the scene playing still has, this one counted */
{
    const int len = scene_bars(cur_scene());
    if (!playing())
        return 1;
    if (seq.song_on && !seq.song_wait && pats.song.len > 1)
        return seq.song_rep > 1 ? seq.song_rep : 1;
    return len - seq.scene_bar % len;
}
static void engine_scene_off(void)                   /* a scene cued by hand: no longer */
{
    if (seq.cue < NSCENE)
        engine_scene(cur_scene(), SCENE_BAR);
}
static int play_slot(void)
{
    const int want = sc_pick ? sc_pick - 1 : -1;
    int at = want < 0 ? 0 : -1;
    sc_pick = 0;
    for (int i = 0; want >= 0 && i < pats.song.len && at < 0; i++)
        if (pats.song.slot[i].scene == want)
            at = i;
    if (at < 0)
        seq.song_on = 0;
    return at;
}

/* ---- projects: one after the other. The sequencer stops as the project's cycle ends (seq.leave), and the next is loaded
 * and started at once */
static void do_load_proj(void);
static uint8_t pj_start;                             /* loaded, to be started once the one before has stopped */
static void pj_started(void)
{
    if (!pj_start || playing())
        return;
    pj_start = 0;
    ui.play_t = plat_ms() - 5000u;
    ui.name_slot = 0;
    play_press();
}
static void proj_go(int slot, int play)
{
    ui.ask_arg = (uint8_t)slot;
    pj_live = (uint8_t)play;
    do_load_proj();
    pj_live = 0;
    pj.wait = pj.go = 0;
    pj.ended = 0;
    ui.msg_until = plat_ms();                        /* (the page shows it) */
    pj_start = (uint8_t)play;
    pj_started();
}
static void pj_step(void)                            /* the list on to its next project */
{
    pj.pos = (uint8_t)(pj.pos == 0xFF || pj.pos + 1 >= pj.n ? 0 : pj.pos + 1);
}
static void pj_settle(void)                          /* projects queued one by one: the last of them plays on, the list done */
{
    if (!pj.chain && pj.pos != 0xFF && pj.pos + 1 >= pj.n) {
        pj.n = 0;
        pj.pos = 0xFF;
    }
}
static void pj_none(void)
{
    pj.n = pj.chain = pj.wait = pj.ended = pj.go = 0;
    pj.pos = 0xFF;
}
static void proj_now(int slot)                       /* at once: SEL held, or the queued one's key again */
{
    if (pj.n && pj_next() == slot)
        pj_step();
    else
        pj_none();
    proj_go(slot, playing());
    pj_settle();
}
/* OCT+ on Projects, SEL + OCT+ on Scenes: on to the next project as the scene playing ends (the one queued or chained, else
 * the pack's next); again: at once. OCT-: not after all */
static void proj_on(int d)
{
    char t[24];
    int n = pj_next();
    if (d < 0) {
        if (pj.go) {
            if (pj.go == 2)
                pj_none();
            pj.go = 0;
            say("PROJECT", "stays");
        }
        return;
    }
    if (pj.go && n >= 0) {
        proj_now(n);
        return;
    }
    if (n < 0) {
        if (pj.chain && pj.pos != 0xFF) {
            say_no("LAST", "of the chain");
            return;
        }
        n = proj_slot < NPLACE ? proj_slot : NPLACE - 1;
        for (int i = 0; i < NPLACE; i++) {
            n = (n + 1) % NPLACE;
            if (project_exists(n))
                break;
        }
        if (n == proj_slot || !project_exists(n)) {
            say_no("NO OTHER", "project");
            return;
        }
        if (playing()) {
            pj_none();
            pj.q[pj.n++] = (uint8_t)n;
        }
        pj.go = 2;
    } else
        pj.go = 1;
    if (!playing()) {                                /* stopped: it is loaded, ready to play */
        const int q = pj.go == 1;
        if (q)
            pj_step();
        else
            pj_none();
        proj_go(n, 0);
        if (q)
            pj_settle();
        return;
    }
    pj.wait = 0;
    pj_names();
    s_num(t, "NEXT ", (uint32_t)n + 1u);
    say(t, pj.nm[n]);
}
static void proj_press(int k, int w)                 /* a project's key (k < 0: SEL on the highlighted one) */
{
    char t[24];
    int a = -1;
    if (w >= NPLACE)
        return;
    if (!project_exists(w)) {
        s_num(t, "PROJECT ", (uint32_t)w + 1u);
        say_no(t, "is empty");
        return;
    }
    for (int i = 0; k >= 0 && i < NKEYS; i++)
        if (i != k && (ui.keys >> i & 1u) && ui.kmode[i] == KM_PROJ)
            a = ui.knote[i];
    if (k >= 0) {
        ui.kmode[k] = KM_PROJ;
        ui.knote[k] = (uint8_t)w;
    }
    if (a >= 0 && a != w) {                          /* one held, another pressed: a chain from the one to the other */
        const int was = playing();
        pj_none();
        pj.chain = 1;
        for (int i = a; ; i += w > a ? 1 : -1) {
            if (project_exists(i))
                pj.q[pj.n++] = (uint8_t)i;
            if (i == w)
                break;
        }
        if (pj.q[0] == proj_slot)
            pj.pos = 0;
        else if (!was) {
            pj.pos = 0;
            proj_go(a, 0);
        }
        s_num(s_num(t, "", (uint32_t)a + 1u), " to ", (uint32_t)w + 1u);
        say("CHAIN", t);
        return;
    }
    if (!playing()) {
        pj_none();
        proj_go(w, 0);
        return;
    }
    if (pj_next() == w) {
        proj_now(w);
        return;
    }
    if (w == proj_slot) {                            /* the one playing: it plays on, nothing after it */
        if (pj.n) {
            pj_none();
            say("PROJECT", "plays on");
        }
        return;
    }
    if (pj.n < PJ_MAX)
        pj.q[pj.n++] = (uint8_t)w;
    pj.wait = 0;
}
static void proj_key(int k, int w, int b)
{
    ui.kmode[k] = KM_IDLE;
    if (w >= 0)
        proj_press(k, w);
    else if (b >= 0 && b < NTRK) {
        ui.kmode[k] = KM_MUTE;
        ui.knote[k] = (uint8_t)(b | 0x80);           /* (done: its release does nothing) */
        perf_mute(b);
    }
}
/* ---- Master FX: a white key held plays its effect on the whole mix, the newest of several; SEL held + the key latches it,
 * the key again lets it go */
static void mfx_go(void)
{
    const int k = mfx_on();
    engine_mfx(k >= 0 && mfx_set[k][SL_EF] ? mfx_set[k] : 0, proj.master);
}
static void mfx_key(int k, int w, int latch)
{
    ui.kmode[k] = KM_IDLE;
    ui.mfx_k = (uint8_t)w;
    ui.mfx_x = 0;
    ui.touched = -1;
    if (mf.latch == w) {
        mf.latch = MF_NONE;
        mfx_go();
        return;
    }
    if (latch) {
        mf.latch = (uint8_t)w;
        mfx_go();
        return;
    }
    if (mf.n >= sizeof mf.held)
        return;
    ui.kmode[k] = KM_MFX;
    ui.knote[k] = (uint8_t)w;
    mf.held[mf.n++] = (uint8_t)w;
    mfx_go();
}
static void mfx_key_up(int w)
{
    const int was = mfx_on();
    int n = 0;
    for (int i = 0; i < mf.n; i++)
        if (mf.held[i] != w)
            mf.held[n++] = mf.held[i];
    mf.n = (uint8_t)n;
    if (mfx_on() != was)
        mfx_go();
}
static void mfx_put(int j, int v)                    /* the chosen key's value j (SL_*) */
{
    uint8_t *s = mfx_set[ui.mfx_k % NMFX];
    if (s[j] == v)
        return;
    s[j] = (uint8_t)v;
    ui.mfx_dirty = 1;
    mark_dirty();
    if (mfx_on() == ui.mfx_k)
        mfx_go();
}

/* ---- SAVE: held, it asks; pressed again, it saves; any other key or a knob goes back */
static int save_project(int slot);
static int sv_asks(void) { return ui.sv == SV_ASK || ui.sv == SV_SCENE; }
static void sv_show(int s)
{
    ui.sv = (uint8_t)s;
    ui.sv_t = plat_ms() + PERF_SAVED_MS;
}
static void sv_tap(void)
{
    if (lst.open)
        say("NOT SAVED", "hold SAVE");
    else
        sv_show(ui.dirty || proj_slot >= NPROJ ? SV_TAP : SV_SAME);
}
static void sv_ask(void)
{
    ui.card = 0;
    lst.open = 0;
    ui.sv = SV_ASK;
}
static void sv_yes(void)
{
    ui.sv = SV_NO;
    if (save_project(proj_slot < NPROJ ? proj_slot : ui.pick_save % NPROJ) == 0)
        sv_show(SV_DONE);
}
/* SAVE held + a scene's key on Scenes, before or after SAVE's own question comes: asks about that scene. Then, by a new press,
 * SAVE writes what sounds now over it, OCT- deletes it; anything else goes back */
static int sv_scene_key(int k)
{
    const int w = ordinal(WHITE_K, 16, k), n = ui.scene_pg * 16 + w;
    char t[8];
    if (!(ui.btn >> B_SAVE & 1u) || w < 0 || ui.page != P_ARRANGE || lst.open || ui.ask)
        return 0;
    if (!pats.scene[n].used) {
        s_num(t, "S", (uint32_t)n + 1u);
        say_no(t, "is empty");
        return 1;
    }
    ui.sv_sc = (uint8_t)n;
    ui.sv_slot = proj_slot;
    ui.sv = SV_SCENE;
    return 1;
}
static void sv_scene_btn(int b)                      /* the answer */
{
    const int n = ui.sv_sc;
    if (b == B_SAVE) {
        undo_arr();
        if (n != cur_scene())
            pats.scene[n] = pats.scene[cur_scene()], pats.scene_mod[n] = 0;
        scene_live(&pats.scene[n]);
        pats.scene[n].used = 1;
        if (n == cur_scene())
            seq.bring = 0;
        mark_dirty();
        sv_show(SV_SC_REP);
    } else if (b == B_OCTDN) {
        if (sc_kept(n)) {                            /* (the question stays: it says why) */
            ui.sv = SV_SCENE;
            return;
        }
        ui.ask_arg = (uint8_t)n;
        ui.scene_from = 0xFF;
        act_clear_scene();
        if (sc_pick == n + 1)
            sc_pick = (uint8_t)(cur_scene() + 1);
        sv_show(SV_SC_DEL);
    }
}
static void perf_now_key(int k, int w)               /* SEL held + a white key: at once */
{
    char t[8];
    ui.kmode[k] = KM_IDLE;
    ui.btn_used |= 1u << B_SEL;
    if (ui.page == P_PROJ) {
        if (w < NPLACE && project_exists(w))
            proj_now(w);
        return;
    }
    if (!keys_scenes(ui.page))
        return;
    w += ui.scene_pg * 16;
    if (!pats.scene[w].used) {                       /* an empty key on Scenes: what sounds now kept there as a new scene, as
                                                      * Shift does on the Tracks (Ian); what plays goes on undisturbed */
        if (ui.page == P_ARRANGE)
            scene_make(w);
        return;
    }
    scene_by_hand(w);
    seq.song_wait = 0;
    scene_go(w, SCENE_NOW);
    s_num(t, "S", (uint32_t)w + 1u);
    say(t, "at once");
}
static void list_open(int sm);
static void pages_tick(void)                          /* once a frame */
{
    if (ct_trk(sel_trk()) && !store_held && !trax_count())           /* (no patches of the pack's own: its projects', one a frame, so PRESETS waits for none) */
        pack_scan(1);
    const uint32_t now = plat_ms();
    if (ui.page == P_SETUP && !lst.open && !ui.ask && !ui.card && !ui.sv)   /* (GLO's first page is a list, always) */
        list_open(SM_SETTINGS);
    if (ui.hi && ((int32_t)(now - ui.hi_t) >= 0 || (ui.page != P_ARRANGE && ui.page != P_PROJ && ui.page != P_PATS)))
        ui.hi = 0;
    if (ui.big && ((int32_t)(now - ui.big_t) >= 0 || (ui.page != P_ARRANGE && ui.page != P_PROJ)))
        ui.big = 0;
    if (ui.sv && !sv_asks() && (int32_t)(now - ui.sv_t) >= 0)
        ui.sv = SV_NO;
    if (ui.sv == SV_SCENE && (ui.sv_slot != proj_slot || !pats.scene[ui.sv_sc].used))   /* (another project came) */
        ui.sv = SV_NO;
    if (pj_start) {
        pj_started();
        return;
    }
    if (!playing()) {
        const int left = seq.left, nx = pj_next();
        seq.left = 0;
        seq.leave = 0;
        pj.wait = pj.go = 0;
        if (left && nx >= 0) {
            pj_step();
            proj_go(nx, 1);
            pj_settle();
        } else if (left)
            pj.ended = 1;
        return;
    }
    if (pj.go) {                                     /* moved on by hand: as the scene playing ends */
        const uint32_t cyc = (uint32_t)scene_bars(cur_scene()), at = seq.scene_bar;
        if (pj_next() < 0) {
            pj.go = 0;
            return;
        }
        if (seq.leave != 2) {
            seq.leave_bars = (uint16_t)((at / cyc + 1u) * cyc);
            seq.leave = 2;
        }
    } else if (pj.wait || g_set.next || !(pj_next() >= 0 || (pj.chain && pj.pos != 0xFF && !pj.loop)))
        seq.leave = 0;
    else {
        int used = 0;
        for (int i = 0; i < NSCENE; i++)
            used += pats.scene[i].used;
        if (used < 2 && !ONE_SCENE[g_set.rep % NONE_SCENE]) {   /* (1 SCENE: forever) */
            seq.leave = 0;
            return;
        }
        const uint32_t cyc = (uint32_t)scene_bars(cur_scene()) * (used > 1 ? 1u : ONE_SCENE[g_set.rep % NONE_SCENE]), at = seq.scene_bar;
        const uint32_t to = (at / cyc + 1u) * cyc;
        seq.leave_bars = (uint16_t)(to > 65535u ? 65535u : to);
        seq.leave = 1;
    }
}
static int perf_play(void)                           /* PLAY, stopped: what has to be loaded first */
{
    if (ui.page == P_PROJ && ui.hi) {
        const int w = ui.hi - 1;
        ui.hi = 0;
        pj_none();
        if (w != proj_slot && project_exists(w)) {
            proj_go(w, 0);
            return 1;
        }
    } else if (pj.ended && pj.n) {
        pj.pos = 0;
        if (pj.q[0] != proj_slot) {
            proj_go(pj.q[0], 0);
            return 1;
        }
    }
    pj.ended = 0;
    if (ui.page == P_ARRANGE && ui.hi) {
        const int n = ui.hi - 1;
        ui.hi = 0;
        scene_by_hand(n);
        scene_go(n, SCENE_NOW);
    }
    return 0;
}

/* ---- the knobs */
static void swing_turn(int32_t e)
{
    const int pct = clampi(swing_now() + (int)e, 20, 80), g = swing_of(pct);
    if (proj.groove)
        set_groove_type(0);                          /* (swing, as the Tracks: LOOM-8's other grooves are gone) */
    for (int t = 0; t < NTRK; t++)
        for (int p = 0; p < NPATT; p++)
            if (!(sw_straight[t] >> p & 1u))
                pats.pat[t][p].groove = (int8_t)g;
    mark_dirty();
}
static int perf_knob(int k, int32_t e)               /* 1: done */
{
    if (lst.open || ui.ask)
        return 0;
    if (ui.page == P_MFX && !rec_settings()) {       /* (its first four knobs: a slot page's, ui.c) */
        ui.touched = (int8_t)k;
        if (!ui.mfx_x)
            return 0;
        const int ef = mfx_set[ui.mfx_k % NMFX][SL_EF];
        if (!efx_knob_name(ef, 3 + k))
            return 1;
        if (home_held()) {
            ui.btn_used |= 1u << B_SEL;
            mfx_put(SL_X1 + k, EFX[ef].xdef[k]);
        } else
            slot_turn(P_MFX, SL_X1 + k, accel(EN_K1 + k, e));
        return 1;
    }
    if ((ui.page == P_TRACK || ui.page == P_TMIX) && !rec_settings()) {
        alias_t a;
        const alias_was_t w = alias_in(k, &a);
        knob(a.k, e);
        alias_out(w);
        ui.touched = (int8_t)k;
        return 1;
    }
    if (ui.page == P_MIDI && !rec_settings()) {
        const int t = ui.mt_k % NTRK, s = (int)e;
        if (k == 0) {
            const uint8_t was = g_set.in[t];
            g_set.in[t] = (uint8_t)clampi(was + s, 0, 16);
            if (g_set.in[t] != was)
                engine_keys_off(t);                  /* (a key held on the old channel would never end) */
        } else if (k == 1)
            g_set.out[t] = (uint8_t)clampi(g_set.out[t] + s, 0, 16);
        else if (k == 2)
            g_set.quiet = (uint8_t)(e > 0 ? g_set.quiet & ~(1u << t) : g_set.quiet | 1u << t);   /* (left: off) */
        return 1;
    }
    if (ui.page == P_ARRANGE || ui.page == P_PROJ) {
        const uint32_t now = plat_ms();
        const int what = k == 0 ? BIG_TEMPO : k == 1 ? BIG_SWING : k == 2 ? BIG_NONE : ui.page == P_PROJ ? BIG_END : BIG_PAT;
        const int shown = ui.big == what && (int32_t)(now - ui.big_t) < 0;
        if (!what || (what == BIG_PAT && !is_seqt(sel_trk())))
            return 1;
        ui.big = (uint8_t)what;
        ui.big_t = now + PERF_BIG_MS;
        if (home_held()) {
            ui.btn_used |= 1u << B_SEL;
            if (what == BIG_SWING) {                 /* SEL held: straight */
                swing_turn(50 - swing_now());
                return 1;
            }
            if (what != BIG_TEMPO)
                return 1;
        } else if (!shown) {                         /* the first click only shows it */
            e -= e > 0 ? 1 : -1;
            if (!e)
                return 1;
        }
        if (what == BIG_END)
            pj.loop = e > 0;
        else
            arrange_knob(k, what == BIG_PAT ? e : accel(EN_K1 + k, e));
        return 1;
    }
    return 0;
}

/* ---- SELECT, SEL and OCT */
static int perf_select(int d)                        /* SELECT a step: 0 the page has no use of its own for it (the next page) */
{
    int n;
    if (step_held() || ui.trickpg)
        return 0;
    switch (ui.page) {
    case P_ARRANGE:
        n = ui.hi ? ui.hi - 1 : cur_scene();
        for (int i = 0; i < NSCENE; i++) {
            n = (n + d + NSCENE) % NSCENE;
            if (pats.scene[n].used)
                break;
        }
        ui.scene_pg = (uint8_t)(n / 16);
        break;
    case P_PROJ:
        n = ui.hi ? ui.hi - 1 : proj_slot < NPLACE ? proj_slot : 0;
        for (int i = 0; i < NPLACE; i++) {
            n = (n + d + NPLACE) % NPLACE;
            if (project_exists(n))
                break;
        }
        break;
    case P_SONG: song_knob(0, d); return 1;
    case P_TRACK: ui.trk_pg = d > 0; return 1;
    case P_MIX: ui.mix_pg = (uint8_t)((ui.mix_pg & 2) | (d > 0)); return 1;
    case P_FXS: ui.fxs_pg = (uint8_t)((ui.fxs_pg & 2) | (d > 0)); return 1;
    case P_TMIX: return 1;
    case P_MIDI: ui.mt_k = (uint8_t)clampi(ui.mt_k + d, 0, NTRK - 1); return 1;
    case P_FX1: case P_FX2: case P_CHARACTER: case P_INSERT: case P_MASTER3:   /* four more knobs, where there are any */
        if (fx_page(ui.page)) {                      /* (Settings: the effect's extra knobs, then what goes into it) */
            const int x = slot_xk(ui.page), at = clampi(ui.fx_x + d, 0, 2);
            ui.fx_x = (uint8_t)(at == 1 && !x ? (d > 0 ? 2 : 0) : at);
        } else
            ui.fx_x = d > 0 && (ui.page == P_MASTER3 || slot_xk(ui.page));
        ui.touched = -1;
        return 1;
    case P_PATS:
        n = ui.hi ? ui.hi - 1 : (sel_trk() < NTRK ? sel_trk() * NPATT + cur_pat(sel_trk()) : 0);
        n = (n + d + NTRK * NPATT) % (NTRK * NPATT);
        break;
    case P_MFX:
        ui.mfx_k = (uint8_t)((ui.mfx_k + d + NMFX) % NMFX);
        ui.mfx_x = 0;
        ui.touched = -1;
        return 1;
    default: return 0;
    }
    ui.big = 0;
    ui.hi = (uint8_t)(n + 1);
    ui.hi_t = plat_ms() + PERF_HI_MS;
    return 1;
}
static int perf_sel(void)                            /* SEL let go: the one highlighted, as its key would */
{
    const int n = ui.hi - 1;
    if (ui.page == P_MFX)                            /* (SEL is only the latch's key there) */
        return 1;
    if (ui.page == P_PATS && n >= 0) {               /* (the frame: that track's pattern, the track picked with it) */
        ui.hi = 0;
        track_select(n / NPATT);
        pattern_pick(n / NPATT, n % NPATT);
        return 1;
    }
    if (n < 0 || (ui.page != P_ARRANGE && ui.page != P_PROJ))
        return 0;
    ui.hi = 0;
    if (ui.page == P_PROJ)
        proj_press(-1, n);
    else {
        scene_by_hand(n);
        scene_go(n, playing() && seq.cue == n ? SCENE_NOW : scene_when());
    }
    return 1;
}
static int perf_oct(int d)                           /* OCT- or OCT+: 0 the octave, or the page's own (ui.c) */
{
    if (ui.held)
        return 0;
    if (ui.page == P_MFX) {
        ui.mfx_x = d > 0 && efx_knob_name(mfx_set[ui.mfx_k % NMFX][SL_EF], 3) != 0;
        return 1;
    }
    if (ui.page == P_PROJ || (ui.page == P_ARRANGE && home_held())) {
        ui.btn_used |= home_held() ? 1u << B_SEL : 0u;
        proj_on(d);
        return 1;
    }
    if (home_held() || ui.page == P_ARRANGE || ui.page == P_SONG || ui.page == P_GLFO) {   /* the white keys' scenes: 1-16, 17-32 */
        ui.scene_pg = (uint8_t)(d > 0);
        say_bb(S_SCENES_2, ui.scene_pg ? S_N_17_TO_32 : S_N_1_TO_16);
        return 1;
    }
    if (fx_page(ui.page)) {                          /* Settings: the reverb's, the delay's */
        ui.fxs_pg = (uint8_t)((ui.fxs_pg & 1) | (d > 0 ? 2 : 0));
        ui.page = d > 0 ? P_FX1 : P_FX2;
        ui.fx_x = 0;
        ui.touched = -1;
        return 1;
    }
    if (ui.page == P_MIX)
        ui.mix_pg = (uint8_t)((ui.mix_pg & 1) | (d > 0 ? 2 : 0));
    else if (ui.page == P_FXS)
        ui.fxs_pg = (uint8_t)((ui.fxs_pg & 1) | (d > 0 ? 2 : 0));
    else
        return keys_scenes(ui.page) || ui.page == P_PROJ;   /* (no keys play there: the octave stays) */
    return 1;
}
