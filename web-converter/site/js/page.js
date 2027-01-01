// SPDX-License-Identifier: MPL-2.0
// The page's steps: open a pack, pick a song, choose its samples and see the sizes, play it, save it.
import { Player, Sound } from './player.js';
import { writeZip } from './vendor/zip.js';
import { TRACKS } from './convert.js';
import { TRACKS as RHYTHM_TRACKS } from './rhythm.js';
import { isMarker, savedName } from './job.js';
import { GM } from './vendor/gm.js';
import { infoTip } from './vendor/infotip.js';
import { file, oneFile, script } from './inline.js';
import { readAll, sendAll, tryPort, usable } from './usb.js';

const $ = (id) => document.getElementById(id);
const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const kb = (n) => (n < 1e4 ? `${(n / 1024).toFixed(1)} KB` : n < 1e6 ? `${Math.round(n / 1024)} KB` : `${(n / 1048576).toFixed(1)} MB`);
const count = (n, one, many = `${one}s`) => `${n.toLocaleString('en')} ${n === 1 ? one : many}`;
const time = (s) => `${Math.floor(Math.round(s) / 60)}:${`${Math.round(s) % 60}`.padStart(2, '0')}`;
const SLOTS = 16;                                      // the songs the SD version holds
const PLACES = 8;                                      // the projects a MiniTrax pack holds

// ---- the worker
const worker = new Worker(script('worker', () => new URL('./worker.js', import.meta.url)), { type: oneFile ? 'classic' : 'module' }), waiting = new Map();
let calls = 0;
worker.onmessage = ({ data: m }) => { const w = waiting.get(m.id); waiting.delete(m.id); if (m.error) w.bad(new Error(m.error)); else w.ok(m.ok); };
let broken = null;
worker.onerror = (e) => { broken = new Error(e.message || 'the converter did not start'); for (const w of waiting.values()) w.bad(broken); waiting.clear(); };
const ask = (what, args = {}, move = []) => new Promise((ok, bad) => { if (broken) { bad(broken); return; } waiting.set(++calls, { ok, bad }); worker.postMessage({ ...args, id: calls, do: what }, move); });
const firmware = Promise.all(['firmware.wasm', 'standard.wasm'].map((n) => file(n))).then(([sd, standard]) => ({ sd, standard }));
const sent = firmware.then((wasm) => worker.postMessage({ wasm }));
sent.catch(() => {});
$('made').textContent = new Date($('made').dateTime).toLocaleString(undefined, { dateStyle: 'long', timeStyle: 'short' });      // (in the reader's own time)
file('firmware.json').then((b) => JSON.parse(new TextDecoder().decode(b))).then((b) => { $('build').textContent = `Firmware build ${b.commit}, ${b.built.slice(0, 10)}.`; }).catch(() => {});

// ---- what is open
let pack = null, song = null, rows = [], choice = {}, rates = {}, result = null, round = 0, player = null, playing = null;
let standard = true, base = null;      // the version picked: standard, not SD; what the FM-1's backup holds, when one is opened
/** the Rhythm's tracks on an FM-1 track each, not sharing the four drum tracks */
const own = () => !!pack?.rhythm && standard && $('tracksets').value === 'own';
function relay() { player?.stop(); quiet(); update(); findNeeds(); }
/** projects in the standard version's places, first to last (and no more than it has) */
const fill = (list) => Array.from({ length: PLACES }, (_, k) => list[k] ?? null);
const chosen = () => places.filter((p) => p !== null);
let places = fill([]), place = 0;                      // the pack's songs in the standard version's projects, and the picked one's
let names = {};                                        // song -> the name typed for it
let patchesOff = new Set();                            // the pack's synth patches left out
let picks = {};                                        // song -> the sounds of its MIDI 1 and 2 (General MIDI from 1, 0 the plain one)

/** a name as the FM-1 shows it: 11 letters, numbers, dashes and spaces */
const shown = (name) => savedName(name).replaceAll('_', ' ');
const nameOf = (i) => names[i] || pack.projects[i].name;
/** a project's name to type over; the same box each time, so that redrawing the list leaves what is being typed */
let boxes = [], drawing = false, typing = 0;
function nameBox(i) {
  if (boxes[i]) return boxes[i];
  const own = shown(pack.projects[i].name), box = boxes[i] = el('input', { className: 'pname', value: shown(nameOf(i)), placeholder: own, maxLength: 11, autocomplete: 'off', spellcheck: false,
    ariaLabel: `Name on the FM-1 of ${pack.projects[i].name}`, title: 'Click to rename. The FM-1 shows 11 letters, numbers, spaces and dashes' });
  let last = names[i];
  // an empty box, or the project's own name: its own
  const take = () => { const t = box.value.replace(/[^\w -]/g, '').trim(), n = t && shown(t) !== own ? shown(t) : undefined; if (n) names[i] = n; else delete names[i]; };
  const done = () => {
    clearTimeout(typing);
    if (last === names[i]) return;
    last = names[i];
    update();
  };
  box.oninput = () => { take(); clearTimeout(typing); typing = setTimeout(done, 700); };
  box.onblur = () => { if (drawing) return; take(); box.value = shown(nameOf(i)); done(); };
  box.onkeydown = (e) => { if (e.key === 'Enter') { const all = [...document.querySelectorAll('.pname')].filter((x) => x.offsetParent); box.blur(); all[all.indexOf(box) + 1]?.select(); } };
  return box;
}
/** puts new children (made here: a name box moves as they are) in a box that can hold a name being typed */
function redraw(into, kids) {
  const at = document.activeElement, mine = at?.className === 'pname' && into.contains(at), from = at?.selectionStart, to = at?.selectionEnd;
  drawing = true;
  into.replaceChildren(...kids());
  if (mine && at.isConnected) { at.focus({ preventScroll: true }); at.setSelectionRange(from, to); }
  drawing = false;
}

function say(id, text, error = false) { $(id).textContent = text; $(id).classList.toggle('error', error); }

