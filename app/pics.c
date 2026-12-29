/* SPDX-License-Identifier: MPL-2.0 */
/* MiniTraxFM 0.9: the pages with a picture over four knobs, in large type (big_page, BANDS[3]). The picture's rows are 0 to
 * PIC_B; begin_main and main_blit (pages.c) add the knobs under it. Included by pages.c after perf.c. */

static int slot_xk(int pg)                           /* the slot's effect has more knobs than three and the mix */
{
    uint8_t mp[NTP];
    int trk, q;
    const uint8_t *par = slot_vals(pg, mp, &trk, &q);
    return efx_knob_word(par[TP_SLOT[q][SL_EF]], par[TP_SLOT[q][SL_X1]], 3) != 0;
}
static uint16_t big_ink(void)                        /* the page's colour: the send's, the track's, or white for the mix */
{
    switch (ui.page) {
    case P_FXS: return ui.fxs_pg & 2 ? PF_DELAY : PF_REVERB;
    case P_FX1: return PF_DELAY;
    case P_FX2: return PF_REVERB;
    case P_MFILT: case P_MASTER3: case P_GLFO: return K_TEXT;
    default: return trk_ink(sel_trk());
    }
}
/* the four knobs under a picture: their names, their values large, a bar each; tall: the bars as columns (the mix's) */
static void big_knobs(const knob_t *k)
{
    const uint16_t ink = big_ink();
    const int tall = ui.page == P_MASTER3 && !ui.fx_x, sends = ui.page == P_FXS, y = tall ? 46 : sends ? 97 : 101;
    const int now = plat_ms() < ui.touch_until;
    if (!(k[0].name || k[1].name || k[2].name || k[3].name))
        return;
    col_lines(y - 10, tall ? 190 : y + 88);
    for (int i = 0; i < 4; i++) {
        const int32_t cx = 33 + i * 58;
        const int lock = ui.lockpg && !s_eq(k[i].val, "-"), hot = now && ui.touched == i, off = s_eq(k[i].val, "off");
        if (!k[i].name)
            continue;
        pt_name(cx, y, k[i].name, sends ? trk_ink(fxs_trk(i)) : hot ? K_TEXT : K_DIM);
        pt_val(cx, y + 34, k[i].val, lock ? K_REC : off ? K_DIM : K_TEXT);
        if (tall || sends) {
            const int32_t h = tall ? 98 : 36, y1 = tall ? 190 : 190, w = knob_px(&k[i], h);
            ui_r(cx - (tall ? 17 : 25), y1 - h, tall ? 34 : 50, HRC(h, 5, tall ? CK_PANEL2 : CK_PANEL));
            if (w > 0)
                cv_round(cx - (tall ? 17 : 25), y1 - w, tall ? 34 : 50, w, w < 10 ? w / 2 : 5, ink);
            continue;
        }
        const int32_t w = knob_px(&k[i], 50);
        if (k[i].max <= 0)
            continue;
        ui_r(cx - 25, y + 49, 50, HRC(14, 6, CK_PANEL2));
        if (k[i].ctr)
            cv_round(cx - 29 + clampi(w, 4, 46), y + 45, 8, 22, 3, off ? K_FAINT : ink);
        else if (w > 0)
            cv_round(cx - 25, y + 49, w < 8 ? 8 : w, 14, w < 12 ? 4 : 6, ink);
        if (k[i].live >= 0)                          /* (a lock or a recorded move holds it: a red dot) */
            ui_r(cx + 19, y + 68, 6, HRC(6, 3, CK_REC));
    }
}
static void big_bar(int32_t h, const char *name, const char *right)   /* a page's colour across, its name on it */
{
    static const loom_font_t *const F[3] = {&PF_N, &PF_H, &LFONT_B};
    cv_round(8, 2, 224, h, 8, big_ink());
    pt(17, 34, &LFONT_L, name, AL_L, K_BG);
    if (right)
        pt(224, 32, pt_fit(right, 190 - text_w(&LFONT_L, name), F, 3), right, AL_R, K_BG);
}

