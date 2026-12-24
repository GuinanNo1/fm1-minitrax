# SPDX-License-Identifier: MPL-2.0
"""MiniTraxFM's parameter numbers (app/dsp/synth.h, dsp/drumline.h, seq/pattern.h), as the converter writes them.
check() compiles a tiny program against the headers and fails if any moved (tests run it)."""
import os
import subprocess
import tempfile


class TP:
    ENGINE, E1, E2, E3, E4, VMODE, PORTA, BEND, VOLUME = range(9)
    A, D, S, R, FA, FD, FS, FR = range(9, 17)
    CUT, RES, FENV, KTRK, FTYPE, SEND1, SEND2 = range(17, 24)
    LTYPE, LSPEED, LAMT, LDEST, LX, LX2 = range(24, 30)
    CTYPE, CAMT, CTONE, CMIX = range(30, 34)
    X1, X2, X3, X4, OCT = range(34, 39)
    LEVEL, PAN, BRAIN, CHAN = 48, 49, 50, 51
    DRUM0, O2FINE = 52, 316
    S2TYPE, S2K1, S2K2, S2K3 = range(329, 333)   # the track's second effect slot: its effect (EF), knobs,
    S1K3, S1X1, S1X2 = 334, 335, 336              # the first slot's extras (an effect track's: CTYPE.. its slot 1)
    S2MIX, S2X1 = 339, 340                       # mix (0 dry .. 127 wet) and first extra
    O2WAVE, O2SHAPE, KSYNC, KSUB = 318, 319, 320, 323   # knit's osc 2: its wave (O2W), its shape; sync; the sub's kind
    K1CUT, HPF = 326, 333                        # osc 1 turned down; the voice's low cut
    ME0, DFE0 = 344, 358                         # the two mod envelopes (ME); the drums' filter envelopes


class DP:
    N = 20
    MODEL, K1, K2, K3, K4, RANDOM, PAN, VOLUME, MODE, ATTACK, HOLD, DECAY = range(12)
    SEND1, SEND2 = 18, 19


def tp_drum(key, k):                     # key 0..10
    return TP.DRUM0 + key * DP.N + k


class FT:
    LP24, LADDER, LP12, HP12, BP12 = range(5)


class VM:
    POLY, MONO, LEGATO = range(3)


class LT:
    OFF, WAVE, WOBBLE, DRIFT, PUMP = range(5)


class LD:
    SYNTH, ENV, FILTER, AMP, FREE = range(5)


class O2W:
    SAME, SAW, SQUARE, PULSE, TRI, SINE = range(6)


class ME:                                # a mod envelope's values, and its targets (1 + synth.c ME_TARGET[])
    TGT, A, D, S, R, AMT, LOOP, N = range(8)
    PITCH, WAVE, INTERVAL, OSC2, NOISE, O2SHAPE, CUT, RES = 1, 2, 6, 7, 9, 11, 18, 19


class CT:
    OFF, DRIVE = 0, 1


class EF:
    CRUSH = 4
    PHASER, CHORUS = 11, 13


EG_CIRCUIT = 15
DM_SAMPLE, PM_CHOKE1 = 10, 3
SC_MULTIPLY = 3
TS_HALF, TS_1, TS_2, TS_3, TS_4 = range(5)
# (NSTEP: the converter's blocks; the firmware's patterns go to 256 steps since LOOM-8 0.40)
NSTEP, NPATT, NSCENE, NSONG, NDRUM, SN = 64, 8, 32, 64, 11, 4
AUX_FX1, AUX_FX2 = 10, 11                # the delay's and the reverb's tracks
RV_LUSH_S = 12
NSMP_FACT_HOST = 17                      # the host simulator's built-in factory rows (user 1 follows them)

