# MiniTraxFM: handoff (25 Nov 2026)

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
| GLO | Mixer. Page 1: levels for SYN1, SYN2, MIDI1, MIDI2 on KNOB 1–4. Page 2: Drum 1–4 levels. Pages 3–4: pans. Black keys 1–8 mute | Mixer view | **done** |
| FX | Pages 1–2: reverb sends for the 8 tracks. Pages 3–4: delay sends. PRESET: the Circuit's reverbs and delays. Pages 5–8: the two effects, the track's own two | FX view | **done**, to be tried |
| HOME | Page 1, Scenes: white keys launch, two held chain (written as the song), black keys mute. Page 2, Patterns: 8 tracks × 8 patterns, white keys 1–8 the track's, two held a chain (`pattern.h` `CH_MK`, in `scene_t.pat`). Page 3: Song | Patterns, Scenes | **done**, to be tried |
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

## Next step: reclaim flash. The user wants as much as possible removed

The firmware build (CI log, run 45457568730) reports **image 580,764 B against the app slot 0x8DFBC = 581,564 B, so only about 800 B is free**. RAM has 2,776 B free. The Mixer and FX pages won't fit until code is removed.

The user's instruction: **remove the hidden features to reclaim as much space as possible.** They don't need to stay recoverable, but the code from before the removal gets a tag.

**Done (8 Dec 2026): the tag `pre-strip` is on GitHub at `5c6ba29`, as the published release "Pre-strip".** It's the code from before any removal.

Candidates, roughly biggest first. Check each before removing it.

1. **The acid engine:** `app/dsp/bass303.c` (1,049 lines) plus `bass303.h`. `EG_ACID` isn't allowed on any track (`mt_engine_ok` in `app/app.h` allows only KNIT, RAYON, JACQUARD, BELLOWS, CANE and VOILE). Also remove the other disallowed engines' code in `synth.c` and `engine.c`: acid, sample, slice, midi, and any engine besides those six.
2. **Factory drum synthesis:** `app/dsp/d909.c` (740 lines) and the analog/909 models in `drumline.c`. Drum keys are sample-only (`DM_SAMPLE`; `set_tp` refuses anything else). Dropping them also frees the **resource region's 909 cymbals** (`fm1.toml` resources and `app/res.c`; the large type also lives there). Check `digisophie.c` (388 lines) the same way.
3. **The conductor/brain** (`AUX_BRAIN`, about 160 references to "brain"), **weave** (`AUX_WEAVE`, about 110), **punch/throw** (`AUX_PUNCH`), the **FX aux tracks** (`AUX_FX1/2`: but check whether reverb and delay live there before cutting, since the FX page needs them), **players** (`PL_*`), **tricks/components** (`comp_*`, "trick"). These are spread across `seq/seq.c`, `ui.c`, `pages.c`, `engine.c` and `project.c`.
4. **Unused pages** in `pages.c` and `ui.c`: the weave steps, step pool, chord page, P_STATUS, the lock pages, the aux engine pages, and the old `draw_steps_as` cells. The old cell view still draws aux tracks and chord mode; SEQ now draws `draw_roll`, `draw_dgrid` and `draw_patset`.
5. `app/dsp/bench.c` is compiled in (`o2` list in `fm1.toml`) but should be empty unless `XY_BENCH=1`. Confirm it costs nothing.
6. `app/bt.c`, `app/midicc.c`: keep unless the user agrees to drop them (MIDI matters for the MIDI 1/2 tracks).

**Project format:** removing tracks or parameters changes `proj_t` and the backup layout. Then bump `PROJ_MAGIC` and `APP_BACKUP_MAGIC` in `app/app.h` and update the converter (`tools/ct2mtx/consts.py`, whose `check()` compares against the headers, and the `mt*` host import commands in `app/host.c`). Re-run `tools/ct2mtx/verify.py` on the test packs afterwards.

**Measuring size:** the device toolchain only runs in CI (the shared builder `zvenson/fm1-build`). Push, then read it with `gh run view <id> -R GuinanNo1/fm1-minitrax --log | grep " ok  *image"`. The host build is only a rough guide to relative size.

## How to build and test locally

