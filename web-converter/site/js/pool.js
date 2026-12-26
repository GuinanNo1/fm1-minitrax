// SPDX-License-Identifier: MPL-2.0
// Stand-ins for the drum samples that don't fit in the FM-1's memory: tools/ct2mtx/pool.py's, sample for sample
// (synthesised, no recordings). Each a short one-shot at 22050 Hz.
const SR = 22050, { sin, exp, PI } = Math;
const WORDS = [['openhat', ['oh', 'open', 'ohh', 'o-hat', 'ohat']], ['hat', ['hh', 'hat', 'ch', 'chh', 'hihat', 'hi-hat']],
  ['kick', ['kick', 'bd', 'bass drum', 'kck', 'kik']], ['snare', ['snare', 'sd', 'snr']], ['clap', ['clap', 'cp', 'clp']],
  ['tom', ['tom', 'conga', 'bongo']], ['rim', ['rim', 'rs', 'stick', 'click']], ['cowbell', ['cow', 'bell', 'agogo']],
  ['shaker', ['shak', 'tamb', 'maraca', 'cabasa', 'shk']], ['cymbal', ['crash', 'ride', 'cym', 'splash', 'china']]];
// names of things no one-shot drum can stand in for: a loop, a phrase, a voice
const NOT_DRUMS = ['loop', 'vocal', 'vox', 'voice', 'choir', 'arp', 'melody', 'chord', 'stab', 'hook', 'phrase', 'pad', 'bass', 'break', 'riff', 'fx', 'sweep'];

/** the kind of drum a sample's name says it is, or null */
export function category(name) {
  const n = ` ${name.toLowerCase().replaceAll('_', ' ').replaceAll('-', ' ')} `, t = n.trim();
  if (NOT_DRUMS.some((w) => n.includes(w))) return null;
  for (const [cat, words] of WORDS)
    if (words.some((w) => n.includes(` ${w} `) || (w.length > 3 && n.includes(w)) || t.startsWith(`${w} `) || t.endsWith(` ${w}`) || t === w)) return cat;
  return null;
}

function noise(cat) {
  let s = ([...cat].reduce((a, c) => a + c.charCodeAt(0), 0) * 7919) >>> 0;
  return () => { s = (Math.imul(s, 1664525) + 1013904223) >>> 0; return s / 2147483648 - 1; };
}
const env = (i, n, attack = 0.002, curve = 6) => Math.min(1, i / SR / attack) * exp(-curve * i / n);
function hp(x, hz) {
  const a = exp(-2 * PI * hz / SR);
  let y = 0, px = 0;
  return x.map((v) => { y = a * (y + v - px); px = v; return y; });
}
function bp(x, hz, q) {
  const f = 2 * sin(PI * Math.min(hz, SR * 0.16) / SR);
  let lo = 0, b = 0;
  return x.map((v) => { b += f * (v - lo - b / q); lo += f * b; return b; });
}
function norm(x, peak = 0.9) {
  const m = x.reduce((a, v) => Math.max(a, Math.abs(v)), 1e-9);
  return x.map((v) => v * peak / m);
}
const wave = (seconds, f) => { const n = Math.trunc(seconds * SR), out = new Float64Array(n); for (let i = 0; i < n; i++) out[i] = f(i, n); return out; };

/** the stand-in of a kind, mono */
export function make(cat) {
  const r = noise(cat);
  let ph = 0;
  switch (cat) {
    case 'kick': return norm(wave(0.38, (i, n) => { ph += 2 * PI * (48 + 110 * exp(-i / (0.03 * SR))) / SR; return sin(ph) * env(i, n, 0.001, 5.5) + (i < 60 ? r() * 0.25 : 0); }));
    case 'snare': return norm(hp(wave(0.24, (i, n) => { ph += 2 * PI * (185 + 40 * exp(-i / 400)) / SR; return 0.55 * sin(ph) * env(i, n, 0.001, 9) + 0.75 * r() * env(i, n, 0.001, 6); }), 150));
    case 'clap': return norm(bp(wave(0.26, (i) => {
      const t = i / SR;
      let e = t > 0.033 ? exp(-(t - 0.033) * 14) * 0.6 : 0;
      for (let k = 0; k < 3; k++) if (t >= k * 0.011) e += exp(-(t - k * 0.011) * 180);
      return r() * e;
    }), 1150, 1.4));
    case 'hat': case 'openhat': {
      const freqs = [263, 400, 421, 474, 587, 845], phs = freqs.map(() => 0), short = cat === 'hat';
      return norm(hp(hp(wave(short ? 0.07 : 0.42, (i, n) => {
        let m = 0;
        freqs.forEach((f, k) => { phs[k] += f * 3.1 / SR; m += phs[k] % 1 < 0.5 ? 1 : -1; });
        return (m / 6 * 0.6 + r() * 0.4) * env(i, n, 0.0005, short ? 5 : 4);
      }), 5000), 7000));
    }
    case 'tom': return norm(wave(0.35, (i, n) => { ph += 2 * PI * (95 + 60 * exp(-i / (0.05 * SR))) / SR; return sin(ph) * env(i, n, 0.001, 5); }));
    case 'rim': return norm(hp(wave(0.06, (i, n) => (sin(2 * PI * 1700 * i / SR) * 0.7 + r() * 0.3) * env(i, n, 0.0002, 9)), 500));
    case 'cowbell': return norm(bp(wave(0.3, (i, n) => ((i * 540 / SR % 1 < 0.5 ? 1 : -1) + (i * 800 / SR % 1 < 0.5 ? 1 : -1)) * 0.5 * env(i, n, 0.0005, 7)), 2600, 1.2));
    case 'shaker': return norm(hp(wave(0.12, (i, n) => r() * sin(PI * i / n) ** 2), 4500), 0.7);
    case 'cymbal': return norm(hp(hp(wave(0.8, (i, n) => r() * env(i, n, 0.001, 3.5)), 3000), 5000), 0.7);
    default: return norm(wave(0.15, (i, n) => sin(2 * PI * 520 * i / SR) * env(i, n, 0.001, 8)));
  }
}
