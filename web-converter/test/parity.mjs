// SPDX-License-Identifier: MPL-2.0
// The page's converter against tools/ct2mtx: the same host commands for every project in the packs given.
//   node test/parity.mjs REPO PACK...     (REPO: a checkout with tools/ct2mtx)
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { loadPack } from '../site/js/pack.js';
import { projectScript, usedSamples, songParts } from '../site/js/convert.js';

const [repo, ...packs] = process.argv.slice(2);
const ref = JSON.parse(execFileSync('python3', [new URL('./parity.py', import.meta.url).pathname, repo, ...packs], { maxBuffer: 1 << 28 }));
let bad = 0;
for (const path of packs) {
  const b = readFileSync(path), pack = await loadPack(b.buffer.slice(b.byteOffset, b.byteOffset + b.length), path);
  const want = ref.filter((r) => r.pack === path);
  if (want.length !== pack.projects.length) { console.log(`${path}: ${pack.projects.length} projects, not ${want.length}`); bad++; }
  for (const pr of pack.projects) {
    const r = want.find((x) => x.slot === pr.slot), used = usedSamples(pr, { legacyScenes: true });
    const slots = used.map((u) => u.slot).sort((a, b) => a - b);
    const got = projectScript(pr, { sampleAt: new Map(slots.map((s, i) => [s, i])), sampleBase: 16, legacyScenes: true }).lines;
    const n = Math.max(got.length, r.lines.length);
    let diff = 0, first = '';
    for (let i = 0; i < n; i++) if (got[i] !== r.lines[i]) { if (!diff++) first = `line ${i}: page "${got[i]}", ct2mtx "${r.lines[i]}"`; }
    const heard = used.filter((u) => u.sounded && Math.abs((u.heard ?? -1) - (r.heard[u.slot] ?? -1)) > 1e-6).length;
    const scenes = JSON.stringify(songParts(pr).map((p) => p.chains)) !== JSON.stringify(songParts(pr, { legacyScenes: true }).map((p) => p.chains));
    console.log(`${diff || heard ? 'DIFF' : 'same'}  ${path.split('/').pop()} ${pr.slot + 1} "${pr.name}": ${got.length} commands${diff ? `, ${diff} differ; ${first}` : ''}${heard ? `, ${heard} heard lengths differ` : ''}${scenes ? '  (saved scenes read differently)' : ''}${pr.ncs.muteRecall === 1 ? '  (recalls mutes)' : ''}`);
    bad += diff || heard ? 1 : 0;
  }
}
console.log(bad ? `parity: ${bad} differ` : 'parity: every project the same');
process.exit(bad ? 1 : 0);
