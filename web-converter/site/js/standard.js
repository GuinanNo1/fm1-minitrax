// SPDX-License-Identifier: MPL-2.0
// Songs for the standard version (no card): one .mtx file, as tools/ct2mtx makes it. The firmware (standard.wasm) writes
// the projects as its own backup; the samples go behind them, 22050 Hz and 4 bits, in the 232 KB the FM-1 has for them.
import { levelled } from './loudness.js';
import { sampleRows, projectScript, fineTunes, heardOf } from './song.js';
import { category, make } from './pool.js';
import { Firmware } from './firmware.js';
import { savedName } from './job.js';
import { wanted, patchLine } from './patches.js';
import { userBank, keptOf, imaEncode, imaDecode, isFactory, sampleBytes, atRate, resample, crc32, TooLong, BANK_MAX_DATA, BANK_HDR, BANK_MAGIC, BANK_VER, BANK_SIZE, BANK_N, REGIONS } from './vendor/loom_samples.js';

const RATE = 22050, SAMPLE_BASE = 17;    // (the firmware's number for the bank's first sample)
const LONG = 1.5;                        // seconds: longer samples go in after the others, while there is room
const LADDER = [22050, 16000, 11025, 8000];      // the rates fitRates picks from
const MARGIN = 6 * 1024;                 // the bank's layout costs a little more than its samples add up to

// what the FM-1 has room for: projects, their parts and presets (each takes 4 KB of its memory), the samples' bytes
export const SONGS = 8, ROOM = BANK_MAX_DATA - MARGIN, windows = REGIONS;
const BLOCKS = 26, slots = Array.from({ length: SONGS }, (_, k) => k + 1);

/** the tail under -60 dB off, with a 5 ms fade; then, if it is never heard to its end, cut there with a 20 ms fade */
function shorten({ frames, rate }, heard) {
  let peak = 1e-9, end = frames.length;
  for (const v of frames) peak = Math.max(peak, Math.abs(v));
  while (end > 1 && Math.abs(frames[end - 1]) < 0.001 * peak) end--;
  let out = Float64Array.from(frames.subarray(0, end));
  const f = Math.min(end, Math.trunc(0.005 * rate));
  for (let i = 0; i < f; i++) out[end - f + i] *= 1 - (i + 1) / f;
  if (heard === null || heard + 0.03 >= end / rate) return { frames: out, cut: false };
  out = out.slice(0, Math.trunc((heard + 0.02) * rate));
  const g = Math.trunc(0.02 * rate);
  for (let i = 0; i < Math.min(g, out.length); i++) out[out.length - 1 - i] *= i / g;
  return { frames: out, cut: true };
}

/** the samples the projects play together, most played first, but those only scenes outside a chain play (extra) after the others (all: those of patterns outside the songs too) */
function songsSamples(projects, all) {
  const use = new Map();
  for (const u of projects.flatMap((p, k) => sampleRows(p).filter((x) => all || x.inSong).map((x) => ({ ...x, songs: [k] })))) {
    const r = use.get(u.slot);
    if (!r) { use.set(u.slot, { ...u, tracks: new Set(u.tracks), spans: u.spans && [...u.spans] }); continue; }
    r.hits += u.hits; r.extra &&= u.extra;
    r.songs.push(...u.songs);
    for (const t of u.tracks) r.tracks.add(t);
    r.spans?.push(...u.spans);
    if (u.sounded) r.heard = !r.sounded ? u.heard : r.heard === null || u.heard === null ? null : Math.max(r.heard, u.heard);
    r.sounded ||= u.sounded;
  }
  return [...use.values()].sort((a, b) => a.extra - b.extra || b.hits - a.hits);
}

// a sample's bank copy, kept between conversions (a tick in the page's list converts again)
const copies = new WeakMap();
function bankCopy(s, frames, to) {
  if (!copies.has(s)) copies.set(s, new Map());
  const key = `${frames.length} ${to}`, m = copies.get(s);
  if (!m.has(key)) m.set(key, resample(frames, s.rate, to));
  return m.get(key);
}

const bytesOf = (x) => (x.adpcm ? x.ckb.length + ((x.adpcm.length + 3) & ~3) : sampleBytes(x.frames.length));

