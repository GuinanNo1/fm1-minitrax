# SPDX-License-Identifier: MPL-2.0
"""A Circuit Tracks synth patch (340 bytes, the Programmer's Reference v3 layout) as MiniTraxFM's knit voice.

Every curve here was measured on a Circuit Tracks (RosettaGM's calibration sets 2-8: novation/circuit/js/pw/engine.js and
params.js): the filter's frequency and resonance, the envelopes' times, the LFO's rate, the mod matrix' depths, density,
virtual sync, levels, velocity. They are turned into knit's own curves (app/dsp/synth.c), so a value here is the knob that
gives the same hertz, seconds or decibels, not the same number.

First the macros: the Circuit adds what its eight knobs give at their saved positions to the patch, and most patches keep
their real cutoff, decay and levels there (resolve()). Then:

- knit has two full oscillators, A (saw .. square .. pulse, in unison) and B (the same, a triangle or a sine, at an
  interval; hard sync), and a sub sine an octave under A. The Circuit's two go wherever they fit (oscillators()).
- a wavetable position is the nearest of those waves by its measured harmonics (WT).
- the mod matrix: what stands still (direct, velocity) goes into the knobs; the strongest LFO route to knit's LFO; the two
  strongest envelope routes to its two mod envelopes.
- what knit has no place for is listed (notes).

Parameter numbers: dsp/synth.h's enum (tools/ct2mtx/consts.py checks them against the headers).
"""
import math

from consts import TP, FT, VM, LT, LD, CT, EF, ME, O2W

PATCH_LEN = 340
# patch byte offsets (RosettaGM docs/circuit-tracks-file-formats.md, from the Programmer's Reference v3)
NAME, CATEGORY = 0, 16
POLY, PORTA, PREGLIDE, OCTAVE = 32, 33, 34, 35
OSC1, OSC2 = 36, 45                      # + 0 wave, 1 interpolate, 2 PW index, 3 vsync, 4 density, 5 density detune,
#                                          6 semitones, 7 cents, 8 pitch bend
MIX_O1, MIX_O2, MIX_RING, MIX_NOISE, PRE_FX, POST_FX = range(54, 60)
F_ROUTING, F_DRIVE, F_DRIVETYPE, F_TYPE, F_FREQ, F_TRACK, F_RES, F_QNORM, F_ENV2 = range(60, 69)
ENV1, ENV2, ENV3 = 69, 74, 79            # ENV1/2: velocity, A, D, S, R; ENV3: delay, A, D, S, R
LFO1, LFO2 = 84, 92                      # + 0 wave, 1 phase, 2 slew, 3 delay, 4 delay sync, 5 rate, 6 rate sync, 7 flags
DIST_LEVEL, CHORUS_LEVEL = 100, 102
EQ = 105                                 # bass freq, level, mid freq, level, treble freq, level
DIST_TYPE, DIST_COMP = 116, 117
CHORUS = 118                             # type (0 phaser, 1 chorus), rate, rate sync, feedback (64 = 0), depth, delay
MODM = 124                               # 20 x [src1, src2, depth (64 = 0), dest]
MACROS = 204                             # 8 knobs x [position, 4 x (destination, start, end, depth (64 = 0))]

# a macro row's destination 1..50 as the patch byte it moves (51..70: mod matrix slot 1..20's depth)
MACRO_DEST = (None, PORTA, POST_FX, 37, 38, 39, 40, 41, 42, 43, 46, 47, 48, 49, 50, 51, 52, MIX_O1, MIX_O2, MIX_RING,
              MIX_NOISE, F_FREQ, F_RES, F_DRIVE, F_TRACK, F_ENV2, 70, 71, 72, 73, 75, 76, 77, 78, 79, 80, 81, 82, 83,
              LFO1 + 5, LFO1 + 6, LFO1 + 2, LFO2 + 5, LFO2 + 6, LFO2 + 2, DIST_LEVEL, CHORUS_LEVEL, CHORUS + 1,
              CHORUS + 3, CHORUS + 4, CHORUS + 5)
BYTE_RANGE = {POST_FX: (52, 82), PRE_FX: (52, 82), LFO1 + 6: (0, 35), LFO2 + 6: (0, 35)}

