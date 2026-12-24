// SPDX-License-Identifier: MPL-2.0
// The page's patch and effect maps against tools/ct2mtx, on far more patches than songs have: the packs' own with some of
// their bytes changed at random (the same ones each run), and every kind of reverb and delay.
//   node test/knit.mjs REPO PACK...
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { loadPack } from '../site/js/pack.js';
import { toKnit, resolve, noteVelocity } from '../site/js/knit.js';
import { reverb, delay } from '../site/js/fx.js';

const [repo, ...packs] = process.argv.slice(2);
let seed = 1;
const rnd = (n) => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return Math.floor(seed / 2 ** 32 * n); };
const real = [];
for (const path of packs) {
  const b = readFileSync(path);
  for (const pr of (await loadPack(b.buffer.slice(b.byteOffset, b.byteOffset + b.length), path)).projects) real.push(...pr.patches.slice(0, 2));
}
const small = { 32: 3, 36: 30, 45: 30, 60: 3, 62: 7, 63: 6, 84: 38, 92: 38, 90: 36, 98: 36, 91: 32, 99: 32, 116: 7, 118: 2, 120: 36 };
const patches = [];
for (let i = 0; i < 6000; i++) {
  const p = Uint8Array.from(real[i % real.length]);
  if (i >= real.length) for (let k = rnd(40); k >= 0; k--) {
    const at = 32 + rnd(308), slot = (at - 124) % 4;
    p[at] = at >= 124 && at < 204 ? (slot < 2 ? rnd(13) : slot === 3 ? rnd(18) : rnd(128)) : at >= 204 ? rnd((at - 204) % 17 % 4 === 1 ? 71 : 128) : rnd(small[at] ?? 128);
  }
  patches.push([p, 40 + rnd(201), 1 + rnd(127)]);
}
const reverbs = Array.from({ length: 6 * 128 }, (_, i) => [Math.floor(i / 128), i % 128, rnd(128)]);
const delays = Array.from({ length: 3000 }, (_, i) => [rnd(128), i % 21, rnd(128), rnd(128), 40 + rnd(201)]);
const ref = JSON.parse(execFileSync('python3', [new URL('./knit.py', import.meta.url).pathname, repo], { maxBuffer: 1 << 28,
  input: JSON.stringify({ patches: patches.map(([p, ...r]) => [Buffer.from(p).toString('hex'), ...r]), reverb: reverbs, delay: delays }) }));
let bad = 0;
const check = (what, got, want) => { if (JSON.stringify(got) !== JSON.stringify(want) && bad++ < 5) console.log(`DIFF ${what}\n  page   ${JSON.stringify(got)}\n  ct2mtx ${JSON.stringify(want)}`); };
patches.forEach(([p, bpm, vel], i) => {
  const { params, notes, gain } = toKnit(p, bpm, vel), [v, n, g, nv] = ref.knit[i];
  check(`patch ${i}`, [[...params], notes, noteVelocity(resolve(p), vel)], [v, n, nv]);
  if (Math.abs(gain / g - 1) > 1e-9) check(`patch ${i}'s gain`, gain, g);
});
reverbs.forEach((x, i) => check(`reverb ${x}`, reverb(...x), ref.reverb[i]));
delays.forEach((x, i) => check(`delay ${x}`, delay(...x), ref.delay[i]));
console.log(`knit: ${patches.length} patches (${real.length} as they are), ${reverbs.length} reverbs, ${delays.length} delays; ${bad || 'none'} differ`);
process.exit(bad ? 1 : 0);
