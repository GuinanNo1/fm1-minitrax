/* SPDX-License-Identifier: MPL-2.0 */
/* TracksDECK's synth engine in C, a prototype (README.md). After RosettaGM novation/circuit/js/pw/engine.js, whose voice
 * architecture is adapted from circuit-tracks-tools by Namir Sayed-Ahmad Baraza (MIT). */
#include <math.h>
#include <string.h>
#include "circuit.h"
#include "ct_tables.h"
#ifndef CT_TOP
#define CT_TOP 26000
#endif
#define PI2 6.283185307f
#define CLAMP(x,a,b) ((x)<(a)?(a):(x)>(b)?(b):(x))
typedef struct { float x, y; } xy_t;
#define TAB(t, x) interp(t, (int)(sizeof t / sizeof *t), x)
static float interp(const xy_t *t, int n, float x)
{
    int i;
    if (x <= t[0].x) return t[0].y;
    for (i = 1; i < n; i++)
        if (x <= t[i].x) return t[i-1].y + (t[i].y - t[i-1].y) * (x - t[i-1].x) / (t[i].x - t[i-1].x);
    return t[n-1].y;
}
static const xy_t F0[] = {{0,12},{8,21},{16,41},{24,64},{32,100},{40,164},{48,258},{56,416},{64,659},{72,1043},{80,1652},{88,2613},{96,4137},{104,6527},{112,10310},{120,16427},{127,24000}};
static const xy_t HP24T[] = {{100,0},{105,2},{110,3},{127,3.5f}}, HP12T[] = {{110,0},{120,1.5f},{127,5}};
static const xy_t RHI[] = {{1700,0},{2600,-3.4f},{4100,-3.2f},{6500,-6.8f},{10300,-7},{16400,-7.2f}};
static const xy_t QN[] = {{0,3.6f},{32,2.4f},{64,0},{96,-2.4f},{127,-4.3f}};
static const xy_t LP24R[] = {{0,0},{20,0},{40,-.5f},{70,-1.4f},{90,-3.5f},{127,-4.5f}}, BP12R[] = {{0,0},{70,-.1f},{90,-2.1f},{127,-3}}, BP12L[] = {{0,-1},{65,-1},{80,0},{127,0}};
static const xy_t RQ1[] = {{0,.74f},{20,1.05f},{40,1.52f},{60,2.59f},{80,4.9f},{100,15},{127,35}}, RQ2[] = {{0,.74f},{20,1.03f},{40,1.5f},{60,2.59f},{80,4.4f},{100,5.2f},{127,5.9f}};
static const xy_t RG[] = {{0,0},{20,-.8f},{40,-1.3f},{60,-2.3f},{80,-3},{100,-4.1f},{127,-5.7f}};
static const xy_t COMP[] = {{0,10.9f},{64,4.8f},{100,0},{127,-7.2f}}, CMEAN[] = {{0,2},{29,4.5f},{64,9.5f},{127,14.1f}};
static const xy_t EB[] = {{0,-25},{32,-8},{64,0},{96,7},{127,12.6f}}, EM[] = {{0,-41},{32,-12},{64,0},{96,7.4f},{127,12.2f}}, ET[] = {{0,-18},{32,-7},{64,0},{96,6},{127,11}};
static const xy_t EBH[] = {{0,80},{64,320},{127,550}}, EMH[] = {{0,453},{16,640},{32,905},{48,1100},{64,1280},{80,1500},{96,1810},{112,2000},{127,2200}}, ETH[] = {{0,1100},{16,1300},{32,2000},{48,2600},{64,3600},{80,4500},{96,5500},{112,6500},{127,8000}};
static const float SYNCB[36] = {0,.125f,1/6.f,.1875f,.25f,1/3.f,.375f,.5f,2/3.f,.75f,1,4/3.f,1.5f,2,8/3.f,3,4,16/3.f,6,8,32/3.f,12,16,64/3.f,24,32,128/3.f,48,64,256/3.f,96,128,512/3.f,192,256,320};
static const uint8_t MD[51] = {0,33,59,37,38,39,40,41,42,43,46,47,48,49,50,51,52,54,55,56,57,64,66,61,65,68,70,71,72,73,75,76,77,78,79,80,81,82,83,89,90,86,97,98,94,100,102,119,121,122,123};
static float dbl(float d) { return powf(10, d / 20); }
static float loginterp(const xy_t *t, int n, float x)
{   int i; if (x <= t[0].x) return t[0].y;
    for (i = 1; i < n; i++) if (x <= t[i].x) return t[i-1].y * powf(t[i].y / t[i-1].y, (x - t[i-1].x) / (t[i].x - t[i-1].x));
    return t[n-1].y; }
