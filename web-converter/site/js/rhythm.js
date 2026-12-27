// SPDX-License-Identifier: MPL-2.0
// A Circuit Rhythm project as MiniTraxFM host commands (convert.js does a Circuit Tracks one). The Rhythm has eight sample
// tracks, the FM-1 four drum tracks: with more than four in a song, two share a drum track. Each Rhythm track has its own
// keys there, and with a partner its own choke group (the first of the two CHOKE1, the second CHOKE2), so a hit's key says which
// Rhythm track it came from: a later firmware can part them again without another conversion.
// Firmware with a kit for every track (project.own, set by whoever converts) has Rhythm track n on its track n.
// The Rhythm's laws (Tune, Slope, the filters ...) are RosettaGM's measurements (circuit-rhythm-calibration.md).
import { TP, DP, DF, tpDrum, DM_SAMPLE, PM_CHOKE1, SC_MULTIPLY, TS, LIMIT, pyRound } from './consts.js';
import { SIXTEENTHS, DRUM_GAIN, chainSequence, chance, clamp, dbVolume, effects, mod, songParts, tempoOf, word } from './convert.js';
import { reverbSend } from './fx.js';

export const TRACKS = Array.from({ length: 8 }, (_, t) => `Track ${t + 1}`);
const ROW = { MODE: 1, REVERSE: 2, CHOKE: 3, SLICE: 4, MACROS: 10, LEVEL: 26, PAN: 27, REVERB: 28, DELAY: 29 };
const OWN_PITCH = 72, SLICE_1 = 12;      // (steps' notes: the sample as recorded; a sliced track's first slice)
const LOOP = 2, GATED = 1;
const MACROS = ['tune', 'start', 'length', 'slope', 'distortion', 'hp', 'lp', 'resonance'];
const interp = (table, x, log) => {
  const i = clamp(table.findIndex(([v]) => x <= v), 1, table.length - 1), [a, y] = table[i - 1], [b, z] = table[i], f = clamp((x - a) / (b - a), 0, 1);
  return log ? y * (z / y) ** f : y + f * (z - y);
};

// ---- what a hit sounds like
const SLOPE_FADE = [[0, 0.031], [8, 0.092], [16, 0.163], [24, 0.314], [32, 0.643], [40, 1.341], [48, 2.7]];    // seconds to fall 30 dB
const SLOPE_ATTACK = [[96, 0.001], [104, 0.08], [112, 0.2], [120, 0.5], [127, 1]];                             // of rise
const RES_DB = [[0, -3], [32, 2.5], [64, 6], [96, 12], [127, 24]];
const DIST = [[0, 0], [8, 0.0715], [16, 0.156], [32, 0.3455], [48, 0.5575], [64, 0.7525], [80, 0.891], [96, 0.968], [112, 0.9975], [127, 0.99995]];
const RELEASE = 40;                      // a gated sound's end, as a key's decay (about 20 ms to nothing)
const octave = 127 / 13.2877124;         // (a key's envelope times: 1 ms x 2 ^ (v / octave))
const envelope = (secs) => clamp(pyRound(octave * Math.log2(Math.max(1000 * secs, 1))), 1, 126);
const cutoff = (hz) => clamp(pyRound(127 / 8.64385619 * Math.log2(hz / 50)), 0, 127);
const lpHz = (v) => 420 * 2 ** ((v - 64) / 11), hpHz = (v) => 707 * 2 ** ((v - 64) / 10.7);

/** the key's one filter: the low-pass when it is heard (its corner under 11 kHz, as the samples are), else the high-pass */
function filterOf({ lp, hp, resonance }) {
  const low = lpHz(lp) < 11000, high = hp >= 32;
  if (!low && !high) return { type: DF.OFF, cut: 127, res: 0, both: false };
  const res = clamp(pyRound(127 / 4.3 * Math.log2(2 * 10 ** ((low ? interp(RES_DB, resonance) : -3) / 20))), 0, 127);
  return { type: low ? DF.LP : DF.HP, cut: cutoff(low ? lpHz(lp) : hpHz(hp)), res, both: low && high };
}

