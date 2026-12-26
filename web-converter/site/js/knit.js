// SPDX-License-Identifier: MPL-2.0
// A Circuit Tracks synth patch (340 bytes) as MiniTraxFM's knit voice: tools/ct2mtx/knitmap.py in JavaScript, line for
// line, where each curve and choice is explained (test/parity.mjs compares the two). A value is the knob that gives the
// same hertz, seconds or decibels as were measured on a Circuit. What knit has no place for is in notes.
import { TP, FT, VM, LT, LD, CT, EF, ME, O2W, pyRound } from './consts.js';

// patch bytes
const POLY = 32, PORTA = 33, OSC1 = 36, OSC2 = 45;
const [MIX_O1, MIX_O2, MIX_RING, MIX_NOISE, PRE_FX, POST_FX] = [54, 55, 56, 57, 58, 59];
const [F_ROUTING, F_DRIVE, F_DRIVETYPE, F_TYPE, F_FREQ, F_TRACK, F_RES, F_QNORM, F_ENV2] = [60, 61, 62, 63, 64, 65, 66, 67, 68];
const ENV1 = 69, ENV2 = 74, ENV3 = 79, LFO1 = 84, LFO2 = 92, DIST_LEVEL = 100, CHORUS_LEVEL = 102, EQ = 105;
const DIST_TYPE = 116, DIST_COMP = 117, CHORUS = 118, MODM = 124, MACROS = 204, PATCH_LEN = 340;
const MACRO_DEST = [null, PORTA, POST_FX, 37, 38, 39, 40, 41, 42, 43, 46, 47, 48, 49, 50, 51, 52, MIX_O1, MIX_O2, MIX_RING,
  MIX_NOISE, F_FREQ, F_RES, F_DRIVE, F_TRACK, F_ENV2, 70, 71, 72, 73, 75, 76, 77, 78, 79, 80, 81, 82, 83,
  LFO1 + 5, LFO1 + 6, LFO1 + 2, LFO2 + 5, LFO2 + 6, LFO2 + 2, DIST_LEVEL, CHORUS_LEVEL, CHORUS + 1, CHORUS + 3, CHORUS + 4, CHORUS + 5];
const BYTE_RANGE = { [POST_FX]: [52, 82], [PRE_FX]: [52, 82], [LFO1 + 6]: [0, 35], [LFO2 + 6]: [0, 35] };

// the wavetables at their nine positions as knit's nearest wave (P: saw .. square .. pulse, T triangle, S sine), and dB
const WT = {
    14: [['S', 0, 1], ['S', 0, 1], ['S', 0, 1], ['S', 0, 1], ['S', 0, 1],
         ['S', 0, 1], ['S', 0, 1], ['S', 0, 1], ['S', 0, 1]],
    15: [['T', 0, 4], ['P', 75, -1], ['P', 90, -1], ['P', 96, -1], ['P', 102, -1],
         ['P', 108, -1], ['P', 117, -1], ['P', 123, -1], ['P', 0, -2]],
    16: [['P', 75, -5], ['P', 3, -2], ['P', 3, -1], ['P', 0, -1], ['P', 9, -2],
         ['P', 0, -1], ['P', 0, -2], ['P', 6, -3], ['P', 75, -6]],
    17: [['T', 0, 3], ['P', 6, 3], ['P', 3, 3], ['P', 0, 3], ['P', 0, 4],
         ['P', 0, 4], ['P', 0, 4], ['P', 0, 3], ['P', 0, 3]],
    18: [['P', 0, 0], ['P', 0, -2], ['P', 3, -2], ['P', 0, -2], ['P', 0, -3],
         ['P', 0, -5], ['P', 0, -2], ['P', 0, -4], ['P', 0, -2]],
    19: [['P', 0, -1], ['P', 0, -1], ['P', 0, -1], ['P', 0, -1], ['P', 0, -2],
         ['P', 0, -2], ['P', 0, -2], ['P', 0, -2], ['P', 0, -4]],
    20: [['P', 0, 0], ['P', 9, 0], ['P', 15, 0], ['P', 24, 0], ['P', 33, 0],
         ['P', 39, 0], ['P', 48, 0], ['P', 57, 0], ['P', 63, -1]],
    21: [['P', 3, -2], ['P', 3, -4], ['P', 69, -8], ['P', 0, -4], ['P', 3, -1],
         ['P', 102, -5], ['P', 66, -8], ['P', 0, -5], ['P', 9, -6]],
    22: [['P', 0, -3], ['P', 66, -4], ['P', 66, -10], ['P', 66, -12], ['P', 66, -14],
         ['P', 15, -6], ['P', 0, -5], ['P', 0, -7], ['P', 0, -7]],
    23: [['P', 12, 0], ['P', 6, -1], ['P', 69, -6], ['P', 24, -4], ['P', 9, -3],
         ['P', 3, -1], ['P', 3, -1], ['P', 6, 0], ['P', 6, 1]],
    24: [['P', 9, -6], ['P', 0, -3], ['P', 0, -3], ['P', 3, -5], ['P', 66, -10],
         ['P', 66, -11], ['P', 0, -4], ['P', 0, -6], ['P', 0, -6]],
    25: [['P', 108, -4], ['P', 3, -3], ['P', 0, -2], ['P', 9, -3], ['P', 3, -4],
         ['P', 0, -3], ['P', 6, -4], ['P', 0, -3], ['P', 0, -2]],
    26: [['P', 0, 0], ['P', 6, 0], ['P', 81, -7], ['P', 9, -3], ['P', 6, -3],
         ['P', 18, -4], ['P', 6, -3], ['P', 6, -2], ['P', 9, -1]],
    27: [['P', 72, -4], ['P', 36, -4], ['P', 3, 0], ['P', 66, -7], ['P', 81, -4],
         ['P', 0, -3], ['P', 0, -1], ['P', 0, 0], ['P', 0, 0]],
    28: [['P', 120, -5], ['P', 102, -2], ['P', 78, -9], ['P', 0, 0], ['P', 120, -5],
         ['P', 126, -3], ['P', 72, -3], ['P', 102, -5], ['P', 111, -13]],
    29: [['P', 63, -11], ['S', 0, -4], ['P', 102, -3], ['P', 66, -5], ['P', 102, -2],
         ['P', 3, -2], ['P', 96, -3], ['P', 15, -2], ['P', 0, -5]],
};