/* ---- SEQ */
#define BR_X 6                                       /* the bar's sixteen steps: 14 px each, 2 more at each beat */
static int32_t br_x(int i) { return BR_X + i * 14 + (i / 4) * 1; }
static void bars_row(int trk, const tpat_t *tp)      /* the pattern's bars, the one shown lit; at the right, what it is */
{
    const int nb = (tp_len(tp) + 15) / 16, pb = eng_step[trk] / 16, b0 = ui.bar / NBAR * NBAR;
    char t[40], *e = t;
    *t = 0;
    for (int i = 0; i < NBAR && b0 + i < nb; i++) {
        const int b = b0 + i, on = b == ui.bar;
        char n[4];
        num_s((uint32_t)b + 1u, n);
        cv_round(8 + i * 24, 2, 21, 18, 4, on ? trk_ink(trk) : K_PANEL2);
        pt(18 + i * 24, 16, &LFONT_B, n, AL_C, on ? K_BG : playing() && b == pb ? K_TEXT : K_DIM);
    }
    if (step_held()) {                               /* a step held: what is on it */
        const step_t *st = pst(tp, step_shown(ui.held_first));
        for (int i = 0; i < SN && !is_drum(trk); i++)
            if (st->note[i])
                e = note_name(st->note[i], e != t ? s_cat(e, " ") : e);
        if (is_drum(trk))
            s_cat(t, dkey_name(trk, ui.dsound));
    } else if (is_drum(trk))
        s_cat(t, dkey_name(trk, ui.dsound));
    else
        s_num(s_num(t, "bar ", (uint32_t)ui.bar + 1u), " of ", (uint32_t)nb);
    if (*t) {
        const int32_t x = 8 + (nb - b0 < NBAR ? nb - b0 : NBAR) * 24 + 6, w = text_w(&LFONT_B, t);
        if (w <= 232 - x)
            pt(232, 16, &LFONT_B, t, AL_R, K_DIM);
        else
            pt_cut(x, 16, &LFONT_B, t, 232 - x, K_DIM);
    }
}
static void big_hits(int trk)                        /* a sampled track's steps: the sound shown, its velocities under */
{
    const tpat_t *tp = tpat(trk);
    if (!begin_main(roll_sig(trk)))
        return;
    bars_row(trk, tp);
    for (int i = 0; i < 16; i++) {
        const int s = ui.bar * 16 + i, key = ui.dsound % NDRUM, in = s < tp_len(tp);
        const step_t *st = pat_st(&pats, tp, s);
        const int on = in && kit_has(st, key + 1), oth = in && !on && kit_mask(st), now = playing() && s == eng_step[trk];
        const int32_t x = br_x(i);
        const uint16_t c = on ? (now ? col_mix(trk_ink(trk), K_TEXT, 8) : trk_ink(trk)) : now ? K_DIM : oth ? K_FAINT : in ? K_PANEL2 : K_BG;
        if (ui.held >> i & 1u)
            cv_frame(x, 24, 13, 17, 4, K_SEL, c);
        else
            cv_round(x, 24, 13, 17, 4, c);
        if (ui.rec_armed && s == ui.cursor)
            cv_rect(x, 42, 13, 2, K_REC);
        if (on) {
            int v = step_vel(pats.lane, trk, cur_pat(trk), s, key);
            v = (v ? v : st->vel) * 36 / 127;
            cv_round(x + 1, 82 - v, 11, v, v > 5 ? 2 : 0, ink_mix(trk_ink(trk), 10));
        }
    }
    main_blit();
}
static void big_patset(int trk)                      /* the pattern's bars, a row each: what START to END plays, lit */
{
    const tpat_t *tp = tpat(trk);
    int from, to;
    if (!begin_main(roll_sig(trk) ^ ((uint32_t)tp->lstart << 3 | (uint32_t)tp->lend << 13 | (uint32_t)tp->scale << 21)))
        return;
    pat_loop(tp, &from, &to);
    for (int i = 0; i < NBAR * 16; i++) {
        const int s = ui.bar / NBAR * NBAR * 16 + i, in = s < tp_len(tp), loop = s >= from && s < to;
        const int on = in && !step_empty(pat_st(&pats, tp, s));
        const int32_t x = br_x(i % 16), y = 5 + (i / 16) * 18;
        uint16_t c = on ? (loop ? trk_ink(trk) : ink_mix(trk_ink(trk), 5)) : loop ? K_PANEL2 : K_PANEL;
        if (playing() && s == eng_step[trk])
            c = K_TEXT;
        if (in)
            cv_round(x, y, 13, 15, 4, c);
        else
            cv_frame(x, y, 13, 15, 4, K_LINE, K_BG);
    }
    main_blit();
}
static void big_euclid(int trk)
{
    const int n = eu_len(trk) > 0 ? eu_len(trk) : 1, k0 = eu_get(trk, EU_PULSES), k = k0 < n ? k0 : n, r = eu_get(trk, EU_ROT) % n;
    const int rows = (n + 15) / 16 > 4 ? 4 : (n + 15) / 16, rh = rows == 1 ? 26 : 40 / rows;
    char t[24];
    if (!begin_main(hash_u(hash_u(hash_tag(0x45u), (uint32_t)trk | (uint32_t)ui.dsound << 8 | (uint32_t)n << 16),
                           (uint32_t)k | (uint32_t)r << 8 | (uint32_t)cur_pat(trk) << 16)))
        return;
    if (k)
        s_num(s_num(t, "", (uint32_t)k), " of ", (uint32_t)n);
    else
        s_cat(t, "off");
    big_text(8, 34, 36, t, AL_L, k ? K_TEXT : K_DIM);
    if (is_drum(trk))
        pt(232, 32, &PF_H, dkey_name(trk, ui.dsound), AL_R, K_DIM);
    for (int i = 0; i < rows * 16 && i < n; i++)
        cv_round(br_x(i % 16), 44 + (i / 16) * rh, 13, rh - (rows > 1 ? 2 : 0), rows > 2 ? 2 : 4,
                 eu_hit(k, n, r, i) ? trk_ink(trk) : K_PANEL2);
    main_blit();
}
/* SEQ, second: every track's patterns. SELECT moves the frame, SEL plays the one framed; white keys 1-8 the track's own */
static void big_pats(void)
{
    static const char *const N[NTRK] = {"S1", "S2", "M1", "M2", "D1", "D2", "D3", "D4"};
    const int at = ui.hi ? ui.hi - 1 : -1, lit = beat_on();
    uint32_t h = hash_u(hash_tag(0xA1u), (uint32_t)sel_trk() | (uint32_t)(at + 1) << 4 | (uint32_t)seq.mute << 16);
    pats_scan();
    for (int t = 0; t < NTRK; t++)
        h = hash_u(hash_u(h, (uint32_t)seq.ppat[t] | (uint32_t)seq.chain[t] << 8 | (uint32_t)pats_used[t] << 16 |
                                 (uint32_t)pat_none(t) << 24), (uint32_t)(pat_cued(t) + 1) | (uint32_t)(pat_cued(t) >= 0 && lit) << 9 |
                                                                   (uint32_t)perf_muted(t) << 10);
    if (!begin_main(h))
        return;
    for (int t = 0; t < NTRK; t++) {
        const int32_t y = 2 + t * 24;
        const int off = perf_muted(t) || pat_none(t), c = seq.chain[t], cue = pat_cued(t);
        const uint16_t ink = trk_ink(t);
        char r[4] = {'T', (char)('1' + t), 0};
        pt(3, y + 17, &PF_H, mt_rhythm() ? r : N[t], AL_L, t == sel_trk() ? ink : off ? K_FAINT : K_DIM);
        for (int p = 0; p < NPATT; p++) {
            const int32_t x = 29 + p * 25 + (p >= 4 ? 3 : 0);
            const int on = p == cur_pat(t) && !pat_none(t), used = pats_used[t] >> p & 1u, in = CH_N(c) > 1 && p >= CH_P(c) && p < CH_P(c) + CH_N(c);
            const int next = cue >= 0 && p >= CH_P(cue) && p < CH_P(cue) + CH_N(cue), frame = at == t * NPATT + p;
            const uint16_t f = on || (next && lit) ? (off ? K_FAINT : ink) : used || in ? ink_mix(ink, off ? 3 : 6) : K_BG;
            char n[2] = {(char)('1' + p), 0};
            if (frame) {
                cv_round(x - 2, y - 2, 27, 26, 6, K_TEXT);
                cv_round(x + 1, y + 1, 21, 20, 4, f);
            } else if (f == K_BG)
                cv_frame(x, y, 23, 22, 5, K_LINE, K_BG);
            else
                cv_round(x, y, 23, 22, 5, f);
            pt(x + 11, y + 16, &LFONT_B, n, AL_C, on || (next && lit) ? K_BG : used ? K_TEXT : K_FAINT);
            if (in && !on)                           /* (a chain's others: a line under) */
                cv_rect(x + 4, y + 18, 15, 2, ink);
        }
    }
    main_blit();
}

