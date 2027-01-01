// SPDX-License-Identifier: MPL-2.0
// The one-file page opened from the disk, with a simulated FM-1 on USB: read what is on it, add a song, send, play; and
// the served page where USB is not allowed, which hands out the one file.
//   node test/onefile.mjs PACK SHOTS_DIR OUT.html      (made by onefile.mjs)
import { createServer } from 'node:http';
import { readFileSync } from 'node:fs';
import { readFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { SimFM1 } from './fm1sim.mjs';
import { readMtx, wasm, ID } from './mtx.mjs';
const { chromium } = createRequire('/')('playwright');
const [pack, shots] = process.argv.slice(2), site = new URL('../site/', import.meta.url), one = /^http/.test(process.argv[4]) ? new URL(process.argv[4]) : pathToFileURL(resolve(process.argv[4]));      // (or a hosted copy's address: rosettagm.mjs)
let bad = 0;
const check = (ok, what) => { if (!ok) bad++; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };
const browser = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] }), errors = [];
const watch = (page) => { page.on('pageerror', (e) => errors.push(e.message)); page.on('console', (m) => m.type() === 'error' && !/ERR_|fonts\.g|Permissions-Policy/.test(m.text()) && errors.push(m.text())); return page; };
const text = (page, id) => page.textContent(`#${id}`);
const until = (page, id, re) => page.waitForFunction(([i, r]) => new RegExp(r).test(document.getElementById(i).textContent), [id, re.source], { timeout: 60000 });
const settled = (page) => page.waitForFunction(() => !document.getElementById('play').disabled);