const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : pyRound(v));
/** a measured curve ([x, y] pairs) at x, its ends held */
export function interp(rows, x) {
  if (x <= rows[0][0]) return rows[0][1];
  for (let i = 1; i < rows.length; i++) {
    const [x0, y0] = rows[i - 1], [x1, y1] = rows[i];
    if (x <= x1) return y0 + (y1 - y0) * (x - x0) / (x1 - x0);
  }
  return rows[rows.length - 1][1];
}
const db = (g) => 20 * Math.log10(Math.max(g, 1e-6)), lin = (d) => 10 ** (d / 20);

export function patchName(p) {
  return [...p.subarray(0, 16)].map((c) => (c < 128 ? String.fromCharCode(c) : '\ufffd')).join('').replace(/^[\s\0]+|[\s]+$/g, '') || 'patch';
}

/** the patch as it sounds: its bytes with what the eight macro knobs add at their saved positions */
export function resolve(patch) {
  const p = patch.slice(0, PATCH_LEN), add = new Map();
  for (let k = 0; k < 8; k++) {
    const m = MACROS + 17 * k;
    for (let r = 0; r < 4; r++) {
      const [dest, start, end, depth] = p.subarray(m + 1 + 4 * r, m + 5 + 4 * r);
      if (!dest || depth === 64 || end <= start) continue;
      const at = dest < MACRO_DEST.length ? MACRO_DEST[dest] : MODM + 4 * (dest - MACRO_DEST.length) + 2;
      if (at < MACROS) add.set(at, (add.get(at) ?? 0) + Math.min(Math.max((p[m] - start) / (end - start), 0), 1) * (depth - 64) * 2);
    }
  }
  const out = p.slice();
  for (const [at, x] of add) out[at] = clamp(p[at] + x, ...(BYTE_RANGE[at] ?? [0, 127]));
  return out;
}

const logKnob = (x, lo, octaves) => clamp(Math.log2(Math.max(x, lo) / lo) / octaves * 127, 0, 127);
// the Circuit's synced rates (0..35) in beats a cycle
const SYNC_BEATS = [0, 1 / 8, 1 / 6, 3 / 16, 1 / 4, 1 / 3, 3 / 8, 1 / 2, 2 / 3, 3 / 4, 1, 4 / 3, 1.5, 2, 8 / 3, 3, 4, 16 / 3, 6, 8,
  32 / 3, 12, 16, 64 / 3, 24, 32, 128 / 3, 48, 64, 256 / 3, 96, 128, 512 / 3, 192, 256, 320];

// ---- the Circuit's curves, in units (knitmap.py says what each is)
const F0 = [[0, 12], [8, 21], [16, 41], [24, 64], [32, 100], [40, 164], [48, 258], [56, 416], [64, 659], [72, 1043],
      [80, 1652], [88, 2613], [96, 4137], [104, 6527], [112, 10310], [120, 16427], [127, 24000]];
const RES_Q1 = [[0, 0.74], [20, 1.05], [40, 1.52], [60, 2.59], [80, 4.9], [100, 15], [127, 35]];
const RES_Q2 = [[0, 0.74], [20, 1.03], [40, 1.5], [60, 2.59], [80, 4.4], [100, 5.2], [127, 5.9]];
const RES_DB = [[0, 0], [20, -0.8], [40, -1.3], [60, -2.3], [80, -3.0], [100, -4.1], [127, -5.7]];
const RES_HI_DB = [[1700, 0], [2600, -3.4], [4100, -3.2], [6500, -6.8], [10300, -7], [16400, -7.2]];
const QNORM_DB = [[0, 3.6], [32, 2.4], [64, 0], [96, -2.4], [127, -4.3]];
const DRIVE = [[[[0, 0], [32, 2], [64, 5], [127, 8.2]], [[0, 0], [32, 5], [64, 16], [127, 47]]],
         [[[0, 0], [32, 1.3], [64, 3.6], [127, 5.9]], [[0, 0], [32, 7], [64, 21], [127, 66]]],
         [[[0, 0], [32, 5], [64, 7.1], [127, 7.7]], [[0, 0], [32, 0], [64, 19], [127, 32]]],
         [[[0, 0], [32, -2.2], [64, -8.4], [127, -5.8]], [[0, 0], [32, 1], [64, 28], [127, 60]]],
         [[[0, 0], [32, -0.5], [64, -1.8], [127, -1.3]], [[0, 0], [32, 14], [64, 43], [127, 80]]],
         [[[0, 0], [32, -0.9], [64, -0.9], [127, -4.2]], [[0, 0], [32, 13], [64, 20], [127, 45]]],
         [[[0, 0], [64, -0.6], [96, -6], [127, -1.8]], [[0, 0], [127, 0]]]];