static float f0hz(float v) { return loginterp(F0, 17, v); }
static float steps_hz(float v, int ft)
{   v = CLAMP(v, 0, 127); v -= ft == 5 ? TAB(HP24T, v) : ft == 4 ? TAB(HP12T, v) : 0; v = f0hz(v); return v > 23900 ? 23900 : v; }
static float dsteps(float a) { return a + a * a * a / 4300; }
static float cap_oct(float v, int ft, float ds) { return log2f(steps_hz(v + ds, ft) / steps_hz(v, ft)); }
static float dly_s(float v) { return v <= 0 ? 0 : .148f * powf(10, (v - 50) / 42.4f); }
static float frac(float x) { return x - floorf(x); }

/* --- oscillator cycles: the wave, its harmonics, then a cycle a half octave of notes */
static const uint8_t LH[CT_NLEV] = {96,48,24,12,6,3,1};
static const uint16_t LN[CT_NLEV] = {512,256,128,128,64,64,32};
static uint16_t LO[CT_NLEV];
static void fft(float *re, float *im, int n)
{   int i, j, k, m;
    for (i = 1, j = 0; i < n; i++) { for (k = n >> 1; j & k; k >>= 1) j ^= k; j ^= k; if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; } }
    for (m = 2; m <= n; m <<= 1) for (k = 0; k < m / 2; k++) { float c = cosf(PI2 * k / m), s = -sinf(PI2 * k / m);
        for (i = k; i < n; i += m) { j = i + m / 2; float a = re[j] * c - im[j] * s, b = re[j] * s + im[j] * c; re[j] = re[i] - a; im[j] = im[i] - b; re[i] += a; im[i] += b; } } }
static float raw(int w, float p, float duty)
{   float saw = 2 * frac(p + .5f) - 1, pu;
    switch (w) { case 0: return sinf(PI2 * p); case 1: return 1 - 4 * fabsf(frac(p + .25f) - .5f); case 2: return saw; case 13: duty = .5f; }
    pu = frac(p - .5f + duty) < duty ? 1 : -1;
    if (w >= 12) return pu;
    return saw + (pu - saw) * (w - 2) / 10; }
static float make_tab(int16_t *out, int wave, int index, int interp_, int vsync, float shift)
{   static float t[1024], u[1024], im[1024], hr[97], hi[97]; int i, h, l, o; float pk = 0;
    if (wave > 29) wave = 29;
    memset(t, 0, sizeof t);
    if (wave < 14) for (i = 0; i < 1024; i++) t[i] = raw(wave, i / 1024.f, index / 127.f);
    else { float pos = index / 127.f * 8, f; int lo, k; if (interp_ <= 63) pos = floorf(pos + .5f); lo = (int)pos; f = pos - lo; memset(im, 0, sizeof im);
        for (k = 0; k < 2; k++) { int q = (wave - 14) * 9 + (lo + k > 8 ? 8 : lo + k); float g = k ? (lo < 8 ? f : 0) : 1 - f; const int16_t *d = CT_WT + CT_WTX[q].at; int n = CT_WTX[q].n;
            for (h = 0; h < n; h++) { t[h + 1] += g * d[h] / 1000; im[h + 1] -= g * d[h + n] / 1000; } }       /* re cos - im sin: fwd fft of conj, real part */
        fft(t, im, 1024); /* sum c_h e^{-i}: real = re cos + im sin with im negated = re cos - im sin */ }
    if (vsync) { float ratio = 1 + vsync / 16.f; for (i = 0; i < 1024; i++) u[i] = t[(int)(frac(i / 1024.f * ratio) * 1024)]; memcpy(t, u, sizeof t);
        if (wave < 14) { for (i = 0; i < 1024; i++) if (fabsf(t[i]) > pk) pk = fabsf(t[i]); if (pk > 0) for (i = 0; i < 1024; i++) t[i] /= pk; } }
    memset(im, 0, sizeof im); fft(t, im, 1024);
    for (h = 1; h <= 96; h++) { float a = PI2 * h * shift, c = cosf(a), s = sinf(a), re = t[h] / 512, ii = im[h] / 512; hr[h] = re * c + ii * s; hi[h] = ii * c - re * s; }
    for (pk = 0, l = o = 0; l < CT_NLEV; o += LN[l++] + 1) LO[l] = o;
    for (int pass = 0; pass < 2; pass++) for (l = 0; l < CT_NLEV; l++) { int n = LN[l];
        if (!pass && l) break;
        memset(t, 0, sizeof t); memset(im, 0, sizeof im); for (h = 1; h <= LH[l]; h++) { t[h] = hr[h]; im[h] = -hi[h]; }
        fft(t, im, n);
        if (!pass) { for (i = 0; i < n; i++) if (fabsf(t[i]) > pk) pk = fabsf(t[i]); pk = pk * 1.15f + 1e-3f; }
        else { for (i = 0; i < n; i++) out[LO[l] + i] = (int16_t)CLAMP(t[i] / pk * 32767, -32767, 32767); out[LO[l] + n] = out[LO[l]]; } }
    return pk / 32767; }

