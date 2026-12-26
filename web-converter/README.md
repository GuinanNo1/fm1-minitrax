# Circuit2FM1, the song converter page

Turns a song from a Circuit Tracks pack into a MiniTraxFM card project, and plays it, in the browser.
The page turns the song into the host commands `tools/ct2mtx` writes; the firmware itself, built to WebAssembly, runs them and saves the project, so the page holds no copy of the project format.

- `site/`: the page. Serve it as it is (`python3 -m http.server -d site`).
- `firmware/build.sh CHECKOUT`: makes `site/firmware.wasm` from a checkout of the card firmware (its submodules there, emsdk 6.0.10 on PATH).
- `test/parity.mjs REPO PACK ...`: the commands against `tools/ct2mtx`.
- `test/knit.mjs REPO PACK ...`: `site/js/knit.js` and `fx.js` against `knitmap.py` and `fxmap.py`, on 6,000 patches.
- `test/notes.mjs PACK ...`: every note and drum hit of a song's parts, straight from the pack, against the commands' patterns.
- `test/songs.mjs PACK ...`: every song converted, reopened from its files alone and played.
- `test/firstrun.mjs PACK`: songs put on a stick for an FM-1 that already has projects of its own (`PROJ/NEWn`).
- `test/page.mjs PACK SHOTS_DIR [SONG]`: the page in a browser.

Packs are not in the repository: they belong to whoever made them.
