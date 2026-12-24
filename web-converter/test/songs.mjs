// SPDX-License-Identifier: MPL-2.0
// Every song of the packs given, converted as the page does, then opened by a second FM-1 from the files alone and
// played: every sample must load, and the song must sound. For songs with drums, muting the synths leaves the drums.
//   node test/songs.mjs PACK ...
import { readFileSync } from 'node:fs';
import { basename } from 'node:path';
import { loadPack } from '../site/js/pack.js';
import { Firmware } from '../site/js/firmware.js';
import { convertSong } from '../site/js/job.js';

const wasm = readFileSync(new URL('../site/firmware.wasm', import.meta.url));
let bad = 0;
function level(ex, seconds) {
  let e = 0, n = 0;
  for (let i = 0; i < seconds * 43; i++) {
    ex.web_render(1024);
    for (const v of new Float32Array(ex.memory.buffer, ex.web_out_l(), 1024)) { e += v * v; n++; }
  }
  return Math.sqrt(e / n);
}
for (const file of process.argv.slice(2)) {
  const b = readFileSync(file), pack = await loadPack(b.buffer.slice(b.byteOffset, b.byteOffset + b.length), file);
  for (const project of pack.projects) {
    const slot = project.slot % 16 + 1, name = `${basename(file, '.circuittrackspack')} / ${project.name}`;
    try {
      const { files, report: r } = await convertSong(pack, project, wasm, { slot });
      const fw = await Firmware.start(wasm, { files, cardMB: Math.max(64, Math.ceil(r.sampleBytes / 1048576) + 32) });
      fw.run('wait 1500'); fw.run(`projload ${slot}`); fw.run('wait 1500');
      const want = 2 ** r.samples - 1, loaded = fw.ex.conv_loaded() >>> 0;
      const play = () => { fw.ex.web_buttons(1 << 10); level(fw.ex, 0.05); fw.ex.web_buttons(0); };
      const first = (seconds) => {                      // [how loud its first second with sound is, when that is]
        for (let at = 0; at < seconds; at++) { const l = level(fw.ex, 1); if (l > 1e-3) return [l, at]; }
        return [0, seconds];
      };
      play();
      const all = first(60), silent = fw.ex.conv_kits_silent();
      play(); level(fw.ex, 1);
      for (let t = 1; t <= 4; t++) fw.run(`param ${t} 48 0`);
      play();
      const drums = first(60);
      const dry = Number(/carddrysum\D+(\d+)/.exec((() => { try { return fw.run('expect carddrysum 0'); } catch (e) { return e.message; } })())?.[1] ?? -1);
      const ok = all[0] > 0 && (!r.samples || drums[0] > 0) && loaded === want;
      if (!ok) bad++;
      console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}: project ${r.projectBytes} B (${r.share} %), ${r.samples} samples ${(r.sampleBytes / 1e6).toFixed(1)} MB, starts ${r.startSectors}, ${r.bars} bars, heard ${all[0].toFixed(3)} at ${all[1]} s, drums ${drums[0].toFixed(3)} at ${drums[1]} s, dry ${dry}, kits silent ${silent.toString(2)}${loaded === want ? '' : `, loaded ${loaded.toString(2)}`}`);
    } catch (e) { bad++; console.log(`FAIL ${name}: ${e.message}`); }
  }
}
process.exit(bad ? 1 : 0);