/** Distortion as a key's drive (a tanh of gain 1 + 15 d^2): as much more gain for quiet sound than for loud */
function driveOf(v) {
  if (!v) return 0;
  const a = interp(DIST, v), gain = 1 / (1 - a);
  let best = 0;
  for (let k = 0; k < 128; k++) { const g = 1 + 15 * (k / 127) ** 2; if (0.5 * g / Math.tanh(0.5 * g) <= gain) best = k; }
  return best;
}

/** the song's parts, each the eight tracks' runs of steps: { len (sixteenths), mutes, runs: [{ steps, k (a step's sixteenths), hits }] },
 *  a hit { track, at (sixteenths into the run), step, bits (its step's micro-steps), cond, vel, level, gate (sixteenths), play }. A recorded knob move holds until the next one, as on the Rhythm */
function readParts(project, warn = () => {}) {
  const { ncs } = project, rows = ncs.mix.rows, parts = songParts(project);
  const held = rows.map((r) => ({ ...Object.fromEntries(MACROS.map((m, i) => [m, r[ROW.MACROS + i]])), level: r[ROW.LEVEL], pan: r[ROW.PAN], reverb_send: r[ROW.REVERB], delay_send: r[ROW.DELAY] }));
  return parts.map(({ chains, mutes }) => {
    const seqs = chains.map((c, t) => chainSequence(ncs, t, c, warn, TRACKS[t]));
    const span = Math.max(...seqs.map(([s, r]) => s.length * SIXTEENTHS[r])) || 16;
    const runs = seqs.map(([steps, rate], t) => {
      const k = SIXTEENTHS[rate], muted = mutes >> t & 1, now = muted ? { ...held[t] } : held[t];
      let hits = [];
      for (let round = !muted && steps.length * k < span ? 2 : 1; round; round--) {     // (a run that loops: as its second time round)
        hits = [];
        steps.forEach((s, i) => {
          const locks = [...s.locks].sort((a, b) => a[0] - b[0]), bits = [0, 1, 2, 3, 4, 5].filter((b) => s.mask >> b & 1);
          let n = 0;
          for (const b of bits) {
            while (n < locks.length && locks[n][0] <= b) { now[locks[n][1]] = locks[n][2]; n++; }
            const { level, ...sound } = now;
            hits.push({ track: t, at: (i + b / 6) * k, step: i, bits, cond: chance(s.probability), vel: s.velocity, level, gate: s.gate / 6 * k,
              play: playOf(rows[t], s, project.defaultSamples[t], sound, ncs.mix.slices[t]) });
          }
          for (; n < locks.length; n++) now[locks[n][1]] = locks[n][2];
        });
      }
      return { length: steps.length * k, k, hits };
    });
    return { span, len: parts.length > 1 ? Math.ceil(span / 16) * 16 : span, mutes, runs };
  });
}

/** what a step plays, before its gate: pack slot, semitones, the part of the sample (from, size: 1 the whole), and the knobs */
function playOf(row, s, own, knobs, slices) {
  const slice = row[ROW.SLICE] && s.note >= SLICE_1 && s.note < SLICE_1 + 16 ? slices[s.note - SLICE_1] : null;
  const from = slice ? slice[0] / 16384 : knobs.start / 127, size = slice ? (slice[1] + 1) / 16384 : Math.max(1, knobs.length) / 127;
  return { slot: s.sample === 0xff ? own : s.sample, semis: (slice || !s.note ? 0 : s.note - OWN_PITCH) + clamp(0.2 * (knobs.tune - 64), -12, 12),
    from, size: Math.min(size, 1 - from), reverse: !!row[ROW.REVERSE], knobs };
}

/** a track's hits through the whole song twice (it goes round), each with the time until the track's next hit, in sixteenths */
function gaps(parts, t) {
  const all = [];
  let at = 0;
  for (let round = 0; round < 2; round++) for (const part of parts) {
    const { hits, length } = part.runs[t];
    if (!(part.mutes >> t & 1)) for (let r = 0; length && r < part.len; r += length) for (const h of hits) if (r + h.at < part.len - 1e-9) all.push([at + r + h.at, h]);
    at += part.len;
  }
  all.sort((a, b) => a[0] - b[0]);
  const longest = new Map();              // (the same step's hit can have a longer gap in another scene)
  all.forEach(([a, h], i) => {
    const gap = i + 1 < all.length ? all[i + 1][0] - a : Infinity;
    if (i < Math.floor(all.length / 2) + 1) longest.set(h, Math.max(longest.get(h) ?? 0, gap));
  });
  return longest;
}

