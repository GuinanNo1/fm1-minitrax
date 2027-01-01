// SPDX-License-Identifier: MPL-2.0
// A Circuit Rhythm pack on the page: a track each, then shared, heard, saved and opened again: node test/rhythmpage.mjs PACK SHOTS_DIR
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { readBase, wasm } from './mtx.mjs';
const { chromium } = createRequire('/')('playwright');
const [pack, shots] = process.argv.slice(2), site = new URL('../site/', import.meta.url), errors = [];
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
await page.goto(`http://localhost:${server.address().port}/`);
await page.setInputFiles('#file', pack);
await page.waitForSelector('#songs .pick');
const settled = async () => { await page.waitForTimeout(300); await page.waitForFunction(() => !document.getElementById('play').disabled, null, { timeout: 60000 }); };
const last = page.locator('#songs .pick').last();
if (await last.getAttribute('aria-pressed') !== 'true') await last.click();
await settled();
const saved = async (name) => { const [d] = await Promise.all([page.waitForEvent('download'), page.click('#savemtx')]); await d.saveAs(`${shots}/${name}`); return readBase(new Uint8Array(readFileSync(`${shots}/${name}`)), wasm); };
const notes = () => page.textContent('#notes'), screen = async (n) => { await page.locator('#device').screenshot({ path: `${shots}/${n}` }); };
check(await page.isVisible('#tracksets') && !/some share/.test(await notes()), `a track each: ${(await page.textContent('#packinfo')).trim()}`);
check((await saved('own.mtxpack')).own, 'saved: marked as needing eight kits');
await page.click('#play'); await page.waitForFunction(() => /Playing/.test(document.getElementById('playstate').textContent)); await page.waitForTimeout(1500);
await screen('rhythm-own.png');
await page.screenshot({ path: `${shots}/rhythm.png`, fullPage: true });
await page.selectOption('#tracksets', 'shared'); await settled();
check(!(await saved('shared.mtxpack')).own, `shared: ${/This song uses[^.]*\./.exec(await notes())?.[0] ?? 'four tracks or fewer'}`);
await page.click('#play'); await page.waitForTimeout(2500); await screen('rhythm-shared.png');
await page.setInputFiles('#file', `${shots}/own.mtxpack`); await settled();
check(/in project 1/.test(await page.textContent('#packinfo')), `opened again: ${await page.textContent('#packinfo')}`);
await page.setInputFiles('#file', pack); await page.waitForSelector('#songs .pick');
if (await page.isVisible('input[value=sd]')) { await page.check('input[value=sd]'); await page.waitForTimeout(300); check(!(await page.isVisible('#tracksets')), 'SD: always shared, no choice'); }
check(!errors.length, `errors: ${errors.join(', ') || 'none'}`);
await browser.close(); server.close();
process.exit(bad ? 1 : 0);
