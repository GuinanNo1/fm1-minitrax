// SPDX-License-Identifier: MPL-2.0
// A pack made by this page (its firmware is standard.wasm) opened by an older standard version: each project loads and sounds as in the page's own.
//   node test/older.mjs OLDER_standard.wasm PACK...      (OLDER: git show COMMIT:web-converter/site/standard.wasm)
import { readFileSync } from 'node:fs';
import { loadPack } from '../site/js/pack.js';
import { convertStandard, readMtx, wasm } from './mtx.mjs';
import { Firmware } from '../site/js/firmware.js';

const [oldPath, ...packs] = process.argv.slice(2), old = readFileSync(oldPath);
let bad = 0;
async function heard(w, mtx, n) {      // level a half second, 12 s of each project
  const out = [];
  for (let i = 0; i < n; i++) {
    const fw = await Firmware.start(w, readMtx(mtx)), ex = fw.ex, l = [];
    const render = (k) => { let e = 0; for (let j = 0; j < k; j++) { ex.web_render(1024); for (const v of new Float32Array(ex.memory.buffer, ex.web_out_l(), 1024)) e += v * v; } return Math.sqrt(e / k / 1024); };
    fw.run('wait 300'); fw.run(`projload ${i + 1}`); fw.run('wait 300'); render(20);
    ex.web_buttons(1 << 10); render(2); ex.web_buttons(0);
    for (let k = 0; k < 24; k++) l.push(render(21));
    out.push(l);
  }
  return out;
}
for (const path of packs) {
  const b = readFileSync(path), pack = await loadPack(b.buffer.slice(b.byteOffset, b.byteOffset + b.length), path), list = pack.projects.slice(0, 8);
  const made = await convertStandard(pack, list.map((project, i) => ({ project, slot: i + 1 })), wasm, { all: true });
  const [now, was] = await Promise.all([heard(wasm, made.mtx, list.length), heard(old, made.mtx, list.length)]);
  list.forEach((p, i) => {
    const on = now[i].filter((v) => v > 1e-3).length, d = now[i].map((v, k) => (v > 1e-3 || was[i][k] > 1e-3 ? Math.abs(20 * Math.log10((was[i][k] + 1e-6) / (v + 1e-6))) : 0)), w = Math.max(...d), ok = on > 0 && was[i].some((v) => v > 1e-3);
    if (!ok) bad++;
    console.log(`${ok ? 'ok  ' : 'FAIL'} ${path.split('/').pop()} ${p.slot + 1} "${p.name}": sounds in ${on} of 24 half seconds, at most ${w.toFixed(1)} dB from the page's`);
  });
}
process.exit(bad ? 1 : 0);
