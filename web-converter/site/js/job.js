// SPDX-License-Identifier: MPL-2.0
// One song from a pack to the files a card needs: the samples it plays, packed, then the firmware itself (firmware.js)
// writes the project. Runs in a worker (worker.js), or in node for the tests.
import { usedSamples, projectScript, heardOf } from './song.js';
import { writeWav } from './pack.js';
import { packCsp } from './vendor/csp.js';
import { Firmware } from './firmware.js';
import { LIMIT } from './consts.js';

export const CARD_DIR = '/FM1/FM-1_43';     // (a placeholder in the firmware too: tools/card_conf.py)
// The FM-1 keeps the start of every sample in its own memory (base/lib/cards/cstore.c, app/lcard.c lcard_open), in
// sectors of 4 KB: a sample up to 48 KB whole while there is room, of the others the first 30 ms. ROOM: the two flash
// windows every build has (27 + 23 sectors); what is left after the code comes on top, and changes from build to build.
const SECTOR = 4096, ROOM = 50, WHOLE = 48 * 1024, HEAD = 576;
// Beside a project: a computer has just put it there, so the FM-1 opens it over its own copy of that slot, once, and
// deletes the file (app/lproj.c lp_newer). Written after the projects
export const marker = (slot) => ({ path: `${CARD_DIR}/PROJ/NEW${slot}`, data: new TextEncoder().encode('NEW\n') });
export const isMarker = (f) => f.path.startsWith(`${CARD_DIR}/PROJ/NEW`);
const SAMPLE_BASE = 17;                  // the firmware's number for a project's first sample (after its factory rows)

const packed = (frames) => Math.ceil(frames / 896) * 512;         // (mono, 4 bits a sample: base/lib/cards CS_DD4)
export const cardBytes = (frames) => packed(frames) + 512;         // (its file: a sector of header)
export const whole = (frames) => packed(frames) <= WHOLE;
const sectors = (frames) => Math.ceil((HEAD + packed(frames)) / SECTOR);

/** the FM-1's own memory with these samples in: { sectors, streamed: how many play on from the card } */
export function starts(list) {
  const short = list.filter((s) => whole(s.length)).map((s) => sectors(s.length)).sort((a, b) => a - b);
  const least = (s) => sectors(Math.min(s.length, Math.floor(s.rate * 0.03)));
  let used = list.reduce((n, s) => n + least(s), 0), kept = 0;
  for (const n of short) if (used + n - 1 <= ROOM) { used += n - 1; kept++; }
  return { sectors: used, streamed: list.length - kept };
}

/** a name for the card and for the host's commands: letters, digits, - and _ (as tools/ct2mtx/ct2card.py's) */
const safe = (s, n = 24) => s.trim().replace(/[^A-Za-z0-9_-]/gu, '_').slice(0, n).replace(/^_+|_+$/g, '') || 'x';
/** a project's name as projsave takes it: the FM-1 shows 11 characters, '_' as a space */
export const savedName = (s) => safe(s, 11);

/** what is to go on the card for each sample the song plays. choice: slot -> false (left out); trim: cut after the
 *  longest the song lets it sound (with a 5 ms fade) */
export async function songSamples(pack, project, { choice = {}, trim = false } = {}) {
  const used = usedSamples(project).filter((u) => u.inSong), rows = [];
  for (const u of used) {
    let s = null, error = '';
    try { s = await pack.sample(u.slot); } catch (e) { error = e.message; }
    if (!s) { rows.push({ ...u, name: `sample ${u.slot + 1}`, missing: true, error, on: false }); continue; }
    const heard = heardOf(u, s.frames.length / s.rate), cut = trim && heard !== null && heard > 0 ? Math.min(s.frames.length, Math.ceil((heard + 0.005) * s.rate)) : s.frames.length;
    rows.push({ ...u, heard, name: s.name, rate: s.rate, wav: s.wav, all: s.frames, length: cut, on: choice[u.slot] !== false });
  }
  return rows;
}

