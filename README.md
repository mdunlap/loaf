# LOAF for the OP-1 field

**Based on [LOAF BREAKER](https://github.com/FLEXOR-R/loaf-breaker) by FLEXOR.**

[LOAF BREAKER](https://github.com/FLEXOR-R/loaf-breaker) (FLEXOR's break chopper for the M-VAVE FM-1, built on
Laurens Profittlich's [CHOPPAH](https://github.com/profikid/fm1-break-choppah)) ported to the OP-1 field as an
[open-field](https://lap0573.github.io/open-field/) pack. It shows up as a sequencer called `loaf`. Pick it on the
drum, and the white keys chop a break in time with the tape, the black keys are LOAF BREAKER's performance pads, and
the break comes out of the drum, so you can record it to tape like anything else.

This is an unofficial port. It isn't made or endorsed by FLEXOR, profikid, open-field or Teenage Engineering.

**How to play it: [the manual](manual.md)**, with the screens. What each version brought: [changes.json](changes.json).

## The files

| File | What | Needs |
| --- | --- | --- |
| `out/loaf.pack` (version 12) | The sequencer, its engine and 27 breaks (LOAF BREAKER's own, AMEN, THINK, APACHE, FUNKY DRUMMER, the best-known Amens) | open-field with `base.pack`, loader N2 |
| `out/breaks 2.bin`, `3`, `4` | The other 71 breaks of LOAF BREAKER's library, 23–24 each, for loaf's folder on the unit | `loaf.pack` |
| `out/kicks.bin` | LOAF BREAKER's eleven built-in kicks (909, 909 DRIVE, TECHNO, EARLY HC, ROTTERDAM, INDUSTRIAL, TERROR, SPINE, GABBER, MILLENNIUM, DOOMCORE), 340 KB, for loaf's folder | `loaf.pack` |

One pack holds at most 2,031,616 bytes, and `loaf.pack` is 1.86 MB of it, so the rest of the library can't go
inside it. From version 12 the install page puts the four files in loaf's own folder (`user/pf/loaf/`) when it
installs loaf (its catalog entry lists them). The breaks aren't held in memory (5 MB, more than a unit full of packs
has to spare): at its first start loaf reads each bank file into its decoding cache and writes each break out as a
file of its own (`b2 07.bin`, 71 in all, 4.6 MB of the unit's disk, a break a frame: the page says FIRST START:
FILING THE BREAKS for a few seconds), then an index of them (`breaks.idx`). At every start after that it reads the
index and the kicks only, and a break's file (100 KB at most) as it is picked. Its working memory is 3.04 MB (2.57 MB
before). Without the files loaf runs with its own 27 breaks and no kicks. Versions 1 to 11 had them in four packs of their own,
`loaf breaks 2`, `3`, `4` and `loaf kicks`: loaf 12 still reads those when a file is missing, and they can be taken
off once loaf 12 is on.

The kicks are LOAF BREAKER's own: `tools/render_kicks.c` builds its kick synth (`app/dsp/kick.c` and the KICK EQ)
on the computer and records each built-in kick as a fresh FM-1 plays it, the preset's SYNTH, TAIL and EQ included
(1.0–1.5 s each, IMA ADPCM, 28–42 dB SNR). On the unit the kick picked is rendered again with your TUNE, DRIVE, TONE
and LENGTH into a buffer (in the frame function, a few frames' work), and the sound stage only plays that buffer, so
the kick costs the stage almost nothing.

With the files you have LOAF BREAKER's whole 98-break library, ordered by tempo. The breaks are at **44,100 Hz**,
the OP-1 field's own rate and the WAVs' own (LOAF BREAKER's FM-1 bank is at 22,050 Hz for its flash): the whole top
end, no resampling. They are IMA ADPCM, 4 bits a sample (6.4 MB; as 16-bit PCM it would be 25.6 MB); a look-ahead encoder (`tools/ima_encode.c`) makes it about 26 dB SNR against the
16-bit breaks, where the FM-1's bank is about 20–22 dB. On the unit a break is decoded when it is picked (and its
neighbours by tempo, ahead), into a cache of five: 2.3 MB of working memory.

`loaf.pack` needs loader N2, the install page's default since 2026-11-26 (it is 1.86 MB, more than fits beside the
base in N1's 2 MB).

## Install

1. Install open-field first if it isn't already on the OP-1 field: the [install page](https://lap0573.github.io/open-field/)
   and its [guide](https://github.com/LaP0573/open-field/blob/main/docs/guide.md). On a Mac that means Chrome,
   `python3` and `brew install libusb`.
2. Start the OP-1 normally, plug it in, open the install page in Chrome and click **connect**.
3. In the packs section click **add** on `loaf` and send the change: the page puts the pack on and the four files
   in its folder. (The **+** button takes a `.pack` file alone: loaf put on that way has its 27 breaks and no kicks.)
   Press **T1** on the OP-1 to confirm; it restarts.
4. If anything goes wrong at start-up, hold the **help** key while switching on: the unit starts without packs that
   once, and you can take `loaf` off again from the install page.

## Playing it

- **Pick it.** In drum mode hold **shift** and press the **sequencer** key, choose `loaf` with the blue knob and
  confirm with the sequencer key. The sequencer screen is then LOAF's page, and on it the OP-1's buttons are LOAF
  BREAKER's (below). It works on the synth too.
- **The loop** runs while the tape plays (from its first 16th when the tape starts), follows a MIDI clock, or runs on
  its own: **PLAY** on LOAF's page.
- **White keys** play slices 1–14; **SEL (shift) + the first two white keys** play slices 15 and 16. While the loop
  runs a key comes in on the next 16th, held it loops, let go the break carries on; stopped, a key plays at once.
- **Hold a white key and turn K1–K4** to set its loop, as on LOAF BREAKER, for that key and the break playing (each
  break keeps its own keys; a key with a loop of its own has a dot): **LENGTH** (1/8 of a slice … 16 slices, with the
  jungle chops 3/32, 3/16, 3/8; shown as music: 1/64 … 2 BARS), **PITCH** (−12 … +12), **MODE** (LOOP, PING-PONG,
  REVERSE, ONE SHOT), **DECAY** (each repeat fading to −40 dB in 25 ms … 2 s). **SEL** while the key is held puts it
  back (one slice, no pitch, LOOP, no decay). With two keys held the last one pressed has the knobs.
- **The kick** (T3: EDIT › KICK; T3 again: EDIT › BREAK): **KICK** (the eleven), **PATTERN** (OFF, 4/4, 4/4 PUSH with
  a kick before the bar, BREAK: with the break's own kicks, 2-STEP, HALF, 8THS, 16THS), **DUCK** (how far the
  break's bass goes down under each kick, back in ~180 ms: the break crossfaded towards itself through two 110 Hz
  high-passes, so its snares and hats stay; a press: OFF and back), **LEVEL**; with SEL **TUNE** (±12), **LENGTH**
  (FULL, 80 ms … 1 s), **TONE** (darker … OPEN), **DRIVE** (into a soft clip; OFF: the kick as LOAF BREAKER makes it). The page shows
  the kick's shape. Stopped, a turn of its sound plays it once; the blue knob's click plays it. **SEL + REV** is
  KIL: the kicks quiet and back (REV's own latch is its held K4). The kick plays while the loop runs (tape, MIDI clock
  or PLAY), on the tempo's 16ths, and goes out with the break.
- **STEP** (T2 again: SEQ › STEP) edits a BRK SEQ pattern lane by lane, as LOAF BREAKER's BRK SEQ editor. **Lift /
  drop** pick the lane (K S H L, the FX row: the picked one lit). **K1 TEMPLATE** fills the lane from the same lane of
  a built-in pattern (each detent the next one that has it: AMEN's kick, JUNGLE's snare, a scheme's FX row …), **K2
  HITS** spreads that many hits evenly over the lane (its click empties the lane), **K3 SHIFT** moves the lane a 16th
  later or earlier, **K4 STEP** is a cursor (its click puts the step under it on / off). With SEL: **LENGTH** (1–15,
  16, 32, 64 steps; longer repeats the lane), **RATE** (1/16 … 1/8 X3), **FX** (the effect the FX row's steps get:
  REVERSE, the rolls, RISE, RUSH, DIVE, OCT DOWN / UP, CUT, REST, STOP), **VARY**. **The 1–8 buttons** put the 8
  steps of the half bar the cursor is in on / off (marked over the lane); **← / →** go to the half bar before / after; the white keys play the slices as ever. The first edit of a pattern that isn't your own copies it into the first empty
  **MY 1–16** (it goes on at once, in the same place); after that the edits are that
  pattern's. MY 1–16 are saved, on the PATTERN knob after the schemes.
- **SHRED** (T1 a third time: HOME › SHRED) plays a breakcore move over the break: **MOVE** (SNARE RUSH, DRILL BURST,
  REVERSE, TAPE STOP, SLICE LOOP, 7/8 BAR, PITCH DIVE, GATE CHOP), **EVERY** (OFF, BY KEY, every 1/2/4/8/16 bars,
  RANDOM), **LENGTH** (AUTO, 1/4, 1/2, 1 BAR), **WHERE** (BAR END, BAR START, NEXT BEAT). **SEL + RND** is LOAF
  BREAKER's SHR key: the move at the end of this bar (or the next); held, K1–K4 are SHRED's four settings from any
  page. The page's second line says SHRED while a move plays. (RND's own latch is its held K4.)
- **Black keys** are CHOPPAH's pads, as on LOAF BREAKER: **R8 R16 R32** (rolls), **REV**, **FRZ**, **HLF**, **VNL**
  (vinyl stop), **GAT**, **RND**, **FLT** (filter throw). With **SEL (shift)** held they are a second layer: **CHS**
  (CHAOS off / on), **KBR** (kill the break, on / off), **BTM** (BREAK TIME: NORMAL / HALF), **BSQ** (BRK SEQ off /
  on), and **REV FRZ HLF GAT RND FLT** latched (a press on, the next off).
- **Hold a black key and turn K1–K4** to tune that pad, as on LOAF BREAKER (the cards show its settings while it is
  held, and they are saved):

| Pad held | K1 (blue) | K2 (ochre) | K3 (grey) | K4 (red) |
| --- | --- | --- | --- | --- |
| R8 / R16 / R32 | RATE (3/8 … 1/64, the triplets last; they start at 1/8, 1/16, 3/8) | BRK FLT | PITCH (a step a repeat) | DECAY (each repeat quieter) |
| REV | SPEED (x0.50–x2.00) | | | LATCH |
| FRZ | LENGTH (SLICE, 1/2, 1/4, 1/8) | PITCH | | LATCH |
| HLF | SPEED (x0.25–x0.75) | | | LATCH |
| VNL | | LATCH | STOP (0.25–16 beats) | SPIN UP (0.25–8 16ths) |
| GAT | RATE (1/8, 1/16, 1/32) | LENGTH (10–90 %) | | LATCH |
| RND | AMOUNT (the chance a step is random) | PITCH (random, ± semitones) | | LATCH |
| FLT | TARGET (LP 50 … HP 50; LOAF BREAKER's −0.92 is LP 46) | RESO (0–95 %) | SPEED (how fast it gets there) | LATCH |

  LOAF BREAKER's rolls have DRUM FLT on K3 and FLT has THRU on K4; there are no drums here, so K3 is the roll's pitch
  and K4 FLT's LATCH. The filter is LOAF BREAKER's: BRK FLT glides in about 80 ms, FLT throws it to its TARGET at its
  SPEED with its RESO, and lets go back to BRK FLT. Its peaks are rounded by a soft knee from 3/4 of full scale (LOAF
  BREAKER has a limiter there).

### LOAF BREAKER's buttons on the OP-1 field (on LOAF's page)

| OP-1 field | LOAF BREAKER | What it does |
| --- | --- | --- |
| PLAY | PLAY | The loop on its own, and off. With REC held, or while the tape runs, PLAY is the tape's as ever (so REC + PLAY records, and the loop restarts with the tape) |
| STOP | – | Stops the loop, and the tape |
| shift | SEL | SEL + a knob: the page's second knobs; SEL + a black key: the SEL layer |
| ← / → (octave keys) | OCT− / OCT+ | The break's PITCH a semitone down / up; both together: back to 0 (0 at every start, as on LOAF BREAKER); on STEP: the half bar before / after |
| T1 | HOME | PERFORM; T1 again: CHAOS, again: SHRED |
| T2 | SEQ | BRK SEQ: the pattern's K S H L lanes and FX row as they play, BREAK TIME; T2 again: STEP, the pattern's lanes to edit |
| T3 | EDIT | SOUNDS › KICK: the kick; T3 again: SOUNDS › BREAK: pitch, gate, level |
| T4 | LFO | MIX: level, filter, its resonance |
| 1–8 | Eight more effects | No SEL needed, in a row under the break, lit while on: CHS, KBR, BTM, KIL, BSQ, SHR (held: SHRED's knobs), LATCH (a black key stays on until pressed again; off: all let go), SEED (CHAOS's next variation). On STEP: the half bar's 8 steps |
| lift / drop | ALGORITHM | The break before / after (by tempo; at the next bar); on STEP: the lane above / below |
| scissors | CHS | CHAOS off / on |
| help | SEL tapped | The shortcuts card (help again: back) |

The knobs, by page (with SEL: the second line):

| Page | blue | ochre | grey | red |
| --- | --- | --- | --- | --- |
| HOME › PERFORM | BREAK | PATTERN | CHAOS | BRK FLT |
|  | PITCH | GATE | ROLLS | LEVEL |
| HOME › CHAOS | CHAOS | ROLLS | SEED | PATTERN |
| HOME › SHRED | MOVE | EVERY | LENGTH | WHERE |
| SEQ › BRK SEQ | PATTERN | BREAK TIME | CHAOS | BRK FLT |
| SEQ › STEP | TEMPLATE | HITS (click: none) | SHIFT | STEP (click: on / off) |
|  | LENGTH | RATE | FX | VARY |
| EDIT › KICK | KICK | PATTERN | DUCK (click: off / on) | LEVEL |
|  | TUNE | LENGTH | TONE | DRIVE |
| EDIT › BREAK | PITCH | GATE | LEVEL | BREAK |
| LFO › MIX | LEVEL | BRK FLT | RESO | BREAK TIME |

Knob clicks: on BREAK, RUN / STOP; on PATTERN, the pattern off and back; on CHAOS or SEED, the next SEED; on
BRK FLT, PITCH or BREAK TIME, back to the middle / 0 / NORMAL.

Not ported (LOAF BREAKER is much more than its break): the kick synth, the drums, SEQ's drum lanes, SONG, the FX
chain, ARP, SHRED's moves, SPLIT, the DUB throw.

## The sound's way out, and the CPU it takes

open-field gives all the packs' sound stages 174,000 cycles a block together, a stage at the instruments counting
twice, in the order of the packs' file names; a stage that would go over is left aside. So LOAF takes little: it plays
the break in one stage at the master's input (14,000 cycles declared) and puts each block into the drum's output (or
the synth's) a block later (1.45 ms) through a stage of 1,000 that only adds it, so that the break goes where the drum
goes, the tape included. If that one is not called, the master's stage adds the block itself. With XYZ (88,000) and
fantastico (70,000) on the unit, LOAF's 16,000 are the last of the 174,000: a pack sorting after `loaf` with a stage
(organ's clock, vu) is then left aside, and the log says so.

## If it doesn't play

The line under the break's name says what LOAF sees: which instrument it is on (`DRUM ON`), where its sound goes out
(`OUT INSTR` at the drum's output, `OUT MASTER` at the master's input, `OUT -` nothing played yet) and the number of
the last button its page saw (`KEY 34`). In red: `SEQ: SWITCH LOAF ON` (no key or clock has reached it: pick it and
switch the sequencer on) or `NO SOUND: THE CPU BUDGET OF STAGES IS FULL` (the base left its stage aside: other packs'
stages, before `loaf` by name, take the 174,000 cycles; the log names them). The install page's **save logs** button gets the logs: the lines that matter
begin with `loaf:`, `stage:`, `memory:` and `seq:`.

## What was tested

Version 11 (this one): on STEP the 1–8 buttons are the half bar's steps (the white keys play the slices again);
the glue test toggles steps with buttons 1 and 2 and holds a white key on STEP, which loops its slice.

Version 10: SEQ › STEP and MY 1–16. On the host the glue test opens STEP, makes HALFTIME MY 1 with a
white key (the slot keeps MY 1, the stage takes it at once without losing its place), fills the snare from TWO STEP's,
shifts it 3, sets the hat to 64 then 16 steps and 5 even hits, puts ROLL 1/16 on the FX row's quarters and ROLL 1/32
on two steps by cursor click and white key; the stage's lanes equal the page's after each edit. The settings file
(version 6, 5 KB when a MY pattern holds steps) is read back the same; versions 2-5's files still read. Address and
undefined-behaviour checks clean; the engine's own tests as before.

Version 9: the page's four knob cards sit in a manila folder whose tabs are all seven pages under the
T key that reaches them (T1 PERFORM CHAOS SHRED, T2 BRK SEQ (and STEP from version 10), T3 KICK BREAK, T4 MIX); the page on show is the front
tab, its T key's other pages just behind. A held white key, pad or SHR puts its knobs in an amber folder with its
name on the tab. The break's picture is 8 pixels shorter to make room. Only the drawing changed: the glue test's
pictures and its run (with the address and undefined-behaviour checks) are otherwise as version 8's.

Version 8: the kick. The eleven kicks rendered by LOAF BREAKER's own DSP (checked by numbers, not by ear:
lengths, peaks, SNR); on the host each rendered again with TUNE, DRIVE, TONE and LENGTH in parts, each PATTERN
counted over 8 bars (4/4: 4 a bar, 4/4 PUSH 5, 2-STEP and HALF 2, 8THS 8, 16THS 16), DUCK lowering the break, the
audition stopped; with the kick off the engine is bit for bit version 7's (45 runs). The glue test opens EDIT ›
KICK, turns its knobs, hears 4/4 with the loop, KIL, and reads the kick back from the settings file (version 5).
On the host a kick sounding every 16th costs the stage about 6 % more.

Version 7 (this one): the white keys' loops and SHRED's moves. On the host each move fired by its key plays its own
length (4 to 16 16ths), EVERY / LENGTH / WHERE as LOAF BREAKER's (`shred` scenario); a key held in each MODE, LENGTH,
PITCH and DECAY, playing and stopped (`keyloops`); every scenario under the address and undefined-behaviour sanitizers.
The glue test holds white keys and turns their knobs (two held: the last pressed has them; SEL puts the key back),
opens SHRED, fires SHR, and reads back the settings file (version 4: SHRED, and each break's keys by name; versions 2
and 3 still read).

Version 6 (this one): version 5's cheaper stage, and the held pads' knobs. On the host every setting was played at its
ends on three breaks (the `padset` scenario), the filter's stability checked at every cutoff and resonance (its
damping is held under Chamberlin's limit), all scenarios run under the address and undefined-behaviour sanitizers, and
the glue test holds FLT, R16 and REV and turns their knobs (the page's own knobs untouched; an older `loaf.bin` still
read). Version 5's engine is bit for bit version 4's (64 runs); version 6 differs where the filter is in use.

Version 5 against version 4, on the host (Blackfin instructions a block, estimated): the loop 7,993 → ~3,000,
filter 9,855 → ~5,500, CHAOS + BRK SEQ 9,260 → ~5,800, pads 11,625 → ~8,000. On the unit version 4 averaged about
24,000 cycles and peaked at 41,000 (the base switches a stage off after 8 calls in a second over 34,000).


Built with open-field's own tools and its pinned Blackfin toolchain (open-xy `f10f6bd`), against open-field `8ea4efc` (base 56) and LOAF BREAKER `2c28756`.

On this computer:
- The engine (`src/loaf_engine.cpp`) runs on the host. At the break's own tempo the loop reproduces the bank's break
  at 33.4 dB SNR (44.1 kHz; 30.6 dB with the 22.05 kHz bank); the weak spots are the 2 ms crossfades at each slice, the
  same as LOAF BREAKER's. Keys, all ten pads,
  BRK SEQ presets and schemes, CHAOS and break changes were traced hit by hit. The slice roles match LOAF BREAKER's
  own (float) Slice Map on 1,551 of 1,568 slices (98.9 %).
- The pack's glue (`src/loaf.cpp`) runs on a 32-bit build (wasm) against stand-ins for the base: the sequencer's
  calls, the stage at the drum's output, knobs and clicks, bank decoding (all 98 breaks over about 300 frames, roughly 5 s, the chosen one
  first, 49,152 samples a frame), the settings file, and the page (`build/glue/*.png`).
- The Blackfin build calls nothing but the base's helpers. No runtime division, floating point or `memcpy`.
- The stage's cost, estimated as open-xy's tooling does it, is about 9,500–14,000 instructions per 64-frame block;
  each of its two stages declares 30,000 cycles (90,000 of the base's 174,000 in all; the drum's counts twice), and a
  block is played in one of them only.
- The glue test runs without the base's run(ON) (keys and clock pulses wake LOAF), and with the drum's stage not
  called (the master's input adds every block): each block goes out once. Six breaks picked at once: each decoded as
  needed, the last one in at the bar.

On the unit (version 2, from its own log, read over USB with the install page's log commands): LOAF loaded, its page
took the keys and knobs, the sequencer got its keys and clock, but both stages were left aside (`the stages would take
more than 174000 cycles a block`): no block was played. Version 4 is made to fit what was left.
- The install page's own room count: `base.pack` and the four packs take about 7.5 MB of N2's 16,777,216 bytes (on the
  unit, with its other packs, about 3.6 MB stay free).

The buttons' numbers (REC 33, PLAY 34, STOP 35, the octave keys 36 and 37, lift 10, drop 11, scissors 12, the sound
slots 45 46 47 16 17 18 19 20) are not in open-field's documents: they are read from the XYZ pack's own key tables
(`ha1dcre/xyz-field`, which takes the same keys on its page). The page shows each button's number as it sees it.

**Not tested on an OP-1 field**: none of it has run on the unit yet. In particular the real cycle count, the page on
the device's screen and font, the key layout, the tape and MIDI timing, and whether the drum's stage output is what
the tape records.

## Building

```bash
./build.sh          # out/loaf.pack and the files for its folder (breaks 2-4.bin, kicks.bin)
./build.sh host     # the engine's host tests and checks
```

`OPEN_FIELD` points at an open-field checkout with its toolchain (`open-xy/`; see its `docs/build.md`), and
`LOAF_BREAKER` at a LOAF BREAKER checkout, from which the bank and the pattern tables (`tools/extract_tables.py`) are
made: `tools/prep_breaks.py --all --rate 44100 --pcm16` levels the library as LOAF BREAKER's firmware does,
`tools/ima_encode.c` makes it IMA ADPCM, and `tools/split_bank.py` cuts it into `loaf.pack`'s bank and the banks of
the files.

## Credits and licence

The engine is a port of LOAF BREAKER's `app/dsp/brk.c` (FLEXOR, on CHOPPAH by Laurens Profittlich), and like it is
under the MPL-2.0. Its BRK SEQ presets and SHRED schemes are LOAF BREAKER's tables, copied by
`tools/extract_tables.py`. The breaks are LOAF BREAKER's library: Cyberworm's Amens are royalty free, but the
records and FLEXOR's breaks are commercial recordings whose rights belong to their labels and artists (see
LOAF BREAKER's `breaks/README.md`).
