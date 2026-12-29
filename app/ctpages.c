/* SPDX-License-Identifier: MPL-2.0 */
/* MiniTraxFM 0.9: a Circuit patch's third envelope and its two LFOs on ENV's and LFO's pages (its bytes are the track's own
 * parameters: dsp/circuit.h circuit_par). An LFO's AMOUNT and TARGET are its first row of the patch's mod matrix; one that
 * moves nothing gets a free row at the first turn. Included by pages.c
 * twice (CT_DRAW: what shows them). */
#ifndef CT_DRAW
#include "dsp/circuit.h"
#define CT_ENV3 80                                   /* its attack, decay, sustain, release */
#define CT_LFO(i) (84 + 8 * (i))                     /* its wave; + 5 its rate, + 6 the rate in beats (0: the rate) */
#define CT_ROW(r) (124 + 4 * (r))                    /* a row: two sources, its depth (64 none), its target */
#define CT_NSYNC 35
static int ct_trk(int t) { return t >= 0 && t < CT_NTRK && proj.trk[t].par[TP_ENGINE] == EG_CIRCUIT; }
static int ct_b(int t, int b) { return proj.trk[t].par[circuit_par(b)]; }
static int ct_src(int t, int r, int a, int b)        /* row r has source a or b */
{
    const int x = ct_b(t, CT_ROW(r)), y = ct_b(t, CT_ROW(r) + 1);
    return x == a || x == b || y == a || y == b;
}
static int ct_macro_row(int t, int r)                /* a macro knob moves row r's depth */
{
    for (int k = 0; k < 8; k++)
        for (int j = 0; j < 4; j++)
            if (ct_b(t, CT_MACRO(k) + 1 + 4 * j) == 51 + r && ct_b(t, CT_MACRO(k) + 4 + 4 * j) != 64)
                return 1;
    return 0;
}
static int ct_row(int t, int a, int b)               /* the row that a source moves something by (one that is on first), -1 */
{
    int at = -1;
    for (int r = 19; r >= 0; r--)
        if (ct_src(t, r, a, b)) {
            const int on = ct_b(t, CT_ROW(r) + 2) != 64 || ct_macro_row(t, r);
            if (on)
                at = r | 32;
            else if (at < 32)
                at = r;
        }
    return at < 0 ? -1 : at & 31;
}
static int ct_env3_used(int t)
{
    const int r = ct_row(t, 12, 12);
    return r >= 0 && (ct_b(t, CT_ROW(r) + 2) != 64 || ct_macro_row(t, r));
}
static int ct_lfo_row(int t, int i) { return ct_row(t, 6 + 2 * i, 7 + 2 * i); }
/* the TP_* of knob k on the Mod env and the LFO pages, -1 none */
static int ct_param(int t, int p, int k)
{
    const int i = p == P_LFO2, r = k > 1 && p != P_MENV1 ? ct_lfo_row(t, i) : 0;
    if (p == P_MENV1)
        return circuit_par(CT_ENV3 + k);
    return k == 0 ? circuit_par(CT_LFO(i)) : k == 1 ? circuit_par(CT_LFO(i) + (ct_b(t, CT_LFO(i) + 6) ? 6 : 5))
         : r < 0 ? -1 : circuit_par(CT_ROW(r) + k);
}
/* the targets the engine plays (circuit.c make_set), in the order KNOB 4 goes through them */
static const uint8_t CT_TO[9] = {12, 13, 0, 1, 2, 7, 8, 9, 10};
static const char *const CT_TO_N[9] = {"freq", "res", "pitch", "pitch 1", "pitch 2", "osc 1", "osc 2", "noise", "ring"};
static int ct_to_at(int v)
{
    for (int i = 0; i < 9; i++)
        if (CT_TO[i] == v)
            return i;
    return -1;
}
#else
static void ct_rate_text(int sync, int rate, char *t)
{
    static const char *const N[CT_NSYNC + 1] = {"", "1/32", "1/16T", "1/32D", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D", "1/4",
        "1/2T", "1/4D", "1/2"};
    if (!sync)
        num_s((uint32_t)rate, t);
    else if (sync < 14)
        s_cat(t, N[sync]);
    else {
        const int q = (int)(circuit_sync_beats(sync) * 100.0f + .5f);   /* beats, as bars when they are whole */
        if (q % 400 == 0)
            s_num_s(t, (uint32_t)(q / 400), q == 400 ? " bar" : " bars");
        else {
            char *e = num_s((uint32_t)(q / 100), t);
            if (q % 100) {
                *e++ = '.';
                *e++ = (char)('0' + q / 10 % 10);
                *e = 0;
            }
            s_cat(e, " bt");
        }
    }
}
static void ct_knobs(knob_t *k, int t)               /* (page_knobs: LFO 1 and LFO 2) */
{
    const int i = ui.page == P_LFO2, sync = ct_b(t, CT_LFO(i) + 6), rate = ct_b(t, CT_LFO(i) + 5), r = ct_lfo_row(t, i);
    char v[12];
    v[0] = 0;
    kname(&k[0], "TYPE", CT_WAVE_N, ct_b(t, CT_LFO(i)) % 38, 38);
    ct_rate_text(sync % (CT_NSYNC + 1), rate, v);
    kv(&k[1], "RATE", v, sync ? CT_NSYNC - sync : CT_NSYNC + rate, CT_NSYNC + 127);
    if (r < 0) {
        kv(&k[2], "AMOUNT", "0", 64, 127);
        kv(&k[3], "TARGET", "off", 0, 9);
    } else {
        const int d = ct_b(t, CT_ROW(r) + 2), to = ct_to_at(ct_b(t, CT_ROW(r) + 3));
        kn(&k[2], "AMOUNT", d - 64, 127);
        k[2].num = d;
        kv(&k[3], "TARGET", to < 0 ? "other" : CT_TO_N[to], to + 1, 9);
    }
    k[2].ctr = 1;
    k[3].lst = 1;
}
static void draw_ct_lfo(int t)
{
    const int i = ui.page == P_LFO2, w = ct_b(t, CT_LFO(i)) % 38, r = ct_lfo_row(t, i);
    const int on = r >= 0 && (ct_b(t, CT_ROW(r) + 2) != 64 || ct_macro_row(t, r));
    pen_t pn = {0};
    if (!begin_main(hash_u(hash_tag(0x1Eu), (uint32_t)t | (uint32_t)i << 4 | (uint32_t)w << 5 | (uint32_t)on << 12)))
        return;
    ui_r(8, 43, 224, HRC(1, 0, CK_LINE));
    for (int32_t x = 0; x <= 224; x++)
        pen_to(&pn, (float)(8 + x), 43.0f - 33.0f * fm_clampf(circuit_lfo(w, (float)x * ((w == 4 || w == 5 ? 8.0f : 2.0f) / 224.0f)), -1.0f, 1.0f),
               on ? trk_ink(t) : K_DIM);
    main_blit();
}
#endif