function cutTo(frames, n, rate) {
  const out = frames.slice(0, n), fade = Math.min(n, Math.round(rate * 0.005));
  for (let i = 0; i < fade; i++) out[n - 1 - i] *= i / fade;
  return out;
}

/** a WAV as the FM-1's own packed file, so that a long one plays at the song's first opening (the FM-1 packs a WAV
 *  itself, minutes for a song of long loops); null for one the packer can't read */
const packs = new WeakMap();
function pack4(wav) {
  if (!packs.has(wav)) packs.set(wav, packCsp(wav));
  return packs.get(wav);
}

/** converts a song. -> { files: [{ path, data }] for the card, report } */
export async function convertSong(pack, project, wasm, { choice, trim, slot = 1, loop, midi, name } = {}) {
  const rows = await songSamples(pack, project, { choice, trim });
  const on = rows.filter((r) => r.on), list = on.slice(0, LIMIT.SAMPLES), over = on.slice(LIMIT.SAMPLES);   // (over: the least played)
  const folder = safe(pack.name), at = new Map(list.map((s, i) => [s.slot, i]));
  const samples = list.map((s) => {
    const cut = s.length < s.all.length, mark = cut ? `_${Math.round(s.length / s.rate * 1000)}ms` : '';
    const wav = cut ? writeWav(cutTo(s.all, s.length, s.rate), s.rate) : s.wav, small = pack4(wav);
    return { path: `/samples/${folder}/${String(s.slot + 1).padStart(2, '0')}_${safe(s.name)}${mark}.${small ? 'csp' : 'wav'}`, data: small ?? wav };
  });
  const bytes = samples.reduce((n, f) => n + f.data.length, 0), memory = starts(list);
  const fw = await Firmware.start(wasm, { cardMB: Math.max(64, Math.ceil(bytes / 1048576) + 32), files: samples });
  fw.run('wait 500');
  const secs = (n, of) => { const s = rows.find((x) => x.slot === n); return s?.all ? of(s) / s.rate : 0; };
  const script = projectScript(project, { sampleAt: at, sampleBase: SAMPLE_BASE, sampleName: (n) => pack.sampleNames[n] ?? '', loop, midi,
    secs: (n) => secs(n, (s) => s.all.length), stored: (n) => secs(n, (s) => s.length) });
  const [clear, ...lines] = script.lines;
  for (const l of [clear, ...samples.map((f, i) => `cardname ${i + 1} ${f.path}`), ...lines.filter((l) => !l.startsWith('mtrecall'))]) fw.run(l);
  const said = fw.run(`projsave ${slot} ${savedName(name ?? project.name)}`);
  fw.run('wait 1500');
  const mine = new RegExp(`^${CARD_DIR}/(PROJ/S${slot}K[^/]*|TAB/PROJ${slot})$`, 'i');
  const files = [...fw.files('/FM1').filter((f) => mine.test(f.path)), ...samples, marker(slot)];
  const song = files.filter((f) => f.path.startsWith(`${CARD_DIR}/PROJ/S`));
  if (!song.length) throw new Error(`The firmware did not save the project (${said || 'it gave no reason'}).`);
  return { files, report: {
    said, projectBytes: song.reduce((n, f) => n + f.data.length, 0), share: +(/(\d+) ?%/.exec(said)?.[1] ?? NaN),
    sampleBytes: bytes, samples: samples.length, startSectors: memory.sectors, startRoom: ROOM, streamed: memory.streamed,
    over: over.map((s) => s.name), missing: rows.filter((r) => r.missing && r.hits).map((r) => r.name),
    warnings: script.warnings, stats: script.stats, sounds: script.sounds, scenes: script.scenes, bars: script.bars,
    parts: script.song.length, tempo: script.tempo, patterns: script.patterns,
  } };
}
