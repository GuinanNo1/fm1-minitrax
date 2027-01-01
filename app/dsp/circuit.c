/* SPDX-License-Identifier: MPL-2.0 */
/* The engine "circuit" (circuit.h). The numbers in the tables are RosettaGM's, measured on a Circuit Tracks. */
#include "circuit.h"
#include "circuit_tab.h"
#include "efx.h"
#include "fastmath.h"
#include "synth.h"

#define SR SY_SR
#define memcpy __builtin_memcpy                 /* (the device has no string.h) */
#define memset __builtin_memset
#define DT (1.0f / SR)
#define LEN(t) ((int)(sizeof(t) / sizeof *(t)))
#define frac(x) ((x) - fm_floorf(x))
#define TOP_HZ 26000.0f               /* an oscillator's cycle keeps its harmonics up to here at most */
#define LOG2_TOP 14.5447f             /* the filter's highest corner, 23.9 kHz */

/* ------------------------------------------------------- the patch's bytes --- */
/* those a synth's own knobs hold, so its Filter and Envelope pages edit the patch, and locks reach them */
static const struct { uint8_t b, p; } OWN[] = {
    {32, TP_VMODE}, {33, TP_PORTA}, {63, TP_FTYPE}, {64, TP_CUT}, {65, TP_KTRK}, {66, TP_RES}, {68, TP_FENV},
    {70, TP_A}, {71, TP_D}, {72, TP_S}, {73, TP_R}, {75, TP_FA}, {76, TP_FD}, {77, TP_FS}, {78, TP_FR}};
/* and those kept where a kit has its keys (then its filters' envelopes): runs of first, count */
static const uint8_t KEPT[][2] = {{34, 1}, {36, 8}, {45, 8}, {54, 9}, {67, 1}, {69, 1}, {74, 1}, {79, 22}, {102, 1},
                                  {105, 6}, {116, 88}};   /* (..203: the mod matrix's 20 rows are its last 80) */
#define NKEPT (1 + 8 + 8 + 9 + 1 + 1 + 1 + 22 + 1 + 6 + 88)
#define KEYS_N (TP_O2FINE - TP_DRUM0)
_Static_assert(NKEPT + 8 * 16 <= KEYS_N + 22, "a Circuit patch outgrew a kit's parameters");
static int kept_at(int i) { return i < KEYS_N ? TP_DRUM0 + i : TP_DFE0 + i - KEYS_N; }

int circuit_par(int b)
{
    int i, at = 0;
    if (b >= CT_MACRO(0) && b < CT_PATCH) {
        const int k = (b - CT_MACRO(0)) / 17, j = (b - CT_MACRO(0)) % 17;
        return j ? kept_at(NKEPT + 16 * k + j - 1) : k < 4 ? TP_E1 + k : TP_X1 + k - 4;
    }
    for (i = 0; i < LEN(OWN); i++)
        if (OWN[i].b == b)
            return OWN[i].p;
    for (i = 0; i < LEN(KEPT); at += KEPT[i++][1])
        if (b >= KEPT[i][0] && b < KEPT[i][0] + KEPT[i][1])
            return kept_at(at + b - KEPT[i][0]);
    return -1;
}
void circuit_patch(uint8_t *patch, const uint8_t *par, const uint8_t *lock)
{
    int i, j, k, n = 0;
#define KNOB(p) (lock && lock[p] != LOCK_NONE ? lock[p] : par[p])
    memset(patch, 0, CT_PATCH);
    for (i = 0; i < LEN(OWN); i++)
        patch[OWN[i].b] = KNOB(OWN[i].p);
    patch[32] = patch[32] == VM_POLY ? 2 : patch[32] == VM_LEGATO;   /* (legato: the Circuit's auto glide) */
    for (i = 0; i < LEN(KEPT); i++)
        for (j = 0; j < KEPT[i][1]; j++)
            patch[KEPT[i][0] + j] = par[kept_at(n++)];   /* (no locks: they have no place in lock[]) */
    for (k = 0; k < 8; k++) {
        patch[CT_MACRO(k)] = k < 4 ? KNOB(TP_E1 + k) : KNOB(TP_X1 + k - 4);
        for (j = 1; j <= 16; j++)
            patch[CT_MACRO(k) + j] = par[kept_at(n++)];
    }
#undef KNOB
}
int circuit_default(int b)                       /* one saw through an open low-pass, macro 5 its cutoff */
{
    static const uint8_t V[][2] = {{32, 2}, {36, 2}, {45, 2}, {37, 127}, {38, 64}, {46, 127}, {47, 64}, {41, 64}, {42, 64}, {43, 64},
                                   {50, 64}, {51, 64}, {52, 64}, {34, 64}, {54, 127}, {58, 64}, {59, 64}, {63, 1}, {64, 90},
                                   {67, 64}, {68, 64}, {69, 64}, {70, 2}, {71, 90}, {72, 100}, {73, 40}, {74, 64}, {75, 2},
                                   {76, 75}, {77, 35}, {78, 45}, {89, 68}, {97, 68}, {105, 64}, {106, 64}, {107, 64},
                                   {108, 64}, {109, 125}, {110, 64}, {117, 100}, {119, 20}, {121, 74}, {122, 64}, {123, 64}};
    if (b >= 124 && b < CT_MACRO(0))
        return (b & 3) == 2 ? 64 : 0;            /* (a row's depth: none) */
    if (b >= CT_MACRO(0)) {
        const int k = (b - CT_MACRO(0)) / 17, j = (b - CT_MACRO(0)) % 17;
        return !j ? (k == 4 ? 64 : 0) : (j & 3) == 3 ? 127 : (j & 3) ? (k == 4 && j == 1 ? 22 : 0) : k == 4 && j == 4 ? 96 : 64;
    }
    for (int i = 0; i < LEN(V); i++)
        if (V[i][0] == b)
            return V[i][1];
    return 0;
}

/* ------------------------------------------------------------- the curves --- */
typedef struct { float x, y; } xy_t;
#define AT(t, x) curve(t, LEN(t), x)
static float curve(const xy_t *t, int n, float x)
{
    int i;
    if (x <= t[0].x)
        return t[0].y;
    for (i = 1; i < n; i++)
        if (x <= t[i].x)
            return t[i - 1].y + (t[i].y - t[i - 1].y) * (x - t[i - 1].x) / (t[i].x - t[i - 1].x);
    return t[n - 1].y;
}
#define AT_LOG(t, x) curve_log(t, LEN(t), x)     /* (between a frequency's or a Q's points: in octaves) */
static float curve_log(const xy_t *t, int n, float x)
{
    int i;
    if (x <= t[0].x)
        return t[0].y;
    for (i = 1; i < n; i++)
        if (x <= t[i].x)
            return t[i - 1].y * fm_powf(t[i].y / t[i - 1].y, (x - t[i - 1].x) / (t[i].x - t[i - 1].x));
    return t[n - 1].y;
}
/* the cutoff knob: its corner in octaves (log2 of Hz) each 8 steps; the last at 127 */
static const float CUT_OCT[17] = {3.584963f, 4.392317f, 5.357552f, 6.0f, 6.643856f, 7.357552f, 8.011227f, 8.700440f, 9.364135f,
                                  10.026523f, 10.689998f, 11.351491f, 12.014369f, 12.672204f, 13.331757f, 14.003781f, 14.550747f};
/* what the high-passes' knob runs behind (steps) */
static const xy_t HP24_BACK[] = {{100, 0}, {105, 2}, {110, 3}, {127, 3.5f}}, HP12_BACK[] = {{110, 0}, {120, 1.5f}, {127, 5}};
/* the resonance: its Q by the knob (12 dB, 24 dB), less up high and by the Q normalise knob, and the level it costs */
static const xy_t Q12[] = {{0, .74f}, {20, 1.05f}, {40, 1.52f}, {60, 2.59f}, {80, 4.9f}, {100, 15}, {127, 35}};
static const xy_t Q24[] = {{0, .74f}, {20, 1.03f}, {40, 1.5f}, {60, 2.59f}, {80, 4.4f}, {100, 5.2f}, {127, 5.9f}};
/* the 24 dB high-pass's Q holds here: two saws into it at 127 on a Circuit Tracks (Ian's Da Funk Lead, 1 Jan 2027: 3 to 3.5 fits, where the
 * 24 dB low-pass's table and Q normalise gave 8.5). Noise at 100 came to about 4.4 */
