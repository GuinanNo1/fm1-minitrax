// SPDX-License-Identifier: MPL-2.0
// The page's steps: open a pack, pick a song, choose its samples and see the sizes, play it, save it.
import { Player } from './player.js';
import { writeZip } from './vendor/zip.js';
import { TRACKS } from './convert.js';
import { isMarker } from './job.js';
import { GM } from './vendor/gm.js';

const $ = (id) => document.getElementById(id);
const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const kb = (n) => (n < 1e4 ? `${(n / 1024).toFixed(1)} KB` : n < 1e6 ? `${Math.round(n / 1024)} KB` : `${(n / 1048576).toFixed(1)} MB`);
const count = (n, one, many = `${one}s`) => `${n.toLocaleString('en')} ${n === 1 ? one : many}`;
const SLOTS = 16, PLACES = 3;                          // the songs the SD version holds, and the standard one

// ---- the worker
const worker = new Worker(new URL('./worker.js', import.meta.url), { type: 'module' }), waiting = new Map();
let calls = 0;
worker.onmessage = ({ data: m }) => { const w = waiting.get(m.id); waiting.delete(m.id); if (m.error) w.bad(new Error(m.error)); else w.ok(m.ok); };
worker.onerror = (e) => { for (const w of waiting.values()) w.bad(new Error(e.message || 'the converter did not start')); waiting.clear(); };
const ask = (what, args = {}, move = []) => new Promise((ok, bad) => { waiting.set(++calls, { ok, bad }); worker.postMessage({ ...args, id: calls, do: what }, move); });
const get = (file) => fetch(file).then((r) => { if (!r.ok) throw new Error('The firmware could not be loaded.'); return r.arrayBuffer(); });
const firmware = Promise.all([get('firmware.wasm'), get('standard.wasm')]).then(([sd, standard]) => ({ sd, standard }));
const sent = firmware.then((wasm) => worker.postMessage({ wasm }));
sent.catch(() => {});
fetch('firmware.json').then((r) => r.json()).then((b) => { $('build').textContent = `Firmware build ${b.commit}, ${b.built.slice(0, 10)}.`; }).catch(() => {});

// ---- what is open
let pack = null, song = null, rows = [], choice = {}, rates = {}, result = null, round = 0, player = null, playing = null;
let standard = true, base = null;                      // the version picked; what the FM-1's backup holds, when one is opened
let places = Array(PLACES).fill(null), place = 0;      // the pack's songs in the standard version's three projects, and the picked one's
let picks = {};                                        // song -> the sounds of its MIDI 1 and 2 (General MIDI from 1, 0 the plain one)

function say(id, text, error = false) { $(id).textContent = text; $(id).classList.toggle('error', error); }

async function open(file) {
  if (!file) return;
  const mine = ++round;
  say('packinfo', `Reading ${file.name}…`);
  for (const s of ['s-song', 's-size', 's-play', 's-card', 's-usb']) $(s).hidden = true;
  player?.stop(); hush();
  pack = song = result = null;
  try {
    await sent;
    const buffer = await file.arrayBuffer(), p = await ask('open', { buffer, name: file.name }, [buffer]);
    if (mine !== round) return;
    if (!p.projects.length) throw new Error('This pack has no songs with notes in it.');
    pack = p; choice = {}; rates = {}; picks = {}; places = Array(PLACES).fill(null);
    place = Math.max(0, base?.projects.indexOf(null) ?? 0);
    say('packinfo', `${p.name}: ${count(p.projects.length, 'song')}, ${kb(p.bytes)}.${p.errors.length ? ` ${count(p.errors.length, 'project')} could not be read.` : ''}`);
    $('songs').replaceChildren(...p.projects.map((x, i) => el('button', { type: 'button', onclick: () => pick(i) },
      el('i', { textContent: x.slot + 1 }), el('b', { textContent: x.name }), el('span', { textContent: `${x.tempo} BPM, ${count(x.parts, 'scene')}` }))));
    $('s-song').hidden = false;
    $('saveall').hidden = p.projects.length < 2;
    $('saveall').textContent = `Download ${p.projects.length > SLOTS ? `the first ${SLOTS}` : `all ${p.projects.length}`} songs`;
    if (p.projects.length === 1) await pick(0);
  } catch (e) { if (mine === round) say('packinfo', e.message, true); }
}

