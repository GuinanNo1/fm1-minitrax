// SPDX-License-Identifier: MPL-2.0
// A Circuit Tracks synth patch (340 bytes) as MiniTraxFM's knit voice: tools/ct2mtx/knitmap.py in JavaScript, line for
// line (test/parity.mjs compares the two). The nearest knit sound, not the same one: what has no place is in notes.
import { TP, FT, VM, LT, LD, CT, pyRound } from './consts.js';

const OSC1 = 36, OSC2 = 45, MODM = 124;
const SAWS = new Set([2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 16, 17, 20]), SQUARES = new Set([12, 13, 15]), SINES = new Set([0, 1, 14]);
const SRC_LFO = { 6: 1, 7: 1, 8: 2, 9: 2 };
const isPitch = (d) => d <= 2, isPw = (d) => d === 5 || d === 6, DST_CUT = 12;
const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : pyRound(v));
const lfoSpeed = (r) => clamp(8 + r * (119 / 127), 8, 127);

export function patchName(p) {
  return [...p.subarray(0, 16)].map((c) => (c < 128 ? String.fromCharCode(c) : '\ufffd')).join('').replace(/^[\s\0]+|[\s]+$/g, '') || 'patch';
}

export function toKnit(p) {
  const notes = [], v = new Map(), set = (k, x) => v.set(k, x);
  const o1 = p.subarray(OSC1, OSC1 + 9), o2 = p.subarray(OSC2, OSC2 + 9), lv1 = p[54], lv2 = p[55];
  set(TP.ENGINE, 0);
  const [main, other, lmain, lother] = lv1 >= lv2 || lv2 === 0 ? [o1, o2, lv1, lv2] : [o2, o1, lv2, lv1];
  const w = main[0];
  let wave = 0;
  if (SAWS.has(w)) wave = 0;
  else if (SQUARES.has(w)) wave = clamp(64 + Math.abs(main[2] - 64) * 0.8, 64, 127);
  else if (SINES.has(w)) { wave = 64; notes.push('sine / triangle wave as a square, filtered'); }
  else notes.push(`wavetable wave ${w} as a saw`);
  set(TP.E1, wave);
  const voices = 1 + clamp(main[4] / 127 * 6, 0, 6);
  set(TP.E3, voices);
  set(TP.E2, clamp(voices > 1 ? main[5] : 0, 0, 127));
  set(TP.E4, voices > 1 ? 64 : 0);
  let semi = (other[6] - 64) - (main[6] - 64);
  const cents = (other[7] - 64) - (main[7] - 64);
  while (semi > 24) semi -= 12;
  while (semi < -24) semi += 12;
  set(TP.X1, clamp(64 + semi, 40, 88));
  set(TP.X2, lother ? clamp(lother * 127 / Math.max(lmain, 1) * 0.8, 0, 127) : 0);
  set(TP.O2FINE, clamp(64 + cents, 14, 114));
  set(TP.X3, 0);
  set(TP.X4, clamp(p[57], 0, 127));
  if (p[56] > 8) notes.push('ring modulation left out');
  const octSemis = main[6] - 64, octs = pyRound(octSemis / 12);
  set(TP.OCT, clamp(2 + p[35] - 64 + octs, 0, 4));
  const transpose = octSemis - 12 * octs;
  if (transpose) notes.push(`oscillator tuned ${transpose > 0 ? '+' : ''}${transpose} semitones: the notes moved instead`);
  set(TP.VMODE, { 0: VM.MONO, 1: VM.LEGATO, 2: VM.POLY }[p[32]] ?? VM.POLY);
  set(TP.PORTA, clamp(p[33], 0, 127));
  set(TP.FTYPE, { 0: FT.LP12, 1: FT.LP24, 2: FT.BP12, 3: FT.BP12, 4: FT.HP12, 5: FT.HP12 }[p[63]] ?? FT.LP24);
  set(TP.CUT, clamp(SINES.has(w) ? Math.min(p[64], 70) : p[64], 0, 127));
  set(TP.RES, clamp(p[66], 0, 127));
  set(TP.FENV, clamp(p[68], 0, 127));
  set(TP.KTRK, clamp(p[65], 0, 127));
  [TP.A, TP.D, TP.S, TP.R].forEach((k, i) => set(k, clamp(p[70 + i], 0, 127)));
  [TP.FA, TP.FD, TP.FS, TP.FR].forEach((k, i) => set(k, clamp(p[75 + i], 0, 127)));
  const drive = Math.max(p[61], p[100]);
  if (drive > 4) { set(TP.CTYPE, CT.DRIVE); set(TP.CAMT, clamp(drive, 0, 127)); set(TP.CTONE, 64); set(TP.CMIX, 127); } else set(TP.CTYPE, CT.OFF);
  if (p[102] > 8) notes.push('chorus left out (a little of the delay send instead)');
  let best = null;
  for (let k = 0; k < 20; k++) {
    const [s1, , depth, dst] = p.subarray(MODM + 4 * k, MODM + 4 * k + 4);
    if (SRC_LFO[s1] && depth !== 64 && (isPitch(dst) || isPw(dst) || dst === DST_CUT)
        && (!best || Math.abs(depth - 64) > Math.abs(best.depth - 64))) best = { s1, depth, dst };
  }
  set(TP.LTYPE, LT.OFF);
  if (best) {
    const lfo = SRC_LFO[best.s1] === 1 ? 84 : 92, shape = { 0: 1, 1: 1, 2: 3, 3: 0 }[p[lfo]] ?? 1;
    set(TP.LSPEED, lfoSpeed(p[lfo + 5]));
    if (isPitch(best.dst)) {
      set(TP.LTYPE, LT.WOBBLE); set(TP.LAMT, clamp(64 + (best.depth - 64) * 0.5, 0, 127));
      set(TP.LDEST, 64); set(TP.LX, 64); set(TP.LX2, 0);
    } else {
      set(TP.LTYPE, LT.WAVE); set(TP.LAMT, clamp(best.depth, 0, 127));
      set(TP.LDEST, isPw(best.dst) ? LD.SYNTH : LD.FILTER); set(TP.LX, 0); set(TP.LX2, shape);
    }
    let others = -1;
    for (let k = 0; k < 20; k++) if (p[MODM + 4 * k + 2] !== 64 && p[MODM + 4 * k] !== 0) others++;
    if (others > 0) notes.push(`${others} more mod matrix route${others > 1 ? 's' : ''} left out`);
  }
  return { params: v, notes };
}