async function open(from) {
  if (!from) return;
  if (/\.mtx(pack)?$/i.test(from.name)) return openSaved(from);
  const mine = ++round;
  document.body.classList.remove('saved');
  say('packinfo', `Reading ${from.name}…`);
  for (const s of ['s-song', 's-size', 's-play', 's-card', 's-usb']) $(s).hidden = true;
  player?.stop(); quiet();
  pack = song = result = null; boxes = []; clearTimeout(typing);
  try {
    await sent;
    const buffer = await from.arrayBuffer(), p = await ask('open', { buffer, name: from.name }, [buffer]);
    if (mine !== round) return;
    if (!p.projects.length) throw new Error('This pack has no projects with notes in them.');
    if ($('chainonly').checked) { p.projects = await ask('chainOnly', { on: true }); if (mine !== round) return; }
    pack = p; choice = {}; rates = {}; fitted = { rates: new Set(), off: new Set() }; say('fitstate', ''); picks = {}; patchesOff = new Set(); names = {}; places = fill([]);
    place = 0; needs = []; needing++;
    say('packinfo', `${p.name}: a Circuit ${p.rhythm ? 'Rhythm' : 'Tracks'} pack, ${count(p.projects.length, 'project')}, ${kb(p.bytes)}.${p.errors.length ? ` ${count(p.errors.length, 'project')} could not be read.` : ''}`);
    $('songs').replaceChildren(...p.projects.map((x, i) => el('div', { className: 'cell' }, el('button', { type: 'button', className: 'pick', onclick: () => pick(i) },
      el('i', { textContent: x.slot + 1 }), el('b', { textContent: x.name }), 
      facts(x)), hearButton(i))));
    $('s-song').hidden = false; $('layout').hidden = !p.rhythm;
    showChains();
    $('saveall').hidden = p.projects.length < 2;
    $('saveall').textContent = `Download ${p.projects.length > SLOTS ? `the first ${SLOTS}` : `all ${p.projects.length}`} projects`;
    if (p.projects.length === 1) await pick(0); else await update();
    if (standard && pack === p) findNeeds();
  } catch (e) { if (mine === round) say('packinfo', e.message, true); }
}

const facts = (x) => el('span', { className: 'facts' }, ...[x.bars ? count(x.bars, 'bar') : '', `${x.tempo} BPM`, x.parts < x.scenes ? `${x.parts} of ${x.scenes} chained` : count(x.scenes, 'scene'), x.bars ? time(x.bars * 240 / x.tempo) : ''].map((t) => el('span', { textContent: t })), el('span', { className: 'need' }));

/** the projects saved with several scenes and no chain: each can have PLAY run through all of them, left to right */
function showChains() {
  const list = [...pack.projects.entries()].filter(([, x]) => x.alone);
  $('unchained').hidden = !list.length; $('smaller').hidden = !pack.projects.some((x) => x.parts < x.scenes);
  $('chains').replaceChildren(...list.map(([i, { slot, name, alone }]) => el('label', { className: 'check' }, el('input', { type: 'checkbox', onchange: async (e) => {
    const from = pack, x = await ask('chain', { project: i, on: e.target.checked });
    if (pack !== from) return;
    pack.projects[i] = x;
    $('songs').querySelectorAll('.facts')[i].replaceWith(facts(x));
    relay();
  } }), `${slot + 1} ${name.trim()}: PLAY runs through all ${alone.scenes} scenes, not just scene ${alone.only + 1}`)));
}

/** a .mtx file saved before: played and sent as it is */
async function openSaved(from) {
  if (busy) return;
  const mine = ++round;
  say('packinfo', `Reading ${from.name}…`);
  for (const s of ['s-song', 's-size', 's-play', 's-card', 's-usb']) $(s).hidden = true;
  player?.stop(); quiet(); clearTimeout(typing);
  pack = song = result = null; $('songs').replaceChildren();
  try {
    await sent;
    const r = await ask('saved', { buffer: await from.arrayBuffer() });
    if (mine !== round) return;
    const at = r.projects.flatMap((n, k) => (n === null ? [] : [k + 1]));
    if (!at.length) throw new Error('This file has no projects in it.');
    result = { ...r, at };
    if (!standard) pickVersion('standard');
    place = at[0] - 1;
    document.body.classList.add('saved');
    say('packinfo', `${from.name}: ${at.map((k) => `${r.projects[k - 1]} in project ${k}`).join(', ')}. ${count(r.samples, 'sample')}, ${kb(r.bytes)}.`);
    $('replaces').textContent = 'It replaces the projects, presets and samples on the FM-1.';
    showSlots();
    say('mtxstate', '');
    for (const s of ['s-play', 's-usb']) $(s).hidden = false;
    player ??= new Player($('device'), playerState);
    for (const b of ['play', 'send']) $(b).disabled = false;
  } catch (e) { if (mine === round) say('packinfo', `${from.name} can't be used: ${e.message}`, true); }
}

/** a project of the pack clicked. The SD version: the song to save. The standard one: into the MiniTrax pack, or out of it */
function pick(i) {
  player?.stop(); hush();
  if (!standard) {
    song = i; choice = {};
    $('slot').value = pack.projects[i].slot % SLOTS + 1;
    return update();
  }
  const there = places.indexOf(i);
  if (there >= 0) drop(there);
  else {
    const h = home(i), at = h >= 0 && places[h] === null ? h : free();
    if (at < 0) return undefined;
    places[at] = i; place = at;
  }
  return update();
}
/** the place the next project goes: an empty one first, then one the FM-1 has something in; -1 when all are taken */
const free = () => [...places.keys()].filter((k) => places[k] === null).sort((a, b) => !!base?.projects[a] - !!base?.projects[b] || a - b)[0] ?? -1;
function drop(k) {
  places[k] = null;
  if (!base) places = fill(chosen());                    // (no gaps, but beside the FM-1's own)
}
function move(k, by) {
  [places[k], places[k + by]] = [places[k + by], places[k]];
  if (place === k) place = k + by; else if (place === k + by) place = k;
  player?.stop(); hush();
  update().then(() => [...$('places').querySelectorAll('.tools')][chosen().length === places.length || !base ? k + by : places.slice(0, k + by).filter((p) => p !== null).length]?.querySelector(`[data-by="${by}"]:not(:disabled), button:not(:disabled)`)?.focus());
}

/** the project that already holds this song on the FM-1, by its name; -1 when none does, or more songs of the pack are called that */
function home(i) {
  const short = (n) => n.toLowerCase().replace(/[^a-z0-9]/g, '').slice(0, 9), name = short(nameOf(i));
  if (!base || !name || pack.projects.filter((p, k) => short(nameOf(k)) === name).length > 1) return -1;
  return base.projects.findIndex((n) => n !== null && short(n) === name);
}

function marks() { [...$('songs').querySelectorAll('.pick')].forEach((b, k) => b.setAttribute('aria-pressed', standard ? places.includes(k) : k === song)); }

