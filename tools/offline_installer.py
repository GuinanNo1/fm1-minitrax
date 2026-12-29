#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Charles Vestal
"""One HTML file that installs a package from a GitHub build, for a test on an FM-1 without the public Install page:
fm1-base's installer page (base/web/installer.html) with the package and its resources inside it.

    python3 tools/offline_installer.py PACKAGE.fwsc OUT.html [--version TEXT]

PACKAGE-res.bin beside the package goes in too. Open OUT.html from the disk in Chrome or Edge. The page never offers
m-bootloader, and has no backup page to point to: its words say to back up with the tools of the firmware on it now.
"""
import argparse
import base64
import html
import json
import re
from pathlib import Path

import make_pages as M


def data_url(raw):
    return "data:application/octet-stream;base64," + base64.b64encode(raw).decode()


def once(page, old, new):
    if page.count(old) != 1:
        raise SystemExit(f"base/web/installer.html must contain {old!r} once")
    return page.replace(old, new)


def page_of(package, version, backup=False):
    """the installer with PACKAGE and its resources inside (backup: the site's, with its backup page beside it)"""
    raw = package.read_bytes()
    product = M.product_of(raw)
    if not re.fullmatch(r"FM-1_(07|09)\d*", product):
        raise SystemExit(f"{package}: identity {product!r}: not a MiniTraxFM package")
    if b"FELUCCA-LOADER-1" not in raw:
        raise SystemExit(f"{package}: no update loader in it")
    name = "MiniTraxFM SD" if product.startswith("FM-1_09") else "MiniTraxFM"
    meta = {"version": version, "product": product, "pkg": data_url(raw), "backup": backup}
    res = package.with_name(package.stem + "-res.bin")
    if res.exists():
        from fm1_resources import payload_of
        payload_of(res.read_bytes())
        meta["res"] = data_url(res.read_bytes())
    web = M.SRC / "base" / "web"
    page = (web / "installer.html").read_text(encoding="utf-8")
    lib = "\n".join(M.strip_module((web / f).read_text(encoding="utf-8")) for f in ("fm1ports.js", "fm1pkg.js", "fm1ota.js"))
    if backup:
        page = page.replace('href="../backup/"', 'href="../backup/index.html"').replace('href="../"', 'href="../index.html"')
    else:
        page = once(page, 'confirmbak: "Installing can lose what {{NAME}} has saved."',
                    'confirmbak: "Installing erases the projects and presets the FM-1 has saved now. Save them first with the '
                    'page or tool of the firmware on it."')
        page = once(page, '  <p><a href="../" data-t="manual">Back to {{NAME}}</a></p>\n', "")
        page = once(page, '<p data-t="warn">', f'<p><b>A test build ({html.escape(version)}).</b> It has not run on a real '
                    'FM-1 yet.</p>\n  <p data-t="warn">')
    conf = M.base_site.read_conf(M.SRC / "app" / "fm1.toml")
    for key, val in (("RES", conf.get("resources_what", "")), ("RES_JA", conf.get("resources_what_ja", "")), ("NAME", name),
                     ("REPO", M.REPO), ("REPO_SHORT", M.REPO.replace("https://", "")),
                     ("LICENSE", conf.get("licence", "MPL-2.0")), ("CREDITS", "")):
        page = page.replace("{{" + key + "}}", val)
    return once(once(once(page, "/*LIB*/", lib), "/*META*/", json.dumps(meta)), "/*APP*/", "null")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("package", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--version", default="test build")
    a = ap.parse_args()
    page = page_of(a.package, a.version)
    a.out.write_text(page, encoding="utf-8")
    print(f"{a.out}: {M.product_of(a.package.read_bytes())}, {a.package.stat().st_size} bytes")


if __name__ == "__main__":
    main()
