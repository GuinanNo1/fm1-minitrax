#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""ct2card: a Novation Circuit Tracks pack (.circuittrackspack) for MiniTraxFM SD (the card build) on the FM-1.

    ct2card.py PACK.circuittrackspack [-o DIR] [--projects 1,4,9] [--first-slot 1] [--wav]

Out: DIR, the card's files, to copy onto an m-card or a USB drive as they are (DIR/samples and DIR/FM1); DIR.zip, the
same for the browser emulator; DIR.txt, the report; DIR.xy, the host script that made them. Up to 16 projects (the card build's slots). The conversion is ct2mtx's
(its notes, patterns, song and sounds); the samples are not: every one a project plays is there whole, at its own rate,
whatever its length, packed to 4 bits a sample as the FM-1 packs a long one itself, and plays from the card. A project
holds 32 of them.

  samples/PACK/NN_name.csp       NN the pack's sample slot, from 1
  FM1/FM-1_43/PROJ/SnKk          the projects, written by the firmware's own code (app/lproj.c)
  FM1/FM-1_43/PROJ/NEWn          project n is new: the FM-1 takes it over its own copy, once, and deletes this file
  FM1/FM-1_43/TAB/PROJn          which file each of project n's sample numbers holds (fm1-base's lib/cards)

Needs the card build's host simulator (./build.sh --card --host), mtools and node.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ct2mtx as C  # noqa: E402
import ctpack  # noqa: E402

HOST = os.path.join(C.REPO, "app", "build", "host", "minitrax-sd_host")
IDDIR = "FM1/FM-1_43"                    # the card build's own folder (its id prefix, tools/card_conf.py)
NPROJ = 16
NCARD = 32                               # card samples a project (base/lib/cards CS_NSLOT)


def safe(s, n=24):
    """a name for the card and for the host script's words: letters, digits, - and _"""
    return "".join(c if c.isascii() and c.isalnum() or c in "-_" else "_" for c in s.strip())[:n].strip("_") or "x"


def sample_files(pack, projects, folder):
    """the samples the projects play: pack slot -> (path on the card, its WAV as the pack has it, name)"""
    out = {}
    ents = pack.index.get("samples", [])
    for slot in sorted(C.used_samples(projects)):
        if pack.sample(slot) is None:
            continue
        name = pack.sample_names[slot] or f"sample {slot + 1}"
        out[slot] = (f"/samples/{folder}/{slot + 1:02d}_{safe(name)}.wav", pack.zip.read(ents[slot]["url"]), name)
    return out


def packed(files, wd):
    """the samples as the FM-1's own packed files (.csp, 4 bits a sample), made by its web packer (csp.js: the bytes the
    firmware would write), so a song plays at its first opening: a WAV longer than its flash has room for is silent until
    the FM-1 has packed it, minutes for a song of long loops. One the packer can't read stays a WAV"""
    js = os.path.join(wd, "pack.mjs")
    with open(js, "w") as f:
        f.write(f"""import {{ readFileSync, writeFileSync }} from "node:fs";
const {{ packCsp }} = await import({json.dumps("file://" + os.path.join(C.REPO, "app", "web", "card_samples", "csp.js"))});
for (const p of process.argv.slice(2)) {{
  const o = packCsp(new Uint8Array(readFileSync(p)));
  if (o) writeFileSync(p + ".csp", o);
}}
""")
    wavs = {}
    for slot, (_, data, _) in files.items():
        wavs[slot] = os.path.join(wd, f"{slot}")
        with open(wavs[slot], "wb") as f:
            f.write(data)
    subprocess.run(["node", js] + list(wavs.values()), check=True)
    out = {}
    for slot, (path, data, name) in files.items():
        if os.path.exists(wavs[slot] + ".csp"):
            with open(wavs[slot] + ".csp", "rb") as f:
                path, data = path[:-4] + ".csp", f.read()
        out[slot] = (path, data, name)
    return out


