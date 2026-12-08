# LOAF

Based on [LOAF BREAKER](https://github.com/FLEXOR-R/loaf-breaker) by FLEXOR.

LOAF is LOAF BREAKER, FLEXOR's break chopper for the M-VAVE FM-1, rebuilt as a sequencer for the OP-1 field. The white keys chop a break in time with the tape, the black keys are LOAF BREAKER's performance pads, and its own gabber and hardcore kicks can play underneath.

![LOAF's page: HOME PERFORM with AMEN10 looping on the tape](manual/perform.png)

## Install

1. On the install page pick **loaf**. From version 12 it brings the whole 98-break library and the kicks with it (before, add **loaf kicks** and **loaf breaks 2**, **3** and **4**).
2. Send the change and press `T1` on the OP-1 to confirm. It restarts.

**loaf** alone has 27 breaks: LOAF BREAKER's own, AMEN, THINK, APACHE, FUNKY DRUMMER and the best-known Amens. The breaks are at 44.1 kHz, ordered by tempo.

> If anything goes wrong at start-up, hold `help` while switching on: the unit starts once without packs, and you can take loaf off on the install page.

## Start in five minutes

1. In drum mode hold `shift` and press the `sequencer` key. Pick **loaf** with `blue` and confirm with the `sequencer` key. The sequencer screen is now LOAF's page. It works on a synth too.
2. Press `PLAY`: the break loops at the unit's tempo. It also runs while the tape plays, or from a MIDI clock.
3. Press the white keys: each plays a slice on the next 16th. Hold one and it loops.
4. Hold a black key for a pad: rolls, reverse, freeze, half speed, vinyl stop, gate, random, filter throw.
5. Turn `ochre` (PATTERN) for a pattern, `lift` or `drop` for the break before or after. Both come in at the next bar.
6. Press `T3` for the kick, turn `ochre` to **4/4** and `blue` to pick one: ROTTERDAM, GABBER, TERROR and eight more.

> Lost? `help` shows the shortcuts card; `help` again closes it.

## The buttons on LOAF's page

On LOAF's page the OP-1 field's buttons are LOAF BREAKER's; everywhere else they do what the OP-1 always does.

| Button | What it does |
| --- | --- |
| `PLAY` | Starts and stops the loop on its own. With `REC` held, or while the tape runs, it stays the tape's |
| `STOP` | Stops the loop and the tape |
| `shift` | LOAF BREAKER's SEL: the second knobs, the pads' SEL layer |
| `<` `>` | The break's pitch a semitone down or up; both together: back to 0 |
| `T1` | HOME: PERFORM, again CHAOS, again SHRED |
| `T2` | SEQ: BRK SEQ, again STEP |
| `T3` | EDIT: KICK, again BREAK |
| `T4` | LFO: MIX |
| `1` to `8` | Eight more effects, no `shift` needed: CHS, KBR, BTM, KIL, BSQ, SHR, LATCH, SEED (see below). On STEP: the half bar's 8 steps |
| `lift` `drop` | The break before or after, by tempo, at the next bar |
| `scissors` | CHAOS off and back on |
| `help` | The shortcuts card |

![The shortcuts card](manual/help.png)

## Reading the screen

From the top: the break's name (with a `>` while it waits for the bar line), the page, and what drives the loop (TAPE, MIDI, RUN or STOP) with its 16th. Then the break with its 16 slices and each slice's role (K kick, S snare, H hat, P percussion), the pads, the white keys and their slices.

At the bottom the four knob cards sit in a folder. Its tabs are every page, grouped under the T key that reaches it: the page you are on is the front tab, the other pages of the same T key stand just behind it. A card is lit when its setting is doing something.

While you hold a white key, a pad or SHR, the folder turns amber and its tab names what you hold: the knobs are then that key's.

## White keys: slices

The white keys play slices 1 to 14; `shift` with the first two white keys plays slices 15 and 16.

- **Playing:** a key comes in on the next 16th. Held, it loops; let go and the break carries on from there.
- **Stopped:** a key plays at once.
- **Several held:** the last one pressed loops; let it go and the lowest still held takes over.

## A key's own loop

Hold a white key and turn the knobs to set its loop, for that key and the break playing. Each break keeps its own keys, and a key with a loop of its own shows an amber dot.

- `blue`: LENGTH, 1/8 of a slice to 16 slices, with the jungle chops 3/32, 3/16 and 3/8 (shown as music: 1/64 to 2 BARS)
- `ochre`: PITCH, -12 to +12
- `grey`: MODE, LOOP, PING-PONG, REVERSE or ONE SHOT
- `orange`: DECAY, each repeat fading in 25 ms to 2 s

Press a knob while the key is held to put that one back (the `ochre` knob: PITCH to 0). Press `shift` while the key is held to put them all back: one slice, no pitch, LOOP, no decay.

![Key 5 held: two slices, 3 semitones down, PING-PONG, 64 ms decay](manual/key-held.png)

## Black keys: the pads

From the left: **R8 R16 R32** (rolls), **REV**, **FRZ** (freeze), **HLF** (half speed), **VNL** (vinyl stop), **GAT** (gate), **RND** (random slices), **FLT** (filter throw). Each acts while held; hold one and turn the knobs to tune it.

| Pad | While held | Its knobs, blue to orange |
| --- | --- | --- |
| R8 R16 R32 | Rolls the slice playing (at 1/8, 1/16 and 3/8 to begin with; 3/16 and longer jump back to repeat what just played) | RATE (3/8 to 1/64, triplets), BRK FLT, PITCH a repeat, DECAY |
| REV | Plays backwards | SPEED x0.50 to x2.00, -, -, LATCH |
| FRZ | Freezes the slice into a loop | LENGTH, PITCH, -, LATCH |
| HLF | Half speed | SPEED x0.25 to x0.75, -, -, LATCH |
| VNL | Vinyl stop, spins up when let go | -, LATCH, STOP 0.25 to 16 beats, SPIN UP |
| GAT | Gates the break in time | RATE, LENGTH 10 to 90 %, -, LATCH |
| RND | Random slices | AMOUNT, PITCH (random, +/- semitones), -, LATCH |
| FLT | Throws the filter | TARGET (LP 50 to HP 50), RESO, SPEED, LATCH |

LATCH keeps the pad on after you let go. Press a knob while the pad is held to put that setting back (a PITCH to 0). The pads' settings are saved.

## 1 to 8: eight more effects

The row under the break shows them, lit while on. One finger each, no `shift`:

| Button | Effect | What it does |
| --- | --- | --- |
| `1` | CHS | CHAOS off and back on |
| `2` | KBR | Kills the break, and back |
| `3` | BTM | BREAK TIME: NORMAL or HALF |
| `4` | KIL | The kicks quiet, and back |
| `5` | BSQ | BRK SEQ off (the break as it is), and back |
| `6` | SHR | Fires SHRED's move at the end of the bar; held, the knobs are SHRED's |
| `7` | LATCH | While on, a black key stays on when you let go, until you press it again. `7` again lets them all go |
| `8` | SEED | CHAOS's next variation |

> SHR with one hand: hold `6` and turn the knobs with the other.

On SEQ › STEP the buttons are the half bar's steps instead, and the row is not shown.

![R16 held: rolling at 1/32, each repeat 2 semitones up and 30 % quieter](manual/r16-held.png)

![FLT held: a low-pass at 50 with 75 % resonance](manual/flt-held.png)

## The SEL layer

Hold `shift` and press a black key for its second job. The pads row shows the SEL names, lit when on. Most of them are also on `1` to `8`, without `shift`.

| Black key | With shift | What it does |
| --- | --- | --- |
| R8 | CHS | CHAOS off and back on |
| R16 | KBR | Kills the break, and back |
| R32 | BTM | BREAK TIME: NORMAL or HALF |
| REV | KIL | The kicks quiet, and back |
| FRZ HLF GAT FLT | Latch | That pad on, and off |
| VNL | BSQ | BRK SEQ off (the break as it is), and back |
| RND | SHR | Fires SHRED's move at the end of the bar; held, the knobs are SHRED's |

![shift held: the SEL layer on the pads row](manual/sel.png)

## HOME: PERFORM and CHAOS

`T1` opens PERFORM; `T1` again opens CHAOS.

- `blue`: BREAK, the breaks by tempo (its click starts and stops the loop)
- `ochre`: PATTERN, the break as it is, BRK SEQ's presets, SHRED's schemes and your MY patterns (its click: the pattern off and back)
- `grey`: CHAOS, OFF to 100
- `orange`: BRK FLT, low-pass 50 to high-pass 50 (its click: back to 0)

With `shift`: PITCH, GATE, ROLLS, LEVEL.

CHAOS swaps hits for others of the same role (kick for kick, snare for snare), reversed from 50 up. ROLLS adds snares rolled in three and hats in two. On the CHAOS page the knobs are CHAOS, ROLLS, SEED (which variation: the same seed gives the same chaos every loop) and PATTERN.

![HOME CHAOS at 40 over HALFTIME](manual/chaos.png)

## HOME: SHRED

`T1` a third time. SHRED plays a breakcore move over the break.

- `blue`: MOVE, SNARE RUSH, DRILL BURST, REVERSE, TAPE STOP, SLICE LOOP, 7/8 BAR, PITCH DIVE, GATE CHOP
- `ochre`: EVERY, OFF, BY KEY, every 1, 2, 4, 8 or 16 bars, RANDOM
- `grey`: LENGTH, AUTO, 1/4, 1/2 or 1 BAR
- `orange`: WHERE, BAR END, BAR START or NEXT BEAT

`shift` + `RND` (SHR) fires the move at the end of this bar or the next. Held, the knobs are SHRED's from any page. `6` does the same with one finger. SHRED starts as SNARE RUSH, BY KEY, so SHR works straight away; the page says SHRED in amber while a move plays.

![HOME SHRED](manual/shred.png)

## SEQ: BRK SEQ

`T2`. A pattern decides which slice plays on each 16th, from the break's own kicks, snares and hats: the page shows its K S H L lanes and FX row as they play.

- `blue`: PATTERN
- `ochre`: BREAK TIME, NORMAL or HALF
- `grey`: CHAOS
- `orange`: BRK FLT

PATTERN (here, or the ochre knob on HOME › PERFORM) picks the pattern; it comes in at the next bar.

![SEQ BRK SEQ playing HALFTIME](manual/brkseq.png)

## SEQ: STEP, your own patterns

`T2` again. Here you edit a pattern lane by lane, starting from templates rather than step by step.

`lift` and `drop` pick the lane: K, S, H, L (the break's own slice) or FX. The lane picked has its letter lit.

- `blue`: TEMPLATE, fills the lane from the same lane of a built-in pattern: AMEN's kick, JUNGLE's snare, a scheme's FX row
- `ochre`: HITS, that many hits spread evenly over the lane (its click empties the lane)
- `grey`: SHIFT, the whole lane a 16th later or earlier
- `orange`: STEP, a cursor along the lane (its click puts the step under it on or off)

With `shift`: LENGTH (1 to 15, 16, 32 or 64 steps), RATE, FX (what the FX row's steps get: REVERSE, the rolls, RISE, RUSH, DIVE, OCT DOWN, OCT UP, CUT, REST, STOP) and VARY.

`1` to `8` put the 8 steps of the half bar the cursor is in on or off: that half bar is marked over the lane. `<` and `>` go to the half bar before or after. The white keys keep playing slices.

> The first edit of a built-in pattern copies it into your first empty MY pattern (MY 1 to MY 16), in at once without losing its place. Your MY patterns are saved and sit after the schemes on PATTERN.

![SEQ STEP editing MY 1, the FX lane picked](manual/step.png)

## EDIT: KICK

`T3`. LOAF BREAKER's eleven kicks under the break: 909, 909 DRIVE, TECHNO, EARLY HC, ROTTERDAM, INDUSTRIAL, TERROR, SPINE, GABBER, MILLENNIUM and DOOMCORE. They come with loaf, in its folder (version 12; before, in **loaf kicks**); without them the page says NO KICKS.

- `blue`: KICK (its click plays it)
- `ochre`: PATTERN, OFF, 4/4, 4/4 PUSH, BREAK (with the break's own kicks), 2-STEP, HALF, 8THS, 16THS
- `grey`: DUCK, how far the break's bass goes down under each kick, so the kick has the low end to itself; the snares and hats stay as they are. Press it for OFF, again to bring it back
- `orange`: LEVEL

With `shift`: TUNE (-12 to +12), LENGTH (80 ms to 1 s), TONE (darker to OPEN), DRIVE (into a soft clip).

The kick plays while the loop runs, on the tempo's 16ths, and goes out with the break. Stopped, turning its sound plays it once. `shift` + `REV` (KIL) mutes the kicks and brings them back.

![EDIT KICK: INDUSTRIAL on 4/4, DUCK 60](manual/kick.png)

## EDIT: BREAK and LFO: MIX

`T3` again opens BREAK: PITCH, GATE (how much of each slice sounds), LEVEL and BREAK.

`T4` opens MIX: LEVEL, BRK FLT, RESO (the filter's resonance) and BREAK TIME.

The filter is LOAF BREAKER's DJ filter: one knob from low-pass through off to high-pass, gliding so a turn never clicks. The FLT pad throws it to its own target while held and glides back.

![LFO MIX with the filter's resonance](manual/mix.png)

## What is saved

LOAF keeps its settings in its own folder, about 1.5 s after a change: the break, PATTERN, CHAOS, ROLLS, SEED, GATE, BRK FLT, RESO, LEVEL, BREAK TIME, every pad's settings, SHRED, the kick's settings, each break's white-key loops and your MY patterns.

PITCH starts at 0 every time, as on LOAF BREAKER, and the pads' latches start off.

## Troubleshooting

The line under the break's name says what LOAF sees; problems show there in red.

| You see | What to do |
| --- | --- |
| SEQ: SWITCH LOAF ON | Pick loaf in the sequencer list and switch the sequencer on |
| NO SOUND: THE CPU BUDGET OF STAGES IS FULL | Packs before loaf by name take the sound budget: remove one with a big sound stage |
| Sound stops until a restart | The base switched LOAF's sound off for running over its budget: restart, and send the log to the author |
| NO KICKS: KICKS.BIN IS NOT THERE | Install loaf again from the install page: it puts the kicks in loaf's folder |
| A break name with > that stays | It is still being decoded, or waits for the bar line |

The install page's **save logs** button saves the unit's logs; LOAF's lines begin with loaf:, stage:, memory: and seq:.

## Credits

- LOAF BREAKER by FLEXOR, MPL-2.0: the engine, the pads, the patterns, SHRED and the kicks are ported from it.
- CHOPPAH by Laurens Profittlich, which LOAF BREAKER is built on.
- open-field by LaP0573, which LOAF runs on.

LOAF's code is MPL-2.0, like LOAF BREAKER's. Cyberworm's Amens are royalty free; the records and FLEXOR's breaks are commercial recordings whose rights belong to their labels and artists. The screens in this manual are LOAF's own drawing code run on a computer; on the unit the OP-1 draws its own font.
