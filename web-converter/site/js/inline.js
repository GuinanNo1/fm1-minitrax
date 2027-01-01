// SPDX-License-Identifier: MPL-2.0
// Where the page's own files are: beside it, or inside it in the one-file version (onefile.mjs), which opens from the disk.
const kept = globalThis.CIRCUIT2MINITRAX;                   // { files: { name: gzip in base64 }, scripts: { name: source } }
export const oneFile = !!kept;

export async function file(name) {
  if (kept) {
    const packed = Uint8Array.from(atob(kept.files[name]), (c) => c.charCodeAt(0));
    return new Response(new Blob([packed]).stream().pipeThrough(new DecompressionStream('gzip'))).arrayBuffer();
  }
  const r = await fetch(name);
  if (!r.ok) throw new Error(`${name} could not be loaded.`);
  return r.arrayBuffer();
}

/** a worker's or worklet's address; url: () => its own file's. (From the disk a worklet doesn't load from a blob, nor a worker from data.) */
export const script = (name, url) => (!kept ? url() : name === 'worklet' ? `data:text/javascript;base64,${btoa(kept.scripts[name])}`
  : URL.createObjectURL(new Blob([kept.scripts[name]], { type: 'text/javascript' })));