// converts the song (standard: the songs) as chosen, and shows what it needs
async function update() {
  if (!pack) return;
  const mine = ++round, loop = $('loop').checked;
  result = null;
  if (standard) { if (places[place] === null) place = Math.max(0, places.findIndex((p) => p !== null)); song = places[place]; }
  marks();
  if (song === null) {                                 // (nothing chosen yet)
    rows = []; $('room').replaceChildren(); showPlaces(); showSlots();
    for (const s of ['s-size', 's-play', 's-card', 's-usb']) $(s).hidden = true;
    return;
  }
  for (const b of ['play', 'save', 'savemtx', 'send']) $(b).disabled = true;
  showSounds(); showSlots(); redraw($('cardname'), () => (standard ? [] : [nameBox(song)]));
  if (standard) showPlaces();
  try {
    let r;
    if (standard) {
      const songs = places.flatMap((p, k) => (p === null ? [] : [{ project: p, slot: k + 1, picks: picks[p], name: nameOf(p) }]));
      r = await ask('standard', { songs, choice, rates, rate: +$('rate').value, standins: $('standins').checked, loop, keep: !!base, own: own(), patchesOff: [...patchesOff] });
      if (mine !== round) return;
      rows = r.rows.map((x) => ({ ...x, size: x.bytes ?? 0 }));
      result = r;
      showPlaces(r.report); showRoom(r.report); showSamples(); showSongNotes(r.report); showPatches(r.report);
      const kept = base?.projects.filter((n, k) => n !== null && places[k] === null).length;
      $('replaces').textContent = base ? `This holds everything you kept, with ${count(songs.length, 'project')} put in${kept ? ` beside ${count(kept, 'project')} of yours` : ''}.` : 'Loading a pack replaces the projects, presets and samples on the FM-1.';
    } else {
      const trim = $('trim').checked, list = await ask('list', { project: song, trim });
      if (mine !== round) return;
      rows = list;
      r = await ask('convert', { project: song, choice, trim, slot: +$('slot').value, loop, picks: picks[song], name: nameOf(song) });
      if (mine !== round) return;
      result = r;
      showSizes(r.report); showSamples(); $('notes').replaceChildren(...notesOf(r.report));
    }
    for (const s of ['s-size', 's-play', 's-card', 's-usb']) $(s).hidden = false;
    player ??= new Player($('device'), playerState);
    for (const b of ['play', 'save', 'savemtx', 'send']) $(b).disabled = busy || (/mtx|send/.test(b) && tooBig(r.report));
    say('savestate', ''); if (!busy) say('mtxstate', '');
    if (playing) say('playstate', 'The project has changed. Press Load and play to hear it.');
  } catch (e) {
    if (mine !== round) return;
    $('s-size').hidden = false;
    $('meters').replaceChildren(); $('room').replaceChildren();
    $('notes').replaceChildren(el('li', { className: 'strong', textContent: `This could not be converted: ${e.message}` }));
    showSamples();
  }
}

// the MiniTrax pack: its projects, the room their samples share, and what does not fit. r: the conversion's report, null while it runs
function showPlaces(r = null) {
  const last = base ? places.length - 1 : chosen().length - 1;
  const empty = places.filter((p, k) => p === null && !base?.projects[k]).length;
  redraw($('places'), () => [...places.flatMap((p, k) => {
    const x = pack.projects[p], kept = base?.projects[k], n = el('i', { textContent: k + 1 });
    if (!x) return kept ? [el('li', { className: 'free' }, n, el('div', {}, el('b', { textContent: kept }), el('small', { textContent: 'On your FM-1 now, and stays' })))] : [];
    const s = r?.songs.find((y) => y.slot === k + 1), at = r?.songs.indexOf(s);
    const out = (state) => (s ? rows.filter((y) => y.state === state && y.hits && y.songs.includes(at)).map((y) => y.name) : []), gone = out('out'), alt = out('alt');
    const tool = (text, label, act, off, by = '') => { const b = el('button', { type: 'button', textContent: text, title: label, ariaLabel: `${label}: ${nameOf(p)}`, disabled: off, onclick: act }); b.dataset.by = by; return b; };
    return [el('li', {}, n, el('div', {}, nameBox(p),
      el('small', { textContent: `Circuit project ${x.slot + 1}${shown(x.name) === shown(nameOf(p)) && x.name.trim().length <= 11 ? '' : `, ${x.name.trim()}`}, ${x.tempo} BPM${s ? `, ${count(s.bars, 'bar')}` : ''}${s?.share > 80 ? `, ${s.share}% of what a project can hold` : ''}${kept ? `. Replaces ${kept}` : ''}` }),
      ...(gone.length ? [el('small', { className: 'why', textContent: `No room for ${gone.join(', ')}: silent` })] : []),
      ...(alt.length ? [el('small', { className: 'why', textContent: `No room for ${alt.join(', ')}: a built-in drum plays` })] : [])),
    el('div', { className: 'tools' }, hearButton(p), tool('↑', 'Move up', () => move(k, -1), k === 0, -1), tool('↓', 'Move down', () => move(k, 1), k >= last, 1),
      tool('✕', 'Take out', () => pick(p), false)))];
  }), ...(empty ? [el('li', { className: 'free' }, el('i', { textContent: '+' }), el('div', {}, chosen().length ? `Room for ${count(empty, 'more project')}` : `Click up to ${empty} projects above to put them in`))] : [])]);
  showNeeds();
}

const tooBig = (r) => r?.blocks > r?.blockRoom;
// the room the pack's samples share
function showRoom(r) {
  const fit = rows.filter((x) => x.state === 'in').length, all = rows.filter((x) => !x.missing && x.state !== 'off').length;
  $('room').replaceChildren(el('div', {}, 'Sample room: ', el('b', { textContent: `${kb(r.used)} of ${kb(r.room)}` })),
    el('meter', { min: 0, max: 1, high: 0.9, optimum: 0, value: Math.min(1, r.used / r.room), ariaLabel: 'Sample room used' }),
    ...(tooBig(r) ? [el('div', { className: 'why', textContent: 'These projects are too big for one pack together. Take one out to save or send it.' })] : []),
    el('div', { className: fit < all ? 'why' : 'hint', textContent: `${fit === all ? `All ${count(all, 'sample')} fit.` : `${fit} of ${count(all, 'sample')} fit.`}${r.keptBytes ? ` ${kb(r.keptBytes)} is what your other projects play.` : ''}` }));
}