// ---- which tracks share
const cache = new WeakMap();
/** the song as it goes on the FM-1's drum tracks: { parts, groups: up to four of [track, track?], keyed hits } */
function planOf(project) {
  const own = !!project.own, made = cache.get(project) ?? {};
  if (made[own]) return made[own];
  const warnings = [], warn = (text, strong = false) => { if (!warnings.some((w) => w.text === text)) warnings.push({ text, strong }); };
  const parts = readParts(project, warn), rows = project.ncs.mix.rows, ms = 60 / tempoOf(project.ncs) / 4;
  // (a track muted all through the song is left out when there is no drum track over for it)
  const played = [0, 1, 2, 3, 4, 5, 6, 7].filter((t) => parts.some((p) => p.runs[t].hits.length)), heard = played.filter((t) => parts.some((p) => p.runs[t].hits.length && !(p.mutes >> t & 1)));
  const used = !own && played.length > 4 && heard.length ? heard : played;
  for (const t of used) {
    const gap = gaps(parts, t), mode = rows[t][ROW.MODE];
    for (const p of parts) for (const h of p.runs[t].hits) {
      h.gap = (gap.get(h) ?? 0) * ms;
      // (a gate as long as the time to the next hit changes nothing: that one cuts it)
      h.hold = (mode === GATED || mode === LOOP) && h.gate * ms < (gap.has(h) ? h.gap : Infinity) - 1e-6 ? h.gate * ms : null;
      h.id = JSON.stringify([h.play, h.hold]);
    }
  }
  const sounds = (t) => new Set(parts.flatMap((p) => p.runs[t].hits.map((h) => h.id))).size;
  const shared = (a, b) => {
    const fit = parts.map((p) => layOut(p, [a, b])), pats = new Set(fit.map((f) => JSON.stringify([f.n, f.grid, f.cells.map((c) => [c.at, c.hits.map((h) => [h.id, h.vel, h.level])])])));
    return 1000 * Math.max(0, sounds(a) + sounds(b) - LIMIT.KEYS) + 300 * Math.max(0, pats.size - LIMIT.PATTERNS) + 100 * fit.reduce((n, f) => n + f.bad, 0) + pats.size
      + (rows[a][ROW.CHOKE] !== rows[b][ROW.CHOKE] ? 50 : 0) + fit.reduce((n, f) => n + f.n, 0) / 1000;
  };
  const costs = new Map(), cost = (a, b) => { const k = a * 8 + b; if (!costs.has(k)) costs.set(k, shared(a, b)); return costs.get(k); };
  let best = null;
  const go = (rest, pairs, sum) => {
    if (best && sum >= best.sum) return;
    if (rest.length + pairs.length <= 4) { best = { sum, groups: [...pairs, ...rest.map((t) => [t])].sort((a, b) => a[0] - b[0]) }; return; }
    rest.forEach((a, i) => { if (!pairs.length || a > pairs.at(-1)[0]) rest.slice(i + 1).forEach((b) => go(rest.filter((t) => t !== a && t !== b), [...pairs, [a, b]], sum + cost(a, b))); });
  };
  if (own) best = { groups: used.map((t) => [t]) }; else go(used, [], 0);
  const plan = { parts, groups: best.groups, warnings, tracks: best.groups.map(([t], g) => (own ? t : 4 + g)) };      // (tracks: the FM-1's, from 0)
  if (used.some((t) => rows[t][ROW.MODE] === LOOP)) warn('A track that loops its sample plays it once through here.');
  if (used.some((t) => parts.some((p) => p.runs[t].hits.some((h) => h.play.reverse && h.play.from > 0)))) warn('A reversed sample with a Start of its own plays from its end here.');
  if (used.some((t) => parts.some((p) => p.runs[t].hits.some((h) => filterOf(h.play.knobs).both)))) warn('A sound with both the high-pass and the low-pass filter on has only the low-pass here.');
  const chokes = used.filter((t) => rows[t][ROW.CHOKE]), apart = plan.groups.filter((g) => g.some((t) => chokes.includes(t)));
  if (chokes.length > 1 && apart.length > 1) warn('Tracks that choke each other are on different drum tracks here, so they do not cut each other.');
  const { ncs } = project, stored = ncs.scenes.filter((s) => s.flags).length;
  if (stored > 1 && parts.length === 1) warn(`The project has ${stored} scenes, but its scene chain is set to scene ${songParts(project)[0].scene + 1} alone, so only that one is here. To have more, chain them on the Rhythm and save.`, true);
  if (plan.groups.some((g) => g.length > 1)) warn(`This song uses ${used.length} Rhythm tracks and the FM-1 has four drum tracks for samples, so some share: ${plan.groups.map((g, i) => `Drum ${i + 1} plays ${g.length > 1 ? 'tracks' : 'track'} ${g.map((t) => t + 1).join(' and ')}`).join(', ')}.`);
  cache.set(project, { ...made, [own]: plan });
  return plan;
}

