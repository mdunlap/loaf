// SPDX-License-Identifier: MPL-2.0
// LOAF for the OP-1 field: LOAF BREAKER's break chopper as an open-field pack. A sequencer named `loaf` in the
// sequencer list (pick it on the drum, or the synth), whose sound comes from an audio stage at that instrument's
// output: the break, cut into slices, played in time with the unit's tempo and tape.
//
// What the owner meets:
//   the white keys play slices 1-14 (the octave keys move them along, eight slices an octave, so that every slice of a
//     longer break is under a key): while the loop runs a key begins at the next 16th, held it loops its slice, let
//     go the loop takes over again; stopped, a key plays at once;
//   the black keys are LOAF BREAKER's pads, left to right R8 R16 R32 (rolls) REV FRZ HLF VNL (tape stop) GAT RND FLT;
//   the loop runs while the tape plays (from its first 16th when the tape starts), with a MIDI clock, or on its own
//     (PLAY on its page, or a click of the blue knob);
//   its page (the sequencer's screen): the break and its slices with their roles, the pads, the keys, the pattern
//     slots, and four knobs: blue BREAK, ochre PATTERN (the break as it is, BRK SEQ's presets and SHRED's schemes), grey
//     CHAOS, red FILTER; with shift PITCH, GATE, ROLLS, LEVEL. Clicks: blue RUN / STOP, ochre the pattern off and back,
//     grey a new SEED, red the filter back to the middle;
//   the unit's other keys on its page (as the XYZ pack takes them): 1-8 eight more effects, the SEL layer's without SEL
//     (CHS KBR BTM KIL BSQ SHR, LATCH: the black keys stay on, SEED: CHAOS's next variation; STEP: its steps), PLAY the loop on its own and back (REC held: the tape's, to record), STOP
//     the loop and the tape, T1 HALF TIME, T2 KILL (held), T3 / T4 the break before / after, scissors CHAOS off / on;
//   its settings kept in loaf.bin, in a folder the computer does not see.
//
// The sound: a stage at the instrument's output (the drum's, so that it goes where the drum goes), and one at the
// master's input that plays a block only when the instrument's stage was not called since its own last call, so the
// break is heard whether or not the firmware runs the instrument's place while the instrument itself is quiet.
//
// Threads. `key` (any thread, the audio thread among them), `run` and `tick` only write words and put keys into a
// queue under op1f_mask; the stage (audio thread) owns the engine and takes the queue and the settings at the start
// of each block; the frame function decodes the bank, turns the knobs into settings, paints and writes the file.
#include "build_r6e_card.h"
#include "loaf_engine.h"
#include "loaf_config.h"                                  // build.sh: LOAF_MEMORY_BYTES, the memory ask's size

using namespace lb;
#ifndef __bfin__
typedef long long i64;                                    // (the host tests' saturating add only)
#endif

extern "C" const Op1fCard op1f_card_loaf OP1F_NAMED("op1f_card_loaf");
#ifndef OP1F_HOST
extern "C" const unsigned char loaf_bank[] OP1F_NAMED("loaf_bank");          // loaf_bank.s: LOAF BREAKER's bank
// the packs of more breaks of versions 1 to 11 (`loaf breaks 2` ...), when one is still on the unit: optional names,
// each read only when its file (FILE_NAME) is not there
extern "C" const unsigned char __attribute__((weak)) loaf_bank_2[] OP1F_NAMED("loaf_bank_2");
extern "C" const unsigned char __attribute__((weak)) loaf_bank_3[] OP1F_NAMED("loaf_bank_3");
extern "C" const unsigned char __attribute__((weak)) loaf_bank_4[] OP1F_NAMED("loaf_bank_4");
extern "C" const unsigned char __attribute__((weak)) loaf_bank_5[] OP1F_NAMED("loaf_bank_5");
static const unsigned char* const BANKS[5] = {&loaf_bank[0], &loaf_bank_2[0], &loaf_bank_3[0], &loaf_bank_4[0], &loaf_bank_5[0]};
// LOAF BREAKER's eleven built-in kicks (tools/render_kicks.c), IMA ADPCM: "KCK1", the count, a slot each (name[12],
// samples, offset), the codes. In kicks.bin in loaf's folder; versions 1 to 11 had them in loaf kicks.pack
extern "C" const unsigned char __attribute__((weak)) loaf_kicks[] OP1F_NAMED("loaf_kicks");
#define KICKS_PACK (&loaf_kicks[0])
#else
extern const unsigned char* host_banks[5];                // the host tests' stand-ins (host/glue_test.cpp)
extern const unsigned char* host_kicks;
#define BANKS host_banks
#define KICKS_PACK host_kicks
#endif
// Version 12: the breaks past loaf's own 27 and the kicks are files the install page puts in loaf's folder with the
// pack (its entry's `files`): one pack holds at most 0x1f0000 bytes, and these were four packs of their own before.
// The kicks (340 KB) are read whole at the start. The breaks are not kept in memory (5 MB: more than a unit full of
// packs has to spare): at loaf's first start each bank file is read into the cache's places, its slot table kept and
// each of its breaks written out as a file of its own ("b2 07.bin": bank 2, break 7), one a frame, then an index
// (breaks.idx: the slot tables and each bank file's FNV-1a); at each start after that the index alone is read, and a
// break's file (100 KB at most) is read as its decoding begins. A bank file not there leaves loaf its own 27 breaks,
// or what an older pack of breaks still gives (the weak names above).
enum { FILE_BANKS = 3, BANK_MOST_BREAKS = 32, TABLE_ROOM = 16 + 168 * BANK_MOST_BREAKS, INDEX_HEAD = 64 };
static const char* const BANK_FILE[FILE_BANKS] = {"breaks 2.bin", "breaks 3.bin", "breaks 4.bin"};
static const char KICKS_FILE[] = "kicks.bin";
static const char INDEX_FILE[] = "breaks.idx";
static const u32 BANK_HASH[FILE_BANKS] = {LOAF_HASH_2, LOAF_HASH_3, LOAF_HASH_4};   // build.sh: each file's FNV-1a
static const unsigned char* KICKS;                        // the kicks read, or 0
static i32 clampi(i32 v, i32 lo, i32 hi) { return v < lo ? lo : v > hi ? hi : v; }
static u32 rd32b(const u8* q) { return q[0] | q[1] << 8 | q[2] << 16 | (u32)q[3] << 24; }
static u32 kick_count() {
    const u8* k = KICKS;
    if (!k || rd32b(k) != 0x314B434Bu) return 0;
    u32 n = rd32b(k + 4);
    return n <= 16u ? n : 0u;
}
static const char* kick_name(u32 i) { return (const char*)(KICKS + 8u + 20u * i); }   // (12 bytes, 0-padded)

enum { ASK_SEQ = 0, ASK_MEMORY = 1, ASK_MASTER = 2, ASK_INST = 3, FOLDER = 0 };
enum { HOSTS = 2, BREAKS_MOST = 112, RING = 64 };
enum { FRAME_LEVEL_4 = 40, INPUT_LEVEL_4 = 40, TICK_LEVEL_5 = 32, KEY_LEVEL_5 = 32, BLOCK_LEVEL_6 = 36 };
enum { BANK_MAGIC = 0x31424843u /* "CHB1" */, SLOT_BYTES = 168 };
enum { EV_KEY = 1, EV_BREAK = 2, EV_RUN = 3 };
// the settings file: version 2's 24 words, the pads' settings from word 20 (version 3), SHRED in word 44 and from word
// 48 the white keys' loops of the breaks that have some, a record each: the name (3 words), 16 keys (version 4); the
// kick in words 45-47 (version 5); after the keys' records' room MY 1-16, 28 words each (version 6, written when one
// holds steps)
enum { FILE_MAGIC = 0x464f414cu /* "LOAF" */, FILE_VERSION = 7, SLOTS = 8, FILE_PS = 20, FILE_SHRED = 44, FILE_KICK = 45, FILE_KEYS = 48,
       KEY_RECORD = 3 + 16, KEY_RECORDS = 40, FILE_MY = FILE_KEYS + 1 + KEY_RECORDS * KEY_RECORD, MY_RECORD = 28,
       FILE_WORDS = FILE_MY + MY_N * MY_RECORD };
static_assert(FILE_PS + PS_N <= FILE_SHRED, "the pads' settings fit the file");
enum { KNOB_CLICK = 54, SETTLE_MS = 1500 };
// the unit's keys as the firmware numbers them (the base's header: 0 help, 6-9 T1-T4, 54-57 the knobs' clicks; the
// others as the XYZ pack takes them on its page: 10 lift, 11 drop, 12 scissors, 33 REC, 34 PLAY, 35 STOP, 36 / 37 the
// octave keys, 38 shift, the sound slots 1-8 below)
enum { K_SHIFT = 38, K_HELP = 0, K_T1 = 6, K_T2 = 7, K_T3 = 8, K_T4 = 9, K_LIFT = 10, K_DROP = 11, K_CUT = 12, K_REC = 33, K_PLAY = 34,
       K_STOP = 35, K_LEFT = 36, K_RIGHT = 37 };
// the pages, as LOAF BREAKER's domains: T1 HOME (PERFORM, CHAOS, SHRED), T2 SEQ (BRK SEQ, STEP), T3 EDIT (the kick,
// the break), T4 LFO (MIX)
enum { PG_PERFORM, PG_CHAOS, PG_SHRED, PG_BRKSEQ, PG_STEP, PG_KICK, PG_BREAK, PG_MIX, PAGES };
// the SEL layer of the black keys (shift held): LOAF BREAKER's CHS, KBR, BTM, BSQ and the pads' LATCHes
enum { SL_CHS, SL_KBR, SL_BTM, SL_LATCH, SL_BSQ, SL_SHR, SL_KIL };
// (RND's own LATCH is its held K4: SEL + RND is SHR, SHRED's move, as LOAF BREAKER's black key SHR)
// (REV's latch is its held K4 too: SEL + REV is KIL, the kicks quiet and back, as LOAF BREAKER's KIL key)
static const u8 SEL_LAYER[10] = {SL_CHS, SL_KBR, SL_BTM, SL_KIL, SL_LATCH, SL_LATCH, SL_BSQ, SL_LATCH, SL_SHR, SL_LATCH};
static const u8 SLOT_KEY[SLOTS] = {45, 46, 47, 16, 17, 18, 19, 20};
static const u8 SLOT_FIRST[SLOTS] = {PAT_BREAK, PAT_PRE + 0, PAT_PRE + 2, PAT_PRE + 1, PAT_PRE + 3, PAT_PRE + 4, PAT_NEW + 5, PAT_SCH + 0};
//                                   BREAK      AMEN         JUNGLE       TWO STEP     BREAKBEAT    HALFTIME     BREAKCORE    AMEN CUT

static const char LOG_FILE[] = "op1f/loaf.cpp";
static const char SAVED[] = "loaf.bin";

// ---------------------------------------------------------------- shared between the threads

struct Ev { u8 kind, a, b, c; };
static Ev ring[RING];
static volatile u32 ring_head, ring_tail, ring_lost;      // keys and the rest: put under op1f_mask, taken by the stage

static volatile u32 run_on[HOSTS];                        // `run`: the sequencer on for that instrument
static volatile u32 run_host = 0xff;                      // the instrument it was switched on for last
static volatile u32 pad_mask;                             // the black keys held, a bit a pad
static volatile u32 free_run;                             // the blue knob's click: run without the tape
static volatile u32 tick_clock, ticks, jumps;             // `tick`: the clock's source, pulses seen, restarts seen
static volatile u32 kill_latch;                           // SEL + R16 (KBR): the break silent, on and off
static volatile u32 pad_latch;                            // SEL + a pad: latched on, a bit a pad
static volatile u32 latch_mode;                           // 7 (LATCH): a black key's press latches it on, the next lets go
static volatile u32 sel_presses[10];                      // SEL + a black key: counts the frame function reads (CHS BTM BSQ)
static volatile u32 sel_down;                             // the black keys whose down was a SEL press, a bit a key
static volatile u32 pad_focus = 0xff;                     // the pad pressed last: while held, the knobs are its (LOAF BREAKER)
static volatile u32 pad_turned[PADS * 4];                 // its knobs' detents, by pad and knob
static volatile u32 white_focus = 0xff;                   // the white key pressed last, still held: its slice (K1-K4 its loop)
static volatile u32 white_held, focus_white;              // the white keys held (a bit a slice); 1: the last key pressed was white
static volatile u32 key_turned[KEYS * 4];                 // the held white key's knobs' detents, by slice and knob
static volatile u32 key_resets;                           // SEL with a white key held: its loop back to the defaults
static volatile u32 shr_down, shr_turned[4];              // SEL + RND held (SHR): K1-K4 SHRED's settings
static volatile u32 step_mode, step_keys[8];              // SEQ › STEP on show: the 1-8 buttons its half bar's steps
static u32 frames_seen;                                   // (the frame function's count)
static volatile u32 kick_kill;                            // KIL (SEL + REV): the kicks quiet
static u8 white_slice_of[24] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
static volatile u32 rec_held;                             // REC held (watched on the page): PLAY then goes to the tape
static volatile u32 woken;                                // keys and pulses that told of the sequencer before `run` did

static Params params;                                     // the frame function's; copied by the stage under op1f_mask
static volatile u32 params_seq;

// the stage's view, for the page (single words)
static volatile i32 st_step = -1, st_slice = -1, st_key = -1, st_roll = -1;
static volatile u32 st_nsteps, st_pos, st_pads, st_running, st_tape = 256, st_break = 0xff, st_blocks, st_clipped;
static volatile u32 st_why;                               // why the loop runs: 1 tape, 2 MIDI, 3 its own
static volatile u32 st_where;                             // where the last block went out: 1 the instrument, 2 the master
static volatile u32 st_pending = 0xff;                    // the break waiting for the bar line, 0xff none
static volatile u32 st_moving;                            // a SHRED move playing
static volatile u32 st_inst_calls, st_master_calls;       // the stages' calls, for the page's line

// the bank, decoded into working memory by the frame function
// the bank: every break's slot read at the start; its audio decoded into one of CACHE places of the working memory when
// it is picked (or is a neighbour of the one picked), a place taken back from a break that is neither playing, waiting
// for the bar line, picked, nor just asked for
enum { CACHE = LOAF_CACHE_BREAKS };
static Break breaks[BREAKS_MOST];
static u32 keysets[BREAKS_MOST][KEYS];                    // each break's own white keys (LOAF BREAKER: each break its own)
static volatile u32 ready[BREAKS_MOST];                   // 1: decoded in a place of the cache, its roles heard
static u8 place_of[BREAKS_MOST];                          // its place in the cache, 0xff none
static u8 roles_heard[BREAKS_MOST];
static u32 nbreaks, bank_ok, decoded;
static const u8* adpcm_of[BREAKS_MOST];                   // each break's IMA ADPCM, in its bank; 0: in a file of its own
static u8 file_bank[BREAKS_MOST], file_brk[BREAKS_MOST];  // that file: "b<bank> <break>.bin"
static u8 bad[BREAKS_MOST];                               // its file could not be read: not offered for decoding again
static u32 cache_brk[CACHE], cache_used[CACHE], cache_clock;   // each place's break (0xff none), when it was last wanted
static u8 order[BREAKS_MOST];                             // the breaks by tempo: the blue knob's round
static u32 banks_found;

// a key or a pulse of the clock from an instrument tells that `loaf` plays there: the base says run(ON) only as its
// screen is entered (and the firmware may stop the player, at the tape's stop, without the screen being entered again)
static inline void wake(u32 host) {
    if (host >= (u32)HOSTS) return;
    if (run_host != host) run_host = host;
    if (!run_on[host]) {
        run_on[host] = 1;
        woken = woken + 1u;
    }
}

static void push(u32 kind, u32 a, u32 b, u32 c) {
    u32 was = op1f_mask();
    if (ring_tail - ring_head < (u32)RING) {
        Ev* e = &ring[ring_tail & (RING - 1)];
        e->kind = (u8)kind;
        e->a = (u8)a;
        e->b = (u8)b;
        e->c = (u8)c;
        ring_tail = ring_tail + 1u;
    } else {
        ring_lost = ring_lost + 1u;
    }
    op1f_unmask(was);
}

// ---------------------------------------------------------------- the sequencer's calls

// key 0..23 from the left (F to E, two octaves): a white key's number (0..13) or 0x80 | a black key's (0..9)
static const u8 KEYMAP[24] = {0, 0x80, 1, 0x81, 2, 0x82, 3, 4, 0x83, 5, 0x84, 6,
                              7, 0x85, 8, 0x86, 9, 0x87, 10, 11, 0x88, 12, 0x89, 13};

extern "C" int loaf_key(const Op1fKey* e) OP1F_NAMED("loaf_key");
extern "C" int loaf_key(const Op1fKey* e) {
    if (e->bytes < (u32)KEY_LEVEL_5) return 0;
    if (e->key < 0 || e->key > 23) return 0;
    wake(e->host);
    u32 down = e->what == (u32)OP1F_DOWN ? 1u : 0u;
    if (!down && e->what != (u32)OP1F_UP) return 0;
    u32 m = KEYMAP[e->key];
    if (m & 0x80u) {                                      // a pad; with shift (LOAF BREAKER's SEL) its SEL layer
        u32 pad = m & 15u, bit = 1u << pad, kb = 1u << (u32)e->key;
        u32 was = op1f_mask();
        if (down && e->shift) {
            sel_down |= kb;
            if (SEL_LAYER[pad] == SL_SHR) shr_down = 1;
            if (SEL_LAYER[pad] == SL_LATCH) pad_latch ^= bit;
            else if (SEL_LAYER[pad] == SL_KBR) kill_latch ^= 1u;
            else if (SEL_LAYER[pad] == SL_KIL) kick_kill ^= 1u;
            else sel_presses[pad] = sel_presses[pad] + 1u;
        } else if (down) {
            pad_mask |= bit;
            if (latch_mode) pad_latch ^= bit;             // LATCH: on until pressed again (held meanwhile, as ever)
            pad_focus = pad;
            focus_white = 0;
        } else if (sel_down & kb) {
            sel_down &= ~kb;                              // the up of a SEL press: nothing held
            if (SEL_LAYER[pad] == SL_SHR) shr_down = 0;
        } else {
            pad_mask &= ~bit;
        }
        op1f_unmask(was);
        return 1;
    }
    // shift (SEL) + a white key: slices 15 and on (the white keys hold 14; LOAF BREAKER's breaks have 16)
    {                                                     // the knobs' focus: the white key pressed last, still held
        u32 was = op1f_mask();
        if (down) {
            u32 sl = m + (e->shift ? 14u : 0u);
            if (sl >= (u32)KEYS) sl -= (u32)KEYS;
            white_slice_of[e->key] = (u8)sl;
            white_held |= 1u << sl;
            white_focus = sl;
            focus_white = 1;
        } else if (white_slice_of[e->key] != 0xff) {
            u32 sl = white_slice_of[e->key];
            white_slice_of[e->key] = 0xff;
            white_held &= ~(1u << sl);
            if (white_focus == sl) {                      // let go: the lowest still held takes over
                u32 h = white_held, t = 0;
                if (!h) white_focus = 0xff;
                else {
                    while (!((h >> t) & 1u)) ++t;
                    white_focus = t;
                }
            }
        }
        op1f_unmask(was);
    }
    push(EV_KEY, (u32)e->key, down, down && e->shift ? 1u : 0u);
    return 1;
}

