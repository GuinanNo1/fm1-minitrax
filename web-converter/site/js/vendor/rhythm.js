// Circuit Rhythm project (.ncs) parser. Reverse-engineered on 2026-11-07 from a hardware-saved
// project ("TEARDROP Final", project 0) against Components' empty template; see
// docs/circuit-rhythm-format.md. Shapes match js/vendor/ncs.js (Circuit Tracks) where the
// two formats overlap, so js/song.js can treat both alike.
//
// Layout (169092 bytes):
//   0x00  magic 'RUSE' (hardware-saved) or 'INIT' (Components' empty slot), u32 file size,
//         u32 1, u32 colour, then the 32-byte name at 0x10.
//   0x34  tempo, 0x35 swing, 0x36 swing sync rate (same as the Tracks).
//   0x38  16 scenes x 40 bytes: 8 chain entries [start, end, 0, 0] (tracks 1-8) at base+8,
//         then the scene's header at base+40 (byte 0 stored flag, byte 1 the mixer mutes
//         saved with the scene, bit t = track t muted), as on the Tracks.
//   0x2C0 scene chain [start, end, 0, 0]; 0x2C4 8 pattern chains (the live selection).
//   0x2E4 64 pattern blocks of 2600 bytes, block = track * 8 + pattern:
//         32 steps x 8 bytes [note, gate, micro mask, velocity, probability, sample, 0, 0],
//         then 40 bytes of settings [end, start, sync rate, direction, ...],
//         then 2304 bytes of automation: 12 lanes x 192 (step x 6 + micro-step), 0xFF = no lock.
//   0x28CE4 tail: +8..15 default sample slot per track; mixer and FX read into proj.mix.

export const RHYTHM_FILE_SIZE = 169092;
const SC_BASE = 0x38;
const BLOCK_BASE = 0x2e4;
const BLOCK_SIZE = 2600;
const STEP_SIZE = 8;
const STEPS = 32;
const TAIL = BLOCK_BASE + 64 * BLOCK_SIZE; // 0x28ce4
const T_DEFAULT_SAMPLES = 8;
export const NO_SAMPLE = 0xff;           // step sample byte: use the track's default sample

export function rhythmMagic(bytes) {
  const d = new Uint8Array(bytes);
  return String.fromCharCode(d[0], d[1], d[2], d[3]);
}