/** a sample as the bank keeps it: { item, peak } (normalised; the kit's key volume puts its level back) */
function stored(x, i) {
  let peak = 1e-6;
  for (const v of x.frames) peak = Math.max(peak, Math.abs(v));
  const pcm = x.frames.map((v) => Math.max(-32767, Math.min(32767, Math.trunc(v / peak * 30000))) / 32768);
  return { peak, item: { name: plain(x.name) || `s${i}`, s: atRate(pcm, x.rate, null, x.rate).s, root: 60, loop: null, bars: 0, rate: x.rate } };
}
/** the place of the same sample among those already there, -1 for none (a song from a pack the FM-1 has another song of) */
function already(x, there, peaks) {
  return there.findIndex((y, i) => {
    if (!y?.adpcm || y.rate !== x.rate || y.loop || y.cuts || y.root !== 60 || Math.abs(y.n - x.frames.length) > 1) return false;
    const { item, peak } = stored(x, i), { adpcm } = imaEncode(item.s);
    if (item.s.length !== y.n || adpcm.length !== y.adpcm.length || adpcm.some((v, k) => v !== y.adpcm[k])) return false;
    peaks[i] = peak;
    return true;
  });
}

/** what a song's samples take, each on its own: [[pack slot, bytes]] (a little off when another song hears more of one) */
export async function songNeeds(pack, project, { rate = RATE, rates = {}, choice = {} } = {}) {
  const fine = fineTunes([project]), out = [];
  for (const u of songsSamples([project], false)) {
    const s = u.hits && choice[u.slot] !== false && await pack.sample(u.slot).catch(() => null);
    if (s) out.push([u.slot, sampleBytes(Math.ceil(shorten(s, heardOf(u, s.frames.length / s.rate)).frames.length * (rates[u.slot] ?? rate) / 2 ** ((fine.get(u.slot) ?? 0) / 12) / s.rate))]);
  }
  return out;
}

/** a sample as the FM-1 plays it at this rate (its 4 bits and its interpolation too) beside the pack's own, both as long as
 *  the songs hear of it (heard: seconds, null all) and as loud: { fm1, original }, each { rate, frames } */
export async function compare(pack, { slot, heard = null, rate }) {
  const s = await pack.sample(slot), { frames } = shorten(s, heard), copy = bankCopy(s, frames, rate), { item, peak } = stored({ name: '', frames: copy, rate }, 0);
  const there = imaDecode(imaEncode(item.s).adpcm, item.s.length), to = 44100, step = rate / to, gain = peak / 30000, out = new Float32Array(Math.max(1, Math.floor((there.length - 1) / step)));
  for (let i = 0; i < out.length; i++) { const p = i * step, j = Math.floor(p); out[i] = (there[j] + ((there[j + 1] ?? 0) - there[j]) * (p - j)) * gain; }
  return { fm1: { rate: to, frames: out }, original: { rate: s.rate, frames: Float32Array.from(frames) } };
}

/** rates at which all the songs' samples fit, lowered where the least is lost: the highs a rate leaves out, by how often the
 *  sample plays, for the room it frees. pinned: pack slot -> a rate to leave as it is; choice: false for one to leave out.
 *  -> { rates: pack slot -> rate (those not at the usual one), leave: slots that don't fit even at the lowest } */
