// SPDX-License-Identifier: MPL-2.0
// An FM-1 on USB for the tests. The projects' transfer is fm1-base's (device/backup.c's frames and reads, as its own
// tests/backup_page_test.mjs simulates them); everything else, the samples too, goes to the real firmware in WebAssembly.
import { Firmware } from '../site/js/firmware.js';
import { PB } from '../site/js/vendor/fm1usb.js';
import { REGIONS } from '../site/js/vendor/loom_samples.js';      // (its first windows are the only ones of FM-1s before 0.2)

const u32 = (b, o) => (b[o] | b[o + 1] << 8 | b[o + 2] << 16 | b[o + 3] << 24) >>> 0, le32 = (v) => [0, 8, 16, 24].map((s) => v >>> s & 255);
const framed = (cmd, body) => [0xF0, ...PB.pack7([0, 0x59, cmd, body.length & 255, body.length >> 8, 0, ...body, ~body.reduce((a, v) => a + v, 0) & 255]), 0xF7];

export class SimFM1 {
  /** o: { id, playing, answer (true: SEL, false: HOME, or the FM-1's code), lose (every nth message out is lost), unplug (after n messages) } */
  static async start(wasm, content = {}, o = {}) {
    const f = new SimFM1();
    f.fw = await Firmware.start(wasm, content);
    f.fw.run('wait 50'); f.fw.ex.web_sx_out_clear();
    return Object.assign(f, { id: 'FM-1_13000100', playing: false, answer: true, lose: 0, unplug: 0, out: 0, asked: 0, heard: () => {}, gone: () => {}, log: [] }, o);
  }

  say(pkt) {
    this.out++;
    if (this.unplug && this.out >= this.unplug) { if (this.out === this.unplug) this.gone(); return; }
    if (this.lose && this.out % this.lose === 0) return;
    this.heard(pkt);
  }

  /** what the computer sends */
  take(d) {
    if (this.unplug && this.out >= this.unplug) return;
    d = [...d];
    const eq = (a) => a.length === d.length && a.every((v, i) => v === d[i]);
    if (eq(PB.HS_QUERY) || eq(PB.HS_FULL)) {
      const id = eq(PB.HS_QUERY) ? this.id.slice(0, this.id.indexOf('_') + 4) : this.id;
      this.say(framed(0x11, [...id].map((c) => c.charCodeAt(0)).concat(Array(27 - id.length).fill(0))));
      return;
    }
    const f = PB.parseFrame(d);
    if (f?.cmd === PB.BU_REQ) { this.give(); return; }
    if (f?.cmd === PB.RS_REQ) { this.pull = this.restore(u32(f.body, 0), u32(f.body, 4)); this.next(); return; }
    const u = PB.unpack7(d.slice(1, -1));
    if (this.pull && u[1] === 0x59 && u[2] === 0x30) {
      const [addr, n] = this.wanted;
      if (u32(u, 7) === addr && (u[11] | u[12] << 8) === n) this.next(u.slice(14, 14 + n));
      return;
    }
    const { ex } = this.fw;
    new Uint8Array(ex.memory.buffer, ex.web_sx_in_buf(), d.length).set(d);
    ex.web_sx_in(d.length);
    for (let i = 0; i < 40 && !ex.web_sx_out_len(); i++) ex.web_render(256);
    const got = new Uint8Array(ex.memory.buffer, ex.web_sx_out_buf(), ex.web_sx_out_len()).slice();
    ex.web_sx_out_clear();
    for (let i = 0, k; i < got.length && (k = got.indexOf(0xF7, i)) >= 0; i = k + 1) this.say([...got.subarray(i, k + 1)]);
  }

  give() {
    const image = this.fw.backup();
    for (let o = 0; o < image.length; o += 128) this.say(framed(PB.BU_REQ, [...le32(o), ...image.subarray(o, o + 128)]));
    this.say(framed(PB.BU_END, [...le32(image.length), ...le32(PB.crc32(image)), 0, +this.playing]));
  }

  next(data) {
    const r = this.pull.next(data);
    if (r.done) { this.pull = null; return; }
    const [addr, n] = r.value, q = [0, ...le32(addr >>> 0), n & 255, n >> 8, 0];
    this.wanted = [addr >>> 0, n];
    this.say(framed(0x30, q));
  }

  * restore(n, crc) {
    const bad = (c) => [(PB.FAIL_ADDR | c) >>> 0, 8], got = [];
    if (this.playing) { yield bad(PB.PLAYING); return; }
    got.push(...(yield [0, 16]));
    let pos = 16;
    for (let i = got[6] | got[7] << 8; i > 0; i--) {
      const r = yield [pos, 8], len = r[2] | r[3] << 8;
      got.push(...r); pos += 8;
      for (let k = 0; k < len; k += 512) got.push(...(yield [pos + k, Math.min(512, len - k)]));
      pos += len;
    }
    got.push(...(yield [pos, 4]));
    const image = Uint8Array.from(got);
    if (image.length !== n || PB.crc32(image) !== crc) { yield bad(6); return; }
    this.asked++;
    yield [PB.ASK_ADDR, 8];
    if (this.answer !== true) { yield bad(this.answer || PB.DECLINED); return; }
    this.fw.restore(image); this.fw.run('wait 100'); this.fw.ex.web_sx_out_clear();
    yield [PB.OK_ADDR, 8];
  }

  /** the sample bank in its flash, as far as the header and its data go */
  bank(n) {
    const { ex } = this.fw, area = new Uint8Array(ex.memory.buffer, ex.web_data(), ex.web_data_len()), base = ex.web_data_base();
    const all = Buffer.concat(REGIONS.map(([at, size]) => area.slice(at - base, at - base + size)));
    return new Uint8Array(all.subarray(0, n));
  }
}

/** navigator.requestMIDIAccess's answer with these devices on it: [{ name, take(bytes), heard, gone }] */
export function fakeAccess(devices) {
  const inputs = new Map(), outputs = new Map();
  devices.forEach((d, i) => {
    const input = Object.assign(new EventTarget(), { id: `i${i}`, name: d.name, state: 'connected', open: async () => {}, onmidimessage: null });
    const output = { id: `o${i}`, name: d.name, state: 'connected', open: async () => {}, send: (b) => { if (output.state !== 'connected') throw new Error('gone'); const x = Uint8Array.from(b); queueMicrotask(() => d.take(x)); } };
    d.heard = (b) => { const e = Object.assign(new Event('midimessage'), { data: Uint8Array.from(b) }); input.onmidimessage?.(e); input.dispatchEvent(e); };
    d.gone = () => { input.state = output.state = 'disconnected'; };
    inputs.set(input.id, input); outputs.set(output.id, output);
  });
  return { inputs, outputs };
}
