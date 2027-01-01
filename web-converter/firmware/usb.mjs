// SPDX-License-Identifier: MPL-2.0
// The page's USB transfer, taken from a firmware checkout: fm1-base's backup protocol and Link, and the sample bank's section.
//   node firmware/usb.mjs FIRMWARE_CHECKOUT > site/js/vendor/fm1usb.js
import { readFileSync } from 'node:fs';
const fw = process.argv[2], read = (path) => readFileSync(`${fw}/${path}`, 'utf8');
const one = (text, re, what) => { const m = re.exec(text); if (!m) throw new Error(`the checkout has no ${what}`); return m[1]; };
const page = read('base/web/backup/index.html'), app = read('app/app.h'), conf = read('app/fm1.toml');
const word = parseInt(one(app, /#define\s+APP_BACKUP_MAGIC\s+0x([0-9A-Fa-f]{8})/, 'APP_BACKUP_MAGIC'), 16), version = one(app, /#define\s+APP_BACKUP_VERSION\s+(\d+)/, 'APP_BACKUP_VERSION');
const fill = {
  NAME: 'MiniTraxFM', MAGIC: String.fromCharCode(...[0, 8, 16, 24].map((s) => word >>> s & 255)), BACKUP_VERSION: version,
  BACKUP_VERSION_MIN: /#define\s+APP_BACKUP_VERSION_MIN\s+(\d+)/.exec(app)?.[1] ?? version,
  // both numbers of the standard version: FM-1_13 up to 0.9.1, FM-1_07 after it
  ID: [...new Set(['FM-1_07', 'FM-1_13', one(conf, /^id_prefix = "([^"]+)"/m, 'id_prefix')])].join('|'), EXT: one(conf, /^backup_ext = "([^"]+)"/m, 'backup_ext'),
  PORTS_JS: read('base/web/fm1ports.js').replace(/^export\s+/gm, '').replace(/^import .*?;\n/gm, ''),
};
const protocol = one(page, /\/\/ --- backup protocol: begin[^\n]*\n([\s\S]*?)\/\/ --- backup protocol: end/, 'backup protocol').replace(/\{\{([A-Z_]+)\}\}/g, (m, k) => { if (!(k in fill)) throw new Error(`${m} is new in the backup page`); return fill[k]; });
const link = one(page, /\n(class Link \{\n[\s\S]*?\n\})\n/, 'Link');
const extras = read('app/web/backup/extras.js');
const names = [...read('app/web/samples/loom_samples.js').matchAll(/^export (?:const|function\*?|class) (\w+)/gm)].map((m) => m[1]);
const all = [...names, 'BANK_SIZE', 'BANK_MAX_DATA', 'BANK_N', 'BANK_VER', 'BANK_MAGIC'].filter((n, i, a) => a.indexOf(n) === i && new RegExp(`\\b${n}\\b`).test(extras.replace(/\/\/.*$/gm, '')) && !new RegExp(`(?:const|function|class) ${n}\\b`).test(extras));
process.stdout.write(`// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 Charles Vestal
// Copyright (C) 2026 Chris Farrell (the FM-1's usual port names)
// Made by firmware/usb.mjs from fm1-base's web/backup/index.html and web/fm1ports.js, and app/web/backup/extras.js. Don't edit.
import { ${all.join(', ')} } from './loom_samples.js';
${protocol}
const EXTRAS = (() => {
${extras}
})();
${link}
export { PB, EXTRAS, Link, FW };
`);
