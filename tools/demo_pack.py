#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The web page's placeholder demo pack: two short projects written here and drums synthesised here (ct2mtx/pool.py), so
nothing in it is anyone's recording or tune. Until there is a pack of Ian's to put in its place (tools/make_pages.py --demo).

  tools/demo_pack.py OUT.mtxpack [WAVDIR]     (after ./build.sh --host; WAVDIR: also a render of each project)
"""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools" / "ct2mtx")]
import circuitpatch  # noqa: E402
import pool  # noqa: E402
import sampleio  # noqa: E402
from consts import DM_SAMPLE, DP, NSMP_FACT_HOST, PM_CHOKE1, TP, tp_drum  # noqa: E402
from ct2mtx import backup_with_samples  # noqa: E402

HOST = ROOT / "app" / "build" / "host" / "minitrax_host"
KITS = [["kick", "tom"], ["snare", "clap"], ["hat", "openhat"], ["shaker", "rim", "cowbell"]]     # drums 1 to 4: their keys
FLAT = [s for k in KITS for s in k]


# a plain patch of the Circuit's kind (app/dsp/circuit.c circuit_default): one saw through an open low-pass
PLAIN = {32: 2, 36: 2, 45: 2, 37: 127, 38: 64, 46: 127, 47: 64, 41: 64, 42: 64, 43: 64, 50: 64, 51: 64, 52: 64, 34: 64, 54: 127,
         58: 64, 59: 64, 63: 1, 64: 90, 67: 64, 68: 64, 69: 64, 70: 2, 71: 90, 72: 100, 73: 40, 74: 64, 75: 2, 76: 75, 77: 35,
         78: 45, 89: 68, 97: 68, 105: 64, 106: 64, 107: 64, 108: 64, 109: 125, 110: 64, 117: 100, 119: 20, 121: 74, 122: 64, 123: 64}
# where a macro's row leads, by the patch byte it moves (circuit.c MACRO_TO); 51 on: a mod matrix row's depth
TO = {42: 8, 52: 16, 55: 18, 57: 20, 61: 23, 64: 21, 66: 22, 68: 25, 70: 26, 71: 27, 73: 29, 76: 31, 102: 46}


def patch(knobs, lfos, macros):
    """a sound of our own for synth 1 or 2: {patch byte: value}, LFO 1 and 2 as (wave, synced rate, depth, target), and the
    eight macros as (where it stands, [(patch byte or 51 + a matrix row, how far)])"""
    b = bytearray(circuitpatch.PATCH)
    for at, v in {**PLAIN, **knobs}.items():
        b[at] = v
    for r in range(20):
        b[124 + 4 * r + 2] = 64                                          # (no depth)
    for i, (wave, rate, depth, target) in enumerate(lfos):
        b[84 + 8 * i], b[90 + 8 * i] = wave, rate
        b[124 + 4 * i:128 + 4 * i] = bytes((7 + 2 * i, 0, 64 + depth, target))
    for k, (at, moves) in enumerate(macros):
        o = 204 + 17 * k
        b[o] = at
        for j in range(4):
            to, far = moves[j] if j < len(moves) else (0, 0)
            b[o + 1 + 4 * j:o + 5 + 4 * j] = bytes((TO.get(to, to), 0, 127, 64 + far))
    return bytes(b)


def macros(osc, mod, amp, env, cut, res, lfo, dirt):
    """the eight as on the Circuit: oscillator, its tuning, amp envelope, filter envelope, cutoff, resonance, movement, drive"""
    return [(osc, [(55, 40)]), (mod, [(52, 12)]), (amp, [(73, 30)]), (env, [(68, 30)]), (cut, [(64, 40)]), (res, [(66, 40)]),
            (lfo, [(51, 16)]), (dirt, [(61, 40)])]


FREQ, PITCH2 = 12, 2                     # where the mod matrix leads
PATCHES = {
    "deep_bass": patch({32: 0, 36: 2, 45: 0, 50: 52, 54: 110, 55: 70, 63: 1, 64: 62, 66: 28, 68: 92, 71: 80, 72: 90, 73: 22, 76: 52, 77: 8, 78: 20},
                       [(0, 10, 0, FREQ), (0, 14, 0, FREQ)], macros(10, 0, 0, 20, 14, 10, 0, 16)),
    "slow_pad": patch({36: 2, 45: 2, 51: 72, 54: 100, 55: 90, 63: 0, 64: 84, 66: 20, 68: 72, 70: 58, 71: 100, 72: 100, 73: 78, 75: 60, 102: 40},
                      [(0, 23, 8, FREQ), (0, 14, 2, PITCH2)], macros(0, 10, 0, 0, 10, 0, 20, 0)),
    "saw_growl": patch({32: 0, 36: 2, 45: 2, 51: 78, 54: 110, 55: 100, 63: 1, 64: 72, 66: 34, 68: 80, 71: 90, 72: 100, 73: 20},
                       [(0, 14, 7, FREQ), (0, 10, 0, FREQ)], macros(0, 0, 0, 10, 10, 0, 0, 30)),
    "short_stab": patch({36: 2, 45: 3, 51: 70, 54: 100, 55: 80, 63: 0, 64: 80, 66: 36, 68: 96, 71: 62, 72: 20, 73: 45, 76: 58, 77: 0, 78: 30, 102: 30},
                        [(0, 17, 6, FREQ), (0, 14, 0, PITCH2)], macros(0, 0, 10, 10, 12, 0, 10, 0)),
}


def rows(track, pat, length, hits):
    """a drum pattern: {key: "x...X..."}, one character a step ("x" soft, "X" hard)"""
    out = [f"mtpat {track} {pat} {length} 4 50 0"]
    for key, line in hits.items():
        line = (line * length)[:length]
        out += [f"mtkit {track} {pat} {s + 1} {key} {112 if c == 'X' else 72} 0 0 0" for s, c in enumerate(line) if c in "xX"]
    return out


def notes(track, pat, length, evs):
    """a synth pattern: (step from 0, length in steps, velocity, notes)"""
    return [f"mtpat {track} {pat} {length} 4 50 0"] + \
        [f"mtstep {track} {pat} {s + 1} {n * 4} {v} 0 " + " ".join(map(str, ns)) for s, n, v, ns in evs]


def project(bpm, sounds, bass, chords, lead, drums, scenes):
    out = ["mtclear", f"bpm {bpm}", "mtgroove 0"]
    for t, (preset, engine, level, s1, s2) in enumerate(sounds, 1):
        if engine == "circuit":          # (as the converter writes a project's own patch)
            out += [f"param {t} {p} {v}" for p, v in circuitpatch.params(PATCHES[preset])] + [f"mtname {t} {preset}"]
        else:
            out.append(f"preset {t} {preset} {engine}")
        out += [f"param {t} {TP.LEVEL} {level}", f"param {t} {TP.SEND1} {s1}", f"param {t} {TP.SEND2} {s2}"]
    for d, kit in enumerate(KITS):
        for k, s in enumerate(kit):
            p = {DP.MODEL: DM_SAMPLE, DP.K1: NSMP_FACT_HOST + FLAT.index(s), DP.K2: 64, DP.VOLUME: 100 if d < 2 else 70,
                 DP.PAN: (64, 64, 78, 46)[d], DP.DECAY: 127, DP.MODE: PM_CHOKE1, DP.SEND2: (0, 26, 6, 18)[d]}
            out += [f"param {d + 5} {tp_drum(k, n)} {v}" for n, v in p.items()]
        out.append(f"mtname {d + 5} {kit[0]}")
    # track 1 the bass, 2 the chords, 3 the lead: patterns 1 and 2 each
    for t, pats in ((1, bass), (2, chords), (3, lead)):
        for i, evs in enumerate(pats, 1):
            out += notes(t, i, 64, evs)
    for t, pats in enumerate(drums, 5):
        for i, hits in enumerate(pats, 1):
            out += rows(t, i, 16, hits)
    for i, (pats, mute) in enumerate(scenes, 1):
        out.append(f"mtscene {i} " + " ".join(map(str, pats)) + (f" {mute}" if mute else ""))
    out.append(f"mtsong {len(scenes)} 1")
    out += [f"mtslot {i} {i} 4" for i in range(1, len(scenes) + 1)]
    return out + ["mtstart 1"]


def one():
    """A minor, 120: a four-bar change, Am7 Fmaj7 Dm7 Em7"""
    roots, chord = [33, 29, 26, 28], [(57, 60, 64, 67), (57, 60, 65, 69), (57, 60, 62, 65), (55, 59, 62, 64)]
    shape = [(0, 0), (3, 0), (6, 12), (8, 0), (11, 7), (14, 12)]
    bass = [[(b * 16 + s, 2, 100, [r + 12 + o]) for b, r in enumerate(roots) for s, o in shape],
            [(b * 16 + s, 1, 96, [r + 12 + (12 if s % 4 == 2 else 0)]) for b, r in enumerate(roots) for s in range(0, 16, 2)]]
    chords = [[(b * 16, 15, 84, c) for b, c in enumerate(chord)],
              [(b * 16 + s, 2, 90, c) for b, c in enumerate(chord) for s in (2, 7, 10)]]
    lead = [[(4, 2, 80, [76]), (7, 3, 84, [74]), (12, 4, 88, [72]), (22, 2, 80, [72]), (26, 6, 86, [69]), (36, 2, 80, [74]),
             (39, 3, 84, [72]), (44, 4, 86, [69]), (52, 2, 80, [71]), (56, 8, 90, [67])],
            [(b * 16 + s, 1, 78, [c[i % 4] + 12]) for b, c in enumerate(chord) for i, s in enumerate(range(0, 16, 3))]]
    drums = [[{1: "X...X...X...X..."}, {1: "X...X...X...X.x.", 2: "..............x."}],
             [{2: "....X.......X..."}, {2: "....X.......X...", 1: "...............x"}],
             [{1: "x.x.x.x.x.x.x.x."}, {1: "xx..xx..xx..xx..", 2: "..X...X...X...X."}],
             [{1: "..x...x...x...x."}, {1: ".x.x.x.x.x.x.x.x", 2: "...x......x....."}]]
    m = lambda *ts: sum(1 << (t - 1) for t in ts)   # noqa: E731
    return project(120, [("deep_bass", "circuit", 116, 0, 0), ("slow_pad", "circuit", 84, 0, 40), ("knit_pluck", "knit", 80, 44, 30)],
                   bass, chords, lead, drums,
                   [([1, 1, 2, 1, 1, 1, 1, 1], m(5, 6, 8, 4)), ([1, 1, 1, 1, 1, 1, 1, 1], m(4)),
                    ([2, 2, 1, 1, 1, 2, 2, 2], m(4)), ([2, 2, 2, 1, 2, 2, 2, 2], m(4)), ([1, 1, 1, 1, 1, 1, 1, 1], m(5, 6, 4))])


def two():
    """D minor, 100: a slow electro beat, Dm7 to B flat"""
    roots, chord = [26, 26, 34, 24], [(62, 65, 69, 72), (62, 65, 69, 72), (62, 65, 70, 74), (60, 64, 67, 72)]
    bass = [[(b * 16 + s, n, 104, [r + 12 + o]) for b, r in enumerate(roots) for s, n, o in ((0, 3, 0), (6, 2, 0), (10, 4, 12))],
            [(b * 16 + s, 1, 100, [r + 12 + o]) for b, r in enumerate(roots)
             for s, o in ((0, 0), (2, 12), (3, 0), (6, 0), (8, 12), (10, 0), (11, 7), (14, 10))]]
    chords = [[(b * 16 + 4, 10, 84, c) for b, c in enumerate(chord)],
              [(b * 16 + s, 1, 92, c) for b, c in enumerate(chord) for s in (0, 3, 6, 11)]]
    lead = [[(b * 16 + s, 1, 76, [c[(i * 3) % 4] + 12]) for b, c in enumerate(chord) for i, s in enumerate(range(0, 16, 2))],
            [(0, 6, 84, [81]), (8, 6, 80, [77]), (18, 4, 82, [79]), (24, 6, 84, [76]), (34, 8, 86, [77]), (48, 12, 86, [72])]]
    drums = [[{1: "X.....X...X....."}, {1: "X.....X...X..x..", 2: ".............X.X"}],
             [{1: "....X.......X..."}, {1: "....X.......X..x", 2: "....X.......X..."}],
             [{1: "x.xxx.xxx.xxx.xx"}, {1: "x.x.x.x.x.x.x.x.", 2: "......X.......X."}],
             [{2: "...x..x....x...."}, {3: "x..x..x..x..x...", 1: "..x...x...x...x."}]]
    return project(100, [("saw_growl", "circuit", 112, 0, 0), ("short_stab", "circuit", 104, 30, 34), ("soft_lead", "knit", 74, 40, 36)],
                   bass, chords, lead, drums,
                   [([1, 1, 1, 1, 1, 1, 1, 1], 0b01111000 | 0b100), ([1, 1, 1, 1, 1, 1, 1, 1], 0b1000),
                    ([2, 2, 1, 1, 2, 2, 2, 2], 0b1000), ([2, 1, 2, 1, 1, 2, 2, 1], 0b1000)])


def main(argv):
    if not argv:
        sys.exit(__doc__)
    out = Path(argv[0]).resolve()
    wav = Path(argv[1]).resolve() if len(argv) > 1 else None
    pcm = lambda s: [int(max(-1.0, min(1.0, v)) * 32000) for v in pool.make(s)]   # noqa: E731
    bank = sampleio.user_bank([(s, pcm(s), 60, None, 0, pool.SR) for s in FLAT])
    with tempfile.TemporaryDirectory() as d:
        (Path(d) / "bank.bin").write_bytes(bank)
        script = [f"samples {d}/bank.bin"]
        for i, (name, make) in ((2, ("Demo_Two", two)), (1, ("Demo_One", one))):
            script += make() + [f"projsave {i} {name}"]
        script.append("backup out:demo.bak")
        (Path(d) / "demo.xy").write_text("\n".join(script) + "\n")
        r = subprocess.run([str(HOST), f"{d}/demo.xy", d], capture_output=True, text=True)
        if r.returncode or not (Path(d) / "demo.bak").exists() or "FAIL" in r.stdout:
            sys.exit(f"demo_pack: the simulator: {r.stdout[-1500:]}{r.stderr[-500:]}")
        backup_with_samples(f"{d}/demo.bak", bank, str(out))
        if wav:
            wav.mkdir(parents=True, exist_ok=True)
            for i, make in enumerate((one, two), 1):
                s = [f"samples {d}/bank.bin"] + make() + ["wait 200", "master 4096", f"wav out:demo{i}.wav", "tap PLAY", "wait 42000"]
                (Path(d) / "r.xy").write_text("\n".join(s) + "\n")
                r = subprocess.run([str(HOST), f"{d}/r.xy", str(wav)], capture_output=True, text=True)
                print(r.stdout[-300:])
    print(f"{out}: {out.stat().st_size} bytes, samples {len(bank)} B")


if __name__ == "__main__":
    main(sys.argv[1:])