def card_image(tree, img):
    """a FAT32 card's image with a folder's files on it"""
    size = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(tree) for f in fs)
    with open(img, "wb") as f:
        f.truncate((64 + 2 * size // 1048576) << 20)
    subprocess.run(["mformat", "-i", img, "-F", "-v", "MINITRAX", "::"], check=True)
    subprocess.run(["mcopy", "-s", "-i", img] + [os.path.join(tree, n) for n in sorted(os.listdir(tree))] + ["::"], check=True)


def project_lines(pr, files, rep, stats):
    """one project's host script, from mtclear to before its projsave: its samples taken, then ct2mtx's lines"""
    use = C.used_samples([pr])
    slots = sorted((s for s in use if s in files), key=lambda s: (-use[s], s))
    for s in slots[NCARD:]:
        rep(f"  - {files[s][2]}: left out (a project holds {NCARD} samples)")
    slots = slots[:NCARD]
    slot_to = {s: None for s in use}
    slot_to.update({s: i for i, s in enumerate(slots)})
    C._fine.clear()                      # (whole samples from the card, as recorded: whole semitones)
    C._names.clear()
    C._names.update({s: files[s][2].lower()[:11] for s in slots})
    lines = C.project_script(pr, pr.slot, slot_to, [1.0] * len(slots), rep, stats)
    assert lines[0] == "mtclear"
    return lines[:1] + [f"cardname {i + 1} {files[s][0]}" for i, s in enumerate(slots)] + lines[1:]


def main(argv=None):
    ap = argparse.ArgumentParser(description="A Circuit Tracks pack for MiniTraxFM SD (FM-1, card build)")
    ap.add_argument("pack")
    ap.add_argument("-o", "--out", help="the folder for the card's files (default: the pack's name + -card)")
    ap.add_argument("--projects", help="pack project slots to convert, from 1 (up to 16), e.g. 1,4,9")
    ap.add_argument("--first-slot", type=int, default=1, help="the first project's slot on the FM-1 (default 1)")
    ap.add_argument("--wav", action="store_true", help="also render each project (8 bars, played from the card) to OUT-N.wav")
    ap.add_argument("--knit", action="store_true", help="Synth 1 and 2 approximated on MiniTraxFM's own synth")
    ap.add_argument("--wavs", action="store_true", help="the samples as the pack's WAVs, for the FM-1 to pack itself")
    ap.add_argument("--sure", action="store_true", help=argparse.SUPPRESS)   # every step at 100 % (verify.py's)
    a = ap.parse_args(argv)
    C.KNIT = a.knit
    C.SURE, C.NPROJ = a.sure, NPROJ - a.first_slot + 1
    if not os.path.exists(HOST):
        sys.exit(f"ct2card: no simulator at {HOST} (./build.sh --card --host first)")
    pack = ctpack.Pack(a.pack)
    out = os.path.abspath(a.out or os.path.splitext(a.pack)[0] + "-card")
    rep = C.Report()
    rep(f"ct2card: {os.path.basename(a.pack)} (\"{pack.name}\") for MiniTraxFM SD")
    rep()
    projects, errors = pack.projects()
    for slot, e in errors:
        rep(f"! project {slot + 1} could not be read: {e}")
    chosen = C.choose_projects(projects, a.projects, rep)
    folder = safe(pack.name)
    files = sample_files(pack, chosen, folder)
    if not a.wavs:
        with tempfile.TemporaryDirectory() as wd:
            files = packed(files, wd)
    rep("Samples (whole, from the card)")
    for slot, (path, data, name) in files.items():
        rep(f"  + {name}: {pack.sample(slot).seconds:.2f} s, {len(data) / 1024:.0f} KB")
    rep(f"  {len(files)} files, {sum(len(f[1]) for f in files.values()) / 1048576:.1f} MB")
    rep()
    stats = dict.fromkeys(("notes_dropped", "timing_merged", "hits_merged", "hits_early", "hits_silent", "rolls_approx"), 0)
    with tempfile.TemporaryDirectory() as wd:
        img, od = os.path.join(wd, "card.img"), os.path.join(wd, "out")
        os.makedirs(od)
        tree = os.path.join(wd, "tree")
        os.makedirs(os.path.join(tree, "samples", folder))
        for path, data, _ in files.values():
            with open(tree + path, "wb") as f:
                f.write(data)
        card_image(tree, img)
        script = ["wait 500"]            # (the card read at the start)
        for i, pr in enumerate(chosen):
            script += project_lines(pr, files, rep, stats)
            script += [f"projsave {a.first_slot + i} {pr.name.replace(' ', '_')[:11]}", "wait 1000"]   # (then copied to the card)
        script += [f"expect projat {a.first_slot + i} {'3' if i == len(chosen) - 1 else '2'}" for i in range(len(chosen))]
        with open(out + ".xy", "w") as f:
            f.write("\n".join(script) + "\n")
        r = subprocess.run([HOST, out + ".xy", od], capture_output=True, text=True, cwd=os.path.join(C.REPO, "app"),
                           env=dict(os.environ, FM1B_SD_IMAGE=img))
        # (each project on the card, no line failed; the exit code also counts the screens' layout, not this tool's)
        if r.stdout.count("  ok projat") != len(chosen) or "\nFAIL" in r.stdout:
            sys.stderr.write("\n".join(ln for ln in r.stdout.splitlines() if "FAIL" in ln)[-2000:] + r.stdout[-600:] + r.stderr[-1000:])
            sys.exit("ct2card: the simulator did not write the projects")
        for line in r.stdout.splitlines():
            if line.startswith("projsave:"):
                rep(f"  {line}")
        shutil.rmtree(out, ignore_errors=True)
        os.makedirs(out)
        shutil.copytree(os.path.join(tree, "samples"), os.path.join(out, "samples"))
        keep = {f"PROJ{a.first_slot + i}" for i in range(len(chosen))}   # (the rest is the FM-1's own to make: the
        for d in ("PROJ", "TAB"):                                        # list, the packed copies, the open table)
            os.makedirs(os.path.join(out, IDDIR, d))
            subprocess.run(["mcopy", "-n", "-i", img, f"::/{IDDIR}/{d}/*", os.path.join(out, IDDIR, d)], check=True)
        for f in os.listdir(os.path.join(out, IDDIR, "TAB")):
            if f not in keep:
                os.remove(os.path.join(out, IDDIR, "TAB", f))
        for i in range(len(chosen)):      # (these win over what the FM-1 keeps of the same slots: app/lproj.c lp_newer)
            with open(os.path.join(out, IDDIR, "PROJ", f"NEW{a.first_slot + i}"), "wb") as f:
                f.write(b"NEW\n")
        shutil.make_archive(out, "zip", out)   # (the same files, for the browser emulator's Load card files)
        if a.wav:                        # (from the files as written, each opened as a player opens it)
            card_image(out, img)
            script = ["wait 2000", "master 4096"]
            for i, pr in enumerate(chosen):
                name = f"{os.path.basename(out)}-{a.first_slot + i}.wav"
                script += [f"projpick {a.first_slot + i}", "wait 1500000", "tap PLAY", f"wav {name}",
                           f"wait {int(8 * 4 * 60000 / max(40, pr.ncs.timing.tempo))}", "wavstop", "tap PLAY", "wait 300"]
            with open(os.path.join(wd, "wav.xy"), "w") as f:
                f.write("\n".join(script) + "\n")
            subprocess.run([HOST, f.name, od], stdout=subprocess.DEVNULL, cwd=os.path.join(C.REPO, "app"),
                           env=dict(os.environ, FM1B_SD_IMAGE=img))
            for f in os.listdir(od):
                if f.endswith(".wav"):
                    shutil.move(os.path.join(od, f), os.path.join(os.path.dirname(out), f))
    rep()
    rep("Approximations: " + (", ".join(f"{k.replace('_', ' ')} {v}" for k, v in stats.items() if v) or "none counted"))
    with open(out + ".txt", "w") as f:
        f.write(rep.text())
    print(rep.text(), end="")
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