export function parseRhythm(buffer) {
  const d = new Uint8Array(buffer);
  if (d.length !== RHYTHM_FILE_SIZE) throw new Error(`Not a Circuit Rhythm project (size ${d.length}, expected ${RHYTHM_FILE_SIZE}).`);
  const magic = rhythmMagic(d);
  const dv = new DataView(d.buffer, d.byteOffset, d.byteLength);
  const proj = {
    magic,
    empty: magic === 'INIT',
    name: new TextDecoder('ascii').decode(d.subarray(0x10, 0x30)).replace(/[\s\0]+$/, ''),
    color: dv.getUint32(12, true),
    tempo: d[0x34],
    swing: d[0x35],
    swingSyncRate: d[0x36],
    scenes: [],
    sceneChain: { start: d[SC_BASE + 648], end: d[SC_BASE + 649] },
    patternChains: [],
    patterns: [],
    defaultSamples: Array.from(d.subarray(TAIL + T_DEFAULT_SAMPLES, TAIL + T_DEFAULT_SAMPLES + 8)),
    // Each track's Tune (tail row byte 16, 64 = centre); see docs/circuit-rhythm-format.md.
    trackTunes: Array.from({ length: 8 }, (_, t) => d[TAIL + 50 + t * 41 + 10]),
    // Scene mute recall (tail +950, 1 = on): found 2026-11-15 by diffing a project before and
    // after switching it on on the hardware.
    muteRecall: d[TAIL + 950],
    // The 16 Grid FX pads (pads 17-32, Rhythm 2.0), 7 bytes each from tail +952: effect type
    // (0-6: Beat Repeat, Reverser, Gater, Auto Filter, Digitise, Phaser, Vinyl Sim), then its
    // parameters. Found 4 Dec 2026 from Ian's VoodooFX save (pad 25 set to Phaser, pad 26's
    // rate changed); docs/circuit-rhythm-format.md.
    gridFx: Array.from({ length: 16 }, (_, i) => Array.from(d.subarray(TAIL + 952 + 7 * i, TAIL + 959 + 7 * i))),
    // The mix (docs/circuit-rhythm-format.md, tail): FX presets and values, FX off, each
    // track's 41 settings bytes (level +26, pan +27, sends +28/+29, sidechain +32..+36) and
    // sidechain presets. Read for MIDI2Rhythm's kept layout (js/m2r/mix.js).
    mix: {
      delayPreset: d[TAIL + 32], reverbPreset: d[TAIL + 33],
      scPresets: Array.from(d.subarray(TAIL + 42, TAIL + 50)),
      rows: Array.from({ length: 8 }, (_, t) => d.slice(TAIL + 50 + t * 41, TAIL + 91 + t * 41)),
      reverbValues: Array.from(d.subarray(TAIL + 378, TAIL + 381)),
      delayValues: Array.from(d.subarray(TAIL + 386, TAIL + 392)),
      fxOff: d[TAIL + 393] !== 0,
    },
  };
  for (let s = 0; s < 16; s++) {
    const base = SC_BASE + s * 40;
    const trackChains = [];
    for (let t = 0; t < 8; t++) trackChains.push({ start: d[base + 8 + t * 4], end: d[base + 9 + t * 4] });
    proj.scenes.push({ flags: d[base + 40], mask: d[base + 41], trackChains });
  }
  for (let t = 0; t < 8; t++) proj.patternChains.push({ start: d[SC_BASE + 652 + t * 4], end: d[SC_BASE + 653 + t * 4] });
  for (let t = 0; t < 8; t++) {
    const pats = [];
    for (let p = 0; p < 8; p++) {
      const o = BLOCK_BASE + (t * 8 + p) * BLOCK_SIZE;
      const steps = [];
      for (let i = 0; i < STEPS; i++) {
        const s = o + i * STEP_SIZE;
        steps.push({
          note: d[s], gate: d[s + 1], mask: d[s + 2] & 0x3f, velocity: d[s + 3],
          probability: d[s + 4], sample: d[s + 5],
        });
      }
      const st = o + STEPS * STEP_SIZE;
      pats.push({
        kind: 'sample',
        steps,
        settings: { playbackEnd: d[st], playbackStart: d[st + 1], syncRate: d[st + 2], direction: d[st + 3] },
        paramLocks: readLocks(d, o + AUTOMATION),
      });
    }
    proj.patterns.push(pats);
  }
  return proj;
}

// Automation (confirmed 3 Dec 2026, Ian's MACRO_TESTedit2 save; docs/circuit-rhythm-format.md):
// 12 lanes x 192 positions after the settings, position = step x 6 + micro-step, 0xFF = no lock.
// Returned as { lane name: { position: value } } with fractional step keys (3, 3.5, 3.833), as
// js/vendor/ncs.js does for the Tracks, or null when nothing is recorded.
export const RHYTHM_LANES = ['tune', 'start', 'length', 'slope', 'distortion', 'hp', 'lp', 'resonance',
  'reverb_send', 'delay_send', 'level', 'pan'];
const AUTOMATION = STEPS * STEP_SIZE + 40;   // block +296
const LANE = 192;
function readLocks(d, at) {
  let out = null;
  RHYTHM_LANES.forEach((key, l) => {
    for (let pos = 0; pos < LANE; pos++) {
      const v = d[at + l * LANE + pos];
      if (v === 0xff) continue;
      const step = Math.floor(pos / 6), micro = pos % 6;
      out ??= {};
      (out[key] ??= {})[micro ? Math.round((step + micro / 6) * 1000) / 1000 : step] = v;
    }
  });
  return out;
}

// Every sample slot a project refers to: each track's default sample and every step's own sample.
export function rhythmSampleRefs(proj) {
  const used = new Set(proj.defaultSamples);
  for (const pats of proj.patterns) for (const p of pats) for (const s of p.steps) {
    if (s.sample !== NO_SAMPLE) used.add(s.sample);
  }
  return used;
}

