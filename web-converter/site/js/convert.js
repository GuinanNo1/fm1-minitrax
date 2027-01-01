// SPDX-License-Identifier: MPL-2.0
// A Circuit Tracks project as MiniTraxFM host commands (app/host.c: mtclear, param, mtpat, mtstep, mtkit ...), which
// the firmware itself then runs and saves (firmware.js). The rules are tools/ct2mtx/ct2mtx.py's; test/parity.mjs
// compares the commands.
import { TP, DP, tpDrum, VM, DM_SAMPLE, PM_CHOKE1, SC_MULTIPLY, AUX_FX1, AUX_FX2, RV_LUSH_S, TS, LIMIT, pyRound, LT } from './consts.js';
import { patchParams, patchName } from './patch.js';
import { reverb, reverbSend, delay, sideChain } from './fx.js';
// (what a Circuit Rhythm project shares with it: rhythm.js)

export const TRACKS = ['Synth 1', 'Synth 2', 'MIDI 1', 'MIDI 2', 'Drum 1', 'Drum 2', 'Drum 3', 'Drum 4'];
export const SIXTEENTHS = [1 / 3, 0.5, 2 / 3, 1, 4 / 3, 2, 8 / 3, 4];
const RATE_NAME = ['1/32T', '1/32', '1/16T', '1/16', '1/8T', '1/8', '1/4T', '1/4'];
export const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
export const tempoOf = (ncs) => clamp(ncs.tempo, 40, 240);

/** Mute Recall as the project was saved: on, a scene brings its mutes; off, it has them but leaves them alone. A project without scenes: on, as a new one */
export const recallLine = (ncs) => `mtrecall ${ncs.muteRecall === 1 || !storedScenes(ncs).length ? 1 : 0}`;

export const storedScenes = (ncs) => ncs.scenes.map((_, i) => i).filter((i) => ncs.scenes[i].flags !== 0);

const partsOf = ({ ncs }, order) => order.map((i) => ({
  chains: ncs.scenes[i].trackChains.map((c) => [c.start, c.end]), scene: i,
  mutes: ncs.muteRecall === 1 ? ncs.scenes[i].mask : 0, mask: ncs.scenes[i].mask,     // (mutes: those heard; mask: those the scene has, Mute Recall on or off)
}));

/** what the project's scene chain plays, in its order: { chains: 8 x [start, end], mutes: bits, scene: number or null }. project.chained: every
 *  stored scene, left to right, whatever the chain says */
export function songParts(project) {
  const { ncs } = project, stored = storedScenes(ncs);
  if (!stored.length) return [{ chains: ncs.patternChains.map((c) => [c.start, c.end]), mutes: 0, mask: 0, scene: null }];
  const a = Math.min(ncs.sceneChain.start, ncs.sceneChain.end), b = Math.max(ncs.sceneChain.start, ncs.sceneChain.end);
  const order = project.chained ? stored : stored.filter((i) => i >= a && i <= b);
  return partsOf(project, order.length ? order : stored.slice(0, 1));
}

/** every stored scene: the chain's first (songParts), then the others, marked extra. What goes on from one part into the next (a tie, a
 *  held knob) is worked out in the order they play, by run(parts) -> one result a part: the chain, and for the others all the scenes left to right.
 *  project.chainOnly: the others are left out */
export function allParts(project, run = (parts) => parts) {
  const chain = songParts(project);
  if (project.chainOnly) return run(chain);
  const has = new Set(chain.map((p) => p.scene)), line = partsOf(project, storedScenes(project.ncs)).map((p) => (has.has(p.scene) ? p : { ...p, extra: true }));
  return [...run(chain), ...(line.some((p) => p.extra) ? run(line).filter((_, i) => line[i].extra) : [])];
}

const inWords = (n) => (n.length < 2 ? `${n}` : `${n.slice(0, -1).join(', ')} and ${n.at(-1)}`);
/** scene numbers (from 0) in words: "scene 3", "scenes 1 to 3 and 14" */
export function sceneNames(numbers) {
  const runs = [];
  for (const i of [...numbers].sort((a, b) => a - b)) if (runs.length && i === runs.at(-1)[1] + 1) runs.at(-1)[1] = i; else runs.push([i, i]);
  return `scene${numbers.length > 1 ? 's' : ''} ${inWords(runs.flatMap(([a, b]) => (b > a + 1 ? [`${a + 1} to ${b + 1}`] : b > a ? [a + 1, b + 1] : [a + 1])))}`;
}
/** a project saved with several scenes but a scene chain of only one: { scenes: how many, only: the one that plays, from 0 }, else null */
export function unchained(project) {
  const scenes = storedScenes(project.ncs).length, parts = scenes > 1 && !project.chained ? songParts(project) : [];
  return parts.length === 1 ? { scenes, only: parts[0].scene } : null;
}
/** what the page says of scenes that the chain doesn't play: [text, strong], null when it plays them all */
function chainNote(project) {
  const alone = unchained(project), has = songParts(project).map((p) => p.scene), extra = storedScenes(project.ncs).filter((i) => !has.includes(i));
  if (project.chainOnly) return extra.length ? [`Left out, as they are not in the scene chain: ${sceneNames(extra)}, and the samples only they play.${alone ? ` The project was saved without a scene chain, so only scene ${alone.only + 1} is here.` : ''} The setting is under "Smaller MiniTrax Pack" in step 2, in Advanced.`, true] : null;
  if (alone) return [`${alone.scenes === 2 ? 'Both' : `All ${alone.scenes}`} scenes are here, but the project was saved without a scene chain, so PLAY repeats scene ${alone.only + 1} until you pick another. To have PLAY run through them all, switch on Advanced and tick the project under "Scenes not chained" in step 2.`, true];
  const names = sceneNames(extra);
  return extra.length ? [`${names[0].toUpperCase()}${names.slice(1)} ${extra.length > 1 ? 'are' : 'is'} outside the project's scene chain. ${extra.length > 1 ? 'They are' : 'It is'} on the FM-1 under ${extra.length > 1 ? 'their own numbers' : 'its own number'}, but PLAY doesn't reach ${extra.length > 1 ? 'them' : 'it'} by itself.`, false] : null;
}