const DIST = [[[[0, 0], [32, 1.4], [64, 4.6], [96, 9], [127, 10.8]], [[0, 0], [32, 2], [64, 8], [96, 27], [127, 46]]],
        [[[0, 0], [32, 1.2], [64, 4.2], [96, 8.3], [127, 10]], [[0, 0], [32, 2], [64, 10], [96, 30], [127, 51]]],
        [[[0, 0], [32, 5], [64, 10.1], [96, 13.3], [127, 15.1]], [[0, 0], [96, 0], [127, 5]]],
        [[[0, 0], [32, -3.6], [64, -9], [96, 7.5], [127, 10.9]], [[0, 0], [32, 1], [64, 33], [96, 39], [127, 62]]],
        [[[0, 0], [32, -0.5], [64, -1.8], [127, -1.3]], [[0, 0], [32, 14], [64, 43], [127, 80]]],
        [[[0, 0], [32, -0.2], [64, 0.3], [96, 2.5], [127, 3.4]], [[0, 0], [32, 44], [127, 39]]],
        [[[0, 0], [96, -1.3], [127, -1.8]], [[0, 0], [127, 0]]]];
const DIST_COMP_DB = [[0, 10.9], [64, 4.8], [100, 0], [127, -7.2]];
const DRIVE_KNOB = [[0, 0], [1, 24], [2, 32], [6, 48], [19, 64], [32, 80], [39, 96], [44, 112], [46, 127]];
const LOG_F0 = F0.map(([v, f]) => [v, Math.log2(f)]);
const DRIVE_SHARP = 0.6;

const f0Oct = (v) => interp(LOG_F0, Math.min(Math.max(v, 0), 127));
const depthSteps = (a) => a + a ** 3 / 4300;
const depthSemis = (a) => a ** 3 / 2048 + a * 0.005;
const attackS = (v) => 0.208 * 10 ** ((v - 64) / 31.5);
const decayS = (v) => 0.445 * 10 ** ((v - 64) / 31.5);
const delayS = (v) => (v > 0 ? 0.148 * 10 ** ((v - 50) / 42.4) : 0);
const velCurve = (vel) => 0.015 + 0.985 * (vel / 127) ** 2;
const envVel = (sens, vel) => (sens >= 64 ? 1 - (sens - 64) / 63 * (1 - velCurve(vel))
  : Math.max(0.0075, 1 - (64 - sens) / 64 * velCurve(vel)));

/** the velocity to write for a note, so the voice's level moves as the (resolved) patch's own setting has it */
export function noteVelocity(p, vel) {
  const g = envVel(p[ENV1], vel);
  return clamp(127 * Math.sqrt(Math.max((g - 0.25) / 0.75, 0)), 1, 127);
}

function lfoHz(p, lfo, bpm) {
  const sync = p[lfo + 6];
  return sync > 0 && sync < SYNC_BEATS.length ? bpm / 60 / SYNC_BEATS[sync] : 3.39 * 2 ** ((p[lfo + 5] - 64) / 12);
}

// ---- and knit's
const timeKnob = (secs) => clamp(127 * Math.log2(Math.max(secs, 0.001) / 0.001) / 13.2877124, 0, 146);
const CUT_OCT = 8.64385619, CUT_KNOB = 127 / CUT_OCT, LOG_50 = Math.log2(50);
const cutKnob = (octaves) => (octaves - LOG_50) * CUT_KNOB;
const resKnob = (q) => clamp(127 * Math.log2(Math.max(q, 0.5) * 2) / 4.3, 0, 127);
const KNIT_SYNC = [8, 4, 2, 1, 0.5, 0.25, 0.125, 0.0625];
function lfoSpeed(hz, bpm) {
  const i = KNIT_SYNC.findIndex((b) => Math.abs(bpm / 60 / b / hz - 1) < 0.004);
  return i >= 0 ? i : clamp(8 + 119 * Math.log2(Math.max(hz, 0.1) / 0.1) / 8.22881869, 8, 127);
}
function unisonKnob(cents) {
  const x = (2 ** (cents / 1200) - 1) / 0.1102;
  return clamp(127 * (x < 0.02 ? x / 0.2 : x < 0.25 ? 0.1 + (x - 0.02) / 0.575 : 0.5 + (x - 0.25) / 1.5), 0, 127);
}

// ---- the parts
// the mod matrix' destinations
const [D_PITCH, D_P1, D_P2, D_VS1, D_VS2, D_PW1, D_PW2, D_L1, D_L2, D_NOISE, , , D_CUT, D_RES] = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13];