/* --- a shaper: the measured curve for a type and setting over +-4 of a full sine, 513 points */
static float make_shaper(int16_t *c, int kind, int type, int level, float ref, float gdb)
{   int k, i, M = 128, lo = 0, hi = 0; const int16_t *a = 0, *b; float y[129], f, st, sb, g = dbl(gdb); if (type > 6) type = 0; kind = kind * 7 + type;
    b = CT_SH + CT_SHX[kind][0].at; hi = CT_SHX[kind][0].lv;
    for (k = 0; k < 4 && CT_SHX[kind][k].lv; k++) if (level >= CT_SHX[kind][k].lv) { lo = CT_SHX[kind][k].lv; a = CT_SH + CT_SHX[kind][k].at;
        if (k < 3 && CT_SHX[kind][k+1].lv) { hi = CT_SHX[kind][k+1].lv; b = CT_SH + CT_SHX[kind][k+1].at; } else { hi = lo; b = a; } }
    f = hi == lo ? 0 : (float)(level - lo) / (hi - lo);
    for (i = 0; i <= M; i++) { float u = a ? a[i] / 8192.f : i / 64.f - 1; y[i] = u + (b[i] / 8192.f - u) * f; }
    st = (y[M] - y[M-1]) * 64; sb = (y[1] - y[0]) * 64;
    static float cv[CT_SHN + 1]; float pk = 1e-6f; for (i = 0; i <= CT_SHN; i++) { float x = (i - CT_SHN / 2) * (8.f / CT_SHN), v;
        v = x > 1 ? y[M] + st * 3 * tanhf((x - 1) / 3) : x < -1 ? y[0] - sb * 3 * tanhf((-1 - x) / 3) : y[(int)((x + 1) * 64 + .5f)];
        cv[i] = v * ref * g; if (fabsf(cv[i]) > pk) pk = fabsf(cv[i]); }
    for (i = 0; i <= CT_SHN; i++) c[i] = (int16_t)(cv[i] / pk * 32767); return pk / 32767; }
static inline float shape(const int16_t *c, float x)      /* x in full sines */
{   int i; x = x * (CT_SHN / 8.f) + CT_SHN / 2; x = CLAMP(x, 0, CT_SHN - .01f); i = (int)x; return c[i] + (c[i+1] - c[i]) * (x - i); }

static void eqset(float *o, int type, float f, float db, float q)
{   float A = powf(10, db / 40), w = PI2 * f / CT_SR, c = cosf(w), s = sinf(w), b0, b1, b2, a0, a1, a2;
    if (type == 1) { float al = s / 2 / q; b0 = 1 + al * A; b1 = -2 * c; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * c; a2 = 1 - al / A; }
    else { float m = type ? -1 : 1, r = 2 * sqrtf(A) * s * .70710678f; b0 = A * ((A+1) - m*(A-1)*c + r); b1 = m*2*A*((A-1) - m*(A+1)*c); b2 = A*((A+1) - m*(A-1)*c - r); a0 = (A+1) + m*(A-1)*c + r; a1 = -m*2*((A-1) + m*(A+1)*c); a2 = (A+1) + m*(A-1)*c - r; }
    o[0] = b0/a0; o[1] = b1/a0; o[2] = b2/a0; o[3] = a1/a0; o[4] = a2/a0; }

