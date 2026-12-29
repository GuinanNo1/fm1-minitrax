// SPDX-License-Identifier: MPL-2.0
// A page of tools/offline_installer.py: the package inside it read by the page's own code, as the installer checks it
// before it writes. node tests/offline_installer.mjs PAGE.html
import { readFileSync } from "node:fs";
import { productOf, logicalImage, checkUfw } from "../base/web/fm1pkg.js";
import { resPayload } from "../base/web/fm1ota.js";
const page = readFileSync(process.argv[2], "utf8");
const meta = JSON.parse(/^const meta = (.*);$/m.exec(page)[1]);
const bytes = (u) => new Uint8Array(Buffer.from(u.split(",")[1], "base64"));
const pkg = bytes(meta.pkg);
if (productOf(pkg) !== meta.product) throw new Error(`identity ${productOf(pkg)}, not ${meta.product}`);
checkUfw(logicalImage(pkg));
if (meta.res) resPayload(bytes(meta.res));
if (/\{\{[A-Z_]+\}\}/.test(page)) throw new Error("a {{MARK}} left in the page");
console.log(`${process.argv[2]}: ${meta.product}, ${pkg.length} bytes, checked${meta.res ? ", its resources too" : ""}`);