/** one of the Circuit's oscillators as knit can play it */
class Osc {
  constructor(p, at, level) {
    const [wave, , index, vsync, dens, ddet, semi, cents] = p.subarray(at, at + 8);
    this.vsync = vsync;
    this.level = level / 127;
    this.cents = cents - 64;
    this.semis = semi - 64;
    this.shape = 0;
    this.kind = 'P';
    if (wave === 0) this.kind = 'S';
    else if (wave === 1) this.kind = 'T';
    else if (wave >= 3 && wave <= 11) this.shape = clamp(63.5 * (wave - 2) / 10, 0, 63);
    else if (wave === 12) {
      const narrow = Math.max(Math.min(index, 127 - index) / 127, 0.02);
      this.shape = clamp(127 * (0.5 + (0.5 - Math.max(narrow, 0.1)) / 0.8), 64, 127);
      if (narrow < 0.1) this.level *= Math.sqrt(narrow * (1 - narrow) / 0.09);
    } else if (wave === 13) this.shape = 64;
    else if (wave >= 14) {
      const pos = Math.min(Math.trunc(index / 127 * 8 + 0.5), 8), [kind, shape, gain] = WT[Math.min(wave, 29)][pos];
      this.kind = kind; this.shape = shape;
      this.level *= lin(gain);
      if (wave === 14) this.pitchUp(12 * Math.log2(pos + 1));
    }
    if (this.vsync < 3 || this.vsync % 16 === 0) this.unsync();
    const spread = ddet / 127 * 45;
    this.voices = 1; this.spread = 0;
    if (dens && spread > 0.5) {
      if (dens >= 48) { this.voices = 3; this.spread = spread; }
    } else if (dens) this.level *= 1 - 0.32 * dens / 127;
  }
  unsync() {
    this.pitchUp(12 * Math.log2(1 + pyRound(this.vsync / 16)));
    this.vsync = 0;
  }
  pitchUp(semis) {
    const whole = pyRound(semis);
    this.semis += whole;
    this.cents += (semis - whole) * 100;
  }
  get smooth() { return this.kind !== 'P'; }
}

/** the two oscillators and the noise into v: { top: the level it all wants, semis: left for the notes, bIs, aIs: which
 *  of the Circuit's oscillators each is, 0 none } */
function oscillators(p, v, notes) {
  const o1 = new Osc(p, OSC1, p[MIX_O1]), o2 = new Osc(p, OSC2, p[MIX_O2]), noise = p[MIX_NOISE] / 127;
  let [x, y] = o1.level >= o2.level ? [o1, o2] : [o2, o1], sub = null, a, b, synced;
  if (y.level < 0.01) y = null;
  if (y && (x.vsync || y.vsync)) {
    const [s, o] = x.vsync ? [x, y] : [y, x], ratio = 1 + s.vsync / 16;
    synced = s;
    if (o.kind === 'S' && !o.vsync && o.semis === s.semis - 12) sub = o;
    else if (o.vsync || o.smooth || o.semis !== s.semis) {
      if (s === x && (o.level < 0.25 * s.level || Math.abs(ratio - pyRound(ratio)) > 0.2)) {
        y = null;
        notes.push('the other oscillator left out (virtual sync)');
      } else {
        s.unsync();
        o.unsync();
        notes.push('virtual sync left out');
      }
    } else [x, y] = [s, o];
  }
  if (sub) [a, b] = [null, synced];
  else if (x.vsync) [a, b] = [y, x];
  else if (!y) [a, b] = x.smooth ? [null, x] : [x, null];
  else if (x.smooth && y.smooth) {
    const s = x.kind === 'S' && (y.kind !== 'S' || x.semis <= y.semis) ? x : y.kind === 'S' ? y : x;
    [a, b, sub] = [null, s === x ? y : x, s];
  } else if (x.smooth || y.smooth) [a, b] = x.smooth ? [y, x] : [x, y];
  else {
    [a, b] = y.voices > x.voices || (y.voices === x.voices && y.semis % 12 === 0 && x.semis % 12 !== 0) ? [y, x] : [x, y];
    if (b.voices > 1) b.cents += b.spread * 0.35;
  }
  let moved = false;
  for (let at = MODM; at < MODM + 80; at += 4) if (p[at + 2] !== 64 && [D_P1, D_P2, D_PW1, D_PW2].includes(p[at + 3])) moved = true;
  const step = a && b && a.voices === 1 && !b.vsync && a.semis === b.semis && a.cents === b.cents && !moved;
  if (step && a.kind === b.kind && a.shape === b.shape) {
    a.level = Math.hypot(a.level, b.level);
    b = null;
  }
  const base = a ?? b, baseSemis = sub ? sub.semis + 12 : base.semis, ref = sub ? 0 : base.cents;
  const levels = [a?.level ?? 0, b?.level ?? 0, sub?.level ?? 0, noise * 0.92 / 0.5];
  let top = Math.max(...levels, 1e-3);
  const [la, lb, ls, ln] = levels.map((l) => l / top);
  v.set(TP.E1, a ? a.shape : 0);
  v.set(TP.E3, a ? a.voices : 1);
  v.set(TP.E2, a && a.voices > 1 ? unisonKnob(a.spread) : 0);
  v.set(TP.E4, 0);
  v.set(TP.K1CUT, clamp(127 * (1 - la), 0, 127));
  v.set(TP.X2, clamp(127 * lb, 0, 127));
  v.set(TP.X3, clamp(127 * ls, 0, 127));
  v.set(TP.X4, clamp(127 * ln, 0, 127));
  v.set(TP.KSUB, 0);
  v.set(TP.KSYNC, 0);
  v.set(TP.X1, 64); v.set(TP.O2FINE, 64);
  v.set(TP.O2WAVE, O2W.SAME); v.set(TP.O2SHAPE, 0);
  if (b) {
    let up = (b.semis - baseSemis) + (b.cents - ref) / 100 - v.get(TP.E2) / 127 * 0.2;
    if (b.vsync) {
      v.set(TP.KSYNC, 1);
      up += 12 * Math.log2(1 + b.vsync / 16);
    }
    while (up > 24.6) up -= 12;
    while (up < -24.6) up += 12;
    const whole = Math.min(Math.max(pyRound(up), -24), 24);
    v.set(TP.X1, 64 + whole); v.set(TP.O2FINE, clamp(64 + (up - whole) * 100, 14, 114));
    if (step && p[POLY] < 2) {
      v.set(TP.KSYNC, 1);
      if (b.kind === 'S') { b.kind = 'T'; top *= 1.2; } else if (b.kind === 'P') top *= 0.75;
    }
    v.set(TP.O2WAVE, b.kind === 'T' ? O2W.TRI : b.kind === 'S' ? O2W.SINE : O2W.SAW);
    v.set(TP.O2SHAPE, b.smooth ? 0 : b.shape);
  }
  const octv = Math.min(Math.max(Math.floor(baseSemis / 12 + 0.5), -2), 2);
  v.set(TP.OCT, 2 + octv);
  if (p[MIX_RING] > 8) notes.push('ring modulation left out');
  const which = (o) => (!o ? 0 : o === o1 ? 1 : 2);
  return { top, semis: baseSemis - 12 * octv, bIs: which(b), aIs: which(a) };
}

