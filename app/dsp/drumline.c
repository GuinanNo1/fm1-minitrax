/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 drumline (drumline.h): the kit engine on NDVOICE voices, each key through its own envelope and filter.
 * MiniTraxFM keeps its sample model only (the drum tracks play a converted pack's samples): LOOM-8's analytic models,
 * MACHINEDRUM's x models, Sophie's voice and 9W9's 909 are left out, their model numbers kept (a key set to one is
 * silent). LOOM-8's description of them follows, for the history.
 *
 * Ten models are analytic: a few oscillators, a noise source and a filter or two, shaped by exponential
 * envelopes (env *= k a sample): no tables, so they cost nothing in flash and a voice stays well under 80
 * instructions a sample. The eleventh, sample, plays a sample of the bank (dsp/sample.h: IMA ADPCM read in
 * place, a block of 65 decoded into the voice's cache at a time). The kick, snare, hat, clap, conga and tom are
 * simple models after the analogue instruments: the kick's pitch drop and click, the snare's two detuned sines
 * over band-passed noise, the hat's six square waves (at the 808's published oscillator frequencies) through
 * high-passes, the clap's four bursts; the shaker, tambourine, string (Karplus-Strong) and fm the same.
 *
 * Each key of the kit is a model instance: par[TP_DRUM(key, DP_MODEL)] picks the model, DP_K1..K4
 * are the model's own four knobs (drumline.h DM_KNOB, read at the hit), DP_RANDOM varies those four
 * a little differently every hit, DP_PAN and DP_VOLUME (-30..+20 dB) place it, DP_MODE says how it
 * plays (one-shot, gated, loop, choke groups). Then the key's own stage, after the model: its filter (a
 * TPT state-variable section, 12 dB: low-pass, high-pass or band-pass; DP_CUT, DP_RES, the envelope's
 * reach DP_FENV), its drive (a tanh shape, the level made up at a typical drum peak) and its envelope
 * (DP_ATTACK a linear rise, DP_HOLD, DP_DECAY an exponential fall to -60 dB, off at 127: the model's own
 * length; DP_LAG a delay), the envelope as a function of the time since the hit, evaluated once a
 * sub-block (32 samples) and ramped between: a key left neutral costs nothing. The track's
 * par[TP_A..TP_R] are the kit's envelope, lag / attack / random / length: a delay before every hit, a
 * fade-in, a track-wide randomisation (the kick's pitch excepted) and a scale on every model's length.
 *
 * Levels: a balanced gain per key: every model is trimmed (SPEC[].trim) so that its defaults at
 * velocity 127 and volume 0 dB peak between -12 and -6 dBFS, the kick and snare on top (-6), the hats
 * and the shaker under them. The key's DP_VOLUME, DP_PAN and the hit's velocity are applied here;
 * the track's TP_SEND1/2/T scale the three send buffers (mono, pre track fader; through the dynamic filter as the pair,
 * since 2026-11-26). The track's TP_LEVEL and TP_PAN (and the punch-in mute) belong to the
 * engine layer, which applies them to all five buffers after drumline_render. Pan, volume and the
 * sends are re-read every SY_CHUNK samples and ramped across the chunk, so a knob turn is heard
 * without zipper noise. The dynamic filter (drumline_filter, FT_DYNAMIC) runs on the summed dry
 * output of the track and its two sends: a 12 dB low cut and hi cut, a one-knob compressor (keyed by the pair) and a
 * tanh-shaped drive.
 *
 * Threads: drumline_hit / release / choke / filter and drumline_render run in one context (the
 * audio interrupt: the engine queues the keys' hits and the page's knobs). par[] is written by the
 * main loop a byte at a time. */
#include "drumline.h"
#include "synth.h"
#include "fastmath.h"

#define SR SY_SR
#define CR SY_CHUNK                   /* pan / volume / sends re-read this often */
#define SUB 32                        /* a voice renders this many at once into a 128 B stack buffer */
#define RESO_LEN 512                  /* a string's delay line, int16: 86 Hz at the longest */
#define NRESO 2                       /* strings: string sounds past two steal the older's line */
_Static_assert((RESO_LEN & (RESO_LEN - 1)) == 0, "a string's line wraps by a mask");

const char *const DM_NAME[NDM] = {"kick", "snare", "hat", "clap", "shaker", "tambourine", "string",
                                  "conga", "tom", "fm", "sample", "x kick", "x snare", "x hat", "x clap", "x tom",
                                  "x rim", "x fm", "x noise", "clang", "sophie", "909 kick", "909 snare", "909 tom",
                                  "909 rim", "909 clap", "909 hat", "909 open", "909 ride", "909 crash"};
