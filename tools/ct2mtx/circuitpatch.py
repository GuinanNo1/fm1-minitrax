# SPDX-License-Identifier: MPL-2.0
"""A Circuit Tracks synth patch for MiniTraxFM's engine "circuit" (app/dsp/circuit.c): nothing to approximate, its bytes go
into the track's parameters. par() says where each is kept, as circuit_par does (consts.check compares the two)."""
from consts import EG_CIRCUIT, LT, ME, TP, VM

PATCH = 340
VOLUME = 100                             # the track's own volume knob: the engine is levelled at this
OWN = {32: TP.VMODE, 33: TP.PORTA, 63: TP.FTYPE, 64: TP.CUT, 65: TP.KTRK, 66: TP.RES, 68: TP.FENV, 70: TP.A, 71: TP.D,
       72: TP.S, 73: TP.R, 75: TP.FA, 76: TP.FD, 77: TP.FS, 78: TP.FR}
_KEPT = [b for first, n in ((34, 1), (36, 8), (45, 8), (54, 9), (67, 1), (69, 1), (74, 1), (79, 22), (102, 1), (105, 6),
                            (116, 88)) for b in range(first, first + n)]
_KEPT += [204 + 17 * k + j for k in range(8) for j in range(1, 17)]
_KEYS = TP.O2FINE - TP.DRUM0
_AT = {b: TP.DRUM0 + i if i < _KEYS else TP.DFE0 + i - _KEYS for i, b in enumerate(_KEPT)}
_AT.update(OWN)
_AT.update({204 + 17 * k: TP.E1 + k if k < 4 else TP.X1 + k - 4 for k in range(8)})


def par(b):
    """the TP_* patch byte b is kept in; None: not kept"""
    return _AT.get(b)


def params(patch):
    """[(TP_*, value)] that make a track play the patch, the engine first"""
    mode = {0: VM.MONO, 1: VM.LEGATO}.get(patch[32], VM.POLY)
    plain = [(TP.VOLUME, VOLUME), (TP.OCT, 2), (TP.LTYPE, LT.OFF), (TP.CTYPE, 0), (TP.S2TYPE, 0), (TP.ME0 + ME.TGT, 0),
             (TP.ME0 + ME.N + ME.TGT, 0)]        # (what a new project's sound may have on)
    return [(TP.ENGINE, EG_CIRCUIT)] + plain + [(par(b), mode if b == 32 else patch[b] & 127) for b in range(32, PATCH)
                                        if par(b) is not None]
