// SPDX-License-Identifier: MPL-2.0
// MiniTraxFM's parameter numbers, as tools/ct2mtx/consts.py has them (test/parity.mjs compares what they make).
export const TP = {
  ENGINE: 0, E1: 1, E2: 2, E3: 3, E4: 4, VMODE: 5, PORTA: 6, BEND: 7, VOLUME: 8,
  A: 9, D: 10, S: 11, R: 12, FA: 13, FD: 14, FS: 15, FR: 16,
  CUT: 17, RES: 18, FENV: 19, KTRK: 20, FTYPE: 21, SEND1: 22, SEND2: 23,
  LTYPE: 24, LSPEED: 25, LAMT: 26, LDEST: 27, LX: 28, LX2: 29,
  CTYPE: 30, CAMT: 31, CTONE: 32, CMIX: 33, X1: 34, X2: 35, X3: 36, X4: 37, OCT: 38,
  LEVEL: 48, PAN: 49, DRUM0: 52, O2FINE: 316,
  S2TYPE: 329,                             // (the second effect slot)
  S1X1: 335, S1X2: 336,                    // (the first slot's extras; an effect track's own values are in slot 1)
  ME0: 344, ME1: 351, DFE0: 358,           // (the two mod envelopes' targets; the drums' filter envelopes)
};
export const DP = { N: 20, MODEL: 0, K1: 1, K2: 2, K3: 3, K4: 4, PAN: 6, VOLUME: 7, MODE: 8, ATTACK: 9, HOLD: 10, DECAY: 11,
  CUT: 13, RES: 14, DRIVE: 16, FTYPE: 17, SEND1: 18, SEND2: 19 };
export const DF = { OFF: 0, LP: 1, HP: 2 };                // a kit key's filter
export const tpDrum = (key, k) => TP.DRUM0 + key * DP.N + k;
export const VM = { POLY: 0, MONO: 1, LEGATO: 2 };
export const LT = { PUMP: 4 };                              // (a track's LFO as "duck")
export const EG_CIRCUIT = 15, DM_SAMPLE = 10, PM_CHOKE1 = 3, SC_MULTIPLY = 3;
export const AUX_FX1 = 10, AUX_FX2 = 11, RV_LUSH_S = 12;   // the delay's and the reverb's tracks
export const TS = { HALF: 0, X1: 1, X2: 2, X3: 3, X4: 4 };
export const LIMIT = { STEPS: 256, PATTERNS: 8, SCENES: 32, SONG: 64, KEYS: 11, NOTES: 4, SAMPLES: 32, SONGS: 16 };

/** Python's round(): halves to the even number */
export function pyRound(x) {
  const f = Math.floor(x), r = x - f;
  return r < 0.5 ? f : r > 0.5 ? f + 1 : f % 2 === 0 ? f : f + 1;
}
