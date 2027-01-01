// SPDX-License-Identifier: MPL-2.0
// What the tests of the standard version's files share: its firmware, its identity, and the page's own writer and reader.
import { readFileSync } from 'node:fs';
export const wasm = readFileSync(new URL('../site/standard.wasm', import.meta.url)), ID = process.env.FM1_ID ?? 'FM-1_07010000';      // (FM1_ID=FM-1_13000400: the number up to 0.9.1)
export * from '../site/js/standard.js';
export { keptOf, imaDecode } from '../site/js/vendor/loom_samples.js';
