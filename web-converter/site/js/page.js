// SPDX-License-Identifier: MPL-2.0
// The page's steps: open a pack, pick a song, choose its samples and see the sizes, play it, save it.
import { Player } from './player.js';
import { writeZip } from './vendor/zip.js';
import { TRACKS } from './convert.js';

const $ = (id) => document.getElementById(id);
const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const kb = (n) => (n < 1e4 ? `${(n / 1024).toFixed(1)} KB` : n < 1e6 ? `${Math.round(n / 1024)} KB` : `${(n / 1048576).toFixed(1)} MB`);
const count = (n, one, many = `${one}s`) => `${n.toLocaleString('en')} ${n === 1 ? one : many}`;
const SLOTS = 16, BANK = 272 * 1024, LONG = 1.5;      // the built-in-memory version: its sample memory, the longest sample it takes

// ---- the worker
const worker = new Worker(new URL('./worker.js', import.meta.url), { type: 'module' }), waiting = new Map();
let calls = 0;
worker.onmessage = ({ data: m }) => { const w = waiting.get(m.id); waiting.delete(m.id); if (m.error) w.bad(new Error(m.error)); else w.ok(m.ok); };
worker.onerror = (e) => { for (const w of waiting.values()) w.bad(new Error(e.message || 'the converter did not start')); waiting.clear(); };
const ask = (what, args = {}, move = []) => new Promise((ok, bad) => { waiting.set(++calls, { ok, bad }); worker.postMessage({ ...args, id: calls, do: what }, move); });
const firmware = fetch('firmware.wasm').then((r) => { if (!r.ok) throw new Error('The firmware could not be loaded.'); return r.arrayBuffer(); });
const sent = firmware.then((wasm) => worker.postMessage({ wasm }));
sent.catch(() => {});
fetch('firmware.json').then((r) => r.json()).then((b) => { $('build').textContent = `Firmware build ${b.commit}, ${b.built.slice(0, 10)}.`; }).catch(() => {});

// ---- what is open
let pack = null, song = null, rows = [], choice = {}, result = null, round = 0, player = null, playing = null;

function say(id, text, error = false) { $(id).textContent = text; $(id).classList.toggle('error', error); }

