// SPDX-License-Identifier: MPL-2.0
// Scene numbers on the FM-1 itself: every project of the packs converted, loaded by a fresh FM-1 and played. The firmware has to
// be on the scenes the pack's own scene chain names, one after another, each for its length, and (a chain of one) to stay on that one.
//   node test/scenes.mjs PACK...
import { readFileSync } from 'node:fs';
import { loadPack } from '../site/js/pack.js';
import { Firmware } from '../site/js/firmware.js';
import { projectScript } from '../site/js/song.js';
import { convertStandard, readMtx, wasm } from './mtx.mjs';

let bad = 0;
for (const path of process.argv.slice(2)) {
  const pack = await loadPack(Uint8Array.from(readFileSync(path)).buffer, path);
  for (const project of pack.projects) {
    project.own = !!pack.rhythm;
    const made = await convertStandard(pack, [{ project, slot: 1 }], wasm, { choice: Object.fromEntries(pack.sampleNames.map((_, i) => [i, false])) }), fw = await Firmware.start(wasm, readMtx(made.mtx));
    const { scenes, sceneChain: { start, end } } = project.ncs, stored = scenes.flatMap((s, i) => (s.flags ? [i + 1] : [])), chain = stored.filter((i) => i > Math.min(start, end) && i <= Math.max(start, end) + 1);
    const want = chain.length ? chain : stored.length ? stored.slice(0, 1) : [1], { song, bars } = projectScript(project, { sampleAt: new Map(), sampleBase: 17 });
    fw.run('wait 300'); fw.run('projload 1'); fw.run('wait 300');
    const at = () => { try { fw.run('expect scene 999'); return 0; } catch (e) { return +/got (\d+)/.exec(e.message)[1]; } }, press = () => { fw.ex.web_buttons(1 << 10); fw.run('wait 50'); fw.ex.web_buttons(0); };
    const bar = 240000 / Math.max(40, Math.min(240, project.ncs.tempo)), saw = [];
    press(); fw.run(`wait ${Math.round(bar / 2)}`);
    for (const { bars: n } of song.length > 1 ? song : [...song, ...song]) { saw.push(at()); fw.run(`wait ${Math.round(n * bar)}`); }
    const ok = `${saw}` === `${want.length > 1 ? want : [...want, ...want]}`;
    if (!ok) bad++;
    console.log(`${ok ? 'ok  ' : 'DIFF'} ${path.split('/').pop()} ${project.slot + 1} "${project.name}": ${bars} bars, plays scenes ${saw}${ok ? '' : `, not ${want}`}${stored.length > want.length ? ` (stored: ${stored})` : ''}`);
  }
}
process.exit(bad ? 1 : 0);