/** the FM-1's scenes and song. Every scene of the project has its own number there. What a pattern can't hold of a long one goes on after them,
 *  in scenes 17 to 32. add(part, slots, mutes, bars, first): a scene, or (first false) more of it, false when there is no room.
 *  lines(loop): the commands; song: the chain's scenes, in its order */
export function sceneRoom(project, warn) {
  const scenes = new Map(), song = [], more = new Map(), cut = new Set(), stored = storedScenes(project.ncs).length > 0, from = stored ? 16 : 1;
  const note = chainNote(project);
  if (note) warn(...note);
  const add = (part, slots, mutes, bars, first) => {
    let at = part.scene ?? 0;
    if (!first) {
      const same = [...scenes].find(([k, s]) => k >= from && `${s.slots} ${s.mutes}` === `${slots} ${mutes}`);
      at = same ? same[0] : Math.max(from, ...[...scenes.keys()].map((k) => k + 1));
      if (at >= LIMIT.SCENES) { cut.add(part.scene ?? 0); return false; }
      if (stored) more.set(part.scene, (more.get(part.scene) ?? new Set()).add(at));
    }
    scenes.set(at, { slots, mutes });
    if (part.extra) return true;
    if (song.length >= LIMIT.SONG) { warn(`The scene chain is longer than ${LIMIT.SONG} parts, so it is cut there.`, true); return false; }
    song.push({ scene: at, bars: clamp(bars, 1, 64) });
    return true;
  };
  const lines = (loop) => {
    if (more.size) warn(`Longer than an FM-1 pattern can be, so split up: ${[...more].map(([i, rest]) => `scene ${i + 1} goes on in ${sceneNames([...rest])}`).join(', ')}.`, true);
    if (cut.size) warn(`The FM-1 has no scenes left for the end of ${sceneNames([...cut])}, so that is missing.`, true);
    if (!scenes.has(0)) { scenes.set(0, { slots: Array(8).fill(project.ncs.muteRecall === 1 ? 0 : LIMIT.PATTERNS - 1), mutes: 0xff }); warn(`${storedScenes(project.ncs).includes(0) ? 'Scene 1 is left out' : 'The project has no scene 1'}. The FM-1 always has one, so it is there, silent.`); }
    return [...[...scenes].sort((a, b) => a[0] - b[0]).map(([i, s]) => `mtscene ${i + 1} ${s.slots.map((p) => p + 1).join(' ')}${s.mutes ? ` ${s.mutes}` : ''}`),
      ...(song.length > 1 ? [`mtsong ${song.length} ${loop ? 1 : 0}`, ...song.map((s, i) => `mtslot ${i + 1} ${s.scene + 1} ${s.bars}`)] : []), `mtstart ${song[0].scene + 1}`, ...(song[0].scene ? ['wait 20'] : [])];      // (projsave keeps the scene the sequencer is on: it goes there in its own time)
  };
  return { add, lines, song, scenes };
}
/** patterns past the eighth: which track's, in which scenes. add(track's name, part); say(): the warnings */
export function patternsOver(warn) {
  const over = new Map();
  return { add: (name, part) => over.set(name, (over.get(name) ?? new Set()).add(part.scene ?? 0)),
    say: () => over.forEach((s, name) => warn(`${name} needs more than the ${LIMIT.PATTERNS} patterns a track has on the FM-1, so in ${sceneNames([...s])} it plays another scene's pattern.`, true)) };
}

/** a drum pattern's steps with its recorded Pitch and Decay moves (a Rhythm's: all of them): locks, [micro-step, name, value] */
function lockedSteps(pat) {
  const steps = pat.steps.map((s) => ({ ...s, locks: [] }));
  for (const name of pat.kind === 'drum' ? ['pitch', 'decay'] : Object.keys(pat.paramLocks ?? {})) {
    for (const [pos, v] of Object.entries(pat.paramLocks?.[name] ?? {}).map(([p, v]) => [pyRound(p * 6), v]).sort((a, b) => a[0] - b[0])) {
      steps[Math.floor(pos / 6)]?.locks.push([pos % 6, name, v]);
    }
  }
  return steps;
}

