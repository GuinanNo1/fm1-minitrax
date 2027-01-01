// SPDX-License-Identifier: MPL-2.0
// The patches the page puts on MIDI 1 and 2, at one level: each is heard on its own part by a spare FM-1 and its track's gain set so
// that it sounds as loud as the others, whatever the patch. (Ian, 2027-01-01: the MIDI tracks were louder than before.) The mixer level
// of the project still counts on top of it. Synth 1 and 2 are left alone: their patches are the project's own.
import { TP } from './consts.js';
import { Firmware } from './firmware.js';
import { projectScript } from './song.js';

/** the level wanted, dB RMS while the part sounds with its fader at 100 and every note at velocity 100: the middle of what the plain synth gave these parts
 *  in Ian's packs (Synth 1 and 2's own patches: -14) */
const WANTED = -18, MOST = 12, PATTERNS = 3, SECONDS = 4;
const known = new Map();

/** midi, as projectScript's, with a gain for each patch of the pack in it; General MIDI and plain sounds as they are */
export async function levelled(project, midi, wasm) {
  if (project.rhythm || !midi?.some((m) => m?.data)) return midi;
  const { lines } = projectScript(project, { sampleAt: new Map(), sampleBase: 0, midi });
  let fw = null;
  const out = [];
  for (const [i, m] of midi.entries()) {
    if (!m?.data) { out.push(m); continue; }
    const t = 3 + i, part = partOf(lines, t), key = JSON.stringify([[...m.data], part]);
    if (!known.has(key)) known.set(key, part.patterns.length ? gainOf(fw ??= await Firmware.start(wasm), t, m, part) : 1);
    out.push({ ...m, gain: known.get(key) });
  }
  return out;
}

/** what track t (from 1) plays: the first patterns with notes, in the order of the scenes, its notes at one velocity */
function partOf(lines, t) {
  const steps = new Map(), order = [];
  for (const l of lines) {
    const w = l.split(' ');
    if (w[0] === 'mtscene' && !order.includes(w[1 + t])) order.push(w[1 + t]);
    if (!/^mt(pat|step|tie)$/.test(w[0]) || +w[1] !== t) continue;
    if (w[0] === 'mtstep') w[5] = '100';
    if (!steps.has(w[2])) steps.set(w[2], []);
    steps.get(w[2]).push([w[0], t, 1, ...w.slice(3)].join(' '));
  }
  return { bpm: lines.find((l) => l.startsWith('bpm ')), patterns: [...new Set([...order, ...steps.keys()])].map((k) => steps.get(k) ?? []).filter((p) => p.length > 1).slice(0, PATTERNS) };
}

function gainOf(fw, t, m, { bpm, patterns }) {
  const { ex } = fw, blocks = [], play = () => { ex.web_buttons(1 << 10); ex.web_render(1024); ex.web_buttons(0); ex.web_render(1024); };
  for (const p of patterns) {
    for (const l of ['mtclear', bpm, ...m.params.map(([k, v]) => `param ${t} ${k} ${v}`), ...[[TP.LEVEL, 100], [TP.PAN, 64], [TP.SEND1, 0], [TP.SEND2, 0]].map(([k, v]) => `param ${t} ${k} ${v}`), ...p]) fw.run(l);
    play();
    for (let i = 0; i < SECONDS * 43; i++) {
      ex.web_render(1024);
      let sum = 0;
      for (const at of [ex.web_out_l(), ex.web_out_r()]) for (const v of new Float32Array(ex.memory.buffer, at, 1024)) sum += v * v;
      blocks.push(sum / 2048);
    }
    play();                                              // (stopped; the next pattern after its tail)
    for (let i = 0; i < 43; i++) ex.web_render(1024);
  }
  const top = Math.max(...blocks), on = blocks.filter((x) => x > top / 1000);
  if (top < 1e-9) return 1;
  const db = 10 * Math.log10(on.reduce((a, b) => a + b, 0) / on.length);
  return 10 ** (Math.max(-MOST, Math.min(MOST, WANTED - db)) / 20);
}