extern "C" void loaf_run(unsigned host, unsigned how) OP1F_NAMED("loaf_run");
extern "C" void loaf_run(unsigned host, unsigned how) {
    if (host >= (u32)HOSTS) return;
    run_on[host] = how == (u32)OP1F_RUN_ON ? 1u : 0u;
    if (how == (u32)OP1F_RUN_ON) run_host = host;
    else {
        free_run = 0;
        u32 was = op1f_mask();
        pad_mask = 0;
        sel_down = 0;
        op1f_unmask(was);
    }
    push(EV_RUN, host, how == (u32)OP1F_RUN_ON ? 1u : 0u, 0);
}

extern "C" void loaf_tick(const Op1fTick* now) OP1F_NAMED("loaf_tick");
extern "C" void loaf_tick(const Op1fTick* now) {
    if (now->bytes < (u32)TICK_LEVEL_5) return;
    wake(now->host);
    tick_clock = now->clock;
    ticks = ticks + 1u;
    if (now->jumped) jumps = jumps + 1u;
}

extern "C" int loaf_playing(unsigned host) OP1F_NAMED("loaf_playing");
extern "C" int loaf_playing(unsigned host) {
    (void)host;
    return st_running ? 1 : 0;
}

static volatile u32 shown_where, shown_how;
extern "C" void loaf_shown(unsigned where, unsigned how) OP1F_NAMED("loaf_shown");
extern "C" void loaf_shown(unsigned where, unsigned how) {
    shown_where = where;
    shown_how = how;
}

// ---------------------------------------------------------------- the stage, on the audio thread

static Engine eng;
static u32 eng_ready, last_playing, seen_jumps, seen_ticks, seen_params = 0xffffffffu, tick_age = 0xffff, since_start;
static u8 key_slice_of[24];                               // the slice each white key began, for its up

static void play_block(u32 host, i32* out, u32 frames, u32 period, u32 transport) {
    if (!eng_ready) {
        init(eng);
        for (u32 i = 0; i < 24u; ++i) key_slice_of[i] = 0xff;
        eng_ready = 1;
    }
    if (params_seq != seen_params) {                      // the settings, whole
        Params p;
        u32 was = op1f_mask();
        copy_params(&p, &params);
        seen_params = params_seq;
        op1f_unmask(was);
        set_params(eng, p);
    }
    for (;;) {                                            // the queue, in order
        Ev ev;
        u32 was = op1f_mask();
        if (ring_head == ring_tail) {
            op1f_unmask(was);
            break;
        }
        const Ev* q = &ring[ring_head & (RING - 1)];
        ev.kind = q->kind;
        ev.a = q->a;
        ev.b = q->b;
        ev.c = q->c;
        ring_head = ring_head + 1u;
        op1f_unmask(was);
        if (ev.kind == EV_BREAK) {
            if (ev.a < nbreaks && ready[ev.a] == 1u) set_break(eng, &breaks[ev.a]);
        } else if (ev.kind == EV_KEY && ev.a < 24u) {
            const Break* b = eng.b;
            if (!b) continue;
            if (ev.b) {
                i32 w = (i32)KEYMAP[ev.a] + (ev.c ? 14 : 0), n = (i32)b->nslices;
                while (w < 0) w += n;
                while (w >= n) w -= n;
                if (key_slice_of[ev.a] != 0xff) key(eng, key_slice_of[ev.a], 0);
                key_slice_of[ev.a] = (u8)w;
                key(eng, w, 1);
            } else if (key_slice_of[ev.a] != 0xff) {
                key(eng, key_slice_of[ev.a], 0);
                key_slice_of[ev.a] = 0xff;
            }
        } else if (ev.kind == EV_RUN && !ev.b) {
            silence(eng);                                 // switched off: what sounds fades out
            for (u32 i = 0; i < 24u; ++i) key_slice_of[i] = 0xff;
        }
    }
    if (!eng.b) return;
    u32 on = run_on[host];
    pads(eng, on ? (pad_mask | pad_latch) : 0u);
    kill(eng, on && kill_latch);
    // the clock: the tape, a MIDI clock (its pulses still coming), or its own after the blue knob's click
    u32 t = ticks;
    tick_age = t != seen_ticks ? 0u : (tick_age < 0xffffu ? tick_age + 1u : tick_age);
    seen_ticks = t;
    u32 playing = transport ? 1u : 0u, why = 0;
    if (on) {
        if (playing) why = 1;
        else if (tick_clock == (u32)OP1F_CLOCK_MIDI && tick_age < 64u) why = 2;
        else if (free_run) why = 3;
    }
    // a restart: the tape starting, or the clock begun again (a MIDI start, the tape's loop) more than ~45 ms after
    // the loop's own start (the tape's start brings both, a pulse apart: one restart for the two)
    u32 j = jumps, restart = (playing && !last_playing) || (j != seen_jumps && why != 3u && since_start > 32u);
    seen_jumps = j;
    last_playing = playing;
    if (why && (!eng.running || restart)) {
        run(eng, 1);
        since_start = 0;
    } else if (!why && eng.running) run(eng, 0);
    if (since_start < 0xffffu) ++since_start;
    st_why = why;
    if (on || sounding(eng)) render_mono(eng, out, frames, period);
    else for (u32 i = 0; i < frames; ++i) out[i] = 0;
    Status s;
    status(eng, &s);
    st_step = s.step;
    st_nsteps = s.nsteps;
    st_slice = s.slice;
    st_pos = s.pos;
    st_pads = s.pads;
    st_running = s.running;
    st_key = s.key;
    st_roll = s.roll;
    st_tape = s.tape;
    st_moving = s.moving;
    st_blocks = st_blocks + 1u;
    st_clipped = eng.clipped;
    static const Break* seen_brk;
    static const Break* seen_pending;
    if (s.brk != seen_brk) {                              // which break, for the page and the cache: looked for when it changes
        seen_brk = s.brk;
        for (u32 i = 0; i < nbreaks; ++i)
            if (&breaks[i] == s.brk) {
                st_break = i;
                break;
            }
    }
    if (eng.pending != seen_pending) {
        seen_pending = eng.pending;
        u32 pi = 0xff;
        for (u32 i = 0; i < nbreaks; ++i)
            if (&breaks[i] == eng.pending) {
                pi = i;
                break;
            }
        st_pending = pi;
    }
}

// The sound's way out. The base gives all the packs' stages 174,000 cycles a block together (a stage at the
// instruments counted twice), and other packs may hold most of them: so the break is played at the master's input,
// one stage, into a block of its own (`pipe`), and goes out one block later (1.45 ms): into the drum's output (or the
// synth's) by a stage there that only adds it, so that it goes where the instrument goes (the tape too), or, when that
// stage was not called or not given its cycles, into the master's input by the master's own stage. Each block goes out
// once, in one of the two, whatever order the firmware calls them in.
enum { PIPE = 64 };
static i32 pipe_m[PIPE];                                  // one channel: the break is mono
static volatile u32 pipe_full, pipe_frames;

static void pipe_out(const Op1fBlock* now, u32 where) {
    u32 n = pipe_frames < now->frames ? pipe_frames : now->frames;
    i32* __restrict l = now->left;
    i32* __restrict r = now->right;
    for (u32 i = 0; i < n; ++i) {
        i32 m = pipe_m[i];
#ifdef __bfin__
        l[i] = __builtin_bfin_add_fr1x32(l[i], m);       // the Blackfin's saturating add, one instruction
        r[i] = __builtin_bfin_add_fr1x32(r[i], m);
#else
        i64 a = (i64)l[i] + m, b = (i64)r[i] + m;
        l[i] = a > 0x7fffffff ? 0x7fffffff : a < -0x7fffffffll - 1 ? (i32)0x80000000u : (i32)a;
        r[i] = b > 0x7fffffff ? 0x7fffffff : b < -0x7fffffffll - 1 ? (i32)0x80000000u : (i32)b;
#endif
    }
    pipe_full = 0;
    st_where = where;
}

extern "C" void loaf_process(const Op1fBlock* now) OP1F_NAMED("loaf_process");
extern "C" void loaf_process(const Op1fBlock* now) {
    if (now->bytes < (u32)BLOCK_LEVEL_6) return;
    u32 host = run_host;
    if (now->point == (u32)OP1F_AT_INSTRUMENT) {          // the drum's (or synth's) output: the block played, added
        if (host >= (u32)HOSTS || now->host != host) return;
        st_inst_calls = st_inst_calls + 1u;
        if (pipe_full) pipe_out(now, 1);
    } else if (now->point == (u32)OP1F_AT_MASTER_IN) {    // the master's input: the next block played
        st_master_calls = st_master_calls + 1u;
        if (pipe_full) pipe_out(now, 2);                  // the instrument's stage did not take the last one
        if (host >= (u32)HOSTS) return;
        u32 n = now->frames < (u32)PIPE ? now->frames : (u32)PIPE;
        play_block(host, pipe_m, n, now->period, now->playing);
        pipe_frames = n;
        pipe_full = 1;
    }
}

// ---------------------------------------------------------------- the knobs and their clicks

static volatile u32 turned[8], clicks[4];
static volatile u32 key_clicks, key_click_at, pad_clicks, pad_click_at;   // a knob pressed while a key or a pad is held
// 1-8 (not on STEP): eight more effects with one finger, the SEL layer's without SEL, and two of their own
enum { B8_CHS, B8_KBR, B8_BTM, B8_KIL, B8_BSQ, B8_SHR, B8_LATCH, B8_SEED };
static const char* const B8_NAME[SLOTS] = {"CHS", "KBR", "BTM", "KIL", "BSQ", "SHR", "LATCH", "SEED"};
static volatile u32 seed_presses;                         // SEED: CHAOS's next variation
static volatile u32 play_presses, stop_presses, cut_presses, prev_presses, next_presses, help_presses;
static volatile u32 page_presses[4];                      // T1-T4
static volatile u32 oct_presses[2], oct_held, oct_zero;   // the arrows: OCT- and OCT+ (both: the pitch back to 0)
static volatile u32 last_key = 0xffffffffu;               // the last key the page took or watched, for its line

static inline u32 bump(volatile u32* w) { return *w = *w + 1u; }

extern "C" int loaf_input(const Op1fInput* e) OP1F_NAMED("loaf_input");
extern "C" int loaf_input(const Op1fInput* e) {
    if (e->bytes < (u32)INPUT_LEVEL_4 || !e->mine) return 0;
    if (e->what == (u32)OP1F_TURN && e->key < 4u) {
        u32 wf = white_focus;
        if (focus_white && wf < (u32)KEYS && ((white_held >> wf) & 1u)) {   // a white key held: K1-K4 its loop
            key_turned[wf * 4u + e->key] = key_turned[wf * 4u + e->key] + (u32)(e->turn >> 10);
            return 1;
        }
        u32 f = pad_focus;
        if (f < (u32)PADS && ((pad_mask >> f) & 1u)) {    // a pad held: K1-K4 tune it
            pad_turned[f * 4u + e->key] = pad_turned[f * 4u + e->key] + (u32)(e->turn >> 10);
            return 1;
        }
        if (shr_down) {                                   // SHR held: SHRED's settings, from any page
            shr_turned[e->key] = shr_turned[e->key] + (u32)(e->turn >> 10);
            return 1;
        }
        u32 k = e->key + (e->shift ? 4u : 0u);
        turned[k] = turned[k] + (u32)(e->turn >> 10);     // 1024 a detent
        return 1;
    }
    u32 down = e->what == (u32)OP1F_DOWN || e->what == (u32)OP1F_DOWN_SHIFT, up = e->what == (u32)OP1F_UP;
    if (!down && !up) return 0;
    u32 k = e->key, sel = e->what == (u32)OP1F_DOWN_SHIFT || e->shift;
    if (down) last_key = k;
    if (k >= (u32)KNOB_CLICK && k < (u32)KNOB_CLICK + 4u) {
        if (!down) return 1;
        u32 kk = k - KNOB_CLICK, wf = white_focus, f = pad_focus;
        if (focus_white && wf < (u32)KEYS && ((white_held >> wf) & 1u)) {   // a white key held: that setting back
            key_click_at = wf * 4u + kk;
            bump(&key_clicks);
        } else if (f < (u32)PADS && ((pad_mask >> f) & 1u)) {   // a pad held: that setting back
            pad_click_at = f * 4u + kk;
            bump(&pad_clicks);
        } else bump(&clicks[kk]);
        return 1;
    }
    // keys 13 to 53 may come on the audio thread: words only, here as everywhere in this function
    for (u32 i = 0; i < (u32)SLOTS; ++i)
        if (k == SLOT_KEY[i]) {                           // 1-8: the eight effects (STEP: its steps)
            if (step_mode) {                              // STEP: its half bar's steps
                if (down) bump(&step_keys[i]);
                return 1;
            }
            if (i == (u32)B8_SHR) {                       // SHR: the move fired; held, SHRED's knobs
                shr_down = down;
                if (down) bump(&sel_presses[8]);
                return 1;
            }
            if (!down) return 1;
            u32 was = op1f_mask();
            if (i == (u32)B8_CHS) bump(&sel_presses[0]);
            else if (i == (u32)B8_KBR) kill_latch ^= 1u;
            else if (i == (u32)B8_BTM) bump(&sel_presses[2]);
            else if (i == (u32)B8_KIL) kick_kill ^= 1u;
            else if (i == (u32)B8_BSQ) bump(&sel_presses[6]);
            else if (i == (u32)B8_LATCH) {
                latch_mode ^= 1u;
                if (!latch_mode) pad_latch = 0;           // LATCH off: every pad latched lets go
            } else bump(&seed_presses);
            op1f_unmask(was);
            return 1;
        }
    switch (k) {
    case K_REC:                                           // watched: REC + PLAY records the tape
        rec_held = down ? 1u : 0u;
        return OP1F_SEEN;
    case K_PLAY:                                          // PLAY: the loop; REC held or the tape running: the tape's
        if (down && (rec_held || st_why == 1u)) return 0;
        if (down) bump(&play_presses);
        return 1;
    case K_STOP:                                          // the loop stops, and the tape too
        if (down) bump(&stop_presses);
        return OP1F_SEEN;
    case K_LEFT:
    case K_RIGHT: {                                       // OCT- / OCT+: the break's pitch, both together 0
        u32 bit = k == (u32)K_LEFT ? 1u : 2u;
        oct_held = down ? (oct_held | bit) : (oct_held & ~bit);
        if (down && oct_held == 3u) bump(&oct_zero);
        else if (down) bump(&oct_presses[bit - 1u]);
        return 1;
    }
    case K_T1: case K_T2: case K_T3: case K_T4:           // HOME, SEQ, EDIT, LFO
        if (down) bump(&page_presses[k - K_T1]);
        return 1;
    case K_LIFT:                                          // ALGORITHM: the break before, after
        if (down) bump(&prev_presses);
        return 1;
    case K_DROP:
        if (down) bump(&next_presses);
        return 1;
    case K_CUT:                                           // CHS: CHAOS off and back
        if (down) bump(&cut_presses);
        return 1;
    case K_HELP:                                          // the shortcuts card
        if (down) bump(&help_presses);
        return 1;
    case K_SHIFT:                                         // SEL with a white key held: its loop back to the defaults
        if (down && focus_white && white_focus < (u32)KEYS && ((white_held >> white_focus) & 1u)) bump(&key_resets);
        return OP1F_SEEN;
    default:
        return 0;
    }
}

// ---------------------------------------------------------------- the frame function's work

static struct {
    u32 started, stood, refusal_said, said_bank, said_ready, said_memory;
    u8* memory;
    u32 sel, pattern_back;                                // the break picked; the pattern before a click took it off
    u32 slots[SLOTS], slot_now;                           // the pattern slots 1-8, the one picked last (0xff none)
    u32 chaos_back;                                       // CHAOS before the scissors took it off
    u32 seen_seed, seed_at, seen_play, seen_stop, seen_cut, seen_prev, seen_next, seen_help;
    u32 seen_page[4], seen_oct[2], seen_oct_zero, seen_sel[10];
    u32 page, help;                                       // the page shown; the shortcuts card on
    u32 seen_pad[PADS * 4];
    u32 seen_key[KEYS * 4], seen_key_resets, seen_shr[4], keys_of;   // keys_of: the break whose keys are in p.keys
    u32 kpre, kpat, kdrive, klevel, ktone, klen, kduck, kduck_back;   // the kick's settings (kpre: the kicks' order;
                                                          // kduck_back: DUCK before its press put it OFF)
    i32 ktune;
    u32 kseq, kjob_seq, kdone_seq, kjob_on, kback, kswap_frame, kaudition;   // its render: asked, doing, done
    KickJob kjob;
    u32 ask_brk;                                          // the break picked goes to the stage once it is decoded
    Params p;
    Prog my[MY_N];                                        // MY 1-16, one's own patterns (SEQ › STEP)
    u32 lane, cur, fxsel, my_full, seen_step_keys[8];     // STEP: its lane (K S H L FX), the cursor's step, the FX put
    u32 tmpl[5];                                          // each lane's TEMPLATE last (a pattern; 0 none since)
    i32 shifted[5];                                       // each lane's SHIFT since its TEMPLATE or HITS
    u32 seen_turn[8], seen_click[4], seen_key_clicks, seen_pad_clicks;
    u32 changed_at, dirty, writes;
    u32 file[FILE_WORDS];
    u32 wave_of;                                          // the break whose picture is made
    u32 period_frames;
    char text[40];
} ui;

enum { WAVE_X = 8, WAVE_Y = 40, WAVE_W = 464, WAVE_H = 60, FX_Y = WAVE_Y + WAVE_H + 2 };   // (1-8's row at FX_Y)
// the break's picture, WAVE_W x WAVE_H pixels behind the cache in the working memory: drawn in one call (op1f_paint_block),
// its black pixels left out so that the slices' colours show under it
static unsigned short* wave_px() { return (unsigned short*)(ui.memory + (u32)CACHE * (u32)LOAF_PLACE_BYTES); }

