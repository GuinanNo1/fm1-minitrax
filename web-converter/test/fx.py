# SPDX-License-Identifier: MPL-2.0
"""For fx.mjs: tools/ct2mtx's answers for the reverbs and delays read as JSON from standard input."""
import json, os, sys, types
sys.path.insert(0, os.path.join(sys.argv[1], "tools", "ct2mtx"))
import fxmap
from types import SimpleNamespace
q = json.load(sys.stdin)
json.dump({"reverb": [fxmap.reverb(*x) for x in q["reverb"]], "delay": [fxmap.delay(*x) for x in q["delay"]],
           "side": [fxmap.side_chain(SimpleNamespace(source=x[0], hold=x[1], decay=x[2], depth=x[3])) for x in q["side"]]}, sys.stdout)
