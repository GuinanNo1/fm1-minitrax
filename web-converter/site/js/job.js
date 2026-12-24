// SPDX-License-Identifier: MPL-2.0
// One song from a pack to the files a card needs: the samples it plays as WAVs, then the firmware itself (firmware.js)
// writes the project. Runs in a worker (worker.js), or in node for the tests.
import { usedSamples, projectScript } from './convert.js';
import { writeWav } from './pack.js';
import { Firmware } from './firmware.js';
import { LIMIT } from './consts.js';

export const CARD_DIR = '/FM1/FM-1_43';
export const SECTOR = 4096;
// The FM-1 keeps the start of every sample in its own memory (base/lib/cards/cstore.c): a sample up to 48 KB whole,
// of a longer one the first 30 ms. FIXED: the two flash windows every build has (27 + 23 sectors); what is left after
// the code comes on top, and changes from build to build, so a plan does not count on it.
const FIXED = 50, WHOLE = 48 * 1024, HEAD = 576;
const SAMPLE_BASE = 17;                  // the firmware's number for a project's first sample (after its factory rows)

export const whole = (frames) => frames * 2 <= WHOLE;
export const sectors = (frames, rate) => Math.ceil((HEAD + 2 * (whole(frames) ? frames : Math.min(frames, Math.floor(rate * 0.03)))) / SECTOR);

/** the built-in-memory version's bytes for a sample: 22,050 Hz, 4 bits, in blocks of 128 */
export function bankBytes(frames, rate) {
  const n = Math.round(frames * 22050 / rate);
  return Math.ceil(n / 128) * 4 + Math.floor((Math.floor((n + 1) / 2) + 3) / 4) * 4;
}

/** the order the samples load in, so that each finds room. The firmware loads them in order and takes a short one
 *  whole while there is room, holding nothing back for the rest: so the long ones go first, and when the short ones
 *  are too many the longest of them play from the card too (stream: made longer than 48 KB with silence). */
export function plan(list) {
  const long = list.filter((s) => !whole(s.frames.length)), short = list.filter((s) => whole(s.frames.length));
  short.sort((a, b) => a.frames.length - b.frames.length);
  const cost = () => list.length - short.length + short.reduce((n, s) => n + sectors(s.frames.length, s.rate), 0);
  const stream = [];
  while (short.length && cost() > FIXED) stream.push(short.pop());
  return { order: [...stream, ...long, ...short.reverse()], stream: new Set(stream), sectors: cost() };
}

const clean = (s, n) => s.normalize('NFKD').replace(/[^\x20-\x7e]/g, '').replace(/[\\/:*?"<>|]/g, ' ').replace(/\s+/g, ' ').replace(/[. ]+$/, '').trim().slice(0, n);

/** what is to go on the card for each sample the song plays. choice: slot -> false (left out); trim: cut after the
 *  longest the song lets it sound (with a 5 ms fade) */
export async function songSamples(pack, project, { choice = {}, trim = false } = {}) {
  const used = usedSamples(project).filter((u) => u.inSong), rows = [];
  for (const u of used) {
    let s = null, error = '';
    try { s = await pack.sample(u.slot); } catch (e) { error = e.message; }
    if (!s) { rows.push({ ...u, name: `sample ${u.slot + 1}`, missing: true, error, on: false }); continue; }
    const cut = trim && u.heard !== null && u.heard > 0 ? Math.min(s.frames.length, Math.ceil((u.heard + 0.005) * s.rate)) : s.frames.length;
    rows.push({ ...u, name: s.name, rate: s.rate, all: s.frames, length: cut, on: choice[u.slot] !== false });
  }
  return rows;
}

function cutTo(frames, n, rate) {
  if (n >= frames.length) return frames;
  const out = frames.slice(0, n), fade = Math.min(n, Math.round(rate * 0.005));
  for (let i = 0; i < fade; i++) out[n - 1 - i] *= i / fade;
  return out;
}

/** converts a song. -> { files: [{ path, data }] for the card, report } */
export async function convertSong(pack, project, wasm, { choice, trim, slot = 1 } = {}) {
  const rows = await songSamples(pack, project, { choice, trim });
  let list = rows.filter((r) => r.on).map((r) => ({ ...r, frames: cutTo(r.all, r.length, r.rate) }));
  const over = list.slice(LIMIT.SAMPLES);            // (the least played)
  list = list.slice(0, LIMIT.SAMPLES);
  const p = plan(list), folder = clean(pack.name, 40) || 'Circuit pack', at = new Map(), samples = [];
  for (const s of p.order) {
    let { frames } = s;
    let mark = s.length < s.all.length ? ` ${Math.round(s.length / s.rate * 1000)}ms` : '';
    if (p.stream.has(s)) {
      const long = new Float32Array(WHOLE / 2 + 1);
      long.set(frames); frames = long; mark += ' s';
    }
    at.set(s.slot, samples.length);
    samples.push({ path: `/samples/${folder}/${String(s.slot + 1).padStart(2, '0')} ${clean(s.name.replace(/\.wav$/i, ''), 40)}${mark}.wav`, data: writeWav(frames, s.rate) });
  }
  const bytes = samples.reduce((n, f) => n + f.data.length, 0);
  const fw = await Firmware.start(wasm, { cardMB: Math.max(64, Math.ceil(bytes / 1048576) + 32), files: samples });
  fw.run('wait 300'); fw.run('projnew'); fw.run('wait 300');
  samples.forEach((f, i) => fw.take(i, f.path));
  const script = projectScript(project, { sampleAt: at, sampleBase: SAMPLE_BASE, sampleName: (n) => pack.sampleNames[n] ?? '' });
  for (const l of script.lines) fw.run(l);
  const said = fw.run(`projsave ${slot} ${clean(project.name, 11).replaceAll(' ', '_') || 'song'}`);
  fw.run('wait 1500');
  const free = fw.freeSectors();
  const mine = new RegExp(`^${CARD_DIR}/(PROJ/S${slot}K[^/]*|TAB/PROJ${slot})$`, 'i');
  const files = [...fw.files('/FM1').filter((f) => mine.test(f.path)), ...samples];
  const song = files.filter((f) => f.path.startsWith(`${CARD_DIR}/PROJ/`));
  if (!song.length) throw new Error(`The firmware did not save the song (${said || 'it gave no reason'}).`);
  return { files, report: {
    said, projectBytes: song.reduce((n, f) => n + f.data.length, 0), share: +(/(\d+) ?%/.exec(said)?.[1] ?? NaN),
    sampleBytes: bytes, samples: samples.length, startSectors: p.sectors, startFree: free, startRoom: FIXED,
    streamed: p.order.filter((s) => p.stream.has(s) || !whole(s.frames.length)).length,
    over: over.map((s) => s.name), missing: rows.filter((r) => r.missing && r.hits).map((r) => r.name),
    drumTracks: script.lines.length ? [...new Set(rows.filter((r) => r.on).flatMap((r) => [...r.tracks]))].length : 0,
    warnings: script.warnings, stats: script.stats, sounds: script.sounds, scenes: script.scenes, bars: script.bars,
    parts: script.song.length, tempo: script.tempo, patterns: script.patterns,
  } };
}