#define Q_HP24 3.2f
static const xy_t Q_HIGH[] = {{1700, 0}, {2600, -3.4f}, {4100, -3.2f}, {6500, -6.8f}, {10300, -7}, {16400, -7.2f}};
static const xy_t Q_NORM[] = {{0, 3.6f}, {32, 2.4f}, {64, 0}, {96, -2.4f}, {127, -4.3f}};
static const xy_t RES_DB[] = {{0, 0}, {20, -.8f}, {40, -1.3f}, {60, -2.3f}, {80, -3}, {100, -4.1f}, {127, -5.7f}};
static const xy_t RES_24[] = {{0, 0}, {20, 0}, {40, -.5f}, {70, -1.4f}, {90, -3.5f}, {127, -4.5f}};
static const xy_t RES_BP[] = {{0, 0}, {70, -.1f}, {90, -2.1f}, {127, -3}}, CUT_BP[] = {{0, -1}, {65, -1}, {80, 0}, {127, 0}};
static const xy_t DIST_DB[] = {{0, 10.9f}, {64, 4.8f}, {100, 0}, {127, -7.2f}};   /* the distortion's compensation */
/* an LFO's Slew: it follows its wave with this lag, seconds, from the middle at a note (a square at 40, 80 and 120, fitted to 0.2 %;
 * between and past them it is assumed) */
static const xy_t SLEW_S[] = {{0, 0}, {20, .0033f}, {40, .0186f}, {60, .061f}, {80, .1107f}, {100, .168f}, {120, .2313f}, {127, .255f}};
/* a glide is a lag of the pitch in semitones that aims this far past its note and stops on it: so a step of two semitones is there in a
 * third of its time constant, two octaves in twice that (calibration set 4, portamento 60 to 127, within 0.03 semitones; Ian's Da Funk) */
#define GLIDE_PAST 4.0f
static const xy_t CHORUS_MS[] = {{0, 2}, {29, 4.5f}, {64, 9.5f}, {127, 14.1f}};
static const xy_t BASS_DB[] = {{0, -25}, {32, -8}, {64, 0}, {96, 7}, {127, 12.6f}};
static const xy_t MID_DB[] = {{0, -41}, {32, -12}, {64, 0}, {96, 7.4f}, {127, 12.2f}};
static const xy_t TREBLE_DB[] = {{0, -18}, {32, -7}, {64, 0}, {96, 6}, {127, 11}};
static const xy_t BASS_HZ[] = {{0, 80}, {64, 320}, {127, 550}};
static const xy_t MID_HZ[] = {{0, 453}, {16, 640}, {32, 905}, {48, 1100}, {64, 1280}, {80, 1500}, {96, 1810}, {112, 2000}, {127, 2200}};
static const xy_t TREBLE_HZ[] = {{0, 1100}, {16, 1300}, {32, 2000}, {48, 2600}, {64, 3600}, {80, 4500}, {96, 5500}, {112, 6500}, {127, 8000}};
static const float SYNC_BEATS[36] = {0, .125f, 1 / 6.f, .1875f, .25f, 1 / 3.f, .375f, .5f, 2 / 3.f, .75f, 1, 4 / 3.f, 1.5f, 2,
                                     8 / 3.f, 3, 4, 16 / 3.f, 6, 8, 32 / 3.f, 12, 16, 64 / 3.f, 24, 32, 128 / 3.f, 48, 64,
                                     256 / 3.f, 96, 128, 512 / 3.f, 192, 256, 320};
/* a macro row's destination 1..50: the patch byte it moves (51..70: a mod matrix row's depth) */
static const uint8_t MACRO_TO[51] = {0, 33, 59, 37, 38, 39, 40, 41, 42, 43, 46, 47, 48, 49, 50, 51, 52, 54, 55, 56, 57, 64, 66, 61, 65, 68,
                                     70, 71, 72, 73, 75, 76, 77, 78, 79, 80, 81, 82, 83, 89, 90, 86, 97, 98, 94, 100, 102, 119,
                                     121, 122, 123};

static float db(float d) { return fm_exp2f(d * (FM_LOG2E * 0.115129255f)); }
/* the filter's corner for a knob value (past its ends too), in octaves */
static float cut_oct(float v, int type)
{
    int i;
    v = fm_clampf(v, 0.0f, 127.0f);
    if (type >= 4)
        v = fm_maxf(v - (type == 5 ? AT(HP24_BACK, v) : AT(HP12_BACK, v)), 0.0f);
    i = (int)(v * 0.125f);
    v = CUT_OCT[i] + (CUT_OCT[i + 1] - CUT_OCT[i]) * (v - (float)(8 * i)) * (i == 15 ? 1.0f / 7.0f : 0.125f);
    return fm_minf(v, LOG2_TOP);
}
static float reach(float a) { return a + a * a * a * (1.0f / 4300.0f); }   /* an envelope's depth, in the knob's steps */
static float delay_s(int v) { return v ? .148f * fm_exp2f((float)(v - 50) * (3.32192809f / 42.4f)) : 0.0f; }
static float vel_curve(float v) { return .015f + .985f * v * v; }
/* an envelope's level by its velocity setting (64: velocity has no say) */
static float env_vel(int set, float vel)
{
    const float c = vel_curve(vel);
    return set >= 64 ? 1.0f - (float)(set - 64) * (1.0f / 63.0f) * (1.0f - c)
                     : fm_maxf(.0075f, 1.0f - (float)(64 - set) * (1.0f / 64.0f) * c);
}

/* --------------------------------------------------- a patch, made ready --- */
#define NLEV 7                                   /* an oscillator's cycles, a set of harmonics each: */
static const uint8_t LEV_H[NLEV] = {96, 48, 24, 12, 6, 3, 1};
static const uint16_t LEV_N[NLEV] = {512, 256, 128, 128, 64, 64, 32};
static const uint16_t LEV_AT[NLEV] = {0, 513, 770, 899, 1028, 1093, 1158};   /* (each with its first sample again after it) */
#define TAB_N 1191
#define NTAB (2 * CT_NTRK + 1)                   /* each oscillator's, and one being made */
static int16_t tab[NTAB][TAB_N];
static uint32_t tab_key[NTAB];                   /* what each was made from (0: nothing) */
static float tab_g[NTAB];                        /* its unit */

#define SHAPE_N 128
#define PH_N 6                                   /* the phaser's all-passes */
typedef struct { int16_t c[SHAPE_N + 1]; float g; uint32_t key; } shape_t;   /* key 0: off */
typedef struct { uint8_t src[2], dst; float scale; } route_t;

typedef struct {
    uint8_t ok, stages, type, routing, nroute, fx;   /* fx: 1 chorus, 2 phaser */
    uint8_t osc[2];                              /* their tables */
    float osc_g[2], semi[2], spread[2], dens[2]; /* level, transpose and the two copies' distance (ratios; 1: no copies),
                                                  * their level */
    float level[4], pre, fgain, q, cut, track;   /* osc 1, osc 2, noise, ring */
    float env_a[3], env_d[3], env_s[3], env_r[3], env3_delay, env2;   /* a: a second's rise; d, r: 1 / time constant */
    float env_dk[3], env_rk[3], glide_k;         /* and what is left of a decay, a release, a glide after CT_STEP_N */
    uint8_t env_v[2], lfo_wave[2], lfo_mode[2];
    float lfo_hz[2], lfo_ph0[2], lfo_delay[2], lfo_lag[2], glide, pre_glide;   /* lag: 1 / seconds, 0 none */
    route_t route[20];
    uint8_t eq_on;
    float eq[3][5], post, wet, rate, mean, swing, feed;
    shape_t drive, dist;
} set_t;

typedef struct {
    set_t set[2];
    volatile uint8_t live, pend;                 /* the render's set; the other is ready for it */
    uint8_t new_lfo;                             /* counts the stretches: a voice takes the free LFOs' phases again */
    float lfo[2], lagged[2], fx_ph;              /* lagged: the free LFOs' values behind their Slew */
    int16_t *mem;                                /* the chorus's two lines */
    uint32_t w;
    float ap[2][PH_N + 1], ez[3][2][2];          /* the phaser's all-passes and its last output, left and right; the EQ's */
} track_t;
static track_t trk_c[CT_NTRK];

