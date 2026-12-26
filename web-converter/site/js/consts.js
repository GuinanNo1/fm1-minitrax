// SPDX-License-Identifier: MPL-2.0
// MiniTraxFM's parameter numbers, as tools/ct2mtx/consts.py has them (test/parity.mjs compares what they make).
export const TP = {
  ENGINE: 0, E1: 1, E2: 2, E3: 3, E4: 4, VMODE: 5, PORTA: 6, BEND: 7, VOLUME: 8,
  A: 9, D: 10, S: 11, R: 12, FA: 13, FD: 14, FS: 15, FR: 16,
  CUT: 17, RES: 18, FENV: 19, KTRK: 20, FTYPE: 21, SEND1: 22, SEND2: 23,
  LTYPE: 24, LSPEED: 25, LAMT: 26, LDEST: 27, LX: 28, LX2: 29,
  CTYPE: 30, CAMT: 31, CTONE: 32, CMIX: 33, X1: 34, X2: 35, X3: 36, X4: 37, OCT: 38,
  LEVEL: 48, PAN: 49, DRUM0: 52, O2FINE: 316,
  S2TYPE: 329, S2K1: 330, S2K2: 331, S2K3: 332, S2MIX: 339, S2X1: 340,   // (the second effect slot)
  S1X1: 335, S1X2: 336,                    // (the first slot's extras; an effect track's own values are in slot 1)
  O2WAVE: 318, O2SHAPE: 319, KSYNC: 320, KSUB: 323, K1CUT: 326, HPF: 333, ME0: 344,
};
export const DP = { N: 20, MODEL: 0, K1: 1, K2: 2, PAN: 6, VOLUME: 7, MODE: 8, DECAY: 11, SEND1: 18, SEND2: 19 };
export const tpDrum = (key, k) => TP.DRUM0 + key * DP.N + k;
export const FT = { LP24: 0, LADDER: 1, LP12: 2, HP12: 3, BP12: 4 };
export const VM = { POLY: 0, MONO: 1, LEGATO: 2 };
export const LT = { OFF: 0, WAVE: 1, WOBBLE: 2 };
export const LD = { SYNTH: 0, ENV: 1, FILTER: 2, AMP: 3, FREE: 4 };
export const O2W = { SAME: 0, SAW: 1, TRI: 4, SINE: 5 };
// a mod envelope's values, then its targets
export const ME = { TGT: 0, A: 1, D: 2, S: 3, R: 4, AMT: 5, N: 7,
  PITCH: 1, WAVE: 2, INTERVAL: 6, OSC2: 7, NOISE: 9, O2SHAPE: 11, CUT: 18, RES: 19 };
export const CT = { OFF: 0, DRIVE: 1 };
export const EF = { CRUSH: 4, PHASER: 11, CHORUS: 13 };
export const DM_SAMPLE = 10, PM_CHOKE1 = 3, SC_MULTIPLY = 3;
export const AUX_FX1 = 10, AUX_FX2 = 11, RV_LUSH_S = 12;   // the delay's and the reverb's tracks
export const TS = { HALF: 0, X1: 1, X2: 2, X3: 3, X4: 4 };
export const LIMIT = { STEPS: 256, PATTERNS: 8, SCENES: 32, SONG: 64, KEYS: 11, NOTES: 4, SAMPLES: 32, SONGS: 16 };

/** Python's round(): halves to the even number */
export function pyRound(x) {
  const f = Math.floor(x), r = x - f;
  return r < 0.5 ? f : r > 0.5 ? f + 1 : f % 2 === 0 ? f : f + 1;
}
