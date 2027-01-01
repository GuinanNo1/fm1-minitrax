// SPDX-License-Identifier: MPL-2.0
// No Rhythm hit lost: each part of a Circuit Rhythm song as the pack has it (every hit at its own micro-step, with its sample, pitch, velocity x
// level, gate, pan and sends) against the commands, read back: on four shared drum tracks, then a track each. It shares no layout code with
// rhythm.js. Also that a hit's key and its choke group say which Rhythm track it came from, and that the firmware takes the commands.
//   node test/rhythm.mjs PACK...
//   RATES=1, SWAP=1: the same songs with every track at another rate and direction; with chances, rolls and reversed or gated tracks added;
//   CHAIN=1: all the scenes, left to right
import { readFileSync } from 'node:fs';
import { loadPack } from '../site/js/pack.js';
import { allParts } from '../site/js/convert.js';
import { fineTunes, projectScript, usedSamples } from '../site/js/song.js';
import { Firmware } from '../site/js/firmware.js';

const wasm = readFileSync(new URL('../site/standard.wasm', import.meta.url));
const RATE = [1 / 3, 0.5, 2 / 3, 1, 4 / 3, 2, 8 / 3, 4], SCALE = [0.5, 1, 2, null, 4], LOCKS = ['tune', 'level', 'pan', 'reverb_send', 'delay_send'];
const DP = { K1: 1, K2: 2, K3: 3, K4: 4, PAN: 6, VOLUME: 7, MODE: 8, HOLD: 10, DECAY: 11, SEND1: 18, SEND2: 19 };
const volume = (v) => (v <= 0 ? 0 : v < 76 ? 10 ** ((v - 76) * 30 / 75 / 20) : 10 ** ((v - 76) * 20 / 51 / 20));

function mix(pr) {                                       // (odd things none of the songs has)
  if (process.env.CHAIN) pr.chained = true;
  pr.ncs.patterns.forEach((list, t) => list.forEach((p, k) => {
    if (process.env.RATES) { p.settings.syncRate = [2, 4, 6, 3, 3, 4, 2, 5][(t + pr.slot) % 8]; p.settings.direction = [0, 2, 1][(t + pr.slot) % 3]; }
    if (process.env.SWAP) p.steps.forEach((s, i) => { if (s.mask && (i + k + t) % 5 === 0) s.probability = 3; if (s.mask && i % 16 === 12) s.mask = [9, 21, 1, 63][t % 4]; });
  }));
  if (process.env.SWAP) { pr.ncs.mix.rows[4][2] = 1; pr.ncs.mix.rows[5][1] = 1; }
}

/** every hit of a part: { at, track, slot, semis, amp, pan, gate }, len sixteenths of it */
function rhythm(pr, parts) {
  const { ncs } = pr, rows = ncs.mix.rows, held = rows.map((r) => ({ tune: r[10], level: r[26], pan: r[27], reverb_send: r[28], delay_send: r[29] }));
  return parts.map((part) => {
    const runs = part.chains.map(([a, b], t) => {
      const steps = []; let rate = null;
      for (let p = Math.min(a, b); p <= Math.max(a, b); p++) {
        const pat = ncs.patterns[t][p], st = pat.settings, lo = Math.min(st.playbackStart, st.playbackEnd), hi = Math.max(st.playbackStart, st.playbackEnd);
        const run = pat.steps.map((s, i) => ({ ...s, locks: LOCKS.flatMap((n) => Object.entries(pat.paramLocks?.[n] ?? {}).filter(([x]) => Math.floor(+x + 1e-4) === i).map(([x, v]) => [Math.round((x - i) * 6), n, v])) }));
        const go = run.slice(lo, hi + 1);
        if (st.direction === 1) go.reverse();
        if (st.direction === 2) for (let i = hi - 1; i > lo; i--) go.push(run[i]);
        rate ??= st.syncRate < 8 ? st.syncRate : 3;
        steps.push(...go);
      }
      return { steps, k: RATE[rate] };
    });
    const span = Math.max(...runs.map((r) => r.steps.length * r.k)), len = parts.length > 1 ? Math.ceil(span / 16) * 16 : span, out = [];
    runs.forEach(({ steps, k }, t) => {
      const muted = part.mutes >> t & 1;
      for (let m = 0; m * k < len - 1e-9; m++) {
        const s = steps[m % steps.length], now = muted ? { ...held[t] } : held[t];
        for (let b = 0; b < 6; b++) {
          for (const [x, n, v] of s.locks) if (x === b) now[n] = v;
          if (!(s.mask >> b & 1) || (m + b / 6) * k >= len - 1e-9) continue;
          const sliced = rows[t][4] && s.note >= 12 && s.note < 28;
          out.push({ at: (m + b / 6) * k, track: t, slot: s.sample === 0xff ? pr.defaultSamples[t] : s.sample, semis: (sliced ? 0 : s.note - 72) + 0.2 * (now.tune - 64),
            amp: s.velocity / 127 * now.level / 100, pan: now.pan, delay: now.delay_send, gate: rows[t][1] ? s.gate / 6 * k : Infinity, chance: s.probability, muted });
        }
      }
    });
    return { len, out };
  });
}