/* scratch, the main loop's alone (an oscillator's cycle, its harmonics) */
static float cyc[1024], hr[97], hi[97];

static float wave_at(int w, float p, float duty) /* waves 0..13 at phase p: sine, triangle, saw .. pulse, square */
{
    float saw, pulse;
    if (w == 0)
        return fm_sin_turns(p);
    if (w == 1)
        return 1.0f - 4.0f * fm_fabsf(frac(p + .25f) - .5f);
    saw = 2.0f * frac(p + .5f) - 1.0f;
    if (w == 2)
        return saw;
    if (w == 13)
        duty = .5f;
    pulse = frac(p - .5f + duty) < duty ? 1.0f : -1.0f;
    return w >= 12 ? pulse : saw + (pulse - saw) * (float)(w - 2) * .1f;
}
/* one oscillator's band-limited cycles into table k: its wave, the pulse width or table position, the position's
 * interpolation, its virtual sync, its start (turns) */
static void make_osc(int k, int wave, int index, int interp, int sync, float shift)
{
    const float ratio = 1.0f + (float)sync * (1.0f / 16.0f);
    int16_t *out = tab[k];
    int i, h, l;
    float pk = 0.0f;
    if (wave > 29)
        wave = 29;
    if (wave >= 14) {                            /* the wavetable's harmonics at its position */
        float pos = (float)index * (8.0f / 127.0f), f;
        int lo;
        if (interp <= 63)
            pos = fm_floorf(pos + .5f);
        lo = (int)pos;
        f = pos - (float)lo;
        memset(hr, 0, sizeof hr);
        memset(hi, 0, sizeof hi);
        for (i = 0; i < 2 && lo + i <= 8; i++) {
            const int at = CT_HARM_AT[(wave - 14) * 9 + lo + i].at, n = CT_HARM_AT[(wave - 14) * 9 + lo + i].n;
            const float g = (i ? f : 1.0f - f) * .001f;
            for (h = 0; h < n && h < 96; h++) {
                hr[h + 1] += g * (float)CT_HARM[at + h];
                hi[h + 1] += g * (float)CT_HARM[at + h + n];
            }
        }
    }
    if (wave < 14 || sync) {                     /* a cycle of it (synced), then its harmonics */
        if (wave < 14) {
            for (i = 0; i < 1024; i++) {
                cyc[i] = wave_at(wave, sync ? fm_floorf(frac((float)i * (1.0f / 1024.0f) * ratio) * 1024.0f) * (1.0f / 1024.0f)
                                            : (float)i * (1.0f / 1024.0f), (float)index * (1.0f / 127.0f));
                pk = fm_maxf(pk, fm_fabsf(cyc[i]));
            }
        } else {
            memset(cyc, 0, sizeof cyc);
            for (h = 1; h <= 96; h++) {
                const float c = fm_cosf(FM_TWO_PI * (float)h * (1.0f / 1024.0f)), s = fm_sin_turns((float)h * (1.0f / 1024.0f));
                float x = hr[h], y = hi[h], t;
                if (x == 0.0f && y == 0.0f)
                    continue;
                for (i = 0; i < 1024; i++) {     /* (x, y: the harmonic turned a sample on each time) */
                    cyc[i] += x;
                    t = x * c - y * s;
                    y = y * c + x * s;
                    x = t;
                }
            }
        }
        for (h = 1; h <= 96; h++) {
            const float c = fm_cosf(FM_TWO_PI * (float)h * (1.0f / 1024.0f)), s = fm_sin_turns((float)h * (1.0f / 1024.0f));
            float x = 1.0f, y = 0.0f, re = 0.0f, im = 0.0f, t;
            for (i = 0; i < 1024; i++) {
                const float v = wave < 14 || !sync ? cyc[i] : cyc[(int)(frac((float)i * (1.0f / 1024.0f) * ratio) * 1024.0f)];
                re += v * x;
                im += v * y;
                t = x * c + y * s;
                y = y * c - x * s;
                x = t;
            }
            t = 1.0f / (512.0f * (wave < 14 && sync && pk > 0.0f ? pk : 1.0f));
            hr[h] = re * t;
            hi[h] = im * t;
        }
    }
    if (shift != 0.0f)
        for (h = 1; h <= 96; h++) {
            const float c = fm_cosf(FM_TWO_PI * frac((float)h * shift)), s = fm_sin_turns((float)h * shift), re = hr[h];
            hr[h] = re * c + hi[h] * s;
            hi[h] = hi[h] * c - re * s;
        }
    pk = 0.0f;
    for (l = 0; l < NLEV; l++) {
        const int n = LEV_N[l];
        memset(cyc, 0, (size_t)n * sizeof *cyc);
        for (h = 1; h <= LEV_H[l]; h++) {
            const float turn = (float)h / (float)n, c = fm_cosf(FM_TWO_PI * turn), s = fm_sin_turns(turn);
            float x = hr[h], y = hi[h], t;
            for (i = 0; i < n; i++) {
                cyc[i] += x;
                t = x * c - y * s;
                y = y * c + x * s;
                x = t;
            }
        }
        if (l == 0) {
            for (i = 0; i < n; i++)
                pk = fm_maxf(pk, fm_fabsf(cyc[i]));
            pk = pk * 1.15f + 1e-3f;
            tab_g[k] = pk * (1.0f / 32767.0f);
        }
        for (i = 0; i < n; i++)
            out[LEV_AT[l] + i] = (int16_t)fm_clampf(cyc[i] * (32767.0f / pk), -32767.0f, 32767.0f);
        out[LEV_AT[l] + n] = out[LEV_AT[l]];
    }
}

/* a measured curve at a type and an amount, over +-4 of a full sine (its ends' slopes easing off past the +-1 measured) */
static void make_shape(shape_t *s, int kind, int type, int amount, float g)
{
    const int row = (kind * 7 + (type > 6 ? 0 : type)) * 4;
    int i, k, lo = 0, hi_ = CT_CURVE_AT[row].level;
    const int16_t *a = 0, *b = CT_CURVE + CT_CURVE_AT[row].at;
    float f, y0, y1, st, sb, pk = 1e-6f;
    for (k = 0; k < 4 && CT_CURVE_AT[row + k].level; k++)
        if (amount >= CT_CURVE_AT[row + k].level) {
            const int last = k == 3 || !CT_CURVE_AT[row + k + 1].level;
            lo = CT_CURVE_AT[row + k].level;
            a = CT_CURVE + CT_CURVE_AT[row + k].at;
            hi_ = last ? lo : CT_CURVE_AT[row + k + 1].level;
            b = last ? a : CT_CURVE + CT_CURVE_AT[row + k + 1].at;
        }
    f = hi_ == lo ? 0.0f : (float)(amount - lo) / (float)(hi_ - lo);
#define Y(i) (u = a ? (float)a[i] * (1.0f / 8192.0f) : (float)(i) * (1.0f / 64.0f) - 1.0f, \
              u + ((float)b[i] * (1.0f / 8192.0f) - u) * f)
    {
        float u;
        y0 = Y(0);
        y1 = Y(128);
        sb = (Y(1) - y0) * 64.0f * 3.0f;
        st = (y1 - Y(127)) * 64.0f * 3.0f;
        for (i = 0; i <= SHAPE_N; i++) {
            const float x = (float)(i - SHAPE_N / 2) * (8.0f / (float)SHAPE_N);
            cyc[i] = x > 1.0f ? y1 + st * fm_tanhf((x - 1.0f) * (1.0f / 3.0f))
                              : x < -1.0f ? y0 - sb * fm_tanhf((-1.0f - x) * (1.0f / 3.0f)) : Y((int)((x + 1.0f) * 64.0f + .5f));
            pk = fm_maxf(pk, fm_fabsf(cyc[i]));
        }
    }
