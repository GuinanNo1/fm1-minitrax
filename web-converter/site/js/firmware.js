// SPDX-License-Identifier: MPL-2.0
// MiniTraxFM itself in WebAssembly (firmware/converter_web.c), with a card in memory (the card build)
// or its samples in its own flash (the standard build): the converter hands it the samples and the commands, and it saves the song in its own format. Runs in a worker, or in node for the tests.

/** the standard build's samples (vendor/loom_samples.js userBank's image) into its flash, before it starts */
export function putBank(ex, bank) {
  const area = new Uint8Array(ex.memory.buffer, ex.web_data(), ex.web_data_len()), base = ex.web_data_base();
  let v = 0;
  for (const [at, size] of BANK_WINDOWS) {
    if (at < base || at - base + size > area.length) throw new Error('this firmware has no room for the samples');
    area.fill(0xff, at - base, at - base + size);
    area.set(bank.subarray(v, v + size), at - base);
    v += size;
  }
  if (v < bank.length) throw new Error('more samples than the FM-1 has room for');
}
const BANK_WINDOWS = [[0xC1000, 0x1B000], [0xE5000, 0x17000]];      // (app/dsp/sample.h SMP_REG0, 1)

export class Firmware {
  static async start(wasm, { cardMB = 64, files = [], store = [], bank = null, backup = null } = {}) {
    const f = new Firmware();
    f.text = '';
    const mem = () => new DataView(f.ex.memory.buffer);
    const wasi = {
      clock_time_get: (id, prec, out) => { mem().setBigUint64(out, 0n, true); return 0; },
      fd_write: (fd, iov, n, out) => {
        const v = mem();
        let len = 0;
        for (let i = 0; i < n; i++) {
          const p = v.getUint32(iov + i * 8, true), l = v.getUint32(iov + i * 8 + 4, true);
          f.text += new TextDecoder().decode(new Uint8Array(v.buffer, p, l));
          len += l;
        }
        v.setUint32(out, len, true);
        return 0;
      },
      proc_exit: (c) => { throw new Error(`the firmware stopped (${c}): ${f.text.trim().split('\n').pop()}`); },
    };
    const stub = new Proxy(wasi, { get: (t, k) => t[k] ?? (() => 0) });
    const { instance } = await WebAssembly.instantiate(wasm, { wasi_snapshot_preview1: stub, env: new Proxy({}, { get: () => () => 0 }) });
    f.ex = instance.exports;
    f.ex._initialize?.();
    if (f.ex.web_card_new) {
      const rc = f.ex.web_card_new(cardMB * 2048);
      if (rc) throw new Error(`the pretend card could not be made (${rc})`);
    }
    if (bank) putBank(f.ex, bank);
    for (const x of files) f.put(x.path, x.data);
    for (const [i, d] of store.entries()) if (d) { new Uint8Array(f.ex.memory.buffer, f.ex.web_store(i), d.length).set(d); f.ex.web_store_set_len(i, d.length); }
    f.ex.web_master(4096);
    f.ex.web_boot();
    if (backup) f.restore(backup);
    return f;
  }

  bytes(data) {
    const p = this.ex.web_alloc(data.length);
    if (!p) throw new Error('not enough memory for the samples');
    new Uint8Array(this.ex.memory.buffer, p, data.length).set(data);
    return p;
  }

  str(s) { return this.bytes(new TextEncoder().encode(`${s}\0`)); }

  put(path, data) {
    const n = this.str(path), d = this.bytes(data), rc = this.ex.web_card_put(n, d, data.length);
    this.ex.web_free(n); this.ex.web_free(d);
    if (rc) throw new Error(`${path} could not be written to the pretend card (${rc === 7 ? 'it is full' : rc})`);
  }

  /** one host command; what it printed. An unknown command or a FAIL throws */
  run(line) {
    const b = new TextEncoder().encode(`${line}\0`);
    if (b.length > this.ex.conv_buf_max()) throw new Error('a command too long');
    this.text = '';
    new Uint8Array(this.ex.memory.buffer, this.ex.conv_buf(), b.length).set(b);
    if (!this.ex.conv_cmd()) throw new Error(`the firmware does not know "${line}"`);
    if (/^\s*FAIL/m.test(this.text)) throw new Error(this.text.trim());
    return this.text.trim();
  }

  /** what its own flash keeps, for another start (the store given to it) */
  store() {
    return Array.from({ length: this.ex.web_nobj() }, (_, i) => {
      const n = this.ex.web_store_len(i);
      return n < 0 ? null : new Uint8Array(this.ex.memory.buffer, this.ex.web_store(i), n).slice();
    });
  }

  /** the standard build's projects as its backup over USB has them */
  backup() {
    const n = this.ex.web_backup_make();
    if (!n) throw new Error('the firmware could not make the file');
    return new Uint8Array(this.ex.memory.buffer, this.ex.web_backup_buf(), n).slice();
  }

  /** the standard build's project slot k (from 1): its name, null when it is empty */
  project(k) {
    if (!this.ex.conv_project(k)) return null;
    const b = new Uint8Array(this.ex.memory.buffer, this.ex.conv_buf(), 64);
    return new TextDecoder().decode(b.slice(0, b.indexOf(0))).trim();
  }

  /** a backup put back, as the FM-1 does once its question is answered */
  restore(backup) {
    if (backup.length > this.ex.web_backup_max()) throw new Error('too large for a MiniTraxFM backup');
    new Uint8Array(this.ex.memory.buffer, this.ex.web_backup_buf(), backup.length).set(backup);
    const rc = this.ex.web_backup_restore(backup.length);
    if (rc) throw new Error(rc === 3 ? 'it is not a backup this MiniTraxFM can read' : 'the file is damaged');
  }

  file(path) {
    const n = this.str(path), p = this.ex.conv_file(n);
    this.ex.web_free(n);
    if (!p) return null;
    const out = new Uint8Array(this.ex.memory.buffer, p, this.ex.conv_file_len()).slice();
    this.ex.web_free(p);
    return out;
  }

  /** every file on the card under a folder: [{ path, data }] */
  files(dir = '') {
    const n = this.str(dir || '/'), k = this.ex.conv_dir(n);
    this.ex.web_free(n);
    if (k <= 0) return [];
    const buf = new Uint8Array(this.ex.memory.buffer, this.ex.conv_buf(), this.ex.conv_buf_max());
    const names = new TextDecoder().decode(buf.slice(0, buf.indexOf(0))).split('\n').filter(Boolean);
    return names.flatMap((x) => (x.endsWith('/') ? this.files(`${dir}/${x.slice(0, -1)}`)
      : [{ path: `${dir}/${x}`, data: this.file(`${dir}/${x}`) }]));
  }
}