function patternSteps(pat, warn) {
  const st = pat.settings;
  const a = Math.max(0, Math.min(st.playbackStart, st.playbackEnd)), b = Math.min(31, Math.max(st.playbackStart, st.playbackEnd));
  const steps = (pat.kind === 'drum' || pat.kind === 'sample' ? lockedSteps(pat) : pat.steps).slice(a, b + 1);
  if (st.direction === 1) steps.reverse();
  else if (st.direction === 2) steps.push(...steps.slice(1, -1).reverse());       // (there and back, the ends once)
  else if (st.direction === 3) warn('A pattern that plays at random on the Circuit plays forwards here.');
  return [steps, st.syncRate < 8 ? st.syncRate : 3];
}

export function chainSequence(ncs, t, [start, end], warn, name = TRACKS[t]) {
  const steps = [];
  let rate = null;
  for (let p = Math.min(start, end); p <= Math.max(start, end); p++) {
    const [s, r] = patternSteps(ncs.patterns[t][p], warn);
    if (rate === null) rate = r;
    else if (r !== rate) warn(`${name}: a chain mixes ${RATE_NAME[rate]} and ${RATE_NAME[r]}; all of it plays at ${RATE_NAME[rate]}.`);
    for (const x of s) steps.push(x);
  }
  return [steps, rate ?? 3];
}

export const chance = (p) => (p >= 7 ? 0 : clamp(pyRound((p + 1) * 12.5), 1, 99));
const newStep = () => ({ notes: [], ties: [], vel: 0, len: 0, nudge: 0, cond: 0, key: 0, comp: 0, cval: 0 });
export const mod = (a, n) => ((a % n) + n) % n;

function place(evs, posTicks, n) {
  const pos = pyRound(posTicks), st = Math.floor((pos + 11) / 24), at = mod(st, n);
  if (!evs.has(at)) evs.set(at, newStep());
  return [evs.get(at), pos - st * 24];
}
function lenCode(q) {
  q = Math.max(1, pyRound(q));
  return q <= 64 ? q : Math.min(112, Math.floor((q + 3) / 4) + 48);
}
const midiNote = (n, root) => clamp(n - 12 + root, 1, 127);

function keep4(notes, root) {            // the lowest, the highest, then the loudest
  const best = new Map();
  for (const n of notes) { const m = midiNote(n.note, root); best.set(m, Math.max(best.get(m) ?? 0, n.velocity)); }
  const ms = [...best.keys()].sort((a, b) => a - b);
  if (ms.length <= LIMIT.NOTES) return ms;
  const rest = ms.slice(1, -1).sort((a, b) => best.get(b) - best.get(a) || a - b).slice(0, LIMIT.NOTES - 2);
  return [ms[0], ms[ms.length - 1], ...rest].sort((a, b) => a - b);
}

/** a mono patch's chord, its kept notes in the order they strike: the one stored last stays heard, the others are held under it */
function lastStruck(notes, kept, root) {
  const last = midiNote(notes.at(-1).note, root);
  if (kept.length < 2) return kept;
  return [...(kept.includes(last) ? kept : kept.slice(0, -1)).filter((m) => m !== last), last];
}

/** the notes a tie goes on into, by the pack's step: Map step -> Set of its notes. A tied note carries on into the same note
 *  where it ends (or up to a step later), in the next pattern or scene too, so that one isn't struck again. Parts whose
 *  track is muted hold nothing */
export function tiedNotes(project) {
  const { ncs } = project, into = new Map();
  allParts(project, (parts) => { for (let t = 0; t < 4; t++) hold(parts, t); return parts; });
  return into;
  function hold(parts, t) {
    const held = new Map();                               // note -> where its tie ends
    let at = 0;
    for (let round = 0; round < 2; round++) for (const part of parts) {     // (the song goes round)
      const seqs = part.chains.map((c, k) => chainSequence(ncs, k, c, () => {}));
      const span = Math.max(...seqs.map(([s, r]) => s.length * SIXTEENTHS[r])) || 16, len = parts.length > 1 ? Math.ceil(span / 16) * 16 : span;
      const [seq, rate] = seqs[t], k = SIXTEENTHS[rate];
      if (part.mutes >> t & 1) held.clear();
      else for (let m = 0; seq.length && m * k < len; m++) {
        const s = seq[m % seq.length], on = s.notes.filter((x, i) => s.mask >> i & 1 && x.note > 0).sort((a, b) => a.delay - b.delay);
        for (const x of on) {
          const pos = at + (m + x.delay / 6) * k, end = held.get(x.note);
          if (end !== undefined && pos > end - 0.01 && pos < end + k - 0.01) { if (!into.has(s)) into.set(s, new Set()); into.get(s).add(x.note); }
          if (x.gate & 0x80) held.set(x.note, pos + (x.gate & 0x7f) / 6 * k); else held.delete(x.note);
        }
      }
      at += len;
    }
  }
}

/** a synth or MIDI track's run of steps, each `scale` MiniTraxFM steps long, as MiniTraxFM steps (n in all). A Circuit
 *  step's notes each have a micro-step of their own: those at the same one go together */
