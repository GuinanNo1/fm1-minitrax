# MiniTraxFM user guide

MiniTraxFM plays Novation Circuit Tracks packs on the M-VAVE FM-1. It has the Circuit Tracks' layout: four
polyphonic synth tracks and four sample drum tracks, eight patterns a track, scenes and a song. Convert a pack on
your computer, load it onto the FM-1, press **PLAY**, and the projects play as they did on the Circuit.

MiniTraxFM is a fork of [LOOM-8](https://github.com/charlesvestal/fm1-loom) by Charles Vestal. Most of what you do
on it (the steps, the sounds, the mixer, saving) works as it does on LOOM-8, and the second half of this guide is
LOOM-8's own reference, edited for MiniTraxFM.

**Status: test builds.** MiniTraxFM is early. The site's installer and emulator always carry the latest build.
[Report what you find]({REPO}/issues).

- [Quick start](#quick-start)
- [From Circuit Tracks to MiniTraxFM](#from-circuit-tracks-to-minitraxfm)
- [Getting a pack on](#getting-a-pack-on)
- [Playing a converted song](#playing-a-converted-song)
- [The tracks](#the-tracks)
- [Cheat sheet](#cheat-sheet)
- [The pages in 0.9](#the-pages-in-09)
- [Getting around](#getting-around)
- [Steps](#steps)
- [Recording](#recording)
- [Sounds](#sounds)
- [Players](#players)
- [Scenes, patterns and the song](#scenes-patterns-and-the-song)
- [The aux tracks](#the-aux-tracks)
- [Mix and master](#mix-and-master)
- [Saving](#saving)
- [Page by page](#page-by-page)
- [Troubleshooting](#troubleshooting)
- [Screen reader](#screen-reader)

## Quick start

The [quick start](https://guinanno1.github.io/fm1-minitrax/quickstart/) takes you from a Circuit Tracks pack to a song playing on the FM-1, or in
the [emulator](https://guinanno1.github.io/fm1-minitrax/emu/) if you have no FM-1 at hand.

## The pages in 0.9

This version puts playing first. **Where the rest of this guide says otherwise, this section is right**; the guide is
brought up to date as the new pages are finished. Press a button for its first page, and again for the next, round.

| Button | Pages |
| --- | --- |
| HOME | Scenes, Projects, Scene chain, Extras |
| SEQ | Steps, Patterns, Pattern, Euclid, Extras |
| EDIT | Track, Track mix, Voice, Output, Extras (a sampled track: Track, Track mix, Sample, Sound, Extras) |
| FX | Master FX, Sends, Settings, Insert 1, Insert 2 |
| LFO | LFO 1, LFO 2, Shared LFO |
| ENV | Amp env, Filter env, Mod env, Filter (a sampled track has no Mod env) |
| ARP | Mixer, Master filter, Master out |
| GLO | Global, MIDI tracks |

- **Scenes**: white keys start scenes, black keys mute. Hold one scene for a moment and press another to chain them; while
  playing, the chain starts when the scene playing ends, and flashes till then. A scene pressed by itself always leaves the chain:
  while playing, it comes when the scene playing ends (the key of the scene playing: it stays on that one); press it again to go
  at once. Stopped, **PLAY** plays it alone. To have the chain back, hold its first scene and press its last, or load the project. **KNOB 1** is the tempo, **KNOB 2** the swing, **KNOB 4** the
  track's pattern: the first click only shows it.
- **Mute Recall**, as on the Circuit Tracks: **SEL** + **ARP** turns it off and on. On, each scene brings the mutes saved with it, and
  brings them again as it loops. Off, the tracks stay muted or playing as you set them, whatever scene comes, and the scenes keep
  theirs; Scenes says MUTE RECALL OFF and ARP stays lit. On again, the mutes of the scene playing are back at once. The project
  keeps the switch when you save it. To hear only the synths: turn it off and mute the four drum tracks with their black keys.
- **New scenes**: on Scenes, hold **SEL** and press an empty white key to keep the patterns and mutes playing now there. What
  plays goes on. SEL and the key of a scene you already have switches to it at once and never overwrites it.
- **Replace or delete a scene**: on Scenes, hold **SAVE** and press the scene's key; it doesn't start. Then press **SAVE** again to
  replace the scene with the patterns and mutes playing now, or **OCT-** to delete it, also from the scene chain. Any other key
  goes back. The scene playing can be replaced but not deleted. **SEL** + **REC** undoes it. Like any change, it is kept only when
  you save the project: hold **SAVE** alone, then press it again.
- **Projects**: white keys 1 to 8. Stopped, a project is loaded, ready for PLAY. Playing, it waits for this one to end: the end of
  its scene chain, or, with one scene, eight times its longest pattern. Press it again to go at once. Hold one and press another
  to chain them; **KNOB 4** says whether the chain stops or loops at its end. A scene picked by hand makes the next project wait.
- **SELECT** highlights a scene or a project, **SEL** chooses it, **PLAY** starts it when stopped.
- **EDIT's and ENV's pages, LFO 1 and LFO 2**: the keys play the track, and OCT moves them an octave, so you hear a sound as you change it.
  Hold **SEL** there and press a white key to start that scene at once. On Track, SELECT turns between its two sets of four knobs.
- **Shared LFO**: white keys start scenes (**OCT** turns to 17-32), black keys pick the tracks it moves, **PRESETS** the sound of a
  sampled track.
- **Patches**: on synth 1 and 2 and MIDI 1 and 2, **PRESETS** goes through the Circuit Tracks patches in the pack: as many of the Tracks
  pack's as the converter put in, or, in an older pack, those that its projects play. A patch that projects changed a little comes up once for each version. The track keeps its level, pan and sends.
- **The synth of a track**: on Track, hold **EDIT** and turn **ALGORITHM**: *trax*, *knit*, *jacquard*. **PRESETS** then goes through that
  synth's own sounds. Back on *trax*, the patch is there with your changes, until another project is loaded. ENGINE on EDIT's Extras offers the same three.
- **SEQ on a drum track**: every step with a hit is lit, those of the sound picked with the black keys brighter, the step playing full.
- **Engine names**: *trax* plays Circuit Tracks patches, *rytm* plays samples, as the Circuit Rhythm does.
- **Mixer**: OCT+ is the pans, OCT- the levels, SELECT tracks 1-4 or 5-8. On FX's sends, OCT+ is the delay, OCT- the reverb.
- **On most other pages** the white keys start scenes and the black keys mute. Hold **ARP** anywhere and press black keys to mute.
- **Hold SEL**: REC undoes, GLO redoes, PLAY stops every sound, a knob goes back to its default (or loses its recorded
  movement), a scene's or project's key goes at once, a black key on the Mixer solos, OCT turns to scenes 17-32.
- **Master FX**: each white key has an effect for the whole mix. Hold the key to hear it; with several, the newest. **SEL** and
  the key latches it (FX stays lit on every page), and the key again turns it off. **SELECT** picks a key without playing it,
  **PRESETS** gives it another effect, the knobs set it and OCT+ shows its extra knobs. The sixteen belong to the pack.
- **Saving**: nothing is saved by itself. Hold **SAVE**, then press it again; any other key goes back. The Master FX are saved with
  it. Changes not saved are gone when another project is loaded: MiniTraxFM doesn't ask. **SEL** and the playing project's own
  key brings it back as saved. Only the FM-1's own settings (GLO) and which project was open are kept without SAVE.
- **Moving on by hand**: on Projects, **OCT+** calls the next project. It flashes, and comes in when the scene playing ends; a
  project chain goes on from there. **OCT+** again brings it in at once, **OCT-** calls it off. From Scenes, hold **SEL** as well.
  In **GLO**, PLAYING, set NEXT PROJECT to *on OCT+* and every project goes round its scenes until you move it on. 1 SCENE, there
  too, is how often a project with one scene plays before the next comes in: 1, 2, 4 or 8 times, or forever.
- **Extras**: a button's last page is a list of what you need now and then: copying, clearing, a scale for the keys, saving to
  another slot. **SELECT** moves, **ALGORITHM** changes a value, **SEL** does it (on a setting: the next value). The list stays open.
  On EDIT's and SEQ's lists the keys play. **SEL** on its own opens no menu any more: it is the shift key.
- **Global**: the FM-1's own settings, kept without SAVE. **SEL** opens BLUETOOTH, USB, MIDI, SCREEN or PLAYING, **GLO** goes back.
  MIDI has the ports: MIDI IN from all, USB, Bluetooth or the jack; MIDI OUT to USB, Bluetooth or both.
- **MIDI tracks**: **SELECT** picks a track. **KNOB 1** is the channel it listens to, **KNOB 2** the channel it sends on (both can be off),
  **KNOB 3** turns its own sound off, so that it only plays another instrument. They belong to the FM-1 now, not to a project.
- **LFO and Mod env on synth 1 and 2** are the Circuit sound's own: its two LFOs and its third envelope.
- **Sampled tracks**: on ENV's and EDIT's pages a black key picks one of the track's sounds and plays it. The white keys play them too.

## From Circuit Tracks to MiniTraxFM

| Circuit Tracks | MiniTraxFM | |
| --- | --- | --- |
| Synth 1 | track 1, synth 1 | a polyphonic synth, its sound made from the project's patch |
| Synth 2 | track 2, synth 2 | as synth 1 |
| MIDI 1 | track 3, midi 1 | a polyphonic synth (on the Circuit it played another instrument) |
| MIDI 2 | track 4, midi 2 | as midi 1 |
| Drum 1 | track 5, drum 1 | a sample drum track: up to 11 samples, one hit at a time |
| Drum 2 to 4 | tracks 6 to 8 | as drum 1 |

The tracks keep the Circuit's colours on the screen: synth 1 violet, synth 2 pale green, midi 1 blue, midi 2 pink,
drum 1 orange, drum 2 yellow, drum 3 purple and drum 4 aqua.

**From a Circuit Rhythm (a test, 0.4):** a Rhythm song's eight tracks play on tracks 1 to 8, each a sample drum track
like drum 1, with its own fader, mute and track button. The screen calls them TRK1 to TRK8. The SD version plays four
such tracks at once, so a song with more has silent ones there.

What is different:

- **Patterns** have up to 64 steps (the Circuit's have 32) and up to **four notes a step** (the Circuit's six). Of a
  bigger chord the converter keeps the lowest and highest notes, then the loudest.
- **Synth sounds** are rebuilt on MiniTraxFM's synths. They come close, but they are not the same: the converter's
  report says what each patch lost (its wavetables, its second LFO, most mod matrix routes, the macros).
- **Voices**: each synth track plays up to six notes at once, as on the Circuit, but the four synth tracks share
  sixteen voices. The four drum tracks share four sample voices, one each.
- **Samples**: the sample bank holds about 20 seconds at 22 kHz, against the Circuit's 196. The converter keeps
  only the samples the projects play, trims each to the longest it is ever heard, and leaves out the long ones (or
  keeps them while there is room, with `--fill`).
- **Projects**: MiniTraxFM holds a pack of up to eight, the Circuit sixty-four. You pick which when you convert. They share the
  samples, so songs that use the same ones leave more room. (The SD version takes three over USB, and more on the card.)
- **Songs**: a Circuit scene chain becomes a song. **PLAY** plays it from any page, and each part starts every
  track from its first step, as a Circuit scene does.

## Getting a pack on

**1. Convert it.** The converter runs on your computer, in MiniTraxFM's source folder, with Python 3:

```
./build.sh --host
python3 tools/ct2mtx/ct2mtx.py "My Pack.circuittrackspack"
```

It writes `My Pack.mtxpack` (up to eight projects and their samples) and `My Pack.txt`, a report of what was kept,
trimmed, replaced and left out. Options: `--projects 1,5,9` picks the pack's projects to convert,
`--max-len 2` keeps samples up to 2 seconds (the default is 1.5), `--fill` keeps longer ones too while the bank has
room, and `--no-alt` leaves a missing drum silent where it would otherwise get a stand-in from a small built-in set.

**2. Load it.** Any of these:

- **On the FM-1, from the browser.** Open the [backup page](https://guinanno1.github.io/fm1-minitrax/backup/) in Chrome or Edge with the FM-1
  connected by USB and stopped. Choose your MiniTrax Pack (an `.mtxpack` file; an older `.mtx` works too) and press **Load**. MiniTraxFM names each project on its
  screen and asks **Load these projects?**: press **SEL** to load or **HOME** to keep what's there.
  The samples follow, counted on the screen, in about 20 seconds. Then a project is open on Scenes: press **PLAY**. If
  something goes wrong, the screen says what, and whether to send it again.
- **In the emulator.** Open the [emulator](https://guinanno1.github.io/fm1-minitrax/emu/), switch it on and press **Load converted pack…**.
- **From a terminal**, in the source folder: `python3 base/tools/fm1_backup.py restore "My Pack.mtxpack"`, then
  `python3 tools/loom_samples.py restore "My Pack.mtxpack"`.

## Playing a converted song

MiniTraxFM opens the project you saved or loaded last. To open another, press **GLO**, then **SEL** twice
(PROJECTS is the top row), turn **SELECT** to the song and press **SEL**. A song that is playing stops when another
opens; **PLAY** starts the new one, and **HOME** goes back to Scenes.

- Press **PLAY**. A project with a song plays the song from its first part, from any page.
- **HOME** opens Scenes: the scenes on the white keys, the one playing bright green and its chain dark green, then the eight tracks with their
  patterns. Press a white key and that scene starts when the one playing ends. The black keys 1 to 8 mute the tracks.
- Press **HOME** again for Patterns: the eight tracks and their eight patterns. White keys 1 to 8 pick a pattern for
  the track **ALGORITHM** has picked.
- Press **HOME** once more for the Song page: the song's parts, each a scene played for a number of bars.
- Pressing a scene's key leaves the chain and stays on that scene. Hold the chain's first scene and press its last, or load the
  project again, to have the chain back.

## The tracks

**Synth tracks (1 to 4).** Each can take one of six synths: knit (subtractive, with supersaw unison), rayon
(two-operator FM), jacquard (wavetables), bellows (an organ), and cane and voile (physical models and voices from
Mutable Instruments Braids). A converted patch arrives on knit. Press **EDIT** and turn **PRESETS** to try the
factory sounds, or press **SEL** and pick ENGINE for another synth. A drum kit cannot go on a synth track.

**Drum tracks (5 to 8).** Each is a kit of up to eleven samples on the black keys. A converted track has its own
sample on key 1 and the samples its steps flip to on keys 2 to 11. Every key plays a sample, and the whole track is
one choke group, so a new hit cuts the one before, as on the Circuit. Press **EDIT** and press a black key to pick
the key the knobs edit: sample, pitch (24 semitones each way), start and reverse.

## Cheat sheet

### The words

- **Track** (T1 to T8): one sound and its patterns. After T8 come the aux tracks: COND (the conductor), THROW (the
  throws), FX I and FX II.
- **Pattern** (P1 to P8): a track's steps, up to 64 of them in four bars. Each track has eight patterns.
- **Step**: one cell of a pattern. It holds up to four notes (on a drum track, any of the eleven sounds), two
  tricks, a chance and parameter locks.
- **Trick**: something a step does as it plays, such as pulse, hold, multiply, flam or jump. There are fifteen,
  and a step can have two: hold it and press ARP.
- **Lock**: a knob value that a step sets as it plays.
- **Scene** (S1 to S32): which pattern each track plays, plus the mutes (a kit's individual sounds too) and the
  conductor's key.
- **Song**: a chain of scenes, each played for a number of bars.
- **Engine**: the way a track makes its sound. Tracks 1 to 4 take one of six synths (knit, rayon, jacquard,
  bellows, cane, voile); tracks 5 to 8 are sample kits.
- **Preset**: a sound to load. Each synth has its factory presets, and 16 are your own.
- **Player**: what the keys do on a track: arp, strum, hold or random.
- **Conductor**: an aux track that sets the key, scale and chords for the other tracks. It plays its own chords,
  or takes them from a track's notes.
- **Throw**: a momentary effect on the drums or the melodic tracks. Hold a key on FX's Throws page to play one.
- **Weave**: crossing one pattern with another as they play. They take turns by bars or steps, or one plays its
  rhythm with the other's notes. Set it up on the track's ARP pages, and play it on the WEAVE track.
- **Groove**: a feel for timing and velocity. Pick the type for the project, and set how much each track gets.
- **Pump**: everything but the drums ducks on each kick and swells back. Set it on Master out. A track's pump LFO
  does the same to just that track.

### How do I…

Count the white keys 1 to 16 from the left, and the black keys 1 to 11. "Hold **HOME** and press…" means keep
**HOME** down while you press the next thing.

| How do I… | Do this |
| --- | --- |
| pick a track | Turn **ALGORITHM** on any page. |
| write a beat | Press **SEQ**. On a drum track, black key 1 is the kick: press it, then white keys 1, 5, 9 and 13. Black key 2 is the snare. <!-- hint: press SEQ; black 1; white 1,5,9,13 --> |
| write a note | On Steps, hold **SEQ** and play the note. Let go and press a white key: the note goes on that step. <!-- hint: hold SEQ; white 3 --> |
| write a chord | On Steps, hold **SEQ** and hold the notes together. Let go and press a step. <!-- hint: hold SEQ; white 3,5,7 --> |
| pick a drum sound | On a drum track's Steps page or its **EDIT** pages, press its black key, or hold **SEQ** and press any key. <!-- hint: press SEQ; black 1 --> |
| see a step | On Steps, hold its white key. The knobs show its velocity, length, chance and pitch. <!-- hint: white 5 --> |
| make a note longer | Hold its step and press a later white key. A bar under the cells shows how far a note reaches. <!-- hint: white 1,5 --> |
| nudge a step | Hold its step and press **OCT−** or **OCT+**. <!-- hint: press OCT−, OCT+; white 5 --> |
| copy and paste | On Steps, press **SEL** and pick COPY PATTERN or COPY BAR. Where you want it, pick PASTE PATTERN or PASTE BAR (PASTE LOCKS ONLY pastes just the locks). For one step, hold it, press **SEL** and pick COPY STEP; then hold another step, press **SEL** and pick PASTE STEP. |
| make a pattern twice as long | On Steps, press **SEL** and pick DOUBLE PATTERN. The pattern plays itself twice, so you can vary the second half. |
| change a step's note | Hold its step and turn **KNOB 4**. This works on a drum step too: its hits play higher or lower. <!-- hint: turn KNOB 4; white 5 --> |
| put a second sound on a drum step | Hold the step and press the sound's black key. <!-- hint: black 2; white 5 --> |
| take one note off a step | Hold the step, press **SEL**, pick the note and press **SEL**. <!-- hint: press SEL; white 5 --> |
| change a step's chord | Hold the step and tap **SEQ**, then play the chord (you can let go of the step). Tap **SEQ** again when you're done. <!-- hint: press SEQ; white 5 --> |
| add a trick | Hold the step and press **ARP**. **KNOB 1** picks the first trick (pulse, hold, multiply, velocity, ramp up, ramp down, random, glide, bend, tonality, jump, skip lock, skip trick, skip trigger, flam) and **KNOB 2** sets its value. **KNOB 3** and **KNOB 4** do the same for the second trick. Turn a trick back to "-" to remove it. <!-- hint: press ARP; turn KNOB 1, KNOB 2; white 5 --> |
| set a skip's pattern | Keep turning its value past "random". The same cycles come round again, first as "not on the last pass", then as "only the first". |
| give a step a chance | Hold the step and turn **KNOB 3**. Past 99 %, the A:B cycles come next. <!-- hint: turn KNOB 3; white 5 --> |
| give one drum sound a chance or a trick | On a drum track, each sound on a step has its own chance and tricks. Hold the step, turn **PRESETS** to the sound (the header names it), then turn **KNOB 3** or press **ARP**. The step's other sounds keep theirs. <!-- hint: turn PRESETS, KNOB 3; white 5 --> |
| lock a knob on a step | Hold the step, press **EDIT**, **ENV**, **FX** or **LFO**, and turn a knob. To clear a lock, hold **SEL** and turn that knob. The step's **SEL** list also has CLEAR LOCKS. <!-- hint: press EDIT; turn KNOB 1; white 5 --> |
| clear a knob's automation | Hold **SEL** and turn the knob. This clears its motion and locks in the pattern (or, with steps held, only theirs). <!-- hint: hold SEL; turn KNOB 1 --> |
| see the next bar | Press **OCT+** on Steps. (While **SEQ** is held, **PRESETS** sets the track's sound, so you can try notes before you write them; the keys play at the octave **OCT** set on the sound pages.) <!-- hint: press OCT+ --> |
| move a whole pattern an octave | On Steps, hold **SEQ** and press **OCT−** or **OCT+**. Hold **HOME** and press **REC** to undo it. <!-- hint: hold SEQ; press OCT+ --> |
| transpose a pattern, or rotate it | On Steps, press **SEL** and pick SHIFT NOTES (semitones) or ROTATE (steps). Turn **ALGORITHM** for how far, such as +4 or L2, and press **SEL**. |
| play one bar of a long pattern, or jump about in it | Press **SEQ** and turn **SELECT** to the Bar page. Hold **SEQ** and press black key 1 to 4 to jump to that bar. Hold two of them to loop those bars, or tap one twice to loop that bar. <!-- hint: hold SEQ; black 1,2,3,4 --> |
| set the track scale | On Steps, turn **KNOB 3**. Or, on the Bar page of a synth track, press a black key: 1, 2, 3, 4, 5, 6, 8, 16 sixteenths a step, or black key 9 for half a sixteenth. <!-- hint: turn KNOB 3 --> |
| change the pattern | On Steps, turn **KNOB 1**. While it plays, the new pattern comes in at the next bar line. Until then, the knob reads NEXT 1>2 and the tag line says "next P2". |
| weave two patterns | On the track, press **ARP** and go to its last page, Weave. Press a black key for the track to weave in and a white key for its pattern; **KNOB 3** sets the rule. From then on, it plays woven. To bring it in by hand instead, set **KNOB 4** to "on WEAVE", then pick the WEAVE track with **ALGORITHM** and hold that track's white key. <!-- hint: press ARP; black 2; white 1; turn KNOB 3 --> |
| change the sound | Press **EDIT** and turn **PRESETS** to step through the engine's own sounds. A name like "BASS 3/11" tells you what the sound is for and where you are in the list. **SEL** changes the engine. |
| edit a drum sound | On a drum track, press **EDIT** and press the sound's black key. The knobs are the sample's: sample, pitch, start, reverse. Turn **SELECT** for random, pan and volume. Its **SEL** list has the play mode. <!-- hint: press EDIT; black 1 --> |
| shape one drum | On a drum track, press **ENV** and press the drum's black key to get its own attack, hold, decay and lag. Turn **SELECT** for its filter: **PRESETS** picks low-pass, high-pass or band-pass, and the knobs set cutoff, resonance, envelope and drive. <!-- hint: press ENV; black 1 --> |
| play a sample | On a drum track, press **EDIT**, press a black key and turn the sample knob. |
| load a pack's samples | Convert the pack and load it ([Getting a pack on](#getting-a-pack-on)): its samples come with it. |
| change the filter | Press **ENV** and turn **SELECT** to Filter. **PRESETS** changes the filter type. |
| give a sound some character | Press **FX** and turn **SELECT** to Insert 1, the seventh page. **PRESETS** changes the type (drive, fold, crush, ring, tilt, tape, sampler), and the knobs set its amount, tone and mix. |
| use the effects | Press **FX**: a knob a track, how much of it goes to the reverb. Turn **SELECT** for the drums, then for the delay. **PRESETS** steps through the Circuit Tracks' 8 reverbs or 16 delays. Keep turning to reach Reverb and Delay, with their own knobs. |
| play | Press **PLAY**: every track starts from step 1. On Steps or Bar, hold **SEQ** and press **PLAY** to start from the bar on screen. |
| record live | Hold **REC** and press **PLAY**. Recording starts from step 1 straight away (after the count-in, if you set one). With COUNT on "on note", nothing moves until you play: your first note lands on step 1. |
| record while playing | While it plays, hold **REC** and play: it records for as long as you hold **REC**. Hold **REC** and press **PLAY** to keep recording on. |
| record a knob's motion | While it plays, on a sound page, hold **REC** and turn the knob. The motion is recorded for as long as you hold **REC**. |
| set the click, count-in, quantize | While stopped, hold **REC** and turn the knobs: CLICK, COUNT, QUANT and MODE (overdub or replace). |
| record step by step | While stopped, on Steps, tap **REC**. The red cursor starts after the last note. Each key (or chord) you play is written there, and the cursor moves on. **OCT+** skips a step and **OCT−** goes back. Hold **REC** and press **OCT+** to clear a step and move on, or **OCT−** to go back and clear one. Tap **REC** again to finish. |
| undo | Hold **HOME** and press **REC**. Hold **HOME** and press **PLAY** to redo. |
| set the tempo | Press **HOME** and turn **KNOB 1**. Hold **HOME** while you turn it for tenths. On any page, you can also hold **HOME** and turn **SELECT**. |
| use a throw | Press **FX** and turn **SELECT** to Throws. Hold a key: the lower octave works on the drums and the upper octave on the melodic tracks. Hold **REC** while it plays to record throws into the THROW track. <!-- hint: press FX; turn SELECT; white 1-16 --> |
| make a new scene | Press **HOME** and press an empty white key. It becomes a copy of the scene that is playing. **OCT+** puts scenes 17 to 32 on the white keys. <!-- hint: press HOME; white 2 --> |
| switch scenes while playing | On Scenes, press the scene's white key, and it starts when the scene playing ends. Press it again to switch at once. To wait for the end of T1's pattern instead, set SCENES SWITCH in the **SEL** list to "pattern end". <!-- hint: press HOME; white 2 --> |
| mute a track | On Scenes or Mix, press its black key. On Mix, hold it to solo the track for as long as you hold it. <!-- hint: black 1 --> |
| mute one drum sound in a scene | On Scenes, hold the kit track's black key and press white keys 1 to 11. <!-- hint: black 1; white 1-11 --> |
| make the whole mix pump with the kick | Press **GLO**, turn **SELECT** to Master out and turn **KNOB 4** (pump). **SEL** picks what drives it and how fast it swells back. <!-- hint: press GLO; turn SELECT, KNOB 4 --> |
| solo a track | On Mix, hold its black key (hold several to solo them together). Let go and the mutes come back. Tap it twice and the solo stays when you let go (also on other pages); tap any track's black key on Mix to end it. <!-- hint: black 1 --> |
| sweep a few tracks together | Press **GLO** and turn **SELECT** to LFO, the shared LFO. The black keys pick the tracks, and **KNOB 4** picks what it moves. <!-- hint: press GLO; turn SELECT, KNOB 4; black 1,2,3 --> |
| play a progression | Turn **ALGORITHM** to COND and press **EDIT**. Play a chord, and every track that follows the conductor moves to it. To write it down, press **SEQ** and press a step to put the chord there. On the Bar page, set the scale to 4 so each step lasts a beat. <!-- hint: turn ALGORITHM; press EDIT; white 1,3,5 --> |
| let a track lead the chords | On COND, press **EDIT** and turn **SELECT** to Follow. Press the track's black key, and its notes set the chord for the others. A chord part or a bass line works well. Press the same key again to turn it off. <!-- hint: press EDIT; turn SELECT; black 3 --> |
| harmonize a track to the chords | Give the conductor some chords: play them on COND's keys, or let a track lead from its Follow page. Then go to the track you want to harmonize, press **SEL** and set FOLLOWS CONDUCTOR to harmony. Each of its notes snaps to the nearest note of the conductor's chord. With **ch. deg**, each note's place in the scale picks a chord note instead. <!-- hint: press EDIT; press SEL; turn ALGORITHM --> |
| get new sounds for the band | Press **HOME**, press **SEL** and pick RANDOMIZE PRESETS: T2 to T8 each get a random preset for their part. Press **SEL** for yes. |
| save | Hold **SAVE**, then press it again. Nothing is saved by itself. <!-- hint: hold SAVE --> |
| keep a sound | On a sound page, press **SEL** and pick SAVE AS PRESET. <!-- hint: press SEL --> |
| load a project | Press **GLO**, then **SEL** twice for PROJECTS. Turn **SELECT** to the project and press **SEL**. NEW PROJECT starts an empty project in a free slot, with its sounds picked at random (new ones, as RANDOMIZE PRESETS gives). <!-- hint: press GLO, SEL; turn SELECT --> |

### The buttons

| Control | What it does |
| --- | --- |
| **PLAY** | Starts and stops. Every track starts from step 1. To start from the bar on screen instead, hold **SEQ** on Steps or Bar and press **PLAY**. If you change a track's scale or length, it stays in time with the others. On the Song page, it plays the song from the selected slot. Hold **REC** and press **PLAY** to record live. |
| **REC** | While it plays, hold **REC** to record for as long as you hold it. On a sound page, the knobs you turn are recorded too. While stopped, tap it to start step recording. Hold it while stopped (or on Steps) to set up recording with the knobs: click, count-in, quantize and mode. |
| **SEL** | Opens a list of this page's settings and actions. Hold a step and press it to see the step's notes. When MiniTraxFM asks a question, **SEL** means yes. |
| **HOME** | Opens Scenes. Press it again for Patterns, then Song. Hold it as a shift key for buttons and knobs: undo and redo, fine tempo, and the scenes on **PRESETS**. When MiniTraxFM asks a question, **HOME** means no. |
| **SEQ** | Opens Steps; page 2 is Bar. Hold it on Steps and the keys play the track and set what a step writes (**PRESETS** sets the track's sound, and **OCT** moves the whole pattern an octave). Hold it on Bar and black keys 1 to 4 jump to a bar or loop bars. Hold it on Steps or Bar and press **PLAY** to start from the bar on screen. |
| **EDIT** | On a converted Synth 1 or 2, opens Macros 5-8, each time you press it: on most patches 5 is the filter's frequency and 6 its resonance. Turn **SELECT** left for Macros 1-4 and right for Voice. On other tracks, opens Engine. Page 2 is Play and page 3 is Play 2 (the octave). The knit and rayon engines have a page 4, Sub, with the engine's second set of knobs. A sample track in a loop mode has its Loop page second. On a drum track, page 2 holds the key's random, pan and volume, and page 3 its sends. On the conductor, the pages are its key, the routing and Follow. |
| **ENV** | Opens Envelope (on a drum track: lag, attack, random, length), then Filter, then the filter's envelope. |
| **FX** | Opens the sends, a knob a track: the synths' to the reverb, then the drums', the synths' to the delay, and the drums'. Next come Reverb and Delay, the two effects, and then the track's own two, Insert 1 and Insert 2. |
| **LFO** | Opens LFO. Page 2 has the type's fourth and fifth knobs. |
| **ARP** | Opens Players. With the arp, page 2 has its second set of knobs and page 3 is hold. |
| **GLO** | Opens the mixer (four pages). Turn **SELECT** for Master EQ, Master color, Master out, LFO (the shared LFO) and Setup. |
| **SAVE** | Held, it asks; pressed again, it saves. A tap saves nothing. |
| **OCT−** / **OCT+** | Move the keys an octave. On Steps, they show the bar before or after (with **SEQ** held, they move the pattern an octave), and with a step held, they nudge it. In step record, they move the cursor. On Scenes and Song, they put scenes 1 to 16 or 17 to 32 on the white keys. |
| **SELECT** | Turns to a button's next page. In a list, it moves up and down. |
| **ALGORITHM** | Picks the track. In a list, it changes the row's value. |
| **PRESETS** | Steps to the next item of whatever the page shows: a preset, a drum key, an effect, a pattern, a drum sound, a scene. |
| **KNOB 1–4** | Set the four values at the bottom of the screen. |

Hold any button for a second, and a card explains it. The two lines at the bottom of the screen always say
what each control does on the page you're on.


## Getting around

### The screen

From top to bottom, the screen has five parts.

<img src="img/screen-beat.png" width="240" alt="The Steps page stopped: the header with the page and tempo, the line of what a step press writes and the bars, the 16 cells, the tag line, the knob strip and the two hint lines" title="The Steps page">

- **The header** shows the page's button and name, then the tempo with the battery beside it. The battery turns
  red when it is low, and it shows a bolt while a computer powers the FM-1. A red dot appears while you record,
  and "unsaved" appears when the project has changes you haven't saved. On a track's pages, the track's pill comes
  first. A small meter before it shows what the track is playing right now, so you can tell its notes from the
  other tracks'. Messages and questions cover the header for a moment.
- **The middle** is the page itself.
- **The tag line** tells you where you are. It names the track and its engine, the pattern and the scene, such as
  "T3 knit › P2 › S1". The dots on the right show which of the button's pages you're on.
- **The knob strip** shows the names and values of the four knobs, each with a bar in the track's color. The
  knob you just turned shows in the text color.
- **The two bottom lines** tell you what the encoders and the keys do here.

The screen comes in three themes. Pick one with Setup's THEME knob. **tape deck** is warm brown-black with cream
text, **blueprint** is deep blue with white lines, and **b/w** is black with white text and red. A new FM-1 starts
in b/w.

Each instrument track has its own color in every theme. In b/w, T1 is pink, T2 teal, T3 yellow, T4 blue, T5
orange, T6 green, T7 violet and T8 tan. In tape deck, T1 is mustard, T2 rust, T3 olive, T4 teal, T5 blue, T6 plum,
T7 tan and T8 sage. Steps with notes show in the track's color, dimmed. Whatever is sounding right now shows in the
track's color at full brightness, such as the step playing, the scene playing or a meter. On Scenes and Mix,
every track keeps its color, so you can tell them apart at a glance. Cream (or white) outlines show what you are
touching: the held step, the cursor, the knob you turned. Red is used only for recording and for locks.

### Messages

Short messages cover the header for a moment. An **i** is news, and a **✓** means something is done. An arrow
means an undo or a redo. A **?** on red is a question, waiting for you to press **SEL** or **HOME**. A **!** means
MiniTraxFM couldn't do something, and the message tells you why.

<img src="img/screen-card.png" width="240" alt="SEQ held alone for a second: a card explaining the Steps page; let go and nothing changes" title="A help card">

### The tracks

Turn **ALGORITHM** to pick a track. After T1 to T8 come COND (the conductor), THROW (the throws) and WEAVE. On Mix,
**ALGORITHM** steps through the mixer strips instead: T1 to T8, then the effect returns FX I and FX II. On the
Engine, Play, Envelope, Filter, LFO and Players pages, the keys play the track you picked. On a drum track, the
black keys are the eleven drum keys, and the white keys play them too. On FX I and FX II, the keys play the
instrument track you picked last, so you can hear the effect.

### The lights

**PLAY** is green while it plays and red while you record. **REC** lights while you record or while recording is
armed. **SAVE** lights when there is something to save, and the current page's button is lit. On Steps, the steps
with notes glow and the step playing is bright. On Scenes, the scenes in use glow and the one playing is bright.
On Scenes and Mix, a track's black key is lit while the track plays. It is bright for the selected track and dark
while the track is muted. Turn Setup's LIGHTS on to make the other buttons glow too.


## Steps

Press **SEQ**. The main band shows one bar of the pattern as 16 cells, and the 16 white keys are those cells. The
top line shows what a key press writes. On a drum track, that's the sound shown. On a synth track, it's the
remembered notes, which are the last keys you held together on a play page. On the THROW track, it's the last
effect you played. The four squares on the right are the bars. Press **OCT−** or **OCT+** to see the previous or
next bar.

<img src="img/screen-step-held.png" width="240" alt="Step 13 held on T1: its velocity, length, chance and pitch on the knobs; the footer offers its length, its sounds, the nudge and the lock pages" title="A step held">

- **Hold SEQ and play keys** to choose what a step writes. The keys play the track, and the keys you hold
  together become the remembered notes, so you can write a chord. On a drum track, the key you play becomes the
  sound shown. While **SEQ** is down, **OCT−** and **OCT+** shift the keys' octave. On a synth track, **PRESETS**
  steps through the track's sounds, so you can try the notes before you write them. Letting go of **SEQ** changes
  nothing else.
- **Tap a white key** to put the remembered notes on that step, or to clear the step.
- **Hold a white key** to see the step. If you hold it longer than a tap, the step stays as it is. **KNOB 1** sets
  its velocity, and **KNOB 2** sets its length in steps. **KNOB 3** sets its chance. It goes from always, through
  a percentage, to the A:B cycles, which play on the A-th of every B times round. On a drum track, each sound on a
  step has its own velocity, chance and tricks, and the knobs show those of the sound named in the header. Pick
  the sound with its black key before you hold the step, or turn **PRESETS** while you hold it to go through the
  step's sounds. **KNOB 4** sets the step's pitch. On a synth track, its notes move by semitones, and a chord moves
  all together. On a drum track, the step's hits play up to 24 semitones from their key's pitch. This is the
  step's own note, separate from the key's pitch knob and its locks. **OCT−** and **OCT+** nudge the step earlier
  or later.
- **Hold a step and tap a later white key** to stretch its note to that step. The length is set when you let go
  of that key. Turn **KNOB 2** to take it further, up to the pattern's whole length. It moves in quarter steps up
  to 16 steps, then in whole steps. A note held past the end of the pattern wraps around to the start. The bar
  under the cells shows how far the note reaches. An arrow marks where it carries on into another bar or comes in
  from one.
- **Hold several steps** to edit them all at once. Hold one, then press the others. Turn a knob, press a black
  key, or open a lock page or the tricks, and every held step changes. Each knob moves each step from its own
  value, and the knob strip shows the first step's. If you hold two steps and let go without editing anything,
  you stretch the note as above, so to edit a pair, turn a knob before you let go. A step earlier than the first,
  or a third step, is always added to the steps held.
- **Hold a step and press a black key** on a drum track to put that sound on the step, or take it off. With
  several steps held, it goes on all of them or off all of them.
- **Hold a step and press SEL** for a list of its notes. Pick one and press **SEL** to remove it. The list also
  has COPY STEP. Then hold another step (or several), and its list has PASTE STEP and PASTE LOCKS ONLY. PASTE STEP
  pastes the notes and locks. PASTE LOCKS ONLY pastes just the locks onto the notes already there.
- **Hold a step and press ARP** for its tricks (below).
- **Hold a step and tap SEQ** to play its chord in on a melodic track. The screen shows the keys with the step's
  notes lit. The keys you play together become the step's notes and replace what it held. Its length, tricks and
  locks stay. You can let go of the step, and it stays in this mode until you tap **SEQ** again. Meanwhile,
  **OCT−** and **OCT+** move the keys' octave.

### Tricks

Hold a step and press **ARP**. The knob strip shows the step's two tricks. **KNOB 1** picks the first trick and
**KNOB 2** sets its value, and **KNOB 3** and **KNOB 4** do the same for the second. Turn a trick back to "-" to
remove it. If you hold several steps, each turn changes them all the same way. Let go of the steps when you are
done.

On a drum track, each sound on the step has its own tricks, as it has its own chance. The knobs show the tricks
of the sound on screen. If you flam the snare, the kick on the same step still hits once, and you can multiply the hat in
fours while the snare flams. On an empty drum step, the tricks belong to the step itself (a jump works there), and
a sound you add later plays them. When you take a sound off a step, it loses its own velocity, chance and tricks
there. If you put it back or record it again, it starts plain.

| # | Trick | Values: 1 to 9, then random |
| --- | --- | --- |
| 1 | pulse: plays the step again on the next steps | 1 to 9 times |
| 2 | hold: keeps the note going over the next steps | 1 to 9 steps |
| 3 | multiply: retriggers the step | 1 to 9 hits |
| 4 | velocity | 4, 8, 16, 32, 64, 100, 112, 127, 0 |
| 5 | ramp up: the note climbs the scale each time round | 2 to 6 steps over one octave, then over three |
| 6 | ramp down | the same |
| 7 | random: a different note of the scale each time round | the same |
| 8 | glide: slides into the note | 10 % to 80 %, then off |
| 9 | bend | down-up, up-down, bumps, springs, fades, random 1 and 2 |
| 10 | tonality: how the step follows the conductor | ignore, transpose only, octave up, fifth up, third up, chromatic up, chromatic down, quantize 33 %, 66 %, 100 % |
| 11 | jump: moves the playhead | to step 1, 5, 9, 13, forward, back, either, stay, align |
| 12 | skip lock: the locks play every Nth time round | a cycle of 1 to 9 |
| 13 | skip trick: the other trick plays every Nth time round | a cycle of 1 to 9 |
| 14 | skip trigger: the step plays every Nth time round | a cycle of 1 to 9 |
| 15 | flam: a soft grace hit, then the step's own a moment later | 1 to 9 32nds of a step apart |

A step whose tonality is **ignore** follows nothing. Its notes stay as they are, whatever the conductor's chord,
and harmony leaves them alone too. For the three skips, the value carries on past random. The same cycles come
round again, first playing every time but the last, then playing only the first time. A new trick starts at its
default: pulse and hold 4, multiply 2, velocity 64, the ramps and random 4, glide 40 %, bend down-up, tonality
fifth up, jump forward, the skips a cycle of 2, and flam 4 32nds.

Pulse and hold keep time. The playhead keeps moving, the steps they cover give way to them, and the track carries
on where it would have been. On a drum track, only the sound with the trick gives way. The other sounds play
their steps as written, so a pulsed kick does not stop the hats.

On a drum track, a sound's chance and skip trigger decide whether that sound plays. The other sounds on the step
play by their own. A few tricks move the whole track, so on a drum track they happen when their sound plays. A
jump moves the playhead, a bend bends the whole kit, and a skip lock skips the step's locks. Ramp up, ramp down,
random, glide and tonality change notes, so they do nothing on a drum track. In a project saved before each sound
had its own, a drum step's chance and tricks stay shared by all its sounds until you give one of them its own.

A step's chance and its skip trigger decide whether the step happens at all. When it doesn't, its tricks don't
happen either, and that includes a jump. A jump with a 25 % chance jumps about one time in four. A jump back, or
stay, starts the pattern round again, so the A:B cycles, the skips and the ramps keep counting inside the loop it
makes.

A cell shows its note, two notes one above the other, or the first note and how many more there are ("+2"). A
chord shows its name with its bass note underneath. If the name is too long for the cell, it is shortened: CM7
for maj7, C+ for aug, Co for dim, and Cs2 and Cs4 for the sus chords. If it is still too long (C#M7, Ebm7), the root
goes above its quality. An effect on the throw track shows three letters (PAN) above its group (drm or mel). On a
drum track, every sound on the step has a tick, and the tick of the sound shown is bright, so you can see the
whole beat while you edit one sound. A bar along the bottom of the cells shows how far a long note reaches, and an
arrow at its end means the note carries on. The tricks' letters sit at the bottom right. A percent sign marks a
chance, and a red dot marks locks. On a drum step, the percent sign means one of its sounds has a chance. The
letters show the tricks of the sound on screen, or of another sound when that one has none.

### Locks

Hold a step and press **EDIT**, **ENV**, **FX** or **LFO**. The knob strip becomes that module's four knobs for
the held step. Turn **SELECT** for the module's other pages. **ENV** has the envelope, the filter and the filter
envelope, and **FX** has the character and the sends. A knob shows "–" when the step has no lock on it, and locked
values show in red. Turn a knob to lock its value on the step, and let go of the step to go back. A lock lasts
until the next step that plays without one, and that step plays the knob's own value again.

To clear locks, hold **SEL** and turn a knob. This clears that knob's locks on the held steps. With no step held,
it clears the knob's motion and locks in the whole pattern. The held step's **SEL** list has CLEAR LOCKS, which
clears all of its locks (a drum step keeps its pitch). While you record, any knob you turn writes locks on the
steps as they play. Use the Bar page's SHAPE knob to turn a track's locks into a line, where each lock holds until
the next one and moves toward it.

<img src="img/screen-lock.png" width="240" alt="Step 1 held with ENV&#x27;s filter page: the cutoff locked at 481 Hz in red; the other knobs show a dash, unlocked" title="A lock">

### The Steps knobs and the Bar page

With no step held, **KNOB 1** picks the pattern (P1 to P8) and **KNOB 2** sets the length in steps. **KNOB 3** sets
the track scale, which is how many sixteenths a step takes, from 1/2 to 16. **KNOB 4** sets the track's groove
amount.

<img src="img/screen-list.png" width="240" alt="SEL on Steps: the pattern's actions (copy to empty, copy, clear, rotate, shift notes, double), then the bar's (copy, clear, duplicate)" title="The Steps list">

Turn **SELECT** for the Bar page. Its knobs set the quantize for live recording, the note length of new steps (as
a percentage of a step), the groove amount and the shape. The keys write steps just as on Steps. Hold a step for
its knobs, tricks and locks, and on a kit, use the black keys to pick and place its sounds. The box of the bar the
keys write to is outlined, and **OCT-** and **OCT+** move it. On a synth track, the black keys set the track scale.
Black keys 1 to 8 give 1, 2, 3, 4, 5, 6, 8 and 16 sixteenths a step, and black key 9 gives half a sixteenth.

Press **SEL** on either page for the actions. The pattern's actions come first, then the bar's, then the two pages'
knobs. A row with a ▸ is a choice. Turn **ALGORITHM** to pick it, and press **SEL** to do it.

- **COPY TO EMPTY** copies the pattern into the track's first empty pattern, with its locks, motion and loop. The
  row shows which pattern that is, such as P3. The track switches to the copy in the scene playing, and while it
  plays, the copy comes in at the next bar. Use this to make a variation. On **HOME**, press an empty scene key, and
  the new scene plays the same patterns. Then use COPY TO EMPTY on the tracks you want to change. The scene you
  started from keeps the original. Undo puts the scene back on the original.
- **COPY PATTERN** copies the pattern, and **PASTE** (pattern, or locks only) pastes it where you want it. The copy
  is read when you paste, and a kit's steps paste only onto a kit.
- **CLEAR** clears the notes, the locks, or both.
- **ROTATE** moves every step, with its notes and locks, along the pattern. Turn **ALGORITHM** to set how far, from
  L16 (16 steps to the left) to R16, and press **SEL** to do it. **SHIFT NOTES** moves every note up or down, from
  -24 to +24 semitones. It isn't there on a kit or THROW. Both keep the amount you set, and the list reopens on
  the row you used, so to do it again, press **SEL** twice.
- **DOUBLE PATTERN** makes the pattern twice as long, and it plays itself twice, locks included. A 16-step pattern
  becomes 32, so you can vary its second half.
- For the bar shown, there are **COPY BAR**, **PASTE** (the bar, or locks only), **CLEAR BAR**, which clears its
  notes and locks, and **DUPLICATE BAR**, which copies it into the next bar.

Every list opens on the row you used last, until you switch the FM-1 off.

On the Bar page, hold **SEQ** and press black keys 1 to 4, which stand for the pattern's bars. Press one key to
jump to that bar at the next bar line and play on from there. This releases any loop you had. Hold two keys to
loop that range of bars, or tap one key twice to loop that bar. The loop is saved with the pattern, for each track
and each pattern. Only the loop plays, so a bar you are editing comes round straight away. A bar under the boxes
marks the loop, and a small bracket marks a jump waiting for its bar line. While stopped, the keys set the loop immediately. On the
other pages, holding SEQ still picks the notes a step writes.

### Weave

A weave crosses what a track plays with another pattern, live, while the song plays. Nothing is written. Set up a
weave on a track, and from then on that track plays woven. The other track plays as it was. Or keep the weave for
the WEAVE track and bring it in by hand.

**Set it up.** On a track, press **ARP** and turn **SELECT** to the last page, Weave. Press a black key to choose
the track to weave in. Keys 1 to 8 are the tracks, 9 is COND and 10 is THROW, and pressing the same key again sets
none. Then press a white key, 1 to 8, to choose its pattern. **KNOB 1** (FROM: the track), **KNOB 2** (PATTERN: its
pattern) and **KNOB 3** (RULE) set the same things. The page spells it out in words ("T1 P1 woven into T2 P1", "by
rhythm: T2 P1's rhythm, T1 P1's pitch"). Only the track you set it up on changes: T2 plays woven, and T1 plays as it
was. It draws a bar three ways: the track's own steps, the other pattern's
steps, and what plays, with each step in the color of the pattern it comes from. If a pattern is longer than a
bar, use **OCT+** and **OCT−** to go through its bars ("bar 2 of 4"). The last line tells you whether the weave
plays (on), or which WEAVE track key brings it in. The rules:

| Rule | What the track plays |
| --- | --- |
| bars | its own bars and the other pattern's in turn: its bar, the other's bar ... |
| steps | its own steps and the other's in turn |
| rhythm | its own rhythm, playing the other pattern's pitches in order, round and round |
| pitch | the other pattern's rhythm, playing this track's pitches |

Each pattern loops at its own length, and the turns count from the start, so a one-bar pattern woven by bars
plays its own bar, then the other's. A track can weave with any track. On a melodic track, a drum track's sounds
become notes on a ladder from C3: the kick is C3, the snare Eb3, the hat F3 and so on. A melody's notes become a
kit's sounds. The throw track weaves only with throws. The conductor weaves too, one progression with another.

**When it plays.** **KNOB 4** on the Weave page (PLAYS) sets when the weave plays. With **always**, the
default, it plays as soon as it is set up. With **on WEAVE**, it plays only while the WEAVE track's key for that
track is on, whether it's held, latched, or on its steps.

**Play it.** For a weave set to PLAYS on WEAVE, turn **ALGORITHM** to WEAVE. White keys 1 to 10 are T1 to T8, COND
and THROW. Hold one, and that track weaves for as long as you hold it. The key lights, and so does its box on the
screen. Use **KNOB 1** (latch) to make one tap start a weave and the next tap stop it. Hold **REC** while it
plays, and the weaves you play are written onto the WEAVE track. Each one starts at the step where it began and
lasts as long as it lasted. The song then plays them back.

**The WEAVE track's steps.** On **SEQ**, its steps show the tracks they weave and, underneath, for how long. Tap a
step to put the tracks you last wove on it, and tap it again to clear it. Hold a step and press black keys 1 to 10
to choose its tracks, and press a later white key to set its end. **KNOB 1** picks its pattern, and each scene
keeps its own. **KNOB 2** sets its length, from 16 to 64 sixteenths, or the step's length with a step held.
**SEL** clears the pattern.

**Keep it.** The **SEL** list on the Weave page has KEEP AS PATTERN. It writes the weave into the track's first
empty pattern, so you can edit it like any other. To make variations, weave a pattern with a shifted copy of
itself: copy it, use ROTATE FORWARD, then weave it by steps. To make a riff, weave a drum pattern's rhythm with a
melody's notes.

<img src="img/screen-weave.png" width="240" alt="ARP's Weave page on T2: T2 weaves with T1, by rhythm: T2 P1's rhythm, T1 P1's pitch; rows for T2 P1's steps, T1 P1's, and what plays; on, it plays woven" title="A weave set up"> <img src="img/screen-woven.png" width="240" alt="The WEAVE track's page: ten boxes, T1 to T8, COND and THROW; T2's lit while its key is held, its weave T1 P1, rhythm" title="Weaving">


## Recording

- To record live, hold **REC** and press **PLAY**. Every track starts from step 1, and recording starts at once,
  after the count-in if you set one. The keys write steps as you play, quantized by QUANT, and a chord lands
  together on one step. Press **PLAY** to stop. With COUNT on "on note", the header shows "Play a note" and nothing
  moves until you play. That note lands on step 1, and everything runs from there.
- To record while it plays, hold **REC** and play. It records only while you hold **REC**. To keep recording on,
  hold **REC** and press **PLAY**. Press **REC** again to turn it off.
- While you record, any knob you turn on a sound page (Engine, Envelope, Filter, Character, Sends, LFO ...) writes
  its motion onto the steps as locks as they play. To punch it in, hold **REC** while it plays and turn the knob.
  It records while you hold **REC**, and the keys record too.
- To record chords on the conductor, turn **ALGORITHM** to COND and record the same way. Each chord lands on the
  nearest step and replaces the chord that was there. On the Bar page, set the conductor's scale to 4, so that a
  step is a beat.
- To change the record settings, hold **REC** while stopped (or on Steps and Bar) and turn the knobs. CLICK is off,
  while recording, or on. COUNT is a count-in of off, 1 or 2 bars, or "on note", which waits for your first note.
  QUANT sets how far notes are pulled onto the steps. MODE is overdub, which adds to the pattern, or replace,
  which clears the steps the playhead passes as you record over them. Holding **REC** to turn them changes nothing
  else.
- To record step by step, tap **REC** while stopped. On Steps, the keys become a keyboard, and a red cursor marks
  the step they write, starting after the pattern's last note. Play a key, or several keys together, to write the
  step, and the cursor moves on when you let go. **OCT+** skips a step and **OCT−** goes back one, leaving them as
  they are. To clear steps, hold **REC** and press **OCT+** to clear the step and move on (a rest), or **OCT−** to go
  back and clear the step before, like backspace. On a drum track, the sound is added to the step. A MIDI keyboard (USB, Bluetooth or the jack) writes steps the same way
  when it plays the track on the screen, on the track's own channel or on 12 to 16. Notes held together make a
  chord, and the first note's velocity becomes the step's. The notes you hold on it are also what a step tap
  writes next, with no need to hold **SEQ**, and in chord mode they write the held step. Tap **REC** again to
  stop. Step recording works on the sound pages too,
  with a strip of the bar along the bottom of the screen.
- Throws you hold while you record are written into the THROW track's pattern.

<img src="img/screen-step-record.png" width="240" alt="REC tapped on Steps: the red cursor waits on the step after the last note" title="Step record armed">

Hold **HOME** and press **REC** to undo the last change, and hold **HOME** and press **PLAY** to redo it. There is
one level of undo, and it covers whatever changed last. That can be a pattern with its locks (including CLEAR
LOCKS), a track's sound (or T2 to T8 after RANDOMIZE PRESETS), the master, or the song, scenes and weaves.


## Sounds

Press **EDIT**. The Engine page shows the track's engine and a picture of it. The picture moves as you turn the
knobs, and while the track plays it follows their motion and locks too. Below it are the four knobs, with values
from 00 to 99. Turn **PRESETS** to step to the engine's next sound. You get its factory presets first, then any
user presets you saved from it. The message tells you what the sound is for and where you are in the list, for
example "PAD 3/11". The roles are bass, lead, keys, pluck, bell, stab, brass, strings, pad, voice, chord, fx, drum
and loop, and a user preset shows "PRESET". Each engine's presets start from its plain sound and run through basses,
leads, keys, plucks and bells to pads. Most are dry. Pads, strings, voices and bells send to the reverb, and some
plucks and leads send to the delay. Press **SEL** for the list:

- PRESET picks a preset by name. ENGINE changes the engine and loads its first sound.
- SCRAMBLE gives you a random sound.
- The list also has SAVE AS PRESET and RESET SOUND.
- Use COPY SOUND, then PASTE SOUND on another track, to put the same sound there, just as loading a preset would.
  The track keeps its own level, pan, player and MIDI OUT. A synth's sound pastes onto a synth track, and a kit onto
  a kit track. Undo takes it back.
- FOLLOWS CONDUCTOR sets whether the track follows the conductor, and how: no, diatonic, transpose, harmony or
  ch. deg. [Following the conductor](#following-the-conductor) shows what each one does to the same notes.

### Following the conductor

The conductor holds a key, a scale and a chord. When a track follows it, the track's notes move to match. Set how
they move with FOLLOWS CONDUCTOR on the track's **SEL** list. In these examples the conductor is in C major and plays
a D minor chord (D F A), and the track plays C E G. The keyboard in each row shows the notes you hear.

| Mode | What it does | C E G sounds as |
| --- | --- | --- |
| no | The track plays its own notes. | C E G <!-- roll: 0,4,7 --> |
| diatonic | Moves each note by the chord's degree (here 1), counted in steps of the scale. The notes stay in the scale. | D F A <!-- roll: 2,5,9 --> |
| transpose | Moves each note by the same number of semitones (here 2), whatever the scale. | D F♯ A <!-- roll: 2,6,9 --> |
| harmony | Moves each note to the nearest note in the chord. If two are equally near, it goes down. | D F F <!-- roll: 2,5,5 --> |
| ch. deg | The note's place in the scale picks a note of the chord. The 1st degree gets the chord's 1st note, the 2nd gets its 2nd, and so on round the chord. You hear it in the octave nearest the note. | D A F <!-- roll: 2,9,5 --> |

You can hear the difference between the modes best with a note that is not in the scale. Take C♯ in C major, with
the same chord:

| Mode | What it does with C♯ | C♯ sounds as |
| --- | --- | --- |
| diatonic | Moves down to C (when it's halfway, it goes down), then up one step of the scale. | D <!-- roll: 2 --> |
| transpose | Simply moves it up two semitones, so it can land outside the scale. | D♯ <!-- roll: 3 --> |
| harmony | Moves it to the nearest note in the chord. | D <!-- roll: 2 --> |
| ch. deg | Moves it to C, the 1st degree, so it gets the chord's 1st note. | D <!-- roll: 2 --> |

Harmony and ch. deg need a chord. Until the conductor has played one, they behave like diatonic. A step whose
tonality is **ignore** follows nothing.

<img src="img/screen-engine.png" width="240" alt="The Engine page on T2: the engine, its picture, the preset name, and its four knobs from 00 to 99" title="The Engine page"> <img src="img/screen-play.png" width="240" alt="Play: voice mode, portamento, bend range and volume" title="The Play page">

| Engine | Knobs | Presets |
| --- | --- | --- |
| knit | wave, detune, voices, width | 11 |
| rayon | bright, ratio, edge, tine | 10 |
| jacquard | table, scan, bend, ripple | 11 |
| bellows | stops, pedal, rotor, rate | 9 |
| cane | model, timbre, color, damp | 8 |
| voile | model, timbre, color, breath | 7 |
| kit | the sample knobs of the key shown: sample, pitch, start, reverse | |

Knit and rayon have a second set of knobs. To reach them, press **EDIT** and turn **SELECT** to the Sub page.

### Knit

<img src="img/screen-engine-knit.png" width="240" alt="Engine on T3 knit, the ribbon preset: two square waves of the unison drawn; knobs wave 50, detune 20, voices 2, width 63" title="Knit">

Knit is the everyday subtractive voice. Use it for basses, brass, strings, stabs and pads. **wave** sweeps from a
saw through a square to a narrow pulse. Put an LFO on it for PWM. **voices** stacks one to seven copies of that wave
in unison. **detune** spreads their pitches, finely at first and widely toward the end, and **width** spreads them
across the stereo field. With a single voice, **detune** gives a slow drift of the pitch instead.

On the Sub page, **osc 2** adds one more copy of the wave, up to 24 semitones above or below the note. **level**
sets how loud it is, and 0 turns it off. **sub** adds a sine an octave down, and **noise** adds noise. **detune**
also tunes osc 2 up to 20 cents above its interval, however many voices you have. For the classic sound of two
oscillators beating, set osc 2 to 0 semitones and add a little detune. To tune osc 2 finely, hold **HOME** and turn
**KNOB 1** ("osc 2 fine"). This goes 50 cents either way and tunes osc 2 alone, without the drift or spread that
detune brings.

A wide unison costs more than an ordinary voice, so knit plays at most six voices, or five when its unison is set
to seven. A new note beyond that takes over the oldest one.

### Rayon

<img src="img/screen-engine-rayon.png" width="240" alt="Engine on T3 rayon, the glass bell preset: the carrier's circle with the modulator turning on it; knobs bright 47, ratio 3.5:1, edge 00, tine 23" title="Rayon">

Rayon is two-operator FM in the DX style. Use it for e-pianos, bells, mallets and basses. **bright** sets how much
the modulator moves the carrier, and a soft note gets less. **ratio** sets the modulator's pitch relative to the
note. The left half of the knob gives a detuned 1:1 for slow beating. The right half gives ratios from 0.5:1 to 8:1,
including the inharmonic ones that make bells. **edge** feeds the modulator back into itself, which turns it from a
sine toward a saw. **tine** adds a high partial that you hear as the note is struck and that dies away within a
quarter of a second. The harder you play, the louder it is. This is an e-piano's bark.

On the Sub page, **fall** sets how fast the brightness falls from the start of the note, and 0 holds it. **floor**
sets how much brightness is left, and **keyscale** makes high notes less bright.

### Jacquard and bellows

<img src="img/screen-engine-jacquard.png" width="240" alt="Engine on T3 jacquard, the spiral pad preset: the wave drawn; knobs table spiral, scan 39, bend 08, ripple 16" title="Jacquard"> <img src="img/screen-engine-bellows.png" width="240" alt="Engine on T3 bellows, the gospel preset: six drawbars, the 8-foot one lit, and the rotor; knobs stops 4, pedal 3, rotor 6, rate 7" title="Bellows">

**Jacquard** plays wavetables. **table** picks one of nine: shapes, nasal, grit, vocal, spiral, fold, octaves,
glass and chirp. **scan** moves through the table's frames, and **bend** bends the shape of the wave. **ripple**
wobbles the wave with a second oscillator, slowly at first and then as fast as the note itself.

**Bellows** is the organ, with six drawbars. Its four knobs go from 1 to 8. **stops** picks the registration:
transistor, combo, jazz, gospel, rock, theater, pipe or church. **pedal** adds the low 16' bar, and 1 leaves it out.
**rotor** sets how deeply the rotating speaker swirls, with none at 1, and **rate** sets how fast it turns.

### Cane and voile

These two engines come from Mutable Instruments' Braids, Émilie Gillet's macro oscillator. Each one is a family of
Braids models, and **model** picks one. **timbre** and **color** are Braids' own two knobs, and what they do depends
on the model. The fourth knob is MiniTraxFM's own.

**Cane** plays the physical models. These are instruments built from their parts, such as a string, a tube or a bell.

<img src="img/screen-engine-cane.png" width="240" alt="Engine on T3 cane, the koto preset: the string drawn between its two ends; knobs model pluck, timbre 55, color 23, damp 43" title="Cane">

| Model | timbre | color |
| --- | --- | --- |
| pluck | how long the string rings | how wide the pluck is, from hollow to full |
| bow | how hard the bow presses | where it crosses the string |
| reed | how steady the breath is (less noise) | the tone of the body |
| flute | how breathy it is; high is clean | how hard it is blown |
| bell | how long it rings; at the top it never stops | how far apart the partials are pulled |
| drum | how long it rings | from tone to rattle |

**damp** darkens the sound. The pluck gets softer, the bridge or bore duller, and on the bell and the drum the
upper partials die first. The pluck and the strikes play once on each note. The bow and the breath start again on
each note, and when you play legato they carry on while the pitch moves. Cane plays at most four voices at once,
because each voice keeps its own strings and tubes in memory. A new note beyond that takes over the oldest one. If a
note is too low for the bow or the flute, you hear it an octave up.

**Voile** plays the voices.

<img src="img/screen-engine-voile.png" width="240" alt="Engine on T3 voile, the ooh choir preset: the voice's formants drawn as peaks; knobs model choir, timbre 78, color 23, breath 23" title="Voile">

| Model | timbre | color |
| --- | --- | --- |
| vosim | the first formant | the second formant |
| vowel | the vowel, through nine of them | shifts the formants |
| choir | the vowel: a, e, i, o, u | the singer, from bass to soprano |
| whisper | how sharp the two peaks are | how far the second peak is from the note |

**breath** is the noise in the voice. On vosim and choir, it is the air passing through. On vowel, it is the
consonant at the start of each note, from none to long. On whisper, it sets the balance of noise against a buzz.
Turn it all the way up for a pure whisper.

Most of these models cost about as much as any other voice, or less. Cane's bell, with its eleven partials, costs
about a third more.


### Kit

A drum track has eleven keys, and you play them on the black keys. In MiniTraxFM every key plays a sample from the
sample bank. To pick the key the knobs edit, press a black key or turn **PRESETS**. The Engine page's four knobs
are the sample's: sample (which one in the bank), pitch (24 semitones each way), start, and reverse.

A converted drum track puts its own sample on key 1 and the samples its steps flip to on keys 2 to 11. All eleven
keys share choke group 1, so the track plays one hit at a time, as the Circuit's drum tracks do. The Key page's
**SEL** list can set a key to one-shot, gated or loop instead.

On every sound page of a drum track, a black key picks the key the knobs edit. On **EDIT**'s pages, the white keys
then put that key on the bar's steps, just as on Steps. Tap to add it and tap again to take it off, and the keys
light where it plays. That way you can shape a sound and write it without leaving the page. To lock a knob on a
step, hold its white key and turn the knob. The key goes on the step if it was not there. To clear the lock, hold
**SEL** and turn the knob. Hold **EDIT**, or record, and the white keys play the kit as before.
Turn **SELECT** for the Key page.
It has the model, random (a variation on every hit), pan, and volume in dB. Its **SEL** list sets the play mode:
one-shot, gated, loop, or choke group 1 to 3. When you change a key's model, the new model starts from its own knob
settings. COPY DRUM copies the drum on the key shown, and PASTE DRUM puts it on another key, in this kit or another.
It copies the model, knobs, envelope, filter and sends. This is a quick way to start two snares tuned apart. On
**ENV**, the list has the key's filter type (KEY FILTER) and the kit's bus filter (KIT FILTER, on or off) on all
four pages.

**Kits.** On a kit track, **EDIT**'s **SEL** list has **KIT** and **SAVE KIT**. Use KIT to load a whole kit onto the
track: its eleven keys with all their settings, plus the kit's envelope, filter, LFO and character. The track's
level, pan, player and MIDI OUT stay as they are. LOOM-8's factory kits are drum models, not samples, so MiniTraxFM
offers only your own kits.

SAVE KIT stores the track's kit in one of eight user kits, K1 to K8, named after the track's sound. MiniTraxFM asks
before it replaces one. After that, KIT loads your kits just like the others, in any project. User kits are kept
with the user presets, and a backup includes them too.

**ENV** on a drum track has four pages. The first two belong to the key shown, and follow its model:

- **Envelope**: attack, hold, decay and lag. Attack rises from silence, up to a second. Hold keeps it at full level,
  up to a second. Decay falls to silence, and at "off" the model's own length decides. Lag starts the key up to
  60 ms late, for a lazy snare or a flam. The picture draws the shape, and the line above the knobs shows the key's
  name.
- **Filter**: cutoff (50 Hz to 20 kHz), resonance, env and drive. Env sets how far the key's envelope moves the
  cutoff, up or down, so with a decay set you get a sweep on every hit. Drive squares off the key while keeping its
  level. **PRESETS** picks the type: off, low-pass, high-pass or band-pass. The picture draws the curve, and shows
  faintly where the envelope takes it.

A key left at its defaults sounds like its model alone and costs nothing extra. The defaults are attack, hold and
lag at 0, decay off, no filter and no drive. The next two pages are for the whole kit:

- **Kit env**: lag (a delay before every hit), attack, random and length. Random varies every key's knobs on each
  hit, and length scales the length of every model.
- **Kit filter**: the kit's bus, after the keys are mixed together, with low cut, compression, drive and hi cut.
  **PRESETS** turns it on or off.

Each key has its own sends. Press **EDIT** and turn **SELECT** to Sends to see the shown key's sends to the delay
and the reverb. A black key or **PRESETS** picks the key. This lets you send the clap into the reverb and keep the kick and
the hats dry. A kit has no sends of its own besides those of its keys. In a new kit, the clap and the fm key send a
little to the reverb, and the rest are dry.

You can lock a key's own settings too. Hold a step and press **ENV**, and the knobs now edit the envelope of the
step's key. Turn **SELECT** for its filter. If the step plays the key shown, that is the one you edit. Otherwise it
is the first key the step plays. The line above the knobs names it.

<img src="img/screen-drum-key-envelope.png" width="240" alt="ENV on T1 kit: the snare&#x27;s own envelope, attack 3 ms, hold 4 ms, decay 550 ms, lag 0, its shape drawn" title="A key&#x27;s envelope"> <img src="img/screen-drum-key-filter.png" width="240" alt="ENV&#x27;s Filter page on T1 kit: the snare through a low-pass at 1.2 kHz, resonance 71 %, the envelope opening it, drive 24 %" title="A key&#x27;s filter">

The **sample** model plays a sample from the bank on the key. The bank is described below. sample picks the sample,
pitch tunes it up to 24 semitones either way from its own rate, start makes it begin later, and reverse plays it
from the end back to the start. It plays to the end of the sample, or for as long as the key's decay allows. Four
sample keys can sound at once, and a fifth takes over from the oldest.

### The synth pages

On the Engine page, turn **SELECT** for the Play page. It sets poly, mono or legato, portamento, the bend range
(off, 1 to 7 semitones, or an octave) and the track's volume. Turn it again for Play 2, which sets the sound's
octave, from two down to two up. Bass presets come an octave or two down. This moves every note the track plays,
including the steps. On knit and rayon, turn once more for Sub.

<img src="img/screen-envelope.png" width="240" alt="ENV: the amp envelope&#x27;s attack, decay, sustain and release, drawn" title="The Envelope page"> <img src="img/screen-filter.png" width="240" alt="ENV&#x27;s Filter page: an lp24 filter at 481 Hz, its curve drawn; PRESETS turns the type" title="The Filter page"> <img src="img/screen-lfo.png" width="240" alt="LFO: a wave LFO at 1/4 moving the filter cutoff, its shape drawn" title="The LFO page">

**ENV** opens on the amp envelope. Next comes the filter, with cutoff in Hz, resonance, envelope amount and key
tracking. Turn **PRESETS** to change its type (lp24, ladder, lp12, hp12, bp12, off). Last is the filter's
envelope. **FX** has the track's character (below), then its sends to FX I and FX II, its pan and its level, and
then the two effects. **LFO** has the type and its first three knobs on page 1, and its fourth and fifth on page
2. When you pick a new type, it starts from its own defaults:

| Type | Page 1 | Page 2 |
| --- | --- | --- |
| wave | speed, amount, destination | parameter, shape |
| drift | speed, amount, destination | parameter, envelope |
| wobble | speed, vibrato, volume | envelope, shape |
| pump | source, amount, hold | release |

Turn the speed knob left for synced speeds, from 2/1 to 1/64, or right to run it free in Hz. The destination is
a module, and the parameter is one of that module's four:

- synth: the engine's four knobs
- envelope: attack, decay, sustain, release
- filter: cutoff, resonance, envelope, key tracking
- voice: volume, pitch, pan, character

A destination marked "free" keeps running instead of restarting on each note.

### Character

Each voice of a synth track has its own effect after the filter and before the sends. This is its character.
Every voice is shaped on its own, so a chord driven hard still sounds like a chord. Press **FX** to open the
Character page. It shows the type and what it does, with a picture of either the curve a sample goes through or
what it does to a wave. The faint line is the sound without it. Turn **PRESETS** to change the type. The knobs
are type, amount, tone and mix, from dry to wet, and at mix 0 the character is off. Each factory preset has its
own character, so a preset is a whole sound.

<img src="img/screen-character.png" width="240" alt="FX&#x27;s Character page on T2: drive, a soft saturation, its curve drawn; knobs type, amount, tone and mix" title="The Character page">

| Type | Amount | Tone |
| --- | --- | --- |
| off | | |
| drive | How hard it saturates. The level stays the same. | A low-pass after it, 400 Hz to 20 kHz. |
| fold | How far the wave folds over. The level stays the same. | The bias. Away from the center, it folds one side more. |
| crush | How far it drops. | What drops: the sample rate to the left, the bits to the right, both in the middle. |
| ring | How deep the ring modulation goes. | The ratio of the ring's sine to the note, 0.25:1 to 7:1. |
| tilt | The pivot, 150 Hz to 6 kHz. | The tilt: darker to the left, brighter to the right, 6 dB each way at the ends. |
| tape | Worn tape: saturation, plus a pitch wow that deepens with it. | The top-end roll-off, 1.5 to 18 kHz. |
| sampler | An old sampler's grain, with a lower rate and fewer bits. | Its output filter, 2 to 20 kHz. |

You can lock the amount, tone or mix on a step like any knob: hold the step and press **FX**. The LFO can reach
the amount through the voice module's fourth knob, "character". On a kit, the character belongs to the whole kit
and comes after its bus filter. The keys' sends are taken before it. A kit's ring uses a ratio of C4, and its
tape has no wow.


## Players

Press **ARP** and turn **KNOB 1** to pick the player: off, arp, strum, hold or random.

<img src="img/screen-players.png" width="240" alt="Players: the arp at 1/16, up, one octave, with C4 E4 G4 held" title="The arp">

- **arp** plays the held notes one after another. Page 1 has the speed (1/4 to 1/64, with triplets and dotted 1/8 and 1/16), the pattern
  (up, down, up down 1, up down 2, as played, random) and the range. Page 2 has the note length, a style, glide
  and stereo. Page 3 is hold.
- **strum** plays a chord from one key, built on that key in the conductor's key and scale. At first it plays a
  triad, so the white keys in C major give the chords of the key: C, Dm, Em, F, G, Am and Bdim. Hold up to eight
  keys together, and they become the chord. You hear them as you hold them. From then on, one key plays that chord
  moved along the scale. A C7 gives Dm7 on D and G7 on G, and a note outside the scale stays where it is. A key
  outside the scale plays the chord exactly as you held it, moved to that key. Use Roll to strum the chord, up to
  one note per step.
- **hold** keeps the notes you play until you play the next ones.
- **random** makes up each step's note from a pool of notes. The steps are its active slots. Tap a step to switch
  it on. With no step set, every step plays, and the slots show dim. A step's note only sets the register, and a
  plain tap gives C4. The pool gives the pitches, and the pattern's length and scale give the grid. To pick the
  pool, go to Steps, hold a step and press **SEQ** as you would for a chord. The keys then switch the current
  pattern's notes on and off. With no pool picked, it uses all twelve notes. Each pattern has its own pool. A dot
  under a key marks a note your follow mode allows: the conductor's scale, or the notes of the chord for
  **harmony** and **chord deg**. A track that follows the conductor still harmonizes the notes it makes up. A
  step's own options apply to them as they do to a written note: ignore the progression, transpose only, or a move
  by the scale. The player's settings are spread over three pages:
  - **note %** is the chance a step sounds.
  - **pitch %** is the chance the notes change when a cycle ends. At 0 % the phrase repeats exactly, and at 100 %
    it changes every cycle.
  - **rhythm %** does the same for the rhythm: which steps sound, and their timing, velocity and length.
  - **time %** is the chance a step comes late, by a random amount up to half a step. At 0 % every step is on the
    grid. At 100 % every step is late, by anything from nothing to half a step.
  - **length** is the length of a cycle, in steps (1 to 64). It counts the track's steps, so it doesn't have to
    match the pattern. With pitch % and rhythm % at 0 %, a 16-step pattern with a length of 32 makes a phrase
    that takes two times round the pattern before it repeats. A 32-step pattern with a length of 16 plays the same
    phrase twice each time round.
  - **vel %** is the chance a step's velocity changes, to anything from half to one and a half times its own.
  - **gate %** is the chance a step's note length changes, to anything from a tenth to twice its own.
  - **oct down** and **oct up** (Players 3) set how far a note may stray from the step's own octave. They count
    the octaves below it and above it, 0 to 3 each. At 0 and 0, every note stays in the step's octave. At 1 and 1,
    it spreads over three octaves around it. A step's own octave is its note's, shown under its **on**. Hold
    **SEQ** and press **OCT-** or **OCT+** to move a pattern's notes. A step with no note set uses C4.

The arp and the strum play the track's steps too. A step's notes are arpeggiated for as long as the step lasts,
together with any keys you hold. Give the step a longer **LENGTH** for more notes. A step with a chord is strummed
in the strum's direction and roll, and every note ends with the step. A step with one note strums the strum's
chord from that note, just as a key does. When you change the player, or turn its hold off with no key down, it
lets go of whatever it was holding.

## Scenes, patterns and the song

**HOME** has three pages. Press it again, or turn **SELECT**, to go from Scenes to Patterns to Song.

Scenes shows the 16 scenes the white keys play, as two rows of eight, colored as on the
Circuit Tracks: the one playing bright green, the others in its chain dark green, one cued framed, the other ones
you've made gray and the empty ones a thin line. Press **OCT+** to put scenes 17 to 32 on the keys, and **OCT−** to go
back. The keys follow the scene that is playing. Under them are the eight tracks, each with its pattern, or a chain such
as P2-4, and a bar that fills as it plays. A muted track says so. The line between tells you the beats left until a
cued scene starts, or which part of the song is playing.

- When stopped, press a scene's key and it switches at once.
- While playing, the scene starts when the one playing ends. Press its key again to switch at once, or press the
  playing scene's key to cancel the cue.
- With nothing cued, press the playing scene's key to bring it back as it was saved, when it ends.
- To make a key wait for the end of T1's pattern instead, set SCENES SWITCH in the **SEL** list to "pattern end".
  The tracks can have different lengths and drift apart, so T1's pattern sets the scene's length. On a 64-step T1,
  that's up to four bars.
- COPY SCENE in the **SEL** list copies the scene that is playing. Switch to another scene and pick PASTE SCENE to
  make it the same again: its patterns, its mutes, the conductor's key and the weave. While playing, you hear the
  change at the next bar.
- Turn **PRESETS** to cue the next scene in the same way. It steps through the scenes you've
  made and skips the empty ones, so a turn never makes a new scene.
- Press an empty scene's key to turn it into a copy of the scene that is playing.
- To chain scenes, hold one scene's key and press another's. The scenes from the one to the other play in turn and go
  round, each for as long as its longest track. The chain is written as the song, replacing the one that was there:
  hold **HOME** and press **REC** to undo that. While playing, it starts at the next bar line.
- Hold a white key for a second to clear that scene. The playing scene keeps going while MiniTraxFM asks you to
  confirm. Holding an empty scene's key does nothing.

The black keys mute. Keys 1 to 8 mute the tracks, 9 mutes the conductor and 10 mutes the throws. A kit track's
black key mutes it when you let go. To mute the kit's sounds one by one in this scene, hold its black key instead
and press white keys 1 to 11. A lit key means that sound is playing. The first four kit tracks each have their own
sound mutes, and the row shows how many are off. A muted sound still drives the pump, and its key still plays when
you press it. To change scenes from any page, hold **HOME** and turn **PRESETS**.

Patterns shows a row for each track and its eight patterns. The one playing is filled, the ones with notes are light,
and one that is cued has a white frame.

- White keys 1 to 8 pick a pattern for the track **ALGORITHM** has picked. While playing, it starts at the next bar.
- To chain patterns, hold one key and press another. The patterns between them play in turn, and a line joins them.
  Each track has its own chain, and each pattern in it plays for its own length.
- The black keys 1 to 8 mute the tracks.
- **KNOB 3** sets how many patterns the chain has, and **KNOB 4** or **PRESET** its first one.

The patterns, chains and mutes you change while playing are for now: the scene comes back as it was the next time it
starts, from its key or in the song. Scenes says "changed" while what you hear differs from the scene. To keep the
changes, pick STORE SCENE in the **SEL** list, or press an empty scene's key to keep them as a new scene. In a project
with only one scene, the changes are always kept.

<img src="img/screen-song.png" width="240" alt="The Song page: S1, S1 and S2 in a row, a bar each, looping" title="The song">

The knobs on Scenes:

- **KNOB 1** sets the tempo. Hold **HOME** while you turn it for tenths.
- **KNOB 2** sets the groove type: swing, lilt, weave, stretch, drunk, jitter, accent, lazy, push pull, sway or
  swell.
- **KNOB 3** sets the selected track's groove amount, from −99 to 99.
- **KNOB 4** sets the selected track's pattern in this scene ("T2 PAT"). **ALGORITHM** picks the track. While it
  plays, the new pattern comes in at the track's next bar line. Use it to set a scene's patterns track by track
  without leaving Scenes.

You'll find the click on **REC**'s knobs.

Turn **SELECT** for the Song page. Press a white key to add that scene after the selected slot. Press **OCT+** for
scenes 17 to 32. The knobs move to the new slot, which plays as many bars as the one before it. The first slot
plays four.

- **KNOB 1** picks the slot.
- **KNOB 2** changes its scene.
- **KNOB 3** sets how many bars it plays, from 1 to 64. A bar is always 16 sixteenths, whatever the patterns'
  lengths, so a 64-step pattern takes four bars.
- **KNOB 4** sets whether the song loops or stops at the end.

Press **PLAY** on the Song page to play the song from the selected slot. To play it from the top, pick PLAY SONG in
the **SEL** list. As the song plays, a bar along the bottom of the playing slot fills up over its bars. The **SEL**
list can also insert the scene that is playing (INSERT SLOT), repeat the selected slot right after itself
(DUPLICATE SLOT), delete a slot or clear the song.


## The aux tracks

Turn **ALGORITHM** past T8 to reach the aux tracks. Each one has its own page under **EDIT** and its own steps
under **SEQ**.

<img src="img/screen-fx1.png" width="240" alt="FX&#x27;s FX I page: the delay with time, fine, repeats and tone" title="An effect"> <img src="img/screen-fx2-hall.png" width="240" alt="FX&#x27;s FX II page: the reverb in its hall mode, with size, decay, tone and damp" title="The reverb, hall">

- **COND** is the conductor. Its knobs are key, scale and link. Link picks an instrument track that also plays
  the conductor's keys. Play a chord on its keys and the tracks that follow move to it. Its steps hold the chords
  you played: press **SEQ** and a white key. Set the track scale to 4 so each step lasts a beat, or to 16 for a
  bar. Page 2 is the routing, where black keys 1 to 8 turn each track on or off. Its **SEL** list sets how each
  track follows:
  - **no** doesn't follow.
  - **diatonic** moves by the chord's scale degree.
  - **transpose** moves the same distance in semitones.
  - **harmony** moves each note to the nearest note of the chord itself.
  - **ch. deg** uses each note's place in the scale to pick a note of the chord: root, third, fifth and so on,
    round and round, kept in the note's octave.

  The last two are the harmony modes. The conductor's Engine page shows the chord it hears beside the degree. Drum
  tracks never follow.

  Page 3, **Follow**, takes the chords from a track instead. Press that track's black key, or turn **KNOB 1**.
  Press the key again to turn it off. Each time the track plays, its notes set the chord. That's all the notes on
  a step, or the keys held, so a chord part sets the whole chord and a single note sets its triad. This way a chord
  part or a bass line can lead the others. The degree comes from the note's place in the scale, not its octave, and
  the other tracks move the nearer way. In C major, a G takes them down a fourth and an F takes them up a fourth.
  A single leading note is taken as the root of its diatonic triad. In C major, C gives C E G and G gives G B D.
  The leading track plays as written and follows nothing, and it still leads when muted. While a track leads, the
  conductor's own steps rest. Its keys still change the chord, until the leading track's next note. A kit has no
  notes, so it can't lead.
- **WEAVE** holds the weaves. Hold its white keys 1 to 10 to weave T1 to T8, COND and THROW. With latch on, one
  tap turns a weave on and another turns it off. Each track weaves the way its ARP's Weave page sets it, and REC
  records the weaves onto the WEAVE steps. For more, see Weave, above.
- **THROW** holds the throws. The keys fire them, on the drum tracks from the lower octave and on the melodic
  tracks from the upper one. Slice tracks count as drums. Their fills play the pattern's own slices: the slice on
  the downbeat acts as the kick, the one on the backbeat as the snare, and an off-beat one as the hat. The octave
  throw takes them up. A step writes the last throw you played. **KNOB 1** is latch. With it on, a key turns its
  effect on and off.

| Key of the octave | Effect |
| --- | --- |
| white 1 | mute: silences the group |
| white 2 | stutter: a fast loop from where the throw starts |
| white 3 | repeat: a slow loop |
| white 4 | echo: the loop repeats and fades |
| white 5 | build: a fill that builds |
| white 6 | floor: four on the floor |
| white 7 | jumble: a random fill |
| black 1 | warble: high-passed drums, vibrato on melodic notes |
| black 2 | pan: the sounds move across the field |
| black 3 | octave: drums an octave up, melodic tracks an octave down |
| black 4 | chop: short notes |
| black 5 | ring: long notes |

  When you let go of a loop throw (stutter, repeat or echo), the track comes back in time, at the step it would
  have reached if it had never looped. To have it stay where the loop left it instead, press **GLO**, open Setup's
  **SEL** list and set LOOP THROWS to "drift". The track then stays out of step with the others until a scene or
  the transport sets it straight.

  You can also throw from any track. The last page of **FX**, Throws, has the same keys and the latch.

- **FX I** and **FX II** are a send effect each: chorus, delay, lofi, phaser or reverb, each with four knobs. To
  reach them from any track, press **FX** and turn **SELECT**. In MiniTraxFM, FX I is the delay and FX II the reverb.
  **PRESETS** steps through the Circuit Tracks' reverbs and delays, and the **SEL** list picks another effect. A drum
  track's send knob moves all its keys together; **EDIT**'s Sends page has each key's own. The **SEL** list also has
  its high-pass and low-pass and, on FX I, the send into FX II. On a delay, it also has **PING WIDTH**, which sets
  how far apart the echoes bounce. At 127, as in a new project, they go hard left and right. At 0, they sit in the
  center. In a new project, the high-passes keep the lows dry: the echoes start at about 130 Hz and the reverb at
  about 230 Hz. The keys play the track you were on. If you turn to FX I or FX II with **ALGORITHM**, **EDIT** has
  the same knobs.

| Effect | Knobs |
| --- | --- |
| chorus | rate, depth, feedback, width |
| delay | time (a note value, synced to the tempo), fine, repeats, tone (how bright the repeats are); in **SEL**'s list, ping width |
| lofi | rate, bits, smooth, width |
| phaser | freq, depth, rate, feedback |
| reverb, plate | size, motion, tone, damp (how fast the tail darkens) |
| reverb, the other modes (lush too) | size, decay, tone, damp |

  The effects return only the sound they make. The track's own sound stays on the track.

  The delay's time runs from 1/32 to 1/4 of the tempo, with triplets and dotted values, and fine moves it up to 25 %
  either way. The delay holds half a second, so it halves a time longer than that and the knob shows what plays. For
  example, below 120 BPM a 1/4 shows "1/4 as 1/8", and below 90 BPM a 1/8D shows "1/8D as 1/16D".

  The reverb has eleven modes, and **PRESETS** steps through them after the phaser. **plate** is MiniTraxFM's own.
  Nine come from the PlayStation's sound chip, the reverbs its games used: **room**, **studio S**, **studio M** and
  **studio L** (small, medium and large), **hall**, **half echo**, **space echo**, **chaos echo** and **one echo**.
  Chaos echo almost never stops, and one echo is a single repeat. **lush** is a smooth, wide plate based on Jon
  Dattorro's, and a new project starts with it.

  The console modes keep their grain, because they run at half the sample rate, as lush does. On these, **size**
  stretches their delays, from small and metallic at 0 to the console's own at the top. A mode you've just picked
  starts at the top. **decay** sets how long the tail lasts, with the console's own in the middle. **tone** darkens
  the tail below the middle and thins it above. **damp** softens the reflections. When you change the mode, the
  reverb goes empty for a moment. On **lush**, **size** also lengthens the gap before the tail, and **damp** darkens
  the tail as it fades. Only FX II has the reverb. FX I has the delay's memory in its place.


## Mix and master

Press **GLO** for the mixer. The eight tracks stand side by side, each with its meter, its fader and, under them, its
pan. **KNOB 1** to **KNOB 4** are the four bright tracks. Turn **SELECT** to move on:

| Page | KNOB 1 to 4 |
| --- | --- |
| 1 | levels: synth 1, synth 2, midi 1, midi 2 |
| 2 | levels: drum 1 to 4 |
| 3 | pans: synth 1, synth 2, midi 1, midi 2 |
| 4 | pans: drum 1 to 4 |

Black keys 1 to 8 mute the tracks. A muted track shows a crossed-out speaker, and stays muted in every scene until you
press its key again. A track the scene itself mutes has a line through its name: its key brings it in until another scene
comes, and the scene stays as it was. Hold **HOME** and press a black key to hear that track alone, and any black key to end
it. Turning **ALGORITHM** picks a track as anywhere else, and takes the knobs to its four. Hold **HOME** and turn a knob to
put it back. A muted track's meter still moves, in gray, while its steps go by.

Turn **SELECT** for more pages:

- Master EQ has low, mid and high. 64 is flat.
- Master color is described below.
- Master out has the drums' level, the melodic tracks' level, the compressor and the pump. The **SEL** list on
  these pages lists their knobs, page by page, along with what the pump follows, its release and accent, and the
  master level.

On Setup, the knobs set the lights, the MIDI clock, sending MIDI notes and the theme. The clock is internal, receive
or send (see MIDI, below). Sending notes is on to start with. The theme is b/w to start with, or tape deck or
blueprint. The page also shows where the tempo comes from (MiniTraxFM, or a MIDI clock coming in), the USB audio level,
the Bluetooth MIDI device (see Bluetooth, below). The version is on the next page,
Debug. The **SEL** list on Setup has the FM-1's own settings, in three groups:

- Bluetooth: BT MIDI and MIDI DEVICE.
- USB and MIDI: the USB audio level, USB PORT, CLOCK, NOTES, CC IN, CC OUT and SCENES OUT.
- MiniTraxFM: LIGHTS, THEME and LOOP THROWS.

All of Setup's settings, the theme too, belong to the FM-1, not the project. Every project you load or start keeps
them as you left them. On every page, the header shows the scene playing ("S3") before the tempo. You'll find the
projects in **GLO**'s **SEL** list and the count-in on **REC**'s knobs.

**LFO** comes after Master out. It's the shared LFO. The project has one, and it moves the tracks you give it. Use
it to open the filters of a few tracks together in a single sweep, or to breathe across a 16-bar section of a
one-bar loop.

- **KNOB 1** sets the shape: off, sine, triangle, saw up, saw down, square or random.
- **KNOB 2** sets the rate, from 16 bars to a sixteenth in time with the tempo, or 0.02 to 10 Hz free.
- **KNOB 3** sets how much, in either direction.
- **KNOB 4** sets what it moves: cutoff, resonance, pitch (up to 12 semitones), pan, volume, the FX I or FX II
  send, or the character's amount.

Black keys 1 to 8 pick the tracks it moves, and they light up. The LFO starts again from the beginning when PLAY
starts, so a long sweep lines up with the bars. On a kit, it moves every sound, or just one. White keys 1 to 11
pick the sound, such as a hat's pitch or the snare's send, and white key 12 goes back to every sound. The
character's amount is the whole kit's.

**Master color** gives the whole mix a color after the EQ. **color** picks it, and **amount**, **tone** and
**mix** shape it.

- **tape** sounds like worn tape. You get a slow wow and a quick flutter on the pitch, more as you raise the
  amount, with soft saturation and a gentle roll-off of the top. Tone sets where the roll-off starts, from 1.5 to
  18 kHz.
- **sampler** gives the grain of an old sampler. The mix is held at a lower rate and fewer bits, then goes through
  its filter (tone). Amount goes from 26 kHz and 14 bits down to 11 kHz and 11 bits.
- **off** leaves the mix as it is. A new project starts here.

Each synth track's Character page has the same two, for one sound.

**Pump** is Master out's fourth knob. It lowers the mix each time the kick plays, by up to 24 dB, and lets it swell
back up, for the big-beat breathing of house and French touch. When a kit drives it, through its kick or as a kit
track, it lowers the melodic tracks and leaves the drums alone, so the kick keeps its punch. When a melodic track or
the metronome drives it, it lowers everything. Accented kicks pump harder. The pump works even with comp at 0, and
even when the kick is muted. So a silent kick can drive it: write a kick on a track, mute it, and the mix breathes
to a beat nobody hears. At 0 it is off, and a new project starts there. Its **SEL** list has these rows:

- **pump by** sets what drives it. **kick** is any kick of a kit: black key 1, or any key with the kick model.
  **T1** to **T8** is that track. On a kit, that means its kicks, so one kit's kick drives it and another's
  doesn't. On a melodic track, it means any note, whether a bass, a chord or a muted ghost track. **metronome** is
  the click, on every beat while it sounds.
- **release** sets how fast the mix swells back, from 10 ms to 1.5 s. It starts at 107 ms. Long releases breathe
  across the beat, and short ones only nick the kick's tail.
- **accent**, when on, makes each hit pump by its velocity, so a soft hit pumps about half as deep as a full one.
  When it's off, every hit pumps fully.
- **master level** sets the output level, which is the drive into the limiter. 100 is unity.

This pump works on the whole mix. A track's own pump LFO (above) still ducks just that track. Use it for a bass that
gets out of the kick's way while the rest plays on.

<img src="img/screen-mix.png" width="240" alt="Mix: a meter for each track while playing; knobs fx I, fx II, pan and level" title="The mixer"> <img src="img/screen-sends.png" width="240" alt="FX&#x27;s Sends page: the track&#x27;s sends to FX I (delay) and FX II (reverb lush), its pan and level" title="The sends"> <img src="img/screen-master.png" width="240" alt="Master EQ: low, mid and high, flat at 64" title="Master EQ"> <img src="img/screen-master-out.png" width="240" alt="Master out: bars for drums, melodic, comp and pump; knobs drums 100, melodic 100, comp 30, pump 4.0 dB" title="Master out">

### Bluetooth

MiniTraxFM can connect to a Bluetooth MIDI keyboard or controller, and shows up as a Bluetooth MIDI device itself. Unlike
LOOM-8 it doesn't play through Bluetooth headphones or speakers: their memory is used for the sample tracks. Press
**GLO**, turn **SELECT** to Setup and press **SEL**, and the list opens on BT MIDI:

- **BT MIDI** turns Bluetooth MIDI on or off. Turn **ALGORITHM**, or press **SEL**. When it's off, the FM-1 stops
  showing up as a Bluetooth MIDI device and lets go of any computer, phone or MIDI device connected. It is on to start
  with.
- **MIDI DEVICE** shows the MIDI device connected, "choose", or "BT MIDI off". Press **SEL** to choose one. If BT
  MIDI is off, turn it on first.

MiniTraxFM keeps the setting over a restart, and a new project, and every project you load, keeps it as it is.

**MIDI devices.** Switch the keyboard or controller on, then press **SEL** on MIDI DEVICE. MiniTraxFM looks for
Bluetooth MIDI devices while the list is open, and its first line says so. The ones it finds are marked "found".
Turn **SELECT** to one and press **SEL** to connect. Its notes and CCs play MiniTraxFM as a computer's would, and what
MiniTraxFM sends goes to it too. To let it go, press **SEL** on MIDI DEVICE again, then on DISCONNECT. MiniTraxFM has one
Bluetooth MIDI link at a time, so while a computer or a phone is connected to the FM-1, it can't connect to a
device.

In the list, **SAVE** connects the device picked, as **SEL** does, and **HOME** goes back.

**Pairing codes.** When a phone or an app asks for a code to pair with the FM-1, the header shows it on every page
("PIN 042613"), and the screen reader says it. Type it on the phone.

### MIDI

MiniTraxFM speaks MIDI over USB and over Bluetooth, and it works the same on both. What comes in from either one plays,
and what MiniTraxFM sends goes out on both.

**Bluetooth.** While MiniTraxFM runs, the FM-1 shows up as a Bluetooth MIDI device, unless BT MIDI is off. It's named
"FM-1" and four letters and digits of its own ("FM-1 5132"). The name is the same every time, so you can tell two
FM-1s apart. On a Mac, open Audio MIDI Setup, choose Window, Show MIDI Studio, click the Bluetooth button, and press
Connect next to your FM-1. On an iPhone or iPad, connect from the app you play with. Most have a Bluetooth MIDI
button in their MIDI settings. Bluetooth bunches messages together, so MiniTraxFM plays a clock that comes over
Bluetooth by the times the sender stamped on it. The tempo is as steady as over USB, but about 75 ms late. To line
MiniTraxFM up with your DAW, set the DAW's clock delay (or MIDI sync offset) to send the clock about 75 ms early. Notes
and CCs play as they arrive.

**Clock.** Setup's **CLOCK** knob decides who keeps time:

- **receive** is the setting to start with. MiniTraxFM follows a MIDI clock coming in, with its Start, Continue and
  Stop, and sends no clock. With no clock coming in, it plays at its own tempo. Half a second after a clock stops,
  it goes back to its own tempo.
- **send** has MiniTraxFM keep time and send its clock, with Start, Continue and Stop, over USB and Bluetooth. It
  ignores any clock or Start and Stop coming in.
- **internal** has MiniTraxFM keep time without following or sending a clock.

A project from 0.7 or older that sent the clock opens on send, and one that didn't opens on internal.

Each track has its own channel. T1 to T8 are on channels 1 to 8, FX I on 9, FX II on 10, and the master and the
scenes on 11. Notes on channels 12 to 16 play whichever instrument track is selected. If the conductor or the throws
track is selected, they play the last instrument track you had. MiniTraxFM never sends on 12 to 16. Notes on 9 and 10
do nothing.

**USB keyboards and synths.** MiniTraxFM can host a USB MIDI keyboard, controller or synth itself, with no computer
around. Press **GLO**, open Setup's **SEL** list and set USB PORT to **MIDI host**. Then plug the device in through
a powered USB hub or a powered USB-C adapter, because the FM-1 gives its USB port no power. It takes one device at
a time, plugged in directly or behind one hub. The device's notes and CCs play MiniTraxFM as a computer's would, by
channel as above. What MiniTraxFM sends goes to it: the tracks' MIDI OUT, the midi engine, and the clock on send. That
means MiniTraxFM can play a hardware synth. The header tells you when a device connects, has no MIDI, or is lost. If
it's lost, the notes it held are let go. The screen freezes for a moment while a device connects, longer behind a
hub, but the sound plays on. While USB PORT is MIDI host, there's no computer link, so no USB audio, backup, mirror
or samples page. Bluetooth MIDI works as before. USB PORT goes back to **computer** at every start, so updating
always works.

You can also record MiniTraxFM on a computer over USB, as an audio input with ten channels at 44.1 kHz. Channels 1
and 2 carry the master, as you hear it. Channels 3 to 10 carry tracks 1 to 8, one track each, so you can record
every track on its own. Each track's channel has the track at its level, before its pan, with its own filter and
character. The sends' effects and the master's EQ, color, compressor and pump are only on channels 1 and 2. A
muted track's channel is silent. To set the level of all ten, use USB audio on Setup's **SEL** list. With
**follows knob**, MASTER sets it. With **full**, the speaker follows MASTER and the recording stays at full level.
With **stereo**, the master is recorded at full level as with **full**, and channels 3 to 10 are silent. Use it when
you only record the master: sending the tracks takes some of MiniTraxFM's time, which a busy song may need.

On Windows, a DAW such as Reaper uses one audio driver at a time. With WASAPI or ASIO, MiniTraxFM and the device you
listen on must run at the same rate. Most headphones and speakers are set to 48 kHz, so set yours to 44.1 kHz too:
open Windows' Sound settings, choose the output device, and set its format to 44100 Hz. If it has to stay at
48 kHz, choose DirectSound in your DAW instead, which converts between the two rates. A bridge such as ASIO4ALL also
converts, but what you hear through it can distort. The recording itself stays clean.

The TRS jack is MIDI in. Everything that comes in over USB works from it too, except SysEx: notes, CCs, Program
Change, and MIDI clock with start and stop. The FM-1 has no MIDI out jack, so MiniTraxFM sends only over USB and
Bluetooth.

Each track's **SEL** list on **EDIT** has MIDI OUT. With it on, the track's notes go out on its own channel, as
long as Setup's NOTES is on too. MIDI OUT is on in a new project. A project from an older version that had a MIDI
channel number set opens with MIDI OUT on.

Notes that come in play the track, and record, but MiniTraxFM doesn't send them back out. It doesn't send the arp or
strum they start either, so a DAW that sends them back doesn't cause a loop. The keys you play on MiniTraxFM and the
sequencer's notes do go out. A track's arp, strum or hold follows the last key that played it. So if a note from
your DAW joins an arp you're holding on MiniTraxFM, the arp stays off MIDI out until you play a key on MiniTraxFM again.

A CC moves the matching knob or switch, scaled to its range. On channels 12 to 16, it moves the knob or switch of
the selected instrument track.

| CC | Synth track | Kit track |
| --- | --- | --- |
| 7 | level | level |
| 10 | pan | pan |
| 91 / 93 | send I / send II | every sound's send I / II, moved by the same amount |
| 9 | mute (64 and up: muted) | mute |
| 74 | cutoff | the bus's hi cut |
| 71 | resonance | the bus's low cut |
| 73 | attack | kit attack |
| 72 | release | kit length |
| 75 | decay | - |
| 5 | glide | - |
| 1 | LFO amount | - |
| 16-26 | - | mute sound 1-11 (64 and up: muted) |
| 80-90 | - | pan of sound 1-11 |
| 102-112 | - | level of sound 1-11 |

| CC | FX I / FX II | Master |
| --- | --- | --- |
| 7 | return level | level |
| 16-19 | the effect's four knobs | EQ low / mid / high |
| 20-23 | - | color type / amount / tone / mix |
| 24-27 | - | drums level / melodic level / comp / pump |
| 28 | - | pump release |
| 74 / 75 | low-pass / high-pass | - |
| 93 | feed into FX II (channel 9 only) | - |

A mute (CC 9, or 16 to 26 on a kit) works like the mute on the Mix page and is saved into the scene that is
playing. The mutes for a kit's sounds work on the first four kit tracks, as on Scenes. While you record, a CC on
a track's parameter records into that track's own automation. That's while you hold **REC** during playback, or
after you keep recording on with **REC** and **PLAY**.

To pick scenes 1 to 32 over MIDI, send Program Change 0 to 31 on channel 11, or notes 36 to 67 (C1 up) on that
channel. This works like the Scenes page's white keys, and SCENES SWITCH decides when the change happens.

CC IN, in Setup's **SEL** list (**GLO**), tells MiniTraxFM what a controller's knobs send. **absolute** is the setting
to start with, for pots and faders: a CC's value is where the parameter goes. **endless** is for endless encoders
that send relative values. On a Launchkey, set its encoders to relative. Each message turns the parameter by its
amount, in the knob's own steps, so nothing jumps when the FM-1's value and the encoder's disagree. Both of the
usual relative codes work: values around 64 (65 is +1, 63 is -1) and signed values (1 is +1, 127 is -1). A mute's
CC mutes when you turn up and unmutes when you turn down. Like CC OUT, CC IN belongs to the FM-1 and is kept across
projects.

CC OUT is in Setup's **SEL** list (**GLO**) and is on to start with. With it on, when you turn a mapped knob or
**SEL** row by hand, MiniTraxFM sends its CC on its channel, if the track's MIDI OUT is on. FX and the master always
send. Apart from mutes, MiniTraxFM never sends back what comes in. It never sends locks, automation, presets or a
kit's 91 / 93 either, because each sound's own send is a separate parameter, and it isn't mapped.

Mutes are the exception. With CC OUT on, whenever a track's mute changes, MiniTraxFM sends CC 9 on the track's channel
(127 muted, 0 playing), if the track's MIDI OUT is on. It sends it however the mute changed: on the Mix page, by a
solo, by a scene, or by a CC 9 that came in. That way a controller's mute pads follow MiniTraxFM. Since the value sent
back is the one that came in, it changes nothing on the controller.

SCENES OUT comes after CC OUT in Setup's **SEL** list and is off to start with. With it on, when the scene changes
on MiniTraxFM or when you load a project, MiniTraxFM sends that scene's Program Change on channel 11. A scene change that
came in over MIDI isn't sent back.

## Saving

When you turn the FM-1 on, MiniTraxFM opens the project you saved or loaded last. It never saves a project by itself: hold
**SAVE** until it asks, then press **SAVE** again. Any other key goes back. While there are changes not saved, the header says
"unsaved" and **SAVE** is lit.

To save to another slot, pick SAVE TO under PROJECTS in **GLO**'s **SEL** list and turn **ALGORITHM** to the slot. If the slot
holds a project, MiniTraxFM asks first. NEW PROJECT starts in the first empty slot.

A new project has knit on tracks 1 to 4 and an empty sample kit on tracks 5 to 8, and no track follows the
conductor. A project saves every knob as you left it, not the preset it
came from.

**Names.** The PROJECTS list shows a converted song by its name. You can't name a project on the FM-1: one made there
shows its tempo and number of scenes. The list marks the project that is open.

**Older projects.** Projects saved by 0.5-beta to 0.5.4-beta load and are converted. Their scenes go into the
thirty-two, MIDI notes are switched on, and T1 to T8 go on channels 1 to 8. Projects saved by this version don't
open in older ones.

**Backup.** You can keep the projects, the user presets and kits, and your samples on a computer, and put
them back later. Open <https://guinanno1.github.io/fm1-minitrax/backup/> in Chrome or Edge with the FM-1 connected
by USB. A backup holds the projects as they were last saved, so save anything you want in it first. Putting a
backup back replaces all the projects and the presets. MiniTraxFM asks first on its screen (**SEL** yes, **HOME**
no), and only while stopped. Once you say yes, the page sends the samples too. This takes about 20 seconds, and
the sound stops while they are written. If the backup was made before the page kept samples, your samples stay as
they are. To do the same from a terminal, run these in the firmware's folder:

- projects and presets: `python3 base/tools/fm1_backup.py backup FILE --magic MTXB` and `restore FILE`
- samples: `python3 tools/loom_samples.py backup FILE` and `restore FILE` (its `restore` also takes the backup
  page's file)

**Mirror.** To see MiniTraxFM's screen live on a computer, open <https://guinanno1.github.io/fm1-minitrax/mirror/> in
Chrome or Edge with the FM-1 connected by USB. Use it for a video, a lesson, or a bigger view. The page
shows the buttons, keys and knobs too, and you can play them from there. The music always comes first, so on a
busy screen the picture may skip a frame, but the sound never does. From a terminal,
`python3 base/tools/fm1_mirror.py screen.png` saves the screen as a PNG.

To keep a track's sound, go to a sound page, press **SEL** and pick SAVE AS PRESET.


## Page by page

| Button | Page | KNOB 1 | KNOB 2 | KNOB 3 | KNOB 4 | Keys |
| --- | --- | --- | --- | --- | --- | --- |
| HOME | Scenes | tempo | groove | amount | the track's pattern | white: scenes (OCT: 17 to 32), black: mutes (hold a kit's: white 1-11 are its sounds); SEL: when scenes switch, store, copy and clear a scene, the song, randomize presets |
| HOME twice | Patterns | tempo | groove | the chain's length | the track's pattern | white 1 to 8: the track's pattern (hold two: a chain), black: mutes |
| HOME three times | Song | slot | scene | bars | at end | white: add a scene (OCT: 17 to 32) |
| SEQ | Steps | pattern | length | scale | groove | white: steps, black: sound (drums); SEQ held: a keyboard |
| SEQ, a step held | Steps | velocity | length | chance | pitch | white: length or more steps, black: sounds; PRESETS: the step's sound shown (drums: velocity, chance and tricks are its) |
| SEQ, a step held + ARP | Steps | trick 1 | its value | trick 2 | its value | PRESETS: the step's sound shown (drums) |
| SEQ, SELECT | Bar | quant | note | groove | shape | black: scale; SEQ held, black 1-4: jump or loop bars |
| EDIT | Engine | the engine's four | | | | play |
| EDIT, SELECT | Play | mode | porta | bend | volume | play |
| EDIT, SELECT twice | Play 2 | octave | | | | play |
| EDIT, SELECT 3 times (knit) | Sub | osc 2 | level | sub | noise | play |
| EDIT, SELECT 3 times (rayon) | Sub | fall | floor | keyscale | | play |
| EDIT, SELECT (sample, loop modes) | Loop | loop start | loop len | | | play |
| EDIT, drum track | Engine, Key, Sends | the key's knobs; model, random, pan, volume; its fx I, fx II | | | | black: the key |
| ENV | Envelope | attack | decay | sustain | release | play |
| ENV, SELECT | Filter | cutoff | reso | env | keytrack | play; PRESETS: the type |
| ENV, SELECT twice | Filter env | attack | decay | sustain | release | play |
| ENV, drum track | Envelope | the key's attack | hold | decay | lag | black: the key |
| ENV, drum track, SELECT | Filter | the key's cutoff | reso | env | drive | black: the key; PRESETS: the type |
| ENV, drum track, SELECT twice | Kit env | lag | attack | random | length | play |
| ENV, drum track, SELECT 3 times | Kit filter | low cut | comp | drive | hi cut | play; PRESETS: on or off |
| FX | Reverb send | SYN1, then DRUM1 | SYN2, DRUM2 | MIDI1, DRUM3 | MIDI2, DRUM4 | play; PRESETS: the reverb |
| FX, SELECT twice | Delay send | SYN1, then DRUM1 | SYN2, DRUM2 | MIDI1, DRUM3 | MIDI2, DRUM4 | play; PRESETS: the delay |
| FX, SELECT four times | Reverb, Delay | the effect's four | | | | play; PRESETS: the reverb or the delay |
| FX, SELECT six times | Insert 1, Insert 2 | the effect's three | | | mix | play; PRESETS: the effect |
| LFO | LFO | type | the type's three | | | play |
| LFO, SELECT | LFO 2 | the type's fourth and fifth | | | | play |
| ARP | Players | player | its first | its second | its third | play, through the player (random: Players 2 has its randomization, Players 3 the octaves down and up) |
| ARP, SELECT | Players 2, Hold | the arp's length, style, glide, stereo; hold | | | | play |
| ARP, SELECT (last) | Weave | with | pattern | rule | plays | black: the track woven in, white: its pattern; SEL: KEEP AS PATTERN |
| GLO | Mixer | track 1 or 5 | track 2 or 6 | track 3 or 7 | track 4 or 8 | SELECT: levels, then pans. Black 1 to 8: mute; with HOME: solo |
| GLO, SELECT | Master EQ | low | mid | high | | |
| GLO, SELECT | Master color | color | amount | tone | mix | |
| GLO, SELECT | Master out | drums | melodic | comp | pump | SEL: pump by, release, accent, level |
| GLO, SELECT | LFO | shape | rate | amount | dest | black: the tracks it moves; white 1-11: a kit's sound, 12 all |
| GLO, SELECT | Setup | lights | clock | notes | theme | SEL: Bluetooth MIDI and audio, their devices, USB audio, USB port, loop throws, CC out, scenes out |

The aux tracks have their own **EDIT** pages:

- On COND, the first page has key, scale and link. On page 2, the black keys switch each track's routing on or
  off. Page 3 is Follow, where **KNOB 1** or a black key picks the track the chords come from.
- THROW has latch.
- WEAVE has latch.
- FX I and FX II have the effect's four knobs. Page 2 has hp, lp and the send to FX II.

## Troubleshooting

To put the FM-1 in update mode, hold **REC** while you switch it on. If you installed m-bootloader with the web
installer, the installer can reach the FM-1 from there, and holding **PLAY** instead opens m-bootloader's recovery
menu. Without m-bootloader, **REC** starts the chip's own update mode, which only the rescue below can reach.

If MiniTraxFM crashes, it shows a red CRASH screen and restarts by itself a few seconds later. If you report the
problem, include the numbers on that screen (a photo is easiest) and what you were doing.

If MiniTraxFM crashes twice in a row while starting, it starts in SAFE MODE instead. There's no sound, but USB works,
so the web installer can reach it. Install MiniTraxFM again, or put the stock firmware back from the same page. Press
**PLAY** to try starting MiniTraxFM normally again. If even safe mode fails twice, the FM-1 drops into the chip's own
update mode, and only the rescue below can reach it.

### Recovering an FM-1 that won't start

An FM-1 in the chip's own update mode shows a blank screen, and neither the web installer nor M-VAVE's updater can
see it. A script can put M-VAVE's firmware back, on a Mac, with the USB cable you already have. M-VAVE's own
M-FLASHER can do the same.

Open Terminal, paste this line and press Return:

```
bash -c "$(curl -fsSL https://raw.githubusercontent.com/hugelton/felucca-bsp/main/tools/fm1_rescue.sh)"
```

1. If a window asks to install the command line developer tools, click Install. When it's finished, paste the line
   again.
2. If it asks for a password, type your Mac password (nothing shows as you type) and press Return.
3. When it says it's waiting, plug the FM-1 in and switch it on. If it starts normally instead, switch it off, then
   hold **REC** while you switch it back on. The script catches it and checks the chip. It saves a backup of the
   FM-1's memory in the `fm1-rescue` folder in your home folder, and asks before it writes anything.
4. Type **yes** and press Return. Don't unplug anything until it says it's restarting the FM-1. The FM-1 then
   starts into its original firmware, and you can install MiniTraxFM again from there.

The script downloads M-VAVE's FM-1 firmware (V16 and V15) and JieLi's flash loader, and checks them against known
fingerprints. It writes only the firmware area of the memory, never the bootloader or the FM-1's own settings, and
it checks everything it writes. Running it again is always safe. If it fails, copy everything in the Terminal
window and [open an issue](https://github.com/charlesvestal/fm1-loom/issues). If the FM-1 never shows up at all,
Felucca's [FM-1-transporter](https://github.com/kurogedelic/FM-1-transporter) can still reach it. It's a small
RP2040 board wired to the USB lines.

## Screen reader

Connect the FM-1 by USB and open https://charlesvestal.github.io/fm1-reader/ in Chrome or Edge. MiniTraxFM then
speaks each page, knob value, step, scene and message as it changes, and reads the whole screen when you ask. The
words it uses are published with this site, so every version reads its own screen correctly.

## Credits

MiniTraxFM's way of working owes a great deal to teenage engineering's OP-XY. MiniTraxFM is not affiliated with teenage
engineering. It is built on fm1-base and felucca-bsp, from Felucca by Leo Kuroshita (Hügelton Instruments), and it
borrows Polly's menus and X0X's sequencer discipline.

Cane and voile are Mutable Instruments Braids by Émilie Gillet (MIT). Acid is X0X's 303, from Open303 by Robin
Schmidt (MIT), with jc303's Devilfish ranges by midilab and dm-Rat's RAT drive by Dave Mollen (GPL-3.0). That
makes MiniTraxFM GPL-3.0 as a whole. The plate reverb is after 9W9 by athousanddetails, and its PlayStation modes are
PSXVerb's.

The factory breaks are free loops by u/FCTRYBEATS. The 909 kick, snare and clap are renders of 9W9 by
athousanddetails, and the hat is ER-99's, by Matthew Cieplak. The recorded instruments come from the Versilian
Studios Chamber Orchestra 2 Community Edition (CC0).

Bluetooth runs on Optimist's own stack by Henri David (MPL-2.0), with Android's SBC encoder (Apache-2.0), micro-ecc
by Kenneth MacKay (BSD-2-Clause), and the radio's set-up after JieLi's AC79 SDK (Apache-2.0).
