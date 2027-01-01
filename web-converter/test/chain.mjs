// SPDX-License-Identifier: MPL-2.0
// Projects saved with several scenes and no scene chain, on the page: said, offered under Advanced, chained and back.
//   node test/chain.mjs PACK SHOTS_DIR [PROJECT]      (PACK: with such a project, PROJECT (from 1) in it; without any, that nothing is offered)
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { loadPack } from '../site/js/pack.js';
import { Firmware } from '../site/js/firmware.js';
import { readMtx, wasm } from './mtx.mjs';
const { chromium } = createRequire('/')('playwright');
const [path, shots, slot] = process.argv.slice(2), site = new URL('../site/', import.meta.url), errors = [];
let bad = 0;
const check = (ok, what) => { if (!ok) bad++; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };
const types = { html: 'text/html', js: 'text/javascript', css: 'text/css', wasm: 'application/wasm', json: 'application/json' };
const server = createServer(async (q, a) => {
  const file = q.url === '/' ? 'index.html' : q.url.slice(1);
  try { a.setHeader('content-type', types[file.split('.').pop()] ?? 'text/plain'); a.end(await readFile(new URL(file, site))); } catch { a.statusCode = 404; a.end(); }
}).listen(0);
await new Promise((ok) => server.once('listening', ok));
const pack = await loadPack(Uint8Array.from(readFileSync(path)).buffer, 'x');
// from the pack itself: stored scenes, and those its chain takes in
const stored = (p) => p.ncs.scenes.flatMap((s, i) => (s.flags ? [i] : [])), inChain = (p) => { const { start: a, end: b } = p.ncs.sceneChain; return stored(p).filter((i) => i >= Math.min(a, b) && i <= Math.max(a, b)); };
const want = pack.projects.filter((p) => stored(p).length > 1 && inChain(p).length < 2);
const browser = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] }), page = await browser.newPage({ viewport: { width: 1100, height: 900 } });
page.on('pageerror', (e) => errors.push(e.message));
await page.goto(`http://localhost:${server.address().port}/`);
await page.setInputFiles('#file', path);
await page.waitForSelector('#songs .pick');
const settled = async () => { await page.waitForTimeout(400); await page.waitForFunction(() => !document.getElementById('play').disabled && [...document.querySelectorAll('#songs .need')].every((x) => x.textContent), null, { timeout: 60000 }); };
check(!(await page.isVisible('#unchained')), 'not in Simple');
await page.locator('.modeswitch').click();
check(await page.locator('#chains label').count() === want.length && await page.isVisible('#unchained') === want.length > 0, `offered: ${want.length ? (await page.locator('#chains label').allTextContents()).join(' | ') : 'none, as it should be'}`);
if (want.length) {
  const p = want.find((x) => x.slot === slot - 1) ?? want[0], i = pack.projects.indexOf(p), k = want.indexOf(p), n = stored(p).length, card = page.locator('#songs .pick').nth(i), box = page.locator('#chains input').nth(k);
  if (await card.getAttribute('aria-pressed') !== 'true') await card.click();
  await settled();
  const facts = () => card.locator('.facts').innerText(), notes = () => page.textContent('#notes');
  // what the FM-1's firmware has in the song: its slots, played back from the file saved
  const bars = async (name) => { const [d] = await Promise.all([page.waitForEvent('download'), page.click('#savemtx')]); await d.saveAs(`${shots}/${name}`); await settled(); const m = readMtx(Uint8Array.from(readFileSync(`${shots}/${name}`))); await Firmware.start(wasm, m); return m.backup; };
  const before = [await facts(), await notes(), await bars('one.mtxpack')];
  check(before[0].includes(`1 of ${n} chained`) && /saved without a scene chain/.test(before[1]), `said: ${before[0].replace(/\s+/g, ' ')}; ${/(Both|All \d+) scenes are here.*?another\./.exec(before[1])?.[0]}`);
  await box.check(); await settled();
  const after = [await facts(), await notes(), await bars('all.mtxpack')];
  check(after[0].includes(`${n} scenes`) && !/1 of/.test(after[0]) && !/without a scene chain/.test(after[1]), `chained: ${after[0].replace(/\s+/g, ' ')}; notes: ${after[1]}`);
  check(Buffer.compare(Buffer.from(before[2]), Buffer.from(after[2])) !== 0, 'the file has another scene chain');
  await page.locator('#unchained').scrollIntoViewIfNeeded(); await page.screenshot({ path: `${shots}/chain.png` });
  await page.click('#play'); await page.waitForFunction(() => /Playing/.test(document.getElementById('playstate').textContent), null, { timeout: 30000 });
  await page.locator('.modeswitch').click();
  check(/1 setting you changed/.test(await page.textContent('#modechanged')), 'back in Simple: said to be still applied');
  await page.locator('.modeswitch').click();
  await box.uncheck(); await settled();
  check(await facts() === before[0] && Buffer.compare(Buffer.from(before[2]), Buffer.from(await bars('back.mtxpack'))) === 0, 'unticked: as before, byte for byte');
  // a smaller pack: the scenes outside the chain left out, and back
  const small = page.locator('#chainonly'), used = () => page.locator('#room').innerText();
  check(await page.isVisible('#smaller') && !(await small.isChecked()), 'smaller pack: offered, off to begin with');
  const full = await used();
  await small.check(); await settled();
  const left = await bars('small.mtxpack');
  check(/Left out, as they are not in the scene chain: scene/.test(await notes()) && await used() !== full, `smaller: ${full.replace(/\s+/g, ' ')} -> ${(await used()).replace(/\s+/g, ' ')}; ${/Left out, as[^]*?Advanced\./.exec(await notes())?.[0]}`);
  check(Buffer.compare(Buffer.from(before[2]), Buffer.from(left)) !== 0, 'smaller: another file');
  await page.locator('#smaller').scrollIntoViewIfNeeded(); await page.screenshot({ path: `${shots}/smaller.png` });
  await page.setInputFiles('#file', []); await page.setInputFiles('#file', path); await page.waitForSelector('#songs .pick'); await page.waitForTimeout(1500);
  if (await card.getAttribute('aria-pressed') !== 'true') await card.click();
  await settled();
  check(await small.isChecked() && /Left out, as/.test(await notes()), 'smaller: still on for a pack opened after');
  await small.uncheck(); await settled();
  check(Buffer.compare(Buffer.from(before[2]), Buffer.from(await bars('back2.mtxpack'))) === 0, 'smaller off: as before, byte for byte');
  await page.setViewportSize({ width: 375, height: 800 });
  check(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), 'no sideways scroll on a phone');
}
check(!errors.length, `errors: ${errors.join(', ') || 'none'}`);
await browser.close(); server.close();
process.exit(bad ? 1 : 0);
