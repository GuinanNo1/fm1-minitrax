// SPDX-License-Identifier: MPL-2.0
// No note lost: each part of a song as the pack has it (every note and hit at its own micro-step) against the patterns the
// commands make, read back. Two hits a third of a sixteenth apart have one step at most between them, so one of them may
// be up to that much off: counted as moved. It shares no layout code with convert.js, which it checks. Swing and chance are left aside.
// Every stored scene has to be there under its own number, in the scene chain or not, and the song in the chain's order.
//   node test/notes.mjs PACK...
//   RATES=1 node test/notes.mjs PACK...     (the same songs with every track at another rate and direction, triplets among them)
//   CHAIN=1: all the scenes of a song saved without a scene chain, left to right
import { readFileSync } from 'node:fs';
import { loadPack } from '../site/js/pack.js';
import { allParts, projectScript, usedSamples } from '../site/js/convert.js';

const RATE = [1 / 3, 0.5, 2 / 3, 1, 4 / 3, 2, 8 / 3, 4];                    // a Circuit step in sixteenths
const SCALE = [0.5, 1, 2, null, 4];                                         // a MiniTraxFM step, by mtpat's scale
const NAMES = ['Synth 1', 'Synth 2', 'MIDI 1', 'MIDI 2', 'Drum 1', 'Drum 2', 'Drum 3', 'Drum 4'];

/** { at, note } of a track in a part of len sixteenths */
function circuit(ncs, t, [from, to], len) {
  const steps = [];
  let rate = null;
  for (let p = Math.min(from, to); p <= Math.max(from, to); p++) {
    const pat = ncs.patterns[t][p], st = pat.settings, a = Math.min(st.playbackStart, st.playbackEnd), b = Math.max(st.playbackStart, st.playbackEnd);
    const run = pat.steps.slice(a, b + 1);
    if (st.direction === 1) run.reverse();
    if (st.direction === 2) for (let i = b - a - 1; i > 0; i--) run.push(pat.steps[a + i]);
    rate ??= st.syncRate < 8 ? st.syncRate : 3;
    steps.push(...run);
  }
  const out = [], k = RATE[rate];
  for (let m = 0; steps.length && m * k < len - 1e-9; m++) {
    const s = steps[m % steps.length];
    if (t >= 4) { if (s.active) for (let b = 0; b < 6; b++) if (s.micro ? s.micro[b] : !b) out.push({ at: (m + b / 6) * k, note: 0 }); }
    else s.notes.forEach((n, i) => { if (s.mask >> i & 1 && n.note) out.push({ at: (m + n.delay / 6) * k, note: Math.max(1, Math.min(127, n.note - 12 + ncs.scaleRoot % 12)) }); });
  }
  return { out: out.filter((x) => x.at < len - 1e-9), span: steps.length * k };
}

/** the same from the commands' pattern */
function fm1(pat, len) {
  const out = [];
  if (!pat) return out;
  const g = SCALE[pat.scale], run = pat.length * g;
  for (let at = 0; at < len + 1; at += run) for (const e of pat.steps) {
    const rolls = e.multiply + 1, nudge = e.nudge / 24 * (g === 0.5 ? 0.5 : 1);
    for (let r = 0; r < rolls; r++) for (const note of e.notes) out.push({ at: at + (e.step + nudge + r / rolls) * g, note });
  }
  return out.filter((x) => x.at > -1e-9 && x.at < len - 1e-9);      // (one a little before the start: the last time round's)
}