static const unsigned BLACK = OP1F_COLOUR(0, 0, 0);
static const unsigned WHITE = OP1F_COLOUR(0xff, 0xff, 0xff);
static const unsigned BLUE = OP1F_COLOUR(0x3c, 0x60, 0x87);
static const unsigned OCHRE = OP1F_COLOUR(0x8a, 0x65, 0x3c);
static const unsigned GREY = OP1F_COLOUR(0xa2, 0xa4, 0xa6);
static const unsigned RED = OP1F_COLOUR(0xe5, 0x28, 0x17);
static const unsigned LIGHT = OP1F_COLOUR(0xcd, 0xd0, 0xc2);
static const unsigned DARK = OP1F_COLOUR(0x37, 0x3d, 0x42);
static const unsigned DARKER = OP1F_COLOUR(0x1c, 0x1f, 0x22);
static const unsigned AMBER = OP1F_COLOUR(0xf0, 0xa0, 0x30);
static const unsigned SKY = OP1F_COLOUR(0x6f, 0xa8, 0xdc);
static const unsigned MID = OP1F_COLOUR(0x6a, 0x70, 0x76);
static const unsigned MANILA = OP1F_COLOUR(0xd9, 0xc0, 0x8c);        // the knobs' folder
static const unsigned MANILA_BACK = OP1F_COLOUR(0x86, 0x77, 0x57);   // a tab behind it, of the same T key
static const unsigned TAB_OFF = OP1F_COLOUR(0x26, 0x29, 0x2c);       // another T key's tab
static const unsigned CHIP_OFF = OP1F_COLOUR(0x8a, 0x8f, 0x94);

static const char* const PAD_NAME[PADS] = {"R8", "R16", "R32", "REV", "FRZ", "HLF", "VNL", "GAT", "RND", "FLT"};

static u32 put(char* out, u32 at, const char* t) {
    while (*t && at + 1 < sizeof ui.text) out[at++] = *t++;
    out[at] = 0;
    return at;
}

static u32 put_int(char* out, u32 at, i32 v) {
    if (v < 0) {
        at = put(out, at, "-");
        v = -v;
    }
    char d[12];
    u32 k = 0, n = (u32)v;
    do {
        u32 tens = 0;
        while (n >= 10u) { n -= 10u; ++tens; }            // by subtraction: nothing divides
        d[k++] = (char)('0' + n);
        n = tens;
    } while (n && k < sizeof d);
    while (k && at + 1 < sizeof ui.text) out[at++] = d[--k];
    out[at] = 0;
    return at;
}

static u32 times(char* out, i32 pct) {                    // 150 -> "x1.50" (LOAF BREAKER's speeds)
    u32 n = pct < 0 ? 0u : (u32)pct, whole = 0, tens = 0;
    while (n >= 100u) { n -= 100u; ++whole; }            // (by subtraction, as put_int)
    while (n >= 10u) { n -= 10u; ++tens; }
    u32 at = put_int(out, put(out, 0, "x"), (i32)whole);
    out[at++] = '.';
    out[at++] = (char)('0' + tens);
    out[at++] = (char)('0' + n);
    out[at] = 0;
    return at;
}

static void say(int line, const char* what) { op1f_log(3, LOG_FILE, line, "loaf: %s", what); }

// the banks: their slot tables read once (no memory needed), each break decoded into the working memory later
static u32 read_one(const u8* b, u32 at, u32 in_files) {   // in_files: its bank's number when b is a slot table alone
    u32 magic = b[0] | b[1] << 8 | b[2] << 16 | (u32)b[3] << 24;
    u32 n = b[6] | b[7] << 8;
    if (magic != (u32)BANK_MAGIC || n == 0) {
        op1f_log(1, LOG_FILE, 20, "loaf: a bank that is not LOAF BREAKER's (magic %08x, %u breaks)", magic, n);
        return at;
    }
    for (u32 i = 0; i < n && nbreaks < (u32)BREAKS_MOST; ++i) {
        const u8* s = b + 16 + i * (u32)SLOT_BYTES;
        Break* k = &breaks[nbreaks];
        for (u32 c = 0; c < 12u; ++c) k->name[c] = (char)s[c];
        k->name[12] = 0;
        k->bpm_x100 = s[12] | s[13] << 8 | s[14] << 16 | (u32)s[15] << 24;
        k->rate = s[16] | s[17] << 8 | s[18] << 16 | (u32)s[19] << 24;
        k->len = s[20] | s[21] << 8 | s[22] << 16 | (u32)s[23] << 24;
        u32 off = s[24] | s[25] << 8 | s[26] << 16 | (u32)s[27] << 24;
        k->bars = s[32] ? s[32] : 2u;
        k->nslices = s[33];
        if (k->nslices > (u32)MAX_SLICES) k->nslices = MAX_SLICES;
        if (k->nslices == 0) k->nslices = 16;
        if (k->bars > 4u) k->bars = 4;
        for (u32 c = 0; c <= k->nslices; ++c) {
            const u8* w = s + 36 + 4 * c;
            k->slice[c] = w[0] | w[1] << 8 | w[2] << 16 | (u32)w[3] << 24;
        }
        k->slice[k->nslices] = k->len;
        adpcm_of[nbreaks] = in_files ? 0 : b + off;
        file_bank[nbreaks] = (u8)in_files;
        file_brk[nbreaks] = (u8)i;
        place_of[nbreaks] = 0xff;
        if (k->len * 2u > (u32)LOAF_PLACE_BYTES) k->len = LOAF_PLACE_BYTES >> 1;   // (never: build.sh sizes the places)
        if (k->len > at) at = k->len;
        ++nbreaks;
    }
    ++banks_found;
    return at;
}

// The start's work on the files, from the frame function, a step a frame until it answers 1: the working memory,
// the kicks, the index, and at the first start (or when a bank file is not the one the index was made from) the
// splitting. The bank file is read into the cache's places, which hold nothing yet. The index in the memory: its head
// (INDEX_MAGIC, INDEX_VERSION, then for each bank file its FNV-1a, its bytes and its breaks), then each bank's slot
// table at INDEX_HEAD + TABLE_ROOM * bank.
enum { MEMORY_WAIT = 1200, INDEX_MAGIC = 0x3158494Cu /* "LIX1" */, INDEX_VERSION = 1 };
enum { P_MEMORY, P_KICKS, P_INDEX, P_READ, P_WRITE, P_SAVE, P_DONE };
static struct { u32 state, frames, bank, brk, bytes, split, written, failed, ms; u32 table_ok[FILE_BANKS]; } prep;
static u8* index_mem() { return ui.memory + (u32)LOAF_AT_INDEX; }
static void wr32(u8* q, u32 v) { q[0] = (u8)v; q[1] = (u8)(v >> 8); q[2] = (u8)(v >> 16); q[3] = (u8)(v >> 24); }
static u32 fnv(const u8* p, u32 n) {
    u32 h = 2166136261u;
    for (u32 i = 0; i < n; ++i) h = (h ^ p[i]) * 16777619u;
    return h;
}
static void break_file(char* name, u32 bank, u32 brk) {   // "b2 07.bin"
    u32 tens = 0;
    while (brk >= 10u) { brk -= 10u; ++tens; }
    name[0] = 'b';
    name[1] = (char)('0' + bank);
    name[2] = ' ';
    name[3] = (char)('0' + tens);
    name[4] = (char)('0' + brk);
    const char* t = ".bin";
    u32 at = 5;
    while (*t) name[at++] = *t++;
    name[at] = 0;
}
static int prepare(const Op1fFrame* now) {
    ++prep.frames;
    u8* m = ui.memory;
    switch (prep.state) {
    case P_MEMORY:
        ui.memory = m = (u8*)op1f_memory(&op1f_card_loaf, ASK_MEMORY);
        if (!m) {
            if (prep.frames < (u32)MEMORY_WAIT) return 0;
            op1f_log(1, LOG_FILE, 24, "loaf: no working memory after %u frames: its own breaks only, none played", prep.frames);
            prep.state = P_DONE;
            return 1;
        }
        op1f_log(3, LOG_FILE, 22, "loaf: memory ready at %08x, frame %u", (u32)m, prep.frames);
        prep.state = P_KICKS;
        return 0;
    case P_KICKS: {
        int got = op1f_read(&op1f_card_loaf, FOLDER, KICKS_FILE, m + (u32)LOAF_AT_KICKS, (u32)LOAF_KICKS_ROOM);
        if (got >= 8 && rd32b(m + (u32)LOAF_AT_KICKS) == 0x314B434Bu) KICKS = m + (u32)LOAF_AT_KICKS;
        else op1f_log(got == OP1F_NO_FILE ? 3 : 1, LOG_FILE, 26, "loaf: %s not taken (answer %d)", KICKS_FILE, got);
        prep.state = P_INDEX;
        return 0;
    }
    case P_INDEX: {
        u8* x = index_mem();
        int got = op1f_read(&op1f_card_loaf, FOLDER, INDEX_FILE, x, (u32)LOAF_INDEX_BYTES);
        u32 ok = 0;
        if (got == (int)LOAF_INDEX_BYTES && rd32b(x) == (u32)INDEX_MAGIC && rd32b(x + 4) == (u32)INDEX_VERSION) {
            for (u32 k = 0; k < (u32)FILE_BANKS; ++k) {
                const u8* e = x + 8 + 12 * k;
                const u8* t = x + INDEX_HEAD + TABLE_ROOM * k;
                u32 n = rd32b(e + 8);
                prep.table_ok[k] = rd32b(e) == BANK_HASH[k] && n && n <= (u32)BANK_MOST_BREAKS && rd32b(t) == (u32)BANK_MAGIC &&
                                   (u32)(t[6] | t[7] << 8) == n;
                ok += prep.table_ok[k];
            }
        }
        for (u32 k = 0; k < (u32)FILE_BANKS; ++k) {       // the rest of the index made again
            if (prep.table_ok[k]) continue;
            for (u32 c = 0; c < 12u; ++c) x[8 + 12 * k + c] = 0;
        }
        wr32(x, (u32)INDEX_MAGIC);
        wr32(x + 4, (u32)INDEX_VERSION);
        op1f_log(3, LOG_FILE, 28, "loaf: %s: %u of %u bank file(s) split already (answer %d)", INDEX_FILE, ok, (u32)FILE_BANKS, got);
        prep.bank = 0;
        prep.state = ok == (u32)FILE_BANKS ? P_DONE : P_READ;
        return prep.state == P_DONE;
    }
    case P_READ: {
        while (prep.bank < (u32)FILE_BANKS && prep.table_ok[prep.bank]) ++prep.bank;
        if (prep.bank >= (u32)FILE_BANKS) {
            prep.state = P_SAVE;
            return 0;
        }
        u32 k = prep.bank;
        int got = op1f_read(&op1f_card_loaf, FOLDER, BANK_FILE[k], m, (u32)CACHE * (u32)LOAF_PLACE_BYTES);
        u32 n = got >= 16 ? (m[6] | m[7] << 8) : 0u;
        if (got < 16 || rd32b(m) != (u32)BANK_MAGIC || !n || n > (u32)BANK_MOST_BREAKS || (u32)got < 16u + 168u * n) {
            op1f_log(got == OP1F_NO_FILE ? 3 : 1, LOG_FILE, 26, "loaf: %s not taken (answer %d)", BANK_FILE[k], got);
            ++prep.bank;
            return 0;
        }
        u32 h = fnv(m, (u32)got);
        if (h != BANK_HASH[k])
            op1f_log(2, LOG_FILE, 29, "loaf: %s is not the file this loaf was built with (%08x, built %08x): split all the same", BANK_FILE[k], h,
                     BANK_HASH[k]);
        u8* x = index_mem();
        u8* t = x + INDEX_HEAD + TABLE_ROOM * k;
        for (u32 c = 0; c < 16u + 168u * n; ++c) t[c] = m[c];
        u8* e = x + 8 + 12 * k;
        wr32(e, 0);                                       // (its FNV-1a once each break is written)
        wr32(e + 4, (u32)got);
        wr32(e + 8, n);
        if (!prep.split) {
            prep.split = 1;
            prep.ms = now->ms;
        }
        prep.bytes = (u32)got;
        prep.brk = 0;
        prep.state = P_WRITE;
        return 0;
    }
    case P_WRITE: {
        if (now->disk) return 0;                          // (the computer has the folders: later)
        u32 k = prep.bank, j = prep.brk, n = m[6] | m[7] << 8;
        const u8* slot = m + 16 + 168 * j;
        u32 len = rd32b(slot + 20), off = rd32b(slot + 24), bytes = (len + 1u) >> 1;
        char name[12];
        break_file(name, k + 2u, j);
        int got = off + bytes <= prep.bytes && bytes <= (u32)LOAF_STAGE_BYTES ? op1f_write(&op1f_card_loaf, FOLDER, name, m + off, bytes)
                                                                             : OP1F_TOO_LARGE;
        if (got == OP1F_NOT_NOW) return 0;
        if (got != (int)bytes) {                          // (the disk full?) this bank left out, and not in the index
            op1f_log(1, LOG_FILE, 27, "loaf: %s not written (answer %d): the breaks of %s left out", name, got, BANK_FILE[k]);
            ++prep.failed;
            ++prep.bank;
            prep.state = P_READ;
            return 0;
        }
        ++prep.written;
        if (++prep.brk < n) return 0;
        wr32(index_mem() + 8 + 12 * k, BANK_HASH[k]);     // whole: in the index as built
        prep.table_ok[k] = 1;
        ++prep.bank;
        prep.state = P_READ;
        return 0;
    }
    case P_SAVE: {
        if (!prep.split) {                                // (no bank file here: nothing to keep)
            prep.state = P_DONE;
            return 1;
        }
        int got = op1f_write(&op1f_card_loaf, FOLDER, INDEX_FILE, index_mem(), (u32)LOAF_INDEX_BYTES);
        if (got == OP1F_NOT_NOW) return 0;
        op1f_log(got == (int)LOAF_INDEX_BYTES ? 3 : 1, LOG_FILE, 25, "loaf: %u breaks split into files of their own in %u ms, %u failed; %s written (answer %d)",
                 prep.written, now->ms - prep.ms, prep.failed, INDEX_FILE, got);
        prep.state = P_DONE;
        return 1;
    }
    default:
        return 1;
    }
}

static void read_bank() {
    u32 at = read_one(BANKS[0], 0, 0);
    for (u32 k = 0; k < (u32)FILE_BANKS; ++k) {          // each bank in its files, else a pack of breaks still here
        if (prep.table_ok[k] && ui.memory) at = read_one(index_mem() + INDEX_HEAD + TABLE_ROOM * k, at, k + 2u);
        else if (BANKS[k + 1]) at = read_one(BANKS[k + 1], at, 0);
    }
    if (BANKS[4]) at = read_one(BANKS[4], at, 0);
    if (!KICKS) KICKS = KICKS_PACK;
    for (u32 i = 0; i < nbreaks; ++i) order[i] = (u8)i;
    for (u32 i = 1; i < nbreaks; ++i) {                   // by tempo, then as the banks have them
        u8 v = order[i];
        u32 j = i;
        while (j > 0 && breaks[order[j - 1]].bpm_x100 > breaks[v].bpm_x100) {
            order[j] = order[j - 1];
            --j;
        }
        order[j] = v;
    }
    bank_ok = nbreaks != 0;
    for (u32 c = 0; c < (u32)CACHE; ++c) cache_brk[c] = 0xff;
    op1f_log(3, LOG_FILE, 21, "loaf: %u breaks from %u bank(s), the longest %u samples; a cache of %u breaks; kicks %s", nbreaks,
             banks_found, at, (u32)CACHE, !KICKS ? "none" : KICKS == KICKS_PACK ? "from loaf kicks.pack" : "from kicks.bin");
}

static volatile u32 queued_brk = 0xff;                   // the break last asked of the stage (EV_BREAK)

static u32 kept(u32 brk) {                                 // a break whose place must not be taken
    return brk == ui.sel || brk == st_break || brk == st_pending || brk == queued_brk;
}

// the decoding: a part a frame (PART samples, ~3 ms), the break picked first, then its neighbours by tempo
enum { PART = 16384 };                                    // (~1 ms a frame: a smaller bite out of the caches the stage runs on)
static struct { u32 which, place, at; i32 pred, index; u32 busy; const u8* src; } job;   // src 0: its file not read yet

static u32 free_place() {                                 // an empty place, else the one wanted longest ago and not kept
    u32 best = 0xff, when = 0xffffffffu;
    for (u32 c = 0; c < (u32)CACHE; ++c) {
        u32 b = cache_brk[c];
        if (b == 0xff) return c;
        if (kept(b) || (job.busy && job.place == c)) continue;
        if (cache_used[c] < when) {
            when = cache_used[c];
            best = c;
        }
    }
    return best;
}

static void begin_job(u32 i) {
    if (i >= nbreaks || ready[i] || bad[i] || (job.busy && job.which == i)) return;
    if (job.busy) return;                                 // one at a time: the one asked comes next
    u32 c = free_place();
    if (c == 0xff) return;
    u32 old = cache_brk[c];
    if (old != 0xff) {                                    // the place taken back: that break no longer playable
        ready[old] = 0;
        place_of[old] = 0xff;
    }
    cache_brk[c] = 0xff;
    job.which = i;
    job.place = c;
    job.at = 0;
    job.pred = job.index = 0;
    job.src = adpcm_of[i];
    job.busy = 1;
}

static void work_job() {
    if (!job.busy || !ui.memory) return;
    Break* k = &breaks[job.which];
    if (!job.src) {                                       // a break in a file of its own: read, the decoding from the next frame
        char name[12];
        break_file(name, file_bank[job.which], file_brk[job.which]);
        u8* stage = ui.memory + (u32)LOAF_AT_STAGE;
        int got = op1f_read(&op1f_card_loaf, FOLDER, name, stage, (u32)LOAF_STAGE_BYTES);
        if (got < (int)((k->len + 1u) >> 1)) {
            op1f_log(1, LOG_FILE, 33, "loaf: %s (%s) not read (answer %d): left out", name, k->name, got);
            bad[job.which] = 1;
            job.busy = 0;
            return;
        }
        job.src = stage;
        return;
    }
    i16* pcm = (i16*)(ui.memory + job.place * (u32)LOAF_PLACE_BYTES);
    u32 to = job.at + PART < k->len ? job.at + PART : k->len;
    adpcm_decode_part(job.src, pcm, job.at, to, &job.pred, &job.index);
    job.at = to;
    if (job.at < k->len) return;
    k->pcm = pcm;                                         // whole: its roles (once), then it may be played
    if (!roles_heard[job.which]) {
        auto_roles(k);
        roles_heard[job.which] = 1;
    }
    cache_brk[job.place] = job.which;
    cache_used[job.place] = ++cache_clock;
    place_of[job.which] = (u8)job.place;
    ready[job.which] = 1;
    ++decoded;
    job.busy = 0;
}

static void want(u32 i) {                                 // a break the page needs now: its place kept fresh
    if (i >= nbreaks) return;
    if (ready[i]) cache_used[place_of[i]] = ++cache_clock;
    else begin_job(i);
}