# the wavetables (waves 14..29) at their nine index positions as knit's nearest wave: P its shape knob (0 saw, 64 square,
# past it a pulse), T a triangle, S a sine; and the level in dB against that wave at full
WT = {
    14: (('S', 0, 1), ('S', 0, 1), ('S', 0, 1), ('S', 0, 1), ('S', 0, 1),
         ('S', 0, 1), ('S', 0, 1), ('S', 0, 1), ('S', 0, 1)),
    15: (('T', 0, 4), ('P', 75, -1), ('P', 90, -1), ('P', 96, -1), ('P', 102, -1),
         ('P', 108, -1), ('P', 117, -1), ('P', 123, -1), ('P', 0, -2)),
    16: (('P', 75, -5), ('P', 3, -2), ('P', 3, -1), ('P', 0, -1), ('P', 9, -2),
         ('P', 0, -1), ('P', 0, -2), ('P', 6, -3), ('P', 75, -6)),
    17: (('T', 0, 3), ('P', 6, 3), ('P', 3, 3), ('P', 0, 3), ('P', 0, 4),
         ('P', 0, 4), ('P', 0, 4), ('P', 0, 3), ('P', 0, 3)),
    18: (('P', 0, 0), ('P', 0, -2), ('P', 3, -2), ('P', 0, -2), ('P', 0, -3),
         ('P', 0, -5), ('P', 0, -2), ('P', 0, -4), ('P', 0, -2)),
    19: (('P', 0, -1), ('P', 0, -1), ('P', 0, -1), ('P', 0, -1), ('P', 0, -2),
         ('P', 0, -2), ('P', 0, -2), ('P', 0, -2), ('P', 0, -4)),
    20: (('P', 0, 0), ('P', 9, 0), ('P', 15, 0), ('P', 24, 0), ('P', 33, 0),
         ('P', 39, 0), ('P', 48, 0), ('P', 57, 0), ('P', 63, -1)),
    21: (('P', 3, -2), ('P', 3, -4), ('P', 69, -8), ('P', 0, -4), ('P', 3, -1),
         ('P', 102, -5), ('P', 66, -8), ('P', 0, -5), ('P', 9, -6)),
    22: (('P', 0, -3), ('P', 66, -4), ('P', 66, -10), ('P', 66, -12), ('P', 66, -14),
         ('P', 15, -6), ('P', 0, -5), ('P', 0, -7), ('P', 0, -7)),
    23: (('P', 12, 0), ('P', 6, -1), ('P', 69, -6), ('P', 24, -4), ('P', 9, -3),
         ('P', 3, -1), ('P', 3, -1), ('P', 6, 0), ('P', 6, 1)),
    24: (('P', 9, -6), ('P', 0, -3), ('P', 0, -3), ('P', 3, -5), ('P', 66, -10),
         ('P', 66, -11), ('P', 0, -4), ('P', 0, -6), ('P', 0, -6)),
    25: (('P', 108, -4), ('P', 3, -3), ('P', 0, -2), ('P', 9, -3), ('P', 3, -4),
         ('P', 0, -3), ('P', 6, -4), ('P', 0, -3), ('P', 0, -2)),
    26: (('P', 0, 0), ('P', 6, 0), ('P', 81, -7), ('P', 9, -3), ('P', 6, -3),
         ('P', 18, -4), ('P', 6, -3), ('P', 6, -2), ('P', 9, -1)),
    27: (('P', 72, -4), ('P', 36, -4), ('P', 3, 0), ('P', 66, -7), ('P', 81, -4),
         ('P', 0, -3), ('P', 0, -1), ('P', 0, 0), ('P', 0, 0)),
    28: (('P', 120, -5), ('P', 102, -2), ('P', 78, -9), ('P', 0, 0), ('P', 120, -5),
         ('P', 126, -3), ('P', 72, -3), ('P', 102, -5), ('P', 111, -13)),
    29: (('P', 63, -11), ('S', 0, -4), ('P', 102, -3), ('P', 66, -5), ('P', 102, -2),
         ('P', 3, -2), ('P', 96, -3), ('P', 15, -2), ('P', 0, -5)),
}


def clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else int(round(v))


def interp(rows, x):
    """a measured curve (x, y pairs) at x, its ends held"""
    if x <= rows[0][0]:
        return rows[0][1]
    for (x0, y0), (x1, y1) in zip(rows, rows[1:]):
        if x <= x1:
            return y0 + (y1 - y0) * (x - x0) / (x1 - x0)
    return rows[-1][1]


def db(g):
    return 20.0 * math.log10(max(g, 1e-6))


def lin(d):
    return 10.0 ** (d / 20.0)


def patch_name(p):
    return bytes(p[NAME:NAME + 16]).decode("ascii", "replace").strip() or "patch"


def resolve(p):
    """the patch as it sounds: its bytes with what the eight macro knobs add at their saved positions"""
    p = bytes(p[:PATCH_LEN])
    add = {}
    for k in range(8):
        m = MACROS + 17 * k
        for r in range(4):
            dest, start, end, depth = p[m + 1 + 4 * r:m + 5 + 4 * r]
            if not dest or depth == 64 or end <= start:
                continue
            at = (MACRO_DEST[dest] if dest < len(MACRO_DEST) else MODM + 4 * (dest - len(MACRO_DEST)) + 2)
            if at < MACROS:
                add[at] = add.get(at, 0.0) + min(max((p[m] - start) / (end - start), 0.0), 1.0) * (depth - 64) * 2
    out = bytearray(p)
    for at, x in add.items():
        lo, hi = BYTE_RANGE.get(at, (0, 127))
        out[at] = clamp(p[at] + x, lo, hi)
    return bytes(out)


def log_knob(x, lo, octaves):
    """the knob 0..127 of a firmware value lo * 2 ^ (octaves * knob / 127)"""
    return clamp(math.log2(max(x, lo) / lo) / octaves * 127, 0, 127)




# the Circuit's synced rates (0..35) in beats a cycle (RosettaGM js/pw/params.js LFO_SYNC_BEATS)
SYNC_BEATS = (0, 1 / 8, 1 / 6, 3 / 16, 1 / 4, 1 / 3, 3 / 8, 1 / 2, 2 / 3, 3 / 4, 1, 4 / 3, 1.5, 2, 8 / 3, 3, 4, 16 / 3,
              6, 8, 32 / 3, 12, 16, 64 / 3, 24, 32, 128 / 3, 48, 64, 256 / 3, 96, 128, 512 / 3,
              192, 256, 320)


# ------------------------------------------------------------------ the Circuit's curves, in units

# the filter's natural frequency by its Frequency setting, Hz
F0 = ((0, 12), (8, 21), (16, 41), (24, 64), (32, 100), (40, 164), (48, 258), (56, 416), (64, 659), (72, 1043),
      (80, 1652), (88, 2613), (96, 4137), (104, 6527), (112, 10310), (120, 16427), (127, 24000))
