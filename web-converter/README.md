# Circuit2FM1, the song converter page

Turns projects from a Circuit Tracks pack into MiniTraxFM ones in the browser, plays them, and sends them to the FM-1: a MiniTrax pack for the standard version (one file, projects with shared samples, over USB; loading one replaces what is there), or files for the SD version's card. A `.mtx` file saved before can be opened by itself, played and sent.
The page turns the song into the host commands `tools/ct2mtx` writes; the firmware itself, built to WebAssembly, runs them and saves the project, so the page holds no copy of the project format.

- `site/`: the page. Serve it as it is (`python3 -m http.server -d site`).
- The standard version has two kinds (`site/js/kinds.js`): packs of eight projects (`.mtxpack`, `site/standard.wasm`, identity FM-1_13000200 on) and of three (`.mtx`, `site/three.wasm` and `site/js/three/`, the last such firmware's files, kept as they were). Drop the second when nobody has it. The tests take `KIND=three`; `test/standard.mjs` then needs a checkout of that firmware (5d575e8).
- `firmware/build.sh CHECKOUT`: makes `site/standard.wasm` and `site/firmware.wasm` (the SD version) from a checkout of the firmware (its submodules there, emsdk 6.0.10 on PATH), and copies the parts of the page that are the firmware's: `vendor/csp.js`, `vendor/loom_samples.js`, and `vendor/fm1usb.js` (by `firmware/usb.mjs`).
- `onefile.mjs ESBUILD OUT.html`: the page as one file that opens from the disk. A page published on claude.ai can't use USB MIDI, so it hands out this copy: run this before publishing `site/`, since it also writes `site/onefile.json`, which the page hands out (not kept in the repository). ESBUILD: esbuild 0.25's program.
- `test/parity.mjs REPO PACK ...`: the commands against `tools/ct2mtx`.
- `test/fx.mjs REPO`: the reverb and delay settings against `fxmap.py`.
- `test/notes.mjs PACK ...`: every note and drum hit of a song's parts, straight from the pack, against the commands' patterns.
- `test/rhythm.mjs PACK ...`: the same for Circuit Rhythm packs, with each hit's sample, pitch, level, pan, sends and gate, on shared drum tracks and on a track each.
- `test/songs.mjs PACK ...`: every song converted, reopened from its files alone and played.
- `test/firstrun.mjs PACK`: songs put on a stick for an FM-1 that already has projects of its own (`PROJ/NEWn`).
- `test/standard.mjs REPO PACK ...`: the `.mtx` files against `tools/ct2mtx --fill`, then loaded and played.
- `test/keep.mjs PACK BASE.mtx ...`: a song put beside what an FM-1 already has.
- `test/names.mjs PACK SHOTS_DIR`: renaming projects (read back from the file by the firmware) and hearing one from step 2, in a browser. `KIND=three` for the 3-song version.
- `test/onefile.mjs PACK SHOTS_DIR OUT.html`: the one-file page from the disk: sending, reading, and a saved `.mtx` file opened on its own.
- `test/rhythmpage.mjs PACK SHOTS_DIR`: a Rhythm pack on the page, a track each and shared.
- `test/quality.mjs PACK SHOTS_DIR [KIND]`: each sample's own quality, heard as the FM-1 will play it beside the original, and "Make them all fit" (`fitRates` in `standard.js`).
- `test/usb.mjs SONG.mtx [FULLER.mtx]`: sending and reading over USB, and what can go wrong, with a simulated FM-1 (`test/fm1sim.mjs`).
- `test/page.mjs PACK SHOTS_DIR [SONG]`: the page in a browser.
- `test/onefile.mjs PACK SHOTS_DIR OUT.html`: the one-file page from the disk with the simulated FM-1, and the served one where USB isn't allowed.

Circuit Rhythm songs (`site/js/rhythm.js`; `site/js/song.js` picks between the two): the FM-1 has four drum tracks, so in a song with more than four Rhythm tracks two share one, each with its own choke group (CHOKE1, CHOKE2), which records where every hit came from. For firmware with eight kits, `project.own` puts Rhythm track n on track n. Left out: Grid FX, side chains, loop mode (plays once), a second filter on one sound, Start on a reversed sample. A command the page adds to the firmware's own (`firmware/converter_web.c`): `mtkitadd`. The 3-song version (`site/three.wasm`) lacks it, so it takes no Rhythm songs. Which note is which slice (12 is slice 1) is our reading of one saved project.

Packs are not in the repository: they belong to whoever made them.