function synthEvents(seq, scale, root, stats, n, tied, mono) {
  const evs = new Map();
  seq.forEach((s, i) => {
    if (!s.mask) return;
    const at = new Map();
    s.notes.forEach((x, k) => { if (s.mask >> k & 1 && x.note > 0) at.set(x.delay, [...(at.get(x.delay) ?? []), x]); });
    for (const [delay, notes] of [...at].sort((a, b) => a[0] - b[0])) {
      const [ev, nud] = place(evs, (i * 24 + delay * 4) * scale, n);
      if (!ev.notes.length) ev.nudge = nud;
      else if (nud !== ev.nudge) { stats.timingMerged += notes.length; if (nud === 0) ev.nudge = 0; }   // (one nudge a step)
      const four = keep4(notes, root), kept = mono ? lastStruck(notes, four, root) : four;
      stats.notesDropped += new Set(notes.map((x) => midiNote(x.note, root))).size - kept.length;
      for (const m of kept) {
        if (ev.notes.includes(m)) continue;
        if (ev.notes.length < LIMIT.NOTES) ev.notes.push(m); else stats.notesDropped++;
      }
      for (const x of notes) { const m = midiNote(x.note, root); if (tied.get(s)?.has(x.note) && ev.notes.includes(m) && !ev.ties.includes(m)) ev.ties.push(m); }
      ev.vel = Math.max(ev.vel, ...notes.map((x) => x.velocity));
      const gate = Math.max(...notes.map((x) => x.gate & 0x7f)) + (notes.some((x) => x.gate & 0x80) ? 6 : 0);
      ev.len = Math.max(ev.len, lenCode(gate * 4 / 6 * scale));
      ev.cond = chance(s.probability);
    }
  });
  return evs;
}

const hitBits = (s) => { const on = (s.micro ?? []).flatMap((x, i) => (x ? [i] : [])); return on.length ? on : [0]; };

/** a drum's Pitch knob (64: as recorded) as a playback speed, as measured on a Circuit Tracks */
const drumRate = (pitch) => 0.25 + 0.75 * clamp(pitch, 0, 127) / 64;
const drumSemis = (pitch) => 12 * Math.log2(drumRate(pitch));
// a drum's Decay knob: seconds to fall 30 dB (ct2mtx.py DECAY_S)
const DECAY_S = [[0, 0.062], [8, 0.083], [16, 0.106], [24, 0.148], [32, 0.188], [40, 0.257], [48, 0.337], [56, 0.444], [64, 0.61],
  [72, 0.778], [80, 1.078], [88, 1.381], [96, 1.8], [126, 4.9]];
/** a drum's Decay knob as a kit key's (its fall to -60 dB: 1 ms x 2^(v x 13.29 / 127); 127 none) */
function keyDecay(decay) {
  if (decay >= 127) return 127;
  const i = DECAY_S.findIndex(([b]) => decay <= b) || 1, [a, x] = DECAY_S[i - 1], [b, y] = DECAY_S[i];
  return clamp(pyRound(127 / 13.2877124 * Math.log2(2000 * x * (y / x) ** ((decay - a) / (b - a)))), 1, 126);
}

/** the scenes (allParts), each the four drum tracks' steps with what every hit plays: play, { slot, pitch, decay, id }. A
 *  recorded knob move holds until the next one, across steps, patterns and scenes, as on the Circuit */
function drumParts(project) {
  return allParts(project, (parts) => drumRun(project, parts));
}
function drumRun(project, parts) {
  const { ncs } = project, held = ncs.drumConfigs.slice(0, 4).map(({ pitch, decay }) => ({ pitch, decay }));
  return parts.map(({ chains, mutes }) => {
    const seqs = chains.map((c, t) => chainSequence(ncs, t, c, () => {}));
    const span = Math.max(...seqs.map(([s, r]) => s.length * SIXTEENTHS[r])) || 16;
    return [0, 1, 2, 3].map((d) => {
      const [seq, rate] = seqs[4 + d], run = seq.length * SIXTEENTHS[rate], muted = mutes >> (4 + d) & 1;
      const now = muted ? { ...held[d] } : held[d];       // (silent here: its steps as its knobs stand)
      let steps = [];
      for (let k = !muted && run > 0 && run < span ? 2 : 1; k; k--) {   // (a run that loops: as its second time round)
        steps = seq.map((s) => {
          const first = hitBits(s)[0];
          for (const [at, name, v] of s.locks) if (at <= first) now[name] = v;
          const slot = s.drumChoice === 0xff ? project.defaultDrums[d] : s.drumChoice, { pitch, decay } = now;
          for (const [, name, v] of s.locks) now[name] = v;
          return { ...s, play: { slot, pitch, decay, id: `${slot},${pitch},${decay}` } };
        });
      }
      return steps;
    });
  });
}

const EVEN_ROLLS = new Set(['0,3', '0,2,4', '0,1,2,3,4,5']);   // the micro-steps a multiply trick plays as they are

/** a drum track's run of steps (as synthEvents'). A step's roll is the multiply trick where a step is as long as the
 *  Circuit's; on a finer grid each of its hits has a step */