void ct_patch_set(ct_patch_t *p, const uint8_t *src, float bpm)
{   uint8_t *b = p->b; float add[340] = {0}, x, hi; int k, r, i, two, comp;
    memset(p, 0, sizeof *p); memcpy(b, src, 340); p->bpm = bpm;
    for (k = 0; k < 8; k++) for (r = 0; r < 4; r++) { const uint8_t *m = src + 204 + 17*k, *w = m + 1 + 4*r; int at;
        if (!w[0] || w[3] == 64 || w[2] <= w[1] || w[0] > 70) continue;
        at = w[0] <= 50 ? MD[w[0]] : 124 + 4 * (w[0] - 51) + 2; x = (float)(m[0] - w[1]) / (w[2] - w[1]); add[at] += CLAMP(x, 0, 1) * (w[3] - 64) * 2; }
    for (i = 32; i < 204; i++) if (add[i] != 0) { int lo = 0, h = 127; if (i == 58 || i == 59) lo = 52, h = 82; if (i == 90 || i == 98) h = 35; x = floorf(b[i] + add[i] + .5f); b[i] = (uint8_t)CLAMP(x, lo, h); }
    p->poly = b[32]; p->routing = b[60];
    for (i = 0; i < 2; i++) { const uint8_t *o = b + 36 + 9*i; float dn = o[4] / 127.f, sp = o[5] / 127.f * 45; int w = o[0], ix = (w >= 3 && w != 13);
        p->tg[i] = make_tab(p->tab[i], w, ix ? o[2] : 64, ix ? o[1] : 127, o[3], i ? .25f : 0);
        p->osc_st[i] = o[6] - 64; p->osc_ct[i] = o[7] - 64;
        if (o[4] && sp > .5f) { p->spread[i] = sp; p->dens[i] = dn; p->og[i] = 1 / sqrtf(1 + 2 * dn * dn); } else p->og[i] = 1 - .32f * dn; }
    p->l1 = b[54] / 127.f * .5f; p->l2 = b[55] / 127.f * .5f; p->lr = b[56] / 127.f * .384f; p->ln = b[57] / 127.f * .46f; p->pre = dbl(b[58] - 64);
    if (b[61]) { p->drv_g = make_shaper(p->drv, 0, b[62], b[61], .5f, 0); p->drv_on = 1; }
    if (b[100]) { x = b[100] / 96.f; p->dst_g = make_shaper(p->dst, 1, b[116], b[100], .175f, TAB(COMP, b[117]) * (x > 1 ? 1 : x)); p->dst_on = 1; }
    p->ftype = b[63] > 5 ? 0 : b[63]; two = p->ftype & 1; p->stages = 1 + two;
    p->q = two ? loginterp(RQ2, 7, b[66]) : loginterp(RQ1, 7, b[66]);
    hi = TAB(RHI, f0hz(b[64])) * (p->ftype >= 4 ? .4f : p->ftype >= 2 ? .3f : 1); p->q = .74f + (p->q - .74f) * dbl(TAB(QN, b[67]) + hi);
    x = TAB(RG, b[66]) + (p->ftype == 1 || p->ftype == 5 ? TAB(LP24R, b[66]) : p->ftype == 3 ? TAB(BP12R, b[66]) + TAB(BP12L, b[64]) : 0);
    p->fgain = dbl(x); if (p->ftype == 2 || p->ftype == 3) p->fgain *= two ? p->q * p->q : p->q;
    p->fsteps = b[64]; p->ktrk = b[65] / 127.f;
    for (i = 0; i < 3; i++) { const uint8_t *e = b + 69 + 5*i; p->a[i] = fmaxf(.0015f, .208f * powf(10, (e[1] - 64) / 31.5f)); p->d[i] = fmaxf(.003f, .445f * powf(10, (e[2] - 64) / 31.5f) / 6.9f);
        p->s[i] = i ? e[3] / 127.f : e[3] * e[3] / 16129.f; p->r[i] = fmaxf(.003f, .445f * powf(10, (e[4] - 64) / 31.5f) / 6.9f); }
    p->del3 = dly_s(b[79]); p->env2 = b[68] - 64;
    for (i = 0; i < 2; i++) { const uint8_t *l = b + 84 + 8*i; p->lfo_wave[i] = l[0]; p->lfo_inc[i] = l[6] && l[6] < 36 ? bpm / 60 / SYNCB[l[6]] : 3.39f * powf(2, (l[5] - 64) / 12.f); p->lfo_ph0[i] = l[1] / 120.f; p->lfo_del[i] = dly_s(l[3]); p->key_l[i] = l[7]; }
    p->glide_tau = b[33] ? .0925f * powf(2, (b[33] - 100) / 11.7f) : 0; p->pre_glide = b[33] ? b[34] - 64 : 0;
    for (i = 0; i < 20; i++) { const uint8_t *m = b + 124 + 4*i; float dp = m[2] - 64, sc; ct_route_t *q = &p->rt[p->nr]; if (m[2] == 64) continue;
        switch (m[3]) { case 0: case 1: case 2: sc = (dp*dp*dp / 2048 + dp * .005f) / 12; break; case 7: case 8: case 10: sc = dp / 128; break; case 9: sc = dp / 64 * .4f; break; case 12: sc = dp; break; case 13: sc = dp / 64 * 12; break; default: continue; }
        q->src[0] = m[0]; q->src[1] = m[1]; q->dst = m[3]; q->scale = sc; p->nr++; }
    eqset(p->eq[0], 0, TAB(EBH, b[105]), TAB(EB, b[106]), 0); eqset(p->eq[1], 1, TAB(EMH, b[107]), TAB(EM, b[108]), 1.4f); eqset(p->eq[2], 2, TAB(ETH, b[109]), TAB(ET, b[110]), 0);
    p->post = dbl((b[59] > 76 ? 76 : b[59]) - 64) * .8f;
    x = b[120] && b[120] < 36 ? bpm / 60 / SYNCB[b[120]] : 0;
    if (b[118] == 1) { float sw = b[122] ? (.1365f * b[122] + 1.2f) / 2 : 0, mn = fmaxf(TAB(CMEAN, b[123]), sw + .3f); p->cw = b[102] ? powf(b[102] / 127.f, .82f) : 0; p->crate = x > 0 ? x : fmaxf(.02f, .000317f * b[119] * b[119]); p->cmean = mn * CT_SR / 1000; p->cswing = sw * CT_SR / 1000; p->cfb = CLAMP((b[121] - 64) / 64.f, -1, 1) * .85f; }
    else { float dl = .003f + b[123] / 127.f * .027f; p->pw_ = b[102] / 127.f * .9f; p->prate = x > 0 ? x : fmaxf(.02f, .0013f * b[119] * b[119]); p->pdepth = (100 + b[122] / 127.f * 500) / 1200; for (i = 0; i < 4; i++) p->pf[i] = (300 + dl * 30000) * (1 + i * .7f); }
    if (p->crate > 40) p->crate = 40;
    if (p->prate > 40) p->prate = 40;
    (void)comp; }

