/* SPDX-License-Identifier: MPL-2.0 */
/* MiniTraxFM 0.6's performance pages, drawn over the whole screen under the header in type of their own size (pages.c
 * full_page, BANDS[3]): Scenes and Projects on HOME, Track and Track mix on EDIT, the Mixer on ARP. Included by pages.c twice (what the knobs show needs its
 * state before them: PERF_STATE);
 * what their knobs, keys and buttons do is perf_ui.c. Every draw_* here is called once a strip of 40 rows (begin_main):
 * rows are of the main band, whose first is the screen's 24th. */

#ifdef PERF_STATE
/* ---- the feel: how long things stay, in one place, to be tuned by hand */
#define PERF_BIG_MS 1000u                            /* a value over the whole page stays this long after the last turn */
#define PERF_HI_MS 5000u                             /* the highlight SELECT moved goes back after this long */
/* a project of one scene plays this many times its longest pattern before the project queued comes in (GLO, PLAYING,
 * 1 SCENE: g_set.rep; 0: till it is moved on by hand) */
static const uint8_t ONE_SCENE[NONE_SCENE] = {1, 2, 4, 8, 0};
enum { BIG_NONE, BIG_TEMPO, BIG_SWING, BIG_PAT, BIG_END };

/* ---- the projects queued or chained (perf_ui.c moves it on) */
/* ---- FX, first: the Master FX held or latched on the white keys (perf_ui.c mfx_key) */
#define MF_NONE 0xFFu
static struct { uint8_t held[4], n, latch; } mf = {.latch = MF_NONE};
static int mfx_on(void) { return mf.n ? mf.held[mf.n - 1] : mf.latch != MF_NONE ? mf.latch : -1; }   /* the key heard, -1 */
/* ---- SAVE: nothing is saved unless SAVE is held and then pressed again */
enum { SV_NO, SV_ASK, SV_DONE, SV_TAP, SV_SAME, SV_SCENE, SV_SC_REP, SV_SC_DEL };   /* SV_SC*: SAVE + a scene's key */
static int scenes_used(void)
{
    int n = 0;
    for (int i = 0; i < NSCENE; i++)
        n += pats.scene[i].used != 0;
    return n;
}
#define PERF_SAVED_MS 1500u

#define PJ_MAX 16
static struct {
    uint8_t q[PJ_MAX], n;                            /* the slots in order */
    uint8_t pos;                                     /* the one playing, 0xFF: a project from outside it */
    uint8_t chain;                                   /* made by holding one and pressing another: each once, then AT END */
    uint8_t loop;                                    /* AT END: round again, else stop */
    uint8_t wait;                                    /* a scene was picked by hand: the next waits */
    uint8_t go;                                      /* moved on by hand (OCT+): the next at the playing scene's end; 2: its queue
                                                      * entry is OCT+'s own */
    uint8_t ended;                                   /* stopped by AT END: PLAY starts from the first again */
    uint8_t seen;                                    /* nm read */
    char nm[NPROJ][NAME_LEN + 1];
} pj = {.pos = 0xFF};
static uint8_t pj_live;                              /* a project loaded on the way from one to the next */
static int pj_next(void)                             /* the slot that plays after this project, -1: none */
{
    int i = pj.pos == 0xFF ? 0 : pj.pos + 1;
    if (!pj.n)
        return -1;
    if (i >= pj.n) {
        if (!pj.chain || !pj.loop)
            return -1;
        i = 0;
    }
    return pj.q[i];
}
static void pj_names(void)
{
    if (pj.seen)
        return;
    pj.seen = 1;
    for (int i = 0; i < NPROJ; i++)
        if (!project_name(i, pj.nm[i]) && project_exists(i))
            s_cat(pj.nm[i], "Project");
}

/* ---- swing: every pattern's groove together, in %, as the Tracks (50: straight) */
static uint8_t sw_straight[NTRK];                    /* patterns that stay straight while the others swing (bit: pattern) */
static int swing_pct(int g) { return 50 + (g * 10 + (g < 0 ? -16 : 16)) / 33; }
static int swing_of(int pct) { return clampi(((pct - 50) * 33 + (pct < 50 ? -5 : 5)) / 10, -99, 99); }
static int swing_now(void)                           /* the first pattern's that is not kept straight */
{
    for (int p = 0; p < NPATT; p++)
        for (int t = 0; t < NTRK; t++)
            if (!(sw_straight[t] >> p & 1u) && is_seqt(t))
                return swing_pct(pats.pat[t][p].groove);
    return 50;
}
static void swing_seen(void)                         /* a project loaded: which patterns are straight on purpose */
{
    int any = 0;
    for (int t = 0; t < NTRK; t++)
        for (int p = 0; p < NPATT; p++)
            any |= pats.pat[t][p].groove != 0;
    for (int t = 0; t < NTRK; t++) {
        sw_straight[t] = 0;
        for (int p = 0; any && p < NPATT; p++)
            if (!pats.pat[t][p].groove)
                sw_straight[t] |= (uint8_t)(1u << p);
    }
}

/* the pages whose keys play the track: EDIT's (Ian, after 0.23), ENV's, LFO 1 and 2. SEL held, a white key starts its scene there */
static int keys_sound(int p)
{
    return page_group(p) == G_EDIT || page_group(p) == G_ENV || p == P_LFO || p == P_LFO2;
}
/* the pages whose white keys start scenes and whose black keys mute: all but those, SEQ's (steps, a note
 * for Euclid), Patterns, Projects, the Scene chain (white keys add) and MOD.
 * The shared LFO's black keys pick the tracks it moves instead */
