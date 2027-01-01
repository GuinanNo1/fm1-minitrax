// SPDX-License-Identifier: MPL-2.0
// Renaming a project and hearing one from step 2, in a browser: node test/names.mjs PACK SHOTS_DIR   (a pack with two projects or more)
import { createServer } from 'node:http';
import { readFileSync } from 'node:fs';
import { readFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { readMtx, wasm } from './mtx.mjs';
import { Firmware } from '../site/js/firmware.js';
const { chromium } = createRequire('/')('playwright');
const [pack, shots] = process.argv.slice(2), site = new URL('../site/', import.meta.url);
let bad = 0;
const check = (ok, what) => { if (!ok) bad++; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };
const types = { html: 'text/html', js: 'text/javascript', css: 'text/css', wasm: 'application/wasm', json: 'application/json' };
const server = createServer(async (q, a) => {
  const path = q.url === '/' ? 'index.html' : q.url.slice(1);
  try { a.setHeader('content-type', types[path.split('.').pop()] ?? 'text/plain'); a.end(await readFile(new URL(path, site))); } catch { a.statusCode = 404; a.end(); }
}).listen(0);
await new Promise((ok) => server.once('listening', ok));
const browser = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] }), errors = [];
const page = await browser.newPage({ viewport: { width: 1100, height: 900 } });
page.on('pageerror', (e) => errors.push(e.message));
page.on('console', (m) => m.type() === 'error' && !/fonts\.g|ERR_/.test(m.text()) && errors.push(m.text()));
await page.addInitScript(() => {
  // every FM-1 that plays is measured too; louder(): the loudest it gets in a while
  const { connect } = AudioNode.prototype, on = new Set();
  AudioNode.prototype.connect = function (to, ...a) {
    if (this instanceof AudioWorkletNode) { const m = this.context.createAnalyser(); m.fftSize = 32768; connect.call(this, m); on.add(this); this.meter = m; }
    return connect.call(this, to, ...a);
  };
  const { disconnect } = AudioNode.prototype;
  AudioNode.prototype.disconnect = function (...a) { on.delete(this); return disconnect.apply(this, a); };
  globalThis.sounding = () => on.size;
  globalThis.louder = async (ms) => {
    let top = 0;
    for (const end = performance.now() + ms; performance.now() < end; await new Promise((r) => setTimeout(r, 300))) for (const n of on) { const d = new Float32Array(n.meter.fftSize); n.meter.getFloatTimeDomainData(d); for (const v of d) top = Math.max(top, Math.abs(v)); }
    return top;
  };
});
await page.goto(`http://localhost:${server.address().port}/`);
await page.setInputFiles('#file', pack);
await page.waitForSelector('#songs .pick');
const ready = async () => { await page.waitForTimeout(50); await page.waitForFunction(() => !document.getElementById('play').disabled); };
const said = () => page.textContent('#hearstate'), playing = () => page.waitForFunction(() => /^Playing|did not/.test(document.getElementById('hearstate').textContent), null, { timeout: 60000 });
const hears = page.locator('#songs .hear'), picks = page.locator('#songs .pick'), box = (k) => page.locator('#places .pname').nth(k);

const facts = await page.locator('#songs .pick').first().innerText();
check(/\d+ bars?\s+\d+ BPM\s+\d+ scenes?\s+\d+:\d\d/.test(facts), `the list says: ${facts.replace(/\s+/g, ' ')}`);
// hearing one before any is chosen
let t = Date.now();
await hears.nth(0).click();
await playing();
console.log(`     ready in ${((Date.now() - t) / 1000).toFixed(1)} s`);
const first = await page.evaluate(() => louder(8000));      // (one whose opening loop doesn't fit starts silent, and says so)
check(/^Playing/.test(await said()) && (first > 0.02 || /No room for/.test(await said())) && !(await page.locator('#places .pname').count()), `heard, nothing chosen: ${await said()}`);
await hears.nth(1).click();
check(await page.evaluate(() => sounding()) === 0, 'another one: the first stops');
await playing();
check(await page.evaluate(() => sounding()) === 1 && await page.locator('.hear.on').count() === 1, `one at a time: ${await said()}`);
await picks.nth(1).click();
await ready();
check(await page.evaluate(() => sounding()) === 1 && await page.locator('.hear.on').count() === 2, 'choosing it leaves it playing, its row shows so');
await page.locator('#places .hear').first().click();
check(await page.evaluate(() => sounding()) === 0 && !(await said()) && !(await page.locator('.hear.on').count()), 'pressed again: stopped');
await hears.nth(0).click();
await hears.nth(0).click();
await page.waitForTimeout(2500);
check(await page.evaluate(() => sounding()) === 0 && !(await said()), 'stopped before it was ready: stays quiet');
await picks.nth(0).click();
await ready();
await page.locator('#places .hear').first().click();
await playing();
const row = await page.locator('#songs .pick').first().innerText(), bars = /(\d+) bars?/;
check(bars.exec(row)[1] === bars.exec(await page.locator('#places li', { hasText: `Circuit project ${row.trim().split(/\s/)[0]},` }).innerText())[1], 'its bars are the converted song\'s');
check(await page.evaluate(() => louder(8000)) > 0.02, `from the pack: ${await said()}`);
await page.click('#play');
await page.waitForFunction(() => /Playing|not start/.test(document.getElementById('playstate').textContent));
check(await page.evaluate(() => sounding()) === 1 && !(await said()), 'Load and play takes over');
await hears.nth(0).click();
await playing();
check(await page.evaluate(() => sounding()) === 1 && !(await page.textContent('#playstate')), 'and the other way round');