function pick(i) {
  song = i; result = null;
  if (!standard) choice = {};
  const there = places.indexOf(i);
  if (there >= 0) place = there; else places[place] = i;
  marks();
  $('slot').value = pack.projects[i].slot % SLOTS + 1;
  player?.stop(); hush();
  return update();
}

function marks() { [...$('songs').children].forEach((b, k) => b.setAttribute('aria-pressed', standard ? places.includes(k) : k === song)); }

// converts the song (standard: the songs) as chosen, and shows what it needs
async function update() {
  if (!pack || song === null) return;
  const mine = ++round, loop = $('loop').checked;
  result = null;
  for (const b of ['play', 'save', 'savemtx']) $(b).disabled = true;
  showPlaces(); showSounds();
  try {
    if (standard) {
      const songs = places.flatMap((p, k) => (p === null ? [] : [{ project: p, slot: k + 1, picks: picks[p] }]));
      const r = await ask('standard', { songs, choice, rates, rate: +$('rate').value, standins: $('standins').checked, loop, keep: !!base });
      if (mine !== round) return;
      rows = r.rows.map((x) => ({ ...x, size: x.bytes ?? 0 }));
      result = r;
      showMemory(r.report); showSamples(); showSongNotes(r.report);
      const kept = base?.projects.filter((n, k) => n !== null && places[k] === null).length;
      $('replaces').textContent = base ? `The file holds everything in your .mtx file, with ${count(songs.length, 'song')} put in${kept ? ` beside ${count(kept, 'project')} of yours` : ''}.` : 'It replaces the projects, presets and samples on the FM-1. To keep them, see step 3.';
    } else {
      const trim = $('trim').checked, list = await ask('list', { project: song, trim });
      if (mine !== round) return;
      rows = list;
      const r = await ask('convert', { project: song, choice, trim, slot: +$('slot').value, loop, picks: picks[song] });
      if (mine !== round) return;
      result = r;
      showSizes(r.report); showSamples(); $('notes').replaceChildren(...notesOf(r.report));
    }
    for (const s of ['s-size', 's-play', 's-card', 's-usb']) $(s).hidden = false;
    player ??= new Player($('device'), playerState);
    for (const b of ['play', 'save', 'savemtx']) $(b).disabled = false;
    say('savestate', ''); say('mtxstate', '');
    if (playing) say('playstate', 'The song has changed. Press Load and play to hear it.');
  } catch (e) {
    if (mine !== round) return;
    $('s-size').hidden = false;
    $('meters').replaceChildren();
    $('notes').replaceChildren(el('li', { className: 'strong', textContent: `This song could not be converted: ${e.message}` }));
    showSamples();
  }
}

// the standard version's three projects: a song of the pack in each, or what is there
function showPlaces() {
  $('places').replaceChildren(...places.map((p, k) => {
    const mine = base?.projects[k], s = el('select', { onchange: (e) => {
      places[k] = e.target.value === '' ? null : +e.target.value;
      if (places[k] !== null) { song = places[k]; place = k; } else if (!places.includes(song)) { place = places.findIndex((x) => x !== null); song = places[place]; }
      marks(); update();
    } });
    s.append(el('option', { value: '', textContent: mine ? `Keep "${mine}"` : 'Empty', disabled: places.every((x, i) => i === k || x === null) }),
      ...pack.projects.map((x, i) => el('option', { value: i, textContent: `${x.slot + 1}. ${x.name}` })));
    s.value = p ?? '';
    return el('label', {}, `Project ${k + 1}`, s);
  }));
}

// another sound for the tracks that played other instruments
function showSounds() {
  const songs = standard ? [...new Set(places.filter((p) => p !== null))] : [song];
  $('sounds').replaceChildren(...songs.flatMap((p) => pack.projects[p].midi.flatMap((on, t) => {
    if (!on) return [];
    const s = el('select', { onchange: (e) => { (picks[p] ??= [0, 0])[t] = +e.target.value; update(); } });
    s.append(el('option', { value: 0, textContent: 'Plain bass or poly' }), ...GM.map(([name], i) => el('option', { value: i + 1, textContent: `${i + 1}. ${name}` })));
    s.value = picks[p]?.[t] ?? 0;
    return [el('label', {}, `${songs.length > 1 ? `${pack.projects[p].name}, ` : ''}${TRACKS[2 + t]} sound`, s)];
  })));
  $('sounds').hidden = !$('sounds').children.length;
}