LOG_F0 = tuple((v, math.log2(f)) for v, f in F0)
# the filter's Q by Resonance: one section (12 dB), each of two (24 dB, the 12 dB band-pass); its level
RES_Q1 = ((0, 0.74), (20, 1.05), (40, 1.52), (60, 2.59), (80, 4.9), (100, 15), (127, 35))
RES_Q2 = ((0, 0.74), (20, 1.03), (40, 1.5), (60, 2.59), (80, 4.4), (100, 5.2), (127, 5.9))
RES_DB = ((0, 0), (20, -0.8), (40, -1.3), (60, -2.3), (80, -3.0), (100, -4.1), (127, -5.7))
RES_HI_DB = ((1700, 0), (2600, -3.4), (4100, -3.2), (6500, -6.8), (10300, -7), (16400, -7.2))
QNORM_DB = ((0, 3.6), (32, 2.4), (64, 0), (96, -2.4), (127, -4.3))
# a drive's level (dB) and harmonics (% of a full sine) by its setting, for each type: diode, valve, clipper,
# cross-over, rectifier, bit reducer, rate reducer; the filter's drive, then the distortion
DRIVE = ((((0, 0), (32, 2), (64, 5), (127, 8.2)), ((0, 0), (32, 5), (64, 16), (127, 47))),
         (((0, 0), (32, 1.3), (64, 3.6), (127, 5.9)), ((0, 0), (32, 7), (64, 21), (127, 66))),
         (((0, 0), (32, 5), (64, 7.1), (127, 7.7)), ((0, 0), (32, 0), (64, 19), (127, 32))),
         (((0, 0), (32, -2.2), (64, -8.4), (127, -5.8)), ((0, 0), (32, 1), (64, 28), (127, 60))),
         (((0, 0), (32, -0.5), (64, -1.8), (127, -1.3)), ((0, 0), (32, 14), (64, 43), (127, 80))),
         (((0, 0), (32, -0.9), (64, -0.9), (127, -4.2)), ((0, 0), (32, 13), (64, 20), (127, 45))),
         (((0, 0), (64, -0.6), (96, -6), (127, -1.8)), ((0, 0), (127, 0))))
DIST = ((((0, 0), (32, 1.4), (64, 4.6), (96, 9), (127, 10.8)), ((0, 0), (32, 2), (64, 8), (96, 27), (127, 46))),
        (((0, 0), (32, 1.2), (64, 4.2), (96, 8.3), (127, 10)), ((0, 0), (32, 2), (64, 10), (96, 30), (127, 51))),
        (((0, 0), (32, 5), (64, 10.1), (96, 13.3), (127, 15.1)), ((0, 0), (96, 0), (127, 5))),
        (((0, 0), (32, -3.6), (64, -9), (96, 7.5), (127, 10.9)), ((0, 0), (32, 1), (64, 33), (96, 39), (127, 62))),
        (((0, 0), (32, -0.5), (64, -1.8), (127, -1.3)), ((0, 0), (32, 14), (64, 43), (127, 80))),
        (((0, 0), (32, -0.2), (64, 0.3), (96, 2.5), (127, 3.4)), ((0, 0), (32, 44), (127, 39))),
        (((0, 0), (96, -1.3), (127, -1.8)), ((0, 0), (127, 0))))
DIST_COMP_DB = ((0, 10.9), (64, 4.8), (100, 0), (127, -7.2))
DRIVE_SHARP = 0.6
# knit's drive (EF_DRIVE): its amount for a voice's harmonics in %
DRIVE_KNOB = ((0, 0), (1, 24), (2, 32), (6, 48), (19, 64), (32, 80), (39, 96), (44, 112), (46, 127))


def f0_oct(v):
    """octaves above 1 Hz of the filter at Frequency v (0..127 with everything added: the hardware stops there)"""
    return interp(LOG_F0, min(max(v, 0.0), 127.0))


def depth_steps(a):
    """an envelope's or a route's depth to the filter, in Frequency steps"""
    return a + a ** 3 / 4300.0


def depth_semis(a):
    """a route's depth to the pitch, in semitones"""
    return a ** 3 / 2048.0 + a * 0.005


def attack_s(v):
    return 0.208 * 10 ** ((v - 64) / 31.5)


def decay_s(v):
    """decay and release, to -60 dB"""
    return 0.445 * 10 ** ((v - 64) / 31.5)


def delay_s(v):
    return 0.148 * 10 ** ((v - 50) / 42.4) if v > 0 else 0.0


def vel_curve(vel):
    return 0.015 + 0.985 * (vel / 127.0) ** 2


def env_vel(sens, vel):
    """what an envelope's velocity setting makes of a velocity: a gain"""
    if sens >= 64:
        return 1.0 - (sens - 64) / 63.0 * (1.0 - vel_curve(vel))
    return max(0.0075, 1.0 - (64 - sens) / 64.0 * vel_curve(vel))


def note_velocity(p, vel):
    """the velocity to write for a note, so the voice's level moves as the patch's own setting has it (at 64 not at
    all): the firmware's voices always follow theirs, 0.25 + 0.75 v ^ 2"""
    g = env_vel(p[ENV1], vel)
    return clamp(127 * math.sqrt(max((g - 0.25) / 0.75, 0.0)), 1, 127)


def lfo_hz(p, lfo, bpm):
    sync = p[lfo + 6]
    if 0 < sync < len(SYNC_BEATS):
        return bpm / 60.0 / SYNC_BEATS[sync]
    return 3.39 * 2 ** ((p[lfo + 5] - 64) / 12.0)


# ------------------------------------------------------------------ and knit's

def time_knob(secs):
    """an envelope's knob for a time (1 ms * 2 ^ (13.29 knob / 127), on to 146: about 40 s)"""
    return clamp(127 * math.log2(max(secs, 0.001) / 0.001) / 13.2877124, 0, 146)


CUT_OCT = 8.64385619                     # TP_CUT: 50 Hz .. 20 kHz over the knob
CUT_KNOB = 127.0 / CUT_OCT               # knob steps an octave
LOG_50 = math.log2(50.0)


