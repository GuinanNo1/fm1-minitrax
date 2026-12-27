// SPDX-License-Identifier: MPL-2.0
// The FM-1's panel on the page (the drawing is fm1-base's fm1panel.js) and its sound (player-worklet.js).
import { fm1Panel, PANEL_BTN, PANEL_ENC } from './vendor/fm1panel.js';
import { script } from './inline.js';

const RATE = 44100;

/** an FM-1 to listen to, without its panel */
export class Sound {
  /** the browser's sound on. Call it (or start) from a click, before anything that takes time */
  wake() {
    Sound.ctx ??= new AudioContext({ sampleRate: RATE });
    Sound.ctx.resume();
    return Sound.ready ??= Sound.ctx.audioWorklet.addModule(script('worklet', () => new URL('./player-worklet.js', import.meta.url)));
  }

  /** with the card's files, or (standard) a .mtx file's parts, the song in slot open. frame: called with its screen and lights */
  async start(parts, frame = () => {}) {
    await this.wake();
    if (this.off) return;
    const { ctx } = Sound, node = this.node = new AudioWorkletNode(ctx, 'fm1-player', { numberOfInputs: 0, outputChannelCount: [2] });
    node.connect(ctx.destination);
    await new Promise((ok, bad) => {
      this.end = ok;
      node.port.onmessage = ({ data: m }) => {
        if (m.type === 'ready') ok();
        else if (m.type === 'failed') bad(new Error(m.text));
        else if (m.type === 'frame' && !this.off) frame(m);
      };
      node.onprocessorerror = () => bad(new Error('the emulator stopped'));
      node.port.postMessage({ ...parts, type: 'load' });
    });
  }

  send(m) { this.node?.port.postMessage(m); }

  /** PLAY pressed and let go */
  play() {
    this.send({ type: 'buttons', mask: 1 << PANEL_BTN.PLAY });
    setTimeout(() => this.send({ type: 'buttons', mask: 0 }), 80);
  }

  stop() { this.off = true; this.send({ type: 'stop' }); this.node?.disconnect(); this.node = null; this.end?.(); }
}

export class Player {
  constructor(root, onState) {
    this.onState = onState;
    this.root = root;
    this.svg = root.querySelector('svg');
    this.canvas = root.querySelector('canvas');
    this.panel = fm1Panel(this.svg);
    this.buttons = 0; this.keys = 0; this.master = 3000;
    this.held = new Map();
    this.controls();
  }

  /** a fresh FM-1 (parts: Sound.start's), its panel here. Call it from a click (sound needs one) */
  async load(parts) {
    this.sound?.stop();
    const sound = this.sound = new Sound();
    await sound.start({ ...parts, master: this.master }, (m) => sound === this.sound && this.frame(m));
  }

  send(m) { this.sound?.send(m); }

  press(label) {
    const bit = 1 << PANEL_BTN[label];
    this.buttons |= bit; this.send({ type: 'buttons', mask: this.buttons });
    setTimeout(() => { this.buttons &= ~bit; this.send({ type: 'buttons', mask: this.buttons }); }, 80);
  }

  stop() { this.sound?.stop(); this.sound = null; this.onState({ off: true }); }

  frame(m) {
    this.panel.lights(m.buttons, m.keys, m.dimButtons, m.dimKeys);
    this.onState({ silent: m.silent });
    if (!m.fb) return;
    const c = this.canvas.getContext('2d'), img = c.createImageData(240, 240), d = img.data;
    for (let i = 0; i < 57600; i++) {
      const v = m.fb[i], p = (v >> 8 | v << 8) & 0xffff;
      d[i * 4] = (p >> 11) * 255 / 31; d[i * 4 + 1] = (p >> 5 & 63) * 255 / 63; d[i * 4 + 2] = (p & 31) * 255 / 31; d[i * 4 + 3] = 255;
    }
    c.putImageData(img, 0, 0);
  }

  controls() {
    const box = this.root.querySelector('.controls'), { knobs, buttonsByLabel, keys } = this.panel;
    const target = (c, attrs) => {
      const b = c.g.getBBox(), e = document.createElement('div');
      Object.assign(e.style, { left: `${b.x / 10}%`, top: `${b.y / 6.4}%`, width: `${b.width / 10}%`, height: `${b.height / 6.4}%` });
      e.className = 'hit'; e.tabIndex = 0;
      for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, v);
      box.append(e);
      return e;
    };
    const hold = (e, kind, bit) => {
      const set = (on) => { if (on) this[kind] |= 1 << bit; else this[kind] &= ~(1 << bit); this.send({ type: kind, mask: this[kind] }); };
      e.addEventListener('pointerdown', (v) => { v.preventDefault(); e.focus({ preventScroll: true }); e.setPointerCapture(v.pointerId); set(true); });
      e.addEventListener('lostpointercapture', () => set(false));
      e.addEventListener('contextmenu', (v) => v.preventDefault());
      e.addEventListener('keydown', (v) => { if (v.key === ' ' || v.key === 'Enter') { v.preventDefault(); if (!v.repeat) set(true); } });
      e.addEventListener('keyup', () => set(false));
      e.addEventListener('blur', () => set(false));
    };
    for (const [label, k] of Object.entries(knobs)) {
      const e = target(k, { role: 'slider', 'aria-label': k.name, 'aria-valuenow': 0, title: 'Drag up or down, or use the arrow keys' });
      const turn = (n) => {
        if (!n) return;
        if (label === 'MASTER') { this.master = Math.max(0, Math.min(4096, this.master + n * 64)); k.angle = -135 + 270 * this.master / 4096; this.send({ type: 'master', value: this.master }); }
        else { k.angle = (k.angle + n * 18) % 360; this.send({ type: 'enc', role: PANEL_ENC[label], n }); }
        k.ind.setAttribute('transform', `rotate(${k.angle} ${k.x} ${k.y})`);
      };
      if (label === 'MASTER') { k.angle = -135 + 270 * this.master / 4096; k.ind.setAttribute('transform', `rotate(${k.angle} ${k.x} ${k.y})`); }
      let y = null;
      e.addEventListener('pointerdown', (v) => { v.preventDefault(); e.focus({ preventScroll: true }); e.setPointerCapture(v.pointerId); y = v.clientY; });
      e.addEventListener('pointermove', (v) => { if (y === null) return; const n = Math.trunc((y - v.clientY) / 7); if (n) { y -= n * 7; turn(n); } });
      e.addEventListener('lostpointercapture', () => { y = null; });
      e.addEventListener('wheel', (v) => { v.preventDefault(); turn(v.deltaY < 0 ? 1 : -1); }, { passive: false });
      e.addEventListener('keydown', (v) => { const n = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1 }[v.key]; if (n) { v.preventDefault(); turn(n); } });
    }
    for (const b of Object.values(buttonsByLabel)) hold(target(b, { role: 'button', 'aria-label': b.name }), 'buttons', b.bit);
    // the black keys last, over the white ones
    const all = keys.map((k, i) => [k, i]);
    for (const [k, i] of all) hold(target(k, { role: 'button', 'aria-label': k.name }), 'keys', i);
  }
}
