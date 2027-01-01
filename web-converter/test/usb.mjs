// SPDX-License-Identifier: MPL-2.0
// Sending a .mtx file to an FM-1 and reading one back (site/js/usb.js) against a simulated FM-1 (fm1sim.mjs).
//   node test/usb.mjs SONG.mtx [FULLER.mtx [OLD.mtx]]
import { readFileSync } from 'node:fs';
import { SimFM1, fakeAccess } from './fm1sim.mjs';
import { readMtx, readBase, ID, wasm as own, SONGS } from './mtx.mjs';
import { PB } from '../site/js/vendor/fm1usb.js';
let access;
Object.defineProperty(globalThis, 'navigator', { value: { requestMIDIAccess: async () => access }, configurable: true });
globalThis.window = { top: null }; window.top = window;
Object.assign(PB.DELAY, { poll: 20, idle: 400, first: 400, ask: 800, hs: 100, hsFull: 100 });
const fresh = async (devices) => { access = fakeAccess(devices); return import(`../site/js/usb.js?${Math.random()}`); };
const wasm = process.env.WASM ? readFileSync(process.env.WASM) : own;      // (WASM: an older package's firmware on the FM-1)
const [songPath, fullPath = songPath] = process.argv.slice(2), bytes = (p) => Uint8Array.from(readFileSync(p));
const song = bytes(songPath), full = readMtx(bytes(fullPath));
let bad = 0;
const check = (ok, what) => { if (!ok) bad++; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };
const same = (a, b) => !!a && !!b && Buffer.compare(Buffer.from(a), Buffer.from(b)) === 0;
const err = async (p) => { try { await p; return null; } catch (e) { return e; } };
const names = (d) => Array.from({ length: SONGS }, (_, k) => k + 1).map((k) => d.fw.project(k));

