// SPDX-License-Identifier: MPL-2.0
// The Circuit's reverb and delay as MiniTraxFM's: tools/ct2mtx/fxmap.py in JavaScript, which says where each curve was
// measured (test/fx.mjs compares the two).
import { pyRound } from './consts.js';

/** a measured curve ([x, y] pairs) at x, its ends held */
function interp(rows, x) {
  if (x <= rows[0][0]) return rows[0][1];
  for (let i = 1; i < rows.length; i++) {
    const [x0, y0] = rows[i - 1], [x1, y1] = rows[i];
    if (x <= x1) return y0 + (y1 - y0) * (x - x0) / (x1 - x0);
  }
  return rows[rows.length - 1][1];
}

const RT60 = [0.25, 0.69, 0.91, 1.41, 1.29, 1.96];       // seconds at decay 64, by type
const RT60_BY_DECAY = [[0, 0.12], [32, 0.25], [64, 1], [96, 1.67], [127, 3.67]].map(([x, y]) => [x, Math.log(y)]);
const SIZE = [0, 20, 40, 64, 80, 110];
const SEND_BY_TYPE = [1.9, 2.3, 0.86, 0.86, 0.86, 0.86];   // a send's gain, by the reverb's type
const LUSH_T = [[0, 0.56], [45, 0.9], [64, 1.4], [100, 3.7], [127, 7.2]].map(([k, s]) => [Math.log(s), k]);
const SYNC_BEATS = [0, 1 / 12, 1 / 8, 1 / 6, 1 / 4, 1 / 3, 3 / 8, 1 / 2, 2 / 3, 3 / 4, 1, 4 / 3, 3 / 2, 2, 8 / 3, 3, 4, 16 / 3, 6, 8];
const DELAY_MAX = 0.68, FREE_STEP = 0.0053;              // seconds
const FEEDBACK = [[0, 0], [64, 0.5], [100, 0.79], [127, 0.995]];
const DL_DIV = [0.5, 2 / 3, 0.75, 1, 4 / 3, 1.5, 2, 8 / 3, 3, 4, 6];   // sixteenths, the delay's times
const knob = (v) => Math.max(0, Math.min(127, pyRound(v)));

/** [size, decay, damp] of the lush S reverb */
export function reverb(type, decay, damping) {
  const t = Math.max(0, Math.min(5, type)), secs = RT60[t] * Math.exp(interp(RT60_BY_DECAY, decay));
  return [SIZE[t], knob(interp(LUSH_T, Math.log(secs))), knob(damping * 0.5)];
}

/** entry i of a project's reverb sends as a track's or key's, to come back as loud as on the Circuit (whose Damping at 0
 *  leaves no reverb at all) */
export function reverbSend(fx, i) {
  if (fx.fxBypass || !fx.reverbDamping) return 0;
  return knob(fx.reverbSends[i] * SEND_BY_TYPE[Math.max(0, Math.min(5, fx.reverbType))]);
}

// the side chain: its hold in seconds from the hit, the time constant of its return
const SIDE_HOLD = [[0, 0.015], [50, 0.025], [110, 0.35], [127, 0.6]].map(([k, s]) => [k, Math.log(s)]);
const SIDE_TAU = [[0, 0.004], [20, 0.008], [70, 0.044], [120, 0.5], [127, 0.6]].map(([k, s]) => [k, Math.log(s)]);
const envKnob = (secs) => knob(127 * Math.log2(Math.max(1, secs * 1000)) / 13.2877124);

/** a synth's side chain as its track's LFO on "duck": [amount, hold, decay], null when it is off */
export function sideChain({ source, hold, decay, depth }) {
  if (source > 3 || depth <= 0) return null;
  return [knob(0.991 * depth), envKnob(Math.exp(interp(SIDE_HOLD, hold))), envKnob(6.9 * Math.exp(interp(SIDE_TAU, decay)))];
}

/** [time, repeats, fine, ping width] of the delay */
export function delay(time, sync, feedback, width, bpm) {
  const secs = Math.min(DELAY_MAX, sync ? (SYNC_BEATS[sync] ?? SYNC_BEATS[1]) * 60 / bpm : time * FREE_STEP);
  const six = secs * bpm / 15, off = (i) => Math.abs(Math.log(Math.max(six, 0.01) / DL_DIV[i]));
  let d = 0;                                             // the division nearest, fine for the rest
  for (let i = 1; i < DL_DIV.length; i++) if (off(i) < off(d)) d = i;
  let fine = knob(64 + (six / DL_DIV[d] - 1) * 256);
  if (Math.abs(fine - 64) < 2) fine = 64;
  const fb = interp(FEEDBACK, feedback);
  const repeats = fb < 0.01 ? 0 : Math.min(126, knob(56 + 14 * Math.log2(-9.966 / Math.log2(fb) / 7.95)));
  return [d <= 0 ? 6 : d >= 10 ? 124 : d === 9 ? 118 : 13 * d + 6, repeats, fine, knob(width)];
}