/** the filter's drive and the distortion as slot 1's drive; returns what they add to the level, dB */
function drive(p, v, notes, cutTop, sharp) {
  const fd = p[F_DRIVE], fk = Math.min(p[F_DRIVETYPE], 6), dd = p[DIST_LEVEL], dk = Math.min(p[DIST_TYPE], 6);
  let gain = fd ? interp(DRIVE[fk][0], fd) : 0;
  if (dd) gain += interp(DIST[dk][0], dd) + interp(DIST_COMP_DB, p[DIST_COMP]) * Math.min(1, dd / 96);
  const hot = lin(p[PRE_FX] - 64) * Math.max(p[MIX_O1], p[MIX_O2]) / 127;
  let thdF = fd ? interp(DRIVE[fk][1], fd) * Math.min(hot ** 2, 2) : 0, thdD = dd ? interp(DIST[dk][1], dd) * Math.min(hot ** 2, 2) : 0;
  if (Math.min(p[F_TYPE], 5) >= 2) thdF = 0;
  if (sharp) {
    thdF *= fk < 5 ? DRIVE_SHARP : 0.2;
    thdD *= Math.min(0.3 + thdD / 40, 1);
  }
  const thd = Math.max(thdF, thdD) + 0.5 * Math.min(thdF, thdD);
  v.set(TP.CTYPE, CT.OFF);
  if (thd >= 1) {
    const reducer = thdD > thdF && dk >= 5;
    v.set(TP.CTYPE, reducer ? EF.CRUSH : CT.DRIVE);
    v.set(TP.CAMT, reducer ? clamp(0.6 * dd, 0, 127) : clamp(interp(DRIVE_KNOB, thd), 0, 127));
    v.set(TP.CTONE, reducer ? 127 : logKnob(thdF > thdD ? 2 ** (cutTop + 0.5) : 20000, 400, 5.64385619));
    v.set(TP.CMIX, 127);
    if (reducer) notes.push('bit / rate reducer approximated');
  }
  return gain;
}

/** the patch's chorus or phaser as the track's second effect slot */
function chorus(p, bpm) {
  const level = p[CHORUS_LEVEL], [kind, rate, sync, feedback, depth, delay] = p.subarray(CHORUS, CHORUS + 6);
  if (!level) return [];
  const synced = sync > 0 && sync < SYNC_BEATS.length ? bpm / 60 / SYNC_BEATS[sync] : 0, fb = Math.min(Math.abs(feedback - 64) / 64, 1);
  const wet = chorusWet(p), mix = clamp(127 * wet / (1 + wet), 0, 127);
  if (kind === 1) {
    const swing = depth ? (0.1365 * depth + 1.2) / 2 : 0.3;          // (ms each way)
    return [[TP.S2TYPE, EF.CHORUS], [TP.S2K1, logKnob(synced || 0.000317 * rate * rate, 0.05, 6.9)],
      [TP.S2K2, clamp((swing - 0.3) / 7.7 * 127, 0, 127)], [TP.S2K3, clamp(fb * 0.85 / 0.7 * 127, 0, 127)],
      [TP.S2MIX, mix], [TP.S2X1, 127]];
  }
  return [[TP.S2TYPE, EF.PHASER], [TP.S2K1, logKnob((300 + (0.003 + delay / 127 * 0.027) * 30000) * 1.5, 100, 5.64)],
    [TP.S2K2, clamp((100 + depth / 127 * 500) / 1200 / 3 * 127, 0, 127)], [TP.S2K3, logKnob(synced || 0.0003177 * rate * rate, 0.03, 8.06)],
    [TP.S2MIX, mix], [TP.S2X1, clamp(fb * 127, 0, 127)]];
}
const chorusWet = (p) => (p[CHORUS] === 1 ? (p[CHORUS_LEVEL] / 127) ** 0.82 : 0.9 * p[CHORUS_LEVEL] / 127);
/** what the level takes for it: the Circuit adds the wet to the dry, a slot crossfades them */
const chorusGain = (p) => Math.sqrt(1 + chorusWet(p) ** 2);