/* ---- EDIT */
static void big_voice(void)
{
    static const char *const S[4] = {"up to 6 notes at once", "one note, each starts anew", "one note, from silence", "held keys glide"};
    const uint8_t *p = par_now(sel_trk());
    const int m = p[TP_VMODE] % 4;
    char t[16];
    if (!begin_main(hash_u(hash_tag(0x9Au), (uint32_t)sel_trk() | (uint32_t)m << 4)))
        return;
    s_cat(t, tp_info_par(TP_VMODE, p)->names[m]);
    big_text(9, 42, 46, upcase(t), AL_L, K_TEXT);
    pt(10, 70, &PF_N2, S[m], AL_L, K_DIM);
    main_blit();
}
static void big_volume(void)
{
    const int v = par_now(sel_trk())[TP_VOLUME], lit = (v * 16 + 63) / 127;
    if (!begin_main(hash_u(hash_tag(0x0Du), (uint32_t)sel_trk() | (uint32_t)v << 4)))
        return;
    for (int i = 0; i < 16; i++) {
        const int32_t h = 8 + i * 4;
        cv_round(10 + i * 14, 80 - h, 11, h, 4, i < lit ? trk_ink(sel_trk()) : K_PANEL2);
    }
    main_blit();
}
static void big_pads(void)                           /* a sampled track's eleven sounds: the black keys pick one */
{
    const int trk = sel_trk(), at = ui.dsound % NDRUM;
    const uint8_t *par = proj.trk[trk].par;
    uint32_t have = 0;
    for (int k = 0; k < NDRUM; k++)
        have |= (uint32_t)(par[TP_DRUM(k, DP_MODEL)] != DM_SAMPLE || smp_get(par[TP_DRUM(k, DP_K1)]) != 0) << k;
    if (!begin_main(hash_u(hash_tag(0x9Cu), (uint32_t)trk | (uint32_t)at << 4 | have << 8)))
        return;
    for (int k = 0; k < NDRUM; k++) {
        const int32_t x = 5 + k % 6 * 39, y = 4 + k / 6 * 39;
        char n[4];
        num_s((uint32_t)k + 1u, n);
        cv_round(x, y, 36, 36, 5, k == at ? trk_ink(trk) : have >> k & 1u ? K_PANEL2 : K_PANEL);
        pt(x + 18, y + 26, &PF_N, n, AL_C, k == at ? K_BG : have >> k & 1u ? K_TEXT : K_FAINT);
    }
    main_blit();
}