// Visit every byte of a project file that names a sample slot, in a fixed order: the 64 patterns'
// steps, the tracks' default samples, then the copy of those in the track rows. fn(slot, index)
// returns the slot to store. Steps on the track's default (NO_SAMPLE) are left alone. Returns the
// new bytes, or the same ones when nothing changed. rhythmMapRefs does the same, with the same
// indexes, to a parsed project in place.
export function rhythmMapBytes(bytes, fn) {
  if (bytes.length !== RHYTHM_FILE_SIZE || rhythmMagic(bytes) === 'INIT') return bytes;
  let out = bytes, n = 0;
  const visit = (at, i) => {
    if (bytes[at] === NO_SAMPLE) return;
    const v = fn(bytes[at], i);
    if (v === bytes[at]) return;
    if (out === bytes) out = bytes.slice();
    out[at] = v;
  };
  for (let b = 0; b < 64; b++) for (let k = 0; k < STEPS; k++) visit(BLOCK_BASE + b * BLOCK_SIZE + k * STEP_SIZE + 5, n++);
  for (let t = 0; t < 8; t++) visit(TAIL + T_DEFAULT_SAMPLES + t, n++);
  for (let t = 0; t < 8; t++) visit(TAIL + 50 + t * 41, n++);
  return out;
}
export function rhythmMapRefs(proj, fn) {
  let n = 0, changed = false;
  const visit = (obj, key, i) => {
    if (obj[key] === NO_SAMPLE) return;
    const v = fn(obj[key], i);
    if (v !== obj[key]) { obj[key] = v; changed = true; }
  };
  for (const pats of proj.patterns) for (const p of pats) for (const s of p.steps) visit(s, 'sample', n++);
  for (let t = 0; t < 8; t++) visit(proj.defaultSamples, t, n++);
  for (let t = 0; t < 8; t++) visit(proj.mix.rows[t], 0, n++);
  return changed;
}

// Change recorded or track Start and Length values, in a file or a parsed project (js/rd/regions.js).
// changes: [{ t, p, key: 'start' | 'length', x, from, to }]; p null = the track's own setting, else
// the lock at position x (step * 6 + micro-step) of that pattern. A value that is no longer `from`
// is left alone; back = true puts `from` back where `to` stands. Files: returns new bytes, or the
// same ones when nothing changed.
export function rhythmPatchBytes(bytes, changes, back = false) {
  if (bytes.length !== RHYTHM_FILE_SIZE || rhythmMagic(bytes) === 'INIT') return bytes;
  let out = bytes;
  for (const c of changes) {
    const l = RHYTHM_LANES.indexOf(c.key), [from, to] = back ? [c.to, c.from] : [c.from, c.to];
    const at = c.p == null ? TAIL + 50 + c.t * 41 + 10 + l : BLOCK_BASE + (c.t * 8 + c.p) * BLOCK_SIZE + AUTOMATION + l * LANE + c.x;
    if (out[at] !== from) continue;
    if (out === bytes) out = bytes.slice();
    out[at] = to;
  }
  return out;
}
export function rhythmPatchProject(proj, changes, back = false) {
  for (const c of changes) {
    const [from, to] = back ? [c.to, c.from] : [c.from, c.to];
    if (c.p == null) { const row = proj.mix.rows[c.t], i = 10 + RHYTHM_LANES.indexOf(c.key); if (row[i] === from) row[i] = to; continue; }
    const locks = proj.patterns[c.t][c.p].paramLocks?.[c.key] ?? {};
    for (const pos of Object.keys(locks)) if (Math.round(Number(pos) * 6) === c.x && locks[pos] === from) locks[pos] = to;
  }
}