static int keys_scenes(int p)
{
    return !keys_sound(p) && p != P_MFX && p != P_PROJ && p != P_PATS && p != P_SONG && p != P_MOD && p != P_EUC && !steps_page(p);
}
#else
/* ---- type bigger than the biggest face: L's glyphs enlarged, their edges made sharp again */
static void big_glyph(int32_t x, int32_t yb, int32_t px, uint32_t ch, uint16_t c)
{
    static uint8_t a[34 * 36] PLAT_POOL;
    const loom_font_t *f = loom_src(&LFONT_L);
    const uint8_t *data = f->data ? f->data : loom_l;
    const uint32_t gi = loom_glyph(f, ch);
    const uint8_t *bx = f->box[gi];
    uint32_t bit = (uint32_t)f->off[gi] * 8u, v = 0;
    const int32_t w = bx[2], h = bx[3], fp = f->px;
    const int32_t x0 = x + ((bx[0] - f->pad) * px) / fp, y0 = yb + ((bx[1] - f->base) * px) / fp;
    const int32_t dw = (w * px + fp - 1) / fp, dh = (h * px + fp - 1) / fp;
    if (!w || !h || w > 32 || h > 34 || y0 + cv_oy >= cv_y1 || y0 + dh + cv_oy <= cv_y0)
        return;
    memset(a, 0, sizeof a);                          /* (an empty edge all round) */
    for (int32_t j = 0; j < h; j++)
        for (int32_t i = 0; i < w; i++) {
            v = loom_alpha(data + 28u * (v == 0 ? 0u : v == 15u ? 1u : 2u), data, &bit);
            a[(j + 1) * 34 + i + 1] = (uint8_t)v;
        }
    for (int32_t j = -1; j <= dh; j++) {
        if (y0 + j + cv_oy < cv_y0 || y0 + j + cv_oy >= cv_y1)
            continue;
        const int32_t sy = ((2 * j + 1) * fp * 128) / px + 128;   /* (Q8, past the empty edge) */
        const int32_t r = sy < 0 ? 0 : sy >> 8, fy = sy & 255;
        if (r > h)
            continue;
        for (int32_t i = -1; i <= dw; i++) {
            const int32_t sx = ((2 * i + 1) * fp * 128) / px + 128, q = sx < 0 ? 0 : sx >> 8, fx = sx & 255;
            const uint8_t *p = a + r * 34 + q;
            int32_t e;
            if (q > w)
                continue;
            e = (p[0] * (256 - fx) + p[1] * fx) * (256 - fy) + (p[34] * (256 - fx) + p[35] * fx) * fy;   /* 0 .. 15 << 16 */
            e = ((e >> 8) - 1920) * px / (fp * 15) + 128;     /* (the slope of an edge as steep as at its own size) */
            if (e > 0)
                cv_blend(x0 + i, y0 + j, c, e >= 256 ? 256u : (uint32_t)e);
        }
    }
}
static int32_t big_w(int32_t px, const char *s)
{
    const loom_font_t *f = loom_src(&LFONT_L);
    int32_t w = 0;
    for (; *s; s++)
        w += (f->adv[loom_glyph(f, (uint8_t)*s)] * px * 2 + f->px) / (2 * f->px);
    return w;
}
static void big_text(int32_t x, int32_t yb, int32_t px, const char *s, uint32_t al, uint16_t c)   /* yb: the baseline */
{
    if (al)
        x -= big_w(px, s) / (al == AL_C ? 2 : 1);
    for (; *s; s++) {
        char one[2] = {*s, 0};
        big_glyph(x, yb, px, (uint8_t)*s, c);
        x += big_w(px, one);
    }
}
/* text by its baseline, al AL_L, AL_C or AL_R */
static void pt(int32_t x, int32_t yb, const loom_font_t *f, const char *s, uint32_t al, uint16_t c)
{
    if (al)
        x -= text_w(f, s) / (al == AL_C ? 2 : 1);
    cv_text(x, yb - f->base, f, s, c);
}
static const loom_font_t *pt_fit(const char *s, int32_t w, const loom_font_t *const *f, int n)   /* the first face S fits in */
{
    int i = 0;
    while (i < n - 1 && text_w(f[i], s) > w)
        i++;
    return f[i];
}
static void pt_cut(int32_t x, int32_t yb, const loom_font_t *f, const char *s, int32_t w, uint16_t c)
{
    text_fit(x, yb - f->base, f, s, w, c);
}
/* a knob's name over its value, centred on cx (its letters 1 px closer when a little wide) */
static void pt_name(int32_t cx, int32_t yb, const char *s, uint16_t c)
{
    char b[24];
    knob_caps(s, b, sizeof b);
    const uint32_t n = s_len(b);
    int32_t w = text_w(&LFONT_B, b);
    if (w > 54) {
        loom_track = 1;
        w -= (int32_t)n;
    }
    cv_text(cx - w / 2, yb - LFONT_B.base, &LFONT_B, b, c);
    loom_track = 0;
}
static void pt_val(int32_t cx, int32_t yb, const char *s, uint16_t c)
{
    static const loom_font_t *const F[6] = {&LFONT_L, &PF_N, &PF_H, &LFONT_B, &LFONT_S, &LFONT_XS};
    const loom_font_t *f = pt_fit(s, 56, F, 6);
    if (text_w(f, s) > 56) {                         /* (words: two lines, "phaser" over "depth") */
        char a[24];
        int n = 0, cut = 0;
        for (; s[n] && n < 23; n++) {
            a[n] = s[n];
            if (s[n] == ' ')
                cut = n;
        }
        a[cut ? cut : n] = 0;
        if (cut) {
            f = pt_fit(a, 56, F + 4, 2);
            pt(cx, yb - 11, f, a, AL_C, c);
            s += cut + 1;
            f = pt_fit(s, 56, F + 4, 2);
            yb += 5;
        }
        if (text_w(f, s) > 56) {
            pt_cut(cx - 28, yb, f, s, 56, c);
            return;
        }
    }
    pt(cx, yb, f, s, AL_C, c);
}
static void seg_at(int i, int32_t y, const char *s, int on)
{
    ui_r(8 + i * 58, y, 56, HRC(20, 5, on ? CK_TEXT : CK_PANEL2));
    pt(36 + i * 58, y + 15, &LFONT_B, s, AL_C, on ? K_BG : K_DIM);
}
static void seg2(int32_t y, const char *a, const char *b, int on)   /* the halves SELECT turns between */
{
    seg_at(0, y, a, on == 0);
    seg_at(1, y, b, on == 1);
}
static int beat_on(void) { return !playing() || (seq.step_tick & 3u) < 2u; }
static int perf_muted(int t) { return (seq.mute >> t & 1u) || proj.mixm[t] == MIX_MUTE || (ui.solo && !(ui.solo >> t & 1u)); }

/* ---- a value over the whole page, while it is turned */
static void draw_big(void)
{
    char v[12], *e;
    const char *nm = "TEMPO", *un = "BPM";
    v[0] = 0;
    if (ui.big == BIG_TEMPO) {
        e = num_s((uint32_t)proj.tempo_x10 / 10u, v);
        if (proj.tempo_x10 % 10u)
            num_s((uint32_t)proj.tempo_x10 % 10u, s_cat(e, "."));
    } else if (ui.big == BIG_SWING) {
        nm = "SWING", un = "%";
        num_s((uint32_t)swing_now(), v);
    } else if (ui.big == BIG_PAT) {
        const int t = sel_trk();
        nm = trk_name(t), un = "PATTERN";
        if (pat_none(t))
            s_cat(v, "-");
        else
            chain_text(v, pat_cued(t) >= 0 ? pat_cued(t) : seq.chain[t]);
    } else {
        nm = "AT END", un = "PROJECT CHAIN";
        s_cat(v, pj.loop ? "loop" : "stop");
    }
    if (!begin_main(hash_s(hash_s(hash_tag(0xB1u), v), nm)))
        return;
    big_text(120, 28, 36, nm, AL_C, K_DIM);
    int32_t px = 136;
    while (px > 40 && big_w(px, v) > (v[0] > '9' ? 200 : 230))
        px -= 4;
    big_text(120, 94 + px * 23 / 64, px, v, AL_C, K_TEXT);
    pt(120, 188, &LFONT_L, un, AL_C, K_DIM);
    main_blit();
}

