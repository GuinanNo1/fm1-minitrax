#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""MiniTraxFM's web pages, laid out as GIO-1's site is:

  index.html              what it is, and the ways in
  emu/index.html          Try Out: the firmware itself in the browser (./build.sh --web), the demo pack in it
  install/index.html      Install: fm1-base's web installer (Chrome or Edge, USB)
  guide/index.html        Quick Guide, its pictures taken by tools/guide_shots.xy
  mirror/index.html       Mirror: the FM-1's screen and panel (fm1-base's; needs a firmware with mirror = true)
  backup/index.html       load a converted pack, back one up (fm1-base's, with app/web/backup/extras.js)
  licences/index.html     credits, licences, the source of this very build

  tools/make_pages.py VERSION OUT_DIR [--package X.fwsc] [--before Y.fwsc] [--esbuild PROGRAM] [--note TEXT]

Each page holds everything it needs but the shared fonts, pictures and stylesheet, so the folder works from the disk as it
does from a server: USB needs one or the other (claude.ai's pages have none). --package puts the firmware in the
installer (X-res.bin beside it goes along); without it Install says that there is none in this copy.
Before: ./build.sh --web and ./build.sh --host (the demo pack and the pictures). ESBUILD: esbuild 0.25 (default: on PATH)."""
import argparse
import base64
import html
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

SRC = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SRC / "base" / "tools"))
import make_site as base_site  # noqa: E402  (fm1-base's: the installer, the backup page, the package format)
from make_site import product_of, strip_module  # noqa: E402

NAME = "MiniTraxFM"
REPO = "https://github.com/GuinanNo1/fm1-minitrax"
SITE = SRC / "app" / "web" / "site"
CONVERTER = "https://guinanno1.github.io/RosettaGM/m-vave/fm-1/circuit2minitrax/"    # one copy, with RosettaGM's converters
# the Circuit Tracks' track colours, as app/pages.c's "circuit" theme: synth 1 violet, synth 2 pale green, midi 1
# blue, midi 2 pink, drum 1 orange, drum 2 yellow, drum 3 purple, drum 4 aqua
TRACKS = ["#9660ec", "#8ce28c", "#468cff", "#ff6ebe", "#ff8c28", "#fad632", "#b854d6", "#3cdcdc"]
TRACK_NAMES = ["Synth 1", "Synth 2", "MIDI 1", "MIDI 2", "Drum 1", "Drum 2", "Drum 3", "Drum 4"]
# Components' charcoal: one palette, dark (the editor has no light one)
PALETTE = {"bg": "#161618", "card": "#222226", "now": "#2c2c31", "rule": "#34343a", "muted": "#a3a3ab", "ink": "#f0f0f2",
           "accent": "#00d1ff", "on": "#06222b", "teal": "#3cdcdc", "bad": "#ff5c5c", "focus": "#00d1ff", "wave": "#6e6e78"}


def tokens(p):
    """the palette under every name the site's pages use for it (the landing's, the manual's, the installer's, the
    backup's, the emulator's)"""
    names = {"bg": ("ground", "bg", "paper"), "card": ("card", "panel"), "now": ("now",), "rule": ("rule", "line"),
             "muted": ("muted", "dim"), "ink": ("ink", "fg", "text"), "accent": ("accent", "red", "link"),
             "on": ("on-accent",), "teal": ("teal",), "bad": ("bad",), "focus": ("focus",), "wave": ("wave",)}
    out = [f"--{n}: {p[k]};" for k, ns in names.items() for n in ns]
    out.append(f"--key: {p['ink']}; --keytext: {p['bg']};")
    return " ".join(out)



MIRROR_DRAG = """
byRole.forEach((k, r) => {                             // (as on GIO-1's page) a knob: dragged, a detent every 8 pixels
  let last = null, acc = 0;
  k.g.addEventListener("pointerdown", (e) => {
    if (!control) return;
    e.preventDefault();
    k.g.setPointerCapture?.(e.pointerId);
    last = [e.clientX, e.clientY];
    acc = 0;
  });
  k.g.addEventListener("pointermove", (e) => {
    if (!last) return;
    acc += (e.clientX - last[0]) - (e.clientY - last[1]);
    last = [e.clientX, e.clientY];
    const n = Math.trunc(acc / 8);
    if (!n) return;
    acc -= n * 8;
    const q = rq.length && rq[rq.length - 1];          // (still waiting to go: added to it)
    if (q && q[0] === 3 && q[1] === r && Math.abs(((q[2] << 24) >> 24) + n) <= 127) q[2] = (((q[2] << 24) >> 24) + n) & 255;
    else rsend(3, r, Math.max(-127, Math.min(127, n)) & 255);
  });
  const up = () => { last = null; };
  for (const t of ["pointerup", "pointercancel", "lostpointercapture"]) k.g.addEventListener(t, up);
});
"""


NAV = [("emu/", "Try Out"), ("install/", "Install"), ("backup/", "Load a Pack"), ("guide/", "Quick Guide"), ("mirror/", "Mirror")]
SHOTS = [("scenes", "Scenes", "White keys start scenes, black keys mute tracks."),
         ("projects", "Projects", "Line up the next project while this one plays."),
         ("mixer", "Mixer", "Four faders at a time on the four knobs."),
         ("masterfx", "Master FX", "An effect under each white key, while you hold it.")]


def once(page, old, new, where):
    if page.count(old) != 1:
        raise SystemExit(f"make_pages: {where} must contain {old[:70]!r} once, not {page.count(old)} times")
    return page.replace(old, new)


def dress(page, here, note=""):
    """a page with the site's palette, header and footer; here: its folder ("" the front page); note: a line over it"""
    up = "../" if here else ""
    links = "".join(f'<a href="{up}{d}index.html"' + (' aria-current="page"' if d == here else "") + f">{t}</a>" for d, t in NAV)
    top = (f'<header class="mt-top"><div><a class="mt-brand" href="{up}index.html"><img src="{up}img/logo.svg" alt="">{NAME}</a>'
           f'<nav aria-label="{NAME}">{links}</nav></div></header>')
    foot = (f'<footer class="mt-foot">{NAME} is independent firmware, not affiliated with Novation, Focusrite or M-VAVE. Novation and '
            'Circuit are trademarks of Focusrite Audio Engineering; M-VAVE and FM-1 are trademarks of their owner. '
            f'<a href="{REPO}">Source</a> · <a href="{up}licences/index.html">Credits and licences</a></footer>')
    if page.count("</head>") != 1 or not re.search(r"<body[^>]*>", page):
        raise SystemExit(f"dress: {here or 'index'}: no head or body")
    p = tokens(PALETTE)
    head = (f'<link rel="stylesheet" href="{up}fonts/fonts.css"><style>:root, :root[data-theme="light"], :root[data-theme="dark"] '
            f'{{ {p} color-scheme: dark; }} @media (prefers-color-scheme: light) {{ :root:not([data-theme="dark"]) {{ {p} color-scheme: dark; }} }}'
            f':root {{ --panel-lit: #9660ec; --panel-lit-ink: #ffffff; --panel-lit-white: #c9b2f6; --panel-lit-black: #3cdcdc; --panel-dim: #4a3a6e; '
            f'--panel-dim-white: #dcd4ee; --panel-dim-black: #8fd8d8; }}</style><link rel="stylesheet" href="{up}site.css">')
    page = page.replace("</head>", head + "</head>")
    note = f'<p class="mt-note">{note}</p>' if note else ""
    page = re.sub(r"(<body[^>]*>)", lambda m: m.group(1) + top + note, page, count=1)
    return page.replace("</body>", foot + "</body>")


def data_url(raw, kind="application/octet-stream"):
    return f"data:{kind};base64," + base64.b64encode(raw).decode()


def script(js):
    """JavaScript safe inside a script element"""
    return js.replace("</script", "<\\/script").replace("<!--", "<\\!--")


def bundle(esbuild, code, folder, name=None):
    args = [esbuild, "--bundle", "--format=iife", "--charset=ascii", "--log-level=warning"] + ([f"--global-name={name}"] if name else [])
    return subprocess.run(args, input=code, cwd=folder, capture_output=True, text=True, check=True).stdout


# what the emulator's page needs to run from the disk, where it can't fetch: its files inside it. The sound runs in a
# worklet, from a blob; a browser that takes none gets the same code on the page (a ScriptProcessor), as in GIO-1's
# tools/make_local_emu.py
LOCAL = """
const MT_BYTES = (b64) => Uint8Array.from(atob(b64), (c) => c.charCodeAt(0));
let mtWorklet = false;
async function mtLoad(ac) {
  if (!ac.audioWorklet) return;
  for (const url of [() => URL.createObjectURL(new Blob([MT_WORKLET], { type: "text/javascript" })),
                     () => "data:text/javascript;base64," + btoa(MT_WORKLET)])
    try { await ac.audioWorklet.addModule(url()); mtWorklet = true; return; } catch { /* the next way */ }
}
function mtNode(ac) {
  if (mtWorklet) return new AudioWorkletNode(ac, "fm1", { numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2] });
  const ch = new MessageChannel(), Q = 128, BUF = 2048, L = new Float32Array(Q), R = new Float32Array(Q);
  let Proc = null;
  const setTime = new Function("AudioWorkletProcessor", "registerProcessor", "sampleRate",
    "var currentTime = 0;" + MT_WORKLET + ";return (t) => { currentTime = t; };")(class { constructor() { this.port = ch.port2; } },
    (n, c) => { Proc = c; }, ac.sampleRate);
  const proc = new Proc(), sp = ac.createScriptProcessor(BUF, 1, 2);
  sp.onaudioprocess = (e) => {
    const l = e.outputBuffer.getChannelData(0), r = e.outputBuffer.getChannelData(1);
    for (let i = 0; i < BUF; i += Q) { setTime(e.playbackTime + i / ac.sampleRate); proc.process([], [[L, R]]); l.set(L, i); r.set(R, i); }
  };
  return { port: ch.port1, connect: (d) => sp.connect(d) };
}
"""


def emu_page(esbuild, demo, note):
    emu = SRC / "app" / "build" / "emu"
    if not (emu / "app.wasm").exists():
        raise SystemExit("no app/build/emu/app.wasm: run ./build.sh --web first")
    page, wasm, where = (emu / "index.html").read_text(encoding="utf-8"), (emu / "app.wasm").read_bytes(), "the emulator's page"
    app = bundle(esbuild, 'export * from "./app.js";', emu, "MT_APP")
    worklet = bundle(esbuild, 'import "./app_worklet.js"; import "./worklet.js";', emu)
    page = once(page, 'fetch("app.wasm").then((r) => { if (!r.ok) throw new Error(`app.wasm: ${r.status}`); return r.arrayBuffer(); })',
                "Promise.resolve(MT_BYTES(MT_WASM).buffer)", where)
    page = once(page, 'ac.audioWorklet.addModule("app_worklet.js").catch(() => {})\n'
                '                                        .then(() => ac.audioWorklet.addModule("worklet.js"))', "mtLoad(ac)", where)
    page = once(page, 'new AudioWorkletNode(ac, "fm1", { numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2] })', "mtNode(ac)", where)
    page = once(page, 'await import("./app.js").catch(() => null)', "MT_APP", where)
    # (no fm1-reader in this build: the computer's own screen reader gets the words, without the extra voice)
    page = once(page, 'import("./reader/words.js").then((m) => { spoken = m.spoken; return m; }).catch(() => null)', "Promise.resolve(null)", where)
    page = once(page, '    <label><input type="radio" name="speak" value="voice"> Built-in voice</label>\n', "", where)
    page = page.replace('["sr", "voice", "off"].includes(prefs.speak)', '["sr", "off"].includes(prefs.speak)')
    files = (f'<script>\n/* the files of this page, inside it (tools/make_pages.py) */\nconst MT_WASM = "{base64.b64encode(wasm).decode()}";\n'
             f'const MT_WORKLET = {script(json.dumps(worklet))};\nglobalThis.MT_DEMO = "{base64.b64encode(demo).decode()}";\n{LOCAL}</script>\n')
    page = once(page, "</body>", f"<script>\n{script(app)}</script>\n</body>", where)   # (after the page's own, whose names it uses)
    return dress(once(page, '<script>\n"use strict";', files + '<script>\n"use strict";', where), "emu/", note)


INSTALL_NONE = """<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Install MiniTraxFM</title></head><body class="own"><main><h1>Install</h1><p>{why}</p>
<p><a class="btn main" href="../emu/index.html">Try Out</a></p></main></body></html>"""
FRAMED = ("<script>if (window.top !== window) document.querySelector('.mt-top').insertAdjacentHTML('afterend', '<p class=\"mt-note\"><b>USB "
          "doesn\\u2019t work in this preview.</b> Open this page from the downloaded copy, in Chrome or Edge.</p>');</script>")


PAD = "<style>body { padding: 0 16px; } body > main { padding-left: 0; padding-right: 0; }</style>"


def install_page(pkg, version, note, why, before=None):
    """the installer; before: the version before, (its package, its version), on a page of its own (install/before.html) this one links to"""
    if not pkg:
        return dress(INSTALL_NONE.format(why=why), "install/", note), None
    import offline_installer
    page = offline_installer.page_of(pkg, version, backup=True, boot=True)   # (m-bootloader to choose: Ian, 2 Jan 2027)
    # the site's header reaches out over 16 px of the body's padding, which the installer keeps on its main instead
    page = once(page, "</head>", PAD + "</head>", "the installer")
    old = None
    if before:
        old = once(offline_installer.page_of(*before, backup=True), "</head>", PAD + "</head>", "the installer")
        old = once(old, "<h1>Install {}</h1>".format(NAME), f"<h1>Install {NAME} {before[1]}</h1>\n  <p>The version before {version}. Your projects stay. "
                   f"MiniTrax Packs made for {version} load on {version} only.</p>", "the installer")
        old = dress(old.replace("</body>", FRAMED + "</body>"), "install/", note)
        page = once(page, '<h2 data-t="stockh">', f'<h2>Back to MiniTraxFM {before[1]}</h2>\n  <p class="small">If {version} gives you trouble, you can go back to the version '
                    f'before it. Your projects stay. <a href="before.html">Install MiniTraxFM {before[1]}</a></p>\n  <h2 data-t="stockh">', "the installer")
    return dress(page.replace("</body>", FRAMED + "</body>"), "install/", note), old


def minitrax_packs(page):
    """fm1-base's backup page in Ian's words: a MiniTrax Pack, loaded to the FM-1 or downloaded from it; Load first"""
    where = "base/web/backup/index.html"
    a, b, c = page.index('<section class="card" aria-labelledby="bh">'), page.index('<section class="card" aria-labelledby="rh">'), page.index('<ul class="small">')
    page = page[:a] + page[b:c] + page[a:b] + page[c:]
    lede = re.search(r'<p class="lede">.*?</p>', page, re.S)[0]
    push = re.search(r'(?<=<h2 id="rh">Restore</h2>\n)  <p>.*?</p>', page, re.S)[0]
    pull = re.search(r'(?<=<h2 id="bh">Back up</h2>\n)  <p>.*?</p>', page, re.S)[0]
    for old, new in (
            ("<title>Backup ", "<title>MiniTrax Packs "), (f"<h1>Back up {NAME}</h1>", "<h1>MiniTrax Packs</h1>"),
            (lede, '<p class="lede">A MiniTrax Pack (<code>.mtxpack</code>) is everything MiniTraxFM plays: up to eight projects, their samples and your presets. It is '
                   "always loaded or downloaded as a whole. Connect the FM-1 with a USB cable, and use Chrome or Edge.</p>"),
            (push, "  <p>This <b>replaces everything</b> in MiniTrax. Stop it first, choose your MiniTrax Pack and press Load. The FM-1 then "
                   "asks <b>Load these projects?</b> Press <kbd>SEL</kbd> to load them, or <kbd>HOME</kbd> to keep what you have.</p>"),
            (pull, "  <p>This saves everything in MiniTrax to one <b>.mtxpack</b> file on this computer. Stop it first, so that changes "
                   "you haven't saved yet go in too.</p>"),
            ('<h2 id="rh">Restore</h2>', '<h2 id="rh">Load a MiniTrax Pack to the FM-1</h2>'),
            ('<h2 id="bh">Back up</h2>', '<h2 id="bh">Download the MiniTrax Pack from the FM-1</h2>'),
            ('type="button" disabled>Restore</button>', 'type="button" disabled>Load</button>'),
            ('type="button">Back up</button>', 'type="button">Download</button>'),
            ("Choose a backup&hellip;", "Choose a MiniTrax Pack&hellip;"), ("<li>A backup doesn't hold", "<li>A MiniTrax Pack doesn't hold"),
            ("either what was there or\n    the backup, never a mix", "either what was there or\n    the MiniTrax Pack, never a mix"),
            ("Press Back up or Restore again.", "Press Load or Download again."), ("}-backup-${", "}-pack-${"),
            ("can't restore it. Nothing", "can't load it. Nothing"), ("first, then restore it.", "first, then load it."),
            ("without backup, update it", "that can't send MiniTrax Packs, update it"), ("without restore, update it", "that can't take MiniTrax Packs, update it"),
            ("Ready to restore. Stop", "Ready to load. Stop"), ("first, then press Restore.", "first, then press Load."),
            ("Restored. Now sending", "Loaded. Now sending"), ("Restore again to send them.", "Load again to send them."),
            ("then restore again. Nothing", "then load again. Nothing"), ("restored the backup and reloaded everything", "has the MiniTrax Pack and reloaded everything"),
            ("restored the backup, but not", "has the MiniTrax Pack, but not"), ("To back up every project", "To download every project"),
            ("asks <b>RESTORE FROM USB?</b> on the FM-1. Press <kbd>SEL</kbd> to restore, or",      # (app/songload.c's question)
             "asks <b>Load these projects?</b> on the FM-1. Press <kbd>SEL</kbd> to load them, or")):
        page = once(page, old, new, where)
    # the words that come more than once, in the page's messages
    for old, new in (("ress Back up again", "ress Download again"), ("ress Restore again", "ress Load again"), ("and back up again", "and download again"),
                     ("and back up \"", "and download \""), ("Restoring leaves", "Loading it leaves"), ("Not restored. ", "Not loaded. "),
                     ("his backup", "his MiniTrax Pack"), ("This is a backup", "This is a MiniTrax Pack"), ("${NAME} backup.", "MiniTrax Pack."),
                     ("${esc(FW.name)} backup (", "MiniTrax Pack ("), ("take a backup that", "take a MiniTrax Pack that"),
                     ("The backup arrived", "The MiniTrax Pack arrived"), ("piece of the backup", "piece of the MiniTrax Pack"),
                     ("eceiving the backup", "eceiving the MiniTrax Pack"), ("ending the backup", "ending the MiniTrax Pack")):
        if old not in page:
            raise SystemExit(f"make_pages: {where} no longer says {old!r}")
        page = page.replace(old, new)
    return page


def tool_pages(conf):
    """the Load a pack and Mirror pages (fm1-base's), as text"""
    extras = ("const EXTRAS = (() => {\n" +
              strip_module((SRC / "app" / "web" / "samples" / "loom_samples.js").read_text(encoding="utf-8")) + "\n" +
              (SRC / "app" / "web" / "backup" / "extras.js").read_text(encoding="utf-8") + "})();")
    extra = ("\n  <li>MiniTrax Packs come from Circuit2MiniTrax, or from Download here. They are <code>.mtxpack</code> files; an older <code>.mtx</code> "
             "works too. Packs from Circuit2MiniTrax 2 need MiniTraxFM 1.0 or later: if the FM-1 says a pack is for another version, "
             '<a href="../install/index.html">install the newest MiniTraxFM</a>. Older packs load on 1.0 as they are.</li>')
    terminal = ("From a terminal, in MiniTraxFM's source folder: <code>python3 base/tools/fm1_backup.py restore FILE.mtxpack</code> "
                "for the projects, then <code>python3 tools/loom_samples.py restore FILE.mtxpack</code> for the samples.")
    t = base_site.tool_pages(SRC / "app", dict(conf, mirror=True), {"NAME": NAME, "EXTRAS_JS": extras, "EXTRA": extra, "TERMINAL": terminal})
    backup, mirror, where = t["backup/index.html"], t["mirror/index.html"], "base/web/mirror/index.html"
    backup = once(backup, 'accept=".mtxpack"', 'accept=".mtxpack,.mtx"', "base/web/backup/index.html")
    backup = minitrax_packs(backup)
    # three changes made for GIO-1's Mirror (its tools/fm1base_web/README.md): it waits for Connect, sends nothing as the page
    # closes (the likeliest cause of a crash in Chrome), and a knob can be dragged
    mirror = once(mirror, 'navigator.permissions?.query({ name: "midi", sysex: true }).then((p) => { if (p.state === "granted") connect(); }).catch(() => {});', "", where)
    mirror = once(mirror, 'addEventListener("pagehide", () => { if (control) setControl(false); send(0); });', "", where)
    mirror = once(mirror, "  }, { passive: false });\n});\n", "  }, { passive: false });\n});\n" + MIRROR_DRAG, where)
    mirror = mirror.replace("Scroll over a knob to turn it.", "Drag a knob up or down, or scroll over it, to turn it.")
    return backup, mirror


def demo_and_shots(img):
    """the demo pack, and the front page's pictures of it on the FM-1's screen (tools/page_shots.xy) and the Quick Guide's (tools/guide_shots.xy)"""
    from PIL import Image
    host = SRC / "app" / "build" / "host" / "minitrax_host"
    if not host.exists():
        raise SystemExit("no host simulator: run ./build.sh --host first")
    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        subprocess.run([sys.executable, str(SRC / "tools" / "demo_pack.py"), str(d / "demo.mtxpack")], check=True)
        demo = (d / "demo.mtxpack").read_bytes()
        at = next(m.start() for m in re.finditer(b"LSMP", demo)      # (the bank's own first bytes are the same four)
                  if m.start() + 12 + int.from_bytes(demo[m.start() + 4:m.start() + 8], "little") == len(demo))
        (d / "demo.bak").write_bytes(demo[:at])
        (d / "bank.bin").write_bytes(demo[at + 8:-4])
        guide = re.findall(r"img/(g_\w+)\.png", (SITE / "guide.html").read_text(encoding="utf-8"))
        for xy, names in (("page_shots.xy", [f for f, _, _ in SHOTS]), ("guide_shots.xy", guide)):
            (d / xy).write_text((SRC / "tools" / xy).read_text().replace("(@:", "(at:").replace("@", str(d)))
            r = subprocess.run([str(host), str(d / xy), str(d)], capture_output=True, text=True)
            if "FAIL" in r.stdout:                # (a page isn't where the guide says)
                raise SystemExit(f"make_pages: {xy}: " + "; ".join(x for x in r.stdout.splitlines() if "FAIL" in x))
            for f in names:
                if not (d / f"{f}.png").exists():
                    raise SystemExit(f"make_pages: no picture {f}: {r.stdout[-800:]}")
                im = Image.open(d / f"{f}.png").convert("RGB")
                im.resize((480, 480), Image.NEAREST).save(img / f"{f}.png", optimize=True)
    return demo


def licences_page(version, sha):
    """credits and the notices the licences ask for, from LICENSING.md: the parts still in MiniTraxFM"""
    lic = (SRC / "LICENSING.md").read_text(encoding="utf-8")
    psx = re.search(r"```\n(Copyright \(c\) 2025 Charles Vestal.*?)```", lic, re.S)[1]
    bsd = re.search(r"```\n(Copyright \(c\) 2014, Kenneth MacKay.*?)```", lic, re.S)[1]
    mit = psx.split("\n\n", 1)[1]
    ctt = (SRC / "tools" / "ct2mtx" / "vendor" / "LICENSE.circuit-tracks-tools").read_text(encoding="utf-8")
    boot = (SRC / "base" / "web" / "m-bootloader" / "LICENSE").read_text(encoding="utf-8")
    rows = [("MiniTraxFM, a fork of LOOM-8 by Charles Vestal", "MPL-2.0"),
            ("fm1-base by Charles Vestal and felucca-bsp, from Felucca by Leo Kuroshita (Hügelton Instruments)", "MPL-2.0"),
            ("Second-core audio: keremimo. USB MIDI host: Adrien Tibi and Kerem Kilic (Melodee)", "MPL-2.0"),
            ("Bluetooth MIDI: Optimist's stack by Henri David", "MPL-2.0"),
            ("Bluetooth pairing keys: micro-ecc by Kenneth MacKay", "BSD-2-Clause, below"),
            ("Radio set-up and boot files: JieLi's AC79 SDK. SBC encoder: Android Open Source Project, Broadcom", "Apache-2.0"),
            ("The Circuit synth: TracksDECK in RosettaGM, after circuit-tracks-tools by Namir Sayed-Ahmad Baraza", "MPL-2.0; MIT, below"),
            ("Plate reverb, and the 909 kick, snare and clap in the browser version: 9W9 by athousanddetails", "MPL-2.0, by permission"),
            ("PlayStation reverbs: PSXVerb by Charles Vestal. Unison: NuSaw. Chords: Chordism. Gate: Open-XY's Trance Gate", "MIT, below"),
            ("The 909 closed hat in the browser version: ER-99 by Matthew Cieplak, through 9W9. Not in the FM-1's firmware", "GPL-3.0"),
            ("m-bootloader by Julius Vitkauskas, which Install can also put on the FM-1", "MIT, below"),
            ("Recorded instruments in the browser version: VSCO 2 CE; singing bowl by hollandm (Freesound)", "CC0"),
            ("Barlow and Terminus, the typefaces", "SIL OFL 1.1"),
            ("The demo pack: written and synthesised for this page", "MPL-2.0")]
    body = "".join(f"<tr><td>{html.escape(a)}</td><td>{html.escape(b)}</td></tr>" for a, b in rows)
    notices = "".join(f"<details><summary>{t}</summary><pre>{html.escape(x.strip())}</pre></details>" for t, x in (
        ("MIT License: PSXVerb, NuSaw, Chordism, Open-XY's Trance Gate", "Copyright (c) 2025 Charles Vestal (PSXVerb)\nCopyright (c) 2026 "
         "Charles Vestal (NuSaw, Chordism)\nCopyright (c) 2026 Open-XY contributors (Trance Gate)\n\n" + mit),
        ("MIT License: circuit-tracks-tools", ctt), ("MIT License: m-bootloader", boot), ("BSD 2-Clause License: micro-ecc", bsd)))
    return dress(f"""<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>MiniTraxFM credits and licences</title></head><body class="own"><main><h1>Credits and licences</h1>
<p>MiniTraxFM is free software under the Mozilla Public License 2.0. The source of this version ({html.escape(version)}) is at
<a href="{REPO}/tree/{sha}">github.com/GuinanNo1/fm1-minitrax</a>, with <a href="{REPO}/blob/{sha}/LICENSING.md">LICENSING.md</a> saying where each part comes from.</p>
<div class="scroll"><table><thead><tr><th>What</th><th>Licence</th></tr></thead><tbody>{body}</tbody></table></div>
<h2>Licence texts</h2><p><a href="MPL-2.0.txt">MPL-2.0</a> · <a href="Apache-2.0.txt">Apache-2.0</a> · <a href="GPL-3.0.txt">GPL-3.0</a> · <a href="OFL.txt">SIL OFL 1.1</a></p>
{notices}</main></body></html>""", "licences/")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("version")
    ap.add_argument("out", type=Path)
    ap.add_argument("--package", type=Path)
    ap.add_argument("--before", type=Path, help="minitrax-X.fwsc, the version before: an installer of its own, to go back to")
    ap.add_argument("--esbuild", default="esbuild")
    ap.add_argument("--note", default="", help="a line over every page (a test copy: what it is)")
    ap.add_argument("--no-firmware-why", default="Installing on the FM-1 is on hold until the last pages are finished. Until then, MiniTraxFM runs in the browser.")
    a = ap.parse_args()
    conf = base_site.read_conf(SRC / "app" / "fm1.toml")
    out, note = a.out, html.escape(a.note)
    if out.exists():
        shutil.rmtree(out)
    for d in ("img", "emu", "install", "guide", "mirror", "backup", "licences"):
        (out / d).mkdir(parents=True)
    shutil.copytree(SRC / "base" / "web" / "fonts", out / "fonts")
    shutil.copy(SITE / "site.css", out)
    shutil.copy(SITE / "logo.svg", out / "img")
    demo = demo_and_shots(out / "img")

    def put(path, page):
        left = re.findall(r"\{\{[A-Z_]+\}\}", page)
        if left:
            raise SystemExit(f"make_pages: {path}: {left} not filled in")
        (out / path).write_text(page, encoding="utf-8")

    put("emu/index.html", emu_page(a.esbuild, demo, note))
    before = (a.before, re.fullmatch(r"minitrax-([\d.]+)", a.before.stem)[1]) if a.before else None
    install, old = install_page(a.package, a.version, note, html.escape(a.no_firmware_why), before)
    put("install/index.html", install)
    if old:
        put("install/before.html", old)
    backup, mirror = tool_pages(conf)
    put("backup/index.html", dress(backup.replace("</body>", FRAMED + "</body>"), "backup/", note))
    has = bool(conf.get("mirror"))
    put("mirror/index.html", dress(mirror.replace("</body>", FRAMED + "</body>"), "mirror/", note if has else
        f"<b>Not yet.</b> MiniTraxFM {html.escape(a.version)} doesn't send its screen to the computer. A later version will, and this page is ready for it."))
    guide = (SITE / "guide.html").read_text(encoding="utf-8")
    put("guide/index.html", dress(guide, "guide/", note))
    sha = subprocess.run(["git", "-C", str(SRC), "rev-parse", "HEAD"], capture_output=True, text=True, check=True).stdout.strip()
    put("licences/index.html", licences_page(a.version, sha))
    shutil.copy(SRC / "LICENSE", out / "licences" / "MPL-2.0.txt")
    shutil.copy(SRC / "COPYING", out / "licences" / "GPL-3.0.txt")
    shutil.copy(SRC / "base" / "LICENSES" / "Apache-2.0.txt", out / "licences")
    shutil.copy(SRC / "base" / "web" / "fonts" / "OFL.txt", out / "licences")
    land = (SITE / "index.html").read_text(encoding="utf-8")
    shots = "".join(f'<figure><img src="img/{f}.png" width="480" height="480" alt="The {t} page on the FM-1\'s screen"><figcaption><b>{t}</b>'
                    f"<span>{c}</span></figcaption></figure>" for f, t, c in SHOTS)
    tracks = "".join(f'<li style="background:{c}">{TRACK_NAMES[i]}</li>'
                     for i, c in enumerate(TRACKS))
    status = (f"This is version {html.escape(a.version)}, a test version. Pages and buttons may still change" +
              ("." if has else ", and Mirror comes with a later one."))
    for k, v in (("SHOTS", shots), ("TRACKS", tracks), ("STATUS", status),
                 ("CONVERT", f'<a href="{CONVERTER}">Convert your packs</a>' if CONVERTER else "The link to Circuit2MiniTrax goes here.")):
        land = land.replace("{{" + k + "}}", v)
    put("index.html", dress(land, "", note))
    for old in ("quickstart", "manual"):         # (the addresses of the site before this one)
        (out / old).mkdir()
        put(f"{old}/index.html", '<!doctype html><meta charset="utf-8"><title>MiniTraxFM Quick Guide</title>'
            '<meta http-equiv="refresh" content="0; url=../guide/index.html"><a href="../guide/index.html">Quick Guide</a>\n')
    (out / ".nojekyll").write_text("")
    print(f"site: {out}: {sum(f.stat().st_size for f in out.rglob('*') if f.is_file()) / 1048576:.1f} MB" + ("" if a.package else ", no firmware"))


if __name__ == "__main__":
    main()