function drumEvents(seq, scale, keyOf, stats, n) {
  const evs = new Map(), hits = [];                      // hits: [micro-step, step, the hits it stands for]
  seq.forEach((s, i) => {
    if (!s.active) return;
    const bits = hitBits(s);
    if (scale <= 1) hits.push([bits[0], i, bits]); else for (const b of bits) hits.push([b, i, [b]]);
  });
  const late = (h) => (h[0] ? 1 : 0);                    // (a late hit never takes a step's own hit's place)
  hits.sort((a, b) => late(a) - late(b) || a[1] - b[1] || a[0] - b[0]);
  for (const [first, i, bits] of hits) {
    const s = seq[i], key = keyOf(s.play);
    if (!key) { stats.hitsSilent++; continue; }
    const pos = pyRound((i * 24 + first * 4) * scale);
    let [ev, nud] = place(evs, pos, n);
    if (ev.key) {
      const st = mod(Math.floor(pos / 24), n), there = evs.get(st);
      if (there && there.key) { stats.hitsMerged++; continue; }
      if (!there) evs.set(st, newStep());
      ev = evs.get(st);
      nud = Math.min(12, pos - Math.floor(pos / 24) * 24);
      stats.hitsEarly++;
    }
    ev.key = key; ev.vel = Math.max(1, s.velocity); ev.nudge = nud; ev.cond = chance(s.probability);
    if (bits.length > 1) {
      ev.comp = SC_MULTIPLY; ev.cval = Math.min(8, bits.length - 1);
      if (!EVEN_ROLLS.has(`${bits}`)) stats.rollsApprox++;
    }
  }
  return evs;
}

const newStats = () => ({ notesDropped: 0, timingMerged: 0, hitsMerged: 0, hitsEarly: 0, hitsSilent: 0, rollsApprox: 0 });
const GRIDS = [[4, TS.X4], [2, TS.X2], [1, TS.X1], [0.5, TS.HALF]];   // a MiniTraxFM step's sixteenths, and its scale

/** a run of steps in a pattern n16 sixteenths long, on the coarsest grid that gives every note and hit its own time (a
 *  MiniTraxFM step has one time, a Circuit step six micro-steps). events(scale, steps, stats) lays the run out */
function gridEvents(events, coarsest, n16, stats) {
  let best = null;
  for (const [g, scale] of GRIDS) {
    const n = Math.ceil(n16 / g - 1e-9);
    if (g > coarsest || n > LIMIT.STEPS) continue;
    const st = newStats(), evs = events(g, Math.max(1, n), st);
    if (scale === TS.HALF) for (const e of evs.values()) e.nudge = clamp(2 * e.nudge, -12, 12);   // (the firmware halves it there)
    const bad = st.timingMerged + st.hitsEarly + st.hitsMerged + st.rollsApprox;
    if (!best || bad < best.bad) best = { bad, n: Math.max(1, n), scale, evs, st };
    if (!bad) break;
  }
  for (const [k, v] of Object.entries(best.st)) stats[k] += v;
  return best;
}

function buildLayout(project, drums, keyMaps, stats, warn, mono) {
  const tied = tiedNotes(project);
  const { ncs } = project, root = ncs.scaleRoot % 12;
  const pats = TRACKS.map(() => []), seen = TRACKS.map(() => new Map()), room = sceneRoom(project, warn), over = patternsOver(warn);
  let part;
  const pattern = (t, length, scale, evs, straight = false) => {   // (straight: the swing leaves it alone)
    const steps = [...evs].sort((a, b) => a[0] - b[0]), key = JSON.stringify([length, scale, straight, steps]);
    if (seen[t].has(key)) return seen[t].get(key);
    if (pats[t].length >= LIMIT.PATTERNS) {
      over.add(TRACKS[t], part);
      return LIMIT.PATTERNS - 1;
    }
    pats[t].push({ length, scale, straight, steps });
    seen[t].set(key, pats[t].length - 1);
    return pats[t].length - 1;
  };
  const events = (t, seq, scale, n, st) => (t < 4 ? synthEvents(seq, scale, root, st, n, tied, mono[t])
    : drumEvents(seq, scale, (p) => keyMaps[t - 4].get(p.id) ?? 0, st, n));
  // (swing moves a sixteenth's steps, not an eighth's or longer, nor a triplet's)
  const gridded = (t, seq, k, coarsest, n16) => {
    const { n, scale, evs } = gridEvents((g, steps, st) => events(t, seq, k / g, steps, st), coarsest, n16, stats);
    return pattern(t, n, scale, evs, k >= 2 || k * 2 % 1 > 0);
  };
  // a run at a triplet rate goes on a straight grid, each step with its own nudge: as often as it takes to end on one
  const triplet = (r) => r % 2 === 0, grid = (k) => (k >= 2 ? 2 : k >= 1 ? 1 : 0.5);
  const turns = (len, r) => (triplet(r) ? [1, 2, 3].find((n) => { const x = len * n * SIXTEENTHS[r]; return Math.abs(x - Math.round(x)) < 1e-6; }) : 1);
  for (const [i, p] of allParts(project).entries()) {
    part = p;
    const seqs = part.chains.map((c, t) => chainSequence(ncs, t, c, warn)).map(([s, r], t) => [t < 4 ? s : drums[i][t - 4], r]);
    const span = Math.max(...seqs.map(([s, r]) => s.length * SIXTEENTHS[r]));
    if (part.chains.some((_, t) => seqs[t][1] === 0 && seqs[t][0].some((s) => (t < 4 ? s.mask : s.active)))) warn('Notes at the rate 1/32T come faster than the FM-1 can space them, so some move or drop out.');
    if (seqs.every(([s, r]) => s.length <= LIMIT.STEPS && (!triplet(r) || s.length * turns(s.length, r) * SIXTEENTHS[r] <= LIMIT.STEPS / 2))) {
      const slots = seqs.map(([s, r], t) => {
        const n = Math.max(1, s.length), k = SIXTEENTHS[r];
        if (!triplet(r)) return gridded(t, s, k, k, n * k);
        const m = turns(n, r);
        return gridded(t, Array.from({ length: m }, () => s).flat(), k, grid(k), Math.round(n * m * k));
      });
      room.add(part, slots, part.mask, Math.ceil(span / 16), true);
      continue;
    }
    // longer than a pattern can be: everything on sixteenths in 4-bar blocks, each track looping its own run
    for (let bk = 0; bk < Math.ceil(span / 64); bk++) {
      const n16 = Math.min(64, Math.ceil(span - bk * 64));
      const slots = seqs.map(([s, r], t) => {
        const k = SIXTEENTHS[r];
        if (!s.length) return pattern(t, n16, TS.X1, new Map());
        const m0 = Math.ceil(bk * 64 / k - 1e-9), m1 = Math.ceil((bk * 64 + n16) / k - 1e-9), sub = [];
        for (let m = m0; m < m1; m++) sub.push(s[m % s.length]);
        return gridded(t, sub, k, triplet(r) ? Math.min(1, grid(k)) : 1, n16);
      });
      if (!room.add(part, slots, part.mask, Math.ceil(n16 / 16), !bk)) break;
    }
  }
  over.say();
  return { pats, room };
}