/* ---- HOME, first: the scenes */
static int scene_soon(void)                          /* the scene that comes next by hand: cued, or a new chain's first; -1 */
{
    if (!playing())
        return -1;
    if (seq.cue < NSCENE && seq.cue != cur_scene())
        return seq.cue;
    if (seq.song_on && seq.song_wait && pats.song.len)
        return pats.song.slot[0].scene % NSCENE;
    return -1;
}
static int scenes_after(uint8_t *o, int max)         /* the scenes that follow the one playing, in order: how many */
{
    const song_t *sg = &pats.song;
    int n = 0, k = seq.song_pos, soon = scene_soon();
    if (seq.cue < NSCENE && soon >= 0) {
        o[n++] = (uint8_t)soon;
        return n;
    }
    if (sg->len < 2 || (playing() ? !seq.song_on : chain_left))
        return 0;
    if (!playing())
        k = 0;
    if (seq.song_wait && playing())
        k = -1;
    while (n < max && n < sg->len - (k >= 0)) {
        if (++k >= sg->len) {
            if (!sg->loop)
                break;
            k = 0;
        }
        o[n++] = sg->slot[k].scene % NSCENE;
    }
    return n;
}
static uint32_t scenes_lit(void)                     /* the chain's scenes, also a new one's that still waits */
{
    return scenes_chained();
}
static void mute_marks(int32_t y)                    /* the eight tracks: lit in their colour, muted an outline */
{
    static const char *const N[NTRK] = {"S1", "S2", "M1", "M2", "D1", "D2", "D3", "D4"};
    for (int t = 0; t < NTRK; t++) {
        const int32_t x = 5 + t * 29;
        const int off = perf_muted(t) || pat_none(t);
        char r[3] = {'T', (char)('1' + t), 0};
        cv_round(x, y, 27, 24, 5, off ? K_FAINT : trk_ink(t));
        if (off)
            cv_round(x + 2, y + 2, 23, 20, 3, K_BG);
        pt(x + 13, y + 18, &PF_N2, mt_rhythm() ? r : N[t], AL_C, off ? K_DIM : K_BG);
    }
}
static uint32_t mute_hash(uint32_t h)
{
    uint32_t m = seq.off;
    for (int t = 0; t < NTRK; t++)
        m |= (uint32_t)perf_muted(t) << (16 + t);
    return hash_u(h, m);
}
static void draw_scenes(void)
{
    const int sc = cur_scene(), soon = scene_soon();
    const uint32_t chain = scenes_lit();
    uint8_t nx[4];
    const int nn = scenes_after(nx, 4);
    char t[24], *e;
    uint32_t h = hash_u(hash_tag(0xA0u), (uint32_t)sc | (uint32_t)(soon + 1) << 6 | (uint32_t)ui.hi << 12 |
                                         (uint32_t)ui.scene_pg << 18 | (uint32_t)nn << 19 | (uint32_t)playing() << 23 |
                                         (uint32_t)(soon >= 0 && beat_on()) << 24);
    h = hash_u(mute_hash(h), chain);
    h = hash_u(h, pats.song.recall_off);
    for (int i = 0; i < NSCENE; i++)
        h = hash_u(h, pats.scene[i].used);
    for (int i = 0; i < nn; i++)
        h = hash_u(h, nx[i]);
    if (!begin_main(h))
        return;
    for (int i = 0; i < 16; i++) {
        const int n = ui.scene_pg * 16 + i, on = n == sc, used = pats.scene[n].used, lit = n == soon && beat_on();
        const int32_t x = 5 + i % 8 * 29, y = 3 + i / 8 * 50;
        const uint16_t in = on ? SCENE_GREEN : !used ? K_BG : chain >> n & 1u ? ink_mix(SCENE_GREEN, 5) : K_PANEL2;
        if (n == soon) {                             /* (flashes till it plays) */
            cv_round(x, y, 27, 47, 5, lit ? SCENE_GREEN : in);
            cv_round(x + 3, y + 3, 21, 41, 3, in);
        } else if (!used && !on)
            ui_fr(x, y, 27, HFR(47, 5, CK_LINE, CK_BG));
        else
            cv_round(x, y, 27, 47, 5, in);
        if (ui.hi == n + 1) {                        /* SELECT's highlight */
            cv_round(x - 1, y - 1, 29, 49, 6, K_TEXT);
            cv_round(x + 2, y + 2, 23, 43, 4, in);
        }
        num_s((uint32_t)n + 1u, t);
        pt(x + 13, y + 32, &LFONT_M, t, AL_C, on ? K_BG : used ? K_TEXT : K_FAINT);
    }
    num_s((uint32_t)sc + 1u, t);
    big_text(8, 153, 60, t, AL_L, SCENE_GREEN);
    if (pats.song.recall_off)                    /* (MUTE RECALL off: what comes next smaller, under it) */
        pt(233, 120, &PF_H, "MUTE RECALL OFF", AL_R, K_REC);
    if (nn) {
        int32_t x = 12 + big_w(60, t);
        int k = nn, px = pats.song.recall_off ? 27 : 46;
        for (;; k--) {                               /* (as many as there is room for) */
            e = t;
            for (int i = 0; i < k; i++)
                e = num_s((uint32_t)nx[i] + 1u, i ? s_cat(e, " ") : e);
            if (k <= 1 || big_w(px, t) <= 233 - x - 46)
                break;
        }
        pt(x, 152, &PF_H, "then", AL_L, K_DIM);
        big_text(233, 153, px, t, AL_R, K_TEXT);
    } else if (!playing())
        pt(233, 152, &PF_H, "stopped", AL_R, K_DIM);
    else
        pt(233, 152, &PF_H, "loops", AL_R, K_DIM);
    mute_marks(166);
    main_blit();
}