const SRC_LFO = { 6: [LFO1, 1], 7: [LFO1, 0], 8: [LFO2, 1], 9: [LFO2, 0] };     // (1: the + source, 0 .. 1; else -0.5 .. 0.5)
const SRC_ENV = { 10: ENV1, 11: ENV2, 12: ENV3 };

/** the mod matrix: what stands still by destination, the LFOs' routes, the envelopes' */
function routes(p, vel) {
  const still = new Map(), lfos = [], envs = [];
  for (let k = 0; k < 20; k++) {
    const [s1, s2, depth, dst] = p.subarray(MODM + 4 * k, MODM + 4 * k + 4), a = depth - 64;
    if (!a) continue;
    let share = 1;
    const moving = [];
    for (const s of [s1, s2]) {
      if (s === 4) share *= (vel / 127) ** 2;
      else if (s === 5) share *= 0;
      else if (SRC_LFO[s] || SRC_ENV[s]) moving.push(s);
    }
    if (!share) continue;
    const lf = moving.filter((s) => SRC_LFO[s]);
    if (lf.length) lfos.push([lf[0], a, share, dst]);
    else if (moving.length) envs.push([moving[moving.length - 1], a, share, dst]);
    else { if (!still.has(dst)) still.set(dst, []); still.get(dst).push([a, share]); }
  }
  return { still, lfos, envs };
}

/** a mod envelope's attack, decay, sustain and release from one of the Circuit's three */
function envKnobs(p, env) {
  const [a, d, s, r] = p.subarray(env + 1, env + 5), sus = env === ENV1 ? (s / 127) ** 2 : s / 127;
  return [timeKnob(attackS(a)), timeKnob(decayS(d)), clamp(127 * sus, 0, 127), timeKnob(decayS(r))];
}

// TP_VOLUME of a full oscillator, everything else neutral
const LEVEL = 67;

/** { params: parameter -> value for a knit track, notes: what did not carry over, gain: what its fader takes on top }.
 *  vel: the velocity its notes mostly have */
