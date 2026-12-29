# ct2mtx: Circuit Tracks packs for MiniTraxFM

Converts a Novation Circuit Tracks pack (`.circuittrackspack`, from Novation Components) into a MiniTraxFM backup
(`.mtx`) that you restore on the FM-1 from MiniTraxFM's backup page.

```
./build.sh --host                                   # once: the host simulator writes the projects
python3 tools/ct2mtx/ct2mtx.py MyPack.circuittrackspack
python3 tools/ct2mtx/ct2mtx.py MyPack.circuittrackspack --projects 1,5,9 --max-len 2.0 --fill --wav
```

Output: `MyPack.mtx` (the three project slots and the sample bank), `MyPack.txt` (the report: every sample kept,
replaced or left out, every patch and what was approximated), and with `--wav` a render of each project.

## What goes where

| Circuit Tracks | MiniTraxFM |
| --- | --- |
| Synth 1, Synth 2 | tracks 1-2, the engine "circuit", which plays the project's own patch bytes (`circuitpatch.py`). `--knit`: knit voices approximating them (`knitmap.py`), for a firmware without that engine |
| MIDI 1, MIDI 2 | tracks 3-4, a plain knit sound picked by register (they played other instruments on the Circuit) |
| Drum 1-4 | tracks 5-8: sample kits. Key 1 is the track's sample, keys 2-11 the other samples its steps pick (sample flips). One choke group, so a hit cuts the one before |
| samples | only the samples the converted projects play. 22050 Hz, 4-bit ADPCM: 214 KB, about 19 s in all, at most 32 samples. `--max-len` (default 1.5 s) leaves longer ones out |
| a sample heard only in part | cut where it is never heard past (a drum track's next hit cuts it): no loss, more room |
| `--fill` | after the short samples, longer ones too while the bank has room, most played first |
| `--repeat "NAME=BARS:LETTERS"` | a long sample that repeats itself: its parts kept once and hit again. `"Vocal=2:AAAB"` is a two-bar line three times, then the fourth turn's own |
| `--rate "NAME=16000"` | a sample kept at another rate than 22050 Hz: a quarter less room at 16000, for one with little above 7 kHz (a guitar loop, a flute) |
| a sample left out | replaced by a synthesised alternate of the same kind (kick, snare, clap, hat, open hat, tom, rim, cowbell, shaker, cymbal) guessed from its name (`pool.py`), unless `--no-alt`. Loops, vocals, arps and the like are never given one: their hits are silent |
| patterns (32 steps, 6 notes) | MiniTraxFM patterns (256 steps, 4 notes: of a bigger chord the lowest and highest are kept, then the loudest). Gate, micro-step delay, velocity and probability carry over. A drum roll becomes the multiply trick |
| a chain | one pattern (up to 256 steps). When a step holds notes or hits at several micro-steps, or a late one meets the next step's, the pattern goes on a finer grid, down to 1/32, so each keeps its own time |
| scenes and the scene chain | scenes (up to 32) and the song (up to 64 parts). PLAY plays the song from any page; every part starts all tracks from step 1, as a Circuit scene does |
| tempo, swing, mixer levels, pans, reverb and delay sends | tempo, the swing groove, track levels and pans, the FX II (reverb) and FX I (delay) sends |
| the reverb's and the delay's settings | the nearest lush S reverb and synced delay (`fxmap.py`, from what a Circuit Tracks was measured to do) |
| 64 projects | the three MiniTraxFM slots: `--projects` picks them, else the first three with notes |

## Checking a conversion

```
python3 tools/ct2mtx/verify.py MyPack.circuittrackspack --song --bars 32
```

It converts the pack with every chance step made certain, plays each project in the host simulator, and compares
every note each track sends over MIDI with what the Circuit project holds: the same pitch, within 12 ms. A clean run
ends with `verify: every note matched`. Roll hits are counted but not timed.

Tested on nine real packs (Blue Monday, I Feel Love, Prodigy, Out Of Space, Voodoo, Apricots, Golden): every note
matches over 32 bars of each song, except where a drum hit falls a sixth of a step before the same track's next
hit (one hit a step: the early one plays up to 1/3 step early; the report counts these as "hits early").

## Not converted (yet)

- The engine "circuit" (`app/dsp/circuit.c`) is TracksDECK's voice (RosettaGM) in C. Left out as there: the mod matrix to
  virtual sync, pulse width, drive, LFO rates and envelope decays. Its drift from TracksDECK (weighted third octaves,
  28 phrases from converted songs, the whole firmware in the simulator): 2.5 dB, of which the free-running chorus and
  phaser are most; knit's was 5.5 dB. Its speed is not measured on an FM-1.
- Synths and drums keep the balance measured on a Circuit Tracks, and the reverb sends are scaled to come back as loud as
  its reverb did (`fxmap.py`). The delay's left-right ratio is not converted: both sides echo at the same time.
- With `--knit`, synth patches are approximations, by measurement (`knitmap.py`). The macro knobs' saved positions are applied first,
  then the filter, envelopes, LFO rate, glide, levels and velocity are set to the same hertz, seconds and decibels
  as RosettaGM measured on a Circuit Tracks. Knit has two oscillators (saw, square, pulse, triangle, sine; the first in
  unison), a sub, noise, one filter, one LFO and two spare envelopes. Left out: ring modulation, the EQ, the weaker
  mod matrix routes and the exact wavetables (the nearest plain wave plays). The report lists them for each patch.
  The chorus or phaser goes to the track's second effect slot; the chorus's delay time is the firmware's.
- The patch's Keyboard Octave is not used: it only moves the pads, the notes are stored as they sound.
- Automation of the macros and the mixer. A drum's recorded Pitch and Decay moves are kept: each sound (sample, Pitch,
  Decay) a kit plays is a key of its own.