let bad = 0;
for (const path of process.argv.slice(2)) {
  const b = readFileSync(path), pack = await loadPack(b.buffer.slice(b.byteOffset, b.byteOffset + b.length), path);
  for (const pr of pack.projects) {
    if (process.env.RATES) pr.ncs.patterns.forEach((list, t) => list.forEach((p) => { p.settings.syncRate = [2, 4, 6, 3, 3, 4, 2, 5][(t + pr.slot) % 8]; p.settings.direction = [0, 2, 1][(t + pr.slot) % 3]; }));
    if (process.env.CHAIN) pr.chained = true;
    const slots = usedSamples(pr).map((u) => u.slot), script = projectScript(pr, { sampleAt: new Map(slots.map((s, i) => [s, i])), sampleBase: 17 });
    const pats = NAMES.map(() => []), scenes = [], song = [];
    let start = 0;
    for (const line of script.lines) {
      const [cmd, ...x] = line.split(' '), n = x.map(Number), steps = () => pats[n[0] - 1][n[1] - 1].steps;
      if (cmd === 'mtpat') pats[n[0] - 1][n[1] - 1] = { length: n[2], scale: n[3], steps: [] };
      else if (cmd === 'mtstep') steps().push({ step: n[2] - 1, nudge: n[5], multiply: 0, notes: n.slice(6) });
      else if (cmd === 'mtkit') steps().push({ step: n[2] - 1, nudge: n[5], multiply: n[6] ? n[7] : 0, notes: [0] });
      else if (cmd === 'mtscene') scenes[n[0]] = n.slice(1, 9);
      else if (cmd === 'mtslot') song.push([n[1], n[2]]);
      else if (cmd === 'mtstart') start = n[0];
    }
    if (!song.length) song.push([start, 64]);
    const parts = allParts(pr), chain = parts.filter((p) => !p.extra), rows = [];
    // the pack's own scenes, and those of them its chain takes in
    const stored = pr.ncs.scenes.flatMap((x, i) => (x.flags ? [i + 1] : [])), ends = [pr.ncs.sceneChain.start + 1, pr.ncs.sceneChain.end + 1].sort((a, b) => a - b), order = pr.chained ? stored : stored.filter((i) => i >= ends[0] && i <= ends[1]);
    const gone = stored.filter((i) => !scenes[i]), slots0 = song.map(([k]) => k).filter((k) => k <= 16);
    if (gone.length) rows.push(`scenes ${gone} are not there`);
    if (stored.length && `${slots0}` !== `${order.length ? order : stored.slice(0, 1)}`) rows.push(`plays scenes ${slots0}, not ${order}`);
    let total = 0, lost = 0, dropped = 0, moved = 0;
    const pieces = [];                                    // a part, or four bars at a time of a long one: [its number, from, to, scene]
    for (const [i, part] of chain.entries()) {
      const whole = Math.ceil(Math.max(...part.chains.map((c, t) => circuit(pr.ncs, t, c, 0).span)) - 1e-6), end = Math.ceil(whole / 16) * 16;
      for (let from = 0; from < whole && song.length;) {
        const [scene, bars] = song.shift(), to = Math.min(end, from + bars * 16);
        pieces.push([i, from, from ? Math.min(to, whole) : to < end ? to : end, scene]);
        from = to;
      }
    }
    if (song.length || (pieces.at(-1)[0] !== chain.length - 1)) rows.push(script.warnings.some((w) => /cut there|that is missing/.test(w.text)) ? 'cut short, as it says' : 'the parts and the song slots do not match');
    for (const [i, part] of parts.entries()) if (part.extra) {      // (outside the chain: its scene; of one split up, its first four bars)
      const whole = Math.ceil(Math.max(...part.chains.map((c, t) => circuit(pr.ncs, t, c, 0).span)) - 1e-6), split = script.warnings.some((w) => new RegExp(`split up:.*\\bscene ${part.scene + 1} goes on|end of scene`).test(w.text));
      pieces.push([i, 0, split ? 64 : whole, part.scene + 1]);
    }
    pieces.forEach(([i, from, to, scene]) => {
      const len = to - from;
      parts[i].chains.forEach((c, t) => {
        const all = circuit(pr.ncs, t, c, to), want = { out: all.out.filter((x) => x.at >= from - 1e-9).map((x) => ({ ...x, at: x.at - from })) }, got = fm1(pats[t][scenes[scene][t] - 1], len);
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
          if (miss > over && rows.length < 4) rows.push(`${NAMES[t]}, scene ${(parts[i].scene ?? 0) + 1}, sixteenth ${(+k).toFixed(2)}: ${miss - over} of ${notes.size} missing`);
        }
        for (const [k, note] of later) {
          const j = got.findIndex((x, n) => !used.has(n) && x.note === note && Math.abs(x.at - k) < 0.4);
          if (j >= 0) { used.add(j); moved++; } else { lost++; if (rows.length < 4) rows.push(`${NAMES[t]}, scene ${(parts[i].scene ?? 0) + 1}, sixteenth ${(+k).toFixed(2)}: missing`); }
        }
        const extra = got.length - used.size;
        if (extra) { lost += extra; if (rows.length < 4) rows.push(`${NAMES[t]}, scene ${(parts[i].scene ?? 0) + 1}: ${extra} too many or at another time`); }
      });
    });
    if (rows.length && script.warnings.some((w) => w.strong)) { console.log(`full ${path.split('/').pop()} ${pr.slot + 1} "${pr.name}": ${lost} of ${total} wrong; ${script.warnings.filter((w) => w.strong).map((w) => w.text).join(' ')}`); bad++; continue; }
    bad += rows.length ? 1 : 0;
    console.log(`${rows.length ? 'DIFF' : 'ok  '} ${path.split('/').pop()} ${pr.slot + 1} "${pr.name}": ${stored.length || 1} scenes, ${total} notes and hits, ${lost} wrong, ${moved} moved, ${dropped} over four in a chord${rows.map((r) => `\n       ${r}`).join('')}`);
  }
}
process.exit(bad ? 1 : 0);