async function fitRates(pack, projects, kept, { choice = {}, rate = RATE, pinned = {}, standins = true }) {
  const fine = fineTunes(projects), list = [], ladder = LADDER.filter((r) => r <= rate), leave = [];
  const has = [...kept.user, ...kept.factory].filter(Boolean), taken = has.reduce((n, x) => n + bytesOf(x), 0), power = (x) => x.reduce((a, v) => a + v * v, 0) / (x.length || 1);
  for (const u of songsSamples(projects, false)) {
    const s = u.hits && choice[u.slot] !== false && await pack.sample(u.slot).catch(() => null);
    if (!s) continue;
    const { frames } = shorten(s, heardOf(u, s.frames.length / s.rate)), all = power(frames) || 1, tune = 2 ** ((fine.get(u.slot) ?? 0) / 12);
    const at = (pinned[u.slot] ? [pinned[u.slot]] : ladder).map((r) => ({ rate: r, bytes: sampleBytes(Math.ceil(frames.length * r / tune / s.rate)) }));
    list.push({ u, s, frames, all, tune, at, k: 0 });
  }
  // what a sample loses at a rate, 0 to 1 (worked out only for the samples that are asked about)
  const loss = (x, k) => (x.at[k].loss ??= Math.sqrt(Math.max(0, 1 - power(bankCopy(x.s, x.frames, x.at[k].rate / x.tune)) / x.all)) * Math.log2(2 + x.u.hits));
  const total = () => list.reduce((n, x) => n + x.at[x.k].bytes, 0), least = () => list.reduce((n, x) => n + x.at.at(-1).bytes, 0);
  for (let room = ROOM - taken; ; room -= 4096) {
    while (list.length && (least() > room || list.length + has.length > BANK_N)) {      // the most room for the fewest hits goes first, of those no chain plays while there are any
      const x = (list.some((y) => y.u.extra) ? list.filter((y) => y.u.extra) : list).reduce((a, b) => (b.at.at(-1).bytes / b.u.hits > a.at.at(-1).bytes / a.u.hits ? b : a));
      leave.push(x.u.slot); list.splice(list.indexOf(x), 1);
    }
    while (total() > room) {
      let best = null;
      for (const x of list) if (x.k + 1 < x.at.length) {
        const cost = (loss(x, x.k + 1) - loss(x, x.k) + 1e-4) / (x.at[x.k].bytes - x.at[x.k + 1].bytes + 1);
        if (!best || cost < best.cost) best = { cost, x };
      }
      best.x.k++;
    }
    const rates = Object.fromEntries(list.filter((x) => x.at[x.k].rate !== rate).map((x) => [x.u.slot, x.at[x.k].rate]));
    const p = await plan(pack, projects, kept, { choice: { ...choice, ...Object.fromEntries(leave.map((k) => [k, false])) }, rate, rates, standins, all: false }, 0);
    if (!list.length || !p.rows.some((r) => r.state === 'out' || r.state === 'alt')) return { rates, leave };
  }
}

/** what goes in the bank. kept: the FM-1's own samples, { user: [stored or null], factory: [stored] }; a null is a place
 *  free to take. -> rows (one a sample the songs play: state 'in', 'alt', 'out', 'off' or 'missing'), entries (the
 *  user samples in order: { name, frames, rate }, stored or null), at (pack slot -> its place), used (bytes),
 *  peaks (by place, of the stored ones the songs play too) */
async function plan(pack, projects, kept, { choice, rate, rates, standins, all }, less) {
  const fine = fineTunes(projects), entries = [...kept.user], at = new Map(), alts = new Map(), rows = [], peaks = [];
  let used = [...kept.user, ...kept.factory].reduce((n, x) => n + (x ? bytesOf(x) : 0), 0);
  for (const u of songsSamples(projects, all)) {
    let s = null, error = '';
    try { s = await pack.sample(u.slot); } catch (e) { error = e.message; }
    const name = pack.sampleNames[u.slot] || `slot ${u.slot + 1}`;
    if (!s) { rows.push({ ...u, name, state: 'missing', missing: true, error }); continue; }
    const { frames, cut } = shorten(s, heardOf(u, s.frames.length / s.rate));
    rows.push({ ...u, heard: heardOf(u, s.frames.length / s.rate), name, state: choice[u.slot] === false ? 'off' : 'out', rate: s.rate, full: s.frames.length, length: frames.length, cut,
      s, frames, long: frames.length / s.rate > LONG, kept: rates[u.slot] ?? rate });
  }
  const place = () => { const k = entries.indexOf(null); return k < 0 ? entries.length : k; };
  const add = (x) => {                 // -> its place, -1 when there is no room
    const has = already(x, kept.user, peaks), n = bytesOf(x), k = place();
    if (has >= 0) return has;
    if (used + n > ROOM - less || k >= BANK_N) return -1;
    entries[k] = x; used += n;
    return k;
  };
  // the stand-in for a sample left out
  const instead = (r) => {
    const cat = standins && category(r.name);
    if (!cat) return;
    if (!alts.has(cat)) { const k = add({ name: `alt ${cat}`.slice(0, 11), frames: make(cat), rate: RATE }); if (k < 0) return; alts.set(cat, k); }
    r.state = 'alt'; r.alt = cat; at.set(r.slot, alts.get(cat));
  };
  const order = [false, true].flatMap((extra) => [false, true].flatMap((long) => rows.filter((x) => !!x.long === long && x.extra === extra)));
  for (const r of [...order.filter((x) => x.hits), ...order.filter((x) => !x.hits)]) {     // (one no step plays: only if there is room)
    if (r.state === 'off' || r.missing) continue;
    const frames = bankCopy(r.s, r.frames, r.kept / 2 ** ((fine.get(r.slot) ?? 0) / 12)), x = { name: r.name.slice(0, 11).toLowerCase(), frames, rate: r.kept };
    r.bytes = bytesOf(x);
    const k = add(x);
    if (k < 0) { instead(r); continue; }
    at.set(r.slot, k); r.state = 'in';
  }
  return { rows, entries, at, fine, used, peaks };
}

