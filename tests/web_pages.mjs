// SPDX-License-Identifier: MPL-2.0
// The web pages (tools/make_pages.py) opened from the disk in a browser: every page and link, the emulator with its demo
// pack, a pack of one's own, and the installer with its firmware read.
//   node tests/web_pages.mjs SITE_DIR [SHOTS_DIR]      (Playwright)
import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { createRequire } from "node:module";
import { dirname, join, resolve } from "node:path";
import { tmpdir } from "node:os";
const { chromium } = createRequire(import.meta.url)("playwright");
const site = resolve(process.argv[2]), shots = process.argv[3];
let bad = 0;
const check = (ok, what) => { console.log(`  ${ok ? "ok  " : "FAIL"} ${what}`); if (!ok) bad++; };
const url = (p) => "file://" + join(site, p);
const PAGES = ["index.html", "emu/index.html", "install/index.html", "guide/index.html", "mirror/index.html", "backup/index.html", "licences/index.html"];

const browser = await chromium.launch({ args: ["--autoplay-policy=no-user-gesture-required"] });
await Promise.all([[1280, 900, ""], [390, 844, "-phone"]].map(async ([width, height, tag]) => {
  const page = await browser.newPage({ viewport: { width, height } });
  for (const p of PAGES) {
    const errors = [];
    const on = (e) => errors.push(String(e.message || e)), con = (m) => { if (m.type() === "error") errors.push(m.text()); };
    page.on("pageerror", on); page.on("console", con);
    await page.goto(url(p));
    await page.waitForTimeout(400);
    const wide = await page.evaluate(() => document.documentElement.scrollWidth - innerWidth);
    check(!errors.length && wide <= 0, `${p}${tag}: no errors, fits ${errors.join("; ").slice(0, 300)} ${wide > 0 ? `${wide} px too wide` : ""}`);
    if (!tag) {
      const links = await page.$$eval("a[href], link[href], img[src]", (l) => l.map((a) => a.href || a.src));
      const gone = links.filter((l) => l.startsWith("file:")).filter((l) => { const f = decodeURI(new URL(l).pathname); return !existsSync(f) || f.endsWith("/"); });
      check(!gone.length, `${p}: its links lead to files ${gone}`);
      check(!/\bsongs?\b/i.test(await page.innerText("body")), `${p}: says Project, not song`);
    }
    if (shots) await page.screenshot({ path: `${shots}/${p.replace("/index.html", "").replace(".html", "")}${tag}.png`, fullPage: true });
    page.off("pageerror", on); page.off("console", con);
  }
  await page.close();
}));