#undef Y
    if (type == 5 && !kind) {
        /* the drive's bit reducer: stairs, not a blend of two settings' stairs. A step's width grows with the amount and its height
           lags behind (this fits the four settings measured), and it clips at full scale first: AcidWave's hot saw at 103 comes
           out of the Circuit as a square */
        const float w = (float)amount * .01024f, h = w * (1.0f - .00255f * (float)amount);
        pk = 1e-6f;
        for (i = 0; i <= SHAPE_N; i++) {
            const float x = (float)(i - SHAPE_N / 2) * (8.0f / (float)SHAPE_N);
            cyc[i] = i == SHAPE_N / 2 ? 0.0f : ((float)(int)(fm_minf(fm_fabsf(x), 1.0f) / w) + .5f) * (x < 0.0f ? -h : h);
            pk = fm_maxf(pk, fm_fabsf(cyc[i]));
        }
    }
    for (i = 0; i <= SHAPE_N; i++)
        s->c[i] = (int16_t)(cyc[i] * (32767.0f / pk));
    s->g = g * pk * (1.0f / 32767.0f);
}
static inline float shape(const int16_t *c, float x)      /* x in full sines */
{
    int i;
    x = fm_clampf(x * ((float)SHAPE_N / 8.0f) + (float)(SHAPE_N / 2), 0.0f, (float)SHAPE_N - .01f);
    i = (int)x;
    return (float)c[i] + (float)(c[i + 1] - c[i]) * (x - (float)i);
}

enum { EQ_LOW, EQ_PEAK, EQ_HIGH };
static void make_eq(float *o, int type, float hz, float gain, float q)
{
    const float a = db(gain * .5f), w = FM_TWO_PI * hz * DT, c = fm_cosf(w), s = fm_sinf(w);
    float b0, b1, b2, a0, a1, a2;
    if (type == EQ_PEAK) {
        const float al = s / (2.0f * q);
        b0 = 1.0f + al * a;
        b1 = a1 = -2.0f * c;
        b2 = 1.0f - al * a;
        a0 = 1.0f + al / a;
        a2 = 1.0f - al / a;
    } else {
        const float m = type == EQ_HIGH ? -c : c, sg = type == EQ_HIGH ? -2.0f : 2.0f,
                    r = 2.0f * fm_sqrtf(a) * s * .70710678f, p = a + 1.0f, n = a - 1.0f;
        b0 = a * (p - n * m + r);
        b1 = sg * a * (n - p * m);
        b2 = a * (p - n * m - r);
        a0 = p + n * m + r;
        a1 = -sg * (n + p * m);
        a2 = p + n * m - r;
    }
    o[0] = b0 / a0;
    o[1] = b1 / a0;
    o[2] = b2 / a0;
    o[3] = a1 / a0;
    o[4] = a2 / a0;
}

/* the macro knobs: what each row gives at its knob's position, added to the byte it moves */
static void add_macros(uint8_t *b, const uint8_t *src)
{
    float add[CT_MACRO(0) - 32];
    int k, r, i;
    memset(add, 0, sizeof add);
    memcpy(b, src, CT_MACRO(0));
    for (k = 0; k < 8; k++)
        for (r = 0; r < 4; r++) {
            const uint8_t *w = src + CT_MACRO(k) + 1 + 4 * r;
            int at;
            if (!w[0] || w[3] == 64 || w[2] <= w[1] || w[0] > 70)
                continue;
            at = w[0] <= 50 ? MACRO_TO[w[0]] : 124 + 4 * (w[0] - 51) + 2;
            add[at - 32] += fm_clampf((float)(src[CT_MACRO(k)] - w[1]) / (float)(w[2] - w[1]), 0.0f, 1.0f) *
                            (float)((w[3] - 64) * 2);
        }
    for (i = 32; i < CT_MACRO(0); i++)
        if (add[i - 32] != 0.0f) {
            const int post = i == 58 || i == 59, slew = i == 90 || i == 98;
            b[i] = (uint8_t)fm_clampf(fm_floorf((float)b[i] + add[i - 32] + .5f), post ? 52.0f : 0.0f,
                                      post ? 82.0f : slew ? 35.0f : 127.0f);
        }
}
float circuit_sync_beats(int v) { return SYNC_BEATS[v > 0 && v < 36 ? v : 0]; }
static float sync_hz(int v, float bpm) { return v && v < 36 ? bpm * (1.0f / 60.0f) / SYNC_BEATS[v] : 0.0f; }