- **Host simulator:** `cd ~/fm1-minitrax && ./build.sh --host`, giving `app/build/host/minitrax_host SCRIPT.xy OUTDIR` (commands: `tap/press/release BTN`, `turn ENC n`, `key n down/up`, `tapkey n`, `wait ms`, `shot name.png`).
- **A real pack in the simulator:** `python3 tools/ct2mtx/ct2mtx.py "<pack>.circuittrackspack" -o /tmp/ui/x.mtx --keep` writes an `.xy` alongside. Its lines 2–582 load the first project; append UI commands and a `shot`. `/tmp/ui/mk.sh` did this, but it lives in /tmp and may be gone.
- **Test packs:** Ian's own, on Ian's computer: never in the repository.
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
- The identity is `FM-1_07` (SD: `FM-1_09`) since 0.9.2; `FM-1_13` and `FM-1_43` before.
- **Docs:** update the MANUAL as each stage lands.

## The morning build (27 Dec 2026)

- **A song over USB** has its own screens: `app/songload.c`. The restore belongs to fm1-base, so its hooks are a patch,
  `base-patches/restore-screens.patch`, which `build.sh` puts on `base/` once. The frames, the file and the error codes
  are as before.
- **Scenes come back as they were** (`seq.c` `bar_end`, `ui.c` `scene_edited`): changes are only heard until STORE SCENE,
  or a new scene, keeps them. `SCENES_RETURN 0` in `ui.c` keeps every change in the scene again. A project with one
  scene always keeps them.
- **Tied notes**: `step_ties` in `pattern.h`; `ct2mtx.py` writes them with `mttie`. An older firmware strikes them again.
- **Six notes a step**: not done. Two more bytes a step is 10 KB of RAM (80 pages of 64 steps), and the standard build
  has 4.8 KB free, the SD build 7.2 KB. It needs memory taken from elsewhere, or the extra notes kept only for the steps
  that have them (a lane, as a kit's own velocities are).

## One pack at a time (27 Dec 2026)

- Ian's model: one **MiniTrax pack** (three projects and their samples, one `.mtx`) is on the FM-1 at a time, as a pack
  is on the Circuit Tracks. The converter page helps pick which three projects of a Circuit pack go in. The `.mtx`
  format, the restore and the firmware stay as they are for this.
- **Later, SD version: swapping between packs** on the card or USB drive. An idea of Ian's; not designed, nothing built.
- **Dropped: choosing the project slot on the FM-1**, with one song in a `.mtx`. All three projects share one 200 KB
  sample bank, so a song can't be added without rebuilding the bank round the other two; the firmware hasn't the memory
  to do that, and a page would have had to read the FM-1 back and merge.
- **EDIT on a converted synth** opens Macros 5-8 every time it is pressed (`pages.c` `grp_open`), with 1-4 to the left and
  Voice to the right: Ian's quick way to filter and resonance live. Other tracks' EDIT is unchanged.

## Packs of eight songs (27 Dec 2026, standard 0.2)

- **`.mtxpack`** is the `.mtx` container (MTXB, objects, `LSMP`) with backup version 3: today's 24 objects in the same
  order, then slots 4 to 8 (7 objects each, 59 in all). Versions 1 and 2 still load; slots 4 to 8 then end empty. A
  three-slot FM-1 refuses version 3 before anything changes.
- **The flash** (`app/app.h`, above `NPLACE`): the pool 30 sectors at 0x97000 (20 before), the resources moved to 0xB5000,
  and the sample bank's third window at 0xB9000 (32 KB; `dsp/sample.h` `SMP_REG2`): 232 KB, still 32 samples. A bank made
  for 200 KB plays as it is.
- **A pack's limit**: 26 sectors for songs and user presets (a song takes 2, the biggest 3). The other four are for
  saving, which writes the new copy first. The FM-1 itself refuses only past 30 (error 14); past 26 a big song may not save.
- **A big pack over a big pack** has no room to be staged beside the old one, so fm1-base's late restore writes it in place:
  a cable pulled then means sending it again. Smaller ones are all or nothing, as before.
- **Object numbers**: `OBJ_PROJ`, `OBJ_PLACE` and `OBJ_PART`; places 4 to 8 come after the presets. The radio's pairing
  (`OBJ_BLE`) moved, so a paired device has to be paired once more.
- The SD build keeps three places in the flash, backup version 2 and the 200 KB bank.

## The start-up screen (27 Dec 2026, standard 0.3, SD 0.2)

Ian saw LOOM-8's splash still there. `app_splash` (app/app.c) now draws the Tracks' four rows of eight pads in the eight
tracks' inks, MiniTraxFM, the version ("SD" before it on the SD build) and "built on LOOM-8 by Charles Vestal": keep that
credit. `GET_SOUNDS` (app/app.h) sent people to LOOM-8's own installer, which would replace MiniTraxFM; it now says to use
the installer. Left on purpose: the name the firmware answers over USB (`SB_INFO`, "LOOM-8 0.3"), which the song loader
and the converter page look for (`IS_LOOM`), and which is never shown on the FM-1; and firmware.json's author, repo and
description, still LOOM-8's, to be written before a public release.

The 8-song packs (0.2) load and play on Ian's FM-1.

## Eight sample tracks, no Bluetooth headphones (27 Dec 2026, a test: standard 0.4, SD 0.3)

- **Ian's order**: Bluetooth headphones go first. `bt_audio = false` in `app/fm1.toml` and `BT_AUDIO 0` in `app/bt.c` (the
  menu rows); Bluetooth MIDI stays. That is 32 KB of RAM, so the effects' memory stays at 78 blocks. Trimming it to 68
  (20 KB; converted songs take 37 at most) is Ian's too, and kept in reserve.
