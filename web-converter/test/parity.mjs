// SPDX-License-Identifier: MPL-2.0
// The page's converter against tools/ct2mtx: the same host commands for every project in the packs given.
//   node test/parity.mjs REPO PACK...     (REPO: a checkout with tools/ct2mtx)
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { loadPack } from '../site/js/pack.js';
import { projectScript, usedSamples } from '../site/js/convert.js';

const [repo, ...packs] = process.argv.slice(2);
const ref = JSON.parse(execFileSync('python3', [new URL('./parity.py', import.meta.url).pathname, repo, ...packs], { maxBuffer: 1 << 28 }));
let bad = 0;
for (const path of packs) {
  const b = readFileSync(path), pack = await loadPack(b.buffer.slice(b.byteOffset, b.byteOffset + b.length), path);
  const want = ref.filter((r) => r.pack === path);
  if (want.length !== pack.projects.length) { console.log(`${path}: ${pack.projects.length} projects, not ${want.length}`); bad++; }
  for (const pr of pack.projects) {
    const r = want.find((x) => x.slot === pr.slot), used = usedSamples(pr);
    const slots = used.map((u) => u.slot).sort((a, b) => a - b);
    const got = projectScript(pr, { sampleAt: new Map(slots.map((s, i) => [s, i])), sampleBase: 17 }).lines;
    const n = Math.max(got.length, r.lines.length);
    let diff = 0, first = '';
    for (let i = 0; i < n; i++) if (got[i] !== r.lines[i]) { if (!diff++) first = `line ${i}: page "${got[i]}", ct2mtx "${r.lines[i]}"`; }
    // (audible_seconds counts muted hits too: only songs without scene mutes compare)
    const heard = pr.ncs.muteRecall === 1 ? 0 : used.filter((u) => u.sounded && Math.abs((u.heard ?? -1) - (r.heard[u.slot] ?? -1)) > 1e-6).length;
    console.log(`${diff || heard ? 'DIFF' : 'same'}  ${path.split('/').pop()} ${pr.slot + 1} "${pr.name}": ${got.length} commands${diff ? `, ${diff} differ; ${first}` : ''}${heard ? `, ${heard} heard lengths differ` : ''}${pr.ncs.muteRecall === 1 ? '  (recalls mutes)' : ''}`);
    bad += diff || heard ? 1 : 0;
  }
}
console.log(bad ? `parity: ${bad} differ` : 'parity: every project the same');
process.exit(bad ? 1 : 0);
