# MiniTraxFM: handoff (updated 10 Dec 2026)

## Where things stand

- **Repo:** GuinanNo1/fm1-minitrax, branch `main`, last commit `c94a7f9`. The tree is clean and pushed.
- **Site:** https://guinanno1.github.io/fm1-minitrax/ (emulator, quick start, guide, pack loader, mirror). It redeploys on every push to main.
- **Install page: ON HOLD.** `INSTALL_HOLD=true` is set inside the build script in `.github/workflows/pages.yml`. Keep it that way until the user says the UI is ready. The firmware itself can stay on GitHub.
- **Converter:** `tools/ct2mtx/` works and is verified note for note against the real test packs (see `tools/ct2mtx/README.md`).
- **Current task: the on-device UI redesign.** Stage 1 (SEQ) is done. Stage 2 (Mixer and FX) is blocked on flash space.

## The UI plan (agreed with the user)

Each printed FM-1 control opens the matching Circuit Tracks view.

| FM-1 | Opens | Circuit Tracks equivalent | Status |
| --- | --- | --- | --- |
| ALGORITHM | picks the track, 1–8 (track selection is by ALGORITHM only) | track buttons | **done** |
| SEQ | piano roll (synths) or step grid (drums). SELECT turns to page 2, Pattern settings | Note view, Velocity, Gate, Probability, Micro step, Pattern settings | **done** |
| GLO | Mixer. Page 1: levels for SYN1, SYN2, MIDI1, MIDI2 on KNOB 1–4. Page 2: Drum 1–4 levels. Pages 3–4: pans. Black keys 1–8 mute | Mixer view | next |
| FX | Pages 1–2: reverb sends for the 8 tracks. Pages 3–4: delay sends. Page 5: reverb and delay presets | FX view | next |
| HOME | patterns and scenes (8 tracks × 8 patterns), chaining, mutes | Patterns, Scenes | to do |
| EDIT + PRESETS | the sound: PRESETS picks the patch or sample, the knobs are macros 1–4 (page 2: 5–8) | Preset, Macros | to do |
| ARP | **Scales** (user's choice) | Scales | to do |
| ENV, LFO | deeper synth editing | (Components) | to do |
| SAVE | save; held, the projects | Save, Projects | to do |
| SEL | held, shift (clear, duplicate…); tapped, the page's menu | Shift | to do |
| REC, PLAY | as now | Record, Play | done |

Two more rules from the user:

- **Hide LOOM-8's extras** (the conductor/brain, weave, punch/throw aux tracks, players, tricks/components, p-lock pages). Nothing on screen the Circuit doesn't have.
- **The one deliberate difference from the Circuit is piano-roll editing.** A piano roll in the converter is possible later.
- Each stage goes to the website emulator for the user to try before the next starts.

## The strip (10 Dec 2026): done on branch `strip`, not yet merged

The fallback is the tag `pre-strip` (`5c6ba29`). Everything below is on branch `strip` (and `strip-engines`), pushed; **merging into main is the user's call.**
The project format and enums are unchanged (TP_BRAIN, the brain/weave/punch patterns, EG_*/DM_* numbers stay, unused), so the converter needs no change. verify.py matches every note on I Feel Love, Blue Monday, PRODIGY Final and Out Of Space (whole songs); all host unit tests pass.

Device image sizes from CI (`.github/workflows/size.yml` builds every non-main branch push), app slot 581,564 B:

| Commit | Removed | Image (B) | Saved |
| --- | --- | --- | --- |
| baseline (main) | | 580,764 | |
| Strip 1 | acid engine, synthesised drums (909, digisophie), 909 cymbal resources | 508,064 | 72,700 |
| Strip 2 | weave | 499,988 | 8,076 |
| Strip 3 | throws / punch-in FX, loops, fills | 492,008 | 7,980 |
| Strip 4 | players (arp, strum, hold, random, pitch pool) | 480,164 | 11,844 |
| Strip 5 | conductor chords/follow/link/routing (key and scale kept for Scales) | 473,136 | 7,028 |
| `strip-engines` (off Strip 2) | jacquard + wavetables, rayon, bellows, cane, voile: synth tracks knit only | 428,716 vs 499,988 | 71,272 |
| `strip-engines2` (off Strip 5) | rayon, bellows, cane, voile; **jacquard kept** (wavetables, for the Circuit's 16 wavetables later) | 441,280 | 31,856 |

Strip 5 leaves about **108 KB free** (RAM free 14,128 B). `strip-engines2` leaves about **137 KB free** (RAM free 28,880 B). The user chose to keep jacquard (11 Dec): it is the one removable engine useful for Circuit Tracks emulation (the converter now turns Circuit wavetable patches into a saw; jacquard's scan works like the Circuit's Index, its tables would be regenerated to sound like the Circuit's). None of the others helps Tracks or Ableton Move's Drift (Drift would be new code on knit: osc 1 shapes, a looping envelope). `strip-engines` (all five out) is superseded. Next: merge `strip-engines2` into `strip`, then `strip` into main when the user says.

Important: code space and song space are separate flash areas. Freed code room is for the new UI; more songs need a flash-map change (raise NPROJ in app.h, and/or give the resource region's ~72 KB now unused, since only the 16 KB large fonts remain at APP_RES_BASE 0xAB000, to the projects pool).

Leftovers still in the code: the old step cells (`draw_steps_as`, `draw_step_chord`), P_STATUS, pool lanes in pattern.c, the engine's s_pan sink, TP_BRAIN's "follow" name in synth.c. Several LOOM scenarios in tests/scenarios use removed commands (demo_cmds.xy, recknob.xy, pages.xy): rewrite or delete.

## How to build and test locally

- **Host simulator:** `cd ~/fm1-minitrax && ./build.sh --host`, giving `app/build/host/minitrax_host SCRIPT.xy OUTDIR` (commands: `tap/press/release BTN`, `turn ENC n`, `key n down/up`, `tapkey n`, `wait ms`, `shot name.png`).
- **A real pack in the simulator:** `python3 tools/ct2mtx/ct2mtx.py "<pack>.circuittrackspack" -o /tmp/ui/x.mtx --keep` writes an `.xy` alongside. Its lines 2–582 load the first project; append UI commands and a `shot`. `/tmp/ui/mk.sh` did this, but it lives in /tmp and may be gone.
- **Test packs:** in the user's `~/Documents/Claude` (staged at `/mnt/user-data/uploads/Claude/CircuitGM-testdata/tracks/`). Converted outputs are in `~/Documents/Claude/MiniTraxFM/`.
- **Sequencer tests:** `tests/host/seq_test.c` (68 pass). Scenario smoke test: `tests/scenarios/mt_layout.xy`. 35 of LOOM's 77 scenarios still fail on the old layout; rewrite or delete them during the strip.
- **Web emulator, locally:** `./build.sh --web` (clang + wasi-sdk-24 through `~/bin/emcc`). CI builds and deploys it anyway.

## Stage 1 changes (for reference)

- `app/pages.c`
  - `draw_roll` (piano roll; it auto-fits the pattern's note range, row height 3–9 px, PRESETS scrolls via `ui.roll_ofs`).
  - `draw_dgrid` (a row per drum key used, plus a velocity lane).
  - `draw_patset` (Pattern settings overview) and `dkey_name` (drum row names from the sample bank via `smp_name`).
  - `TRACK_NAME` is now SYN1…DRUM4; the engine name is gone from the breadcrumb; the page names are Notes, Steps and Pattern; the knob labels are GATE, NOTE and RATE; the footer hints are updated.
- `app/ui.c`
  - `track_step`: ALGORITHM moves through tracks 0–7 only.
  - PRESETS on SEQ scrolls the roll.
  - `bar_knob`: K1/K2 set the loop start and end (`lstart`/`lend`), K3 quantise, K4 default gate.
- `docs/QUICKSTART.md`: new section "5. Edit a pattern (SEQ)".

## Open items

- **Pattern direction** (forward/reverse/ping-pong/random) isn't in `tpat_t` or the sequencer; adding it needs a field and a seq change.
- **Drum row names** should show the pack's sample names when the bank is loaded; this hasn't been checked on the emulator yet.
- **The `FM-1_13` device identity** is a placeholder.
- **Docs:** update the MANUAL as each stage lands.
