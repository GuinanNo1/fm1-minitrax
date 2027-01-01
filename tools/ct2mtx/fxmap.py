# SPDX-License-Identifier: MPL-2.0
"""The Circuit Tracks' reverb and delay as MiniTraxFM's: FX II's lush S reverb, FX I's delay.

A project stores the values of its effects, not only the presets' numbers. What the values do was measured on a Circuit
Tracks (RosettaGM js/pw/mixlaws.js, calibration set 7): the reverb's time by type and decay, the delay's spacing (0.68 s
at most) and its feedback. MiniTraxFM's side: app/dsp/efx.c (efx_nums, fx_delay_fb, DL_DIV).

`python3 fxmap.py` prints the presets as app/pages.c's FX_RVP and FX_DLP have them, and fails if they differ.
"""
import math
import os
import sys

# the presets' stored values (RosettaGM js/fx.js): type, decay, damping; time, sync, feedback, width, l-r ratio, slew
REVERB_PRESETS = [(0, 80, 120), (1, 90, 100), (2, 80, 80), (2, 100, 110), (3, 90, 100), (4, 105, 105), (5, 90, 80),
                  (5, 120, 115)]
DELAY_PRESETS = [(64, 20, 64, 127, 4, 5), (6, 0, 45, 104, 6, 26), (0, 2, 63, 62, 5, 40), (0, 4, 25, 10, 5, 75),
                 (0, 5, 59, 15, 5, 39), (0, 7, 15, 34, 6, 56), (0, 7, 75, 115, 5, 98), (0, 7, 75, 75, 3, 23),
                 (0, 8, 80, 10, 6, 68), (0, 9, 50, 100, 5, 33), (0, 10, 82, 23, 5, 56), (0, 10, 78, 88, 6, 47),
                 (0, 10, 33, 127, 3, 33), (0, 11, 50, 60, 6, 86), (0, 12, 24, 90, 3, 106), (0, 12, 50, 115, 5, 111)]
RT60 = (0.25, 0.69, 0.91, 1.41, 1.29, 1.96)          # seconds at decay 64, by type
RT60_BY_DECAY = ((0, 0.12), (32, 0.25), (64, 1), (96, 1.67), (127, 3.67))
SIZE = (0, 20, 40, 64, 80, 110)                      # lush S's size for each type (by ear's order, small to large)
SEND_BY_TYPE = (1.9, 2.3, 0.86, 0.86, 0.86, 0.86)     # a send's gain, by the reverb's type
LUSH_T = ((0, 0.56), (45, 0.9), (64, 1.4), (100, 3.7), (127, 7.2))   # its decay knob: seconds, measured (efx.c)
SYNC_BEATS = (0, 1 / 12, 1 / 8, 1 / 6, 1 / 4, 1 / 3, 3 / 8, 1 / 2, 2 / 3, 3 / 4, 1, 4 / 3, 3 / 2, 2, 8 / 3, 3, 4,
              16 / 3, 6, 8)
DELAY_MAX, FREE_STEP = 0.68, 0.0053
FEEDBACK = ((0, 0), (64, 0.5), (100, 0.79), (127, 0.995))
DL_DIV = (0.5, 2 / 3, 0.75, 1, 4 / 3, 1.5, 2, 8 / 3, 3, 4, 6)   # sixteenths, the delay's times


def _interp(pts, x):
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        if x <= x1:
            return y0 + (max(x, x0) - x0) / (x1 - x0) * (y1 - y0)
    return pts[-1][1]


def _knob(v):
    return max(0, min(127, int(round(v))))


def reverb(rtype, decay, damping):
    """(size, decay, damp) of the lush S reverb"""
    rtype = max(0, min(5, rtype))
    t = RT60[rtype] * math.exp(_interp([(x, math.log(y)) for x, y in RT60_BY_DECAY], decay))
    return SIZE[rtype], _knob(_interp([(math.log(s), k) for k, s in LUSH_T], math.log(t))), _knob(damping * 0.5)


def reverb_send(fx, i):
    """entry i of a project's reverb sends as a track's or key's send. MiniTraxFM's lush S comes back louder than the
    Circuit's reverb by about 1.3 dB, measured on a pluck at 22 settings; its shortest, longer than the Circuit's types 0
    and 1, comes back softer. A Circuit's Damping at 0 leaves no reverb at all."""
    if fx.fx_bypass or not fx.reverb_damping:
        return 0
    return _knob(fx.reverb_sends[i] * SEND_BY_TYPE[max(0, min(5, fx.reverb_type))])


# the side chain (calibration set 7c, a held saw under a kick; js/pw/mixlaws.js sidechainShape, but Decay 120, which was read too
# short there): its hold in seconds from the hit, the time constant of its return
SIDE_HOLD = ((0, 0.015), (50, 0.025), (110, 0.35), (127, 0.6))
SIDE_TAU = ((0, 0.004), (20, 0.008), (70, 0.044), (120, 0.5), (127, 0.6))


def _log_interp(pts, x):
    return math.exp(_interp([(k, math.log(s)) for k, s in pts], x))


def _env_knob(seconds):                              # synth.c env_seconds: 1 ms .. 10 s
    return _knob(127 * math.log2(max(1.0, seconds * 1000)) / 13.2877124)


def side_chain(sc):
    """a synth's side chain as its track's LFO on "duck": (amount, hold, decay), None when it is off. The level falls at the
    hit, where a Circuit takes 3 to 33 ms (its Attack; 4 ms in the presets)."""
    if sc.source > 3 or sc.depth <= 0:
        return None
    return _knob(0.991 * sc.depth), _env_knob(_log_interp(SIDE_HOLD, sc.hold)), _env_knob(6.9 * _log_interp(SIDE_TAU, sc.decay))


def _time_knob(d):                                   # efx.h fx_delay_at
    return 6 if d <= 0 else 124 if d >= 10 else 118 if d == 9 else 13 * d + 6


def delay(time, sync, feedback, width, bpm=None):
    """(time, repeats, fine, ping width) of the delay; bpm None: a preset, at any tempo (its longest not cut short)"""
    beats = SYNC_BEATS[1] if sync >= 20 else SYNC_BEATS[sync]
    secs = beats * 60 / (bpm or 120) if sync else time * FREE_STEP
    if bpm:
        secs = min(DELAY_MAX, secs)
    six = secs * (bpm or 120) / 15                   # in sixteenths
    # the division nearest, fine (+-25 %) for the rest
    d = min(range(len(DL_DIV)), key=lambda i: abs(math.log(max(six, 0.01) / DL_DIV[i])))
    fine = _knob(64 + (six / DL_DIV[d] - 1) * 256)
    if abs(fine - 64) < 2:
        fine = 64
    fb = _interp(FEEDBACK, feedback)
    rep = 0 if fb < 0.01 else min(126, _knob(56 + 14 * math.log2(-9.966 / math.log2(fb) / 7.95)))
    return _time_knob(d), rep, fine, _knob(width)


if __name__ == "__main__":
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "app", "pages.c"), encoding="utf-8") as f:
        src = "".join(f.read().split())
    bad = 0
    for name, rows in (("FX_RVP", [reverb(*p) for p in REVERB_PRESETS]), ("FX_DLP", [delay(*p[:4]) for p in DELAY_PRESETS])):
        t = "{" + ",".join("{" + ",".join(map(str, r)) + "}" for r in rows) + "}"
        same = t in src
        bad |= not same
        print(name, t, "ok" if same else "DIFFERS in app/pages.c")
    sys.exit(bad)