// ---- patterns
const UNIT = 6;                          // (a third of a sixteenth's half: every rate's steps are whole numbers of them)
const gcd = (a, b) => (b ? gcd(b, a % b) : a), lcm = (a, b) => a * b / gcd(a, b);
const GRIDS = [[4, TS.X4], [2, TS.X2], [1, TS.X1], [0.5, TS.HALF]];
const loud = (mutes, group) => (group.every((t) => mutes >> t & 1) ? group : group.filter((t) => !(mutes >> t & 1)));

/** the hits of a group of tracks in part of a scene (from, to: sixteenths; without them all of it) as one pattern: { n (steps), grid, scale, cells: [{ at, nudge, hits }], bad } */
function layOut(part, group, from = 0, to = null) {
  const on = loud(part.mutes, group).map((t) => part.runs[t]).filter((r) => r.length && r.hits.length);     // (a muted partner's hits are left out)
  const units = on.map((r) => Math.round(r.length * UNIT)).reduce(lcm, UNIT / 2);
  let size = to === null ? Math.min(units / UNIT, part.len) : to - from;
  size = Math.max(0.5, Math.ceil(size * 2 - 1e-6) / 2);
  const hits = on.flatMap((r) => {
    const out = [];
    for (let m = Math.floor(from / r.length); m * r.length < from + size; m++) for (const h of r.hits) { const at = m * r.length + h.at - from; if (at > -1e-9 && at < size - 1e-9) out.push({ h, at, k: r.k, turn: m }); }
    return out;
  });
  const coarsest = Math.min(4, ...on.map((r) => (Number.isInteger(r.k * 2) ? r.k : r.k >= 2 ? 2 : r.k >= 1 ? 1 : 0.5)));
  let best = null;
  for (const [grid, scale] of GRIDS) {
    const n = size / grid;
    if (grid > coarsest || !Number.isInteger(n) || n > LIMIT.STEPS) continue;
    const f = { grid, scale, n, ...place(hits, grid, n) };
    if (!best || f.bad < best.bad) best = f;
    if (!f.bad) break;
  }
  best ??= { grid: 1, scale: TS.X1, n: LIMIT.STEPS, long: true, ...place(hits.filter((x) => x.at < LIMIT.STEPS), 1, LIMIT.STEPS), bad: 1e3 };
  return { ...best, straight: on.every((r) => r.k >= 2 || r.k * 2 % 1 > 0) };
}