/* ---- HOME, second: the projects of the pack */
static int proj_soon_fast(void)                      /* the project's last scene (or its last turns): the next flashes fast */
{
    if (pj.go)
        return 1;
    if (!seq.leave)
        return 0;
    if (seq.song_on && pats.song.len > 1)
        return seq.song_pos + 1 >= pats.song.len;
    return seq.leave_bars <= seq.scene_bar + 1u;
}
static void draw_projs(void)
{
    static const loom_font_t *const F[3] = {&PF_N, &PF_H, &LFONT_B};
    const int nx = playing() ? pj_next() : -1, fast = proj_soon_fast();
    const int lit = nx >= 0 && (pj.wait ? 1 : fast ? (seq.step_tick & 1u) == 0 : beat_on());
    uint32_t in = 0, h;
    char t[4];
    /* eight at a time: the card build's sixteen are two screens, the one shown with the highlight on it, or the open project */
    const int first = (ui.hi ? ui.hi - 1 : proj_slot < NPROJ ? proj_slot : 0) / 8 * 8;
    pj_names();
    for (int i = 0; i < pj.n; i++)
        in |= 1u << pj.q[i];
    h = hash_u(hash_tag(0xA7u), in | (uint32_t)lit << 16 | (uint32_t)ui.hi << 17 | (uint32_t)(nx + 1) << 23);
    h = hash_u(h, (uint32_t)proj_slot);
    for (int i = first; i < first + 8; i++)
        h = hash_s(hash_u(h, (uint32_t)project_exists(i)), pj.nm[i]);
    if (!begin_main(h))
        return;
    for (int i = first; i < first + 8; i++) {
        const int32_t x = 5 + i % 8 / 4 * 117, y = 2 + i % 4 * 49;
        const int have = project_exists(i), on = i == proj_slot;
        const uint16_t c = on ? SCENE_GREEN : !have ? K_BG : (in >> i & 1u) || i == nx ? ink_mix(SCENE_GREEN, 6) : K_PANEL2;
        const uint16_t fg = on ? K_BG : have ? K_TEXT : K_FAINT;
        const char *nm = have ? pj.nm[i] : "empty";
        if (ui.hi == i + 1)
            cv_round(x - 2, y - 2, 117, 50, 9, K_TEXT);
        else if (i == nx && !on && lit)
            cv_round(x - 1, y - 1, 115, 48, 8, SCENE_GREEN);
        if (!have && !on)
            ui_fr(x, y, 113, HFR(46, 7, CK_LINE, CK_BG));
        else if (i == nx && lit && !on) {
            cv_round(x, y, 113, 46, 7, SCENE_GREEN);
            cv_round(x + 2, y + 2, 109, 42, 5, c);
        } else
            cv_round(x, y, 113, 46, 7, c);
        num_s((uint32_t)i + 1u, t);
        pt(x + 8, y + 18, &LFONT_B, t, AL_L, fg);
        pt_cut(x + 8, y + 39, pt_fit(nm, 100, F, 3), nm, 100, fg);
    }
    main_blit();
}
/* the header's right on Scenes and Projects: 1 what it says bright, *dim what stands before it */
static int perf_head(char *r, const char **dim)
{
    *dim = 0;
    *r = 0;
    if (pj.go && (ui.page == P_ARRANGE || ui.page == P_PROJ)) {
        s_num(r, "next ", (uint32_t)pj_next() + 1u);
        return 1;
    }
    if (ui.page == P_ARRANGE) {
        if (pats.song.len > 1 && (seq.song_on || !playing()) && !(playing() && seq.song_wait))
            s_num(s_num(r, "", playing() ? (uint32_t)seq.song_pos + 1u : 1u), " of ", (uint32_t)pats.song.len);
        else
            s_num(r, "S", (uint32_t)cur_scene() + 1u);
        return 1;
    }
    if (ui.page != P_PROJ)
        return 0;
    if (pj.wait && pj_next() >= 0)
        *dim = "waits";
    else if (pj.chain && pj.n)
        *dim = pj.loop ? "loop" : "chain";
    if (pj.chain && pj.n)
        s_num(s_num(r, "", (uint32_t)(pj.pos == 0xFF ? 0 : pj.pos) + 1u), " of ", (uint32_t)pj.n);
    else if (playing() && pj_next() >= 0)
        s_num(r, "next ", (uint32_t)pj_next() + 1u);
    else
        s_cat(r, playing() ? "playing" : "ready");
    return 1;
}