def cut_knob(octaves):
    return (octaves - LOG_50) * CUT_KNOB


def res_knob(q):
    """TP_RES for a Q (0.5 * 2 ^ (4.3 knob / 127))"""
    return clamp(127 * math.log2(max(q, 0.5) * 2.0) / 4.3, 0, 127)


KNIT_SYNC = (8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125, 0.0625)   # TP_LSPEED 0..7, beats a cycle


def lfo_speed(hz, bpm):
    """TP_LSPEED for a rate: a synced division where one is that rate, else free (0.1 .. 30 Hz over 8..127)"""
    for i, b in enumerate(KNIT_SYNC):
        if abs(bpm / 60.0 / b / hz - 1.0) < 0.004:
            return i
    return clamp(8 + 119 * math.log2(max(hz, 0.1) / 0.1) / 8.22881869, 8, 127)


def unison_knob(cents):
    """TP_E2 for three voices this many cents either side of the note (synth.c knit_detune)"""
    x = (2 ** (cents / 1200.0) - 1.0) / 0.1102
    return clamp(127 * (x / 0.2 if x < 0.02 else 0.1 + (x - 0.02) / 0.575 if x < 0.25 else 0.5 + (x - 0.25) / 1.5), 0, 127)


# ------------------------------------------------------------------ the parts

# the mod matrix' destinations
D_PITCH, D_P1, D_P2, D_VS1, D_VS2, D_PW1, D_PW2, D_L1, D_L2, D_NOISE, D_RING, D_DRIVE, D_CUT, D_RES = range(14)


class Osc:
    """one of the Circuit's oscillators as knit can play it"""

    def __init__(self, p, at, level):
        wave, _, index, self.vsync, dens, ddet, semi, cents = p[at:at + 8]
        self.level = level / 127.0
        self.cents = float(cents - 64)
        self.semis = semi - 64
        self.shape, self.kind = 0, "P"
        self.wave = wave
        if wave == 0:
            self.kind = "S"
        elif wave == 1:
            self.kind = "T"
        elif 3 <= wave <= 11:                             # the saw less a share of itself shifted: knit's own sweep
            self.shape = clamp(63.5 * (wave - 2) / 10.0, 0, 63)
        elif wave == 12:                                  # the pulse: its width index / 127, either way about a square
            narrow = max(min(index, 127 - index) / 127.0, 0.02)
            self.shape = clamp(127 * (0.5 + (0.5 - max(narrow, 0.1)) / 0.8), 64, 127)
            if narrow < 0.1:
                self.level *= math.sqrt(narrow * (1 - narrow) / 0.09)
        elif wave == 13:
            self.shape = 64
        elif wave >= 14:
            pos = min(int(index / 127.0 * 8 + 0.5), 8)
            self.kind, self.shape, gain = WT[min(wave, 29)][pos]
            self.level *= lin(gain)
            if wave == 14:                                # the sine table: harmonic 1..9 alone
                self.pitch_up(12 * math.log2(pos + 1))
        if self.vsync < 3 or self.vsync % 16 == 0:        # (a whole ratio is that harmonic's own wave)
            self.unsync()
        spread = ddet / 127.0 * 45.0
        self.voices, self.spread = 1, 0.0
        if dens and spread > 0.5:                         # two copies either side, each at the density's level
            if dens >= 48:
                self.voices, self.spread = 3, spread
        elif dens:
            self.level *= 1.0 - 0.32 * dens / 127.0

    def unsync(self):
        """the sync left out: at the nearest whole harmonic, which is what it sounds nearest to"""
        self.pitch_up(12 * math.log2(1 + round(self.vsync / 16.0)))
        self.vsync = 0

    def pitch_up(self, semis):
        whole = int(round(semis))
        self.semis += whole
        self.cents += (semis - whole) * 100.0

    @property
    def smooth(self):
        return self.kind != "P"