_CHECK = {"EG_CIRCUIT": EG_CIRCUIT, "TP_DFE0": TP.DFE0, "TP_ENGINE": TP.ENGINE, "TP_E4": TP.E4, "TP_A": TP.A, "TP_FR": TP.FR, "TP_CUT": TP.CUT, "TP_FTYPE": TP.FTYPE,
          "TP_SEND1": TP.SEND1, "TP_SEND2": TP.SEND2, "TP_LTYPE": TP.LTYPE, "TP_LX2": TP.LX2, "TP_CTYPE": TP.CTYPE,
          "TP_CMIX": TP.CMIX, "TP_X1": TP.X1, "TP_OCT": TP.OCT, "TP_LEVEL": TP.LEVEL, "TP_PAN": TP.PAN,
          "TP_BRAIN": TP.BRAIN, "TP_DRUM0": TP.DRUM0, "DP_N": DP.N, "TP_O2FINE": TP.O2FINE, "DP_VOLUME": DP.VOLUME,
          "DP_MODE": DP.MODE, "DP_DECAY": DP.DECAY, "DP_SEND1": DP.SEND1, "DP_SEND2": DP.SEND2, "DM_SAMPLE": DM_SAMPLE,
          "PM_CHOKE1": PM_CHOKE1, "FT_LP12": FT.LP12, "FT_HP12": FT.HP12, "FT_BP12": FT.BP12, "LT_WOBBLE": LT.WOBBLE,
          "TP_S2TYPE": TP.S2TYPE, "TP_S2K3": TP.S2K3, "TP_S2MIX": TP.S2MIX, "TP_S2X1": TP.S2X1, "TP_S1X1": TP.S1X1, "TP_S1X2": TP.S1X2, "RV_LUSH_S": RV_LUSH_S,
          "AUX_FX1": AUX_FX1, "AUX_FX2": AUX_FX2, "EF_PHASER": EF.PHASER,
          "EF_CHORUS": EF.CHORUS, "LD_FILTER": LD.FILTER, "SC_MULTIPLY": SC_MULTIPLY, "TS_4": TS_4, "NSCENE": NSCENE,
          "NSONG": NSONG, "SMP_NFACT": NSMP_FACT_HOST, "TP_O2WAVE": TP.O2WAVE, "TP_O2SHAPE": TP.O2SHAPE,
          "TP_KSYNC": TP.KSYNC, "TP_KSUB": TP.KSUB, "TP_K1CUT": TP.K1CUT, "TP_HPF": TP.HPF, "TP_ME0": TP.ME0,
          "TP_ME(0, 5)": TP.ME0 + ME.AMT, "TP_ME(1, 0)": TP.ME0 + ME.N, "LD_FREE": LD.FREE, "EF_CRUSH": EF.CRUSH,
          "O2W_SAW": O2W.SAW, "O2W_TRI": O2W.TRI, "O2W_SINE": O2W.SINE,
          f"menv_target_par({ME.PITCH - 1})": -2, f"menv_target_par({ME.WAVE - 1})": TP.E1,
          f"menv_target_par({ME.INTERVAL - 1})": TP.X1, f"menv_target_par({ME.OSC2 - 1})": TP.X2,
          f"menv_target_par({ME.NOISE - 1})": TP.X4, f"menv_target_par({ME.O2SHAPE - 1})": TP.O2SHAPE,
          f"menv_target_par({ME.CUT - 1})": TP.CUT, f"menv_target_par({ME.RES - 1})": TP.RES}


def check(app_dir):
    """0 when every number here matches the headers (needs a C compiler and the host build's samples.h)"""
    import circuitpatch                          # (it reads these numbers)
    gen = os.path.join(app_dir, "..", "build", "gen")
    lines = ['#include <stdio.h>', '#include "dsp/synth.h"', '#include "dsp/efx.h"', '#include "dsp/circuit.h"', '#include "dsp/drumline.h"', '#include "seq/pattern.h"',
             '#include "samples.h"', "int main(void){int bad=0;"]
    for k, v in _CHECK.items():
        lines.append(f'if(({k})!={v}){{printf("{k} is %d, consts.py says {v}\\n",(int)({k}));bad=1;}}')
    want = ",".join(str(-1 if (p := circuitpatch.par(b)) is None else p) for b in range(circuitpatch.PATCH))
    lines.append(f'static const short W[]={{{want}}};for(int b=0;b<{circuitpatch.PATCH};b++)if(circuit_par(b)!=W[b])'
                 '{printf("circuit_par(%d) is %d, circuitpatch.py says %d\\n",b,circuit_par(b),W[b]);bad=1;}')
    lines.append("return bad;}")
    with tempfile.TemporaryDirectory() as d:
        c, exe = os.path.join(d, "c.c"), os.path.join(d, "c")
        open(c, "w").write("\n".join(lines))
        subprocess.run(["cc", "-I", app_dir, "-I", os.path.join(app_dir, "dsp"),
                        "-I", os.path.join(app_dir, "..", "base", "include"), "-I", gen, "-DPLAT_HOST", "-w", "-o", exe, c]
                       + [os.path.join(app_dir, "dsp", x + ".c") for x in ("synth", "circuit", "efx", "drumline", "sample")] + ["-lm"],
                       check=True)
        return subprocess.run([exe]).returncode