/* ---- EDIT, first and second: the track. Its knobs are other pages' (perf_alias): what they do, say and record is there */
typedef struct { uint8_t pg, k; const char *name; } alias_t;
static alias_t perf_alias(int k)
{
    static const alias_t KIT[2][4] = {
        {{P_ENGINE, 1, "PITCH"}, {P_ENV, 2, "DECAY"}, {P_ENGINE, 2, "START"}, {P_PLAY, 3, "VOLUME"}},
        {{P_KITF, 3, "HI CUT"}, {P_KITF, 0, "LO CUT"}, {P_KITF, 2, "DRIVE"}, {P_KITF, 1, "COMP"}}};
    static const alias_t KNIT[2][4] = {
        {{P_ENGINE, 0, "WAVE"}, {P_ENGINE, 1, "DETUNE"}, {P_ENGINE, 2, "VOICES"}, {P_ENGINE, 3, "WIDTH"}},
        {{P_FILTER, 0, "FREQ"}, {P_FILTER, 1, "RES"}, {P_ENV, 0, "ATTACK"}, {P_ENV, 3, "RELEASE"}}};
    static const alias_t MIXK[4] = {{P_FXS, 0, "DELAY"}, {P_FXS, 0, "REVERB"}, {P_MIX, 0, "PAN"}, {P_MIX, 0, "LEVEL"}};
    const int trk = sel_trk();
    alias_t a = {P_ENGINE, (uint8_t)k, 0};
    if (ui.page == P_TMIX) {
        a = MIXK[k];
        a.k = (uint8_t)(trk & 3);
        return a;
    }
    if (is_drum(trk))
        return KIT[ui.trk_pg & 1][k];
    if (is_knit(trk))
        return KNIT[ui.trk_pg & 1][k];
    a.pg = ui.trk_pg ? P_SUB : P_ENGINE;
    return a;
}
typedef struct { uint8_t page, mix, fxs; } alias_was_t;
static alias_was_t alias_in(int k, alias_t *a)       /* the page behind knob k, till alias_out */
{
    const alias_was_t w = {ui.page, ui.mix_pg, ui.fxs_pg};
    const int bank = sel_trk() / 4 & 1;
    *a = perf_alias(k);
    if (ui.page == P_TMIX) {
        ui.fxs_pg = (uint8_t)(bank | (k == 0 ? 2 : 0));
        ui.mix_pg = (uint8_t)(bank | (k == 2 ? 2 : 0));
    }
    ui.page = a->pg;
    return w;
}
static void alias_out(alias_was_t w) { ui.page = w.page, ui.mix_pg = w.mix, ui.fxs_pg = w.fxs; }
static void perf_short(char *v)                      /* a value for big type: no unit where the name says it, "07" as 7 */
{
    const uint32_t n = s_len(v);
    if (n == 2 && v[0] == '0' && v[1] >= '0' && v[1] <= '9')
        v[0] = v[1], v[1] = 0;
    else if (n > 4 && s_eq(v + n - 4, " kHz")) {
        v[n - 4] = 'k', v[n - 3] = 0;
        if (n > 6 && v[n - 6] == '.' && v[n - 5] == '0')
            v[n - 6] = 'k', v[n - 5] = 0;
    } else if (n > 3 && (s_eq(v + n - 3, " dB") || s_eq(v + n - 3, " Hz") || s_eq(v + n - 3, " st")))
        v[n - 3] = 0;
}
static void perf_knobs(knob_t *k)                    /* (page_knobs, for Track and Track mix) */
{
    for (int i = 0; i < 4; i++) {
        knob_t kk[4];
        alias_t a;
        const alias_was_t w = alias_in(i, &a);
        page_knobs(kk);
        alias_out(w);
        k[i] = kk[a.k & 3];
        if (a.name && k[i].name)
            k[i].name = a.name;
        perf_short(k[i].val);
    }
}
static uint32_t knobs_hash(uint32_t h, const knob_t *k)
{
    for (int i = 0; i < 4; i++)
        h = hash_u(hash_s(hash_s(h, k[i].val), k[i].name), (uint32_t)k[i].num << 8 | (uint32_t)(k[i].live + 1) << 20 |
                                                           (uint32_t)(k[i].name != 0));
    return h;
}
static int32_t knob_px(const knob_t *k, int32_t w)   /* how far along W px a knob is, a recorded move followed */
{
    const int32_t v = k->live >= 0 ? k->live : k->num;
    return k->max > 0 ? (v * w + k->max / 2) / k->max : 0;
}
static void col_lines(int32_t y0, int32_t y1)
{
    for (int i = 1; i < 4; i++)
        ui_r(4 + i * 58, y0, 1, HRC(y1 - y0, 0, CK_LINE));
}
static void track_bar(int32_t y, const char *right)
{
    static const loom_font_t *const F[3] = {&PF_N, &PF_H, &LFONT_B};
    const int trk = sel_trk();
    cv_round(8, y, 224, 46, 8, trk_ink(trk));
    pt(18, y + 34, &LFONT_L, trk_name(trk), AL_L, K_BG);
    pt(222, y + 31, pt_fit(right, 196 - text_w(&LFONT_L, trk_name(trk)), F, 3), right, AL_R, K_BG);
}
static void draw_track(void)
{
    const int trk = sel_trk(), kit = is_drum(trk);
    knob_t k[4], smp[4];
    uint32_t h;
    const char *nm = kit ? "whole track" : proj.trk[trk].name;
    page_knobs(k);
    if (kit && !ui.trk_pg) {                         /* (the sample the four are of: the black keys pick it) */
        ui.page = P_ENGINE;
        page_knobs(smp);
        ui.page = P_TRACK;
        nm = smp[0].val;
    }
    h = hash_s(knobs_hash(hash_u(hash_tag(0xA8u), (uint32_t)trk | (uint32_t)ui.trk_pg << 4 | (uint32_t)kit << 5), k), nm);
    if (!begin_main(h))
        return;
    track_bar(5, nm);
    if (kit)
        seg2(58, "sound", "track", ui.trk_pg);
    else if (is_knit(trk))
        seg2(58, "wave", "filter", ui.trk_pg);
    else
        seg2(58, "1-4", "5-8", ui.trk_pg);
    pt(232, 73, &LFONT_B, "ALGO: track", AL_R, K_DIM);
    col_lines(98, 168);
    for (int i = 0; i < 4; i++) {
        const int32_t cx = 33 + i * 58, w = knob_px(&k[i], 50);
        if (!k[i].name)
            continue;
        pt_name(cx, 108, k[i].name, K_DIM);
        pt_val(cx, 143, k[i].val, K_TEXT);
        ui_r(cx - 25, 156, 50, HRC(12, 5, CK_PANEL2));
        if (k[i].ctr)
            cv_round(cx - 28 + clampi(w, 3, 50), 152, 6, 20, 3, trk_ink(trk));
        else if (w > 0)
            cv_round(cx - 25, 156, w < 8 ? 8 : w, 12, 5, trk_ink(trk));
    }
    main_blit();
}
#define PF_DELAY 0xFD45u                             /* the two sends' colours: the delay's orange, the reverb's blue */
#define PF_REVERB 0x5D5Fu
#define PF_PAN 0xF3D9u
static void draw_tmix(void)
{
    const int trk = sel_trk();
    knob_t k[4];
    page_knobs(k);
    if (!begin_main(knobs_hash(hash_u(hash_tag(0xA9u), (uint32_t)trk), k)))
        return;
    track_bar(5, "this track only");
    col_lines(60, 190);
    for (int i = 0; i < 4; i++) {
        const int32_t cx = 33 + i * 58, w = knob_px(&k[i], i == 2 ? 50 : 74);
        const uint16_t c = i == 0 ? PF_DELAY : i == 1 ? PF_REVERB : trk_ink(trk);
        if (!k[i].name)
            continue;
        pt_name(cx, 72, k[i].name, i < 2 ? c : K_DIM);
        pt_val(cx, 105, k[i].val, K_TEXT);
        if (i == 2) {
            ui_r(cx - 25, 146, 50, HRC(14, 5, CK_PANEL2));
            cv_round(cx - 29 + clampi(w, 3, 47), 140, 8, 26, 3, K_TEXT);
        } else {
            ui_r(cx - 17, 116, 34, HRC(74, 5, CK_PANEL2));
            if (w > 0)
                cv_round(cx - 17, 190 - w, 34, w, w < 10 ? w / 2 : 5, c);
        }
    }
    main_blit();
}

