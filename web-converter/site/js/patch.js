// SPDX-License-Identifier: MPL-2.0
// A Circuit Tracks synth patch (340 bytes) for MiniTraxFM's engine "circuit", which plays the Circuit's own patches: its
// bytes go into the track's parameters as they are. tools/ct2mtx/circuitpatch.py in JavaScript (test/parity.mjs compares
// the two).
import { TP, VM, EG_CIRCUIT } from './consts.js';

const PATCH_LEN = 340, VOLUME = 100;     // (VOLUME: the track's own volume knob, which the engine is levelled at)
// the patch bytes with a parameter of their own ...
const AT = new Map([[32, TP.VMODE], [33, TP.PORTA], [63, TP.FTYPE], [64, TP.CUT], [65, TP.KTRK], [66, TP.RES], [68, TP.FENV], [70, TP.A],
  [71, TP.D], [72, TP.S], [73, TP.R], [75, TP.FA], [76, TP.FD], [77, TP.FS], [78, TP.FR]]);
for (let k = 0; k < 8; k++) AT.set(204 + 17 * k, k < 4 ? TP.E1 + k : TP.X1 + k - 4);   // (the macro knobs' positions)
// ... and the rest [first, how many], where a kit has its keys, then in the drums' filter envelopes
const KEPT = [[34, 1], [36, 8], [45, 8], [54, 9], [67, 1], [69, 1], [74, 1], [79, 22], [102, 1], [105, 6], [116, 88],
  ...Array.from({ length: 8 }, (_, k) => [205 + 17 * k, 16])].flatMap(([first, n]) => Array.from({ length: n }, (_, i) => first + i));
const KEYS = TP.O2FINE - TP.DRUM0;
KEPT.forEach((b, i) => AT.set(b, i < KEYS ? TP.DRUM0 + i : TP.DFE0 + i - KEYS));

/** [parameter, value] pairs that make a track play the patch, the engine first */
export function patchParams(patch) {
  const mode = { 0: VM.MONO, 1: VM.LEGATO }[patch[32]] ?? VM.POLY;
  const out = [[TP.ENGINE, EG_CIRCUIT], [TP.VOLUME, VOLUME], [TP.OCT, 2],
    [TP.LTYPE, 0], [TP.CTYPE, 0], [TP.S2TYPE, 0], [TP.ME0, 0], [TP.ME1, 0]];     // (off: what a new project's sound may have on)
  for (let b = 32; b < PATCH_LEN; b++) if (AT.has(b)) out.push([AT.get(b), b === 32 ? mode : patch[b] & 127]);
  return out;
}

export function patchName(p) {
  return [...p.subarray(0, 16)].map((c) => (c < 128 ? String.fromCharCode(c) : '\ufffd')).join('').replace(/^[\s\0]+|[\s]+$/g, '') || 'patch';
}