const EVEN_ROLLS = new Set(['0,3', '0,2,4', '0,1,2,3,4,5']);
/** hits on a grid: a step has one time, one hit of each key */
function place(hits, grid, n) {
  const cells = new Map(), late = [], rolls = new Set(), ticks = 24 / grid, stats = { moved: 0, lost: 0 };
  const put = (at, nudge, h) => {
    const c = cells.get(at) ?? { at, nudge, hits: [], roll: 0 };
    if (c.hits.length && (c.nudge !== nudge || c.roll || c.hits.some((x) => x.id === h.id))) return false;
    c.hits.push(h); cells.set(at, c);
    return true;
  };
  for (const { h, at, k, turn } of [...hits].sort((a, b) => a.at % grid - b.at % grid || a.at - b.at)) {
    const pos = Math.round(at * ticks), step = Math.floor((pos + 11) / 24), nudge = pos - step * 24;
    if (!put(mod(step, n), nudge, h)) late.push([mod(step, n), nudge, h, k, turn]);
  }
  for (const [at, nudge, h, k, turn] of late) {
    const c = cells.get(at), key = `${turn} ${h.track} ${h.step}`;      // (a roll with a step to itself, as long as the Rhythm's: the multiply trick)
    if (rolls.has(key)) continue;
    if (Math.abs(k - grid) < 1e-6 && c.hits.length === 1 && c.hits[0].step === h.step && c.hits[0].track === h.track && c.hits[0].id === h.id && EVEN_ROLLS.has(`${h.bits}`)) {
      c.roll = h.bits.length - 1; rolls.add(key);
      const after = cells.get(mod(at + 1, n));             // (the roll's later hits that had got a place)
      if (after && after !== c) { after.hits = after.hits.filter((x) => x.step !== h.step || x.track !== h.track); if (!after.hits.length) cells.delete(after.at); }
      continue;
    }
    if (c.roll || c.hits.some((x) => x.id === h.id)) {
      const next = mod(at + 1, n);
      if (nudge > 0 && put(next, 0, h)) stats.moved++; else stats.lost++;
      continue;
    }
    c.hits.push(h); stats.moved++;
  }
  if (grid === 0.5) for (const c of cells.values()) c.nudge = clamp(2 * c.nudge, -12, 12);      // (the firmware halves it there)
  return { cells: [...cells.values()].sort((a, b) => a.at - b.at), bad: stats.moved + 3 * stats.lost, ...stats };
}

// ---- what convert.js has for a Circuit Tracks project
/** a hit's use of its sample: [from, size (parts of it), seconds of it heard at most (Infinity: to its end)], its end for a reversed one */
const spanOf = (h) => [h.play.from, h.play.size, h.play.reverse ? Infinity : Math.min(h.gap || Infinity, h.hold ?? Infinity) * 2 ** (h.play.semis / 12), h.play.reverse];

/** seconds of a sample the song hears, its length being known; null for all of it */
export function heardOf(row, secs) {
  if (!row.spans) return row.heard;
  const most = Math.max(...row.spans.map(([from, size, heard, reverse]) => (reverse ? secs : from * secs + Math.min(heard, size * secs))));
  return most > secs - 0.01 ? null : most;
}

export function sampleRows(project) {
  const { parts, groups } = planOf(project), use = new Map();
  for (const part of parts) for (const t of groups.flatMap((g) => loud(part.mutes, g))) for (const h of part.runs[t].hits) {
    const { slot } = h.play, r = use.get(slot) ?? { slot, hits: 0, tracks: new Set(), heard: null, sounded: true, inSong: true, spans: [] };
    r.hits++; r.tracks.add(t);
    const s = spanOf(h);
    if (!r.spans.some((x) => x[0] >= s[0] && x[1] >= s[1] && x[2] >= s[2] && x[3] === s[3])) r.spans.push(s);
    use.set(slot, r);
  }
  return [...use.values()];
}

export function fineTunes(projects) {
  const by = new Map();
  for (const p of projects) for (const part of planOf(p).parts) for (const r of part.runs) for (const { play } of r.hits) {
    const m = by.get(play.slot) ?? new Map(), fine = Math.round((play.semis - pyRound(play.semis)) * 100) / 100;
    m.set(fine, (m.get(fine) ?? 0) + 1); by.set(play.slot, m);
  }
  return new Map([...by].map(([slot, m]) => [slot, [...m].sort((a, b) => b[1] - a[1] || Math.abs(a[0]) - Math.abs(b[0]))[0][0]]));
}

