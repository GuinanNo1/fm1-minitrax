// SPDX-License-Identifier: MPL-2.0
// MiniTraxFM's own part of fm1-base's emulator page (LOOM-8's, with "Load a pack" and the demo pack: below) (base/web/emu/index.html; fm1-base's build loads it as app_own.js
// beside the emulator's parts, when the emulator is switched on). It works through the page's own names (KEYMAP,
// holdDown, turn, knobs, buttons, shortcuts, controls, node): the projects saved by the earlier page, what each
// control does on hover, and LOOM-8's computer keys: Space PLAY, Enter REC, / SEQ, as everywhere on the page, not
// only on the panel. A control reached with Tab keeps Space and Enter for itself (it presses that control); one
// clicked with the mouse or a finger does not, so Space stays PLAY after playing the panel with the mouse.

// what each control does, on hover and for a screen reader (the Buttons list below the panel says the same)
const TIP = { FX: "Master FX, sends and effects", SEL: "Held, the shift key; tapped, the page's list", ENV: "Envelopes and filter",
  LFO: "LFO", EDIT: "Track and its sound", GLO: "The FM-1's settings", HOME: "Scenes, Projects, Scene chain", SAVE: "Hold, then press again, to save",
  ARP: "Mixer", SEQ: "Steps; held, play the notes a step takes", PLAY: "Start / stop",
  REC: "Held: record; stopped, a tap: step record", "OCT-": "An octave down", "OCT+": "An octave up", SELECT: "Page",
  ALGORITHM: "Track", PRESETS: "Next sound", MASTER: "Volume" };
function tips() {
  for (const [n, b] of Object.entries(buttons)) if (TIP[n]) { b.hit.title = TIP[n]; b.hit.setAttribute("aria-description", TIP[n]); }
  for (const [n, k] of Object.entries(knobs)) {
    if (!TIP[n] || n === "MASTER") continue;
    const how = k.hit.getAttribute("aria-description");
    k.hit.title = TIP[n];
    k.hit.setAttribute("aria-description", how ? `${TIP[n]}. ${how}` : TIP[n]);
  }
}

// the computer's keys: fm1-base's map (white keys Q-I, A-K; black keys 1-0, -; Esc HOME; Z / X octave) and LOOM-8's
const KNOB_KEYS = new Set(["ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight", "PageUp", "PageDown", "Home", "End"]);
function keyboard() {
  const map = { ...KEYMAP, Space: { btn: BTN.PLAY }, Enter: { btn: BTN.REC }, Slash: { btn: BTN.SEQ } };
  let clicked = null;                    // the control the mouse or a finger last gave the focus to
  controls.addEventListener("pointerdown", (e) => { clicked = e.target.closest(".hit"); }, true);
  addEventListener("keydown", (e) => { if (e.key === "Tab") clicked = null; }, true);
  addEventListener("keydown", (e) => {
    if (!node || !shortcuts.checked || e.metaKey || e.ctrlKey || e.altKey) return;
    const t = e.target;
    if (t !== document.body && t !== document.documentElement && !controls.contains(t)) return;   // the page's fields
    const hit = t.closest ? t.closest(".hit") : null;
    if (hit && hit.classList.contains("knob") && KNOB_KEYS.has(e.key)) return;   // a knob turns with its keys
    if (hit && hit !== clicked && (e.key === " " || e.key === "Enter")) return;   // reached with Tab: presses it
    if (e.code === "ArrowUp" || e.code === "ArrowDown") {
      turn(knobs.SELECT, e.code === "ArrowUp" ? 1 : -1);
      e.preventDefault(); e.stopPropagation();
      return;
    }
    const m = map[e.code];
    if (!m) return;
    e.preventDefault(); e.stopPropagation();
    if (!e.repeat) holdDown("k" + e.code, m.key !== undefined ? "key" : "btn", m.key !== undefined ? m.key : m.btn);
  }, true);
}

// Load a pack: a ct2mtx .mtxpack (or older .mtx) file (fm1-base's backup file: the projects, then sections; the sample bank in
// its "LSMP" section) put into the emulator as the backup page and the samples page would put it on an FM-1. The
// bank goes into the data area the page keeps (the data part: the windows of app/dsp/sample.h SMP_REG*), the
// projects through the backup part's restore, then the page starts again (the app reads its bank at boot).
import * as data from "./parts/data.js";
import { imageLength } from "./parts/backup.js";