// Write a parsed project (parseRhythm's shape, edited) back over the bytes it came from (or a
// template): RhythmDECK's Save. Everything parseRhythm reads is written back; every other byte
// stays as it was, so what isn't decoded yet (sample modes, the per-sample table) survives.
// The magic becomes 'RUSE' (a project saved on the hardware), as a Save on the Rhythm does.
export function writeRhythm(proj, base) {
  const d = new Uint8Array(base.length === RHYTHM_FILE_SIZE ? base.slice() : new Uint8Array(RHYTHM_FILE_SIZE));
  const dv = new DataView(d.buffer);
  d.set([0x52, 0x55, 0x53, 0x45], 0);   // RUSE
  dv.setUint32(4, RHYTHM_FILE_SIZE, true);
  if (!dv.getUint32(8, true)) dv.setUint32(8, 1, true);
  dv.setUint32(12, proj.color >>> 0, true);
  d.set(new TextEncoder().encode(String(proj.name ?? '').replace(/[^\x20-\x7e]/g, '?').slice(0, 32).padEnd(32, ' ')), 0x10);
  d[0x34] = proj.tempo;
  d[0x35] = proj.swing;
  d[0x36] = proj.swingSyncRate;
  proj.scenes.forEach((sc, s) => {
    const b = SC_BASE + s * 40;
    sc.trackChains.forEach((c, t) => { d[b + 8 + t * 4] = c.start; d[b + 9 + t * 4] = c.end; });
    d[b + 40] = sc.flags; d[b + 41] = sc.mask;
  });
  d[SC_BASE + 648] = proj.sceneChain.start;
  d[SC_BASE + 649] = proj.sceneChain.end;
  proj.patternChains.forEach((c, t) => { d[SC_BASE + 652 + t * 4] = c.start; d[SC_BASE + 653 + t * 4] = c.end; });
  for (let t = 0; t < 8; t++) {
    for (let p = 0; p < 8; p++) {
      const o = BLOCK_BASE + (t * 8 + p) * BLOCK_SIZE;
      const pat = proj.patterns[t][p];
      pat.steps.forEach((s, i) => {
        const so = o + i * STEP_SIZE;
        d[so] = s.note; d[so + 1] = s.gate; d[so + 2] = s.mask & 0x3f; d[so + 3] = s.velocity;
        d[so + 4] = s.probability; d[so + 5] = s.sample;
      });
      const st = o + STEPS * STEP_SIZE;
      d[st] = pat.settings.playbackEnd; d[st + 1] = pat.settings.playbackStart;
      d[st + 2] = pat.settings.syncRate; d[st + 3] = pat.settings.direction;
      writeLocks(d, o + AUTOMATION, pat.paramLocks);
    }
  }
  const m = proj.mix;
  m.rows.forEach((row, t) => { d.set(row.slice(0, 41), TAIL + 50 + t * 41); });
  // The default sample is also row byte 0 (TEARDROP has saves where the two differ, so they are
  // written as they are; RhythmDECK changes both together).
  proj.defaultSamples.forEach((v, t) => { d[TAIL + T_DEFAULT_SAMPLES + t] = v; });
  d[TAIL + 32] = m.delayPreset;
  d[TAIL + 33] = m.reverbPreset;
  d.set(m.scPresets.slice(0, 8), TAIL + 42);
  d.set(m.reverbValues.slice(0, 3), TAIL + 378);
  d.set(m.delayValues.slice(0, 6), TAIL + 386);
  d[TAIL + 393] = m.fxOff ? 1 : 0;
  d[TAIL + 950] = proj.muteRecall ? 1 : 0;
  proj.gridFx.forEach((fx, i) => d.set(fx.slice(0, 7), TAIL + 952 + 7 * i));
  return d;
}

// paramLocks ({ lane: { position: value } }, fractional step keys) back into the 12 lanes.
function writeLocks(d, at, locks) {
  d.fill(0xff, at, at + RHYTHM_LANES.length * LANE);
  if (!locks) return;
  RHYTHM_LANES.forEach((key, l) => {
    for (const [pos, v] of Object.entries(locks[key] ?? {})) {
      const x = Math.round(Number(pos) * 6);
      if (x >= 0 && x < LANE) d[at + l * LANE + x] = Math.max(0, Math.min(127, v));
    }
  });
}
