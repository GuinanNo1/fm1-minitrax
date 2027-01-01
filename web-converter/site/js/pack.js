// SPDX-License-Identifier: MPL-2.0
// Reading a Circuit Tracks or Circuit Rhythm pack for the converter: its projects with notes, and its samples as mono floats.
// The .ncs, Rhythm and zip readers are RosettaGM's (vendor/).
import { readZip } from './vendor/zip.js';
import { parseNCS } from './vendor/ncs.js';
import { patchName } from './patch.js';
import { parseRhythm, rhythmMagic } from './vendor/rhythm.js';

const DEFAULT_DRUMS = 0x1a278;           // 4 bytes: each drum track's sample slot
const PATCH_EMBED = [0x26d14, 0x26e68];  // each synth's own copy of its patch (340 bytes): what it plays

export async function loadPack(buffer, fileName = '') {
  let zip;
  try { zip = readZip(buffer); } catch { throw new Error('This file could not be opened as a pack (it is not a zip).'); }
  const getIndex = zip.get('index.json');
  if (!getIndex) throw new Error('This file has no index.json, so it is not a Novation Components pack.');
  let index;
  try { index = JSON.parse(new TextDecoder().decode(await getIndex())); } catch { throw new Error("The pack's index.json could not be read."); }
  const rhythm = index.product === 'circuit-rhythm' || (!index.product && /rhythm/i.test(fileName));
  if (index.product && !rhythm && index.product !== 'circuit-tracks') throw new Error(`This pack is for "${index.product}", not the Circuit Tracks or the Circuit Rhythm.`);
  const projects = [], errors = [];
  for (const [slot, p] of (index.projects ?? []).entries()) {
    const get = p?.url ? zip.get(p.url) : null;
    if (!get) continue;
    const raw = await get(), d = new Uint8Array(raw);
    if (rhythmMagic(raw) !== (rhythm ? 'RUSE' : 'USER')) continue;   // Components' blank slot
    let ncs;
    try { ncs = rhythm ? readRhythm(raw) : parseNCS(raw); } catch (e) { errors.push({ slot, message: e.message }); continue; }
    if (!hasNotes(ncs)) continue;
    const name = (p.name || ncs.name || `Project ${slot + 1}`).trim();
    projects.push(rhythm ? { slot, ncs, name, rhythm, defaultSamples: ncs.defaultSamples } : {
      slot, ncs, name,
      patches: PATCH_EMBED.map((o) => d.slice(o, o + 340)),
      defaultDrums: [...d.subarray(DEFAULT_DRUMS, DEFAULT_DRUMS + 4)],
    });
  }
  // the pack's own synth patches (Circuit Tracks): { slot, name, data: 340 bytes }
  const patches = [];
  for (const [slot, p] of (rhythm ? [] : index.patches ?? []).entries()) {
    const get = p?.url ? zip.get(p.url) : null;
    if (!get) continue;
    const d = new Uint8Array(await get()), at = d.indexOf(0xf0) + 9;      // (a SysEx message: 9 bytes, the patch, the end)
    if (at >= 9 && d.length >= at + 341) patches.push({ slot, data: d.slice(at, at + 340), name: patchName(d.subarray(at, at + 340)) });
  }
  const names = (index.samples ?? []).map((s) => s?.name ?? '');
  const cache = new Map();
  async function sample(slot) {          // { name, wav: the file, rate, frames } or null (an empty slot)
    if (!cache.has(slot)) {
      const e = index.samples?.[slot], get = e?.url ? zip.get(e.url) : null, wav = get ? await get() : null;
      cache.set(slot, wav ? { slot, name: names[slot] || `sample ${slot + 1}`, wav: new Uint8Array(wav), ...readWav(wav) } : null);
    }
    return cache.get(slot);
  }
  const sampleSizes = (index.samples ?? []).reduce((n, s) => n + (s?.url && zip.sizes.get(s.url) || 0), 0);
  return { name: index.name || fileName.replace(/\.[^.]+$/, ''), rhythm, projects, patches, errors, sampleNames: names, sample, sampleSizes, bytes: buffer.byteLength };
}

const SLICES = 0x28ce4 + 438;            // 8 tracks x 16 slices: start and length (less one), of 16384
/** a Rhythm project, with its tracks' slices */
function readRhythm(raw) {
  const ncs = parseRhythm(raw), v = new DataView(raw);
  ncs.mix.slices = ncs.mix.rows.map((_, t) => Array.from({ length: 16 }, (_, k) => [0, 2].map((o) => v.getUint16(SLICES + (t * 16 + k) * 4 + o, true))));
  return ncs;
}

function hasNotes(ncs) {
  return ncs.patterns.some((pats) => pats.some((p) => p.steps.some((s) => (p.kind === 'drum' ? s.active : s.mask))));
}

export function readWav(buf) {
  const v = new DataView(buf), tag = (o) => String.fromCharCode(v.getUint8(o), v.getUint8(o + 1), v.getUint8(o + 2), v.getUint8(o + 3));
  if (buf.byteLength < 12 || tag(0) !== 'RIFF' || tag(8) !== 'WAVE') throw new Error('not a WAV');
  let o = 12, fmt = null;
  while (o + 8 <= buf.byteLength) {
    const id = tag(o), n = v.getUint32(o + 4, true);
    if (id === 'fmt ') fmt = { ch: v.getUint16(o + 10, true), rate: v.getUint32(o + 12, true), bits: v.getUint16(o + 22, true) };
    if (id === 'data' && fmt) {
      const at = o + 8, by = fmt.bits >> 3, count = Math.floor(Math.min(n, buf.byteLength - at) / (by * fmt.ch));
      const frames = new Float32Array(count);
      const one = by === 2 ? (p) => v.getInt16(p, true) / 32768 : by === 3
        ? (p) => ((v.getInt8(p + 2) << 16) | v.getUint16(p, true)) / 8388608 : by === 1 ? (p) => (v.getUint8(p) - 128) / 128 : null;
      if (!one) throw new Error(`${fmt.bits}-bit WAV`);
      for (let i = 0; i < count; i++) {
        let s = 0;
        for (let c = 0; c < fmt.ch; c++) s += one(at + (i * fmt.ch + c) * by);
        frames[i] = s / fmt.ch;
      }
      return { rate: fmt.rate, frames };
    }
    o += 8 + n + (n & 1);
  }
  throw new Error('a WAV with no audio');
}

export function writeWav(frames, rate) {   // 16-bit mono
  const b = new ArrayBuffer(44 + frames.length * 2), v = new DataView(b);
  const s = (o, t) => { for (let i = 0; i < t.length; i++) v.setUint8(o + i, t.charCodeAt(i)); };
  s(0, 'RIFF'); v.setUint32(4, 36 + frames.length * 2, true); s(8, 'WAVEfmt '); v.setUint32(16, 16, true);
  v.setUint16(20, 1, true); v.setUint16(22, 1, true); v.setUint32(24, rate, true); v.setUint32(28, rate * 2, true);
  v.setUint16(32, 2, true); v.setUint16(34, 16, true); s(36, 'data'); v.setUint32(40, frames.length * 2, true);
  for (let i = 0; i < frames.length; i++) v.setInt16(44 + i * 2, Math.max(-32768, Math.min(32767, Math.round(frames[i] * 32768))), true);
  return new Uint8Array(b);
}