const char *const DM_KNOB[NDM][4] = {
    [DM_KICK] = {"pitch", "length", "punch", "tone"},    [DM_SNARE] = {"pitch", "length", "wires", "punch"},
    [DM_HIHAT] = {"pitch", "length", "metal", "focus"},  [DM_CLAP] = {"tone", "length", "spread", "tail"},
    [DM_SHAKER] = {"color", "length", "swell", "return"}, [DM_TAMB] = {"tone", "length", "jingle", "hiss"},
    [DM_RESO] = {"pitch", "length", "bright", "pluck"},  [DM_CONGA] = {"pitch", "length", "slide", "drive"},
    [DM_TOM] = {"pitch", "length", "sweep", "rate"},     [DM_FM] = {"pitch", "length", "mod", "feedback"},
    [DM_SAMPLE] = {"sample", "pitch", "start", "reverse"},
    [DM_XKICK] = {"pitch", "length", "tone", "sweep"},   [DM_XSNARE] = {"pitch", "length", "tone", "snap"},
    [DM_XHAT] = {"pitch", "length", "tone", "res"},      [DM_XCLAP] = {"tone", "length", "drive"},
    [DM_XTOM] = {"pitch", "length", "tone", "sweep"},    [DM_XRIM] = {"pitch", "length", "tone", "sweep"},
    [DM_XFM] = {"pitch", "length", "ratio", "mod decay"}, [DM_XNOISE] = {"tone", "length", "drive"},
    [DM_CLANG] = {"pitch", "length", "color", "metal"},   [DM_SOPHIE] = {"pitch", "length", "color", "metal"},
    /* 9W9's pots (d909.h): the kick's sweep is its Tune (the drop's time), the snare's tone its wires' decay */
    [DM_909KICK] = {"pitch", "decay", "attack", "sweep"}, [DM_909SNARE] = {"pitch", "decay", "snappy", "tone"},
    [DM_909TOM] = {"pitch", "decay", "attack", "size"},   [DM_909RIM] = {"pitch", "drive", "shape"},
    [DM_909CLAP] = {"tone", "tail", "drive", "shape"},
    [DM_909CH] = {"pitch", "decay", "drive", "shape"},    [DM_909OH] = {"pitch", "decay", "drive", "shape"},
    [DM_909RIDE] = {"pitch", "decay", "drive", "shape"},  [DM_909CRASH] = {"pitch", "decay", "drive", "shape"},
};
/* knobs 5..8 (a model with more than four) */
const char *const DM_KNOB2[NDM][4] = {
    [DM_XKICK] = {"click", "harm", "drive"},   [DM_XSNARE] = {"wire", "body", "drive"},
    [DM_XHAT] = {"noise", "metal", "drive"},
    [DM_XTOM] = {"noise", "fm", "drive"},      [DM_XRIM] = {"noise", "drive"},
    [DM_XFM] = {"click", "index", "drive"},
    [DM_CLANG] = {"model", "sweep", "feedback", "fold"}, [DM_SOPHIE] = {"model", "feedback", "sweep", "crush"},
    [DM_909KICK] = {"depth", "drive", "shape"}, [DM_909SNARE] = {"drive", "shape"}, [DM_909TOM] = {"drive", "shape"},
};
const char *const SPH_MODEL_N[7] = {"fuse", "stack", "split", "shard", "pipe", "boom", "kick"};
const char *const CLANG_MODEL_N[4] = {"fuse", "boom", "pipe", "shard"};
const char *const DM9_SHAPE_N[7] = {"diode", "clip", "sat", "fuzz", "pdist", "fold", "crush"};   /* (9W9's dists) */
const char *const DM9_SIZE_N[3] = {"low", "mid", "high"};
const uint8_t DM_NKNOB[] = {4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 7, 7, 7, 3, 7, 6, 7, 3, 8, 8, 7, 6, 6, 3, 4, 4, 4, 4, 4};
_Static_assert(sizeof DM_NKNOB == NDM, "a knob count for each model");
/* the kit tuned to C (the pitch knobs, from start()'s mappings; measured by tests/host/drumline_test.c):
 *   kick   82: 16 Hz x 2^(82/127 x 2.5)       = 49.0 Hz  G1      length 42: -60 dB at about 0.17 s
 *   snare  79: 90 Hz x 2^(79/127 x 1.8)       = 195.6 Hz G3      wires 84 (was 64)
 *   hat    93: the 808's six metal oscillators x 2^((93/127 - 0.73) x 2) = x 1.003 (+5 cents)
 *   tom    70: 50 Hz x 2^(70/127 x 2.5)       = 130.0 Hz C3      (100: 195.7 Hz G3, the high tom)
 *   conga 109: 90 Hz x 2^(109/127 x 1.8)      = 262.6 Hz C4
 *   string 36: 60 Hz x 2^(36/127 x 4)         = 131.7 Hz C3      (a knob step is 38 cents here)
 *   fm    103: 55 Hz x 2^(round(103/127 x 48) / 12) = 55 x 2^(39/12) = 523.3 Hz C5
 * Each model's DM_DEFAULT is its key's row below (the tom: the low tom's); the tambourine has no key. */
const uint8_t DM_DEFAULT[NDM][4] = {
    [DM_KICK] = {82, 42, 64, 64},   [DM_SNARE] = {79, 40, 84, 64},  [DM_HIHAT] = {93, 23, 64, 88},
    [DM_CLAP] = {100, 64, 64, 38},  [DM_SHAKER] = {31, 64, 64, 101}, [DM_TAMB] = {80, 34, 72, 56},
    [DM_RESO] = {36, 70, 70, 100},  [DM_CONGA] = {109, 46, 64, 0},  [DM_TOM] = {70, 46, 38, 64},
    [DM_FM] = {103, 100, 46, 15},  [DM_SAMPLE] = {0, 64, 0, 0},
    /* the x models: MACHINEDRUM's factory kit (its 0..100 x 1.27; pitch: the note), its BD, SD, CH, CP, LT, RS,
     * FM1 and NO */
    [DM_XKICK] = {35, 46, 46, 91},  [DM_XSNARE] = {53, 30, 97, 28}, [DM_XHAT] = {82, 10, 97, 28},
    [DM_XCLAP] = {97, 34, 23},      [DM_XTOM] = {43, 43, 97, 28},   [DM_XRIM] = {74, 13, 97, 28},
    [DM_XFM] = {59, 30, 97, 28},    [DM_XNOISE] = {97, 41, 23},
    [DM_CLANG] = {45, 60, 64, 90},                  /* a FUSE clang: A2, 0.3 s */
    [DM_SOPHIE] = {38, 54, 66, 97},                 /* Sophie's factory snare: D2, 0.24 s */
    /* the 909 models: 9W9's pots as it seeds them (the toms: the low tom's) */
    [DM_909KICK] = {45, 90, 13, 34}, [DM_909SNARE] = {64, 41, 64, 68}, [DM_909TOM] = {66, 111, 23, 0},
    [DM_909RIM] = {62, 24, 0},       [DM_909CLAP] = {63, 63, 30, 0},
    [DM_909CH] = {64, 84, 0, 0},     [DM_909OH] = {64, 97, 0, 0},     [DM_909RIDE] = {64, 108, 0, 0},
    [DM_909CRASH] = {64, 108, 0, 0},
};
/* knobs 5..8 (a model with more than four) */
const uint8_t DM_DEFAULT2[NDM][4] = {
    [DM_XKICK] = {13, 15, 23}, [DM_XSNARE] = {97, 15, 23}, [DM_XHAT] = {117, 15, 23},
    [DM_XTOM] = {13, 15, 23},  [DM_XRIM] = {13, 23},       [DM_XFM] = {13, 85, 23},
    [DM_CLANG] = {0, 64, 40, 0},
    [DM_SOPHIE] = {3, 23, 82, 38},                  /* shard, feedback 18, sweep 28, crush 30 */
    [DM_909KICK] = {0, 0, 0}, [DM_909SNARE] = {36, 0}, [DM_909TOM] = {41, 0},
};
const char *const PM_NAME[NPM] = {"one-shot", "gated", "loop", "choke 1", "choke 2", "choke 3"};
const char *const DL_SOUND_NAME[DL_NSOUND] = {"kick", "snare", "hat", "open", "clap", "ltom", "htom", "conga",
                                              "shaker", "string", "fm"};