const ID = "minitrax";
const REGIONS = [[0xC1000, 0x1B000], [0xE5000, 0x17000], [0xB9000, 0x8000]];   // (dsp/sample.h SMP_REG0..2)

function sections(file, from) {
  const out = {}, dv = new DataView(file.buffer, file.byteOffset, file.byteLength);
  let p = from;
  while (p + 8 <= file.length) {
    const tag = String.fromCharCode(...file.subarray(p, p + 4)), n = dv.getUint32(p + 4, true);
    if (p + 8 + n + 4 > file.length) break;
    out[tag] = file.subarray(p + 8, p + 8 + n);
    p += 8 + n + 4;
  }
  return out;
}

function putBank(area, base, bank) {
  let v = 0;
  for (const [off, size] of REGIONS) {
    if (v >= bank.length) break;
    const n = Math.min(size, bank.length - v), at = off - base;
    if (at < 0 || at + n > area.length) throw new Error("this emulator has no room for the sample bank");
    area.set(bank.subarray(v, v + n), at);
    v += n;
  }
}

async function loadPack(file, name, say) {
  const img = imageLength(file), image = file.slice(0, img), bank = sections(file, img).LSMP;
  if (!bank) say(`${name} has no samples in it: only its projects are loaded.`);
  const cur = await data.current();
  if (!cur) throw new Error("switch the emulator on first");
  if (bank) {
    const area = new Uint8Array(cur.data);
    putBank(area, cur.base, bank);
    data.stop();                           // (what the running emulator writes from now on is not kept)
    await data.keep(ID, area.buffer);
  }
  node.port.postMessage({ type: "app", part: "backup", cmd: "restore", image: image.buffer }, [image.buffer]);
  say(`Loading ${name}…`);
  await new Promise((r) => setTimeout(r, 1500));   // (the restore's objects reach the page's store)
  location.reload();
}

// the page's demo pack (globalThis.MT_DEMO, base64: tools/make_pages.py), put in where nothing is kept yet: the first visit, and
// after Factory reset. Its objects are the page's store, its bank the data area, both before the firmware starts.
const AREA_BASE = 0x97000;               // (emu_web.c web_data_base, web_data_len: checked against the wasm, tests/web_pages.mjs)
const AREA_LEN = 0x65000;
function demoFirst(ctx) {
  if (!globalThis.MT_DEMO) return;
  const port = ctx.node.port, post = port.postMessage.bind(port);
  port.postMessage = (m, transfer) => {
    if (!m || m.type !== "load" || Object.keys(m.store || {}).length) return post(m, transfer);
    (async () => {
      const file = Uint8Array.from(atob(globalThis.MT_DEMO), (c) => c.charCodeAt(0)), end = imageLength(file);
      const dv = new DataView(file.buffer), store = {}, area = new Uint8Array(AREA_LEN).fill(0xFF);
      for (let k = dv.getUint16(6, true), p = 16; k > 0; k--) {
        const n = dv.getUint16(p + 2, true);
        if (n !== 0xFFFF) store[dv.getUint16(p, true)] = file.slice(p + 8, p + 8 + n).buffer;
        p += 8 + (n === 0xFFFF ? 0 : n);
      }
      putBank(area, AREA_BASE, sections(file, end).LSMP);
      await data.keep(ID, area.buffer);
      post({ ...m, store }, transfer);
    })().catch(() => post(m, transfer));
  };
}

function packButton(ctx) {
  const bar = document.querySelector(".bar"), say = ctx.status || (() => {});
  if (!bar || bar.querySelector("#mt-pack")) return;
  const b = document.createElement("button"), pick = document.createElement("input");
  b.type = "button";
  b.id = "mt-pack";
  b.textContent = "Load a pack…";
  b.title = "A .mtxpack or .mtx file from Circuit2MiniTrax. It replaces the pack in this browser";
  pick.type = "file";
  pick.accept = ".mtxpack,.mtx";
  pick.hidden = true;
  b.addEventListener("click", () => pick.click());
  pick.addEventListener("change", async () => {
    const f = pick.files[0];
    pick.value = "";
    if (!f) return;
    try {
      await loadPack(new Uint8Array(await f.arrayBuffer()), f.name, say);
    } catch (e) {
      say(`${f.name}: ${e.message || e}`);
    }
  });
  bar.insertBefore(b, bar.firstChild && bar.firstChild.nextSibling);
  bar.appendChild(pick);
}

