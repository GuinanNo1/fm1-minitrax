// SPDX-License-Identifier: MPL-2.0
// Each sample's quality on the page: set by hand, compared by ear, made to fit: node test/quality.mjs PACK SHOTS_DIR [KIND]
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
const { chromium } = createRequire('/')('playwright');
const [pack, shots, kind = ''] = process.argv.slice(2), site = new URL('../site/', import.meta.url), errors = [];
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
await page.addInitScript(() => {                        // what is played: each buffer's rate, length, and its high part
  const start = AudioBufferSourceNode.prototype.start; window.played = [];
  AudioBufferSourceNode.prototype.start = function (...a) {
    const x = this.buffer.getChannelData(0); let all = 0, high = 0;
    for (let i = 1; i < x.length; i++) { all += x[i] ** 2; high += (x[i] - x[i - 1]) ** 2; }
    window.played.push({ rate: this.buffer.sampleRate, secs: this.buffer.duration, rms: Math.sqrt(all / x.length), high: high / all * this.buffer.sampleRate ** 2 });
    return start.apply(this, a);
  };
});
await page.goto(`http://localhost:${server.address().port}/`);
if (kind) await page.check(`input[value=${kind}]`);
await page.setInputFiles('#file', pack);
await page.waitForSelector('#songs .pick');
const settled = async () => { await page.waitForTimeout(300); await page.waitForFunction(() => !document.getElementById('play').disabled, null, { timeout: 60000 }); };
const last = page.locator('#songs .pick').last();
if (await last.getAttribute('aria-pressed') !== 'true') await last.click();
await settled();
const room = () => page.textContent('#room'), used = async () => parseFloat(/room: ([\d.]+)/.exec(await room())[1]);
check(await page.evaluate(() => document.body.classList.contains('simple')) && await page.locator('#samples .tone select').first().isVisible(), 'in Simple too');
console.log(`     at the start: ${await room()}`);

const li = page.locator('#samples li:has(.tone)').first(), slot = await li.getAttribute('data-slot'), one = page.locator(`#samples li[data-slot="${slot}"]`), select = one.locator('select'), size = one.locator('.size small');
const before = [await used(), await size.textContent()];
await select.focus(); await select.selectOption('8000'); await settled();
check(await size.textContent() !== before[1], `one at 8 kHz: ${before[1]} to ${await size.textContent()}, all ${before[0]} to ${await used()} KB`);
check(await page.evaluate((k) => document.activeElement?.closest('li')?.dataset.slot === k, slot), 'the choice keeps the focus');
const hear = async (r) => { await select.selectOption(r); await settled(); await page.evaluate(() => { window.played = []; }); await one.locator('.hear').click(); await page.waitForFunction(() => window.played.length > 1); return page.evaluate(() => window.played); };
const low = await hear('8000');
await page.waitForTimeout(700); const high = await hear('32000');
check(Math.abs(low[0].secs - low[1].secs) < 0.005, `heard as long as the original: ${low[0].secs.toFixed(3)}, ${low[1].secs.toFixed(3)} s`);
const level = 20 * Math.log10(high[0].rms / high[1].rms);     // (a hat's highest part is lost at any quality)
check(level < 0.3 && level > -3, `as loud at 32 kHz: ${(20 * Math.log10(high[0].rms / high[1].rms)).toFixed(2)} dB; at 8 kHz ${(20 * Math.log10(low[0].rms / low[1].rms)).toFixed(2)} dB`);
check(low[0].high <= high[0].high * 1.02, `duller at 8 kHz: ${Math.sqrt(low[0].high).toFixed(0)}, 32 kHz ${Math.sqrt(high[0].high).toFixed(0)}, original ${Math.sqrt(low[1].high).toFixed(0)}`);
// over to the original while it plays: no new start
const long = await page.evaluate(() => { const x = [...document.querySelectorAll('#samples li:has(.tone)')].sort((a, b) => parseFloat(b.querySelector('.size').textContent) - parseFloat(a.querySelector('.size').textContent))[0]; return x.dataset.slot; });
const l = page.locator(`#samples li[data-slot="${long}"]`);
await page.waitForTimeout(500); await page.evaluate(() => { window.played = []; });
await l.locator('.hear').click(); await page.waitForFunction(() => window.played.length === 2);
await l.locator('.tone button').click();
check(await page.evaluate(() => window.played.length) === 2 && /\bon\b/.test(await l.locator('.tone button').getAttribute('class') ?? ''), 'over to the original where it is');
await l.locator('.tone button').click();
check(!/\bon\b/.test(await l.locator('.tone button').getAttribute('class') ?? ''), 'and stopped');

await page.click('#unfit'); await settled();
check(await used() === before[0], 'back to normal');
const t = Date.now(); await page.click('#fit'); await page.waitForFunction(() => !document.getElementById('fit').disabled, null, { timeout: 60000 }); await settled();
check(/All .* fit/.test(await room()), `made to fit in ${((Date.now() - t) / 1000).toFixed(1)} s: ${await room()} ${await page.textContent('#fitstate')}`);
console.log(`     ${(await page.evaluate(() => [...document.querySelectorAll('#samples li:has(.tone)')].map((x) => `${x.querySelector('b').textContent} ${x.querySelector('input').checked ? x.querySelector('select').value : 'out'}`))).join(', ')}`);
await page.locator('.fitting').scrollIntoViewIfNeeded(); await page.screenshot({ path: `${shots}/quality.png` });
await page.click('#play'); await page.waitForFunction(() => /Playing/.test(document.getElementById('playstate').textContent), null, { timeout: 30000 });
await page.setViewportSize({ width: 375, height: 800 }); await page.waitForTimeout(200);
check(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), 'no sideways scroll on a phone');
await page.locator('#samples').scrollIntoViewIfNeeded(); await page.locator('#samples').screenshot({ path: `${shots}/quality-phone.png` });
check(!errors.length, `errors: ${errors.join(', ') || 'none'}`);
await browser.close(); server.close();
process.exit(bad ? 1 : 0);
