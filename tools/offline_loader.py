#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""One HTML file that loads a converted pack (tools/ct2mtx's .mtx) onto MiniTraxFM standard: the site's Load a pack page
(fm1-base's backup page with the sample bank's section), to open from the disk in Chrome or Edge.

    python3 tools/offline_loader.py OUT.html
"""
import sys
from pathlib import Path

import make_pages as M

if len(sys.argv) != 2:
    sys.exit(__doc__)
web = M.SRC / "app" / "web"
extras = ("const EXTRAS = (() => {\n" +
          M.strip_module((web / "samples" / "loom_samples.js").read_text(encoding="utf-8")) + "\n" +
          (web / "backup" / "extras.js").read_text(encoding="utf-8") + "})();")
note = ("<b>A converted song</b> (a <code>.mtx</code> file) loads with Restore. Press <b>SEL</b> on the FM-1 when it asks; the "
        "samples follow, so leave it connected until this page says it is done. It is for MiniTraxFM standard, not the SD version.")
conf = M.base_site.read_conf(M.SRC / "app" / "fm1.toml")
page = M.base_site.tool_pages(M.SRC / "app", conf, {"NAME": M.NAME, "EXTRAS_JS": extras, "EXTRA": "\n  <li>" + note + "</li>",
                                                  "TERMINAL": "The songs are made from Circuit Tracks packs by the converter (tools/ct2mtx)."})["backup/index.html"]
Path(sys.argv[1]).write_text(page, encoding="utf-8")
print(f"{sys.argv[1]}: {len(page)} bytes")