/* everything but the oscillators' tables, and the curves that changed: from the resolved bytes */
static void make_set(set_t *p, const set_t *was, const uint8_t *b, float bpm)
{
    int i, two;
    float x;
    uint32_t key;
    p->routing = b[60] > 2 ? 0 : b[60];
    for (i = 0; i < 2; i++) {
        const uint8_t *o = b + 36 + 9 * i;
        const float dens = (float)o[4] * (1.0f / 127.0f), spread = (float)o[5] * (45.0f / 127.0f);
        p->semi[i] = fm_exp2f(((float)(o[6] - 64) + (float)(o[7] - 64) * .01f) * (1.0f / 12.0f));
        p->spread[i] = 1.0f;
        p->dens[i] = dens;
        p->osc_g[i] = 1.0f - .32f * dens;
        if (o[4] && spread > .5f) {              /* (two copies beside it) */
            p->spread[i] = fm_exp2f(spread * (1.0f / 1200.0f));
            p->osc_g[i] = fm_rsqrtf(1.0f + 2.0f * dens * dens);
        }
    }
    p->level[0] = (float)b[54] * (.5f / 127.0f);
    p->level[1] = (float)b[55] * (.5f / 127.0f);
    p->level[2] = (float)b[57] * (.46f / 127.0f);
    p->level[3] = (float)b[56] * (.384f / 127.0f);
    p->pre = db((float)(b[58] - 64));
    key = b[61] ? 1u << 31 | (uint32_t)b[62] << 8 | b[61] : 0u;
    if (key && key == was->drive.key)
        p->drive = was->drive;
    else if (key)
        make_shape(&p->drive, 0, b[62], b[61], .5f);
    p->drive.key = key;
    key = b[100] ? 1u << 31 | (uint32_t)b[117] << 16 | (uint32_t)b[116] << 8 | b[100] : 0u;
    if (key && key == was->dist.key)
        p->dist = was->dist;
    else if (key)
        make_shape(&p->dist, 1, b[116], b[100], .175f * db(AT(DIST_DB, (float)b[117]) * fm_minf((float)b[100] * (1.0f / 96.0f), 1.0f)));
    p->dist.key = key;

    p->type = b[63] > 5 ? 0 : b[63];             /* low 12, low 24, band 6, band 12, high 12, high 24 */
    two = p->type & 1;
    p->stages = (uint8_t)(1 + two);
    p->q = two ? AT_LOG(Q24, (float)b[66]) : AT_LOG(Q12, (float)b[66]);
    x = AT(Q_HIGH, fm_exp2f(cut_oct((float)b[64], 0))) * (p->type >= 4 ? .4f : p->type >= 2 ? .3f : 1.0f);
    p->q = .74f + (p->q - .74f) * db(AT(Q_NORM, (float)b[67]) + x);
    if (p->type == 5)
        p->q = fm_minf(p->q, Q_HP24);
    x = AT(RES_DB, (float)b[66]);
    if (p->type == 1)
        x += AT(RES_24, (float)b[66]);
    else if (p->type == 3)
        x += AT(RES_BP, (float)b[66]) + AT(CUT_BP, (float)b[64]);
    p->fgain = db(x);
    if (p->type == 2 || p->type == 3)
        p->fgain *= two ? p->q * p->q : p->q;
    p->cut = (float)b[64];
    p->track = (float)b[65] * (1.0f / 127.0f);
    for (i = 0; i < 3; i++) {
        const uint8_t *e = b + 69 + 5 * i;
        p->env_a[i] = 1.0f / fm_maxf(.0015f, .208f * fm_exp2f((float)(e[1] - 64) * (3.32192809f / 31.5f)));
        p->env_d[i] = 1.0f / fm_maxf(.003f, .0644928f * fm_exp2f((float)(e[2] - 64) * (3.32192809f / 31.5f)));
        p->env_r[i] = 1.0f / fm_maxf(.003f, .0644928f * fm_exp2f((float)(e[4] - 64) * (3.32192809f / 31.5f)));
        p->env_dk[i] = fm_expf(-(float)CT_STEP_N * DT * p->env_d[i]);
        p->env_rk[i] = fm_expf(-(float)CT_STEP_N * DT * p->env_r[i]);
        p->env_s[i] = (float)e[3] * (1.0f / 127.0f);
        if (!i)
            p->env_s[i] *= p->env_s[i];
    }
    p->env_v[0] = b[69];
    p->env_v[1] = b[74];
    p->env3_delay = delay_s(b[79]);
    p->env2 = reach((float)(b[68] - 64));
    for (i = 0; i < 2; i++) {
        const uint8_t *l = b + 84 + 8 * i;
        const float hz = sync_hz(l[6], bpm);
        p->lfo_wave[i] = l[0] > 37 ? 0 : l[0];
        p->lfo_hz[i] = hz > 0.0f ? hz : 3.39f * fm_exp2f((float)(l[5] - 64) * (1.0f / 12.0f));
        p->lfo_ph0[i] = (float)l[1] * (1.0f / 120.0f);
        p->lfo_delay[i] = delay_s(l[3]);
        p->lfo_lag[i] = l[2] ? 1.0f / AT(SLEW_S, (float)l[2]) : 0.0f;
        p->lfo_mode[i] = l[7];
    }
    p->glide = b[33] ? 1.0f / (.1076f * fm_exp2f((float)(b[33] - 100) * (1.0f / 10.9f))) : 0.0f;
    p->glide_k = fm_expf(-(float)CT_STEP_N * DT * p->glide);
    p->pre_glide = b[33] ? (float)(b[34] - 64) : 0.0f;
    p->nroute = 0;
    for (i = 0; i < 20; i++) {
        const uint8_t *m = b + 124 + 4 * i;
        const float d = (float)(m[2] - 64);
        route_t *q = &p->route[p->nroute];
        if (m[2] == 64)
            continue;
        switch (m[3]) {
        case 0: case 1: case 2: q->scale = (d * d * d * (1.0f / 2048.0f) + d * .005f) * (1.0f / 12.0f); break;   /* pitch, octaves */
        case 7: case 8: case 10: q->scale = d * (1.0f / 128.0f); break;                          /* osc 1, osc 2, ring */
        case 9: q->scale = d * (.4f / 64.0f); break;                                              /* noise */
        case 12: q->scale = d; break;                                                              /* cutoff */
        case 13: q->scale = d * (12.0f / 64.0f); break;                                           /* resonance */
        default: continue;
        }
        q->src[0] = m[0];
        q->src[1] = m[1];
        q->dst = m[3];
        p->nroute++;
    }
    p->eq_on = (uint8_t)((b[106] != 64) | (b[108] != 64) << 1 | (b[110] != 64) << 2);
    make_eq(p->eq[0], EQ_LOW, AT(BASS_HZ, (float)b[105]), AT(BASS_DB, (float)b[106]), 0.0f);
    make_eq(p->eq[1], EQ_PEAK, AT(MID_HZ, (float)b[107]), AT(MID_DB, (float)b[108]), 1.4f);
    make_eq(p->eq[2], EQ_HIGH, AT(TREBLE_HZ, (float)b[109]), AT(TREBLE_DB, (float)b[110]), 0.0f);
    p->post = db((float)((b[59] > 76 ? 76 : b[59]) - 64)) * .8f;
    p->fx = b[102] ? (b[118] == 1 ? 1 : 2) : 0;
    x = sync_hz(b[120], bpm);
    if (p->fx == 1) {
        const float swing = b[122] ? .06825f * (float)b[122] + .6f : 0.0f;
        p->wet = fm_powf((float)b[102] * (1.0f / 127.0f), .82f);
        p->rate = x > 0.0f ? x : fm_maxf(.02f, .000317f * (float)(b[119] * b[119]));
        p->mean = fm_maxf(AT(CHORUS_MS, (float)b[123]), swing + .3f) * (SR * .001f);
        p->swing = swing * (SR * .001f);
        p->feed = fm_clampf((float)(b[121] - 64) * (1.0f / 64.0f), -1.0f, 1.0f) * .85f;
    } else {
        const float depth = (float)b[122] * (1.0f / 128.0f);
        p->wet = (float)b[102] * (1.0f / 128.0f);
        p->rate = x > 0.0f ? x : .0003177f * (float)(b[119] * b[119]);
        p->swing = .5f * depth;
        p->mean = (1.0f - depth) * (.526f / 63.5f) * (float)(b[123] - 64);
        p->feed = (float)(b[121] - 64) * (.9f / 64.0f);
    }
    p->rate = fm_minf(p->rate, 40.0f);
}

static int same(const uint8_t *a, const uint8_t *b, int n)
{
    while (n && *a == *b)
        a++, b++, n--;
    return !n;
}
int circuit_make(int trk, const uint8_t *patch, float bpm)
{
    static uint8_t was[CT_NTRK][CT_PATCH];
    static float was_bpm[CT_NTRK];
    uint8_t b[CT_MACRO(0)], use[2];
    track_t *t = &trk_c[trk];
    set_t *p, *live;
    int i, k;
    if (t->pend)
        return 1;                                /* (the render has not taken the last one yet) */
    live = &t->set[t->live];
    p = &t->set[t->live ^ 1];
    if (live->ok && was_bpm[trk] == bpm && same(was[trk], patch, CT_PATCH))
        return 0;
    add_macros(b, patch);
    for (i = 0; i < 2; i++) {                    /* its oscillators' cycles: any table has them, or one more made */
        const uint8_t *o = b + 36 + 9 * i;
        const int indexed = o[0] >= 3 && o[0] != 13;
        const uint32_t key = 1u << 31 | (uint32_t)i << 29 | (uint32_t)(o[0] & 31u) << 21 | (uint32_t)(indexed ? o[2] : 64) << 14 |
                             (uint32_t)(indexed && o[0] >= 14 ? o[1] > 63 : 0) << 7 | (o[3] & 127u);
        for (k = 0; k < NTAB && tab_key[k] != key; k++)
            ;
        if (k == NTAB) {
            for (k = 0; k < NTAB; k++) {         /* (one no track's sets play, nor this set's first) */
                int busy = i && use[0] == k;
                for (int j = 0; j < CT_NTRK; j++) {
                    const track_t *u = &trk_c[j];
                    const set_t *l = &u->set[u->live], *n = &u->set[u->live ^ 1];
                    busy |= l->ok && (l->osc[0] == k || l->osc[1] == k);
                    busy |= u->pend && (n->osc[0] == k || n->osc[1] == k);
                }
                if (!busy)
                    break;
            }
            if (k == NTAB)
                break;
            tab_key[k] = 0;
            make_osc(k, o[0], indexed ? o[2] : 64, o[1], o[3], i ? .25f : 0.0f);
            tab_key[k] = key;
        }
        use[i] = (uint8_t)k;
    }
    if (i < 2) {                                 /* (no table free for the second yet: the first now, the second next) */
        if (!i)
            return 1;
        use[1] = live->ok ? live->osc[1] : use[0];
    }
    make_set(p, live, b, bpm);
    for (k = 0; k < 2; k++) {
        p->osc[k] = use[k];
        p->osc_g[k] *= tab_g[use[k]];
    }
    p->ok = 1;
    if (i == 2) {
        memcpy(was[trk], patch, CT_PATCH);
        was_bpm[trk] = bpm;
    }
    __atomic_signal_fence(__ATOMIC_SEQ_CST);     /* (the render interrupts: the set whole before its flag) */
    t->pend = 1;
    return i < 2;
}

static const int8_t LFO_RAND[64] = {
    -5, -19, 79, -25, 96, -65, 109, -23, 77, 113, 121, 78, 15, -40, -17, -113,
    -37, 7, 15, -53, -46, 38, -117, 70, -28, -82, -35, 50, -18, 59, -123, 6,
    -74, 70, 48, -24, -83, 82, -113, -56, -104, 95, 90, 41, -119, -53, -47, -50,
    -63, -46, -73, -74, 109, 105, 123, 41, 94, 45, 73, -65, 14, 118, -19, -108};
