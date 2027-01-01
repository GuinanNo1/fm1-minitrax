// SPDX-License-Identifier: MPL-2.0
// The FM-1 on the page: the firmware (firmware.wasm) in an AudioWorklet, with the card's files in its pretend
// card, or (the standard firmware) a .mtx file's parts loaded.
// In: load { wasm, files, bank, windows, backup, slot, cardMB }, buttons, keys (masks), enc { role, n }, master, stop. Out: ready, failed, frame (screen, lights).
import { putBank } from './firmware.js';

class Player extends AudioWorkletProcessor {
  constructor() {
    super();
    this.ex = null;
    this.over = false;
    this.shown = -1;
    this.last = 0;
    this.port.onmessage = ({ data: m }) => {
      if (m.type === 'load') this.load(m).catch((e) => this.port.postMessage({ type: 'failed', text: String(e?.message ?? e) }));
      else if (m.type === 'stop') { this.ex = null; this.over = true; }
      else if (!this.ex) return;
      else if (m.type === 'buttons') this.ex.web_buttons(m.mask >>> 0);
      else if (m.type === 'keys') this.ex.web_keys(m.mask >>> 0);
      else if (m.type === 'enc') this.ex.web_enc(m.role, m.n);
      else if (m.type === 'master') this.ex.web_master(m.value);
    };
  }

  async load({ wasm, files = [], bank, windows, backup, slot, cardMB, master }) {
    this.ex = null;
    let memory;
    const wasi = {
      clock_time_get: (id, prec, out) => { new DataView(memory.buffer).setBigUint64(out, BigInt(Math.round(currentTime * 1e9)), true); return 0; },
      fd_write: (fd, iov, n, out) => {                  // (what it prints is not wanted, but all of it counts as written)
        const v = new DataView(memory.buffer);
        let len = 0;
        for (let i = 0; i < n; i++) len += v.getUint32(iov + i * 8 + 4, true);
        v.setUint32(out, len, true);
        return 0;
      },
      proc_exit: () => { throw new Error('the firmware stopped'); },
    };
    const zero = () => 0;
    const { instance } = await WebAssembly.instantiate(wasm, { wasi_snapshot_preview1: new Proxy(wasi, { get: (t, k) => t[k] ?? zero }), env: new Proxy({}, { get: () => zero }) });
    const ex = instance.exports;
    ({ memory } = ex);
    ex._initialize?.();
    const bytes = (d) => { const p = ex.web_alloc(d.length); if (!p) throw new Error('not enough memory'); new Uint8Array(memory.buffer, p, d.length).set(d); return p; };
    const text = (s) => Uint8Array.from(`${s}\0`, (c) => c.charCodeAt(0));      // (no TextEncoder in a worklet; paths are ASCII)
    if (ex.web_card_new?.(cardMB * 2048)) throw new Error('the pretend card could not be made');
    for (const f of files) {
      const n = bytes(text(f.path)), d = bytes(f.data), rc = ex.web_card_put(n, d, f.data.length);
      ex.web_free(n); ex.web_free(d);
      if (rc) throw new Error(`${f.path} did not go on the pretend card (${rc})`);
    }
    if (bank) putBank(ex, bank, windows);
    ex.web_master(master);
    ex.web_boot();
    if (backup) {
      new Uint8Array(memory.buffer, ex.web_backup_buf(), backup.length).set(backup);
      if (ex.web_backup_restore(backup.length)) throw new Error('the firmware could not take the song');
    }
    const run = (line) => { new Uint8Array(memory.buffer, ex.conv_buf(), line.length + 1).set(text(line)); return ex.conv_cmd(); };
    run('wait 600');
    if (!run(`projload ${slot}`)) throw new Error('the firmware could not open the song');
    run('wait 600');
    if (this.over) return;
    this.memory = memory;
    this.shown = -1;
    this.ex = ex;
    this.port.postMessage({ type: 'ready' });
  }

  process(inputs, [out]) {
    const { ex } = this;
    if (!ex) return !this.over;
    const n = out[0].length;
    ex.web_render(n);
    out[0].set(new Float32Array(this.memory.buffer, ex.web_out_l(), n));
    out[1]?.set(new Float32Array(this.memory.buffer, ex.web_out_r(), n));
    if (currentTime - this.last >= 1 / 30) {
      this.last = currentTime;
      const m = { type: 'frame', buttons: ex.web_lit_buttons() >>> 0, keys: ex.web_lit_keys() >>> 0, dimButtons: ex.web_dim_buttons() >>> 0, dimKeys: ex.web_dim_keys() >>> 0, silent: ex.conv_kits_silent() }, b = ex.web_blits();
      if (b !== this.shown) { this.shown = b; m.fb = new Uint16Array(this.memory.buffer, ex.web_fb(), 240 * 240).slice(); }
      this.port.postMessage(m, m.fb ? [m.fb.buffer] : []);
    }
    return true;
  }
}
registerProcessor('fm1-player', Player);