static u32 find_break(const char* name) {
    for (u32 i = 0; i < nbreaks; ++i) {
        u32 c = 0;
        while (c < 12u && breaks[i].name[c] == name[c] && name[c]) ++c;
        if (c == 12u || (breaks[i].name[c] == 0 && name[c] == 0)) return i;
    }
    return 0xffffffffu;
}

static void publish() {
    if (ui.p.pattern >= (u32)PAT_MY && ui.p.pattern < (u32)PATTERNS) copy_prog(&ui.p.my, &ui.my[ui.p.pattern - PAT_MY]);
    u32 was = op1f_mask();
    copy_params(&params, &ui.p);
    params_seq = params_seq + 1u;
    op1f_unmask(was);
}

static void defaults() {
    ui.p.pattern = 0;
    ui.p.chaos = 0;
    ui.p.rolls = 0;
    ui.p.seed = 0;
    ui.p.pitch = 0;
    ui.p.gate = 100;
    ui.p.filter = 0;
    ui.p.level = 80;
    ui.p.half = 0;
    padset_defaults(ui.p.ps);
    ui.p.shred = shred_pack(1, 0, 0, 0);                  // SNARE RUSH, by key (SEL + RND)
    ui.kpre = 4;                                          // ROTTERDAM (LOAF BREAKER's first kick), no pattern yet
    ui.kpat = KP_OFF;
    ui.kdrive = 0;
    ui.klevel = 70;
    ui.ktone = 100;
    ui.klen = 0;
    ui.kduck = 60;                                        // (the bass only under the kick: 60 is gentle)
    ui.ktune = 0;
    ui.kseq = 1;
    ui.keys_of = 0xffffffffu;
    ui.pattern_back = PAT_PRE;                            // the ochre click brings AMEN first
    for (u32 i = 0; i < (u32)SLOTS; ++i) ui.slots[i] = SLOT_FIRST[i];
    ui.slot_now = 0;
    ui.chaos_back = 40;
    ui.fxsel = 6;                                         // (STEP's FX: ROLL 1/16)
    u32 a = find_break("AMEN10 135");                     // LOAF BREAKER's first
    ui.sel = a < nbreaks ? a : 0u;
}

static void load() {
    int got = op1f_read(&op1f_card_loaf, FOLDER, SAVED, ui.file, sizeof ui.file);
    if (got < 64 || ui.file[0] != (u32)FILE_MAGIC || ui.file[1] < 1u || ui.file[1] > (u32)FILE_VERSION) {
        op1f_log(3, LOG_FILE, 30, "loaf: no settings read (answer %d): the start's", got);
        return;
    }
    char name[13];
    for (u32 c = 0; c < 12u; ++c) name[c] = (char)(ui.file[2 + (c >> 2)] >> (8u * (c & 3u)));
    name[12] = 0;
    u32 a = find_break(name);
    if (a < nbreaks) ui.sel = a;
    ui.p.pattern = ui.file[5] < (u32)PATTERNS ? ui.file[5] : 0u;
    ui.p.chaos = ui.file[6] <= 100u ? ui.file[6] : 0u;
    ui.p.rolls = ui.file[7] <= 100u ? ui.file[7] : 0u;
    ui.p.seed = ui.file[8] & 255u;
    ui.p.pitch = 0;                                       // (LOAF BREAKER: the breaks' PITCH is 0 at every start)
    ui.p.gate = ui.file[10] >= 5u && ui.file[10] <= 100u ? ui.file[10] : 100u;
    ui.p.filter = (i32)ui.file[11] - 128;
    if (ui.p.filter < -50 || ui.p.filter > 50) ui.p.filter = 0;
    ui.p.level = ui.file[12] <= 100u ? ui.file[12] : 80u;
    ui.pattern_back = ui.file[13] && ui.file[13] < (u32)PATTERNS ? ui.file[13] : (u32)PAT_PRE;
    if (ui.file[1] >= 2u && got >= 24 * 4) {              // version 2 (24 words): HALF TIME and the slots
        ui.p.half = ui.file[14] & 1u;
        for (u32 i = 0; i < (u32)SLOTS; ++i) {
            u32 v = (ui.file[15 + (i >> 2)] >> (8u * (i & 3u))) & 255u;
            ui.slots[i] = v < (u32)PATTERNS ? v : SLOT_FIRST[i];
        }
        ui.slot_now = ui.file[17] < (u32)SLOTS ? ui.file[17] : 0xffu;
    }
    if (ui.file[1] >= 3u && got >= (int)(FILE_PS + PS_N) * 4) {   // version 3: the pads' settings (each held to its range when used)
        for (u32 i = 0; i < (u32)PS_N; ++i) ui.p.ps[i] = (i32)ui.file[FILE_PS + i] - 1000;
        if (ui.file[1] < 7u) {                            // (before version 7 the rolls were 1/8 1/16 1/32: now 1/8 1/16 3/8)
            i32 def[PS_N];
            padset_defaults(def);
            for (u32 i = 0; i < 3u; ++i) ui.p.ps[PS_ROLL_DIV0 + i] = def[PS_ROLL_DIV0 + i];
        }
    }
    if (ui.file[1] >= 5u && got >= (int)(FILE_KEYS + 1) * 4) {   // version 5: the kick (each held to its range)
        u32 a = ui.file[FILE_KICK], b2 = ui.file[FILE_KICK + 1], c2 = ui.file[FILE_KICK + 2];
        ui.kpre = a & 255u;
        ui.kpat = ((a >> 8) & 255u) < (u32)KICK_PATTERNS ? (a >> 8) & 255u : (u32)KP_OFF;
        ui.kdrive = ((a >> 16) & 255u) <= 100u ? (a >> 16) & 255u : 0u;
        ui.klevel = ((a >> 24) & 255u) <= 100u ? (a >> 24) & 255u : 70u;
        ui.ktune = clampi((i32)(b2 & 255u) - 128, -12, 12);
        ui.klen = ((b2 >> 8) & 255u) < (u32)KICK_LENS ? (b2 >> 8) & 255u : 0u;
        ui.ktone = ((b2 >> 16) & 255u) <= 100u ? (b2 >> 16) & 255u : 100u;
        ui.kduck = ((b2 >> 24) & 255u) <= 100u ? (b2 >> 24) & 255u : 60u;
        kick_kill = c2 & 1u;
        ui.kseq = ui.kseq + 1u;
    }
    if (ui.file[1] >= 4u && got >= (int)(FILE_KEYS + 1) * 4) {   // version 4: SHRED, the breaks' white keys
        u32 sh = ui.file[FILE_SHRED];
        if ((sh & 255u) <= (u32)MOVES && ((sh >> 8) & 255u) <= (u32)MV_EVERY_OFF) ui.p.shred = sh & 0x0303ffffu;
        u32 n = ui.file[FILE_KEYS] <= (u32)KEY_RECORDS ? ui.file[FILE_KEYS] : 0u;
        for (u32 r = 0; r < n; ++r) {
            u32 at = FILE_KEYS + 1u + r * (u32)KEY_RECORD;
            if (got < (int)(at + KEY_RECORD) * 4) break;
            char nm[13];
            for (u32 c = 0; c < 12u; ++c) nm[c] = (char)(ui.file[at + (c >> 2)] >> (8u * (c & 3u)));
            nm[12] = 0;
            u32 bi = find_break(nm);
            if (bi < nbreaks)
                for (u32 k = 0; k < (u32)KEYS; ++k) keysets[bi][k] = ui.file[at + 3u + k];
        }
    }
    if (ui.file[1] >= 6u && got >= (int)FILE_WORDS * 4) {   // version 6: MY 1-16
        for (u32 i = 0; i < (u32)MY_N; ++i) {
            const u32* w = &ui.file[FILE_MY + i * (u32)MY_RECORD];
            Prog* g = &ui.my[i];
            for (u32 l = 0; l < 4u; ++l) {
                g->bits[l][0] = w[l * 2u];
                g->bits[l][1] = w[l * 2u + 1u];
                u32 n = (w[8] >> (8u * l)) & 255u, r = (w[9] >> (8u * l)) & 255u;
                g->len[l] = (u8)(n <= 64u ? n : 32u);
                g->rate[l] = (u8)(r <= 7u ? r : 0u);
            }
            for (u32 q = 0; q < 64u; ++q) g->fx[q] = (u8)(w[10u + (q >> 2)] >> (8u * (q & 3u)));
            u32 fl = w[26] & 255u, va = (w[26] >> 8) & 255u, pk = (w[26] >> 24) & 255u;
            g->fxlen = (u8)(fl <= 64u ? fl : 32u);
            g->vary = (u8)(va <= 100u ? va : 0u);
            g->gaps = (u8)((w[26] >> 16) & 1u);
            g->pick = (u8)(pk <= 3u ? pk : 1u);
            copy_prog(g, g);                              // (its on, worked out)
        }
    }
    op1f_log(3, LOG_FILE, 31, "loaf: settings read: %s, pattern %s, chaos %u", breaks[ui.sel].name, pattern_name(ui.p.pattern),
             ui.p.chaos);
}

static void save(u32 disk) {
    if (disk) return;
    for (u32 i = 0; i < (u32)FILE_WORDS; ++i) ui.file[i] = 0;
    ui.file[0] = FILE_MAGIC;
    ui.file[1] = FILE_VERSION;
    for (u32 c = 0; c < 12u; ++c) ui.file[2 + (c >> 2)] |= (u32)(u8)breaks[ui.sel].name[c] << (8u * (c & 3u));
    ui.file[5] = ui.p.pattern;
    ui.file[6] = ui.p.chaos;
    ui.file[7] = ui.p.rolls;
    ui.file[8] = ui.p.seed;
    ui.file[9] = (u32)(ui.p.pitch + 128);
    ui.file[10] = ui.p.gate;
    ui.file[11] = (u32)(ui.p.filter + 128);
    ui.file[12] = ui.p.level;
    ui.file[13] = ui.pattern_back;
    ui.file[14] = ui.p.half;
    for (u32 i = 0; i < (u32)SLOTS; ++i) ui.file[15 + (i >> 2)] |= (ui.slots[i] & 255u) << (8u * (i & 3u));
    ui.file[17] = ui.slot_now;
    for (u32 i = 0; i < (u32)PS_N; ++i) ui.file[FILE_PS + i] = (u32)(ui.p.ps[i] + 1000);
    ui.file[FILE_SHRED] = ui.p.shred;
    ui.file[FILE_KICK] = (ui.kpre & 255u) | (ui.kpat & 255u) << 8 | (ui.kdrive & 255u) << 16 | (ui.klevel & 255u) << 24;
    ui.file[FILE_KICK + 1] = (u32)(ui.ktune + 128) | (ui.klen & 255u) << 8 | (ui.ktone & 255u) << 16 | (ui.kduck & 255u) << 24;
    ui.file[FILE_KICK + 2] = kick_kill & 1u;
    u32 n = 0;
    for (u32 bi = 0; bi < nbreaks && n < (u32)KEY_RECORDS; ++bi) {   // the breaks with white keys of their own
        u32 any = 0;
        for (u32 k = 0; k < (u32)KEYS; ++k) any |= keysets[bi][k];
        if (!any) continue;
        u32 at = FILE_KEYS + 1u + n * (u32)KEY_RECORD;
        for (u32 c = 0; c < 12u && breaks[bi].name[c]; ++c) ui.file[at + (c >> 2)] |= (u32)(u8)breaks[bi].name[c] << (8u * (c & 3u));
        for (u32 k = 0; k < (u32)KEYS; ++k) ui.file[at + 3u + k] = keysets[bi][k];
        ++n;
    }
    ui.file[FILE_KEYS] = n;
    u32 bytes = (FILE_KEYS + 1u + n * (u32)KEY_RECORD) * 4u;   // (only the records used)
    u32 mine = 0;
    for (u32 i = 0; i < (u32)MY_N; ++i) mine |= ui.my[i].on;
    if (mine) {                                           // MY 1-16, when one holds steps
        for (u32 i = 0; i < (u32)MY_N; ++i) {
            u32* w = &ui.file[FILE_MY + i * (u32)MY_RECORD];
            const Prog* g = &ui.my[i];
            for (u32 l = 0; l < 4u; ++l) {
                w[l * 2u] = g->bits[l][0];
                w[l * 2u + 1u] = g->bits[l][1];
                w[8] |= (u32)g->len[l] << (8u * l);
                w[9] |= (u32)g->rate[l] << (8u * l);
            }
            for (u32 q = 0; q < 64u; ++q) w[10u + (q >> 2)] |= (u32)g->fx[q] << (8u * (q & 3u));
            w[26] = (u32)g->fxlen | (u32)g->vary << 8 | (u32)g->gaps << 16 | (u32)g->pick << 24;
        }
        bytes = (u32)FILE_WORDS * 4u;
    }
    int got = op1f_write(&op1f_card_loaf, FOLDER, SAVED, ui.file, bytes);
    ui.dirty = 0;
    if (got == (int)bytes) ++ui.writes;
    else op1f_log(2, LOG_FILE, 32, "loaf: loaf.bin not written (answer %d)", got);
}


// the knobs of each page, without and with SEL (shift): the settings by their numbers
enum { P_NONE, P_BREAK, P_PATTERN, P_CHAOS, P_ROLLS, P_SEED, P_FILTER, P_PITCH, P_GATE, P_LEVEL, P_HALF, P_RESO,
       // a held pad's (LOAF BREAKER's PAD_KNOB): its settings, and LATCH
       P_RATE, P_RDECAY, P_RPITCH, P_REVSPD, P_FRZLEN, P_FRZPIT, P_HLFSPD, P_STOP, P_SPIN, P_GATERATE, P_GATELEN,
       P_RNDAMT, P_RNDPIT, P_TARGET, P_FRESO, P_FSPEED, P_LATCH,
       // SHRED (HOME's third tab, SHR held), a white key held (its loop)
       P_MOVE, P_EVERY, P_SLEN, P_WHERE, P_KLEN, P_KPITCH, P_KMODE, P_KDECAY,
       // the kick (EDIT's first page)
       P_KPRESET, P_KPATTERN, P_KDRIVE, P_KLEVEL, P_KTUNE, P_KLENGTH, P_KTONE, P_KDUCK,
       // SEQ › STEP: a lane of one's own pattern
       P_TMPL, P_HITS, P_SHIFT, P_CURSOR, P_LLEN, P_LRATE, P_FXKIND, P_VARY };
static const char* const KPAT_NAME[KICK_PATTERNS] = {"OFF", "4/4", "4/4 PUSH", "BREAK", "2-STEP", "HALF", "8THS", "16THS"};
static const char* const KLEN_NAME[KICK_LENS] = {"FULL", "80 MS", "120 MS", "180 MS", "250 MS", "350 MS", "500 MS", "700 MS", "1 S"};
static const char* const MOVE_NAME[MOVES + 1] = {"OFF", "SNARE RUSH", "DRILL BURST", "REVERSE", "TAPE STOP", "SLICE LOOP",
                                                 "7/8 BAR", "PITCH DIVE", "GATE CHOP"};
static const char* const EVERY_NAME[8] = {"BY KEY", "1 BAR", "2 BARS", "4 BARS", "8 BARS", "16 BARS", "RANDOM", "OFF"};
static const u8 EVERY_ORDER[8] = {MV_EVERY_OFF, 0, 1, 2, 3, 4, 5, 6};   // (OFF turned first: the key its settings, no move)
static const char* const SLEN_NAME[4] = {"AUTO", "1/4 BAR", "1/2 BAR", "1 BAR"};
static const char* const WHERE_NAME[3] = {"BAR END", "BAR START", "NEXT BEAT"};
static const u8 KEY_ORDER[KEY_LENS] = {0, 1, 2, 10, 3, 8, 4, 9, 5, 6, 7};   // LENGTH shortest first (LOAF BREAKER's)
static const u16 KEY_SL_Q8[KEY_LENS] = {32, 64, 128, 256, 512, 1024, 2048, 4096, 384, 768, 192};
static const char* const KMODE_NAME[KEY_MODES] = {"LOOP", "PING-PONG", "REVERSE", "ONE SHOT"};
static const u16 KDECAY_MS[KEY_DECAYS] = {0, 25, 34, 47, 64, 87, 119, 162, 222, 303, 414, 566, 773, 1056, 1442, 1970};
static const u8 PAD_KNOBS[PADS][4] = {
    {P_RATE, P_FILTER, P_RPITCH, P_RDECAY}, {P_RATE, P_FILTER, P_RPITCH, P_RDECAY}, {P_RATE, P_FILTER, P_RPITCH, P_RDECAY},
    {P_REVSPD, P_NONE, P_NONE, P_LATCH},       // REV
    {P_FRZLEN, P_FRZPIT, P_NONE, P_LATCH},     // FRZ
    {P_HLFSPD, P_NONE, P_NONE, P_LATCH},       // HLF
    {P_NONE, P_LATCH, P_STOP, P_SPIN},         // VNL
    {P_GATERATE, P_GATELEN, P_NONE, P_LATCH},  // GAT
    {P_RNDAMT, P_RNDPIT, P_NONE, P_LATCH},     // RND
    {P_TARGET, P_FRESO, P_FSPEED, P_LATCH},    // FLT
};
static const char* const PAD_TITLE[PADS] = {"R8 ROLL", "R16 ROLL", "R32 ROLL", "REVERSE", "FREEZE", "HALF SPEED",
                                            "VINYL BREAK", "GATE", "RANDOM", "FILTER"};