def oscillators(p, v, notes):
    """the two oscillators, the noise -> knit's; the level all of it wants, the semitones left for the notes, and which of
    the Circuit's oscillators B is (0 none)"""
    o1, o2 = Osc(p, OSC1, p[MIX_O1]), Osc(p, OSC2, p[MIX_O2])
    noise = p[MIX_NOISE] / 127.0
    x, y = (o1, o2) if o1.level >= o2.level else (o2, o1)      # x the louder
    sub = None
    if y.level < 0.01:
        y = None
    if y and (x.vsync or y.vsync):
        # B is the one synced to A: the other has to be A, a plain wave at the same pitch, or be all but inaudible
        s, o = (x, y) if x.vsync else (y, x)
        ratio = 1 + s.vsync / 16.0
        if o.kind == "S" and not o.vsync and o.semis == s.semis - 12:
            sub = o                                       # (or a sine an octave under: the sub, A silent)
        elif o.vsync or o.smooth or o.semis != s.semis:
            if s is x and (o.level < 0.25 * s.level or abs(ratio - round(ratio)) > 0.2):
                y = None
                notes.append("the other oscillator left out (virtual sync)")
            else:
                s.unsync()
                o.unsync()
                notes.append("virtual sync left out")
        else:
            x, y = s, o
    if sub:
        a, b = None, s
    elif x.vsync:
        a, b = y, x
    elif y is None:
        a, b = (None, x) if x.smooth else (x, None)
    elif x.smooth and y.smooth:                           # both on B and the sub (a sine an octave under A)
        s = x if x.kind == "S" and (y.kind != "S" or x.semis <= y.semis) else y if y.kind == "S" else x
        a, b, sub = None, (y if s is x else x), s
    elif x.smooth or y.smooth:
        a, b = (y, x) if x.smooth else (x, y)
    else:                                                 # the unison is A's alone
        a, b = (y, x) if y.voices > x.voices or (y.voices == x.voices and y.semis % 12 == 0 and x.semis % 12) else (x, y)
        if b.voices > 1:
            b.cents += b.spread * 0.35                    # (one oscillator for three: a little beating)
    moved = any(p[at + 2] != 64 and p[at + 3] in (D_P1, D_P2, D_PW1, D_PW2) for at in range(MODM, MODM + 80, 4))
    step = a and b and a.voices == 1 and not b.vsync and a.semis == b.semis and a.cents == b.cents and not moved
    if step and a.kind == b.kind and a.shape == b.shape:  # twins at one pitch: one of them, as loud as two are on
        a.level = math.hypot(a.level, b.level)            # average (it leaves the FM-1 more voices, too)
        b = None
    base = a or b
    base_semis = sub.semis + 12 if sub else base.semis
    if sub:
        ref = 0.0
    else:
        ref = base.cents
    levels = [a.level if a else 0.0, b.level if b else 0.0, sub.level if sub else 0.0, noise * 0.92 / 0.5]
    top = max(max(levels), 1e-3)
    la, lb, ls, ln = (x / top for x in levels)
    v[TP.E1] = a.shape if a else 0
    v[TP.E3] = a.voices if a else 1
    v[TP.E2] = unison_knob(a.spread) if a and a.voices > 1 else 0
    v[TP.E4] = 0                                          # (the Circuit's voice is mono)
    v[TP.K1CUT] = clamp(127 * (1 - la), 0, 127)
    v[TP.X2] = clamp(127 * lb, 0, 127)
    v[TP.X3] = clamp(127 * ls, 0, 127)
    v[TP.X4] = clamp(127 * ln, 0, 127)
    v[TP.KSUB] = 0
    v[TP.KSYNC] = 0
    v[TP.X1], v[TP.O2FINE] = 64, 64
    v[TP.O2WAVE], v[TP.O2SHAPE] = O2W.SAME, 0
    if b:
        up = (b.semis - base_semis) + (b.cents - ref) / 100.0 - v[TP.E2] / 127.0 * 0.2   # (detune moves B up 20 cents)
        if b.vsync:
            v[TP.KSYNC] = 1
            up += 12 * math.log2(1 + b.vsync / 16.0)
        while up > 24.6:
            up -= 12
        while up < -24.6:
            up += 12
        whole = min(max(int(round(up)), -24), 24)
        v[TP.X1], v[TP.O2FINE] = 64 + whole, clamp(64 + (up - whole) * 100, 14, 114)
        if step and p[POLY] < 2:
            # two at one pitch: where they start is chance (on the Circuit too), and a bass can all but cancel itself
            # for as long as its voice lasts. B synced to A stays in step: two pulses add (3 dB more than by chance), a
            # sine would cancel A's own, so it is a triangle. (Mono only: a synced voice costs nearly two)
            v[TP.KSYNC] = 1
            if b.kind == "S":
                b.kind = "T"
                top *= 1.2
            elif b.kind == "P":
                top *= 0.75
        v[TP.O2WAVE] = O2W.TRI if b.kind == "T" else O2W.SINE if b.kind == "S" else O2W.SAW
        v[TP.O2SHAPE] = 0 if b.smooth else b.shape
    octv = min(max(int(math.floor(base_semis / 12.0 + 0.5)), -2), 2)
    v[TP.OCT] = 2 + octv
    if p[MIX_RING] > 8:
        notes.append("ring modulation left out")
    return top, base_semis - 12 * octv, (0 if b is None else 1 if b is o1 else 2), (0 if a is None else 1 if a is o1 else 2)


def drive(p, v, notes, cut_top, sharp):
    """the filter's drive and the distortion as slot 1's drive; what they add to the level, dB"""
    fd, fk = p[F_DRIVE], min(p[F_DRIVETYPE], 6)
    dd, dk = p[DIST_LEVEL], min(p[DIST_TYPE], 6)
    gain = (interp(DRIVE[fk][0], fd) if fd else 0.0)
    if dd:
        gain += interp(DIST[dk][0], dd) + interp(DIST_COMP_DB, p[DIST_COMP]) * min(1.0, dd / 96.0)
    hot = lin(p[PRE_FX] - 64) * max(p[MIX_O1], p[MIX_O2]) / 127.0
    thd_f = interp(DRIVE[fk][1], fd) * min(hot ** 2, 2.0) if fd else 0.0
    thd_d = interp(DIST[dk][1], dd) * min(hot ** 2, 2.0) if dd else 0.0
    if min(p[F_TYPE], 5) >= 2:
        thd_f = 0.0                                       # (after a band- or high-pass it would put the lows back)
    if sharp:
        thd_f *= DRIVE_SHARP if fk < 5 else 0.2         # (a saw or a pulse has its harmonics before the drive)
    if sharp:
        thd_d *= min(0.3 + thd_d / 40.0, 1.0)             # (and a light distortion hardly adds to them)
    thd = max(thd_f, thd_d) + 0.5 * min(thd_f, thd_d)
    v[TP.CTYPE] = CT.OFF
    if thd >= 1.0:
        reducer = thd_d > thd_f and dk >= 5
        v[TP.CTYPE] = EF.CRUSH if reducer else CT.DRIVE
        v[TP.CAMT] = clamp(0.6 * dd, 0, 127) if reducer else clamp(interp(DRIVE_KNOB, thd), 0, 127)
        # (the filter's drive comes before the filter: its harmonics no higher than the cutoff goes)
        tone = 2.0 ** (cut_top + 0.5) if thd_f > thd_d else 20000.0
        v[TP.CTONE] = 127 if reducer else log_knob(tone, 400, 5.64385619)
        v[TP.CMIX] = 127
        if reducer:
            notes.append("bit / rate reducer approximated")
    return gain