function meter(title, value, note, share) {
  const box = el('div', {}, el('h3', { textContent: title }), el('b', { textContent: value }));
  if (share !== undefined) box.append(el('meter', { min: 0, max: 1, high: 0.9, optimum: 0, value: Math.min(1, share), ariaLabel: title }));
  box.append(el('p', { textContent: note }));
  return box;
}
function showSizes(r) {
  $('meters').replaceChildren(
    meter('Song', kb(r.projectBytes), `${r.share}% of the most one song can take. ${count(r.bars, 'bar')} at ${r.tempo} BPM. The card holds ${SLOTS} songs.`, r.share / 100),
    meter('Samples on the card', kb(r.sampleBytes), `${count(r.samples, 'sample')} of 32, ${$('trim').checked ? 'cut to what the song plays' : 'at full length'}, packed to 4 bits so the FM-1 can play them straight away.`, r.samples / 32),
    meter("The FM-1's own memory", `${r.startSectors * 4} of ${r.startRoom * 4} KB`, `It holds the start of every sample so hits are on time. ${r.streamed ? `${count(r.streamed, 'sample plays', 'samples play')} the rest from the card.` : 'All of these fit in it whole.'}`, r.startSectors / r.startRoom));
}

function showMemory(r) {
  const fit = rows.filter((x) => x.state === 'in').length, all = rows.filter((x) => !x.missing && x.state !== 'off').length;
  $('meters').replaceChildren(
    meter(r.songs.length > 1 ? 'Songs' : 'Song', `${Math.max(...r.songs.map((s) => s.share))}%`, `${r.songs.length > 1 ? 'The biggest one\'s share of what a project can hold.' : 'Of what a project can hold.'} ${r.songs.map((s) => `${s.name}: ${count(s.bars, 'bar')} at ${s.tempo} BPM`).join('. ')}.`, Math.max(...r.songs.map((s) => s.share)) / 100),
    meter('Sample memory', `${kb(r.used)} of ${kb(r.room)}`, `${fit === all ? `All ${count(all, 'sample')} fit` : `${fit} of ${count(all, 'sample')} fit`}, at 4 bits.${r.keptBytes ? ` ${kb(r.keptBytes)} of it is what your other projects play.` : ''} The three projects share it.`, r.used / r.room));
}

const WHY = { out: "Doesn't fit, so its hits are silent", off: 'Left out' };
const HZ = [[22050, '22 kHz'], [16000, '16 kHz'], [11025, '11 kHz']];