/* the default kit up the eleven black keys: kick, snare, closed hat, open hat (the same model with a long
 * length, choke group 1 with the closed), clap, low tom, high tom, conga, shaker, string, fm. The
 * tambourine has no key of its own: turn any key's model knob to it.
 * DP_MODEL, DP_K1..K4, DP_RANDOM, DP_PAN, DP_VOLUME (76 = 0 dB), DP_MODE, then the key's envelope and filter,
 * neutral (KEYN: attack 0, hold 0, decay off, lag 0; cutoff open, no resonance, no envelope, no drive, off), then
 * its sends to FX I and FX II (a little room on the clap and the fm key; the rest dry) */
#define VOL0 76
#define KEYN 0, 0, 127, 0, 127, 0, 64, 0, DF_OFF
const uint8_t DL_DEFAULT_KIT[DL_NSOUND][DP_N] = {
    {DM_KICK, 82, 42, 64, 64, 0, 64, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_SNARE, 79, 40, 84, 64, 0, 64, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_HIHAT, 93, 23, 64, 88, 0, 74, VOL0, PM_CHOKE1, KEYN, 0, 0},
    {DM_HIHAT, 93, 88, 64, 88, 0, 74, VOL0, PM_CHOKE1, KEYN, 0, 0},
    {DM_CLAP, 100, 64, 64, 38, 0, 54, VOL0, PM_ONESHOT, KEYN, 0, 24},
    {DM_TOM, 70, 46, 38, 64, 0, 44, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_TOM, 100, 46, 38, 64, 0, 84, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_CONGA, 109, 46, 64, 0, 0, 54, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_SHAKER, 31, 64, 64, 101, 0, 80, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_RESO, 36, 70, 70, 100, 0, 50, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_FM, 103, 100, 46, 15, 0, 64, VOL0, PM_ONESHOT, KEYN, 0, 12},
};
volatile uint8_t drumline_hitv[DL_NSOUND];

/* a model's length range, seconds to -60 dB at the length knob's ends, and its trim (the balanced gain) */
typedef struct { float dec_lo, dec_hi, trim; } dm_spec_t;
static const dm_spec_t SPEC[NDM] = {
    [DM_KICK] = {0.05f, 1.5f, 0.7f},    [DM_SNARE] = {0.06f, 1.0f, 0.37f}, [DM_HIHAT] = {0.02f, 2.5f, 1.8f},
    [DM_CLAP] = {0.05f, 1.2f, 0.6f},     [DM_SHAKER] = {0.02f, 0.6f, 0.67f},  [DM_TAMB] = {0.03f, 1.5f, 1.5f},
    [DM_RESO] = {0.05f, 2.5f, 0.585f},  [DM_CONGA] = {0.05f, 0.9f, 0.55f},  [DM_TOM] = {0.08f, 1.5f, 0.47f},
    [DM_FM] = {0.03f, 1.5f, 0.535f},     [DM_SAMPLE] = {0.05f, 1.5f, 0.5f},
    /* the x models' lengths are their own (x_start); clang: 30 ms .. 4 s, as Sophie's DECAY. Trims: kick and snare
     * -6 dBFS, the hat and the noise -12, the rest -9 */
    [DM_XKICK] = {0.05f, 1.5f, 0.70f},  [DM_XSNARE] = {0.05f, 1.5f, 0.75f}, [DM_XHAT] = {0.05f, 1.5f, 0.67f},
    [DM_XCLAP] = {0.05f, 1.5f, 2.14f},  [DM_XTOM] = {0.05f, 1.5f, 2.11f},   [DM_XRIM] = {0.05f, 1.5f, 2.26f},
    [DM_XFM] = {0.05f, 1.5f, 0.54f},    [DM_XNOISE] = {0.05f, 1.5f, 1.46f}, [DM_CLANG] = {0.03f, 4.0f, 2.26f},
    [DM_SOPHIE] = {0.03f, 4.0f, 3.0f},                /* (its default, the snare, at -6 dBFS) */
    /* the 909 models: their lengths are 9W9's (d909.c); trims as the x models' (kick and snare -6 dBFS, the rest
     * -9: tests/host/drumline_test.c) */
    [DM_909KICK] = {0.1f, 4.0f, 0.34f}, [DM_909SNARE] = {0.1f, 1.0f, 0.33f}, [DM_909TOM] = {0.1f, 2.6f, 0.39f},
    [DM_909RIM] = {0.1f, 0.3f, 0.26f},  [DM_909CLAP] = {0.1f, 1.0f, 0.35f},
    [DM_909CH] = {0.1f, 0.3f, 0.35f},   [DM_909OH] = {0.1f, 1.2f, 0.24f},   [DM_909RIDE] = {0.1f, 3.0f, 0.33f},
    [DM_909CRASH] = {0.1f, 3.0f, 0.28f},              /* (the cymbals -12 dBFS, as the hats) */
};


typedef struct {
    uint8_t on, sound, model, line;   /* line: the string model's delay line, 0..NRESO-1 */
    uint8_t mode, held, hvel, hflags; /* the play mode; the key is still down; the hit, for a loop's restart */
    int8_t hpitch;
    uint8_t pad[3];
    uint32_t age, rng;
    int32_t cnt, bursts;              /* the clap / shaker: samples to the next burst, bursts left */
    int32_t wait;                     /* lag: samples of silence before the hit starts */
    float att, attk;                  /* attack: the fade-in gain and its step a sample */
    float env, k;                     /* the amplitude envelope and its per-sample multiplier */
    float env2, k2;                   /* a second envelope: click, body, burst, attack, FM index */
    float ph, inc;                    /* the oscillator, phase in turns [-0.5, 0.5) */
    float g;                          /* the model's output gain */
    float gl, gr, gs1, gs2;           /* gains now: left, right, the two sends (set each chunk) */
    float dgl, dgr;                   /* left and right ramp toward the chunk's targets */
    union {                           /* the model's own: the analytic models' and the sample's */
        struct {
            float ph2, inc2;          /* a second oscillator */
            float pd, pdk, pda;       /* pitch drop: inc * (1 + pda * pd), pd decays by pdk */
            float f1, f2, f3, f4;     /* filter states */
            float c1, c2, c3;         /* filter coefficients */
            float a, b;               /* two model amounts */
            uint32_t mp[6], mi[6];    /* the hat's / tambourine's six square phases and increments */
            int32_t len, w;           /* the string: its length, write position (the sample: position, its start) */
            float fr, lp, fb, damp, pk;   /* its fractional length, loop filter, feedback, damping, peak (the
                                           * sample: the position's fraction) */
        };
    };
    /* the key's own stage (DP_ATTACK..DP_FTYPE) */
    uint32_t et;                      /* samples since the hit began (after the lag) */
    float eatt, ehold, edec;          /* the attack's end, the hold's end (samples); the decay's log a sample (0: off) */
    float eg;                         /* the envelope now (at the sub-block's start) */
    float fz1, fz2;                   /* the filter's states */
    uint8_t fea, fed;                 /* the filter's envelope: its attack and decay (TP_DFE, as the hit found them), */
    uint16_t feg;                     /* its level now, 65535 = 1 (unused while it is the key's) */
    uint8_t ftype, sidx, sci, mq;     /* the filter's type (DF_*); the sample model's sample, its cache + 1; the Mix
                                       * page's mute of its key, faded: 0 heard .. 255 silent (control) */
} dvoice_t;