/* ---- FX */
static const char *send_word(int f2, char *t)        /* what the reverb or the delay is now: its preset, its time */
{
    const int trk = f2 ? AUX_FX2 : AUX_FX1, ef = fx_ef(trk);
    t[0] = 0;
    if (ef == EF_REVERB)
        s_cat(t, rv_name(trk, fx_mode(trk)));
    else if (ef == EF_DELAY) {
        const uint8_t *p = proj.trk[trk].par;
        const int v = p[TP_SLOT[0][SL_K1]];
        dl_name(t, fx_delay_div(v), fx_delay_halves(v, p[TP_SLOT[0][SL_X1]], seq_tempo(&seq), engine_delay_len(trk, 0)));
    }
    return t;
}
static void big_sends(int set)                       /* Sends, and Settings: REVERB or DELAY (OCT- and OCT+) */
{
    const int f2 = set ? ui.page == P_FX2 : !(ui.fxs_pg & 2), ef = fx_ef(f2 ? AUX_FX2 : AUX_FX1);
    char w[24], nm[16];
    const char *r = send_word(f2, w);
    s_cat(nm, EFX[ef].name);
    upcase(nm);
    if (!begin_main(hash_s(hash_s(hash_u(hash_tag(0x3Du), (uint32_t)f2 | (uint32_t)(set ? ui.fx_x : ui.fxs_pg & 1) << 1 | (uint32_t)set << 2), nm), r)))
        return;
    big_bar(44, nm, r);
    if (set) {                                       /* (SELECT: its knobs, its extra ones, what goes into it) */
        const int x = slot_xk(ui.page);
        seg2(52, "1-4", x ? "5-8" : "input", ui.fx_x == 2 ? x ? -1 : 1 : ui.fx_x);
        if (x)
            seg_at(2, 52, "input", ui.fx_x == 2);
    } else
        seg2(52, "1-4", "5-8", ui.fxs_pg & 1);
    pt(232, 67, &LFONT_B, set && slot_xk(ui.page) ? "" : f2 ? "OCT+ delay" : "OCT- reverb", AL_R, K_DIM);
    main_blit();
}
static void big_insert(int pg)
{
    uint8_t mp[NTP];
    int trk, q;
    const uint8_t *par = slot_vals(pg, mp, &trk, &q);
    const int ef = par[TP_SLOT[q][SL_EF]] < NEF ? par[TP_SLOT[q][SL_EF]] : EF_OFF;
    const uint16_t ink = ef == EF_OFF ? K_PANEL2 : big_ink(), fg = ef == EF_OFF ? K_TEXT : K_BG;
    char t[64], nm[16];
    slot_memo(t, pg);
    const int nomem = t[0] != 0;
    s_cat(nm, ef == EF_OFF ? "no effect" : EFX[ef].name);
    upcase(nm);
    if (!begin_main(hash_u(hash_tag(0xC4u + (uint32_t)q), (uint32_t)(trk + 1) | (uint32_t)ef << 5 | (uint32_t)nomem << 12)))
        return;
    cv_round(8, 3, 224, 76, 8, ink);
    big_text(17, 45, big_w(44, nm) <= 206 ? 44 : 34, nm, AL_L, fg);
    s_cat(s_cat(s_cat(t, "on "), trk_name(trk)), " only");
    pt(18, 71, &LFONT_B, nomem ? "no memory: silent" : t, AL_L, fg);
    if (ef != EF_OFF)
        pt(222, 71, &LFONT_B, EFG_NAME[EFX[ef].group % NEFG], AL_R, fg);
    main_blit();
}

