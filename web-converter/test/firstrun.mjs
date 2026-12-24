// SPDX-License-Identifier: MPL-2.0
// Songs put on a stick for an FM-1 that has a project of its own already: node test/firstrun.mjs PACK
//   1  the FM-1's empty project 1 saved, then a converted song in slot 1: the song opens, and stays through a save
//   2  the same without PROJ/NEW, to see that the fault is still what the file prevents
//   3  the FM-1's project 1 saved while the stick was out, then a song added in slot 5: whose project 1 is left?
import { readFileSync } from 'node:fs';
import { loadPack } from '../site/js/pack.js';
import { Firmware } from '../site/js/firmware.js';
import { convertSong, CARD_DIR, NEW } from '../site/js/job.js';

const wasm = readFileSync(new URL('../site/firmware.wasm', import.meta.url)), b = readFileSync(process.argv[2]);
const pack = await loadPack(b.buffer.slice(b.byteOffset, b.byteOffset + b.length), process.argv[2]);
const at = (n, k) => `${CARD_DIR}/PROJ/S${n}K${k}`;
const bytes = (files, path) => files.find((f) => f.path === path)?.data;

const own = await Firmware.start(wasm);
own.run('wait 1000'); own.run('projnew'); own.run('projsave 1 mine'); own.run('wait 1500');
const store = own.store(), stick = own.files().filter((f) => f.data);
const { files } = await convertSong(pack, pack.projects[0], wasm, { slot: 1 });
let bad = 0;
const check = (ok, what) => { if (!ok) bad++; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };
const songOf = (f) => bytes(files, at(1, 1)).length === f.file(at(1, 1))?.length;

for (const marked of [true, false]) {
  const put = files.filter((f) => marked || f !== NEW);
  const fw = await Firmware.start(wasm, { store, files: [...stick.filter((f) => !put.some((p) => p.path === f.path)), ...put] });
  fw.run('wait 4000');
  const opened = fw.ex.conv_loaded() !== 0, gone = !fw.file(NEW.path);
  fw.run('projsave 1 again'); fw.run('wait 1500');
  if (marked) check(opened && gone && songOf(fw), `with NEW: the song opens ${opened}, NEW deleted ${gone}, the song still there after a save ${songOf(fw)}`);
  else console.log(`     without NEW: the song opens ${opened}, still there after a save ${songOf(fw)}`);
}

// the stick out: project 1 changed and saved on the FM-1 alone
const away = await Firmware.start(wasm, { store });
away.run('wait 1000'); away.run('projload 1'); away.run('mtpat 1 1 7 1 50 0'); away.run('mtstep 1 1 1 4 100 0 60'); away.run('projsave 1 newer'); away.run('wait 100');
const five = await convertSong(pack, pack.projects[0], wasm, { slot: 5 });
for (const marked of [true, false]) {
  const back = await Firmware.start(wasm, { store: away.store(), files: [...stick, ...five.files.filter((f) => marked || f !== NEW)] });
  back.run('wait 4000'); back.run('projload 1');
  const newer = back.run('steps 1 1') === away.run('steps 1 1');
  console.log(`     project 1 saved with the stick out, a song added in slot 5, ${marked ? 'with' : 'without'} NEW: project 1 opens as the ${newer ? 'newer' : 'OLDER'} one`);
}
process.exit(bad ? 1 : 0);