// renaming
const own = await box(0).inputValue(), other = await box(1).inputValue();
await box(0).click();
await box(0).fill('');
await page.keyboard.type('My ', { delay: 60 });
await page.waitForTimeout(900);                        // (converted, and the list drawn again, while the box is typed in)
await ready();
await page.keyboard.type('tune-2!x', { delay: 60 });
check(await box(0).inputValue() === 'My tune-2!x', `typed on through a conversion: ${await box(0).inputValue()}`);
await page.keyboard.press('Enter');
check(await box(0).inputValue() === 'My tune-2x' && await page.evaluate(() => document.activeElement === document.querySelectorAll('#places .pname')[1]), `Enter goes to the next one; as the FM-1 shows it: ${await box(0).inputValue()}`);
await page.waitForTimeout(100);
await ready();
const file = async (name) => { const [d] = await Promise.all([page.waitForEvent('download'), page.click('#savemtx')]); await d.saveAs(`${shots}/${name}`); await ready(); const m = readMtx(Uint8Array.from(readFileSync(`${shots}/${name}`))), fw = await Firmware.start(wasm, m); return [fw.project(1), fw.project(2), d.suggestedFilename()]; };
let got = await file('named.mtx');
check(got[0] === 'My tune-2x' && got[1] === other, `in the file, as the firmware reads it: ${got.join(' | ')}`);
check((await page.locator('#playslot option').allInnerTexts())[0] === '1. My tune-2x', 'and in step 4');
await page.screenshot({ path: `${shots}/names.png`, fullPage: true });
await page.locator('#places [data-by="1"]').first().click();
await page.waitForTimeout(100);
await ready();
got = await file('moved.mtx');
check(got[1] === 'My tune-2x' && got[0] === other, `moved down, with its name: ${got.join(' | ')}`);
await box(1).fill('');
await box(1).blur();
check(await box(1).inputValue() === own, `emptied: ${await box(1).inputValue()} again`);
await page.waitForTimeout(100);
await ready();
got = await file('own.mtx');
check(got[1] === own, `in the file: ${got.join(' | ')}`);
await page.setViewportSize({ width: 390, height: 800 });
check(!(await page.evaluate(() => document.documentElement.scrollWidth > innerWidth)), 'no sideways scroll on a phone');
await page.locator('#s-song').screenshot({ path: `${shots}/names-phone.png` });
await page.setViewportSize({ width: 1100, height: 900 });

// the SD version, when the page offers it (MiniTraxFM 1.0 has none)
if (await page.isVisible('[name="version"][value="sd"]')) {
  await page.check('[name="version"][value="sd"]');
  await ready();
  await page.locator('#cardname .pname').fill('Card song');
  await page.locator('#cardname .pname').blur();
  await page.waitForTimeout(100);
  await ready();
  const [z] = await Promise.all([page.waitForEvent('download'), page.click('#save')]);
  check(/^Card song slot/.test(z.suggestedFilename()), `SD: ${z.suggestedFilename()}`);
  await hears.nth(1).click();
  await playing();
  check(await page.evaluate(() => louder(8000)) > 0.02, `SD: ${await said()}`);
  await page.locator('#s-card').screenshot({ path: `${shots}/names-card.png` });
}
check(!errors.length, `errors: ${errors.join('; ') || 'none'}`);
await browser.close();
server.close();
process.exit(bad ? 1 : 0);
