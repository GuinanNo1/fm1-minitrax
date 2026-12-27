// SPDX-License-Identifier: MPL-2.0
// The conversions, off the page's thread. In: { id, do: 'open' | 'list' | 'sample' | 'convert', ... }; out: { id, ok } or { id, error }.
import { loadPack } from './pack.js';
import { songParts } from './convert.js';
import { projectScript } from './song.js';
import { songSamples, convertSong, cardBytes, whole } from './job.js';
import { KINDS, kindOf } from './kinds.js';
import { GM } from './vendor/gm.js';

let wasm, pack, base = null;                // (wasm: { sd, eight, three }; base: the FM-1's backup a song goes into)
// the sounds picked for MIDI 1 and 2: General MIDI numbers from 1, 0 the plain one
const midi = (picks) => [0, 1].map((t) => (picks?.[t] ? { name: GM[picks[t] - 1][0], params: GM[picks[t] - 1][1] } : null));
const hasNotes = (p, t) => p.ncs.patterns[t].some((x) => x.steps.some((s) => s.mask));
// how long a song is once converted (its samples don't matter for that), null when it can't be told
const barsOf = (p) => { try { return projectScript(p, { sampleAt: new Map(), sampleBase: 0 }).bars; } catch { return null; } };
// a Rhythm pack's projects on a track each (own), or on four shared drum tracks
const each = (own) => { for (const p of pack.projects) p.own = !!(pack.rhythm && own); };
const acts = {
  async open({ buffer, name }) {
    pack = await loadPack(buffer, name);
    return { name: pack.name, rhythm: pack.rhythm, errors: pack.errors, bytes: pack.bytes, sampleSizes: pack.sampleSizes,
      projects: pack.projects.map((p) => ({ slot: p.slot, name: p.name, tempo: p.ncs.tempo, parts: songParts(p).length, bars: barsOf(p), midi: [2, 3].map((t) => !p.rhythm && hasNotes(p, t)) })) };
  },
  async list({ project, trim }) {
    const rows = await songSamples(pack, pack.projects[project], { trim });
    return rows.map(({ all, wav, spans, ...r }) => ({ ...r, tracks: [...r.tracks].sort(), frames: all?.length ?? 0,
      whole: all ? whole(r.length) : false, size: all ? cardBytes(r.length) : 0 }));
  },
  async sample({ slot }) {
    const s = await pack.sample(slot);
    return s && { rate: s.rate, frames: s.frames.slice() };
  },
  convert: ({ project, choice, trim, slot, loop, picks, name }) => each(false) ?? convertSong(pack, pack.projects[project], wasm.sd, { choice, trim, slot, loop, midi: midi(picks), name }),
  async standard({ kind, songs, keep, own, ...options }) {
    each(own);
    if (pack.rhythm && kind === 'three') throw new Error('Rhythm songs need the standard version for 8 songs (or the SD version). Update the FM-1, then pick that version in step 1.');
    const r = await KINDS[kind].convertStandard(pack, songs.map(({ project, slot, picks, name }) => ({ project: pack.projects[project], slot, midi: midi(picks), name })), wasm[kind], { ...options, base: keep ? base : null });
    return { ...r, kind, windows: KINDS[kind].windows, rows: r.rows.map((x) => ({ ...x, tracks: [...x.tracks].sort() })) };
  },
  needs: ({ project, own, ...options }) => each(own) ?? KINDS.eight.songNeeds(pack, pack.projects[project], options),
  compare: ({ kind, ...x }) => KINDS[kind].compare(pack, x),
  fit({ kind, songs, keep, own, ...options }) {
    each(own);
    return KINDS[kind].fit(pack, songs.map((s) => pack.projects[s.project]), songs.map((s) => s.slot), wasm[kind], keep ? base : null, options);
  },
  /** a saved .mtx file, to play and send as it is */
  async saved({ buffer }) {
    const mtx = new Uint8Array(buffer), kind = kindOf(mtx), k = KINDS[kind], { projects, samples, bytes, own } = await k.readBase(mtx, wasm[kind]), { backup, bank } = k.readMtx(mtx);
    return { kind, windows: k.windows, mtx, backup, bank, projects, samples, bytes, own };
  },
  async base({ kind, buffer }) {
    base = null;
    if (!buffer) return null;
    const r = await KINDS[kind].readBase(new Uint8Array(buffer), wasm[kind]);
    base = r.base;
    return { projects: r.projects, samples: r.samples, bytes: r.bytes };
  },
};
onmessage = async ({ data: m }) => {
  if (m.wasm) { wasm = m.wasm; return; }
  try { postMessage({ id: m.id, ok: await acts[m.do](m) }); } catch (e) { postMessage({ id: m.id, error: e.message }); }
};
