#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Charles Vestal
"""One HTML file that installs a package from a GitHub build, for a test on an FM-1 without the public Install page:
fm1-base's installer page (base/web/installer.html) with the package and its resources inside it.

    python3 tools/offline_installer.py PACKAGE.fwsc OUT.html [--version TEXT]

PACKAGE-res.bin beside the package goes in too. Open OUT.html from the disk in Chrome or Edge. The page never offers
m-bootloader (the site's Install does, page_of's boot), and has no backup page to point to: its words say to back up with the tools of the firmware on it now.
"""
import argparse
import base64
import hashlib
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


def page_of(package, version, backup=False, boot=False):
    """the installer with PACKAGE and its resources inside (backup: the site's, with its backup page beside it; boot: with
    m-bootloader to choose, never chosen beforehand)"""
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
    if boot:
        mb = (web / "m-bootloader" / f"fm1-uboot-{M.base_site.MBOOT_VERSION}.fwsc").read_bytes()
        meta["boot"] = {"pkg": data_url(mb), "version": M.base_site.MBOOT_VERSION, "sha256": hashlib.sha256(mb).hexdigest()}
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
    if boot:                                       # (said plainly: it is the one thing here that can need more than a cable)
        v = M.base_site.MBOOT_VERSION
        for old, new in (
                ('mboot: "Also install m-bootloader: hold PLAY', f'mboot: "Optional: also install m-bootloader {v}. Hold PLAY'),
                ('mbootwhy: "An open bootloader by', 'mbootwhy: "{{NAME}} doesn\'t need it, so leave this off if you\'re not sure. It replaces the '
                 'program that starts the FM-1. Leave it off on an FM-1 bought in late 2026 or later: with the newer flash chip, one did not start after an '
                 'earlier version. If writing it is cut off, the FM-1 may not start, and a USB cable alone may not bring it back. '
                 'It is an open bootloader by'),
                ('(MIT). It replaces M-VAVE\'s bootloader and stays', '(MIT). It stays'),
                ('confirmboot: "m-bootloader is written after the firmware: the FM-1 restarts once more for it."',
                 'confirmboot: "You chose m-bootloader too. It is written after the firmware, and the FM-1 restarts once more for it. Don\'t unplug '
                 'the cable or switch off until this page says Done, with m-bootloader."'),
                ('mbootwhy: "Julius Vitkauskas による', 'mbootwhy: "{{NAME}} には必要ありません。迷ったら選ばないでください。2026 年後半以降に購入した FM-1 では選ばないでください（新しいフラッシュチップの 1 台が、以前のバージョンの書き込み後に起動しませんでした）。書き込みが途中で切れると FM-1 が'
                 '起動しなくなり、USB ケーブルだけでは戻せないことがあります。Julius Vitkauskas による')):
            page = once(page, old, new)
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
