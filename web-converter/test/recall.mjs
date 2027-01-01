// SPDX-License-Identifier: MPL-2.0
// (Circuit Tracks packs: a Rhythm pack on shared tracks numbers its mutes otherwise.) Mute Recall: each project's switch as it was saved, and its scenes' mutes with it off too; a track muted then keeps its notes and its samples.
//   node test/recall.mjs PACK...
import { readFileSync } from 'node:fs';
import { basename } from 'node:path';
import { loadPack } from '../site/js/pack.js';
import { convertStandard, readMtx, wasm } from './mtx.mjs';
import { projectScript, sampleRows } from '../site/js/song.js';
import { Firmware } from '../site/js/firmware.js';
let bad = 0;
const check = (ok, text) => { if (!ok) bad++; console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${text}`); };
const turn = (p, on) => ({ ...p, ncs: { ...p.ncs, muteRecall: on ? 1 : 0 } });
for (const path of process.argv.slice(2)) {
  const b = readFileSync(path), pack = await loadPack(b.buffer.slice(b.byteOffset, b.byteOffset + b.length), path);
  const list = pack.projects.filter((p) => p.ncs.scenes.some((s) => s.flags && s.mask)).slice(0, 3);
  console.log(`${basename(path)}: ${pack.projects.length} projects, Mute Recall off in ${pack.projects.filter((p) => p.ncs.muteRecall !== 1).length}; ${list.length} looked at`);
  for (const p of list) {
    const made = await convertStandard(pack, [{ project: turn(p, true), slot: 1 }, { project: turn(p, false), slot: 2 }], wasm);
    const fw = await Firmware.start(wasm, readMtx(made.mtx));
    const start = projectScript(p, { sampleAt: new Map(), sampleBase: 0 }).lines.find((l) => l.startsWith('mtstart')).split(' ')[1], mask = p.ncs.scenes[start - 1].mask, got = [];
    for (const [slot, on] of [[1, 1], [2, 0]]) {
      fw.run(`projload ${slot}`); fw.run('wait 300');
      try { fw.run(`expect recall ${on}`); fw.run(`expect mute ${on ? mask : 0}`); got.push(true); } catch (e) { got.push(e.message.split('\n')[0]); }
    }
    check(got.every((x) => x === true), `${p.slot + 1}. ${p.name}: on, scene ${start} mutes ${mask}; off, nothing${got.filter((x) => x !== true).map((x) => `; ${x}`).join('')}`);
    fw.run('mtrecall 1'); const scenes = (on) => projectScript(turn(p, on), { sampleAt: new Map(), sampleBase: 0 }).lines.filter((l) => l.startsWith('mtscene')).map((l) => `${l.split(' ')[1]}:${l.split(' ')[10] ?? 0}`).join();
    check(scenes(true) === scenes(false), 'the scenes have the same mutes either way');
    const heard = (on) => sampleRows(turn(p, on)).filter((r) => r.sounded).length, rows = (on) => sampleRows(turn(p, on)).map((r) => r.slot).sort().join();
    check(rows(true) === rows(false) && heard(false) >= heard(true), `samples heard: ${heard(true)} with it on, ${heard(false)} with it off; the list is the same`);
  }
}
process.exit(bad ? 1 : 0);
