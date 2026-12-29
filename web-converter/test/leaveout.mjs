// SPDX-License-Identifier: MPL-2.0
// Samples left out on the page: silent, their room free at once, the song playing starts again without them, and all put back:
//   node test/leaveout.mjs PACK SHOTS_DIR [sd]      (a Rhythm pack, whose songs are samples only: with all left out, silence)
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { keptOf, readMtx } from './mtx.mjs';
const { chromium } = createRequire('/')('playwright');
const [pack, shots, sd] = process.argv.slice(2), site = new URL('../site/', import.meta.url), errors = [];
let bad = 0;
const check = (ok, what) => { if (!ok) bad++; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };
const types = { html: 'text/html', js: 'text/javascript', css: 'text/css', wasm: 'application/wasm', json: 'application/json' };
const server = createServer(async (q, a) => {
  const path = q.url === '/' ? 'index.html' : q.url.slice(1);
  try { a.setHeader('content-type', types[path.split('.').pop()] ?? 'text/plain'); a.end(await readFile(new URL(path, site))); } catch { a.statusCode = 404; a.end(); }
}).listen(0);
await new Promise((ok) => server.once('listening', ok));
const browser = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] }), page = await browser.newPage({ viewport: { width: 1100, height: 900 } });
page.on('pageerror', (e) => errors.push(e.message));
await page.addInitScript(() => {                        // every FM-1 that plays is measured; made: how many there were
  const { connect, disconnect } = AudioNode.prototype, on = new Set();
  globalThis.made = 0;
  const { start } = AudioBufferSourceNode.prototype; globalThis.starts = 0;
  AudioBufferSourceNode.prototype.start = function (...a) { globalThis.starts++; return start.apply(this, a); };
  AudioNode.prototype.connect = function (to, ...a) {
    if (this instanceof AudioWorkletNode && !this.meter) { this.meter = this.context.createAnalyser(); this.meter.fftSize = 32768; connect.call(this, this.meter); on.add(this); globalThis.made++; }
    return connect.call(this, to, ...a);
  };
  AudioNode.prototype.disconnect = function (...a) { on.delete(this); return disconnect.apply(this, a); };
  globalThis.louder = async (ms) => {
    let top = 0;
    for (const end = performance.now() + ms; performance.now() < end; await new Promise((r) => setTimeout(r, 300))) for (const n of on) { const d = new Float32Array(n.meter.fftSize); n.meter.getFloatTimeDomainData(d); for (const v of d) top = Math.max(top, Math.abs(v)); }
    return top;
  };
});
await page.goto(`http://localhost:${server.address().port}/`);
if (sd) await page.check('input[value=sd]');
await page.setInputFiles('#file', pack);
await page.waitForSelector('#songs .pick');
const settled = async () => { await page.waitForTimeout(400); await page.waitForFunction(() => !document.getElementById('play').disabled, null, { timeout: 60000 }); };
const first = page.locator('#songs .pick').first();
if (await first.getAttribute('aria-pressed') !== 'true') await first.click();
await settled();
// every sample can be heard where it is chosen: in the song, left out, or without room
const hears = async (li, what) => {
  await page.evaluate(() => { globalThis.starts = 0; }); await li.locator('.hear').click(); await page.waitForFunction(() => globalThis.starts > 0, null, { timeout: 20000 }).catch(() => {});
  check(await page.evaluate(() => globalThis.starts) > 0 && !(await li.locator('.hear').isDisabled()), what); await page.waitForTimeout(100);
  if (await li.locator('.hear.on').count()) await li.locator('.hear').click();
};
const full = page.locator('#samples li', { hasText: "Doesn't fit" });
if (await full.count()) { await hears(full.first(), "one that doesn't fit can be heard"); await page.click('#fit'); await page.waitForFunction(() => !document.getElementById('fit').disabled, null, { timeout: 60000 }); await settled(); }
const now = () => page.textContent('#roomnow'), used = async () => parseFloat(await now()), playing = () => page.waitForFunction(() => /^Playing/.test(document.getElementById('hearstate2').textContent), null, { timeout: 60000 });
const boxes = page.locator('#samples input:enabled'), n = await boxes.count(), start = await now(), gone = +(/(\d+) samples? left out/.exec(start)?.[1] ?? 0);      // (gone: those Make them all fit has no room for)
console.log(`     ${n} samples: ${start || '(SD)'}`);
await page.selectOption('#order', 'long');
const secs = await page.locator('#samples .size').evaluateAll((l) => l.map((x) => parseFloat(x.textContent) || 0));
check(secs.every((v, i) => !i || v <= secs[i - 1]), `longest first: ${secs.slice(0, 4).join(', ')} s`);
await page.click('#hearsong'); await playing();
const loud = await page.evaluate(() => louder(3000)), made = await page.evaluate(() => globalThis.made);
check(loud > 0.02, `the song sounds: ${loud.toFixed(3)}`);
const at = await page.locator('#samples li:not(.off)').first().getAttribute('data-slot'), name = await page.locator('#samples li:not(.off) b').first().textContent();
await page.locator('#samples li:not(.off) input').first().uncheck(); await settled(); await playing();
check(await page.evaluate(() => globalThis.made) > made && new RegExp(`\\b${gone + 1} samples? left out`).test(await now()), `"${name}" left out while it plays: it starts again; ${await now()}`);
check(/Left out, so its hits are silent/.test(await page.locator(`#samples li[data-slot="${at}"]`).textContent()), 'its row says so');
if (!sd) {
  for (const b of await boxes.all()) if (parseFloat(await b.evaluate((x) => x.closest('li').querySelector('.size').textContent)) > 1.5) await b.uncheck();
  await settled();
  check(await used() < parseFloat(start), `the long ones left out: ${await now()} (was ${start})`);
  await page.locator('.samplebar').evaluate((x) => x.scrollIntoView()); await page.mouse.wheel(0, 300); await page.waitForTimeout(300);
  await page.screenshot({ path: `${shots}/leaveout.png` });
}
for (const b of await boxes.all()) if (await b.isChecked()) await b.uncheck();
await settled(); await playing(); await page.waitForTimeout(500);
const none = await page.evaluate(() => louder(3000));
check(none < 0.002, `all left out: ${none.toFixed(4)}, ${await now()}`);
if (!sd) {
  const [d] = await Promise.all([page.waitForEvent('download'), page.click('#savemtx')]); await d.saveAs(`${shots}/none.mtxpack`);
  const { bank } = readMtx(Uint8Array.from(readFileSync(`${shots}/none.mtxpack`)));
  check(!bank || !keptOf(bank).length, 'and none in the file for the FM-1');
}
await page.click('#hearsong'); await hears(page.locator('#samples li.off').first(), 'one left out can be heard');
check(await page.textContent('#hearstate2') === '', 'stopped');
await page.click('#allin'); await settled();
check(!/left out/.test(await now()) && (gone || await now() === start) && await page.locator('#samples input:checked').count() === n, `all put back: ${await now()}`);
await page.setViewportSize({ width: 375, height: 800 });
check(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), 'no sideways scroll on a phone');
await page.locator('.samplebar').evaluate((x) => x.scrollIntoView()); await page.screenshot({ path: `${shots}/leaveout-phone.png` });
check(!errors.length, `errors: ${errors.join(', ') || 'none'}`);
await browser.close(); server.close();
process.exit(bad ? 1 : 0);
