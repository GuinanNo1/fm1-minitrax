// SPDX-License-Identifier: MPL-2.0
// The conversions, off the page's thread. In: { id, do: 'open' | 'list' | 'sample' | 'convert', ... }; out: { id, ok } or { id, error }.
import { loadPack } from './pack.js';
import { songParts } from './convert.js';
import { songSamples, convertSong, bankBytes, cardBytes, whole } from './job.js';

let wasm, pack;
const acts = {
  async open({ buffer, name }) {
    pack = await loadPack(buffer, name);
    return { name: pack.name, errors: pack.errors, bytes: pack.bytes, sampleSizes: pack.sampleSizes,
      projects: pack.projects.map((p) => ({ slot: p.slot, name: p.name, tempo: p.ncs.tempo, parts: songParts(p).length })) };
  },
  async list({ project, trim }) {
    const rows = await songSamples(pack, pack.projects[project], { trim });
    return rows.map(({ all, wav, ...r }) => ({ ...r, tracks: [...r.tracks].sort(), frames: all?.length ?? 0,
      whole: all ? whole(r.length) : false, size: all ? cardBytes(r.length) : 0, bank: all ? bankBytes(r.length, r.rate) : 0 }));
  },
  async sample({ slot }) {
    const s = await pack.sample(slot);
    return s && { rate: s.rate, frames: s.frames.slice() };
  },
  convert: ({ project, choice, trim, slot }) => convertSong(pack, pack.projects[project], wasm, { choice, trim, slot }),
};
onmessage = async ({ data: m }) => {
  if (m.wasm) { wasm = m.wasm; return; }
  try { postMessage({ id: m.id, ok: await acts[m.do](m) }); } catch (e) { postMessage({ id: m.id, error: e.message }); }
};
