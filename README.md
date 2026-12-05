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
| `out/loaf.pack` | The sequencer, its engine and 27 breaks (LOAF BREAKER's own, AMEN, THINK, APACHE, FUNKY DRUMMER, the best-known Amens) | open-field with `base.pack` |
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

- **Pick it.** In drum mode, choose `loaf` in the sequencer list as you would `pattern` or `endless`, and switch the
  sequencer on. The sequencer screen becomes LOAF's page. It works on the synth too.
- **The loop** runs while the tape plays, from its first 16th when the tape starts. It also follows a MIDI clock. To run
  it without the tape, click the **blue** knob on LOAF's page (RUN / STOP).
- **White keys** play slices 1–14. While the loop runs, a key comes in on the next 16th; hold it and its slice loops;
  let go and the break carries on. Stopped, a key plays at once. The **octave** keys shift the white keys eight slices
  per octave, so every slice of a 16-slice break is under a key.
- **Black keys**, left to right, are LOAF BREAKER's pads: **R8 R16 R32** (rolls), **REV** (reverse), **FRZ** (freeze),
  **HLF** (half speed), **VNL** (vinyl stop), **GAT** (gate), **RND** (random slices), **FLT** (filter throw).
- **Knobs** on LOAF's page:

  | Knob | Turn | With shift | Click |
  | --- | --- | --- | --- |
  | blue | BREAK (98, by tempo; changes at the next bar) | PITCH ±12 | RUN / STOP without the tape |
  | ochre | PATTERN: the break as it is, BRK SEQ's 26 patterns, SHRED's 14 schemes | GATE | pattern off / back |
  | grey | CHAOS (hits swapped for others of the same role, reversed above 50) | ROLLS (snares in threes, hats in twos) | a new SEED |
  | red | FILTER (low-pass left, high-pass right) | LEVEL | filter back to the middle |

- The page shows the break with each slice's role (K kick, S snare, H hat, P other) as LOAF BREAKER hears it. The
  slice playing is lit, a held key's slice is blue and a roll's is red, along with the pads held and the slice under
  each white key.
- Settings are kept in `loaf.bin`, in a folder of the pack's that the computer doesn't see.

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
  it declares 40,000 cycles.
- The install page's own room count: `base.pack` + `loaf.pack` = 1,939,796 of N1's 2,031,616 bytes; all four packs
  4.3 MB of N2's 16 MB.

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