def chorus(p, bpm):
    """{TP_*: value} of the patch's chorus or phaser, as an effect in the track's second slot (app/dsp/efx.c efx_nums'
    curves), empty when its level is 0. The Circuit's side as measured on one (RosettaGM js/pw/engine.js chorusShape:
    the wet's level, the rate, the sweep). Not carried over: the chorus's delay (the firmware's is fixed at 15 ms)"""
    level, (kind, rate, sync, fb, depth, delay) = p[CHORUS_LEVEL], p[CHORUS:CHORUS + 6]
    if not level:
        return {}
    synced = bpm / 60.0 / SYNC_BEATS[sync] if 0 < sync < len(SYNC_BEATS) else 0
    fb = min(abs(fb - 64) / 64.0, 1.0)
    if kind == 1:
        wet = (level / 127.0) ** 0.82                         # against a dry that stays put; a slot crossfades
        swing = (0.1365 * depth + 1.2) / 2 if depth else 0.3  # ms each way
        return {TP.S2TYPE: EF.CHORUS, TP.S2K1: log_knob(synced or 0.000317 * rate * rate, 0.05, 6.9),
                TP.S2K2: clamp((swing - 0.3) / 7.7 * 127, 0, 127), TP.S2K3: clamp(fb * 0.85 / 0.7 * 127, 0, 127),
                TP.S2MIX: clamp(127 * wet / (1.0 + wet), 0, 127), TP.S2X1: 127}
    wet = 0.9 * level / 127.0
    return {TP.S2TYPE: EF.PHASER, TP.S2K1: log_knob((300 + (0.003 + delay / 127.0 * 0.027) * 30000) * 1.5, 100, 5.64),
            TP.S2K2: clamp((100 + depth / 127.0 * 500) / 1200.0 / 3.0 * 127, 0, 127),
            TP.S2K3: log_knob(synced or 0.0003177 * rate * rate, 0.03, 8.06),
            TP.S2MIX: clamp(127 * wet / (1.0 + wet), 0, 127), TP.S2X1: clamp(fb * 127, 0, 127)}


def chorus_gain(p):
    """what the track's level takes for it: the Circuit adds the wet to the dry, a slot crossfades them at about the
    dry's loudness; so the wet's power on top"""
    p = resolve(p)
    wet = (p[CHORUS_LEVEL] / 127.0) ** 0.82 if p[CHORUS] == 1 else 0.9 * p[CHORUS_LEVEL] / 127.0
    return math.sqrt(1.0 + wet * wet)


SRC_LFO = {6: (LFO1, 1), 7: (LFO1, 0), 8: (LFO2, 1), 9: (LFO2, 0)}      # (1: the + source, 0 .. 1; else -0.5 .. 0.5)
SRC_ENV = {10: ENV1, 11: ENV2, 12: ENV3}


def routes(p, vel):
    """the mod matrix: {dest: what stands still}, [(lfo, depth, dest)], [(envelope, depth, dest)] (depths -64 .. 63)"""
    still, lfos, envs = {}, [], []
    for k in range(20):
        s1, s2, depth, dst = p[MODM + 4 * k:MODM + 4 * k + 4]
        a = float(depth - 64)
        if not a:
            continue
        share, moving = 1.0, []
        for s in (s1, s2):
            if s == 4:
                share *= (vel / 127.0) ** 2
            elif s == 5:
                share *= 0.0                              # (keyboard: none at C4)
            elif s in SRC_LFO or s in SRC_ENV:
                moving.append(s)
        if not share:
            continue
        lf = [s for s in moving if s in SRC_LFO]
        if lf:
            lfos.append((lf[0], a, share, dst))
        elif moving:
            envs.append((moving[-1], a, share, dst))
        else:
            still.setdefault(dst, []).append((a, share))
    return still, lfos, envs


def env_knobs(p, env):
    """a mod envelope's four times and levels from one of the Circuit's three"""
    a, d, s, r = p[env + 1:env + 5]
    sus = (s / 127.0) ** 2 if env == ENV1 else s / 127.0
    return time_knob(attack_s(a)), time_knob(decay_s(d)), clamp(127 * sus, 0, 127), time_knob(decay_s(r))


