// SPDX-License-Identifier: MPL-2.0
// The page as RosettaGM hosts it, where it sends over USB by itself: site/ with RosettaGM's menu, head and links.
//   node rosettagm.mjs ROSETTAGM      (its checkout; then run python3 tools/build_site.py there, which fills in the menu)
// The SD version isn't offered there: it has no public download.
import { cpSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
const repo = process.argv[2], site = fileURLToPath(new URL('site/', import.meta.url));
if (!repo) throw new Error('usage: node rosettagm.mjs ROSETTAGM');
const at = 'm-vave/fm-1/circuit2minitrax/', out = `${repo}/${at}`, up = '../../../', fm1 = 'https://guinanno1.github.io/fm1-minitrax/', git = 'https://github.com/GuinanNo1/fm1-minitrax';
rmSync(out, { recursive: true, force: true });
cpSync(site, out, { recursive: true, filter: (f) => !/(onefile\.json|\.DS_Store)$/.test(f) });
const { commit, built } = JSON.parse(readFileSync(`${site}firmware.json`, 'utf8'));
writeFileSync(`${out}firmware.json`, `${JSON.stringify({ commit, built })}\n`);
const full = execFileSync('git', ['rev-parse', commit], { cwd: site, encoding: 'utf8' }).trim();

let html = readFileSync(`${site}index.html`, 'utf8');
const put = (from, to) => { if (html.split(from).length !== 2) throw new Error(`site/index.html must have ${from} once`); html = html.replace(from, () => to); };
const title = 'Circuit2MiniTrax: Circuit packs to M-Vave FM-1 (MiniTraxFM)', url = `https://guinanno1.github.io/RosettaGM/${at}`;
const desc = 'Circuit2MiniTrax turns projects from a Circuit Tracks or Circuit Rhythm pack into a MiniTrax pack for an M-Vave FM-1 with the MiniTraxFM firmware. Hear them on the page, then send them over USB. Runs in your browser.';
put('<title>Circuit2MiniTrax converter</title>', `<title>${title}</title>
<meta name="description" content="${desc}">
<meta property="og:type" content="website">
<meta property="og:site_name" content="RosettaGM">
<meta property="og:title" content="${title}">
<meta property="og:description" content="${desc}">
<meta property="og:url" content="${url}">
<meta property="og:image" content="https://guinanno1.github.io/RosettaGM/img/brand/rosetta-gm-og.png">
<meta property="og:image:width" content="1200">
<meta property="og:image:height" content="630">
<meta property="og:image:alt" content="RosettaGM logo: the words rosetta GM on a dark stone tablet">
<meta name="twitter:card" content="summary_large_image">
<link rel="icon" href="${up}favicon.ico?v=2" sizes="32x32">
<link rel="icon" href="${up}favicon.svg?v=2" type="image/svg+xml">
<link rel="apple-touch-icon" href="${up}apple-touch-icon.png?v=2">
<link rel="manifest" href="${up}site.webmanifest?v=2">`);
html = html.replace(/<meta name="claude:search"[^>]*>\n/, '');
// the menu's own rules, out of RosettaGM's sheet: the rest of it would clash with the page's
const rules = readFileSync(`${repo}/css/app.css`, 'utf8').split('\n').filter((l) => /^\.(sitenav|navgroups?|brand-mark)\b.*\}\s*$/.test(l));
writeFileSync(`${out}nav.css`, `/* RosettaGM's menu, copied from css/app.css by fm1-minitrax's web-converter/rosettagm.mjs */\n${rules.join('\n')}\na { color: var(--accent); }\n`);
put('<link rel="stylesheet" href="page.css">', '<link rel="stylesheet" href="page.css">\n<link rel="stylesheet" href="nav.css">');
put('<header class="wrap">', `<nav class="sitenav" aria-label="RosettaGM">
  <div class="wrap">
    <a class="brand" href="${up}" title="RosettaGM home: all devices, packs and tools"><img class="brand-mark" src="${up}img/brand/rosetta-gm-stone.svg?v=2" alt="" width="22" height="22">rosetta<b>GM</b></a>
    <ul class="navgroups">
      <li class="navgroup current">
        <button type="button" aria-haspopup="true">MIDI Converters</button>
      </li>
    </ul>
  </div>
</nav>
<header class="wrap">`);
put('and play them on MiniTraxFM below.', `and play them below as an FM-1 with the <a href="${fm1}">MiniTraxFM</a> firmware would.`);
put(' The SD version\'s files have only been tried in the emulator so far.</p>', ` They need MiniTraxFM on the FM-1 (<a href="${fm1}install/">install it</a>), not the firmware it comes with. For testing: please <a href="https://github.com/GuinanNo1/RosettaGM/issues">report problems</a>.</p>`);
put('<fieldset class="versions" id="version">', '<fieldset class="versions" id="version" hidden>');
put('Save it with <b>Save to a file</b> on the Load a song page, then open that file here.', `Save it with <b>Save to a file</b> on MiniTraxFM's <a href="${fm1}backup/">Load a pack page</a>, in Chrome or Edge, then open that file here.`);
put('Open <b>Load a song (standard).html</b> from the MiniTraxFM test package, in Chrome or Edge, and choose the file.', `Open this page, or MiniTraxFM's <a href="${fm1}backup/">Load a pack page</a>, in Chrome or Edge on a computer, and choose the file you downloaded.`);
put('Pack reading is from RosettaGM. <span id="build"></span></p>', `The converter is MPL-2.0. The firmware that runs in the page is under the GPL, version 3: its <a href="${git}/tree/${full}">source</a> and <a href="${git}/blob/${full}/LICENSING.md">licences</a>. <span id="build"></span></p>
<p>Not affiliated with M-Vave, Novation or Focusrite; product names are trademarks of their owners. Part of <a href="${up}">RosettaGM</a>. <a href="${git}">Source on GitHub</a> · <a href="https://github.com/GuinanNo1/RosettaGM/issues">Report a problem</a></p>`);
put('<script type="module" src="js/page.js"></script>', `<script type="module" src="${up}js/filepick.js?v=20261229ip"></script>\n<script type="module" src="js/page.js"></script>`);
writeFileSync(`${out}index.html`, html);