/* ---- ARP, first: the mixer. LEVEL or PAN (OCT- and OCT+), tracks 1-4 or 5-8 (SELECT) */
#define PM_H 62
static int32_t pm_y(float db, int32_t h) { return mix_y(db) * h / MIX_H; }
static void draw_mixer(void)
{
    static float m_db[NTRK];
    static uint32_t m_last;
    const uint32_t now = plat_ms(), dt = now - m_last;
    const int pans = ui.mix_pg & 2, bank = ui.mix_pg & 1;
    const uint16_t bar = pans ? PF_PAN : K_TEXT;
    knob_t k[4];
    if (!main_r0) {
        for (int t = 0; t < NTRK; t++) {
            const float db = lin_db((float)ui_peak[t] * (1.0f / 16383.5f));
            m_db[t] = dt > 250u ? db : fm_maxf(db, m_db[t] - (float)dt * 0.024f);
        }
        m_last = now;
    }
    page_knobs(k);
    for (int i = 0; i < 4; i++)
        perf_short(k[i].val);
    uint32_t h = mute_hash(knobs_hash(hash_u(hash_tag(0xAAu), ui.mix_pg), k));
    for (int t = 0; t < NTRK; t++)
        h = hash_u(h, (uint32_t)pm_y(m_db[t], PM_H) | (uint32_t)lev_now(t) << 8 | (uint32_t)pan_now(t) << 16 |
                          (uint32_t)(ui.solo >> t & 1u) << 24);
    if (!begin_main(h))
        return;
    cv_round(8, 3, 224, 40, 8, bar);
    pt(17, 34, &LFONT_L, pans ? "PAN" : "LEVEL", AL_L, K_BG);
    pt(224, 31, &PF_H, pans ? "OCT- level" : "OCT+ pan", AL_R, K_BG);
    seg2(49, "1-4", "5-8", bank);
    for (int i = 0; i < 4; i++) {                    /* the other four, small: they sound too */
        const int t = (1 - bank) * 4 + i;
        const int32_t x = 150 + i * 22, m = pm_y(m_db[t], 20);
        ui_r(x, 49, 16, HRC(20, 2, CK_PANEL));
        if (m > 0)
            cv_rect(x, 69 - m, 16, m, perf_muted(t) ? K_FAINT : trk_ink(t));
    }
    col_lines(78, 188);
    for (int i = 0; i < 4; i++) {
        const int t = bank * 4 + i, mu = perf_muted(t), solo = ui.solo >> t & 1u;
        const int32_t cx = 33 + i * 58;
        if (!k[i].name)
            continue;
        pt_name(cx, 88, trk_name(t), mu ? K_DIM : trk_ink(t));
        pt_val(cx, 118, k[i].val, mu ? K_DIM : K_TEXT);
        if (pans) {
            ui_r(cx - 25, 146, 50, HRC(14, 5, mu ? CK_PANEL : CK_PANEL2));
            ui_r(cx, 140, 1, HRC(26, 0, CK_DIM));
            cv_round(cx - 29 + clampi(knob_px(&k[i], 50), 3, 47), 140, 8, 26, 3, mu ? K_FAINT : bar);
            pt(cx - 25, 182, &LFONT_XS, mu ? "mute" : "L", AL_L, K_DIM);
            pt(cx + 25, 182, &LFONT_XS, "R", AL_R, K_DIM);
        } else {
            const int v = lev_now(t);
            const int32_t m = pm_y(m_db[t], PM_H), f = v ? pm_y(lin_db(tp_level_gain(v)), PM_H) : 0;
            ui_r(cx - 14, 190 - PM_H, 28, HRC(PM_H, 4, CK_PANEL));
            if (m > 0)
                cv_round(cx - 9, 190 - m, 18, m, 3, mu ? K_FAINT : trk_ink(t));
            ui_r(cx - 20, clampi(190 - f - 3, 190 - PM_H, 184), 40, HRC(6, 3, mu ? CK_FAINT : CK_TEXT));
            if (mu || solo)
                pt(cx, 166, &LFONT_XS, mu ? "mute" : "solo", AL_C, mu ? K_DIM : K_TEXT);
        }
    }
    main_blit();
}

/* ---- FX, first: Master FX, an effect a white key */
static const char *const MF_ABB[NEF] = {"-", "DR", "RT", "FO", "CR", "RI", "TI", "TP", "SA", "LO", "TR", "PH", "UV", "CH", "JU",
                                        "AW", "DL", "RU", "RV", "GT"};
static uint16_t mf_ink(int ef)
{
    static const uint16_t C[NEFG] = {0x8410u, 0xFAEAu, 0x4DEBu, 0x9B1Du, 0x5D5Fu};   /* (dirt red, color green, movement
                                                      * violet, space blue; the gates orange) */
    return ef == EF_GATE ? PF_DELAY : C[EFX[ef % NEF].group % NEFG];
}
static void draw_mfx(void)
{
    static const loom_font_t *const F[3] = {&LFONT_L, &PF_N, &PF_H};
    const int sel = ui.mfx_k % NMFX, on = mfx_on(), ef = mfx_set[sel][SL_EF] % NEF, x0 = mfx_set[sel][SL_X1];
    const int nomem = on == sel && ef != EF_OFF && !engine_master_room();
    knob_t k[4], m[4];
    char nm[16], t[16];
    const char *st, *big;
    uint32_t h = hash_u(hash_tag(0xABu), (uint32_t)sel | (uint32_t)(on + 1) << 4 | (uint32_t)mf.latch << 9 |
                                             (uint32_t)nomem << 17 | (uint32_t)ui.mfx_x << 18);
    memset(k, 0, sizeof k);
    memset(m, 0, sizeof m);
    page_knobs(k);
    slot_knobs(m, P_MFX);
    for (int i = 0; i < 4; i++)
        perf_short(k[i].val);
    for (int i = 0; i < NMFX; i++)
        h = hash_u(h, mfx_set[i][SL_EF]);
    if (!begin_main(hash_s(hash_u(knobs_hash(h, k), (uint32_t)x0), m[ef == EF_GATE].val)))
        return;
    for (int i = 0; i < NMFX; i++) {
        const int e = mfx_set[i][SL_EF] % NEF, lit = i == on, lat = i == mf.latch;
        const int32_t x = 5 + i % 8 * 29, y = 3 + i / 8 * 38;
        const uint16_t c = lit ? mf_ink(e) : e == EF_OFF ? K_PANEL : ink_mix(mf_ink(e), 6);
        if (i == sel)
            cv_round(x - 1, y - 1, 29, 36, 6, K_TEXT);
        else if (lat)
            cv_round(x - 1, y - 1, 29, 36, 6, mf_ink(e));
        cv_round(x + (i == sel || lat), y + (i == sel || lat), i == sel || lat ? 25 : 27, i == sel || lat ? 32 : 34, 5, c);
        pt(x + 13, y + 23, &PF_N2, MF_ABB[e], AL_C, lit ? K_BG : e == EF_OFF ? K_DIM : K_TEXT);
    }
    {   /* the key chosen: its effect, what it is set to, whether it is heard */
        const int lit = on == sel;
        const uint16_t fg = lit ? K_BG : K_TEXT;
        uint32_t i = 0;
        for (; EFX[ef].name[i] && i < sizeof nm - 1u; i++)
            nm[i] = (char)(EFX[ef].name[i] - (EFX[ef].name[i] >= 'a' ? 32 : 0));
        nm[i] = 0;
        big = ef == EF_OFF ? "" : ef == EF_REVERB ? RV_NAME[x0 % NRV] : m[ef == EF_GATE].val;
        if (nomem)
            st = "NO ROOM";
        else if (lit)
            st = mf.n ? "ON" : "LATCHED";
        else if (sel == mf.latch)
            st = "LATCHED";
        else
            s_num(t, "key ", (uint32_t)sel + 1u), st = t;
        cv_round(5, 80, 230, 42, 8, lit ? mf_ink(ef) : K_PANEL2);
        pt(15, 111, pt_fit(nm, 140, F, 3), nm, AL_L, fg);
        pt(226, 98, &LFONT_B, big, AL_R, fg);
        pt(226, 115, &LFONT_B, st, AL_R, lit ? K_BG : K_DIM);
    }
    col_lines(128, 190);
    for (int i = 0; i < 4; i++) {
        const int32_t cx = 33 + i * 58, w = knob_px(&k[i], 50);
        if (!k[i].name || k[i].name[0] == '-')
            continue;
        pt_name(cx, 139, k[i].name, K_DIM);
        pt_val(cx, 169, k[i].val, K_TEXT);
        ui_r(cx - 25, 179, 50, HRC(10, 5, CK_PANEL2));
        if (w > 0)
            cv_round(cx - 25, 179, w < 8 ? 8 : w, 10, 5, on == sel ? mf_ink(ef) : K_TEXT);
    }
    main_blit();
}

