/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 voices: sixteen voices playing fifteen engines (synth.h), each with two ADSRs, a filter (six
 * types), a character stage (five types: drive, fold, crush, ring, tilt), a steal fade and sends; per track an LFO, a mono stack, parameter locks and
 * performance offsets.
 *
 * Time runs in SY_CHUNK (64-sample) chunks: at a chunk boundary a voice reads its track's parameters
 * (the knob, or its lock, plus the LFO's offset on the destination) and turns them into the units the
 * sample loop wants (increments, envelope rates, gains); inside the chunk only the per-sample state
 * moves, and the filter's coefficients refresh every 16 samples. A render of any length splits itself
 * at those boundaries, and every voice carries its own position in the chunk, so a block rendered as
 * 100 + 156 frames equals one of 256, and voices 0..8 on one core and 8..16 on the other never share a
 * word that either writes: the track-level values they read (LFO, pump, wobble) are computed into
 * per-chunk slots by synth_prepare() before the block is split. The LFO's fade envelope is the
 * voice's own (it counts from its note), so it scales the track's slot values per voice.
 *
 * Levels: an engine's raw cycle peaks near 1; the amp envelope, velocity (0.25 + 0.75 vel^2), the
 * preset volume ((v/127)^2) and the mix level (v/127) bring a default note to about -9 dBFS, so a
 * chord of six leaves the master's limiter something to do but not much. Float, no libm (fastmath.h),
 * no malloc, no stack buffer over 128 bytes in the render path (the audio interrupt's stack).
 *
 * knit's unison is NuSaw's (the NuSaw plugin, Copyright (c) Charles Vestal, MIT; through its FM-1 port, fm1-nusaw):
 * the detune offsets and curve, the pans, the keytracked high-pass. cane and voile are Mutable Instruments Braids'
 * models (Copyright 2012 Emilie Gillet, MIT), ported in dsp/braids.h (MIT), included below. (MiniTraxFM: LOOM-8's acid
 * engine, X0X's TB-303 under GPL-3.0, left out; its engine number EG_ACID stays reserved.) */
#include "../seq/chords.h"
#include "synth.h"
#include "../diag.h"
#include "efx.h"
#include "fastmath.h"
#include "circuit.h"
#include "drumline.h"
#include "sample.h"
#include "wavetables.h"
#if FM1B_SD
#include "cards/cstream.h"
void cs_bounce(uint8_t *b, uint32_t n);          /* (base cards card.c: the pump's read buffer, ours while on the direct
                                                  * path; 0 its own again) */
int cs_bounce_held(const uint8_t *b);
#endif

#define SUB 16                                /* filter coefficient refresh, steal fade steps */
#define NCK 8                                 /* chunk slots a prepare may cover (n <= 512) */
#define STEAL_RATE (1.0f / (0.006f * SY_SR))  /* a stolen voice's fade, per sample: 6 ms from full level, less from
                                              * a quieter one (voice_subblock), at least STEAL_MIN */
#define STEAL_MIN 0.25f                        /* (1.5 ms) */
#define INV_SR (1.0f / SY_SR)
#define CHUNK_S ((float)SY_CHUNK / SY_SR)     /* a chunk in seconds */
#define BRIGHT_SLEW 0.13f                    /* a chunk's share of the way: about 10 ms to 1 / e */
#define SLEW_SNAP 0.002f                     /* nearer than this: there (the engine's prep stops being redone) */
/* the engine knobs that glide (~10 ms, BRIGHT_SLEW) rather than step a chunk at a time, bit i = TP_E1 + i: the
 * continuous ones; a choice (a model, a table, a ratio, the voices, the organ's switches, a sample) jumps */
static const uint8_t E_GLIDE[NENGINE] = {
    0xB, /* knit: wave, detune, width (not the voices) */  0xD, /* rayon: bright, edge, tine (not the ratio) */
    0xE, /* jacquard: scan, bend, ripple (not the table) */ 0x0, /* bellows: four switches */
    0xE, /* cane: timbre, color, damp */ 0xE,               /* voile: timbre, color, breath */
    0x0, 0x0, 0x0, 0x0,                                    /* sample, slice (where a note starts), the kit, midi */
    0x0,                                                   /* (acid: left out) */
    0xE,                                                   /* tulle: position, spray, scan (not the sample) */
    0xE,                                                   /* lace: not the material */
    0x8};                                                  /* tartan: detune (the chord's steps jump) */
static inline float glide_to(float from, float to)
{
    float d = to - from;
    return d < SLEW_SNAP && d > -SLEW_SNAP ? to : from + d * BRIGHT_SLEW;
}
/* the sample loops must be inlined into their callers (the compiler folds their constant arguments
 * away); left to itself it outlines the bigger ones, at a call with thirty spills a sub-block */
#if defined(__GNUC__) || defined(__clang__)
#define SY_INLINE static inline __attribute__((always_inline))
#else
#define SY_INLINE static inline
#endif

/* ------------------------------------------------------------------ names --- */
const char *const RL_NAME[NRL] = {"bass", "lead", "pad", "keys", "pluck", "bell", "stab", "strings", "brass", "voice",
                                  "chord", "fx", "drum", "loop"};
const char *const EG_NAME[NENGINE] = {"knit", "rayon", "jacquard", "bellows", "cane", "voile", "sample", "slice",
                                      "rytm", "midi", "acid", "tulle", "lace", "tartan", "multi",
                                      "trax"};
const char *const EG_KNOB[NENGINE][4] = {
    {"wave", "detune", "voices", "width"}, {"bright", "ratio", "edge", "tine"},     {"table", "scan", "bend", "ripple"},
    {"stops", "pedal", "rotor", "rate"},   {"model", "timbre", "color", "damp"},   {"model", "timbre", "color", "breath"},
    {"sample", "start", "length", "mode"}, {"sample", "slices", "pitch", "length"},  {"-", "-", "-", "-"},
    {"cc", "cc", "cc", "cc"},                    /* (midi: each knob named by its CC, tp_info_par) */
    {"wave", "accent", "slide", "tune"},  {"sample", "position", "spray", "scan"},
    {"material", "bright", "damp", "position"}, {"chord", "spread", "rotate", "detune"},
    {"inst", "vel", "tune", "mod"},              /* (circuit: a Circuit Tracks' macro knobs; 5..8: CIRCUIT_X_P) */
    {"osc", "osc mod", "amp env", "flt env"}};
/* each engine's plain sound (INIT), 0..127; bellows' four are discrete 1..8, knit's voices 1..7, the Braids engines'
 * models a name each (synth.h NCANE ...) */
static const uint8_t EG_DEF[NENGINE][4] = {{0, 20, 1, 0},  {40, 25, 0, 0}, {0, 40, 0, 0},  {3, 4, 2, 5},
                                           {0, 64, 64, 0}, {2, 0, 64, 0},  {5, 0, 127, SM_ONESHOT}, {SMP_BREAK, 1, 64, 127},
                                           {0, 0, 0, 0}, {64, 64, 64, 64}, {0, 64, 21, 64},   /* (acid: X0X's) */
                                           {SMP_TEXTURE, 40, 30, 0},        /* (tulle: the bowl, its texture) */
                                           {0, 64, 50, 30},                 /* (lace: a bar) */
                                           {6, 64, 0, 10},    /* (tartan: Chordism's major, as it was) */
                                           {0, 0, 64, 0},    /* (multi: no instrument, the note's velocity) */
                                           {0, 0, 0, 0}};    /* (circuit: circuit_default) */
static const char *const VMODE_N[4] = {"poly", "mono", "legato", "retrig"};
static const char *const FTYPE_N[NFT] = {"lp24", "ladder", "lp12", "hp12", "bp12", "off"};   /* FT_DYNAMIC: no
                                                                          * filter on a synth track; the kit's
                                                                          * bus filter (on/off of its own) on a
                                                                          * drum track, never shown by this name */
static const char *const LTYPE_N[NLT] = {"off", "wave", "wobble", "drift", "pump"};
static const char *const VSHAPE_N[5] = {"square", "sine", "ramp", "saw", "random"};   /* (random: a fresh
                                                                                       * value each cycle, held) */
static const char *const TSHAPE_N[5] = {"sine", "saw", "expo", "square", "blip"};
static const char *const LDEST_N[NLD] = {"synth", "envelope", "filter", "voice", "synth free", "env free", "filter free",
                                         "voice free"};
static const char *const MRUN_N[NLD] = {"per note", "free", "free", "free", "free", "free", "free", "free"};   /* a MIDI
                                                  * track's LFO: TP_LDEST 0 restarts on its notes, any other runs free */
static const char *const DUCK_N[DUCK_KICK + 1] = {"track 1", "track 2", "track 3", "track 4", "track 5", "track 6", "track 7",
                                       "track 8", "cond", "throws", "metro", "kicks"};   /* ("cond": as ALGORITHM's COND;
                                       * "conductor" did not fit the knob) */
static const char *const PLAYER_N[NPL] = {"off", "arp", "strum", "hold", "random"};
static const char *const ARPSPD_N[NARPSPD] = {"1/4D", "1/4", "1/8D", "1/4T", "1/8", "1/16D", "1/8T", "1/16", "1/16T", "1/32",
                                               "1/32T", "1/64"};
static const char *const ARPPAT_N[8] = {"up", "down", "bounce", "bounce+", "played", "random", "converge", "diverge"};
static const char *const ARPSTY_N[7] = {"off", "pedal", "thirds", "double", "skip", "swap", "hi pedal"};
static const char *const ARPGLD_N[3] = {"off", "low", "high"};
static const char *const ARPSTE_N[3] = {"mono", "narrow", "wide"};
static const char *const MPAT_N[4] = {"up", "down", "updown", "random"};
static const char *const BRAIN_N[NBM] = {"no", "diatonic", "transp", "harmony", "degree"};
static const char *const BEND_N[9] = {"off", "1", "2", "3", "4", "5", "6", "7", "octave"};
static const char *const WTNAME_N[WT_NTABLE + SMP_NWT] = {"shapes", "nasal", "grit", "vocal", "spiral", "fold", "octaves",
                                                "glass", "chirp",
    "U1", "U2", "U3", "U4", "U5", "U6", "U7", "U8", "U9", "U10", "U11", "U12", "U13", "U14", "U15", "U16"};   /* (the
                                                  * user wavetables: the sample bank's, smp_wt) */
static const char *const SYNC_N[LS_SYNC_N] = {"2/1", "1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64"};
static const char *const ENVP_N[4] = {"attack", "decay", "sustain", "release"};
static const char *const FLTP_N[5] = {"cutoff", "reso", "env", "keytrack", "low cut"};
static const char *const AMPP_N[4] = {"volume", "pitch", "pan", "insert 1"};
static const char *const OCT_N[5] = {"-2", "-1", "0", "+1", "+2"};
static const char *const EF_N[NEF] = {"off", "drive", "rat", "fold", "crush", "ring", "tilt", "tape", "sampler", "lofi",
                                     "tremolo", "phaser", "univibe", "chorus", "juno", "autowah", "delay", "rumble",
                                     "reverb", "gate"};   /* (dsp/efx.c EFX[]'s names: synth_test checks they agree) */
static const char *const SMODE_N[NSM] = {"one-shot", "loop", "reverse", "ping-pong"};
static const char *const SLICES_N[SL_NCOUNT] = {"4", "8", "16", "32", "custom"};
static const char *const DFTYPE_N[NDF] = {"off", "lp", "hp", "bp"};
/* ring: the modulator's ratios to the note, tone / 8 (dsp/efx.c RING_R) */
static const char *const RING_N[16] = {"0.25:1", "0.5:1", "0.75:1", "1:1", "1.25:1", "1.41:1", "1.5:1", "1.75:1", "2:1",
                                       "2.5:1", "2.76:1", "3:1", "3.5:1", "4:1", "5:1", "7:1"};   /* (as stack's ratio) */
/* the LFO's module / knob to a parameter index */
#define LX_EXT 8                      /* the most controls lfo_ext gives an engine (knit) */
/* a track's LFO on a control past its module's four (lfo_ext): [0] it is, [1] [2] the knob's range. Each voice's own
 * value moves, as a mod envelope's (lfo_lock). Beside the knobs' tables, not in synth_t: no room there (SYNTH_BYTES) */
#ifdef PLAT_HOST
static uint8_t lfo_x[NTRK][3];
#else
static uint8_t lfo_x[NTRK][3] __attribute__((section(".spare")));
#endif
static int lfo_ext(int engine, int mod, int n);
static const int16_t LD_TP[4][4] = {{TP_E1, TP_E2, TP_E3, TP_E4},
                                    {TP_A, TP_D, TP_S, TP_R},
                                    {TP_CUT, TP_RES, TP_FENV, TP_KTRK},
                                    {TP_VOLUME, LD_PITCH, TP_PAN, TP_CAMT}};

/* --------------------------------------------------------------- structs --- */
enum { ENV_OFF, ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN, ENV_RELEASE };
typedef struct { uint8_t stage; float level; } env_t;

/* a voice's chunk configuration: the parameters in sample-loop units */
typedef struct {
    float freq;                       /* Hz, after glide, bend, vibrato */
    float amp_ar, amp_dc, amp_sl, amp_rc, flt_ar, flt_dc, flt_sl, flt_rc;
    float cut_oct;                    /* log2(cutoff / 50 Hz) without the envelope */
    float fenv_oct;                   /* the filter envelope's reach, octaves */
    float kq;                         /* 1 / Q */
    float kres;                       /* the ladder's feedback 0..4 */
    float gl, gr;                     /* dry gains (pan, level, volume, velocity, wobble, pump) */
    float g1, g2;                     /* sends, relative to the dry level */
    float pitch_off;                  /* cents added to the note (bend, perf, vibrato, an LFO on pitch) */
    float e[4];                       /* the engine knobs 0..1 */
    float ek[4];                      /* the same, raw (the discrete knobs: 1..8, a table index) */
    float ex[23];                     /* the engine's derived values (eng_prep) */
    float cx[8];                      /* the character stage's values for the chunk (char_prep) */
    float cin[3];                     /* what cx[0..5] were made from (amount, tone, the ring's frequency) */
    uint8_t cin_type;                 /* and the type (0xFF: none yet) */
    uint8_t ftype, stereo, mute, eng;
    uint8_t ctype;                    /* the voice's stage running (efx.h EF_*: a slot's ring, or a dirt or a color off
                                       * the bus; EF_OFF: skipped, also at mix 0) */
    float hpk;                        /* the low cut's one-pole coefficient (TP_HPF; 0 off) */
} cfg_t;

typedef struct {
    uint8_t trk, held, engine, steal_phase;   /* held: the key is down; steal: 1 fading out */
    uint8_t note, pend_note, pend_vel, pend_held;
    uint32_t tag, pend_tag, age;
    float vel, pitch, pitch_cur, glide_k;     /* semitones; glide_k: the chunk's approach fraction */
    int16_t pend_glide;
    uint16_t pos;                     /* sample in the chunk */
    uint8_t ck;                       /* chunk slot since prepare */
    uint8_t nchunk;                   /* chunks so far (the slow refreshes count on it, not on the block size) */
    env_t amp, flt;                   /* stepped once a sub-block (SUB samples) */
    env_t me[2];                      /* the mod envelopes: stepped once a chunk (voice_chunk) */
    uint8_t fresh;                    /* configured mid-block: refresh the coefficients before the next sample;
                                       * bit 1: started since the last render, its first configuration due there */
    uint8_t vi;                       /* the voice's index (its sample cache, smp_vc) */
    float cost_m;                     /* its render's measured time, clock ticks a frame (a running mean; 0 none yet) */
    float amp_cur, amp_step;          /* the amp level, ramped inside the sub-block */
    float steal_gain, sg_step;
    float glc, grc, gl_step, gr_step; /* the dry gains, ramped */
    float a1, a2, a3, b1, b2, b3;     /* the filter's coefficients (TPT SVF, lp24's second stage; the ladder's g and k) */
    float fhz, fkq, fkres;            /* what they were made from (a held note's are its last sub-block's: kept) */
    float fco, flv, ffe;              /* and what fhz was (the cutoff, the filter envelope's level and reach) */
    uint8_t fty;
    float f[8];                       /* filter: ic1 ic2 jc1 jc2 of L, then R (the ladder: its four poles a side) */
    float hp[4];                      /* the low cut's two lows, L then R */
    float peak;
    float tsec;                       /* seconds since the note (the LFO's fade envelope counts on it) */
    uint32_t rng;
    cfg_t c;
    float env_in[8];                  /* the envelope knobs the coefficients were made from */
    float pan_in, pan_l, pan_r;       /* the pan the gains were made from, and those gains */
    float pitch_in, e_in[4];          /* the pitch and the knobs the frequency and increments were made from */
    float kp_w;                       /* knit_prep's pitch-free parts were made from: the width and the voices */
    int8_t kp_n;                      /* (0 or -1: none yet; knit_init) */
    uint8_t o2w;                      /* knit's osc 2: 0 osc 1's wave, 1 its own shape (o[9]), 2 triangle, 3 sine */
    uint8_t kanalog;                  /* knit's analog as set (0..127) */
    float kan_p, kan_c, kan_e;        /* its spread, drawn at each note (-1..1): pitch, cutoff, envelope times */
    float kan_w[2];                   /* its drift: two slow random walks (each about -1..1) */
    float kan_lp[2];                  /* its softer edges: a one-pole low-pass's state, L and R */
    uint8_t ksync, ksub, ksweep, kcross;   /* knit's Mod page as set: osc 2 synced to osc 1, the sub's type (KS_*), the
                                       * filter envelope's reach on osc 2 (semitones), osc 2's FM on osc 1 (0..127) */
    uint8_t kswto, k1cut;             /* its extras (SEL): the sweep on osc 1's width instead of osc 2's pitch
                                       * (TP_KSWTO), osc 1 turned down (TP_K1CUT, 0 full .. 127 silent) */
    float o[16];                      /* the engine's state */
    float cz[8];                      /* the character stage's: low-pass / hold L R, DC L R, phase, -, the
                                       * sampler's output filter L R (tape: cz[4..5] its wow's phases; ring:
                                       * cz[6] 1 once its amount glides, 0 a new note) */
} voice_t;
/* the sample engine's decoded windows (dsp/sample.h), a voice each: beside the struct, in RAM (the pool is
 * the scarcer); each is touched only by its own voice's render, on whichever core renders it */
static smp_cache_t smp_vc[NVOICE];
/* the sample engine's loop crossfades: a few caches for a voice's second read position while it crosses its loop
 * point (a voice finding none free jumps, as before): the voice holding each, NVOICE free */
#define SMP_NXF 4
static smp_cache_t smp_xc[SMP_NXF];
static uint8_t smp_xo[SMP_NXF] = {NVOICE, NVOICE, NVOICE, NVOICE};

#define NTP_LOCK TP_DRUM0             /* the synth's locks: the kit's own parameters never reach a voice */
#define NTP_LOCK2 (TP_DFE0 - TP_O2FINE)   /* and the ones after the kit's (knit's osc 2: fine, wave, shape), after them */
typedef struct {
    uint8_t lock[NTP_LOCK + NTP_LOCK2];
    perf_t perf;
    int16_t bend_c;
    uint8_t pb_snap;                  /* a note started: the performance pitch jumps to its value, no glide */
    float pb_last, pb_base, pb_step;  /* the performance pitch (cents), glided across a stretch's chunks from the
                                       * last stretch's value: bends and the warble smooth in long stretches */
    uint8_t mono_n, mono_note[8], mono_vel[8];
    uint32_t mono_tag[8];
    int8_t mono_voice;
    uint8_t mono_back;                /* a Circuit's mono: its note let go, the one still held struck again (synth_prepare) */
    float last_pitch;                 /* the previous note: poly glide starts here */
    float cost_m;                     /* its voices' measured time (voice_t cost_m): a new note's first guess */
    float stage_m;                    /* its bus's stage's (bus_out: the slots, the gains, the sends), the same way */
    float lfo_ph, lfo_sh, lfo_sm;     /* the LFO's phase, the drift's target and its slewed value */
    float duck, duck_hold;            /* the pump's level 0..1 and the hold time left, seconds */
    float lf_in, lf_out;              /* the fade envelope: seconds to fade in (or out), 0 = none */
    float lscale;                     /* the destination's range / 127: the offset in the knob's units */
    int16_t ldest;                    /* the resolved destination: a TP_* index, LD_PITCH or LD_NONE */
    int16_t me_p[2];                  /* the mod envelopes' targets (synth_prepare): a TP_* index, LD_PITCH or LD_NONE */
    uint8_t me_loop[2], me_lo[2], me_hi[2];   /* each loops; its target's range */
    uint8_t me_in[2][8];              /* what me_prepare made them from: the engine, its seven values (0xFF: not yet) */
    float me_c[2][4];                 /* its attack's step, decay's and release's multipliers a chunk, sustain */
    float me_amt[2];                  /* its offset at level 1 (the target's units; cents for pitch) */
    uint32_t rng;
    float loff[NCK], lpitch[NCK], lgain[NCK];   /* the chunk slots: offset (param units), cents, gain */
    /* its slots on its bus (bus_prepare's for the block, bus_out's; a kit's synth_kit_slots'), and on its voices */
    efx_slot_t sl[2];
    uint8_t nbus;                     /* its slots on the bus this block (0: no bus) */
    uint8_t nins;                     /* of them, not the dirt or the color (a tail: rumble's) */
    uint8_t wowon;                    /* a tape: its voices' wow (wowc) */
    uint8_t wetq;                     /* wet only's fade: its dry's cut, 0 none .. 255 all (bus_out; perf.mute bit 1) */
    float bus_g, bus_gn;              /* the bus's gain after the slots (the fader, the volume): the last block's, this one's */
    float bus_s1, bus_s2;             /* its sends */
    float wow[2], wowc[NCK];          /* tape's wow on its voices: one for the track (its phases, each chunk's cents) */
    uint16_t ins_tail;                /* blocks its slots ring on once its voices are done (rumble's tail) */
    const float *ins_in;              /* a kit's rumble: its kicks alone, what it hears (synth_kit_slots; 0 the track) */
} trk_t;

struct synth {
    uint8_t (*par)[NTP];
    float bpm;
    uint32_t counter;                 /* voice ages */
    uint16_t pos;                     /* chunk phase at the next prepare */
    uint8_t nck, max_voices;
    float load_pred;                  /* the load this block will reach, %: the last block's (synth_load_hint) and the
                                       * voices started since (find_voice); 0: not known (the host) */
    trk_t t[NTRK];
    voice_t v[NVOICE];
    float goff[NCK];                  /* the shared LFO's offset at each chunk of the block (knob units, +-127) */
    float g_ph, g_sh, g_now;          /* its phase, its random value, its value at the block's end (-1..1); a pump
                                       * (GS_PUMP) has neither: g_ph its hit's hold (s), g_sh its duck (1 at a hit) */
    uint32_t g_rng;                   /* (its random steps' generator)*/
    uint8_t grp[NVOICE];              /* this block: a voice on its track's bus, its track + 1 (bus_prepare; 0: on its own) */
    int8_t lead[NTRK];                /* each track's bus's first voice this block, which renders them all (-1 none) */
    int8_t split[NTRK];               /* a bus split across the cores this block: its pairs' slot (bus_sp), -1 none */
    float share;                      /* a core's part of a stretch's voices and kits, clock ticks a frame (synth_share) */
    uint8_t split_on;                 /* splitting allowed (synth_split: its caller joins, synth_bus_join) */
    volatile uint8_t g_reset;         /* restart at the next prepare (the transport started) */
    volatile uint8_t drum_trk;        /* the synth tracks in the drums group (bit t: a slice track's break), the engine's:
                                       * their voices render on the first core into the drums' sum, their buses whole */
};
uint32_t synth_load_steals;           /* new notes that took a sounding voice to stay inside LOAD_ADMIT (synth.h) */
#if FM1B_SD
volatile uint16_t synth_notes_cut[4]; /* notes cut for a new one: by its track's limit, by all voices busy (or the load), by
                                       * the card's budget, for want of ring room (synth.h SC_*; the Voices page) */
#define SY_CUT(k, n) (synth_notes_cut[k] += (n))
#else
#define SY_CUT(k, n) ((void)0)        /* (the standard build: no Voices page) */
#endif
#define CHOKE_CARD 0xFEu                         /* the same, choked to free its card ring (cs_ring_steal) */
#define CHOKE 0xFFu                              /* pend_note while no steal is pending: the voice choked (a cane string
                                                  * struck again at its pitch, synth_note_on): its release ~8 ms */
#if FM1B_SD
#else
#endif
_Static_assert(sizeof(struct synth) <= SYNTH_BYTES, "synth_t outgrew SYNTH_BYTES");
#ifdef PLAT_HOST
uint16_t synth_host_solo = 0xFFFFu;           /* the host's stems: bits 0-7 the tracks, 8 / 9 the FX returns */
int synth_sizeof(void) { return (int)sizeof(struct synth); }
#endif

volatile uint16_t synth_peak[NTRK];
const uint8_t *synth_cuts[NTRK + 1];
volatile synth_mod_t synth_mod = {.trk = 0xFFu, .of = NTRK, .mp = {-1, -1}};
uint32_t (*synth_clock)(void);
#if LOOM_DIAG                                         /* (a release leaves the profiler out: diag.h) */
volatile uint32_t synth_prof[2][SY_NPROF];
volatile uint32_t synth_vblk[NVOICE];                 /* each voice's time this block (the profiler; engine.c clears it) */
#endif
volatile uint8_t synth_vinfo[NVOICE];                 /* and what it was: engine | 32 started this block | 64 core 1 | 128 sounded */
#if LOOM_DIAG
volatile uint32_t synth_vworst[3];                   /* the slowest voice render since the reader cleared it: its time, its
                                                      * engine, its frames */
#endif

/* ------------------------------------------------------------ small maths --- */
static inline uint32_t xs(uint32_t *r)
{
    uint32_t x = *r;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *r = x;
    return x;
}
static inline float frand(uint32_t *r) { return (float)(int32_t)xs(r) * (1.0f / 2147483648.0f); }   /* -1..1 */
static inline float blep(float t, float dt, float idt)      /* the PolyBLEP residual at phase t, step dt */
{
    if (t < dt) {
        t *= idt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) * idt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}
static inline float wrap1(float p) { return p - fm_floorf(p); }
static inline float step1(float p, float d)      /* a phase accumulator: p + d wrapped to [0, 1), d < 1 */
{
    p += d;
    return p >= 1.0f ? p - 1.0f : p;
}
static inline float soft3(float x)               /* a cubic soft clip: linear near 0, flat at +-1.5 */
{
    x = fm_minf(fm_maxf(x, -1.5f), 1.5f);        /* (the FPU's max and min: two instructions; fm_clampf takes four) */
    return x - x * x * x * (4.0f / 27.0f);
}
static float env_seconds(float p) { return p < 0.001f ? 0.001f : 0.001f * fm_exp2f(p * 13.2877124f); }  /* 1 ms .. 10 s
                                                  * at 127, the same curve on to ~40 s at ENV_HI (p 146/127) */
/* the envelopes step once a sub-block of SUB samples: the attack's increment, the decay's and the
 * release's multiplier (to 0.1 % in secs) for that step */
static float env_rate(float secs) { return (float)SUB / (secs * SY_SR); }
static float env_coef(float secs) { return fm_expf(-6.9f * (float)SUB / (secs * SY_SR)); }
static float lfo_hz(int v, float bpm) { return efx_lfo_hz(v, bpm); }
static float me_coef(int v, float k)   /* a mod envelope's time v a chunk: exp(-k chunks / its seconds) */
{
    return fm_exp2f(-k * 1.44269504f * (float)SY_CHUNK / (env_seconds((float)v * (1.0f / 127.0f)) * SY_SR));
}   /* (dsp/efx.c: the slots' rates too) */
/* the LFO's fade envelope knob (synth.h): seconds to fade in, or to fade out */
static void fade_secs(int v, float *in, float *out)
{
    *in = *out = 0.0f;
    if (v < 64)
        *in = (float)(64 - v) * (3.0f / 64.0f);
    else if (v > 64)
        *out = fm_maxf((float)(127 - v) * (3.0f / 63.0f), 0.05f);
}

static inline void env_step(env_t *e, float ar, float dc, float sl, float rc)
{
    switch (e->stage) {
    case ENV_ATTACK:
        e->level += ar;
        if (e->level >= 1.0f) {
            e->level = 1.0f;
            e->stage = ENV_DECAY;
        }
        break;
    case ENV_DECAY:
        e->level = sl + (e->level - sl) * dc;
        if (e->level <= sl + 0.0001f) {
            e->level = sl;
            e->stage = ENV_SUSTAIN;
        }
        break;
    case ENV_SUSTAIN: e->level = sl; break;
    case ENV_RELEASE:
        e->level *= rc;
        if (e->level < 0.0001f) {
            e->level = 0.0f;
            e->stage = ENV_OFF;
        }
        break;
    default: e->level = 0.0f; break;
    }
}

/* ----------------------------------------------------------- parameters --- */
static inline int P(const synth_t *s, int trk, int p)      /* the knob, or its lock */
{
    uint8_t l = s->t[trk].lock[p];
    return l != LOCK_NONE ? l : s->par[trk][p];
}
static inline int lock_at(int p)                           /* a parameter's place in lock[], -1 none */
{
    return p >= 0 && p < NTP_LOCK ? p : p >= TP_O2FINE && p < TP_DFE0 ? NTP_LOCK + p - TP_O2FINE : -1;
}
static inline int P2(const synth_t *s, int trk, int p)     /* P for one past the kit's (TP_O2FINE on) */
{
    uint8_t l = s->t[trk].lock[NTP_LOCK + p - TP_O2FINE];
    return l != LOCK_NONE ? l : s->par[trk][p];
}
/* the effective value: the LFO adds to its destination (clamped to the byte; the knob's own range is
 * applied by the engine that reads it) */
static inline float pf(const synth_t *s, int trk, int p, int dest, float off)
{
    float x = (float)P(s, trk, p);
    if (p == dest)
        x = fm_clampf(x + off, 0.0f, 127.0f);
    return x;
}

/* ----------------------------------------------------------- the engines --- */
/* each: eng_prep() turns c.e[] / c.ek[] and c.freq into c.ex[] once a chunk (or after a steal);
 * eng_run() writes m <= SUB raw samples to xl (and xr when c.stereo); the amplitude of a cycle is
 * about 1; eng_chunk() moves the engine's own slow parts every chunk */
static void knit_init(voice_t *v);
static void eng_init(voice_t *v)
{
    int i;
    for (i = 0; i < 16; i++)
        v->o[i] = 0.0f;
    smp_cache_reset(&smp_vc[v->vi % NVOICE]);
    for (i = 0; i < SMP_NXF; i++)                /* (a crossfade it held: free) */
        if (smp_xo[i] == v->vi)
            smp_xo[i] = NVOICE;
    if (v->engine == EG_KNIT)
        knit_init(v);
}

/* a rising saw crossfading into a pulse that is low first and high after pw: the two in step, so the
 * morph keeps its level (a pulse high first would cancel the saw's fundamental halfway). The pulse's
 * second edge sits at p + 1 - pw in (0.5, 2): its wrap is a compare (the same bits as wrap1's floor) */
/* saw .. pulse by mix (0..1, > 0 here) at width pw, PolyBLEP'd: a pulse is a saw less the saw a width on (q =
 * p + 1 - pw, wrapped), plus 1 - 2 pw, so the blend is 2 p - 2 mix q + (2 mix (1 - pw) - 1), less the saw's residual
 * at p, plus mix the residual at q. k: its constants (saw_pulse_k) */
typedef struct { float a, m2, c, mix; } sawp_t;
static inline sawp_t saw_pulse_k(float pw, float mix)
{
    sawp_t k = {1.0f - pw, 2.0f * mix, 2.0f * mix * (1.0f - pw) - 1.0f, mix};
    return k;
}
SY_INLINE float saw_pulse(float p, float dt, float idt, sawp_t k)
{
    float q = p + k.a;
    q = q >= 1.0f ? q - 1.0f : q;
    return 2.0f * p - k.m2 * q + k.c - blep(p, dt, idt) + k.mix * blep(q, dt, idt);
}
/* wavetable: a frame crossfade (scan) through one of nine tables (or a user wavetable of the sample bank's, past
 * them: 2..32 frames, sample.h SMP_E_WT), bend bends the phase (symmetry), ripple phase-modulates it by a second
 * oscillator that climbs from a slow wobble to the note's own rate */
const int8_t *(*volatile smp_wt_far)(int k, int *frames, const char **name) = smp_wt;   /* (the render's code in RAM
                                                  * reaches the flash through a pointer: size_fns.py) */
/* the nine tables (WT_NTABLE x WT_NFRAME x WT_N), 0 while the FM-1 does not hold them: the app sets it (res_load, main
 * loop), from the resource region. The render reads it on either core, once a chunk (wt_tab), so a chunk reads one
 * table or the other whole */
#if defined FM1B_RES && FM1B_RES
const int8_t *volatile synth_wt;
#else
const int8_t *volatile synth_wt = &WT[0][0][0];
#endif
const uint32_t synth_wt_len = WT_NTABLE * WT_NFRAME * WT_N;
int wt_missing(int t) { return t < WT_NTABLE && !synth_wt; }
static const int8_t *wt_tab(int t, int *nf)      /* table t's frames (WT_N each), *nf how many (2 at least): past the user
                                                  * ones there (none, the bank being written): the last built-in, as any
                                                  * value past the tables was before them. Never 0: without the tables,
                                                  * WT_BASIC's two frames */
{
    const int8_t *w = synth_wt;
    if (t >= WT_NTABLE) {
        const int8_t *u = smp_wt_far(t - WT_NTABLE, nf, 0);
        if (u)
            return u;
        t = WT_NTABLE - 1;
    }
    *nf = w ? WT_NFRAME : 2;
    return w ? w + (t < 0 ? 0 : t) * (WT_NFRAME * WT_N) : WT_BASIC[0];
}
static void wt_prep(voice_t *v)
{
    cfg_t *c = &v->c;
    int nf;
    float pos, fr, dr = c->e[3];
    c->ex[1] = fm_clampf(fm_floorf(c->ek[0] + 0.5f), 0.0f, (float)(WT_NTABLE + SMP_NWT - 1));
    (void)wt_tab((int)c->ex[1], &nf);
    pos = c->e[1] * (float)(nf - 1), fr = fm_floorf(pos);
    c->ex[0] = fm_minf(c->freq * INV_SR, 0.45f);
    c->ex[2] = fm_minf(fr, (float)(nf - 2));
    c->ex[3] = pos - c->ex[2];
    c->ex[4] = 0.5f + c->e[2] * 0.45f;           /* the warp point: 0.5 = straight */
    c->ex[5] = dr > 0.001f ? c->freq * fm_exp2f(-7.0f + 8.0f * dr) * INV_SR : 0.0f;   /* 1/128 .. 2x the note */
    c->ex[6] = dr * dr * 0.6f;                   /* depth, turns */
    c->stereo = 0;
}
static __attribute__((noinline)) void wt_run(voice_t *v, float *xl, float *xr, int m)
{
    const cfg_t *c = &v->c;
    int nf, fr = (int)c->ex[2];
    const int8_t *base = wt_tab((int)c->ex[1], &nf);
    const int8_t *ta = base + (fr < nf - 1 ? fr : nf - 2) * WT_N, *tb = ta + WT_N;   /* (a table changed since its prep:
                                                  * within its frames) */
    float p = v->o[0], mp = v->o[1], d = c->ex[0], md = c->ex[5], fb = c->ex[3], w = c->ex[4];
    float ka = 0.5f / w, kb = 0.5f / (1.0f - w), depth = c->ex[6];
    int i;
    (void)xr;
    for (i = 0; i < m; i++) {
        float q, s, fa, a, b;
        int k;
        p = step1(p, d);
        q = p < w ? p * ka : 0.5f + (p - w) * kb;
        if (md > 0.0f) {
            mp = step1(mp, md);
            q = wrap1(q + depth * fm_sin_turns(mp));
        }
        s = q * (float)WT_N;
        k = (int)s;
        fa = s - (float)k;
        k &= WT_N - 1;
        a = (float)ta[k] + ((float)ta[(k + 1) & (WT_N - 1)] - (float)ta[k]) * fa;
        b = (float)tb[k] + ((float)tb[(k + 1) & (WT_N - 1)] - (float)tb[k]) * fa;
        xl[i] = (a + (b - a) * fb) * (1.0f / 128.0f);
    }
    v->o[0] = p;
    v->o[1] = mp;
}

_Static_assert(WT_FRAMES == WT_NFRAME, "synth.h's WT_FRAMES");
float wt_value(int t, float scan, float ph)
{
    int nf;
    const int8_t *base = wt_tab(t, &nf);
    float pos = fm_clampf(scan, 0.0f, 1.0f) * (float)(nf - 1), fr = fm_minf(fm_floorf(pos), (float)(nf - 2));
    const int8_t *ta = base + (int)fr * WT_N, *tb = ta + WT_N;
    float s = (ph - fm_floorf(ph)) * (float)WT_N, fa, a, b;
    int k = (int)s;
    fa = s - (float)k;
    k &= WT_N - 1;
    a = (float)ta[k] + ((float)ta[(k + 1) & (WT_N - 1)] - (float)ta[k]) * fa;
    b = (float)tb[k] + ((float)tb[(k + 1) & (WT_N - 1)] - (float)tb[k]) * fa;
    return (a + (b - a) * (pos - fr)) * (1.0f / 128.0f);
}

/* a sine, sin(2 pi ph) for any phase: folded to a quarter turn, then a degree-7 polynomial in turns (max error
 * 7.4e-7, -123 dB; fitted on [-1/4, 1/4]). About half the multiplies of fastmath's fm_sin_turns (2 pi, then degree 13),
 * which rayon calls two or three times a sample */
static inline float sin_q7(float ph)
{
#if FM_CX
    return fm_sin_turns(ph);
#else
    float x = ph - fm_floorf(ph + 0.5f), x2;
    if (x > 0.25f)
        x = 0.5f - x;
    else if (x < -0.25f)
        x = -0.5f - x;
    x2 = x * x;
    return x * (((-7.099341583e+01f * x2 + 8.134076691e+01f) * x2 - 4.133714294e+01f) * x2 + 6.283164024e+00f);
#endif
}

/* knit's unison: the voices' detune offsets by pairs (n / 2), the JP-8000's table at six or seven (after NuSaw,
 * the NuSaw plugin, MIT, and its FM-1 port fm1-nusaw: brocade's, the supersaw this replaces); NuSaw's detune curve
 * (fine at first, wide at the end); and its keytracked high-pass (12 dB at a third of the note, the JP-8000's), which
 * keeps a unison's beating out of the bass */
static const float KNIT_COEF[4][7] = {
    {0.0f},
    {0.0f, 1.0f, -1.0f},
    {0.0f, 1.0f / 3.0f, -1.0f / 3.0f, 1.0f, -1.0f},
    {0.0f, 128.0f / 720.0f, -128.0f / 720.0f, 408.0f / 720.0f, -412.0f / 720.0f, 704.0f / 720.0f, -1.0f}};
static inline float knit_detune(float x)
{
    if (x < 0.1f)
        return x * 0.2f;
    if (x < 0.5f)
        return 0.02f + (x - 0.1f) * 0.575f;
    return 0.25f + (x - 0.5f) * 1.5f;
}
static __attribute__((noinline)) void knit_hp(float *x, float *lo, float *bp, float f, int m)
{
    float l = *lo, b = *bp;
    int i;
    for (i = 0; i < m; i++) {
        float h = x[i] - l - 1.4f * b;
        b += f * h;
        l += f * b;
        x[i] = h;
    }
    *lo = fm_flush(l);
    *bp = fm_flush(b);
}
/* knit: the everyday subtractive voice. wave: saw (0) .. square (the middle) .. a 10 % pulse (saw_pulse:
 * the LFO on it is PWM); voices 1..7: a unison of that wave, detuned by the JP-8000's offsets (KNIT_COEF) as detune opens, each pair across the field as width opens, all at one power (1 / sqrt n); at one voice
 * detune is a drift instead, the pitch wandering slowly (up to +-12 cents, a fresh target every ~0.4 s). Its Osc 2
 * page (TP_X1, TP_O2FINE, TP_O2WAVE, TP_O2SHAPE): osc 2, one more of the wave at an interval (+-24 semitones about
 * 64), its fine tune, its own wave and shape, detune also tuning it up to 20 cents above the interval (two oscillators
 * beating, at any number of voices); its Levels page (TP_X2..X4, KNIT_X_P): osc 2's level (0 off),
 * sub, a sine an octave down; noise. A unison's beating is kept out of the bass by brocade's keytracked high-pass.
 * o[0..6] the voices' phases (random at the start), o[7] osc 2's, o[8] the sub's, o[9] osc 2's own shape (0..1, as
 * voice_chunk read it: voice_t o2w says whether it counts), o[10] the drift (cents) and o[11]
 * its target, o[12..15] the high-pass (low and band, L then R). ex[0] the increment, ex[1] the detune's, ex[2] the
 * voices, ex[3] the pulse's mix, ex[4] its width, ex[5..10] the pairs' L and R gains, ex[11] the high-pass's, ex[12]
 * a voice's gain, ex[13] osc 2's increment, ex[14] its gain, ex[15] the sub's increment, ex[16] its gain, ex[17]
 * the noise's, ex[18..21] the second page's knobs (voice_chunk), ex[22] the drift's factor (knit_chunk). */
#define KNIT_MAX 7
#define KNIT_OSC2_DETUNE (20.0f / 1200.0f)      /* detune at full: osc 2 that many octaves (20 cents) above its interval */
static void knit_prep(voice_t *v)
{
    cfg_t *c = &v->c;
    int n = (int)fm_clampf(fm_floorf(c->ek[2] + 0.5f), 1.0f, (float)KNIT_MAX), M = n / 2, k;
    float f = c->freq * INV_SR, w = c->e[3];
    c->ex[0] = fm_minf(f, 0.45f);
    c->ex[1] = n > 1 ? f * 0.1102f * knit_detune(c->e[1]) : 0.0f;
    c->ex[2] = (float)n;
    if (c->e[0] < 0.5f) {                        /* saw .. square */
        c->ex[3] = c->e[0] * 2.0f;
        c->ex[4] = 0.5f;
    } else {                                     /* square .. a 10 % pulse */
        c->ex[3] = 1.0f;
        c->ex[4] = 0.5f - (c->e[0] - 0.5f) * 0.8f;
    }
    const int kp_fresh = v->kp_n <= 0;           /* (no cache yet: knit_init, or a voice never prepared) */
    if (kp_fresh || v->kp_n != n || v->kp_w != w) {   /* (the pairs' gains and a voice's: only when width or voices moved;
                                                  * the tape's wow moves the pitch every chunk) */
        for (k = 1; k <= 3; k++) {               /* pair k: its upper voice towards the right, its lower the left */
            float a = (1.0f + (M ? (float)(k < M ? k : M) / (float)M * w : 0.0f)) * 0.78539816f;
            c->ex[3 + 2 * k] = fm_cosf(a) * 1.41421356f;
            c->ex[4 + 2 * k] = fm_sinf(a) * 1.41421356f;
        }
        c->ex[12] = fm_rsqrtf((float)n);
        v->kp_n = (int8_t)n;
        v->kp_w = w;
    }
    c->ex[11] = fm_minf(2.07345f * f, 0.9f);    /* the high-pass at a third of the note (brocade's) */
    if (c->ex[19] > 0.0f || v->kcross)           /* osc 2's increment: only when it sounds (its level: ex[14]; a
                                                  * level turned up moves a knob, so this runs again) or moves osc 1 */
        c->ex[13] = fm_minf(f * fm_exp2f((c->ex[18] - 64.0f) * (1.0f / 12.0f) + c->e[1] * KNIT_OSC2_DETUNE), 0.45f);
    c->ex[14] = c->ex[19] * (1.0f / 127.0f);
    c->ex[15] = f * 0.5f;
    c->ex[16] = c->ex[20] * (1.0f / 127.0f);
    c->ex[17] = c->ex[21] * (0.5f / 127.0f);
    if (c->ex[22] <= 0.0f)
        c->ex[22] = 1.0f;
    c->stereo = w > 0.001f && n > 1;
}
static void knit_chunk(voice_t *v)                 /* the drift at one voice: toward a fresh target, slowly */
{
    cfg_t *c = &v->c;
    if (v->kanalog)                              /* analog's drift: two random walks pulled back to 0 (~0.5 s, ~0.3 s) */
        for (int j = 0; j < 2; j++)
            v->kan_w[j] += -v->kan_w[j] * (j ? 0.005f : 0.003f) + frand(&v->rng) * (j ? 0.17f : 0.134f);
    float depth = c->ex[2] < 1.5f ? c->e[1] * 12.0f : 0.0f;
    if (depth <= 0.0f) {
        c->ex[22] = 1.0f;
        return;
    }
    if ((v->nchunk & 255) == 0)                  /* (~0.4 s) */
        v->o[11] = (float)(int32_t)xs(&v->rng) * (1.0f / 2147483648.0f) * depth;
    v->o[10] += (v->o[11] - v->o[10]) * 0.01f;
    c->ex[22] = fm_exp2f(v->o[10] * (1.0f / 1200.0f));
}
/* one oscillator into the buffers (set: first, or added), a run at a time: between its edges (the saw's wrap at 1,
 * the pulse's where q = p + 1 - pw wraps) the wave is a plain ramp, and the PolyBLEP's residuals are 0 but on the
 * samples beside an edge (blep: t < dt after it, t > 1 - dt before it). So a run whose samples are all clear of the
 * edges goes without the edge tests and residuals (a pad's note at 110 Hz: 2 such samples in 400), and the samples
 * near an edge take the full path. The same samples as knit_osc's: a residual of 0 changes nothing, and a run is
 * found one sample short, so rounding never puts an edge's sample in it. */
SY_INLINE void knit_osc_seg(float *ph, float d, float pw, float mix, float gl, float gr, float *xl, float *xr, int m,
                          const int stereo, const int first)
{
    float p = *ph, id = 1.0f / d;
    sawp_t k = saw_pulse_k(pw, mix);
    const int pulse = mix > 0.0f;
    int i = 0;
    while (i < m) {
        float pn = p + d;
        if (pn >= d && pn <= 1.0f - d && !(pulse && pn > pw - d && pn < pw + d)) {   /* clear of the edges */
            float lim = pulse && pn < pw ? pw - d : 1.0f - d, fr = (lim - p) * id;
            int run = (fr > (float)(m - i + 1) ? m - i + 1 : (int)fr) - 1, j;
            if (run >= 1) {
                if (!pulse) {
                    for (j = 0; j < run; j++, i++) {
                        float x;
                        p += d;
                        x = 2.0f * p - 1.0f;
                        if (first) {
                            xl[i] = x * gl;
                            if (stereo)
                                xr[i] = x * gr;
                        } else {
                            xl[i] += x * gl;
                            if (stereo)
                                xr[i] += x * gr;
                        }
                    }
                } else {
                    const int hi = pn >= pw;             /* (q has wrapped: the run is all past the pulse's edge) */
                    for (j = 0; j < run; j++, i++) {
                        float x, q;
                        p += d;
                        q = p + k.a;
                        if (hi)
                            q = q - 1.0f;
                        x = 2.0f * p - k.m2 * q + k.c;
                        if (first) {
                            xl[i] = x * gl;
                            if (stereo)
                                xr[i] = x * gr;
                        } else {
                            xl[i] += x * gl;
                            if (stereo)
                                xr[i] += x * gr;
                        }
                    }
                }
                continue;
            }
        }
        {   /* beside an edge: the full path */
            float x;
            p = step1(p, d);
            x = !pulse ? 2.0f * p - 1.0f - blep(p, d, id) : saw_pulse(p, d, id, k);
            if (first) {
                xl[i] = x * gl;
                if (stereo)
                    xr[i] = x * gr;
            } else {
                xl[i] += x * gl;
                if (stereo)
                    xr[i] += x * gr;
            }
            i++;
        }
    }
    *ph = p;
}
/* osc 2's triangle (its corners rounded by the PolyBLAMP: the saw's PolyBLEP integrated; the scale found by measuring the
 * aliasing) or sine (sin_q7), added */
static inline float blamp(float t, float dt, float idt)
{
    if (t < dt) {
        t = t * idt - 1.0f;
        return -t * t * t * (1.0f / 3.0f);
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) * idt + 1.0f;
        return t * t * t * (1.0f / 3.0f);
    }
    return 0.0f;
}
static __attribute__((noinline)) void knit_osc2_smooth(float *ph, float d, float g, float *xl, float *xr, int m, int stereo, int sine)
{
    float p = *ph, id = 1.0f / d;
    for (int i = 0; i < m; i++) {
        float x;
        p = step1(p, d);
        if (sine)
            x = sin_q7(p);
        else {
            float q = p < 0.5f ? p + 0.5f : p - 0.5f;
            x = (p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p) + 5.0f * d * (blamp(p, d, id) - blamp(q, d, id));
        }
        xl[i] += x * g;
        if (stereo)
            xr[i] += x * g;
    }
    *ph = p;
}
/* osc 2 alone into x[] (gain 1): the Mod page's path, synced to osc 1 (sync: its phase reset where osc 1's centre
 * voice wraps, pm its phase and dm its step this call) or not. Its own edges and the sync's jumps are PolyBLEP'd from
 * the wave's plain values (a jump h at t of a sample before sample i: h/2 * (2t - t^2 - 1) on i, h/2 * (t - 1)^2 on
 * i - 1, inside this call); the triangle's corners left as they are */
static float o2_plain(float p, int w, float m2, float a, float c)   /* osc 2's wave at phase p, no BLEP (m2, a, c:
                                                                     * saw_pulse_k's) */
{
    if (w == 3)
        return sin_q7(p);
    if (w == 2)
        return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
    {
        float q = p + a;                         /* (the pulse: q = p + 1 - pw, wrapped) */
        if (q >= 1.0f)
            q -= 1.0f;
        return 2.0f * p - m2 * q + c;
    }
}
static inline void blep_at(float *x, int i, float h, float t)   /* a jump h, t of a sample before sample i */
{
    x[i] += h * 0.5f * (2.0f * t - t * t - 1.0f);
    if (i)
        x[i - 1] += h * 0.5f * (t - 1.0f) * (t - 1.0f);
}
static __attribute__((noinline)) void knit_osc2_mod(voice_t *v, float d, float pm, float dm, int sync, float m2,
                                                    float w2, float *x, int m)
{
    const int w = v->o2w > 1 ? v->o2w : 0, edges = w == 0, pulse = edges && m2 > 0.0f;
    const float a = 1.0f - w2, mm = 2.0f * m2, c = mm * (1.0f - w2) - 1.0f, id = 1.0f / d;   /* (saw_pulse_k's) */
    float p = v->o[7];
    for (int i = 0; i < m; i++) {
        float pu = p + d, ts = -1.0f, pe = pu;   /* (unwrapped; ts: since osc 1's wrap, -1 none) */
        if (sync) {
            pm += dm;
            if (pm >= 1.0f) {
                pm -= 1.0f;
                ts = pm / dm;
                pe = pu - ts * d;                /* osc 2's phase (unwrapped) when osc 1 wrapped */
            }
        }
        x[i] = 0.0f;
        if (edges && pe >= 1.0f)                 /* its own wrap (before the sync's, if any) */
            blep_at(x, i, -2.0f, (pu - 1.0f) * id);
        if (pulse) {                             /* its pulse's edge: q = p + 1 - w2 wrapping */
            if (p < w2 && pe >= w2)
                blep_at(x, i, mm, (pu - w2) * id);
            else if (pe >= 1.0f + w2)
                blep_at(x, i, mm, (pu - 1.0f - w2) * id);
        }
        if (ts >= 0.0f) {                        /* the sync: from where it was to the wave's start */
            float pw_ = pe >= 1.0f ? pe - 1.0f : pe;
            blep_at(x, i, o2_plain(0.0f, w, mm, a, c) - o2_plain(pw_, w, mm, a, c), ts);
            p = ts * d;
        } else
            p = pu >= 1.0f ? pu - 1.0f : pu;
        x[i] += o2_plain(p, w, mm, a, c);
    }
    v->o[7] = p;
}
/* one of osc 1's voices with its frequency moved by osc 2 each sample (cross: x2 the FM's source, ix its depth): the
 * full path every sample (the step moves, so no runs) */
static __attribute__((noinline)) void knit_osc_fm(float *ph, float d, float pw, float mix, float gl, float gr, float *xl,
                                                  float *xr, int m, int stereo, int first, const float *x2, float ix)
{
    float p = *ph;
    sawp_t k = saw_pulse_k(pw, mix);
    const int pulse = mix > 0.0f;
    for (int i = 0; i < m; i++) {
        float dd = fm_clampf(d * (1.0f + ix * x2[i]), 1e-6f, 0.45f), id = 1.0f / dd, x;
        p = step1(p, dd);
        x = !pulse ? 2.0f * p - 1.0f - blep(p, dd, id) : saw_pulse(p, dd, id, k);
        if (first) {
            xl[i] = x * gl;
            if (stereo)
                xr[i] = x * gr;
        } else {
            xl[i] += x * gl;
            if (stereo)
                xr[i] += x * gr;
        }
    }
    *ph = p;
}
/* knit's Mod page, out of line (knit_loop is made twice, mono and stereo): osc 2 alone into x2 (synced, swept), the
 * FM depth cross asks for (0: none); osc 2 added at its level; the sub a square an octave or two down or a narrow pulse
 * two down (the SH-101's), with the noise */
static __attribute__((noinline)) float knit_mod_osc2(voice_t *v, float d0, float mix, float pw, float dr, float *x2,
                                                     int m)
{
    const cfg_t *c = &v->c;
    float m2 = mix, w2 = pw;
    float d2 = fm_clampf(c->ex[13] * dr * (v->ksweep && !v->kswto ? fm_exp2f((float)v->ksweep * (1.0f / 12.0f) *
                                                                             v->flt.level) : 1.0f), 1e-6f, 0.45f);
    if (v->o2w == 1) {                           /* (its own shape: as knit_prep makes osc 1's) */
        float s2 = v->o[9];
        m2 = s2 < 0.5f ? s2 * 2.0f : 1.0f;
        w2 = s2 < 0.5f ? 0.5f : 0.5f - (s2 - 0.5f) * 0.8f;
    }
    knit_osc2_mod(v, d2, v->o[0], d0, v->ksync, m2, w2, x2, m);
    return (float)(v->kcross * v->kcross) * (6.0f / (127.0f * 127.0f));
}
static __attribute__((noinline)) void knit_add(const float *x, float g, float *xl, float *xr, int m, int stereo)
{
    for (int i = 0; i < m; i++) {
        xl[i] += x[i] * g;
        if (stereo)
            xr[i] += x[i] * g;
    }
}
static __attribute__((noinline)) void knit_sub_sq(voice_t *v, float *xl, float *xr, int m, int stereo, float dr)
{
    const cfg_t *c = &v->c;
    const int lo = v->ksub >= KS_LOW_SQUARE;
    float p = v->o[8], d = fm_minf(c->ex[15] * dr * (lo ? 0.5f : 1.0f), 0.45f), id = 1.0f / d;
    float gs = c->ex[16] * 0.7f, gn = c->ex[17];
    sawp_t ks = saw_pulse_k(v->ksub == KS_LOW_PULSE ? 0.25f : 0.5f, 1.0f);
    for (int i = 0; i < m; i++) {
        float x;
        p = step1(p, d);
        x = saw_pulse(p, d, id, ks) * gs + frand(&v->rng) * gn;
        xl[i] += x;
        if (stereo)
            xr[i] += x;
    }
    v->o[8] = p;
}
/* knit's analog (TP_KANALOG), out of line: its drift as each oscillator's factor (the two walks in a mix of its own,
 * up to 6 cents: k 0..6 the unison's voices, 7 osc 2, 8 the sub); its softer edges (a one-pole low-pass, open at 0,
 * about 11 kHz at the top) and its saturation (soft3 at unity gain, its ceiling down to 2.2: knit_analog; mixed in
 * by the knob, so 0 to 1 is no step) */
static const float KAN_W[9][2] = {{0.4f, 0.3f}, {-0.9f, 0.2f}, {0.7f, -0.6f}, {-0.3f, -0.9f}, {1.0f, 0.4f},
                                  {-0.6f, 0.8f}, {0.2f, -1.0f}, {0.8f, 0.6f}, {-0.5f, 0.5f}};
static inline float kan_f(const voice_t *v, int k)
{
    return 1.0f + (float)v->kanalog * (0.003466f / 127.0f) * (KAN_W[k][0] * v->kan_w[0] + KAN_W[k][1] * v->kan_w[1]);
}
static __attribute__((noinline)) void knit_analog(voice_t *v, float *xl, float *xr, int m, int stereo)
{
    /* the saturation: soft3 at unity gain for small signals (the level and the fundamental stay), its ceiling 1 / dv
     * above knit's mix (a voice's saw, osc 2 and sub together peak about 1.65: the ceiling 4 at the knob's bottom, 2.2
     * at its top, where such a peak rounds off by under 1 dB) */
    const float a = (float)v->kanalog * (1.0f / 127.0f), g = 1.0f - 0.2f * a, dv = 0.25f + 0.2f * a;
    const float og = 1.0f / dv;
    for (int ch = 0; ch < (stereo ? 2 : 1); ch++) {
        float *x = ch ? xr : xl, y = v->kan_lp[ch];
        for (int i = 0; i < m; i++) {
            y += (x[i] - y) * g;                 /* (the softer edges: g 0.8 at the top, about 11 kHz) */
            x[i] = y + (soft3(y * dv) * og - y) * a;   /* (the saturation faded in with the knob: no step at 1) */
        }
        v->kan_lp[ch] = fm_flush(y);
    }
}
static __attribute__((noinline)) void knit_osc_add_m(float *ph, float d, float pw, float mix, float gl,
                                                     float *xl, int m)
{
    knit_osc_seg(ph, d, pw, mix, gl, gl, xl, xl, m, 0, 0);
}
static __attribute__((noinline)) void knit_osc_add_s(float *ph, float d, float pw, float mix, float gl, float gr,
                                                     float *xl, float *xr, int m)
{
    knit_osc_seg(ph, d, pw, mix, gl, gr, xl, xr, m, 1, 0);
}
static __attribute__((noinline)) void knit_sub_sine(voice_t *v, float *xl, float *xr, int m, int stereo, float drs)
{
    const cfg_t *c = &v->c;
    float p = v->o[8], d = c->ex[15] * drs, gs = c->ex[16], gn = c->ex[17];
    for (int i = 0; i < m; i++) {
        float x;
        p = step1(p, d);
        x = fm_sin_pi((p < 0.5f ? p : p - 1.0f) * FM_TWO_PI) * gs + frand(&v->rng) * gn;
        xl[i] += x;
        if (stereo)
            xr[i] += x;
    }
    v->o[8] = p;
}
SY_INLINE void knit_loop(voice_t *v, float *xl, float *xr, int m, const int stereo)
{
    const cfg_t *c = &v->c;
    const int n = (int)c->ex[2];
    const float *co = KNIT_COEF[n / 2], mix = c->ex[3], dr = c->ex[22];
    const float g = c->ex[12] * (1.0f - (float)v->k1cut * (1.0f / 127.0f));   /* (osc 1's level: its extra) */
    const float pw = v->kswto && v->ksweep ? fm_maxf(0.05f, c->ex[4] - (float)v->ksweep * (0.45f / KSWEEP_MAX) *
                                                                      v->flt.level)
                                           : c->ex[4];   /* (the sweep on its width: the Prophet's Poly-Mod on PW) */
    float d[KNIT_MAX + 1], gg[2 * KNIT_MAX + 2];
    int k;
    for (k = 0; k < n; k++) {                    /* the voices: the centre, then the pairs (upper right, lower left); an
                                                  * even count's last voice has no lower one: the centre is its partner,
                                                  * on the left (fm1-loom#15: it leaned right) */
        d[k] = fm_clampf((c->ex[0] + co[k] * c->ex[1]) * dr * (v->kanalog ? kan_f(v, k) : 1.0f), 1e-6f, 0.45f);
        gg[2 * k] = gg[2 * k + 1] = g;
        if ((k || !(n & 1)) && stereo) {
            const float *pn = &c->ex[3 + 2 * (k ? (k + 1) >> 1 : n >> 1)];
            gg[2 * k] = g * pn[~k & 1];
            gg[2 * k + 1] = g * pn[k & 1];
        }
    }
    const int mod = v->ksync || v->kcross || v->ksweep;   /* the Mod page: osc 2 first, alone (osc 1 may read it) */
    const float dr2 = v->kanalog ? dr * kan_f(v, 7) : dr, drs = v->kanalog ? dr * kan_f(v, 8) : dr;   /* (analog) */
    float x2[SY_CHUNK], ix = mod ? knit_mod_osc2(v, d[0], mix, pw, dr2, x2, m) : 0.0f;
    for (k = 0; k < n; k++)                      /* the voices: the centre first (it sets the buffers), then the pairs */
        if (ix > 0.0f)
            knit_osc_fm(&v->o[k], d[k], pw, mix, gg[2 * k], gg[2 * k + 1], xl, xr, m, stereo, !k, x2, ix);
        else if (k) {
            if (stereo)
                knit_osc_add_s(&v->o[k], d[k], pw, mix, gg[2 * k], gg[2 * k + 1], xl, xr, m);
            else
                knit_osc_add_m(&v->o[k], d[k], pw, mix, gg[2 * k], xl, m);
        } else
            knit_osc_seg(&v->o[0], d[0], pw, mix, gg[0], gg[1], xl, xr, m, stereo, 1);
    if (n > 1) {
        knit_hp(xl, &v->o[12], &v->o[13], c->ex[11], m);
        if (stereo)
            knit_hp(xr, &v->o[14], &v->o[15], c->ex[11], m);
    }
    if (mod) {
        if (c->ex[14] > 0.0f)
            knit_add(x2, c->ex[14], xl, xr, m, stereo);
    } else if (c->ex[14] > 0.0f) {               /* osc 2: one more, in the middle */
        float d = fm_clampf(c->ex[13] * dr2, 1e-6f, 0.45f);
        if (v->o2w > 1)
            knit_osc2_smooth(&v->o[7], d, c->ex[14], xl, xr, m, stereo, v->o2w == 3);
        else {                                   /* osc 1's wave, or its own shape (as knit_prep makes osc 1's) */
            float s2 = v->o[9], m2 = mix, w2 = pw;
            if (v->o2w) {
                m2 = s2 < 0.5f ? s2 * 2.0f : 1.0f;
                w2 = s2 < 0.5f ? 0.5f : 0.5f - (s2 - 0.5f) * 0.8f;
            }
            if (stereo)
                knit_osc_add_s(&v->o[7], d, w2, m2, c->ex[14], c->ex[14], xl, xr, m);
            else
                knit_osc_add_m(&v->o[7], d, w2, m2, c->ex[14], xl, m);
        }
    }
    if (v->ksub && c->ex[16] > 0.0f)             /* the sub a square or a narrow pulse (the 101's), and the noise */
        knit_sub_sq(v, xl, xr, m, stereo, drs);
    else if (c->ex[16] > 0.0f || c->ex[17] > 0.0f)   /* the sub (a sine an octave down) and the noise */
        knit_sub_sine(v, xl, xr, m, stereo, drs);
    if (v->kanalog)                              /* analog's softer edges and saturation, last */
        knit_analog(v, xl, xr, m, stereo);
}
static __attribute__((noinline)) void knit_run(voice_t *v, float *xl, float *xr, int m)
{
    if (v->c.stereo)
        knit_loop(v, xl, xr, m, 1);
    else
        knit_loop(v, xl, xr, m, 0);
}
static void knit_init(voice_t *v)                  /* the voices from random phases */
{
    int j;
    for (j = 0; j < KNIT_MAX; j++)
        v->o[j] = (float)(xs(&v->rng) >> 8) * (1.0f / 16777216.0f);
    v->c.ex[22] = 1.0f;                          /* (no drift yet: another engine's ex[22] is not a factor) */
    v->kp_n = -1;                                /* (knit_prep's cache: another engine wrote over ex[]) */
}

/* (MiniTraxFM: LOOM-8's rayon, bellows, cane, voile, tulle, lace, tartan and multi engines left out; jacquard kept,
 * for the Circuit's wavetables later) */

/* sample: a sample of the bank (dsp/sample.h) at the note's pitch; its root note plays it at its own rate
 * (sm->rate: the factory's 22.05 kHz, half a sample a frame), linearly interpolated. start: where in it
 * (0..99 %); length: how much of the rest (127 = to its end): the region. Modes: one-shot (the region once; then the voice ends), loop
 * (from the region's start, round its loop: the sample's own loop if it lies inside the region, else the
 * region), reverse (the region once, backwards), pingpong (into the loop, then forth and back across it).
 * o[0] the position (a whole sample: exact in a float), o[1] its fraction, o[2] the direction (+-1), o[3]
 * 1 = done, o[4] 1 = started; the block being read is decoded in v->sc. */
static void smp_prep(voice_t *v)
{
    cfg_t *c = &v->c;
    int idx = (int)fm_clampf(fm_floorf(c->ek[0] + 0.5f), 0.0f, (float)(smp_slots() - 1));
    const smp_t *sm = smp_get(idx);
    float n, s0, s1, ls, le;
    c->stereo = 0;
    c->ex[6] = (float)idx;
    c->ex[7] = fm_clampf(fm_floorf(c->ek[3] + 0.5f), 0.0f, (float)(NSM - 1));
    if (!sm) {
        c->ex[0] = 0.0f;
        return;
    }
#if FM1B_SD
    if (SMP_CARD(sm)) {                          /* a card sample: its own channels (smp_card_run, smp_card_back) */
        c->stereo = ((const cs_ent_t *)(const void *)sm->adp2)->src.ch == 2;
    }
#endif
    n = (float)sm->n;
    s0 = fm_floorf(fm_minf(c->e[1], 0.99f) * n);
    s1 = fm_minf(s0 + fm_maxf(fm_floorf(c->e[2] * (n - s0) + 0.5f), 32.0f), n);
    ls = s0;
    le = s1;
    if (sm->le > sm->ls && (float)sm->ls >= s0 && (float)sm->le <= s1) {
        ls = (float)sm->ls;
        le = (float)sm->le;
    }
    if (c->ex[8] > 0.0f || c->ex[9] > 0.0f) {    /* the loop page: its start in the region, its length (0: as above) */
        ls = fm_floorf(s0 + (s1 - s0 - 32.0f) * c->ex[8] * (1.0f / 127.0f));
        if (c->ex[9] > 0.0f)
            le = fm_minf(ls + fm_maxf(fm_floorf((s1 - ls) * c->ex[9] * (1.0f / 127.0f)), 32.0f), s1);
        else if (!(sm->le > sm->ls && (float)sm->ls >= ls && (float)sm->le <= s1))
            le = s1;
        if (le < ls + 32.0f)
            le = fm_minf(ls + 32.0f, s1);
    }
    /* the rate: the note over the root, times the sample's rate over ours (at most 3 octaves above its own) */
    c->ex[0] = fm_minf(c->freq / (440.0f * fm_exp2f(((float)sm->root - 69.0f) * (1.0f / 12.0f))) *
                       ((float)sm->rate / SY_SR), 8.0f);
    c->ex[1] = s0;
    c->ex[2] = s1;
    c->ex[3] = ls;
    c->ex[4] = le;
}
#define SMP_FADE 64.0f                           /* a one-shot's fade at its region's end: samples of it (~3 ms) */
#define SMP_SWITCH 64.0f                         /* a mono retrigger's fade of the sound playing (1.5 ms; slice's SL_SWITCH) */
#define SMP_XF_S 0.008f                          /* a loop's crossfade: seconds of the sample (at most a quarter of the loop) */
/* the loop's crossfade (forward loop mode): from xf source samples before the loop's end, the end fades out while the
 * loop's start fades in (read at the same distance into it, a second cache: smp_xc), then the voice goes on from there.
 * o[7] the cache + 1 while crossing (0 none), o[8] / o[9] the start's read position and fraction. Returns the
 * frames written into out (up to m), the crossing done when it reaches the loop's end */
static void smp_xf_free(voice_t *v)             /* the voice's crossing given up: its cache free */
{
    for (int x = 0; x < SMP_NXF; x++)
        if (smp_xo[x] == v->vi)
            smp_xo[x] = NVOICE;
    v->o[7] = 0.0f;
}
static int smp_xfade(voice_t *v, const smp_t *sm, int32_t *pos, float *fr, float inc, int32_t ls, int32_t le,
                     int32_t xf, float *out, int m)
{
    float tb[SUB * 4], p0 = (float)*pos + *fr;
    int32_t pb = (int32_t)v->o[8];
    float fb = v->o[9];
    int k, j, n = m > SUB * 4 ? SUB * 4 : m;
    smp_cache_t *xc = &smp_xc[(int)v->o[7] - 1];
    k = smp_play(&smp_vc[v->vi % NVOICE], sm, pos, fr, inc, 1, ls, le, out, n);
    for (j = smp_play(xc, sm, &pb, &fb, inc, 1, ls, le, tb, k); j < k; j++)
        tb[j] = 0.0f;                            /* (the start's side ended first: silence, not the stack's leftovers) */
    for (j = 0; j < k; j++) {                    /* (equal power: the two halves of a loop are not alike) */
        float t = fm_clampf((p0 + (float)j * inc - (float)(le - xf)) / (float)xf, 0.0f, 1.0f);
        out[j] = out[j] * fm_sin_turns(0.25f - t * 0.25f) + tb[j] * fm_sin_turns(t * 0.25f);
    }
    if (k < n || *pos >= le) {                   /* the end reached: on from the start's side, the cache free */
        *pos = pb;
        *fr = fb;
        smp_xf_free(v);
    } else {
        v->o[8] = (float)pb;
        v->o[9] = fb;
    }
    return k;
}
#if FM1B_SD
/* a card sample (sample.h SMP_CARD): its start from flash, the rest from the card through the voice's stream
 * (dsp/cstream.h), forward only: one-shot and reverse play the region once, loop and pingpong go round the loop (no
 * crossfade). A retrigger starts again at once. The stream's ring, from the pool, comes at the next block
 * (synth_cs_rings): the start plays meanwhile. o[0] the way's frame (its bits: a loop's way runs past a float's
 * whole numbers), o[1] its fraction, o[3] 1 = done, o[4] 1 = started */
cs_stream_t smp_cs[NCS];                         /* (the voices', then the kits': synth.h) */
volatile uint32_t cs_play_t, cs_play_n;          /* (measuring: cs_play's ticks and frames, SMP_CSTAT) */
static int8_t cs_at[NCS] = {[0 ... NCS - 1] = -1};
static uint8_t cs_nb[NCS];                       /* each ring's blocks */
uint8_t cs_kit_live[CS_NKIT];
#ifndef CS_RING_DD4
#define CS_RING_DD4 5                            /* a DD4 ring's blocks: 10 KB, 19 sectors (8512 stereo frames, 193 ms:
                                                  * past a main-loop pass under a heavy render, ~130 ms; 3 till 2026-12-09,
                                                  * 112 ms, ran dry; 6 left room for six card voices, not seven: cap.xy) */
#endif
#ifndef CS_RING_MS
#define CS_RING_MS 190u                          /* a DD4 ring holds this much of its note at the note's speed: a stereo
                                                  * one's 5 blocks at 1x (193 ms) never ran dry, 3 (112 ms) did, at 10 MHz
                                                  * (2026-12-09); a mono one then takes 3, not 5 (2026-12-10) */
#endif
/* a DD4 ring's blocks for a note at speed (its frames a second over CS_SR): the fewest that hold CS_RING_MS of it, 2
 * to 8 (CS_RING_DD4 fixed, when a build sets it: a measuring one's) */
static int cs_ring_dd4(const cs_src_t *sr, float speed)
{
#ifdef CS_RING_DD4_FIXED
    (void)sr, (void)speed;
    return CS_RING_DD4;
#else
    const float need = (float)CS_RING_MS * 0.001f * CS_SR * (speed < 1.0f ? 1.0f : speed);
    for (int nb = 2; nb < 8; nb++)
        if ((float)cs_cap_of(sr, (uint32_t)nb * EFX_INS_N * 2u) * (float)sr->fps >= need)
            return nb;
    return 8;
#endif
}
static efx_mask_t cs_held;                       /* the rings' blocks */
#define CS_RING_NB 4                             /* a ring's blocks: 8 KB (2048 stereo frames, 46 ms; 4096 mono, 93 ms) */
#define CS_RING_ST 8                             /* a stereo 16-bit (or wider) file's: 16 KB, 93 ms like a mono one's (a screen
                                                  * frame holds the card off for up to 35 ms); 4 when the
                                                  * pool has no room for 8 */
#ifndef CS_RING_TL
#define CS_RING_TL 8                             /* a scattered stream's (a card sample backwards): 16 KB (DD4: 31 sectors, 0.31 s of stereo, 0.63 s of mono;
                                                  * 16-bit: 93 ms of stereo) */
#endif
static inline uint32_t f2u(float f) { uint32_t u; __builtin_memcpy(&u, &f, 4); return u; }
static inline float u2f(uint32_t u) { float f; __builtin_memcpy(&f, &u, 4); return f; }
static __attribute__((noinline)) void smp_card_run(voice_t *v, const cs_ent_t *e, float *xl, float *xr, int m)
{
    const cfg_t *c = &v->c;
    cs_stream_t *st = &smp_cs[v->vi % NVOICE];
    const int mode = (int)c->ex[7], loop = mode == SM_LOOP || mode == SM_PINGPONG;
    const uint32_t s0 = (uint32_t)c->ex[1], s1 = (uint32_t)c->ex[2];
    uint32_t pos = f2u(v->o[0]);
    float fr = v->o[1];
    int i = 0;
    /* the file, or its copy at half (lv 1) or a quarter (lv 2) of its rate for a note two or four times as fast
     * (docs/card/MIPS.md): chosen at the note's start, kept to its end (o[12]); positions in that copy's frames */
    const cs_mips_t *mp = (const cs_mips_t *)smp_card_mips_of(e->slot);
    if (mp && mp->hseq != e->seq)
        mp = 0;
    if (v->o[3] < 0.5f && (v->o[4] < 0.5f || v->o[5] > 0.5f)) {   /* the note's start (a retrigger too) */
        /* (the copies are 16-bit: for a packed file the half one reads twice the file's bytes a second, never taken;
         * the quarter one about the same, and its start in flash covers four times as long: taken from 2.83 times up,
         * where its highs land past ~15.6 kHz. Three notes at 3x ran the card dry on the half one, 2026-12-09) */
        const int lv0 = !mp ? 0 : e->src.fmt == CS_DD4 ? (c->ex[0] >= 2.828f ? 2 : 0)
                                                       : (c->ex[0] >= 4.0f ? 2 : c->ex[0] >= 2.0f ? 1 : 0);
        const cs_src_t *src0 = lv0 ? &mp->src[lv0 - 1] : &e->src;
        v->o[4] = 1.0f;
        v->o[5] = v->o[6] = 0.0f;
        v->o[12] = (float)lv0;
        v->o[14] = 0.0f;
        cs_start(st, src0, lv0 ? cs_mips_head(mp, lv0 - 1) : cs_ent_head(e), lv0 ? 0u : cs_ent_h0(e),
                 lv0 ? mp->head_n[lv0 - 1] : e->head_n,
                 s0 >> lv0, s1 >> lv0, loop ? (uint32_t)c->ex[3] >> lv0 : 0u, loop ? (uint32_t)c->ex[4] >> lv0 : 0u);
        {
            uint8_t *const rg = (uint8_t *)st->ring;   /* (once: the main loop may hand one out meanwhile) */
            const uint32_t cp = rg ? cs_cap_of(src0, (uint32_t)cs_nb[v->vi % NVOICE] * EFX_INS_N * 2u) : 0u;
            st->cap = cp;
            if (src0->fmt == CS_DD4 && rg && CS_TILES_OK(cp))
                ((cs_tiles_t *)(void *)(rg + cp * 512u))->b.gen = st->gen - 1u;   /* (the ring's block: none yet) */
        }
        pos = s0 >> lv0;
        fr = 0.0f;
    }
    v->o[14] = st->cap ? 0.0f : v->o[14] + 1.0f;   /* (render calls since the note began without a ring) */
    if (!st->cap && st->src && v->o[3] < 0.5f && v->pend_note < CHOKE_CARD && !v->steal_phase && v->o[14] > 16.0f &&
        pos + 512u >= st->h0 + st->head_n) {     /* (no ring a while after its start (rings come a block or two
                                                  * late), its start in flash nearly played: the card has no room for
                                                  * it, so it fades out, not a held value, a buzz, until a ring comes,
                                                  * 2026-12-10) */
        v->held = 0;
        v->amp.stage = ENV_RELEASE;
        v->pend_note = CHOKE;
        SY_CUT(SC_CARD, 1);
    }
    const int lv = (int)v->o[12];
    const cs_src_t *src = lv && mp ? &mp->src[lv - 1] : lv ? 0 : &e->src;
    const float inc = c->ex[0] * (lv == 2 ? 0.25f : lv ? 0.5f : 1.0f);
    if (v->o[3] < 0.5f && src && st->src == src) {
        const uint32_t end = cs_way_end(st);
        const float p0 = (float)(end - pos) - fr;   /* (one-shot: the frames left, for the fade) */
        {
            const uint32_t t0 = synth_clock ? synth_clock() : 0u;   /* (cs_play_t: its time, measuring) */
            i = cs_play(st, &pos, &fr, inc, xl, c->stereo ? xr : 0, m, 0);
            if (synth_clock) {
                cs_play_t += synth_clock() - t0;
                cs_play_n += (uint32_t)i;
            }
        }
        if (end != 0xFFFFFFFFu && p0 - inc * (float)i < SMP_FADE)   /* the region's last frames fade out */
            for (int j = 0; j < i; j++) {
                const float rem = p0 - inc * (float)j, g = fm_clampf(rem * (1.0f / SMP_FADE), 0.0f, 1.0f);
                xl[j] *= g;
                if (c->stereo)
                    xr[j] *= g;
            }
    }
    if (i < m) {                                 /* the region played (or the slot changed under it): the voice free */
        for (int j = i; j < m; j++) {
            xl[j] = 0.0f;
            if (c->stereo)
                xr[j] = 0.0f;
        }
        cs_stop(st);
        v->o[3] = 1.0f;
        v->amp.stage = ENV_OFF;
        v->amp.level = 0.0f;
    }
    v->o[0] = u2f(pos);
    v->o[1] = fr;
}
static void cs_ring_steal(synth_t *s, int i, int why);
volatile float synth_card_budget = CS_CARD_BUDGET;
#ifndef CS_DD4_COST
#define CS_DD4_COST 1.0f                         /* a DD4 note's share of the budget beside a 16-bit one's. Its sector
                                                  * holds 3.5 times the frames, but 0.4 let 2.6 times the data through
                                                  * on the user's FM-1 (a song, 3 min) and ran 140k frames dry: the
                                                  * budget stands for what the pump delivers between the main loop's
                                                  * other work, not the card's speed (2026-12-11) */
#endif
/* a card note's load on the budget: its channels times its speed past 1.3, a DD4 one's at CS_DD4_COST */
static inline float cs_cost(const cs_src_t *sr, float speed)
{
    return (float)sr->ch * (speed < 1.3f ? 1.0f : speed) * (sr->fmt == CS_DD4 ? CS_DD4_COST : 1.0f);
}
/* (the main loop: the Voices page) the card's load now, in channels as the budget counts them (CS_CARD_BUDGET) */
float synth_card_load(void)
{
    float load = 0.0f;
    for (int j = 0; j < NCS; j++) {
        const cs_src_t *const sj = smp_cs[j].src;   /* (once: the render may stop it meanwhile) */
        if (cs_at[j] < 0 || !sj)
            continue;
        const float fj = smp_cs[j].scat ? 1.0f : smp_cs[j].fps * (1.0f / CS_SR);
        load += cs_cost(sj, fj);
    }
    return load;
}
/* (the render, before the voices) a ring for each card voice sounding without one, from the pool's blocks no one
 * holds; a ring given back when its voice is done. No room: the oldest card voice holding one is choked (cs_ring_steal)
 * and its ring goes to the voice at a later block, which plays its start meanwhile; a kit's stream waits (it has no
 * voice to steal for it) */
/* the card voices that may stream at once, in channels: 14, seven stereo or fourteen mono (the user's FM-1 and card,
 * 10 MHz: seven stereo voices clean, eight dry all at once, 2026-12-07). Past it a card voice is cut short (the quietest
 * fading one first, else the oldest) rather than every one running dry */
#ifndef CS_CARD_BUDGET
#define CS_CARD_BUDGET 14
#endif
/* 1: st has no source now, or is a scattered stream on a sample kept whole (from flash, no ring); its source read
 * once (the render may stop it meanwhile) */
static int cs_whole_scat(const cs_stream_t *st)
{
    const cs_src_t *const s = st->src;
    return !s || (st->h0 == 0u && st->head_n >= s->frames);   /* (any note on a sample kept whole in flash: it
                                                  * never reads the card; a ring each took the pool from the sixth
                                                  * note on, 2026-12-10) */
}
static void cs_rings(synth_t *s, int late);
/* The pump's read buffer while the card is the USB drive (synth_cs_big, app.c): 4 blocks of the pool, 8 KB, 16
 * sectors a read, taken once there is room and given back when the drive is no longer the card. On the m-card the
 * pump keeps its own 4 sectors (16 tried 2026-12-09: one stream's long read kept the others waiting, dry). On the
 * drive each command costs ~1.3 ms before its first packet, and its packets came at ~2 ticks each in reads of 4
 * sectors at six places (2026-12-12) */
volatile uint8_t synth_cs_big;
#define CS_GIVEN 0x4000                          /* (big_at: given back, the pump perhaps still reading into it) */
void synth_cs_rings(synth_t *s)
{
    static int16_t big_at = -1;                  /* the buffer's first block (| CS_GIVEN), -1 none */
    const int at = big_at & ~CS_GIVEN;
    uint8_t *const buf = big_at < 0 ? 0 : (uint8_t *)(void *)efx_pool[at];
    const uint32_t n = 4u * EFX_INS_N * 2u / 512u;
    if (synth_cs_big && big_at < 0) {
        efx_mask_t m = cs_held;
        for (int w = 0; w < EFX_NW; w++)
            m.w[w] |= efx_send_used.w[w];
        synth_slots_mark(s, &m, -1);
        const int k = efx_fit(&m, 4);
        if (k >= 0) {
            efx_mark(&cs_held, k, 4);
            big_at = (int16_t)k;
            cs_bounce((uint8_t *)(void *)efx_pool[k], n);
        }
    } else if (synth_cs_big) {                   /* (posted again until the pump has it: the pump's take and a post
                                                  * at the same moment can lose the post) */
        big_at = (int16_t)at;
        if (!cs_bounce_held(buf))
            cs_bounce(buf, n);
    } else if (big_at >= 0) {
        if (!(big_at & CS_GIVEN) || cs_bounce_held(buf)) {
            cs_bounce(0, 0);
            big_at |= CS_GIVEN;
        } else {
            for (int k = at; k < at + 4; k++)
                cs_held.w[k / 32] &= ~(1u << (k % 32));
            big_at = -1;
        }
    }
    cs_rings(s, 0);
}
void synth_cs_rings_new(synth_t *s) { cs_rings(s, 1); }
/* late: after the voices, rings for the voices begun this block only (nothing given back, the kits' left to the next
 * block's pass: their "played since the last block" is read and cleared once a block) */
static void cs_rings(synth_t *s, int late)
{
    for (int i = 0; i < (late ? NVOICE : NCS); i++) {
        voice_t *v = i < NVOICE ? &s->v[i] : 0;
        cs_stream_t *st = &smp_cs[i];
        int want;
        if (v) {
            want = st->src && (v->engine == EG_SAMPLE || v->engine == EG_SLICE) &&
                   (v->amp.stage != ENV_OFF || v->steal_phase != 0);
        }
        else {                                   /* (a kit's: while a voice played from it since the last block) */
            want = st->src && cs_kit_live[i - NVOICE];
            cs_kit_live[i - NVOICE] = 0;
        }
        if (late && !want)
            continue;
        if (!want && st->src)
            cs_stop(st);
        if (!want && cs_at[i] >= 0) {
            st->cap = 0;
            st->ring = 0;
            for (int b = 0; b < cs_nb[i]; b++) {
                const int k = cs_at[i] + b;
                cs_held.w[k / 32] &= ~(1u << (k % 32));
            }
            cs_at[i] = -1;
        } else if (want && cs_at[i] < 0 && !cs_whole_scat(st)) {   /* (a
                                                  * scattered stream on a sample kept whole: from flash, no ring) */
            const cs_src_t *const sr = st->src;  /* (once: the render, on either core, may stop it meanwhile: src 0,
                                                  * read again, the null page, 2026-12-09) */
            if (!sr)
                continue;
            efx_mask_t m = cs_held;
            /* (each voice counted by what it reads: its channels times its speed past 1.3; a stereo note at 3x reads
             * as six channels: three such on a long file ran the card dry, 2026-12-09) */
            const float f0 = v && (v->engine == EG_SAMPLE || v->engine == EG_SLICE) ? v->c.ex[0] : 1.0f;
            int k;
            float load = cs_cost(sr, f0);        /* (up to 1.3 times counted as one) */
            for (int j = 0; j < NCS; j++) {      /* the card's budget: what the voices holding rings read (not one
                                                  * done or being cut short: its ring is on its way, 2026-12-07) */
                const voice_t *o = j < NVOICE ? &s->v[j] : 0;
                const cs_src_t *const sj = smp_cs[j].src;   /* (once) */
                if (cs_at[j] < 0 || !sj ||
                    (o && ((o->amp.stage == ENV_OFF && !o->steal_phase) || o->pend_note >= 0xFEu)))   /* (CHOKE or CHOKE_CARD, below) */
                    continue;
                {
                    const float fj = smp_cs[j].scat ? 1.0f : smp_cs[j].fps * (1.0f / CS_SR);
                    load += cs_cost(sj, fj);
                }
            }
            if (load > synth_card_budget + 0.01f) {         /* (past it: a card voice cut short, this one's ring when it's done) */
                if (v)
                    cs_ring_steal(s, i, SC_CARD);
                continue;
            }
            for (int w = 0; w < EFX_NW; w++)
                m.w[w] |= efx_send_used.w[w];
            synth_slots_mark(s, &m, -1);
            const int tl = v && st->scat;
            int nb = tl ? CS_RING_TL
                     : sr->fmt == CS_DD4 ? cs_ring_dd4(sr, f0)
                     : sr->ch == 2 ? CS_RING_ST : CS_RING_NB;
            k = efx_fit(&m, nb);
            if (k < 0 && nb == CS_RING_ST)
                k = efx_fit(&m, nb = CS_RING_NB);
            while (k < 0 && !tl && sr->fmt == CS_DD4 && nb > 2)
                k = efx_fit(&m, --nb);           /* (a shorter ring, not a note cut: the effects hold the rest) */
            if (k < 0 && v)
                cs_ring_steal(s, i, SC_RING);
            if (k >= 0) {
                efx_mark(&cs_held, k, nb);
                cs_at[i] = (int8_t)k;
                cs_nb[i] = (uint8_t)nb;
                const cs_src_t *const s0 = st->src;   /* (once: the render may restart it on another file meanwhile,
                                                  * its cap then counted one way and its tiles found the other) */
                if (!s0)
                    continue;
                {
                    uint8_t *const rg = (uint8_t *)(void *)efx_pool[k];
                    const uint32_t cp = cs_cap_of(s0, (uint32_t)nb * EFX_INS_N * 2u);
                    if (s0->fmt == CS_DD4 && CS_TILES_OK(cp))
                        ((cs_tiles_t *)(void *)(rg + cp * 512u))->b.gen = st->gen - 1u;
                    st->ring = (void *)rg;
                    st->cap = cp;
                }
            }
        }
    }
}
/* voice i's stream of the card sample sm (entry e) from the file's frame a (a multiple of 32): from its start in flash or
 * a slice start kept (cstore.c cs_chunks_t) that holds a, the one reaching further; else from the card alone */
static __attribute__((noinline)) void cs_start_from(int i, const smp_t *sm, const cs_ent_t *e, uint32_t a, uint32_t w0);
static void cs_start_at(int i, const smp_t *sm, const cs_ent_t *e, uint32_t a) { cs_start_from(i, sm, e, a, a); }
/* (and its way from w0: a scattered stream reads anywhere in the file, w0 0) */
static __attribute__((noinline)) void cs_start_from(int i, const smp_t *sm, const cs_ent_t *e, uint32_t a, uint32_t w0)
{
    cs_stream_t *st = &smp_cs[i];
    const cs_chunks_t *c = (const cs_chunks_t *)(const void *)sm->adp;
    const int16_t *seg = 0;
    uint32_t h0 = 0, hn = 0;
    int pk = 0;                                  /* (a slice start: packed, cstore.c csc_bytes) */
    if (a + 256u <= e->head_n) {                 /* (its start holds a) */
        seg = cs_ent_head(e);
        hn = e->head_n;
    }
    if (c && c->hseq == e->seq)                  /* (or a slice start kept, reaching further) */
        for (int k = 0; k < c->n && k < CS_NCH; k++)
            if (a - c->c[k].f0 < c->c[k].nf && c->c[k].f0 + c->c[k].nf - a >= 256u && c->c[k].f0 + c->c[k].nf > h0 + hn) {
                seg = (const int16_t *)(const void *)((const uint8_t *)c + CS_ENT_HEAD + (uint32_t)c->c[k].off * 4u);
                h0 = c->c[k].f0;
                hn = c->c[k].nf;
                pk = 1;
            }
    if (!seg)
        cse_miss(e, a);                          /* (no start in flash: the store writes the ones hit first) */
    cs_start(st, &e->src, seg, h0, hn, w0, e->src.frames, 0u, 0u);
    st->hpk = (uint8_t)pk;
    {
        uint8_t *const rg = (uint8_t *)st->ring;   /* (once: the main loop may hand one out meanwhile) */
        const uint32_t cp = rg ? cs_cap_of(&e->src, (uint32_t)cs_nb[i] * EFX_INS_N * 2u) : 0u;
        st->cap = cp;
        if (e->src.fmt == CS_DD4 && rg && CS_TILES_OK(cp))
            ((cs_tiles_t *)(void *)(rg + cp * 512u))->b.gen = st->gen - 1u;
    }
}
/* (the slice engine) voice v's card stream from the file's frame `at` (a slice's start) of sm, at inc frames a frame: from
 * its start in flash or a slice start kept (cstore.c cs_chunks_t), the rest from the card; smp_fill reads it (the
 * voice's cache). A sample kept whole needs none */
static __attribute__((noinline)) void smp_cs_at(voice_t *v, const smp_t *sm, int32_t at, float inc)
{
    const int i = v->vi % NVOICE;
    cs_stream_t *st = &smp_cs[i];
    smp_cache_reset(&smp_vc[i]);                 /* (what it held is from before) */
    smp_vc[i].st = (uint8_t)(i + 1);
    if (!SMP_CARD(sm)) {
        if (st->src)
            cs_stop(st);
        return;
    }
    const cs_ent_t *e = (const cs_ent_t *)(const void *)sm->adp2;
    if (e->head_n >= e->src.frames) {
        if (st->src)
            cs_stop(st);
        return;
    }
    cs_start_at(i, sm, e, (uint32_t)(at > 0 ? at : 0) & ~31u);
    st->fps = inc * CS_SR;
}
int synth_cs_kit(int k, const smp_t *sm, int32_t at, float inc)
{
    const int i = NVOICE + k;
    cs_stream_t *st = &smp_cs[i];
    const cs_ent_t *e = SMP_CARD(sm) ? (const cs_ent_t *)(const void *)sm->adp2 : 0;
    if (!e || at < 0 || e->head_n >= e->src.frames || (uint32_t)at >= e->src.frames) {
        if (st->src)
            cs_stop(st);
        return 0;
    }
    cs_start_at(i, sm, e, (uint32_t)at & ~31u);
    st->fps = inc * CS_SR;
    cs_kit_live[k] = 1;
    return i + 1;
}
void synth_cs_mark(efx_mask_t *m)
{
    for (int w = 0; w < EFX_NW; w++)
        m->w[w] |= cs_held.w[w];
}
/* nb of the pool's blocks lent out of the audio path (the card's sector cache while it starts: fm1-base
 * plat_sd_cache), held as the rings' are, so no effect or ring takes them meanwhile: the first, or -1 (none free).
 * Main loop, under plat_lock (the render takes rings) */
int synth_cs_lend(const synth_t *s, int nb)
{
    efx_mask_t m = cs_held;
    for (int w = 0; w < EFX_NW; w++)
        m.w[w] |= efx_send_used.w[w];
    synth_slots_mark(s, &m, -1);
    const int k = efx_fit(&m, nb);
    if (k >= 0)
        efx_mark(&cs_held, k, nb);
    return k;
}
void synth_cs_unlend(int at, int nb)
{
    for (int k = at; k < at + nb; k++)
        cs_held.w[k / 32] &= ~(1u << (k % 32));
}
#else
#endif
#if FM1B_SD
/* a card sample played backwards (reverse, ping-pong): smp_card_back over a scattered stream (cstream.h
 * scat), its tiles asked for ahead in the way it goes; its start the region's end kept in flash (app_card_cuts: a slice
 * start before it). A sample kept whole: its stream reads flash alone (no ring). 1: smp_card_back plays it; 0:
 * smp_card_run (forward modes; a long file not packed: forward only) */
static __attribute__((noinline)) int smp_card_dir(voice_t *v, const smp_t *sm)
{
    const cfg_t *c = &v->c;
    const int i = v->vi % NVOICE, mode = (int)c->ex[7];
    cs_stream_t *st = &smp_cs[i];
    const cs_ent_t *e = (const cs_ent_t *)(const void *)sm->adp2;
    const int back = mode == SM_REVERSE || mode == SM_PINGPONG;
    if (!back || (e->head_n < sm->n && e->src.fmt != CS_DD4)) {   /* (a long file not packed: forward only) */
        if (st->scat) {                          /* (from backwards to forwards: the note again, smp_card_run's) */
            cs_stop(st);
            st->scat = 0;
            v->o[4] = 0.0f;
        }
        return 0;
    }
    const int fresh = v->o[4] < 0.5f && v->o[5] < 0.5f;   /* (the note's first sample comes this block) */
    if (fresh || st->src != &e->src || !st->scat) {
        if (!fresh && (st->src != &e->src || !st->scat))
            v->o[4] = 0.0f;                      /* (from smp_card_run's: the note again, its position another kind) */
        const uint32_t s0 = (uint32_t)c->ex[1], s1 = (uint32_t)c->ex[2];
        const uint32_t a = e->head_n >= sm->n ? 0u   /* (kept whole: its start in flash holds it all, no ring) */
                           : mode == SM_REVERSE ? (s1 > 320u ? s1 - 320u : 0u) : s0;   /* (reverse: its end's slice
                                                  * start holds a and 256 frames on) */
        cs_start_from(i, sm, e, a & ~31u, 0u);   /* (its way the whole file: read backwards from a) */
        if (e->head_n >= sm->n)
            st->cap = 0;                         /* (kept whole: a ring the voice still holds goes unused; its cap
                                                  * was counted as tiles, past the ring's end: 2026-12-09 a crash) */
        st->scat = 1;
    }
    return 1;
}
/* (scat) the voice at pos going dir: the tiles about it kept, those ahead asked for (the pump reads them first) */
static void smp_scat_pass(cs_stream_t *st, int32_t pos, int dir, float inc)
{
    const cs_src_t *const src = st->src;         /* (each read once: the other core may stop the stream meanwhile, src
                                                  * then 0; read twice, the second core's fault, 2026-12-09) */
    void *const ring = st->ring;
    const uint32_t ns = st->cap;
    if (!st->scat || !src || src->fmt != CS_DD4 || !ring || !CS_TILES_OK(ns))   /* (tiles only on a packed file's ring: a
                                                  * 16-bit one's cap counts frames, 2026-12-09 a crash) */
        return;
    cs_tiles_t *t = (cs_tiles_t *)(void *)((uint8_t *)ring + ns * 512u);
    const uint32_t fps = src->fps, nfr = src->frames;
    const uint16_t mk = t->clk;
    const float ah = (8.0f + fm_floorf(inc)) * (float)fps;   /* (80 ms and more: the screen holds the card up to 35) */
    const float lo = (float)pos - ah, hi = (float)pos + ah;
    const uint32_t a = lo > 0.0f ? (uint32_t)lo : 0u, b = hi < (float)nfr ? (uint32_t)hi : nfr;
    for (uint32_t r = 0; r < ns; r++)            /* (both ways: ping-pong turns back over what it just played) */
        if (t->n[r] && t->L0[r] < b && t->L0[r] + t->n[r] > a)
            t->use[r] = mk;
    const uint32_t p = pos < 0 ? 0u : (uint32_t)pos;
    const uint32_t q0 = dir < 0 ? a : (p > SMP_WIN ? p - SMP_WIN : 0u), q1 = dir < 0 ? (p + SMP_WIN + 1u < nfr ? p + SMP_WIN + 1u : nfr) : b;
    uint32_t nrq = 0;
    if (q1 > q0 && !cs_scat_has(st, q0, q1 - q0)) {
        t->rq_sec[0] = q0 / fps;
        const uint32_t n = (q1 - 1u) / fps - q0 / fps + 1u;
        t->rq_n[0] = (uint8_t)(n > 255u ? 255u : n);
        nrq = 1;
    }
    for (uint32_t r = 0; r < ns; r++)            /* (long unread: within reach of the 16-bit clock) */
        if ((int16_t)(uint16_t)(mk - t->use[r]) > 8000)
            t->use[r] = (uint16_t)(mk - 8000u);
    t->mk = mk;
    t->nrq = (uint8_t)nrq;
}
/* a card sample backwards (smp_card_dir): reverse from the region's end to its start, ping-pong into the loop and back
 * and forth across it, both channels (cs_play forwards, cs_play_back backwards, from the voice's scattered stream); a
 * reverse's last SMP_FADE samples faded, as the flash engine's. A retrigger starts again at once (smp_card_run's) */
static __attribute__((noinline)) void smp_card_back(voice_t *v, const smp_t *sm, float *xl, float *xr, int m)
{
    const cfg_t *c = &v->c;
    const int mode = (int)c->ex[7];
    const int32_t s0 = (int32_t)c->ex[1], s1 = (int32_t)c->ex[2], ls = (int32_t)c->ex[3], le = (int32_t)c->ex[4];
    const float inc = c->ex[0];
    cs_stream_t *st = &smp_cs[v->vi % NVOICE];
    float *R = c->stereo ? xr : 0;
    int32_t pos = (int32_t)v->o[0];
    float fr = v->o[1];
    int dir = v->o[2] < 0.0f ? -1 : 1, i = 0, turns = 0, done = !sm || inc <= 0.0f || v->o[3] > 0.5f;
    (void)sm;
    if (!done && (v->o[4] < 0.5f || v->o[5] > 0.5f)) {   /* the note's start (a retrigger too): the region's start,
                                                  * reversed its end */
        v->o[4] = 1.0f;
        v->o[5] = v->o[6] = 0.0f;
        pos = mode == SM_REVERSE ? s1 - 1 : s0;
        fr = 0.0f;
        dir = mode == SM_REVERSE ? -1 : 1;
    }
    while (!done && i < m) {
        int got;
        if (dir > 0) {                           /* (ping-pong: into the loop, then up to its end) */
            const float left = ((float)le - (float)pos - fr) / inc;
            int n = left > 0.0f ? (int)left + ((float)(int)left < left) : 0;
            if (n > m - i)
                n = m - i;
            uint32_t up = (uint32_t)pos;
            got = n ? cs_play(st, &up, &fr, inc, xl + i, R ? R + i : 0, n, 0) : 0;
            pos = (int32_t)up;
            if (got < n)
                done = 1;                        /* (the file's end) */
        } else {
            const int32_t bot = mode == SM_PINGPONG ? ls : s0;
            const float p0 = (float)pos - fr;
            got = cs_play_back(st, &pos, &fr, inc, bot, xl + i, R ? R + i : 0, m - i);
            if (mode == SM_REVERSE) {            /* the region's last SMP_FADE samples faded: no click at its start */
                float rem = p0 - (float)s0;
                for (int j = i; j < i + got; j++, rem -= inc)
                    if (rem < SMP_FADE) {
                        const float g = fm_maxf(rem, 0.0f) * (1.0f / SMP_FADE);
                        xl[j] *= g;
                        if (R)
                            R[j] *= g;
                    }
            }
        }
        i += got;
        if (i >= m || done)
            break;
        if (mode == SM_REVERSE || le - ls < 2 || ++turns > 4)
            done = 1;                            /* (a loop shorter than the step: once round is enough) */
        else if (dir > 0) {                      /* back from the loop's end */
            pos = 2 * (le - 1) - pos - (fr > 0.0f);
            fr = fr > 0.0f ? 1.0f - fr : 0.0f;
            dir = -1;
            if (pos < ls)
                pos = ls;
        } else {                                 /* and forth from its start */
            pos = 2 * ls - pos - (fr > 0.0f);
            fr = fr > 0.0f ? 1.0f - fr : 0.0f;
            dir = 1;
            if (pos >= le)
                pos = le - 1;
        }
    }
    if (done) {                                  /* the region has played: silence, the voice free */
        for (; i < m; i++) {
            xl[i] = 0.0f;
            if (R)
                R[i] = 0.0f;
        }
        v->o[3] = 1.0f;
        v->amp.stage = ENV_OFF;
        v->amp.level = 0.0f;
    } else
        smp_scat_pass(st, pos, dir, inc);        /* (what it reads next asked for) */
    v->o[0] = (float)pos;
    v->o[1] = fr;
    v->o[2] = (float)dir;
}
#endif
static __attribute__((noinline)) void smp_run(voice_t *v, float *xl, float *xr, int m)
{
    const cfg_t *c = &v->c;
    const smp_t *sm = smp_get((int)c->ex[6]);
#if FM1B_SD
    if (sm && SMP_CARD(sm)) {
        if (smp_card_dir(v, sm))
            smp_card_back(v, sm, xl, xr, m);
        else
            smp_card_run(v, (const cs_ent_t *)(const void *)sm->adp2, xl, xr, m);
        return;
    }
    if (!(sm && SMP_CARD(sm)) && smp_cs[v->vi % NVOICE].src)   /* (another sample now: the card's stream let go) */
        cs_stop(&smp_cs[v->vi % NVOICE]);
#endif
    const int mode = (int)c->ex[7];
    const int32_t s0 = (int32_t)c->ex[1], s1 = (int32_t)c->ex[2], ls = (int32_t)c->ex[3], le = (int32_t)c->ex[4];
    const float inc = c->ex[0];
    float fr = v->o[1];
    int32_t pos = (int32_t)v->o[0], dir = v->o[2] < 0.0f ? -1 : 1;
    int i = 0, done = !sm || inc <= 0.0f || v->o[3] > 0.5f, turns = 0;
    int32_t xf = sm && le - ls >= 64 ? (int32_t)fm_minf((float)sm->rate * SMP_XF_S, (float)(le - ls) * 0.25f) : 0;
    (void)xr;
    if (v->o[7] > 0.5f && (done || v->o[5] > 0.5f || mode != SM_LOOP || xf <= 0 || pos < le - xf || pos >= le ||
                           v->o[8] < (float)ls || v->o[8] >= (float)le))
        smp_xf_free(v);                          /* (a retrigger during a crossing, or the sample, its region or its loop
                                                  * changed under it: the crossing let go, the voice goes on from here) */
    if (!done && v->o[5] > 0.5f) {               /* a mono retrigger: the sound playing fades out over SMP_SWITCH
                                                  * samples, then the note starts (smp_retrigger) */
        float sw = v->o[6];
        int k = (int)((1.0f - sw) * SMP_SWITCH + 0.999f);
        k = k < 1 ? 1 : k > m ? m : k;
        if (pos >= s0 && pos < s1) {
            int got = smp_play(&smp_vc[v->vi % NVOICE], sm, &pos, &fr, inc, dir, s0, s1, xl, k);
            for (int j = 0; j < got; j++)
                xl[j] *= fm_maxf(1.0f - (sw + (float)j * (1.0f / SMP_SWITCH)), 0.0f);
            for (int j = got; j < k; j++)
                xl[j] = 0.0f;
        } else
            for (int j = 0; j < k; j++)
                xl[j] = 0.0f;
        sw += (float)k * (1.0f / SMP_SWITCH);
        i = k;
        if (sw >= 1.0f) {
            v->o[5] = v->o[6] = 0.0f;
            v->o[4] = 0.0f;
        } else
            v->o[6] = sw;
    }
    if (!done && v->o[4] < 0.5f && v->o[5] < 0.5f) {   /* the note's first sample: the region's start (reverse: its end) */
        v->o[4] = 1.0f;
        pos = mode == SM_REVERSE ? s1 - 1 : s0;
        fr = 0.0f;
        dir = mode == SM_REVERSE ? -1 : 1;
    }
    while (!done && i < m && v->o[5] < 0.5f) {
        int32_t lo = s0, hi = s1;
        if (mode == SM_LOOP && v->o[7] > 0.5f) {      /* crossing the loop point */
            i += smp_xfade(v, sm, &pos, &fr, inc, ls, le, xf, xl + i, m - i);
            continue;
        }
        if (mode == SM_LOOP || mode == SM_PINGPONG) {   /* into the loop, then round (or across) it */
            hi = le;
            lo = dir < 0 || pos >= ls ? ls : s0;
            if (mode == SM_LOOP && xf > 0 && pos < le - xf)
                hi = le - xf;                    /* (up to the crossfade's start: smp_xfade from there) */
        }
        {
            int i0 = i;
            float p0 = (float)pos + (dir > 0 ? fr : -fr);
            i += smp_play(&smp_vc[v->vi % NVOICE], sm, &pos, &fr, inc, dir, lo, hi, xl + i, m - i);
            if (mode == SM_ONESHOT || mode == SM_REVERSE) {   /* the region's last SMP_FADE samples fade out: a sample
                                                                * cut short (or ending loud) ends without a click */
                float rem = dir > 0 ? (float)s1 - p0 : p0 - (float)s0, j0 = rem - inc * (float)(i - i0);
                if (j0 < SMP_FADE)
                    for (int j = i0; j < i; j++, rem -= inc)
                        if (rem < SMP_FADE)
                            xl[j] *= fm_maxf(rem, 0.0f) * (1.0f / SMP_FADE);
            }
        }
        if (i >= m)
            break;
        if (mode == SM_ONESHOT || mode == SM_REVERSE || le - ls < 2 || ++turns > 4)
            done = 1;                            /* (a loop shorter than the step: once round is enough) */
        else if (mode == SM_LOOP && xf > 0 && pos >= le - xf && pos < le) {   /* the crossfade's start: a cache for it */
            int x;
            for (x = 0; x < SMP_NXF && smp_xo[x] != NVOICE; x++)
                ;
            if (x < SMP_NXF) {
                smp_xo[x] = (uint8_t)v->vi;
                smp_cache_reset(&smp_xc[x]);
                v->o[7] = (float)(x + 1);
                v->o[8] = (float)(ls + (pos - (le - xf)));
                v->o[9] = fr;
            } else
                xf = 0;                          /* (none free: this turn jumps, as before) */
        } else if (mode == SM_LOOP)
            pos = ls + (pos - le) % (le - ls);
        else if (dir > 0) {                      /* pingpong: back from the loop's end */
            pos = 2 * (le - 1) - pos - (fr > 0.0f);
            fr = fr > 0.0f ? 1.0f - fr : 0.0f;
            dir = -1;
            if (pos < ls)
                pos = ls;
        } else {                                 /* and forth from its start */
            pos = 2 * ls - pos - (fr > 0.0f);
            fr = fr > 0.0f ? 1.0f - fr : 0.0f;
            dir = 1;
            if (pos >= le)
                pos = le - 1;
        }
    }
    if (done) {                                  /* the region has played (or nothing to play): silence, the voice
                                                  * is free (its amp ramps to 0 over the silence) */
        for (; i < m; i++)
            xl[i] = 0.0f;
        v->o[3] = 1.0f;
        v->amp.stage = ENV_OFF;
        v->amp.level = 0.0f;
    }
    v->o[0] = (float)pos;
    v->o[1] = fr;
    v->o[2] = (float)dir;
}

/* slice: a loop cut into slices (synth.h EG_SLICE; sample.h smp_cut_at: where), the note choosing one:
 * (note - root) mod slices. Its rate: a sample that states its bars lasts that many bars at the tempo (n samples in bars * 4 beats, whatever
 * its rate), else its own (sm->rate); the pitch knob (and the bend, an LFO on the pitch) on top, so a slice
 * pitched down plays longer than its place in the bar. The gate is the share of the slice that plays, then the voice
 * ends (as one-shot); every slice fades in over SL_FADE_IN frames and out over the last SL_FADE_OUT before
 * its gate's end, so a cut never clicks. A mono retrigger, or a legato note picking another slice, fades the
 * old one out over SL_SWITCH frames first (one cache window a voice: no second read position to crossfade
 * with); legato then goes on at the same place in the new slice, the time running on.
 * o[0] the position, o[1] its fraction, o[2] the slice playing, o[3] 1 = done, o[4] 1 = started, o[5] frames
 * into the slice (its fade in), o[6] the switch's fade (0 .. 1 = silent), o[7] a switch waiting: 1 the note's
 * slice from its start (a retrigger), 2 the note's slice at the same place (legato), 3 the end (the gate
 * turned down behind the position), o[8] the gate's end the last time (in the sample)
 * Custom's points are read only for a note's slice (slc_find), at its first run: a note, a retrigger, a legato one, back to
 * a held one (o[11]: the last one's number + 1, 0 to look again: a retrigger, another sample or root). Its slice is found
 * then, by the choice and the points that came with it (slc_choice: a step's lock comes with its note, mid chunk): the
 * aim (c.ex[8] its start, ex[9] its end, 0 for an even one, ex[10] its number), which it switches to, or starts at, unless
 * it is the slice that plays. The voice keeps what it starts (o[9], o[10]; 0: none kept) till it starts another, so no
 * edit, undo, SLICES change or steal reaches what sounds, or what it fades to: the gate alone moves in it. Another sample
 * (o[12] its index, o[13] its bank, smp_rev): the new one's slice of the same number at the same position, as an even
 * slice does, then its note's. An even slice is worked out as it plays, as ever (its count follows the knob and its LFO,
 * from a chunk on), but with SLICES at custom, where it keeps the count it had. Stolen by another track (c.ex[5]: its
 * own), a custom voice's settings stay, and its points are its own track's */
#define SL_FADE_IN 32.0f                         /* 0.7 ms */
#define SL_FADE_OUT 96.0f                        /* 2.2 ms */
#define SL_SWITCH 64.0f                          /* 1.5 ms */
static void slc_prep(voice_t *v, const synth_t *s)
{
    cfg_t *c = &v->c;
    if (v->fresh)
        c->ex[5] = (float)(v->steal_phase ? NTRK : v->trk);   /* (stolen before it was set up: no track's points) */
    else if ((float)v->trk != c->ex[5] && v->o[10] + c->ex[4] > 0.0f)
        return;
    int idx = (int)fm_clampf(fm_floorf(c->ek[0] + 0.5f), 0.0f, (float)(smp_slots() - 1));
    const smp_t *sm = smp_get(idx);
    const int e2 = P(s, v->trk, TP_E2), own = e2 == SL_CUSTOM;   /* custom (a set of points): only the knob or its lock,
                                                  * never an LFO (which leaves it alone; ek[1] has the LFO in) */
    float rate, semi;
    c->stereo = 0;
    c->ex[6] = (float)idx;
    c->ex[4] = (float)own;
    c->ex[11] = c->ek[1] - (float)e2;            /* (its LFO: slc_choice) */
    if (!sm || sm->n < 64u) {
        c->ex[0] = 0.0f;
        return;
    }
    if (!own || v->fresh)
        c->ex[7] = (float)sl_count((int)(c->ek[1] + 0.5f));
    rate = sm->bars ? (float)sm->n * s->bpm * (1.0f / (240.0f * SY_SR)) / (float)sm->bars : (float)sm->rate / SY_SR;
    semi = fm_clampf(c->ek[2], 40.0f, 88.0f) - 64.0f + c->pitch_off * 0.01f;
    c->ex[0] = fm_clampf(rate * fm_exp2f(semi * (1.0f / 12.0f)), 0.01f, 8.0f);
    c->ex[1] = fm_maxf(c->e[3], 0.02f);
    if (c->ex[2] != (float)sm->root)             /* (its slice looked up again) */
        v->o[11] = 0.0f;
    c->ex[2] = (float)sm->root;
    c->ex[3] = 1.0f / (c->ex[0] * SL_FADE_OUT);  /* source samples to the gate's end -> the fade out's gain */
}
/* slice k (-1: the note's): its number, its start a and end b: now, at slc_prep's even count (how 0) or at custom (1: it
 * picks the points, only as a slice starts), or k as it plays (2) (out of line, as slc_bounds: several calls in slc_run) */
static __attribute__((noinline)) int slc_find(const voice_t *v, const smp_t *sm, int how, int k, int32_t *a, int32_t *b)
{
    const cfg_t *c = &v->c;
    smp_pts_t pt = {0, 0};
    int ns = (int)c->ex[7];
    if (how == 2 && v->o[10] > 0.0f) {
        *a = (int32_t)v->o[9];
        *b = (int32_t)v->o[10];
        return k;
    }
    if (how == 1) {
        const uint8_t *own = synth_cuts[(int)c->ex[5]];
        pt = smp_pts(sm, own, smp_from(sm, own));
        ns = sl_slices(pt, SL_CUSTOM);
    }
    if (k < 0) {
        k = ((int)v->note - (int)c->ex[2]) % ns;
        if (k < 0)
            k += ns;
    }
    *a = (int32_t)smp_cut_at(pt, sm->n, ns, k);
    *b = (int32_t)smp_cut_at(pt, sm->n, ns, k + 1);
    return k;
}
static __attribute__((noinline)) int slc_start(voice_t *v, const smp_t *sm)   /* the aim starts: its number */
{
    int32_t a, b;
    v->o[9] = v->c.ex[8];
    v->o[10] = v->c.ex[9];
    return v->o[10] > 0.0f ? (int)v->c.ex[10] : slc_find(v, sm, 0, -1, &a, &b);
}
/* slice k, which plays: its first sample s0 and the gate's end e */
static __attribute__((noinline)) void slc_bounds(const voice_t *v, const smp_t *sm, int k, float gate, int32_t *s0,
                                                 int32_t *e)
{
    int32_t a, b, g;
    slc_find(v, sm, 2, k, &a, &b);
    g = (int32_t)(gate * (float)(b - a));
    *s0 = a;
    *e = a + (g < 32 ? 32 : g > b - a ? b - a : g);
}
static __attribute__((noinline)) void slc_run(voice_t *v, float *xl, float *xr, int m)
{
    cfg_t *c = &v->c;
    const smp_t *sm = smp_get((int)c->ex[6]);
    const int ns = (int)c->ex[7];
    const float inc = c->ex[0], gate = c->ex[1];
    smp_cache_t *ca = &smp_vc[v->vi % NVOICE];
    float fr = v->o[1], fin = v->o[5], sw = v->o[6];
    int32_t pos = (int32_t)v->o[0], s0 = 0, e = 0;
    int cur = (int)v->o[2], pend = (int)v->o[7], i = 0;
    int done = !sm || inc <= 0.0f || v->o[3] > 0.5f || ns < 1;
    (void)xr;
    if (!done) {
        const float note = (float)(v->note + 1), rev = (float)smp_rev((int)c->ex[6]);
        int32_t a, b, a1 = 0, b1 = 0;
        int came;
        if (v->o[10] + c->ex[9] > 0.0f && (v->o[12] != c->ex[6] || v->o[13] != rev)) {   /* another sample */
            if (v->o[10] > 0.0f) {
                slc_find(v, sm, 1, cur, &a, &b);
                v->o[9] = (float)a;
                v->o[10] = (float)b;
            }
            v->o[11] = 0.0f;
        }
        came = v->o[11] != note;
        if (came) {                              /* its slice, by the choice and points there are now */
            c->ex[10] = (float)slc_find(v, sm, (int)c->ex[4], -1, &a1, &b1);
            c->ex[8] = (float)a1;
            c->ex[9] = c->ex[4] > 0.0f ? (float)b1 : 0.0f;
            v->o[11] = note;
            v->o[12] = c->ex[6];
            v->o[13] = rev;
        }
        if (v->o[4] < 0.5f) {                    /* the note's first sample: its slice's start */
            v->o[4] = 1.0f;
            cur = slc_start(v, sm);
            pend = 0;
            sw = fin = fr = 0.0f;
            slc_bounds(v, sm, cur, gate, &s0, &e);
            pos = s0;
#if FM1B_SD
            smp_cs_at(v, sm, pos, inc);
#endif
        } else if (!pend && v->o[10] + c->ex[9] <= 0.0f) {   /* even, as it is now (a legato note, the slices turned) */
            if (slc_find(v, sm, 0, -1, &a, &b) != cur)
                pend = 2;
        } else if (!pend && came) {              /* (legato, back to a held note, another root) */
            slc_find(v, sm, 2, cur, &a, &b);
            if (a == a1 && b == b1)
                cur = slc_start(v, sm);          /* (the slice that plays) */
            else
                pend = 2;
        }
    }
    while (!done && i < m) {
        int k, j, req = m - i;
        float lo;
        if (pend == 3 && sw >= 1.0f) {           /* faded out past a gate turned down: the end */
            done = 1;
            break;
        }
        if (pend && sw >= 1.0f) {                /* faded out: the switch */
            int32_t off = 0;
            if (pend == 2 && (v->o[10] > 0.0f ? (uint32_t)v->o[9] < sm->n : cur < ns)) {
                slc_bounds(v, sm, cur, gate, &s0, &e);
                off = pos - s0;
            } else {
                fr = 0.0f;
            }
            cur = slc_start(v, sm);
            slc_bounds(v, sm, cur, gate, &s0, &e);
            pos = s0 + (off > 0 ? off : 0);
#if FM1B_SD
            smp_cs_at(v, sm, pos, inc);
#endif
            pend = 0;
            sw = fin = 0.0f;
            if (pos >= e) {
                done = 1;
                break;
            }
        }
        slc_bounds(v, sm, cur, gate, &s0, &e);
        if (!pend && pos >= e && (v->o[10] > 0.0f || cur < ns)) {     /* at the gate's end: it has played; or the gate was turned
                                                  * down behind the position: a fade, then the end */
            if ((float)e >= v->o[8]) {
                done = 1;
                break;
            }
            pend = 3;
        }
        v->o[8] = (float)e;
        if (pend == 3)                           /* (meanwhile on into the slice, the gate's fade out of it) */
            slc_bounds(v, sm, cur, 1.0f, &s0, &e);
        if (pend) {                              /* up to the switch */
            int left = (int)((1.0f - sw) * SL_SWITCH + 0.999f);
            req = left < 1 ? 1 : left < req ? left : req;
        }
        lo = pend == 3 ? 1e9f : ((float)(e - pos) - fr) * c->ex[3];
        k = smp_play(ca, sm, &pos, &fr, inc, 1, s0, e, xl + i, req);
        for (j = 0; j < k; j++) {                /* the fades: in, out at the gate's end, the switch's */
            float g = fm_minf(fm_minf((fin + (float)j) * (1.0f / SL_FADE_IN), lo - (float)j * (1.0f / SL_FADE_OUT)), 1.0f);
            if (pend)
                g *= 1.0f - fm_minf(sw + (float)j * (1.0f / SL_SWITCH), 1.0f);
            xl[i + j] *= fm_maxf(g, 0.0f);
        }
        fin = fm_minf(fin + (float)k, SL_FADE_IN);
        if (pend)
            sw = fm_minf(sw + (float)k * (1.0f / SL_SWITCH), 1.0f);
        i += k;
        if (k < req) {                           /* the gate's end: the slice has played */
            if (pend)
                sw = 1.0f;                       /* (a switch waiting: now) */
            else
                done = 1;
        }
    }
    if (done) {                                  /* silence: the voice is free (as the sample engine's one-shot) */
        for (; i < m; i++)
            xl[i] = 0.0f;
        v->o[3] = 1.0f;
        v->amp.stage = ENV_OFF;
        v->amp.level = 0.0f;
    }
    v->o[0] = (float)pos;
    v->o[1] = fr;
    v->o[2] = (float)cur;
    v->o[5] = fin;
    v->o[6] = sw;
    v->o[7] = (float)pend;
}
static void smp_retrigger(voice_t *v)            /* a mono retrigger: what plays fades out first (smp_run), no click */
{
    if (v->o[4] > 0.5f && v->o[3] < 0.5f) {
        v->o[5] = 1.0f;
        v->o[6] = 0.0f;
    } else
        v->o[3] = v->o[4] = v->o[5] = 0.0f;
}
static void slc_retrigger(voice_t *v)            /* a mono retrigger: the playing slice fades, the note's starts */
{
    v->o[11] = 0.0f;
    if (v->o[4] > 0.5f && v->o[3] < 0.5f)
        v->o[7] = 1.0f;
    else
        v->o[3] = v->o[4] = 0.0f;
}


static void eng_chunk(voice_t *v)                /* every chunk: the engines' own slow movements */
{
    switch (v->engine) {
    case EG_KNIT: knit_chunk(v); break;
    default: break;
    }
}
static void eng_prep(voice_t *v, const synth_t *s)
{
    switch (v->engine) {
    case EG_JACQUARD: wt_prep(v); break;
    case EG_SAMPLE: smp_prep(v); break;
    case EG_SLICE: slc_prep(v, s); break;
    default: knit_prep(v); break;
    }
}
/* (the engines' runs out of line: inlined here, the -O2 build came to 480 B more for the same loops; a call a sub-block) */
static void eng_run(voice_t *v, float *xl, float *xr, int m)
{
    switch (v->engine) {
    case EG_JACQUARD: wt_run(v, xl, xr, m); break;
    case EG_SAMPLE: smp_run(v, xl, xr, m); break;
    case EG_SLICE: slc_run(v, xl, xr, m); break;
    default: knit_run(v, xl, xr, m); break;
    }
}

/* ------------------------------------------------------------ the voice --- */
static inline int v_sounding(const voice_t *v) { return v->amp.stage != ENV_OFF || v->steal_phase != 0; }

/* track trk plays a Circuit patch (dsp/circuit.h: the first CT_NTRK tracks; any other set to it plays knit) */
static inline int is_circuit(const synth_t *s, int trk) { return trk < CT_NTRK && P(s, trk, TP_ENGINE) == EG_CIRCUIT; }
static float ct_from[CT_NTRK];                   /* a new note's glide: from this pitch (below 0: none) */
static float ct_pan[CT_NTRK][2];                 /* its track's pan: after its effects (bus_out) */
int synth_circuit_make(synth_t *s)
{
    uint8_t patch[CT_PATCH];
    int more = 0;
    for (int i = 0; i < CT_NTRK; i++)
        if (is_circuit(s, i)) {
            circuit_patch(patch, s->par[i], s->t[i].lock);
            more |= circuit_make(i, patch, s->bpm);
        }
    return more;
}

static float porta_ms(int glide_ms, int porta) { return glide_ms > 0 ? (float)glide_ms : (float)(porta * porta) * 0.125f; }   /* 0 .. 2 s */

/* a preset loaded on a track (synth_sound_new): its voices' next notes start afresh (eng_init: lace's and cane's
 * resonators and lines, ringing on from the last sound, else struck again), the notes ringing left to ring */
static uint8_t trk_sgen[NTRK], voice_sgen[NVOICE];
void synth_sound_new(int trk)
{
    if (trk >= 0 && trk < NTRK)
        trk_sgen[trk]++;
}
static int sound_new(const voice_t *v) { return v->trk < NTRK && voice_sgen[v->vi % NVOICE] != trk_sgen[v->trk]; }
static void voice_start(synth_t *s, voice_t *v, int note, int vel, int glide_ms, uint32_t tag, int held, int in_render)
{
    trk_t *t = &s->t[v->trk];
    float ms = porta_ms(glide_ms, P(s, v->trk, TP_PORTA));
    int eng = P(s, v->trk, TP_ENGINE);
    if (!eg_synth(eng) || (eng == EG_CIRCUIT && !is_circuit(s, v->trk)))
        eng = EG_KNIT;
    v->pend_note = 0;                            /* (no choke: CHOKE) */
    v->cost_m = t->cost_m;                       /* (the split's guess: what the track's voices take) */
    if (eng != v->engine || !v_sounding(v) || sound_new(v)) {
        v->engine = (uint8_t)eng;
        eng_init(v);
        voice_sgen[v->vi % NVOICE] = v->trk < NTRK ? trk_sgen[v->trk] : 0;
    }
    v->note = (uint8_t)note;
    v->tag = tag;
    v->vel = (float)vel * (1.0f / 127.0f);
    v->held = (uint8_t)held;
    v->pitch = (float)note;
    v->pitch_cur = (ms > 0.5f && t->last_pitch > 0.0f) ? t->last_pitch : v->pitch;
    v->glide_k = ms > 0.5f ? 1.0f - fm_expf(-(float)SY_CHUNK * 1000.0f / (ms * SY_SR)) : 1.0f;
    if (!in_render)                              /* a render (the steal) writes nothing the tracks share */
        v->age = s->counter++;
    v->amp.stage = ENV_ATTACK;
    v->flt.stage = ENV_ATTACK;
    v->me[0].stage = v->me[1].stage = ENV_ATTACK;   /* (the mod envelopes from zero) */
    v->me[0].level = v->me[1].level = 0.0f;
    v->tsec = 0.0f;
    if (v->engine == EG_SAMPLE || v->engine == EG_SLICE) {   /* from the region's (the
                                                  * slice's) start again */
        if (v->engine == EG_SAMPLE)
            smp_xf_free(v);                      /* (a crossing it was in: its cache free) */
        v->o[3] = v->o[4] = 0.0f;
        v->o[6] = v->o[7] = 0.0f;
    }
    if (eng == EG_CIRCUIT)                       /* (glide from: circuit_samples starts it; a stolen voice's: none) */
        v->pitch_cur = in_render ? -1.0f : ct_from[v->trk];
    if (!in_render)
        t->last_pitch = v->pitch;
    v->fresh = 1;
}

static int track_voices(const synth_t *s, int trk)
{
    int i, n = 0;
    for (i = 0; i < s->max_voices; i++)
        n += s->v[i].trk == trk && v_sounding(&s->v[i]);
    return n;
}

/* a track whose voices are cheap (synth_voice_cost: about 3 to 7 units): it may have more of them */
static int trk_light(const synth_t *s, int trk)
{
    switch (P(s, trk, TP_ENGINE)) {
    case EG_KNIT: return P(s, trk, TP_E3) <= 2 && !P2(s, trk, TP_KSYNC) && !P2(s, trk, TP_KSWEEP) &&
                         !P2(s, trk, TP_KCROSS);
    case EG_JACQUARD: return 1;
    default: return 0;
    }
}
static int trk_cap(const synth_t *s, int trk)     /* the voices one track may have */
{
    return trk_light(s, trk) && NVOICE_LIGHT > NVOICE_TRK ? NVOICE_LIGHT : NVOICE_TRK;
}

/* knit's cap (brocade's, whose unison it took): its voices in the pool weigh at most KNIT_POOL, each by its track's
 * unison: ten light ones, six ordinary, five at seven (such a voice costs about two and a half ordinary ones). A voice
 * counts as what it will play (a steal's pending note: its track's engine). */
#define KNIT_POOL 30
static int knit_weight(const synth_t *s, int trk)
{
    return trk_light(s, trk) ? 3 : P(s, trk, TP_E3) >= 7 ? 6 : 5;
}
static int knit_voice(const synth_t *s, const voice_t *v)
{
    if (!v_sounding(v))
        return 0;
    return (v->steal_phase == 1 ? P(s, v->trk, TP_ENGINE) : v->engine) == EG_KNIT;
}
/* and its saws: a voice costs about its unison's count (and one for osc 2), so past KNIT_SAWS in the pool a new note
 * takes the quietest releasing knit voice (a chord change's tails under the new chord: house's pad, four saws a
 * voice, played six voices with them, ~100 % of a core); held notes stay, the voice cap alone takes those */
#define KNIT_SAWS 16
static int knit_saws(const synth_t *s, int trk)
{
    int n = P(s, trk, TP_E3);
    return (n < 1 ? 1 : n > KNIT_MAX ? KNIT_MAX : n) + (P(s, trk, TP_X2) > 0);
}
static int knit_find(const synth_t *s, int trk) /* the knit voice to take when the cap is reached; -1 */
{
    int i, n = 0, saws = 0, best = -1, own = 0, over_cap;
    float quiet = 1e9f;
    uint32_t oldest = 0xFFFFFFFFu;
    for (i = 0; i < s->max_voices; i++)
        if (knit_voice(s, &s->v[i])) {
            n += knit_weight(s, s->v[i].trk);
            saws += knit_saws(s, s->v[i].trk);
        }
    over_cap = n + knit_weight(s, trk) > KNIT_POOL;
    if (!over_cap && saws + knit_saws(s, trk) <= KNIT_SAWS)
        return -1;
    for (i = 0; i < s->max_voices; i++) {        /* releasing first (the quietest), then the track's own oldest */
        const voice_t *v = &s->v[i];
        if (!knit_voice(s, v) || v->steal_phase == 1)
            continue;
        if (v->amp.stage == ENV_RELEASE && v->amp.level < quiet) {
            quiet = v->amp.level;
            best = i;
        }
    }
    if (best >= 0 || !over_cap)                  /* (past the saws alone, none releasing: a free voice after all) */
        return best;
    /* MiniTraxFM: with none of its own to take, the oldest of the track that holds the most: a chord loses one of its
     * notes, not the song its bass (a mono line's one voice is often the oldest) */
    for (i = 0; i < s->max_voices; i++) {
        const voice_t *v = &s->v[i];
        const int many = v->trk == trk ? NVOICE + 1 : track_voices(s, v->trk);
        if (!knit_voice(s, v) || v->steal_phase == 1 || many < own)
            continue;
        if (many > own || v->age < oldest) {
            oldest = v->age;
            best = i;
            own = many;
        }
    }
    if (best < 0 || own < 2) {                   /* all of them fading for a note already, or all but a line's one voice: */
        uint32_t newest = 0;                     /* the newest of those, of the track that holds the most, waits for this */
        for (i = 0; i < s->max_voices; i++) {    /* note instead */
            const voice_t *v = &s->v[i];
            const int many = track_voices(s, v->trk);
            if (knit_voice(s, v) && v->steal_phase == 1 &&
                (best < 0 || many > own || (many == own && newest && v->age > newest))) {
                newest = v->age;
                best = i;
                own = many;
            }
        }
    }
    return best;
}


/* the load check at a note's start (the FM-1's: there each track knows its voices' measured time): a free voice
 * adds the track's cost to this block's predicted load, scaled by LOAD_SHARE (the two cores share the voices); one
 * that would take it past LOAD_ADMIT % takes the quietest release tail instead (find_voice). The overload guard
 * (engine.c) only sees a block once it has overrun: a chord change's new voices could. 80 until 2026-12-14, set when one
 * block over 100 % was a dropout (pop's chord change, 2026-11-14); since then the render runs a block ahead
 * (audio_ahead), and at 80 a song averaging 81 % lost ~25 tails a second. While Bluetooth audio plays it stays 80: its
 * encoder and radio take their share, and at 92 the song missed 129 blocks a minute (made up later: fm1-base
 * bt_catch.c) against 39, and the screen stood still longer */
#define LOAD_ADMIT 92.0f
#define LOAD_ADMIT_BT 80.0f
static float load_admit = LOAD_ADMIT;
#define LOAD_SHARE 0.6f
void synth_load_hint(synth_t *s, uint32_t pct, int bt)
{
    s->load_pred = (float)pct;
    load_admit = bt ? LOAD_ADMIT_BT : LOAD_ADMIT;
}
static float load_add(const synth_t *s, int trk)
{
    return s->t[trk].cost_m * (100.0f / 544.0f) * LOAD_SHARE;   /* (ticks a frame; 544 a frame's budget) */
}

/* a voice for a new note: a free one (inside the load check); else the track's oldest if it holds NVOICE_TRK
 * already; else the quietest releasing; else the oldest of all. A stolen voice fades out first (up to 6 ms). knit
 * first keeps to its own cap (knit_find). */
#if FM1B_SD
/* voice i (a card voice) found no room for its ring: the quietest fading card voice holding one (else the oldest) choked (~8 ms), its ring then
 * free (synth_cs_rings), unless as many are choking already as voices wait for one (each waiting note gets its ring a
 * block or two later, within its start in flash). A note stolen, never one cut to its start and then silence
 * (2026-12-06, the user) */
static void cs_ring_steal(synth_t *s, int i, int why)
{
    int best = -1, wait = 0, coming = 0, brel = 0;
    for (int j = 0; j < NVOICE; j++) {
        const voice_t *o = &s->v[j];
        if (o->amp.stage == ENV_OFF && !o->steal_phase)
            continue;
        if (cs_at[j] < 0)
            wait += smp_cs[j].src != 0;
        else if (o->pend_note >= CHOKE_CARD)
            coming++;                            /* (a ring on its way) */
        else if (j != i) {                       /* a fading voice first, the quietest of them; else the oldest held */
            const int rel = o->amp.stage == ENV_RELEASE;
            if (best < 0 || rel > brel ||
                (rel == brel && (rel ? o->amp.level < s->v[best].amp.level : o->age < s->v[best].age))) {
                best = j;
                brel = rel;
            }
        }
    }
    if (best < 0 || coming >= wait)
        return;
    voice_t *o = &s->v[best];
    if (o->steal_phase == 1) {                   /* (fading for a note that waits: that note never starts) */
        o->steal_phase = 0;
        o->sg_step = 0.0f;
    }
    o->held = 0;
    o->amp.stage = ENV_RELEASE;
    o->pend_note = CHOKE_CARD;
    synth_notes_cut[why]++;
}
#endif
static int find_voice(synth_t *s, int trk)
{
    int i, best = -1, over, free = -1;
    float quiet = 1e9f, add;
    uint32_t oldest = 0xFFFFFFFFu;
    if (P(s, trk, TP_ENGINE) == EG_KNIT && (best = knit_find(s, trk)) >= 0)
        return best;
    if (track_voices(s, trk) >= trk_cap(s, trk)) {
        for (i = 0; i < s->max_voices; i++)
            if (s->v[i].trk == trk && v_sounding(&s->v[i]) && s->v[i].steal_phase == 0 && s->v[i].age < oldest) {
                oldest = s->v[i].age;
                best = i;
            }
        if (best >= 0) {
            SY_CUT(SC_TRACK, v_sounding(&s->v[best]));
            return best;
        }
    }
    for (i = 0; i < s->max_voices; i++)          /* (one pass: the first free voice, the quietest tail) */
        if (!v_sounding(&s->v[i])) {
            if (free < 0)
                free = i;
        } else if (s->v[i].amp.stage == ENV_RELEASE && s->v[i].steal_phase == 0 && s->v[i].amp.level < quiet) {
            quiet = s->v[i].amp.level;
            best = i;
        }
    /* a free voice, unless the load check says over and a release tail can make room (a held note is never cut for
     * the load); else the quietest tail, as a full pool does */
    add = load_add(s, trk);
    over = free >= 0 && best >= 0 && add > 0.0f && s->load_pred > 0.0f && s->load_pred + add > load_admit;
    if (free >= 0 && !over) {
        s->load_pred += add;
        return free;
    }
    if (best >= 0) {
        synth_load_steals += (uint32_t)over;
        SY_CUT(SC_ALL, 1);
        return best;
    }
    for (i = 0; i < s->max_voices; i++)
        if (s->v[i].steal_phase == 0 && s->v[i].age < oldest) {
            oldest = s->v[i].age;
            best = i;
        }
    SY_CUT(SC_ALL, 1);
    if (best >= 0)
        return best;
    for (i = 0, oldest = 0xFFFFFFFFu; i < s->max_voices; i++)
        if (s->v[i].age < oldest) {
            oldest = s->v[i].age;
            best = i;
        }
    return best >= 0 ? best : 0;
}

static void voice_chunk(synth_t *s, voice_t *v);
static void voice_config_now(synth_t *s, voice_t *v)   /* a voice started mid-chunk: its parameters now */
{
    v->ck = (uint8_t)(v->ck - 1);                /* voice_chunk takes the slot the boundary read */
    v->nchunk = (uint8_t)(v->nchunk - 1);
    voice_chunk(s, v);
}

static void voice_take(synth_t *s, int vi, int trk, int note, int vel, int glide_ms, uint32_t tag)
{
    voice_t *v = &s->v[vi];
    if (!v_sounding(v)) {
        int i;
        v->trk = (uint8_t)trk;
        v->steal_gain = 1.0f;
        v->steal_phase = 0;
        v->amp.level = v->flt.level = 0.0f;
        for (i = 0; i < 8; i++)
            v->f[i] = 0.0f;
        for (i = 0; i < 8; i++)
            v->cz[i] = 0.0f;
        for (i = 0; i < 4; i++)
            v->hp[i] = 0.0f;
        v->amp_cur = 0.0f;
        v->glc = v->grc = 0.0f;
        voice_start(s, v, note, vel, glide_ms, tag, 1, 0);
        v->fresh |= 2;                           /* configured by its render (synth_render), on its core */
    } else {                                     /* fade the old note out, then start (voice_steal) */
        v->pend_note = (uint8_t)note;
        v->pend_vel = (uint8_t)vel;
        v->pend_tag = tag;
        v->pend_glide = (int16_t)(glide_ms > 32767 ? 32767 : glide_ms);
        v->pend_held = 1;
        v->trk = (uint8_t)trk;                   /* the track's from now: its note off finds it */
        v->steal_phase = 1;
        v->age = s->counter++;
    }
}

/* ---------------------------------------------------------------- notes --- */
static inline int trk_vmode(const synth_t *s, int trk) { return P(s, trk, TP_VMODE); }   /* the Play page's mode */
/* a regular (not free) wave or drift LFO restarts on every note of its track */
static void lfo_retrigger(synth_t *s, int trk)
{
    trk_t *t = &s->t[trk];
    int type = P(s, trk, TP_LTYPE);
    if ((type != LT_WAVE && type != LT_DRIFT) ||
        (P(s, trk, TP_ENGINE) == EG_MIDI ? P(s, trk, TP_LDEST) != 0 : P(s, trk, TP_LDEST) >= LD_FREE))
        return;
    t->lfo_ph = 0.0f;
    if (type == LT_DRIFT) {
        t->lfo_sh = frand(&t->rng);
        t->lfo_sm = t->lfo_sh;
    }
}

void synth_note_on(synth_t *s, int trk, int note, int vel, int glide_ms, uint32_t tag)
{
    trk_t *t = 0;
    int mode, vi, set_mono = 0;
    if (trk < 0 || trk >= NTRK || note < 0 || note > 127)
        return;
    if (vel < 1)
        vel = 1;
    if (vel > 127)
        vel = 127;
    if (!eg_synth(P(s, trk, TP_ENGINE))) {
        if (P(s, trk, TP_ENGINE) == EG_MIDI)
            lfo_retrigger(s, trk);               /* (its LFO: engine.c sends it) */
        return;                                  /* dsp/drumline.c plays a kit's; a MIDI track's go out only */
    }
    t = &s->t[trk];
    mode = trk_vmode(s, trk);
    lfo_retrigger(s, trk);
    t->pb_snap = 1;
    if (is_circuit(s, trk))
        ct_from[trk] = -1.0f;
    if (mode == VM_POLY) {
        /* cane: a string struck again at its pitch stops ringing first (the user: rapid notes lost their attack, the
         * new pluck under the old one, as loud: a string re-plucked damps what it was doing). slice: a slice hit again
         * cuts its last hit, the others ring on (poly, retriggered: the user, 2026-12-06; one slice's copies piled
         * up). ~8 ms */
        for (int i = 0; i < s->max_voices; i++) {
            voice_t *o = &s->v[i];
            if (o->trk == trk && o->note == note && o->engine == EG_SLICE && v_sounding(o) &&
                o->steal_phase == 0) {
                o->held = 0;
                o->amp.stage = ENV_RELEASE;
                o->pend_note = CHOKE;
            }
        }
        goto take;
    }
    {   /* mono / legato: one voice, a stack of held notes */
        int i, k = -1;
        voice_t *v = t->mono_voice >= 0 ? &s->v[t->mono_voice] : 0;
        for (i = 0; i < t->mono_n; i++)
            if (t->mono_note[i] == note)
                k = i;
        if (k < 0 && t->mono_n < 8) {
            t->mono_note[t->mono_n] = (uint8_t)note;
            t->mono_vel[t->mono_n] = (uint8_t)vel;
            t->mono_tag[t->mono_n] = tag;
            t->mono_n++;
        } else if (k >= 0 && is_circuit(s, trk)) {   /* struck again while held: it goes with this one's end */
            t->mono_vel[k] = (uint8_t)vel;
            t->mono_tag[k] = tag;
        }
        t->mono_back = 0;
        if (is_circuit(s, trk)) {                /* a Circuit's mono: a voice of its own for each note, the last one's
                                                  * cut (a few ms); it glides from there, legato only while held */
            const int on = v && v->trk == trk && v_sounding(v) && v->steal_phase == 0;
            if (t->last_pitch > 0.0f && (mode != VM_LEGATO || (on && v->held)))
                ct_from[trk] = t->last_pitch;
            if (on) {
                v->held = 0;
                v->amp.stage = ENV_RELEASE;
                v->pend_note = CHOKE;
                v = 0;
            }
        }
        if (v && v->trk == trk && v_sounding(v) && v->steal_phase == 0) {
            int was_held = v->held;
            float ms = porta_ms(glide_ms, P(s, trk, TP_PORTA));
            v->note = (uint8_t)note;
            v->tag = tag;
            v->vel = (float)vel * (1.0f / 127.0f);
            v->held = 1;
            v->pitch = (float)note;
            v->glide_k = ms > 0.5f ? 1.0f - fm_expf(-(float)SY_CHUNK * 1000.0f / (ms * SY_SR)) : 1.0f;
            t->last_pitch = v->pitch;
            if (mode != VM_LEGATO || !was_held || v->amp.stage == ENV_RELEASE) {   /* legato: only from silence */
                v->amp.stage = ENV_ATTACK;       /* retrigger from the level now (retrig: from zero, the amp's ramp
                                                  * there over a sub-block) */
                v->flt.stage = ENV_ATTACK;
                v->me[0].stage = v->me[1].stage = ENV_ATTACK;
                if (mode == VM_RETRIG)
                    v->amp.level = v->flt.level = v->me[0].level = v->me[1].level = 0.0f;
                v->tsec = 0.0f;
                if (v->engine == EG_SAMPLE)
                    smp_retrigger(v);
                if (v->engine == EG_SLICE)
                    slc_retrigger(v);
                if (sound_new(v)) {              /* (another sound since: afresh) */
                    eng_init(v);
                    voice_sgen[v->vi % NVOICE] = trk_sgen[v->trk];
                }
            }
            return;
        }
        if (v && v->trk == trk && v->steal_phase == 1) {   /* its voice still fading out what it took over: the note
                                                  * it starts is this one (a second voice took it, and the first,
                                                  * its steal done, held its note for good: every chord on a mono
                                                  * track under the load guard's steals, 2026-12-04) */
            v->pend_note = (uint8_t)note;
            v->pend_vel = (uint8_t)vel;
            v->pend_tag = tag;
            v->pend_glide = (int16_t)(glide_ms > 32767 ? 32767 : glide_ms);
            v->pend_held = 1;
            return;
        }
        set_mono = 1;
    }
take:
    vi = find_voice(s, trk);
    if (set_mono)
        t->mono_voice = (int8_t)vi;
    voice_take(s, vi, trk, note, vel, glide_ms, tag);
}

static void voice_release(voice_t *v)
{
    v->held = 0;
    if (v->amp.stage != ENV_OFF && v->amp.stage != ENV_RELEASE) {
        v->amp.stage = ENV_RELEASE;
        v->flt.stage = v->me[0].stage = v->me[1].stage = ENV_RELEASE;
    }
}

/* a key let go: the release; a slice plays on to its gate's end (the LENGTH knob is how much of it plays, whatever the
 * note's length: slices on the steps play through as the break did), but with PLAY MODE gated (TP_SLGATED) */
static void key_release(synth_t *s, voice_t *v)
{
    if (v->engine == EG_SLICE && v->amp.stage != ENV_RELEASE && !s->par[v->trk][TP_SLGATED])
        v->held = 0;
    else
        voice_release(v);
}

void synth_note_off(synth_t *s, int trk, uint32_t tag)
{
    trk_t *t;
    int i;
    if (trk < 0 || trk >= NTRK)
        return;
    t = &s->t[trk];
    for (i = 0; i < t->mono_n; i++)              /* the mono stack (kept in every mode: harmless in poly) */
        if (t->mono_tag[i] == tag) {
            int j;
            for (j = i; j < t->mono_n - 1; j++) {
                t->mono_note[j] = t->mono_note[j + 1];
                t->mono_vel[j] = t->mono_vel[j + 1];
                t->mono_tag[j] = t->mono_tag[j + 1];
            }
            t->mono_n--;
            break;
        }
    if (trk_vmode(s, trk) != VM_POLY && t->mono_voice >= 0) {
        voice_t *v = &s->v[t->mono_voice];
        if (v->trk != trk)
            return;
        if (t->mono_n > 0 && is_circuit(s, trk) && (v->steal_phase == 1 ? v->pend_tag : v->tag) == tag) {
            t->mono_back = 1;                    /* (mono_strike_back: not before what else this moment brings) */
            return;
        }
        if (v->steal_phase == 1 && v->pend_tag == tag) {
            v->pend_held = 0;
            return;
        }
        if (v->tag != tag)
            return;
        if (t->mono_n > 0) {                     /* back to the note still held */
            int k = t->mono_n - 1;
            v->note = t->mono_note[k];
            v->tag = t->mono_tag[k];
            v->pitch = (float)v->note;
            t->last_pitch = v->pitch;
        } else {
            key_release(s, v);
        }
        return;
    }
    for (i = 0; i < NVOICE; i++) {
        voice_t *v = &s->v[i];
        if (v->trk != trk)
            continue;
        if (v->held && v->tag == tag && v->steal_phase != 1)
            key_release(s, v);
        if (v->steal_phase == 1 && v->pend_tag == tag)
            v->pend_held = 0;                    /* let go before its steal finished: just its release */
    }
}

/* a Circuit's mono, its note let go over others still held: the lowest of them is struck again, by hand (Ian) and in a pattern (Ian's
 * recording of Da Funk, Project 9, 1 Jan 2027). Once all the moment's notes are in: a new note takes its place, and a chord let go
 * together ends with the last of them */
static void mono_strike_back(synth_t *s)
{
    for (int i = 0; i < CT_NTRK; i++) {
        trk_t *t = &s->t[i];
        int k = t->mono_n - 1;
        voice_t *v = t->mono_voice >= 0 ? &s->v[t->mono_voice] : 0;
        if (!t->mono_back)
            continue;
        t->mono_back = 0;
        if (!v || v->trk != i || trk_vmode(s, i) == VM_POLY)
            continue;
        for (int j = k; j > 0; j--)
            if (t->mono_note[j - 1] < t->mono_note[k])
                k = j - 1;
        if (k >= 0)
            synth_note_on(s, i, t->mono_note[k], t->mono_vel[k], 0, t->mono_tag[k]);
        else if (v->steal_phase == 1)
            v->pend_held = 0;
        else
            key_release(s, v);
    }
}

void synth_cut(synth_t *s)
{
    int i, j;
    synth_all_off(s, -1);
    for (i = 0; i < NVOICE; i++) {
        voice_t *v = &s->v[i];
        v->amp.stage = v->flt.stage = ENV_OFF;
        v->amp.level = v->flt.level = 0.0f;
        v->steal_phase = 0;
        v->steal_gain = 1.0f;
        v->amp_cur = v->amp_step = v->glc = v->grc = v->gl_step = v->gr_step = 0.0f;
        for (j = 0; j < 8; j++)
            v->f[j] = v->cz[j] = 0.0f;
        eng_init(v);                             /* (o[]: the engine's state; a crossfade's cache free) */
    }
}
#if FM1B_SD
#endif
#ifdef PLAT_HOST
int synth_held_trk(const synth_t *s, int trk)    /* (the simulator's heldT) track trk's voices held: a key or a step
                                                  * down, or waiting to be once a steal ends */
{
    int n = 0;
    for (int i = 0; i < NVOICE; i++) {
        const voice_t *v = &s->v[i];
        n += v->trk == trk && v_sounding(v) && (v->steal_phase == 1 ? v->pend_held : v->held);
    }
    return n;
}
int synth_held_note(const synth_t *s, int trk)   /* (heldnoteT) the lowest note of those, -1: none */
{
    int n = -1;
    for (int i = 0; i < NVOICE; i++) {
        const voice_t *v = &s->v[i];
        if (v->trk == trk && v_sounding(v) && v->steal_phase != 1 && v->held && (n < 0 || v->note < n))
            n = v->note;
    }
    return n;
}
int synth_gliding(const synth_t *s, int trk)     /* (glidingT) a trax voice held on the track, its glide not done */
{
    for (int i = 0; i < NVOICE; i++) {
        const voice_t *v = &s->v[i];
        if (v->trk == trk && v_sounding(v) && v->held && v->engine == EG_CIRCUIT && circuit_gliding(v->vi))
            return 1;
    }
    return 0;
}
#endif
void synth_all_off(synth_t *s, int trk)
{
    int i;
    for (i = 0; i < NVOICE; i++) {
        voice_t *v = &s->v[i];
        if (trk >= 0 && v->trk != trk)
            continue;
        voice_release(v);
        if (v->steal_phase == 1)
            v->pend_held = 0;
    }
    for (i = 0; i < NTRK; i++)
        if (trk < 0 || i == trk) {
            s->t[i].mono_n = s->t[i].mono_back = 0;
            s->t[i].mono_voice = -1;
        }
}

void synth_choke_all(synth_t *s)
{
    synth_all_off(s, -1);
    for (int i = 0; i < NVOICE; i++) {
        voice_t *v = &s->v[i];
        if (!v_sounding(v))
            continue;
        if (v->steal_phase == 1) {               /* (fading for a note that waits: that note never starts) */
            v->steal_phase = 0;
            v->sg_step = 0.0f;
        }
        v->held = 0;
        if (v->amp.stage != ENV_OFF)
            v->amp.stage = ENV_RELEASE;
        v->pend_note = CHOKE;                    /* (its release ~8 ms: voice_config) */
    }
}

void synth_bend(synth_t *s, int trk, int cents)
{
    if (trk >= 0 && trk < NTRK)
        s->t[trk].bend_c = (int16_t)(cents < -32000 ? -32000 : cents > 32000 ? 32000 : cents);
}
perf_t *synth_perf(synth_t *s, int trk) { return &s->t[trk < 0 ? 0 : trk >= NTRK ? NTRK - 1 : trk].perf; }
void synth_lock(synth_t *s, int trk, int param, int val)
{
    int i = lock_at(param);
    if (trk >= 0 && trk < NTRK && i >= 0)
        s->t[trk].lock[i] = (uint8_t)(val < 0 ? 0 : val > 255 ? 255 : val);
}
int synth_lock_value(const synth_t *s, int trk, int param)
{
    int i = lock_at(param);
    if (trk < 0 || trk >= NTRK || i < 0 || s->t[trk].lock[i] == LOCK_NONE)
        return -1;
    return s->t[trk].lock[i];
}
void synth_tempo(synth_t *s, float bpm) { s->bpm = bpm < 20.0f ? 20.0f : bpm > 400.0f ? 400.0f : bpm; }
void synth_limit(synth_t *s, int max_voices)
{
    s->max_voices = (uint8_t)(max_voices < 1 ? 1 : max_voices > NVOICE ? NVOICE : max_voices);
}
/* a voice's cost in units of ~1.1 % of a block: on the FM-1 its measured time (or, a note just started, its track's
 * voices' and a unit for its set-up); else, and in the simulator (its samples the same every run), the model below */
#define COST_TICKS_UNIT 5.98f                    /* 1.1 % of 544 clock ticks, a frame's time */
int synth_voice_cost(const synth_t *s, int vi)
{
    const voice_t *v = &s->v[vi];
    if (!v_sounding(v))
        return 0;
#ifndef PLAT_HOST
    if (v->cost_m > 0.0f) {
        int u = (int)(v->cost_m * (1.0f / COST_TICKS_UNIT) + 0.5f) + (v->fresh & 2 ? 1 : 0);
        return u < 1 ? 1 : u > 40 ? 40 : u;
    }
#endif
    if (v->engine == EG_KNIT)                    /* (the FM-1, tools/preset_prof.py 2026-10-19: 3 and a unit and
                                                  * a half a unison voice, a unit an extra; clamped: a voice started
                                                  * this block holds its last engine's values until its first chunk) */
        return 3 + (int)(1.5f * fm_clampf(v->c.ex[2], 1.0f, (float)KNIT_MAX)) + (v->c.ex[14] > 0.0f) +
               (v->c.ex[16] > 0.0f || v->c.ex[17] > 0.0f) +
               (v->ksync || v->ksweep || v->kcross ? 3 : 0) +   /* (the Mod page: the FM-1, 2026-11-23: a synced
                                                  * voice 7.5 % of a core, plain knit's 3 %; cross 9 %, its unison's
                                                  * voices each the full path) */
               (v->kcross ? 2 + (int)(1.5f * fm_clampf(v->c.ex[2], 1.0f, (float)KNIT_MAX)) : 0) +
               (v->kanalog != 0);                /* (analog: its low-pass and saturation, an estimate) */
    if (v->engine == EG_CIRCUIT)                 /* (an estimate: about a knit voice of two and a half) */
        return 7;
    return 4;
}
void synth_duck_trigger(synth_t *s, int src)
{
    int i;
    if (s->par[SY_GLFO_TRK][TP_LTYPE] == 1 + GS_PUMP && s->par[SY_GLFO_TRK][TP_LSPEED] == src)
        s->g_sh = 1.0f, s->g_ph = 0.01f;         /* (the shared LFO's pump: its duck, held 10 ms) */
    for (i = 0; i < NTRK; i++)
        if (P(s, i, TP_LTYPE) == LT_PUMP && P(s, i, TP_LSPEED) == src) {
            s->t[i].duck = 1.0f;
            s->t[i].duck_hold = env_seconds((float)P(s, i, TP_LDEST) * (1.0f / 127.0f));
        }
}

void synth_init(synth_t *s, uint8_t (*par)[NTP])
{
    int i, j;
    uint8_t *b = (uint8_t *)s;
    for (i = 0; i < (int)sizeof *s; i++)
        b[i] = 0;
    s->par = par;
    s->bpm = 120.0f;
    s->max_voices = NVOICE;
    for (i = 0; i < NTRK; i++) {
        trk_t *t = &s->t[i];
        t->sl[0].at = t->sl[1].at = -1;          /* (no memory) */
        for (j = 0; j < NTP_LOCK + NTP_LOCK2; j++)
            t->lock[j] = LOCK_NONE;
        t->mono_voice = -1;
        t->rng = 0x9E3779B9u * (uint32_t)(i + 1);
        t->ldest = LD_NONE;
        t->me_p[0] = t->me_p[1] = LD_NONE;
        t->me_in[0][0] = t->me_in[1][0] = 0xFFu;   /* (the mod envelopes: made at the first prepare) */
        for (j = 0; j < NCK; j++)
            t->lgain[j] = 1.0f;
    }
    for (i = 0; i < NVOICE; i++) {
        voice_t *v = &s->v[i];
        v->vi = (uint8_t)i;
        v->rng = 0x2545F491u * (uint32_t)(i + 1) + 1u;
        v->steal_gain = 1.0f;
        v->engine = EG_KNIT;
        for (j = 0; j < 8; j++)
            v->env_in[j] = -1.0f;                /* the caches: nothing made yet */
        v->pan_in = v->pitch_in = -1.0f;
        eng_init(v);
    }
    for (i = 0; i < NTRK; i++)
        synth_peak[i] = 0;
}

/* -------------------------------------------------------------- prepare --- */
static inline float lfo_wave_value(int shape, float ph)   /* square, sine, ramp, saw */
{
    switch (shape & 3) {
    case 0: return ph < 0.5f ? 1.0f : -1.0f;
    case 1: return fm_sin_turns(ph);
    case 2: return 2.0f * ph - 1.0f;
    default: return 1.0f - 2.0f * ph;
    }
}
static inline float lfo_wave_trem(int shape, float ph)    /* sine, saw, exponential, square, blip */
{
    switch (shape) {
    case 1: return 1.0f - 2.0f * ph;
    case 2: return 2.0f * fm_exp2f(-8.0f * ph) - 1.0f;
    case 3: return ph < 0.5f ? 1.0f : -1.0f;
    case 4: return ph < 0.08f ? 1.0f : -1.0f;
    default: return fm_sin_turns(ph);
    }
}

/* the track-level values of every chunk boundary inside the next n frames: the LFO (wave, drift:
 * an offset on its destination; wobble: a gain and a vibrato; pump: a gain), one slot each. The
 * voices read the slots in order as they cross the boundaries. Also the meters. */
/* the shared LFO's rate in Hz: synced to the beat (16 bars .. 1/16), else free */
static float glfo_hz(int v, float bpm)
{
    static const float BEATS[GL_SYNC_N] = {64.0f, 32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 0.25f};
    if (v < GL_SYNC_N)
        return bpm * (1.0f / 60.0f) / BEATS[v];
    return 0.02f * fm_exp2f((float)(v - GL_SYNC_N) * (8.96578428f / 118.0f));   /* 0.02 .. 10 Hz */
}
static float glfo_shape(int sh, float ph, float rnd)
{
    switch (sh) {
    case GS_TRI: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    case GS_UP: return 2.0f * ph - 1.0f;
    case GS_DOWN: return 1.0f - 2.0f * ph;
    case GS_SQUARE: return ph < 0.5f ? 1.0f : -1.0f;
    case GS_RANDOM: return rnd;
    default: return fm_sin_turns(ph);
    }
}
void synth_glfo_restart(synth_t *s) { s->g_reset = 1; }
float synth_glfo_now(const synth_t *s) { return s->g_now; }
float synth_duck_now(const synth_t *s, int trk)
{
    return s->t[trk].duck * (float)P(s, trk, TP_LAMT) * (1.0f / 127.0f);
}
void synth_midi_lfo(const synth_t *s, int trk, synth_mlfo_t *o)
{
    const trk_t *t = &s->t[trk];
    const int k = s->nck - 1;                    /* (the block's last chunk) */
    o->type = (int16_t)P(s, trk, TP_LTYPE);
    o->dest = t->ldest;
    o->off = t->loff[k];
    o->cents = t->lpitch[k];
    o->gain = t->lgain[k];
    o->lf_in = t->lf_in;
    o->lf_out = t->lf_out;
}
/* the shared LFO over the block's chunks (synth.h GS_*, GD_*): its offset per chunk, which voice_chunk adds to the
 * routed tracks' destination */
static void glfo_prepare(synth_t *s)
{
    const uint8_t *g = s->par[SY_GLFO_TRK];
    int type = g[TP_LTYPE], k;
    float dph, amt;
    if (s->g_reset) {
        s->g_reset = 0;
        s->g_ph = 0.0f;
    }
    if (!type || type > NGS) {
        for (k = 0; k < NCK; k++)
            s->goff[k] = 0.0f;
        s->g_now = 0.0f;
        return;
    }
    if (type == 1 + GS_PUMP) {                    /* a pump: its duck on the tracks' volume (voice_chunk's GD_VOL:
                                                  * 1 + goff / 127 a gain), down by the depth at a hit */
        const float rel = fm_expf(-6.9f * CHUNK_S / env_seconds((float)g[TP_LDEST] * (1.0f / 127.0f)));
        const float depth = (float)g[TP_LAMT] * (1.0f / 127.0f);
        for (k = 0; k < s->nck; k++) {
            if (s->g_ph > 0.0f)
                s->g_ph -= CHUNK_S;
            else
                s->g_sh = fm_flush(s->g_sh * rel);
            s->g_now = -depth * s->g_sh;
            s->goff[k] = s->g_now * 127.0f;
        }
        return;
    }
    if (!(s->g_ph >= 0.0f && s->g_ph < 1.0f))   /* (after a pump: its hold left behind) */
        s->g_ph = 0.0f;
    dph = glfo_hz(g[TP_LSPEED], s->bpm) * CHUNK_S;
    amt = fm_clampf(((float)g[TP_LAMT] - 64.0f) * (127.0f / 63.0f), -127.0f, 127.0f);
    for (k = 0; k < s->nck; k++) {
        float ph = s->g_ph + dph;
        if (ph >= 1.0f) {
            ph -= 1.0f;
            if (!s->g_rng)
                s->g_rng = 0x9E3779B9u;
            s->g_sh = 2.0f * (float)(xs(&s->g_rng) >> 8) * (1.0f / 16777216.0f) - 1.0f;   /* a fresh step a cycle */
        }
        s->g_ph = ph;
        s->g_now = glfo_shape(type - 1, ph, s->g_sh);
        s->goff[k] = s->g_now * amt;
    }
}
/* MOD VIEW's values (synth.h synth_mod) from voice v of track trk, the block's first chunk's LFOs: what voice_chunk
 * adds, as it adds it (the LFO's fade envelope by the voice's time). None sounding (v 0): what moves the track's sound
 * anyway, the free-running LFO (synth_prepare runs it with or without voices; no fade) and the shared LFO; no
 * envelopes, and a regular LFO nothing (it waits for a note) */
static void mod_publish(const synth_t *s, const voice_t *v, int trk)
{
    static const int8_t GD_TP[NGD] = {TP_CUT, TP_RES, -1, TP_PAN, -1, TP_SEND1, TP_SEND2, TP_CAMT};
    volatile synth_mod_t *m = &synth_mod;
    const trk_t *t = &s->t[trk];
    const uint8_t *gp = s->par[SY_GLFO_TRK];
    int gd = ((gp[TP_LX] & 15) | (gp[TP_LX2] & 15) << 4) >> trk & 1 ? glfo_dest(gp) : -1;
    float lenv = 1.0f, lo, cut;
    m->ast = m->fst = m->mst[0] = m->mst[1] = 0;
    m->mp[0] = m->mp[1] = -1;
    if (!v) {
        if (P(s, trk, TP_LDEST) < LD_FREE)
            lenv = 0.0f;
    } else if (t->lf_in > 0.0f)
        lenv = fm_minf(v->tsec / t->lf_in, 1.0f);
    else if (t->lf_out > 0.0f)
        lenv = fm_maxf(1.0f - v->tsec / t->lf_out, 0.0f);
    lo = t->loff[0] * lenv;
    cut = (t->ldest == TP_CUT ? lo : 0.0f) + (gd == GD_CUT ? s->goff[0] : 0.0f);
    if (v)
        cut += v->flt.level * v->c.fenv_oct * (127.0f / 8.64385619f);
    for (int k = 0; v && k < 2; k++) {          /* the mod envelopes: what each adds to its knob now (a cutoff's: cut) */
        const float o = v->me[k].level * t->me_amt[k];
        if (t->me_p[k] != LD_NONE) {             /* (the Mod env pages' dot: only one that runs) */
            m->mst[k] = v->me[k].stage;
            m->mlv[k] = v->me[k].level;
        }
        if (t->me_p[k] == TP_CUT)
            cut += o;
        else if (t->me_p[k] >= 0 && o != 0.0f) {
            m->mp[k] = t->me_p[k];
            m->moff[k] = o;
        }
    }
    m->cut = cut;
    m->loff = lo;
    m->goff = s->goff[0];
    m->lp = (int16_t)(t->ldest >= 0 && lo != 0.0f ? t->ldest : -1);   /* (an LFO off, or of no amount: 0) */
    m->gp = (int16_t)(gd >= 0 && s->goff[0] != 0.0f ? GD_TP[gd] : -1);
    if (v) {
        m->ast = v->amp.stage;
        m->alv = v->amp.level;
        m->fst = v->flt.stage;
        m->flv = v->flt.level;
    }
    m->of = (uint8_t)trk;
}
static void bus_prepare(synth_t *s, uint32_t n);
/* a track's mod envelopes for the block: their targets, their steps a chunk (voice_chunk, me_chunk) */
static void me_prepare(synth_t *s, int i, int engine)
{
    trk_t *t = &s->t[i];
    for (int k = 0; k < 2; k++) {
        int same = t->me_in[k][0] == engine;     /* (the same as the last block's: nothing to make again) */
        t->me_in[k][0] = (uint8_t)engine;
        for (int f = 0; f < ME_N; f++) {
            const uint8_t x = (uint8_t)P2(s, i, TP_ME(k, f));
            same &= t->me_in[k][1 + f] == x;
            t->me_in[k][1 + f] = x;
        }
        if (same)
            continue;
        const int tg = P2(s, i, TP_ME(k, ME_TGT));
        const int d = tg && menv_target_ok(engine, tg - 1) ? menv_target_par(tg - 1) : LD_NONE;
        const float a = (float)(P2(s, i, TP_ME(k, ME_AMT)) - 64) * (1.0f / 63.0f);
        t->me_p[k] = (int16_t)d;
        if (d == LD_NONE)
            continue;
        if (d == LD_PITCH) {
            t->me_amt[k] = a * 1200.0f;         /* (cents: +-12 semitones, as the LFO) */
        } else {
            const tp_info_t *in = tp_info(d, engine);
            t->me_amt[k] = a * (float)(in->hi - in->lo);
            t->me_lo[k] = in->lo;
            t->me_hi[k] = in->hi;
        }
        t->me_c[k][0] = 1.0f - me_coef(P2(s, i, TP_ME(k, ME_A)), 1.0f);   /* (the attack's step: the time's rate) */
        t->me_c[k][1] = me_coef(P2(s, i, TP_ME(k, ME_D)), 6.9f);
        t->me_c[k][2] = (float)P2(s, i, TP_ME(k, ME_S)) * (1.0f / 127.0f);
        t->me_c[k][3] = me_coef(P2(s, i, TP_ME(k, ME_R)), 6.9f);
        t->me_loop[k] = (uint8_t)(P2(s, i, TP_ME(k, ME_LOOP)) != 0);
    }
}
void synth_prepare(synth_t *s, uint32_t n)
{
    float tpk[NTRK];
    int i, k, nck = 0, mt = synth_mod.trk;
    const voice_t *mv = 0;
    uint32_t off = (SY_CHUNK - s->pos) % SY_CHUNK;
    mono_strike_back(s);
    for (; off < n && nck < NCK; off += SY_CHUNK)
        nck++;
    s->nck = (uint8_t)(nck ? nck : 1);
    glfo_prepare(s);
    for (i = 0; i < NTRK; i++)
        tpk[i] = 0.0f;
    for (k = 0; k < NVOICE; k++) {               /* each track's loudest voice, the voices' peaks cleared: one pass;
                                                  * and MOD VIEW's track's newest sounding voice */
        voice_t *v = &s->v[k];
        if (v->trk < NTRK) {
            float pk = s->grp[k] ? v->peak * s->t[v->trk].bus_g : v->peak;   /* (on a bus: before its gains) */
            if (pk > tpk[v->trk])
                tpk[v->trk] = pk;
            v->peak = 0.0f;
            if (v->trk == mt && v_sounding(v) && (!mv || v->age > mv->age))
                mv = v;
        }
    }
    for (i = 0; i < NTRK; i++) {
        trk_t *t = &s->t[i];
        int type = P(s, i, TP_LTYPE), lx = P(s, i, TP_LX), lx2 = P(s, i, TP_LX2), engine = P(s, i, TP_ENGINE);
        float hz = type == LT_PUMP ? 0.0f : lfo_hz(P(s, i, TP_LSPEED), s->bpm), dph = hz * CHUNK_S;
        float amt = (float)P(s, i, TP_LAMT), pk = 0.0f, vib = 0.0f, vol = 0.0f;
        {   /* the performance pitch: from the last stretch's value to this one's over the chunks (one stretch
             * behind, smooth); a note on the track since: at its value at once */
            float to = (float)t->perf.pitch_c;
            t->pb_base = t->pb_snap ? to : t->pb_last;
            t->pb_step = (to - t->pb_base) / (float)s->nck;
            t->pb_base = to - t->pb_step * (float)s->nck;      /* (the last chunk exactly at the value) */
            t->pb_last = to;
            t->pb_snap = 0;
        }
        t->ldest = LD_NONE;
        lfo_x[i][0] = 0;
        t->lscale = 0.0f;
        t->lf_in = t->lf_out = 0.0f;
        if (type == LT_WAVE || type == LT_DRIFT) {
            int d = engine == EG_MIDI ? midi_lfo_knob(lx > 8 ? 8 : lx)   /* (a MIDI track's: its knobs, the bend) */
                    : lx < 4 ? LD_TP[P(s, i, TP_LDEST) & 3][lx] : lfo_ext(engine, P(s, i, TP_LDEST) & 3, lx - 4);
            t->ldest = (int16_t)d;
            if (engine == EG_MIDI) {
                t->lscale = 1.0f;                /* (0..127: as a CC) */
            } else if (d >= 0) {
                const tp_info_t *in = tp_info(d, engine);
                lfo_x[i][0] = (uint8_t)(lx >= 4);
                lfo_x[i][1] = in->lo;
                lfo_x[i][2] = (uint8_t)tp_auto_hi(d, engine);
                t->lscale = (float)(lfo_x[i][2] - in->lo) * (1.0f / 127.0f);
            } else if (d == LD_PITCH) {
                t->lscale = 1.0f;
            }
            if (type == LT_DRIFT)
                fade_secs(lx2, &t->lf_in, &t->lf_out);
        } else if (type == LT_WOBBLE) {
            fade_secs(lx, &t->lf_in, &t->lf_out);
            vib = (amt - 64.0f) * (100.0f / 63.0f);                 /* cents */
            vol = ((float)P(s, i, TP_LDEST) - 64.0f) * (1.0f / 63.0f);
        }
        me_prepare(s, i, engine);
        for (k = 0; k < nck; k++) {
            float ph, val = 0.0f, pitch = 0.0f, gain = 1.0f;
            ph = t->lfo_ph + dph;
            if (ph >= 1.0f) {
                ph -= 1.0f;
                t->lfo_sh = frand(&t->rng);      /* a fresh sample on every cycle */
            }
            t->lfo_ph = ph;
            switch (type) {
            case LT_WAVE:                       /* (shape 4, random: the cycle's sample held, the 101's S&H) */
                val = (lx2 == 4 ? t->lfo_sh : lfo_wave_value(lx2, ph)) * (amt - 64.0f) * (127.0f / 63.0f) * t->lscale;
                break;
            case LT_DRIFT: {                    /* a wander: slews to each cycle's sample within a quarter cycle */
                float sm = fm_minf(4.0f * dph, 1.0f);
                t->lfo_sm += (t->lfo_sh - t->lfo_sm) * sm;
                val = (0.5f + 0.5f * t->lfo_sm) * amt * t->lscale;
                break;
            }
            case LT_WOBBLE: {
                float w = lfo_wave_trem(lx2, ph);
                pitch = w * vib;
                gain = vol >= 0.0f ? 1.0f - vol * (0.5f - 0.5f * w) : 1.0f + vol * (0.5f + 0.5f * w);
                break;
            }
            case LT_PUMP: {
                if (t->duck_hold > 0.0f)
                    t->duck_hold -= CHUNK_S;
                else
                    t->duck *= fm_expf(-6.9f * CHUNK_S / env_seconds((float)lx * (1.0f / 127.0f)));
                gain = 1.0f - amt * (1.0f / 127.0f) * t->duck;
                break;
            }
            default: break;
            }
            t->loff[k] = val;
            t->lpitch[k] = pitch;
            t->lgain[k] = gain;
        }
        pk = tpk[i];                             /* the meter: the loudest voice of the track (gathered above) */
        {
            uint32_t q = (uint32_t)(fm_minf(pk, 2.0f) * 16383.5f), old = synth_peak[i];
            old = old - (old >> 4);              /* the fall: about 1/16 a block */
            synth_peak[i] = (uint16_t)(q > old ? q : old);
        }
    }
    if (mt < NTRK)
        mod_publish(s, mv, mt);
    for (k = 0; k < NVOICE; k++)
        s->v[k].ck = 0;
    s->pos = (uint16_t)((s->pos + n) % SY_CHUNK);
    circuit_prepare(n);                          /* (new patches in, before their voices and their chorus's memory) */
    bus_prepare(s, n);                           /* (after the LFOs: their values this block) */
}

/* ---------------------------------------------------------- the slots --- */
/* a track's two slots (synth.h TP_SLOT, dsp/efx.c's effects): on its bus (bus_prepare, bus_out; a kit's
 * synth_kit_slots), and the voices' part (char_prep): a ring's sine at each note, a tape's wow on their pitch */
const uint16_t TP_SLOT[2][SL_N] = {
    {TP_CTYPE, TP_CAMT, TP_CTONE, TP_S1K3, TP_CMIX, TP_S1X1, TP_S1X2, TP_S1X3, TP_S1X4},
    {TP_ITYPE, TP_I1, TP_I2, TP_I3, TP_S2MIX, TP_S2X1, TP_S2X2, TP_S2X3, TP_S2X4}};
int tp_slot_of(int p, int *j)
{
    for (int q = 0; q < 2; q++)
        for (int k = 0; k < SL_N; k++)
            if (TP_SLOT[q][k] == p)
                return *j = k, q;
    return -1;
}
static inline int PS(const synth_t *s, int trk, int p) { return p < NTP_LOCK ? P(s, trk, p) : P2(s, trk, p); }
/* voice_chunk's reads (its P, P2, pf): through lk, the track's locks or a copy with the mod envelopes' values in */
static inline int PL(const uint8_t *lk, const synth_t *s, int trk, int at, int p)   /* (at: p's lock's place) */
{
    uint8_t l = lk[at];
    return l != LOCK_NONE ? l : s->par[trk][p];
}
static inline float pfl(const uint8_t *lk, const synth_t *s, int trk, int p, int dest, float off)
{
    float x = (float)PL(lk, s, trk, p, p);
    if (p == dest)
        x = fm_clampf(x + off, 0.0f, 127.0f);
    return x;
}
/* the mod envelopes' step a chunk (synth_prepare's coefficients): their targets' values into a copy of the track's
 * locks (ml; *lk then points at it), as a lock would set them; their pitch's offset returned, cents */
static __attribute__((noinline)) float me_chunk(const synth_t *s, voice_t *v, uint8_t *ml, const uint8_t **lk)
{
    const trk_t *t = &s->t[v->trk];
    float pitch = 0.0f;
    int copied = 0;
#ifdef __clang__
#pragma clang loop unroll(disable)
#endif
    for (int i = 0; i < 2; i++) {
        env_t *e = &v->me[i];
        const int d = t->me_p[i];
        if (d == LD_NONE)
            continue;
        env_step(e, t->me_c[i][0], t->me_c[i][1], t->me_c[i][2], t->me_c[i][3]);
        if (t->me_loop[i] && e->stage == ENV_SUSTAIN && v->held)
            e->stage = ENV_ATTACK;               /* (LOOP: up again from where it is) */
        if (d == LD_PITCH) {
            pitch += e->level * t->me_amt[i];
        } else {
            const int at = lock_at(d);
            if (!copied) {
                for (int j = 0; j < NTP_LOCK + NTP_LOCK2; j++)
                    ml[j] = t->lock[j];
                copied = 1;
                *lk = ml;
            }
            ml[at] = (uint8_t)(int)(fm_clampf((float)(ml[at] != LOCK_NONE ? ml[at] : s->par[v->trk][d]) +
                                              e->level * t->me_amt[i], (float)t->me_lo[i], (float)t->me_hi[i]) + 0.5f);
        }
    }
    return pitch;
}
/* the LFO on a control past its module's four (trk_t lext): the value into the voice's copy of the locks, as a mod
 * envelope's (the same copy, when one runs) */
static __attribute__((noinline)) void lfo_lock(const synth_t *s, const trk_t *t, int trk, uint8_t *ml, const uint8_t **lk,
                                               float off)
{
    const int at = lock_at(t->ldest);
    if (*lk != ml) {
        for (int j = 0; j < NTP_LOCK + NTP_LOCK2; j++)
            ml[j] = t->lock[j];
        *lk = ml;
    }
    ml[at] = (uint8_t)(int)(fm_clampf((float)(ml[at] != LOCK_NONE ? ml[at] : s->par[trk][t->ldest]) + off,
                                      (float)lfo_x[trk][1], (float)lfo_x[trk][2]) + 0.5f);
}
static inline float pfs(const synth_t *s, int trk, int p, int dest, float off)   /* pf for any of a slot's */
{
    float x = (float)PS(s, trk, p);
    if (p == dest)
        x = fm_clampf(x + off, 0.0f, 127.0f);
    return x;
}
const uint8_t (*synth_kpar)[NTP];
static inline int PK(const synth_t *s, int trk, int p, int kit)   /* PS for a slot of a kit too (synth_kpar) */
{
    return kit && synth_kpar ? synth_kpar[trk][p] : PS(s, trk, p);
}
static inline int slot_ef(const synth_t *s, int trk, int q, int kit)   /* a slot's effect, EF_OFF at mix 0 */
{
    int ef = PK(s, trk, TP_SLOT[q][SL_EF], kit);
    return ef < NEF && PK(s, trk, TP_SLOT[q][SL_MIX], kit) ? ef : EF_OFF;
}
static inline int voice_ring(const synth_t *s, int trk)   /* the slot whose ring the voices run: 1 + q, 0 none */
{
    return slot_ef(s, trk, 0, 0) == EF_RING ? 1 : slot_ef(s, trk, 1, 0) == EF_RING ? 2 : 0;
}
/* a voice's stage (c.cx[]) for the chunk from its slot's knobs, the LFO's offset on its first, and the note's frequency
 * (ring): the voices' ring; off its track's bus (a voice not grouped this block), slot 1's dirt or color as the
 * character ran. The state (cz) starts from 0 when the type changes */
static void char_prep(synth_t *s, voice_t *v, int dest, float off, float gch)   /* (gch: the shared LFO on slot 1's knob 1) */
{
    cfg_t *c = &v->c;
    int trk = v->trk, q = voice_ring(s, trk) - 1, type, mix, i, dry = 0;
    if (q < 0) {                                 /* (no ring: slot 1's, off the bus) */
        q = 0;
        type = slot_ef(s, trk, 0, 0);
        if (!efx_is_char(type) || s->grp[v->vi])
            type = EF_OFF;
    } else
        type = EF_RING;
    mix = PS(s, trk, TP_SLOT[q][SL_MIX]);
    if (c->ctype == EF_RING && type != EF_RING && !v->fresh && v->cz[6] != 0.0f && c->cx[7] != 0.0f) {
        type = EF_RING;                          /* (a ring turned off while it sounds: a chunk more, to dry) */
        mix = 0;
    }
    if (type != c->ctype) {
        for (i = 0; i < 8; i++)
            v->cz[i] = 0.0f;
        dry = type == EF_RING && !v->fresh;      /* (a ring turned on while it sounds: from dry) */
        c->ctype = (uint8_t)type;
    }
    if (type == EF_OFF)
        return;
    {   /* (the coefficients cost exps: made again only when what they come from moved) */
        const int pa = TP_SLOT[q][SL_K1], pt = TP_SLOT[q][SL_K2];
        float was[3] = {c->cx[0], c->cx[1], c->cx[7]};
        const int ran = v->cz[6] != 0.0f || dry; /* (cz[6]: 0 a new note or type, so it starts where it is) */
        float a = fm_clampf(pfs(s, trk, pa, dest, off) + (q ? 0.0f : gch), 0.0f, 127.0f) * (1.0f / 127.0f);
        float t = fm_minf((float)PS(s, trk, pt), 127.0f) * (1.0f / 127.0f), f = type == EF_RING ? c->freq : 0.0f;
        c->cx[7] = fm_minf((float)mix, 127.0f) * (1.0f / 127.0f);
        if (type == EF_RING)
            a = efx_ring_glide(a, c->cin[0], &v->cz[6]);
        if (type != c->cin_type || a != c->cin[0] || t != c->cin[1] || f != c->cin[2]) {
            efx_char_coefs(type, a, t, c->freq, c->cx);
            c->cin_type = (uint8_t)type;
            c->cin[0] = a;
            c->cin[1] = t;
            c->cin[2] = f;
        }
        if (type == EF_RING && dry)
            was[0] = c->cx[0], was[1] = c->cx[1], was[2] = 0.0f;
        if (type == EF_RING)                     /* its gains and mix ramped across the chunk from where they were */
            efx_ring_from(c->cx, v->cz, ran ? was : 0, SY_CHUNK);
    }
    if (type == EF_RING)                         /* the phasor back to unit length, once a chunk (or at 1 + 0i) */
        efx_ring_norm(v->cz);
}

/* the slot pages' picture (synth.h) */
float slot_picture(const uint8_t *par, int q, int mix, float u)
{
    int ef = par[TP_SLOT[q][SL_EF]];
    return efx_char_picture(efx_is_char(ef) ? ef : EF_OFF, par[TP_SLOT[q][SL_K1]], par[TP_SLOT[q][SL_K2]],
                            mix < 0 ? par[TP_SLOT[q][SL_MIX]] : mix, u);
}

/* ------------------------------------------------------------ the chunk --- */
static void voice_pitch(synth_t *s, voice_t *v)
{
    v->c.freq = 440.0f * fm_exp2f((v->pitch_cur - 69.0f + v->c.pitch_off * 0.01f) * (1.0f / 12.0f));
    if (v->c.freq > 18000.0f)
        v->c.freq = 18000.0f;
    eng_prep(v, s);
}

/* a chunk boundary: the parameters into c */
#define P(s, trk, p) PL(lk, s, trk, p, p)        /* (voice_chunk reads its locks through lk) */
#define P2(s, trk, p) PL(lk, s, trk, NTP_LOCK + (p) - TP_O2FINE, p)
#define pf(s, trk, p, dest, off) pfl(lk, s, trk, p, dest, off)
/* the cents a track adds to its notes at chunk k: bend, the performance pitch, the vibrato, its LFO (off) and the shared
 * one (g) on the pitch (+-12 semitones at 100 %), the sound's octave (Play's fourth knob) */
static inline float chunk_cents(const synth_t *s, const trk_t *t, const uint8_t *lk, int trk, int k, float off, float g,
                                float lenv)
{
    const int oc = P(s, trk, TP_OCT);
    return (float)t->bend_c + t->pb_base + t->pb_step * (float)(k + 1) + t->lpitch[k] * lenv +
           (off + g) * (1200.0f / 127.0f) + (float)((oc > 4 ? 4 : oc) - 2) * 1200.0f;
}
static void voice_chunk(synth_t *s, voice_t *v)
{
    trk_t *t = &s->t[v->trk];
    cfg_t *c = &v->c;
    int trk = v->trk, k = v->ck < s->nck ? v->ck : s->nck - 1, dest = t->ldest, i;
    float lenv = 1.0f, off, lg, vol, lev, pan, vg, res, mpitch = 0.0f;
    const uint8_t *lk = t->lock;                 /* the locks this voice reads (P, P2, pf below): the track's, or with a mod
                                                  * envelope running theirs and its values (me_chunk) */
    uint8_t mlk[NTP_LOCK + NTP_LOCK2];
    const uint8_t *gp = s->par[SY_GLFO_TRK];
    const int groute = (gp[TP_LX] & 15) | (gp[TP_LX2] & 15) << 4;
    const float g = groute >> trk & 1 ? s->goff[k] : 0.0f;   /* the shared LFO on this track (synth.h GD_*) */
    const int gd = g != 0.0f ? glfo_dest(gp) : -1;
    v->ck = (uint8_t)(v->ck + 1);
    v->nchunk = (uint8_t)(v->nchunk + 1);
    if (!v_sounding(v))
        return;
    if (v->fresh && v->engine == EG_KNIT) {      /* analog's spread, at the note's first chunk (here, not in the note's
                                                  * start: that runs from RAM): its own pitch, cutoff, envelope times */
        int an = P2(s, trk, TP_KANALOG);
        v->kanalog = (uint8_t)(an > 127 ? 127 : an);
        if (an) {
            v->kan_p = frand(&v->rng);
            v->kan_c = frand(&v->rng);
            v->kan_e = frand(&v->rng);
            for (i = 0; i < 8; i++)
                v->env_in[i] = -1.0f;            /* (its times: made again with this note's spread) */
        }
    }
    /* the LFO's fade envelope: this voice's time since its note */
    if (t->lf_in > 0.0f)
        lenv = fm_minf(v->tsec / t->lf_in, 1.0f);
    else if (t->lf_out > 0.0f)
        lenv = fm_maxf(1.0f - v->tsec / t->lf_out, 0.0f);
    v->tsec += CHUNK_S;
    off = t->loff[k] * lenv;
    lg = 1.0f - (1.0f - t->lgain[k]) * lenv;
    if (t->me_p[0] != LD_NONE || t->me_p[1] != LD_NONE)
        mpitch = me_chunk(s, v, mlk, &lk);
    if (lfo_x[trk][0] && dest >= 0) {            /* (a control past the module's four: no pf below reads it) */
        lfo_lock(s, t, trk, mlk, &lk, off);
        dest = LD_NONE;
    }
    if (v->engine == EG_CIRCUIT) {               /* (its patch: made ready by the main loop; the pan, the volume: on its bus) */
        c->pitch_off = chunk_cents(s, t, lk, trk, k, (dest == LD_PITCH ? off : 0.0f), (gd == GD_PITCH ? g : 0.0f), lenv) +
                       mpitch + (t->wowon ? t->wowc[k] : 0.0f);
        c->cut_oct = (float)(P(s, trk, TP_CUT) - PL(t->lock, s, trk, TP_CUT, TP_CUT)) + (dest == TP_CUT ? off : 0.0f) +
                     (float)t->perf.cut + (gd == GD_CUT ? g : 0.0f);   /* (the knob's steps) */
        c->gl = lg * (gd == GD_VOL ? fm_clampf(1.0f + g * (1.0f / 127.0f), 0.0f, 2.0f) : 1.0f);
        c->mute = t->perf.mute & 1u;
#ifdef PLAT_HOST
        if (!(synth_host_solo >> trk & 1u))
            c->mute = 1;
#endif
        c->ctype = EF_OFF;
        return;
    }
    {
        int gm = v->fresh ? 0 : E_GLIDE[v->engine < NENGINE ? v->engine : 0];
        for (i = 0; i < 4; i++) {
            float e;
            c->ek[i] = fm_minf(pf(s, trk, TP_E1 + i, dest, off), 127.0f);   /* a foreign lock value stays in range */
            e = c->ek[i] * (1.0f / 127.0f);
            c->e[i] = gm >> i & 1 ? glide_to(c->e[i], e) : e;   /* (a fresh voice: at its values at once) */
        }
    }
    {   /* the envelopes' coefficients cost an exp each: only for a knob that moved */
        static const uint8_t EP[8] = {TP_A, TP_D, TP_S, TP_R, TP_FA, TP_FD, TP_FS, TP_FR};
        float *co[8];
        co[0] = &c->amp_ar; co[1] = &c->amp_dc; co[2] = &c->amp_sl; co[3] = &c->amp_rc;
        co[4] = &c->flt_ar; co[5] = &c->flt_dc; co[6] = &c->flt_sl; co[7] = &c->flt_rc;
        for (i = 0; i < 8; i++) {
            float x = pf(s, trk, EP[i], dest, off) * (1.0f / 127.0f);
            if (i == 3 && v->pend_note >= CHOKE_CARD && !v->steal_phase) {   /* (choked: its release ~8 ms, the knob's
                                                  * again at its next note; a card ring's too: the budget leaves a
                                                  * choked voice out, and 20 ms let an eighth stereo voice in, cap.xy) */
                *co[3] = env_coef(0.008f);
                v->env_in[3] = -1.0f;
                continue;
            }
            if (x == v->env_in[i])
                continue;
            v->env_in[i] = x;
            {
                float sec = env_seconds(x);
                if (v->engine == EG_KNIT && v->kanalog)   /* (analog: this note's times up to 25 % apart) */
                    sec *= 1.0f + v->kan_e * (float)v->kanalog * (0.25f / 127.0f);
                *co[i] = (i & 3) == 0 ? env_rate(sec) : (i & 3) == 2 ? x : env_coef(sec);
            }
        }
    }
    /* the filter: 50 Hz .. 20 kHz over the knob, the performance offset, keytrack, velocity */
    {   /* the cutoff and the resonance glide too (~10 ms), as the engine knobs */
        float co = (pf(s, trk, TP_CUT, dest, off) + (float)t->perf.cut + (gd == GD_CUT ? g : 0.0f)) * (8.64385619f / 127.0f)
                   + pf(s, trk, TP_KTRK, dest, off) * (1.0f / 127.0f) * (v->pitch - 60.0f) * (1.0f / 12.0f);
        if (v->engine == EG_KNIT && v->kanalog)   /* (analog: this note's cutoff up to 0.35 octave apart) */
            co += v->kan_c * (float)v->kanalog * (0.35f / 127.0f);
        c->cut_oct = v->fresh ? co : glide_to(c->cut_oct, co);
    }
    c->fenv_oct = (pf(s, trk, TP_FENV, dest, off) - 64.0f) * (6.0f / 64.0f) * (0.5f + 0.5f * v->vel);
    res = fm_clampf((pf(s, trk, TP_RES, dest, off) + (gd == GD_RES ? g : 0.0f)) * (1.0f / 127.0f), 0.0f, 1.0f);
    if (!v->fresh)
        res = glide_to(c->kres * 0.25f, res);
    c->kq = 2.0f * fm_exp2f(-res * 4.3f);        /* Q 0.5 .. 10 */
    c->kres = res * 4.0f;                        /* the ladder's feedback */
    c->ftype = (uint8_t)P(s, trk, TP_FTYPE);
    if (c->ftype >= NFT)
        c->ftype = FT_LP24;
    {   /* the low cut: 20 Hz .. 2 kHz over 1..127 (0 off) */
        const int hv = P2(s, trk, TP_HPF);
        c->hpk = hv ? 1.0f - fm_expf(-FM_TWO_PI * 20.0f * fm_exp2f((float)hv * (6.64f / 127.0f)) * INV_SR) : 0.0f;
    }
    c->mute = t->perf.mute & 1u;
#ifdef PLAT_HOST
    if (!(synth_host_solo >> trk & 1u))          /* the host's stems (LOOM_SOLO): a track left out is muted */
        c->mute = 1;
#endif
    /* gains */
    vol = pf(s, trk, TP_VOLUME, dest, off) * (1.0f / 127.0f);
    lev = tp_level_gain(P(s, trk, TP_LEVEL)) * (100.0f / 127.0f);
    {
        vg = (0.25f + 0.75f * v->vel * v->vel) * lg *
             (s->grp[v->vi] ? 1.41421356f : vol * vol * lev * (1.0f - 0.6f * res));   /* (on its track's
                                                  * bus: the volume, the fader and the resonance's make-up after the
                                                  * stage, bus_prepare; the pan made up for) */
    }
    if (gd == GD_VOL)                            /* (a tremolo: down to silence, up to +6 dB) */
        vg *= fm_clampf(1.0f + g * (1.0f / 127.0f), 0.0f, 2.0f);
    pan = fm_clampf((pf(s, trk, TP_PAN, dest, off) - 64.0f + (float)t->perf.pan + (gd == GD_PAN ? g : 0.0f)) *
                    (1.0f / 64.0f), -1.0f, 1.0f);
    if (pan != v->pan_in || v->fresh) {          /* the pan's cos / sin: only when it moved */
        v->pan_in = pan;
        v->pan_l = pan == 0.0f ? 0.70710678f : fm_cosf((pan + 1.0f) * 0.78539816f);   /* centre: exactly equal */
        v->pan_r = pan == 0.0f ? 0.70710678f : fm_sinf((pan + 1.0f) * 0.78539816f);
    }
    c->gl = v->pan_l * vg;
    c->gr = v->pan_r * vg;
    c->g1 = fm_clampf((float)(P(s, trk, TP_SEND1) + t->perf.send1) + (gd == GD_SEND1 ? g : 0.0f), 0.0f, 127.0f) * (1.0f / 127.0f);
    c->g2 = fm_clampf((float)(P(s, trk, TP_SEND2) + t->perf.send2) + (gd == GD_SEND2 ? g : 0.0f), 0.0f, 127.0f) * (1.0f / 127.0f);
    if (s->grp[v->vi])                           /* (on its track's bus: the bus sends, after the stage) */
        c->g1 = c->g2 = 0.0f;
    /* pitch: the glide, bend, performance pitch, vibrato, an LFO on the pitch (+-12 semitones at 100 %) */
    v->pitch_cur += (v->pitch - v->pitch_cur) * v->glide_k;
    c->pitch_off = chunk_cents(s, t, lk, trk, k, dest == LD_PITCH ? off : 0.0f, gd == GD_PITCH ? g : 0.0f, lenv);
    if (v->engine == EG_KNIT && v->kanalog)      /* (analog: this note up to 8 cents off) */
        c->pitch_off += v->kan_p * (float)v->kanalog * (8.0f / 127.0f);
    c->pitch_off += mpitch;                      /* (a mod envelope on the pitch: cents) */
    if (s->grp[v->vi] && t->wowon)               /* (on its track's bus: the track's wow, every note's the same) */
        c->pitch_off += t->wowc[k];
    else if (c->ctype == EF_TAPE) {              /* the tape's wow and flutter (efx_char_coefs: cx[3] cents) */
        v->cz[4] = wrap1(v->cz[4] + 0.55f * (float)SY_CHUNK * INV_SR);
        v->cz[5] = wrap1(v->cz[5] + 6.1f * (float)SY_CHUNK * INV_SR);
        c->pitch_off += c->cx[3] * c->cx[7] * (fm_sin_turns(v->cz[4]) + 0.25f * fm_sin_turns(v->cz[5]));
    }
    {   /* the frequency and the engine's increments: when the pitch or a knob moved (or every 4th
         * chunk: the organ's pitch wobble and phasor trim); knit's and rayon's second pages: when they moved */
        float pin = v->pitch_cur + c->pitch_off * 0.01f;
        int moved = pin != v->pitch_in || v->fresh || (v->nchunk & 3) == 0;
        if (v->engine == EG_SAMPLE) {          /* its loop page (smp_prep) */
            float a = (float)P(s, trk, TP_X1), b = (float)P(s, trk, TP_X2);
            moved |= a != c->ex[8] || b != c->ex[9];
            c->ex[8] = a;
            c->ex[9] = b;
        }
        if (v->engine == EG_KNIT) {            /* its second page (knit_prep) */
            for (i = 0; i < 4; i++) {
                float xv = (float)P(s, trk, TP_X1 + i);
                if (i == 0)                      /* (osc 2's fine, in cents: TP_O2FINE) */
                    xv += (float)(P2(s, trk, TP_O2FINE) - 64) * 0.01f;
                moved |= xv != c->ex[18 + i];
                c->ex[18 + i] = xv;
            }
            {   /* osc 2's wave (knit_loop reads it as it is: no increments move) */
                int w = P2(s, trk, TP_O2WAVE);
                v->o2w = (uint8_t)(w >= O2W_TRI && w < NO2W ? w - 2 : o2w_shaped(w));
                v->o[9] = (float)P2(s, trk, TP_O2SHAPE) * (1.0f / 127.0f);
            }
            {   /* the Mod page (knit_loop reads them as they are; cross also asks for osc 2's increment) */
                int sw = P2(s, trk, TP_KSWEEP), cr = P2(s, trk, TP_KCROSS);
                moved |= (cr != 0) != (v->kcross != 0);
                v->ksync = (uint8_t)(P2(s, trk, TP_KSYNC) != 0);
                v->ksweep = (uint8_t)(sw > KSWEEP_MAX ? KSWEEP_MAX : sw);
                v->kcross = (uint8_t)(cr > 127 ? 127 : cr);
                v->ksub = (uint8_t)(P2(s, trk, TP_KSUB) % NKS);
                v->kswto = (uint8_t)(P2(s, trk, TP_KSWTO) != 0);
                v->k1cut = (uint8_t)(P2(s, trk, TP_K1CUT) > 127 ? 127 : P2(s, trk, TP_K1CUT));
            }
            {   /* analog (knit_loop, knit_chunk read it; its spread drawn at the note: voice_start) */
                int an = P2(s, trk, TP_KANALOG);
                v->kanalog = (uint8_t)(an > 127 ? 127 : an);
            }
        }
        for (i = 0; i < 4 && !moved; i++)
            moved = c->e[i] != v->e_in[i];
        if (moved) {
            v->pitch_in = pin;
            for (i = 0; i < 4; i++)
                v->e_in[i] = c->e[i];
            voice_pitch(s, v);
        }
    }
    eng_chunk(v);
    char_prep(s, v, dest, off, gd == GD_CHAR ? g : 0.0f);
}

#undef P
#undef P2
#undef pf

/* the steal's turn: the old note has faded; start the pending one here, mid-chunk */
static void voice_steal(synth_t *s, voice_t *v)
{
    int held = v->pend_held;
    v->amp.stage = ENV_OFF;                      /* so voice_start sees a fresh voice */
    v->amp.level = v->flt.level = 0.0f;
    v->steal_phase = 0;                          /* the new note at once at full gain: its own envelope rises from 0, as
                                                  * a free voice's (a fade-in here softened every attack after a steal:
                                                  * long releases on a busy track, 2026-11-29) */
    v->steal_gain = 1.0f;
    v->amp_cur = 0.0f;
    voice_start(s, v, v->pend_note, v->pend_vel, v->pend_glide, v->pend_tag, held, 1);
    v->pitch_cur = v->engine == EG_CIRCUIT ? -1.0f : v->pitch;                   /* a stolen voice does not glide from the old note */
    if (!held)
        voice_release(v);
    voice_config_now(s, v);
}

/* a sub-block boundary (SUB samples, aligned in the chunk, or a voice configured mid-block): the
 * envelopes step, the filter's coefficients follow the filter envelope, the ramps (amp level, steal
 * fade, dry gains) aim at their next values. Between boundaries only the per-sample state moves. */
static void voice_rest(voice_t *v)               /* its filters' and its character's states at 0 */
{
    int i;
    for (i = 0; i < 8; i++)
        v->f[i] = v->cz[i] = 0.0f;
    for (i = 0; i < 4; i++)
        v->hp[i] = 0.0f;
}
static inline void steal_step(voice_t *v, float amp, int n)   /* a steal's fade over the next n samples */
{
    if (v->steal_phase == 1) {                   /* the fade's slope as from full level: a quiet tail goes sooner */
        float rate = STEAL_RATE / fm_maxf(amp, STEAL_MIN);
        v->sg_step = v->steal_gain > rate * (float)n ? -rate : -v->steal_gain * (1.0f / (float)n);
    } else {
        v->sg_step = 0.0f;
    }
}
static void voice_subblock(synth_t *s, voice_t *v, int aligned)
{
    cfg_t *c;
    float hz, g, gl, gr;
    const float hk = 1.41421356f;
    if (v->steal_phase == 1 && v->steal_gain <= 0.0f) {   /* the old note has faded: the new one starts */
        voice_steal(s, v);
        voice_rest(v);
        if (v->engine == EG_CIRCUIT)             /* (its own steps: voice_samples) */
            return;
    }
    c = &v->c;
    v->fresh = 0;
    if (aligned) {
        env_step(&v->amp, c->amp_ar, c->amp_dc, c->amp_sl, c->amp_rc);
        env_step(&v->flt, c->flt_ar, c->flt_dc, c->flt_sl, c->flt_rc);
    }
    if (c->cut_oct == v->fco && v->flt.level == v->flv && c->fenv_oct == v->ffe && v->fhz > 0.0f) {
        hz = v->fhz;
    } else {
        hz = 50.0f * fm_exp2f(c->cut_oct + v->flt.level * c->fenv_oct);
        hz = hz > 20000.0f ? 20000.0f : hz < 50.0f ? 50.0f : hz;
        v->fco = c->cut_oct;
        v->flv = v->flt.level;
        v->ffe = c->fenv_oct;
    }
    if (hz == v->fhz && c->kq == v->fkq && c->kres == v->fkres && c->ftype == v->fty) {
        /* the same as the last sub-block's (a settled envelope, no LFO on the cutoff): the coefficients stand */
    } else if (c->ftype == FT_LADDER) {          /* four one-poles: g per pole, k the feedback */
        v->b1 = fm_minf(1.0f - fm_expf(-FM_TWO_PI * hz * INV_SR), 0.9f);
        v->b2 = c->kres;
    } else {
        g = fm_tanf(FM_PI * fm_minf(hz, 0.45f * SY_SR) * INV_SR);
        v->a1 = 1.0f / (1.0f + g * (g + c->kq));
        v->a2 = g * v->a1;
        v->a3 = g * v->a2;
        if (c->ftype == FT_LP24) {
            v->b1 = 1.0f / (1.0f + g * (g + hk));
            v->b2 = g * v->b1;
            v->b3 = g * v->b2;
        }
    }
    v->fhz = hz;
    v->fkq = c->kq;
    v->fkres = c->kres;
    v->fty = c->ftype;
    v->amp_step = (v->amp.level - v->amp_cur) * (1.0f / (float)SUB);
    steal_step(v, v->amp_cur, SUB);
    gl = c->mute ? 0.0f : c->gl;
    gr = c->mute ? 0.0f : c->gr;
    v->gl_step = (gl - v->glc) * (0.35f / (float)SUB);
    v->gr_step = (gr - v->grc) * (0.35f / (float)SUB);
}

/* the sample loop for one sub-block: the filter (one of six), the ramps, the outputs. Instantiated
 * for each filter type and for mono / stereo with constant arguments, so the compiler folds the
 * branches away; the generic switch is in voice_samples. chr: the filter only, its output back into
 * xl / xr for the character stage (efx_char_stage), then out_loop does the rest.
 *   lp24:    a TPT state-variable low-pass (resonant) into a second, flat one: 24 dB, aggressive
 *   ladder:  four one-poles in series with the last one's output fed back through a soft clip
 *   lp12:    the one resonant TPT stage, 12 dB
 *   hp12:    its high-pass output, 12 dB
 *   bp12:    its band-pass output, scaled by 1 / Q so the peak stays at unity
 *   dynamic: the drum tracks' filter (drumline.c): on a synth voice it is a bypass */
/* Mono fused filter + output ramp loop for one sub-block (used when !stereo && ctype == EF_OFF). */
SY_INLINE void sample_loop(voice_t *v, const float *xl, float *l, float *r, float *s1, float *s2,
                           int k, const int ftype)
{
    const cfg_t *c = &v->c;
    const float a1 = v->a1, a2 = v->a2, a3 = v->a3, b1 = v->b1, b2 = v->b2, b3 = v->b3, kq = c->kq;
    const float es = v->amp_step, sgs = v->sg_step, gls = v->gl_step, grs = v->gr_step;
    const float g1 = c->g1, g2 = c->g2;
    const float lcomp = 1.0f + b2 * 0.25f;       /* the ladder: its passband falls as the feedback rises */
    const int sends = g1 > 0.0f || g2 > 0.0f;
    float f0 = v->f[0], f1 = v->f[1], f2 = v->f[2], f3 = v->f[3];
    float e = v->amp_cur, sg = v->steal_gain, glc = v->glc, grc = v->grc, pk = 0.0f;
    int j;
    for (j = 0; j < k; j++) {
        float yl, ol, or_, a;
        if (ftype == FT_LADDER) {
            float x = xl[j] - b2 * soft3(f3);
            f0 += b1 * (x - f0);
            f1 += b1 * (f0 - f1);
            f2 += b1 * (f1 - f2);
            f3 += b1 * (f2 - f3);
            yl = f3 * lcomp;
        } else {
            float t3 = xl[j] - f1, t1 = a1 * f0 + a2 * t3, t2 = f1 + a2 * f0 + a3 * t3;
            f0 = 2.0f * t1 - f0;
            f1 = 2.0f * t2 - f1;
            yl = ftype == FT_HP12 ? xl[j] - kq * t1 - t2 : ftype == FT_BP12 ? kq * t1 : t2;
            if (ftype == FT_LP24) {
                float w3 = yl - f3, w1 = b1 * f2 + b2 * w3, w2 = f3 + b2 * f2 + b3 * w3;
                f2 = 2.0f * w1 - f2;
                f3 = 2.0f * w2 - f3;
                yl = w2;
            }
        }
        e += es;
        sg += sgs;
        glc += gls;
        grc += grs;
        a = e * sg;
        ol = yl * a * glc;
        or_ = yl * a * grc;
        l[j] += ol;
        r[j] += or_;
        if (sends) {
            float mono = (ol + or_) * 0.5f;
            s1[j] += mono * g1;
            s2[j] += mono * g2;
        }
        yl = fm_fabsf(yl);
        if (yl > pk)
            pk = yl;
    }
    v->amp_cur = e;
    v->steal_gain = sg;
    v->glc = glc;
    v->grc = grc;
    pk *= e * sg * (glc > grc ? glc : grc);   /* the meter: this block's loudest, roughly */
    if (pk > v->peak)
        v->peak = pk;
    v->f[0] = fm_flush(f0); v->f[1] = fm_flush(f1); v->f[2] = fm_flush(f2); v->f[3] = fm_flush(f3);
}

/* a stereo voice's filter, one channel at a time (ch 0: f[0..3], 1: f[4..7]), its output back into x: the same
 * arithmetic as sample_loop's, with half the state live at once (a fused stereo loop held both channels' states,
 * the coefficients and the ramps, more than the FM-1's registers: it spilled) */
SY_INLINE void flt_loop(voice_t *v, float *x, int k, const int ftype, const int ch)
{
    const float a1 = v->a1, a2 = v->a2, a3 = v->a3, b1 = v->b1, b2 = v->b2, b3 = v->b3, kq = v->c.kq;
    const float lcomp = 1.0f + b2 * 0.25f;
    float *f = v->f + 4 * ch;
    float f0 = f[0], f1 = f[1], f2 = f[2], f3 = f[3];
    int j;
    for (j = 0; j < k; j++) {
        float y;
        if (ftype == FT_LADDER) {
            float u = x[j] - b2 * soft3(f3);
            f0 += b1 * (u - f0);
            f1 += b1 * (f0 - f1);
            f2 += b1 * (f1 - f2);
            f3 += b1 * (f2 - f3);
            y = f3 * lcomp;
        } else {
            float t3 = x[j] - f1, t1 = a1 * f0 + a2 * t3, t2 = f1 + a2 * f0 + a3 * t3;
            f0 = 2.0f * t1 - f0;
            f1 = 2.0f * t2 - f1;
            y = ftype == FT_HP12 ? x[j] - kq * t1 - t2 : ftype == FT_BP12 ? kq * t1 : t2;
            if (ftype == FT_LP24) {
                float w3 = y - f3, w1 = b1 * f2 + b2 * w3, w2 = f3 + b2 * f2 + b3 * w3;
                f2 = 2.0f * w1 - f2;
                f3 = 2.0f * w2 - f3;
                y = w2;
            }
        }
        x[j] = y;
    }
    f[0] = fm_flush(f0);
    f[1] = fm_flush(f1);
    f[2] = fm_flush(f2);
    f[3] = fm_flush(f3);
}
static __attribute__((noinline)) void flt_channel(voice_t *v, float *x, int k, int ch)
{
    switch (v->c.ftype) {
    case FT_LP24: flt_loop(v, x, k, FT_LP24, ch); break;
    case FT_LADDER: flt_loop(v, x, k, FT_LADDER, ch); break;
    case FT_LP12: flt_loop(v, x, k, FT_LP12, ch); break;
    case FT_HP12: flt_loop(v, x, k, FT_HP12, ch); break;
    case FT_BP12: flt_loop(v, x, k, FT_BP12, ch); break;
    default: break;                              /* (dynamic: a bypass) */
    }
}

/* after the character stage: the ramps and the outputs (sample_loop's second half) */
SY_INLINE void out_loop(voice_t *v, const float *xl, const float *xr, float *l, float *r, float *s1, float *s2,
                        int k, const int stereo)
{
    const cfg_t *c = &v->c;
    const float es = v->amp_step, sgs = v->sg_step, gls = v->gl_step, grs = v->gr_step;
    const float g1 = c->g1, g2 = c->g2, wide = stereo ? 1.41421356f : 1.0f;
    const int sends = g1 > 0.0f || g2 > 0.0f;
    float e = v->amp_cur, sg = v->steal_gain, glc = v->glc, grc = v->grc, pk = 0.0f;
    int j;
    for (j = 0; j < k; j++) {
        float yl = xl[j], yr = stereo ? xr[j] : yl, ol, or_, a;
        e += es;
        sg += sgs;
        glc += gls;
        grc += grs;
        a = e * sg * wide;
        ol = yl * a * glc;
        or_ = yr * a * grc;
        l[j] += ol;
        r[j] += or_;
        if (sends) {
            float mono = (ol + or_) * 0.5f;
            s1[j] += mono * g1;
            s2[j] += mono * g2;
        }
        yl = fm_fabsf(yl);
        if (yl > pk)
            pk = yl;
    }
    v->amp_cur = e;
    v->steal_gain = sg;
    v->glc = glc;
    v->grc = grc;
    pk *= e * sg * wide * (glc > grc ? glc : grc);
    if (pk > v->peak)
        v->peak = pk;
}
static void out_mono(voice_t *v, const float *xl, float *l, float *r, float *s1, float *s2, int k)
{
    out_loop(v, xl, xl, l, r, s1, s2, k, 0);
}
static void out_stereo(voice_t *v, const float *xl, const float *xr, float *l, float *r, float *s1, float *s2,
                       int k)
{
    out_loop(v, xl, xr, l, r, s1, s2, k, 1);
}

/* m samples (inside a chunk) of one voice into the buffers */
static __attribute__((noinline)) void low_cut(float k, float *h, float *x, int n)   /* a 12 dB high-pass: x less its
                                                  * one-pole low, twice */
{
    float a = h[0], b = h[1];
    for (int j = 0; j < n; j++) {
        float u;
        a += k * (x[j] - a);
        u = x[j] - a;
        b += k * (u - b);
        x[j] = u - b;
    }
    h[0] = fm_flush(a);
    h[1] = fm_flush(b);
}
/* a sub-block of k samples whose engine gave exact silence (xl, and xr when stereo) into a voice at rest (its low
 * cut's and filter's states 0, no character stage: the caller's): what the loops below would do, without them. The
 * filter and the low cut on zeros from zero states give zeros (+0 or -0) and leave their states +0, as written here
 * (a stereo voice's dynamic filter, a bypass, leaves its own as they are); the outputs and the sends then add only
 * zeros, which leave the buses as they are (sums started at +0 by additions alone are never -0, and x + 0 = x for
 * every other x), and the meter's peak 0 changes nothing; the ramps (the amplitude, the steal's fade, the pan's
 * glides) step as the loops step them, a sample at a time. Returns 0 (nothing done) if any of it is not so */
static int v_quiet(voice_t *v, const float *xl, const float *xr, int k)
{
    const int st = v->c.stereo;
    int j;
    for (j = 0; j < 4; j++)
        if (v->f[j] != 0.0f || (st && v->f[4 + j] != 0.0f))
            return 0;
    if (v->c.hpk > 0.0f && (v->hp[0] != 0.0f || v->hp[1] != 0.0f || (st && (v->hp[2] != 0.0f || v->hp[3] != 0.0f))))
        return 0;
    for (j = 0; j < k; j++)
        if (xl[j] != 0.0f || (st && xr[j] != 0.0f))
            return 0;
    if (v->c.hpk > 0.0f) {
        v->hp[0] = v->hp[1] = 0.0f;
        if (st)
            v->hp[2] = v->hp[3] = 0.0f;
    }
    if (!st || (v->c.ftype != FT_DYNAMIC && (unsigned)v->c.ftype < NFT))
        for (j = 0; j < (st ? 8 : 4); j++)
            v->f[j] = 0.0f;
    {
        const float es = v->amp_step, sgs = v->sg_step, gls = v->gl_step, grs = v->gr_step;
        float e = v->amp_cur, sg = v->steal_gain, glc = v->glc, grc = v->grc;
        for (j = 0; j < k; j++) {
            e += es;
            sg += sgs;
            glc += gls;
            grc += grs;
        }
        v->amp_cur = e;
        v->steal_gain = sg;
        v->glc = glc;
        v->grc = grc;
    }
    return 1;
}
/* a circuit voice's samples up to its next control step (m at most) into its track's bus (a mono sound: the same both
 * sides); returns how many: 0 when a steal's note began on another engine */
static int circuit_samples(synth_t *s, voice_t *v, float *l, float *r, int m)
{
    float x[CT_STEP_N], pk;
    const int left = CT_STEP_N - (v->pos & (CT_STEP_N - 1)), n = left < m ? left : m;
    int i;
    if (left == CT_STEP_N || v->fresh) {
        float lev;
        do {
            const cfg_t *c = &v->c;
            circuit_ctl_t q;
            if (v->steal_phase == 1 && v->steal_gain <= 0.0f) {   /* the old note has faded: the new one starts */
                voice_steal(s, v);
                voice_rest(v);
                if (v->engine != EG_CIRCUIT)
                    return 0;
            }
            if (v->fresh)
                circuit_start(v->vi, v->trk, v->note, (int)(v->vel * 127.0f + 0.5f), v->pitch_cur);
            v->fresh = 0;
            q.cents = c->pitch_off;
            q.cut = c->cut_oct;
            q.gain = c->mute ? 0.0f : c->gl;
            q.rel = v->amp.stage == ENV_RELEASE;
            q.choke = v->pend_note >= CHOKE_CARD && !v->steal_phase;
            lev = circuit_step(v->vi, v->pitch, &q, left);
            if (lev < 0.0f && v->steal_phase == 1)
                v->steal_gain = 0.0f;            /* (ended by itself: the note that waits, at once) */
        } while (lev < 0.0f && v->steal_phase == 1);
        if (lev < 0.0f) {
            v->amp.stage = ENV_OFF;
            v->amp.level = 0.0f;
            v->pos = (uint16_t)(v->pos + n);
            return n;
        }
        v->amp.level = lev;
        steal_step(v, lev, left);
    }
    for (i = 0; i < n; i++)
        x[i] = 0.0f;
    pk = circuit_run(v->vi, x, n) * v->steal_gain;
    v->peak = fm_maxf(v->peak, pk);
    if (v->steal_phase == 1) {
        float g = v->steal_gain;
        for (i = 0; i < n; i++, g += v->sg_step)
            x[i] *= fm_maxf(g, 0.0f);
        v->steal_gain = g > 1e-4f ? g : 0.0f;
    }
    for (i = 0; i < n; i++) {
        l[i] += x[i];
        r[i] += x[i];
    }
    v->pos = (uint16_t)(v->pos + n);
    return n;
}
static void voice_samples(synth_t *s, voice_t *v, float *l, float *r, float *s1, float *s2, int m)
{
    float bl[SY_CHUNK], br[SY_CHUNK], *xl = bl, *xr = br;
    int i = 0, ahead = 0;
    while (i < m) {
        int k = SUB - (v->pos & (SUB - 1));
        if (k > m - i)
            k = m - i;
        if (v->engine == EG_CIRCUIT) {
            i += circuit_samples(s, v, l + i, r + i, m - i);
            if (!v_sounding(v)) {                /* (ended) */
                v->pos = (uint16_t)(v->pos + m - i);
                return;
            }
            continue;
        }
        if ((v->pos & (SUB - 1)) == 0 || v->fresh) {
            voice_subblock(s, v, (v->pos & (SUB - 1)) == 0);
            if (v->engine == EG_CIRCUIT) {       /* (a steal's note began on it) */
                v->fresh = 1;
                continue;
            }
        }
        if (ahead) {                             /* (knit's oscillators made for the whole call already: below) */
            xl = bl + i;
            xr = br + i;
        } else if (i == 0 && v->engine == EG_KNIT && v->steal_phase != 1 && m <= SY_CHUNK) {
            /* knit's oscillators depend on the chunk's values alone (its pitch, detune, gains: voice_chunk), and m
             * stays inside a chunk: all of them at once, each oscillator's set-up once instead of a sub-block's
             * worth of times; the filter, the character and the outputs keep their sub-blocks below (a pending
             * steal starts its note at a sub-block's start: then a sub-block at a time). The same samples. */
            eng_run(v, bl, br, m);
            ahead = 1;
        } else {
            xl = bl;
            xr = br;
            eng_run(v, xl, xr, k);
        }
        if (v->c.ctype == EF_OFF && v_quiet(v, xl, xr, k)) {   /* (silence in, the states at rest: silence out) */
            i += k;
            v->pos = (uint16_t)(v->pos + k);
            continue;
        }
        if (v->c.hpk > 0.0f) {                   /* the low cut, before the filter (twice the lows taken out) */
            low_cut(v->c.hpk, v->hp, xl, k);
            if (v->c.stereo)
                low_cut(v->c.hpk, v->hp + 2, xr, k);
        }
#define SL(ft) sample_loop(v, xl, l + i, r + i, s1 + i, s2 + i, k, ft)
        if (v->c.stereo) {                       /* the filter a channel at a time, the character, the outputs */
            flt_channel(v, xl, k, 0);
            flt_channel(v, xr, k, 1);
            if (v->c.ctype != EF_OFF)
                efx_char_stage(v->c.cx, v->cz, v->c.ctype, v->c.stereo, xl, xr, k);
            out_stereo(v, xl, xr, l + i, r + i, s1 + i, s2 + i, k);
        } else if (v->c.ctype == EF_OFF) {
            switch (v->c.ftype) {
            case FT_LP24: SL(FT_LP24); break;
            case FT_LADDER: SL(FT_LADDER); break;
            case FT_LP12: SL(FT_LP12); break;
            case FT_HP12: SL(FT_HP12); break;
            case FT_BP12: SL(FT_BP12); break;
            default:
                for (int q = 0; q < 4; q++)
                    v->f[q] = fm_flush(v->f[q]);
                out_mono(v, xl, l + i, r + i, s1 + i, s2 + i, k);
                break;
            }
        } else {                                 /* the filter (same arithmetic as flt_channel), character, outputs */
            flt_channel(v, xl, k, 0);
            efx_char_stage(v->c.cx, v->cz, v->c.ctype, v->c.stereo, xl, xr, k);
            out_mono(v, xl, l + i, r + i, s1 + i, s2 + i, k);
        }
#undef SL
        i += k;
        v->pos = (uint16_t)(v->pos + k);
    }
}


/* the queue's order (engine.c ws_take0 / ws_take1: the second core takes from the bottom, the first from the top):
 * the sounding voices by measured cost, the dearest at the bottom and the cheapest at the top: the second core, free
 * first, takes the dear ones; the first, which comes to the queue late (the sequencer, then the kits only it renders),
 * takes cheap ones, so the last taken are small and neither is left with a whole knit voice (~17 % of a block) while
 * the other waits; within a cost an engine's together (its code fetched once). The silent voices are not in it (each
 * take is a sync between the cores): synth_idle moves them on. Returns how many are in it. The simulator keeps every
 * voice in their order (its sums the same split or whole: synth_test) */
int synth_order(const synth_t *s, int8_t *ord)
{
    int vi, j;
#ifndef PLAT_HOST
    int c[NVOICE], n = 0;
    for (vi = 0; vi < NVOICE; vi++) {
        int ck = synth_voice_cost(s, vi);
        if (s->grp[vi] && s->split[s->grp[vi] - 1] < 0) {   /* a track's bus: its first voice alone, at their summed
                                                  * cost (split: each its own) */
            if (s->lead[s->grp[vi] - 1] != vi)
                continue;
            for (j = vi + 1; j < NVOICE; j++)
                ck += s->grp[j] == s->grp[vi] ? synth_voice_cost(s, j) : 0;
            ck += (int)(s->t[s->grp[vi] - 1].stage_m * (1.0f / COST_TICKS_UNIT) + 0.5f);   /* (and its stage) */
            ck = ck < 1 ? 1 : ck;
        }
        if (!ck)
            continue;
        for (j = n; j > 0 && (c[j - 1] < ck || (c[j - 1] == ck && s->v[ord[j - 1]].engine > s->v[vi].engine)); j--) {
            ord[j] = ord[j - 1];
            c[j] = c[j - 1];
        }
        ord[j] = (int8_t)vi;
        c[j] = ck;
        n++;
    }
    return n;
#else
    for (vi = j = 0; vi < NVOICE; vi++)          /* (a bus's others: with its first) */
        if (!s->grp[vi] || s->split[s->grp[vi] - 1] >= 0 || s->lead[s->grp[vi] - 1] == vi)
            ord[j++] = (int8_t)vi;
    return j;
#endif
}
/* the voices left out of the queue (not among ord's first n): n frames on, as synth_render_on moves a silent one (its
 * place in the chunk; at a chunk's start voice_chunk's counts, all it does for a silent voice) */
void synth_idle(synth_t *s, const int8_t *ord, int nord, uint32_t n)
{
    uint32_t in = 0;
    int k, vi;
    for (k = 0; k < nord; k++)
        in |= 1u << ord[k];
    for (vi = 0; vi < NVOICE; vi++)              /* (a bus's voices: rendered with its first) */
        if (s->grp[vi] && s->lead[s->grp[vi] - 1] >= 0 && in >> s->lead[s->grp[vi] - 1] & 1u)
            in |= 1u << vi;
    for (vi = 0; vi < NVOICE; vi++) {
        voice_t *v = &s->v[vi];
        uint32_t i = 0;
        if (in >> vi & 1u)
            continue;
        while (i < n) {
            uint32_t m = SY_CHUNK - v->pos;
            if (m > n - i)
                m = n - i;
            if (v->pos == 0) {
                v->ck = (uint8_t)(v->ck + 1);
                v->nchunk = (uint8_t)(v->nchunk + 1);
            }
            v->pos = (uint16_t)(v->pos + m);
            if (v->pos >= SY_CHUNK)
                v->pos = 0;
            i += m;
        }
    }
}
synth_tap_t synth_tap[2];
static float tap_was[2][SY_CHUNK];                  /* the bus's L + R before the voice (each core's) */
/* the voice's m samples from frame at into its track's sample of the sink: what it added to the bus (L + R now, less
 * before), over its pan's gains (the constant-power pair: a mono source comes back at its level) */
static __attribute__((noinline)) void tap_voice(const synth_tap_t *tp, const voice_t *v, const float *l, const float *r,
                                                const float *was, uint32_t at, int m)
{
    const float k = tp->k / (v->pan_l + v->pan_r);
    const uint32_t st = tp->stride, n = (uint32_t)m;
    uint32_t j = 0, e = at < tp->run ? (tp->run - at < n ? tp->run - at : n) : 0u;   /* (to the ring's end, then on) */
    int16_t *q = tp->p + at * st + v->trk;
    for (;;) {
        for (; j < e; j++, q += st) {
            float x = fm_clampf((l[j] + r[j] - was[j]) * k, -65536.0f, 65536.0f) + (float)*q;
            *q = (int16_t)(x > 32767.0f ? 32767 : x < -32768.0f ? -32768 : (int32_t)x);
        }
        if (j >= n)
            break;
        q = tp->p2 + (at + j - tp->run) * st + v->trk;
        e = n;
    }
}

/* a slice voice's note came since its last run: SLICES as it is now, when it went to or from custom (a lock comes with its
 * note, which the voice's settings have only from its next chunk: between even choices as ever), the even count with the
 * LFO as it was at the last one (c.ex[11]: slc_prep). A voice stolen by another track has no say from it */
static __attribute__((noinline)) void slc_choice(const synth_t *s, voice_t *v)
{
    cfg_t *c = &v->c;
    const int e2 = P(s, v->trk, TP_E2), own = e2 == SL_CUSTOM;
    if ((float)v->trk == c->ex[5] && own != (int)c->ex[4]) {
        c->ex[4] = (float)own;
        if (!own)
            c->ex[7] = (float)sl_count((int)((float)e2 + c->ex[11] + 0.5f));
    }
}
/* one voice's n frames into l, r, s1, s2 (tap: its share of the USB audio input's track too) */
static void voice_render(synth_t *s, int core, int vi, float *l, float *r, float *s1, float *s2, uint32_t n, int tap)
{
    uint32_t (*clk)(void) = synth_clock;
#if LOOM_DIAG
    volatile uint32_t *prof = synth_prof[core != 0];
#endif
    voice_t *v = &s->v[vi];
    uint32_t i = 0, t0 = 0, tc = 0, tk = 0;
    const int timed = clk && (v_sounding(v) || v->pos == 0);
    if (timed) {
        t0 = clk();
        synth_vinfo[vi] = (uint8_t)((synth_vinfo[vi] & 32u) | (v->engine & 31u) | (v->fresh & 2 ? 32u : 0u) |
                                    (core != 0 ? 64u : 0u) | 128u);
    }
    if (v->fresh & 2) {                      /* a note started since the last render: its parameters now, from
                                              * this stretch's first slot (at a chunk's start the chunk's own
                                              * configuration below is the first) */
        v->fresh &= (uint8_t)~2u;
        if (v->pos != 0) {
            uint8_t ck = v->ck;
            if (LOOM_DIAG && timed)              /* (the chunks' time: the profiler's alone) */
                tk = clk();
            voice_chunk(s, v);
            if (LOOM_DIAG && timed)
                tc += clk() - tk;
            v->ck = ck;
            v->nchunk = (uint8_t)(v->nchunk - 1);
        }
    }
    if (v->engine == EG_SLICE && v->o[11] != (float)(v->note + 1) && !v->fresh && v_sounding(v))
        slc_choice(s, v);
    while (i < n) {
        uint32_t m = SY_CHUNK - v->pos;
        if (m > n - i)
            m = n - i;
        if (v->pos == 0) {
            if (LOOM_DIAG && timed)              /* (the chunks' time: the profiler's alone) */
                tk = clk();
            voice_chunk(s, v);
            if (LOOM_DIAG && timed)
                tc += clk() - tk;
        }
        if (v_sounding(v) && tap && synth_tap[core != 0].p && v->trk < NTRK) {   /* (the USB audio input's tracks) */
            float *was = tap_was[core != 0];
            for (uint32_t j = 0; j < m; j++)
                was[j] = l[i + j] + r[i + j];
            voice_samples(s, v, l + i, r + i, s1 + i, s2 + i, (int)m);
            tap_voice(&synth_tap[core != 0], v, l + i, r + i, was, i, (int)m);
        } else if (v_sounding(v))
            voice_samples(s, v, l + i, r + i, s1 + i, s2 + i, (int)m);
        else
            v->pos = (uint16_t)(v->pos + m);
        if (v->pos >= SY_CHUNK)
            v->pos = 0;
        i += m;
    }
    if (timed) {
        tk = clk() - t0;
#if LOOM_DIAG
        synth_vblk[vi] += tk;
#endif
        if (n >= 32u && !(synth_vinfo[vi] & 32u) && v_sounding(v)) {   /* the split's costs: a running mean of
                                                                      * the voice's time a frame, not its first
                                                                      * render's (its set-up) */
            float x = (float)tk / (float)n;
            v->cost_m = v->cost_m > 0.0f ? v->cost_m + (x - v->cost_m) * 0.25f : x;
            s->t[v->trk < NTRK ? v->trk : 0].cost_m = v->cost_m;
        }
#if LOOM_DIAG
        prof[SY_NPROF - 1] += tc;
        prof[v->engine < SY_NPROF - 1 ? v->engine : 0] += tk - tc;
        if (tk > synth_vworst[0]) {
            synth_vworst[0] = tk;
            synth_vworst[1] = v->engine;
            synth_vworst[2] = n;
        }
#else
        (void)tc;
#endif
    }
}
/* a track's slots on its bus (the synth tracks'; a kit's on its own pair, synth_kit_slots): the track's whole sound
 * through slot 1 then slot 2 (a ring on each note instead: its modulator follows the note; tape's wow on the voices'
 * pitch, its saturation here). A bus track's voices render one after another on one core (its first voice's turn:
 * synth_order queues it alone, at their summed cost) into that core's own pair, before the fader and the volume (their
 * gains on the slots' output: the fader does not drive them) and with no sends (the slots' output's); the pan's level
 * made up on the way in (x sqrt 2), so a note in the middle drives a slot as it drove the voice's own stage */
#define CIRCUIT_LEVEL 2.6f                    /* a Circuit patch against the drums, as knit's converted sounds sit (ct2mtx) */
#define BUS_N 256                             /* a bus's frames at a time (the engine's block; a longer render in pieces) */
#ifdef PLAT_HOST
static float bus_px[2][2][BUS_N];
#else
static float bus_px[2][2][BUS_N] __attribute__((section(".pool")));   /* each core's pair (4 KB) */
#endif
/* the busiest buses (two voices or more) split across the cores: each voice its own turn on either core, into that
 * core's pair of the bus's slot; the stage once the cores are done (synth_bus_join, on the first). A pair a core a
 * slot: 12 KB for NSPLIT (a bus left over runs on one core, as above) */
#define NSPLIT 3
#ifdef PLAT_HOST
static float bus_sp[2][NSPLIT][2][BUS_N];
#else
static float bus_sp[2][NSPLIT][2][BUS_N] __attribute__((section(".pool")));
#endif
/* the slots' memory (dsp/efx.h efx_need: a chorus, lofi or juno a block, rumble two, a delay or a reverb many), from
 * the one pool, after the sends' (efx_send_used: the engine's): given when a slot asks for it (the first free run of
 * blocks, cleared a slice at a time: slots_clear), kept while its effect (and the reverb's mode) stays, given back when it changes (or its mix goes to
 * 0: the slot off); never taken by another (a send, the master: they find theirs beside it). A project loaded: all given
 * back at once (efx_send_wait 2), then the tracks in order */
static inline int slot_mode(const efx_slot_t *sl) { return sl->ef == EF_REVERB && sl->xt[0] < NRV ? sl->xt[0]
                                                            : sl->ef == EF_PHASER && sl->xt[1] <= 2 ? sl->xt[1] : 0; }   /* (the phaser's STYLE) */
static inline int slot_need(const synth_t *s, const efx_slot_t *sl)   /* (a delay: what its time needs at the tempo,
                                                  * never fewer than it holds: efx_delay_blocks) */
{
    if (sl->ef == EF_DELAY)
        return efx_delay_blocks((int)sl->k[0], sl->xt[0], s->bpm, sl->at >= 0 && sl->mef == EF_DELAY ? sl->nb : 0, 0);
    return sl->ef > EF_OFF && sl->ef < NEF ? efx_need(sl->ef, slot_mode(sl), 0) : 0;
}
/* a Circuit patch's chorus: its lines from the pool too, while its track plays it */
static int8_t ct_at[CT_NTRK] = {[0 ... CT_NTRK - 1] = -1};
static void circuit_mark(efx_mask_t *m)
{
    for (int i = 0; i < CT_NTRK; i++)
        if (ct_at[i] >= 0)
            efx_mark(m, ct_at[i], CT_CHORUS_NB);
}
/* a delay (track i's slot q) whose time needs more than it holds finds a run that long, its own blocks counted free;
 * else it keeps its own and halves its time (efx_delay_secs) */
static int slot_grows(const synth_t *s, int i, int q, int need)
{
    efx_mask_t m = efx_send_used;
#if FM1B_SD
    synth_cs_mark(&m);
#endif
    for (int t = 0; t < NTRK; t++)
        for (int r = 0; r < 2; r++)
            if ((t != i || r != q) && s->t[t].sl[r].at >= 0)
                efx_mark(&m, s->t[t].sl[r].at, s->t[t].sl[r].nb);
    circuit_mark(&m);
    return efx_fit(&m, need) >= 0;
}
static void ins_alloc(synth_t *s)
{
    efx_mask_t used = efx_send_used;
#if FM1B_SD
    synth_cs_mark(&used);
#endif
    int i, k, q, freed = 0;
    for (i = 0; i < NTRK; i++)                   /* (given back: a slot that no longer needs its memory) */
        for (q = 0; q < 2; q++) {
            efx_slot_t *sl = &s->t[i].sl[q];
            int grown = 0;
            if (sl->at >= 0 && sl->ef == EF_DELAY && sl->mef == EF_DELAY) {   /* a delay whose time needs more: a run for
                                                  * it, a block fading out first (fo; mmd marks it), then its memory
                                                  * let go for the run; no run: it keeps its own (its time halved) */
                const int need = slot_need(s, sl);
                const int c = sl->mmd & ~EFX_GROWN;   /* (mmd: the blocks of the fade left; fo the dip's) */
                if (need > sl->nb && slot_grows(s, i, q, need)) {
                    if (c == 1 || !sl->live)
                        grown = 1;
                    else
                        sl->fo = (uint8_t)(c ? c - 1 : EFX_GROW), sl->mmd = (uint8_t)(EFX_GROWN | sl->fo);
                } else
                    sl->mmd &= EFX_GROWN;
            }
            if (sl->at >= 0 && (efx_send_wait > 1 || sl->mef != sl->ef || grown ||
                                (sl->ef != EF_DELAY && sl->mmd != slot_mode(sl))))
                sl->at = -1, sl->nb = sl->clr = 0, freed = 1;   /* (another effect, or a delay grown: its memory fresh,
                                                  * cleared; the pool starting over) */
            if (sl->at >= 0)
                efx_mark(&used, sl->at, sl->nb);
        }
    for (i = 0; i < CT_NTRK; i++)
        if (ct_at[i] >= 0 && (efx_send_wait > 1 || !is_circuit(s, i) || !circuit_chorus(i))) {
            circuit_memory(i, 0);
            ct_at[i] = -1;
            freed = 1;
        }
    circuit_mark(&used);
    if (freed && efx_send_wait == 1)             /* (a send or the master waiting: theirs first, the next block) */
        return;
    for (i = 0; i < NTRK; i++)
        for (q = 0; q < 2; q++) {
            efx_slot_t *sl = &s->t[i].sl[q];
            int need = slot_need(s, sl);
            if (!need || sl->at >= 0)
                continue;
            if ((k = efx_fit(&used, need)) >= 0) {   /* (the first run free) */
                efx_mark(&used, k, need);
                sl->at = (int8_t)k;
                sl->nb = (uint8_t)need;
                sl->mmd = (uint8_t)(slot_mode(sl) | (sl->ef == EF_DELAY && sl->mef == EF_DELAY ? sl->mmd & EFX_GROWN : 0));
                sl->mef = sl->ef;
                sl->zef = EF_OFF;                /* (its states cleared: slot_run) */
                sl->clr = (uint8_t)need;         /* (its memory: slots_clear) */
            }
        }
    for (i = 0; i < CT_NTRK; i++)
        if (ct_at[i] < 0 && is_circuit(s, i) && circuit_chorus(i) && (k = efx_fit(&used, CT_CHORUS_NB)) >= 0) {
            efx_mark(&used, k, CT_CHORUS_NB);
            ct_at[i] = (int8_t)k;
            circuit_memory(i, efx_pool[k]);
        }
}
/* the slots' new memory cleared a slice at a time (efx.h efx_clear_step): a block of the pool for each 64 frames
 * rendered (4 in a 256-frame block, 8 KB), the first slot's first; a slot passes dry till its memory is clear
 * (slot_run). (The frames counted: a block's stretches clear no more than the block would) */
static uint32_t clr_fr;
static void slots_clear(synth_t *s, uint32_t n)
{
    int b, more = 0;
    clr_fr += n;
    b = (int)(clr_fr >> 6);
    clr_fr &= 63u;
    for (int i = 0; i < NTRK; i++)
        for (int q = 0; q < 2; q++) {
            efx_slot_t *sl = &s->t[i].sl[q];
            if (sl->at < 0 || !sl->clr)
                continue;
            b -= efx_clear_step(efx_pool[(int)sl->at], sl->nb, &sl->clr, b);
            more |= sl->clr;
        }
    if (!more)
        clr_fr = 0;
}
void synth_slots_mark(const synth_t *s, efx_mask_t *m, int skip)
{
    for (int i = 0; i < 2 * NTRK; i++) {
        const efx_slot_t *sl = &s->t[i >> 1].sl[i & 1];
        if (i != skip && sl->at >= 0)
            efx_mark(m, sl->at, sl->nb);
    }
    circuit_mark(m);
}
/* a slot's delay or reverb still rings (its memory's states) */
static int slot_awake(const efx_slot_t *sl)
{
    return (sl->ef == EF_DELAY || sl->ef == EF_REVERB) && sl->at >= 0 && sl->zef == sl->ef &&
           efx_big_awake(efx_pool[(int)sl->at], sl->ef);
}
/* how long a track's slots ring on once its sound has ended, in blocks of n (ins_tail): rumble's decay, else 0.1 s (a
 * delay or a reverb: while it rings, slot_awake) */
static void ins_tail_set(const synth_t *s, trk_t *t, uint32_t n)
{
    float sec = 0.1f;
    for (int q = 0; q < 2; q++)
        if (t->sl[q].ef == EF_RUMBLE)
            sec = fm_maxf(sec, efx_rumble_secs(t->sl[q].k[0]));
    if (t - s->t < CT_NTRK && ct_at[t - s->t] >= 0)
        sec = fm_maxf(sec, 0.6f);                /* (a chorus fed back) */
    t->ins_tail = (uint16_t)(sec * SY_SR / (float)(n ? n : 256u) + 1.0f);
}
int synth_slot_nb(const synth_t *s, int trk, int q)   /* the blocks track trk's slot q holds (0 none) */
{
    const efx_slot_t *sl = &s->t[trk % NTRK].sl[q & 1];
    return sl->at >= 0 ? sl->nb : 0;
}
int synth_slot_wait(const synth_t *s, int i)
{
    return i >= 0 && i < 2 * NTRK && s->t[i >> 1].sl[i & 1].at < 0 ? slot_need(s, &s->t[i >> 1].sl[i & 1]) : 0;
}
/* this block's buses (synth_prepare): each track's slots (their effects, knobs, mixes), gains and wow; which voices
 * join which bus; the busiest split */
static void bus_prepare(synth_t *s, uint32_t n)
{
    const uint8_t *gp = s->par[SY_GLFO_TRK];
    const int groute = (gp[TP_LX] & 15) | (gp[TP_LX2] & 15) << 4, last = s->nck - 1;
    int i;
    uint32_t snd = 0;                            /* the tracks with a voice sounding (an off slot goes live: one pass) */
    for (i = 0; i < NVOICE; i++)
        if (s->v[i].trk < NTRK && v_sounding(&s->v[i]))
            snd |= 1u << s->v[i].trk;
    for (i = 0; i < NTRK; i++) {
        trk_t *t = &s->t[i];
        const int kit = P(s, i, TP_ENGINE) == EG_DRUMLINE;
        const int ef0 = slot_ef(s, i, 0, kit), ef1 = slot_ef(s, i, 1, kit);   /* (each slot's effect once: voice_ring's too) */
        const int dest = t->ldest,
                  vr = kit ? 0 : ef0 == EF_RING ? 1 : ef1 == EF_RING ? 2 : 0;
        float off = t->loff[last], g = groute >> i & 1 ? s->goff[last] : 0.0f, vol, lev, ct = 0.0f;
        int gd = g != 0.0f ? glfo_dest(gp) : -1;
        s->lead[i] = -1;
        t->nbus = t->nins = t->wowon = 0;
        for (int q = 0; q < 2; q++) {            /* (a kit's knobs as the engine has them: its LFOs write them) */
            efx_slot_t *sl = &t->sl[q];
            int ef = q + 1 == vr ? EF_OFF : q ? ef1 : ef0;   /* (the voices' ring: not here) */
            const int md = PK(s, i, TP_SLOT[q][SL_X1], kit) & 127;
            ef = efx_slot_want(sl, ef, ef == EF_REVERB && md < NRV ? md : 0);   /* (another while it plays: the old
                                                  * one a block more, to dry) */
            sl->ef = (uint8_t)ef;
            if (ef == EF_OFF) {                  /* (off while the track sounds: an effect turned on starts from dry) */
                if (!sl->live)
                    sl->live = (uint8_t)(snd >> i & 1u);
                continue;
            }
            for (int j = 0; !sl->fo && j < 3; j++) {
                const int p = TP_SLOT[q][SL_K1 + j];
                sl->k[j] = kit ? (float)(PK(s, i, p, 1) & 127)
                               : fm_clampf(pfs(s, i, p, dest, off) + (q == 0 && j == 0 && gd == GD_CHAR ? g : 0.0f), 0.0f,
                                           127.0f);
            }
            for (int j = 0; !sl->fo && j < 4; j++)
                sl->xt[j] = (uint8_t)(PK(s, i, TP_SLOT[q][SL_X1 + j], kit) & 127);
            if (!sl->fo)
                sl->mix = (uint8_t)(PK(s, i, TP_SLOT[q][SL_MIX], kit) & 127);
            t->nbus++;
            t->nins = (uint8_t)(t->nins + !efx_is_char(ef));
            if (ef == EF_TAPE && !kit) {         /* (its wow on the voices' pitch) */
                t->wowon = 1;
                ct += (2.0f + 8.0f * (sl->k[0] * (1.0f / 127.0f))) * (float)sl->mix * (1.0f / 127.0f);
            }
        }
        if (!t->nbus && !kit && ((t->perf.mute & 2u) || t->wetq))
            t->nbus = 1;                         /* (wet only, or fading to or from it: on its bus, where its dry is
                                                  * cut after the sends are taken, bus_out) */
        if (is_circuit(s, i))                    /* (its own effects are the track's: always on its bus) */
            t->nbus = (uint8_t)(t->nbus ? t->nbus : 1);
        if (!t->nbus || kit)
            continue;
        vol = pf(s, i, TP_VOLUME, dest, off) * (1.0f / 127.0f);
        lev = tp_level_gain(P(s, i, TP_LEVEL)) * (100.0f / 127.0f);
        t->bus_gn = vol * vol * lev * 0.70710678f;
        if (is_circuit(s, i)) {
            const float pan = fm_clampf((pf(s, i, TP_PAN, dest, off) - 64.0f + (float)t->perf.pan + (gd == GD_PAN ? g : 0.0f)) *
                                        (1.0f / 64.0f), -1.0f, 1.0f);
            t->bus_gn *= CIRCUIT_LEVEL;
            ct_pan[i][0] = pan == 0.0f ? 1.0f : 1.41421356f * fm_cosf((pan + 1.0f) * 0.78539816f);
            ct_pan[i][1] = pan == 0.0f ? 1.0f : 1.41421356f * fm_sinf((pan + 1.0f) * 0.78539816f);
        } else                                   /* (the resonance's make-up, as each voice's: voice_chunk) */
            t->bus_gn *= 1.0f - 0.6f * fm_clampf(pf(s, i, TP_RES, dest, off) * (1.0f / 127.0f), 0.0f, 1.0f);
        t->bus_s1 = fm_clampf((float)(P(s, i, TP_SEND1) + t->perf.send1) + (gd == GD_SEND1 ? g : 0.0f), 0.0f, 127.0f) * (1.0f / 127.0f);
        t->bus_s2 = fm_clampf((float)(P(s, i, TP_SEND2) + t->perf.send2) + (gd == GD_SEND2 ? g : 0.0f), 0.0f, 127.0f) * (1.0f / 127.0f);
        if (t->wowon)                            /* the wow: the voices' pitch, one for the track (voice_chunk) */
            for (int k = 0; k < s->nck; k++) {
                t->wow[0] = wrap1(t->wow[0] + 0.55f * CHUNK_S);
                t->wow[1] = wrap1(t->wow[1] + 6.1f * CHUNK_S);
                t->wowc[k] = ct * (fm_sin_turns(t->wow[0]) + 0.25f * fm_sin_turns(t->wow[1]));
            }
    }
    ins_alloc(s);
#if FM1B_SD
    synth_cs_rings(s);
#endif
    slots_clear(s, n);
    {   /* (a sounding voice onto its track's bus or off it, a slot turned on or off: its gains rescaled by the bus's, so
         * nothing steps; a bus that ran no voice starts at its gain. Before 2026-11-25 the voice's gain glided from the
         * other scale: a jump of the bus's gain, 9 dB at the defaults) */
        uint32_t had = 0;
        for (i = 0; i < NVOICE; i++)
            had |= s->grp[i] ? 1u << (s->grp[i] - 1) : 0u;
        for (i = 0; i < NVOICE; i++) {
            voice_t *v = &s->v[i];
            const int was = s->grp[i];
            s->grp[i] = 0;
            if (v->trk < NTRK && s->t[v->trk].nbus && v_sounding(v)) {
                s->grp[i] = (uint8_t)(v->trk + 1);
                if (s->lead[v->trk] < 0)
                    s->lead[v->trk] = (int8_t)i;
            }
            if (was != s->grp[i] && v_sounding(v) && !v->fresh) {
                trk_t *t = &s->t[v->trk];
                if (was) {
                    v->glc *= t->bus_g;
                    v->grc *= t->bus_g;
                } else {
                    if (!(had >> v->trk & 1u))
                        t->bus_g = t->bus_gn;
                    if (t->bus_g > 0.0f) {
                        v->glc /= t->bus_g;
                        v->grc /= t->bus_g;
                    }
                }
            }
        }
    }
    uint32_t was_split = 0;
    for (i = 0; i < NTRK; i++) {
        was_split |= (uint32_t)(s->split[i] >= 0) << i;
        s->split[i] = -1;
    }
    if (s->split_on && n <= BUS_N) {             /* the busiest buses of two voices or more: split (by their cost) */
        int cost[NTRK], cnt[NTRK], k, whole = -1;
        for (i = 0; i < NTRK; i++)
            cost[i] = cnt[i] = 0;
        for (i = 0; i < NVOICE; i++)
            if (s->grp[i]) {
                cost[s->grp[i] - 1] += synth_voice_cost(s, i);
                cnt[s->grp[i] - 1]++;
            }
#ifndef PLAT_HOST
        /* a split bus's stage waits for both cores, then runs with the other idle: the bus with the dearest stage stays
         * whole, on one core beside the rest, when its voices and its stage together fit in a core's share of the
         * stretch (synth_share). A little less must fit to begin it than to keep it, so it doesn't go to and fro */
        for (i = 0; i < NTRK; i++) {
            const float st = s->t[i].stage_m, b = (float)cost[i] * COST_TICKS_UNIT + st;
            if (cnt[i] >= 2 && st > COST_TICKS_UNIT && (whole < 0 || st > s->t[whole].stage_m) &&
                b <= (was_split >> i & 1u ? s->share * 0.85f + st * 0.5f : s->share * 0.95f))
                whole = i;
        }
#endif
        (void)was_split;
        for (k = 0; k < NSPLIT; k++) {
            int best = -1;
            for (i = 0; i < NTRK; i++)
                if (cnt[i] >= 2 && i != whole && s->split[i] < 0 && !(s->drum_trk >> i & 1u) && (best < 0 || cost[i] > cost[best]))
                    best = i;
            if (best < 0)
                break;
            s->split[best] = (int8_t)k;
            s->lead[best] = -1;                  /* (no group: each voice its own turn) */
            for (int c = s->split_on == 2; c < 2; c++)   /* (2: the first core's pairs by synth_split_ready) */
                for (uint32_t j = 0; j < n; j++)
                    bus_sp[c][k][0][j] = bus_sp[c][k][1][j] = 0.0f;
        }
    }
    for (i = 0; i < NTRK; i++) {                 /* a bus whose voices have ended rings out (a stage's state: the fold's
                                                  * DC blocker, the tape's roll-off; stopped at once it stepped to 0, a
                                                  * click; a slot's tail: rumble's): a silent voice carries its turn, its
                                                  * frames moved on as idle */
        trk_t *t = &s->t[i];
        float e = 0.0f;
        if (!t->nbus || P(s, i, TP_ENGINE) == EG_DRUMLINE)
            continue;                            /* (a kit's slots ring on in the engine: synth_slots_ring) */
        if (s->lead[i] >= 0 || s->split[i] >= 0) {   /* (playing: its slots' tail from here, in blocks) */
            ins_tail_set(s, t, n);
            continue;
        }
        for (int q = 0; q < 2; q++) {
            const efx_slot_t *sl = &t->sl[q];
            const float *z = sl->u.ch.z;
            if (efx_is_char(sl->ef) && sl->zef == sl->ef)
                e += fm_fabsf(z[0]) + fm_fabsf(z[1]) + fm_fabsf(z[2]) + fm_fabsf(z[3]) + fm_fabsf(z[6]) +
                     fm_fabsf(z[7]);             /* (z[4], z[5]: phases, not sound) */
        }
        if (t->ins_tail)
            t->ins_tail--;
        if (e < 1e-5f && !t->ins_tail && !slot_awake(&t->sl[0]) && !slot_awake(&t->sl[1]))
            continue;
        for (int vi = 0; vi < NVOICE; vi++)
            if (!s->grp[vi] && !v_sounding(&s->v[vi])) {
                s->grp[vi] = (uint8_t)(i + 1);
                s->lead[i] = (int8_t)vi;
                break;
            }
    }
}
static void voice_render(synth_t *s, int core, int vi, float *l, float *r, float *s1, float *s2, uint32_t n, int tap);
/* a bus track's voices, its stage, its gains, its sends and its share of the USB audio input's track: n frames, at
 * from frame at of the render (the tap's place) */
static void bus_out(synth_t *s, int core, int trk, float *bl, float *br, float *l, float *r, float *s1, float *s2,
                    uint32_t n, uint32_t at);
static void bus_piece(synth_t *s, int core, int trk, float *l, float *r, float *s1, float *s2, uint32_t n, uint32_t at)
{
    float *bl = bus_px[core != 0][0], *br = bus_px[core != 0][1];
    int i;
    uint32_t j;
    for (j = 0; j < n; j++)
        bl[j] = br[j] = 0.0f;
    for (i = 0; i < NVOICE; i++)
        if (s->grp[i] == trk + 1)
            voice_render(s, core, i, bl, br, s1, s2, n, 0);
    bus_out(s, core, trk, bl, br, l, r, s1, s2, n, at);
}
/* a slot on a pair (a synth track's bus; a kit's, kit 1: its ring at C4, its stage always both sides, as the kit's
 * character ran), in place (dsp/efx.c efx_slot_run; its memory the pool's) */
static void slot_run(synth_t *s, trk_t *t, efx_slot_t *sl, int kit, float *bl, float *br, uint32_t n)
{
    efx_slot_run(sl, kit, s->bpm, t->ins_in, sl->at >= 0 ? efx_pool[(int)sl->at] : 0, bl, br, n);
}
/* a bus's pair (bl, br: its voices' sum) through its slots, its gains and sends into l, r, s1, s2, its share of the
 * USB audio input's track (core's sink) */
static void bus_out(synth_t *s, int core, int trk, float *bl, float *br, float *l, float *r, float *s1, float *s2,
                    uint32_t n, uint32_t at)
{
    trk_t *t = &s->t[trk];
    float g = t->bus_g, dg;
    const float k1 = t->bus_s1, k2 = t->bus_s2;
    uint32_t j;
#ifndef PLAT_HOST
    const uint32_t t0 = synth_clock ? synth_clock() : 0u;
#endif
    if (is_circuit(s, trk)) {                    /* (its patch's own effects, then its pan) */
        circuit_fx(trk, bl, br, n);
        for (j = 0; j < n; j++) {
            bl[j] *= ct_pan[trk][0];
            br[j] *= ct_pan[trk][1];
        }
    }
    slot_run(s, t, &t->sl[0], 0, bl, br, n);
    slot_run(s, t, &t->sl[1], 0, bl, br, n);
    dg = (t->bus_gn - g) / (float)n;             /* (the gain glides across the block) */
    if (!t->wetq && !(t->perf.mute & 2u)) {      /* (the dry as it is) */
        for (j = 0; j < n; j++) {
            float ol = bl[j] * g, or_ = br[j] * g, mono = (ol + or_) * 0.5f;
            g += dg;
            l[j] += ol;
            r[j] += or_;
            s1[j] += mono * k1;
            s2[j] += mono * k2;
            bl[j] = ol + or_;                    /* (for the tap) */
        }
    } else {                                     /* wet only (the Mix page's): the sends as ever, the dry faded out
                                                  * (or back) over ~5 ms, linear across the piece */
        const int q0 = t->wetq, st = (int)((n * 255u + 219u) / 220u), q1 = t->perf.mute & 2u ? (q0 + st > 255 ? 255 : q0 + st)
                                                                                        : (q0 - st < 0 ? 0 : q0 - st);
        float d = (float)(255 - q0) * (1.0f / 255.0f), dd = (float)(q0 - q1) * (1.0f / 255.0f) / (float)n;
        for (j = 0; j < n; j++) {
            float ol = bl[j] * g, or_ = br[j] * g, mono = (ol + or_) * 0.5f;
            g += dg;
            d += dd;
            l[j] += ol * d;
            r[j] += or_ * d;
            s1[j] += mono * k1;
            s2[j] += mono * k2;
            bl[j] = ol + or_;
        }
        t->wetq = (uint8_t)q1;
    }
    t->bus_g = t->bus_gn;
#ifndef PLAT_HOST
    if (n >= 32u && synth_clock)
        t->stage_m += ((float)(synth_clock() - t0) / (float)n - t->stage_m) * 0.25f;
#endif
    if (synth_tap[core != 0].p) {                /* the track's share of the USB audio input (tap_voice's, the pair's
                                                  * sum over the centre's gains) */
        const synth_tap_t *tp = &synth_tap[core != 0];
        const float k = tp->k * 0.70710678f;
        const uint32_t st = tp->stride;
        uint32_t e = at < tp->run ? (tp->run - at < n ? tp->run - at : n) : 0u;   /* (to the ring's end, then on) */
        int16_t *q = tp->p + at * st + trk;
        for (j = 0;;) {
            for (; j < e; j++, q += st) {
                float x = fm_clampf(bl[j] * k, -65536.0f, 65536.0f) + (float)*q;
                *q = (int16_t)(x > 32767.0f ? 32767 : x < -32768.0f ? -32768 : (int32_t)x);
            }
            if (j >= n)
                break;
            q = tp->p2 + (at + j - tp->run) * st + trk;
            e = n;
        }
    }
}
static void bus_render(synth_t *s, int core, int trk, float *l, float *r, float *s1, float *s2, uint32_t n)
{
    for (uint32_t at = 0; at < n; at += BUS_N) {
        uint32_t m = n - at < BUS_N ? n - at : BUS_N;
        bus_piece(s, core, trk, l + at, r + at, s1 + at, s2 + at, m, at);
    }
}
void synth_render_on(synth_t *s, int core, int v0, int v1, float *l, float *r, float *s1, float *s2, uint32_t n)
{
    int vi;
    if (v0 < 0)
        v0 = 0;
    if (v1 > NVOICE)
        v1 = NVOICE;
    int8_t ord[NVOICE];
    int no = 0, oi;
    for (vi = v0; vi < v1; vi++) {               /* on the FM-1 the voices grouped by engine (each engine's code
                                                  * fetched from the flash once, then reused from the cache by the
                                                  * next); the simulator keeps their order: its sums the same split
                                                  * or whole (synth_test) */
        int j = no++;
#ifndef PLAT_HOST
        int e = s->v[vi].engine;
        while (j > 0 && s->v[ord[j - 1]].engine > e) {
            ord[j] = ord[j - 1];
            j--;
        }
#endif
        ord[j] = (int8_t)vi;
    }
    for (oi = 0; oi < no; oi++) {
        vi = ord[oi];
        if (s->grp[vi] && s->split[s->grp[vi] - 1] >= 0) {   /* (a split bus: its pair on this core) */
            float (*pr)[BUS_N] = bus_sp[core != 0][(int)s->split[s->grp[vi] - 1]];
            voice_render(s, core, vi, pr[0], pr[1], s1, s2, n, 0);
        } else if (!s->grp[vi])
            voice_render(s, core, vi, l, r, s1, s2, n, 1);
        else if (s->lead[s->grp[vi] - 1] == vi)  /* (a track's character on its bus: its first voice renders them all;
                                                  * the others are rendered with it) */
            bus_render(s, core, s->grp[vi] - 1, l, r, s1, s2, n);
    }
}

void synth_render(synth_t *s, int v0, int v1, float *l, float *r, float *s1, float *s2, uint32_t n)
{
    synth_render_on(s, v0 == 0 && v1 < NVOICE, v0, v1, l, r, s1, s2, n);   /* (the second core's: [0, k), k < 16) */
}
void synth_share(synth_t *s, float ticks) { s->share += (ticks - s->share) * 0.25f; }
int synth_bus_joins(const synth_t *s, uint32_t n)
{
    int c = 0;
    for (int trk = 0; n <= BUS_N && trk < NTRK; trk++)
        c += s->split[trk] >= 0;
    return c;
}
void synth_bus_join(synth_t *s, int part, float *l, float *r, float *s1, float *s2, uint32_t n)
{
    int c = 0;
    for (int trk = 0; trk < NTRK; trk++) {
        int k = s->split[trk];
        if (k < 0 || n > BUS_N || (part >= 0 && (c++ & 1) != part))
            continue;
        float *bl = bus_sp[0][k][0], *br = bus_sp[0][k][1];
        const float *cl = bus_sp[1][k][0], *cr = bus_sp[1][k][1];
        for (uint32_t j = 0; j < n; j++) {       /* the second core's share in, then the stage once */
            bl[j] += cl[j];
            br[j] += cr[j];
        }
        bus_out(s, 0, trk, bl, br, l, r, s1, s2, n, 0);
    }
}
void synth_split(synth_t *s, int on) { s->split_on = (uint8_t)(on == 2 ? 2 : on != 0); }
void synth_drum_tracks(synth_t *s, uint32_t mask) { s->drum_trk = (uint8_t)mask; }
int synth_voice_trk(const synth_t *s, int vi) { return vi >= 0 && vi < NVOICE ? s->v[vi].trk : -1; }
int synth_tap_trk(const synth_t *s, int vi) { return s->grp[vi] ? s->grp[vi] - 1 : s->v[vi].trk; }
void synth_split_ready(synth_t *s, uint32_t n)
{
    if (s->split_on != 2 || n > BUS_N)
        return;
    for (int trk = 0; trk < NTRK; trk++)
        if (s->split[trk] >= 0)
            for (uint32_t j = 0; j < n; j++)
                bus_sp[0][s->split[trk]][0][j] = bus_sp[0][s->split[trk]][1][j] = 0.0f;
}
_Static_assert(NSPLIT >= 2, "synth_kit_scratch: five buffers in the first core's pairs");
float *synth_kit_scratch(int k)
{
    switch (k) {
    case 0: return bus_px[0][0];
    case 1: return bus_px[0][1];
    case 2: return bus_sp[0][0][0];
    case 3: return bus_sp[0][0][1];
    default: return bus_sp[0][1][0];
    }
}
void synth_kit_slots(synth_t *s, int trk, float *l, float *r, const float *kick, uint32_t n)
{
    if (trk < 0 || trk >= NTRK)
        return;
    s->t[trk].ins_in = kick;
    slot_run(s, &s->t[trk], &s->t[trk].sl[0], 1, l, r, n);
    slot_run(s, &s->t[trk], &s->t[trk].sl[1], 1, l, r, n);
    s->t[trk].ins_in = 0;
}
int synth_slots_ring(synth_t *s, int trk, int sounding, uint32_t n)
{
    trk_t *t;
    if (trk < 0 || trk >= NTRK)
        return 0;
    t = &s->t[trk];                              /* (its effects and knobs: bus_prepare's, this block's) */
    if (!t->nins)
        return t->ins_tail = 0, sounding;
    if (sounding) {
        ins_tail_set(s, t, n);
        return 1;
    }
    if (t->ins_tail)
        t->ins_tail--;
    return t->ins_tail != 0 || slot_awake(&t->sl[0]) || slot_awake(&t->sl[1]);
}
void synth_bus_reset(synth_t *s, int core)
{
    for (int trk = 0; trk < NTRK; trk++)
        if (s->split[trk] >= 0)
            for (int j = 0; j < BUS_N; j++)
                bus_sp[core != 0][s->split[trk]][0][j] = bus_sp[core != 0][s->split[trk]][1][j] = 0.0f;
}

int synth_sounding(const synth_t *s, int v0, int v1)
{
    int i;
    for (i = v0 < 0 ? 0 : v0; i < v1 && i < NVOICE; i++)
        if (v_sounding(&s->v[i]))
            return 1;
    return 0;
}
static __attribute__((noinline)) const voice_t *slc_newest(const synth_t *s, int trk)
{
    int i, best = -1;
    for (i = 0; i < NVOICE; i++) {
        const voice_t *v = &s->v[i];
        if (v->trk != trk || v->engine != EG_SLICE || v->amp.stage == ENV_OFF || v->steal_phase == 1 ||
            v->o[4] < 0.5f || v->o[3] > 0.5f)
            continue;
        if (best < 0 || v->age > s->v[best].age)
            best = i;
    }
    return best < 0 ? 0 : &s->v[best];
}
int synth_slice_now(const synth_t *s, int trk, int *slice, int32_t *pos)
{
    const voice_t *v = slc_newest(s, trk);
    if (!v)
        return 0;
    *slice = (int)v->o[2];
    *pos = (int32_t)v->o[0];
    return 1;
}
#ifdef PLAT_HOST
int synth_held(const synth_t *s)                 /* (the simulator's) */
{
    int n = 0;
    for (int i = 0; i < NVOICE; i++)
        n += s->v[i].amp.stage != ENV_OFF && (s->v[i].held || (s->v[i].steal_phase == 1 && s->v[i].pend_held));
    return n;
}
#endif
int synth_slice_at(const synth_t *s, int trk, synth_slice_t *q)
{
    const voice_t *v = slc_newest(s, trk);
    if (!v)
        return 0;
    q->smp = (int)v->c.ex[6];
    q->pos = (int32_t)v->o[0];
    q->a = (int32_t)v->o[9];
    q->b = (int32_t)v->o[10];
    if (q->b <= 0) {                             /* none kept (slc_run): an even slice, worked out as it plays */
        const int ns = (int)v->c.ex[7], k = (int)v->o[2];
        const smp_t *sm = smp_get(q->smp);
        const smp_pts_t even = {0, 0};
        if (!sm || k < 0 || k >= ns)
            return 0;
        q->a = (int32_t)smp_cut_at(even, sm->n, ns, k);
        q->b = (int32_t)smp_cut_at(even, sm->n, ns, k + 1);
    }
    return 1;
}
int synth_voices_used(const synth_t *s)
{
    int i, n = 0;
    for (i = 0; i < NVOICE; i++)
        n += v_sounding(&s->v[i]);
    return n;
}

/* ------------------------------------------------------- parameter info --- */
static const tp_info_t FIXED[NTP_SOUND + 13] = {
    {"engine", 0, NENGINE - 1, 0, PK_NAMES, EG_NAME}, {"", 0, 127, 0, PK_NN, 0}, {"", 0, 127, 0, PK_NN, 0},
    {"", 0, 127, 0, PK_NN, 0},                          {"", 0, 127, 0, PK_NN, 0},
    {"mode", 0, 3, VM_POLY, PK_NAMES, VMODE_N},         {"porta", 0, 127, 0, PK_NUM, 0},
    {"bend", 0, 8, 2, PK_NAMES, BEND_N},                {"volume", 0, 127, 100, PK_PCT, 0},
    {"attack", 0, ENV_HI, 0, PK_MS, 0},                 {"decay", 0, ENV_HI, 60, PK_MS, 0},
    {"sustain", 0, 127, 100, PK_PCT, 0},                {"release", 0, ENV_HI, 40, PK_MS, 0},
    {"attack", 0, ENV_HI, 0, PK_MS, 0},                 {"decay", 0, ENV_HI, 60, PK_MS, 0},
    {"sustain", 0, 127, 0, PK_PCT, 0},                  {"release", 0, ENV_HI, 40, PK_MS, 0},
    {"cutoff", 0, 127, 110, PK_HZ, 0},                  {"reso", 0, 127, 20, PK_PCT, 0},
    {"env", 0, 127, 64, PK_BIP, 0},                     {"keytrack", 0, 127, 64, PK_PCT, 0},
    {"type", 0, NFT - 1, FT_LP24, PK_NAMES, FTYPE_N},    {"fx I", 0, 127, 0, PK_PCT, 0},
    {"fx II", 0, 127, 0, PK_PCT, 0},
    {"type", 0, NLT - 1, LT_OFF, PK_NAMES, LTYPE_N},    {"rate", 0, 127, 3, PK_HZ_SYNC, 0},
    {"amount", 0, 127, 64, PK_BIP, 0},                  {"target", 0, NLD - 1, LD_FILTER, PK_NAMES, LDEST_N},
    {"control", 0, 3, 0, PK_NUM, 0},                      {"shape", 0, 4, 1, PK_NAMES, VSHAPE_N},
    /* the character stage: its amount and tone print per type (tp_text_par) */
    {"effect", 0, NEF - 1, EF_OFF, PK_NAMES, EF_N},     {"amount", 0, 127, 64, PK_PCT, 0},
    {"tone", 0, 127, 64, PK_BIP, 0},                    {"mix", 0, 127, 127, PK_PCT, 0},
    /* TP_X1 .. TP_X4: the engine's second page: none but an engine's own (tp_info: knit's, rayon's) */
    {"-", 0, 0, 0, PK_NUM, 0}, {"-", 0, 0, 0, PK_NUM, 0}, {"-", 0, 0, 0, PK_NUM, 0}, {"-", 0, 0, 0, PK_NUM, 0},
    {"octave", 0, 4, 2, PK_NAMES, OCT_N},                /* TP_OCT */
    /* TP_PLAYER .. TP_CHAN */
    {"player", 0, NPL - 1, PL_OFF, PK_NAMES, PLAYER_N}, {"rate", 0, NARPSPD - 1, ARP_1_16, PK_NAMES, ARPSPD_N},
    {"pattern", 0, 7, 0, PK_NAMES, ARPPAT_N},           {"range", 1, 4, 1, PK_NUM, 0},
    {"hold", 0, 1, 0, PK_SWITCH, 0},                    {"gate", ARP_GATE_LO, 127, 64, PK_PCT, 0},
    {"style", 0, 6, 0, PK_NAMES, ARPSTY_N},             {"glide", 0, 2, 0, PK_NAMES, ARPGLD_N},
    {"stereo", 0, 2, 0, PK_NAMES, ARPSTE_N},            {"level", 0, 127, 100, PK_FADER, 0},
    {"pan", 0, 127, 64, PK_BIP, 0},                     {"follow", 0, NBM - 1, 1, PK_NAMES, BRAIN_N},
    {"midi out", 0, TP_CHAN_MAX, 1, PK_NUM, 0}};
/* a drumline key's values (synth.h DP_*); its model's knobs take their names and defaults from drumline.c
 * (tp_info_par). The key's envelope and filter: its Envelope and Filter pages */
static const tp_info_t DRUMP[DP_N] = {{"model", 0, NDM - 1, 0, PK_NAMES, DM_NAME}, {"knob 1", 0, 127, 64, PK_NN, 0},
                                      {"knob 2", 0, 127, 64, PK_NN, 0}, {"knob 3", 0, 127, 64, PK_NN, 0},
                                      {"knob 4", 0, 127, 64, PK_NN, 0}, {"random", 0, 127, 0, PK_PCT, 0},
                                      {"pan", 0, 127, 64, PK_BIP, 0}, {"volume", 0, 127, 76, PK_DB, 0},
                                      {"mode", 0, NPM - 1, PM_ONESHOT, PK_NAMES, PM_NAME},
                                      {"attack", 0, 127, 0, PK_DMS, 0}, {"hold", 0, 127, 0, PK_DMS, 0},
                                      {"decay", 0, 127, 127, PK_DECAY, 0}, {"delay", 0, 127, 0, PK_LAGMS, 0},
                                      {"cutoff", 0, 127, 127, PK_HZ, 0}, {"reso", 0, 127, 0, PK_PCT, 0},
                                      {"env", 0, 127, 64, PK_BIP, 0}, {"drive", 0, 127, 0, PK_PCT, 0},
                                      {"type", 0, NDF - 1, DF_OFF, PK_NAMES, DFTYPE_N},
                                      {"fx I", 0, 127, 0, PK_PCT, 0}, {"fx II", 0, 127, 0, PK_PCT, 0}};
static const tp_info_t DFE_P[DFE_N] = {{"attack", 0, 127, 0, PK_DMS, 0}, {"decay", 0, 127, 127, PK_DECAY, 0}};
/* a drumline track's kit values: TP_A..TP_R (the Kit env page until 2026-12-14: played as saved, no page) and Kit filter
 * (the bus: TP_CUT..TP_KTRK) */
static const tp_info_t DRUMENV[4] = {{"delay", 0, 127, 0, PK_PCT, 0}, {"attack", 0, 127, 0, PK_PCT, 0},
                                     {"random", 0, 127, 0, PK_PCT, 0}, {"length", 0, 127, 64, PK_PCT, 0}};
static const tp_info_t DRUMFLT[4] = {{"low cut", 0, 127, 0, PK_HZ, 0}, {"comp", 0, 127, 0, PK_PCT, 0},
                                     {"drive", 0, 127, 0, PK_PCT, 0}, {"high cut", 0, 127, 127, PK_HZ, 0}};
static const tp_info_t NONE_P = {"-", 0, 0, 0, PK_NUM, 0};
/* knit's TP_X1..X4: osc 2's interval (+-24 semitones about 64; on the Osc 2 page) and level, the sub, the noise (on
 * Levels; knit_prep) */
static const tp_info_t KNIT_X_P[4] = {{"interval", 40, 88, 64, PK_BIPST, 0}, {"osc 2", 0, 127, 0, PK_PCT, 0},
                                    {"sub", 0, 127, 0, PK_PCT, 0}, {"noise", 0, 127, 0, PK_PCT, 0}};
/* circuit's: macro knobs 5..8; the filter's types; the envelopes' and the filter's values as the Circuit counts them; the
 * rest of its patch (dsp/circuit.h: no page shows it) */
static const tp_info_t CIRCUIT_X_P[4] = {{"flt freq", 0, 127, 0, PK_NN, 0}, {"reso", 0, 127, 0, PK_NN, 0},
                                         {"drive", 0, 127, 0, PK_NN, 0}, {"fx", 0, 127, 0, PK_NN, 0}};
static const char *const CIRCUIT_FT_N[6] = {"lp12", "lp24", "bp6", "bp12", "hp12", "hp24"};
static const tp_info_t CIRCUIT_P[TP_FTYPE - TP_A + 1] = {
    {"attack", 0, 127, 2, PK_NUM, 0}, {"decay", 0, 127, 90, PK_NUM, 0}, {"sustain", 0, 127, 127, PK_NUM, 0},
    {"release", 0, 127, 40, PK_NUM, 0}, {"attack", 0, 127, 2, PK_NUM, 0}, {"decay", 0, 127, 75, PK_NUM, 0},
    {"sustain", 0, 127, 35, PK_NUM, 0}, {"release", 0, 127, 45, PK_NUM, 0}, {"cutoff", 0, 127, 127, PK_NUM, 0},
    {"reso", 0, 127, 0, PK_NUM, 0}, {"env", 0, 127, 64, PK_BIP, 0}, {"keytrack", 0, 127, 0, PK_NUM, 0},
    {"type", 0, 5, 0, PK_NAMES, CIRCUIT_FT_N}};
static const tp_info_t CIRCUIT_KEPT_P = {"-", 0, 127, 0, PK_NUM, 0};
/* (but for the third envelope, the LFOs and the mod matrix: app/ctpages.c) */
g_set_t g_set = G_SET_DEF;                               /* (synth.h: read by the render and the interrupts) */
const char *const CT_WAVE_N[38] = {
    "sine", "tri", "saw", "square", "S+H", "T+H", "piano", "seq 1", "seq 2", "seq 3", "seq 4", "seq 5", "seq 6", "seq 7",
    "alt 1", "alt 2", "alt 3", "alt 4", "alt 5", "alt 6", "alt 7", "alt 8", "chrom", "chrom16", "major", "major 7", "minor 7",
    "m arp 1", "m arp 2", "dim", "dec min", "min 3rd", "pedal", "4ths", "4ths 12", "1625 M", "1625 m", "2511"};
static const tp_info_t CIRCUIT_MOD_P[9] = {
    {"attack", 0, 127, 10, PK_NUM, 0}, {"decay", 0, 127, 70, PK_NUM, 0}, {"sustain", 0, 127, 64, PK_NUM, 0},
    {"release", 0, 127, 40, PK_NUM, 0}, {"lfo type", 0, 37, 0, PK_NAMES, CT_WAVE_N}, {"lfo rate", 0, 127, 68, PK_NUM, 0},
    {"lfo sync", 0, 35, 0, PK_NUM, 0}, {"lfo amt", 0, 127, 64, PK_BIP, 0}, {"lfo to", 0, 17, 12, PK_NUM, 0}};
static const tp_info_t *circuit_kept_info(int p)
{
    static const uint8_t B[10] = {80, 81, 82, 83, 84, 89, 90, 92, 97, 98}, I[10] = {0, 1, 2, 3, 4, 5, 6, 4, 5, 6};
    const int r = p - circuit_par(124);
    for (int i = 0; i < 10; i++)
        if (circuit_par(B[i]) == p)
            return &CIRCUIT_MOD_P[I[i]];
    if (r >= 0 && r < 80 && (r & 2))
        return &CIRCUIT_MOD_P[7 + (r & 1)];
    return &CIRCUIT_KEPT_P;
}
static inline int circuit_kept(int p) { return (p >= TP_DRUM0 && p < TP_O2FINE) || tp_is_dfe(p); }
/* osc 2's own (the Osc 2 page, after its interval): its wave (O2W_*), its own shape (as osc 1's wave knob: "-" but
 * for saw, square, pulse), its fine tune (+-50 cents) */
static const char *const O2WAVE_N[NO2W] = {"same", "saw", "square", "pulse", "triangle", "sine"};
static const tp_info_t O2WAVE_P = {"wave", 0, NO2W - 1, O2W_SAME, PK_NAMES, O2WAVE_N};
static const tp_info_t O2SHAPE_P = {"shape", 0, 127, 0, PK_NN, 0};
static const tp_info_t O2FINE_P = {"fine", 14, 114, 64, PK_CENT, 0};
static const char *const KSUB_N[NKS] = {"sine", "square", "low square", "low pulse"};
static const char *const RO_N[NRO] = {"off", "stack", "layer"};
static const tp_info_t ROPS_P[4] = {{"ops", 0, NRO - 1, RO_OFF, PK_NAMES, RO_N}, {"ratio", 0, RO_NRATIO - 1, 1, PK_NUM, 0},
                                    {"depth", 0, 127, 0, PK_NN, 0}, {"feedback", 0, 127, 0, PK_NN, 0}};
static const tp_info_t KANALOG_P = {"analog", 0, 127, 0, PK_NN, 0};
static const tp_info_t HPF_P = {"low cut", 0, 127, 0, PK_LOWCUT, 0};
/* the slots (synth.h TP_SLOT): slot 2's effect, a slot's mix; its knobs and extras as its effect names them (slot_info:
 * dsp/efx.c's catalog) */
static const tp_info_t ITYPE_P = {"effect", 0, NEF - 1, EF_OFF, PK_NAMES, EF_N};
static const tp_info_t SMIX_P = {"mix", 0, 127, 127, PK_PCT, 0};
static const tp_info_t INS_ANY_P = {"", 0, 127, 0, PK_NN, 0};
static const char *const JUNO_N[3] = {"I", "II", "I+II"};
static const char *const PH_STYLE_N[3] = {"phaser", "jet", "deep"};   /* (efx.c efx_jet) */
static const char *const PH_SYNC_N[5] = {"off", "1 bar", "2 bars", "4 bars", "8 bars"};
static const tp_info_t *slot_info(const uint8_t *par, int q, int j)
{
    static tp_info_t ring[8];                    /* (made on asking: a few held at once) */
    static uint8_t at;
    static const uint8_t KIND[7] = {PK_NN, PK_PCT, PK_BIP, PK_HZ_SYNC, PK_NAMES, PK_NUM, PK_NUM};   /* (EK_*) */
    int ef = par[TP_SLOT[q][SL_EF]], k = j <= SL_K3 ? j - SL_K1 : 3 + j - SL_X1;
    const char *nm;
    tp_info_t *i;
    if (j == SL_EF)
        return q ? &ITYPE_P : &FIXED[TP_CTYPE];
    if (j == SL_MIX)
        return q ? &SMIX_P : &FIXED[TP_CMIX];
    ef = ef < NEF ? ef : EF_OFF;
    nm = efx_knob_word(ef, par[TP_SLOT[q][SL_X1]], k);   /* (the reverb's in its mode: the plate's motion) */
    i = &ring[at++ & 7u];
    *i = (tp_info_t){nm && ef ? nm : "-", 0, 127, 0, PK_NUM, 0};
    if (!nm || !ef || nm[0] == '-')              /* (none: its value kept as it is) */
        return i;
    if (k < 3) {
        i->def = EFX[ef].def[k];
        i->kind = KIND[EFX[ef].kind[k]];
        if (EFX[ef].kind[k] == EK_LIST)
            i->hi = ef == EF_GATE ? EFX_NGATE - 1 : 2, i->names = ef == EF_GATE ? EFX_GATE_N : JUNO_N;
    } else {
        i->def = EFX[ef].xdef[k - 3];
        i->kind = PK_NN;
        if (ef == EF_REVERB && k == 3)           /* (the reverb's mode) */
            i->hi = NRV - 1, i->kind = PK_NAMES, i->names = RV_NAME;
        if (ef == EF_PHASER && k == 4)           /* (its style; the sweep synced to bars, jet's and deep's) */
            i->hi = 2, i->kind = PK_NAMES, i->names = PH_STYLE_N;
        if (ef == EF_PHASER && k == 5)
            i->hi = 4, i->kind = PK_NAMES, i->names = PH_SYNC_N;
    }
    return i;
}
static const tp_info_t KMOD_P[4] = {{"sync", 0, 1, 0, PK_SWITCH, 0}, {"sweep", 0, KSWEEP_MAX, 0, PK_SEMI, 0},
                                    {"cross", 0, 127, 0, PK_NN, 0}, {"sub", 0, NKS - 1, KS_SINE, PK_NAMES, KSUB_N}};
static const tp_info_t RUP_P = {"oct up", 0, 3, 0, PK_NUM, 0};   /* (TP_RUP: the random player's octaves above) */
/* the sample engine's second page (its loop modes only): where the loop starts in the region that plays, and how much
 * of the rest it loops (0 auto: the sample's own loop, else to the region's end) (smp_prep) */
static const tp_info_t SAMPLE_X_P[4] = {{"loop start", 0, 127, 0, PK_PCT, 0}, {"loop len", 0, 127, 0, PK_PCT, 0},
                                        {"-", 0, 0, 0, PK_NUM, 0}, {"-", 0, 0, 0, PK_NUM, 0}};
/* the MIDI engine (EG_MIDI): its second page's knobs (each named by its CC: tp_info_par), and the eight knobs' CC
 * numbers (TP_A..TP_R, TP_FA..TP_FR; set on the SEL list): cutoff, resonance, attack, release; mod wheel, decay,
 * reverb, chorus */
static const tp_info_t MIDI_X_P[4] = {{"cc", 0, 127, 0, PK_NN, 0}, {"cc", 0, 127, 64, PK_NN, 0},
                                      {"cc", 0, 127, 0, PK_NN, 0}, {"cc", 0, 127, 0, PK_NN, 0}};
static const tp_info_t MIDI_CC_P[8] = {{"knob 1", 0, NMIDI_CC - 1, 74, PK_NUM, 0}, {"knob 2", 0, NMIDI_CC - 1, 71, PK_NUM, 0},
                                       {"knob 3", 0, NMIDI_CC - 1, 73, PK_NUM, 0}, {"knob 4", 0, NMIDI_CC - 1, 72, PK_NUM, 0},
                                       {"knob 5", 0, NMIDI_CC - 1, 1, PK_NUM, 0},  {"knob 6", 0, NMIDI_CC - 1, 75, PK_NUM, 0},
                                       {"knob 7", 0, NMIDI_CC - 1, 91, PK_NUM, 0}, {"knob 8", 0, NMIDI_CC - 1, 93, PK_NUM, 0}};
static const char *midi_cc_name(int c)
{
    static const char S0[] = "cc 0\0cc 1\0cc 2\0cc 3\0cc 4\0cc 5\0cc 6\0cc 7\0cc 8\0cc 9";
    static const char S1[] = "cc 10\0cc 11\0cc 12\0cc 13\0cc 14\0cc 15\0cc 16\0cc 17\0cc 18\0cc 19\0cc 20\0cc 21\0cc 22\0cc 23\0cc 24\0cc 25\0cc 26\0cc 27\0cc 28\0cc 29\0cc 30\0cc 31\0cc 32\0cc 33\0cc 34\0cc 35\0cc 36\0cc 37\0cc 38\0cc 39\0cc 40\0cc 41\0cc 42\0cc 43\0cc 44\0cc 45\0cc 46\0cc 47\0cc 48\0cc 49\0cc 50\0cc 51\0cc 52\0cc 53\0cc 54\0cc 55\0cc 56\0cc 57\0cc 58\0cc 59\0cc 60\0cc 61\0cc 62\0cc 63\0cc 64\0cc 65\0cc 66\0cc 67\0cc 68\0cc 69\0cc 70\0cc 71\0cc 72\0cc 73\0cc 74\0cc 75\0cc 76\0cc 77\0cc 78\0cc 79\0cc 80\0cc 81\0cc 82\0cc 83\0cc 84\0cc 85\0cc 86\0cc 87\0cc 88\0cc 89\0cc 90\0cc 91\0cc 92\0cc 93\0cc 94\0cc 95\0cc 96\0cc 97\0cc 98\0cc 99";
    static const char S2[] = "cc 100\0cc 101\0cc 102\0cc 103\0cc 104\0cc 105\0cc 106\0cc 107\0cc 108\0cc 109\0cc 110\0cc 111\0cc 112\0cc 113\0cc 114\0cc 115\0cc 116\0cc 117\0cc 118\0cc 119";
    return c < 10 ? S0 + c * 5 : c < 100 ? S1 + (c - 10) * 6 : S2 + (c - 100) * 7;
}
static const tp_info_t STRUM_P[4] = {{"roll", 0, 63, 30, PK_NUM, 0}, {"pattern", 0, 3, 0, PK_NAMES, MPAT_N},
                                       {"chord", 0, NCHORD - 1, CH_HELD, PK_NAMES, CHORD_N}, {"hold", 0, 1, 0, PK_SWITCH, 0}};
/* random: P1..P4 page 1 (TP_P1..TP_AP4 are contiguous); AP1..AP4 page 2 (seq.c rand_notes) */
static const tp_info_t RAND_P[8] = {
    {"density", 0, 127, 64, PK_PCT, 0},   /* P1: chance a grid step sounds */
    {"new note", 0, 127, 32, PK_PCT, 0},  /* P2: chance the pitch phrase re-rolls each cycle */
    {"new beat", 0, 127, 32, PK_PCT, 0}, /* P3: chance the rhythm phrase re-rolls each cycle */
    {"oct down", 0, 3, 0, PK_NUM, 0},     /* P4: octaves below the step's (synth.h rand_oct_lo) */
    {"late %", 0, 127, 0, PK_PCT, 0},    /* AP1: chance the next step is pushed late */
    {"length", 1, 64, 16, PK_NUM, 0},    /* AP2: the generator cycle in grid steps */
    {"vel %", 0, 127, 0, PK_PCT, 0},     /* AP3: chance the velocity is scaled */
    {"gate %", 0, 127, 0, PK_PCT, 0}};   /* AP4: chance the gate is scaled */
/* the LFO's knobs per type (synth.h): speed / amount / dest / x / x2 */
static const tp_info_t LFO_SPEED_DUCK = {"source", 0, DUCK_KICK, 0, PK_NAMES, DUCK_N};
static const tp_info_t LFO_AMT[NLT] = {{"-", 0, 0, 0, PK_NUM, 0}, {"amount", 0, 127, 64, PK_BIP, 0},
                                       {"vibrato", 0, 127, 64, PK_BIP, 0}, {"amount", 0, 127, 64, PK_PCT, 0},
                                       {"amount", 0, 127, 80, PK_PCT, 0}};
static const tp_info_t LFO_DEST_TREM = {"volume", 0, 127, 96, PK_BIP, 0};
static const tp_info_t LFO_DEST_DUCK = {"hold", 0, 127, 54, PK_MS, 0};
static const tp_info_t LFO_X_TREM = {"envelope", 0, 127, 64, PK_FADE, 0};
static const tp_info_t LFO_X_DUCK = {"release", 0, 127, 76, PK_MS, 0};
static const tp_info_t LFO_X2_TREM = {"shape", 0, 4, 0, PK_NAMES, TSHAPE_N};
static const tp_info_t LFO_X2_RAND = {"envelope", 0, 127, 64, PK_FADE, 0};
static const tp_info_t LFO_PARAM_ENV = {"target", 0, 3, 0, PK_NAMES, ENVP_N};
static const tp_info_t LFO_PARAM_FLT = {"target", 0, 4, 0, PK_NAMES, FLTP_N};   /* (4: lfo_ext's low cut) */
static const tp_info_t LFO_PARAM_AMP = {"target", 0, 3, 0, PK_NAMES, AMPP_N};
/* the knobs' tables, built when first asked (eknob_init) and read by the UI and synth_prepare (the first core): in NOINIT's
 * spare room (fm1-base plat.h PLAT_SPARE: zeroed at start, outside the SRAM budget), beside the kits' units */
#ifdef PLAT_HOST
#define SY_SPARE
#else
#define SY_SPARE __attribute__((section(".spare")))
#endif
static tp_info_t eknob[NENGINE][4] SY_SPARE;
/* the LFO's control knob on the synth module, for the engine asked last (lparam_of: the UI's, the main loop's only, one
 * at a time): the engine's four knobs' names, then lfo_ext's */
static tp_info_t lparam SY_SPARE;
static const char *lpname[4 + LX_EXT] SY_SPARE;
/* a drum model's knobs (four, up to eight): made when asked, into a ring (16: no caller holds
 * more at once; the UI's, the main loop's only). RAM is short: a table of every model's would take 48 bytes a model,
 * 96 with eight knobs */
static tp_info_t dk_ring[16] SY_SPARE;
static uint8_t dk_at;
static const tp_info_t *dknob_of(int m, int k);
static const tp_info_t DRUMX_P = {"knob 5", 0, 127, 0, PK_NN, 0};   /* a key's knob 5..8, the model unknown */
static uint8_t eknob_ready;

static void eknob_init(void)
{
    int e, k;
    for (e = 0; e < NENGINE; e++) {
        for (k = 0; k < 4; k++) {
            tp_info_t *i = &eknob[e][k];
            i->name = EG_KNOB[e][k];
            i->lo = 0;
            i->hi = 127;
            i->def = EG_DEF[e][k];
            i->kind = PK_NN;
            i->names = 0;
            if (e == EG_JACQUARD && k == 0) {
                i->hi = WT_NTABLE - 1;           /* (and the user wavetables there: tp_info_par) */
                i->kind = PK_NAMES;
                i->names = WTNAME_N;
            }
            if (e == EG_KNIT && k == 2) {      /* the voices, 1..7 */
                i->lo = 1;
                i->hi = KNIT_MAX;
                i->kind = PK_NUM;
            }
            if (e == EG_SAMPLE) {              /* sample, start, length, mode */
                i->kind = k == 0 ? PK_SAMPLE : k == 3 ? PK_NAMES : PK_PCT;
                i->hi = (uint8_t)(k == 0 ? smp_slots() - 1 : k == 3 ? NSM - 1 : 127);
                i->names = k == 3 ? SMODE_N : 0;
            }
            if (e == EG_SLICE) {               /* sample, slices (4 8 16 32 custom), pitch (+-24 st), gate */
                static const uint8_t KIND[4] = {PK_SAMPLE, PK_NAMES, PK_BIPST, PK_PCT};
                i->kind = KIND[k];
                i->lo = (uint8_t)(k == 2 ? 40 : 0);
                i->hi = (uint8_t)(k == 0 ? smp_slots() - 1 : k == 1 ? SL_NCOUNT - 1 : k == 2 ? 88 : 127);
                i->names = k == 1 ? SLICES_N : 0;
            }
        }
    }
    eknob_ready = 1;
}
/* the voice controls (LD_AMP): volume, pitch, pan, then the inserts' knobs with their effects' names ("delay time"; #61),
 * at fixed places (insert 1's three, insert 2's three) whatever the effects are (in .bss: the card build's .spare
 * is full) */
static char amp_nm[6][16];                       /* ("chorus feedback") */
static const char *amp_names[9];
static tp_info_t amp_p;
static const tp_info_t *lparam_amp(const uint8_t *par, int e)
{
    if (e == EG_DRUMLINE || e == EG_MIDI)
        return &LFO_PARAM_AMP;
    for (int i = 0; i < 3; i++)
        amp_names[i] = AMPP_N[i];
    for (int j = 0; j < 6; j++) {
        const int ef = par[j < 3 ? TP_S1TYPE : TP_ITYPE] % NEF;
        const char *kn = ef ? efx_knob_name(ef, j % 3) : "-", *en = EFX[ef].name;
        char *o = amp_nm[j];
        int n = 0;
        if (!kn || kn[0] == '-')                 /* (no effect, or no such knob: "-") */
            kn = "-", en = "";
        while (*en && n < 14)
            o[n++] = *en++;
        if (n)
            o[n++] = ' ';
        for (int c = 0; kn[c] && n < 15; c++)
            o[n++] = kn[c];
        o[n] = 0;
        amp_names[3 + j] = o;
    }
    amp_p = LFO_PARAM_AMP;
    amp_p.names = amp_names;
    amp_p.hi = 8;
    return &amp_p;
}
/* a MIDI track's LFO control (TP_LX): its eight knobs by their CCs ("cc 74"), then the pitch bend */
static const tp_info_t MIDI_RUN = {"start", 0, 1, 0, PK_NAMES, MRUN_N};
/* a synth's: TP_LDEST read for its LD_FREE alone (its module is the target's: lfo_target_at) */
static const char *const LSTART_N[NLD] = {"per note", "per note", "per note", "per note", "free", "free", "free", "free"};
static const tp_info_t LFO_START = {"start", 0, NLD - 1, LD_FILTER, PK_NAMES, LSTART_N};
static const char *mid_names[9];
static tp_info_t mid_p;
static const tp_info_t *lparam_midi(const uint8_t *par)
{
    for (int k = 0; k < 8; k++)
        mid_names[k] = midi_cc_name(par[midi_cc_par(k)] % NMIDI_CC);
    mid_names[8] = "bend";
    mid_p = LFO_PARAM_AMP;
    mid_p.names = mid_names;
    mid_p.hi = 8;
    return &mid_p;
}
static const tp_info_t *lparam_of(int e)
{
    int n = 0, p;
    for (; n < 4; n++)
        lpname[n] = EG_KNOB[e][n];
    while (n < 4 + LX_EXT && (p = lfo_ext(e, LD_SYNTH, n - 4)) != LD_NONE)
        lpname[n++] = tp_info(p, e)->name;
    lparam = LFO_PARAM_ENV;
    lparam.names = lpname;
    lparam.hi = (uint8_t)(n - 1);
    return &lparam;
}

static const tp_info_t *dknob_of(int m, int k)   /* model m's knob k (0..7) */
{
    const char *nm = k < 4 ? DM_KNOB[m][k] : DM_KNOB2[m][k - 4];
    tp_info_t *i;
    if (k >= dm_knobs(m) || !nm)                 /* (a model of three: no fourth; of seven: no eighth) */
        return &NONE_P;
    i = &dk_ring[dk_at++ & 15u];
    *i = k < 4 ? DRUMP[DP_K1 + k] : DRUMX_P;
    i->name = nm;
    i->def = k < 4 ? DM_DEFAULT[m][k] : DM_DEFAULT2[m][k - 4];
    if ((m == DM_SOPHIE || m == DM_CLANG) && k == 4) {   /* their MODEL: a list */
        i->kind = PK_NAMES;
        i->hi = (uint8_t)(m == DM_SOPHIE ? 6 : 3);
        i->names = m == DM_SOPHIE ? SPH_MODEL_N : CLANG_MODEL_N;
    }
    if ((m == DM_SOPHIE && k == 6) || (m == DM_CLANG && k == 5))   /* their SWEEP: about the middle */
        i->kind = PK_BIP;
    if (DM_IS909(m) && ((m == DM_909KICK && k == 6) || ((m == DM_909SNARE || m == DM_909TOM) && k == 5) ||
                        (m == DM_909RIM && k == 2) || (m >= DM_909CLAP && k == 3))) {   /* the 909s' shape */
        i->kind = PK_NAMES;
        i->hi = 6;
        i->names = DM9_SHAPE_N;
    }
    if (m == DM_909TOM && k == 3) {                  /* the 909 tom's size */
        i->kind = PK_NAMES;
        i->hi = 2;
        i->names = DM9_SIZE_N;
    }
    if (m == DM_SAMPLE) {                        /* the sample model: sample, pitch (+-24 semitones), start, reverse */
        static const uint8_t KIND[4] = {PK_SAMPLE, PK_BIPST, PK_PCT, PK_SWITCH};
        i->kind = KIND[k];
        i->lo = (uint8_t)(k == 1 ? 40 : 0);
        i->hi = (uint8_t)(k == 0 ? smp_slots() - 1 : k == 1 ? 88 : k == 3 ? 1 : 127);
    }
    return i;
}

#define NME_TARGET 23
/* the mod envelopes' values (synth.h ME_*): the target (0 off, then 1 + ME_TARGET's), the amp envelope's times */
static const tp_info_t ME_P[ME_N] = {{"target", 0, NME_TARGET, 0, PK_NUM, 0}, {"attack", 0, ENV_HI, 0, PK_MS, 0},
                                     {"decay", 0, ENV_HI, 64, PK_MS, 0}, {"sustain", 0, 127, 0, PK_PCT, 0},
                                     {"release", 0, ENV_HI, 64, PK_MS, 0}, {"amount", 0, 127, 64, PK_BIP, 0},
                                     {"loop", 0, 1, 0, PK_SWITCH, 0}};
const tp_info_t *tp_info(int p, int engine)
{
    if (!eknob_ready)
        eknob_init();
    if (p >= TP_E1 && p <= TP_E4) {
        if (engine < 0 || engine >= NENGINE)
            engine = EG_KNIT;
        return &eknob[engine][p - TP_E1];
    }
    if (engine == EG_MIDI && midi_cc_of(p) >= 0)
        return &MIDI_CC_P[midi_cc_of(p)];
    if (p >= TP_X1 && p <= TP_X4)                /* the engine's second page: knit's, rayon's, else none */
        return engine == EG_MIDI ? &MIDI_X_P[p - TP_X1]
             : engine == EG_KNIT ? &KNIT_X_P[p - TP_X1] : engine == EG_SAMPLE ? &SAMPLE_X_P[p - TP_X1]
             : engine == EG_CIRCUIT ? &CIRCUIT_X_P[p - TP_X1] : &NONE_P;
    if (engine == EG_CIRCUIT && p >= TP_A && p <= TP_FTYPE)
        return &CIRCUIT_P[p - TP_A];
    if (engine == EG_CIRCUIT && circuit_kept(p))
        return circuit_kept_info(p);
    if (engine == EG_DRUMLINE) {
        if (p >= TP_A && p <= TP_R)
            return &DRUMENV[p - TP_A];
        if (p >= TP_CUT && p <= TP_KTRK)
            return &DRUMFLT[p - TP_CUT];
    }
    if (tp_is_dkey(p))
        return &DRUMP[(p - TP_DRUM0) % DP_N];
    if (tp_is_dknob2(p))
        return &DRUMX_P;
    if (p == TP_O2FINE || p == TP_O2WAVE || p == TP_O2SHAPE)   /* (their ranges on any engine, so a project's check
                                                  * keeps them; knit's Osc 2 page shows them) */
        return p == TP_O2FINE ? &O2FINE_P : p == TP_O2WAVE ? &O2WAVE_P : &O2SHAPE_P;
    if (p == TP_RUP)
        return &RUP_P;
    if (p >= TP_KSYNC && p <= TP_KSUB)            /* knit's Mod page (their ranges on any engine, as osc 2's) */
        return &KMOD_P[p - TP_KSYNC];
    if (p >= TP_ROPS && p <= TP_RFB)              /* rayon's Ops page (the same) */
        return &ROPS_P[p - TP_ROPS];
    if (p == TP_KANALOG)
        return &KANALOG_P;
    if (p == TP_HPF)
        return &HPF_P;
    if (p == TP_ITYPE)
        return &ITYPE_P;
    if (p == TP_S2MIX)
        return &SMIX_P;
    if (tp_is_dfe(p))
        return &DFE_P[(p - TP_DFE0) % DFE_N];
    if (p >= TP_ME0 && p < TP_DFE0)
        return &ME_P[(p - TP_ME0) % ME_N];
    if ((p >= TP_I1 && p <= TP_I3) || p >= TP_S1K3)   /* (a slot's knobs and extras as its effect names them:
                                                  * tp_info_par) */
        return &INS_ANY_P;
    if (p >= 0 && p < (int)(sizeof FIXED / sizeof FIXED[0]))
        return &FIXED[p];
    return &NONE_P;
}

/* the mod envelopes' targets (synth.h ME_TGT): the voice's continuous parameters, read once a chunk (voice_chunk);
 * not the volume (on a bus it is the bus's), the slots, the sends: one for all the track's notes */
static const int16_t ME_TARGET[] = {LD_PITCH, TP_E1, TP_E2, TP_E3, TP_E4, TP_X1, TP_X2, TP_X3, TP_X4, TP_O2FINE,
                                    TP_O2SHAPE, TP_KSYNC, TP_KSWEEP, TP_KCROSS, TP_KSUB, TP_RDEPTH, TP_RFB, TP_CUT,
                                    TP_RES, TP_FENV, TP_KTRK, TP_PAN, TP_HPF};
_Static_assert(sizeof ME_TARGET / sizeof ME_TARGET[0] == NME_TARGET, "ME_P's target range");
/* the LFO's control past a module's four knobs (TP_LX 4 on; #52): the synth module's, the mod envelopes' targets from
 * the engine's second page to rayon's feedback (ME_TARGET's TP_X1 .. TP_RFB), those the engine has (menv_target_ok), in
 * that order; the filter's, the low cut (the 303's fourth already). The n-th: its TP_*, LD_NONE past the last */
static int lfo_ext(int engine, int mod, int n)
{
    static const int16_t AX[5] = {TP_CTONE, TP_S1K3, TP_I1, TP_I2, TP_I3};   /* (voice: insert 1's knobs 2 and 3, insert
                                                  * 2's three, after insert 1's first: #61) */
    if (mod == LD_AMP)
        return engine != EG_DRUMLINE && engine != EG_MIDI && n >= 0 && n < 5 ? AX[n] : LD_NONE;
    if (mod == LD_FILTER)
        return n ? LD_NONE : TP_HPF;
    if (mod == LD_SYNTH)
        for (int i = 5; i <= 16; i++)
            if (menv_target_ok(engine, i) && !n--)
                return ME_TARGET[i];
    return LD_NONE;
}
_Static_assert(NME_TARGET > 16, "lfo_ext's stretch of ME_TARGET");
int menv_targets(void) { return NME_TARGET; }
int menv_target_par(int i) { return i >= 0 && i < NME_TARGET ? ME_TARGET[i] : LD_NONE; }
int menv_target_ok(int engine, int i)
{
    const int p = menv_target_par(i);
    const tp_info_t *in;
    if (engine < 0 || engine >= NENGINE || engine == EG_DRUMLINE || engine == EG_MIDI || p == LD_NONE)
        return 0;
    if (p == LD_PITCH)
        return 1;
    if (engine == EG_CIRCUIT)                    /* (its macros and its patch move at the main loop's pace) */
        return p == TP_CUT;
    if ((p == TP_O2FINE || p == TP_O2SHAPE) && engine != EG_KNIT)   /* (pages the engine has: its reads) */
        return 0;
    if (p >= TP_KSYNC && p <= TP_KSUB && engine != EG_KNIT)
        return 0;
    if (p >= TP_ROPS && p <= TP_RFB)
        return 0;
    in = tp_info(p, engine);
    return in->name[0] != '-' && in->kind != PK_NAMES && in->kind != PK_SWITCH && in->hi - in->lo >= 16;
}

int tp_auto_hi(int p, int engine)
{
    return p == TP_E2 && engine == EG_SLICE ? SL_CUSTOM - 1 : tp_info(p, engine)->hi;
}

/* the LFO's controls in module mod (LD_*): names[0..hi] */
static const tp_info_t *lparam_mod(const uint8_t *par, int engine, int mod)
{
    switch (mod) {
    case LD_SYNTH: return lparam_of(engine < NENGINE ? engine : EG_KNIT);
    case LD_ENV: return &LFO_PARAM_ENV;
    case LD_FILTER: return &LFO_PARAM_FLT;
    default: return lparam_amp(par, engine);
    }
}
/* the wave's and the drift's target as one list (LFO's KNOB 4, its SEL list): pitch, volume and pan, the engine's knobs,
 * the filter's, the envelope's, the inserts'; a MIDI track's its knobs and the bend */
const char *lfo_target_at(const uint8_t *par, int i, int *mod, int *lx)
{
    static const uint8_t R[6][3] = {{LD_AMP, 1, 1}, {LD_AMP, 0, 1}, {LD_AMP, 2, 1}, {LD_SYNTH, 0, 4 + LX_EXT},
                                    {LD_FILTER, 0, 5}, {LD_ENV, 0, 4}};
    const int engine = par[TP_ENGINE];
    const tp_info_t *in;
    const char *nm;
    int r = 0;
    if (!eknob_ready)
        eknob_init();
    if (engine == EG_MIDI) {
        *mod = 0, *lx = i;
        return i < 9 ? lparam_midi(par)->names[i] : 0;
    }
    while (r < 6 && i >= R[r][2])
        i -= R[r++][2];
    *mod = r < 6 ? R[r][0] : LD_AMP;                 /* (past them: the inserts') */
    *lx = (r < 6 ? R[r][1] : 3) + i;
    in = lparam_mod(par, engine, *mod);
    if (*lx > in->hi || (engine == EG_CIRCUIT && (*mod == LD_SYNTH || *mod == LD_ENV || (*mod == LD_FILTER && *lx))))
        return 0;                                /* (a Circuit patch: its cutoff, and the track's own) */
    nm = in->names[*lx];
    return nm[0] == '-' ? 0 : nm;                /* ("-": no such knob, or no effect in the insert) */
}
_Static_assert(3 + 4 + LX_EXT + 5 + 4 + 6 == NLFO_TARGET, "lfo_target_at's places");

const tp_info_t *tp_info_par(int p, const uint8_t *par)
{
    int engine = par[TP_ENGINE], player = par[TP_PLAYER], lt = par[TP_LTYPE];
    if (!eknob_ready)
        eknob_init();
    if (p == TP_E1 && engine == EG_JACQUARD)    /* (the table: the built-ins and the bank's wavetables) */
        eknob[EG_JACQUARD][0].hi = (int16_t)(WT_NTABLE - 1 + smp_wt_count());
    if (p >= TP_P1 && p <= TP_AP4) {
        if (player == PL_ARP)
            return &FIXED[p];
        if (player == PL_STRUM && p <= TP_P4)
            return &STRUM_P[p - TP_P1];
        if (player == PL_RAND)
            return &RAND_P[p - TP_P1];
        return &NONE_P;
    }
    if (p == TP_RUP)                             /* (the random player's second octave knob) */
        return player == PL_RAND ? &RUP_P : &NONE_P;
    if ((p >= TP_CAMT && p <= TP_CTONE) || (p >= TP_I1 && p <= TP_I3) || p >= TP_S1K3) {   /* a slot's knobs and
                                                  * extras, as its effect names them */
        int j, q = tp_slot_of(p, &j);
        if (q >= 0)
            return slot_info(par, q, j);
    }
    if (p == TP_O2SHAPE && !o2w_shaped(par[TP_O2WAVE]))   /* (osc 2's shape: its saw, square and pulse only) */
        return &NONE_P;
    if (engine == EG_CIRCUIT && circuit_kept(p))
        return circuit_kept_info(p);
    if (tp_is_dkey(p)) {
        int s = (p - TP_DRUM0) / DP_N, k = (p - TP_DRUM0) % DP_N;
        if (k >= DP_K1 && k <= DP_K4)
            return dknob_of(par[TP_DRUM(s, DP_MODEL)] % NDM, k - DP_K1);
        return &DRUMP[k];
    }
    if (tp_is_dknob2(p)) {                       /* knob 5..8: the key's model's, or none */
        int s = (p - TP_DRUMX0) / DPX_N, j = (p - TP_DRUMX0) % DPX_N;
        return dknob_of(par[TP_DRUM(s, DP_MODEL)] % NDM, 4 + j);
    }
    if (engine == EG_MIDI && midi_knob(p) >= 0) {   /* a knob named by its CC: "cc 74" */
        tp_info_t *i = &dk_ring[dk_at++ & 15u];
        *i = *tp_info(p, engine);
        i->name = midi_cc_name(par[midi_cc_par(midi_knob(p))] % NMIDI_CC);
        return i;
    }
    if (lt >= NLT)
        lt = LT_OFF;
    switch (p) {
    case TP_LSPEED: return lt == LT_OFF ? &NONE_P : lt == LT_PUMP ? &LFO_SPEED_DUCK : &FIXED[p];
    case TP_LAMT: return &LFO_AMT[lt];
    case TP_LDEST:
        if (engine == EG_MIDI && (lt == LT_WAVE || lt == LT_DRIFT))
            return &MIDI_RUN;
        return lt == LT_WAVE || lt == LT_DRIFT ? &LFO_START : lt == LT_WOBBLE ? &LFO_DEST_TREM
               : lt == LT_PUMP ? &LFO_DEST_DUCK : &NONE_P;
    case TP_LX:
        if (engine == EG_MIDI && (lt == LT_WAVE || lt == LT_DRIFT))
            return lparam_midi(par);
        if (lt == LT_WAVE || lt == LT_DRIFT)
            return lparam_mod(par, engine, par[TP_LDEST] & 3);
        return lt == LT_WOBBLE ? &LFO_X_TREM : lt == LT_PUMP ? &LFO_X_DUCK : &NONE_P;
    case TP_LX2:
        return lt == LT_WAVE ? &FIXED[p] : lt == LT_WOBBLE ? &LFO_X2_TREM : lt == LT_DRIFT ? &LFO_X2_RAND : &NONE_P;
    default: break;
    }
    return tp_info(p, engine);
}

/* number formatting without printf (the firmware's libc is small) */
static char *put_s(char *b, const char *s)
{
    while (*s)
        *b++ = *s++;
    *b = 0;
    return b;
}
static char *put_i(char *b, int v)
{
    char tmp[12];
    int n = 0;
    if (v < 0) {
        *b++ = '-';
        v = -v;
    }
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        *b++ = tmp[--n];
    *b = 0;
    return b;
}
static char *put_f1(char *b, float x)           /* one decimal */
{
    int t = (int)(x * 10.0f + 0.5f);
    b = put_i(b, t / 10);
    *b++ = '.';
    return put_i(b, t % 10);
}
static void ms_text(float secs, char *num, char *unit)
{
    if (secs < 1.0f) {
        put_i(num, (int)(secs * 1000.0f + 0.5f));
        put_s(unit, "ms");
    } else {
        put_f1(num, secs);
        put_s(unit, "s");
    }
}
static void hz_text(float hz, char *num, char *unit)
{
    if (hz < 1000.0f) {
        put_i(num, (int)(hz + 0.5f));
        put_s(unit, "Hz");
    } else {
        put_f1(num, hz * 0.001f);
        put_s(unit, "kHz");
    }
}

static void tp_text_i(const tp_info_t *i, int p, int v, int engine, char *num, char *unit)
{
    unit[0] = 0;
    if (p == TP_X2 && engine == EG_SAMPLE && v == 0) {   /* (the loop's length: the sample's own, or the rest) */
        put_s(num, "auto");
        return;
    }
    if (p == TP_PORTA && v == 0) {
        put_s(num, "off");
        return;
    }
    switch (i->kind) {
    case PK_PCT:
        put_i(num, (v * 100 + 63) / 127);
        put_s(unit, "%");
        break;
    case PK_BIP:
        if (v - 64 > 0)
            *num++ = '+';
        put_i(num, v - 64);
        break;
    case PK_NAMES:
        if (i->names && v >= i->lo && v <= i->hi)
            put_s(num, i->names[v - i->lo]);
        else
            put_i(num, v);
        break;
    case PK_SEMI:
        put_i(num, v);
        put_s(unit, "st");
        break;
    case PK_SWITCH: put_s(num, v ? "on" : "off"); break;
    case PK_MS: ms_text(env_seconds((float)v * (1.0f / 127.0f)), num, unit); break;
    case PK_HZ_SYNC:
        if (v < LS_SYNC_N) {
            put_s(num, SYNC_N[v]);
        } else {
            put_f1(num, lfo_hz(v, 120.0f));
            put_s(unit, "Hz");
        }
        break;
    case PK_NN: {                                /* two digits, 00..99 */
        int d = (v * 100 + 64) / 128;
        num[0] = (char)('0' + d / 10);
        num[1] = (char)('0' + d % 10);
        num[2] = 0;
        break;
    }
    case PK_HZ: hz_text(50.0f * fm_exp2f((float)v * (8.64385619f / 127.0f)), num, unit); break;
    case PK_LOWCUT:
        if (v == 0)
            put_s(num, "off");
        else
            hz_text(20.0f * fm_exp2f((float)v * (6.64f / 127.0f)), num, unit);
        break;
    case PK_FADE:
        if (v == 64) {
            put_s(num, "off");
        } else if (v < 64) {
            put_i(put_s(num, "in "), (64 - v) * 100 / 64);
            put_s(unit, "%");
        } else {
            put_i(put_s(num, "out "), (v - 64) * 100 / 63);
            put_s(unit, "%");
        }
        break;
    case PK_DB: {                                /* -30 .. +20 dB, 76 = 0 */
        int d = ((v - 76) * 50 + (v >= 76 ? 63 : -63)) / 127;
        if (d > 0)
            *num++ = '+';
        put_i(num, d);
        put_s(unit, "dB");
        break;
    }
    case PK_FADER: {                             /* tp_level_gain in dB: 60 log10(v / 100), tenths below 10 */
        int d;
        if (v <= 0) {
            put_s(num, "off");
            break;
        }
        d = (int)(fm_log2f((float)v * 0.01f) * 180.617997f + (v >= 100 ? 0.5f : -0.5f));   /* tenths */
        if (d > 0)
            *num++ = '+';
        else if (d < 0)
            *num++ = '-';
        d = d < 0 ? -d : d;
        num = put_i(num, d >= 100 ? (d + 5) / 10 : d / 10);
        if (d < 100 && d % 10) {
            *num++ = '.';
            put_i(num, d % 10);
        }
        put_s(unit, "dB");
        break;
    }
    case PK_SAMPLE: put_s(num, smp_name(v)); break;
    case PK_INST: put_s(num, "-"); break;
    case PK_BIPST: case PK_CENT:
        if (v - 64 > 0)
            *num++ = '+';
        put_i(num, v - 64);
        put_s(unit, i->kind == PK_CENT ? "ct" : "st");
        break;
    case PK_DMS: case PK_DECAY:
        if (i->kind == PK_DECAY && v >= 127)
            put_s(num, "off");
        else if (v <= 0 && i->kind == PK_DMS) {
            put_s(num, "0");
            put_s(unit, "ms");
        } else
            ms_text(env_seconds((float)v * (1.0f / 127.0f)), num, unit);
        break;
    case PK_LAGMS:
        put_i(num, (v * 60 + 63) / 127);
        put_s(unit, "ms");
        break;
    default: put_i(num, v); break;
    }
}
void tp_text(int p, int v, int engine, char *num, char *unit) { tp_text_i(tp_info(p, engine), p, v, engine, num, unit); }
void tp_text_par(int p, int v, const uint8_t *par, char *num, char *unit)
{
    int j = -1, q = tp_slot_of(p, &j), ef = q >= 0 ? par[TP_SLOT[q][SL_EF]] : EF_OFF, hi = tp_info_par(p, par)->hi;
    v = v > (hi > 127 ? hi : 127) ? (hi > 127 ? hi : 127) : v;   /* (the envelopes' times past 127: ENV_HI) */
    if ((j == SL_K1 || j == SL_K2) && efx_is_char(ef)) {   /* a low-pass, the tilt's pivot, the sampler's rate: Hz */
        float hz = efx_char_hz(ef, j == SL_K2, (float)v * (1.0f / 127.0f));
        if (hz > 0.0f) {
            hz_text(hz, num, unit);
            return;
        }
        if (j == SL_K2 && ef == EF_RING) {       /* the ratio */
            put_s(num, RING_N[v * 16 / 128]);
            unit[0] = 0;
            return;
        }
    }
    if (q >= 0 && ((j == SL_K1 && ef == EF_DELAY) || (j == SL_K2 && ef == EF_GATE))) {   /* a division of the tempo: 1/8, 1/8T, 1/8D */
        int d = fx_delay_div(v);
        char *e = put_i(put_s(num, "1/"), FX_DL_NOTE[d]);
        if (FX_DL_MARK[d])
            *e++ = FX_DL_MARK[d], *e = 0;
        unit[0] = 0;
        return;
    }
    if (p == TP_E1 && par[TP_ENGINE] == EG_JACQUARD && v >= WT_NTABLE) {   /* a user wavetable: "U3 Resonant" */
        const char *nm = 0;
        char *e = put_i(put_s(num, "U"), v - WT_NTABLE + 1);
        if (smp_wt(v - WT_NTABLE, 0, &nm) && nm && nm[0])
            put_s(put_s(e, " "), nm);
        unit[0] = 0;
        return;
    }
    if (tp_is_dfe(p) && (p - TP_DFE0) % DFE_N == DFE_D && v >= 127) {
        unit[0] = 0;
        put_s(num, "as amp");
        return;
    }
    if (p >= TP_ME0 && p < TP_DFE0 && (p - TP_ME0) % ME_N == ME_TGT) {   /* a mod envelope's target: its name ("-": not this
                                                  * engine's) */
        const int t = menv_target_par(v - 1), e = par[TP_ENGINE];
        const char *nm = !v ? "off" : !menv_target_ok(e, v - 1) ? "-" : t == LD_PITCH ? "pitch" : tp_info_par(t, par)->name;
        if (v && nm[0] == '-' && menv_target_ok(e, v - 1))   /* a knob idle for now (knit's osc 2 shape on "same"):
                                                  * still its name */
            nm = tp_info(t, e)->name;
        unit[0] = 0;
        put_s(num, nm);
        return;
    }
    tp_text_i(tp_info_par(p, par), p, v, par[TP_ENGINE], num, unit);
}

void sound_default(uint8_t *par, int engine)
{
    int p, k;
    if (engine < 0 || engine >= NENGINE)
        engine = EG_KNIT;
    for (p = 0; p < TP_DRUM0; p++)
        par[p] = tp_info(p, engine)->def;
    par[TP_ENGINE] = (uint8_t)engine;
    for (k = 0; k < DL_NSOUND; k++) {
        for (p = 0; p < DP_N; p++)
            par[TP_DRUM(k, p)] = DL_DEFAULT_KIT[k][p];
        for (p = 0; p < DPX_N; p++)               /* knobs 5..8: the key's model's (0 for a model with four) */
            par[TP_DRUMX(k, p)] = DM_DEFAULT2[DL_DEFAULT_KIT[k][DP_MODEL] % NDM][p];
    }
    if (engine == EG_DRUMLINE)
        par[TP_FTYPE] = FT_DYNAMIC;
    if (engine == EG_SLICE)                      /* each slice cuts the last, as in the break (poly piled them up:
                                                  * the user, 2026-12-04) */
        par[TP_VMODE] = VM_MONO;
    par[TP_O2FINE] = 64;
    par[TP_RUP] = 0;
    par[TP_O2WAVE] = O2W_SAME;
    par[TP_O2SHAPE] = 0;
    par[TP_KSYNC] = par[TP_KSWEEP] = par[TP_KCROSS] = par[TP_KSUB] = 0;
    par[TP_ROPS] = RO_OFF;
    par[TP_RRATIO] = 1;
    par[TP_RDEPTH] = par[TP_RFB] = 0;
    par[TP_KANALOG] = 0;
    par[TP_ITYPE] = par[TP_I1] = par[TP_I2] = par[TP_I3] = 0;   /* (slot 2 off) */
    par[TP_HPF] = 0;                             /* (no low cut) */
    par[TP_S1K3] = 0;
    par[TP_S2MIX] = 127;
    for (k = 0; k < 4; k++)
        par[TP_S1X1 + k] = par[TP_S2X1 + k] = 0;
    menv_defaults(par);
    dfe_defaults(par);
    if (engine == EG_CIRCUIT)                    /* (its patch, where a kit has its keys) */
        for (k = 0; k < CT_PATCH; k++)
            if ((p = circuit_par(k)) >= 0)
                par[p] = (uint8_t)(k == 32 ? VM_POLY : circuit_default(k));
}
void dfe_defaults(uint8_t *par)
{
    for (int k = 0; k < DL_NSOUND; k++)
        par[TP_DFE(k, DFE_A)] = 0, par[TP_DFE(k, DFE_D)] = 127;
}
void menv_defaults(uint8_t *par)                 /* the mod envelopes off, at their defaults */
{
    for (int p = TP_ME0; p < TP_DFE0; p++)
        par[p] = (uint8_t)menv_def(p - TP_ME0);
}
int menv_def(int f) { return ME_P[f % ME_N].def; }

/* -------------------------------------------------------------- presets --- */
/* the factory presets: recipes in tools/presets/ (tools/presets/lib.py says how one is written), made into this
 * table by tools/gen_presets.py (app/fm1.toml gen; the host tests run it). Each engine's first preset is its sound in
 * a new project (and what choosing the engine loads) */
#include "presets.h"
const int NPRESETS = (int)(sizeof PRESETS / sizeof PRESETS[0]);

const uint16_t PS_X[PS_N - NTP_SOUND] = {TP_O2FINE, TP_O2WAVE, TP_O2SHAPE, TP_KSYNC, TP_KSWEEP, TP_KCROSS, TP_KSUB,
                                         TP_ROPS, TP_RRATIO, TP_RDEPTH, TP_RFB, TP_KANALOG, TP_ITYPE, TP_I1, TP_I2,
                                         TP_I3, TP_HPF, TP_S1K3, TP_S1X1, TP_S1X2, TP_S1X3, TP_S1X4, TP_S2MIX,
                                         TP_S2X1, TP_S2X2, TP_S2X3, TP_S2X4, TP_ME0, TP_ME0 + 1, TP_ME0 + 2,
                                         TP_ME0 + 3, TP_ME0 + 4, TP_ME0 + 5, TP_ME0 + 6, TP_ME0 + 7, TP_ME0 + 8,
                                         TP_ME0 + 9, TP_ME0 + 10, TP_ME0 + 11, TP_ME0 + 12, TP_ME0 + 13};
void preset_sound(uint8_t *par, const preset_t *pr)
{
    uint8_t t[PS_N];
    const int eg = pr->engine % NENGINE;
    const uint8_t *d = PRESET_DATA + pr->at, *v = d + 4;
    uint8_t m[PS_MASK];                          /* (its mask unpacked: bytes 0..2, then the head's bit j: byte 3 + j
                                                  * follows, else 0; gen_presets.py table) */
    for (int i = 0; i < PS_N; i++)
        t[i] = PRESET_BASE[i];
    for (int k = PRESET_TPL_AT[eg], end = k + PRESET_TPL_N[eg]; k < end; k += 2)
        t[PRESET_TPL_DIFF[k]] = PRESET_TPL_DIFF[k + 1];
    for (int j = 0; j < PS_MASK; j++)
        m[j] = j < 3 ? d[j] : d[3] >> (j - 3) & 1u ? *v++ : 0u;
    for (int i = 0; i < PS_N; i++)
        par[i < NTP_SOUND ? i : PS_X[i - NTP_SOUND]] = m[i >> 3] >> (i & 7) & 1u ? *v++ : t[i];
}
int preset_first(int engine)
{
    int i;
    for (i = 0; i < NPRESETS; i++)
        if (PRESETS[i].engine == engine)
            return i;
    return -1;
}
