// SPDX-License-Identifier: MPL-2.0
// A song put beside what an FM-1 already has (standard version): the other projects and the presets stay byte for byte, their
// samples stay in their places, and every project plays.
//   node test/keep.mjs PACK BASE.mtx [BASE.mtx ...]
import { readFileSync } from 'node:fs';
import { basename } from 'node:path';
import { loadPack } from '../site/js/pack.js';
import { convertStandard, readBase, readMtx, keptOf, wasm, SONGS, KIND } from './kind.mjs';
import { Firmware } from '../site/js/firmware.js';

const bytes = (path) => { const b = readFileSync(path); return new Uint8Array(b.buffer.slice(b.byteOffset, b.byteOffset + b.length)); };
const [packPath, ...bases] = process.argv.slice(2), pack = await loadPack(bytes(packPath).buffer, packPath);
let bad = 0;
const check = (ok, what) => { if (!ok) bad++; console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}`); };
const same = (a, b) => (a === null) === (b === null) && (a === null || Buffer.compare(Buffer.from(a), Buffer.from(b)) === 0);
const PROJ0 = 2, EACH = 7, UP0 = PROJ0 + 3 * EACH, MORE = KIND === 'eight' ? 26 : 1e9;      // (app/app.h's objects: the presets, 3 x 7 of the projects, 2 of user presets, and the other projects' after them all)
const projectOf = (i) => (i >= PROJ0 && i < UP0 ? Math.floor((i - PROJ0) / EACH) : i >= MORE ? 3 + Math.floor((i - MORE) / EACH) : -1);
async function open(file) { const fw = await Firmware.start(wasm, readMtx(file)); return { fw, store: fw.store() }; }

for (const path of bases) {
  const { base, projects, samples } = await readBase(bytes(path), wasm), before = await open(bytes(path));
  console.log(`${basename(path)}: projects ${JSON.stringify(projects)}, ${samples} samples`);
  for (const slot of SONGS > 3 ? [1, 3, 6] : [1, 2, 3]) {
    const project = pack.projects[slot % pack.projects.length], made = await convertStandard(pack, [{ project, slot }], wasm, { base }), after = await open(made.mtx);
    const changed = after.store.map((x, i) => (same(x, before.store[i]) ? -1 : i)).filter((i) => i >= 0);
    const others = changed.filter((i) => projectOf(i) >= 0 && projectOf(i) !== slot - 1);
    const old = base.bank ? keptOf(base.bank) : [], now = keptOf(made.bank);
    const stay = old.filter((x, i) => now[i] && same(x.adpcm, now[i].adpcm)).length, state = Object.entries(Object.groupBy(made.rows, (r) => r.state)).map(([k, v]) => `${v.length} ${k}`).join(', ');
    console.log(` ${project.name} into project ${slot}: samples ${state || 'none'}; ${stay} of the old ${old.length} stay, ${now.length} in all`);
    check(!others.length, `the other projects are as they were${others.length ? ` (objects ${others})` : ''}`);
    check(same(after.store[1], before.store[1]) && !changed.some((i) => i === UP0 || i === UP0 + 1), 'the presets and kits are as they were');
    for (let k = 1; k <= SONGS; k++) {
      if (after.fw.project(k) === null) continue;
      after.fw.run(`projload ${k}`); after.fw.run('wait 300');
      const refs = after.fw.ex.conv_refs(), free = now.map((x, i) => (x.name === 'free' ? 1 << i : 0)).reduce((a, b) => a | b, 0);
      if (k !== slot) {
        before.fw.run(`projload ${k}`);
        const moved = old.filter((x, i) => before.fw.ex.conv_refs() >>> i & 1 && !same(x.adpcm, now[i]?.adpcm ?? null)).length;
        check(!moved && refs === before.fw.ex.conv_refs(), `project ${k} has its samples where they were`);
      } else check(!(refs & free), `project ${k} plays none of the empty places`);
      after.fw.ex.web_buttons(1 << 10); after.fw.ex.web_render(1024); after.fw.ex.web_render(1024); after.fw.ex.web_render(1024); after.fw.ex.web_buttons(0);
      let peak = 0;
      for (let i = 0; i < 43 * 60 && peak < 0.01; i++) { after.fw.ex.web_render(1024); for (const v of new Float32Array(after.fw.ex.memory.buffer, after.fw.ex.web_out_l(), 1024)) peak = Math.max(peak, Math.abs(v)); }
      check(peak >= 0.01, `project ${k} sounds`);
      after.fw.ex.web_buttons(1 << 10); after.fw.ex.web_render(1024); after.fw.ex.web_render(1024); after.fw.ex.web_render(1024); after.fw.ex.web_buttons(0);
      after.fw.run('wait 300');
    }
  }
}
process.exit(bad ? 1 : 0);
