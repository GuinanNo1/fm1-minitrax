#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""ct2mtx: a Novation Circuit Tracks pack (.circuittrackspack) for MiniTraxFM on the M-VAVE FM-1.

    ct2mtx.py PACK.circuittrackspack [-o OUT.mtxpack] [--projects 1,4,9] [--max-len 1.5] [--fill] [--no-alt] [--wav]

Out: OUT.mtxpack, a MiniTraxFM backup (fm1-base's backup file: the eight project slots, and the sample bank as its
"LSMP" section): restore it from MiniTraxFM's backup page. Beside it OUT.txt, the report: what was converted, what was
approximated, what was left out.

What goes where
  Synth 1, Synth 2, MIDI 1, MIDI 2  -> tracks 1-4, knit voices (Synth 1/2 from the project's own patches; MIDI 1/2,
                                       which played other instruments, a plain knit sound by their register)
  Drum 1-4                          -> tracks 5-8, sample kits: key 1 the track's sample, keys 2-11 the other samples
                                       its steps pick (sample flips), one choke group (a hit cuts the last)
  samples                           -> the bank: only those the converted projects play, at 22050 Hz (4-bit ADPCM:
                                       about 19 s in all), none longer than --max-len (--fill: longer ones too while
                                       there is room, most played first); one left out is replaced by
                                       an alternate from a small synthesised pool by its name's category ("kick",
                                       "OH" ...), unless --no-alt
  patterns, chains, scenes          -> MiniTraxFM patterns (256 steps), scenes and the song: a chain becomes one
                                       pattern, on a finer grid where its notes' micro-steps need one
  up to eight projects (MiniTraxFM's slots): --projects picks them (pack slots from 1), else the first eight with
  notes in them.

Needs the host simulator (./build.sh --host: app/build/host/minitrax_host); it writes the projects with the firmware's
own code (tools/ct2mtx/README.md).
"""
import argparse
import collections
import copy
import math
import os
import struct
import subprocess
import sys
import tempfile
import wave
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "tools"))
import ctpack  # noqa: E402
import fxmap  # noqa: E402
import circuitpatch  # noqa: E402
import knitmap  # noqa: E402
import pool  # noqa: E402
from consts import LT, TP, DP, tp_drum, DM_SAMPLE, PM_CHOKE1, SC_MULTIPLY, AUX_FX1, AUX_FX2, \
    RV_LUSH_S, NSTEP, NPATT, NSCENE, NSONG, NDRUM, SN, \
    NSMP_FACT_HOST, TS_HALF, TS_1, TS_2, TS_4, VM  # noqa: E402
import sampleio as sio  # noqa: E402
import loom_samples as ls  # noqa: E402

RATE = 22050
NPROJ = 8
POOL = 26                                # the 4 KB blocks a pack's songs and presets may take of the FM-1's 30 (app.h
#                                          APP_STORE_POOL_N): the rest is room for a save, which writes the new copy first
HOST = os.path.join(REPO, "app", "build", "host", "minitrax_host")
TRACK_NAMES = ["synth 1", "synth 2", "midi 1", "midi 2", "drum 1", "drum 2", "drum 3", "drum 4"]
# the Circuit's pattern sync rates (index 0..7) as sixteenths a step, and MiniTraxFM's track scale for each
SYNC_16THS = {0: 1 / 3, 1: 0.5, 2: 2 / 3, 3: 1.0, 4: 4 / 3, 5: 2.0, 6: 8 / 3, 7: 4.0}
SYNC_SCALE = {0: TS_HALF, 1: TS_HALF, 2: TS_1, 3: TS_1, 4: TS_1, 5: TS_2, 6: TS_2, 7: TS_4}
SYNC_NAME = {0: "1/32T", 1: "1/32", 2: "1/16T", 3: "1/16", 4: "1/8T", 5: "1/8", 6: "1/4T", 7: "1/4"}


class Report:
    def __init__(self):
        self.lines = []

    def __call__(self, s=""):
        self.lines.append(s)

    def text(self):
        return "\n".join(self.lines) + "\n"


# ---------------------------------------------------------------------------------------------------- patterns ---

def circuit_track_patterns(ncs, t):
    """track t (0..7: S1 S2 M1 M2 D1..D4)'s eight patterns"""
    if t < 2:
        return ncs.synth_patterns[t * 8:(t + 1) * 8]
    if t < 4:
        return ncs.midi_patterns[(t - 2) * 8:(t - 1) * 8]
    return ncs.drum_patterns[(t - 4) * 8:(t - 3) * 8]


def lock_steps(pat):
    """a drum pattern's recorded Pitch and Decay moves put on its steps: step.locks, [(micro-step, name, value)]. A lane
    has six places a step whatever the pattern's length (RosettaGM's hardware test); the parser spreads its 192 over the
    pattern's steps, so its positions are turned back into places first"""
    n = pat.settings.playback_end + 1
    per = 192 // n if n > 0 else 6
    for st in pat.steps:
        st.locks = []
    for name in ("pitch", "decay"):
        for pos, v in sorted(pat.param_locks.get(name, {}).items()):
            at = int(round(pos * per))
            if at // 6 < len(pat.steps):
                pat.steps[at // 6].locks.append((at % 6, name, v))


def pattern_steps(pat, warn):
    """a Circuit pattern's steps as they play once, forwards (start..end); its rate"""
    st = pat.settings
    a, b = st.playback_start, st.playback_end
    if b < a:
        a, b = b, a
    a, b = max(0, a), min(31, b)
    if hasattr(pat, "param_locks"):
        lock_steps(pat)
    steps = list(pat.steps[a:b + 1])
    if st.playback_direction == 1:
        steps.reverse()
    elif st.playback_direction in (2, 3):
        warn(f"a pattern plays {'ping-pong' if st.playback_direction == 2 else 'random'}: converted forwards")
    rate = st.sync_rate if st.sync_rate in SYNC_16THS else 3
    return steps, rate


def chain_sequence(ncs, t, start, end, warn):
    """a track's chain start..end as one run of steps and its rate (the first pattern's: a chain of mixed rates is
    warned about and plays at it)"""
    pats = circuit_track_patterns(ncs, t)
    if end < start:
        start, end = end, start
    seq, rate = [], None
    for p in range(start, end + 1):
        steps, r = pattern_steps(pats[p], warn)
        if rate is None:
            rate = r
        elif r != rate:
            warn(f"{TRACK_NAMES[t]}: a chain mixes rates ({SYNC_NAME[rate]} and {SYNC_NAME[r]}): all at "
                 f"{SYNC_NAME[rate]}")
        seq.extend(steps)
    return seq, rate if rate is not None else 3


SURE = False
KNIT = False                             # Synth 1 / 2 on knit, not on the engine "circuit" (--knit)


def prob_cond(p):
    """the Circuit's probability 0..7 (7 = always) as a condition (0 always, 1..99 a chance)"""
    return 0 if p >= 7 or SURE else max(1, min(99, int(round((p + 1) * 12.5))))


class Ev:
    """one MiniTraxFM step being built"""
    __slots__ = ("notes", "vel", "len", "nudge", "cond", "key", "comp", "cval", "ties")

    def __init__(self):
        self.notes, self.vel, self.len, self.nudge, self.cond = [], 0, 0, 0, 0
        self.key, self.comp, self.cval, self.ties = 0, 0, 0, []


def place(evs, pos_ticks, nsteps):
    """the step and nudge a position in ticks (24 a step) lands on: within -12..12 of a step"""
    pos_ticks = int(round(pos_ticks))
    st = int(math.floor((pos_ticks + 11) / 24.0))   # (half a step late stays on its step: +12 is a nudge it can take)
    nud = pos_ticks - st * 24
    st %= nsteps
    ev = evs.setdefault(st, Ev())
    return ev, nud


def len_code(q):
    """quarter steps to pattern.h's step length code"""
    q = max(1, int(round(q)))
    return q if q <= 64 else min(112, (q + 3) // 4 + 48)


def keep4(notes, root):
    """a step's notes (NCSNote) as MIDI notes, at most SN of them: when there are more (the Circuit holds six), the
    lowest and the highest (the bass and the top line), then the loudest of the rest (the lower on a tie)"""
    best = {}
    for n in notes:
        m = max(1, min(127, n.note_number - 12 + root))
        best[m] = max(best.get(m, 0), n.velocity)
    ms = sorted(best)
    if len(ms) <= SN:
        return ms
    keep = [ms[0], ms[-1]]
    rest = sorted(ms[1:-1], key=lambda m: (-best[m], m))
    return sorted(keep + rest[:SN - 2])


def last_struck(notes, kept, root):
    """a mono patch's chord, its kept notes in the order they strike: the one stored last stays heard (Ian's recording of Da Funk,
    Project 9, on a Circuit Tracks); the others are held under it"""
    last = max(1, min(127, notes[-1].note_number - 12 + root))
    if len(kept) < 2:
        return kept
    if last not in kept:                     # (one of more than SN: in place of the highest, the lowest being the one that returns)
        kept = kept[:-1] + [last]
    return [m for m in kept if m != last] + [last]


def tied_notes(pr):
    """the notes a tie goes on into, by the pack's step (its id): {id: {note number}}. A tied note carries on into the same
    note where it ends (or up to a step later), in the next pattern or scene too, so that one isn't struck again. Parts
    whose track is muted hold nothing"""
    into = {}
    all_parts(pr, lambda parts: tie_run(pr, parts, into) or parts)
    return into


def tie_run(pr, parts, into):
    """tied_notes for parts played one after another, round and round"""
    runs = [[chain_sequence(pr.ncs, t, a, b, lambda s: None) for t, (a, b) in enumerate(chains)] for chains, *_ in parts]
    for t in range(4):
        held, at = {}, 0.0                       # held: note -> where its tie ends
        for i in list(range(len(parts))) * 2:    # (the song goes round)
            span = max(len(s) * SYNC_16THS[r] for s, r in runs[i]) or 16
            dur = math.ceil(span / 16.0) * 16 if len(parts) > 1 else span
            seq, rate = runs[i][t]
            k16 = SYNC_16THS[rate]
            if parts[i][1] >> t & 1:
                held = {}
            elif seq:
                for m in range(int(math.ceil(dur / k16 - 1e-9))):
                    s = seq[m % len(seq)]
                    if s is None or not s.assigned_note_mask:
                        continue
                    on = [n for k, n in enumerate(s.notes) if s.assigned_note_mask >> k & 1 and n.note_number > 0]
                    for n in sorted(on, key=lambda n: n.delay):
                        pos = at + (m + n.delay / 6.0) * k16
                        end = held.pop(n.note_number, None)
                        if end is not None and end - 0.01 < pos < end + k16 - 0.01:
                            into.setdefault(id(s), set()).add(n.note_number)
                        if n.gate & 0x80:
                            held[n.note_number] = pos + (n.gate & 0x7F) / 6.0 * k16
            at += dur


def synth_events(seq, scale16, root, stats, nsteps, tied, mono=False):
    """a synth / MIDI track's run of steps (each scale16 MiniTraxFM steps long; nsteps of those in all) as MiniTraxFM
    steps. A Circuit step's notes each have a micro-step of their own: those at the same one go together"""
    evs = {}
    for i, s in enumerate(seq):
        if s is None or not s.assigned_note_mask:
            continue
        at = {}
        for k, n in enumerate(s.notes):
            if s.assigned_note_mask >> k & 1 and n.note_number > 0:
                at.setdefault(n.delay, []).append(n)
        for delay, notes in sorted(at.items()):
            ev, nud = place(evs, (i * 24 + delay * 4) * scale16, nsteps)
            if not ev.notes:
                ev.nudge = nud
            elif nud != ev.nudge:        # (notes of two times on one step: one nudge a step, those on the grid keep
                stats["timing_merged"] += len(notes)   # theirs)
                if nud == 0:
                    ev.nudge = 0
            kept = keep4(notes, root)
            if mono:
                kept = last_struck(notes, kept, root)
            stats["notes_dropped"] += len(set(max(1, min(127, n.note_number - 12 + root)) for n in notes)) - len(kept)
            for m in kept:
                if m in ev.notes:
                    continue
                if len(ev.notes) < SN:
                    ev.notes.append(m)
                else:
                    stats["notes_dropped"] += 1
            for n in notes:
                m = max(1, min(127, n.note_number - 12 + root))
                if n.note_number in tied.get(id(s), ()) and m in ev.notes and m not in ev.ties:
                    ev.ties.append(m)
            ev.vel = max(ev.vel, max(n.velocity for n in notes))
            gate = max(n.gate & 0x7F for n in notes) + (6 if any(n.gate & 0x80 for n in notes) else 0)
            ev.len = max(ev.len, len_code(gate * 4.0 / 6.0 * scale16))
            ev.cond = prob_cond(s.probability)
    return evs


EVEN_ROLLS = {(0, 3): 2, (0, 2, 4): 3, (0, 1, 2, 3, 4, 5): 6}     # the micro-steps a multiply trick plays as they are


def drum_events(seq, scale16, key_of, stats, nsteps):
    """a drum track's run of steps (as synth_events'). A step's roll is the multiply trick where a step is as long as the
    Circuit's; on a finer grid each of its hits has a step"""
    evs = {}
    hits = []                            # (micro-step, step, the hits it stands for)
    for i, s in enumerate(seq):
        if s is None or not s.active:
            continue
        bits = [b for b in range(6) if (s.micro_hits & 0x3F or 1) >> b & 1]
        hits += [(bits[0], i, bits)] if scale16 <= 1 else [(b, i, [b]) for b in bits]
    # the hits on the grid first, then the late ones around them (a late hit never takes a step's own hit's place)
    for first, i, bits in sorted(hits, key=lambda h: (h[0] != 0, h[1], h[0])):
        s = seq[i]
        key = key_of(s.play)
        if not key:
            stats["hits_silent"] += 1
            continue
        pos = int(round((i * 24 + first * 4) * scale16))
        ev, nud = place(evs, pos, nsteps)
        if ev.key:                       # the next step has its own hit: this late one as late as its own step allows
            st0 = int(math.floor(pos / 24.0)) % nsteps
            alt = evs.get(st0)
            if alt is None or not alt.key:
                ev = evs.setdefault(st0, Ev())
                nud = min(12, pos - int(math.floor(pos / 24.0)) * 24)
                stats["hits_early"] += 1
            else:
                stats["hits_merged"] += 1
                continue
        ev.key = key
        ev.vel = max(1, s.velocity)
        ev.nudge = nud
        ev.cond = prob_cond(s.probability)
        if len(bits) > 1:
            ev.comp, ev.cval = SC_MULTIPLY, min(8, len(bits) - 1)
            if tuple(bits) not in EVEN_ROLLS:
                stats["rolls_approx"] += 1
    return evs


GRIDS = ((4.0, TS_4), (2.0, TS_2), (1.0, TS_1), (0.5, TS_HALF))   # a MiniTraxFM step's sixteenths, and its scale
MISTIMED = ("timing_merged", "hits_early", "hits_merged", "rolls_approx")


def grid_events(t, seq, k16, coarsest, n16, root, key_maps, stats):
    """a run of steps, each k16 sixteenths, in a pattern n16 sixteenths long: (steps, scale, events) on the coarsest grid
    that gives every note and hit its own time (a MiniTraxFM step has one time, a Circuit step six micro-steps); and
    whether it plays straight (swing moves a sixteenth's steps; an eighth's or longer, and what lies between, stay)"""
    best = None
    for g, scale in GRIDS:
        nst = int(math.ceil(n16 / g - 1e-9))
        if g > coarsest or nst > NSTEP:
            continue
        st = collections.Counter()
        evs = events_for(t, seq, k16 / g, root, key_maps, st, max(1, nst))
        if scale == TS_HALF:             # (the firmware halves a nudge there)
            for e in evs.values():
                e.nudge = max(-12, min(12, 2 * e.nudge))
        bad = sum(st[k] for k in MISTIMED)
        if best is None or bad < best[0]:
            best = (bad, max(1, nst), scale, evs, st)
        if not bad:
            break
    for k, v in best[4].items():
        stats[k] += v
    return best[1:4] + (k16 >= 2,)


# ------------------------------------------------------------------------------------------------- the layout ---

class Layout:
    """MiniTraxFM's patterns, scenes and song for one project, built from the Circuit's scenes and chains"""

    def __init__(self, rep, masks=()):
        self.rep = rep
        self.masks = masks                          # the mutes each scene has
        self.pats = [[] for _ in range(8)]          # per track: (len, scale, evs, straight) in slot order
        self.keys = [{} for _ in range(8)]          # per track: pattern content hash -> slot
        self.scenes = {}                            # its number (from 0): (8 slots (0-based), the tracks muted (bits))
        self.song = []                              # (scene index, bars)
        self.full = set()

    def pattern(self, t, length, scale, evs, straight=False):
        """the slot of a track's pattern, one it has already when it is the same (straight: the swing leaves it alone)"""
        h = (length, scale, straight, tuple(sorted((k, tuple(e.notes), e.vel, e.len, e.nudge, e.cond, e.key, e.comp, e.cval,
                                                    tuple(e.ties)) for k, e in evs.items())))
        if h in self.keys[t]:
            return self.keys[t][h]
        if len(self.pats[t]) >= NPATT:
            if t not in self.full:
                self.rep(f"  ! {TRACK_NAMES[t]}: more than {NPATT} different patterns; the rest replay pattern 8")
                self.full.add(t)
            return NPATT - 1
        self.pats[t].append((length, scale, evs, straight))
        self.keys[t][h] = len(self.pats[t]) - 1
        return self.keys[t][h]

    def scene(self, part, slots, bars, first):
        """a scene of the project under its own number, or (first False) more of a long one, in 17 to 32; the chain's go in the song"""
        _, mute, number, extra = part
        if number is not None:
            mute = self.masks[number]               # (Mute Recall off: kept, and left alone by the FM-1)
        if first:
            at = number or 0
        else:
            free = 1 if number is None else 16
            at = next((k for k, sc in self.scenes.items() if k >= free and sc == (tuple(slots), mute)),
                      max([free] + [k + 1 for k in self.scenes]))
            if at >= NSCENE:
                self.rep(f"  ! scene {(number or 0) + 1} is too long for the scenes left: its end is missing")
                return False
            self.rep(f"  ! scene {(number or 0) + 1} is longer than a pattern can be: more of it in scene {at + 1}")
        self.scenes[at] = (tuple(slots), mute)
        if extra:
            return True
        if len(self.song) >= NSONG:
            self.rep(f"  ! the scene chain is longer than {NSONG} parts: cut there")
            return False
        self.song.append((at, max(1, min(64, bars))))
        return True


def build_layout(pr, key_maps, rep, stats):
    ncs = pr.ncs
    root = ncs.project_settings.scale_root % 12
    warned = set()

    def warn(s):
        if s not in warned:
            warned.add(s)
            rep(f"  ~ {s}")

    lay = Layout(rep, [pr.scene_mask(i) for i in range(len(ncs.scenes))])
    mono = [t < 2 and not KNIT and pr.patches[t][32] < 2 for t in range(4)]
    key_maps = [*key_maps, tied_notes(pr), mono]     # (after the four drum tracks' maps)
    for part, drum in zip(all_parts(pr), drum_parts(pr)):
        chains = part[0]
        seqs = [chain_sequence(ncs, t, a, b, warn) for t, (a, b) in enumerate(chains)]
        seqs = seqs[:4] + [(steps, seqs[4 + d][1]) for d, steps in enumerate(drum)]
        dur16 = [len(s) * SYNC_16THS[r] for s, r in seqs]
        span = max(dur16) if dur16 else 16
        fits = all(len(s) <= NSTEP for s, _ in seqs)
        if fits:
            slots = []
            for t, (s, r) in enumerate(seqs):
                if r in (0, 2, 4, 6):
                    warn(f"{TRACK_NAMES[t]}: triplet rate {SYNC_NAME[r]} played straight")
                    evs = events_for(t, s, 1.0, root, key_maps, stats, max(1, len(s)))
                    slots.append(lay.pattern(t, max(1, len(s)), SYNC_SCALE[r], evs))
                    continue
                k16 = SYNC_16THS[r]
                slots.append(lay.pattern(t, *grid_events(t, s, k16, k16, max(1, len(s)) * k16, root, key_maps, stats)))
            lay.scene(part, slots, int(math.ceil(span / 16.0)), True)
        else:
            # longer than a pattern can be: everything on a sixteenth grid in 4-bar blocks, each track looping its own run
            blocks = int(math.ceil(span / 64.0))
            for t, (s, r) in enumerate(seqs):
                if r not in (1, 3, 5, 7):
                    warn(f"{TRACK_NAMES[t]}: rate {SYNC_NAME[r]} in a long chain set on sixteenths")
            for bk in range(blocks):
                n16 = int(min(64, math.ceil(span - bk * 64)))
                slots = []
                for t, (s, r) in enumerate(seqs):
                    k16 = SYNC_16THS[r]
                    run = len(s) * k16
                    if not s or run <= 0:
                        slots.append(lay.pattern(t, n16, TS_1, {}))
                        continue
                    # the steps of this track that start within the block (the run looping from the scene's start)
                    m0 = int(math.ceil(bk * 64 / k16 - 1e-9))
                    m1 = int(math.ceil((bk * 64 + n16) / k16 - 1e-9))
                    sub = [s[m % len(s)] for m in range(m0, m1)]
                    slots.append(lay.pattern(t, *grid_events(t, sub, k16, 1.0, n16, root, key_maps, stats)))
                if not lay.scene(part, slots, int(math.ceil(n16 / 16.0)), not bk):
                    break
    return lay


def events_for(t, seq, scale16, root, key_maps, stats, nsteps):
    if t < 4:
        return synth_events(seq, scale16, root, stats, max(1, nsteps), key_maps[4], key_maps[5][t])
    km = key_maps[t - 4]
    return drum_events(seq, scale16, lambda p: km.get(p, 0), stats, max(1, nsteps))


# ---------------------------------------------------------------------------------------------------- samples ---

def trim(frames, rate):
    """the tail under -60 dB off, and a 5 ms fade at the cut"""
    thr = 0.001 * max(1e-9, max((abs(v) for v in frames), default=0))
    end = len(frames)
    while end > 1 and abs(frames[end - 1]) < thr:
        end -= 1
    out = frames[:end]
    f = min(len(out), int(0.005 * rate))
    for i in range(f):
        out[len(out) - f + i] *= 1.0 - (i + 1) / float(f)
    return out


def scene_parts(pr, order):
    return [([(pr.ncs.scenes[i].track_chains[t].start, pr.ncs.scenes[i].track_chains[t].end) for t in range(8)],
             pr.scene_mute(i), i, False) for i in order]


def stored_scenes(pr):
    return [i for i in range(len(pr.ncs.scenes)) if pr.scene_saved(i)]


def song_part_scenes(pr):
    """the Circuit's parts in playing order (each scene of the scene chain, or the pattern chains alone): 8 chains each,
    the tracks muted in it (bits), its scene's number (None: no scenes) and False (all_parts)"""
    ncs, stored = pr.ncs, stored_scenes(pr)
    if stored:
        a, b = ncs.scene_chain.start, ncs.scene_chain.end
        if b < a:
            a, b = b, a
        return scene_parts(pr, [i for i in range(a, b + 1) if i in stored] or stored[:1])
    return [([(c.start, c.end) for c in ncs.pattern_chains], 0, None, False)]


def all_parts(pr, run=lambda parts: parts):
    """every scene the project stores: the chain's (song_part_scenes), then the others, their last item True. What goes on from
    one part into the next (a tie, a held knob) is worked out in the order they play by run(parts), one result a part: the
    chain, and for the others all the scenes left to right"""
    chain, stored = song_part_scenes(pr), stored_scenes(pr)
    has = {p[2] for p in chain}
    line = [(*p[:3], p[2] not in has) for p in scene_parts(pr, stored)]
    more = [x for x, p in zip(run(line), line) if p[3]] if any(p[3] for p in line) else []
    return [*run(chain), *more]


def drum_rate(pitch):
    """a drum's Pitch knob (0..127, 64 as recorded) as a playback speed: straight in the value, as measured on a
    Circuit Tracks to 0.1 % (RosettaGM, circuit-tracks-file-formats.md, "Drum knobs, measured")"""
    return 0.25 + 0.75 * max(0, min(127, pitch)) / 64.0


def drum_semis(pitch):
    return 12.0 * math.log2(drum_rate(pitch))


# a drum's Decay knob: seconds to fall 30 dB, measured the same way up to 88; from there on RosettaGM's estimate
DECAY_S = ((0, .062), (8, .083), (16, .106), (24, .148), (32, .188), (40, .257), (48, .337), (56, .444), (64, .61),
           (72, .778), (80, 1.078), (88, 1.381), (96, 1.8), (126, 4.9))


def key_decay(decay):
    """a drum's Decay knob as a kit key's (its fall to -60 dB: 1 ms x 2^(v x 13.29 / 127); 127 none)"""
    if decay >= 127:
        return 127
    for (a, x), (b, y) in zip(DECAY_S, DECAY_S[1:]):
        if decay <= b:
            secs = x * (y / x) ** ((decay - a) / float(b - a))
            break
    return max(1, min(126, int(round(127.0 / 13.2877124 * math.log2(2000.0 * secs)))))


def drum_parts(pr):
    """the song's parts, each the four drum tracks' steps with what every hit plays: step.play, (sample slot, Pitch,
    Decay). A recorded knob move holds until the next one, across steps, patterns and scenes, as on the Circuit"""
    return all_parts(pr, lambda parts: drum_run(pr, parts))


def drum_run(pr, parts):
    """drum_parts for parts played one after another"""
    ncs = pr.ncs
    held = [{"pitch": c.pitch, "decay": c.decay} for c in ncs.drum_configs[:4]]
    out = []
    for chains, mute, *_ in parts:
        seqs = [chain_sequence(ncs, t, a, b, lambda x: None) for t, (a, b) in enumerate(chains)]
        span = max(len(sq) * SYNC_16THS[r] for sq, r in seqs) or 16
        part = []
        for d in range(4):
            seq, rate = seqs[4 + d]
            run = len(seq) * SYNC_16THS[rate]
            steps = []
            if mute >> (4 + d) & 1:              # (silent here, but its steps are laid out: as its knobs stand)
                rounds, now = 1, dict(held[d])
            else:                                # (a run that loops in the part: as its second time round)
                rounds, now = 2 if 0 < run < span else 1, held[d]
            for _ in range(rounds):
                steps = []
                for st in seq:
                    st = copy.copy(st)
                    mask = st.micro_hits & 0x3F or 1
                    first = (mask & -mask).bit_length() - 1
                    for at, name, v in st.locks:
                        if at <= first:
                            now[name] = v
                    st.play = (pr.default_drums[d] if st.drum_choice == 0xFF else st.drum_choice, now["pitch"], now["decay"])
                    for at, name, v in st.locks:
                        now[name] = v
                    steps.append(st)
            part.append(steps)
        out.append(part)
    return out


def drum_plays(pr, d, parts=None):
    """drum track d's (slot, Pitch, Decay) -> hits in the scenes"""
    n = {}
    for part in parts or drum_parts(pr):
        for st in part[d]:
            if st.active:
                n[st.play] = n.get(st.play, 0) + 1
    return n


def fine_tunes(projects):
    """sample slot -> the part of a semitone its Pitch asks for past a whole one (-0.5..0.5), at the pitch most of its
    hits have: a kit key tunes in whole semitones, so the bank's copy of the sample is made that much off"""
    n = {}
    for pr in projects:
        parts = drum_parts(pr)
        for d in range(4):
            for (slot, pitch, _), k in drum_plays(pr, d, parts).items():
                n.setdefault(slot, {})
                n[slot][pitch] = n[slot].get(pitch, 0) + k
    out = {}
    for slot, by in n.items():
        st = drum_semis(max(by, key=lambda p: (by[p], -abs(p - 64))))
        out[slot] = st - round(st)
    return out


def audible_seconds(projects):
    """sample slot -> the longest it is ever heard, in seconds of the sample itself (one pitched up runs through more of
    it): a drum track plays one hit at a time (the next cuts it), so a hit
    lasts at most until the track's next hit. Over each project's song (twice round, so the wrap counts too); a sample
    whose track plays nothing after it (a single hit in a song that stops) gets None: all of it"""
    longest = {}
    for pr in projects:
        ncs = pr.ncs
        ms16 = 60000.0 / max(40, min(240, ncs.timing.tempo)) / 4.0
        rounds = []
        all_parts(pr, lambda parts: rounds.append((parts, drum_run(pr, parts))) or parts)
        for d, (parts, drums) in ((d, x) for d in range(4) for x in rounds):
            t = 4 + d
            hits = []                    # (ms, slot, speed)
            at16 = 0.0
            for rnd in range(2):
                for (chains, mute, *_), drum in zip(parts, drums):
                    seqs = [chain_sequence(ncs, k, a, b, lambda x: None) for k, (a, b) in enumerate(chains)]
                    span = max(len(sq) * SYNC_16THS[r] for sq, r in seqs) or 16
                    part16 = math.ceil(span / 16.0) * 16 if len(parts) > 1 else span
                    seq, rate = drum[d], seqs[t][1]
                    k16 = SYNC_16THS[rate]
                    m = 0
                    while seq and not mute >> t & 1 and m * k16 < part16:
                        st = seq[m % len(seq)]
                        if st.active:
                            mask = st.micro_hits & 0x3F or 1
                            bits = [x for x in range(6) if mask >> x & 1]
                            for b in bits:       # (a roll's every hit cuts the one before)
                                hits.append(((at16 + (m + b / 6.0) * k16) * ms16, st.play[0], drum_rate(st.play[1])))
                        m += 1
                    at16 += part16
            hits.sort()
            for i, (ms, slot, speed) in enumerate(hits[:len(hits) // 2 + 1] if hits else []):
                nxt = hits[i + 1][0] if i + 1 < len(hits) else None
                gap = None if nxt is None else (nxt - ms) / 1000.0 * speed
                if slot in longest and longest[slot] is None:
                    continue
                longest[slot] = None if gap is None else max(longest.get(slot) or 0.0, gap)
    return longest


def repeat_samples(pack, projects, specs, rep):
    """--repeat NAME=BARS[:LETTERS]: a long sample that says the same thing every BARS bars kept as its parts, each hit
    again in its turn, so the bank holds a phrase once. LETTERS: the part each turn plays (AAAB: the first three turns
    the first part, the fourth the second letter's own, the turn it first stands at); all A when left out. Its hits
    alone are followed (a part's hit on a step that holds another is left out: that one cuts the sample anyway)"""
    for spec in specs:
        name, _, how = spec.rpartition("=")
        bars, _, letters = how.partition(":")
        slot = next((i for i, n in enumerate(pack.sample_names) if n == name), None)
        s = pack.sample(slot) if slot is not None else None
        if s is None or not bars.replace(".", "", 1).isdigit():
            sys.exit(f"ct2mtx: --repeat {spec}: no sample {name!r} in the pack, or no number of bars")
        tempo = max(40, min(240, projects[0].ncs.timing.tempo))
        n = int(round(float(bars) * 240.0 / tempo * s.rate))
        turns = int(math.ceil(len(s.frames) / float(n) - 0.05))
        letters = (letters or "A" * turns)[:turns]
        part = {}
        for i, c in enumerate(letters):
            if c not in part:
                fr, fade = list(s.frames[i * n:(i + 1) * n]), int(0.005 * s.rate)
                for j in range(min(fade, len(fr))):
                    fr[len(fr) - 1 - j] *= j / float(fade)
                part[c] = len(pack.sample_names)
                pack.sample_names.append(f"{name[:8]} {i + 1}")
                pack._samples[part[c]] = ctpack.Sample(slot=part[c], name=name, rate=s.rate, frames=fr)
        for pr in projects:
            for d in range(4):
                for pat in circuit_track_patterns(pr.ncs, 4 + d):
                    k16 = SYNC_16THS.get(pat.settings.sync_rate, 1.0)
                    step = float(bars) * 16.0 / k16
                    hits = [i for i, st in enumerate(pat.steps) if st.active and
                            (pr.default_drums[d] if st.drum_choice == 0xFF else st.drum_choice) == slot]
                    for h in hits:
                        for i, c in enumerate(letters):
                            at = h + i * step
                            if at != int(at) or at >= len(pat.steps) or (i and pat.steps[int(at)].active):
                                break
                            to, of = pat.steps[int(at)], pat.steps[h]
                            to.active, to.velocity, to.probability = True, of.velocity, of.probability
                            to.micro_hits, to.drum_choice = 1, part[c]
        rep(f"  = {name}: {len(s.frames) / s.rate:.1f} s that repeats every {float(bars):g} bars, kept as "
            f"{len(part)} part{'s' if len(part) != 1 else ''} of {n / s.rate:.2f} s, hit again each time ({letters})")


def used_samples(projects):
    """sample slot -> hits, over the projects (default sample of a drum track counts its own hits)"""
    use = {}
    for pr in projects:
        for d in range(4):
            default = pr.default_drums[d]
            for pat in circuit_track_patterns(pr.ncs, 4 + d):
                for s in pat.steps:
                    if s.active:
                        slot = default if s.drum_choice == 0xFF else s.drum_choice
                        use[slot] = use.get(slot, 0) + 1
            use.setdefault(default, 0)
    return use


BANK_MARGIN = 6 * 1024                   # the bank's layout (a sample's checkpoints in one window) costs a little more
#                                          than sample_bytes adds up: room kept for it


def sample_rates(pack, specs):
    """--rate NAME=HZ: sample name -> the rate its bank copy is kept at"""
    rates = {}
    for spec in specs or []:
        name, _, hz = spec.rpartition("=")
        if name not in pack.sample_names or not hz.isdigit() or int(hz) not in sio.RATES:
            sys.exit(f"ct2mtx: --rate {spec}: no sample {name!r} in the pack, or not one of "
                     f"{', '.join(map(str, sio.RATES))}")
        rates[name] = int(hz)
    return rates


def plan_bank(pack, projects, max_len, alt, rep, fill=False, budget_cut=0, rates=None):
    """which samples go in the bank: [(name, frames, source, rate)], slot -> bank index (None: silent). rates: those
    of the samples not kept at RATE, by name (sample_rates)"""
    use = used_samples(projects)
    heard = audible_seconds(projects)
    _fine.clear()
    _fine.update(fine_tunes(projects))
    entries, slot_to = [], {}
    pool_index = {}
    budget = sio.BANK_MAX_DATA - BANK_MARGIN - budget_cut
    used_bytes = 0
    rep("Samples")
    cands, longs = [], []

    def kept(slot, s, frames):
        """the bank copy's frames and rate"""
        rate = (rates or {}).get(s.name, RATE)
        return sio.resample(frames, s.rate, rate / 2 ** (_fine.get(slot, 0.0) / 12.0)), rate

    cut_notes = {}
    for slot, hits in sorted(use.items(), key=lambda kv: -kv[1]):
        s = pack.sample(slot)
        name = (pack.sample_names[slot] if slot < len(pack.sample_names) else "") or f"slot {slot + 1}"
        if s is None:
            cands.append((slot, hits, name, None, RATE, "an empty slot in the pack: silent on the Circuit too"))
            continue
        frames = trim(list(s.frames), s.rate)
        full = len(frames) / float(s.rate)
        h = heard.get(slot)
        if h is not None and h + 0.03 < full:    # never heard past the track's next hit: cut there (and a 20 ms fade)
            frames = frames[:int((h + 0.02) * s.rate)]
            fade = int(0.02 * s.rate)
            for i in range(min(fade, len(frames))):
                frames[len(frames) - 1 - i] *= i / float(fade)
            cut_notes[slot] = (full, h)
        secs = len(frames) / float(s.rate)
        if secs > max_len:
            if fill:                     # (--fill: a second pass, once the short ones are in)
                longs.append((slot, hits, name, *kept(slot, s, frames), f"{secs:.1f} s"))
            else:
                cands.append((slot, hits, name, None, RATE, f"{secs:.1f} s, longer than {max_len:g} s"))
            continue
        cands.append((slot, hits, name, *kept(slot, s, frames), ""))
    cands += longs
    chain = {play[0] for pr in projects for d in range(4) for play in drum_plays(pr, d, drum_parts(pr)[:len(song_part_scenes(pr))])}
    late = {c[0] for c in longs}
    # (what only scenes outside the chain play goes after the others; a track's own sample that no step plays: only if there is room)
    cands.sort(key=lambda c: (not c[1], c[0] not in chain, c[0] in late))

    def add_alt(slot, name, why):
        nonlocal used_bytes
        cat = pool.category(name) if alt else None
        if not cat:
            slot_to[slot] = None
            rep(f"  - {name}: left out ({why})" + ("" if "empty slot" in why else "; its hits are silent"))
            return
        if cat not in pool_index:
            frames = pool.make(cat)
            nb = sio.sample_bytes(len(frames))
            if used_bytes + nb > budget or len(entries) >= sio.BANK_N:
                slot_to[slot] = None
                rep(f"  - {name}: left out ({why}); no room for an alternate either")
                return
            entries.append((f"alt {cat}"[:11], frames, "pool", RATE))
            used_bytes += nb
            pool_index[cat] = len(entries) - 1
        slot_to[slot] = pool_index[cat]
        rep(f"  ~ {name}: {why}; the pool's {cat} plays instead")

    for slot, hits, name, frames, rate, why in cands:
        if frames is None:
            add_alt(slot, name, why)
            continue
        nb = sio.sample_bytes(len(frames))
        if used_bytes + nb > budget or len(entries) >= sio.BANK_N:
            add_alt(slot, name, (why + ", " if why else "") + "no room left in the bank")
            continue
        entries.append((name[:11].lower(), frames, f"slot {slot + 1}", rate))
        used_bytes += nb
        slot_to[slot] = len(entries) - 1
        cut = cut_notes.get(slot)
        rep(f"  + {name}: {len(frames) / rate:.2f} s, {hits} hit{'s' if hits != 1 else ''}"
            + (f" (of {cut[0]:.1f} s: never heard past {cut[1]:.2f} s, the track's next hit cuts it)" if cut else "")
            + (" (long: kept by --fill)" if why else "") + (f" (at {rate} Hz)" if rate != RATE else ""))
    rep(f"  bank: {len(entries)} samples, {used_bytes / 1024:.1f} of {budget / 1024:.1f} KB "
        f"({used_bytes * 100 // budget} %)")
    rep()
    return entries, slot_to


def write_bank(entries, workdir):
    """the bank's image (tools/loom_samples.py's build, each sample at its own rate, no factory set) and each sample's
    peak (the build normalises them: the kit's key volume puts their level back)"""
    specs, peaks = [], []
    for i, (name, frames, _, rate) in enumerate(entries):
        peak = max(1e-6, max(abs(v) for v in frames))
        peaks.append(peak)
        path = os.path.join(workdir, f"s{i:02d}.wav")
        with wave.open(path, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(rate)
            w.writeframes(b"".join(struct.pack("<h", max(-32767, min(32767, int(v / peak * 30000)))) for v in frames))
        safe = "".join(c if c.isalnum() or c in " -" else " " for c in name).strip() or f"s{i}"
        specs.append(f"{safe}={path}%{rate}")
    if not specs:
        return ls.empty_bank(), peaks
    return ls.build(specs, rate=RATE, quiet=True, factory=False), peaks


# ---------------------------------------------------------------------------------------------------- sounds ---

def db_volume(gain):
    """a gain as a kit key's volume (-30..+20 dB over 0..127, 76 = 0 dB)"""
    db = 20 * math.log10(max(gain, 1e-4))
    return max(0, min(127, int(round(76 + db * 127.0 / 50.0))))


def fader(level):
    """a Circuit mixer level as a track's LEVEL (its gain (v / 100)^3): the gain level / 100, as the drums' levels are
    taken; as it was, a synth at 16 played 48 dB down beside drums at -16"""
    return max(0, min(127, int(round(100.0 * (max(0, level) / 100.0) ** (1 / 3.0)))))


# Synths against drums as on the Circuit (RosettaGM's calibration sets 7 and 7c, master compressor off: at the same mixer
# level a full oscillator peaks 13.7 dB under a full-scale drum sample). Here the engine "circuit" came 5.2 dB over the
# recordings' scale and a kit 1.6 dB under it, which also drove the loud songs into the limiter.
SYNTH_GAIN, DRUM_GAIN = 10 ** (-5.2 / 20), 10 ** (1.6 / 20)


def synth_velocity(pr, t):
    """the velocity synth track t's notes mostly have (the median): what its patch's velocity settings are taken at"""
    vs = sorted(n.velocity for pat in circuit_track_patterns(pr.ncs, t) for st in pat.steps if st.assigned_note_mask
                for k, n in enumerate(st.notes) if st.assigned_note_mask >> k & 1 and n.velocity)
    return vs[len(vs) // 2] if vs else 100


def sound_lines(pr, slot_to, peaks, key_maps, rep):
    """the project's sounds and mix as host commands; fills key_maps (per drum track: sample choice -> key)"""
    out = []
    ncs = pr.ncs
    fx = ncs.fx
    # synth 1 / 2: the project's own patches, as they are (or, --knit, approximated on MiniTraxFM's own synth)
    gains = [1.0] * 4
    for s in range(2):
        if not KNIT:
            name = knitmap.patch_name(pr.patches[s])
            rep(f"  {TRACK_NAMES[s]}: {name}")
            out += [f"param {s + 1} {p} {v}" for p, v in circuitpatch.params(pr.patches[s])]
            sc = (fx.sidechain_s1, fx.sidechain_s2)[s]
            duck = fxmap.side_chain(sc)
            if duck:                           # (its own LFOs are the patch's: the track's is free for it)
                rep(f"    ducked by Drum {sc.source + 1} (side chain)")
                out += [f"param {s + 1} {p} {v}" for p, v in zip((TP.LTYPE, TP.LSPEED, TP.LAMT, TP.LDEST, TP.LX),
                                                                 (LT.PUMP, 4 + sc.source) + duck)]
            out.append(f"mtname {s + 1} {name.lower().replace(' ', '_')[:11]}")
            continue
        v, notes, gains[s] = knitmap.to_knit(pr.patches[s], max(40, min(240, ncs.timing.tempo)), synth_velocity(pr, s))
        name = knitmap.patch_name(pr.patches[s])
        rep(f"  {TRACK_NAMES[s]}: {name}" + (f" (approximated: {'; '.join(notes)})" if notes else ""))
        for p, val in v.items():
            out.append(f"param {s + 1} {p} {val}")
        out.append(f"mtname {s + 1} {name.lower().replace(' ', '_')[:11]}")
    # midi 1 / 2: a plain knit sound, darker and mono for a low part
    for m in range(2):
        t = 2 + m
        notes = [n.note_number for pat in circuit_track_patterns(ncs, t) for st in pat.steps
                 if st.assigned_note_mask for k, n in enumerate(st.notes) if st.assigned_note_mask >> k & 1]
        if not notes:
            continue
        low = sum(notes) / len(notes) - 12 < 52
        rep(f"  {TRACK_NAMES[t]}: played another instrument on the Circuit; here a plain knit "
            f"{'bass' if low else 'poly'}")
        out += [f"param {t + 1} {TP.VMODE} {VM.MONO if low else VM.POLY}", f"param {t + 1} {TP.CUT} {70 if low else 96}",
                f"param {t + 1} {TP.E3} 1"]
        out.append(f"mtname {t + 1} {'bass' if low else 'poly'}")
    # mix: synth / midi levels and pans; sends (the Circuit's order S1 S2 D1 D2 D3 D4 M1 M2)
    send_ix = {0: 0, 1: 1, 2: 6, 3: 7}
    for t in range(4):
        lv = fx.mixer_levels[t] if t < len(fx.mixer_levels) else 100
        pn = fx.mixer_pans[t] if t < len(fx.mixer_pans) else 64
        gain = gains[t] * (1 if KNIT else SYNTH_GAIN)
        out += [f"param {t + 1} {TP.LEVEL} {fader(lv * gain)}", f"param {t + 1} {TP.PAN} {max(0, min(127, pn))}",
                f"param {t + 1} {TP.SEND1} {fx.delay_sends[send_ix[t]] if not fx.fx_bypass else 0}",
                f"param {t + 1} {TP.SEND2} {fxmap.reverb_send(fx, send_ix[t])}"]
    # the project's reverb (FX II) and delay (FX I): the values it stores, as near as MiniTraxFM's come
    size, decay, damp = fxmap.reverb(fx.reverb_type, fx.reverb_decay, fx.reverb_damping)
    dly = fxmap.delay(fx.delay_time, fx.delay_sync, fx.delay_feedback, fx.delay_width, max(40, min(240, ncs.timing.tempo)))
    out += [f"param {t + 1} {p} {v}" for t, ps in (
        (AUX_FX2, ((TP.S1X1, RV_LUSH_S), (TP.CAMT, size), (TP.CTONE, decay), (TP.S1X2, damp))),
        (AUX_FX1, ((TP.CAMT, dly[0]), (TP.CTONE, dly[1]), (TP.S1X1, dly[2]), (TP.S1X2, dly[3])))) for p, v in ps]
    # drum 1-4: a key for each sample its hits play at each Pitch and Decay (the steps' flips, the recorded knob moves);
    # key 1 the track's own sample, as most of its hits have it
    parts = drum_parts(pr)
    for d in range(4):
        t = 4 + d
        cfg = ncs.drum_configs[d]
        default = pr.default_drums[d]
        plays = drum_plays(pr, d, parts)
        chain = drum_plays(pr, d, parts[:len(song_part_scenes(pr))])      # (what the chain plays first, if not all fit)
        order = sorted(plays, key=lambda p: (p[0] != default, p not in chain, -plays[p], p))
        if not order or order[0][0] != default:
            order.insert(0, (default, cfg.pitch, cfg.decay))
        order = order[:1] + sorted(order[1:], key=lambda p: (p not in chain, -plays[p], p))
        km, keys = {}, []                       # keys: (bank sample, semitones, decay)
        for play in order:
            slot, pitch, decay = play
            b = slot_to.get(slot)
            if b is None:                       # (a sample left out of the bank: its hits silent, as reported)
                continue
            key = (b, max(-24, min(24, int(round(drum_semis(pitch) - _fine.get(slot, 0.0))))), key_decay(decay))
            if key in keys:                     # (two on one bank sample: an alternate shared, or a hair apart)
                km[play] = keys.index(key) + 1
            elif len(keys) < NDRUM:
                keys.append(key)
                km[play] = len(keys)
            else:                               # the nearest of the same sample, else key 1
                near = [k for k in keys if k[0] == b]
                km[play] = keys.index(min(near, key=lambda k: abs(k[1] - key[1]))) + 1 if near else 1
                rep(f"  ! {TRACK_NAMES[t]}: more than {NDRUM} sounds (samples, pitches): {plays.get(play, 0)} hits play "
                    f"{'the nearest pitch' if near else 'key 1'}")
        key_maps[d] = km
        lv = cfg.level / 100.0 * (1 if KNIT else DRUM_GAIN)
        for k, (b, semis, decay) in enumerate(keys):
            vol = db_volume(lv * peaks[b])
            out += [f"param {t + 1} {tp_drum(k, DP.MODEL)} {DM_SAMPLE}",
                    f"param {t + 1} {tp_drum(k, DP.K1)} {NSMP_FACT_HOST + b}",
                    f"param {t + 1} {tp_drum(k, DP.K2)} {64 + semis}",
                    f"param {t + 1} {tp_drum(k, DP.VOLUME)} {vol}",
                    f"param {t + 1} {tp_drum(k, DP.PAN)} {max(0, min(127, cfg.pan))}",
                    f"param {t + 1} {tp_drum(k, DP.DECAY)} {decay}",
                    f"param {t + 1} {tp_drum(k, DP.MODE)} {PM_CHOKE1}"]
        # its sends on every key, the ones without a sample too: FX's page shows the key with the most
        for k in range(NDRUM):
            out += [f"param {t + 1} {tp_drum(k, DP.SEND1)} {fx.delay_sends[2 + d] if not fx.fx_bypass else 0}",
                    f"param {t + 1} {tp_drum(k, DP.SEND2)} {fxmap.reverb_send(fx, 2 + d)}"]
        if keys:
            nm = (pr_sample_name(d, default, slot_to) or TRACK_NAMES[t]).replace(" ", "_")[:11]
            out.append(f"mtname {t + 1} {nm}")
    return out


_names = {}
_fine = {}                               # sample slot -> the part of a semitone its bank copy is made off (fine_tunes)


def pr_sample_name(d, slot, slot_to):
    return _names.get(slot)


# ------------------------------------------------------------------------------------------------------ main ---

def project_script(pr, slot, slot_to, peaks, rep, stats):
    ncs = pr.ncs
    key_maps = [{}, {}, {}, {}]
    rep(f"Project {slot + 1}: \"{pr.name}\" (pack slot {pr.slot + 1}), {ncs.timing.tempo} BPM")
    lines = ["mtclear", f"mtrecall {int(pr.mute_recall())}", f"bpm {max(40, min(240, ncs.timing.tempo))}", "mtgroove 0"]
    lines += sound_lines(pr, slot_to, peaks, key_maps, rep)
    lay = build_layout(pr, key_maps, rep, stats)
    patches = [knitmap.resolve(p) for p in pr.patches[:2]]
    swing = max(-99, min(99, int(round((ncs.timing.swing - 50) * 3.3))))
    for t in range(8):
        for i, (length, scale, evs, straight) in enumerate(lay.pats[t]):
            lines.append(f"mtpat {t + 1} {i + 1} {length} {scale} 50 {0 if straight else swing}")
            for st in sorted(evs):
                e = evs[st]
                if t < 4:
                    if not e.notes:
                        continue
                    vel = knitmap.note_velocity(patches[t], e.vel or 100) if KNIT and t < 2 else e.vel or 100
                    lines.append(f"mtstep {t + 1} {i + 1} {st + 1} {e.len or 2} {vel} {e.nudge} "
                                 + " ".join(str(n) for n in e.notes))
                    if e.ties:
                        lines.append(f"mttie {t + 1} {i + 1} {st + 1} " + " ".join(str(n) for n in e.ties))
                else:
                    lines.append(f"mtkit {t + 1} {i + 1} {st + 1} {e.key} {e.vel} {e.nudge} {e.comp} {e.cval}")
                if e.cond:
                    lines.append(f"mtcond {t + 1} {i + 1} {st + 1} {e.cond}")
    if 0 not in lay.scenes:
        lay.scenes[0] = ((0 if pr.mute_recall() else NPATT - 1,) * 8, 0xFF)             # (the FM-1 always has a scene 1: silent)
    for i, (slots, mute) in sorted(lay.scenes.items()):
        lines.append(f"mtscene {i + 1} " + " ".join(str(p + 1) for p in slots) + (f" {mute}" if mute else ""))
    if len(lay.song) > 1:
        lines.append(f"mtsong {len(lay.song)} 1")
        for i, (sc, bars) in enumerate(lay.song):
            lines.append(f"mtslot {i + 1} {sc + 1} {bars}")
    lines.append(f"mtstart {lay.song[0][0] + 1}")
    if lay.song[0][0]:
        lines.append("wait 20")                      # (projsave keeps the scene the sequencer is on: it goes there in its own time)
    rep(f"  {sum(len(p) for p in lay.pats)} patterns, {len(lay.scenes)} scene{'s' if len(lay.scenes) != 1 else ''}"
        + (f", a song of {len(lay.song)} parts ({sum(b for _, b in lay.song)} bars)" if len(lay.song) > 1 else ""))
    rep()
    return lines


def backup_with_samples(backup_path, bank, out_path):
    """the host's backup file with the bank appended as the "LSMP" section (fm1_backup.py's sections)"""
    data = open(backup_path, "rb").read()
    at, blocks = 16, 0
    for _ in range(struct.unpack_from("<H", data, 6)[0]):
        obj, n = struct.unpack_from("<HH", data, at)
        blocks += obj > 1 and 0 < n < 0xFFFF     # (1: the kits, a pair of sectors of their own)
        at += 8 + (n if n != 0xFFFF else 0)
    if blocks > POOL:
        sys.exit(f"ct2mtx: these songs take {blocks} blocks of the FM-1's memory; a pack has {POOL}: leave one out (--projects)")
    sec = b"LSMP" + struct.pack("<I", len(bank)) + bank + struct.pack("<I", zlib.crc32(bank) & 0xFFFFFFFF)
    open(out_path, "wb").write(data + sec)


def choose_projects(projects, spec, rep=lambda s="": None):
    """the projects to convert: pack slots spec ("1,4,9", from 1) or the first NPROJ with notes"""
    if spec:
        want = [int(x) - 1 for x in spec.split(",") if x.strip()]
        chosen = [p for w in want for p in projects if p.slot == w]
        missing = [w + 1 for w in want if w not in [p.slot for p in projects]]
        if missing:
            sys.exit(f"ct2mtx: no project in pack slot {', '.join(map(str, missing))}")
    else:
        chosen = [p for p in projects if p.has_content()]
    if len(chosen) > NPROJ:
        rep(f"The pack has {len(chosen)} projects with notes; MiniTraxFM holds {NPROJ}: "
            f"{', '.join(str(p.slot + 1) for p in chosen[:NPROJ])} converted (--projects picks others)")
        rep()
        chosen = chosen[:NPROJ]
    if not chosen:
        sys.exit("ct2mtx: no project with notes in this pack")
    return chosen


def main(argv=None):
    ap = argparse.ArgumentParser(description="A Circuit Tracks pack for MiniTraxFM (FM-1)")
    ap.add_argument("pack")
    ap.add_argument("-o", "--out", help="OUT.mtxpack (default: the pack's name beside it)")
    ap.add_argument("--projects", help="pack project slots to convert, from 1 (up to 8), e.g. 1,4,9")
    ap.add_argument("--max-len", type=float, default=1.5, help="longest sample kept, seconds (default 1.5)")
    ap.add_argument("--no-alt", action="store_true", help="no alternates from the pool for samples left out")
    ap.add_argument("--fill", action="store_true",
                    help="then keep samples longer than --max-len too while the bank has room (most played first)")
    ap.add_argument("--repeat", action="append", metavar="NAME=BARS[:LETTERS]",
                    help="a long sample that repeats itself every BARS bars: its parts kept once and hit again "
                         "(\"Vocal=2:AAAB\": three times the first part, then the fourth's own)")
    ap.add_argument("--rate", action="append", metavar="NAME=HZ",
                    help=f"keep a sample at another rate than {RATE} Hz (16000: a quarter less room, for one with "
                         "little above 7 kHz)")
    ap.add_argument("--knit", action="store_true", help="Synth 1 and 2 approximated on MiniTraxFM's own synth, for "
                                                        "firmware without the engine \"circuit\"")
    ap.add_argument("--wav", action="store_true", help="also render each project (8 bars) to OUT-N.wav")
    ap.add_argument("--keep", action="store_true", help="keep the host scripts beside the output")
    ap.add_argument("--sure", action="store_true", help=argparse.SUPPRESS)   # every step at 100 % (verify.py's)
    a = ap.parse_args(argv)
    global SURE, KNIT
    SURE, KNIT = a.sure, a.knit
    if not os.path.exists(HOST):
        sys.exit(f"ct2mtx: no host simulator at {HOST} (./build.sh --host first)")
    pack = ctpack.Pack(a.pack)
    out = a.out or os.path.splitext(a.pack)[0] + ".mtxpack"
    rep = Report()
    rep(f"ct2mtx: {os.path.basename(a.pack)} (\"{pack.name}\") for MiniTraxFM")
    rep()
    projects, errors = pack.projects()
    for slot, e in errors:
        rep(f"! project {slot + 1} could not be read: {e}")
    chosen = choose_projects(projects, a.projects, rep)
    if a.repeat:
        repeat_samples(pack, chosen, a.repeat, rep)
    rates = sample_rates(pack, a.rate)
    cut = 0
    while True:                          # (the bank's exact layout decides: past it, a little less room and again)
        trial = Report()
        entries, slot_to = plan_bank(pack, chosen, a.max_len, not a.no_alt, trial, a.fill, cut, rates)
        try:
            with tempfile.TemporaryDirectory() as wd:
                write_bank(entries, wd)
            break
        except ValueError:
            cut += 4 * 1024
            if cut > 64 * 1024:
                raise
    rep.lines += trial.lines
    for slot, b in slot_to.items():
        if b is not None:
            _names[slot] = entries[b][0]
    stats = {"notes_dropped": 0, "timing_merged": 0, "hits_merged": 0, "hits_early": 0, "hits_silent": 0, "rolls_approx": 0}
    with tempfile.TemporaryDirectory() as wd:
        bank, peaks = write_bank(entries, wd)
        bank_path = os.path.join(wd, "bank.bin")
        open(bank_path, "wb").write(bank)
        script = [f"samples {bank_path}"]
        for i, pr in enumerate(chosen):
            script += project_script(pr, i, slot_to, peaks, rep, stats)
            if a.wav:
                script += ["master 4096", "tap PLAY", "wait 300", f"wav {os.path.splitext(os.path.basename(out))[0]}-{i + 1}.wav",
                           f"wait {int(8 * 4 * 60000 / max(40, pr.ncs.timing.tempo))}", "wavstop", "tap PLAY",
                           "wait 200"]
            script.append(f"projsave {i + 1} {pr.name.replace(' ', '_')[:11]}")
        script.append("backup out:minitrax.bak")
        xy = os.path.join(wd, "convert.xy")
        open(xy, "w").write("\n".join(script) + "\n")
        outdir = os.path.join(wd, "out")
        os.makedirs(outdir)
        r = subprocess.run([HOST, xy, outdir], capture_output=True, text=True,
                           cwd=os.path.join(REPO, "app"))
        if r.returncode != 0 or not os.path.exists(os.path.join(outdir, "minitrax.bak")):
            sys.stderr.write(r.stdout[-3000:] + r.stderr[-2000:])
            sys.exit("ct2mtx: the host simulator did not write the projects")
        backup_with_samples(os.path.join(outdir, "minitrax.bak"), bank, out)
        for line in r.stdout.splitlines():
            if line.startswith("projsave:"):
                rep(f"  {line}")
        if a.wav:
            for f in os.listdir(outdir):
                if f.endswith(".wav"):
                    os.replace(os.path.join(outdir, f), os.path.join(os.path.dirname(os.path.abspath(out)), f))
        if a.keep:
            os.replace(xy, os.path.splitext(out)[0] + ".xy")
    rep()
    rep("Approximations: " + ", ".join(f"{k.replace('_', ' ')} {v}" for k, v in stats.items() if v) if any(
        stats.values()) else "Approximations: none counted")
    open(os.path.splitext(out)[0] + ".txt", "w").write(rep.text())
    print(rep.text(), end="")
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