static float lfo_value(int w, float ph)          /* ph in cycles */
{
    const float f = frac(ph);
    switch (w) {
    case 0: return fm_sin_turns(f);
    case 1: return 1.0f - 4.0f * fm_fabsf(frac(f + .25f) - .5f);
    case 2: return 1.0f - 2.0f * f;
    case 3: return f < .5f ? 1.0f : -1.0f;
    case 4: return (float)LFO_RAND[(int)ph & 63] * (1.0f / 127.0f);
    case 5: return LFO_RAND[(int)ph & 63] >= 0 ? 1.0f : -1.0f;
    case 6: return fm_expf(f * (-1.0f / .15f)) - 1.0f;
    default: return (float)CT_STEP[CT_STEP_AT[w - 7].at + (int)(f * (float)CT_STEP_AT[w - 7].n)] * (1.0f / 12.0f) - 1.0f;
    }
}

static float lag(float y, float x, float k) { return x + (y - x) * fm_expf(-k); }   /* y follows x for k of its time constants */

void circuit_prepare(uint32_t n)
{
    for (int k = 0; k < CT_NTRK; k++) {
        track_t *t = &trk_c[k];
        const set_t *p;
        if (t->pend) {
            t->live ^= 1;
            t->pend = 0;
        }
        p = &t->set[t->live];
        if (!p->ok)
            continue;
        t->new_lfo++;
        for (int i = 0; i < 2; i++) {
            t->lfo[i] += p->lfo_hz[i] * (float)n * DT;
            if (t->lfo[i] >= 6400.0f)            /* (whole cycles, and whole rounds of the random waves' 64) */
                t->lfo[i] -= 6400.0f;
            if (p->lfo_lag[i] > 0.0f)
                t->lagged[i] = lag(t->lagged[i], lfo_value(p->lfo_wave[i], t->lfo[i]), p->lfo_lag[i] * (float)n * DT);
        }
    }
}

/* ------------------------------------------------------------- the voices --- */
typedef struct {
    uint8_t trk, new_lfo, stage[3];              /* stage: 0 attack, 1 decay */
    uint8_t first, lev[2];                       /* lev: each oscillator's set of cycles */
    float note, vel, t, ev[2];                   /* ev: the two envelopes' levels by the velocity */
    float pitch, hz, cut, g;                     /* its frequency, its filter's: what they were made from, and they */
    float glide;                                 /* semitones a glide still has to go, GLIDE_PAST with them; below 0 from under */
    float env[3], lfo[2], lagged[2];
    uint32_t ph[2][3], inc[2][3];
    float amp, amp_d, mix[4], mix_d[4], co[3], co_d[3], k;   /* at this sample, and their moves a sample */
    float s1[2], s2[2];
    uint32_t rng;
    float nz;
} cv_t;
static cv_t cvs[NVOICE];

float circuit_lfo(int w, float ph) { return lfo_value(w, ph); }
void circuit_start(int vi, int trk, int note, int vel, float from)
{
    cv_t *v = &cvs[vi];
    const uint32_t r = v->rng ? v->rng : 0x1234567u;
    const set_t *p = &trk_c[trk].set[trk_c[trk].live];
    memset(v, 0, sizeof *v);
    v->rng = r * 69069u + 1u;
    v->trk = (uint8_t)trk;
    v->first = 1;
    v->pitch = v->cut = -1e9f;                   /* (made at its first step) */
    v->note = (float)note;
    v->vel = (float)vel * (1.0f / 127.0f);
    if (from < 0.0f && p->pre_glide != 0.0f)
        from = v->note + p->pre_glide;
    if (from >= 0.0f && p->glide > 0.0f && from != v->note) {
        v->glide = from - v->note;
        v->glide += v->glide < 0.0f ? -GLIDE_PAST : GLIDE_PAST;
    }
}

#ifdef PLAT_HOST
int circuit_gliding(int vi) { return cvs[vi].glide != 0.0f; }
#endif

float circuit_step(int vi, float pitch, const circuit_ctl_t *c, int n)
{
    cv_t *v = &cvs[vi];
    track_t *t = &trk_c[v->trk];
    const set_t *p = &t->set[t->live];
    const float dt = (float)n * DT, per = 1.0f / (float)n;
    float e[3], l[2], oct[2] = {0.0f, 0.0f}, cut = 0.0f, mix[4], dq = 0.0f, amp, g, k, hz, to[3];
    int i, j;
    if (!p->ok)
        return 0.0f;                             /* (its patch is not ready: silent, waiting) */
    v->t += dt;
    if (c->choke || c->rel) {
        for (i = 0; i < 3; i++)
            v->env[i] *= c->choke ? fm_expf(-dt * (1.0f / .006f)) : n == CT_STEP_N ? p->env_rk[i] : fm_expf(-dt * p->env_r[i]);
        if (v->env[0] < (c->choke ? 1e-3f : 1e-4f))
            return -1.0f;
    } else
        for (i = 0; i < 3; i++) {
            if (i == 2 && v->t < p->env3_delay)
                continue;
            if (!v->stage[i]) {
                v->env[i] += dt * p->env_a[i];
                if (v->env[i] >= 1.0f)
                    v->env[i] = 1.0f, v->stage[i] = 1;
            } else
                v->env[i] = fm_flush(p->env_s[i] + (v->env[i] - p->env_s[i]) *
                                     (n == CT_STEP_N ? p->env_dk[i] : fm_expf(-dt * p->env_d[i])));
        }
    if (v->new_lfo != t->new_lfo) {              /* (the free LFOs: the track's, from each stretch's start) */
        v->new_lfo = t->new_lfo;
        for (i = 0; i < 2; i++)
            if (!(p->lfo_mode[i] & 2))
                v->lfo[i] = t->lfo[i], v->lagged[i] = t->lagged[i];
    }
    for (i = 0; i < 2; i++) {
        float ph = v->lfo[i];
        v->lfo[i] += p->lfo_hz[i] * dt;
        if (p->lfo_mode[i] & 2) {                /* (its own, from the note; one shot) */
            ph += p->lfo_ph0[i] * (p->lfo_wave[i] == 4 || p->lfo_wave[i] == 5 ? 64.0f : 1.0f);
            if ((p->lfo_mode[i] & 1) && v->lfo[i] >= 1.0f)
                ph = v->lfo[i] = 1.0f;
        }
        l[i] = lfo_value(p->lfo_wave[i], ph);
        if (p->lfo_lag[i] > 0.0f)
            l[i] = v->lagged[i] = lag(v->lagged[i], l[i], p->lfo_lag[i] * dt);
    }
    if (v->first) {
        v->ev[0] = env_vel(p->env_v[0], v->vel);
        v->ev[1] = env_vel(p->env_v[1], v->vel);
    }
    e[0] = v->env[0] * v->ev[0];
    e[1] = v->env[1] * v->ev[1];
    e[2] = v->env[2];
    amp = e[0] * .5f * c->gain;
    for (i = 0; i < 4; i++)
        mix[i] = p->level[i];
    {   /* the filter's corner: the knob and the keyboard's share, then what moves it, each its reach from there */
        const float at = p->cut + c->cut + (v->note - 60.0f) * p->track, base = cut_oct(at, p->type);
        if (p->env2 != 0.0f)
            cut += (cut_oct(at + p->env2 * v->ev[1], p->type) - base) * v->env[1];
        for (i = 0; i < p->nroute; i++) {        /* the mod matrix */
            const route_t *q = &p->route[i];
            float x = 1.0f, by = 1.0f;           /* what moves; what stays for the note */
            int moves = 0;
            for (j = 0; j < 2; j++)
                switch (q->src[j]) {
                case 4: by *= v->vel * v->vel; break;
                case 5: by *= (v->note - 60.0f) * (1.0f / 64.0f); break;
                case 6: case 7: case 8: case 9: {   /* the LFOs: up only, up and down */
                    const int w = q->src[j] >= 8, fade = p->lfo_mode[w] >> 4 & 3;
                    float y = l[w] * .5f + (q->src[j] & 1 ? 0.0f : .5f);
                    if (p->lfo_delay[w] > .01f) {
                        float a = fm_minf(v->t / p->lfo_delay[w], 1.0f);
                        if (fade >= 2)
                            a = a >= 1.0f ? 1.0f : 0.0f;
                        y *= fade & 1 ? 1.0f - a : a;
                    }
                    x *= y;
                    moves = 1;
                    break;
                }
                case 10: x *= e[0]; moves = 1; break;
                case 11: x *= e[1]; moves = 1; break;
                case 12: x *= e[2]; moves = 1; break;
                }
            if (q->dst == 12) {
                cut += (cut_oct(at + reach(q->scale), p->type) - base) * by * x;
                continue;
            }
            x *= by * q->scale;
            switch (q->dst) {
            case 0: oct[0] += x; oct[1] += x; break;
            case 1: oct[0] += x; break;
            case 2: oct[1] += x; break;
            case 13: dq += x; break;
            case 7: case 8: case 9:
                mix[q->dst - 7] += moves ? x : fm_maxf(x, -p->level[q->dst - 7]);
                break;
            case 10: mix[3] += moves ? x : fm_maxf(x, -p->level[3]); break;
            }
        }
        cut += base;
    }
    if (cut != v->cut) {                         /* (a held note's stands) */
        v->cut = cut;
        v->g = fm_tanf(FM_PI * DT * fm_clampf(fm_exp2f(cut), 10.0f, SR * .49f));
    }
    g = v->g;
    k = p->type == 2 || p->type == 3 ? 1.0f / fm_maxf(p->q + dq, .1f) : 1.0f / (p->q * (dq != 0.0f ? db(dq) : 1.0f));
    to[0] = 1.0f / (1.0f + g * (g + k));
    to[1] = g * to[0];
    to[2] = g * to[1];
    if (v->first) {                              /* (a new note: at its values at once, but its level) */
        for (i = 0; i < 4; i++)
            v->mix[i] = mix[i];
        for (i = 0; i < 3; i++)
            v->co[i] = to[i];
        v->first = 0;
    }
    v->k = k;
    v->amp_d = (amp - v->amp) * per;
    for (i = 0; i < 4; i++)
        v->mix_d[i] = (mix[i] - v->mix[i]) * per;
    for (i = 0; i < 3; i++)
        v->co_d[i] = (to[i] - v->co[i]) * per;
    for (i = 0; i < 2; i++) {                    /* (what has ended ends: no denormal numbers) */
        v->s1[i] = fm_flush(v->s1[i]);
        v->s2[i] = fm_flush(v->s2[i]);
    }
    pitch += c->cents * .01f;
    if (pitch != v->pitch) {
        v->pitch = pitch;
        v->hz = 440.0f * fm_exp2f((pitch - 69.0f) * (1.0f / 12.0f));
    }
    hz = v->hz;
    if (v->glide != 0.0f) {
        v->glide *= n == CT_STEP_N ? p->glide_k : fm_expf(-dt * p->glide);
        if (fm_fabsf(v->glide) <= GLIDE_PAST)    /* there */
            v->glide = 0.0f;
        else
            hz *= fm_exp2f((v->glide < 0.0f ? v->glide + GLIDE_PAST : v->glide - GLIDE_PAST) * (1.0f / 12.0f));
    }
    for (i = 0; i < 2; i++) {
        const float f = hz * p->semi[i] * (oct[i] != 0.0f ? fm_exp2f(oct[i]) : 1.0f), up = f * (4294967296.0f * DT);
        for (j = 0; j < NLEV - 1 && (float)LEV_H[j] * f > TOP_HZ; j++)
            ;
        v->lev[i] = (uint8_t)j;
        v->inc[i][0] = (uint32_t)fm_minf(up, 2147483000.0f);
        if (p->spread[i] != 1.0f) {
            v->inc[i][1] = (uint32_t)fm_minf(up * p->spread[i], 2147483000.0f);
            v->inc[i][2] = (uint32_t)fm_minf(up / p->spread[i], 2147483000.0f);
        }
    }
    return v->env[0];
}