/** pack slot -> the part of a semitone its Pitch asks for past a whole one, at the pitch most of its hits have. A kit
 *  key tunes in whole semitones, so the standard version's copy of the sample is made that much off */
export function fineTunes(projects) {
  const by = new Map();
  for (const project of projects) for (const part of drumParts(project)) for (const { active, play } of part.flat()) if (active) {
    if (!by.has(play.slot)) by.set(play.slot, new Map());
    const m = by.get(play.slot);
    m.set(play.pitch, (m.get(play.pitch) ?? 0) + 1);
  }
  return new Map([...by].map(([slot, m]) => {
    const [[pitch]] = [...m].sort((a, b) => b[1] - a[1] || Math.abs(a[0] - 64) - Math.abs(b[0] - 64)), st = drumSemis(pitch);
    return [slot, st - pyRound(st)];
  }));
}

/** the samples a project plays: [{ slot, hits, tracks, heard }], most played first, but those only scenes outside the chain play (extra) after the others. heard: the longest any hit
 *  sounds, in seconds of the sample (one pitched up runs through more of it; a drum track plays one hit at a time, so its next hit cuts it), or null for all of it.
 *  inSong: some scene plays it, or would with its track unmuted (the others are never converted) */
export function usedSamples(project) { return sampleRows(project).sort((a, b) => a.extra - b.extra || b.hits - a.hits); }

/** the same in the order the tracks' patterns name them */
export function sampleRows(project) {
  const { ncs } = project, use = new Map(), ms16 = 60000 / tempoOf(ncs) / 4, rounds = [];
  allParts(project, (parts) => { rounds.push([parts, drumRun(project, parts)]); return parts; });
  const row = (slot) => { if (!use.has(slot)) use.set(slot, { slot, hits: 0, tracks: new Set(), heard: 0, sounded: false, inSong: false, extra: true }); return use.get(slot); };
  for (let d = 0; d < 4; d++) {
    const def = project.defaultDrums[d];
    for (const pat of ncs.patterns[4 + d]) for (const s of pat.steps) if (s.active) {
      const r = row(s.drumChoice === 0xff ? def : s.drumChoice);
      r.hits++; r.tracks.add(d);
    }
    row(def);
    for (const [parts, drums] of rounds) {
      const hits = [];
      let at = 0;
      for (let round = 0; round < 2; round++) for (const [i, part] of parts.entries()) {
        const seqs = part.chains.map((c, k) => chainSequence(ncs, k, c, () => {}));
        const span = Math.max(...seqs.map(([s, r]) => s.length * SIXTEENTHS[r])) || 16;
        const len = parts.length > 1 ? Math.ceil(span / 16) * 16 : span;
        const seq = drums[i][d], k = SIXTEENTHS[seqs[4 + d][1]];
        for (let m = 0; seq.length && m * k < len; m++) {
          const s = seq[m % seq.length];
          if (!s.active) continue;
          const { slot, pitch } = s.play;
          row(slot).inSong = true;
          if (!part.extra) row(slot).extra = false;
          if (part.mutes >> (4 + d) & 1) continue;         // (a muted hit neither sounds nor cuts the one before)
          for (const b of hitBits(s)) hits.push([(at + (m + b / 6) * k) * ms16, slot, drumRate(pitch)]);
        }
        at += len;
      }
      hits.sort((a, b) => a[0] - b[0] || a[1] - b[1] || a[2] - b[2]);
      for (let i = 0; i < (hits.length ? Math.floor(hits.length / 2) + 1 : 0); i++) {
        if (!hits[i]) break;
        const r = row(hits[i][1]);
        r.sounded = true;
        if (r.heard === null) continue;
        r.heard = i + 1 < hits.length ? Math.max(r.heard, (hits[i + 1][0] - hits[i][0]) / 1000 * hits[i][2]) : null;
      }
    }
  }
  return [...use.values()].map((r) => ({ ...r, heard: r.sounded ? r.heard : null }));
}