def to_knit(p, bpm=120, vel=100):
    """{TP_*: value} for a knit track, a list of notes on what did not carry over, and the gain its fader takes on top
    (what TP_VOLUME has no room for). vel: the velocity its notes mostly have (what the velocity moves in the patch
    stands there)"""
    p = resolve(p)
    notes = []
    v = {TP.ENGINE: 0}
    still, lfos, envs = routes(p, vel)

    def at_rest(dst, law=lambda a: a):
        return sum(law(a) * share for a, share in still.get(dst, []))

    if any(d in still for d in (D_L1, D_L2, D_NOISE, D_RES)):       # levels and resonance a route holds up or down
        q = bytearray(p)
        for d, at in ((D_L1, MIX_O1), (D_L2, MIX_O2), (D_NOISE, MIX_NOISE), (D_RES, F_RES)):
            q[at] = clamp(q[at] + at_rest(d) * 2, 0, 127)
        p = bytes(q)
    top, semis, b_is, a_is = oscillators(p, v, notes)
    semis += at_rest(D_PITCH, depth_semis) + at_rest(D_P1 if a_is != 2 else D_P2, depth_semis)

    # the filter: where it rests, and how far its envelope takes it
    kind = min(p[F_TYPE], 5)
    two = kind in (1, 3, 5)
    freq = p[F_FREQ] + at_rest(D_CUT, depth_steps)
    rest = f0_oct(freq)
    amount = depth_steps(p[F_ENV2] - 64) * env_vel(p[ENV2], vel)
    reach = f0_oct(freq + amount) - rest                  # octaves, signed
    peak_level = max(1.0 if p[ENV2 + 1] < 100 else 0.8, 0.5)
    cut_top = max(rest, rest + reach * peak_level)
    v[TP.FTYPE] = (FT.LP12, FT.LP24, FT.BP12, FT.BP12, FT.HP12, FT.HP12)[kind]
    v[TP.CUT] = clamp(cut_knob(rest), 0, 127)
    v[TP.KTRK] = clamp(p[F_TRACK], 0, 127)
    if p[F_ROUTING] == 2:
        v[TP.CUT], v[TP.FTYPE], reach = 127, FT.LP12, 0.0
        notes.append("oscillators past the filter: the filter open")
    hi = interp(RES_HI_DB, 2 ** f0_oct(p[F_FREQ])) * (0.4 if kind >= 4 else 0.3 if kind >= 2 else 1.0)
    q = interp(tuple((r, math.log(x)) for r, x in (RES_Q2 if two else RES_Q1)), p[F_RES])
    q = 0.74 + (math.exp(q) - 0.74) * lin(interp(QNORM_DB, p[F_QNORM]) + hi)
    if kind == 1:
        q = q * q / 0.7071                                # (knit's lp24: one section with the resonance, one flat)
    elif two:
        q = q * 1.55                                      # (one section as narrow as two)
    v[TP.RES] = res_knob(q)
    if kind == 3:                                         # (a steeper band-pass: the low cut under it)
        v[TP.HPF] = log_knob(2 ** rest * 0.35, 20, 6.64)
    if kind == 5 and reach == 0 and 2 ** rest > 40:       # (the other 12 dB of a 24 dB high-pass: the low cut)
        v[TP.HPF] = log_knob(2 ** rest * 0.8, 20, 6.64)
    w = note_velocity(p, vel) / 127.0
    under = max(LOG_50 - rest, 0.0) if reach > 0 else 0.0     # (knit's filter stops at 50 Hz: the reach from there)
    want = reach - min(under, reach) if reach > 0 else reach
    fenv = want * 64.0 / 6.0 / (0.5 + 0.5 * w)
    v[TP.FENV] = clamp(64 + fenv, 0, 127)
    more = want - (v[TP.FENV] - 64) * 6.0 / 64.0 * (0.5 + 0.5 * w)       # past what TP_FENV reaches: a mod envelope

    # envelopes
    a, d, s, r = p[ENV1 + 1:ENV1 + 5]
    v[TP.A], v[TP.D], v[TP.R] = time_knob(attack_s(a)), time_knob(decay_s(d)), time_knob(decay_s(r))
    v[TP.S] = clamp(127 * (s / 127.0) ** 2, 0, 127)       # (the amp's sustain: the square of its setting)
    a, d, s, r = p[ENV2 + 1:ENV2 + 5]
    v[TP.FA], v[TP.FD], v[TP.FS], v[TP.FR] = (time_knob(attack_s(a)), time_knob(decay_s(d)), clamp(s, 0, 127),
                                              time_knob(decay_s(r)))
    # voice mode and glide (none in Poly); a glide's time constant, ms = knob ^ 2 / 8
    v[TP.VMODE] = {0: VM.MONO, 1: VM.LEGATO}.get(p[POLY], VM.POLY)
    glide = 185.0 * 2 ** ((p[PORTA] - 100) / 11.7) / 2.3 if p[PORTA] and p[POLY] < 2 else 0.0
    v[TP.PORTA] = clamp(math.sqrt(glide * 8), 0, 127)

    gain = drive(p, v, notes, cut_top, v[TP.K1CUT] < 64 or v[TP.O2WAVE] < O2W.TRI and v[TP.X2] > 64)
    v.update(chorus(p, bpm))
    mods(p, v, notes, bpm, lfos, envs, semis, more, a_is, b_is, freq)

    # the level: a full oscillator at knob 84, 0 dB
    gain += db(top) + (p[PRE_FX] - 64) + (min(p[POST_FX], 76) - 64) + interp(RES_DB, p[F_RES])
    gain -= db(1.0 - 0.6 * v[TP.RES] / 127.0)             # (the voice takes this off for its resonance)
    if kind in (2, 3):
        gain += -3.0 if kind == 2 else -6.0
        gain += db(q / 0.74) * 0.8
    gain += db(chorus_gain(p))
    v[TP.VOLUME] = clamp(LEVEL * lin(gain) ** 0.5, 1, 127)
    eq = [f"{n} {'+' if p[EQ + 2 * i + 1] > 64 else '-'}" for i, n in enumerate(("bass", "mid", "treble"))
          if abs(p[EQ + 2 * i + 1] - 64) > 12]
    if eq:
        notes.append("EQ left out (" + ", ".join(eq) + ")")
    return v, notes, lin(gain) / (v[TP.VOLUME] / LEVEL) ** 2


# TP_VOLUME of a full oscillator, everything else neutral. On a Circuit Tracks (calibration set 7, the project compressor
# off) one is 16 dB under a full-scale drum sample at the same mixer level; 67 has it 9 dB under, between that and the
# balance the first songs were heard with
LEVEL = 67