static float lfo_val(int w, float ph)            /* ph in cycles */
{   float f = frac(ph); if (w > 37) w = 0;
    switch (w) { case 0: return sinf(PI2 * f); case 1: return 1 - 4 * fabsf(frac(f + .25f) - .5f); case 2: return 1 - 2 * f; case 3: return f < .5f ? 1 : -1;
        case 4: return CT_RND[(int)ph & 63] / 127.f; case 5: return CT_RND[(int)ph & 63] >= 0 ? 1 : -1; case 6: return expf(-f / .15f) - 1; }
    w -= 7; return CT_LS[CT_LSX[w].at + (int)(f * CT_LSX[w].n)] / 12.f - 1; }
static float vcurve(float v) { return .015f + .985f * v * v; }
static float env_vel(int set, float vel) { float c = vcurve(vel); return set >= 64 ? 1 - (set - 64) / 63.f * (1 - c) : fmaxf(.0075f, 1 - (64 - set) / 64.f * c); }

void ct_on(const ct_patch_t *p, const ct_fx_t *f, ct_voice_t *v, int note, int vel, int from)
{   uint32_t r = v->rng ? v->rng : 0x1234567u; memset(v, 0, sizeof *v); v->rng = r * 69069 + 1; v->on = 1; v->note = note; v->vel = vel / 127.f; v->amp = -1; (void)f;
    if (from < 0 && p->pre_glide != 0) from = note + (int)p->pre_glide;
    if (from >= 0 && p->glide_tau > .001f) { v->hz_from = powf(2, (from - note) / 12.f) - 1; v->gl = 1; } }