/* ---- GLO, second: each track's MIDI channels in and out, and whether it sounds here (g_set: the FM-1's own) */
static void draw_midi(void)
{
    static const char *const H[3] = {"IN", "OUT", "SOUND"};
    static const int16_t X[3] = {96, 150, 206};
    uint32_t h = hash_u(hash_tag(0xAEu), ui.mt_k | (uint32_t)g_set.quiet << 8);
    for (int t = 0; t < NTRK; t++)
        h = hash_u(hash_u(h, g_set.in[t] | (uint32_t)g_set.out[t] << 8 | (uint32_t)trk_ink(t) << 16), (uint32_t)mt_rhythm());
    if (!begin_main(h))
        return;
    for (int i = 0; i < 3; i++)
        pt(X[i], 16, &LFONT_B, H[i], AL_C, K_DIM);
    for (int t = 0; t < NTRK; t++) {
        const int32_t y = 40 + t * 22;
        const int on = t == ui.mt_k;
        char v[4];
        if (on)
            ui_r(4, y - 16, 232, HRC(21, 5, CK_TEXT));
        pt(11, y, &PF_H, trk_name(t), AL_L, on ? K_BG : trk_ink(t));
        for (int i = 0; i < 3; i++) {
            const int c = i == 0 ? g_set.in[t] : i == 1 ? g_set.out[t] : !(g_set.quiet >> t & 1u);
            if (c && i < 2)
                num_s((uint32_t)c, v);
            pt(X[i], y, &PF_H, !c ? "off" : i == 2 ? "FM-1" : v, AL_C, on ? K_BG : c ? K_TEXT : K_DIM);
        }
    }
    main_blit();
}

/* ---- SAVE's screens */
static int sc_kept(int n)                            /* why scene n can't be deleted: 1 it is playing, 2 it is the only one */
{
    return scenes_used() < 2 ? 2 : playing() && n == cur_scene() ? 1 : 0;
}
static int sc_chained(int n)
{
    for (int i = 0; pats.song.len > 1 && i < pats.song.len; i++)
        if (pats.song.slot[i].scene == n)
            return 1;
    return 0;
}
static void draw_save_scene(void)
{
    const int n = ui.sv_sc, no = sc_kept(n);
    char t[16];
    if (!begin_main(hash_u(hash_u(hash_tag(0xADu), ui.sv | (uint32_t)n << 4 | (uint32_t)no << 12), (uint32_t)sc_chained(n))))
        return;
    s_num(t, "SCENE ", (uint32_t)n + 1u);
    if (ui.sv == SV_SCENE) {
        cv_round(5, 2, 230, 50, 8, SCENE_GREEN);
        big_text(120, 40, 38, t, AL_C, K_BG);
        ui_r(5, 58, 230, HRC(36, 8, CK_TEXT));
        pt(120, 83, &PF_N, "SAVE again: replace", AL_C, K_BG);
        pt(120, 108, &PF_N2, "with what's playing", AL_C, K_DIM);
        if (no) {
            ui_fr(5, 118, 230, HFR(36, 8, CK_DIM, CK_BG));
            pt(120, 143, &PF_N, no == 1 ? "playing: no delete" : "the only scene", AL_C, K_DIM);
        } else {
            cv_round(5, 118, 230, 36, 8, K_REC);
            pt(120, 143, &PF_N, "OCT-: delete", AL_C, K_TEXT);
            if (sc_chained(n))
                pt(120, 167, &PF_N2, "and out of the chain", AL_C, K_DIM);
        }
        pt(120, 191, &PF_N, "any other key: back", AL_C, K_TEXT);
    } else {
        big_text(120, 60, 46, t, AL_C, SCENE_GREEN);
        big_text(120, 105, 36, ui.sv == SV_SC_REP ? "REPLACED" : "DELETED", AL_C, K_TEXT);
        pt(120, 142, &PF_N, "SEL + REC: undo", AL_C, K_TEXT);
        pt(120, 172, &PF_N2, "not saved till you hold SAVE", AL_C, K_DIM);
    }
    main_blit();
}
static void draw_save(void)
{
    static const loom_font_t *const F[4] = {&LFONT_L, &PF_N, &PF_H, &LFONT_B};
    const int slot = proj_slot < NPROJ ? proj_slot : ui.pick_save % NPROJ;
    char t[24];
    if (!begin_main(hash_s(hash_u(hash_tag(0xACu), ui.sv | (uint32_t)slot << 4), proj.name)))
        return;
    if (ui.sv == SV_ASK) {
        cv_round(5, 2, 230, 50, 8, PF_DELAY);
        big_text(120, 40, 38, "SAVE?", AL_C, K_BG);
        pt(120, 82, pt_fit(proj.name, 226, F, 4), proj.name, AL_C, K_TEXT);
        s_num(t, project_exists(slot) ? "replaces project " : "as project ", (uint32_t)slot + 1u);
        pt(120, 105, &PF_N2, t, AL_C, K_DIM);
        ui_r(5, 116, 230, HRC(38, 8, CK_TEXT));
        pt(120, 142, &PF_N, "SAVE again: save", AL_C, K_BG);
        ui_fr(5, 159, 230, HFR(37, 8, CK_DIM, CK_BG));
        pt(120, 184, &PF_N, "any other key: back", AL_C, K_TEXT);
    } else if (ui.sv == SV_DONE) {
        big_text(120, 90, 52, "SAVED", AL_C, SCENE_GREEN);
        pt(120, 135, pt_fit(proj.name, 226, F, 4), proj.name, AL_C, K_TEXT);
    } else {
        big_text(120, 85, 36, ui.sv == SV_TAP ? "NOT SAVED" : "NO CHANGES", AL_C, K_TEXT);
        pt(120, 125, &PF_N, ui.sv == SV_TAP ? "hold SAVE to save" : "nothing to save", AL_C, K_DIM);
    }
    main_blit();
}