/* m samples of oscillator o into x, or its phases alone moved on (x 0: not heard) */
static void osc_run(const set_t *p, cv_t *v, int o, float *x, int m)
{
    const int16_t *c = tab[p->osc[o]] + LEV_AT[v->lev[o]];
    const int sh = __builtin_clz(LEV_N[v->lev[o]]) + 1, fr = sh - 14;   /* (between two samples: 14 bits of the phase) */
    const int two = p->spread[o] != 1.0f;
    const uint32_t i0 = v->inc[o][0], i1 = v->inc[o][1], i2 = v->inc[o][2];
    uint32_t a = v->ph[o][0], b = v->ph[o][1], d = v->ph[o][2];
    int i;
#define CYCLE(ph) (at = (ph) >> sh, y = c[at], y + ((c[at + 1] - y) * (int32_t)((ph) >> fr & 0x3FFFu) >> 14))
    if (x) {
        const float g = p->osc_g[o], g2 = g * p->dens[o];
        uint32_t at;
        int32_t y;
        for (i = 0; i < m; i++, a += i0)
            x[i] = g * (float)CYCLE(a);
        if (two)
            for (i = 0; i < m; i++, b += i1, d += i2) {
                const int32_t u = CYCLE(b);
                x[i] += g2 * (float)(u + CYCLE(d));
            }
    } else {
        a += i0 * (uint32_t)m;
        if (two) {
            b += i1 * (uint32_t)m;
            d += i2 * (uint32_t)m;
        }
    }
#undef CYCLE
    v->ph[o][0] = a;
    v->ph[o][1] = b;
    v->ph[o][2] = d;
}

float circuit_run(int vi, float *out, int m)
{
    cv_t *v = &cvs[vi];
    const track_t *t = &trk_c[v->trk];
    const set_t *p = &t->set[t->live];
    float x1[CT_STEP_N], x2[CT_STEP_N], buf[CT_STEP_N], by[CT_STEP_N], a, d, peak = 0.0f;
    int i, st, ring, on1, on2;
    if (!p->ok)
        return 0.0f;
    if (v->amp < 1e-6f && v->amp_d < 1e-9f && v->amp_d > -1e-9f) {   /* (held, but its envelope is down: silent) */
        osc_run(p, v, 0, 0, m);
        osc_run(p, v, 1, 0, m);
        for (i = 0; i < 4; i++)
            v->mix[i] += v->mix_d[i] * (float)m;
        for (i = 0; i < 3; i++)
            v->co[i] += v->co_d[i] * (float)m;
        v->amp += v->amp_d * (float)m;
        return 0.0f;
    }
#define RAMP(j) (a = v->mix[j], d = v->mix_d[j], v->mix[j] = a + d * (float)m)
#define USED(j) (fm_fabsf(v->mix[j]) > 1e-4f || fm_fabsf(v->mix_d[j]) > 1e-7f)
    ring = USED(3);
    on1 = USED(0) || ring;
    on2 = USED(1) || ring;
    osc_run(p, v, 0, on1 ? x1 : 0, m);
    osc_run(p, v, 1, on2 ? x2 : 0, m);
    RAMP(0);
    if (!on1)
        for (i = 0; i < m; i++)
            by[i] = buf[i] = 0.0f;
    else if (p->routing)                              /* osc 1 past the filter (2: osc 2 too) */
        for (i = 0; i < m; i++, a += d)
            by[i] = x1[i] * a, buf[i] = 0.0f;
    else
        for (i = 0; i < m; i++, a += d)
            buf[i] = x1[i] * a;
    RAMP(1);
    if (on2) {
        float *to = p->routing == 2 ? by : buf;
        for (i = 0; i < m; i++, a += d)
            to[i] += x2[i] * a;
    }
    if (USED(2)) {
        uint32_t r = v->rng;
        float z = v->nz;
        RAMP(2);
        for (i = 0; i < m; i++, a += d) {
            r ^= r << 13;
            r ^= r >> 17;
            r ^= r << 5;
            z = .55f * (float)(int32_t)r * (1.0f / 2147483648.0f) + .45f * z;
            buf[i] += z * a * 1.32f;
        }
        v->rng = r;
        v->nz = z;
    } else
        RAMP(2);
    if (ring) {
        RAMP(3);
        for (i = 0; i < m; i++, a += d)
            buf[i] += x1[i] * x2[i] * a;
    } else
        RAMP(3);
#undef RAMP
#undef USED
    if (p->drive.key)
        for (i = 0; i < m; i++)
            buf[i] = p->drive.g * shape(p->drive.c, buf[i] * p->pre * 2.0f);
    else
        for (i = 0; i < m; i++)
            buf[i] *= p->pre;
    {   /* the filter: one or two of the same stage (a TPT state-variable filter), its coefficients gliding */
        const int kind = p->type >> 1;           /* low, band, high */
        const float m0 = kind == 2 ? 1.0f : 0.0f, m1 = kind == 0 ? 0.0f : kind == 1 ? v->k : -v->k,
                    m2 = kind == 0 ? 1.0f : kind == 1 ? 0.0f : -1.0f;
        const float d1 = v->co_d[0], d2 = v->co_d[1], d3 = v->co_d[2];
        for (st = 0; st < p->stages; st++) {
            float s1 = v->s1[st], s2 = v->s2[st], c1 = v->co[0], c2 = v->co[1], c3 = v->co[2];
            if (kind == 0)
                for (i = 0; i < m; i++) {
                    const float u = buf[i] - s2, u1 = c1 * s1 + c2 * u, u2 = s2 + c2 * s1 + c3 * u;
                    c1 += d1;
                    c2 += d2;
                    c3 += d3;
                    s1 = 2.0f * u1 - s1;
                    s2 = 2.0f * u2 - s2;
                    buf[i] = u2;
                }
            else
                for (i = 0; i < m; i++) {
                    const float x = buf[i], u = x - s2, u1 = c1 * s1 + c2 * u, u2 = s2 + c2 * s1 + c3 * u;
                    c1 += d1;
                    c2 += d2;
                    c3 += d3;
                    s1 = 2.0f * u1 - s1;
                    s2 = 2.0f * u2 - s2;
                    buf[i] = m0 * x + m1 * u1 + m2 * u2;
                }
            v->s1[st] = s1;
            v->s2[st] = s2;
        }
        v->co[0] += d1 * (float)m;
        v->co[1] += d2 * (float)m;
        v->co[2] += d3 * (float)m;
    }
    a = v->amp;
    d = v->amp_d;
    for (i = 0; i < m; i++, a += d) {
        const float y = (p->routing ? buf[i] * p->fgain + by[i] : buf[i] * p->fgain) * a;
        out[i] += y;
        peak = fm_maxf(peak, fm_fabsf(y));
    }
    v->amp = fm_maxf(a, 0.0f);
    return peak;
}