async function open(file) {
  if (!file) return;
  const mine = ++round;
  say('packinfo', `Reading ${file.name}…`);
  for (const s of ['s-song', 's-size', 's-play', 's-card']) $(s).hidden = true;
  player?.stop(); hush();
  pack = song = result = null;
  try {
    await sent;
    const buffer = await file.arrayBuffer(), p = await ask('open', { buffer, name: file.name }, [buffer]);
    if (mine !== round) return;
    if (!p.projects.length) throw new Error('This pack has no songs with notes in it.');
    pack = p;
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
  song = i; choice = {}; result = null;
  [...$('songs').children].forEach((b, k) => b.setAttribute('aria-pressed', k === i));
  $('slot').value = pack.projects[i].slot % SLOTS + 1;
  player?.stop(); hush();
  return update();
}

// converts the song as chosen, and shows what it needs
async function update() {
  const mine = ++round, trim = $('trim').checked;
  result = null;
  $('play').disabled = $('save').disabled = true;
  try {
    const list = await ask('list', { project: song, trim });
    if (mine !== round) return;
    rows = list;
    const r = await ask('convert', { project: song, choice, trim, slot: +$('slot').value });
    if (mine !== round) return;
    result = r;
    showSizes(r.report); showSamples(); showNotes(r.report);
    for (const s of ['s-size', 's-play', 's-card']) $(s).hidden = false;
    player ??= new Player($('device'), playerState);
    $('play').disabled = $('save').disabled = false;
    say('savestate', '');
    if (playing) say('playstate', 'The song has changed. Press Load and play to hear it.');
  } catch (e) {
    if (mine !== round) return;
    $('s-size').hidden = false;
    $('meters').replaceChildren();
    $('notes').replaceChildren(el('li', { className: 'strong', textContent: `This song could not be converted: ${e.message}` }));
    showSamples();
  }
}

function meter(title, value, note, share) {
  const box = el('div', {}, el('h3', { textContent: title }), el('b', { textContent: value }));
  if (share !== undefined) box.append(el('meter', { min: 0, max: 1, high: 0.9, optimum: 0, value: Math.min(1, share), ariaLabel: title }));
  box.append(el('p', { textContent: note }));
  return box;
}
function showSizes(r) {
  const on = rows.filter((s) => !s.missing && choice[s.slot] !== false), long = on.filter((s) => s.length / s.rate > LONG);
  const bank = on.reduce((n, s) => n + (long.includes(s) ? 0 : s.bank), 0);
  $('meters').replaceChildren(
    meter('Song', kb(r.projectBytes), `${r.share}% of the most one song can take. ${count(r.bars, 'bar')} at ${r.tempo} BPM. The card holds ${SLOTS} songs.`, r.share / 100),
    meter('Samples on the card', kb(r.sampleBytes), `${count(r.samples, 'sample')} of 32, ${$('trim').checked ? 'cut to what the song plays' : 'at full length and quality'}.`, r.samples / 32),
    meter("The FM-1's own memory", `${r.startSectors * 4} of ${r.startRoom * 4} KB`, `It holds the start of every sample so hits are on time. ${r.streamed ? `${count(r.streamed, 'sample plays', 'samples play')} the rest from the card.` : 'All of these fit in it whole.'}`, r.startSectors / r.startRoom),
    meter('Without a card, for comparison', `${kb(bank)} of ${BANK / 1024} KB`, `Shared by every song on the FM-1, at 22 kHz and 4 bits. ${long.length ? `${count(long.length, 'sample')} over ${LONG} seconds would be left out.` : 'No sample is too long for it.'}`, bank / BANK));
}

function showSamples() {
  $('samples').replaceChildren(...rows.map((s) => {
    const on = !s.missing && choice[s.slot] !== false, secs = s.missing ? 0 : s.length / s.rate;
    const box = el('input', { type: 'checkbox', checked: on, disabled: !!s.missing, ariaLabel: `Use ${s.name}`, onchange: (e) => { choice[s.slot] = e.target.checked; e.target.closest('li').classList.toggle('off', !e.target.checked); update(); } });
    const hear = el('button', { type: 'button', className: 'hear', disabled: !!s.missing, ariaLabel: `Play ${s.name}`, onclick: (e) => preview(s, e.currentTarget) });
    return el('li', { className: on ? '' : 'off' }, box, hear,
      el('div', {}, el('b', { textContent: s.name }), el('small', { textContent: s.missing ? 'This slot is empty in the pack.' : `${s.tracks.map((t) => TRACKS[4 + t]).join(', ')}, ${count(s.hits, 'hit')}${s.heard !== null && s.heard > 0 && s.heard < secs - 0.01 ? `, heard for up to ${s.heard.toFixed(2)} s` : ''}` })),
      el('div', { className: 'size' }, s.missing ? '' : `${secs.toFixed(2)} s`, el('small', { textContent: s.missing ? '' : kb(44 + s.length * 2) })));
  }));
  $('samples').hidden = !rows.length;
}

function showNotes(r) {
  const n = [], add = (text, strong = false) => n.push(el('li', { className: strong ? 'strong' : '', textContent: text })), s = r.stats;
  if (r.drumTracks === 4) add('This test firmware plays three drum tracks at once, so Drum 4 is silent for now.', true);
  for (const w of r.warnings) add(w.text, w.strong);
  if (r.over.length) add(`A song can use 32 samples. Left out: ${r.over.join(', ')}.`, true);
  if (r.missing.length) add(`Missing from the pack: ${r.missing.join(', ')}.`, true);
  if (s.notesDropped) add(`${count(s.notesDropped, 'note')} dropped from chords of more than four notes.`);
  if (s.hitsMerged) add(`${count(s.hitsMerged, 'drum hit')} too close together to keep apart.`);
  if (s.rollsApprox) add(`${count(s.rollsApprox, 'drum roll')} changed to the nearest even roll.`);
  if (s.timingMerged) add(`${count(s.timingMerged, 'chord')} with notes at different times now start together.`);
  for (const x of r.sounds) if (x.track > 1) add(`${TRACKS[x.track]} played another instrument on the Circuit, so it gets a ${x.name} here.`);
  add('Synth sounds are the nearest MiniTraxFM can make, not exact copies.');
  $('notes').replaceChildren(...n);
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
    await player.load({ wasm: await firmware, files: r.files, slot: +$('slot').value, cardMB: Math.max(64, Math.ceil(r.report.sampleBytes / 1048576) + 32) });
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
  const zip = writeZip(files.map((f) => ({ name: f.path.slice(1), data: f.data }))), data = zip instanceof Blob ? zip : new Blob([zip], { type: 'application/zip' });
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
    try { for (const f of (await ask('convert', { project: i, choice: i === song ? choice : {}, trim: $('trim').checked, slot: i + 1 })).files) all.set(f.path, f); } catch (e) { failed.push(`${p.name} (${e.message})`); }
  }
  if (!all.size) throw new Error(failed.join(', '));
  const size = await save([...all.values()], `${plain(pack.name)}.zip`);
  say('savestate', `Saved ${count(list.length - failed.length, 'song')} in slots 1 to ${list.length}, ${kb(size)}.${failed.length ? ` Not converted: ${failed.join(', ')}.` : ''}`, failed.length > 0);
});

// ---- the controls
$('slot').append(...Array.from({ length: SLOTS }, (_, i) => el('option', { value: i + 1, textContent: i + 1 })));
$('slot').onchange = () => update();
$('trim').onchange = () => update();
$('advanced').onchange = (e) => document.body.classList.toggle('simple', !e.target.checked);
$('file').onchange = (e) => { open(e.target.files[0]); e.target.value = ''; };
for (const t of ['dragenter', 'dragover']) $('drop').addEventListener(t, (e) => { e.preventDefault(); $('drop').classList.add('over'); });
for (const t of ['dragleave', 'drop']) $('drop').addEventListener(t, (e) => { e.preventDefault(); $('drop').classList.remove('over'); });
$('drop').addEventListener('drop', (e) => open(e.dataTransfer.files[0]));