/** as convert.js's, and: secs(slot): the sample's length in seconds; stored(slot): the seconds of it the FM-1 has */
export function projectScript(project, { sampleAt, sampleBase, peak = () => 1, fine = () => 0, sampleName = () => '', loop = true, secs = () => 0, stored = secs }) {
  const { ncs } = project, { mix } = ncs, plan = planOf(project), warnings = [...plan.warnings], out = [], label = (g) => (project.own ? TRACKS[plan.tracks[g]] : `Drum ${g + 1}`);
  const warn = (text, strong = false) => { if (!warnings.some((w) => w.text === text)) warnings.push({ text, strong }); };
  const stats = { notesDropped: 0, timingMerged: 0, hitsMerged: 0, hitsEarly: 0, hitsSilent: 0, rollsApprox: 0 };
  const [type, decay, damping] = mix.reverbValues, [time, sync, feedback, width] = mix.delayValues;
  const fx = { fxBypass: mix.fxOff, reverbType: type, reverbDecay: decay, reverbDamping: damping, delayTime: time, delaySync: sync, delayFeedback: feedback, delayWidth: width };
  const reverbOf = (v) => reverbSend({ ...fx, reverbSends: [v] }, 0), delayOf = (v) => (mix.fxOff ? 0 : v);
  out.push('mtclear', `bpm ${tempoOf(ncs)}`, 'mtgroove 0', ...effects(fx, tempoOf(ncs)), ...(project.own ? [1, 2, 3, 4].map((t) => `mtkitat ${t}`) : []));

  // the keys of each drum track
  const keyMaps = plan.groups.map((group, g) => {
    const t = plan.tracks[g] + 1, sounds = new Map(), choke = group.length > 1 && group.every((x) => mix.rows[x][ROW.CHOKE]);
    for (const part of plan.parts) for (const x of loud(part.mutes, group)) for (const h of part.runs[x].hits) {
      const at = sampleAt.get(h.play.slot), id = `${x} ${h.id}`;
      if (at === undefined) continue;                      // (left out: its hits are silent)
      if (!sounds.has(id)) sounds.set(id, { ids: [id], track: x, slot: h.play.slot, hits: 0, loudest: 0, need: 0, key: keyOf(h, x, at, group, choke) });
      const s = sounds.get(id);
      s.hits++; s.loudest = Math.max(s.loudest, h.level); s.need = Math.max(s.need, h.gap || Infinity);
    }
    const keys = [];
    for (const s of sounds.values()) {                     // (alike once in the key's own steps: one key)
      const same = keys.find((k) => JSON.stringify(k.key) === JSON.stringify(s.key));
      if (!same) keys.push(s); else { same.ids.push(...s.ids); same.hits += s.hits; same.loudest = Math.max(same.loudest, s.loudest); same.need = Math.max(same.need, s.need); }
    }
    while (keys.length > LIMIT.KEYS) {                     // the two most alike share a key, as the more played one has it
      let near = null;
      keys.forEach((a, i) => keys.forEach((b, j) => { if (i !== j) { const d = apart(a, b); if (!near || d < near.d) near = { d, a, b }; } }));
      const { a, b, d } = near;
      a.ids.push(...b.ids); a.hits += b.hits; a.loudest = Math.max(a.loudest, b.loudest); a.need = Math.max(a.need, b.need);
      keys.splice(keys.indexOf(b), 1);
      if (d >= 2) warn(d >= 1000 ? `${label(g)} needs more than ${LIMIT.KEYS} different sounds, so some play another sample.` : `${label(g)} needs more than ${LIMIT.KEYS} different sounds, so some that are nearly alike play the same way.`, d >= 100);
    }
    keys.sort((a, b) => group.indexOf(a.track) - group.indexOf(b.track) || b.hits - a.hits);
    const km = new Map();
    keys.forEach(({ ids, key, loudest }, k) => {
      for (const id of ids) km.set(id, { key: k + 1, loudest });
      const set = (p, v) => out.push(`param ${t} ${tpDrum(k, p)} ${v}`);
      set(DP.MODEL, DM_SAMPLE); set(DP.K1, sampleBase + key.at); set(DP.K2, 64 + key.semis);
      if (key.start) set(DP.K3, key.start);
      if (key.reverse) set(DP.K4, 1);
      set(DP.VOLUME, dbVolume(loudest / 100 * DRUM_GAIN * peak(key.at))); set(DP.PAN, key.pan);
      if (key.attack) set(DP.ATTACK, key.attack);
      if (key.hold) set(DP.HOLD, key.hold);
      set(DP.DECAY, key.decay); set(DP.MODE, key.mode);
      if (key.filter[0]) { set(DP.FTYPE, key.filter[0]); set(DP.CUT, key.filter[1]); set(DP.RES, key.filter[2]); }
      if (key.drive) set(DP.DRIVE, key.drive);
      set(DP.SEND1, key.delay); set(DP.SEND2, key.reverb);
    });
    if (keys.length) out.push(`mtname ${t} ${word(`${project.own ? '' : `${group.map((x) => x + 1).join('+')}_`}${sampleName(keys[0].slot) || 'track'}`.replaceAll(' ', '_'))}`);
    return km;
  });
  /** a hit as a kit key has it */
  function keyOf({ play, hold }, x, at, group, choke) {
    const { knobs } = play, rate = 2 ** (play.semis / 12), all = secs(play.slot), have = stored(play.slot) || all, f = filterOf(knobs);
    // the sound's own length where it stops before the sample does
    const part = all && play.from + play.size < 1 - 1 / 256 ? play.size * all / rate : Infinity, len = Math.min(hold ?? Infinity, part), fade = knobs.slope < 48 ? interp(SLOPE_FADE, knobs.slope, true) : null;
    const semis = pyRound(play.semis - fine(play.slot));
    if (Math.abs(semis) > 24) warn('A hit more than two octaves from its sample\'s own pitch plays two octaves from it.');
    const fades = fade !== null && fade < len, attack = knobs.slope > 96 ? envelope(interp(SLOPE_ATTACK, knobs.slope, true)) : 0;
    return { at, semis: clamp(semis, -24, 24), start: play.reverse || !all ? 0 : clamp(pyRound(play.from * all / have * 127), 0, 127), reverse: play.reverse,
      hold: !fades && len < Infinity ? envelope(len) : 0, decay: fades ? envelope(2 * fade) : len < Infinity ? RELEASE : 127, attack, filter: [f.type, f.cut, f.res], drive: driveOf(knobs.distortion),
      pan: clamp(knobs.pan, 0, 127), delay: delayOf(knobs.delay_send), reverb: reverbOf(knobs.reverb_send), mode: PM_CHOKE1 + (choke ? 0 : group.indexOf(x)) };
  }

  // scenes and patterns
  const byTrack = (list) => Array.from({ length: 8 }, (_, t) => list[plan.tracks.indexOf(t)] ?? 0);
  const pats = plan.groups.map(() => []), seen = plan.groups.map(() => new Map()), scenes = [], song = [];
  const pattern = (g, fit) => {
    const cells = fit.cells.map(({ at, nudge, hits, roll }) => {
      const keyed = [];
      for (const h of hits) {
        const k = keyMaps[g].get(`${h.track} ${h.id}`);
        if (!k) stats.hitsSilent++;
        else if (keyed.some((x) => x.key === k.key)) stats.hitsMerged++;
        else keyed.push({ key: k.key, vel: clamp(pyRound(h.vel * h.level / (k.loudest || 1)), 1, 127), cond: h.cond });
      }
      return { at, nudge, roll, hits: keyed };
    }).filter((c) => c.hits.length);
    const id = JSON.stringify([fit.n, fit.scale, fit.straight, cells]);
    if (seen[g].has(id)) return seen[g].get(id);
    stats.hitsMerged += fit.lost; stats.hitsEarly += fit.moved;
    if (pats[g].length >= LIMIT.PATTERNS) { warn(`${label(g)} needs more than ${LIMIT.PATTERNS} different patterns; the extra ones replay pattern ${LIMIT.PATTERNS}.`, true); return LIMIT.PATTERNS - 1; }
    pats[g].push({ ...fit, cells });
    seen[g].set(id, pats[g].length - 1);
    return pats[g].length - 1;
  };
  const scene = (fits, mutes, bars) => {
    if (song.length >= LIMIT.SONG) { warn(`The song is longer than ${LIMIT.SONG} parts, so it is cut there.`, true); return false; }
    const slots = byTrack(fits.map((f, g) => pattern(g, f))), quiet = plan.groups.reduce((m, group, g) => m | (group.every((t) => mutes >> t & 1) ? 1 << plan.tracks[g] : 0), 0);
    let i = scenes.findIndex((s) => `${s.slots} ${s.mutes}` === `${slots} ${quiet}`);
    if (i < 0) {
      if (scenes.length >= LIMIT.SCENES) { warn(`The song needs more than ${LIMIT.SCENES} scenes, so it stops early.`, true); return false; }
      i = scenes.push({ slots, mutes: quiet }) - 1;
    }
    song.push({ scene: i, bars: clamp(bars, 1, 64) });
    return true;
  };
  song: for (const part of plan.parts) {
    const whole = plan.groups.map((g) => layOut(part, g)), sum = (fits) => fits.reduce((n, f) => n + f.bad, 0);
    const blocks = [];                                     // (a long scene four bars at a time: a pattern holds more hits' times when it is short)
    if (sum(whole)) for (let from = 0; from < part.len; from += 64) blocks.push(plan.groups.map((g) => layOut(part, g, from, Math.min(part.len, from + 64))));
    if (blocks.length > 1 && blocks.reduce((n, b) => n + sum(b), 0) < sum(whole)) {
      for (const [i, b] of blocks.entries()) if (!scene(b, part.mutes, Math.ceil(Math.min(64, part.len - i * 64) / 16))) break song;
    } else if (!scene(whole, part.mutes, Math.ceil(part.len / 16))) break;
  }
  const swing = clamp(pyRound((ncs.swing - 50) * 3.3), -99, 99);
  pats.forEach((list, g) => list.forEach(({ n, scale, straight, cells }, i) => {
    const at = `${plan.tracks[g] + 1} ${i + 1}`;
    out.push(`mtpat ${at} ${n} ${scale} 50 ${straight ? 0 : swing}`);
    // a step's velocity is one track's; the other's, where it differs, is its own: the track with more keys that differ goes first, 64 steps at a time
    for (let from = 0; from < n; from += 64) {
      const page = cells.filter((c) => c.at >= from && c.at < from + 64), firsts = [...new Set(page.flatMap((c) => c.hits.map((h) => h.key)))];
      const own = (first) => new Set(page.flatMap((c) => { const base = c.hits.find((h) => h.key === first) ?? c.hits[0]; return c.hits.filter((h) => h.vel !== base.vel).map((h) => h.key); })).size;
      const first = firsts.map((k) => [own(k), k]).sort((a, b) => a[0] - b[0])[0]?.[1];
      for (const c of page) {
        const [head, ...rest] = [...c.hits].sort((a, b) => (b.key === first) - (a.key === first)), s = `${at} ${c.at + 1}`;
        out.push(`mtkit ${s} ${head.key} ${head.vel} ${c.nudge} ${c.roll ? SC_MULTIPLY : 0} ${c.roll}`, ...rest.map((h) => `mtkitadd ${s} ${h.key} ${h.vel}`));
        if (c.hits.every((h) => h.cond === head.cond)) { if (head.cond) out.push(`mtcond ${s} ${head.cond}`); } else for (const h of c.hits) if (h.cond) out.push(`chance ${s} ${h.cond} ${h.key}`);
      }
    }
  }));
  scenes.forEach((s, i) => out.push(`mtscene ${i + 1} ${s.slots.map((p) => p + 1).join(' ')}${s.mutes ? ` ${s.mutes}` : ''}`));
  if (song.length > 1) out.push(`mtsong ${song.length} ${loop ? 1 : 0}`, ...song.map((s, i) => `mtslot ${i + 1} ${s.scene + 1} ${s.bars}`));
  out.push('mtstart 1');
  return { lines: out, warnings, stats, sounds: [], groups: plan.groups, patterns: byTrack(pats.map((p) => p.length)), scenes: scenes.length, song,
    bars: song.reduce((n, s) => n + s.bars, 0), tempo: tempoOf(ncs), word: word(project.name) };
}

/** how far off b is as a plays: a sound the track's next hit cuts anyway may have a's end when that comes no earlier */
function apart(a, b) {
  const x = a.key, open = !b.key.hold && b.key.decay === 127 && x.hold && x.decay === RELEASE && envelope(b.need) <= x.hold + 1, y = open ? { ...b.key, hold: x.hold, decay: x.decay } : b.key;
  return (a.hits < b.hits ? 0.5 : 0) + (x.at !== y.at || x.reverse !== y.reverse ? 1000 : 0) + (a.track !== b.track ? 200 : 0) + 30 * Math.abs(x.semis - y.semis) + Math.abs(x.start - y.start) * 3
    + Math.abs((x.hold || 127) - (y.hold || 127)) / 3 + Math.abs(x.decay - y.decay) / 3 + Math.abs(x.attack - y.attack) / 3 + (x.filter[0] !== y.filter[0] ? 20 : Math.abs(x.filter[1] - y.filter[1]) / 3)
    + Math.abs(x.drive - y.drive) / 4 + Math.abs(x.pan - y.pan) / 6 + Math.abs(x.delay - y.delay) / 10 + Math.abs(x.reverb - y.reverb) / 10;
}