/* ---- LFO, third: the shared one */
static void big_glfo(void)
{
    static const char *const N[NTRK] = {"S1", "S2", "M1", "M2", "D1", "D2", "D3", "D4"};
    const uint8_t *g = proj.trk[AUX_BRAIN].par;
    const int sh = g[TP_LTYPE] % (NGS + 1), route = (int)glfo_route(), now = sh ? (int)(engine_glfo_now() * 22.0f) : 0;
    uint32_t h = hash_u(hash_tag(0x6F0u), (uint32_t)sh | (uint32_t)route << 4 | (uint32_t)(now + 32) << 16);
    pen_t pn = {0};
    if (sh - 1 == GS_PUMP)
        h = hash_u(h, ui.frame / 2);
    if (!begin_main(h))
        return;
    if (!sh)
        pt(120, 38, &PF_H, "off: KNOB 1 picks a shape", AL_C, K_DIM);
    else if (sh - 1 == GS_PUMP)
        duck_trace(NTRK, -engine_glfo_now(), 16, 6, 208, 44);
    else {
        ui_r(14, 28, 212, HRC(1, 0, CK_LINE));
        for (int i = 0; i <= 52; i++) {
            const float ph = (float)i / 52.0f;
            float v;
            switch (sh - 1) {
            case GS_TRI: v = ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph; break;
            case GS_UP: v = 2.0f * ph - 1.0f; break;
            case GS_DOWN: v = 1.0f - 2.0f * ph; break;
            case GS_SQUARE: v = ph < 0.5f ? 1.0f : -1.0f; break;
            case GS_RANDOM: v = (float)((i / 13 * 5 + 3) % 7 - 3) / 3.0f; break;
            default: v = fm_sin_turns(ph); break;
            }
            pen_to(&pn, 14.0f + ph * 212.0f, 28.0f - v * 22.0f, K_TEXT);
        }
        ui_r(229, 28 - now - 3, 6, HRC(6, 3, CK_TEXT));
    }
    for (int i = 0; i < NTRK; i++) {                 /* the tracks it moves: black keys 1-8 */
        const int32_t x = 5 + i * 29;
        const int on = route >> i & 1;
        char r[4] = {'T', (char)('1' + i), 0};
        if (on)
            cv_round(x, 58, 27, 24, 6, trk_ink(i));
        else
            cv_frame(x, 58, 27, 24, 6, K_FAINT, K_BG);
        pt(x + 13, 75, &LFONT_B, mt_rhythm() ? r : N[i], AL_C, on ? K_BG : K_DIM);
    }
    main_blit();
}