- **A Circuit Rhythm's song** has a sample kit on each of tracks 1 to 8. No format change: `mt_rhythm()` (`app/app.h`) is
  "track 1 is a kit". Such a project names its tracks TRK1 to TRK8 and keeps synth engines off tracks 1 to 4. Host
  command `mtrhythm`, after `mtclear`, sets the eight kits up.
- **Kit units** (`engine.c` `NDL`): eight in the standard build, five in NOINIT's spare room and three in the pool. The SD
  build keeps four: its card streams (`CS_NKIT`) are at 28 of 32.
- A scene's mutes of single keys inside a kit are kept for the first four kits only (`NKITM`), as before.
- **RAM free**: standard 28.9 KB (1.5 KB to stay free), SD 39.6 KB. Six notes a step needs 10 KB.
- **Speed**: proven on Ian's FM-1 (27 Dec 2026: Voodoo People and Teardrop on eight tracks, no dropouts or timing
  problems), so this is the base for the next standard builds. In the simulator an eight-kit song takes less work than the Tracks songs that play
  well there, but the kits all run on the first core.

## The logo as the start-up screen (27 Dec 2026, standard 0.5, SD 0.4)

`app_splash` now draws Ian's MiniTrax logo in place of the pads above: "mini" and "trax" round a small Circuit with
staggered knobs, on the near-black background, with the version and the LOOM-8 credit in one small line under it. Ian
approved it from pictures ("Keep it on a black background"; glad of the credit). The Circuit is drawn at whole pixels; the
letters are 4-bit pictures in `app/logo.h`. The logo's files are kept with the project, not in the repository. It costs
about 2 KB of flash and no RAM. Ian's choice of page changes comes in a later build.

Also in 0.5: LFO's second page can be reached again. `PAGE_BTN` (app/pages.c) gave FX six pages from `P_CHARACTER`, which took
`P_LFO` in, so LFO was labelled FX and SELECT went on to the sends; it is five now. Test: `lfopages.xy`.

## Pages for performance, stage 1 (29 Dec 2026, standard 0.6, SD 0.5)

Ian's plan (agreed page by page): large type, no clutter, a button's first press its most used page, pressed again the
next, round. This build has the new order and the pages HOME (Scenes, Projects, Scene chain), EDIT (Track, Track mix) and
ARP (Mixer). `app/perf.c` draws them (included twice by pages.c: first its state, `PERF_STATE`), `app/perf_ui.c` is what
their keys, knobs, SELECT, SEL and OCT do; the times (a value full screen, the highlight) stand together at perf.c's top.

- `page_group` is a table, `grp_pages` each button's list; the step lock editor keeps the old lists (`lock_pages`).
- SEL is the shift key (`home_held` tests it): SEL+REC undo, SEL+GLO redo, SEL+PLAY all notes off, SEL+knob clears its
  recorded movement or else resets it, SEL+a scene's or project's key at once, SEL+black on the Mixer solo.
- The keys play on Track, and on SEQ's pages while SEQ is held or recording (free play is gone). Elsewhere white keys are
  scenes and black keys mute (`keys_scenes`); `key_plays` follows it.