{ // from the disk
  const context = await browser.newContext({ viewport: { width: 1100, height: 900 } }), page = watch(await context.newPage());
  const d = await SimFM1.start(wasm, {}, { id: ID });
  let queue = Promise.resolve();
  d.heard = (b) => { queue = queue.then(() => page.evaluate((x) => globalThis.midiIn(x), b)); };
  await page.exposeFunction('midiOut', (b) => d.take(b));
  await page.addInitScript(() => {
    globalThis.hadMidi = 'requestMIDIAccess' in navigator;
    const input = Object.assign(new EventTarget(), { id: 'i', name: 'MiniTraxFM FM-1', state: 'connected', open: async () => {}, onmidimessage: null });
    const output = { id: 'o', name: 'MiniTraxFM FM-1', state: 'connected', open: async () => {}, send: (b) => { midiOut([...b]); } };
    globalThis.midiIn = (b) => { const e = Object.assign(new Event('midimessage'), { data: Uint8Array.from(b) }); input.onmidimessage?.(e); input.dispatchEvent(e); };
    navigator.requestMIDIAccess = async () => ({ inputs: new Map([['i', input]]), outputs: new Map([['o', output]]) });
  });
  await page.goto(one.href);
  check(await page.evaluate(() => hadMidi && isSecureContext), 'opened from the disk, the browser offers Web MIDI');
  await page.setInputFiles('#file', pack);
  await page.waitForSelector('#songs .pick');
  await page.locator('#songs .pick').nth(0).click();
  await settled(page);
  check(await page.isVisible('#send') && !(await page.isVisible('#nousb')) && !(await page.isVisible('#getpage')), 'Send to the FM-1 is there');
  const seen = page.evaluate(() => new Promise((ok) => { const l = new Set(), t = setInterval(() => { l.add(document.getElementById('mtxstate').textContent.replace(/\d+%/, '')); if ([...l].some((x) => /^Done/.test(x))) { clearInterval(t); ok([...l]); } }, 5); }));
  await page.click('#send');
  await until(page, 'mtxstate', /^Done|stopped|not/);
  console.log('    ', (await Promise.race([seen, new Promise((r) => setTimeout(() => r(['(not Done)']), 2000))])).filter(Boolean).join(' / '));
  const first = d.fw.project(1), first0 = { backup: d.fw.backup() };
  check(first && !d.fw.project(2), `sent: ${first} in project 1`);
  // another song beside it
  await page.check('#advanced');
  await page.click('#keep summary');
  await page.click('#readfm1');
  await until(page, 'baseinfo', /From your|not|stopped/);
  await settled(page);
  check(/From your FM-1/.test(await text(page, 'baseinfo')), `read: ${await text(page, 'baseinfo')}`);
  const picks = () => page.locator('#places li').evaluateAll((l) => l.map((s) => (s.classList.contains('free') && s.querySelector('b') ? 'Keep ' : '') + ((s.querySelector('.pname')?.value ?? s.querySelector('b')?.textContent) ?? 'Empty')));
  const own = !/^Keep/.test((await picks())[0]), before2 = d.fw.project(2);       // (the same song again goes where it is, unless its name could be another's)
  console.log('     projects:', (await picks()).join(' | '));
  const before = d.fw.backup();
  await page.screenshot({ path: `${shots}/onefile.png`, fullPage: true });
  await page.click('#send');
  await until(page, 'mtxstate', /^Done|stopped|not/);
  check(d.fw.project(1) === first && (own ? d.fw.project(2) === before2 : d.fw.project(2)), `sent ${own ? 'over itself' : 'beside it'}: ${[1, 2, 3].map((k) => d.fw.project(k)).filter(Boolean).join(', ')}`);
  check(own || (/projects .*,/.test(await text(page, 'baseinfo')) && Buffer.compare(before, d.fw.backup())), `then: ${await text(page, 'baseinfo')}`);
  d.playing = true;
  await page.click('#send');
  await until(page, 'mtxstate', /playing/);
  await page.screenshot({ path: `${shots}/onefile-sent.png`, fullPage: true });
  d.playing = false;
  const [save] = await Promise.all([page.waitForEvent('download'), page.click('#basesave')]);
  await save.saveAs(`${shots}/backup.mtx`);
  check(Buffer.compare(readMtx(Uint8Array.from(readFileSync(`${shots}/backup.mtx`))).backup, d.fw.backup()) === 0, `a copy saved: ${save.suggestedFilename()}`);
  // a saved file on its own, on the SD version's page and with no pack
  const fresh = d.fw.backup();
  d.fw.restore(first0.backup);
  await page.reload();
  if (await page.isVisible('[name="version"][value="sd"]')) await page.check('[name="version"][value="sd"]');
  await page.setInputFiles('#file', `${shots}/backup.mtx`);
  await until(page, 'packinfo', /in project|can't/);
  check(/in project/.test(await text(page, 'packinfo')) && await page.isVisible('#send') && !(await page.isVisible('#s-size')) && !(await page.isVisible('#savemtx')), `a saved file: ${await text(page, 'packinfo')}`);
  await page.screenshot({ path: `${shots}/saved.png`, fullPage: true });
  await page.click('#send');
  await until(page, 'mtxstate', /^Done|stopped|not/);
  check(/^Done/.test(await text(page, 'mtxstate')) && Buffer.compare(fresh, d.fw.backup()) === 0, `sent: ${await text(page, 'mtxstate')}`);
  await page.click('#play');
  await until(page, 'playstate', /Playing|not start/);
  check(/Playing/.test(await text(page, 'playstate')), 'the emulator plays from the one file');
  await page.setInputFiles('#file', { name: 'bad.mtx', mimeType: 'application/octet-stream', buffer: Buffer.from('not a song, whatever its name') });
  await until(page, 'packinfo', /can't be used/);
  check(!(await page.isVisible('#send')), `a wrong file: ${await text(page, 'packinfo')}`);
  await page.setInputFiles('#file', pack);
  await page.waitForSelector('#songs .pick');
  await page.locator('#songs .pick').nth(0).click();
  await settled(page);
  check(await page.isVisible('#savemtx') && await page.isVisible('#s-size'), 'a pack after it: as before');
  await context.close();
}
{ // served, USB not allowed
  const types = { html: 'text/html', js: 'text/javascript', css: 'text/css', wasm: 'application/wasm', json: 'application/json' };
  const server = createServer(async (q, a) => {
    const path = q.url === '/' ? 'index.html' : q.url.slice(1);
    try { a.setHeader('content-type', types[path.split('.').pop()] ?? 'text/plain'); a.setHeader('permissions-policy', 'midi=()'); a.end(await readFile(new URL(path, site))); } catch { a.statusCode = 404; a.end(); }
  }).listen(0);
  await new Promise((ok) => server.once('listening', ok));
  const page = watch(await browser.newPage({ viewport: { width: 390, height: 800 } }));
  await page.goto(`http://localhost:${server.address().port}/`);
  await page.setInputFiles('#file', pack);
  await page.waitForSelector('#songs .pick');
  await page.locator('#songs .pick').nth(0).click();
  await settled(page);
  check(!(await page.isVisible('#send')) && await page.isVisible('#getpage'), `not allowed: ${await text(page, 'nousb')}`);
  const [save] = await Promise.all([page.waitForEvent('download'), page.click('#getpage')]);
  await save.saveAs(`${shots}/${save.suggestedFilename()}`);
  check(Buffer.compare(readFileSync(`${shots}/${save.suggestedFilename()}`), readFileSync(one)) === 0, `the page downloads itself: ${save.suggestedFilename()}`);
  check(!(await page.evaluate(() => document.documentElement.scrollWidth > innerWidth)), 'no sideways scroll on a phone');
  await page.locator('#s-usb').screenshot({ path: `${shots}/nousb-phone.png` });
  server.close();
}
check(!errors.length, `errors: ${errors.join('; ') || 'none'}`);
await browser.close();
process.exit(bad ? 1 : 0);