static const char* const ROLL_NAME[ROLL_DIVS] = {"1/4", "1/8", "1/16", "1/32", "1/64", "1/8T", "1/16T", "1/32T", "3/8", "3/16", "3/32"};
static const u8 ROLL_ORDER[ROLL_DIVS] = {8, 0, 9, 1, 10, 2, 3, 4, 5, 6, 7};   // RATE: 3/8 1/4 3/16 1/8 3/32 1/16 1/32 1/64, the triplets
static const char* const FRZ_NAME[4] = {"SLICE", "1/2", "1/4", "1/8"};
static const char* const STOP_NAME[7] = {"0.25 BT", "0.5 BT", "1 BT", "2 BT", "4 BT", "8 BT", "16 BT"};
static const char* const SPIN_NAME[6] = {"0.25 ST", "0.5 ST", "1 ST", "2 ST", "4 ST", "8 ST"};   // (16ths, as LOAF BREAKER)
static const char* const GATE_NAME[3] = {"1/8", "1/16", "1/32"};
static const u8 PAGE_KNOBS[PAGES][2][4] = {
    {{P_BREAK, P_PATTERN, P_CHAOS, P_FILTER}, {P_PITCH, P_GATE, P_ROLLS, P_LEVEL}},    // HOME › PERFORM
    {{P_CHAOS, P_ROLLS, P_SEED, P_PATTERN}, {P_PITCH, P_GATE, P_HALF, P_LEVEL}},       // HOME › CHAOS
    {{P_MOVE, P_EVERY, P_SLEN, P_WHERE}, {P_PITCH, P_GATE, P_PATTERN, P_LEVEL}},       // HOME › SHRED
    {{P_PATTERN, P_HALF, P_CHAOS, P_FILTER}, {P_PITCH, P_GATE, P_ROLLS, P_LEVEL}},     // SEQ › BRK SEQ
    {{P_TMPL, P_HITS, P_SHIFT, P_CURSOR}, {P_LLEN, P_LRATE, P_FXKIND, P_VARY}},        // SEQ › STEP
    {{P_KPRESET, P_KPATTERN, P_KDUCK, P_KLEVEL}, {P_KTUNE, P_KLENGTH, P_KTONE, P_KDRIVE}},   // EDIT › KICK
    {{P_PITCH, P_GATE, P_LEVEL, P_BREAK}, {P_PITCH, P_GATE, P_HALF, P_LEVEL}},         // EDIT › BREAK
    {{P_LEVEL, P_FILTER, P_RESO, P_HALF}, {P_PITCH, P_GATE, P_ROLLS, P_LEVEL}},        // LFO › MIX
};
static const char* const PAGE_NAME[PAGES] = {"HOME PERFORM", "HOME CHAOS", "HOME SHRED", "SEQ BRK SEQ", "SEQ STEP", "EDIT KICK",
                                            "EDIT BREAK", "LFO MIX"};

static u32 step_break(i32 d) {                            // the break d places on by tempo; 1 when it moved
    u32 at = 0;
    while (at < nbreaks && order[at] != ui.sel) ++at;
    i32 s2 = clampi((i32)at + d, 0, (i32)nbreaks - 1);
    if (order[s2] == ui.sel) return 0;
    ui.sel = order[s2];
    return 1;
}

// ---------------------------------------------------------------- SEQ › STEP: the lanes of one's own pattern
// LOAF BREAKER's BRK SEQ editor (its BP1-BP16, here MY 1-16). A lane (K S H L, the FX row) picked with lift / drop;
// K1 TEMPLATE: the same lane of a built-in pattern, K2 HITS: that many spread evenly (its click: none), K3 SHIFT: the
// lane a 16th later or earlier, K4 the cursor's STEP (its click: on / off); with SEL LENGTH, RATE, the FX row's
// effect, VARY. The 1-8 buttons the half bar the cursor is in, the arrows the half bar before / after (the white keys
// play as ever; SEL + 1-8 still keeps the pattern in a slot). An edit of a
// pattern not one's own makes it MY n first (the first holding no steps), in at once and kept in the slot picked last
enum { LANE_FX = 4, LANES = 5, FX_KINDS = 18, LLENS = 18 };
static const char* const LANE_NAME[LANES] = {"KICK", "SNARE", "HAT", "LOOP", "FX"};
static const char* const FX_NAME[FX_KINDS] = {"REVERSE", "ROLL 1/4", "ROLL 3/16", "ROLL 1/8", "ROLL 3/32", "ROLL 1/8T",
                                              "ROLL 1/16", "ROLL 1/16T", "ROLL 1/32", "ROLL 1/64", "RISE", "RUSH", "DIVE",
                                              "OCT DOWN", "OCT UP", "CUT", "REST", "STOP"};
static const u8 FX_V[FX_KINDS] = {0x80, 1 << 3, 2 << 3, 3 << 3, 4 << 3, 5 << 3, 6 << 3, 7 << 3, 8 << 3, 9 << 3, 10 << 3,
                                  11 << 3, 12 << 3, 13 << 3, 14 << 3, 15 << 3, 6, 7};   // (the engine's FX row bytes)
static const char* const LRATE_NAME[8] = {"1/16", "1/8", "1/4", "1/16 X2", "1/16 X3", "1/16 X4", "1/8 X2", "1/8 X3"};
static const u8 LLEN[LLENS] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 32, 64};
static Prog step_view;                                    // a built-in pattern's lanes, to show

static const Prog* step_shown() {                         // what STEP shows: MY n, else the pattern playing as it is
    u32 p = ui.p.pattern;
    if (p >= (u32)PAT_MY && p < (u32)PATTERNS) return &ui.my[p - PAT_MY];
    pattern_prog(step_view, p);
    return &step_view;
}
static u32 lane_len(const Prog* g, u32 l) {
    u32 n = l < 4u ? g->len[l] : g->fxlen;
    return n ? (n > 64u ? 64u : n) : 16u;
}
static u32 lane_raw(const Prog* g, u32 l, u32 s) {      // a step: on (1) / off, the FX row's its byte
    return l < 4u ? (g->bits[l][(s >> 5) & 1u] >> (s & 31u)) & 1u : g->fx[s & 63u];
}
static void lane_set(Prog* g, u32 l, u32 s, u32 v) {
    if (l >= 4u) g->fx[s & 63u] = (u8)v;
    else if (v) g->bits[l][(s >> 5) & 1u] |= 1u << (s & 31u);
    else g->bits[l][(s >> 5) & 1u] &= ~(1u << (s & 31u));
}
static u32 lane_on(u32 l) { return l < 4u ? 1u : FX_V[ui.fxsel < (u32)FX_KINDS ? ui.fxsel : 0u]; }   // a step put down
static u32 lane_hits(const Prog* g, u32 l) {
    u32 n = lane_len(g, l), h = 0;
    for (u32 s = 0; s < n; ++s) h += lane_raw(g, l, s) != 0u;
    return h;
}
static u32 step_window(u32 n) { return n <= 8u ? 0u : ui.cur & ~7u; }   // the half bar the white keys play

static u32 my_free() {                                    // the first MY holding no steps, MY_N none
    u32 n = 0;
    while (n < (u32)MY_N && ui.my[n].on) ++n;
    return n;
}

static Prog* my_edit() {                                  // the pattern an edit goes to (0: all sixteen hold steps)
    u32 p = ui.p.pattern;
    if (p >= (u32)PAT_MY && p < (u32)PATTERNS) return &ui.my[p - PAT_MY];
    u32 n = my_free();
    if (n >= (u32)MY_N) {
        ui.my_full = frames_seen | 1u;
        return 0;
    }
    Prog* g = &ui.my[n];
    pattern_prog(*g, p);                                  // what plays, copied (BREAK: empty, 32 steps a lane)
    ui.p.pattern = (u32)PAT_MY + n;
    ui.p.my_take = ui.p.my_take + 1u;                     // (in at once: it is what plays)
    if (ui.slot_now < (u32)SLOTS) ui.slots[ui.slot_now] = ui.p.pattern;
    for (u32 l = 0; l < (u32)LANES; ++l) ui.shifted[l] = 0;
    return g;
}

static void my_changed(Prog* g) {                         // an edit made: its on again, to the stage at once
    copy_prog(g, g);
    ui.p.my_seq = ui.p.my_seq + 1u;
}

static void step_toggle(u32 s) {                          // a white key, the STEP click: the step on / off
    u32 l = ui.lane;
    if (s >= lane_len(step_shown(), l)) return;
    Prog* g = my_edit();
    if (!g) return;
    lane_set(g, l, s, lane_raw(g, l, s) ? 0u : lane_on(l));
    ui.cur = s;
    my_changed(g);
}

static void step_turn(u32 id, i32 d) {
    u32 l = ui.lane < (u32)LANES ? ui.lane : 0u;
    if (id == P_CURSOR) {
        ui.cur = (u32)clampi((i32)ui.cur + d, 0, (i32)lane_len(step_shown(), l) - 1);
        return;
    }
    if (id == P_FXKIND) {
        ui.fxsel = (u32)clampi((i32)ui.fxsel + d, 0, FX_KINDS - 1);
        return;
    }
    if (id == P_LRATE && l == (u32)LANE_FX) return;      // (the FX row has none)
    if (id == P_TMPL) {                                   // the next built-in pattern with this lane
        Prog t;
        u32 at = ui.tmpl[l], found = 0;
        for (i32 k = d < 0 ? -d : d; k > 0; --k)
            for (u32 tries = 0; tries < (u32)PAT_MY; ++tries) {
                at = d > 0 ? (at + 1u >= (u32)PAT_MY ? 1u : at + 1u) : (at <= 1u ? (u32)PAT_MY - 1u : at - 1u);
                pattern_prog(t, at);
                if (lane_hits(&t, l)) {
                    found = 1;
                    break;
                }
            }
        if (!found) return;
        Prog* g = my_edit();
        if (!g) return;
        for (u32 s = 0; s < 64u; ++s) lane_set(g, l, s, lane_raw(&t, l, s));
        if (l < 4u) {
            g->len[l] = t.len[l];
            g->rate[l] = t.rate[l];
        } else g->fxlen = t.fxlen;
        ui.tmpl[l] = at;
        ui.shifted[l] = 0;
        my_changed(g);
        return;
    }
    Prog* g = my_edit();
    if (!g) return;
    u32 n = lane_len(g, l);
    if (id == P_HITS) {                                   // an even spread (Bresenham's: no division)
        u32 h = (u32)clampi((i32)lane_hits(g, l) + d, 0, (i32)n), m = 0, on = lane_on(l);
        for (u32 s = 0; s < n; ++s) {
            lane_set(g, l, s, m < h ? on : 0u);
            m += h;
            if (m >= n) m -= n;
        }
        ui.tmpl[l] = 0;
        ui.shifted[l] = 0;
    } else if (id == P_SHIFT) {                           // the lane round by d 16ths
        u8 was[64];
        for (u32 s = 0; s < n; ++s) was[s] = (u8)lane_raw(g, l, s);
        i32 k = d;
        while (k < 0) k += (i32)n;
        while (k >= (i32)n) k -= (i32)n;
        for (u32 s = 0; s < n; ++s) {
            u32 to = s + (u32)k;
            if (to >= n) to -= n;
            lane_set(g, l, to, was[s]);
        }
        i32 sh = ui.shifted[l] + d;
        while (sh > (i32)(n >> 1)) sh -= (i32)n;
        while (sh <= -(i32)((n + 1u) >> 1)) sh += (i32)n;
        ui.shifted[l] = sh;
    } else if (id == P_LLEN) {                            // longer: the lane again after itself
        i32 at = 0;
        while (at < LLENS && LLEN[at] != n) ++at;
        u32 nn = LLEN[clampi((at < LLENS ? at : 15) + d, 0, LLENS - 1)];
        for (u32 s = n; s < nn; ++s) {
            u32 f = s;
            while (f >= n) f -= n;
            lane_set(g, l, s, lane_raw(g, l, f));
        }
        if (l < 4u) g->len[l] = (u8)nn;
        else g->fxlen = (u8)nn;
        if (ui.cur >= nn) ui.cur = nn - 1u;
    } else if (id == P_LRATE) {
        g->rate[l] = (u8)clampi((i32)g->rate[l] + d, 0, 7);
    } else if (id == P_VARY) {
        g->vary = (u8)clampi((i32)g->vary + 5 * d, 0, 100);
    }
    my_changed(g);
}

static u32 turn_param(u32 id, i32 d) {                    // a knob's detents; 1 when the break moved
    switch (id) {
    case P_BREAK: return step_break(d);
    case P_PATTERN: ui.p.pattern = (u32)clampi((i32)ui.p.pattern + d, 0, PATTERNS - 1); break;
    case P_CHAOS: ui.p.chaos = (u32)clampi((i32)ui.p.chaos + 2 * d, 0, 100); break;
    case P_ROLLS: ui.p.rolls = (u32)clampi((i32)ui.p.rolls + 2 * d, 0, 100); break;
    case P_SEED: ui.p.seed = (u32)clampi((i32)ui.p.seed + d, 0, 255); break;
    case P_FILTER: ui.p.filter = clampi(ui.p.filter + 2 * d, -50, 50); break;
    case P_PITCH: ui.p.pitch = clampi(ui.p.pitch + d, -24, 24); break;
    case P_GATE: ui.p.gate = (u32)clampi((i32)ui.p.gate + 5 * d, 5, 100); break;
    case P_LEVEL: ui.p.level = (u32)clampi((i32)ui.p.level + 2 * d, 0, 100); break;
    case P_HALF: ui.p.half = d > 0 ? 1u : 0u; break;
    case P_RESO: ui.p.ps[PS_RESO] = clampi(ui.p.ps[PS_RESO] + 5 * d, 0, 95); break;
    case P_RDECAY: ui.p.ps[PS_ROLL_DECAY] = clampi(ui.p.ps[PS_ROLL_DECAY] + 5 * d, 0, 90); break;
    case P_RPITCH: ui.p.ps[PS_ROLL_PITCH] = clampi(ui.p.ps[PS_ROLL_PITCH] + d, -12, 12); break;
    case P_REVSPD: ui.p.ps[PS_REV_SPEED] = clampi(ui.p.ps[PS_REV_SPEED] + 10 * d, 50, 200); break;
    case P_FRZLEN: ui.p.ps[PS_FRZ_LEN] = clampi(ui.p.ps[PS_FRZ_LEN] + d, 0, 3); break;
    case P_FRZPIT: ui.p.ps[PS_FRZ_PITCH] = clampi(ui.p.ps[PS_FRZ_PITCH] + d, -12, 12); break;
    case P_HLFSPD: ui.p.ps[PS_HALF_SPEED] = clampi(ui.p.ps[PS_HALF_SPEED] + 5 * d, 25, 75); break;
    case P_STOP: ui.p.ps[PS_STOP] = clampi(ui.p.ps[PS_STOP] + d, 0, 6); break;
    case P_SPIN: ui.p.ps[PS_SPIN] = clampi(ui.p.ps[PS_SPIN] + d, 0, 5); break;
    case P_GATERATE: ui.p.ps[PS_GATE_DIV] = clampi(ui.p.ps[PS_GATE_DIV] + d, 0, 2); break;
    case P_GATELEN: ui.p.ps[PS_GATE_LEN] = clampi(ui.p.ps[PS_GATE_LEN] + 5 * d, 10, 90); break;
    case P_RNDAMT: ui.p.ps[PS_RND_AMOUNT] = clampi(ui.p.ps[PS_RND_AMOUNT] + 5 * d, 0, 100); break;
    case P_RNDPIT: ui.p.ps[PS_RND_PITCH] = clampi(ui.p.ps[PS_RND_PITCH] + d, 0, 12); break;
    case P_TARGET: ui.p.ps[PS_FLT_TARGET] = clampi(ui.p.ps[PS_FLT_TARGET] + 2 * d, -50, 50); break;
    case P_FRESO: ui.p.ps[PS_FLT_RESO] = clampi(ui.p.ps[PS_FLT_RESO] + 5 * d, 0, 95); break;
    case P_FSPEED: ui.p.ps[PS_FLT_SPEED] = clampi(ui.p.ps[PS_FLT_SPEED] + 5 * d, 0, 100); break;
    case P_TMPL: case P_HITS: case P_SHIFT: case P_CURSOR: case P_LLEN: case P_LRATE: case P_FXKIND: case P_VARY:
        step_turn(id, d);
        break;
    case P_MOVE: case P_EVERY: case P_SLEN: case P_WHERE: {
        u32 sh = ui.p.shred, mv = sh & 255u, ev = (sh >> 8) & 255u, ln = (sh >> 16) & 3u, wh = shred_where(sh);
        if (id == P_MOVE) mv = (u32)clampi((i32)mv + (d > 0 ? 1 : -1), 0, MOVES);
        else if (id == P_EVERY) {
            i32 at = 0;
            while (at < 8 && EVERY_ORDER[at] != ev) ++at;
            ev = EVERY_ORDER[clampi((at < 8 ? at : 1) + (d > 0 ? 1 : -1), 0, 7)];
        } else if (id == P_SLEN) ln = (u32)clampi((i32)ln + (d > 0 ? 1 : -1), 0, 3);
        else wh = (u32)clampi((i32)wh + (d > 0 ? 1 : -1), 0, 2);
        ui.p.shred = shred_pack(mv, ev, ln, wh);
        break;
    }
    case P_KPRESET: case P_KDRIVE: case P_KTUNE: case P_KLENGTH: case P_KTONE: {   // the kick's sound: rendered again
        u32 n = kick_count();
        if (id == P_KPRESET && n) ui.kpre = (u32)clampi((i32)ui.kpre + (d > 0 ? 1 : -1), 0, (i32)n - 1);
        else if (id == P_KDRIVE) ui.kdrive = (u32)clampi((i32)ui.kdrive + 2 * d, 0, 100);
        else if (id == P_KTUNE) ui.ktune = clampi(ui.ktune + d, -12, 12);
        else if (id == P_KLENGTH) ui.klen = (u32)clampi((i32)ui.klen + (d > 0 ? 1 : -1), 0, KICK_LENS - 1);
        else if (id == P_KTONE) ui.ktone = (u32)clampi((i32)ui.ktone + 5 * d, 0, 100);
        ui.kseq = ui.kseq + 1u;
        if (!st_running) ui.kaudition = 1;                // (stopped: heard once rendered)
        break;
    }
    case P_KPATTERN: ui.kpat = (u32)clampi((i32)ui.kpat + (d > 0 ? 1 : -1), 0, KICK_PATTERNS - 1); break;
    case P_KLEVEL: ui.klevel = (u32)clampi((i32)ui.klevel + 2 * d, 0, 100); break;
    case P_KDUCK: ui.kduck = (u32)clampi((i32)ui.kduck + 5 * d, 0, 100); break;
    default: break;
    }
    return 0;
}

static u32 keys_break() { return st_break < nbreaks ? st_break : ui.sel < nbreaks ? ui.sel : 0u; }   // the break playing

static void turn_key(u32 sl, u32 k, i32 d) {              // a held white key's knob: its loop, for the break playing
    u32 kb = keys_break(), w = keysets[kb][sl], len = ks_len(w), mode = ks_mode(w), dec = ks_decay(w);
    i32 pitch = ks_pitch(w);
    if (k == 0) {                                         // LENGTH: shortest first
        i32 at = 0;
        while (at < KEY_LENS && KEY_ORDER[at] != len) ++at;
        len = KEY_ORDER[clampi((at < KEY_LENS ? at : 4) + d, 0, KEY_LENS - 1)];
    } else if (k == 1) pitch = clampi(pitch + d, -12, 12);
    else if (k == 2) mode = (u32)clampi((i32)mode + (d > 0 ? 1 : -1), 0, KEY_MODES - 1);
    else dec = (u32)clampi((i32)dec + d, 0, KEY_DECAYS - 1);
    keysets[kb][sl] = ks_pack(len, pitch, mode, dec);
    ui.p.keys[sl] = keysets[kb][sl];
    ui.keys_of = kb;
}

