#!/usr/bin/env python3
"""Each track's sound in two builds of the simulator, on a converted pack's own projects: python3 -I tests/level_compare.py OLD_HOST NEW_HOST
SAMPLES.smp STORE.img [PROJECTS]. Every project (1..8) is played from its start and from its fifth scene, a track at a
time (LOOM_SOLO). A track more than 1 dB off in any two seconds it is heard, or heard in one build alone, fails. To be run before a build is handed over
(0.9's synths were 20 dB down and every page test passed). The packs are private: not in the repository."""
import array, math, os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

SEC, QUIET = 44100, 8.0                              # (rms of 16 bits: about -72 dBFS)


def wav(path):
    b = open(path, "rb").read()
    a = array.array("h", b[b.index(b"data") + 8:][: (len(b) - b.index(b"data") - 8) // 4 * 4])
    return a


def play(host, smp, img, proj, trk, d):
    x, out = f"{d}/s.xy", f"{d}/o"
    os.makedirs(out, exist_ok=True)
    open(x, "w").write(f"""samples {smp}
restore {img}
wait 1200
goto Projects
press SEL
tapkey w{proj - 1}
release SEL
wait 600
expect projslot {proj}
wav a.wav
goto Scenes
tap PLAY
wait 9000
press SEL
tapkey w4
release SEL
wait 7000
""")
    r = subprocess.run([host, x, out], capture_output=True, text=True, errors="replace", timeout=110, env={**os.environ, "LOOM_SOLO": str(trk)})
    if "FAIL expect projslot" in r.stdout or not os.path.exists(f"{out}/a.wav"):
        return None
    a = wav(f"{out}/a.wav")
    n = 2 * SEC
    return [math.sqrt(sum(v * v for v in a[i:i + n:7]) / (n / 7)) for i in range(0, len(a) - n, n)]


def main():
    old, new, smp, img = (os.path.abspath(p) for p in sys.argv[1:5])
    np = int(sys.argv[5]) if len(sys.argv) > 5 else 8
    bad = heard = 0

    def one(job):
        with tempfile.TemporaryDirectory() as d:
            return play(*job, d)
    jobs = [(h, smp, img, p, t) for p in range(1, np + 1) for t in range(1, 9) for h in (old, new)]
    with ThreadPoolExecutor(4) as ex:
        res = list(ex.map(one, jobs))
    for i in range(0, len(jobs), 2):
        p, t = jobs[i][3:]
        a, b = res[i], res[i + 1]
        if a is None or b is None:
            if (a is None) != (b is None):
                print(f"project {p} track {t}: loads in one build only")
                bad += 1
            continue
        dbs = [20 * math.log10(max(y, 1) / max(x, 1)) for x, y in zip(a, b) if max(x, y) > QUIET]
        if not dbs:
            continue
        heard += 1
        w = max(dbs, key=abs)
        ok = abs(w) <= 1.0
        bad += not ok
        print(f"project {p} track {t}: {2 * len(dbs)} s heard, worst two seconds {w:+.2f} dB{'' if ok else '  FAIL'}")
    print(f"{heard} tracks compared, {bad} off")
    return 1 if bad or not heard else 0


if __name__ == "__main__":
    sys.exit(main())
