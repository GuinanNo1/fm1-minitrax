#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""One HTML file that loads a converted pack (tools/ct2mtx's .mtx) onto MiniTraxFM standard: the site's Load a pack page
(fm1-base's backup page with the sample bank's section), to open from the disk in Chrome or Edge.

    python3 tools/offline_loader.py OUT.html
"""
import re
import sys
from pathlib import Path

import make_pages as M

if len(sys.argv) != 2:
    sys.exit(__doc__)
web = M.SRC / "app" / "web"
extras = ("const EXTRAS = (() => {\n" +
          M.strip_module((web / "samples" / "loom_samples.js").read_text(encoding="utf-8")) + "\n" +
          (web / "backup" / "extras.js").read_text(encoding="utf-8") + "})();")
conf = M.base_site.read_conf(M.SRC / "app" / "fm1.toml")
page = M.base_site.tool_pages(M.SRC / "app", conf, {"NAME": M.NAME, "EXTRAS_JS": extras, "EXTRA": "", "TERMINAL": ""})["backup/index.html"]


def sub(old, new):
    global page
    if old not in page:
        sys.exit(f"offline_loader: base/web/backup/index.html no longer has {old!r}")
    page = page.replace(old, new)


sub('accept=".mtxpack"', 'accept=".mtxpack,.mtx"')      # (projects from before the packs of eight)
# the page's words: a project loaded, where the site's page has a backup restored
sub(f"<title>Backup · {M.NAME}</title>", f"<title>Load a project · {M.NAME}</title>")
sub(f"<h1>Back up {M.NAME}</h1>", f"<h1>Load a project onto {M.NAME}</h1>")
page, n = re.subn(r'<p class="lede">.*?</p>', '<p class="lede">Put a converted project (a <b>.mtxpack</b> or <b>.mtx</b> file) on an FM-1 that runs MiniTraxFM '
                  'standard. It is not for the SD version. Connect the FM-1 with a USB cable and use Chrome or Edge.</p>', page, count=1, flags=re.S)
load = re.search(r'<section class="card" aria-labelledby="rh">.*?</section>\n', page, re.S)
save = re.search(r'<section class="card" aria-labelledby="bh">.*?</section>\n\n?', page, re.S)
if not (n and load and save):
    sys.exit("offline_loader: base/web/backup/index.html has changed")
new = re.sub(r"<p>This puts a backup back.*?</p>", "<p>The project <b>replaces the projects, presets and samples</b> on the FM-1. Stop "
             "MiniTraxFM first. When its screen asks <b>RESTORE FROM USB?</b>, press <kbd>SEL</kbd> to load the project, or "
             "<kbd>HOME</kbd> to keep what you have. Leave the FM-1 connected until this page says Done, then press "
             "<kbd>PLAY</kbd>.</p>", load.group(), count=1, flags=re.S)
page = page.replace(load.group(), "").replace(save.group(), new + "\n" + save.group())
sub('<h2 id="rh">Restore</h2>', '<h2 id="rh">Load a project</h2>')
sub("Choose a backup&hellip;", "Choose a project&hellip;")
sub('type="button" disabled>Restore</button>', 'type="button" disabled>Load project</button>')
sub('<h2 id="bh">Back up</h2>', '<h2 id="bh">Save what is on the FM-1 (optional)</h2>')
sub('type="button">Back up</button>', 'type="button">Save to a file</button>')
sub("  <li>A backup doesn't hold the button calibration: it belongs to the FM-1.</li>\n", "")
sub("either what was there or\n    the backup, never a mix.", "either what was there or\n    the project, never a mix.")
sub("Ready to restore. Stop ${esc(FW.name)} first, then press Restore.", "Ready. Stop ${esc(FW.name)} first, then press Load project.")
sub("Sending the backup", "Sending the project")
sub("Press <kbd>SEL</kbd> to restore, or", "Press <kbd>SEL</kbd> to load the project, or")
sub("`Restored. Now sending", "`The project is on. Now sending")
sub("restored the backup and", "loaded the project and")
sub("restored the backup, but not", "loaded the project, but not")
sub("Restore again to send them.", "Press Load project again to send them.")
sub("Not restored.", "Not loaded.")
sub("then press Restore again.", "then press Load project again.")
sub("Press Restore again,", "Press Load project again,")
sub("Press Back up or Restore again.", "Press Load project again.")
sub("Choose a ${esc(FW.name)} backup (.${esc(FW.ext)}) instead.", "Choose a converted project (.${esc(FW.ext)}) instead.")
sub("Press Back up again", "Press Save to a file again")
sub("This file is not a ${NAME} backup.", "This file is not a project for ${NAME} standard.")
sub("This backup is", "This file is")
sub("in this backup are damaged", "in this file are damaged")
page = re.sub(r"\n  <li></li>", "", page)
Path(sys.argv[1]).write_text(page, encoding="utf-8")
print(f"{sys.argv[1]}: {len(page)} bytes")