- Triplet rates play straight, and ping-pong and random pattern directions play forwards. Both are reported.
- A drum's Pitch and Decay knobs are converted as measured on a Circuit Tracks (RosettaGM's format notes: speed 0.25 +
  0.75 x value / 64), Pitch to a whole semitone a key, the rest in the bank's copy of the sample at the pitch most of
  its hits have. A drum's Distortion and EQ are left out.
- Which byte the Circuit loads as a drum track's sample is not certain: the converter uses 0x1A278, the default drum
  choices (RosettaGM's format notes).

## Files

- `ct2mtx.py`: the converter. `ctpack.py`: reads packs. `circuitpatch.py`: patches to the engine
  "circuit". `knitmap.py`: patches to knit. `pool.py`: the alternates.
  `consts.py`: MiniTraxFM's parameter numbers (`consts.check()` compares them with the headers). `verify.py`: the
  check. `survey.py`: what a set of `.ncs` files hold. `make_test_pack.py`: a test pack from another pack's sounds and
  any `.ncs` projects.
- `vendor/ncs_parser.py`: [circuit-tracks-tools](https://github.com/namirsab/circuit-tracks-tools)' `.ncs` parser by
  Namir Sayed-Ahmad Baraza (MIT), unchanged.
- The pack format notes come from [RosettaGM](https://github.com/GuinanNo1/RosettaGM)'s
  `circuitgm/docs/circuit-tracks-file-formats.md` and circuit-tracks-tools' `docs/ncs-format.md`.

## The card build: ct2card.py

`ct2card.py PACK.circuittrackspack` makes the files for an m-card or a USB drive (MiniTraxFM SD): up to 16 projects, with
every sample they play whole, at its own rate and length, already packed as the FM-1 packs a long sample itself (`.csp`,
4 bits a sample), so a song plays within seconds of its first opening (`--wavs` leaves them as WAVs). The notes, patterns, song and sounds are ct2mtx's.

    ./build.sh --card --host
    python3 tools/ct2mtx/ct2card.py "My Pack.circuittrackspack" --wav

It needs mtools and node. Copy the folders `samples` and `FM1` from the output to the card, or load the `.zip` beside it in the
browser emulator (`./build.sh --card --web`, Load card files). `verify.py PACK --card --song` plays the files from a
pretend card and checks every note, that every sample loaded, that all four drum tracks have a kit, and that the card kept up.
