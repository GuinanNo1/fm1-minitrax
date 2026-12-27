// SPDX-License-Identifier: MPL-2.0
// The page in a browser with a real pack: node test/page.mjs PACK SHOTS_DIR [song]   (site/ served on its own port here)
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
const { chromium } = createRequire('/')('playwright');
const [pack, shots, song = '0'] = process.argv.slice(2), site = new URL('../site/', import.meta.url);
const types = { html: 'text/html', js: 'text/javascript', css: 'text/css', wasm: 'application/wasm', json: 'application/json' };
const server = createServer(async (q, a) => {
  const path = q.url === '/' ? 'index.html' : q.url.slice(1).split('?')[0];
  try { a.setHeader('content-type', types[path.split('.').pop()] ?? 'text/plain'); a.end(await readFile(new URL(path, site))); } catch { a.statusCode = 404; a.end(); }
}).listen(0);
await new Promise((ok) => server.once('listening', ok));
const browser = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] }), errors = [];
const page = await browser.newPage({ viewport: { width: 1100, height: 900 }, colorScheme: process.env.DARK ? 'dark' : 'light' });
page.on('pageerror', (e) => errors.push(e.message));
page.on('console', (m) => m.type() === 'error' && !/fonts\.g|ERR_/.test(m.text()) && errors.push(m.text()));
if (process.env.KIND) await page.addInitScript((v) => { if (!localStorage.getItem('circuit2fm1-version')) localStorage.setItem('circuit2fm1-version', v); }, process.env.KIND);
await page.goto(`http://localhost:${server.address().port}/`);
await page.setInputFiles('#file', pack);
await page.waitForSelector('#songs button');
await page.locator('#songs button').nth(+song).click();
const ready = () => page.waitForFunction(() => !document.getElementById('play').disabled);
const settle = async () => { await page.waitForTimeout(50); await ready(); };
const play = async (what) => {
  await page.click('#play');
  await page.waitForFunction(() => /Playing|not start/.test(document.getElementById('playstate').textContent));
  await page.waitForTimeout(3000);
  console.log(`play (${what}):`, await page.textContent('#playstate'));
  console.log('sizes:', (await page.locator('.is-standard #room, .is-sd #meters div').allInnerTexts()).join(' | ').replaceAll('\n', ' '));
};
const sideways = () => page.evaluate(() => document.documentElement.scrollWidth > innerWidth);
await ready();
// the standard version
await play('standard');
await page.screenshot({ path: `${shots}/standard.png`, fullPage: true });
const file = async (path) => { const [d] = await Promise.all([page.waitForEvent('download'), page.click('#savemtx')]); await d.saveAs(path); await page.waitForFunction(() => !document.getElementById('savemtx').disabled); return d.suggestedFilename(); };
console.log('saved:', await file(`${shots}/song.mtx`));
if (await page.locator('#songs button').count() > 1) {
  const other = +song ? 0 : 1;
  await page.locator('#songs button').nth(other).click();
  await settle();
  console.log('two songs:', await file(`${shots}/two.mtx`), (await page.locator('#room b, #meters:not(.sd) b, .is-sd #meters b').allInnerTexts()).join(', '));
}
const packed = async () => (await page.locator('#places li').allInnerTexts()).map((x) => x.replaceAll('\n', ' '));
console.log('the pack:', await packed(), await page.textContent('#room'));
await page.screenshot({ path: `${shots}/pack.png`, fullPage: true });
await page.check('#advanced');
await page.click('#keep summary');
await page.setInputFiles('#basefile', `${shots}/song.mtx`);
await page.waitForFunction(() => document.getElementById('baseinfo').textContent);
await settle();
console.log('kept:', await page.textContent('#baseinfo'), '|', await page.textContent('#replaces'), '| picked:', await packed());
await play('beside the kept song');
await page.selectOption('#rate', '16000');
await settle();
console.log('at 16 kHz:', (await page.locator('#room b, #meters:not(.sd) b, .is-sd #meters b').allInnerTexts()).join(', '));
if (await page.locator('#sounds select').count()) { await page.locator('#sounds select').first().selectOption('39'); await settle(); console.log('MIDI sound:', (await page.locator('#notes li').allInnerTexts()).filter((x) => /instrument/.test(x)).join(' ')); }
await page.setViewportSize({ width: 390, height: 800 });
console.log('sideways scroll on a phone:', await sideways());
await page.screenshot({ path: `${shots}/standard-phone.png`, fullPage: true });
await page.setViewportSize({ width: 1100, height: 900 });
await page.uncheck('#advanced');
// the SD version
await page.check('[name="version"][value="sd"]');
await settle();
await play('SD');
await page.screenshot({ path: `${shots}/sd.png`, fullPage: true });
const [d] = await Promise.all([page.waitForEvent('download'), page.click('#save')]);
await d.saveAs(`${shots}/song.zip`);
if (await page.isVisible('#saveall')) {
  const [w] = await Promise.all([page.waitForEvent('download', { timeout: 60000 }), page.click('#saveall')]);
  await w.saveAs(`${shots}/pack.zip`);
  await page.waitForFunction(() => /in slots/.test(document.getElementById('savestate').textContent));
  console.log('whole pack:', await page.textContent('#savestate'));
}
await page.check('#advanced');
await page.check('#trim');
await page.waitForFunction(() => !document.getElementById('play').disabled);
console.log('cut:', (await page.locator('#room b, #meters:not(.sd) b, .is-sd #meters b').allInnerTexts()).join(', '));
await page.locator('#samples input').first().uncheck();
await page.waitForFunction(() => !document.getElementById('play').disabled);
await page.setViewportSize({ width: 390, height: 800 });
console.log('sideways scroll on a phone:', await sideways());
await page.screenshot({ path: `${shots}/sd-phone.png`, fullPage: true });
console.log('errors:', errors);
await browser.close(); server.close();
process.exit(errors.length ? 1 : 0);