/** a mixer level as a track's LEVEL, whose gain is (v / 100) cubed: the gain level / 100, as the drums' are taken */
export const fader = (level) => clamp(pyRound(100 * (Math.max(0, level) / 100) ** (1 / 3)), 0, 127);
export const dbVolume = (gain) => clamp(pyRound(76 + 20 * Math.log10(Math.max(gain, 1e-4)) * 127 / 50), 0, 127);
// synths against drums as loud as on the Circuit (ct2mtx.py SYNTH_GAIN)
const SYNTH_GAIN = 10 ** (-5.2 / 20);
export const DRUM_GAIN = 10 ** (1.6 / 20);
export const word = (s) => s.trim().replace(/\s+/g, '_').replace(/[^\x21-\x7e]/g, '').slice(0, 11) || 'song';

/** the reverb's and the delay's commands */
export function effects(fx, bpm) {
  const [size, decay, damp] = reverb(fx.reverbType, fx.reverbDecay, fx.reverbDamping);
  const dly = delay(fx.delayTime, fx.delaySync, fx.delayFeedback, fx.delayWidth, bpm);
  return [...[[TP.S1X1, RV_LUSH_S], [TP.CAMT, size], [TP.CTONE, decay], [TP.S1X2, damp]].map(([p, v]) => `param ${AUX_FX2 + 1} ${p} ${v}`),
    ...[TP.CAMT, TP.CTONE, TP.S1X1, TP.S1X2].map((p, i) => `param ${AUX_FX1 + 1} ${p} ${dly[i]}`)];
}

/** the commands that make the project the firmware's open one.
 *  sampleAt: pack slot -> the sample's place in the project (0 ..), absent when it is left out
 *  sampleBase: the firmware's sample number for place 0; peak(place): its gain back, when the stored one is normalised;
 *  fine(slot): the part of a semitone the stored one is already tuned (fineTunes);
 *  loop: the song starts again at its end; midi: for MIDI 1 and 2, { name, params: [[number, value]] } in place of the plain sound */