const page = await browser.newPage({ viewport: { width: 1280, height: 900 } });
page.setDefaultTimeout(8000);
const frame = () => page.evaluate(() => { const c = document.getElementById("screen"), d = c.getContext("2d").getImageData(0, 0, c.width, c.height).data; let h = 0; for (let i = 0; i < d.length; i += 97) h = (h * 31 + d[i]) >>> 0; return h; });
const objects = () => page.evaluate(() => Object.keys(JSON.parse(localStorage.getItem("minitrax-emu-store") || "{}")).length);
const start = async () => {
  await page.click("#go");
  await page.waitForFunction(() => document.getElementById("start").hidden, null, { timeout: 20000 });
  await page.waitForTimeout(4200);
};
await page.addInitScript(() => {               // hear it: the loudest sample at the way out
  const connect = AudioNode.prototype.connect;
  AudioNode.prototype.connect = function (to, ...a) {
    if (to instanceof AudioDestinationNode) { const an = this.context.createAnalyser(); connect.call(this, an); window.an = an; }
    return connect.call(this, to, ...a);
  };
  window.loud = async (ms) => { let m = 0; const b = new Float32Array(2048), t = performance.now(); while (performance.now() - t < ms) { window.an.getFloatTimeDomainData(b); for (const v of b) m = Math.max(m, Math.abs(v)); await new Promise((r) => setTimeout(r, 30)); } return m; };
});
await page.goto(url("emu/index.html"));
await start();
check((await page.textContent("#status")).startsWith("On"), "the emulator is on");
const before = await frame(), quiet = await page.evaluate(() => window.loud(300));
if (shots) await page.locator(".devicebox").screenshot({ path: `${shots}/emu-on.png` });
const tap = async (name) => { await page.getByRole("button", { name: new RegExp(`^${name}(,|$)`) }).first().press("Enter", { delay: 90 }); await page.waitForTimeout(250); };
await tap("PLAY");
const loud = await page.evaluate(() => window.loud(3000));
check(quiet < 0.01 && loud > 0.05, `PLAY makes sound: ${loud.toFixed(2)}, before it ${quiet.toFixed(3)}`);
if (shots) await page.locator(".devicebox").screenshot({ path: `${shots}/emu-playing.png` });
await tap("HOME");
check(await frame() !== before, "HOME changes the screen");
if (shots) await page.locator(".devicebox").screenshot({ path: `${shots}/emu-home.png` });
await tap("PLAY");
// a pack of one's own: here the demo's file, over what is there
const demo = await page.evaluate(() => globalThis.MT_DEMO), f = join(tmpdir(), "own.mtxpack");
writeFileSync(f, Buffer.from(demo, "base64"));
await Promise.all([page.waitForEvent("load"), page.setInputFiles('input[accept=".mtxpack,.mtx"]', f)]);
check(await objects() > 2, `a pack of one's own is kept: ${await objects()} objects`);
await start();
await tap("PLAY");
check(await page.evaluate(() => window.loud(3000)) > 0.05, "and it plays");
await tap("PLAY");
await page.click("#reset");
await Promise.all([page.waitForEvent("load"), page.click("#reset")]);
check(await objects() === 0, "Factory reset forgets it");
await start();
await tap("PLAY");
check(await page.evaluate(() => window.loud(3000)) > 0.05, "and brings the demo pack back");
// the installer: with a firmware in it, ready to press; its file is the one it says
await page.goto(url("install/index.html"));
await page.waitForTimeout(800);
if (await page.$("#go")) check(await page.isEnabled("#go"), `the installer has read its firmware: ${await page.textContent("#status")}`);
else console.log("  --   no firmware in this copy's installer");
if (await page.$("#go")) {                       // m-bootloader: offered, never chosen beforehand, its warning beside it
  await page.waitForSelector("#mbootopt:not([hidden])");
  check(!(await page.isChecked("#mboot")), "m-bootloader is offered, and off");
  check(/doesn't need it.*late 2026/.test(await page.textContent("#mbootopt")), "with its warning");
}
if (existsSync(join(site, "install/before.html"))) {
  check(await page.$('a[href="before.html"]'), "the installer leads to the version before");
  await page.goto(url("install/before.html"));
  await page.waitForTimeout(800);
  check(await page.isEnabled("#go"), `and that page has read its own: ${await page.textContent("#status")}`);
}
await browser.close();
// the demo's data area is as big as the firmware's
const st = new Proxy({}, { get: () => () => 0 }), html = readFileSync(join(site, "emu/index.html"), "utf8");
const { instance: { exports: x } } = await WebAssembly.instantiate(Buffer.from(/const MT_WASM = "([^"]+)"/.exec(html)[1], "base64"), { wasi_snapshot_preview1: st, env: st });
const own = readFileSync(join(dirname(new URL(import.meta.url).pathname), "../app/web/emu/app.js"), "utf8"), num = (n) => Number(new RegExp(`${n} = (\\w+)`).exec(own)[1]);
check(num("AREA_BASE") === x.web_data_base() && num("AREA_LEN") === x.web_data_len(), "app.js knows the data area");
console.log(bad ? `${bad} failed` : "all pages well");
process.exit(bad ? 1 : 0);