function showSamples() {
  $('samples').replaceChildren(...rows.map((s) => {
    const on = !s.missing && choice[s.slot] !== false, secs = s.missing ? 0 : s.length / s.rate;
    const box = el('input', { type: 'checkbox', checked: on, disabled: !!s.missing, ariaLabel: `Use ${s.name}`, onchange: (e) => { choice[s.slot] = e.target.checked; e.target.closest('li').classList.toggle('off', !e.target.checked); update(); } });
    const hear = el('button', { type: 'button', className: 'hear', disabled: !!s.missing, ariaLabel: `Play ${s.name}`, onclick: (e) => preview(s, e.currentTarget) });
    return el('li', { className: on ? '' : 'off' }, box, hear,
      el('div', {}, el('b', { textContent: s.name }), el('small', { textContent: s.missing ? 'This slot is empty in the pack.' : `${s.tracks.map((t) => TRACKS[4 + t]).join(', ')}, ${count(s.hits, 'hit')}${s.heard !== null && s.heard > 0 && s.heard < secs - 0.01 ? `, heard for up to ${s.heard.toFixed(2)} s` : ''}` }),
        ...(s.state === 'out' || s.state === 'alt' ? [el('small', { className: 'why', textContent: ` ${s.state === 'alt' ? `Doesn't fit, so a built-in ${s.alt === 'openhat' ? 'open hat' : s.alt} plays` : WHY.out}.` })] : [])),
      el('div', { className: 'size' }, s.missing ? '' : `${secs.toFixed(2)} s`, el('small', { textContent: s.missing || !s.size ? '' : kb(s.size) }), ...(standard && !s.missing ? [quality(s)] : [])));
  }));
  $('samples').hidden = !rows.length;
}

function quality(s) {
  const q = el('select', { className: 'adv', ariaLabel: `Quality of ${s.name}`, onchange: (e) => { if (e.target.value) rates[s.slot] = +e.target.value; else delete rates[s.slot]; update(); } });
  q.append(el('option', { value: '', textContent: 'as set above' }), ...HZ.map(([v, t]) => el('option', { value: v, textContent: t })));
  q.value = rates[s.slot] ?? '';
  return q;
}

/** the standard version's notes: the samples that don't fit first, then each song's */
function showSongNotes(r) {
  const n = [], out = rows.filter((x) => x.state === 'out' && x.hits);
  if (out.length) n.push(el('li', { className: 'strong', textContent: `${count(out.length, "sample doesn't", "samples don't")} fit: ${out.map((x) => x.name).join(', ')}. To make room, untick others or, under Advanced, lower the sample quality. The SD version plays them all.` }));
  const missing = rows.filter((x) => x.missing && x.hits).map((x) => x.name);
  for (const s of r.songs) n.push(...notesOf({ ...s, over: [], missing: [] }, r.songs.length > 1 ? `${s.name}: ` : ''));
  if (missing.length) n.push(el('li', { textContent: `Empty in the pack, so silent on the Circuit too: ${missing.join(', ')}.` }));
  $('notes').replaceChildren(...n);
}

function notesOf(r, lead = '') {
  const n = [], add = (text, strong = false) => n.push(el('li', { className: strong ? 'strong' : '', textContent: lead + text })), s = r.stats;
  for (const w of r.warnings) add(w.text, w.strong);
  if (r.over.length) add(`A song can use 32 samples. Left out: ${r.over.join(', ')}.`, true);
  if (r.missing.length) add(`Missing from the pack: ${r.missing.join(', ')}.`, true);
  if (s.notesDropped) add(`${count(s.notesDropped, 'note')} dropped from chords of more than four notes.`);
  if (s.hitsMerged) add(`${count(s.hitsMerged, 'drum hit')} too close together to keep apart.`);
  if (s.rollsApprox) add(`${count(s.rollsApprox, 'drum roll')} changed to the nearest even roll.`);
  if (s.timingMerged) add(`${count(s.timingMerged, 'note')} moved a little, to start with another note.`);
  for (const x of r.sounds) if (x.track > 1) add(`${TRACKS[x.track]} played another instrument on the Circuit. Here it plays: ${x.name}.`);
  return n;
}

// ---- one sample on its own
let ear = null;
function hush() { ear?.src.stop(); ear = null; }
async function preview(s, button) {
  const again = ear?.button === button;
  hush();
  if (again) return;
  preview.ctx ??= new AudioContext();
  const { ctx } = preview;
  ctx.resume();
  const d = await ask('sample', { slot: s.slot }), b = ctx.createBuffer(1, Math.max(1, s.length), d.rate), src = ctx.createBufferSource();
  hush();
  b.getChannelData(0).set(d.frames.subarray(0, s.length));
  src.buffer = b; src.connect(ctx.destination); src.start();
  button.classList.add('on');
  ear = { src, button };
  src.onended = () => { button.classList.remove('on'); if (ear?.src === src) ear = null; };
}

// ---- the FM-1
function playerState({ off }) {
  if (off) { playing = null; $('toggle').disabled = true; say('playstate', ''); }
}
$('play').onclick = async () => {
  if (!result) return;
  hush();
  const r = result;
  say('playstate', 'Starting…');
  $('play').disabled = true;
  try {
    const w = await firmware;
    await player.load(r.mtx ? { wasm: w.standard, bank: r.bank, backup: r.backup, slot: place + 1 }
      : { wasm: w.sd, files: r.files, slot: +$('slot').value, cardMB: Math.max(64, Math.ceil(r.report.sampleBytes / 1048576) + 32) });
    player.press('PLAY');
    playing = r;
    $('toggle').disabled = false;
    say('playstate', 'Playing.');
  } catch (e) { say('playstate', `The FM-1 did not start: ${e.message}`, true); }
  $('play').disabled = !result;
};
$('toggle').onclick = () => { player.press('PLAY'); say('playstate', ''); };

// ---- the files
async function save(files, name) {
  const zip = writeZip(files.map((f) => ({ name: f.path.slice(1), data: f.data })));
  return hand(zip instanceof Blob ? zip : new Blob([zip], { type: 'application/zip' }), name);
}
async function hand(data, name) {
  if (window.claude?.use) {
    const downloads = await window.claude.use('downloads');
    if (!downloads) throw new Error('Downloads are not available in this view.');
    await downloads.save({ filename: name, data });
  } else {
    const a = el('a', { href: URL.createObjectURL(data), download: name });
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 60000);
  }
  return data.size;
}
const plain = (s) => s.replace(/[^\w -]/g, '').trim() || 'song';
async function saving(act) {
  $('save').disabled = $('saveall').disabled = true;
  try { await act(); } catch (e) { say('savestate', `Not saved: ${e.message}`, true); }
  $('save').disabled = !result; $('saveall').disabled = false;
}
$('save').onclick = () => saving(async () => {
  const slot = $('slot').value, name = `${plain(pack.projects[song].name)} slot ${slot}.zip`;
  say('savestate', `Saved ${name}, ${kb(await save(result.files, name))}.`);
});
$('saveall').onclick = () => saving(async () => {
  const all = new Map(), failed = [], list = pack.projects.slice(0, SLOTS);
  for (const [i, p] of list.entries()) {
    say('savestate', `Converting ${p.name} (${i + 1} of ${list.length})…`);
    try { for (const f of (await ask('convert', { project: i, choice: i === song ? choice : {}, trim: $('trim').checked, slot: i + 1, loop: $('loop').checked, picks: picks[i] })).files) all.set(f.path, f); } catch (e) { failed.push(`${p.name} (${e.message})`); }
  }
  if (!all.size) throw new Error(failed.join(', '));
  const size = await save([...all.values()].sort((a, b) => isMarker(a) - isMarker(b)), `${plain(pack.name)}.zip`);
  say('savestate', `Saved ${count(list.length - failed.length, 'song')} in slots 1 to ${list.length}, ${kb(size)}.${failed.length ? ` Not converted: ${failed.join(', ')}.` : ''}`, failed.length > 0);
});

$('savemtx').onclick = async () => {
  const { mtx } = result, names = places.filter((p) => p !== null).map((p) => pack.projects[p].name), name = `${plain(names.length > 1 ? pack.name : names[0])}.mtx`;
  $('savemtx').disabled = true;
  try { say('mtxstate', `Saved ${name}, ${kb(await hand(new Blob([mtx], { type: 'application/octet-stream' }), name))}.`); } catch (e) { say('mtxstate', `Not saved: ${e.message}`, true); }
  $('savemtx').disabled = !result;
};

// ---- the FM-1's own projects, kept
async function openBase(file) {
  if (!file) return;
  try {
    await sent;
    base = await ask('base', { buffer: await file.arrayBuffer() });
    const n = base.projects.filter((x) => x !== null);
    say('baseinfo', `${file.name}: ${n.length ? `projects ${n.join(', ')}` : 'no projects'}, ${count(base.samples, 'sample')}, ${kb(base.bytes)}.`);
    // the songs picked so far go to the empty places first
    const songs = places.filter((p) => p !== null), free = [0, 1, 2].sort((a, b) => (base.projects[a] !== null) - (base.projects[b] !== null) || a - b);
    places = Array(PLACES).fill(null);
    songs.forEach((p, i) => { places[free[i]] = p; });
    place = Math.max(0, places.indexOf(song));
  } catch (e) { base = null; say('baseinfo', `This file can't be used: ${e.message}`, true); }
  $('baseoff').hidden = !base;
  update();
}
$('basefile').onchange = (e) => { openBase(e.target.files[0]); e.target.value = ''; };
$('baseoff').onclick = () => { base = null; ask('base'); $('baseoff').hidden = true; say('baseinfo', ''); update(); };

// ---- the controls
function setVersion(v) {
  standard = v === 'standard'; choice = {};
  document.body.classList.toggle('is-standard', standard); document.body.classList.toggle('is-sd', !standard);
  player?.stop(); hush();
  if (pack) marks();
}
for (const r of document.querySelectorAll('[name="version"]')) r.onchange = () => { setVersion(r.value); update(); };
setVersion(document.querySelector('[name="version"]:checked').value);
for (const id of ['loop', 'rate', 'standins']) $(id).onchange = () => update();
$('slot').append(...Array.from({ length: SLOTS }, (_, i) => el('option', { value: i + 1, textContent: i + 1 })));
$('slot').onchange = () => update();
$('trim').onchange = () => update();
$('advanced').onchange = (e) => document.body.classList.toggle('simple', !e.target.checked);
$('file').onchange = (e) => { open(e.target.files[0]); e.target.value = ''; };
for (const t of ['dragenter', 'dragover']) $('drop').addEventListener(t, (e) => { e.preventDefault(); $('drop').classList.add('over'); });
for (const t of ['dragleave', 'drop']) $('drop').addEventListener(t, (e) => { e.preventDefault(); $('drop').classList.remove('over'); });
$('drop').addEventListener('drop', (e) => open(e.dataTransfer.files[0]));
