// SPDX-License-Identifier: MPL-2.0
// Which of the standard version's kinds a test is about: KIND=eight (as it is without) or KIND=three.
import { readFileSync } from 'node:fs';
import { KINDS } from '../site/js/kinds.js';
export const KIND = process.env.KIND ?? 'eight', FILES = { eight: 'standard.wasm', three: 'three.wasm' }, IDS = { eight: 'FM-1_13000400', three: 'FM-1_13000100' };
export const wasmOf = (kind) => readFileSync(new URL(`../site/${FILES[kind]}`, import.meta.url));
export const wasm = wasmOf(KIND), kind = KINDS[KIND], { convertStandard, readBase, readMtx, SONGS } = kind;
export const { keptOf, imaDecode } = await import(`../site/js/${KIND === 'eight' ? 'vendor' : 'three'}/loom_samples.js`);
