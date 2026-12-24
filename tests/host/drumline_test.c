/* SPDX-License-Identifier: MPL-2.0 */
/* The drumline (dsp/drumline.c) on its own, as MiniTraxFM keeps it: its sample model only (LOOM-8's synthesised
 * models, the 909 and Sophie's voice left out). A kit of sample keys hits, stays finite and bounded, and ends; a key
 * set to a left-out model is silent and its voice ends at once; the play modes (gated stops on release, a choke
 * group cuts the others); the sample model (its rate, pitch, start, reverse, an empty slot silent, a user sample at
 * its own rate, every factory sample at the pitch's ends); the dynamic filter; eleven keys at once stay bounded.
 * Each key's hit is written to build/host/drum_<name>.wav for inspection (nothing here plays audio).
 *   tests/host/drumline_test.sh */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "drumline.h"
#include "synth.h"
#include "fastmath.h"
#include "sample.h"
#include "bank.h"                                 /* a user bank built in RAM */
static float gen_tone(int i) { return (float)(16000 * ((i / 20) & 1 ? 1 : -1)); }   /* a square, 20 samples a half */
#include "instr_count.h"                       /* instr_now, ns_now */

#define SR 44100
#define BLK 64
#define VOL0 76                                       /* DP_VOLUME = 0 dB */
static int bad;
static void check(const char *what, int ok)
{
    printf("%-72s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

static uint8_t par[NTP];
static uint8_t dbuf[DRUMLINE_BYTES] __attribute__((aligned(8)));
static drumline_t *dl = (drumline_t *)dbuf;
static float L[BLK], R[BLK], S1[BLK], S2[BLK];

/* MiniTraxFM's drum kit: every key a sample key (the factory kick, snare, hat, clap in turn), the project's neutral
 * drum envelope: lag 0, attack 0, random 0, length 64 (1x) */
static const uint8_t KEY_SMP[DL_NSOUND] = {0, 1, 2, 2, 3, 0, 1, 3, 2, 1, 0};
static void kit_default(void)
{
    int s, k;
    memset(par, 0, sizeof par);
    for (s = 0; s < DL_NSOUND; s++)
        for (k = 0; k < DP_N; k++)
            par[TP_DRUM(s, k)] = DL_DEFAULT_KIT[s][k];
    par[TP_A] = 0;
    par[TP_D] = 0;
    par[TP_S] = 0;
    par[TP_R] = 64;
    for (s = 0; s < DL_NSOUND; s++) {
        par[TP_DRUM(s, DP_MODEL)] = DM_SAMPLE;
        par[TP_DRUM(s, DP_K1)] = KEY_SMP[s];
        par[TP_DRUM(s, DP_K2)] = 64;                  /* (pitch: its own rate) */
        par[TP_DRUM(s, DP_K3)] = 0;
        par[TP_DRUM(s, DP_K4)] = 0;
        par[TP_DRUM(s, DP_SEND1)] = 64;               /* (each key's own sends: a kit has no track sends) */
        par[TP_DRUM(s, DP_SEND2)] = 32;
        par[TP_DFE(s, DFE_D)] = 127;                  /* (the filter's envelope: as the amp's) */
    }
}

static int nan_seen;
static void render(void)
{
    int i;
    memset(L, 0, sizeof L); memset(R, 0, sizeof R);
    memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
    drumline_render(dl, L, R, S1, S2, BLK);
    for (i = 0; i < BLK; i++)
        if (L[i] != L[i] || R[i] != R[i] || S1[i] != S1[i] || S2[i] != S2[i])
            nan_seen = 1;
}
static float blk_peak(void)
{
    int i;
    float pk = 0.0f;
    for (i = 0; i < BLK; i++)
        pk = fm_maxf(pk, fm_maxf(fm_fabsf(L[i]), fm_fabsf(R[i])));
    return pk;
}

static void wav_open(FILE **f, const char *name)
{
    static const uint8_t hdr[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0,
        0x44,0xAC,0,0,0x88,0x58,1,0,2,0,16,0,'d','a','t','a',0,0,0,0};
    *f = fopen(name, "wb");
    if (*f)
        fwrite(hdr, 1, 44, *f);
}
static void wav_put(FILE *f, const float *l, const float *r, int n)
{
    int i;
    for (i = 0; f && i < n; i++) {
        float v = (l[i] + r[i]) * 0.7071f * 32767.0f;
        int16_t s = (int16_t)fm_clampf(v, -32767.0f, 32767.0f);
        fwrite(&s, 2, 1, f);
    }
}
static void wav_close(FILE *f)
{
    uint32_t len;
    if (!f)
        return;
    len = (uint32_t)ftell(f);
    fseek(f, 4, SEEK_SET);
    { uint32_t v = len - 8; fwrite(&v, 4, 1, f); }
    fseek(f, 40, SEEK_SET);
    { uint32_t v = len - 44; fwrite(&v, 4, 1, f); }
    fclose(f);
}

/* one hit of a key: its peak, the time it falls under -60 dB of the peak, the time it stops, the first
 * sample above -40 dBFS, the RMS of the mono mix (as the WAV) from the start to the -60 dB point */
typedef struct { float peak, t60, tend, t_on, rms; } hit_t;
static hit_t one_hit(int sound, int vel, int pitch, int sg, int lt, FILE *wav)
{
    int b, i, nb = SR * 16 / BLK, last_loud = 0, first = -1;
    float pk = 0.0f;
    double sq = 0.0, sq_loud = 0.0;
    hit_t h;
    drumline_init(dl, par);
    drumline_hit(dl, sound, vel, pitch, sg, lt);
    h.tend = -1.0f;
    for (b = 0; b < nb; b++) {
        render();
        wav_put(wav, L, R, BLK);
        for (i = 0; i < BLK; i++) {
            float a = fm_maxf(fm_fabsf(L[i]), fm_fabsf(R[i])), mono = (L[i] + R[i]) * 0.7071f;
            sq += (double)(mono * mono);
            if (a > pk)
                pk = a;
            if (a > pk * 0.001f) {
                last_loud = b * BLK + i;
                sq_loud = sq;
            }
            if (first < 0 && a > 0.01f)
                first = b * BLK + i;
        }
        if (!drumline_sounding(dl)) {
            h.tend = (float)((b + 1) * BLK) / (float)SR;
            break;
        }
    }
    h.peak = pk;
    h.t60 = (float)last_loud / (float)SR;
    h.t_on = first < 0 ? -1.0f : (float)first / (float)SR;
    h.rms = (float)sqrt(sq_loud / (double)(last_loud + 1));
    return h;
}
static float dbfs(float x) { return 20.0f * fm_log2f(x + 1e-9f) * 0.30103f; }
static float rms_of(const float *x, int n)
{
    double s = 0.0;
    int i;
    for (i = 0; i < n; i++)
        s += (double)x[i] * (double)x[i];
    return n ? (float)sqrt(s / n) : 0.0f;
}


int main(void)
{
    breaks_attach();                             /* the breaks installed, as a player has them */
    int s, b;
    hit_t h, h2;
    char name[96];
    kit_default();

    printf("-- the sample kit, volume 0 dB, velocity 127 (peak dBFS, ends at)\n");
    for (s = 0; s < DL_NSOUND; s++) {
        FILE *w;
        snprintf(name, sizeof name, "build/host/drum_%s.wav", DL_SOUND_NAME[s]);
        wav_open(&w, name);
        h = one_hit(s, 127, 0, 0, 0, w);
        wav_close(w);
        snprintf(name, sizeof name, "  %-7s %-6s %6.1f dBFS  ends at %5.2f s", DL_SOUND_NAME[s], smp_name(KEY_SMP[s]),
                 (double)dbfs(h.peak), (double)h.tend);
        check(name, !nan_seen && dbfs(h.peak) >= -24.0f && h.peak <= 1.0f && h.tend > 0.0f && h.tend < 2.0f);
    }

    printf("-- a key set to a model left out (LOOM-8's synthesised drums, the 909, Sophie): silent, its voice ends\n");
    {
        int m, ok = 1;
        for (m = 0; m < NDM; m++) {
            if (m == DM_SAMPLE)
                continue;
            kit_default();
            par[TP_DRUM(0, DP_MODEL)] = (uint8_t)m;
            h = one_hit(0, 127, 0, 0, 0, 0);
            if (h.peak != 0.0f || h.tend < 0.0f || h.tend > 0.01f) {
                printf("  %s: peak %.3f, ends at %.3f s\n", DM_NAME[m], (double)h.peak, (double)h.tend);
                ok = 0;
            }
        }
        check("  every left-out model: silent at once", ok && !nan_seen);
        kit_default();
    }

    printf("-- play modes\n");
    {
        float pk_held, pk_after;
        kit_default();
        par[TP_DRUM(0, DP_MODE)] = PM_GATED;          /* the kick, gated: let go and it stops */
        drumline_init(dl, par);
        drumline_hit(dl, 0, 127, 0, 0, 0);
        pk_held = 0.0f;
        for (b = 0; b < 20; b++) { render(); pk_held = fm_maxf(pk_held, blk_peak()); }
        drumline_release(dl, 0);
        for (b = 0; b < 20; b++)
            render();
        pk_after = blk_peak();
        snprintf(name, sizeof name, "  gated: %.2f while held, %.4f 20 blocks after the release", (double)pk_held, (double)pk_after);
        check(name, pk_held > 0.05f && pk_after < 0.001f);
        kit_default();
        par[TP_DRUM(0, DP_MODE)] = PM_CHOKE1;         /* the kick and the snare in one choke group: the snare cuts */
        par[TP_DRUM(1, DP_MODE)] = PM_CHOKE1;
        drumline_init(dl, par);
        drumline_hit(dl, 0, 127, 0, 0, 0);
        for (b = 0; b < 10; b++)
            render();
        drumline_hit(dl, 1, 127, 0, 0, 0);
        for (b = 0; b < 10; b++)
            render();
        {
            int choked = drumline_voices(dl), free_n;
            par[TP_DRUM(0, DP_MODE)] = PM_ONESHOT;    /* the same, the kick in no group: both sound */
            par[TP_DRUM(1, DP_MODE)] = PM_ONESHOT;
            drumline_init(dl, par);
            drumline_hit(dl, 0, 127, 0, 0, 0);
            for (b = 0; b < 10; b++)
                render();
            drumline_hit(dl, 1, 127, 0, 0, 0);
            for (b = 0; b < 10; b++)
                render();
            free_n = drumline_voices(dl);
            snprintf(name, sizeof name, "  choke 1: the snare cuts the kick (%d voice sounding; %d without the group)", choked, free_n);
            check(name, choked == 1 && free_n == 2);
        }
        kit_default();
    }

    printf("-- the sample model\n");
    {
        const smp_t *kick = smp_get(0);
        float t_root, t_up;
        kit_default();
        h = one_hit(0, 127, 0, 0, 0, 0);
        t_root = h.tend;
        snprintf(name, sizeof name, "  the kick sample: peak %.1f dBFS, ends at %.3f s (its %.3f s)", (double)dbfs(h.peak),
                 (double)h.tend, (double)((float)kick->n / (float)kick->rate));
        check(name, dbfs(h.peak) > -14.0f && dbfs(h.peak) < -3.0f && fm_fabsf(h.tend - (float)kick->n / (float)kick->rate) < 0.01f);
        par[TP_DRUM(0, DP_K2)] = 76;                      /* +12 */
        h = one_hit(0, 127, 0, 0, 0, 0);
        t_up = h.tend;
        snprintf(name, sizeof name, "  pitch +12 plays it twice as fast: %.3f s", (double)t_up);
        check(name, fm_fabsf(t_up - t_root * 0.5f) < 0.01f);
        h = one_hit(0, 127, -12, 0, 0, 0);
        snprintf(name, sizeof name, "  and the hit's transpose -12 back at its rate: %.3f s", (double)h.tend);
        check(name, fm_fabsf(h.tend - t_root) < 0.01f);
        par[TP_DRUM(0, DP_K2)] = 64;
        par[TP_DRUM(0, DP_K3)] = 64;                      /* from the middle */
        h = one_hit(0, 127, 0, 0, 0, 0);
        snprintf(name, sizeof name, "  start 50 %%: half of it, %.3f s", (double)h.tend);
        check(name, fm_fabsf(h.tend - t_root * 0.5f) < 0.02f);
        par[TP_DRUM(0, DP_K3)] = 0;
        par[TP_DRUM(0, DP_DECAY)] = 40;
        h = one_hit(0, 127, 0, 0, 0, 0);
        snprintf(name, sizeof name, "  the key's decay 40 shortens it: ends at %.3f s", (double)h.tend);
        check(name, h.tend < t_root * 0.5f);
        par[TP_DRUM(0, DP_DECAY)] = 127;
        {   /* reverse: the kick backwards swells into its attack */
            static float buf[SR];
            int b, i, n = 0;
            float e0, e1;
            par[TP_DRUM(0, DP_K4)] = 1;
            drumline_init(dl, par);
            drumline_hit(dl, 0, 127, 0, 0, 0);
            for (b = 0; b < (int)(t_root * SR) / BLK; b++) {
                render();
                for (i = 0; i < BLK; i++)
                    buf[n++] = L[i];
            }
            e0 = rms_of(buf, n / 4);
            e1 = rms_of(buf + 3 * n / 4, n / 4);
            snprintf(name, sizeof name, "  reverse: quiet first, loud last (RMS %.4f -> %.4f)", (double)e0, (double)e1);
            check(name, e1 > e0 * 4.0f && !nan_seen);
            par[TP_DRUM(0, DP_K4)] = 0;
        }
        par[TP_DRUM(0, DP_K1)] = (uint8_t)(smp_factory() + smp_user_count());   /* the first empty user slot (after the breaks) */
        h = one_hit(0, 127, 0, 0, 0, 0);
        check("  an empty user slot is silent, the voice ends at once", h.peak == 0.0f && h.tend >= 0.0f && h.tend < 0.01f);
        {   /* a user sample at its own rate: 0.4 s of noise-free tone at 11025 and at 32000 Hz lasts 0.4 s */
            static const int RT[2] = {11025, 32000};
            int k, ok = 1;
            for (k = 0; k < 2; k++) {
                bank_reset();
                bank_add("tone", gen_tone, RT[k] * 2 / 5, 60, 0, RT[k]);
                bank_seal();
                bank_attach();
                smp_user_scan();
                par[TP_DRUM(0, DP_K1)] = (uint8_t)smp_factory();
                h = one_hit(0, 127, 0, 0, 0, 0);
                if (fm_fabsf(h.tend - 0.4f) > 0.01f || h.peak < 0.05f) {
                    printf("  %d Hz: ends at %.3f s (0.400), peak %.2f\n", RT[k], (double)h.tend, (double)h.peak);
                    ok = 0;
                }
            }
            check("  a user sample at 11025 / 32000 Hz plays its own length", ok);
            bank_detach();
            par[TP_DRUM(0, DP_K1)] = (uint8_t)smp_factory();
        }
        {   /* every factory sample, forward and back, pitched to the ends: finite, bounded */
            int ok = 1, sm, rv, pt;
            for (sm = 0; sm < smp_factory(); sm++)
                for (rv = 0; rv < 2; rv++)
                    for (pt = 40; pt <= 88; pt += 48) {
                        par[TP_DRUM(0, DP_K1)] = (uint8_t)sm;
                        par[TP_DRUM(0, DP_K4)] = (uint8_t)rv;
                        par[TP_DRUM(0, DP_K2)] = (uint8_t)pt;
                        nan_seen = 0;
                        h = one_hit(0, 127, 0, 0, 0, 0);
                        int long_one = smp_get(sm) && (float)smp_get(sm)->n / (float)smp_get(sm)->rate * (pt < 64 ? 4.0f : 1.0f)
                                       > 15.0f;   /* (the bowl, 4 s, two octaves down: past the 16 s window) */
                        if (nan_seen || h.peak > 1.0f || h.peak < 0.01f || (h.tend < 0.0f && !long_one)) {
                            printf("  sample %s reverse %d pitch %d: peak %.2f ends %.2f nan %d\n", smp_name(sm), rv, pt,
                                   (double)h.peak, (double)h.tend, nan_seen);
                            ok = 0;
                        }
                    }
            check("  every factory sample forward and reversed at -24 / +24: finite, in range, ends", ok);
        }
        kit_default();
    }

    printf("-- the dynamic filter\n");
    {
        int b;
        float pk_dry, pk_f, pk_lo, pk_hi, e_lo, e_hi;
        /* bypass: any other type leaves the sound as it was */
        h = one_hit(0, 127, 0, 0, 0, 0);
        pk_dry = h.peak;
        drumline_init(dl, par);
        drumline_filter(dl, FT_LP24, 127, 127, 127, 0);
        drumline_hit(dl, 0, 127, 0, 0, 0);
        pk_f = 0.0f;
        for (b = 0; b < 300; b++) { render(); pk_f = fm_maxf(pk_f, blk_peak()); }
        check("type lp24 with every knob up: bypass, the kick unchanged", pk_f == pk_dry);
        /* neutral settings: close to dry */
        drumline_init(dl, par);
        drumline_filter(dl, FT_DYNAMIC, 0, 0, 0, 127);
        drumline_hit(dl, 0, 127, 0, 0, 0);
        pk_f = 0.0f;
        for (b = 0; b < 300; b++) { render(); pk_f = fm_maxf(pk_f, blk_peak()); }
        check("dynamic at low cut 0, comp 0, drive 0, hi cut 127: within 1 dB of dry", fm_fabsf(dbfs(pk_f / pk_dry)) < 1.0f);
        /* the low cut at 2 kHz takes the kick down; the hi cut at 300 Hz takes the closed hat down */
        drumline_init(dl, par);
        drumline_filter(dl, FT_DYNAMIC, 127, 0, 0, 127);
        drumline_hit(dl, 0, 127, 0, 0, 0);
        pk_lo = 0.0f;
        for (b = 0; b < 300; b++) { render(); pk_lo = fm_maxf(pk_lo, blk_peak()); }
        e_lo = 0.0f;
        drumline_init(dl, par);
        drumline_filter(dl, FT_DYNAMIC, 0, 0, 0, 0);
        drumline_hit(dl, 2, 127, 0, 0, 0);
        pk_hi = 0.0f;
        for (b = 0; b < 100; b++) { render(); pk_hi = fm_maxf(pk_hi, blk_peak()); }
        h2 = one_hit(2, 127, 0, 0, 0, 0);
        snprintf(name, sizeof name, "  low cut 127 on the kick %.1f dB, hi cut 0 on the hat %.1f dB", (double)dbfs(pk_lo / pk_dry),
                 (double)dbfs(pk_hi / h2.peak));
        check(name, dbfs(pk_lo / pk_dry) < -12.0f && dbfs(pk_hi / h2.peak) < -12.0f);
        (void)e_lo; (void)e_hi;
        /* compression evens out: a velocity 40 kick and a 127 kick end up closer than 3:1 */
        drumline_init(dl, par);
        drumline_filter(dl, FT_DYNAMIC, 0, 127, 0, 127);
        drumline_hit(dl, 0, 127, 0, 0, 0);
        pk_f = 0.0f;
        for (b = 0; b < 300; b++) { render(); pk_f = fm_maxf(pk_f, blk_peak()); }
        drumline_hit(dl, 0, 40, 0, 0, 0);
        pk_lo = 0.0f;
        for (b = 0; b < 300; b++) { render(); pk_lo = fm_maxf(pk_lo, blk_peak()); }
        h = one_hit(0, 40, 0, 0, 0, 0);
        snprintf(name, sizeof name, "  comp 127: kick 127 / 40 = %.1f dB apart (dry %.1f dB), output under 0 dBFS (%.2f)",
                 (double)dbfs(pk_f / pk_lo), (double)dbfs(pk_dry / h.peak), (double)pk_f);
        check(name, dbfs(pk_f / pk_lo) < dbfs(pk_dry / h.peak) - 3.0f && pk_f <= 1.0f && !nan_seen);
        /* drive: everything at once, eight voices, drive 127 and +20 dB on every key, stays under 1.0 */
        for (s = 0; s < DL_NSOUND; s++)
            par[TP_DRUM(s, DP_VOLUME)] = 127;
        drumline_init(dl, par);
        drumline_filter(dl, FT_DYNAMIC, 0, 127, 127, 127);
        pk_f = 0.0f;
        for (b = 0; b < 400; b++) {
            if (b % 20 == 0)
                for (s = 0; s < DL_NSOUND; s++)
                    drumline_hit(dl, s, 127, 0, 0, 0);
            render();
            pk_f = fm_maxf(pk_f, blk_peak());
        }
        snprintf(name, sizeof name, "  drive 127 + comp 127, eleven keys at +20 dB: peak %.2f, bounded by 1", (double)pk_f);
        check(name, pk_f <= 1.0f && pk_f > 0.3f && !nan_seen);
        for (s = 0; s < DL_NSOUND; s++)
            par[TP_DRUM(s, DP_VOLUME)] = VOL0;
    }

    printf("-- voices\n");
    {
        float pk = 0.0f;
        kit_default();
        drumline_init(dl, par);
        for (b = 0; b < 600; b++) {
            if (b % 7 == 0)
                for (s = 0; s < DL_NSOUND; s++)
                    drumline_hit(dl, s, 127, 0, 0, 0);
            render();
            pk = fm_maxf(pk, blk_peak());
        }
        snprintf(name, sizeof name, "  eleven keys hit together, again and again: peak %.2f, finite", (double)pk);
        check(name, !nan_seen && pk > 0.05f && pk < 4.0f);
    }
    (void)h2;
    printf(bad ? "\n%d drumline test(s) FAILED\n" : "\nall drumline tests passed\n", bad);
    return bad != 0;
}
