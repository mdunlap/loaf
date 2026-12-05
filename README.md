# LOAF for the OP-1 field

[LOAF BREAKER](https://github.com/FLEXOR-R/loaf-breaker) (FLEXOR's break chopper for the M-VAVE FM-1, built on
Laurens Profittlich's [CHOPPAH](https://github.com/profikid/fm1-break-choppah)) ported to the OP-1 field as an
[open-field](https://lap0573.github.io/open-field/) pack. It shows up as a sequencer called `loaf`. Pick it on the
drum, and the white keys chop a break in time with the tape, the black keys are LOAF BREAKER's performance pads, and
the break comes out of the drum, so you can record it to tape like anything else.

This is an unofficial port. It isn't made or endorsed by FLEXOR, profikid, open-field or Teenage Engineering.

## The files

| File | What | Needs |
| --- | --- | --- |
| `out/loaf.pack` (version 2) | The sequencer, its engine and 27 breaks (LOAF BREAKER's own, AMEN, THINK, APACHE, FUNKY DRUMMER, the best-known Amens) | open-field with `base.pack` |
| `out/loaf breaks 2.pack` | 36 more breaks from LOAF BREAKER's library | `loaf.pack`, loader N2 |
| `out/loaf breaks 3.pack` | 35 more | `loaf.pack`, loader N2 |

With all three you have LOAF BREAKER's whole 98-break library, ordered by tempo on the blue knob. `loaf.pack` alone fits
beside `base.pack` even on the older loader N1. The two extra packs need loader N2, the install page's default since
2026-11-26; the page tells you if your unit is still on N1.

## Install

1. Install open-field first if it isn't already on the OP-1 field: the [install page](https://lap0573.github.io/open-field/)
   and its [guide](https://github.com/LaP0573/open-field/blob/main/docs/guide.md). On a Mac that means Chrome,
   `python3` and `brew install libusb`.
2. Start the OP-1 normally, plug it in, open the install page in Chrome and click **connect**.
3. In the packs section click **+**, pick `out/loaf.pack` (and either or both `loaf breaks` packs), and send the change.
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
  runs a key comes in on the next 16th, held its slice loops, let go the break carries on; stopped, a key plays at once.
- **Black keys** are CHOPPAH's pads, as on LOAF BREAKER: **R8 R16 R32** (rolls), **REV**, **FRZ**, **HLF**, **VNL**
  (vinyl stop), **GAT**, **RND**, **FLT** (filter throw). With **SEL (shift)** held they are a second layer: **CHS**
  (CHAOS off / on), **KBR** (kill the break, on / off), **BTM** (BREAK TIME: NORMAL / HALF), **BSQ** (BRK SEQ off /
  on), and **REV FRZ HLF GAT RND FLT** latched (a press on, the next off).

### LOAF BREAKER's buttons on the OP-1 field (on LOAF's page)

| OP-1 field | LOAF BREAKER | What it does |
| --- | --- | --- |
| PLAY | PLAY | The loop on its own, and off. With REC held, or while the tape runs, PLAY is the tape's as ever (so REC + PLAY records, and the loop restarts with the tape) |
| STOP | – | Stops the loop, and the tape |
| shift | SEL | SEL + a knob: the page's second knobs; SEL + a black key: the SEL layer; SEL + 1–8: keep the pattern playing in that slot |
| ← / → (octave keys) | OCT− / OCT+ | The break's PITCH a semitone down / up; both together: back to 0 (0 at every start, as on LOAF BREAKER) |
| T1 | HOME | PERFORM; T1 again: CHAOS |
| T2 | SEQ | BRK SEQ: the pattern's K S H L lanes and FX row as they play, the 8 slots, BREAK TIME |
| T3 | EDIT | SOUNDS › BREAK: pitch, gate, level |
| T4 | LFO | MIX: level, filter |
| 1–8 | BRK SEQ's patterns | Slots: BREAK, AMEN, JUNGLE, TWO STEP, BREAKBEAT, HALFTIME, BREAKCORE, AMEN CUT to start; a pattern comes in at the next bar |
| lift / drop | ALGORITHM | The break before / after (by tempo; at the next bar) |
| scissors | CHS | CHAOS off / on |
| help | SEL tapped | The shortcuts card (help again: back) |

The knobs, by page (with SEL: the second line):

| Page | blue | ochre | grey | red |
| --- | --- | --- | --- | --- |
| HOME › PERFORM | BREAK | PATTERN | CHAOS | BRK FLT |
|  | PITCH | GATE | ROLLS | LEVEL |
| HOME › CHAOS | CHAOS | ROLLS | SEED | PATTERN |
| SEQ › BRK SEQ | PATTERN | BREAK TIME | CHAOS | BRK FLT |
| EDIT › BREAK | PITCH | GATE | LEVEL | BREAK |
| LFO › MIX | LEVEL | BRK FLT | GATE | BREAK TIME |

Knob clicks: on BREAK, RUN / STOP; on PATTERN, the pattern off and back; on CHAOS or SEED, the next SEED; on
BRK FLT, PITCH or BREAK TIME, back to the middle / 0 / NORMAL.

Not ported (LOAF BREAKER is much more than its break): the kick synth, the drums, SEQ's drum lanes, SONG, the FX
chain, ARP, SHRED's moves, SPLIT, the DUB throw.

## If it doesn't play

The line under the break's name says what LOAF sees: which instrument it is on (`DRUM ON`), where its sound goes out
(`OUT INSTR` at the drum's output, `OUT MASTER` at the master's input, `OUT -` nothing played yet) and the number of
the last button its page saw (`KEY 34`). In red: `SEQ: SWITCH LOAF ON` (no key or clock has reached it: pick it and
switch the sequencer on) or `NO SOUND: STAGES OFF` (the base refused its sound stages; the log says why, usually other
packs' stages taking the CPU budget). The install page's **save logs** button gets the logs: the lines that matter
begin with `loaf:`, `stage:`, `memory:` and `seq:`.

## What was tested

Built with open-field's own tools and its pinned Blackfin toolchain (open-xy `f10f6bd`), against open-field `8ea4efc` (base 56) and LOAF BREAKER `2c28756`.

On this computer:
- The engine (`src/loaf_engine.cpp`) runs on the host. At the break's own tempo the loop reproduces the break at
  30.6 dB SNR; the weak spots are the 2 ms crossfades at each slice, the same as LOAF BREAKER's. Keys, all ten pads,
  BRK SEQ presets and schemes, CHAOS and break changes were traced hit by hit. The slice roles match LOAF BREAKER's
  own (float) Slice Map on 1,539 of 1,568 slices (98.2 %).
- The pack's glue (`src/loaf.cpp`) runs on a 32-bit build (wasm) against stand-ins for the base: the sequencer's
  calls, the stage at the drum's output, knobs and clicks, bank decoding (all 98 breaks over about 300 frames, roughly 5 s, the chosen one
  first), the settings file, and the page (`build/glue/*.png`).
- The Blackfin build calls nothing but the base's helpers. No runtime division, floating point or `memcpy`.
- The stage's cost, estimated as open-xy's tooling does it, is about 8,000–13,000 instructions per 64-frame block;
  each of its two stages declares 30,000 cycles (90,000 of the base's 174,000 in all; the drum's counts twice), and a
  block is played in one of them only.
- The glue test runs without the base's run(ON) (keys and clock pulses wake LOAF), and with the drum's stage not
  called (the master's input plays every block): one block played per block, never two.
- The install page's own room count: `base.pack` + `loaf.pack` = 1,946,764 of N1's 2,031,616 bytes; all four packs
  4.3 MB of N2's 16 MB.

The buttons' numbers (REC 33, PLAY 34, STOP 35, the octave keys 36 and 37, lift 10, drop 11, scissors 12, the sound
slots 45 46 47 16 17 18 19 20) are not in open-field's documents: they are read from the XYZ pack's own key tables
(`ha1dcre/xyz-field`, which takes the same keys on its page). The page shows each button's number as it sees it.

**Not tested on an OP-1 field**: none of it has run on the unit yet. In particular the real cycle count, the page on
the device's screen and font, the key layout, the tape and MIDI timing, and whether the drum's stage output is what
the tape records.

## Building

```bash
./build.sh          # out/loaf.pack and the two packs of breaks
./build.sh host     # the engine's host tests and checks
```

`OPEN_FIELD` points at an open-field checkout with its toolchain (`open-xy/`; see its `docs/build.md`), and
`LOAF_BREAKER` at a LOAF BREAKER checkout, from which the bank (`tools/prep_breaks.py --all`, as its VST's bank) and the
pattern tables (`tools/extract_tables.py`) are made.

## Credits and licence

The engine is a port of LOAF BREAKER's `app/dsp/brk.c` (FLEXOR, on CHOPPAH by Laurens Profittlich), and like it is
under the MPL-2.0. Its BRK SEQ presets and SHRED schemes are LOAF BREAKER's tables, copied by
`tools/extract_tables.py`. The breaks are LOAF BREAKER's library: Cyberworm's Amens are royalty free, but the
records and FLEXOR's breaks are commercial recordings whose rights belong to their labels and artists (see
LOAF BREAKER's `breaks/README.md`). These packs are built for your own unit; think twice before publishing them.