static void reset_key(u32 sl, u32 k) {                    // a held white key's knob pressed: that setting as at first
    u32 kb = keys_break(), w = keysets[kb][sl], len = ks_len(w), mode = ks_mode(w), dec = ks_decay(w);
    i32 pitch = ks_pitch(w);
    if (k == 0) len = ks_len(0);
    else if (k == 1) pitch = 0;
    else if (k == 2) mode = ks_mode(0);
    else dec = ks_decay(0);
    keysets[kb][sl] = ks_pack(len, pitch, mode, dec);
    ui.p.keys[sl] = keysets[kb][sl];
    ui.keys_of = kb;
}

static void reset_pad(u32 pad, u32 k) {                   // a held pad's knob pressed: that setting as LOAF BREAKER's
    u32 id = PAD_KNOBS[pad][k];
    i32 def[PS_N];
    padset_defaults(def);
    i32 at = id == P_RATE ? PS_ROLL_DIV0 + (i32)pad : id == P_RDECAY ? PS_ROLL_DECAY : id == P_RPITCH ? PS_ROLL_PITCH
           : id == P_REVSPD ? PS_REV_SPEED : id == P_FRZLEN ? PS_FRZ_LEN : id == P_FRZPIT ? PS_FRZ_PITCH
           : id == P_HLFSPD ? PS_HALF_SPEED : id == P_STOP ? PS_STOP : id == P_SPIN ? PS_SPIN : id == P_GATERATE ? PS_GATE_DIV
           : id == P_GATELEN ? PS_GATE_LEN : id == P_RNDAMT ? PS_RND_AMOUNT : id == P_RNDPIT ? PS_RND_PITCH
           : id == P_TARGET ? PS_FLT_TARGET : id == P_FRESO ? PS_FLT_RESO : id == P_FSPEED ? PS_FLT_SPEED : -1;
    if (at >= 0) ui.p.ps[at] = def[at];
    else if (id == P_FILTER) ui.p.filter = 0;
    else if (id == P_LATCH) {
        u32 was = op1f_mask();
        pad_latch &= ~(1u << pad);
        op1f_unmask(was);
    }
}

static void turn_pad(u32 pad, u32 k, i32 d) {             // a held pad's knob
    u32 id = PAD_KNOBS[pad][k];
    if (id == P_RATE) {                                   // RATE: this roll pad's, longest first
        i32 at = 0, cur = ui.p.ps[PS_ROLL_DIV0 + pad];
        while (at < ROLL_DIVS && ROLL_ORDER[at] != cur) ++at;
        if (at >= ROLL_DIVS) at = 3;
        ui.p.ps[PS_ROLL_DIV0 + pad] = ROLL_ORDER[clampi(at + d, 0, ROLL_DIVS - 1)];   // right: shorter (LOAF BREAKER's)
    } else if (id == P_LATCH) {                           // LATCH: right on, left off
        u32 was = op1f_mask();
        pad_latch = d > 0 ? (pad_latch | (1u << pad)) : (pad_latch & ~(1u << pad));
        op1f_unmask(was);
    } else {
        turn_param(id, d);
    }
}

static u32 counted(volatile u32* now, u32* seen) {        // presses since the last look
    u32 n = *now - *seen;
    *seen = *now;
    return n;
}

static void knobs(u32 ms) {
    u32 changed = 0, brk = 0;
    // lift / drop, the arrows: on STEP the lane and the half bar, first (a knob or a key in the same frame is theirs)
    u32 lift = counted(&prev_presses, &ui.seen_prev), drop = counted(&next_presses, &ui.seen_next);
    u32 oct_l = counted(&oct_presses[0], &ui.seen_oct[0]), oct_r = counted(&oct_presses[1], &ui.seen_oct[1]);
    if (ui.page == PG_STEP && !ui.help) {
        if (lift || drop) {
            i32 l = (i32)ui.lane - (i32)lift + (i32)drop;
            while (l < 0) l += LANES;
            while (l >= LANES) l -= LANES;
            ui.lane = (u32)l;
            u32 len = lane_len(step_shown(), ui.lane);
            if (ui.cur >= len) ui.cur = len - 1u;
            lift = drop = 0;
        }
        if (oct_l || oct_r) {                             // the half bar before / after
            u32 len = lane_len(step_shown(), ui.lane);
            ui.cur = (u32)clampi((i32)ui.cur + 8 * ((i32)oct_r - (i32)oct_l), 0, (i32)len - 1);
            oct_l = oct_r = 0;
        }
    }
    for (u32 k = 0; k < 8u; ++k) {                        // the knobs: the page's (k >= 4: with SEL)
        u32 t = turned[k];
        i32 d = (i32)(t - ui.seen_turn[k]);
        ui.seen_turn[k] = t;
        if (!d) continue;
        changed = 1;
        brk |= turn_param(PAGE_KNOBS[ui.page][k >> 2][k & 3u], d);
    }
    {
        u32 kb = keys_break();                            // the keys of the break playing (a break swapped at the bar line)
        if (kb != ui.keys_of) {
            for (u32 k = 0; k < (u32)KEYS; ++k) ui.p.keys[k] = keysets[kb][k];
            ui.keys_of = kb;
            publish();
        }
    }
    for (u32 kk = 0; kk < (u32)KEYS * 4u; ++kk) {         // a held white key's knobs: its loop
        u32 t = key_turned[kk];
        i32 d = (i32)(t - ui.seen_key[kk]);
        ui.seen_key[kk] = t;
        if (!d) continue;
        changed = 1;
        turn_key(kk >> 2, kk & 3u, d);
    }
    if (counted(&key_resets, &ui.seen_key_resets) && white_focus < (u32)KEYS) {   // SEL: that key back to the defaults
        u32 kb = keys_break();
        keysets[kb][white_focus] = 0;
        ui.p.keys[white_focus] = 0;
        changed = 1;
    }
    for (u32 k = 0; k < 4u; ++k) {                        // SHR held: MOVE EVERY LENGTH WHERE
        u32 t = shr_turned[k];
        i32 d = (i32)(t - ui.seen_shr[k]);
        ui.seen_shr[k] = t;
        if (!d) continue;
        changed = 1;
        turn_param(PAGE_KNOBS[PG_SHRED][0][k], d);
    }
    for (u32 pk = 0; pk < (u32)PADS * 4u; ++pk) {         // a held pad's knobs
        u32 t = pad_turned[pk];
        i32 d = (i32)(t - ui.seen_pad[pk]);
        ui.seen_pad[pk] = t;
        if (!d) continue;
        changed = 1;
        turn_pad(pk >> 2, pk & 3u, d);
    }
    if (counted(&key_clicks, &ui.seen_key_clicks)) {      // a held key's knob pressed: PITCH 0, the others as at first
        u32 t = key_click_at;
        if ((t >> 2) < (u32)KEYS) reset_key(t >> 2, t & 3u);
        changed = 1;
    }
    if (counted(&pad_clicks, &ui.seen_pad_clicks)) {      // a held pad's
        u32 t = pad_click_at;
        if ((t >> 2) < (u32)PADS) reset_pad(t >> 2, t & 3u);
        changed = 1;
    }
    for (u32 k = 0; k < 4u; ++k) {                        // their clicks
        if (!counted(&clicks[k], &ui.seen_click[k])) continue;
        changed = 1;
        u32 id = PAGE_KNOBS[ui.page][0][k];
        if (k == 0 && id == P_BREAK) free_run = free_run ? 0u : 1u;   // the blue click on a page of the break: RUN
        else if (k == 0 && id == P_KPRESET) ui.p.kick_hits = ui.p.kick_hits + 1u;   // on the kick's: the kick, now
        else if (id == P_PATTERN) {                       // the pattern off, and back
            if (ui.p.pattern) {
                ui.pattern_back = ui.p.pattern;
                ui.p.pattern = 0;
            } else ui.p.pattern = ui.pattern_back;
        } else if (id == P_CHAOS || id == P_SEED) ui.p.seed = (ui.p.seed + 1u) & 255u;   // CHAOS's next variation
        else if (id == P_FILTER) ui.p.filter = 0;
        else if (id == P_PITCH) ui.p.pitch = 0;
        else if (id == P_HALF) ui.p.half ^= 1u;
        else if (id == P_BREAK) free_run = free_run ? 0u : 1u;
        else if (id == P_CURSOR) step_toggle(ui.cur);     // STEP: the cursor's step on / off
        else if (id == P_HITS) step_turn(P_HITS, -64);    // STEP: the lane empty
        else if (id == P_KDUCK) {                         // the kick's DUCK off, and back as it was
            if (ui.kduck) {
                ui.kduck_back = ui.kduck;
                ui.kduck = 0;
            } else ui.kduck = ui.kduck_back ? ui.kduck_back : 60u;
        }
    }
    for (u32 k = 0; k < 8u; ++k) {                        // STEP: the 1-8 buttons, the half bar's steps
        u32 n = counted(&step_keys[k], &ui.seen_step_keys[k]);
        if (!n || ui.page != PG_STEP) continue;
        u32 s = step_window(lane_len(step_shown(), ui.lane)) + k;
        for (; n && n < 16u; --n) step_toggle(s);
        changed = 1;
    }
    if (counted(&seed_presses, &ui.seen_seed)) {          // SEED: CHAOS's next variation (as the grey click on CHAOS)
        ui.p.seed = (ui.p.seed + 1u) & 255u;
        ui.seed_at = frames_seen;
        changed = 1;
    }
    if (counted(&play_presses, &ui.seen_play) & 1u) {     // PLAY: the loop on its own, and off
        free_run = free_run ? 0u : 1u;
        changed = 1;
    }
    if (counted(&stop_presses, &ui.seen_stop)) {
        free_run = 0;
        changed = 1;
    }
    if (counted(&cut_presses, &ui.seen_cut) + counted(&sel_presses[0], &ui.seen_sel[0])) {   // CHS: CHAOS off, back
        if (ui.p.chaos) {
            ui.chaos_back = ui.p.chaos;
            ui.p.chaos = 0;
        } else ui.p.chaos = ui.chaos_back ? ui.chaos_back : 40u;
        changed = 1;
    }
    if (counted(&sel_presses[2], &ui.seen_sel[2]) & 1u) {   // BTM: BREAK TIME, NORMAL and HALF
        ui.p.half ^= 1u;
        changed = 1;
    }
    if (counted(&sel_presses[8], &ui.seen_sel[8])) {        // SHR: SHRED's move at this bar's end (or the next)
        u32 ev = (ui.p.shred >> 8) & 255u;
        if ((ui.p.shred & 255u) && ev != (u32)MV_EVERY_OFF) {   // (EVERY OFF: the key its settings alone)
            ui.p.shred_fire = ui.p.shred_fire + 1u;
            publish();
        }
    }
    if (counted(&sel_presses[6], &ui.seen_sel[6]) & 1u) {   // BSQ: BRK SEQ off and back
        if (ui.p.pattern) {
            ui.pattern_back = ui.p.pattern;
            ui.p.pattern = 0;
        } else ui.p.pattern = ui.pattern_back;
        changed = 1;
    }
    u32 n = lift, m = drop;                               // ALGORITHM: the break before, after
    if (n) {
        brk |= step_break(-(i32)n);
        changed = 1;
    }
    if (m) {
        brk |= step_break((i32)m);
        changed = 1;
    }
    if (counted(&oct_zero, &ui.seen_oct_zero)) {          // OCT- and OCT+ together: the pitch back to 0
        ui.p.pitch = 0;
        changed = 1;
    }
    n = oct_l;
    m = oct_r;
    if (n || m) {
        ui.p.pitch = clampi(ui.p.pitch - (i32)n + (i32)m, -24, 24);
        changed = 1;
    }
    for (u32 t = 0; t < 4u; ++t) {                        // T1-T4: HOME (again: its next tab), SEQ, EDIT, LFO
        u32 n = counted(&page_presses[t], &ui.seen_page[t]);
        if (!n) continue;
        ui.help = 0;
        for (; n && n < 16u; --n) {                       // (each press a step, two in a frame too)
            if (t == 0) ui.page = ui.page == PG_PERFORM ? (u32)PG_CHAOS : ui.page == PG_CHAOS ? (u32)PG_SHRED : (u32)PG_PERFORM;
            else if (t == 1) ui.page = ui.page == PG_BRKSEQ ? (u32)PG_STEP : (u32)PG_BRKSEQ;
            else ui.page = t == 2 ? (ui.page == PG_KICK ? (u32)PG_BREAK : (u32)PG_KICK) : (u32)PG_MIX;
        }
    }
    if (counted(&help_presses, &ui.seen_help)) ui.help ^= 1u;
    step_mode = ui.page == PG_STEP && !ui.help ? 1u : 0u;
    {                                                     // the kick's PATTERN (KIL: none), LEVEL, DUCK to the engine
        u32 kp = kick_kill ? (u32)KP_OFF : ui.kpat;
        if (kp != ui.p.kick_pattern || ui.klevel != ui.p.kick_level || ui.kduck != ui.p.kick_duck) {
            ui.p.kick_pattern = kp;
            ui.p.kick_level = ui.klevel;
            ui.p.kick_duck = ui.kduck;
            changed = 1;
        }
    }
    if (!changed) return;
    if (ui.p.pattern) ui.pattern_back = ui.p.pattern;
    if (brk) ui.ask_brk = 1;                              // to the stage once it is decoded (the frame function)
    publish();
    ui.changed_at = ms;
    ui.dirty = 1;
}

// the picture of break i: each column's mean level, both ways from the middle
// ---------------------------------------------------------------- the kick's render

enum { KICK_WAVE = 0x4b494b00u };                         // (ui.wave_of: the picture is the kick's)
static i16* kick_buf(u32 i) {                             // two places after the waveform's picture: one played, one made
    return (i16*)(ui.memory + (u32)CACHE * (u32)LOAF_PLACE_BYTES + (u32)(WAVE_W * WAVE_H * 2) + i * (u32)LOAF_KICK_ROOM * 2u);
}

// the kick asked for (a preset, TUNE, DRIVE, TONE, LENGTH turned): made in the place not played, 8,192 samples a frame,
// then handed to the stage; the place it left is made into only a frame later (the stage has moved off it by then)
static void kick_work() {
    u32 n = kick_count();
    if (!n || !ui.memory) return;
    if (ui.kpre >= n) ui.kpre = n - 1u;
    if (ui.kjob_on && ui.kjob_seq != ui.kseq) ui.kjob_on = 0;   // (turned again meanwhile: from the start)
    if (!ui.kjob_on && ui.kdone_seq != ui.kseq && frames_seen > ui.kswap_frame + 1u) {
        const u8* slot = KICKS + 8u + 20u * ui.kpre;
        u32 len = rd32b(slot + 12), off = rd32b(slot + 16);
        kick_job_begin(ui.kjob, KICKS + off, len, ui.ktune, ui.kdrive, ui.ktone, ui.klen, (u32)LOAF_KICK_ROOM);
        ui.kjob_seq = ui.kseq;
        ui.kjob_on = 1;
    }
    if (!ui.kjob_on) return;
    if (!kick_job_run(ui.kjob, kick_buf(ui.kback), 8192u)) return;
    ui.kjob_on = 0;
    ui.kdone_seq = ui.kjob_seq;
    ui.p.kick_pcm = kick_buf(ui.kback);
    ui.p.kick_len = ui.kjob.out_len;
    ui.kback ^= 1u;
    ui.kswap_frame = frames_seen;
    if (ui.kaudition) {                                   // stopped: the new sound heard
        ui.kaudition = 0;
        ui.p.kick_hits = ui.p.kick_hits + 1u;
    }
    if (ui.wave_of == (u32)KICK_WAVE) ui.wave_of = 0xffffffffu;   // (its picture made again)
    publish();
}

static void make_kick_wave() {                            // the kick's picture: each column's peak, both ways
    ui.wave_of = KICK_WAVE;
    unsigned short* px = wave_px();
    for (u32 c = 0; c < (u32)(WAVE_W * WAVE_H); ++c) px[c] = 0;
    const i16* k = ui.p.kick_pcm;
    u32 len = k ? ui.p.kick_len : 0u;
    if (!len) return;
    u32 per = udiv(((u32)LOAF_KICK_ROOM) << 8, WAVE_W);   // (1.5 s across: the lengths compared)
    for (u32 x = 0; x < (u32)WAVE_W; ++x) {
        u32 a2 = (x * per) >> 8, z = ((x + 1u) * per) >> 8, peak = 0;
        if (z > len) z = len;
        for (u32 j = a2; j < z; ++j) {
            i32 v = k[j];
            u32 m = (u32)(v < 0 ? -v : v);
            if (m > peak) peak = m;
        }
        u32 h = (peak * (u32)(WAVE_H / 2 - 2)) >> 15;
        for (u32 y = (u32)(WAVE_H / 2) - h; y <= (u32)(WAVE_H / 2) + h; ++y) px[y * WAVE_W + x] = (unsigned short)AMBER;
    }
}

static void make_wave(u32 i) {
    ui.wave_of = i;
    unsigned short* px = wave_px();
    for (u32 c = 0; c < (u32)(WAVE_W * WAVE_H); ++c) px[c] = 0;
    if (i >= nbreaks || ready[i] != 1u) {
        ui.wave_of = 0xffffffffu;
        return;
    }
    const Break* b = &breaks[i];
    u32 per = udiv(b->len << 8, WAVE_W);                  // samples a column, Q8
    for (u32 x = 0; x < (u32)WAVE_W; ++x) {
        u32 a2 = (x * per) >> 8, z = ((x + 1u) * per) >> 8, sum = 0;
        if (z > b->len) z = b->len;
        for (u32 j = a2; j < z; ++j) {
            i32 v = b->pcm[j];
            sum += (u32)(v < 0 ? -v : v);
        }
        // the column's mean level, three times over (the breaks are loud and limited: their peaks fill the picture)
        u32 mean = z > a2 ? udiv(sum, z - a2) : 0u, h = (mean * 3u * (u32)(WAVE_H / 2 - 2)) >> 15;
        if (h > (u32)(WAVE_H / 2 - 2)) h = WAVE_H / 2 - 2;
        for (u32 y = (u32)(WAVE_H / 2) - h; y <= (u32)(WAVE_H / 2) + h; ++y) px[y * WAVE_W + x] = (unsigned short)LIGHT;
    }
}

static int text_w(const char* t, int scale) {
    int n = 0;
    while (t[n]) ++n;
    return n ? (6 * n - 1) * scale : 0;
}

static void text_at(void* c, int x, int y, const char* t, unsigned colour, int scale) { op1f_paint_text(c, x, y, t, colour, scale); }

static void text_mid(void* c, int mid, int y, const char* t, unsigned colour, int scale) {
    op1f_paint_text(c, mid - (text_w(t, scale) >> 1), y, t, colour, scale);
}

static unsigned role_colour(u32 r) {
    return r & 1u ? RED : r & 2u ? AMBER : r & 4u ? SKY : GREY;
}