def mods(p, v, notes, bpm, lfos, envs, semis, more, a_is, b_is, freq):
    """knit's LFO and its two mod envelopes: what the patch needs most"""
    both = lambda dst: (dst == D_PITCH or dst == (D_P1 if a_is == 1 else D_P2) and a_is
                        or not a_is and dst == (D_P1 if b_is == 1 else D_P2))
    b_pitch = (D_P1 if b_is == 1 else D_P2) if b_is and a_is else -1
    shape_a = v[TP.E1] >= 64 and a_is
    pw = {D_PW1: 1, D_PW2: 2}
    want = []                                             # (strength, target ME_*, amount -1 .. 1, times)

    def cut_oct(depth, share):
        return f0_oct(freq + depth_steps(depth) * share) - f0_oct(freq)

    if abs(more) > 0.2:
        want.append((99.0, ME.CUT, more / CUT_OCT, env_knobs(p, ENV2)))
    if abs(semis) > 0.02:                                 # semitones no octave takes: a pitch that stands there
        want.append((90.0, ME.PITCH, semis / 12.0, (0, 0, 127, 146)))
    for src, depth, share, dst in envs:
        env = SRC_ENV[src]
        t = env_knobs(p, env)
        if env == ENV3 and delay_s(p[ENV3]) > 0.05:
            notes.append("envelope 3's delay left out")
        if both(dst):
            x = depth_semis(depth) * share
            want.append((abs(x) * 3, ME.PITCH, x / 12.0, t))
        elif dst == b_pitch:
            x = depth_semis(depth) * share
            if abs(x) >= 1:
                want.append((abs(x) * 2, ME.INTERVAL, x / 48.0, t))
        elif dst == D_CUT:
            x = cut_oct(depth, share)
            want.append((abs(x) * 3, ME.CUT, x / CUT_OCT, t))
        elif dst in (D_VS1, D_VS2) and v[TP.KSYNC] and (dst == D_VS1) == (b_is == 1):
            x = 12 * math.log2(max(1 + depth * share / 8.0, 0.25))
            want.append((abs(x), ME.INTERVAL, x / 48.0, t))
        elif dst in pw and (pw[dst] == a_is and shape_a or pw[dst] == b_is and v[TP.O2SHAPE] >= 64):
            x = depth * share / 64.0
            want.append((abs(x) * 4, ME.WAVE if pw[dst] == a_is else ME.O2SHAPE, x, t))
        elif dst in (D_L1, D_L2) and (dst == D_L1) == (b_is == 1) and b_is:
            want.append((abs(depth) * share / 16.0, ME.OSC2, depth * share / 64.0 * v[TP.X2] / 127.0, t))
        elif dst == D_NOISE:
            want.append((abs(depth) * share / 16.0, ME.NOISE, depth * share / 64.0, t))
        elif dst == D_RES:
            want.append((abs(depth) * share / 16.0, ME.RES, depth * share / 64.0, t))
    want = sorted((x for x in want if x[0] >= 0.25), key=lambda x: -x[0])
    for i, (_, target, amount, t) in enumerate(want[:2]):
        at = TP.ME0 + i * ME.N
        for f, x in zip((ME.TGT, ME.A, ME.D, ME.S, ME.R), (target,) + tuple(t)):
            v[at + f] = x
        v[at + ME.AMT] = clamp(64 + 63 * amount, 0, 127)
    left = len(want[2:])

    v[TP.LTYPE] = LT.OFF
    best = None
    for src, depth, share, dst in lfos:
        lfo, up = SRC_LFO[src]
        half = 0.5 * share                                # (either way about its middle)
        if both(dst):
            x = abs(depth_semis(depth)) * half
            c = (x * 6, "pitch", depth_semis(depth) * half)
        elif dst == b_pitch:
            x = depth_semis(depth) * half
            c = (abs(x) * 5, "pitch2", x)
        elif dst == D_CUT:
            x = (cut_oct(depth, half) - cut_oct(-depth, half)) / 2 if not up else cut_oct(depth, share) / 2
            c = (abs(x) * 3, "cut", x)
        elif dst in pw and (pw[dst] == a_is and shape_a or pw[dst] == b_is and v[TP.O2SHAPE] >= 64):
            x = depth * half / 64.0
            c = (abs(x) * 6, "wave" if pw[dst] == a_is else "shape2", x)
        elif dst in (D_L1, D_L2):
            x = depth * share / 64.0
            c = (abs(x) * 2, "level", x)
        else:
            left += 1
            continue
        if c[0] >= 0.1:
            left += best is not None
            if best is None or c[0] > best[0]:
                best = c + (lfo,)
    if best:
        _, what, x, lfo = best
        wave = p[lfo]
        v[TP.LSPEED] = lfo_speed(lfo_hz(p, lfo, bpm), bpm)
        fade = delay_s(p[lfo + 3])
        fade_in = clamp(64 - fade * 64 / 3.0, 0, 64) if fade > 0.05 and not p[lfo + 7] >> 4 & 1 else 64
        if wave > 3:
            notes.append(f"LFO wave {wave} as random steps")
        if what == "level" or what == "pitch" and abs(x) <= 1.0 and wave <= 3:
            v[TP.LTYPE], v[TP.LX] = LT.WOBBLE, fade_in
            v[TP.LX2] = {0: 0, 1: 0, 2: 1, 3: 3}.get(wave, 0)
            v[TP.LAMT] = clamp(64 + 63 * x, 0, 127) if what == "pitch" else 64
            v[TP.LDEST] = clamp(64 + 63 * min(abs(x), 1.0), 0, 127) if what == "level" else 64
        else:
            v[TP.LTYPE] = LT.WAVE
            dest, ctl, full = {"pitch": (LD.AMP, 1, 12.0), "cut": (LD.FILTER, 0, CUT_OCT), "wave": (LD.SYNTH, 0, 1.0),
                               "pitch2": (LD.SYNTH, 8, 1.0), "shape2": (LD.SYNTH, 9, 1.0)}[what]
            v[TP.LAMT] = clamp(64 + 63 * x / full, 0, 127)
            v[TP.LDEST] = dest + (0 if p[lfo + 7] & 2 else LD.FREE)     # (key sync: from each note)
            v[TP.LX] = ctl
            v[TP.LX2] = {0: 1, 1: 1, 2: 3, 3: 0}.get(wave, 4)
    if left:
        notes.append(f"{left} weaker modulation route{'s' if left > 1 else ''} left out")