/* the dynamic filter: coefficients from drumline_filter, states per channel */
typedef struct {
    uint8_t on, lo_on, hi_on, drv_on;
    float lc, hc;                     /* one-pole coefficients, two in series each = 12 dB */
    float thr, slope, makeup;         /* the compressor: threshold (linear), dB taken per dB over, gain */
    float drive, dcomp;               /* tanh drive and its level compensation */
    float env, gain;                  /* the follower and the gain it last chose */
    float lo[8], hi[8];               /* low cut L1 L2 R1 R2, then the sends' (S1 two, S2 two), hi cut the same */
} dynf_t;

#define NDSC 3                        /* sample caches: sample keys sounding at once (a fourth takes the oldest's; a
                                       * Circuit drum track plays one). LOOM-8 has 4 in three kits: here 3 in four */
struct drumline {
    const uint8_t *par;
    dvoice_t v[NDVOICE];
    smp_cache_t sc[NDSC];             /* the sample model's decoded windows (dsp/sample.h) */
    int8_t sc_owner[NDSC];            /* the voice holding each, -1 */
    uint16_t amute;                   /* the keys muted at the mixer (bit k: key k; drumline_amute) */
    uint8_t cs0;                      /* the card build: its caches' card streams, kit streams cs0 .. cs0 + NDSC - 1
                                       * (synth.h CS_NKIT; drumline_cs) */
    dynf_t f;
};
_Static_assert(sizeof(struct drumline) <= DRUMLINE_BYTES, "drumline_t does not fit DRUMLINE_BYTES");
#ifdef PLAT_HOST
int drumline_sizeof(void) { return (int)sizeof(struct drumline); }
#endif

static inline float noise(uint32_t *r)
{
    *r = *r * 1664525u + 1013904223u;
    return (float)(int32_t)*r * (1.0f / 2147483648.0f);
}
/* a key's envelope time from its knob: 0 = none, else 1 ms .. 10 s (as the synth's envelopes, synth.c
 * env_seconds; the screen prints the same) */