static void card(void* c, int x, const char* name, const char* value, unsigned colour, u32 lit) {
    op1f_paint_box(c, x, 189, 112, 32, lit ? colour : DARKER);
    op1f_paint_box(c, x, 189, 112, 2, colour);
    text_mid(c, x + 56, 192, name, lit ? BLACK : colour, 1);
    int scale = text_w(value, 2) <= 108 ? 2 : 1;          // a long value in the small letters
    text_mid(c, x + 56, scale == 2 ? 203 : 206, value, lit ? BLACK : WHITE, scale);
}

static void param_text(u32 id, char* out) {
    u32 at = 0;
    out[0] = 0;
    switch (id) {
    case P_BREAK: put(out, 0, ui.sel < nbreaks ? breaks[ui.sel].name : "-"); break;
    case P_PATTERN: put(out, 0, pattern_name(ui.p.pattern)); break;
    case P_CHAOS: if (ui.p.chaos) put_int(out, 0, (i32)ui.p.chaos); else put(out, 0, "OFF"); break;
    case P_ROLLS: if (ui.p.rolls) put_int(out, 0, (i32)ui.p.rolls); else put(out, 0, "OFF"); break;
    case P_SEED: put_int(out, put(out, 0, "#"), (i32)ui.p.seed); break;
    case P_FILTER:
        if (!ui.p.filter) put(out, 0, "OFF");
        else put_int(out, put(out, 0, ui.p.filter < 0 ? "LP " : "HP "), ui.p.filter < 0 ? -ui.p.filter : ui.p.filter);
        break;
    case P_PITCH: at = put(out, 0, ui.p.pitch > 0 ? "+" : ""); put_int(out, at, ui.p.pitch); break;
    case P_GATE: if (ui.p.gate < 100u) put_int(out, 0, (i32)ui.p.gate); else put(out, 0, "OFF"); break;
    case P_LEVEL: put_int(out, 0, (i32)ui.p.level); break;
    case P_HALF: put(out, 0, ui.p.half ? "HALF" : "NORMAL"); break;
    case P_RESO: put(out, put_int(out, 0, ui.p.ps[PS_RESO]), "%"); break;
    case P_RDECAY:
        if (ui.p.ps[PS_ROLL_DECAY]) put(out, put_int(out, put(out, 0, "DOWN "), ui.p.ps[PS_ROLL_DECAY]), "%");
        else put(out, 0, "OFF");
        break;
    case P_RPITCH: case P_FRZPIT:
        {
            i32 v = ui.p.ps[id == P_RPITCH ? PS_ROLL_PITCH : PS_FRZ_PITCH];
            put(out, put_int(out, put(out, 0, v > 0 ? "+" : ""), v), "ST");
        }
        break;
    case P_REVSPD: times(out, ui.p.ps[PS_REV_SPEED]); break;
    case P_FRZLEN: put(out, 0, FRZ_NAME[clampi(ui.p.ps[PS_FRZ_LEN], 0, 3)]); break;
    case P_HLFSPD: times(out, ui.p.ps[PS_HALF_SPEED]); break;
    case P_STOP: put(out, 0, STOP_NAME[clampi(ui.p.ps[PS_STOP], 0, 6)]); break;
    case P_SPIN: put(out, 0, SPIN_NAME[clampi(ui.p.ps[PS_SPIN], 0, 5)]); break;
    case P_GATERATE: put(out, 0, GATE_NAME[clampi(ui.p.ps[PS_GATE_DIV], 0, 2)]); break;
    case P_GATELEN: put(out, put_int(out, 0, ui.p.ps[PS_GATE_LEN]), "%"); break;
    case P_RNDAMT: put(out, put_int(out, 0, ui.p.ps[PS_RND_AMOUNT]), "%"); break;
    case P_RNDPIT: put(out, put_int(out, 0, ui.p.ps[PS_RND_PITCH]), "ST"); break;
    case P_TARGET:
        {
            i32 v = ui.p.ps[PS_FLT_TARGET];
            if (!v) put(out, 0, "OFF");
            else put_int(out, put(out, 0, v < 0 ? "LP " : "HP "), v < 0 ? -v : v);
        }
        break;
    case P_FRESO: put(out, put_int(out, 0, ui.p.ps[PS_FLT_RESO]), "%"); break;
    case P_FSPEED: put(out, put_int(out, 0, ui.p.ps[PS_FLT_SPEED]), "%"); break;
    case P_MOVE: put(out, 0, MOVE_NAME[clampi((i32)(ui.p.shred & 255u), 0, MOVES)]); break;
    case P_EVERY: put(out, 0, EVERY_NAME[((ui.p.shred >> 8) & 255u) < 8u ? (ui.p.shred >> 8) & 255u : 0u]); break;
    case P_SLEN: put(out, 0, SLEN_NAME[(ui.p.shred >> 16) & 3u]); break;
    case P_WHERE: put(out, 0, WHERE_NAME[shred_where(ui.p.shred)]); break;
    case P_KPRESET: {
        if (!kick_count()) { put(out, 0, "NO KICKS"); break; }
        char nm[13];
        const char* k = kick_name(ui.kpre);
        for (u32 c = 0; c < 12u; ++c) nm[c] = k[c];
        nm[12] = 0;
        put(out, 0, nm);
        break;
    }
    case P_KPATTERN: put(out, 0, KPAT_NAME[ui.kpat < (u32)KICK_PATTERNS ? ui.kpat : 0u]); break;
    case P_KDRIVE: if (ui.kdrive) put_int(out, 0, (i32)ui.kdrive); else put(out, 0, "OFF"); break;
    case P_KLEVEL: put_int(out, 0, (i32)ui.klevel); break;
    case P_KTUNE: put(out, put_int(out, put(out, 0, ui.ktune > 0 ? "+" : ""), ui.ktune), "ST"); break;
    case P_KLENGTH: put(out, 0, KLEN_NAME[ui.klen < (u32)KICK_LENS ? ui.klen : 0u]); break;
    case P_KTONE: if (ui.ktone >= 100u) put(out, 0, "OPEN"); else put_int(out, 0, (i32)ui.ktone); break;
    case P_KDUCK: if (ui.kduck) put_int(out, 0, (i32)ui.kduck); else put(out, 0, "OFF"); break;
    case P_TMPL: put(out, 0, ui.tmpl[ui.lane] ? pattern_name(ui.tmpl[ui.lane]) : "-"); break;
    case P_HITS: put_int(out, 0, (i32)lane_hits(step_shown(), ui.lane)); break;
    case P_SHIFT: put_int(out, put(out, 0, ui.shifted[ui.lane] > 0 ? "+" : ""), ui.shifted[ui.lane]); break;
    case P_CURSOR: put_int(out, put(out, put_int(out, 0, (i32)ui.cur + 1), "/"), (i32)lane_len(step_shown(), ui.lane)); break;
    case P_LLEN: put_int(out, 0, (i32)lane_len(step_shown(), ui.lane)); break;
    case P_LRATE: put(out, 0, ui.lane < 4u ? LRATE_NAME[step_shown()->rate[ui.lane] & 7u] : "-"); break;
    case P_FXKIND: put(out, 0, FX_NAME[ui.fxsel < (u32)FX_KINDS ? ui.fxsel : 0u]); break;
    case P_VARY: if (step_shown()->vary) put(out, put_int(out, 0, step_shown()->vary), "%"); else put(out, 0, "OFF"); break;
    default: break;
    }
}

static const char* param_name(u32 id) {
    static const char* const N[] = {"", "BREAK", "PATTERN", "CHAOS", "ROLLS", "SEED", "BRK FLT", "PITCH", "GATE", "LEVEL", "BREAK TIME", "RESO",
                                    "RATE", "DECAY", "PITCH", "SPEED", "LENGTH", "PITCH", "SPEED", "STOP", "SPIN UP", "RATE", "LENGTH",
                                    "AMOUNT", "PITCH", "TARGET", "RESO", "SPEED", "LATCH",
                                    "MOVE", "EVERY", "LENGTH", "WHERE", "LENGTH", "PITCH", "MODE", "DECAY",
                                    "KICK", "PATTERN", "DRIVE", "LEVEL", "TUNE", "LENGTH", "TONE", "DUCK",
                                    "TEMPLATE", "HITS", "SHIFT", "STEP", "LENGTH", "RATE", "FX", "VARY"};
    return id <= (u32)P_VARY ? N[id] : "";
}

static u32 param_lit(u32 id) {
    switch (id) {
    case P_PATTERN: return ui.p.pattern != 0;
    case P_CHAOS: return ui.p.chaos != 0;
    case P_ROLLS: return ui.p.rolls != 0;
    case P_FILTER: return ui.p.filter != 0;
    case P_PITCH: return ui.p.pitch != 0;
    case P_GATE: return ui.p.gate < 100u;
    case P_HALF: return ui.p.half != 0;
    case P_MOVE: return (ui.p.shred & 255u) != 0;
    case P_KPRESET: return kick_count() != 0;
    case P_KPATTERN: return ui.kpat != (u32)KP_OFF && !kick_kill;
    case P_KDRIVE: return ui.kdrive != 0;
    case P_KLEVEL: return ui.klevel != 0;
    case P_KTUNE: return ui.ktune != 0;
    case P_KLENGTH: return ui.klen != 0;
    case P_KTONE: return ui.ktone < 100u;
    case P_KDUCK: return ui.kduck != 0;
    case P_TMPL: return ui.tmpl[ui.lane] != 0;
    case P_HITS: return lane_hits(step_shown(), ui.lane) != 0;
    case P_SHIFT: return ui.shifted[ui.lane] != 0;
    case P_CURSOR: return lane_raw(step_shown(), ui.lane, ui.cur) != 0;
    case P_LRATE: return ui.lane < 4u && step_shown()->rate[ui.lane] != 0;
    case P_FXKIND: return ui.lane == (u32)LANE_FX;
    case P_VARY: return step_shown()->vary != 0;
    default: return 0;
    }
}

static const unsigned KNOB_COLOUR[4] = {BLUE, OCHRE, GREY, RED};
static const char* const SEL_NAME[10] = {"CHS", "KBR", "BTM", "KIL", "FRZ", "HLF", "BSQ", "GAT", "SHR", "FLT"};

// BRK SEQ's lanes as the engine has them (KICK SNARE HAT LOOP, the FX row), a column a 16th, the playing one lit
static void paint_lanes(void* c) {
    const Prog* g = &eng.prog;
    u32 n = st_nsteps >= 64u || g->len[0] > 32u ? 64u : 32u, w = (u32)WAVE_W / n;
    static const char* const LN[5] = {"K", "S", "H", "L", "FX"};
    static const unsigned LC[5] = {RED, AMBER, SKY, GREY, OP1F_COLOUR(0x9a, 0x6a, 0xd8)};
    if (!g->on) {
        text_mid(c, 240, WAVE_Y + 20, "BRK SEQ OFF: THE BREAK AS IT IS", GREY, 1);
        text_mid(c, 240, WAVE_Y + 34, "THE OCHRE KNOB (PATTERN) PICKS ONE", GREY, 1);
    } else {
        for (u32 l = 0; l < 5u; ++l) {
            i32 y = WAVE_Y + (i32)l * 12;
            text_at(c, 0, y + 2, LN[l], LC[l], 1);
            for (u32 st = 0; st < n; ++st) {
                u32 on;
                if (l < 4u) {
                    u32 len = g->len[l] ? g->len[l] : 16u, s2 = st;
                    while (s2 >= len) s2 -= len;
                    on = (g->bits[l][s2 >> 5] >> (s2 & 31u)) & 1u;
                } else {
                    u32 fl = g->fxlen ? g->fxlen : 16u, s2 = st;
                    while (s2 >= fl) s2 -= fl;
                    on = g->fx[s2] != 0;
                }
                i32 x = WAVE_X + 6 + (i32)(st * w);
                op1f_paint_box(c, x, y, (i32)w - 1, 10, on ? LC[l] : ((st & 3u) ? DARKER : DARK));
            }
        }
        if (st_running && eng.steps_total) {              // where BRK SEQ is: its own 16th (half time: every other)
            u32 pp = (eng.steps_total - 1u - eng.pat_org) >> (ui.p.half ? 1 : 0), x = pp;
            while (x >= n) x -= n;
            op1f_paint_box(c, WAVE_X + 6 + (i32)(x * w), WAVE_Y - 2, (i32)w - 1, 2, WHITE);
        }
    }
}

// the knobs' folder: its tabs are every page under the T key that reaches it, the page on show in front joined to the
// folder, the same T key's other pages just behind, the other T keys' dark; a held key's, pad's or SHR's knobs are in
// an amber folder of their own, its one tab their name
static const char* const TAB_NAME[PAGES] = {"PERFORM", "CHAOS", "SHRED", "BRK SEQ", "STEP", "KICK", "BREAK", "MIX"};
static const u8 PAGE_T[PAGES] = {0, 0, 0, 1, 1, 2, 2, 3};
static const char* const T_NAME[4] = {"T1", "T2", "T3", "T4"};

static void tab(void* c, int x, int w, u32 front, const char* t, unsigned bg, unsigned ink) {
    int y = front ? 172 : 175;                            // (the front tab a little taller, its corners cut)
    op1f_paint_box(c, x + 2, y, w - 4, 1, bg);
    op1f_paint_box(c, x + 1, y + 1, w - 2, 1, bg);
    op1f_paint_box(c, x, y + 2, w, 184 - y, bg);
    text_at(c, x + 6, front ? 176 : 177, t, ink, 1);
}

static void paint_folder(void* c, const char* held) {
    op1f_paint_box(c, 0, 170, 480, 16, BLACK);
    op1f_paint_box(c, 0, 186, 480, 38, held ? AMBER : MANILA);
    if (held) {
        tab(c, 4, text_w(held, 1) + 12, 1, held, AMBER, BLACK);
        return;
    }
    u32 g = PAGE_T[ui.page];
    int x = 4;
    for (u32 t = 0; t < 4u; ++t) {
        text_at(c, x, 177, T_NAME[t], t == g ? MANILA : CHIP_OFF, 1);
        x += text_w(T_NAME[t], 1) + 4;
        for (u32 p = 0; p < (u32)PAGES; ++p) {
            if (PAGE_T[p] != t) continue;
            int w = text_w(TAB_NAME[p], 1) + 12;
            if (p == ui.page) tab(c, x, w, 1, TAB_NAME[p], MANILA, BLACK);
            else if (t == g) tab(c, x, w, 0, TAB_NAME[p], MANILA_BACK, BLACK);
            else tab(c, x, w, 0, TAB_NAME[p], TAB_OFF, GREY);
            x += w + 2;
        }
        x += 6;
    }
}

// STEP: the pattern's lanes (MY n, or the one playing as it is), the lane picked lit, the half bar the white keys play
// marked over it and the cursor's step under it
static void paint_step(void* c) {
    const Prog* g = step_shown();
    static const char* const LN[LANES] = {"K", "S", "H", "L", "FX"};
    static const unsigned LC[LANES] = {RED, AMBER, SKY, GREY, OP1F_COLOUR(0x9a, 0x6a, 0xd8)};
    u32 most = 0, lane = ui.lane < (u32)LANES ? ui.lane : 0u;
    for (u32 l = 0; l < (u32)LANES; ++l)
        if (lane_len(g, l) > most) most = lane_len(g, l);
    u32 cols = most > 32u ? 64u : 32u, w = cols == 64u ? 7u : 14u;
    for (u32 l = 0; l < (u32)LANES; ++l) {
        i32 y = WAVE_Y + (i32)l * 12;
        u32 n = lane_len(g, l);
        if (l == lane) {
            op1f_paint_box(c, 0, y, 13, 10, LC[l]);
            text_at(c, 1, y + 2, LN[l], BLACK, 1);
        } else text_at(c, 0, y + 2, LN[l], LC[l], 1);
        for (u32 st = 0, s2 = 0; st < cols; ++st, ++s2) {
            if (s2 >= n) s2 = 0;
            i32 x = WAVE_X + 6 + (i32)(st * w);
            op1f_paint_box(c, x, y, (i32)w - 1, 10, lane_raw(g, l, s2) ? LC[l] : ((st & 3u) ? DARKER : DARK));
        }
        if (l != lane) continue;
        u32 w0 = step_window(n);
        for (u32 k = 0; k < 8u && w0 + k < n; ++k)        // the white keys' half bar, over the lane
            op1f_paint_box(c, WAVE_X + 6 + (i32)((w0 + k) * w), y - 1, (i32)w - 1, 1, WHITE);
        if (ui.cur < n) op1f_paint_box(c, WAVE_X + 6 + (i32)(ui.cur * w), y + 10, (i32)w - 1, 2, WHITE);   // the cursor
    }
    if (st_running && eng.steps_total) {                  // where the pattern is
        u32 pp = (eng.steps_total - 1u - eng.pat_org) >> (ui.p.half ? 1 : 0), x = pp;
        while (x >= cols) x -= cols;
        op1f_paint_box(c, WAVE_X + 6 + (i32)(x * w), WAVE_Y - 2, (i32)w - 1, 1, MID);
    }
    u32 at = 0, n = lane_len(g, lane), w0 = step_window(n), p = ui.p.pattern;
    unsigned col = LIGHT;
    if (ui.my_full && frames_seen - ui.my_full < 180u) {
        at = put(ui.text, 0, "MY 1-16 FULL: EMPTY ONE, CLICK HITS");
        col = RED;
    } else if (p >= (u32)PAT_MY && p < (u32)PATTERNS) {
        at = put(ui.text, put(ui.text, put(ui.text, 0, pattern_name(p)), "  "), LANE_NAME[lane]);
    } else if (my_free() < (u32)MY_N) {
        at = put(ui.text, put(ui.text, put(ui.text, 0, pattern_name(p)), ": AN EDIT MAKES IT "), pattern_name((u32)PAT_MY + my_free()));
    } else at = put(ui.text, put(ui.text, 0, pattern_name(p)), ": MY 1-16 FULL");
    (void)at;
    text_at(c, WAVE_X, WAVE_Y + 64, ui.text, col, 1);
    at = put_int(ui.text, put(ui.text, 0, "BUTTONS 1-8: STEPS "), (i32)w0 + 1);
    at = put_int(ui.text, put(ui.text, at, "-"), (i32)(w0 + 8u < n ? w0 + 8u : n));
    at = put_int(ui.text, put(ui.text, at, " OF "), (i32)n);
    (void)at;
    text_at(c, WAVE_X, WAVE_Y + 73, ui.text, MID, 1);
    text_at(c, WAVE_X + WAVE_W - text_w("LIFT/DROP: LANE   < >: 8 STEPS", 1), WAVE_Y + 73, "LIFT/DROP: LANE   < >: 8 STEPS", MID, 1);
}

