// SPDX-License-Identifier: MPL-2.0
// Sending a .mtx file to an FM-1 and reading one back (site/js/usb.js) against a simulated FM-1 (fm1sim.mjs).
//   node test/usb.mjs SONG.mtx [FULLER.mtx [FOR_THREE.mtx]]
import { readFileSync } from 'node:fs';
import { SimFM1, fakeAccess } from './fm1sim.mjs';
import { readMtx, KIND, IDS, wasm as own, wasmOf, SONGS } from './kind.mjs';
import { Firmware } from '../site/js/firmware.js';
import { KINDS } from '../site/js/kinds.js';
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
  const d = Object.assign(await SimFM1.start(wasm, full, { id: IDS[KIND] }), { name: 'MiniTraxFM FM-1' }), { readAll, sendAll } = await fresh([d]), steps = [];
  const was = names(d), got = await readAll((s) => steps.at(-1) !== s && steps.push(s)), back = readMtx(got.file);
  check(steps.join() === 'find,song,samples' && same(back.backup, d.fw.backup()) && (!full.bank || same(back.bank, d.bank(back.bank.length))), `read: ${was.filter(Boolean).join(', ')}, projects and samples as on the FM-1`);
  steps.length = 0;
  await sendAll(song, KIND, (s) => steps.at(-1) !== s && steps.push(s));
  const want = readMtx(song), alone = Object.assign(await SimFM1.start(wasm, want, { id: IDS[KIND] }), { name: d.name });
  check(steps.join() === 'find,song,ask,samples' && d.asked === 1, `sent: ${steps.join(', ')}`);
  check(names(d).join() === names(alone).join() && same(d.fw.backup(), alone.fw.backup()), `it now has ${names(d).filter(Boolean).join(', ')}`);
  const at = 2048;
  check(same(d.bank(want.bank.length).subarray(at), want.bank.subarray(at)), `its samples are the file's, ${want.bank.length} bytes`);
  const again = readMtx((await readAll()).file);
  check(same(again.backup, alone.fw.backup()) && same(again.bank.subarray(at), want.bank.subarray(at)), 'read again: what was sent');
  await sendAll(got.file, KIND);
  check(names(d).join() === was.join() && same(d.bank(back.bank.length).subarray(at), back.bank.subarray(at)), 'the first file sent back: as it was');
}
const refuse = async (what, o, want, sent = song) => {
  const d = Object.assign(await SimFM1.start(wasm, full, { id: IDS[KIND], ...o }), { name: o.name ?? 'MiniTraxFM FM-1' }), before = d.fw.backup(), { sendAll } = await fresh([d]), e = await err(sendAll(sent, KIND));
  check(e && want.test(e.message) && same(before, d.fw.backup()), `${what}: "${e?.message}"`);
  return e;
};
await refuse('playing', { playing: true }, /Stop it/);
await refuse('HOME', { answer: false }, /HOME/);
await refuse('no answer', { answer: 13 }, /within a minute/);
await refuse('the SD version', { id: 'FM-1_43000100' }, /SD version/);
await refuse('other firmware', { id: 'FM-1_10003800' }, /other firmware/);
await refuse('unplugged on the way', { unplug: 30 }, /disconnected/);
const hurt = song.slice(); hurt[900] ^= 1;
await refuse('a damaged file', {}, /damaged/, hurt);
{
  const { sendAll } = await fresh([]), e = await err(sendAll(song, KIND));
  check(e?.code === 'notfound' && !e.ports.length, `nothing connected: "${e?.message}"`);
}
if (KIND === 'eight') {      // a Rhythm song with a track each needs 0.4
  const old = Object.assign(await SimFM1.start(wasm, full, { id: 'FM-1_13000300' }), { name: 'MiniTraxFM FM-1' }), was = old.fw.backup(), page = await fresh([old]), e = await err(page.sendAll(song, 'eight', () => {}, true));
  check(e?.code === 'shared' && same(was, old.fw.backup()) && !old.asked, `eight kits to 0.3: "${e?.message}"`);
}
if (KIND === 'eight') {      // the other kind of FM-1: a pack of eight is not sent to three; a file for three goes onto eight, its songs first
  const old = Object.assign(await SimFM1.start(wasmOf('three'), {}, { id: IDS.three }), { name: 'MiniTraxFM FM-1' }), was = old.fw.backup(), page = await fresh([old]), e = await err(page.sendAll(song, 'eight'));
  check(e?.code === 'three' && same(was, old.fw.backup()) && !old.asked, `a pack of eight to an FM-1 with three: "${e?.message}"`);
  check((await page.readAll()).kind === 'three', 'reading it says which it is');
  if (process.argv[4]) {
    const three = bytes(process.argv[4]), d = Object.assign(await SimFM1.start(wasm, full, { id: IDS.eight }), { name: 'MiniTraxFM FM-1' }), want = await Firmware.start(wasmOf('three'), KINDS.three.readMtx(three));
    await (await fresh([d])).sendAll(three, 'three');
    const { bank } = KINDS.three.readMtx(three);
    check(names(d).join() === [1, 2, 3].map((k) => want.project(k)).join() + ',,,,,' && same(d.bank(bank.length).subarray(2048), bank.subarray(2048)), `a file for three onto eight: ${names(d).filter(Boolean).join(', ')}`);
  }
}
{ // under a name the page does not know, other gear beside it
  const d = Object.assign(await SimFM1.start(wasm, full, { id: IDS[KIND] }), { name: 'USB Audio 2' }), keys = { name: 'Keystation 49', got: [], take(b) { this.got.push(b); } };
  d.hush = d.take; d.take = (b) => { if (b[1] !== 0x7D || b[2] !== 0x53) d.hush(b); };       // (no answer to HELLO either)
  const { sendAll, tryPort } = await fresh([keys, d]), e = await err(sendAll(song, KIND));
  check(e?.ports?.join() === 'Keystation 49,USB Audio 2' && keys.got.every((b) => b[1] === 0x7D), `an unknown name: offered ${e?.ports?.join(' and ')}`);
  await tryPort('USB Audio 2');
  check(!(await err(sendAll(song, KIND))), 'picked: it sends');
}
{ // unplugged during the samples
  const d = Object.assign(await SimFM1.start(wasm, full, { id: IDS[KIND] }), { name: 'MiniTraxFM FM-1' }), { sendAll } = await fresh([d]);
  const e = await err(sendAll(song, KIND, (s, f) => { if (s === 'samples' && f > 0.3 && !d.unplug) d.unplug = d.out + 1; }));
  check(e?.code === 'samples' && /Send it again/.test(e.message), `unplugged during the samples: "${e?.message}"`);
}
process.exit(bad ? 1 : 0);