// MiniTraxFM SD: Load card files: a .zip of a card's folders (samples/ and FM1/, tools/ct2mtx/ct2card.py) kept in this
// browser and put on the emulator's card each time it is switched on (app_worklet.js). What the firmware writes to the
// card is not kept.
const SD = STORE_KEY.startsWith("minitrax-sd");
const SD_ID = "minitrax-sd", CARD_ID = "minitrax-sd-card";

async function unzip(buf) {
  const b = new Uint8Array(buf), dv = new DataView(buf), out = [];
  let e = b.length - 22;
  while (e >= 0 && dv.getUint32(e, true) !== 0x06054b50) e--;
  if (e < 0) throw new Error("not a .zip file");
  let p = dv.getUint32(e + 16, true);
  for (let i = dv.getUint16(e + 10, true); i > 0; i--) {
    if (dv.getUint32(p, true) !== 0x02014b50) throw new Error("the .zip file is damaged");
    const method = dv.getUint16(p + 10, true), size = dv.getUint32(p + 20, true), nl = dv.getUint16(p + 28, true);
    const at = dv.getUint32(p + 42, true), name = new TextDecoder().decode(b.subarray(p + 46, p + 46 + nl));
    p += 46 + nl + dv.getUint16(p + 30, true) + dv.getUint16(p + 32, true);
    const m = /(?:^|\/)((?:samples|FM1)\/[^\0]*[^/])$/.exec(name);   // (inside a folder of its own, too)
    if (!m || /(^|\/)\./.test(name) || name.startsWith("__MACOSX")) continue;
    const from = at + 30 + dv.getUint16(at + 26, true) + dv.getUint16(at + 28, true), raw = b.slice(from, from + size);
    if (method !== 0 && method !== 8) throw new Error(`${name}: packed in a way this page can't read`);
    const data = method ? new Uint8Array(await new Response(new Blob([raw]).stream()
      .pipeThrough(new DecompressionStream("deflate-raw"))).arrayBuffer()) : raw;
    out.push({ path: "/" + m[1], data });
  }
  if (!out.some((f) => f.path.startsWith("/FM1/"))) throw new Error("no songs in it (a card's samples and FM1 folders)");
  return out;
}

function cardLoad(ctx) {                 // the kept card's files into the load message
  const port = ctx.node.port, post = port.postMessage.bind(port);
  port.postMessage = (m, transfer) => {
    if (!m || m.type !== "load") return post(m, transfer);
    data.saved(CARD_ID).catch(() => null).then((card) => post(card ? { ...m, card } : m, transfer));
  };
}

function cardButton(ctx) {
  const bar = document.querySelector(".bar"), say = ctx.status || (() => {});
  if (!bar || bar.querySelector("#mt-card")) return;
  const b = document.createElement("button"), pick = document.createElement("input");
  b.type = "button";
  b.id = "mt-card";
  b.textContent = "Load card files…";
  b.title = "A .zip of a card's files from the converter: its songs and samples";
  pick.type = "file";
  pick.accept = ".zip";
  pick.hidden = true;
  b.addEventListener("click", () => pick.click());
  pick.addEventListener("change", async () => {
    const f = pick.files[0];
    pick.value = "";
    if (!f || !window.confirm(`Replace the emulator's card and its open project with ${f.name}?`)) return;
    try {
      const files = await unzip(await f.arrayBuffer());
      data.stop();                       // (the running emulator's project is not kept: the card's opens)
      await data.keep(CARD_ID, files);
      await data.forget(SD_ID);
      localStorage.removeItem(STORE_KEY);
      location.reload();
    } catch (e) {
      say(`${f.name}: ${e.message || e}`);
    }
  });
  bar.insertBefore(b, bar.firstChild && bar.firstChild.nextSibling);
  bar.appendChild(pick);
  const reset = document.getElementById("reset");   // (Factory reset, its second press: the card too)
  if (reset) reset.addEventListener("click", () => { if (reset.dataset.armed) data.forget(CARD_ID); }, { capture: true });
}

let status = () => {};
export function message(m) {
  if (m.cardError) status(`The card: ${m.cardError}.`);
}

export function attach(ctx) {
  tips();
  keyboard();
  status = (ctx && ctx.status) || status;
  if (SD) {
    cardLoad(ctx);
    cardButton(ctx);
  } else {
    demoFirst(ctx);
    packButton(ctx || {});
  }
}