/* ---------------------------------------------------- the track's effects --- */
int circuit_chorus(int trk)
{
    const track_t *t = &trk_c[trk];
    return t->set[t->live].ok && t->set[t->live].fx == 1;
}
void circuit_memory(int trk, int16_t *mem)
{
    if (mem)
        memset(mem, 0, CT_CHORUS_NB * EFX_INS_N * sizeof *mem);
    trk_c[trk].mem = mem;
}

#define FX_N 32
/* the chorus: two lines, their taps swinging against each other */
static void chorus(track_t *t, const set_t *p, const float *x, float *l, float *r, int n)
{
    int16_t *a = t->mem, *b = t->mem + EFX_INS_N;
    const float to = frac(t->fx_ph + p->rate * (float)n * DT);
    float s = 1.0f - 4.0f * fm_fabsf(frac(t->fx_ph + .25f) - .5f);
    const float d = (1.0f - 4.0f * fm_fabsf(frac(to + .25f) - .5f) - s) / (float)n;
    uint32_t w = t->w;
    t->fx_ph = to;
#define TAP(q, at) (j = (uint32_t)(at), y = (float)q[(w - j) & (EFX_INS_N - 1)], \
                    (y + ((float)q[(w - j - 1u) & (EFX_INS_N - 1)] - y) * ((at) - (float)j)) * (1.0f / 8192.0f))
    for (int i = 0; i < n; i++, w++) {
        const float at = p->mean + p->swing * s, bt = p->mean - p->swing * s;
        float y;
        uint32_t j;
        const float u = TAP(a, at), v = TAP(b, bt);
        s += d;
        a[w & (EFX_INS_N - 1)] = (int16_t)fm_clampf((x[i] + u * p->feed) * 8192.0f, -32767.0f, 32767.0f);
        b[w & (EFX_INS_N - 1)] = (int16_t)fm_clampf((x[i] + v * p->feed) * 8192.0f, -32767.0f, 32767.0f);
        l[i] = x[i] + u * p->wet;
        r[i] = x[i] + v * p->wet;
    }
#undef TAP
    t->w = w;
}
/* the phaser: six equal all-passes in a row on each side, fed back, and heard a sample late; a triangle sweeps the two
 * sides against each other. Its laws follow recordings of a Circuit Tracks (a saw through 13 settings, noise through 7)
 * to a few hundredths of a dB; how Delay moves the sweep was only heard at Depth 64. */
static float ph_coef(float at) { return .5897f - (1.0196f + .4694f * at) * at; }   /* at -.53..+.53: from 30 Hz up to 14 kHz */
static void phaser(track_t *t, const set_t *p, const float *x, float *l, float *r, int n)
{
    const float to = frac(t->fx_ph + p->rate * (float)n * DT);
    const float s0 = p->swing * (1.0f - 4.0f * fm_fabsf(frac(t->fx_ph + .25f) - .5f));
    const float s1 = p->swing * (1.0f - 4.0f * fm_fabsf(frac(to + .25f) - .5f));
    int i, c, k;
    t->fx_ph = to;
    for (c = 0; c < 2; c++) {
        float *z = t->ap[c], *out = c ? r : l;
        float a = ph_coef(p->mean + (c ? -s0 : s0)), y = z[PH_N];
        const float d = (ph_coef(p->mean + (c ? -s1 : s1)) - a) / (float)n;
        for (k = 0; k < PH_N; k++)
            z[k] = fm_flush(z[k]);
        for (i = 0; i < n; i++, a += d) {
            float u = x[i] + p->feed * y;
            out[i] = x[i] + p->wet * y;
            for (k = 0; k < PH_N; k++) {
                const float v = z[k] - a * u;
                z[k] = u + a * v;
                u = v;
            }
            y = u;
        }
        z[PH_N] = fm_flush(y);
    }
}
void circuit_fx(int trk, float *l, float *r, uint32_t n)
{
    track_t *t = &trk_c[trk];
    const set_t *p = &t->set[t->live];
    float x[FX_N];
    while (n) {
        const int m = n < FX_N ? (int)n : FX_N;
        int i, c, b, two = 0;
        for (i = 0; i < m; i++)
            x[i] = (l[i] + r[i]) * .35f;
        if (p->ok) {
            if (p->dist.key)
                for (i = 0; i < m; i++)
                    x[i] = p->dist.g * shape(p->dist.c, x[i] * (1.0f / .175f));
            if (p->fx == 1 && t->mem) {
                chorus(t, p, x, l, r, m);
                two = 1;
            } else if (p->fx == 2) {
                phaser(t, p, x, l, r, m);
                two = 1;
            } else
                memcpy(l, x, (size_t)m * sizeof *l);
            for (c = 0; c <= two; c++) {
                float *y = c ? r : l;
                for (b = 0; b < 3; b++) {
                    const float *q = p->eq[b];
                    float z0 = fm_flush(t->ez[b][c][0]), z1 = fm_flush(t->ez[b][c][1]);
                    if (p->eq_on >> b & 1)
                        for (i = 0; i < m; i++) {
                            const float u = y[i], o = q[0] * u + z0;
                            z0 = q[1] * u - q[3] * o + z1;
                            z1 = q[2] * u - q[4] * o;
                            y[i] = o;
                        }
                    t->ez[b][c][0] = z0;
                    t->ez[b][c][1] = z1;
                    if (!two) {
                        t->ez[b][1][0] = z0;
                        t->ez[b][1][1] = z1;
                    }
                }
                for (i = 0; i < m; i++)
                    y[i] *= p->post;
            }
        }
        if (!two)
            memcpy(r, l, (size_t)m * sizeof *r);
        l += m;
        r += m;
        n -= (uint32_t)m;
    }
}