// what each project's samples need, worked out after the pack is open: on the buttons, as what it would add to the pack
let needs = [], needing = 0;
async function findNeeds() {
  const mine = ++needing, from = pack, o = { rate: +$('rate').value, rates, own: own() };
  for (const i of from.projects.keys()) {
    const n = await ask('needs', { project: i, ...o }).catch(() => null);
    if (mine !== needing || pack !== from) return;
    needs[i] = n && new Map(n);                        // (pack slot -> bytes)
    showNeeds();
  }
}
function showNeeds() {
  const has = new Map(places.flatMap((p) => (p === null ? [] : [...needs[p] ?? []]))), sum = (m, not = null) => [...m].reduce((a, [k, n]) => a + (choice[k] === false || not?.has(k) ? 0 : n), 0), full = !places.includes(null);
  const room = standard && result ? result.report.room - result.report.used : Infinity;
  [...$('songs').querySelectorAll('.pick')].forEach((b, i) => {
    const s = b.querySelector('.need'), mine = places.includes(i);
    b.disabled = standard && full && !mine;
    s.textContent = !standard || !needs[i] ? '' : mine ? `${kb(sum(needs[i]))} of samples` : sum(needs[i], has) ? `adds ${kb(sum(needs[i], has))} of samples` : 'adds no samples';
    s.classList.toggle('tight', standard && !mine && !!needs[i] && sum(needs[i], has) > room);
  });
}

// another sound for the tracks that played other instruments
function showSounds() {
  const songs = standard ? [...new Set(places.filter((p) => p !== null))] : [song];
  $('sounds').replaceChildren(...songs.flatMap((p) => pack.projects[p].midi.flatMap((on, t) => {
    if (!on) return [];
    const s = el('select', { onchange: (e) => { (picks[p] ??= [0, 0])[t] = +e.target.value; update(); } });
    s.append(el('option', { value: 0, textContent: pack.projects[p].suits[t] ? `${pack.projects[p].suits[t]} (picked for this part)` : 'Plain bass or poly' }),
      el('optgroup', { label: "The pack's patches" }, ...pack.patches.map((x) => el('option', { value: 1000 + x.slot, textContent: `${x.slot + 1}. ${x.name}` }))),
      el('optgroup', { label: "The FM-1's other synth" }, el('option', { value: -1, textContent: 'Plain bass or poly' }), ...GM.map(([name], i) => el('option', { value: i + 1, textContent: `${i + 1}. ${name}` }))));
    s.value = picks[p]?.[t] ?? 0;
    return [el('label', {}, `${songs.length > 1 ? `${nameOf(p)}, ` : ''}${TRACKS[2 + t]} sound`, s)];
  })));
  $('sounds').hidden = !$('sounds').children.length;
}

// which of the pack's projects the FM-1 below opens
function showSlots() {
  const names = result?.at ? result.projects : places.map((p, k) => (p === null ? base?.projects[k] ?? null : shown(nameOf(p))));
  $('playslot').replaceChildren(...names.flatMap((n, k) => (n === null ? [] : [el('option', { value: k, textContent: `${k + 1}. ${n}` })])));
  $('playslot').value = place;
  $('which').hidden = $('playslot').options.length < 2;
}

function meter(title, value, note, share) {
  const box = el('div', {}, el('h3', { textContent: title }), el('b', { textContent: value }));
  if (share !== undefined) box.append(el('meter', { min: 0, max: 1, high: 0.9, optimum: 0, value: Math.min(1, share), ariaLabel: title }));
  box.append(el('p', { textContent: note }));
  return box;
}
function showSizes(r) {
  $('meters').replaceChildren(
    meter('Project', kb(r.projectBytes), `${r.share}% of the most one project can take. ${count(r.bars, 'bar')} at ${r.tempo} BPM. The card holds ${SLOTS} projects.`, r.share / 100),
    meter('Samples on the card', kb(r.sampleBytes), `${count(r.samples, 'sample')} of 32, ${$('trim').checked ? 'cut to what the project plays' : 'at full length'}, packed to 4 bits so the FM-1 can play them straight away.`, r.samples / 32),
    meter("The FM-1's own memory", `${r.startSectors * 4} of ${r.startRoom * 4} KB`, `It holds the start of every sample so hits are on time. ${r.streamed ? `${count(r.streamed, 'sample plays', 'samples play')} the rest from the card.` : 'All of these fit in it whole.'}`, r.startSectors / r.startRoom));
}

const WHY = { out: "Doesn't fit, so its hits are silent", off: 'Left out, so its hits are silent' };
const HZ = [[32000, '32 kHz'], [22050, '22 kHz'], [16000, '16 kHz'], [11025, '11 kHz'], [8000, '8 kHz']];
const rateOf = (slot) => rates[slot] ?? +$('rate').value;

/** a sample left out or put back: the song as it is now, played again from its start if it was playing */
async function changed() {
  const again = heard?.i;
  await update();
  if (again === undefined || heard?.i !== again || !result) return;      // (stopped since, or another change came after this one)
  quiet(); hear(again);
}
$('allin').onclick = () => { for (const k of Object.keys(choice)) if (choice[k] === false) delete choice[k]; fitted.off.clear(); changed(); };
$('order').onchange = () => showSamples();
$('hearsong').onclick = () => { if (song !== null) hear(song); };

/** the bar over the samples: the room as it is, how many are left out */
function showBar() {
  showHeard();
  const off = rows.filter((x) => !x.missing && choice[x.slot] === false).length, r = result?.report;
  $('allin').hidden = !off;
  $('roomnow').replaceChildren(...(standard && r?.room ? [el('b', { textContent: `${kb(r.used)} of ${kb(r.room)}` }), ' used'] : []), off ? `${standard && r?.room ? ', ' : ''}${count(off, 'sample')} left out` : '');
}