let bad = 0;
for (const path of process.argv.slice(2)) {
  const b = readFileSync(path), pack = await loadPack(b.buffer.slice(b.byteOffset, b.byteOffset + b.length), path);
  for (const pr of pack.projects) {
    mix(pr);
    for (const own of [false, true]) {
      pr.own = own;
      const slots = usedSamples(pr).map((u) => u.slot), fine = fineTunes([pr]), length = new Map();
      for (const s of slots) { const w = await pack.sample(s); if (w) length.set(s, w.frames.length / w.rate); }
      const script = projectScript(pr, { sampleAt: new Map(slots.map((s, i) => [s, i])), sampleBase: 17, fine: (s) => fine.get(s) ?? 0, secs: (s) => length.get(s) ?? 0 });
      const fw = await Firmware.start(wasm, {}), rows = [];
      for (const l of script.lines) { const said = fw.run(l); if (/no lane/.test(said)) rows.push(`${l}: ${said}`); }
      const keys = {}, pats = {}, scenes = [], song = [];
      let start = 0, recall = 1;
      for (const line of script.lines) {
        const [cmd, ...x] = line.split(' '), n = x.map(Number), at = (s) => pats[`${n[0]} ${n[1]}`].steps.get(s);
        if (cmd === 'param' && n[1] >= 52 && n[1] < 52 + 220 && n[0] <= 8) (keys[`${n[0]} ${Math.floor((n[1] - 52) / 20) + 1}`] ??= {})[(n[1] - 52) % 20] = n[2];
        else if (cmd === 'mtpat') pats[`${n[0]} ${n[1]}`] = { length: n[2], scale: n[3], steps: new Map() };
        else if (cmd === 'mtkit') pats[`${n[0]} ${n[1]}`].steps.set(n[2], { nudge: n[5], rolls: n[6] ? n[7] + 1 : 1, hits: [{ key: n[3], vel: n[4] }] });
        else if (cmd === 'mtkitadd') at(n[2]).hits.push({ key: n[3], vel: n[4] });
        else if (cmd === 'mtcond') for (const h of at(n[2]).hits) h.cond = n[3];
        else if (cmd === 'chance') at(n[2]).hits.find((h) => h.key === n[4]).cond = n[3];
        else if (cmd === 'mtscene') scenes[n[0]] = { slots: n.slice(1, 9), mutes: n[9] ?? 0 };
        else if (cmd === 'mtslot') song.push([n[1], n[2]]);
        else if (cmd === 'mtstart') start = n[0];
        else if (cmd === 'mtrecall') recall = n[0];
      }
      if (!song.length) song.push([start, 64]);
      // every stored scene under its own number, and the song in the chain's order
      const stored = pr.ncs.scenes.flatMap((x, i) => (x.flags ? [i + 1] : [])), ends = [pr.ncs.sceneChain.start + 1, pr.ncs.sceneChain.end + 1].sort((a, b) => a - b), order = pr.chained ? stored : stored.filter((i) => i >= ends[0] && i <= ends[1]), slots0 = song.map(([k]) => k).filter((k) => k <= 16);
      if (stored.some((i) => !scenes[i])) { bad++; rows.push(`scenes ${stored.filter((i) => !scenes[i])} are not there`); }
      if (stored.length && `${slots0}` !== `${order.length ? order : stored.slice(0, 1)}`) { bad++; rows.push(`plays scenes ${slots0}, not ${order}`); }
      const groups = script.groups, home = new Map(groups.flatMap((g, i) => g.map((t, k) => [t, [own ? t + 1 : 5 + i, g.length > 1 ? k : 0]])));
      const near = { gate: 0, semis: 0, level: 0, send: 0 }; let total = 0, lost = 0, moved = 0, shift = 0, extra = 0;
      const step = 60 / pr.ncs.tempo / 4;
      const rounds = [], parts = allParts(pr, (p) => { rounds.push(rhythm(pr, p).map((x, i) => ({ ...x, scene: p[i].scene, extra: p[i].extra }))); return rounds.at(-1); });
      for (const { len, out, scene, extra: alone } of parts) {
        const got = [];
        for (let from = 0; from < len - 1e-9 && (alone || song.length);) {
          const [k, bars] = alone ? [scene + 1, 64] : song.shift(), sc = scenes[k], to = Math.min(len, from + bars * 16);
          for (let t = 1; t <= 8; t++) {
            const p = pats[`${t} ${sc.slots[t - 1]}`];
            if (!p) continue;
            const g = SCALE[p.scale];
            for (let turn = 0; turn * p.length * g < to - from + 1; turn++) for (const [s, e] of p.steps) for (let r = 0; r < e.rolls; r++) for (const h of e.hits) {
              const at = turn * p.length * g + (s - 1 + e.nudge / 24 * (g === 0.5 ? 0.5 : 1) + r / e.rolls) * g;
              if (at > -1e-9 && at < to - from - 1e-9) got.push({ at: from + at, t, ...h, muted: recall && sc.mutes >> (t - 1) & 1 });
            }
          }
          from = to;
        }
        got.forEach((x) => { x.free = !x.muted; });
        for (const w of out) {
          if (w.muted) continue;
          total++;
          const [t, group] = home.get(w.track), i = slots.indexOf(w.slot);
          const cand = got.filter((x) => x.free && x.t === t && Math.abs(x.at - w.at) < 0.4 && keys[`${t} ${x.key}`]?.[DP.K1] === 17 + i && keys[`${t} ${x.key}`][DP.MODE] === 3 + group).sort((a, c) => Math.abs(a.at - w.at) - Math.abs(c.at - w.at))[0];
          if (!cand) { lost++; if (rows.length < 6) rows.push(`scene ${(scene ?? 0) + 1}${alone ? ', outside the chain' : ''}, track ${w.track + 1} at ${w.at.toFixed(2)}, sample ${w.slot + 1}: no such hit`); continue; }
          cand.free = false;
          if (Math.abs(cand.at - w.at) > 0.03) moved++;
          shift = Math.max(shift, Math.abs(cand.at - w.at) * step * 1000);
          const k = keys[`${t} ${cand.key}`], semis = k[DP.K2] - 64 + (fine.get(w.slot) ?? 0), hold = 0.001 * 2 ** ((k[DP.HOLD] ?? 0) * 13.2877124 / 127), next = out.filter((x) => x.track === w.track && x.at > w.at).map((x) => x.at - w.at).sort((x, y) => x - y)[0] ?? Infinity;
          near.semis = Math.max(near.semis, Math.abs(semis - w.semis));
          if (w.amp > 0) near.level = Math.max(near.level, Math.abs(20 * Math.log10(volume(k[DP.VOLUME]) * cand.vel / 127 / (w.amp * 10 ** (1.6 / 20)))));
          near.send = Math.max(near.send, Math.abs(k[DP.PAN] - w.pan), pr.ncs.mix.fxOff ? 0 : Math.abs(k[DP.SEND1] - w.delay));
          const want = Math.min(w.gate, next) * step, has = Math.min(k[DP.HOLD] ? hold : Infinity, next * step);
          if (Number.isFinite(want) && w.gate < Infinity && has < length.get(w.slot)) near.gate = Math.max(near.gate, Math.abs(has - want) * 1000);
          if ((cand.cond ?? 0) !== (w.chance >= 7 ? 0 : Math.round((w.chance + 1) * 12.5))) rows.push(`track ${w.track + 1} at ${w.at.toFixed(2)}: chance ${cand.cond}`);
        }
        extra += got.filter((x) => x.free).length;
      }
      if (song.length > 1) rows.push('song slots left over');
      if (lost || extra || near.semis > 0.5 || near.level > 0.6) bad++;
      console.log(`${lost || extra || rows.length ? 'DIFF' : 'ok  '} ${path.split('/').pop()} ${pr.slot + 1} "${pr.name}", ${own ? 'own tracks' : groups.map((g) => g.map((t) => t + 1).join('+')).join(' | ')}: ${total} hits, ${lost} missing, ${extra} extra, ${moved} moved (${shift.toFixed(0)} ms at most); at most ${near.semis.toFixed(2)} semitones, ${near.level.toFixed(1)} dB, pan or delay send ${near.send}, gate ${near.gate.toFixed(0)} ms off${rows.map((r) => `\n       ${r}`).join('')}`);
    }
  }
}
process.exit(bad ? 1 : 0);