void ct_off(ct_voice_t *v) { v->rel = 1; }

static float env_step(const ct_patch_t *p, ct_voice_t *v, int i, float dt)
{   ct_env_t *e = &v->e[i];
    if (v->rel) { e->lv *= expf(-dt / (v->reltau > 0 ? v->reltau : p->r[i])); return e->lv; }
    if (i == 2 && v->t < p->del3) return 0;
    if (!e->st) { e->lv += dt / p->a[i]; if (e->lv >= 1) { e->lv = 1; e->st = 1; } }
    else e->lv = p->s[i] + (e->lv - p->s[i]) * expf(-dt / p->d[i]);
    return e->lv; }
static inline float nz(ct_voice_t *v)
{   float x; v->rng ^= v->rng << 13; v->rng ^= v->rng >> 17; v->rng ^= v->rng << 5; x = (int32_t)v->rng / 2147483648.f; x = .55f * x + .45f * v->nz1; v->nz1 = x; return x; }

void ct_render(const ct_patch_t *p, const ct_fx_t *fx, ct_voice_t *v, float *out, int n)
{   const float dt = n / CT_SR; float e[3], l[2], po[2] = {0,0}, fo = 0, fst = 0, lv[4] = {p->l1, p->l2, p->ln, p->lr}, dq = 0, amp, g, k, rat, hz, da; int i, o, c, s; float buf[CT_BLK], byp[CT_BLK]; float x1[2][CT_BLK];
    v->t += dt;
    for (i = 0; i < 3; i++) e[i] = env_step(p, v, i, dt);
    for (i = 0; i < 2; i++) { float ph; if (p->key_l[i] & 2) { ph = p->lfo_ph0[i] * (p->lfo_wave[i] == 4 || p->lfo_wave[i] == 5 ? 64 : 1) + v->lph[i]; v->lph[i] += p->lfo_inc[i] * dt; if ((p->key_l[i] & 1) && v->lph[i] >= 1) ph = v->lph[i] = 1; } else ph = fx->lph[i];
        l[i] = lfo_val(p->lfo_wave[i], ph); }
    { float ev = env_vel(p->b[69], v->vel), ev2 = env_vel(p->b[74], v->vel); amp = e[0] * ev * .5f;
      float st0 = p->fsteps + (v->note - 60) * p->ktrk; int ft = p->ftype;
      float base = log2f(CLAMP(steps_hz(st0, ft), 20, 23900));
      if (p->env2 != 0) fo += cap_oct(st0, ft, dsteps(p->env2) * ev2) * e[1];
      for (i = 0; i < p->nr; i++) { const ct_route_t *q = &p->rt[i]; float x = 1, sc = q->scale; int dyn = 0;
        for (s = 0; s < 2; s++) switch (q->src[s]) { case 4: sc *= v->vel * v->vel; break; case 5: sc *= (v->note - 60) / 64.f; break;
            case 6: case 7: case 8: case 9: { int L = q->src[s] >= 8; float y = l[L] * .5f + (q->src[s] & 1 ? 0 : .5f); if (p->lfo_del[L] > .01f) { int fm = p->key_l[L] >> 4 & 3; float a = v->t / p->lfo_del[L]; a = a > 1 ? 1 : a; if (fm >= 2) a = a >= 1; y *= fm & 1 ? 1 - a : a; } x *= y; dyn = 1; break; }
            case 10: x *= e[0] * ev; dyn = 1; break; case 11: x *= e[1] * ev2; dyn = 1; break; case 12: x *= e[2]; dyn = 1; break; }
        if (q->dst == 12) { fo += cap_oct(st0, ft, dsteps(q->scale)) * (sc / q->scale) * x; continue; }
        x *= sc;
        switch (q->dst) { case 0: po[0] += x; po[1] += x; break; case 1: po[0] += x; break; case 2: po[1] += x; break; case 13: dq += x; break;
            case 7: lv[0] += dyn ? x : fmaxf(x, -p->l1); break; case 8: lv[1] += dyn ? x : fmaxf(x, -p->l2); break; case 9: lv[2] += dyn ? x : fmaxf(x, -p->ln); break; case 10: lv[3] += dyn ? x : fmaxf(x, -p->lr); break; } }
      fst = exp2f(base + fo); }
    fst = CLAMP(fst, 10, CT_SR * .49f); g = tanf(3.14159265f * fst / CT_SR);
    k = p->ftype == 2 || p->ftype == 3 ? 1 / fmaxf(p->q + dq, .1f) : 1 / (p->q * dbl(dq));
    if (v->amp < 0) { v->amp = 0; v->a1 = -1; for (i = 0; i < 4; i++) v->lvc[i] = lv[i]; }
    rat = 1; if (v->gl > 0) { v->gl *= expf(-dt / p->glide_tau); rat = 1 + v->hz_from * v->gl; if (v->gl < 1e-4f) v->gl = 0; }
    hz = 440 * exp2f((v->note - 69) / 12.f) * rat;
    for (o = 0; o < 2; o++) { int three = p->spread[o] > 0, lev; float h = hz * exp2f((p->osc_st[o] + p->osc_ct[o] / 100) / 12 + po[o]), gg = p->og[o] * p->tg[o]; float *x = x1[o]; const int16_t *T; int sh;
        memset(x, 0, sizeof x1[0]);
        for (lev = 0; lev < CT_NLEV - 1 && LH[lev] * h > CT_TOP; lev++) ;
        T = p->tab[o] + LO[lev]; sh = 32 - (31 - __builtin_clz(LN[lev]));
        for (c = 0; c < (three ? 3 : 1); c++) { float hc = c ? h * exp2f((c == 1 ? p->spread[o] : -p->spread[o]) / 1200) : h, gc = c ? gg * p->dens[o] : gg, fk = 1.f / (float)(1u << (sh - 1)) * .5f; uint32_t ph = v->ph[o][c], inc = (uint32_t)(hc / CT_SR * 4294967296.f), mask = (1u << sh) - 1;
            for (i = 0; i < n; i++) { uint32_t j = ph >> sh; float f = (float)(ph & mask) * fk; x[i] += gc * (T[j] + (T[j+1] - T[j]) * f); ph += inc; }
            v->ph[o][c] = ph; } }
    { float a[4], d[4]; int ring = lv[3] > 1e-4f || v->lvc[3] > 1e-4f, noi = lv[2] > 1e-4f || v->lvc[2] > 1e-4f; for (i = 0; i < 4; i++) { a[i] = v->lvc[i]; d[i] = (lv[i] - a[i]) / n; v->lvc[i] = lv[i]; }
      if (p->routing) { for (i = 0; i < n; i++) { byp[i] = x1[0][i] * a[0] + (p->routing == 2 ? x1[1][i] * a[1] : 0); buf[i] = p->routing == 2 ? 0 : x1[1][i] * a[1]; a[0] += d[0]; a[1] += d[1]; } }
      else for (i = 0; i < n; i++) { buf[i] = x1[0][i] * a[0] + x1[1][i] * a[1]; a[0] += d[0]; a[1] += d[1]; }
      if (noi) for (i = 0; i < n; i++) { buf[i] += nz(v) * a[2] * 1.32f; a[2] += d[2]; }
      if (ring) for (i = 0; i < n; i++) { buf[i] += x1[0][i] * x1[1][i] * a[3]; a[3] += d[3]; } }
    if (p->drv_on) for (i = 0; i < n; i++) buf[i] = p->drv_g * shape(p->drv, buf[i] * p->pre * 2); else for (i = 0; i < n; i++) buf[i] *= p->pre;
    { const float a1n = 1 / (1 + g * (g + k)), a2n = g * a1n, a3n = g * a2n; const int ft = p->ftype >> 1; int st;
      const float m1 = ft == 0 ? 0 : ft == 1 ? k : -k, m2 = ft == 0 ? 1 : ft == 1 ? 0 : -1, m0 = ft == 2;
      if (v->a1 < 0) { v->a1 = a1n; v->a2 = a2n; v->a3 = a3n; }
      const float d1 = (a1n - v->a1) / n, d2 = (a2n - v->a2) / n, d3 = (a3n - v->a3) / n;
      for (st = 0; st < p->stages; st++) { float a = v->s1[st], b = v->s2[st], c1 = v->a1, c2 = v->a2, c3 = v->a3;
        for (i = 0; i < n; i++) { float x = buf[i], v3 = x - b, u1, u2; c1 += d1; c2 += d2; c3 += d3; u1 = c1 * a + c2 * v3; u2 = b + c2 * a + c3 * v3; a = 2 * u1 - a; b = 2 * u2 - b;
            buf[i] = ft == 0 ? u2 : m0 * x + m1 * u1 + m2 * u2; }
        v->s1[st] = a; v->s2[st] = b; }
      v->a1 = a1n; v->a2 = a2n; v->a3 = a3n; }
    da = (amp - v->amp) / n;
    if (p->routing) for (i = 0; i < n; i++) { v->amp += da; out[i] += (buf[i] * p->fgain + byp[i]) * v->amp; }
    else for (i = 0; i < n; i++) { v->amp += da; out[i] += buf[i] * p->fgain * v->amp; }
    v->amp = amp; if (v->rel && e[0] < 1e-4f) v->on = 0; }