- Track's knobs are other pages' (`perf_alias`): what they do, say, record and send is still written once.
- Sequencer: a scene chain made while playing waits for the scene's end (`song_wait`); a project chain stops the
  sequencer as the project's cycle ends (`leave`, `leave_bars`, `left`), and the UI loads and starts the next. A project of one
  scene plays 8 times its longest pattern first (`PERF_ONE_SCENE`).
- Swing: one %, on every pattern; patterns straight in a project whose others swing stay straight (`sw_straight`, kept in
  RAM: worked out as a project loads).
- Projects is on the standard build only. The converter keeps every scene under its Tracks number (1.3).

To come after stage 2 (below): the
extras pages (SEL still opens the 0.5 lists), the Mod env page, GLO's MIDI tracks page, the other pages in large type.
Tests: `mt6_scenes.xy`, `mt6_projects.xy`; `goto PAGE` in a scenario opens a page whichever buttons lead there.

## Stage 2: Master FX on the keys, saving on purpose (29 Dec 2026, standard 0.7, SD 0.6)

- **Master FX** (`P_MFX`, FX's first page): sixteen effects, `mfx_set` in project.c, an effect a white key. The one heard runs
  in the master's one slot (`engine_mfx`), over the project's own slot, which comes back after. `mfx_over` keeps what sets
  that slot meanwhile (a project loaded, a CC) in proj only; a MOD lane on it is not held off. LOOM-8's Master FX page
  (`P_MASTER2`) has no button now. The sixteen it starts with (`mfx_defaults`) are ours, not chosen by Ian yet.
- **Saving**: no autosave. SAVE held asks (`SV_ASK`), SAVE again saves; tapped, it only says so. SAVE + white key is gone; SAVE
  AS PRESET and SAVE TO are in the lists.
- **The FM-1's own settings** and the slot last open are in the presets object's tail (`TAIL_*`, project.c), with the sixteen
  Master FX. `settings_keep` writes the settings when stopped and quiet. A pack replaces that object: the settings are
  written again from RAM, the Master FX start over unless the pack has its own (the converter writes none yet).
  Going back to 0.6 or older: the user kits (K1-K8) are not read from the longer object; the projects are.
- Tests: `mt6_mfx.xy`, `mt6_save.xy`.

Standard 0.8, SD 0.7 (Ian, on trying 0.7): the logo 0.5 s longer (`SPLASH_MORE_MS`, app.c), and every start opens HOME's first
page, Scenes; it was SEQ for a project without a scene chain. Tests written for a start on SEQ begin with `goto Notes`.

SEL + an empty key on Scenes makes a scene there from what plays now (`scene_make`, ui.c; Ian, as Shift on the Tracks); the
scene playing goes on. SEL + a scene in use still switches at once and never overwrites it (Ian prefers this to the Tracks).
Test: `mt6_scene_new.xy`.

The Circuit engine's bit reducer no longer runs far past full level (`make_shape`, dsp/circuit.c; Ian: Synth 1 in Move Demo much
too loud): the drive's follows the law found in Ian's recording of it. From the converter thread, checked in the emulator only.

SAVE held + a scene's key on Scenes (Ian, 0.8): `sv_scene_key`, `sv_scene_btn` in perf_ui.c, `draw_save_scene` in perf.c. It wins
over SAVE's own question whenever it comes while SAVE is down; only a new press answers. Deleting a scene (the list's CLEAR SCENE
too) takes its slots out of the chain (`scene_unchain`); before, the chain went on playing it. After an undo the chain goes on from
the scene playing. Tests: `mt6_scene_save.xy`, `mt6_scene_replace.xy`.

## Stage 3: the remaining pages (29 Dec 2026, standard 0.9, SD 0.8)

- **Large type everywhere** but Scene chain and the lock editor's pages: `big_page`, `app/pics.c` (the pictures), `app/ctpages.c` (the
  Circuit engine's Mod env and its two LFOs, the patch's own bytes; LOOM's LFO is not on tracks 1 and 2 any more: the converter
  always left it off). A knob's value takes the largest face it fits, words go over two lines (`pt_val`).
