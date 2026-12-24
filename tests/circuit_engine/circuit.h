/* SPDX-License-Identifier: MPL-2.0 */
/* The Circuit Tracks voice, after TracksDECK's engine (RosettaGM novation/circuit/js/pw/engine.js): the 340 patch bytes
 * played as they are, with the curves measured on the hardware. */
#pragma once
#include <stdint.h>
#define CT_SR 44100.0f
#define CT_SHN 128
#ifndef CT_BLK
#define CT_BLK 32                       /* control step, samples */
#endif
#define CT_TAB 1191                    /* one oscillator's band-limited cycles, samples */
#define CT_NLEV 7
#define CT_DLY 1024

typedef struct {
    uint8_t src[2], dst;                /* sources as the patch has them; 0 none */
    float scale;
} ct_route_t;

typedef struct {                        /* a track's patch, prepared */
    uint8_t b[340];
    float bpm;
    int16_t tab[2][CT_TAB];
    float tg[2];                        /* table units */
    int16_t drv[CT_SHN + 1], dst[CT_SHN + 1]; float drv_g, dst_g;
    uint8_t drv_on, dst_on, stages, ftype, key_l[2], poly, lfo_wave[2], lfo_fade[2], routing, nr;
    float osc_st[2], osc_ct[2], spread[2], dens[2], og[2];
    float l1, l2, ln, lr, pre, fgain, q, fsteps, ktrk;
    float a[3], d[3], s[3], r[3], del3, ev1, ev2, env2;
    float lfo_inc[2], lfo_ph0[2], lfo_del[2], glide_tau, pre_glide;
    ct_route_t rt[20];
    /* effects */
    float eq[3][5], post, cw, crate, cmean, cswing, cfb, pw_, prate, pdepth, pf[4];
} ct_patch_t;

typedef struct { float lv; uint8_t st; float t; } ct_env_t;

typedef struct {
    uint8_t on, rel;
    int note;
    float vel, t;
    uint32_t ph[2][3];
    float hz_from, gl;                  /* the glide's fraction still to go */
    ct_env_t e[3];
    float lph[2], amp, lvc[4], s1[2], s2[2], a1, a2, a3, k, reltau;
    uint32_t rng; float nz1, nz2;
} ct_voice_t;

typedef struct {                        /* a track's effects */
    int16_t dl[CT_DLY], dr[CT_DLY]; float ez[3][2][2], cph, pph, ap[4][2]; uint32_t w; float lph[2];
} ct_fx_t;

void ct_patch_set(ct_patch_t *p, const uint8_t *bytes, float bpm);
void ct_on(const ct_patch_t *p, const ct_fx_t *f, ct_voice_t *v, int note, int vel, int from);
void ct_off(ct_voice_t *v);
void ct_render(const ct_patch_t *p, const ct_fx_t *f, ct_voice_t *v, float *out, int n);   /* adds; n = CT_BLK */
void ct_fx(const ct_patch_t *p, ct_fx_t *f, const float *in, float *l, float *r, int n);