export function toKnit(patch, bpm = 120, vel = 100) {
  let p = resolve(patch);
  const notes = [], v = new Map([[TP.ENGINE, 0]]), { still, lfos, envs } = routes(p, vel);
  const atRest = (dst, law = (a) => a) => (still.get(dst) ?? []).reduce((n, [a, share]) => n + law(a) * share, 0);
  if ([D_L1, D_L2, D_NOISE, D_RES].some((d) => still.has(d))) {
    const q = p.slice();
    for (const [d, at] of [[D_L1, MIX_O1], [D_L2, MIX_O2], [D_NOISE, MIX_NOISE], [D_RES, F_RES]]) q[at] = clamp(q[at] + atRest(d) * 2, 0, 127);
    p = q;
  }
  const osc = oscillators(p, v, notes), { top, bIs, aIs } = osc;
  const semis = osc.semis + (atRest(D_PITCH, depthSemis) + atRest(aIs !== 2 ? D_P1 : D_P2, depthSemis));

  // the filter: where it rests, and how far its envelope takes it
  const kind = Math.min(p[F_TYPE], 5), two = kind === 1 || kind === 3 || kind === 5;
  const freq = p[F_FREQ] + atRest(D_CUT, depthSteps), rest = f0Oct(freq);
  const amount = depthSteps(p[F_ENV2] - 64) * envVel(p[ENV2], vel);
  let reach = f0Oct(freq + amount) - rest;
  const cutTop = Math.max(rest, rest + reach * (p[ENV2 + 1] < 100 ? 1 : 0.8));
  v.set(TP.FTYPE, [FT.LP12, FT.LP24, FT.BP12, FT.BP12, FT.HP12, FT.HP12][kind]);
  v.set(TP.CUT, clamp(cutKnob(rest), 0, 127));
  v.set(TP.KTRK, clamp(p[F_TRACK], 0, 127));
  if (p[F_ROUTING] === 2) {
    v.set(TP.CUT, 127); v.set(TP.FTYPE, FT.LP12); reach = 0;
    notes.push('oscillators past the filter: the filter open');
  }
  const hi = interp(RES_HI_DB, 2 ** f0Oct(p[F_FREQ])) * (kind >= 4 ? 0.4 : kind >= 2 ? 0.3 : 1);
  let q = interp((two ? RES_Q2 : RES_Q1).map(([r, x]) => [r, Math.log(x)]), p[F_RES]);
  q = 0.74 + (Math.exp(q) - 0.74) * lin(interp(QNORM_DB, p[F_QNORM]) + hi);
  if (kind === 1) q = q * q / 0.7071;
  else if (two) q *= 1.55;
  v.set(TP.RES, resKnob(q));
  if (kind === 3) v.set(TP.HPF, logKnob(2 ** rest * 0.35, 20, 6.64));
  if (kind === 5 && reach === 0 && 2 ** rest > 40) v.set(TP.HPF, logKnob(2 ** rest * 0.8, 20, 6.64));
  const w = noteVelocity(p, vel) / 127, under = reach > 0 ? Math.max(LOG_50 - rest, 0) : 0;
  const want = reach > 0 ? reach - Math.min(under, reach) : reach;
  v.set(TP.FENV, clamp(64 + want * 64 / 6 / (0.5 + 0.5 * w), 0, 127));
  const more = want - (v.get(TP.FENV) - 64) * 6 / 64 * (0.5 + 0.5 * w);       // past what it reaches: a mod envelope

  // envelopes
  let [a, d, s, r] = p.subarray(ENV1 + 1, ENV1 + 5);
  v.set(TP.A, timeKnob(attackS(a))); v.set(TP.D, timeKnob(decayS(d))); v.set(TP.R, timeKnob(decayS(r)));
  v.set(TP.S, clamp(127 * (s / 127) ** 2, 0, 127));
  [a, d, s, r] = p.subarray(ENV2 + 1, ENV2 + 5);
  v.set(TP.FA, timeKnob(attackS(a))); v.set(TP.FD, timeKnob(decayS(d))); v.set(TP.FS, clamp(s, 0, 127)); v.set(TP.FR, timeKnob(decayS(r)));
  v.set(TP.VMODE, { 0: VM.MONO, 1: VM.LEGATO }[p[POLY]] ?? VM.POLY);
  const glide = p[PORTA] && p[POLY] < 2 ? 185 * 2 ** ((p[PORTA] - 100) / 11.7) / 2.3 : 0;
  v.set(TP.PORTA, clamp(Math.sqrt(glide * 8), 0, 127));

  let gain = drive(p, v, notes, cutTop, v.get(TP.K1CUT) < 64 || (v.get(TP.O2WAVE) < O2W.TRI && v.get(TP.X2) > 64));
  for (const [k, x] of chorus(p, bpm)) v.set(k, x);
  mods(p, v, notes, bpm, { lfos, envs, semis, more, aIs, bIs, freq });

  // the level: a full oscillator at LEVEL, 0 dB
  gain += db(top) + (p[PRE_FX] - 64) + (Math.min(p[POST_FX], 76) - 64) + interp(RES_DB, p[F_RES]);
  gain -= db(1 - 0.6 * v.get(TP.RES) / 127);
  if (kind === 2 || kind === 3) {
    gain += kind === 2 ? -3 : -6;
    gain += db(q / 0.74) * 0.8;
  }
  gain += db(chorusGain(resolve(p)));
  v.set(TP.VOLUME, clamp(LEVEL * lin(gain) ** 0.5, 1, 127));
  const eq = ['bass', 'mid', 'treble'].flatMap((n, i) => (Math.abs(p[EQ + 2 * i + 1] - 64) > 12 ? [`${n} ${p[EQ + 2 * i + 1] > 64 ? '+' : '-'}`] : []));
  if (eq.length) notes.push(`EQ left out (${eq.join(', ')})`);
  return { params: v, notes, gain: lin(gain) / (v.get(TP.VOLUME) / LEVEL) ** 2 };
}

