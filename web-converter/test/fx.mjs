// SPDX-License-Identifier: MPL-2.0
// The page's reverb and delay settings against tools/ct2mtx's, over far more of them than songs have.
//   node test/fx.mjs REPO
import { execFileSync } from 'node:child_process';
import { reverb, delay, sideChain } from '../site/js/fx.js';

let seed = 1, bad = 0;
const rnd = (n) => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return Math.floor(seed / 2 ** 32 * n); };
const ask = { reverb: Array.from({ length: 6 * 128 }, (_, i) => [Math.floor(i / 128), i % 128, rnd(128)]),
  delay: Array.from({ length: 3000 }, (_, i) => [rnd(128), i % 21, rnd(128), rnd(128), 40 + rnd(201)]),
  side: Array.from({ length: 3000 }, (_, i) => [i % 5, rnd(128), rnd(128), rnd(20) ? rnd(128) : 0]) };
const want = JSON.parse(execFileSync('python3', [new URL('./fx.py', import.meta.url).pathname, process.argv[2]], { maxBuffer: 1 << 28, input: JSON.stringify(ask) }));
for (const [what, f] of [['reverb', reverb], ['delay', delay], ['side', (source, hold, decay, depth) => sideChain({ source, hold, decay, depth })]]) ask[what].forEach((x, i) => {
  if (`${f(...x)}` !== `${want[what][i]}` && bad++ < 5) console.log(`DIFF ${what} ${x}: page ${f(...x)}, ct2mtx ${want[what][i]}`);
});
console.log(`fx: ${ask.reverb.length} reverbs, ${ask.delay.length} delays, ${ask.side.length} side chains; ${bad || 'none'} differ`);
process.exit(bad ? 1 : 0);
