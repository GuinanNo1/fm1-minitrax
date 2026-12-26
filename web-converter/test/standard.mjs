// SPDX-License-Identifier: MPL-2.0
// The page's .mtx files against tools/ct2mtx's, for every project in the packs given and each pack's first three together:
// the projects byte for byte, the samples' names, lengths and sound. Then each is loaded by a fresh FM-1 (the standard
// firmware) from the file alone and played.
//   node test/standard.mjs REPO PACK...     (REPO: a checkout with tools/ct2mtx and ./build.sh --host run)
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { basename, join } from 'node:path';
import { loadPack } from '../site/js/pack.js';
import { convertStandard, readMtx } from '../site/js/standard.js';
import { Firmware } from '../site/js/firmware.js';
import { keptOf, imaDecode } from '../site/js/vendor/loom_samples.js';

const [repo, ...packs] = process.argv.slice(2), wasm = readFileSync(new URL('../site/standard.wasm', import.meta.url));
const tmp = mkdtempSync(join(tmpdir(), 'standard-'));
const ref = JSON.parse(execFileSync('python3', [new URL('./standard.py', import.meta.url).pathname, repo, tmp, ...packs], { maxBuffer: 1 << 28 }));
const bytes = (path) => { const b = readFileSync(path); return new Uint8Array(b.buffer.slice(b.byteOffset, b.byteOffset + b.length)); };
let bad = 0;

/** the sound of two banks: '' the same, else what differs (a rounding apart is the same) */
function banks(a, b) {
  const x = keptOf(a), y = keptOf(b);
  if (x.map((s) => s.name).join() !== y.map((s) => s.name).join()) return `samples [${x.map((s) => s.name)}], ct2mtx [${y.map((s) => s.name)}]`;
  for (const [i, s] of x.entries()) {
    if (s.n !== y[i].n) return `${s.name} ${s.n} long, not ${y[i].n}`;
    const p = imaDecode(s.adpcm, s.n), q = imaDecode(y[i].adpcm, s.n);
    let e = 0, l = 1;
    p.forEach((v, k) => { e += (v - q[k]) ** 2; l += q[k] ** 2; });
    if (e / l > 1e-4) return `${s.name} sounds different (${(10 * Math.log10(e / l)).toFixed(0)} dB)`;
  }
  return '';
}
function level(ex, seconds) {
  let e = 0, n = 0;
  for (let i = 0; i < seconds * 43; i++) {
    ex.web_render(1024);
    for (const v of new Float32Array(ex.memory.buffer, ex.web_out_l(), 1024)) { e += v * v; n++; }
  }
  return Math.sqrt(e / n);
}
for (const path of packs) {
  const pack = await loadPack(bytes(path).buffer, path);
  for (const j of ref.filter((r) => r.pack === path)) {
    const name = basename(j.file, '.mtx');
    try {
      const made = await convertStandard(pack, j.slots.map((s, i) => ({ project: pack.projects.find((p) => p.slot === s), slot: i + 1 })), wasm, { all: true }), want = readMtx(bytes(j.file)), got = readMtx(made.mtx);
      const diff = [];
      if (Buffer.compare(Buffer.from(got.backup), Buffer.from(want.backup))) {
        let k = 0, n = Math.abs(got.backup.length - want.backup.length);
        for (; k < want.backup.length; k++) n += got.backup[k] !== want.backup[k] ? 1 : 0;
        diff.push(`projects: ${n} bytes`);
      }
      const b = banks(got.bank, want.bank);
      if (b) diff.push(b);
      const fw = await Firmware.start(wasm, got), heard = [];
      for (const i of j.slots.keys()) {
        fw.run('wait 300'); fw.run(`projload ${i + 1}`); fw.run('wait 300');
        const press = () => { fw.ex.web_buttons(1 << 10); level(fw.ex, 0.05); fw.ex.web_buttons(0); };
        press();
        let l = 0;
        for (let s = 0; s < 60 && l < 1e-3; s++) l = level(fw.ex, 1);
        press(); level(fw.ex, 0.3);
        heard.push(l.toFixed(3));
        if (l < 1e-3) diff.push(`song ${i + 1} silent`);
      }
      const state = Object.entries(Object.groupBy(made.rows, (r) => r.state)).map(([k, v]) => `${v.length} ${k}`).join(', ');
      if (diff.length) bad++;
      console.log(`${diff.length ? 'DIFF' : 'same'}  ${name}: ${made.mtx.length} B, samples ${state || 'none'}, heard ${heard}${diff.length ? `; ${diff.join('; ')}` : ''}`);
    } catch (e) { bad++; console.log(`FAIL  ${name}: ${e.message}`); }
  }
}
rmSync(tmp, { recursive: true });
console.log(bad ? `standard: ${bad} differ` : 'standard: every file the same');
process.exit(bad ? 1 : 0);
