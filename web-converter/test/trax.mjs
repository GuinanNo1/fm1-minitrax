// SPDX-License-Identifier: MPL-2.0
// The all-Trax build: a pack's synth patches in the file, read back by a fresh FM-1 and compared byte for byte; MIDI 1 and 2
// on a trax patch; a full pack's patches cut to the room; how much more work the projects take than with the plain synth there.
//   node test/trax.mjs PACK...
import { readFileSync } from 'node:fs';
import { basename } from 'node:path';
import { loadPack } from '../site/js/pack.js';
import { convertStandard, readMtx, wasm } from './mtx.mjs';
import { Firmware } from '../site/js/firmware.js';
import { asMidi, patchFor, wanted, patchLine } from '../site/js/patches.js';
import { TP } from '../site/js/consts.js';
import { patchParams } from '../site/js/patch.js';
const bytes = (path) => { const b = readFileSync(path); return new Uint8Array(b.buffer.slice(b.byteOffset, b.byteOffset + b.length)); };
let bad = 0;
const check = (ok, text) => { console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${text}`); if (!ok) bad++; };
const turn = (fw) => { fw.ex.web_enc(2, 1); fw.run('wait 30'); };      // (PRESET, a notch)
const render = (ex, s) => { let e = 0, pk = 0, n = 0; for (let i = 0; i < s * 43; i++) { ex.web_render(1024); for (const v of new Float32Array(ex.memory.buffer, ex.web_out_l(), 1024)) { e += v * v; pk = Math.max(pk, Math.abs(v)); n++; } } return [Math.sqrt(e / n), pk]; };
for (const path of process.argv.slice(2)) {
  const pack = await loadPack(bytes(path).buffer, path), list = [...pack.projects].sort((a, b) => [2, 3].some((t) => patchFor(pack, b, t)) - [2, 3].some((t) => patchFor(pack, a, t))).slice(0, 8);
  const songs = (trax) => list.map((project, i) => ({ project, slot: i + 1, midi: [2, 3].map((t) => { const x = trax && patchFor(pack, project, t); return x ? asMidi(x) : null; }) }));
  const made = await convertStandard(pack, songs(true), wasm), plain = await convertStandard(pack, songs(false), wasm), r = made.report;
  console.log(`${basename(path)}: ${list.length} projects, ${r.patches?.fit} of ${r.patches?.of} patches, ${r.blocks} of ${r.blockRoom} blocks`);
  check(r.blocks <= r.blockRoom, 'the pack fits');
  const want = wanted(pack, list, songs(true).flatMap((s) => s.midi)).slice(0, r.patches.fit);
  const fw = await Firmware.start(wasm, readMtx(made.mtx));
  fw.run('wait 300'); fw.run('projload 1'); fw.run('wait 300'); fw.run('track 4'); fw.run('goto Macros_1-4');
  const by = new Map(), sound = (d) => patchParams(d).slice(8).map(([, v]) => v).join();
  for (const x of want) by.set(x.number || `own ${x.name}`, x);
  let right = 0;
  const order = [...want].sort((a, b) => (a.number || 999) - (b.number || 999));
  fw.run(`param 4 0 15`);
  for (const [p, v] of patchParams(order[0].data)) fw.run(`param 4 ${p} ${v}`);
  for (let i = 1; i <= order.length; i++) {
    turn(fw);
    const x = order[i % order.length];
    let ok = true;
    try { for (const [p, v] of patchParams(x.data)) if (!/ok/.test(fw.run(`expect par4.${p} ${v}`))) ok = false; } catch (e) { ok = false; if (right === i - 1) console.log(`    ${x.number} ${x.name}: ${e.message.split('\n')[0]}`); }
    right += ok;
  }
  check(right === order.length, `PRESET on MIDI 2 goes through them all in the Tracks' order, each as it is in the pack: ${right} of ${order.length}`);
  for (const [i, s] of list.entries()) if ([2, 3].some((t) => patchFor(pack, s, t))) {
    const out = [];
    for (const [m, solo] of [[plain, true], [made, true], [plain], [made]]) {
      const f = await Firmware.start(wasm, readMtx(m.mtx));
      f.run('wait 300'); f.run(`projload ${i + 1}`); f.run('wait 300');
      if (solo) for (let t = 1; t <= 8; t++) if (t < 3 || t > 4) f.run(`param ${t} ${TP.LEVEL} 0`);
      f.ex.web_buttons(1 << 10); render(f.ex, 0.05); f.ex.web_buttons(0);
      const a = process.hrtime.bigint(), [l, pk] = render(f.ex, 30);
      out.push({ l, pk, ms: Number(process.hrtime.bigint() - a) / 1e6 });
    }
    const [a, b, c, d] = out;
    check(b.l > 0.001 || a.l < 1e-6, `${s.slot + 1}. ${s.name}: MIDI 1 and 2 on ${songs(true)[i].midi.map((m) => m?.name ?? '-').join(', ')}: ${a.l < 1e-6 ? "silent in its first scenes with either synth" : `level ${(20 * Math.log10(b.l / a.l)).toFixed(1)} dB beside the plain synth`}, all eight tracks' peak ${d.pk.toFixed(2)}, before ${c.pk.toFixed(2)}; work x${(d.ms / c.ms).toFixed(2)}`);
  }
}
process.exit(bad ? 1 : 0);