/* ---- ARP, second and third */
static void big_mfilt(void)
{
    static const char *const N[3] = {"DRUMS", "MELODIC", "MIX"};
    static const uint8_t M[3] = {MS_DFILT, MS_MELF, MS_MFILT};
    uint8_t ms[NMS];
    const uint8_t *m = mod_shown(MODT_MST, proj.master, ms, NMS);
    if (!begin_main(hash_u(hash_tag(0x3Bu), (uint32_t)m[MS_DFILT] | (uint32_t)m[MS_MELF] << 8 | (uint32_t)m[MS_MFILT] << 16 |
                                                (uint32_t)m[MS_FRES] << 24)))
        return;
    for (int j = 0; j < 3; j++) {
        const int32_t x = 5 + j * 78;
        const float f = master_filter_hz(m[M[j]]);
        pen_t pn = {0};
        ui_r(x, 3, 74, HRC(78, 7, f != 0.0f ? CK_PANEL2 : CK_PANEL));
        pt(x + 37, 19, &LFONT_B, N[j], AL_C, f != 0.0f ? K_TEXT : K_DIM);
        for (int32_t i = 0; i <= 62; i += 2) {
            const float hz = 20.0f * fm_exp2f((float)i * (9.9657843f / 62.0f));
            const float db = fm_clampf(master_filter_db(m[M[j]], m[MS_FRES], hz), -24.0f, 12.0f);
            pen_to(&pn, (float)(x + 6 + i), 38.0f - db * (22.0f / 24.0f), f != 0.0f ? K_TEXT : K_DIM);
        }
        pt(x + 37, 76, &LFONT_XS, f == 0.0f ? "off" : f > 0.0f ? "LOW-PASS" : "HIGH-PASS", AL_C, K_DIM);
    }
    main_blit();
}
static void big_mout(void)
{
    const int duck = (int)(eng_pump_db * 4.0f);
    if (!begin_main(hash_u(hash_tag(0x3Au), (uint32_t)ui.fx_x | (uint32_t)(ui.fx_x ? 0 : duck) << 1)))
        return;
    seg2(4, "1-4", "5-8", ui.fx_x);
    pt(232, 19, &LFONT_B, "SELECT", AL_R, K_DIM);
    if (ui.fx_x)
        pt(120, 60, &PF_N2, "PUMP: ducks on the kick", AL_C, K_DIM);
    main_blit();
}
/* the page's picture: 1 drawn here, 0 one of pages.c's, that keeps clear of the knobs when big_on */
static int draw_big_page(int trk)
{
    switch (ui.page) {
    case P_STEPS:
        if (!is_drum(trk))
            return 0;
        big_hits(trk);
        break;
    case P_BAR: big_patset(trk); break;
    case P_EUC: big_euclid(trk); break;
    case P_PATS: big_pats(); break;
    case P_ENGINE: big_pads(); break;
    case P_PLAY:
        if (is_drum(trk))
            big_pads();
        else
            big_voice();
        break;
    case P_PLAY2: big_volume(); break;
    case P_FXS: big_sends(0); break;
    case P_FX1: case P_FX2: big_sends(1); break;
    case P_CHARACTER: case P_INSERT: big_insert(ui.page); break;
    case P_GLFO: big_glfo(); break;
    case P_MFILT: big_mfilt(); break;
    case P_MASTER3: big_mout(); break;
    default: return 0;
    }
    return 1;
}