export function projectScript(project, { sampleAt, sampleBase, peak = () => 1, fine = () => 0, sampleName = () => '', loop = true, midi = [] }) {
  const { ncs } = project, fx = ncs.fx, warnings = [], out = [];
  const warn = (text, strong = false) => { if (!warnings.some((w) => w.text === text)) warnings.push({ text, strong }); };
  const stats = newStats(), alone = unchained(project);
  const sounds = [], ducked = [];
  out.push('mtclear', recallLine(ncs), `bpm ${tempoOf(ncs)}`, 'mtgroove 0');
  for (let s = 0; s < 2; s++) {
    const name = patchName(project.patches[s]);
    for (const [p, v] of patchParams(project.patches[s])) out.push(`param ${s + 1} ${p} ${v}`);
    const side = ncs.sidechain[s], duck = sideChain(side);
    if (duck) {                            // (its own LFOs are the patch's: the track's is free for it)
      [TP.LTYPE, TP.LSPEED, TP.LAMT, TP.LDEST, TP.LX].forEach((p, i) => out.push(`param ${s + 1} ${p} ${[LT.PUMP, 4 + side.source, ...duck][i]}`));
      ducked.push(`Drum ${side.source + 1} ducks Synth ${s + 1}`);
    }
    out.push(`mtname ${s + 1} ${name.toLowerCase().replaceAll(' ', '_').slice(0, 11)}`);
    sounds.push({ track: s, name });
  }
  if (ducked.length) warn(`${ducked.join(' and ')}, as the project's side chain does on the Circuit. Copies made before version 1.6 of this page leave that out, so convert the project again.`);
  for (let t = 2; t < 4; t++) {
    const notes = ncs.patterns[t].flatMap((p) => p.steps.flatMap((s) => s.notes.filter((_, k) => s.mask >> k & 1).map((n) => n.note)));
    if (!notes.length) continue;
    if (midi[t - 2]) {
      const { name, params } = midi[t - 2];
      for (const [p, v] of params) out.push(`param ${t + 1} ${p} ${v}`);
      out.push(`mtname ${t + 1} ${word(name).toLowerCase()}`);
      sounds.push({ track: t, name });
      continue;
    }
    const low = notes.reduce((a, b) => a + b, 0) / notes.length - 12 < 52;
    out.push(`param ${t + 1} ${TP.VMODE} ${low ? VM.MONO : VM.POLY}`, `param ${t + 1} ${TP.CUT} ${low ? 70 : 96}`, `param ${t + 1} ${TP.E3} 1`,
      `mtname ${t + 1} ${low ? 'bass' : 'poly'}`);
    sounds.push({ track: t, name: low ? 'plain bass' : 'plain poly', notes: ['this track played another instrument on the Circuit'] });
  }
  const send = (i) => (fx.fxBypass ? 0 : fx.delaySends[i]);
  for (let t = 0; t < 4; t++) {
    const i = [0, 1, 6, 7][t];           // (the Circuit's send order: S1 S2 D1 D2 D3 D4 M1 M2)
    out.push(`param ${t + 1} ${TP.LEVEL} ${fader(ncs.mixerLevels[t] * SYNTH_GAIN * (midi[t - 2]?.gain ?? 1))}`, `param ${t + 1} ${TP.PAN} ${clamp(ncs.mixerPans[t], 0, 127)}`,
      `param ${t + 1} ${TP.SEND1} ${send(i)}`, `param ${t + 1} ${TP.SEND2} ${reverbSend(fx, i)}`);
  }
  out.push(...effects(fx, tempoOf(ncs)));
  // a key for each sample a track's hits play at each Pitch and Decay; key 1 its own sample, as most of its hits have it
  const drums = drumParts(project), chained = songParts(project).length, keyMaps = [];
  const byPlay = (a, b) => b.hits - a.hits || a.slot - b.slot || a.pitch - b.pitch || a.decay - b.decay;
  for (let d = 0; d < 4; d++) {
    const t = 5 + d, cfg = ncs.drumConfigs[d], def = project.defaultDrums[d], plays = new Map();
    for (const [i, part] of drums.entries()) for (const { active, play } of part[d]) if (active) {
      if (!plays.has(play.id)) plays.set(play.id, { ...play, hits: 0, extra: i >= chained });
      plays.get(play.id).hits++;
    }
    const all = [...plays.values()].sort((a, b) => a.extra - b.extra || byPlay(a, b)), own = all.find((p) => p.slot === def);
    const order = [own ?? { slot: def, pitch: cfg.pitch, decay: cfg.decay, id: `${def},${cfg.pitch},${cfg.decay}`, hits: 0 }, ...all.filter((p) => p !== own)];
    const km = new Map(), keys = [];
    for (const p of order) {
      const at = sampleAt.get(p.slot);
      if (at === undefined) continue;                    // (left out: its hits are silent)
      const key = { at, semis: clamp(pyRound(drumSemis(p.pitch) - fine(p.slot)), -24, 24), decay: keyDecay(p.decay) };
      const same = keys.findIndex((k) => k.at === at && k.semis === key.semis && k.decay === key.decay);
      if (same >= 0) { km.set(p.id, same + 1); continue; }
      if (keys.length < LIMIT.KEYS) { keys.push(key); km.set(p.id, keys.length); continue; }
      let near = -1;                                     // the nearest of the same sample, else key 1
      keys.forEach((k, i) => { if (k.at === at && (near < 0 || Math.abs(k.semis - key.semis) < Math.abs(keys[near].semis - key.semis))) near = i; });
      km.set(p.id, Math.max(near, 0) + 1);
      warn(`${TRACKS[4 + d]} plays more than ${LIMIT.KEYS} different sounds (samples, pitches and decays); the rest play ${near >= 0 ? 'at the nearest pitch' : 'its first one'}.`, true);
    }
    keyMaps.push(km);
    keys.forEach(({ at, semis, decay: fall }, k) => {
      const set = (p, v) => out.push(`param ${t} ${tpDrum(k, p)} ${v}`);
      set(DP.MODEL, DM_SAMPLE); set(DP.K1, sampleBase + at); set(DP.K2, 64 + semis);
      set(DP.VOLUME, dbVolume(cfg.level / 100 * DRUM_GAIN * peak(at))); set(DP.PAN, clamp(cfg.pan, 0, 127));
      set(DP.DECAY, fall); set(DP.MODE, PM_CHOKE1);
    });
    for (let k = 0; k < LIMIT.KEYS; k++) {               // (every key, with a sample or not: the FX page shows the most)
      out.push(`param ${t} ${tpDrum(k, DP.SEND1)} ${send(2 + d)}`, `param ${t} ${tpDrum(k, DP.SEND2)} ${reverbSend(fx, 2 + d)}`);
    }
    if (keys.length) out.push(`mtname ${t} ${(sampleName(def) || TRACKS[4 + d].toLowerCase()).replaceAll(' ', '_').slice(0, 11)}`);
  }
  const lay = buildLayout(project, drums, keyMaps, stats, warn, [...project.patches.slice(0, 2), midi[0]?.data, midi[1]?.data].map((d) => !!d && d[32] < 2));
  const swing = clamp(pyRound((ncs.swing - 50) * 3.3), -99, 99);
  lay.pats.forEach((list, t) => list.forEach(({ length, scale, straight, steps }, i) => {
    const at = `${t + 1} ${i + 1}`;
    out.push(`mtpat ${at} ${length} ${scale} 50 ${straight ? 0 : swing}`);
    for (const [st, e] of steps) {
      if (t < 4) {
        if (!e.notes.length) continue;
        out.push(`mtstep ${at} ${st + 1} ${e.len || 2} ${e.vel || 100} ${e.nudge} ${e.notes.join(' ')}`);
        if (e.ties.length) out.push(`mttie ${at} ${st + 1} ${e.ties.join(' ')}`);
      } else out.push(`mtkit ${at} ${st + 1} ${e.key} ${e.vel} ${e.nudge} ${e.comp} ${e.cval}`);
      if (e.cond) out.push(`mtcond ${at} ${st + 1} ${e.cond}`);
    }
  }));
  out.push(...lay.room.lines(loop));
  const { song } = lay.room;
  return { lines: out, warnings, stats, sounds, patterns: lay.pats.map((p) => p.length), scenes: lay.room.scenes.size, song,
    bars: song.reduce((n, s) => n + s.bars, 0), tempo: tempoOf(ncs), word: word(project.name) };
}