{ // read, then send onto an FM-1 that has other songs
  const d = Object.assign(await SimFM1.start(wasm, full, { id: ID }), { name: 'MiniTraxFM FM-1' }), { readAll, sendAll } = await fresh([d]), steps = [];
  const was = names(d), got = await readAll((s) => steps.at(-1) !== s && steps.push(s)), back = readMtx(got.file);
  check(steps.join() === 'find,song,samples' && same(back.backup, d.fw.backup()) && (!full.bank || same(back.bank, d.bank(back.bank.length))), `read: ${was.filter(Boolean).join(', ')}, projects and samples as on the FM-1`);
  steps.length = 0;
  await sendAll(song, (s) => steps.at(-1) !== s && steps.push(s));
  const want = readMtx(song), alone = Object.assign(await SimFM1.start(wasm, want, { id: ID }), { name: d.name });
  check(steps.join() === 'find,song,ask,samples' && d.asked === 1, `sent: ${steps.join(', ')}`);
  check(names(d).join() === names(alone).join() && same(d.fw.backup(), alone.fw.backup()), `it now has ${names(d).filter(Boolean).join(', ')}`);
  const at = 2048;
  check(same(d.bank(want.bank.length).subarray(at), want.bank.subarray(at)), `its samples are the file's, ${want.bank.length} bytes`);
  const again = readMtx((await readAll()).file);
  check(same(again.backup, alone.fw.backup()) && same(again.bank.subarray(at), want.bank.subarray(at)), 'read again: what was sent');
  await sendAll(got.file);
  check(names(d).join() === was.join() && same(d.bank(back.bank.length).subarray(at), back.bank.subarray(at)), 'the first file sent back: as it was');
}
const refuse = async (what, o, want, sent = song) => {
  const d = Object.assign(await SimFM1.start(wasm, full, { id: ID, ...o }), { name: o.name ?? 'MiniTraxFM FM-1' }), before = d.fw.backup(), { sendAll } = await fresh([d]), e = await err(sendAll(sent));
  check(e && want.test(e.message) && same(before, d.fw.backup()), `${what}: "${e?.message}"`);
  return e;
};
await refuse('playing', { playing: true }, /Stop it/);
await refuse('HOME', { answer: false }, /HOME/);
await refuse('no answer', { answer: 13 }, /within a minute/);
await refuse('the SD version', { id: 'FM-1_43000100' }, /SD version/);
await refuse('the SD version, renumbered', { id: 'FM-1_09000802' }, /SD version/);
await refuse('other firmware', { id: 'FM-1_10003800' }, /other firmware/);
await refuse('unplugged on the way', { unplug: 30 }, /disconnected/);
const hurt = song.slice(); hurt[900] ^= 1;
await refuse('a damaged file', {}, /damaged/, hurt);
{
  const { sendAll } = await fresh([]), e = await err(sendAll(song));
  check(e?.code === 'notfound' && !e.ports.length, `nothing connected: "${e?.message}"`);
}
{      // a Rhythm song with a track each needs 0.4
  const old = Object.assign(await SimFM1.start(wasm, full, { id: 'FM-1_13000300' }), { name: 'MiniTraxFM FM-1' }), was = old.fw.backup(), page = await fresh([old]), e = await err(page.sendAll(song, () => {}, true));
  check(e?.code === 'shared' && same(was, old.fw.backup()) && !old.asked, `eight kits to 0.3: "${e?.message}"`);
}
{      // an FM-1 from before the packs of eight songs: neither written nor read
  const old = Object.assign(await SimFM1.start(wasm, full, { id: 'FM-1_13000100' }), { name: 'MiniTraxFM FM-1' }), was = old.fw.backup(), page = await fresh([old]), sent = await err(page.sendAll(song)), read = await err(page.readAll());
  check(sent?.code === 'old' && read?.code === 'old' && same(was, old.fw.backup()) && !old.asked, `an older FM-1: "${sent?.message}"`);
}
if (process.argv[4]) {      // a file from then: as it is onto this one, its songs first
  const file = bytes(process.argv[4]), { bank } = readMtx(file), { projects, samples } = await readBase(file, wasm), d = Object.assign(await SimFM1.start(wasm, full, { id: ID }), { name: 'MiniTraxFM FM-1' });
  await (await fresh([d])).sendAll(file);
  check(file[4] < 3 && projects.some((x) => x !== null) && samples > 0 && names(d).join() === projects.join() && same(d.bank(bank.length).subarray(2048), bank.subarray(2048)), `an old .mtx file: ${names(d).filter(Boolean).join(', ')}, ${samples} samples`);
}
{ // under a name the page does not know, other gear beside it
  const d = Object.assign(await SimFM1.start(wasm, full, { id: ID }), { name: 'USB Audio 2' }), keys = { name: 'Keystation 49', got: [], take(b) { this.got.push(b); } };
  d.hush = d.take; d.take = (b) => { if (b[1] !== 0x7D || b[2] !== 0x53) d.hush(b); };       // (no answer to HELLO either)
  const { sendAll, tryPort } = await fresh([keys, d]), e = await err(sendAll(song));
  check(e?.ports?.join() === 'Keystation 49,USB Audio 2' && keys.got.every((b) => b[1] === 0x7D), `an unknown name: offered ${e?.ports?.join(' and ')}`);
  await tryPort('USB Audio 2');
  check(!(await err(sendAll(song))), 'picked: it sends');
}
{ // unplugged during the samples
  const d = Object.assign(await SimFM1.start(wasm, full, { id: ID }), { name: 'MiniTraxFM FM-1' }), { sendAll } = await fresh([d]);
  const e = await err(sendAll(song, (s, f) => { if (s === 'samples' && f > 0.3 && !d.unplug) d.unplug = d.out + 1; }));
  check(e?.code === 'samples' && /Push it again/.test(e.message), `unplugged during the samples: "${e?.message}"`);
}
process.exit(bad ? 1 : 0);
