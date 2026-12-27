# SPDX-License-Identifier: MPL-2.0
"""For standard.mjs: the .mtx files tools/ct2mtx (the reference) makes of each project with notes in the packs, alone and
the first eight (KIND=three: three) together, with --fill, into a folder; what each holds as JSON."""
import json, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
repo, out, *packs = sys.argv[1:]
sys.path.insert(0, os.path.join(repo, "tools", "ct2mtx"))
import ctpack
jobs = []
for path in packs:
    slots = [p.slot for p in ctpack.Pack(path).projects()[0] if p.has_content()]
    for sel in [[s] for s in slots] + ([slots[:3 if os.environ.get("KIND") == "three" else 8]] if len(slots) > 1 else []):
        name = f"{os.path.splitext(os.path.basename(path))[0]} {'+'.join(str(s + 1) for s in sel)}.mtx"
        jobs.append({"pack": path, "slots": sel, "file": os.path.join(out, name)})
def run(j):
    subprocess.run([sys.executable, os.path.join(repo, "tools", "ct2mtx", "ct2mtx.py"), j["pack"], "-o", j["file"], "--fill",
                    "--projects", ",".join(str(s + 1) for s in j["slots"])], check=True, stdout=subprocess.DEVNULL)
with ThreadPoolExecutor(os.cpu_count()) as ex:
    list(ex.map(run, jobs))
json.dump(jobs, sys.stdout)
