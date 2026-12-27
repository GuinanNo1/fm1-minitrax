// SPDX-License-Identifier: MPL-2.0
// The standard version's two kinds, each with its own firmware: MiniTrax packs of eight songs, and the three songs of the
// packages up to 27 December 2026 (three/: that firmware's files, kept as they were; site/three.wasm its emulator).
import * as now from './vendor/loom_samples.js';
import * as before from './three/loom_samples.js';
import { standardFor } from './standard.js';

/** the kind a .mtx or .mtxpack file is for, by its backup's version */
export const kindOf = (file) => ((file[4] | file[5] << 8) >= 3 ? 'eight' : 'three');

export const KINDS = { eight: standardFor(now, 8, 26), three: standardFor(before, 3) };
