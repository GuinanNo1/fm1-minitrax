// SPDX-License-Identifier: MPL-2.0
// The whole page as one HTML file that opens from the disk, where it may use USB: site/ with its scripts bundled and its
// firmware inside.
//   node onefile.mjs ESBUILD OUT.html       (ESBUILD: the esbuild 0.25 program)
// It also writes site/onefile.json, the same page as a JSON string: what the served page hands out. (claude.ai adds its own
// code to every .html it serves.)
import { execFileSync } from 'node:child_process';
import { readFileSync, writeFileSync } from 'node:fs';
import { gzipSync } from 'node:zlib';
import { fileURLToPath } from 'node:url';
const [esbuild, out] = process.argv.slice(2), site = fileURLToPath(new URL('site/', import.meta.url));
if (!out) throw new Error('usage: node onefile.mjs ESBUILD OUT.html');
const bundle = (name) => execFileSync(esbuild, [`${site}js/${name}.js`, '--bundle', '--format=iife', '--minify', '--charset=ascii', '--define:import.meta.url=""', '--log-level=warning'], { encoding: 'utf8', maxBuffer: 1 << 26 });
const kept = {
  files: Object.fromEntries(['firmware.wasm', 'standard.wasm', 'three.wasm', 'firmware.json'].map((f) => [f, gzipSync(readFileSync(site + f), { level: 9 }).toString('base64')])),
  scripts: { worker: bundle('worker'), worklet: bundle('player-worklet') },
};
const safe = (js) => js.replaceAll('</script', '<\\/script').replaceAll('<!--', '<\\!--');
// when this copy was made, under the title: in site/index.html too, so that both say the same
const now = new Date().toISOString().slice(0, 16) + 'Z', stamp = /<time id="made"[^>]*>[^<]*<\/time>/;
let html = readFileSync(`${site}index.html`, 'utf8');
if (!stamp.test(html)) throw new Error('site/index.html must say when it was made');
html = html.replace(stamp, `<time id="made" datetime="${now}">${now.replace('T', ', ').replace('Z', ' UTC')}</time>`);
writeFileSync(`${site}index.html`, html);
const put = (from, to) => { if (html.split(from).length !== 2) throw new Error(`site/index.html must have ${from} once`); html = html.replace(from, () => to); };
put('<link rel="stylesheet" href="page.css">', `<style>\n${readFileSync(`${site}page.css`, 'utf8')}</style>`);
put('<script type="module" src="js/page.js"></script>', `<script>globalThis.CIRCUIT2FM1 = ${JSON.stringify(kept).replaceAll('<', '\\u003c')};</script>\n<script>${safe(bundle('page'))}</script>`);
writeFileSync(out, html);
writeFileSync(`${site}onefile.json`, JSON.stringify(html));
console.log(`${out}: ${(html.length / 1048576).toFixed(1)} MB`);
