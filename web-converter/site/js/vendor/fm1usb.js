// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 Charles Vestal
// Copyright (C) 2026 Chris Farrell (the FM-1's usual port names)
// Made by firmware/usb.mjs from fm1-base's web/backup/index.html and web/fm1ports.js, and app/web/backup/extras.js. Don't edit.
import { BANK_SIZE, BANK_HDR, READ_MAX, crc32, parseHeader, unpack7, frames, BANK_MAX_DATA, BANK_VER, BANK_MAGIC } from './loom_samples.js';
const FW = { name: "MiniTraxFM", id: "FM-1_07|FM-1_13", magic: "MTXB", version: Number("4"), versionMin: Number("1"), ext: "mtxpack" };
const PB = (() => {
  const HS_QUERY = [0xF0, 0x00, 0x32, 0x45, 0x00, 0x00, 0x00, 0x40, 0x7F, 0xF7];   // fm1_install.py / fm1ota.js
  // the one with the body 01: the whole identity (HS_QUERY gets NAME_ and three digits, M-UPGRADE 3.11's limit)
  const HS_FULL = [0xF0, 0x00, 0x32, 0x45, 0x08, 0x00, 0x00, 0x40, 0x00, 0x7E, 0x01, 0xF7];
  const RS_REQ = 0x41, BU_REQ = 0x42, BU_END = 0x43;
  const OK_ADDR = 0xC0000000, ASK_ADDR = 0xC1000000, FAIL_ADDR = 0xCF000000;
  const NAME = FW.name, MAGIC = [...FW.magic].map((c) => c.charCodeAt(0)), VERSION = FW.version;   // app.h's
  const VERSION_MIN = Number.isInteger(FW.versionMin) ? FW.versionMin : VERSION;   // (unfilled: its own only)
  const HEAD = 16, REC = 8, PAYLOAD_MAX = 3840, LEFT = 0xFFFF, MAXDATA = 512;
  const PLAYING = 10, DECLINED = 11, TIMEOUT = 13;
  const IDS = FW.id.split("|"), ID = IDS[0];                       // the firmware's package identity (its prefix, or
                                                                   // its builds' prefixes)
  const ours = (id) => IDS.some((p) => id.startsWith(p));
  const DELAY = { poll: 500, idle: 10000, ask: 75000, first: 3000, hs: 1000, hsFull: 600 };   // ms, as fm1_backup.py
  const ERRORS = {
    1: "the file's size", 2: "the transfer (a piece of the file did not arrive)", 3: "the file's head",
    4: "a part's header", 5: "a part's check (a byte changed on the way)", 6: "the whole file's check",
    7: `erasing ${NAME}'s memory`, 8: `writing ${NAME}'s memory`, 9: "reading back what was written",
    10: `${NAME} is playing`, 11: "HOME was pressed on the FM-1",
    12: `writing the last step (${NAME} finishes it when it's switched on again)`,
    13: "no answer on the FM-1 within a minute",
    14: "the room in the FM-1's memory. If your FM-1 has a card, put it in and turn the FM-1 off and on",
  };

  function fail(code, msg) { const e = new Error(msg); e.code = code; return e; }

  function pack7(data) {
    const out = []; let acc = 0, nb = 0;
    for (const b of data) { acc |= b << nb; nb += 8; while (nb >= 7) { out.push(acc & 0x7F); acc >>>= 7; nb -= 7; } }
    if (nb) out.push(acc & 0x7F);
    return out;
  }
  function unpack7(s) {
    const out = []; let acc = 0, nb = 0;
    for (const b of s) { acc |= (b & 0x7F) << nb; nb += 7; while (nb >= 8) { out.push(acc & 0xFF); acc >>>= 8; nb -= 8; } }
    return out;
  }
  const CRC_T = (() => {
    const t = new Uint32Array(256);
    for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; t[n] = c >>> 0; }
    return t;
  })();
  function crc32(bytes, start = 0, end = bytes.length) {          // zlib's
    let c = 0xFFFFFFFF;
    for (let i = start; i < end; i++) c = CRC_T[(c ^ bytes[i]) & 0xFF] ^ (c >>> 8);
    return (c ^ 0xFFFFFFFF) >>> 0;
  }
  const u16 = (b, o) => b[o] | b[o + 1] << 8;
  const u32 = (b, o) => (b[o] | b[o + 1] << 8 | b[o + 2] << 16 | b[o + 3] << 24) >>> 0;
  const le32 = (v) => [v & 0xFF, (v >>> 8) & 0xFF, (v >>> 16) & 0xFF, (v >>> 24) & 0xFF];

  // a host message in the update's framing (ota.c ota_take)
  function frame(cmd, body) {
    const n = body.length; let s = 0;
    for (const b of body) s += b;
    return [0xF0, ...pack7([0x00, 0x59, cmd, n & 0xFF, (n >> 8) & 0xFF, 0, ...body, ~s & 0xFF]), 0xF7];
  }
  // a device message -> {cmd, body} or null
  function parseFrame(pkt) {
    if (pkt.length < 2 || pkt[0] !== 0xF0 || pkt[pkt.length - 1] !== 0xF7) return null;
    const u = unpack7(pkt.slice(1, -1));
    if (u.length < 7 || u[0] !== 0 || u[1] !== 0x59) return null;
    const n = u[3] | u[4] << 8 | u[5] << 16;
    if (n + 7 !== u.length) return null;
    let s = 0;
    for (let i = 6; i < 6 + n; i++) s += u[i];
    if ((~s & 0xFF) !== u[6 + n]) return null;
    return { cmd: u[2], body: u.slice(6, 6 + n) };
  }
  // the answer to a read request (fm1_install.py response)
  function response(addr, data, fl = 0) {
    const n = data.length;
    const body = [0x00, 0x59, 0x30, (n + 8) & 0xFF, ((n + 8) >> 8) & 0xFF, 0, fl, ...le32(addr), n & 0xFF, (n >> 8) & 0xFF, 0, ...data];
    let s = 0;
    for (let i = 6; i < body.length; i++) s += body[i];
    body.push(~s & 0xFF);
    return [0xF0, ...pack7(body), 0xF7];
  }
  function parseRequest(pkt) {
    if (pkt.length < 2 || pkt[0] !== 0xF0 || pkt[pkt.length - 1] !== 0xF7) return null;
    const u = unpack7(pkt.slice(1, -1));
    if (u.length !== 15 || u[0] !== 0 || u[1] !== 0x59 || u[2] !== 0x30) return null;
    let s = 0;
    for (let i = 6; i < 14; i++) s += u[i];
    if ((~s & 0xFF) !== u[14]) return null;
    return { fl: u[6], addr: u32(u, 7), len: u[11] | u[12] << 8 | u[13] << 16 };
  }
  function parseIdentity(pkt) {
    if (pkt.length < 2 || pkt[0] !== 0xF0 || pkt[pkt.length - 1] !== 0xF7) return null;
    const d = unpack7(pkt.slice(1, -1));
    if (d.length !== 34 || d[0] !== 0 || d[1] !== 0x59 || d[2] !== 0x11) return null;
    const z = d.indexOf(0, 6);                   // the text up to its first zero (bytes after it may carry data)
    const txt = String.fromCharCode(...d.slice(6, z < 0 || z > 33 ? 33 : z));
    return /^[^_]+_\d+$/.test(txt) ? txt : null;
  }

  // a backup file checked whole -> {flags, objs: [{obj, data, left}], left: how many the firmware couldn't reach and
  // left out (device/backup.c BU_LEFT: a card's, the card out; a restore leaves them as they are)}; throws (code "file") with what is wrong in plain words
  function parse(image) {
    const bad = (m) => fail("file", m);
    if (image.length < HEAD + 4) throw bad(`This file is too short to be a ${NAME} backup.`);
    if (MAGIC.some((b, i) => image[i] !== b)) throw bad(`This file is not a ${NAME} backup.`);
    const ver = u16(image, 4), n = u16(image, 6), flags = u32(image, 8);
    if (u32(image, 12) !== crc32(image, 0, 12)) throw bad("This backup is damaged (its head).");
    // an older version's backups restore too, as far back as APP_BACKUP_VERSION_MIN (device/backup.c: the parts it
    // lacks restore as none, and the firmware reads the older saves as it would anyway)
    if (ver < VERSION_MIN) throw bad(`This is a backup from an older ${NAME} (version ${ver}). This ${NAME} can't restore it. Nothing was changed.`);
    if (ver > VERSION) throw bad(`This is a backup from a newer ${NAME} (version ${ver}). Update this ${NAME} first, then restore it.`);
    if (image.length < HEAD + n * REC + 4) throw bad("This backup is cut short.");
    const objs = []; let pos = HEAD;
    for (let k = 0; k < n; k++) {
      if (pos + REC > image.length) throw bad("This backup is cut short.");
      const obj = u16(image, pos), ln = u16(image, pos + 2), crc = u32(image, pos + 4);
      pos += REC;
      if (ln === LEFT && !crc) { objs.push({ obj, data: new Uint8Array(0), left: true }); continue; }
      if (ln > PAYLOAD_MAX || pos + ln + 4 > image.length) throw bad(`This backup is damaged (part ${k + 1}).`);
      if (crc32(image, pos, pos + ln) !== crc) throw bad(`This backup is damaged (part ${k + 1}: a byte changed).`);
      objs.push({ obj, data: image.subarray(pos, pos + ln) });
      pos += ln;
    }
    if (pos + 4 !== image.length || u32(image, pos) !== crc32(image, 0, pos)) throw bad("This backup is damaged (the whole file's check).");
    return { flags, objs, left: objs.filter((o) => o.left).length };
  }
  // a file -> {image: the backup itself, sections: [{tag, data}]}: the firmware's sections after the backup's own
  // CRC (EXTRAS); throws (code "file") on a damaged one. The backup itself is checked by parse.
  function split(file) {
    const bad = (m) => fail("file", m);
    let pos = HEAD;
    if (file.length >= HEAD) {
      const n = u16(file, 6);
      for (let k = 0; k < n && pos + REC <= file.length; k++) { const ln = u16(file, pos + 2); pos += REC + (ln === LEFT ? 0 : ln); }
    }
    pos += 4;
    if (pos >= file.length) return { image: file, sections: [] };
    const sections = []; let at = pos;
    while (at < file.length) {
      if (at + 8 > file.length) throw bad("This backup is damaged (a section after it is cut short).");
      const tag = String.fromCharCode(...file.subarray(at, at + 4)), ln = u32(file, at + 4);
      if (at + 8 + ln + 4 > file.length) throw bad(`This backup is damaged (its section ${tag} is cut short).`);
      const data = file.subarray(at + 8, at + 8 + ln);
      if (u32(file, at + 8 + ln) !== crc32(data)) throw bad(`This backup is damaged (its section ${tag}: a byte changed).`);
      sections.push({ tag, data });
      at += 8 + ln + 4;
    }
    return { image: file.subarray(0, pos), sections };
  }
  function join(image, sections) {
    const parts = [image];
    for (const { tag, data } of sections) {
      const head = new Uint8Array(8);
      for (let i = 0; i < 4; i++) head[i] = tag.charCodeAt(i);
      head.set(le32(data.length), 4);
      parts.push(head, data, Uint8Array.from(le32(crc32(data))));
    }
    const out = new Uint8Array(parts.reduce((a, p) => a + p.length, 0));
    let o = 0;
    for (const p of parts) { out.set(p, o); o += p.length; }
    return out;
  }
  function summary(objs) {
    const used = objs.filter((o) => o.data.length).length;
    const total = objs.reduce((a, o) => a + o.data.length, 0);
    return `${used} of ${objs.length} parts with something saved (${total.toLocaleString("en")} bytes)`;
  }

  // send a handshake -> the identity answered, null (no answer in ms), false (the send failed)
  async function ask(link, query, ms) {
    if (!link.send(query)) return false;
    const end = Date.now() + ms;
    while (Date.now() < end) {
      const p = await link.read(end - Date.now());
      if (!p) break;
      const id = parseIdentity(p);
      if (id) return id;
    }
    return null;
  }
  // the identity (fm1ota.js handshake): HS_QUERY, then HS_FULL when the answer is NAME_ and three digits; the plain
  // answer when nothing answers HS_FULL (M-VAVE's, an older build)
  async function handshake(link, tries = 2) {
    link.drain();
    for (let t = 0; t < tries; t++) {
      const id = await ask(link, HS_QUERY, DELAY.hs);
      if (id === false) return null;
      if (id === null) continue;
      if (/^ota-/i.test(id) || !/^[^_]+_\d{3}$/.test(id)) return id;
      const full = await ask(link, HS_FULL, DELAY.hsFull);
      return full && full.split("_")[0] === id.split("_")[0] && full.startsWith(id) ? full : id;
    }
    return null;
  }

  // finding FM-1s on Web MIDI: web/fm1ports.js, inlined by tools/make_site.py
  // SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 Charles Vestal
// Copyright (C) 2026 Chris Farrell (the FM-1's usual port names, and other ports asked only once allowed: from
//   fm-static, github.com/seajaysec/fm-static, by his permission under MPL-2.0: seajaysec/fm-static#1)
//
// Finding FM-1s on Web MIDI, one copy for every page: fm1-base's installer (through fm1ota.js) and backup page, and
// the FM-1 Screen Reader's page (fm1-reader web/reader.js). fm1-reader keeps a copy of this file, made and checked by
// its tools/sync_announce.sh: change it here.
//
// A port is asked who it is in one of two ways:
//  - The screen reader's HELLO (fm1-reader PROTOCOL.md): F0 7D 53 52 01 01 F7. 7D is the ID for non-commercial use,
//    which other gear ignores, so a HELLO goes to every port, ASK_TRIES times while the port stays plugged in. Every
//    firmware on fm1-base answers it (device/announce.c) with its name and the link to its words file, whatever its
//    port is called. M-VAVE's firmware and the update loader don't.
//  - The update protocol's identity query (fm1ota.js handshake): M-VAVE's own SysEx, which the stock firmware and the
//    loader answer too. It goes only to an askable port: one with a usual name (PORT_NAMES), one the user picked, or
//    one that answered a HELLO.
// A HELLO answer is told from the HELLO itself by the name in it: a loopback (macOS's IAC bus, a DAW's MIDI through)
// sends the HELLO back as it went out, with no name.

// port names asked without being picked (any case, part of the name). "FM1": the Open firmware's "FM1 Community"
// The FM-1 firmwares of the family name their own port after themselves (an FM-1 running one shows as that name alone):
// "optimist", "sloop", "melodee", "loom-8" / "loom8", as tools/fm1ports.py asks them too.
const PORT_NAMES = ["fm-1", "fm1", "felucca", "ota", "composite", "sinco", "usb-midi", "optimist", "sloop", "melodee", "loom-8", "loom8"];
function usualName(name, names = PORT_NAMES) {
  const n = (name || "").toLowerCase();
  return names.some((p) => n.includes(p));
}

// never a Bluetooth MIDI port: an FM-1 paired over Bluetooth shows one beside its USB port, an install or a backup over
// it is not offered, and it answers nothing asked of it. bluetooth = true: a list the user picks from by hand (the mirror
// page's two drop-downs) keeps them, after the others
const IS_BLUETOOTH = (name) => /bluetooth/i.test(name || "");
const livePorts = (map, bluetooth = false) => {
  const live = [...map.values()].filter((p) => p.state !== "disconnected" && (bluetooth || !IS_BLUETOOTH(p.name)));
  return bluetooth ? [...live.filter((p) => !IS_BLUETOOTH(p.name)), ...live.filter((p) => IS_BLUETOOTH(p.name))] : live;
};

// an input's output: the one with its name; else the only one with its name but for a number at the end (Windows
// numbers each port); else the only output there is. null: none. A Bluetooth input (picked by hand) looks among the
// Bluetooth outputs too
function outputFor(access, input) {
  const outs = livePorts(access.outputs, IS_BLUETOOTH(input.name));
  const bare = (s) => (s || "").replace(/\s+\d+$/, "");
  const same = outs.filter((o) => bare(o.name) === bare(input.name));
  return outs.find((o) => o.name === input.name) || (same.length === 1 ? same[0] : null) ||
    (outs.length === 1 ? outs[0] : null);
}

// every plugged-in input that has an output: [{ name, input, output }]
function pairs(access) {
  return livePorts(access.inputs).map((input) => ({ name: input.name || "", input, output: outputFor(access, input) }))
    .filter((p) => p.output);
}

// ---------------------------------------------------------------- the screen reader's HELLO (fm1-reader PROTOCOL.md)
const SR = [0x7D, 0x53, 0x52];
const SR_HELLO = 1, SR_BYE = 2, SR_WHERE = 3, SR_SAY = 16, SR_VER = 1;
const ASK_TRIES = 3;
const srFrame = (cmd, ...args) => [0xF0, ...SR, cmd, ...args, 0xF7];
const isSr = (d) => !!d && d[0] === 0xF0 && d[1] === SR[0] && d[2] === SR[1] && d[3] === SR[2];

// a HELLO answer -> { name, words } (words: the https link to its words file, or ""), or null when it is none: a
// HELLO sent back by a loopback has no name
function srHello(d) {
  if (!isSr(d) || d[4] !== SR_HELLO || d[d.length - 1] !== 0xF7) return null;
  const [name = "", words = ""] = String.fromCharCode(...Array.from(d.slice(6, d.length - 1)).filter((b) => b < 128))
    .split("\0");
  if (!name) return null;
  return { name, words: /^https:\/\/[^\s"']+\.json$/.test(words) ? words : "" };
}

// which outputs a HELLO goes to now: every output ASK_TRIES times after it appears, then only the ones that answered
// (a reader keeps those listening). Other gear on the computer gets three short SysEx it ignores, not one every two
// seconds. forget(id) when a port is unplugged or lost: it is asked again
class Asking {
  constructor(tries = ASK_TRIES) { this.tries = tries; this.n = new Map(); }
  due(output, answered = false) {
    const k = this.n.get(output.id) || 0;
    if (!answered && k >= this.tries) return false;
    this.n.set(output.id, k + 1);
    return true;
  }
  forget(id) { this.n.delete(id); }
  clear() { this.n.clear(); }
}

// one search: the port pairs that answer a HELLO -> [{ name, firmware, words, input, output }] (firmware: the name
// and version it gives, e.g. "X0X 1.1"). Asks up to `tries` times, `ms` apart, stopping when every port has answered;
// skip(name): ports not to ask. No BYE after it: a device stops by itself 5 s after the last HELLO, and a BYE would
// also stop a reader page that is listening to it
async function askAll(access, { ms = 500, tries = ASK_TRIES, skip = () => false } = {}) {
  const ps = pairs(access).filter((p) => !skip(p.name));
  const got = new Map();
  const ears = ps.map((p) => [p, (e) => {
    const h = srHello(e.data);
    if (h && !got.has(p.input)) got.set(p.input, { name: p.name, firmware: h.name, words: h.words, input: p.input, output: p.output });
  }]);
  for (const [p, f] of ears) {
    try { await p.input.open(); } catch (_) { /* taken: it answers nothing */ }
    p.input.addEventListener("midimessage", f);
  }
  try {
    for (let t = 0; t < tries && got.size < ps.length; t++) {
      const sent = new Set();
      for (const p of ps) {
        if (got.has(p.input) || sent.has(p.output)) continue;
        sent.add(p.output);
        try { p.output.send(srFrame(SR_HELLO, SR_VER)); } catch (_) { /* unplugged */ }
      }
      await new Promise((r) => setTimeout(r, ms));
    }
  } finally {
    for (const [p, f] of ears) p.input.removeEventListener("midimessage", f);
  }
  return [...got.values()];
}

  // the first MIDI port pair that answers as an FM-1 (ports named after the firmware first); a Link from makeLink(input, output).
  // Never probe other gear with the identity query: only ports with an FM-1's usual names (fm1ports.js PORT_NAMES, but
  // the update loader's "ota": a backup is never made from it), the ones in allowed (the user's picks, web/fm1ota.js's
  // allow), and the ones that answer the screen reader's HELLO (every fm1-base firmware does; asked when no other
  // port answers); with only, that one port
  const NAME_RE = new RegExp(NAME.replace(/[.*+?^${}()|[\]\\]/g, "\\$&"), "i");
  const USUAL = PORT_NAMES.filter((n) => n !== "ota");
  // never a Bluetooth MIDI port: an FM-1 paired over Bluetooth shows one beside its USB port and it never answers
  const BLUETOOTH_RE = /bluetooth/i;
  const askable = (name, allowed) => !BLUETOOTH_RE.test(name || "") &&
    (NAME_RE.test(name || "") || usualName(name, USUAL) || allowed.includes(name));
  // the input port names the page does not ask by itself, that have an output (for Try)
  function others(access, allowed = []) {
    return [...new Set(pairs(access).map((p) => p.name).filter((n) => !askable(n, allowed) && !BLUETOOTH_RE.test(n)))];
  }
  async function find(access, makeLink, allowed = [], only = null) {
    let other = null;
    const ask = async (ins) => {
      for (const input of ins) {
        const output = outputFor(access, input);
        if (!output) continue;
        try { await input.open(); await output.open(); } catch (_) { continue; }
        const link = makeLink(input, output);
        const id = await handshake(link);
        if (id && ours(id)) return { link, id, name: input.name };
        if (id) other = other || id;
        link.close();
      }
      return null;
    };
    const ins = livePorts(access.inputs).filter((p) => !BLUETOOTH_RE.test(p.name || "") &&
      (only != null ? p.name === only : askable(p.name, allowed)));
    ins.sort((a, b) => NAME_RE.test(b.name) - NAME_RE.test(a.name));
    let dev = await ask(ins);
    if (!dev && only == null) {
      const heard = await askAll(access, { skip: (n) => askable(n, allowed) || BLUETOOTH_RE.test(n) });
      dev = await ask(heard.map((h) => h.input));
    }
    if (dev) return dev;
    if (other) throw fail("model", `The FM-1 runs other firmware (${other}), not ${NAME}. Install ${NAME} first.`);
    throw fail("notfound", `${NAME} not found. Plug the FM-1 in with a USB data cable, close other apps that use its MIDI, and try again.`);
  }

  // the device's backup frames until its end frame -> {image, flags} (checked)
  async function backup(link, onProgress = () => {}) {
    link.drain();
    link.send(frame(BU_REQ, MAGIC));
    const got = []; let last = Date.now(), first = true;
    for (;;) {
      const pkt = await link.read(DELAY.poll);
      if (!pkt) {
        if (link.lost) throw fail("lost", "The FM-1 was disconnected. Plug it in and press Back up again.");
        if (Date.now() - last > (first ? DELAY.first : DELAY.idle)) {
          throw fail("stopped", first ? `${NAME} didn't answer. If it's an older ${NAME} without backup, update it on the Install page.`
                                      : `${NAME} stopped sending. Press Back up again.`);
        }
        continue;
      }
      const f = parseFrame(pkt);
      if (!f) continue;
      last = Date.now();
      if (f.cmd === BU_REQ && f.body.length >= 4) {
        first = false;
        if (u32(f.body, 0) !== got.length) throw fail("lost", "A piece of the backup went missing on the way. Press Back up again.");
        for (let i = 4; i < f.body.length; i++) got.push(f.body[i]);
        onProgress(got.length);
      } else if (f.cmd === BU_END && f.body.length >= 10) {
        const n = u32(f.body, 0), crc = u32(f.body, 4), status = f.body[8], flags = f.body[9];
        if (status) throw fail("flash", `${NAME} could not read everything it saves, in its memory or on its card (status ${status}). Try again.`);
        const image = Uint8Array.from(got);
        if (n !== image.length || crc !== crc32(image)) throw fail("lost", "The backup arrived damaged. Press Back up again.");
        try { parse(image); } catch (e) { throw fail("lost", `The backup arrived damaged (${e.message}). Press Back up again.`); }
        return { image, flags };
      }
    }
  }

  // send a checked backup image: answer the FM-1's reads until it reports -> 0 restored, else its code (PLAYING, DECLINED, ...)
  async function restore(link, image, onEvent = () => {}) {
    parse(image);                                                  // (the page checked it already: never send a bad one)
    link.drain();
    link.send(frame(RS_REQ, [...le32(image.length), ...le32(crc32(image))]));
    let last = Date.now(), idle = DELAY.first, asked = 0;
    for (;;) {
      const pkt = await link.read(DELAY.poll);
      if (!pkt) {
        if (link.lost) throw fail("lost", `The FM-1 was disconnected. Nothing changed, unless ${NAME} said RESTORED.`);
        if (Date.now() - last > idle) {
          throw fail("stopped", asked ? `${NAME} stopped asking for the file. Nothing changed.`
                                      : `${NAME} didn't answer. If it's an older ${NAME} without restore, update it on the Install page.`);
        }
        continue;
      }
      const r = parseRequest(pkt);
      if (!r) continue;
      last = Date.now(); idle = DELAY.idle; asked++;
      const top = (r.addr & 0xFF000000) >>> 0;
      if (top === OK_ADDR || top === FAIL_ADDR || top === ASK_ADDR) {
        link.send(response(r.addr, [0x73, 0x75, 0x63, 0x63, 0x65, 0x73, 0x73, 0], r.fl));   // "success\0"
        if (r.addr === ASK_ADDR) { idle = DELAY.ask; onEvent("ask"); continue; }
        return r.addr === OK_ADDR ? 0 : (r.addr & 0xFFFF) || 99;
      }
      if (r.len > MAXDATA || r.addr >= image.length) throw fail("badreq", `${NAME} asked for a part outside the file (${r.addr.toString(16)}+${r.len}). Nothing changed.`);
      const data = Array.from(image.subarray(r.addr, r.addr + r.len));
      while (data.length < r.len) data.push(0);
      if (!link.send(response(r.addr, data, r.fl))) throw fail("lost", "The FM-1 was disconnected. Nothing changed.");
      onEvent("progress", Math.min(r.addr + r.len, image.length) * 100 / image.length);
    }
  }

  return { HS_QUERY, HS_FULL, RS_REQ, BU_REQ, BU_END, OK_ADDR, ASK_ADDR, FAIL_ADDR, VERSION, VERSION_MIN, PLAYING, DECLINED, TIMEOUT, ID, IDS, NAME, MAGIC, DELAY, ERRORS,
           ours, handshake, pack7, unpack7, crc32, frame, parseFrame, response, parseRequest, parseIdentity, parse, split, join, summary, find, others, backup,
           restore };
})();

const EXTRAS = (() => {
// SPDX-License-Identifier: MPL-2.0
// LOOM-8's sample bank as a section of the backup file (fm1-base's web/backup page, EXTRAS; tag "LSMP"): read back
// through SMP_READ (17), written as the samples page writes it (BEGIN 11, WRITE 12, HDR 16, END 13; ERASE 14 for a
// bank with no samples), app/samples.c. The section is the bank's image as tools/loom_samples.py backup / extract
// make it (the 2048-byte header, then the data; a header alone with a count of 0 for an empty bank), so
// "loom_samples.py restore" takes the file too. tools/make_pages.py inlines it after app/web/samples/loom_samples.js,
// both inside one function that returns EXTRAS; tests/host/backup_web.mjs runs it against a simulated FM-1.
const SB = [0x7D, 0x46, 0x4C];
const SB_RC = { 1: "size or offset", 2: "erase", 3: "write", 4: "not begun", 5: "header", 6: "the data's check",
  7: "no samples", 8: "an update record's mark" };

// one request, its answer (the bytes after the command; one that is(r) accepts: a read's or a write's own offset, not
// a late answer to an earlier one) or an error; link: fm1-base's backup page Link
async function sbReq(link, cmd, args, ms = 3000, is = () => true) {
  link.send([0xF0, ...SB, cmd, ...args, 0xF7]);
  const end = Date.now() + ms;
  for (;;) {
    const left = end - Date.now();
    if (left <= 0 || link.lost) throw new Error("LOOM-8 stopped answering.");
    const p = await link.read(left);
    if (p && p.length > 5 && p[1] === SB[0] && p[2] === SB[1] && p[3] === SB[2] && p[4] === cmd && is(p.slice(5, -1))) return p.slice(5, -1);
  }
}
const off3 = (o) => [o & 0x7F, (o >> 7) & 0x7F, (o >> 14) & 0x7F];
const sameOff = (r, o) => r[1] === (o & 0x7F) && r[2] === ((o >> 7) & 0x7F) && r[3] === ((o >> 14) & 0x7F);

// n bytes of the bank from virtual offset off (224 a request; a lost answer asked again)
async function sbRead(link, off, n, onPart) {
  const out = new Uint8Array(n);
  for (let at = 0; at < n;) {
    const want = Math.min(READ_MAX, n - at), adr = off + at;
    let r = null;
    for (let k = 1; !r; k++) {
      try { r = await sbReq(link, 17, [0, ...off3(adr), want & 0x7F, want >> 7], 3000, (a) => sameOff(a, adr)); }
      catch (e) { if (k >= 4) throw e; }
    }
    if (r[4]) throw new Error(r[4] === 4 ? "LOOM-8 is in the middle of writing its samples. Try again when it's done."
                                         : `LOOM-8 couldn't read its samples (${SB_RC[r[4]] || r[4]}).`);
    const b = unpack7(r.slice(5));
    if (b.length < want) throw new Error("A piece of the samples went missing on the way. Press Back up again.");
    out.set(b.subarray(0, want), at);
    at += want;
    if (onPart) onPart(at / n);
  }
  return out;
}

function emptyBank() {
  const hdr = new Uint8Array(BANK_HDR), v = new DataView(hdr.buffer);
  v.setUint32(0, BANK_MAGIC, true);
  v.setUint16(4, BANK_VER, true);
  v.setUint32(16, BANK_SIZE, true);
  return hdr;
}

// a section's bank image checked -> {count, used, img, big} (throws in plain words). big: more than this bank holds,
// from a LOOM-8 before 0.19, whose bank was 16 KB larger (REGIONS): its samples are left out of a restore, the FM-1's
// kept (the user: projects and presets back, the samples as they are)
function bankOf(data) {
  const h = data.length >= BANK_HDR ? parseHeader(data.subarray(0, BANK_HDR)) : null;
  if (!h || data.length !== BANK_HDR + h.dataLen) throw new Error("The samples in this backup are damaged.");
  if (crc32(data.subarray(BANK_HDR)) !== h.crc) throw new Error("The samples in this backup are damaged (a byte changed).");
  return { count: h.count, used: h.dataLen, img: data, big: h.dataLen > BANK_MAX_DATA };
}
const kb = (n) => Math.round(n / 1024);

const LOOM_SAMPLES = {
  tag: "LSMP",
  what: "the samples",
  async backup(link, onProgress = () => {}) {
    const info = await sbReq(link, 15, [0]);
    if (info[0] !== 2) throw new Error("This LOOM-8 is too old to back up its samples. Update it from the Install page.");
    if (!info[5]) { onProgress(1); return emptyBank(); }
    const hdr = await sbRead(link, 0, BANK_HDR);
    const h = parseHeader(hdr);
    if (!h || h.dataLen > BANK_MAX_DATA) throw new Error("LOOM-8's samples could not be read (their header).");
    const data = await sbRead(link, BANK_HDR, h.dataLen, onProgress);
    if (crc32(data) !== h.crc) throw new Error("The samples arrived damaged. Press Back up again.");
    const img = new Uint8Array(BANK_HDR + data.length);
    img.set(hdr);
    img.set(data, BANK_HDR);
    return img;
  },
  check(data) {
    const b = bankOf(data);
    if (b.big)
      return { said: `${b.count} samples (${kb(b.used)} KB)`,
        note: `These samples take ${kb(b.used)} KB, and this LOOM-8's sample bank holds ${kb(BANK_MAX_DATA)} KB, so the ` +
              "samples on the FM-1 stay as they are. To choose which of them to bring back, open the Samples page and add this " +
              "backup file there." };
    return b.count ? `${b.count} sample${b.count === 1 ? "" : "s"} (${Math.round(b.used / 1024)} KB)` : "no samples";
  },
  async restore(link, data, onProgress = () => {}) {
    const b = bankOf(data);
    if (b.big) throw new Error(`These samples take ${kb(b.used)} KB, more than the bank's ${kb(BANK_MAX_DATA)} KB.`);
    if (!b.count) {
      const r = await sbReq(link, 14, [0], 60000);
      if (r[1]) throw new Error(`LOOM-8 couldn't erase its samples (${SB_RC[r[1]] || r[1]}).`);
      onProgress(1);
      return;
    }
    const total = b.img.length - BANK_HDR;
    for (const [cmd, args, ms, what] of frames(b.img)) {
      let r = null;
      for (let k = 1; !r; k++) {                     // a write again when its answer is lost (the same bytes)
        try { r = await sbReq(link, cmd, args, ms, (a) => cmd !== 12 || sameOff(a, what)); }
        catch (e) { if (cmd !== 12 || k >= 4) throw e; }
      }
      const rc = r.length ? r[r.length - 1] : 99;
      if (rc) throw new Error(`LOOM-8 didn't take the samples (${SB_RC[rc] || rc}).`);
      if (cmd === 12) onProgress((Math.min(what + 256, b.img.length) - BANK_HDR) / total);
    }
    const info = await sbReq(link, 15, [0]);
    if (info[5] !== b.count) throw new Error(`LOOM-8 shows ${info[5]} samples, not ${b.count}.`);
  },
};
// a backup made by LOOM-8 SD (its mark, app/web/backup/card_extras.js): restored to the standard build, its projects and
// presets come back, its samples (files on the card) and its multi tracks' instruments don't (LOOM-8 SD's own
// EXTRAS, tools/make_pages.py both_extras(), take it on that build)
const SD_MARK = {
  tag: "LSD1",
  what: "",
  check() {
    return { said: "made by LOOM-8 SD",
      note: "It comes from LOOM-8 SD, so its samples aren't in it: they are files on the card. Restored to LOOM-8 SD, " +
            "its tracks play the card's samples as before. Restored to the standard LOOM-8, its sample tracks play what " +
            "the FM-1 has in its sample bank, and its multi tracks stay silent until you choose another engine." };
  },
};
// a backup made with no card in the FM-1 (fm1-base's page: the parts left out of it)
const LEFT = {
  made: "The card wasn't in the FM-1, so the projects on it were left out. This backup has the project in the FM-1's memory, " +
        "your presets and your kits. To back up every project, put the card in, turn the FM-1 off and on, and back up " +
        "again. If your card is a USB drive, plug the drive into your computer and copy its FM1 folder.",
  opened: "It was made without the card in the FM-1, so it doesn't have every project. Restoring leaves the others as they are.",
};
return Object.assign([LOOM_SAMPLES, SD_MARK], { left: LEFT });

})();
class Link {
  constructor(input, output) {
    this.input = input; this.output = output; this.q = []; this.waiter = null;
    input.onmidimessage = (ev) => {
      if (ev.data[0] !== 0xF0) return;
      this.q.push(Array.from(ev.data));
      if (this.waiter) { const w = this.waiter; this.waiter = null; w(); }
    };
  }
  get lost() { return this.input.state === "disconnected" || this.output.state === "disconnected"; }
  send(bytes) { try { this.output.send(bytes); return true; } catch (_) { return false; } }
  drain() { this.q.length = 0; }
  async read(ms) {
    if (!this.q.length) {
      let tm;
      await Promise.race([new Promise((r) => { this.waiter = r; }), new Promise((r) => { tm = setTimeout(r, Math.max(ms, 0)); })]);
      clearTimeout(tm);
      this.waiter = null;
    }
    return this.q.shift() || null;
  }
  close() { this.input.onmidimessage = null; }
}
export { PB, EXTRAS, Link, FW };
