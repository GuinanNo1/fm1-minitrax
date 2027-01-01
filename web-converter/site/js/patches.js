// SPDX-License-Identifier: MPL-2.0
// The pack's synth patches for the all-Trax firmware: which go along, in what order of need (Ian, 2027-01-01: projects and
// samples first, then the patches the projects use, then the rest, as many as fit), and what MIDI 1 and 2 play.
import { patchParams, patchName } from './patch.js';

const same = (d) => patchParams(d).map(([, v]) => v).join();      // (the sound, as the firmware keeps it)
const word = (s) => s.toLowerCase().replace(/[^a-z0-9 -]/g, ' ').trim().replaceAll(' ', '_').slice(0, 11) || 'patch';

/** a patch as projectScript's midi takes it */
export const asMidi = (x) => ({ name: x.name, params: patchParams(x.data), data: x.data });

/** what MIDI 1 or 2 of a project plays when nothing else is picked: the pack's first bass for a low part, its first keys,
 *  poly, pad or classic sound for the rest (the categories are the patches' own, byte 16); null: none there */
export function patchFor(pack, project, t) {
  const notes = project.ncs.patterns[t].flatMap((p) => p.steps.flatMap((s) => s.notes.filter((_, k) => s.mask >> k & 1).map((n) => n.note)));
  if (!notes.length || !pack.patches.length) return null;
  const low = notes.reduce((a, b) => a + b, 0) / notes.length - 12 < 52;
  for (const c of low ? [2] : [6, 10, 9, 4]) { const x = pack.patches.find((p) => p.data[16] === c); if (x) return x; }
  return pack.patches[0];
}

/** the patches in the order they are wanted, each sound once: { number (1..128 in the Tracks pack, 0 a project's own), name, data, used }.
 *  off: pack slots to leave out (a used one goes along all the same: the project plays it) */
export function wanted(pack, projects, midi = [], off = []) {
  const bySound = new Map(), out = new Map();
  for (const p of pack.patches) if (!bySound.has(same(p.data))) bySound.set(same(p.data), p);
  const add = (data, used) => {
    const k = same(data), p = bySound.get(k);
    if (!out.has(k)) out.set(k, { number: p ? p.slot + 1 : 0, name: p?.name ?? patchName(data), data, used });
  };
  for (const p of projects) for (const d of p.patches ?? []) add(d, true);
  for (const m of midi) if (m?.data) add(m.data, true);
  for (const p of pack.patches) if (!off.includes(p.slot)) add(p.data, false);
  return [...out.values()];
}
export const patchLine = (x) => `mtpatch ${x.number} ${word(x.name)} ${[...x.data].map((v) => v.toString(16).padStart(2, '0')).join('')}`;
