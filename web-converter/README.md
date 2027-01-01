# Circuit2MiniTrax, the song converter page

Turns projects from a Circuit Tracks pack into MiniTraxFM ones in the browser, plays them, and sends them to the FM-1: a MiniTrax pack for the standard version (one file, projects with shared samples, over USB; loading one replaces what is there), or files for the SD version's card. A `.mtx` file saved before can be opened by itself, played and sent.
The page turns the song into the host commands `tools/ct2mtx` writes; the firmware itself, built to WebAssembly, runs them and saves the project, so the page holds no copy of the project format.

- `site/`: the page. Serve it as it is (`python3 -m http.server -d site`).
- Version 2 makes MiniTrax Packs of eight projects with the Circuit pack's synth patches (`.mtxpack`), for MiniTraxFM 1.0 on (identity FM-1_07010000; its test builds from 0.23). Files from before still open, play and load; an FM-1 with an older version is told to update. 1.0 has no SD version, so the choice is hidden (`page.css`), its code kept. `test/trax.mjs` and `test/recall.mjs` are the patches' and Mute Recall's tests.
- `firmware/build.sh CHECKOUT`: makes `site/standard.wasm` and `site/firmware.wasm` (the SD version) from a checkout of the firmware (its submodules there, emsdk 6.0.10 on PATH), and copies the parts of the page that are the firmware's: `vendor/csp.js`, `vendor/loom_samples.js`, and `vendor/fm1usb.js` (by `firmware/usb.mjs`).
- `onefile.mjs ESBUILD OUT.html`: the page as one file that opens from the disk. A page published on claude.ai can't use USB MIDI, so it hands out this copy: run this before publishing `site/`, since it also writes `site/onefile.json`, which the page hands out (not kept in the repository). ESBUILD: esbuild 0.25's program.
- `rosettagm.mjs ROSETTAGM`: the page as RosettaGM hosts it (`m-vave/fm-1/circuit2minitrax/`), with its menu and links and without the SD version. There it sends over USB by itself. `test/onefile.mjs` takes that address in place of OUT.html (it stops at the SD version, which isn't there).
- `test/parity.mjs REPO PACK ...`: the commands against `tools/ct2mtx` (7b00e8e or later, which keeps every scene; `standard.mjs` too).
- `test/scenes.mjs PACK ...`: every project loaded and played by the firmware: on the scenes the pack's own chain names, by their own numbers.
- `test/fx.mjs REPO`: the reverb and delay settings against `fxmap.py`.
- `test/notes.mjs PACK ...`: every note and drum hit of every stored scene, straight from the pack, against the commands' patterns, each scene under its own number.
- `test/rhythm.mjs PACK ...`: the same for Circuit Rhythm packs, with each hit's sample, pitch, level, pan, sends and gate, on shared drum tracks and on a track each.
- `test/songs.mjs PACK ...`: every song converted, reopened from its files alone and played.
- `test/firstrun.mjs PACK`: songs put on a stick for an FM-1 that already has projects of its own (`PROJ/NEWn`).
- `test/standard.mjs REPO PACK ...`: the `.mtx` files against `tools/ct2mtx --fill`, then loaded and played.
- `test/keep.mjs PACK BASE.mtx ...`: a song put beside what an FM-1 already has.
- `test/names.mjs PACK SHOTS_DIR`: renaming projects (read back from the file by the firmware) and hearing one from step 2, in a browser.
- `test/onefile.mjs PACK SHOTS_DIR OUT.html`: the one-file page from the disk: sending, reading, and a saved `.mtx` file opened on its own.
- `test/rhythmpage.mjs PACK SHOTS_DIR`: a Rhythm pack on the page, a track each and shared.
- `test/quality.mjs PACK SHOTS_DIR`: each sample's own quality, heard as the FM-1 will play it beside the original, and "Make them all fit" (`fitRates` in `standard.js`).
- `test/chain.mjs PACK SHOTS_DIR [PROJECT]`: projects saved with several scenes and no scene chain: said in the notes, PLAY goes through all scenes left to right when ticked under Advanced (`project.chained`, `unchained` in `convert.js`). `CHAIN=1` does the same in `test/notes.mjs` and `test/rhythm.mjs`.
- `test/leaveout.mjs PACK SHOTS_DIR [sd]`: samples left out (a Rhythm pack): silent, their room free, the playing song started again without them, and every one still heard on its own.
- `test/older.mjs OLDER_standard.wasm PACK ...`: the page's files opened by an older MiniTraxFM: every project loads and sounds the same.
- `test/usb.mjs SONG.mtx [FULLER.mtx [OLD.mtx]]`: sending and reading over USB, and what can go wrong, with a simulated FM-1 (`test/fm1sim.mjs`).
- `test/page.mjs PACK SHOTS_DIR [SONG]`: the page in a browser.
- `test/onefile.mjs PACK SHOTS_DIR OUT.html`: the one-file page from the disk with the simulated FM-1, and the served one where USB isn't allowed.

Circuit Rhythm songs (`site/js/rhythm.js`; `site/js/song.js` picks between the two): the FM-1 has four drum tracks, so in a song with more than four Rhythm tracks two share one, each with its own choke group (CHOKE1, CHOKE2), which records where every hit came from. For firmware with eight kits, `project.own` puts Rhythm track n on track n. Left out: Grid FX, side chains, loop mode (plays once), a second filter on one sound, Start on a reversed sample. A command the page adds to the firmware's own (`firmware/converter_web.c`): `mtkitadd`. Which note is which slice (12 is slice 1) is our reading of one saved project.

Scenes (Ian, 2026-12-29: keep what was arranged): scene n of the project is scene n on the FM-1, in the scene chain or not, and two that are the same stay two; the song slots follow the project's own chain (`allParts`, `sceneRoom` in `convert.js`). A scene longer than a pattern can be (256 steps) goes on in scenes 17 to 32. What the chain plays comes first where something runs out (patterns, kit keys, sample room). The page says what doesn't fit.

Packs are not in the repository: they belong to whoever made them.
