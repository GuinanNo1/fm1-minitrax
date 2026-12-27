// SPDX-License-Identifier: MPL-2.0
// The conversions, off the page's thread. In: { id, do: 'open' | 'list' | 'sample' | 'convert', ... }; out: { id, ok } or { id, error }.
import { loadPack } from './pack.js';
import { songParts } from './convert.js';
import { songSamples, convertSong, cardBytes, whole } from './job.js';
import { convertStandard, songNeeds, readBase, readMtx } from './standard.js';
import { GM } from './vendor/gm.js';

let wasm, pack, base = null;                // (wasm: { sd, standard }; base: the FM-1's backup a song goes into)
// the sounds picked for MIDI 1 and 2: General MIDI numbers from 1, 0 the plain one
const midi = (picks) => [0, 1].map((t) => (picks?.[t] ? { name: GM[picks[t] - 1][0], params: GM[picks[t] - 1][1] } : null));
const hasNotes = (p, t) => p.ncs.patterns[t].some((x) => x.steps.some((s) => s.mask));
const acts = {
  async open({ buffer, name }) {
    pack = await loadPack(buffer, name);
    return { name: pack.name, errors: pack.errors, bytes: pack.bytes, sampleSizes: pack.sampleSizes,
      projects: pack.projects.map((p) => ({ slot: p.slot, name: p.name, tempo: p.ncs.tempo, parts: songParts(p).length, midi: [2, 3].map((t) => hasNotes(p, t)) })) };
  },
  async list({ project, trim }) {
    const rows = await songSamples(pack, pack.projects[project], { trim });
    return rows.map(({ all, wav, ...r }) => ({ ...r, tracks: [...r.tracks].sort(), frames: all?.length ?? 0,
      whole: all ? whole(r.length) : false, size: all ? cardBytes(r.length) : 0 }));
  },
  async sample({ slot }) {
    const s = await pack.sample(slot);
    return s && { rate: s.rate, frames: s.frames.slice() };
  },
  convert: ({ project, choice, trim, slot, loop, picks }) => convertSong(pack, pack.projects[project], wasm.sd, { choice, trim, slot, loop, midi: midi(picks) }),
  async standard({ songs, keep, ...options }) {
    const r = await convertStandard(pack, songs.map(({ project, slot, picks }) => ({ project: pack.projects[project], slot, midi: midi(picks) })), wasm.standard, { ...options, base: keep ? base : null });
    return { ...r, rows: r.rows.map((x) => ({ ...x, tracks: [...x.tracks].sort() })) };
  },
  needs: ({ project, ...options }) => songNeeds(pack, pack.projects[project], options),
  /** a saved .mtx file, to play and send as it is */
  async saved({ buffer }) {
    const mtx = new Uint8Array(buffer), { projects, samples, bytes } = await readBase(mtx, wasm.standard), { backup, bank } = readMtx(mtx);
    return { mtx, backup, bank, projects, samples, bytes };
  },
  async base({ buffer }) {
    base = null;
    if (!buffer) return null;
    const r = await readBase(new Uint8Array(buffer), wasm.standard);
    base = r.base;
    return { projects: r.projects, samples: r.samples, bytes: r.bytes };
  },
};
onmessage = async ({ data: m }) => {
  if (m.wasm) { wasm = m.wasm; return; }
  try { postMessage({ id: m.id, ok: await acts[m.do](m) }); } catch (e) { postMessage({ id: m.id, error: e.message }); }
};