const plain = (s) => s.replace(/[^\p{L}\p{N} -]/gu, ' ').trim();
function emptyBank() {
  const b = new Uint8Array(BANK_HDR), v = new DataView(b.buffer);
  v.setUint32(0, BANK_MAGIC, true); v.setUint16(4, BANK_VER, true); v.setUint32(16, BANK_SIZE, true);
  return b;
}
/** the bank's image, and each new sample's peak */
function makeBank(entries, factory, known) {
  while (entries.length && !entries.at(-1)) entries.pop();
  const peaks = [...known], samples = entries.map((x, i) => {
    if (!x) return { name: 'free', s: new Int16Array(64), root: 60, loop: null, bars: 0, rate: RATE };      // (a place between others: silence)
    if (x.adpcm) return x;
    const { item, peak } = stored(x, i);
    peaks[i] = peak;
    return item;
  });
  const list = [...samples, ...factory];
  return { bank: list.length ? userBank(list) : emptyBank(), peaks };
}

/** a .mtx file: the FM-1's backup, then the samples as its section "LSMP" */
function mtxFile(backup, bank) {
  const out = new Uint8Array(backup.length + 12 + bank.length), v = new DataView(out.buffer);
  out.set(backup);
  out.set([0x4c, 0x53, 0x4d, 0x50], backup.length);      // "LSMP"
  v.setUint32(backup.length + 4, bank.length, true);
  out.set(bank, backup.length + 8);
  v.setUint32(out.length - 4, crc32(bank), true);
  return out;
}

/** a .mtx file's parts: { backup, bank (null: it holds no samples) } */
export function readMtx(file) {
  const v = new DataView(file.buffer, file.byteOffset, file.length);
  if (file.length < 20 || v.getUint32(0, true) !== 0x4258544d) throw new Error('This is not a .mtx file from MiniTraxFM.');      // "MTXB"
  let at = 16;
  for (let i = v.getUint16(6, true); i > 0 && at + 8 <= file.length; i--) { const n = v.getUint16(at + 2, true); at += 8 + (n === 0xffff ? 0 : n); }
  at += 4;
  if (at > file.length) throw new Error('This .mtx file is cut short.');
  const backup = file.slice(0, at);
  let bank = null;
  while (at + 12 <= file.length) {
    const n = v.getUint32(at + 4, true);
    if (at + 12 + n > file.length) throw new Error('This .mtx file is cut short.');
    if (v.getUint32(at, true) === BANK_MAGIC) {
      bank = file.slice(at + 8, at + 8 + n);
      if (crc32(bank) !== v.getUint32(at + 8 + n, true)) throw new Error("The samples in this .mtx file are damaged.");
    }
    at += 12 + n;
  }
  return { backup, bank, windows: REGIONS };
}

/** what an FM-1's backup holds: its projects' names by slot (null: empty), the bytes of its samples, and own: a song in it needs firmware with eight kits (rhythm.js) */
export async function readBase(file, wasm) {
  const { backup, bank } = readMtx(file), fw = await Firmware.start(wasm, { bank, windows: REGIONS, backup });
  const kept = bank ? keptOf(bank) : [], own = slots.some((k) => { if (fw.project(k) === null || !fw.ex.conv_rhythm) return false; fw.run('wait 300'); fw.run(`projload ${k}`); return !!fw.ex.conv_rhythm(); });
  return { base: { backup, bank, own }, own, projects: slots.map((k) => fw.project(k)), samples: kept.filter((x) => !isFactory(x)).length, bytes: kept.reduce((n, x) => n + bytesOf(x), 0) };
}

/** the samples of a backup that stay: those its other projects play (all of them, when that can't be told) */
async function keptSamples(base, taken, wasm) {
  if (!base?.bank) return { user: [], factory: [] };
  const all = keptOf(base.bank), user = all.filter((x) => !isFactory(x)), fw = await Firmware.start(wasm, { ...base, windows: REGIONS });
  let refs = fw.ex.conv_refs_kept();
  for (let k = 1; k <= SONGS; k++) if (!taken.includes(k) && fw.project(k) !== null) { fw.run('wait 300'); fw.run(`projload ${k}`); refs |= fw.ex.conv_refs(); }
  return { user: user.map((x, i) => (refs >>> i & 1 ? x : null)), factory: all.filter(isFactory) };
}