/** knit's LFO and its two mod envelopes: what the patch needs most */
function mods(p, v, notes, bpm, { lfos, envs, semis, more, aIs, bIs, freq }) {
  const pitchOf = (is) => (is === 1 ? D_P1 : D_P2);
  const both = (dst) => dst === D_PITCH || dst === pitchOf(aIs || bIs);
  const bPitch = bIs && aIs ? pitchOf(bIs) : -1;
  const pw = { [D_PW1]: 1, [D_PW2]: 2 };
  const widthOf = (dst) => (pw[dst] ? (pw[dst] === aIs && v.get(TP.E1) >= 64 ? 'a' : pw[dst] === bIs && v.get(TP.O2SHAPE) >= 64 ? 'b' : '') : '');
  const cutOct = (depth, share) => f0Oct(freq + depthSteps(depth) * share) - f0Oct(freq);
  let want = [];                                         // [strength, target, amount -1 .. 1, times]
  if (Math.abs(more) > 0.2) want.push([99, ME.CUT, more / CUT_OCT, envKnobs(p, ENV2)]);
  if (Math.abs(semis) > 0.02) want.push([90, ME.PITCH, semis / 12, [0, 0, 127, 146]]);
  for (const [src, depth, share, dst] of envs) {
    const env = SRC_ENV[src], t = envKnobs(p, env);
    if (env === ENV3 && delayS(p[ENV3]) > 0.05) notes.push("envelope 3's delay left out");
    if (both(dst)) {
      const x = depthSemis(depth) * share;
      want.push([Math.abs(x) * 3, ME.PITCH, x / 12, t]);
    } else if (dst === bPitch) {
      const x = depthSemis(depth) * share;
      if (Math.abs(x) >= 1) want.push([Math.abs(x) * 2, ME.INTERVAL, x / 48, t]);
    } else if (dst === D_CUT) {
      const x = cutOct(depth, share);
      want.push([Math.abs(x) * 3, ME.CUT, x / CUT_OCT, t]);
    } else if ((dst === D_VS1 || dst === D_VS2) && v.get(TP.KSYNC) && (dst === D_VS1) === (bIs === 1)) {
      const x = 12 * Math.log2(Math.max(1 + depth * share / 8, 0.25));
      want.push([Math.abs(x), ME.INTERVAL, x / 48, t]);
    } else if (widthOf(dst)) {
      const x = depth * share / 64;
      want.push([Math.abs(x) * 4, pw[dst] === aIs ? ME.WAVE : ME.O2SHAPE, x, t]);
    } else if ((dst === D_L1 || dst === D_L2) && (dst === D_L1) === (bIs === 1) && bIs) {
      want.push([Math.abs(depth) * share / 16, ME.OSC2, depth * share / 64 * v.get(TP.X2) / 127, t]);
    } else if (dst === D_NOISE) want.push([Math.abs(depth) * share / 16, ME.NOISE, depth * share / 64, t]);
    else if (dst === D_RES) want.push([Math.abs(depth) * share / 16, ME.RES, depth * share / 64, t]);
  }
  want = want.filter((x) => x[0] >= 0.25).sort((x, y) => y[0] - x[0]);
  want.slice(0, 2).forEach(([, target, amount, t], i) => {
    const at = TP.ME0 + i * ME.N;
    [ME.TGT, ME.A, ME.D, ME.S, ME.R].forEach((f, k) => v.set(at + f, [target, ...t][k]));
    v.set(at + ME.AMT, clamp(64 + 63 * amount, 0, 127));
  });
  let left = Math.max(want.length - 2, 0);

  v.set(TP.LTYPE, LT.OFF);
  let best = null;
  for (const [src, depth, share, dst] of lfos) {
    const [lfo, up] = SRC_LFO[src], half = 0.5 * share;  // (either way about its middle)
    let c;
    if (both(dst)) c = [Math.abs(depthSemis(depth)) * half * 6, 'pitch', depthSemis(depth) * half];
    else if (dst === bPitch) { const x = depthSemis(depth) * half; c = [Math.abs(x) * 5, 'pitch2', x]; }
    else if (dst === D_CUT) {
      const x = up ? cutOct(depth, share) / 2 : (cutOct(depth, half) - cutOct(-depth, half)) / 2;
      c = [Math.abs(x) * 3, 'cut', x];
    } else if (widthOf(dst)) { const x = depth * half / 64; c = [Math.abs(x) * 6, pw[dst] === aIs ? 'wave' : 'shape2', x]; }
    else if (dst === D_L1 || dst === D_L2) { const x = depth * share / 64; c = [Math.abs(x) * 2, 'level', x]; }
    else { left++; continue; }
    if (c[0] >= 0.1) {
      if (best) left++;
      if (!best || c[0] > best[0]) best = [...c, lfo];
    }
  }
  if (best) {
    const [, what, x, lfo] = best, wave = p[lfo], fade = delayS(p[lfo + 3]);
    v.set(TP.LSPEED, lfoSpeed(lfoHz(p, lfo, bpm), bpm));
    const fadeIn = fade > 0.05 && !(p[lfo + 7] >> 4 & 1) ? clamp(64 - fade * 64 / 3, 0, 64) : 64;
    if (wave > 3) notes.push(`LFO wave ${wave} as random steps`);
    if (what === 'level' || (what === 'pitch' && Math.abs(x) <= 1 && wave <= 3)) {
      v.set(TP.LTYPE, LT.WOBBLE); v.set(TP.LX, fadeIn);
      v.set(TP.LX2, { 0: 0, 1: 0, 2: 1, 3: 3 }[wave] ?? 0);
      v.set(TP.LAMT, what === 'pitch' ? clamp(64 + 63 * x, 0, 127) : 64);
      v.set(TP.LDEST, what === 'level' ? clamp(64 + 63 * Math.min(Math.abs(x), 1), 0, 127) : 64);
    } else {
      const [dest, ctl, full] = { pitch: [LD.AMP, 1, 12], cut: [LD.FILTER, 0, CUT_OCT], wave: [LD.SYNTH, 0, 1],
        pitch2: [LD.SYNTH, 8, 1], shape2: [LD.SYNTH, 9, 1] }[what];
      v.set(TP.LTYPE, LT.WAVE);
      v.set(TP.LAMT, clamp(64 + 63 * x / full, 0, 127));
      v.set(TP.LDEST, dest + (p[lfo + 7] & 2 ? 0 : LD.FREE));
      v.set(TP.LX, ctl);
      v.set(TP.LX2, { 0: 1, 1: 1, 2: 3, 3: 0 }[wave] ?? 4);
    }
  }
  if (left) notes.push(`${left} weaker modulation route${left > 1 ? 's' : ''} left out`);
}
