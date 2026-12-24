# TracksDECK's synth engine in C (prototype, not in the firmware)

The Circuit Tracks voice of RosettaGM's TracksDECK (`novation/circuit/js/pw/engine.js`) for the FM-1: it plays the 340
patch bytes as they are. Made to answer whether a port sounds like TracksDECK and fits; the firmware doesn't build it.

    python3 gen.py ROSETTAGM/novation/circuit/js/pw      # ct_tables.h: the measured waves, shapers and LFO steps
    cc -O2 -o rct rct.c circuit.c -lm                    # a renderer (its input: the top of rct.c)

Found on 2026-12-24 (spectral distance from TracksDECK, third octaves, on 28 phrases from converted songs):

| | distance |
|---|---|
| knit with `knitmap.py`'s settings | 5.5 dB |
| knit, its settings searched by machine for each phrase | 3.3 dB |
| this engine | 1.8 dB (nearly all the free-running chorus and phaser: 0.1 dB with them off on the sounds checked) |

- Against the 38 Circuit recordings: 2.8 dB (knit 4.2, TracksDECK 2.9).
- Host instructions: voices about 1.3 times knit's on the same phrases, the track's effects (distortion, chorus or
  phaser, EQ) about 190 a sample. Not measured on an FM-1.
- Size with the open pi32v2 LLVM: about 11 KB of code, 47 KB of tables; about 6 KB of RAM a patch, 4 KB more for its
  chorus, 12 KB of scratch while a patch is set (to borrow, not to keep).
- Left out as in TracksDECK: mod matrix to virtual sync, pulse width, drive, LFO rates and envelope decays.
- To do before the firmware: macro movement (only what changed set again), denormals, sine and exp by copex.
