// SPDX-License-Identifier: MPL-2.0
// No note lost: each part of a song as the pack has it (every note and hit at its own micro-step) against the patterns the
// commands make, read back. Two hits a third of a sixteenth apart have one step at most between them, so one of them may
// be up to that much off: counted as moved. It shares no layout code with convert.js, which it checks. Swing and chance are left aside.
//   node test/notes.mjs PACK...
import { readFileSync } from 'node:fs';
import { loadPack } from '../site/js/pack.js';
import { projectScript, songParts, usedSamples } from '../site/js/convert.js';

const RATE = [1 / 3, 0.5, 2 / 3, 1, 4 / 3, 2, 8 / 3, 4];                    // a Circuit step in sixteenths
const SCALE = [0.5, 1, 2, null, 4];                                         // a MiniTraxFM step, by mtpat's scale
const NAMES = ['Synth 1', 'Synth 2', 'MIDI 1', 'MIDI 2', 'Drum 1', 'Drum 2', 'Drum 3', 'Drum 4'];

/** { at, note } of a track in a part of len sixteenths; triplet: at a rate the FM-1 has no scale for */
function circuit(ncs, t, [from, to], len) {
  const steps = [];
  let rate = null;
  for (let p = Math.min(from, to); p <= Math.max(from, to); p++) {
    const pat = ncs.patterns[t][p], st = pat.settings, a = Math.min(st.playbackStart, st.playbackEnd), b = Math.max(st.playbackStart, st.playbackEnd);
    const run = pat.steps.slice(a, b + 1);
    if (st.direction === 1) run.reverse();
    rate ??= st.syncRate < 8 ? st.syncRate : 3;
    steps.push(...run);
  }
  const out = [], k = RATE[rate];
  for (let m = 0; steps.length && m * k < len - 1e-9; m++) {
    const s = steps[m % steps.length];
    if (t >= 4) { if (s.active) for (let b = 0; b < 6; b++) if (s.micro ? s.micro[b] : !b) out.push({ at: (m + b / 6) * k, note: 0 }); }
    else s.notes.forEach((n, i) => { if (s.mask >> i & 1 && n.note) out.push({ at: (m + n.delay / 6) * k, note: Math.max(1, Math.min(127, n.note - 12 + ncs.scaleRoot % 12)) }); });
  }
  return { out: out.filter((x) => x.at < len - 1e-9), span: steps.length * k, triplet: rate % 2 === 0 };
}

/** the same from the commands' pattern */
function fm1(pat, len) {
  const out = [];
  if (!pat) return out;
  const g = SCALE[pat.scale], run = pat.length * g;
  for (let at = 0; at < len - 1e-9; at += run) for (const e of pat.steps) {
    const rolls = e.multiply + 1, nudge = e.nudge / 24 * (g === 0.5 ? 0.5 : 1);
    for (let r = 0; r < rolls; r++) for (const note of e.notes) out.push({ at: at + (e.step + nudge + r / rolls) * g, note });
  }
  return out.filter((x) => x.at < len - 1e-9);
}

let bad = 0;
for (const path of process.argv.slice(2)) {
  const b = readFileSync(path), pack = await loadPack(b.buffer.slice(b.byteOffset, b.byteOffset + b.length), path);
  for (const pr of pack.projects) {
    const slots = usedSamples(pr).map((u) => u.slot), script = projectScript(pr, { sampleAt: new Map(slots.map((s, i) => [s, i])), sampleBase: 17 });
    const pats = NAMES.map(() => []), scenes = [], song = [];
    for (const line of script.lines) {
      const [cmd, ...x] = line.split(' '), n = x.map(Number), steps = () => pats[n[0] - 1][n[1] - 1].steps;
      if (cmd === 'mtpat') pats[n[0] - 1][n[1] - 1] = { length: n[2], scale: n[3], steps: [] };
      else if (cmd === 'mtstep') steps().push({ step: n[2] - 1, nudge: n[5], multiply: 0, notes: n.slice(6) });
      else if (cmd === 'mtkit') steps().push({ step: n[2] - 1, nudge: n[5], multiply: n[6] ? n[7] : 0, notes: [0] });
      else if (cmd === 'mtscene') scenes.push(n.slice(1, 9));
      else if (cmd === 'mtslot') song.push(n[1]);
    }
    if (!song.length) song.push(1);
    const parts = songParts(pr), rows = [];
    let total = 0, lost = 0, dropped = 0, moved = 0;
    if (song.length !== parts.length) rows.push(`${parts.length} parts laid out as ${song.length}`);
    else parts.forEach((part, i) => {
      const span = Math.max(...part.chains.map((c, t) => circuit(pr.ncs, t, c, 0).span)), len = Math.ceil(span / 16) * 16;
      part.chains.forEach((c, t) => {
        const want = circuit(pr.ncs, t, c, len), got = fm1(pats[t][scenes[song[i] - 1][t] - 1], len);
        if (want.triplet) return;
        const used = new Set();
        const later = [];
        const at = new Map();                             // (a chord of more than four notes loses the rest: by design)
        for (const w of want.out) { const k = w.at.toFixed(3); if (!at.has(k)) at.set(k, new Set()); at.get(k).add(w.note); }
        for (const [k, notes] of at) {
          let miss = 0;
          const take = (note, off) => { const j = got.findIndex((x, n) => !used.has(n) && x.note === note && Math.abs(x.at - k) < off); if (j >= 0) used.add(j); return j >= 0; };
          for (const note of notes) {
            if (!take(note, 0.05)) { if (notes.size <= 4) later.push([k, note]); else miss++; }
          }
          const over = Math.min(miss, Math.max(0, notes.size - 4));
          total += notes.size; dropped += over; lost += miss - over;
          if (miss > over && rows.length < 4) rows.push(`${NAMES[t]}, part ${i + 1}, sixteenth ${(+k).toFixed(2)}: ${miss - over} of ${notes.size} missing`);
        }
        for (const [k, note] of later) {
          const j = got.findIndex((x, n) => !used.has(n) && x.note === note && Math.abs(x.at - k) < 0.4);
          if (j >= 0) { used.add(j); moved++; } else { lost++; if (rows.length < 4) rows.push(`${NAMES[t]}, part ${i + 1}, sixteenth ${(+k).toFixed(2)}: missing`); }
        }
        const extra = got.length - used.size;
        if (extra) { lost += extra; if (rows.length < 4) rows.push(`${NAMES[t]}, part ${i + 1}: ${extra} too many or at another time`); }
      });
    });
    bad += rows.length ? 1 : 0;
    console.log(`${rows.length ? 'DIFF' : 'ok  '} ${path.split('/').pop()} ${pr.slot + 1} "${pr.name}": ${total} notes and hits, ${lost} wrong, ${moved} moved, ${dropped} over four in a chord${rows.map((r) => `\n       ${r}`).join('')}`);
  }
}
process.exit(bad ? 1 : 0);
