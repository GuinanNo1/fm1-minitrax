// SPDX-License-Identifier: MPL-2.0
// The conversions, off the page's thread. In: { id, do: 'open' | 'list' | 'sample' | 'convert', ... }; out: { id, ok } or { id, error }.
import { loadPack } from './pack.js';
import { songParts, storedScenes, unchained } from './convert.js';
import { projectScript } from './song.js';
import { songSamples, convertSong, cardBytes, whole } from './job.js';
import * as mtx from './standard.js';
import { GM } from './vendor/gm.js';
import { asMidi, patchFor } from './patches.js';

let wasm, pack, base = null;                // (wasm: { sd, standard }; base: the FM-1's backup a song goes into)
// the sounds picked for MIDI 1 and 2: 1000 + a slot of the pack's patches, General MIDI numbers from 1, -1 the plain one; 0 the patch that suits the part
const midi = (picks, p) => [0, 1].map((t) => {
  const k = picks?.[t] ?? 0, x = k >= 1000 ? pack.patches.find((y) => y.slot === k - 1000) : k || p.rhythm ? null : patchFor(pack, p, 2 + t);
  return x ? asMidi(x) : k > 0 && k < 1000 ? { name: GM[k - 1][0], params: GM[k - 1][1] } : null;
});
const hasNotes = (p, t) => p.ncs.patterns[t].some((x) => x.steps.some((s) => s.mask));
// how long a song is once converted (its samples don't matter for that), null when it can't be told
const barsOf = (p) => { try { return projectScript(p, { sampleAt: new Map(), sampleBase: 0 }).bars; } catch { return null; } };
// a Rhythm pack's projects on a track each (own), or on four shared drum tracks
const each = (own) => { for (const p of pack.projects) p.own = !!(pack.rhythm && own); };
// what the page's list says of a project; alone: it has several scenes and no chain, so PLAY repeats that one
const factsOf = (p) => ({ slot: p.slot, name: p.name, tempo: p.ncs.tempo, parts: songParts(p).length, scenes: storedScenes(p.ncs).length || 1, bars: barsOf(p), alone: unchained(p), midi: [2, 3].map((t) => !p.rhythm && hasNotes(p, t)), suits: [2, 3].map((t) => (p.rhythm ? null : patchFor(pack, p, t)?.name ?? null)) });
const acts = {
  async open({ buffer, name }) {
    pack = await loadPack(buffer, name);
    return { name: pack.name, rhythm: pack.rhythm, errors: pack.errors, bytes: pack.bytes, sampleSizes: pack.sampleSizes,
      projects: pack.projects.map(factsOf), patches: pack.patches.map(({ slot, name }) => ({ slot, name })) };
  },
  /** PLAY goes through all of a project's scenes, left to right (on), or its own scene chain. (A new object: what was worked out for the other is kept by project) */
  chain: ({ project, on }) => factsOf(pack.projects[project] = { ...pack.projects[project], chained: on }),
  /** scenes outside the scene chains left out (on), for a smaller pack, or every scene */
  chainOnly: ({ on }) => (pack.projects = pack.projects.map((p) => ({ ...p, chainOnly: on }))).map(factsOf),
  async list({ project, trim }) {
    const rows = await songSamples(pack, pack.projects[project], { trim });
    return rows.map(({ all, wav, spans, ...r }) => ({ ...r, tracks: [...r.tracks].sort(), frames: all?.length ?? 0,
      whole: all ? whole(r.length) : false, size: all ? cardBytes(r.length) : 0 }));
  },
  async sample({ slot }) {
    const s = await pack.sample(slot);
    return s && { rate: s.rate, frames: s.frames.slice() };
  },
  convert: ({ project, choice, trim, slot, loop, picks, name }) => each(false) ?? convertSong(pack, pack.projects[project], wasm.sd, { choice, trim, slot, loop, midi: midi(picks, pack.projects[project]), name }),
  async standard({ songs, keep, own, ...options }) {
    each(own);
    const r = await mtx.convertStandard(pack, songs.map(({ project, slot, picks, name }) => ({ project: pack.projects[project], slot, midi: midi(picks, pack.projects[project]), name })), wasm.standard, { ...options, base: keep ? base : null });
    return { ...r, windows: mtx.windows, rows: r.rows.map((x) => ({ ...x, tracks: [...x.tracks].sort() })) };
  },
  needs: ({ project, own, ...options }) => each(own) ?? mtx.songNeeds(pack, pack.projects[project], options),
  compare: (x) => mtx.compare(pack, x),
  fit({ songs, keep, own, ...options }) {
    each(own);
    return mtx.fit(pack, songs.map((s) => pack.projects[s.project]), songs.map((s) => s.slot), wasm.standard, keep ? base : null, options);
  },
  /** a saved .mtx file, to play and send as it is */
  async saved({ buffer }) {
    const file = new Uint8Array(buffer), { projects, samples, bytes, own } = await mtx.readBase(file, wasm.standard), { backup, bank, windows } = mtx.readMtx(file);
    return { mtx: file, backup, bank, windows, projects, samples, bytes, own };
  },
  async base({ buffer }) {
    base = null;
    if (!buffer) return null;
    const r = await mtx.readBase(new Uint8Array(buffer), wasm.standard);
    base = r.base;
    return { projects: r.projects, samples: r.samples, bytes: r.bytes };
  },
};
onmessage = async ({ data: m }) => {
  if (m.wasm) { wasm = m.wasm; return; }
  try { postMessage({ id: m.id, ok: await acts[m.do](m) }); } catch (e) { postMessage({ id: m.id, error: e.message }); }
};
