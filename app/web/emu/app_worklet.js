// SPDX-License-Identifier: MPL-2.0
// MiniTraxFM SD's emulator, the worklet's side: the card's files the page sent with the load message (app.js, "Load
// card files") put on the card in the wasm's memory before the app starts (base/web/emu/emu_web.c web_card_new,
// web_card_put). Built as app_own_worklet.js, loaded before the emulator's parts.

const register = globalThis.registerProcessor;
let card = null;
globalThis.registerProcessor = (name, Proc) => register(name, name !== "fm1" ? Proc : class extends Proc {
  onMessage(m) {
    if (m && m.type === "load") card = m.card || null;
    return super.onMessage(m);
  }
});

globalThis.fm1App = {
  load(fm1) {
    const ex = fm1.ex;
    if (!card || !ex.web_card_new) return;
    const files = card;
    card = null;
    const say = (error) => fm1.port.postMessage({ type: "app", cardError: error });
    const bytes = files.reduce((n, f) => n + f.data.length + 4096, 0);
    // (32 MB at least: FAT's room, and the packed copies the firmware makes beside the samples)
    if (ex.web_card_new(Math.max(65536, Math.ceil(bytes * 2 / 512) + 16384))) return say("not enough memory for the card");
    const enc = (s) => Uint8Array.from(s + "\0", (c) => c.charCodeAt(0));   // (paths are plain ASCII)
    for (const f of files) {
      const name = enc(f.path), p = ex.web_alloc(name.length), d = ex.web_alloc(f.data.length);
      new Uint8Array(ex.memory.buffer, p, name.length).set(name);
      new Uint8Array(ex.memory.buffer, d, f.data.length).set(f.data);
      const rc = ex.web_card_put(p, d, f.data.length);
      ex.web_free(p);
      ex.web_free(d);
      if (rc) return say(`the card's file ${f.path} could not be written (${rc})`);
    }
  },
};