void ct_fx(const ct_patch_t *p, ct_fx_t *f, const float *in, float *L, float *R, int n)
{   int i, c, b; float x[CT_BLK]; const float dt = n / CT_SR;
    for (i = 0; i < 2; i++) { f->lph[i] += p->lfo_inc[i] * dt; if (f->lph[i] >= 6400) f->lph[i] -= 6400; }
    for (i = 0; i < n; i++) x[i] = in[i] * .7f;
    if (p->dst_on) for (i = 0; i < n; i++) x[i] = p->dst_g * shape(p->dst, x[i] * (1 / .175f));
    if (p->cw > 0) { float t = 1 - 4 * fabsf(frac(f->cph + .25f) - .5f), t2; f->cph = frac(f->cph + p->crate * dt); t2 = 1 - 4 * fabsf(frac(f->cph + .25f) - .5f); t2 = (t2 - t) / n;
        for (i = 0; i < n; i++) { float a = p->cmean + p->cswing * t, d = p->cmean - p->cswing * t, y, z; uint32_t w = f->w++, j; t += t2;
            j = (uint32_t)a; y = f->dl[(w - j) & (CT_DLY-1)]; y += (f->dl[(w - j - 1) & (CT_DLY-1)] - y) * (a - j); y *= 1 / 8192.f;
            j = (uint32_t)d; z = f->dr[(w - j) & (CT_DLY-1)]; z += (f->dr[(w - j - 1) & (CT_DLY-1)] - z) * (d - j); z *= 1 / 8192.f;
            { float q = (x[i] + y * p->cfb) * 8192, u = (x[i] + z * p->cfb) * 8192; f->dl[w & (CT_DLY-1)] = (int16_t)CLAMP(q, -32767, 32767); f->dr[w & (CT_DLY-1)] = (int16_t)CLAMP(u, -32767, 32767); } L[i] = x[i] + y * p->cw; R[i] = x[i] + z * p->cw; } }
    else { memcpy(L, x, n * 4);
        if (p->pw_ > 0) { float m = exp2f(sinf(PI2 * f->pph) * p->pdepth); f->pph = frac(f->pph + p->prate * dt);
            for (c = 0; c < 4; c++) { float w = PI2 * fminf(p->pf[c] * m, 21000) / CT_SR, al = sinf(w) / 1.2f, a0 = 1 + al, a1 = -2 * cosf(w) / a0, a2 = (1 - al) / a0; for (i = 0; i < n; i++) { float y = a2 * x[i] + f->ap[c][0]; f->ap[c][0] = a1 * x[i] - a1 * y + f->ap[c][1]; f->ap[c][1] = x[i] - a2 * y; x[i] = y; } }
            for (i = 0; i < n; i++) L[i] += x[i] * p->pw_; }
        memcpy(R, L, n * 4); }
    for (c = 0; c < 2; c++) { float *y = c ? R : L; for (b = 0; b < 3; b++) { const float *q = p->eq[b]; float *z = f->ez[b][c], z0 = z[0], z1 = z[1]; if (p->b[106 + 2*b] == 64) continue;
            for (i = 0; i < n; i++) { float u = y[i], o = q[0]*u + z0; z0 = q[1]*u - q[3]*o + z1; z1 = q[2]*u - q[4]*o; y[i] = o; } z[0] = z0; z[1] = z1; }
        for (i = 0; i < n; i++) y[i] *= p->post; } }
