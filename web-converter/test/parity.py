# SPDX-License-Identifier: MPL-2.0
"""For parity.mjs: what tools/ct2mtx (the reference) makes of every project with notes in a pack, as JSON. The samples
keep their order of use as their places, none is left out and none is normalised, so only the converters' rules differ."""
import json, os, sys
sys.path.insert(0, os.path.join(sys.argv[1], "tools", "ct2mtx"))
import ct2mtx as C, ctpack
C.KNIT = True                            # (the page's synths are knit's)
out = []
for path in sys.argv[2:]:
    pack = ctpack.Pack(path)
    for pr in pack.projects()[0]:
        if not pr.has_content():
            continue
        slots = sorted(C.used_samples([pr]))
        C._names.clear()
        C._fine.clear()                  # (whole samples from the card, as ct2card.py)
        lines = C.project_script(pr, 0, {s: i for i, s in enumerate(slots)}, [1.0] * len(slots), C.Report(),
                                 dict.fromkeys(("notes_dropped", "timing_merged", "hits_merged", "hits_early", "hits_silent", "rolls_approx"), 0))
        heard = C.audible_seconds([pr])
        out.append({"pack": path, "slot": pr.slot, "name": pr.name, "lines": lines, "heard": {str(k): v for k, v in heard.items()}})
json.dump(out, sys.stdout)