/** converts up to eight songs into one file. songs: [{ project, slot (from 1), midi, name (none: the project's own) }]. -> { mtx, backup, bank, rows, report }
 *  choice: pack slot -> false (left out); rate, rates: the samples' rate, and by pack slot; standins: a drum of the same
 *  kind for one that does not fit; base: an FM-1's backup (readBase) the songs go into; loop: as projectScript's;
 *  all: samples only unused patterns play too (as tools/ct2mtx) */
export async function convertStandard(pack, songs, wasm, { choice = {}, rate = RATE, rates = {}, standins = true, base = null, loop = true, all = false, patchesOff = [] } = {}) {
  const projects = songs.map((s) => s.project), kept = await keptSamples(base, songs.map((s) => s.slot), wasm);
  let p, made;
  for (let less = 0; ; less += 4096) {   // (the bank's exact layout decides: past it, a little less room and again)
    p = await plan(pack, projects, kept, { choice, rate, rates, standins, all }, less);
    try { made = makeBank(p.entries, kept.factory, p.peaks); break; } catch (e) { if (!(e instanceof TooLong) || less > 65536) throw e; }
  }
  const { bank, peaks } = made, fw = await Firmware.start(wasm, { bank, windows: REGIONS, backup: base?.backup }), done = [];
  const bySlot = new Map(p.rows.map((r) => [r.slot, r])), secs = (part) => (x) => (bySlot.get(x)?.rate ? bySlot.get(x)[part] / bySlot.get(x).rate : 0);
  const names = new Map([...p.at].map(([slot, i]) => [slot, p.entries[i].name]));
  for (const { project, slot, midi, name = project.name } of songs) {
    const { lines, ...script } = projectScript(project, { sampleAt: p.at, sampleBase: SAMPLE_BASE, peak: (k) => peaks[k],
      fine: (x) => p.fine.get(x) ?? 0, sampleName: (x) => names.get(x) ?? '', loop, midi: await levelled(project, midi, wasm),
      secs: secs('full'), stored: secs('length') });
    for (const l of lines) fw.run(l);
    const said = fw.run(`projsave ${slot} ${savedName(name)}`);
    if (fw.project(slot) === null) throw new Error(`The firmware did not save ${name} (${said || 'it gave no reason'}).`);
    done.push({ ...script, name, slot, share: +(/(\d+) ?%/.exec(said)?.[1] ?? NaN) });
  }
  // the pack's synth patches, in the blocks the projects leave
  let patches = null;
  if (pack.patches?.length) {
    const list = wanted(pack, projects, songs.flatMap((s) => s.midi ?? []), patchesOff);
    fw.run('mtpatchsave 0');
    const spare = Math.max(0, BLOCKS - blocksOf(fw.backup()));
    for (const x of list) fw.run(patchLine(x));
    const m = /patches (-?\d+) of (\d+)/.exec(fw.run(`mtpatchsave ${spare}`));
    if (!m || m[1] < 0) throw new Error("The firmware did not save the pack's patches.");
    patches = { fit: +m[1], of: +m[2], used: list.filter((x) => x.used).map((x) => x.name), left: +m[2] === list.length ? list.slice(+m[1]).map((x) => x.name) : [] };
  }
  const backup = fw.backup();
  return { mtx: mtxFile(backup, bank), backup, bank, own: !!base?.own || projects.some((x) => x.own), rows: p.rows.map(({ s, frames, spans, ...r }) => r),
    report: { patches, songs: done, used: p.used, room: ROOM, blocks: blocksOf(backup), blockRoom: BLOCKS, samples: p.entries.length, keptBytes: [...kept.user, ...kept.factory].reduce((n, x) => n + (x ? bytesOf(x) : 0), 0) } };
}

/** how many of a backup's parts hold something (but the presets, object 1, which have a place of their own) */
function blocksOf(backup) {
  const v = new DataView(backup.buffer, backup.byteOffset, backup.length);
  let at = 16, used = 0;
  for (let i = v.getUint16(6, true); i > 0; i--) { const n = v.getUint16(at + 2, true); if (n && n !== 0xffff && v.getUint16(at, true) !== 1) used++; at += 8 + (n === 0xffff ? 0 : n); }
  return used;
}

export const fit = async (pack, projects, taken, wasm, base, options) => fitRates(pack, projects, await keptSamples(base, taken, wasm), options);
