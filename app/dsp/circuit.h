/* SPDX-License-Identifier: MPL-2.0 */
/* The engine "circuit": a Circuit Tracks synth patch played as it is. The voice is TracksDECK's (RosettaGM,
 * novation/circuit/js/pw/engine.js, fitted to recordings of the hardware; its architecture adapted from
 * circuit-tracks-tools by Namir Sayed-Ahmad Baraza, MIT), its track's distortion, chorus or phaser and EQ too.
 *
 * A track's patch lives in its own parameters: circuit_par says where each byte is kept (the filter's, the envelopes'
 * and the macro knobs' positions are the track's own knobs, the rest lies where a kit keeps its keys). The main loop
 * makes a patch ready (circuit_make: oscillator cycles, curves, coefficients) into a spare set; the render takes it at
 * a stretch's start (circuit_prepare). synth.c holds the voices' notes, their stealing and the track's bus. */
#pragma once
#include <stdint.h>

#define CT_NTRK 4                     /* the tracks that may play it: the first four (Synth 1, Synth 2, MIDI 1, MIDI 2) */
#define CT_STEP_N 32                  /* control step, samples (half a chunk) */
#define CT_PATCH 340                  /* a patch, bytes */
#define CT_MACRO(k) (204 + 17 * (k))  /* macro knob k's position; then its four rows of destination, start, end, depth */
#define CT_CHORUS_NB 2                /* the chorus's memory: blocks of the effects' pool (efx.h EFX_INS_N) */

/* where patch byte b is kept: a TP_* index; -1: not kept (its name, what the synth has no use for) */
int circuit_par(int b);
/* the patch as a track's parameters have it; lock: its locks (synth.c, LOCK_NONE none), 0 without */
void circuit_patch(uint8_t *patch, const uint8_t *par, const uint8_t *lock);
/* a plain patch's byte b (a new sound's) */
int circuit_default(int b);

/* for the pages: an LFO's wave (0..37) at a phase in cycles; its rate in beats (1..35) */
float circuit_lfo(int w, float ph);
float circuit_sync_beats(int v);

/* main loop: track trk's patch as its parameters have it now, at the song's tempo. Makes what changed, a part a call;
 * 1 while there is more to make */
int circuit_make(int trk, const uint8_t *patch, float bpm);
/* the render, before a stretch of n frames: new sets taken, the free LFOs moved on */
void circuit_prepare(uint32_t n);

typedef struct {                      /* what a track adds to a voice's step */
    float cents, cut;                 /* pitch; cutoff, in the knob's steps */
    float gain;                       /* (ramped) */
    uint8_t rel, choke;               /* let go; its release a few ms */
} circuit_ctl_t;
#ifdef PLAT_HOST
int circuit_gliding(int vi);                       /* (glidingT) voice vi is still on its way to its note */
#endif
void circuit_start(int vi, int trk, int note, int vel, float from);   /* from: glide from this pitch (below 0: none) */
/* a control step of n frames begins: the voice's level now (its amp envelope), below 0 once it has ended */
float circuit_step(int vi, float pitch, const circuit_ctl_t *c, int n);
/* m of its frames into out (added); returns their peak */
float circuit_run(int vi, float *out, int m);

int circuit_chorus(int trk);          /* 1: the track's patch has a chorus (it needs CT_CHORUS_NB blocks) */
void circuit_memory(int trk, int16_t *mem);   /* its blocks (cleared here), 0 none: the chorus passes dry */
void circuit_fx(int trk, float *l, float *r, uint32_t n);   /* the track's sum (l + r, a mono sound) through its effects */