/* ---- the knobs in large type: page_knobs' names and values, shorter where the pictures have them so */
static const char *big_name(const char *n)
{
    static const char *const T[][2] = {
        {"PAT LEN", "LENGTH"}, {"VELOCITY", "VEL"}, {"feedback", "FDBACK"}, {"keytrack", "KEY TRK"}, {"cutoff", "FREQ"}, {"reso", "RES"},
        {"low cut", "LO CUT"}, {"high cut", "HI CUT"}, {"portamento", "PORTA"}, {"SAMPLE POS", "START"}, {"resonance", "RES"}};
    for (uint32_t i = 0; i < sizeof T / sizeof T[0]; i++)
        if (s_eq(n, T[i][0]))
            return T[i][1];
    return n;
}
static void big_value(char *v)
{
    static const char *const T[][2] = {{"forward", "fwd"}, {"reverse", "rev"}, {"ping-pong", "pong"}, {"random", "rand"}, {"pattern", "pat"},
                                       {"melodic", "melod."}, {"sample", "smpl"}, {"triangle", "tri"}, {"cutoff", "freq"}, {"reso", "res"},
                                       {"saw up", "saw"}, {"metronome", "click"}};
    for (uint32_t i = 0; i < sizeof T / sizeof T[0]; i++)
        if (s_eq(v, T[i][0])) {
            v[0] = 0;
            s_cat(v, T[i][1]);
            return;
        }
    const uint32_t n = s_len(v);
    if (n > 3 && s_eq(v + n - 3, " ms"))
        v[n - 3] = 0;
    perf_short(v);
}
static void big_read(knob_t *k)
{
    page_knobs(k);
    for (int i = 0; i < 4; i++) {
        if (!k[i].name)
            continue;
        if (k[i].name[0] == '-' && !k[i].name[1])
            k[i].name = 0;
        else {
            k[i].name = big_name(k[i].name);
            big_value(k[i].val);
        }
    }
}