static inline float key_secs(int v) { return v <= 0 ? 0.0f : 0.001f * fm_exp2f((float)v * (13.2877124f / 127.0f)); }
/* the multiplier that takes an envelope to -60 dB in t seconds */
static inline float dec_k(float t) { return fm_expf(-6.9078f / (fm_maxf(t, 0.001f) * SR)); }
/* a one-pole's coefficient for a cutoff in Hz */
static inline float lp_c(float hz) { return 1.0f - fm_expf(-FM_TWO_PI * fm_minf(hz, 18000.0f) / SR); }
/* tanh's shape for a few instructions: x (27 + x^2) / (27 + 9 x^2) (a Pade form), flat past +-3 */
static inline float tanh_r(float x)
{
    float x2;
    if (x > 3.0f)
        return 1.0f;
    if (x < -3.0f)
        return -1.0f;
    x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
#define WRAP(ph) do { if ((ph) >= 0.5f) (ph) -= 1.0f; } while (0)
#define HF_SHORT 1                    /* hflags: the hit's short_gate and long_tail */
#define HF_LONG 2

void drumline_cs(drumline_t *d, int k)
{
    d->cs0 = (uint8_t)(k * NDSC);
}
void drumline_init(drumline_t *d, const uint8_t *par)
{
    uint32_t i;
    uint8_t *z = (uint8_t *)d;
    for (i = 0; i < sizeof *d; i++)
        z[i] = 0;
    d->par = par;
    d->f.gain = 1.0f;
    for (i = 0; i < NDSC; i++)
        d->sc_owner[i] = -1;
    for (i = 0; i < NDVOICE; i++)
        d->v[i].rng = 0x9E3779B9u * (i + 1);
}


/* a sample cache for voice vi: a free one (or one whose voice has moved on), else the oldest sample voice's
 * (that voice ends). Returns the cache + 1 (dvoice_t.sci) */
static uint8_t sc_claim(drumline_t *d, int vi)
{
    int i, best = -1;
    uint32_t oldest = 0;
    for (i = 0; i < NDSC; i++) {
        int o = d->sc_owner[i];
        if (o < 0 || o == vi || !d->v[o].on || d->v[o].model != DM_SAMPLE || d->v[o].sci != i + 1)
            best = i;
    }
    if (best < 0)
        for (i = 0; i < NDSC; i++)
            if (d->v[d->sc_owner[i]].age >= oldest) {
                oldest = d->v[d->sc_owner[i]].age;
                best = i;
            }
    if (d->sc_owner[best] >= 0 && d->sc_owner[best] != vi)
        d->v[d->sc_owner[best]].on = 0;
    d->sc_owner[best] = (int8_t)vi;
    smp_cache_reset(&d->sc[best]);
    return (uint8_t)(best + 1);
}

/* a voice for the sound: its own (a retrigger), a free one, else the oldest */
static dvoice_t *alloc(drumline_t *d, int sound)
{
    int i, best = -1;
    uint32_t oldest = 0;
    for (i = 0; i < NDVOICE; i++)
        if (d->v[i].on && d->v[i].sound == sound)
            return &d->v[i];
    for (i = 0; i < NDVOICE; i++)
        if (!d->v[i].on)
            return &d->v[i];
    for (i = 0; i < NDVOICE; i++)
        if (d->v[i].age >= oldest) {
            oldest = d->v[i].age;
            best = i;
        }
    return &d->v[best];
}

static void fade_out(dvoice_t *v)                     /* a choke: 5 ms to silence */
{
    float k = dec_k(0.005f);
    v->held = 0;
    if (v->wait > 0) {                                /* not started yet: nothing to fade */
        v->on = 0;
        return;
    }
    v->k = k;
    v->k2 = k;
    v->bursts = 0;
    if (v->model == DM_RESO) {
        v->fb = 0.3f;
        v->env2 = 0.0f;
    }
}

void drumline_choke(drumline_t *d)
{
    int i;
    for (i = 0; i < NDVOICE; i++)
        if (d->v[i].on)
            fade_out(&d->v[i]);
}

void drumline_release(drumline_t *d, int sound)
{
    int i;
    for (i = 0; i < NDVOICE; i++) {
        dvoice_t *v = &d->v[i];
        if (!v->on || v->sound != sound)
            continue;
        v->held = 0;
        if (v->mode == PM_GATED)
            fade_out(v);
    }
}

/* the knob with its random variations: the key's DP_RANDOM and the track's (TP_S), each up to about a
 * third of the range either way; the kick's pitch takes only the key's */
static float knob(const uint8_t *p, int i, float amt, uint32_t *rng)
{
    float x = (float)p[DP_K1 + i] * (1.0f / 127.0f);
    if (amt > 0.0f)
        x = fm_clampf(x + noise(rng) * amt * 0.33f, 0.0f, 1.0f);
    return x;
}


/* the hit itself, on a voice already chosen: with_lag = the envelope's delay applies (not on a loop's
 * restart) */
static void start(drumline_t *d, dvoice_t *v, int sound, int vel, int pitch_semi, int flags, int with_lag)
{
    const uint8_t *par = d->par, *p = par + TP_DRUM(sound, 0);
    const dm_spec_t *sp;
    int model = p[DP_MODEL] % NDM;
    float k1, k2, k3, k4, dec, semi = (float)pitch_semi;
    float rnd_key = (float)p[DP_RANDOM] * (1.0f / 127.0f), rnd_trk = (float)par[TP_S] * (1.0f / 127.0f);
    float rnd = fm_minf(1.0f, rnd_key + rnd_trk);
    float lscale = fm_exp2f(((float)par[TP_R] - 64.0f) * (1.0f / 32.0f));   /* length: 0.25x .. 4x */
    sp = &SPEC[model];
    {   /* the voice's constant part: the gains start at the chunk's first control read */
        uint32_t rng = v->rng;
        uint8_t *z = (uint8_t *)v;
        uint32_t n;
        for (n = 0; n < sizeof *v; n++)
            z[n] = 0;
        v->rng = rng;
        v->on = 1;
        v->sound = (uint8_t)sound;
        v->model = (uint8_t)model;
        v->mode = (uint8_t)(p[DP_MODE] % NPM);
        v->held = (uint8_t)(v->mode == PM_GATED || v->mode == PM_LOOP);
        v->hvel = (uint8_t)vel;
        v->hpitch = (int8_t)fm_clampf(semi, -127.0f, 127.0f);
        v->hflags = (uint8_t)flags;
    }
    k1 = knob(p, 0, model == DM_KICK ? rnd_key : rnd, &v->rng);
    k2 = knob(p, 1, rnd, &v->rng);
    k3 = knob(p, 2, rnd, &v->rng);
    k4 = knob(p, 3, rnd, &v->rng);
    (void)k1, (void)k4;                               /* (drawn all the same: the random's sequence as before) */
    dec = sp->dec_lo * fm_powf(sp->dec_hi / sp->dec_lo, k2) * lscale;
    if (flags & HF_SHORT)
        dec = fm_minf(dec, 0.06f);
    if (flags & HF_LONG)
        dec *= 4.0f;
    v->env = 1.0f;
    v->k = dec_k(dec);
    v->env2 = 1.0f;
    v->k2 = v->k;
    v->g = (float)vel * (1.0f / 127.0f) * sp->trim;   /* the velocity: a gain; the chunk adds volume / pan */
    /* the track envelope: lag = the start waits 0..60 ms (and the key's own lag, another 0..60), attack = a
     * fade-in of 0..100 ms */
    v->wait = with_lag ? (int32_t)((float)(par[TP_A] + p[DP_LAG]) * (0.060f / 127.0f) * SR) : 0;
    {   /* the key's envelope: attack, hold, decay (off at 127) */
        float a = key_secs(p[DP_ATTACK]) * SR, hd = key_secs(p[DP_HOLD]) * SR;
        float dk = p[DP_DECAY] >= 127 ? 0.0f : fm_maxf(key_secs(p[DP_DECAY]), 0.001f);
        if (model == DM_SAMPLE && (flags & HF_SHORT))
            dk = dk > 0.0f ? fm_minf(dk, 0.06f) : 0.06f;   /* a short step: as the models' 60 ms */
        if (flags & HF_LONG)
            dk *= 4.0f;
        v->eatt = a;
        v->ehold = a + hd;
        v->edec = dk > 0.0f ? -6.9078f / (fm_maxf(dk, 0.001f) * SR) : 0.0f;
        v->eg = a > 0.0f ? 0.0f : 1.0f;
        v->et = 0;
        {   /* the filter's own: a rise, a fall (127: the key's) */
            const uint8_t *q = par + TP_DFE(sound, 0);
            v->fea = q[DFE_A];
            v->fed = q[DFE_D];
            v->feg = v->fea ? 0u : 65535u;
        }
    }
    {
        float at = (float)par[TP_D] * (0.100f / 127.0f) * SR;
        v->att = at < 1.0f ? 1.0f : 0.0f;
        v->attk = at < 1.0f ? 0.0f : 1.0f / at;
    }

    /* (MiniTraxFM: the drum keys play samples; LOOM-8's synthesised models, its 909 and Sophie's voice, left out:
     * a key set to one of them is silent) */
    switch (model) {
    case DM_SAMPLE: {                                 /* a sample of the bank: pitch about its own rate, start,
                                                       * reverse (from its end back to the start) */
        int idx = p[DP_K1] < smp_slots() ? p[DP_K1] : smp_slots() - 1;
        const smp_t *sm = smp_get_far(idx);   /* (drumline_hit runs from RAM: sample.h) */
        v->sidx = (uint8_t)idx;
        v->sci = sc_claim(d, (int)(v - d->v));
        v->k = v->k2 = 1.0f;                          /* (its length is the sample's: the env only chokes) */
        v->env2 = 0.0f;
        if (!sm) {                                    /* an empty slot: nothing, the voice ends at once */
            v->env = 0.0f;
            break;
        }
        {   /* the pitch knob (40..88: +-24 semitones), its random a fifth of the others', the hit's transpose */
            float st = fm_clampf(knob(p, 1, rnd * 0.2f, &v->rng) * 127.0f - 64.0f, -24.0f, 24.0f) + semi;
            v->inc = fm_minf(((float)sm->rate / SR) * fm_exp2f(st * (1.0f / 12.0f)), 4.0f);
        }
        v->w = (int32_t)(fm_minf(k3, 0.99f) * (float)sm->n);   /* the start */
        v->a = (p[DP_K4] & 1u) ? -1.0f : 1.0f;
        v->len = v->a > 0.0f ? v->w : (int32_t)sm->n - 1;
        v->fr = 0.0f;
        break;
    }
    default:
        v->env = v->env2 = 0.0f;                      /* (the voice ends at once) */
        break;
    }
}

#ifdef PLAT_HOST
uint32_t (*drumline_host_clock)(void);           /* (the simulator's profiler: each key's time, drumline.h) */
uint32_t drumline_host_cost[DL_NSOUND][2];
#define DHC_T(v) uint32_t v = drumline_host_clock ? drumline_host_clock() : 0
#define DHC_ADD(k, j, v) do { if (drumline_host_clock) drumline_host_cost[k][j] += drumline_host_clock() - (v); } while (0)
#else
#define DHC_T(v)
#define DHC_ADD(k, j, v)
#endif
void drumline_hit(drumline_t *d, int sound, int vel, int pitch_semi, int short_gate, int long_tail)
{
    const uint8_t *p;
    dvoice_t *v;
    int mode, i;
    if (sound < 0 || sound >= DL_NSOUND)
        return;
    if (vel < 1) vel = 1;
    if (vel > 127) vel = 127;
    drumline_hitv[sound] = (uint8_t)(vel >= 127 ? 255 : vel * 2);
    p = d->par + TP_DRUM(sound, 0);
    mode = p[DP_MODE] % NPM;
    if (mode >= PM_CHOKE1)                            /* a choke group: the others of the group go */
        for (i = 0; i < NDVOICE; i++)
            if (d->v[i].on && d->v[i].mode == mode && d->v[i].sound != sound)
                fade_out(&d->v[i]);
    v = alloc(d, sound);
    {
        DHC_T(t0);
        start(d, v, sound, vel, pitch_semi, (short_gate ? HF_SHORT : 0) | (long_tail ? HF_LONG : 0), 1);
        DHC_ADD(sound, 1, t0);
    }
}


/* ---- one voice, m samples (<= SUB) of mono into t[] ---- */
static void render_voice(dvoice_t *v, smp_cache_t *sc, int ks, float *t, int m)
{
    int i;
    float env = v->env, k = v->k, env2 = v->env2, ph = v->ph, inc = v->inc, g = v->g;
    uint32_t rng = v->rng;
    switch (v->model) {
    case DM_SAMPLE: {                                 /* the sample, interpolated, forward or backward */
        const smp_t *sm = smp_get(v->sidx);           /* (0: the user bank is being rewritten: the voice stops) */
        int32_t pos = v->len;
        float fr = v->fr;
#if FM1B_SD
        if (sm && sc && ks >= 0) {                    /* a card sample past its start in flash: from its cache's stream */
            if (!sc->s && sc->w < 0)                  /* (a new hit: its cache just taken; forward only) */
                sc->st = (uint8_t)synth_cs_kit(ks, sm, v->a > 0.0f ? v->w : -1, inc);
            if (sc->st)
                cs_kit_live[ks] = 1;
        }
#else
        (void)ks;
#endif
        i = sm && sc && env > 0.0f ? smp_play(sc, sm, &pos, &fr, inc, v->a > 0.0f ? 1 : -1, v->w, (int32_t)sm->n, t, m) : 0;
        if (k == 1.0f) {
            float eg = env * g;
            for (int j = 0; j < i; j++)
                t[j] *= eg;
        } else
            for (int j = 0; j < i; j++) {
                t[j] *= env * g;
                env *= k;
            }
        if (i < m) {                                  /* its end (or its start, reversed): the voice ends */
            for (; i < m; i++)
                t[i] = 0.0f;
            env = 0.0f;
        }
        v->len = pos;
        v->fr = fr;
        env2 = 0.0f;
        break;
    }
    default:
        for (i = 0; i < m; i++)
            t[i] = 0.0f;
        env = 0.0f;
        break;
    }
    v->env = env;
    v->env2 = env2;
    v->ph = ph;
    v->rng = rng;
    v->age += (uint32_t)m;
    if (env < 1e-4f && env2 < 1e-4f)
        v->on = 0;
}


/* ---- the key's own stage: filter, drive, envelope, after the model ---- */
/* the key's envelope at t samples after the hit: a linear rise to the attack's end, flat to the hold's end,
 * then an exponential fall (none: decay off) */
static inline float key_env(const dvoice_t *v, float t)
{
    if (t < v->eatt)
        return t / v->eatt;
    if (t < v->ehold || v->edec == 0.0f)
        return 1.0f;
    return fm_expf(v->edec * (t - v->ehold));
}
/* the filter's envelope there, e the key's: its rise times the key's, or its own fall from the rise's end */
static float key_fenv(const dvoice_t *v, float t, float e)
{
    const float a = key_secs(v->fea) * SR;
    if (t < a)
        return t / a * (v->fed < 127 ? 1.0f : e);
    return v->fed < 127 ? fm_expf(-6.9078f * (t - a) / (fm_maxf(key_secs(v->fed), 0.001f) * SR)) : e;
}
/* m samples (<= SUB) of the voice's output in t[], in place (non-neutral keys: filter, drive, or envelope). */
static __attribute__((noinline)) void key_post_run(const uint8_t *p, dvoice_t *v, float *t, int m)
{
    int i, ft = p[DP_FTYPE] % NDF, filt = ft != DF_OFF, drv = p[DP_DRIVE] > 0;
    float e0 = v->eg, e1, de;
    if (ft != v->ftype) {                            /* another type: from rest */
        v->fz1 = v->fz2 = 0.0f;
        v->ftype = (uint8_t)ft;
    }
    uint32_t t1 = v->et + (uint32_t)m;
    if (!filt && !drv && v->eatt == 0.0f && v->edec == 0.0f) {
        v->et = t1;
        return;
    }
    e1 = key_env(v, (float)t1);
    de = (e1 - e0) * (1.0f / (float)m);
    if (filt) {                                      /* a TPT state-variable section, its cutoff on the envelope */
        /* cutoff 50 Hz .. 20 kHz, the envelope's reach +-6 octaves, Q 0.5 .. 10 */
        const int own = v->fea || v->fed < 127;
        const float f0 = own ? (float)v->feg * (1.0f / 65535.0f) : e0, f1 = own ? key_fenv(v, (float)t1, e1) : e1;
        float oct = (float)p[DP_CUT] * (8.64385619f / 127.0f) + ((float)p[DP_FENV] - 64.0f) * (6.0f / 64.0f) * 0.5f * (f0 + f1);
        float hz = 50.0f * fm_exp2f(oct), g, a1, a2, a3, k = 2.0f * fm_exp2f((float)p[DP_RES] * (-4.3f / 127.0f));
        float z1 = v->fz1, z2 = v->fz2;
        hz = hz > 0.45f * SR ? 0.45f * SR : hz < 20.0f ? 20.0f : hz;
        g = fm_tanf(FM_PI * hz / SR);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        for (i = 0; i < m; i++) {
            float x = t[i], v3 = x - z2, v1 = a1 * z1 + a2 * v3, v2 = z2 + a2 * z1 + a3 * v3;
            z1 = 2.0f * v1 - z1;
            z2 = 2.0f * v2 - z2;
            t[i] = ft == DF_LP ? v2 : ft == DF_HP ? x - k * v1 - v2 : k * v1;
        }
        v->fz1 = fm_flush(z1);
        v->fz2 = fm_flush(z2);
        v->feg = (uint16_t)(f1 * 65535.0f + 0.5f);
    }
    if (drv) {                                       /* gain 1..16; a peak of 0.5 (a drum's, about) keeps its level */
        float d = (float)p[DP_DRIVE] * (1.0f / 127.0f), dg = 1.0f + 15.0f * d * d, mk = 0.5f / tanh_r(0.5f * dg);
        for (i = 0; i < m; i++)
            t[i] = tanh_r(t[i] * dg) * mk;
    }
    if (e0 != 1.0f || e1 != 1.0f) {
        float e = e0;
        for (i = 0; i < m; i++) {
            e += de;
            t[i] *= e;
        }
    }
    v->eg = e1;
    v->et = t1;
    if (v->edec < 0.0f && (float)t1 > v->ehold && e1 < 1e-4f)
        v->on = 0;                                   /* the key's decay has run out: the voice ends */
}
static inline void key_post(const uint8_t *p, dvoice_t *v, float *t, int m)
{
    int ft = p[DP_FTYPE] % NDF;
    if (ft == DF_OFF && v->ftype == DF_OFF && !p[DP_DRIVE] && v->eatt == 0.0f && v->edec == 0.0f) {
        v->et += (uint32_t)m;
        return;
    }
    key_post_run(p, v, t, m);
}

/* the key's volume in dB: 0 silent, 1..76 = -30..0 dB, 76..127 = 0..+20 dB */
static float volume_lin(int v)
{
    if (v <= 0)
        return 0.0f;
    if (v < VOL0)
        return fm_db2lin((float)(v - VOL0) * (30.0f / (float)(VOL0 - 1)));
    return fm_db2lin((float)(v - VOL0) * (20.0f / (float)(127 - VOL0)));
}

/* the chunk's targets from par[]: volume, pan, the key's sends; ramped over m samples. A key muted at the mixer
 * (amute) fades out over ~5 ms, its output and its sends (v->mq: at once on a fresh voice) */
static void control(const uint8_t *par, dvoice_t *v, int m, uint32_t amute)
{
    const uint8_t *p = par + TP_DRUM(v->sound, 0);
    float a = (float)p[DP_PAN] * (1.0f / 127.0f), lin, l, r, s1, s2, im;
    const int mt = amute >> v->sound & 1u ? 255 : 0, st = (m * 255 + 219) / 220;
    lin = volume_lin(p[DP_VOLUME]);
    if (v->age == 0)
        v->mq = (uint8_t)mt;
    else if (v->mq != mt)
        v->mq = (uint8_t)(mt ? (v->mq + st > 255 ? 255 : v->mq + st) : (v->mq - st < 0 ? 0 : v->mq - st));
    if (v->mq)
        lin *= (float)(255 - v->mq) * (1.0f / 255.0f);
    l = lin * fm_sin_turns(0.25f * (1.0f - a));       /* constant power: cos, sin of a quarter turn */
    r = lin * fm_sin_turns(0.25f * a);
    s1 = lin * (float)p[DP_SEND1] * (1.0f / 127.0f);
    s2 = lin * (float)p[DP_SEND2] * (1.0f / 127.0f);
    if (v->age == 0) {                                /* a fresh voice starts at its gains */
        v->gl = l; v->gr = r; v->gs1 = s1; v->gs2 = s2;
    }
    im = 1.0f / (float)m;
    v->dgl = (l - v->gl) * im;
    v->dgr = (r - v->gr) * im;
    v->gs1 = s1;                                      /* the sends step: a send's zipper is buried in the effect */
    v->gs2 = s2;
}

/* ---- the dynamic filter ---- */
void drumline_filter(drumline_t *d, int type, int locut, int comp, int drive, int hicut)
{
    dynf_t *f = &d->f;
    float c = fm_clampf((float)comp * (1.0f / 127.0f), 0.0f, 1.0f);
    float dr = fm_clampf((float)drive * (1.0f / 127.0f), 0.0f, 1.0f);
    if (type != FT_DYNAMIC) {
        if (f->on) {                                  /* leaving: the states start clean next time */
            int i;
            for (i = 0; i < 8; i++)
                f->lo[i] = f->hi[i] = 0.0f;
            f->env = 0.0f;
            f->gain = 1.0f;
        }
        f->on = 0;
        return;
    }
    f->on = 1;
    f->lo_on = (uint8_t)(locut > 0);
    f->hi_on = (uint8_t)(hicut < 127);
    f->drv_on = (uint8_t)(drive > 0);
    /* low cut 20 Hz .. 2 kHz, hi cut 300 Hz .. 20 kHz; each one-pole's cutoff is raised a little so that
     * the pair in series is -3 dB at the frequency shown */
    f->lc = lp_c(20.0f * fm_exp2f((float)locut * (6.64f / 127.0f)) * 0.64f);
    f->hc = lp_c(300.0f * fm_exp2f((float)hicut * (6.06f / 127.0f)) * 1.55f);
    /* the compressor: the threshold falls to -24 dB, the ratio rises to 10:1, with make-up gain */
    f->thr = fm_db2lin(-24.0f * c);
    f->slope = 1.0f - 1.0f / (1.0f + 9.0f * c);
    f->makeup = fm_db2lin(18.0f * c);
    /* the drive: a tanh shape on the signal times 1..16 */
    f->drive = 1.0f + 15.0f * dr * dr;
    f->dcomp = 0.6f + 0.4f / f->drive;
}


/* a channel through the low cut (two one-poles' high-passes) or the hi cut (two low-passes), its states st[2] */
static void dynf_lo(float c, float *st, float *x, int m)
{
    float a0 = st[0], a1 = st[1];
    for (int i = 0; i < m; i++) {
        float y;
        a0 += c * (x[i] - a0);
        y = x[i] - a0;
        a1 += c * (y - a1);
        x[i] = y - a1;
    }
    st[0] = fm_flush(a0);
    st[1] = fm_flush(a1);
}
static void dynf_hi(float c, float *st, float *x, int m)
{
    float a0 = st[0], a1 = st[1];
    for (int i = 0; i < m; i++) {
        a0 += c * (x[i] - a0);
        a1 += c * (a0 - a1);
        x[i] = a1;
    }
    st[0] = fm_flush(a0);
    st[1] = fm_flush(a1);
}
/* m samples (<= SUB) of the dry pair and its two sends (mono) through the filter, in place: the sends as the pair (its
 * cuts, the compressor's gain the pair's, the drive) */
static __attribute__((noinline)) void dynf_run(dynf_t *f, float *l, float *r, float *s1, float *s2, int m)
{
    int i, c;
    float pk = 0.0f, g0 = f->gain, g1, dg;
    float *x[4] = {l, r, s1, s2};
    if (f->lo_on)
        for (c = 0; c < 4; c++)
            dynf_lo(f->lc, f->lo + 2 * c, x[c], m);
    if (f->hi_on)
        for (c = 0; c < 4; c++)
            dynf_hi(f->hc, f->hi + 2 * c, x[c], m);
    /* the compressor: a peak follower (instant up, ~100 ms down, stepped per sub-block), the gain
     * ramped across the block */
    for (i = 0; i < m; i++)
        pk = fm_maxf(pk, fm_maxf(fm_fabsf(l[i]), fm_fabsf(r[i])));
    if (pk > f->env)
        f->env = pk;
    else
        f->env += (pk - f->env) * (0.0073f * (float)m * (1.0f / 32.0f));
    g1 = f->makeup;
    if (f->env > f->thr)
        g1 *= fm_exp2f(-f->slope * fm_log2f(f->env / f->thr));
    f->gain = g1;
    dg = (g1 - g0) * (1.0f / (float)m);
    for (c = 0; c < 4; c += 2) {                 /* (the pair, then the sends) */
        float g = g0, *a = x[c], *b = x[c + 1];
        if (f->drv_on) {
            float dv = f->drive, dc = f->dcomp;
            for (i = 0; i < m; i++) {
                g += dg;
                a[i] = tanh_r(a[i] * g * dv) * dc;
                b[i] = tanh_r(b[i] * g * dv) * dc;
            }
        } else {
            for (i = 0; i < m; i++) {
                g += dg;
                a[i] *= g;
                b[i] *= g;
            }
        }
    }
}

/* a voice at a time over the whole call, then the bus a sub-block at a time: on the FM-1 the models' code runs from
 * the flash through a small cache, and a sub-block at a time every voice's code came in again for each one (a kit of
 * five models taking turns forty times a block). Each sample's sum is the voices' in the same order as
 * before, the bus sees the same sub-blocks in the same order: the same output. The buffers start at 0 (the bus
 * filters l / r in place) */
void drumline_render(drumline_t *d, float *l, float *r, float *s1, float *s2, uint32_t n)
{
    drumline_render_kick(d, l, r, s1, s2, 0, n);
}
void drumline_render_kick(drumline_t *d, float *l, float *r, float *s1, float *s2, float *kick, uint32_t n)
{
    uint32_t c, any = 0;
    int vi;
    for (vi = 0; vi < NDVOICE; vi++) {
        dvoice_t *v = &d->v[vi];
        for (c = 0; c < n && v->on; c += CR) {
            int m = (int)(n - c < CR ? n - c : CR), o;
            control(d->par, v, m, d->amute);
            for (o = 0; o < m && v->on; o += SUB) {
                float t[SUB];
                int mm = m - o < SUB ? m - o : SUB, i, from = 0;
                float *pl = l + c + o, *pr = r + c + o, *p1 = s1 + c + o, *p2 = s2 + c + o;
                float gl, gr, att, attk;
                const float gs1 = v->gs1, gs2 = v->gs2, dgl = v->dgl, dgr = v->dgr;
                if (v->wait > 0) {                    /* lag: the hit has not started yet */
                    if (v->wait >= mm) {
                        v->wait -= mm;
                        continue;
                    }
                    from = v->wait;
                    v->wait = 0;
                    for (i = 0; i < from; i++)
                        t[i] = 0.0f;
                }
                any |= 1u << ((c + (uint32_t)o) / SUB);
                {
                    DHC_T(t0);
                    render_voice(v, v->sci && d->sc_owner[v->sci - 1] == vi ? &d->sc[v->sci - 1] : 0,
                                 v->sci ? d->cs0 + v->sci - 1 : -1,
                                 t + from, mm - from);
                    key_post(d->par + TP_DRUM(v->sound, 0), v, t + from, mm - from);
                    DHC_ADD(v->sound, 0, t0);
                }
                gl = v->gl;
                gr = v->gr;
                att = v->att;
                attk = v->attk;
                for (i = 0; i < mm; i++) {
                    float x = t[i] * att;
                    att += attk;
                    if (att > 1.0f)
                        att = 1.0f;
                    gl += dgl;
                    gr += dgr;
                    pl[i] += x * gl;
                    pr[i] += x * gr;
                    p1[i] += x * gs1;
                    p2[i] += x * gs2;
                }
                if (kick && (v->sound == 0 || v->model == DM_KICK)) {   /* (the kicks again, alone: the first key or a
                                                       * kick model, as the master's PUMP hears them) */
                    float *pk = kick + c + o, a2 = v->att;
                    for (i = 0; i < mm; i++) {
                        pk[i] += t[i] * a2 * 0.70710678f;
                        a2 = fm_minf(a2 + attk, 1.0f);
                    }
                }
                v->gl = gl;
                v->gr = gr;
                v->att = att;
                if (!v->on) {
                    if (v->held && v->mode == PM_LOOP)   /* loop: from the start again while held */
                        start(d, v, v->sound, v->hvel, v->hpitch, v->hflags, 0);
                }
            }
        }
    }
    if (d->f.on)                                  /* the bus: the dynamic filter, a sub-block at a time where a voice
                                                   * sounded or its envelope still rings */
        for (c = 0; c < n; c += SUB) {
            int mm = (int)(n - c < SUB ? n - c : SUB);
            if ((any >> (c / SUB) & 1u) || d->f.env > 1e-5f)
                dynf_run(&d->f, l + c, r + c, s1 + c, s2 + c, mm);
        }
}

void drumline_amute(drumline_t *d, uint32_t keys) { d->amute = (uint16_t)keys; }
int drumline_sounding(const drumline_t *d)
{
    int i;
    for (i = 0; i < NDVOICE; i++)
        if (d->v[i].on)
            return 1;
    return 0;
}
int drumline_voices(const drumline_t *d)
{
    int i, n = 0;
    for (i = 0; i < NDVOICE; i++)
        n += d->v[i].on != 0;
    return n;
}