static void paint_help(void* c) {
    static const char* const L[] = {
        "LOAF BREAKER'S BUTTONS",
        "PLAY  PLAY / STOP THE LOOP (REC+PLAY: TAPE)",
        "STOP  STOP     SHIFT  SEL (+KNOB, +BLACK KEY)",
        "< >   OCT- OCT+: PITCH (BOTH: 0)",
        "T1 HOME (AGAIN: CHAOS, SHRED)  T2 SEQ (AGAIN: STEP)  T3 KICK/BREAK  T4 MIX",
        "1-8   CHS KBR BTM KIL BSQ SHR(HOLD: KNOBS) LATCH SEED",
        "LIFT / DROP  BREAK BEFORE / AFTER",
        "SCISSORS  CHS: CHAOS OFF / ON",
        "SEL+BLACK  CHS KBR BTM KIL FRZ HLF BSQ GAT SHR FLT",
        "HOLD A KEY + K1-K4: ITS SETTINGS (WHITE: ITS LOOP)",
        "SEL+WHITE 1 2  SLICES 15 16      HELP: CLOSE",
        "STEP  LIFT/DROP LANE  1-8 STEPS  < > HALF BAR",
    };
    op1f_paint_box(c, 0, 0, 480, 224, BLACK);
    for (u32 i = 0; i < 12u; ++i) text_at(c, 10, 6 + (i32)i * 19, L[i], i ? LIGHT : RED, i ? 1 : 2);
}

static int paint_kick_page(void* c) {                     // the kick's picture in the break's place; 0: no kicks pack
    op1f_paint_box(c, WAVE_X, WAVE_Y, WAVE_W, WAVE_H, BLACK);
    if (!kick_count()) {
        text_at(c, WAVE_X + 12, WAVE_Y + 30, "NO KICKS: KICKS.BIN IS NOT THERE", RED, 2);
        return 1;
    }
    if (ui.wave_of != (u32)KICK_WAVE) make_kick_wave();
    op1f_paint_block(c, WAVE_X, WAVE_Y, WAVE_W, WAVE_H, wave_px(), WAVE_W, 0);
    if (ui.kjob_on) text_at(c, WAVE_X + 6, WAVE_Y + 4, "MAKING", GREY, 1);
    return 1;
}

static void shred_cards(void* c) {                        // SHR's knobs: SHRED's MOVE EVERY LENGTH WHERE
    for (u32 k = 0; k < 4u; ++k) {
        u32 id = PAGE_KNOBS[PG_SHRED][0][k];
        param_text(id, ui.text);
        card(c, 4 + (i32)k * 120, param_name(id), ui.text, KNOB_COLOUR[k], 1u);
    }
}

static void pad_cards(void* c, u32 fp) {                  // a black key's knobs (LOAF BREAKER's PAD_KNOB)
    for (u32 k = 0; k < 4u; ++k) {
        u32 id = PAD_KNOBS[fp][k];
        if (id == P_NONE) continue;
        if (id == P_LATCH) put(ui.text, 0, (pad_latch >> fp) & 1u ? "ON" : "OFF");
        else if (id == P_RATE) put(ui.text, 0, ROLL_NAME[clampi(ui.p.ps[PS_ROLL_DIV0 + fp], 0, ROLL_DIVS - 1)]);
        else param_text(id, ui.text);
        card(c, 4 + (i32)k * 120, param_name(id), ui.text, KNOB_COLOUR[k], id == P_LATCH ? (pad_latch >> fp) & 1u : 1u);
    }
}

static void paint(void* c, u32 shift) {
    if (ui.help) {
        paint_help(c);
        return;
    }
    op1f_paint_box(c, 0, 0, 480, 224, BLACK);
    u32 shown = st_break < nbreaks ? st_break : ui.sel;
    const Break* b = shown < nbreaks ? &breaks[shown] : 0;
    // the head: the name, the break, the page, the clock; under it what plays where
    text_at(c, 8, 6, "LOAF", RED, 3);
    u32 at = put(ui.text, 0, ui.sel < nbreaks ? breaks[ui.sel].name : "-");
    if (ui.sel != shown && st_running) at = put(ui.text, at, " >");     // waiting for the bar line
    text_at(c, 86, 6, ui.text, WHITE, 2);
    text_at(c, 86, 26, PAGE_NAME[ui.page], GREY, 1);
    if (st_moving) text_at(c, 86 + text_w(PAGE_NAME[ui.page], 1) + 10, 26, "SHRED", AMBER, 1);   // a move playing
    at = 0;
    if (!bank_ok) at = put(ui.text, 0, "NO BANK");
    else if (!ui.memory) at = put(ui.text, 0, "MEMORY...");
    else if (!ready[ui.sel] && !st_running) {
        at = put(ui.text, 0, "LOADING");
    } else {
        u32 why = st_why;
        at = put(ui.text, 0, why == 1u ? "TAPE " : why == 2u ? "MIDI " : why == 3u ? "RUN " : "STOP ");
        if (st_running && st_step >= 0) {
            at = put_int(ui.text, at, st_step + 1);
            at = put(ui.text, at, "/");
            at = put_int(ui.text, at, (i32)st_nsteps);
        }
    }
    text_at(c, 472 - text_w(ui.text, 2), 6, ui.text, st_running ? AMBER : GREY, 2);
    // the line under it: whether the sound has a way out, and the last key the page saw
    {
        u32 ok_master = op1f_stage(&op1f_card_loaf, ASK_MASTER) > 0;
        u32 h = run_host;
        if (!ok_master && ui.memory) at = put(ui.text, 0, "NO SOUND: THE CPU BUDGET OF STAGES IS FULL, SEE THE LOG");
        else if (h >= (u32)HOSTS) at = put(ui.text, 0, "SEQ: SWITCH LOAF ON");
        else {
            at = put(ui.text, 0, h ? "DRUM" : "SYNTH");
            at = put(ui.text, at, run_on[h] ? " ON" : " OFF");
            at = put(ui.text, at, st_where == 1u ? "  OUT INSTR" : st_where == 2u ? "  OUT MASTER" : "  OUT -");
        }
        if (last_key != 0xffffffffu) {
            at = put(ui.text, at, "  KEY ");
            at = put_int(ui.text, at, (i32)last_key);
        }
        u32 bad = (!ok_master && ui.memory) || h >= (u32)HOSTS;
        text_at(c, 472 - text_w(ui.text, 1), 26, ui.text, bad ? RED : MID, 1);
    }
    if (ui.page == PG_KICK && !paint_kick_page(c)) return;
    if (!b || ready[shown] != 1u) return;
    if (ui.page == PG_BRKSEQ) {
        paint_lanes(c);
    } else if (ui.page == PG_STEP) {
        paint_step(c);
    } else if (ui.page == PG_KICK) {
    } else {
        if (ui.wave_of != shown) make_wave(shown);
        // the slices: the one sounding lit, a key's loop in blue, a roll's in red; the roles on top
        u32 n = b->nslices;
        for (u32 s2 = 0; s2 < n; ++s2) {
            i32 x0 = WAVE_X + (i32)muldiv(b->slice[s2], WAVE_W, b->len), x1 = WAVE_X + (i32)muldiv(b->slice[s2 + 1], WAVE_W, b->len);
            unsigned bg = (s2 & 1u) ? DARKER : BLACK;
            if ((i32)s2 == st_roll) bg = OP1F_COLOUR(0x5a, 0x14, 0x0e);
            else if ((i32)s2 == st_key) bg = OP1F_COLOUR(0x1e, 0x30, 0x46);
            else if ((i32)s2 == st_slice) bg = DARK;
            op1f_paint_box(c, x0, WAVE_Y, x1 - x0, WAVE_H, bg);
            op1f_paint_box(c, x0, WAVE_Y, 1, WAVE_H, DARK);
        }
        if (ui.wave_of == shown) op1f_paint_block(c, WAVE_X, WAVE_Y, WAVE_W, WAVE_H, wave_px(), WAVE_W, 0);   // the waveform
        for (u32 s2 = 0; s2 < n; ++s2) {                  // the roles, on top
            u8 r = b->roles[s2];
            char t[2] = {(char)(r & 1u ? 'K' : r & 2u ? 'S' : r & 4u ? 'H' : r & 8u ? 'P' : 0), 0};
            if (!t[0]) continue;
            i32 x0 = WAVE_X + (i32)muldiv(b->slice[s2], WAVE_W, b->len);
            op1f_paint_box(c, x0 + 1, WAVE_Y, 9, 11, BLACK);
            text_at(c, x0 + 3, WAVE_Y + 2, t, role_colour(r), 1);
        }
        if (st_slice >= 0) {                              // the playhead
            i32 x = WAVE_X + (i32)muldiv(st_pos, WAVE_W, b->len);
            op1f_paint_box(c, x, WAVE_Y, 2, WAVE_H, WHITE);
        }
    }
    // 1-8: the eight effects, lit while on (SEED a moment after its press); STEP has its own use for them
    if (ui.page != PG_STEP) {
        for (u32 i = 0; i < (u32)SLOTS; ++i) {
            i32 x = 8 + (i32)i * 58;
            u32 lit = i == (u32)B8_CHS ? ui.p.chaos != 0 : i == (u32)B8_KBR ? kill_latch : i == (u32)B8_BTM ? ui.p.half
                    : i == (u32)B8_KIL ? kick_kill : i == (u32)B8_BSQ ? ui.p.pattern != 0 : i == (u32)B8_SHR ? (st_moving || shr_down)
                    : i == (u32)B8_LATCH ? latch_mode : frames_seen - ui.seed_at < 12u;
            op1f_paint_box(c, x, FX_Y, 56, 18, lit ? SKY : DARK);
            char t[12];
            u32 at = put_int(t, 0, (i32)i + 1);
            at = put(t, at, " ");
            put(t, at, B8_NAME[i]);
            text_mid(c, x + 28, FX_Y + 6, t, lit ? BLACK : WHITE, 1);
        }
    }
    // the black keys: the pads (with SEL, their SEL layer); held filled, latched outlined
    u32 latch = pad_latch, held = st_pads;
    for (u32 k = 0; k < (u32)PADS; ++k) {
        i32 x = 8 + (i32)k * 47;
        u32 on = (held >> k) & 1u, la = (latch >> k) & 1u;
        unsigned col = k < 3u ? RED : AMBER;
        if (shift) {
            u32 sl = SEL_LAYER[k];
            u32 lit = sl == SL_LATCH ? la : sl == SL_KBR ? kill_latch : sl == SL_BTM ? ui.p.half : sl == SL_BSQ ? ui.p.pattern != 0
                      : sl == SL_SHR ? st_moving : sl == SL_KIL ? kick_kill : ui.p.chaos != 0;
            op1f_paint_box(c, x, 124, 44, 18, lit ? SKY : DARK);
            text_mid(c, x + 22, 130, SEL_NAME[k], lit ? BLACK : WHITE, 1);
        } else {
            op1f_paint_box(c, x, 124, 44, 18, on ? col : la ? DARK : DARKER);
            if (la && !on) op1f_paint_box(c, x, 140, 44, 2, col);
            text_mid(c, x + 22, 130, PAD_NAME[k], on ? BLACK : la ? col : GREY, 1);
        }
    }
    // the white keys: the slice each plays (with SEL, the first two: slices 15 and 16)
    u32 n = b->nslices;
    for (u32 w = 0; w < 14u; ++w) {
        i32 x = 8 + (i32)w * 33;
        u32 s2 = w + (shift ? 14u : 0u);
        while (s2 >= n) s2 -= n;
        u32 lit = (i32)s2 == st_slice || (i32)s2 == st_key;
        u32 dim = shift && w >= 2u;
        op1f_paint_box(c, x, 145, 30, 24, lit ? LIGHT : dim ? DARKER : DARK);
        put_int(ui.text, 0, (i32)s2 + 1);
        text_mid(c, x + 15, 150, ui.text, lit ? BLACK : dim ? MID : WHITE, 2);
        if (s2 < (u32)KEYS && keysets[keys_break()][s2]) op1f_paint_box(c, x + 24, 147, 4, 4, AMBER);   // a loop of its own
    }
    // the knobs: a held white key's (its loop), a held pad's (LOAF BREAKER: K1-K4 tune the key held), SHR's, else the
    // page's (with SEL, their second set)
    u32 wf = white_focus;
    if (focus_white && wf < (u32)KEYS && ((white_held >> wf) & 1u)) {
        u32 w = keysets[keys_break()][wf];
        at = put_int(ui.text, put(ui.text, 0, "KEY "), (i32)wf + 1);
        paint_folder(c, ui.text);
        for (u32 k = 0; k < 4u; ++k) {
            if (k == 0) {                                 // LENGTH, as music for this break
                u32 len = ks_len(w), q8 = b ? (u32)muldiv(KEY_SL_Q8[len], b->bars * 16u, b->nslices ? b->nslices : 16u) : 0u;
                static const u16 Q8[11] = {64, 128, 256, 384, 512, 768, 1024, 1536, 2048, 4096, 8192};
                static const char* const QN[11] = {"1/64", "1/32", "1/16", "3/32", "1/8", "3/16", "1/4", "3/8", "1/2", "1 BAR", "2 BARS"};
                static const char* const SN[KEY_LENS] = {"1/8 SL", "1/4 SL", "1/2 SL", "1 SLICE", "2 SL", "4 SL", "8 SL", "16 SL",
                                                         "1.5 SL", "3 SL", "0.75 SL"};
                const char* t = SN[len];
                for (u32 i = 0; i < 11u; ++i)
                    if (Q8[i] == q8) t = QN[i];
                put(ui.text, 0, t);
            } else if (k == 1) {
                i32 v = ks_pitch(w);
                put(ui.text, put_int(ui.text, put(ui.text, 0, v > 0 ? "+" : ""), v), "ST");
            } else if (k == 2) put(ui.text, 0, KMODE_NAME[ks_mode(w)]);
            else if (ks_decay(w)) put(ui.text, put_int(ui.text, 0, KDECAY_MS[ks_decay(w)]), " MS");
            else put(ui.text, 0, "OFF");
            card(c, 4 + (i32)k * 120, k == 0 ? "LENGTH" : k == 1 ? "PITCH" : k == 2 ? "MODE" : "DECAY", ui.text, KNOB_COLOUR[k],
                 k == 3 ? ks_decay(w) != 0u : 1u);
        }
        return;
    }
    if (shr_down) {
        paint_folder(c, "SHRED");
        shred_cards(c);
        return;
    }
    u32 fp = pad_focus;
    if (fp < (u32)PADS && ((pad_mask >> fp) & 1u)) {
        paint_folder(c, PAD_TITLE[fp]);
        pad_cards(c, fp);
        return;
    }
    paint_folder(c, 0);
    for (u32 k = 0; k < 4u; ++k) {
        u32 id = PAGE_KNOBS[ui.page][shift ? 1 : 0][k];
        if (id == P_NONE) continue;
        param_text(id, ui.text);
        card(c, 4 + (i32)k * 120, param_name(id), ui.text, KNOB_COLOUR[k], param_lit(id));
    }
}

// the page before the start: the breaks loaded, or at the first start split into files of their own (some seconds)
static void paint_preparing(void* c) {
    op1f_paint_box(c, 0, 0, 480, 224, BLACK);
    if (!prep.split) {
        text_at(c, 133, 100, "LOADING THE BREAKS", LIGHT, 2);
        return;
    }
    text_at(c, 61, 84, "FIRST START: FILING THE BREAKS", LIGHT, 2);
    char t[40];
    u32 at = put_int(t, 0, (i32)prep.written);
    at = put(t, at, " OF ");
    put_int(t, at, (i32)LOAF_SPLIT_TOTAL);
    text_at(c, 193, 120, t, GREY, 2);
}

static u32 said_blocks;

extern "C" void loaf_frame(const Op1fFrame* now) OP1F_NAMED("loaf_frame");
extern "C" void loaf_frame(const Op1fFrame* now) {
    if (now->bytes < (u32)FRAME_LEVEL_4) return;
    ++frames_seen;
    if (!ui.started) {
        if (!prepare(now)) {
            if (!ui.stood && op1f_page_stand_in(&op1f_card_loaf, ASK_SEQ, 0)) ui.stood = 1;
            if (now->page == &op1f_card_loaf && now->canvas != 0) paint_preparing(now->canvas);
            return;
        }
        ui.started = 1;
        ui.wave_of = 0xffffffffu;
        read_bank();
        defaults();
        if (bank_ok) load();
        publish();
        if (ui.memory) ui.ask_brk = 1;                    // (the memory came before the start)
    }
    if (!ui.stood) {
        if (op1f_page_stand_in(&op1f_card_loaf, ASK_SEQ, 0)) ui.stood = 1;
        else if (!ui.refusal_said) {
            ui.refusal_said = 1;
            say(10, "the base did not take its page");
        }
    }
    if (!bank_ok) return;
    if (!ui.memory) {
        ui.memory = (u8*)op1f_memory(&op1f_card_loaf, ASK_MEMORY);
        if (ui.memory) {
            ui.ask_brk = 1;
            op1f_log(3, LOG_FILE, 22, "loaf: memory ready at %08x", (u32)ui.memory);
        }
    }
    knobs(now->ms);
    if (ui.memory) {                                      // the break picked: decoded, then to the stage; its neighbours next
        want(ui.sel);
        want(st_break);
        work_job();
        kick_work();
        if (ui.ask_brk && ready[ui.sel] == 1u) {
            ui.ask_brk = 0;
            queued_brk = ui.sel;
            push(EV_BREAK, ui.sel, 0, 0);
            if (!ui.said_ready) {
                ui.said_ready = 1;
                op1f_log(3, LOG_FILE, 23, "loaf: %s decoded and handed to the stage, frame %u", breaks[ui.sel].name, frames_seen);
            }
        }
        if (!job.busy) {
            u32 at = 0;
            while (at < nbreaks && order[at] != ui.sel) ++at;
            if (at + 1u < nbreaks && !ready[order[at + 1u]]) begin_job(order[at + 1u]);
            else if (at > 0u && !ready[order[at - 1u]]) begin_job(order[at - 1u]);
        }
    }
    if (ui.dirty && now->ms - ui.changed_at >= (u32)SETTLE_MS && !now->disk) save(now->disk);
    if (now->page == &op1f_card_loaf && now->canvas != 0) paint(now->canvas, now->shift);
    if (frames_seen - said_blocks >= 3600u) {             // a line now and then: the stage's blocks and what was lost
        said_blocks = frames_seen;
        op1f_log(3, LOG_FILE, 40, "loaf: %u blocks played, out %s (%u at the instrument, %u at the master), %u held at full scale, %u keys lost, %u breaks decoded, running %u",
                 st_blocks, st_where == 1u ? "at the instrument" : st_where == 2u ? "at the master" : "nowhere yet", st_inst_calls,
                 st_master_calls, st_clipped, ring_lost, decoded, st_running);
    }
}