- **Lists**: `lst.sub` says which. `SM_X` is a button's extras (its last press: `grp_extras`, `extras_open`), `SM_SETTINGS` GLO's first page,
  always open (`pages_tick`), `SM_CHAIN` and `SM_PAGE + page` under the extras. SEL opens a list only for a step held and the MOD
  page. After an action the extras stay open. SEL on a setting is `list_next`. Gone from the lists: RANDOMIZE T2 TO T8, PLAY CHAIN
  (PLAY on the chain), ALL NOTES OFF (SEL + PLAY), GLO's project list (Projects), the effects' lists (PRESETS).
- **SCALE** (HOME's extras) uses the brain track's `TP_E1` as "the keys follow the scale"; `key_note` snaps.
- **The FM-1's settings** `g_set` (synth.h): MIDI channels in and out per track, tracks without sound, the ports, NEXT PROJECT, 1 SCENE.
  In the presets object's tail, 32 bytes longer (`TAIL_G`); 0.7's and 0.8's are read. Going back to 0.8 it is not read: the settings
  and Master FX start over there. `TP_CHAN` is no longer read.
- **Moving on** (`proj_on`, perf_ui.c): `pj.go`, and the sequencer's `leave == 2`, the end of the scene playing.
- **Black keys on a sampled track's** ENV and EDIT pages: `kit_blacks`, `kit_leds`.
- **The screen mirror** is on (`mirror` in app/fm1.toml; `MR_SEGW`, `MR_PUMP_MS` in app.h make it smaller and quicker to give way).
- **A crash fixed** (0.8 has it): a delay in the master's slot straight after a one-block effect (chorus, juno, tape) kept that
  block when no longer run was free or while it faded, a line of no length: a division by zero. `DLY_LEAST`, engine.c.
- Tests: `mt9_moveon.xy`, `mt9_lists.xy`, `mt9_midi.xy`, `mt9_mfx_delay.xy`. In a scenario `sub HOME` (SEQ, EDIT, CHAIN, BT, USB, MIDI, SCREEN, PLAYING) opens a list.

Planned, not built: a test build with the Circuit engine on all four synth tracks (`CT_NTRK` 2 to 4), to see if speed and memory
allow it.

**Standard 0.9.1, SD 0.8.1 replace 0.9 and 0.8 (c4eebb7), which must not be installed**: there `circuit_patch` read the kept bytes of a Circuit
patch through the locks, which have no place for them, so synth 1 and 2 played another patch, 20 to 60 dB down. Found by the web page's
thread; every page test had passed. Since then: `mt9_circuit_level.xy` measures a note on both synths, and `tests/level_compare.py` plays
converted projects a track at a time in an older simulator and the new one: **run it before every hand-over**. With
`CC` set to a wrapper adding `-fsanitize=address,bounds`, `build.sh --host` makes a simulator that stops at memory faults (it found one, in
the Scene chain page's "looping into slot").
Project 5 of the Blue Monday pack has chance in its tracks 2 and 3: up to 2.6 dB between two runs of the same build.

**Standard 0.9.2, SD 0.8.2: a new identity, nothing else.** `FM-1_07` (standard) and `FM-1_09` (SD, and its card folder `/FM1/FM-1_09`) in place of
`FM-1_13` and `FM-1_43`, which are in LOOM-8's range. Keep them as text: the 0 counts. The short handshake answers `FM-1_070`, which looks like
M-VAVE's own numbers, but the installers ask for the whole identity next and call only a *package* named so M-VAVE's.

**Standard 0.9.3, SD 0.8.3** (Ian, 1 Jan 2027). The engine names are *trax* (EG_CIRCUIT) and *rytm* (EG_DRUMLINE), the theme too. The keys play on
ENV's pages and LFO 1 and 2 (`keys_scenes`, perf.c); the shared LFO's white keys start scenes, its kit sound moved to PRESETS. PRESETS on a trax
track: `patch_step` (ui.c) over `pack_scan` (project.c), which reads each saved project's first two tracks, one project a frame; on SD only
the open project's. A pack holds only the patches its projects play. All 128 of a Tracks pack would be about 38 KB raw and, from ten
measured, 12 to 20 KB packed: 3 to 5 of the 26 blocks, a new store object, and the converter writing it.

**Standard 0.9.5, SD 0.8.5** (1 Jan 2027, from Ian's note that *Da Funk*'s synths were off). On a mono *trax* track a key still held is struck
again when the last one is let go, with its own velocity (`mono_back`, `mono_strike_back`): Ian's test by hand on a Circuit Tracks. Up to 0.9.3 the
pitch went back without a new strike, so a bar-long chord droned under the riff; 0.9.4 let the note end, as TracksDECK does, which is wrong:
TracksDECK has no such rule, so don't judge mono by it. Patterns follow the same rule, and the lowest
held note is the one that returns: measured, see 0.9.7. Test: `mt11_trax_mono.xy`.
Also TracksDECK's own: `filterHz` holds the corner at 20 Hz but `capCents` counts from 12 Hz, so a low cutoff with a deep envelope opens 0.7
octave too far; and in Mono an already released note rings on.

**Standard 0.9.6, SD 0.8.6** (1 Jan 2027: Ian's *Da Funk*, Project 24, sounded off). Two things its synths lean on were missing, here and the
first in TracksDECK too, so comparing the two never showed it. (1) A patch's LFO *Slew*: the LFO follows its wave with a lag, from the middle
at a note (`SLEW_S`, circuit.c; fitted to calibration set 4's square at 40, 80 and 120, the rest interpolated). Test: `mt12_trax_slew.xy`. Of
438 patches only the 28 with Slew on a routed LFO changed, bit for bit. (2) The project's *Side Chain*, left out by the converter without a word: now the
synth track's LFO on "duck", listening to its drum's track (`side_chain`, fxmap.py; calibration set 7c). A project has to be converted again
for it. Not followed: the side chain's Attack (ours falls at once), and hits whose sample was left out of the bank, which duck nothing.

**Standard 0.9.7, SD 0.8.7** (1 Jan 2027, measured on Ian's recording of *Da Funk*, Project 9, Synth 1 pattern 3, on a Circuit Tracks: a chord held
for the bar under a riff, eight bars all the same). Mono in a pattern: a riff note's end strikes a held note again, always the **lowest** still
held (0.9.5 and 0.9.6 took the last one struck); a held note struck again by the riff ends with it (`mono_strike_back`, `synth_note_on`). The
chord itself starts on the note **stored last** in its step, whatever its height: `last_struck` in ct2mtx.py puts it last in `mtstep`, which the firmware
plays in order, so a project has to be converted again for it. One chord is the evidence for that last rule. It changes, of the songs Ian
approved, *I Feel Love* (the bass chords of its projects sound the lower octave, 43 then 31) and one step of *Out Of Space*. The public web converter
does not have it yet. `heldnoteT` in a scenario is the lowest note track T's synth voices hold.

**Standard 0.9.8, SD 0.8.8** (1 Jan 2027, measured on Ian's recording of *Da Funk FINAL*, Project 59, Synth 2, the Circuit Tracks and then an
FM-1 with the all-Trax test 0.21; the simulator gives the FM-1's half). Two faults, both TracksDECK's too. (1) Portamento: a glide is a lag in
semitones that aims 4 past its note and stops there (`GLIDE_PAST`, circuit.c; calibration set 4 within 0.03 semitones at 60 to 127), not a
lag in Hz that creeps in: small steps took two to three times too long. Every patch with portamento has it. (2) The 24 dB high-pass: its Q stops at
`Q_HP24`, where the 24 dB low-pass's table went on (the peak was 6 to 12 dB too strong at resonance 127), and the low-pass's loss of level
with resonance (`RES_24`) is not its. Only "Da Funk" and "Da Funk Lead" in 26 packs use that filter with much resonance. Cutoff,
envelope 2, drive, distortion, EQ and chorus were tried each way and were right. The recording's two chords start on their last stored note, as
0.9.7 has it. Test: `mt13_trax_glide.xy` (`glidingT`).

## The all-Trax test build (1 Jan 2027, standard 0.20, branch claude/project-thread-7a7cfz)

Ian's ask, a test and not a release: the trax engine on Synth 1, Synth 2, MIDI 1 and MIDI 2, and PRESET choosing among the Tracks
pack's patches. On top of 0.9.5 (0.20), 0.9.6 (0.21: LFO Slew and the side chain,
in the converter's test copy too, `sideChain`, fx.js) and 0.9.8 (0.22: `last_struck` in the test copy too, `lastStruck`, convert.js,
and for MIDI 1 and 2 when their trax patch is mono). Its identity is FM-1_07002000, 0.21's FM-1_07002100, 0.22's FM-1_07002200, 0.23's FM-1_07002300, so installing 0.9.5 or later 0.9 builds over it is going back.

- `CT_NTRK` 4 (`dsp/circuit.h`): 14.6 KB of RAM, most of it the oscillators' cycles. The effects' pool is 76 blocks (78) to
  make room; 4.5 KB free.
- **The pack's patches** are in `OBJ_TRAX0` .. `+4` (project.c `trax_*`; the format is said there): about 100 bytes each, 33 an
  object, each object whole in itself and read one patch at a time, so no RAM. `mtpatch`, then `mtpatchsave BLOCKS` (host.c) write them: the ones
  wanted most come first, as many as fit, kept in the Tracks pack's order. Backup version 4; older packs load, their patches empty.
  `OBJ_BLE`'s number moved, so a Bluetooth pairing is made again.
- **PRESET** (`patch_step`, ui.c) is the pack's patches on all four synth tracks, or with a pack without them its projects' patches
  (Synth 1's and 2's). A MIDI track on knit becomes a trax one; knit's own presets are only reached when the pack has no trax patch at all.
- **Load**, a model from executed instructions (valgrind), not the FM-1's: Ian's converted songs 32 to 102 % today; a lead and 3-note chords on MIDI 1 and 2
  add about 8 points on knit and 35 on trax. Past the limit release tails are cut (`LOAD_ADMIT`). Only the FM-1 settles it.
- Tests: `mt12_all_trax.xy`; `web-converter/test/trax.mjs PACK..` (every patch of a pack against PRESET's).
- `web-converter/` here is the converter's test copy (1.8 trax test), from claude/project-thread-k8rcsq: MIDI 1 and 2 on a patch that suits the part, a list of
  patches under Advanced. Its packs load on this build alone. Do not publish it.

## The all-Trax test 0.23 (1 Jan 2027, branch claude/project-thread-22uffy): controls Ian asked for

On top of 0.22 and 0.9.9 (whose chain rule this replaces). Ian chose each after trying 0.22 on the FM-1.

- **A single scene leaves the chain**, as on Ian's Tracks. `scene_go` (ui.c) sets `chain_left` (perf: PLAY then plays the scene alone, `play_slot`);
  `scene_pair`, a load and PLAY on Scene chain clear it. Playing, the scene comes at the end of the one playing: `seq_cue_scene_end`,
  `cue_wait` counts its bars (over a chain the part's, `song_rep`), and every track starts from its first step. Before: the next bar. SWITCH SCENES
  AT's choices are now the scene's end (the default), 2 bars, 4 bars, next bar; the bit that was "T1 end" is "next bar". A chain needs its
  first key held `CHAIN_HOLD_MS` (250): two keys a hair together made one before. At once (SEL + key, or the key again) leaves the chain too.
- **MUTE RECALL** (SEL + ARP, `mute_recall`), the Circuit Tracks' (Mixer view, pad 9): `song_t.recall_off`, a byte that was spare, so no new format and
  0 = on in every older project. Off: `scene_read` leaves `mute`, `kmute` and `bring`; mutes by hand are not written into an only scene; a load starts
  with nothing muted. Undo and CLEAR SONG keep it. The converter: `mtrecall 0|1` after `mtclear`, and `mtscene`'s mask always.
- **The synth**: EDIT + ALGORITHM goes trax, knit, jacquard (`mt_engine_ok`, `EG_ORDER`); `tx_kept` keeps each track's trax sound when it leaves it (`trax_keep`,
  `trax_back`), 1.9 KB of RAM. The player, level, pan and MIDI stay over a change of synth (they were reset). PRESET stays in the synth (`patch_trk`).
- **SEQ's lights**: a drum track's steps with any hit glow, the sound picked at the middle level (`leds`).
- **"Song Pack"** on the loading screens (songload.c). Scenes' small line says chain, not song.
- `tests/level_compare.py` plays each project's chain for 24 s now (it pressed scene 5, which today leaves the chain): 0.23 is as 0.22 on all 34 tracks.
- Tests: `mt14_chain_leave`, `mt15_recall`, `mt16_lights`, `mt12_all_trax` (the synths).

## Standard 1.0 (1 Jan 2027, branch claude/project-thread-22uffy): the version that goes public, replacing 0.9.2

0.23 and what Ian asked for after trying it ("It sounds awesome", "now user friendly"). Identity FM-1_07010000, backup version 4. No SD build of it yet.

- **The keys play on every EDIT page** (`keys_sound`, perf.c: EDIT's, ENV's, LFO 1 and 2; OCT the octave). Track mix, Voice, Output, Sample and Sound
  started scenes and muted before. A drum track's black keys pick and play. SEL held, a white key starts its scene at once on those pages, its
  lights the scenes'. Mutes: ARP held and a black key, as anywhere.
- **ENGINE on EDIT's Extras** offers only the synths the track may take (`eg_pick`, ui.c): trax, knit, jacquard. It went through all sixteen.
- **Words** (Ian: "Song" confuses): a MiniTrax Pack, made of projects. songload.c: "MiniTrax Pack arriving", "Load these projects?" ("Load this project?"),
  "MiniTrax Pack loaded", "MiniTrax Pack not loaded".
- Tests: `mt17_edit_keys`; level_compare against 0.23: 34 tracks, 0 off.

## SD 1.0 (2 Jan 2027, branch claude/project-thread-i9imv3): for Ian to test with a USB stick, not public

Standard 1.0's source with the SD build's gaps closed; standard 1.0 itself behaves as before (its scenarios give the same results). Identity FM-1_09010000.

- **Projects** (HOME, second press) is on the SD build too. Since SD 0.8 (0.9's lists) nothing on the FM-1 could open another of its
  sixteen projects. White keys 1 to 16, eight on the screen at a time (`draw_projs`: the eight with the highlight, else the open one's).
  Names come with `project_exists`'s read (`slot_name`), kept in RAM.
- **Opening another** no longer writes the one leaving to the card when its files are the same already (`lp_file_same`, lproj.c).
  In the simulator, with the USB drive's times as measured in December 2026, opening one of Ian's songs holds the FM-1 1.6 to 3.6 s, so a project
  chain has a gap there that the standard build has not.
- **The stick, on the FM-1**: GLO, USB, SEL; USB PORT, SEL (host); CARD, SEL (USB drive). FAT32 in an MBR: no exFAT, no GPT.
- Not as the standard build: four tracks of samples (a Circuit Rhythm song needs eight), and PRESET offers only the open project's trax patches.
- **Ian's test folder** was made with the converter's own code (2.0, `convertSong` in web-converter/site/js/job.js on branch k8rcsq, its card
  firmware at aa8e865), a slot a song, with `mtrecall` let through and MIDI 1 and 2 `levelled` as for the standard version. The public page hides its SD
  choice and does neither yet. Synth tracks measured the same as standard 1.0's, project by project; samples are whole and at their own rate.
- **SD 1.0.1, the same day**: on Ian's FM-1, 1.0 said USB DRIVE READY, then USB MIDI LOST: the stick mounted, then did not answer within
  500 ms and its session was given up. A guess at the cause, not proven: a slow stick at a write, or its power. Now 5 s for a command, 2 s for a
  stream's block (`base-patches/usb-stick-waits.patch`; a pulled stick is still known in 8 ms), and the message is USB DRIVE LOST with why:
  cable/power (its line went), no answer, bad signal. The card is also taken down when a read or write met the loss first.
- Proven in the simulator only. To learn from Ian's FM-1: is the stick found, do samples play without gaps, how long does a project take.
- Test: `tests/card/mt_stick.xy`. Of `tests/card/`, audition, bg, browse, cap, card, drive, fresh, lib, prep and proj fail as they did at aa8e865
  (at least some press the SEL lists that 0.9 removed; not looked into one by one); `run.sh` stops at the first of them.

## m-bootloader on the site's Install page (2 Jan 2027, same branch): Ian's yes the same day

- Ian: "yes please. Include it as an option." Unticked, with a warning: `page_of(boot=True)` in tools/offline_installer.py, used by tools/make_pages.py for the
  current version's page alone (not install/before.html). m-bootloader 2.4, the copy in fm1-base (`MBOOT_VERSION`); LOOM-8 0.47's page has 3.1, whose installer its
  own notes call untested on a unit.
- GIO-1's public Install page has the same file (sha256 28fb1336...) and the same install step, and a caution for the newer FM-1s (UC25HQ80), now on ours too.
- It goes to main as its three files by themselves (the web page's branch): this branch also holds SD work that changes the standard build's bytes, and main rebuilds the public firmware.
- The pages' emulator tests need a fresh `./build.sh --web` (no emcc in the container): the installer's were run alone, with release v1.0's package.