static int slot_xk(int pg);
static int kit_hint(void)
{
    for (int i = 0; i < NKEYS; i++)
        if (ui.kmode[i] == KM_MUTE && (ui.keys >> i & 1u) && is_drum(ui.knote[i] & 0x7F))
            return 1;
    return 0;
}
/* "SEQ patterns": the button, and what its next press opens; brief: there are two hints before it */
static void foot_next(char *e, int p, int brief)
{
    const int g = page_group(p), n = group_n(g), i = grp_index(p);
    e = s_cat(s_cat(e, BTN_LABEL[PAGE_BTN[g].btn]), " ");
    if (i >= n - 1 && grp_extras(g))
        s_cat(e, "extras");
    else {
        const char *nm = page_name_of(grp_page(g, i + 1 < n ? i + 1 : 0), sel_trk());
        if (brief && s_len(nm) > 8)
            nm = "next";
        s_cat(e, nm);
        if (*e >= 'A' && *e <= 'Z' && !(e[1] >= 'A' && e[1] <= 'Z'))
            *e = (char)(*e + 32);
    }
}
static void list_foot(char *t)                       /* a list's: what SEL or ALGORITHM does on the row, and the way back */
{
    const int k = lst.row[lst.sel].kind, g = page_group(ui.page);
    char *e = s_cat(t, lst.row[lst.sel].off || k == LK_NOTE ? "SELECT move|" : k == LK_MENU ? "SEL open|"
                       : k == LK_ACTION ? "SELECT move|SEL OK|" : k == LK_PICK && !pick_sets(lst.row[lst.sel].id)
                       ? "ALGO change|SEL OK|" : "SELECT move|SEL set|");
    const char *b = BTN_LABEL[PAGE_BTN[g].btn];
    if (lst.bt || (lst.sub && lst.sub != SM_X && lst.sub != SM_SETTINGS))
        s_cat2(e, b, " back");
    else if (!lst.sub)
        s_cat(e, "HOME back");
    else {
        const char *nm = lst.sub == SM_SETTINGS ? "tracks" : g == G_HOME ? "scenes" : g == G_SEQ ? "steps" : "track";
        s_cat2(s_cat(e, b), " ", nm);
    }
}
/* the bottom line on the pages whose keys start scenes, and on Track and Projects: 1 written */
static int perf_foot(char *t)
{
    const int p = ui.page, trk = sel_trk();
    if (ui.sv) {
        s_cat(t, " ");
        return 1;
    }
    if (p == P_ARRANGE && kit_hint())                    /* (a kit's black key held: its own words) */
        return 0;
    if (p == P_ARRANGE)
        s_cat(t, pj.go ? "SEL+OCT+ now|SEL+OCT- cancel" : ui.hi ? playing() ? "SEL play it" : "SEL choose|PLAY start"
                 : "SELECT scene|HOME projects");
    else if (p == P_PROJ)
        s_cat(t, pj.go ? "OCT+ now|OCT- cancel" : ui.hi ? "SEL choose|PLAY start"
                 : playing() ? "OCT+ next one|SEL+WHITE at once" : "SELECT pick|SEL+WHITE at once");
    else if (p == P_TRACK)
        s_cat(t, is_drum(trk) ? "SELECT sound, track|BLACK sound" : is_knit(trk) ? "SELECT wave, filter|OCT octave"
                                                                                 : "SELECT 1-4, 5-8|OCT octave");
    else if (p == P_MFX) {
        const int ef = mfx_set[ui.mfx_k % NMFX][SL_EF];
        if (mf.latch != MF_NONE && !mf.n) {
            s_cat(s_num(t, "WHITE key ", (uint32_t)mf.latch + 1u), " off|SEL+WHITE latch");
        } else
            s_cat(t, ui.mfx_x ? "OCT- first knobs|SEL+WHITE latch"
                     : efx_knob_name(ef, 3) && ui.touched >= 0 ? "OCT+ more knobs|PRESET effect"
                                                               : "WHITE hold|SEL+WHITE latch");
    } else if (p == P_MIDI)
        s_cat(t, "SELECT track|KNOBS change");
    else {
        const char *a = 0;
        const int kit = is_drum(trk);
        if (ui.rec_armed || seq.rec || seq.rec_wait || ui.lockpg || ui.trickpg || ui.chordmode || mod_sel())
            return 0;
        switch (p) {
        case P_STEPS: case P_BAR:
            if (ui.held || ui.freeplay || (ui.btn >> B_SEQ & 1u) || pat_none(trk))
                return 0;
            a = p == P_STEPS ? "WHITE steps|OCT bar" : "WHITE steps|OCT bar";
            break;
        case P_PATS: a = "SELECT move|SEL play"; break;
        case P_EUC: a = kit ? "BLACK sound" : "KEYS note"; break;
        case P_SONG: a = ui.scene_pg ? "WHITE add|OCT- 1-16" : "WHITE add|OCT+ 17-32"; break;
        case P_TMIX: a = kit ? "BLACK sound" : "KEYS play|OCT octave"; break;
        case P_ENV: case P_ENV2: case P_MENV1: case P_LFO: case P_LFO2: a = "KEYS play|OCT octave"; break;
        case P_ENGINE: case P_PLAY: case P_PLAY2: a = kit ? "BLACK sound" : "KEYS play|OCT octave"; break;
        case P_FILTER: a = "KEYS play|PRESET type"; break;
        case P_GLFO: a = ui.scene_pg ? "WHITE scene 17-32|BLACK tracks" : "WHITE scene 1-16|BLACK tracks"; break;
        case P_MIX: case P_MFILT: case P_FXS: a = ui.scene_pg ? "WHITE scene 17-32|BLACK mute" : "WHITE scene 1-16|BLACK mute"; break;
        case P_MASTER3: a = ui.fx_x ? "SELECT first knobs" : "SELECT more"; break;
        case P_FX1: case P_FX2: a = "PRESET type"; break;
        case P_CHARACTER: case P_INSERT: a = slot_xk(p) ? "PRESET effect|SELECT more" : "PRESET effect"; break;
        default: return 0;
        }
        foot_next(s_cat(s_cat(t, a), "|"), p, ne0(a) > 1);
    }
    return 1;
}

static __attribute__((noinline)) void draw_full(void)
{
    const int big = ui.big && (ui.page == P_ARRANGE || ui.page == P_PROJ);
    main_r0 = 0;                                     /* (as draw_page: the first strip decides) */
    main_drawn = 0;
    do {
        if (ui.sv >= SV_SCENE)
            draw_save_scene();
        else if (ui.sv)
            draw_save();
        else if (big)
            draw_big();
        else if (ui.page == P_ARRANGE)
            draw_scenes();
        else if (ui.page == P_PROJ)
            draw_projs();
        else if (ui.page == P_TRACK)
            draw_track();
        else if (ui.page == P_TMIX)
            draw_tmix();
        else if (ui.page == P_MFX)
            draw_mfx();
        else if (ui.page == P_MIDI)
            draw_midi();
        else
            draw_mixer();
        main_r0 += CV_ROWS;
    } while (main_drawn && main_r0 < MAIN_H);
    main_r0 = 0;
}
#endif
