# SPDX-License-Identifier: MPL-2.0
"""For knit.mjs: tools/ct2mtx's answers for the patches, reverbs and delays read as JSON from standard input."""
import json, os, sys
sys.path.insert(0, os.path.join(sys.argv[1], "tools", "ct2mtx"))
import fxmap, knitmap as K
q = json.load(sys.stdin)
knit = []
for hexed, bpm, vel in q["patches"]:
    p = bytes.fromhex(hexed)
    v, notes, gain = K.to_knit(p, bpm, vel)
    knit.append([[list(x) for x in v.items()], notes, gain, K.note_velocity(K.resolve(p), vel)])
json.dump({"knit": knit, "reverb": [fxmap.reverb(*x) for x in q["reverb"]], "delay": [fxmap.delay(*x) for x in q["delay"]]}, sys.stdout)