function showSamples() {
  showBar();
  $('unfit').hidden = !Object.keys(rates).length && !fitted.off.size;
  const at = document.activeElement?.closest?.('#samples li'), spot = at && [at.dataset.slot, [...at.querySelectorAll('input, select, button')].indexOf(document.activeElement)];
  const list = $('order').value === 'long' ? [...rows].sort((a, b) => (b.missing ? 0 : b.length / b.rate) - (a.missing ? 0 : a.length / a.rate)) : rows;
  $('samples').replaceChildren(...list.map((s) => {
    const on = !s.missing && choice[s.slot] !== false, secs = s.missing ? 0 : s.length / s.rate;
    const box = el('input', { type: 'checkbox', checked: on, disabled: !!s.missing, ariaLabel: `Use ${s.name}`, onchange: (e) => {
      choice[s.slot] = e.target.checked; fitted.off.delete(s.slot);
      e.target.closest('li').classList.toggle('off', !e.target.checked);
      changed();
    } });
    const hear = el('button', { type: 'button', className: 'hear', disabled: !!s.missing, ariaLabel: `Play ${s.name}`, onclick: () => (ear?.slot === s.slot && !ear.original ? quiet() : preview(s, false)) });
    const li = el('li', { className: on ? '' : 'off' }, box, hear,
      el('div', {}, el('b', { textContent: s.name }), el('small', { textContent: s.missing ? 'This slot is empty in the pack.' : `${s.tracks.map((t) => (pack.rhythm ? RHYTHM_TRACKS[t] : TRACKS[4 + t])).join(', ')}, ${count(s.hits, 'hit')}${s.extra && s.inSong !== false ? ', only in scenes outside the chain' : ''}${s.heard !== null && s.heard > 0 && s.heard < secs - 0.01 ? `, heard for up to ${s.heard.toFixed(2)} s` : ''}` }),
        ...(!on && !s.missing ? [el('small', { className: 'why', textContent: ` ${WHY.off}.` })] : s.state === 'out' || s.state === 'alt' ? [el('small', { className: 'why', textContent: ` ${s.state === 'alt' ? `Doesn't fit, so a built-in ${s.alt === 'openhat' ? 'open hat' : s.alt} plays` : WHY.out}.` })] : []),
        ...(standard && !s.missing ? [el('div', { className: 'tone' }, quality(s), el('button', { type: 'button', textContent: 'Original', ariaLabel: `Original of ${s.name}`, onclick: () => (ear?.slot === s.slot && ear.original ? quiet() : preview(s, true)) }))] : [])),
      el('div', { className: 'size' }, s.missing ? '' : `${secs.toFixed(2)} s`, el('small', { textContent: s.missing || !s.size ? '' : kb(s.size) })));
    li.dataset.slot = s.slot;
    return li;
  }));
  if (spot) document.querySelector(`#samples li[data-slot="${spot[0]}"]`)?.querySelectorAll('input, select, button')[spot[1]]?.focus({ preventScroll: true });
  showEar();
  $('samples').hidden = !rows.length;
  modeNote();
}

/** a sample's own quality, with what it would take; changed while it plays, it starts again as it sounds now */
function quality(s) {
  const secs = s.length / s.rate, q = el('select', { ariaLabel: `Quality of ${s.name}`, onchange: () => {
    fitted.rates.delete(s.slot);
    if (+q.value === +$('rate').value) delete rates[s.slot]; else rates[s.slot] = +q.value;
    if (ear?.slot === s.slot) preview(s, false);
    update(); findNeeds();
  } });
  q.append(...HZ.map(([v, t]) => el('option', { value: v, textContent: `${t}, ${kb(secs * v * 0.53125)}` })));      // (4 bits a sample and the decoder's marks)
  q.value = rateOf(s.slot);
  return q;
}

// qualities picked by the page: what it set (they are worked out again the next time; those set by hand stay)
let fitted = { rates: new Set(), off: new Set() };
function unfit() {
  for (const k of fitted.rates) delete rates[k];
  for (const k of fitted.off) delete choice[k];
  fitted = { rates: new Set(), off: new Set() };
}
$('fit').onclick = async () => {
  const from = pack, name = (k) => rows.find((x) => x.slot === k)?.name ?? `sample ${k + 1}`;
  unfit(); hush();
  $('fit').disabled = true; say('fitstate', 'Working out what to lower…');
  try {
    const songs = places.flatMap((p, k) => (p === null ? [] : [{ project: p, slot: k + 1 }]));
    const r = await ask('fit', { songs, keep: !!base, own: own(), choice, rate: +$('rate').value, pinned: rates, standins: $('standins').checked });
    if (pack !== from) return;
    for (const [k, v] of Object.entries(r.rates)) if (!rates[k]) { rates[k] = v; fitted.rates.add(+k); }
    for (const k of r.leave) { choice[k] = false; fitted.off.add(k); }
    await update(); findNeeds();
    const low = [...fitted.rates].filter((k) => rates[k] < +$('rate').value).length;
    say('fitstate', `${low ? `${count(low, 'sample')} lowered.` : r.leave.length ? '' : 'They all fit as they are.'}${r.leave.length ? ` Even at the lowest quality there is no room for ${r.leave.map(name).join(', ')}, so ${r.leave.length > 1 ? 'they are' : 'it is'} unticked.` : ''}`.trim());
  } catch (e) { say('fitstate', `That did not work: ${e.message}`, true); }
  $('fit').disabled = false;
};
$('unfit').onclick = () => { rates = {}; unfit(); say('fitstate', ''); hush(); update(); findNeeds(); };

/** the standard version's notes: the samples that don't fit first, then each song's */
function showSongNotes(r) {
  const n = [], out = rows.filter((x) => x.state === 'out' && x.hits);
  if (out.length) n.push(el('li', { className: 'strong', textContent: `${count(out.length, "sample doesn't", "samples don't")} fit: ${out.map((x) => x.name).join(', ')}. To make room, press Make them all fit, lower the quality of some, or untick others. The SD version plays them all.` }));
  const missing = rows.filter((x) => x.missing && x.hits).map((x) => x.name);
  for (const s of r.songs) n.push(...notesOf({ ...s, over: [], missing: [] }, r.songs.length > 1 ? `${s.name}: ` : ''));
  if (missing.length) n.push(el('li', { textContent: `Empty in the pack, so silent on the Circuit too: ${missing.join(', ')}.` }));
  if (r.patches) n.unshift(el('li', { textContent: r.patches.fit === r.patches.of ? `All ${count(r.patches.fit, 'synth patch', 'synth patches')} go along. PRESET on the FM-1 goes through them on Synth 1, Synth 2, MIDI 1 and MIDI 2.`
    : `${r.patches.fit} of ${r.patches.of} synth patches go along. No room for: ${r.patches.left.join(', ')}.` }));
  $('notes').replaceChildren(...n);
}

// the pack's synth patches, each to take along or not (the ones the projects play always go)
function showPatches(r) {
  const used = new Set(r.patches?.used ?? []), left = new Set(r.patches?.left ?? []);
  $('patches').hidden = !standard || !pack.patches.length;
  $('patchlist').replaceChildren(...pack.patches.map((x) => {
    const box = el('input', { type: 'checkbox', checked: used.has(x.name) || !patchesOff.has(x.slot), disabled: used.has(x.name), onchange: () => { box.checked ? patchesOff.delete(x.slot) : patchesOff.add(x.slot); update(); } });
    return el('label', { className: 'check' }, box, ` ${x.slot + 1}. ${x.name}${used.has(x.name) ? ' (a project plays it)' : left.has(x.name) ? ' (no room)' : ''}`);
  }));
}
$('patchnone').onclick = () => { patchesOff = new Set(pack.patches.map((x) => x.slot)); update(); };
$('patchall').onclick = () => { patchesOff = new Set(); update(); };

function notesOf(r, lead = '') {
  const n = [], add = (text, strong = false) => n.push(el('li', { className: strong ? 'strong' : '', textContent: lead + text })), s = r.stats;
  for (const w of r.warnings) add(w.text, w.strong);
  if (r.over.length) add(`A project can use 32 samples. Left out: ${r.over.join(', ')}.`, true);
  if (r.missing.length) add(`Missing from the pack: ${r.missing.join(', ')}.`, true);
  if (s.notesDropped) add(`${count(s.notesDropped, 'note')} dropped from chords of more than four notes.`);
  if (s.hitsMerged) add(`${count(s.hitsMerged, 'drum hit')} too close together to keep apart.`);
  if (s.rollsApprox) add(`${count(s.rollsApprox, 'drum roll')} changed to the nearest even roll.`);
  if (s.timingMerged) add(`${count(s.timingMerged, 'note')} moved a little, to start with another note.`);
  for (const x of r.sounds) if (x.track > 1) add(`${TRACKS[x.track]} played another instrument on the Circuit. Here it plays: ${x.name}.`);
  return n;
}

// ---- one sample on its own: as the FM-1 plays it at its quality, or as the pack has it, one press from the other while it plays
let ear = null;                                        // { slot, original, src: [], gains: [the FM-1's, the original's] }
function hush() { for (const x of ear?.src ?? []) x.stop(); ear = null; showEar(); }
function showEar() {
  for (const li of $('samples').children) {
    const mine = ear?.slot === +li.dataset.slot, [hear, original] = [li.querySelector('.hear'), li.querySelector('.tone button')];
    hear.classList.toggle('on', mine && !ear.original);
    original?.classList.toggle('on', mine && ear.original); original?.setAttribute('aria-pressed', mine && ear.original);
  }
}
async function preview(s, original) {
  preview.ctx ??= new AudioContext();
  const { ctx } = preview, rate = standard ? rateOf(s.slot) : 0;
  ctx.resume();
  if (ear?.src && ear.slot === s.slot && ear.rate === rate) {       // (playing: over to the other, where it is)
    ear.original = original;
    ear.gains.forEach((g, i) => g.gain.setTargetAtTime(+(i === +original), ctx.currentTime, 0.004));
    showEar();
    return;
  }
  quiet();
  const me = ear = { slot: s.slot, original, rate }, from = pack;
  showEar();
  const buffer = ({ rate: hz, frames }) => { const b = ctx.createBuffer(1, Math.max(1, frames.length), hz); b.getChannelData(0).set(frames); return b; };
  try {
    const r = standard ? await ask('compare', { slot: s.slot, heard: s.heard, rate }) : null, d = r ? null : await ask('sample', { slot: s.slot });
    if (ear !== me || pack !== from) return;
    const list = r ? [r.fm1, r.original] : [{ rate: d.rate, frames: d.frames.subarray(0, s.length) }], when = ctx.currentTime + 0.02;
    me.gains = list.map((_, i) => { const g = ctx.createGain(); g.gain.value = r ? +(i === +me.original) : 1; g.connect(ctx.destination); return g; });
    me.src = list.map((x, i) => { const src = ctx.createBufferSource(); src.buffer = buffer(x); src.connect(me.gains[i]); src.start(when); return src; });
    me.src[0].onended = () => { if (ear === me) hush(); };
  } catch (e) { if (ear === me) hush(); say('fitstate', `${s.name} did not play: ${e.message}`, true); }
}

// ---- one project on its own, before or after it is chosen
/** what an FM-1 on the page loads to have a conversion's song in this slot open */
const partsOf = (w, r, slot) => (r.mtx ? { wasm: w.standard, bank: r.bank, windows: r.windows, backup: r.backup, slot }
  : { wasm: w.sd, files: r.files, slot, cardMB: Math.max(64, Math.ceil(r.report.sampleBytes / 1048576) + 32) });
const sayHeard = (text, bad) => { say('hearstate', text, bad); say('hearstate2', text, bad); };
let heard = null;                                      // { i: the project, sound, on: playing rather than being made ready }
function quiet() {
  hush();
  if (heard) { heard.sound.stop(); heard = null; sayHeard(''); }
  showHeard();
}
function hearButton(i) {
  const b = el('button', { type: 'button', className: 'hear', title: 'Hear it on the FM-1', ariaLabel: `Play ${pack.projects[i].name}`, onclick: () => hear(i) });
  b.dataset.song = i;
  showHeard([b]);
  return b;
}
function showHeard(list = document.querySelectorAll('.hear[data-song]')) {
  $('hearsong').textContent = heard && heard.i === song ? '■ Stop' : `▶ Hear ${song === null || !pack ? 'the project' : nameOf(song)}`;
  $('hearsong').setAttribute('aria-pressed', !!heard && heard.i === song);
  for (const b of list) { const mine = heard?.i === +b.dataset.song; b.classList.toggle('on', mine); b.classList.toggle('wait', mine && !heard.on); b.setAttribute('aria-pressed', mine); }
}
async function hear(i) {
  const again = heard?.i === i;
  player?.stop(); quiet();
  if (again) return;
  const me = heard = { i, sound: new Sound(), on: false }, from = pack, name = nameOf(i), at = standard ? places.indexOf(i) : -1;
  showHeard();
  sayHeard(`Getting ${name} ready…`);
  try {
    // chosen and converted: as it is in the pack; else on its own, with all the room for its samples
    const ready = result && !result.at && (standard ? at >= 0 : i === song) ? result : null, loop = $('loop').checked;
    const [w, r] = await Promise.all([firmware, ready ?? (standard ? ask('standard', { songs: [{ project: i, slot: 1, picks: picks[i] }], choice, rates, rate: +$('rate').value, standins: $('standins').checked, loop, keep: false, own: own() })
      : ask('convert', { project: i, choice: i === song ? choice : {}, trim: $('trim').checked, slot: 1, loop, picks: picks[i] })),
    me.sound.wake()]);
    if (heard !== me || pack !== from) return;
    await me.sound.start({ ...partsOf(w, r, ready ? (standard ? at + 1 : +$('slot').value) : 1), master: 3000 });
    if (heard !== me) return;
    me.sound.play();
    me.on = true;
    showHeard();
    const songAt = ready ? r.report.songs?.findIndex((x) => x.slot === at + 1) : 0, out = r.mtx ? r.rows.filter((x) => x.state === 'out' && x.hits && x.songs.includes(songAt)).map((x) => x.name) : [];
    sayHeard(`Playing ${name}.${out.length ? ` No room for ${out.join(', ')}, so ${out.length > 1 ? 'those are' : 'that is'} silent.` : ''}`);
  } catch (e) {
    if (heard !== me) return;
    quiet();
    sayHeard(`${name} did not play: ${e.message}`, true);
  }
}

// ---- the FM-1
function playerState({ off }) {
  if (off) { playing = null; $('toggle').disabled = true; say('playstate', ''); }
}
$('play').onclick = async () => {
  if (!result) return;
  quiet();
  const r = result;
  say('playstate', 'Starting…');
  $('play').disabled = true;
  try {
    const w = await firmware;
    await player.load(partsOf(w, r, r.mtx ? place + 1 : +$('slot').value));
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
  if (!oneFile && window.claude?.use) {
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
  const slot = $('slot').value, name = `${plain(nameOf(song))} slot ${slot}.zip`;
  say('savestate', `Saved ${name}, ${kb(await save(result.files, name))}.`);
});
$('saveall').onclick = () => saving(async () => {
  const all = new Map(), failed = [], list = pack.projects.slice(0, SLOTS);
  for (const [i, p] of list.entries()) {
    say('savestate', `Converting ${nameOf(i)} (${i + 1} of ${list.length})…`);
    try { for (const f of (await ask('convert', { project: i, choice: i === song ? choice : {}, trim: $('trim').checked, slot: i + 1, loop: $('loop').checked, picks: picks[i], name: nameOf(i) })).files) all.set(f.path, f); } catch (e) { failed.push(`${nameOf(i)} (${e.message})`); }
  }
  if (!all.size) throw new Error(failed.join(', '));
  const size = await save([...all.values()].sort((a, b) => isMarker(a) - isMarker(b)), `${plain(pack.name)}.zip`);
  say('savestate', `Saved ${count(list.length - failed.length, 'project')} in slots 1 to ${list.length}, ${kb(size)}.${failed.length ? ` Not converted: ${failed.join(', ')}.` : ''}`, failed.length > 0);
});

const mtxName = () => { const names = chosen().map(nameOf); return `${plain(names.length > 1 ? pack.name : names[0])}.mtxpack`; };
$('savemtx').onclick = async () => {
  const { mtx } = result, name = mtxName();
  $('savemtx').disabled = true;
  try { say('mtxstate', `Saved ${name}, ${kb(await hand(new Blob([mtx], { type: 'application/octet-stream' }), name))}.`); } catch (e) { say('mtxstate', `Not saved: ${e.message}`, true); }
  $('savemtx').disabled = !result;
};

// ---- the FM-1's own projects, kept
async function keepBase(bytes, name) {
  try {
    await sent;
    base = await ask('base', { buffer: bytes.slice().buffer });
    base.file = bytes; base.ext = /\.mtxpack$/i.test(name) || bytes[4] >= 3 ? 'mtxpack' : 'mtx';
    const n = base.projects.filter((x) => x !== null);
    say('baseinfo', `${name}: ${n.length ? `projects ${n.join(', ')}` : 'no projects'}, ${count(base.samples, 'sample')}, ${kb(base.bytes)}.`);
    // the songs picked so far go where they already are, else to the empty places first
    const songs = chosen(), free = [...places.keys()].sort((a, b) => (base.projects[a] !== null) - (base.projects[b] !== null) || a - b);
    places = fill([]);
    const rest = songs.filter((p) => { const h = home(p); if (h < 0 || places[h] !== null) return true; places[h] = p; return false; });
    for (const p of rest) places[free.find((k) => places[k] === null)] = p;
    place = Math.max(0, places.indexOf(song));
  } catch (e) { base = null; say('baseinfo', `This can't be used: ${e.message}`, true); }
  $('baseoff').hidden = $('basesave').hidden = !base;
  modeNote();
  update();
}
const openBase = async (from) => { if (from) await keepBase(new Uint8Array(await from.arrayBuffer()), from.name); };
$('basefile').onchange = (e) => { openBase(e.target.files[0]); e.target.value = ''; };
$('baseoff').onclick = () => { base = null; ask('base'); $('baseoff').hidden = $('basesave').hidden = true; say('baseinfo', ''); places = fill(chosen()); place = Math.max(0, places.indexOf(song)); update(); };
$('basesave').onclick = async () => {
  const d = new Date(), day = [d.getFullYear(), d.getMonth() + 1, d.getDate()].map((n) => `${n}`.padStart(2, '0')).join('-');
  try { await hand(new Blob([base.file], { type: 'application/octet-stream' }), `minitraxfm-backup-${day}.${base.ext}`); } catch (e) { say('baseinfo', `Not saved: ${e.message}`, true); }
};

// ---- the FM-1 over USB
let busy = false;
addEventListener('beforeunload', (e) => { if (busy) e.preventDefault(); });

function usbHere() {
  const can = usable();
  document.body.classList.toggle('no-usb', can !== 'yes');
  $('nousb').textContent = can === 'browser' ? 'This browser can\'t talk to the FM-1. Open this page in Chrome or Edge to send projects straight to it.'
    : 'This copy of the page isn\'t allowed to use USB. Download the page, open the downloaded file in Chrome or Edge, and it can send projects straight to the FM-1 and read what\'s on it.';
  $('getpage').hidden = oneFile || can !== 'page';
}
const pct = (f) => `${Math.floor(f * 100)}%`;
/** one transfer at a time; into: the id of its words */
async function transfer(into, act, again) {
  if (busy) return;
  busy = true;
  for (const b of ['send', 'readfm1', 'savemtx']) $(b).disabled = true;
  $(`${into}ports`).replaceChildren();
  try { await act(); } catch (e) {
    if (e.code === 'page') { document.body.classList.add('no-usb'); $('getpage').hidden = oneFile; }
    say(into, e.message, true);
    if (e.code === 'shared' && pack?.rhythm && !base?.own) $(`${into}ports`).replaceChildren(el('button', { type: 'button', className: 'btn', textContent: 'Share the drum tracks instead', onclick: () => { $(`${into}ports`).replaceChildren(); $('tracksets').value = 'shared'; relay(); } }));
    // other MIDI ports, one of which may be the FM-1 under another name
    if (e.ports?.length) $(`${into}ports`).replaceChildren('Is it one of these? ', ...e.ports.map((name) => el('button', { type: 'button', className: 'btn', textContent: name, onclick: async () => {
      say(into, `Asking ${name}…`);
      try { await tryPort(name); again(); } catch (x) { say(into, x.code === 'notfound' ? `No FM-1 answered on ${name}.` : x.message, true); }
    } })));
  }
  $('sendbar').hidden = true;
  busy = false;
  $('readfm1').disabled = false;
  $('send').disabled = $('savemtx').disabled = !result || tooBig(result.report);
}

const send = () => transfer('mtxstate', async () => {
  const { mtx } = result, at = result.at ?? places.flatMap((p, k) => (p === null ? [] : [k + 1])), bar = $('sendbar');
  const show = (text, f) => { say('mtxstate', text); bar.hidden = f === undefined; if (f !== undefined) bar.value = f; };
  await sendAll(mtx, (step, f) => ({
    find: () => show('Looking for the FM-1…'),
    song: () => show(`Sending the ${at.length > 1 ? 'pack' : 'project'}: ${pct(f)}`, f),
    ask: () => show('Look at the FM-1. Its screen asks whether to load this. Press SEL to load, or HOME to keep what you have.'),
    samples: () => show(`Loaded. Now sending the samples: ${pct(f)}. Leave the FM-1 connected.`, f),
  })[step](), result.own);
  if (base) {                                          // (what the next song goes beside)
    const kept = await ask('base', { buffer: mtx.slice().buffer });
    if (base && pack) { base = { ...kept, file: mtx, ext: 'mtxpack' }; say('baseinfo', `On your FM-1 now: projects ${base.projects.filter((x) => x !== null).join(', ')}.`); showPlaces(result?.report); }
  }
  show(`Done. The FM-1 has ${at.length > 1 ? `projects ${at.slice(0, -1).join(', ')} and ${at.at(-1)}` : `project ${at[0]}`}. Press PLAY on it.`);
}, send);
$('send').onclick = send;

const read = () => transfer('baseinfo', async () => {
  const { file: bytes, playing: on } = await readAll((step, f) => say('baseinfo', step === 'find' ? 'Looking for the FM-1…' : step === 'song' ? `Reading its projects and presets: ${kb(f)}` : `Reading its samples: ${pct(f)}`));
  await keepBase(bytes, 'From your FM-1');
  if (on && base) $('baseinfo').append(' It was playing, so changes it had not saved yet are not in this.');
}, read);
$('readfm1').onclick = read;
$('getpage').onclick = async () => {
  $('getpage').disabled = true;
  try { await hand(new Blob([JSON.parse(new TextDecoder().decode(await file('onefile.json')))], { type: 'text/html' }), `Circuit2MiniTrax ${$('version').textContent}.html`); } catch (e) { say('mtxstate', `The page was not saved: ${e.message}`, true); }
  $('getpage').disabled = false;
};
usbHere();

// ---- the controls
function setVersion(v) {
  standard = v !== 'sd'; choice = {};
  document.body.classList.toggle('is-standard', standard); document.body.classList.toggle('is-sd', !standard);
  player?.stop(); quiet();
  if (pack) {                                          // (what was picked goes along)
    if (!standard) song = places[place] ?? song; else if (song !== null && places.every((p) => p === null)) { places[0] = song; place = 0; }
    showNeeds();
    if (standard && !needs.length) findNeeds();
  } else if (result && !standard) {      // (a saved file is the standard version's)
    result = null; document.body.classList.remove('saved'); say('packinfo', '');
    for (const s of ['s-play', 's-usb']) $(s).hidden = true;
  }
}
const VERSION = 'circuit2minitrax-version', versions = [...document.querySelectorAll('[name="version"]')];
function pickVersion(v) {
  versions.find((x) => x.value === v).checked = true;
  try { localStorage.setItem(VERSION, v); } catch { /* a private window */ }
  setVersion(v);
}
for (const x of versions) x.onchange = () => { pickVersion(x.value); update(); };
let versionBefore = null;
versionBefore = 'standard';                            // (the all-Trax test is the standard version alone)
setVersion((versions.find((x) => x.value === versionBefore) ?? versions.find((x) => x.checked)).value);
versions.find((x) => x.value === (standard ? 'standard' : 'sd')).checked = true;
for (const id of ['loop', 'standins']) $(id).onchange = () => update();
$('tracksets').onchange = () => relay();
$('chainonly').onchange = async (e) => { const from = pack; if (!from) return; const list = await ask('chainOnly', { on: e.target.checked }); if (pack === from) { from.projects = list; relay(); } };
$('rate').onchange = () => { unfit(); update(); if (pack) findNeeds(); };
$('playslot').onchange = (e) => { place = +e.target.value; song = places[place] ?? song; player?.stop(); quiet(); };
$('slot').append(...Array.from({ length: SLOTS }, (_, i) => el('option', { value: i + 1, textContent: i + 1 })));
$('slot').onchange = () => update();
$('trim').onchange = () => update();

// Simple and Advanced, as on the RosettaGM converters: remembered in this browser, and hidden settings still apply.
const MODE = 'circuit2minitrax-advanced', modeTip = infoTip('', 'About Simple and Advanced');
$('modebar').insertBefore(modeTip.btn, $('modechanged'));
/** in simple mode, how many hidden settings differ from how they start */
function modeNote() {
  const n = document.body.classList.contains('simple') ? [...document.querySelectorAll('.adv input, .adv select, select.adv')].filter((x) => !x.closest(standard ? '.sd' : '.standard')
    && (x.type === 'checkbox' ? x.checked !== x.defaultChecked : x.selectedIndex > 0)).length + (standard && base ? 1 : 0) : 0;
  $('modechanged').hidden = !n;
  $('modechanged').textContent = n ? `${count(n, 'setting')} you changed ${n > 1 ? 'are' : 'is'} hidden in simple mode and still applied. Switch on Advanced to see ${n > 1 ? 'them' : 'it'}.` : '';
}
function setMode(advanced) {
  $('advanced').checked = advanced;
  document.body.classList.toggle('simple', !advanced);
  modeTip.set(advanced ? "You're in Advanced mode: every setting is shown. Switch back to Simple at any time; your settings are kept and still applied."
    : "You're in simple mode: the main choices, with settings that suit most projects. Switch on Advanced to change the normal sample quality, turn looping off, chain scenes that were saved without a chain, make a smaller pack, or keep the projects already on your FM-1.");
  modeNote();
}
$('advanced').onchange = (e) => { try { localStorage.setItem(MODE, e.target.checked ? '1' : '0'); } catch { /* a private window */ } setMode(e.target.checked); };
document.addEventListener('change', modeNote);
let advancedBefore = false;
try { advancedBefore = localStorage.getItem(MODE) === '1'; } catch { /* a private window */ }
setMode(advancedBefore);
$('file').onchange = (e) => { open(e.target.files[0]); e.target.value = ''; };
for (const t of ['dragenter', 'dragover']) $('drop').addEventListener(t, (e) => { e.preventDefault(); $('drop').classList.add('over'); });
for (const t of ['dragleave', 'drop']) $('drop').addEventListener(t, (e) => { e.preventDefault(); $('drop').classList.remove('over'); });
$('drop').addEventListener('drop', (e) => open(e.dataTransfer.files[0]));
