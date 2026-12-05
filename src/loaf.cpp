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
//     after a click of the blue knob on its page;
//   its page (the sequencer's screen): the break and its slices with their roles, the pads, the keys, and four knobs:
//     blue BREAK, ochre PATTERN (the break as it is, BRK SEQ's presets and SHRED's schemes), grey CHAOS, red FILTER;
//     with shift PITCH, GATE, ROLLS, LEVEL. Clicks: blue RUN / STOP, ochre the pattern off and back, grey a new SEED,
//     red the filter back to the middle;
//   its settings kept in loaf.bin, in a folder the computer does not see.
//
// Threads. `key` (any thread, the audio thread among them), `run` and `tick` only write words and put keys into a
// queue under op1f_mask; the stage (audio thread) owns the engine and takes the queue and the settings at the start
// of each block; the frame function decodes the bank, turns the knobs into settings, paints and writes the file.
#include "build_r6e_card.h"
#include "loaf_engine.h"
#include "loaf_config.h"                                  // build.sh: LOAF_MEMORY_BYTES, the memory ask's size

using namespace lb;

extern "C" const Op1fCard op1f_card_loaf OP1F_NAMED("op1f_card_loaf");
#ifndef OP1F_HOST
extern "C" const unsigned char loaf_bank[] OP1F_NAMED("loaf_bank");          // loaf_bank.s: LOAF BREAKER's bank
// the packs of more breaks, when they are on the unit (`loaf breaks 2`, `loaf breaks 3`): optional names
extern "C" const unsigned char __attribute__((weak)) loaf_bank_2[] OP1F_NAMED("loaf_bank_2");
extern "C" const unsigned char __attribute__((weak)) loaf_bank_3[] OP1F_NAMED("loaf_bank_3");
#define BANK_1 (&loaf_bank[0])
#define BANK_2 (&loaf_bank_2[0])
#define BANK_3 (&loaf_bank_3[0])
#else
extern const unsigned char* host_banks[3];                // the host tests' stand-ins (host/glue_test.cpp)
#define BANK_1 host_banks[0]
#define BANK_2 host_banks[1]
#define BANK_3 host_banks[2]
#endif

enum { ASK_SEQ = 0, ASK_MEMORY = 1, ASK_STAGE = 2, FOLDER = 0 };
enum { HOSTS = 2, BREAKS_MOST = 112, RING = 64 };
enum { FRAME_LEVEL_4 = 40, INPUT_LEVEL_4 = 40, TICK_LEVEL_5 = 32, KEY_LEVEL_5 = 32, BLOCK_LEVEL_6 = 36 };
enum { BANK_MAGIC = 0x31424843u /* "CHB1" */, SLOT_BYTES = 168 };
enum { EV_KEY = 1, EV_BREAK = 2, EV_RUN = 3 };
enum { FILE_MAGIC = 0x464f414cu /* "LOAF" */, FILE_VERSION = 1, FILE_WORDS = 16 };
enum { KNOB_CLICK = 54, SETTLE_MS = 1500 };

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

static Params params;                                     // the frame function's; copied by the stage under op1f_mask
static volatile u32 params_seq;

// the stage's view, for the page (single words)
static volatile i32 st_step = -1, st_slice = -1, st_key = -1, st_roll = -1;
static volatile u32 st_nsteps, st_pos, st_pads, st_running, st_tape = 256, st_break = 0xff, st_blocks, st_clipped;
static volatile u32 st_why;
static volatile i32 st_oct;                               // the octave of the last white key                               // why the loop runs: 1 tape, 2 MIDI, 3 its own

// the bank, decoded into working memory by the frame function
static Break breaks[BREAKS_MOST];
static volatile u32 ready[BREAKS_MOST];
static u32 nbreaks, bank_ok, decoded, mem_need;
static u32 offsets[BREAKS_MOST];                          // each break's place in the working memory, bytes
static const u8* adpcm_of[BREAKS_MOST];                   // each break's IMA ADPCM, in its bank
static u8 order[BREAKS_MOST];                             // the breaks by tempo: the blue knob's round
static u32 banks_found;

static void copy_params(Params* to, const Params* from) {   // word by word: no memcpy is linked
    to->pattern = from->pattern;
    to->chaos = from->chaos;
    to->rolls = from->rolls;
    to->seed = from->seed;
    to->pitch = from->pitch;
    to->gate = from->gate;
    to->filter = from->filter;
    to->level = from->level;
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
    u32 down = e->what == (u32)OP1F_DOWN ? 1u : 0u;
    if (!down && e->what != (u32)OP1F_UP) return 0;
    u32 m = KEYMAP[e->key];
    if (m & 0x80u) {                                      // a pad
        u32 bit = 1u << (m & 15u);
        u32 was = op1f_mask();
        pad_mask = down ? (pad_mask | bit) : (pad_mask & ~bit);
        op1f_unmask(was);
        return 1;
    }
    // the octave as the unit has it: the note against the key's own (F3 = 53 at octave 0), eight slices an octave
    i32 d = (i32)e->note - 53 - e->key, oct = 0;
    while (d >= 12 && oct < 4) { d -= 12; ++oct; }
    while (d <= -12 && oct > -4) { d += 12; --oct; }
    push(EV_KEY, (u32)e->key, down, (u32)(oct + 8));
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
        op1f_unmask(was);
    }
    push(EV_RUN, host, how == (u32)OP1F_RUN_ON ? 1u : 0u, 0);
}

extern "C" void loaf_tick(const Op1fTick* now) OP1F_NAMED("loaf_tick");
extern "C" void loaf_tick(const Op1fTick* now) {
    if (now->bytes < (u32)TICK_LEVEL_5) return;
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

extern "C" void loaf_process(const Op1fBlock* now) OP1F_NAMED("loaf_process");
extern "C" void loaf_process(const Op1fBlock* now) {
    if (now->bytes < (u32)BLOCK_LEVEL_6 || now->point != (u32)OP1F_AT_INSTRUMENT) return;
    u32 host = now->host;
    if (host >= (u32)HOSTS || host != run_host) return;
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
                i32 w = (i32)KEYMAP[ev.a] + ((i32)ev.c - 8) * 8, n = (i32)b->nslices;
                while (w < 0) w += n;
                while (w >= n) w -= n;
                if (key_slice_of[ev.a] != 0xff) key(eng, key_slice_of[ev.a], 0);
                key_slice_of[ev.a] = (u8)w;
                key(eng, w, 1);
                st_oct = (i32)ev.c - 8;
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
    pads(eng, on ? pad_mask : 0u);
    // the clock: the tape, a MIDI clock (its pulses still coming), or its own after the blue knob's click
    u32 t = ticks;
    tick_age = t != seen_ticks ? 0u : (tick_age < 0xffffu ? tick_age + 1u : tick_age);
    seen_ticks = t;
    u32 playing = now->playing ? 1u : 0u, why = 0;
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
    if (on || sounding(eng)) render(eng, now->left, now->right, now->frames, now->period);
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
    st_blocks = st_blocks + 1u;
    st_clipped = eng.clipped;
    static const Break* seen_brk;
    if (s.brk != seen_brk) {                              // which break, for the page: looked for when it changes
        seen_brk = s.brk;
        for (u32 i = 0; i < nbreaks; ++i)
            if (&breaks[i] == s.brk) {
                st_break = i;
                break;
            }
    }
}

// ---------------------------------------------------------------- the knobs and their clicks

static volatile u32 turned[8], clicks[4];

extern "C" int loaf_input(const Op1fInput* e) OP1F_NAMED("loaf_input");
extern "C" int loaf_input(const Op1fInput* e) {
    if (e->bytes < (u32)INPUT_LEVEL_4 || !e->mine) return 0;
    if (e->what == (u32)OP1F_TURN && e->key < 4u) {
        u32 k = e->key + (e->shift ? 4u : 0u);
        turned[k] = turned[k] + (u32)(e->turn >> 10);     // 1024 a detent
        return 1;
    }
    if ((e->what == (u32)OP1F_DOWN || e->what == (u32)OP1F_UP) && e->key >= (u32)KNOB_CLICK && e->key < (u32)KNOB_CLICK + 4u) {
        if (e->what == (u32)OP1F_DOWN) clicks[e->key - KNOB_CLICK] = clicks[e->key - KNOB_CLICK] + 1u;
        return 1;
    }
    return 0;
}

// ---------------------------------------------------------------- the frame function's work

static struct {
    u32 started, stood, refusal_said, said_bank, said_ready, said_memory;
    u8* memory;
    u32 sel, pattern_back;                                // the break picked; the pattern before a click took it off
    Params p;
    u32 seen_turn[8], seen_click[4];
    u32 changed_at, dirty, writes;
    u32 file[FILE_WORDS];
    u32 wave_of;                                          // the break whose picture is made
    u32 period_frames;
    char text[40];
} ui;

static u8 column[464];                                    // the break's picture: each column's half height
enum { WAVE_X = 8, WAVE_Y = 40, WAVE_W = 464, WAVE_H = 88 };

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

static void say(int line, const char* what) { op1f_log(3, LOG_FILE, line, "loaf: %s", what); }

// the banks: their slot tables read once (no memory needed), each break decoded into the working memory later
static u32 read_one(const u8* b, u32 at) {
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
        adpcm_of[nbreaks] = b + off;
        offsets[nbreaks] = at;
        at += (k->len * 2u + 31u) & ~31u;
        ++nbreaks;
    }
    ++banks_found;
    return at;
}

static void read_bank() {
    u32 at = read_one(BANK_1, 0);
    if (BANK_2 != 0) at = read_one(BANK_2, at);
    if (BANK_3 != 0) at = read_one(BANK_3, at);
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
    mem_need = at;
    op1f_log(3, LOG_FILE, 21, "loaf: %u breaks from %u bank(s) (the packs of more breaks: %s), %u bytes once decoded", nbreaks,
             banks_found, banks_found > 1u ? "here" : "not here", at);
}

static void decode_break(u32 i) {
    if (i >= nbreaks || ready[i] || !ui.memory) return;
    Break* k = &breaks[i];
    if (offsets[i] + k->len * 2u > (u32)LOAF_MEMORY_BYTES) {   // (banks bigger than the memory asked for: left out)
        ready[i] = 2;
        ++decoded;
        return;
    }
    i16* pcm = (i16*)(ui.memory + offsets[i]);
    adpcm_decode(adpcm_of[i], pcm, k->len);
    k->pcm = pcm;
    auto_roles(k);
    ready[i] = 1;
    ++decoded;
}

// the background decoding: a part of a break a frame, so that no frame waits long
enum { PART_SAMPLES = 24576 };
static struct { u32 which, at; i32 pred, index; u32 busy; } bg;

static void decode_some() {
    if (!ui.memory || decoded >= nbreaks) return;
    if (!bg.busy || ready[bg.which]) {
        u32 i = 0;
        while (i < nbreaks && ready[i]) ++i;
        if (i >= nbreaks) return;
        bg.which = i;
        bg.at = 0;
        bg.pred = bg.index = 0;
        bg.busy = 1;
    }
    Break* k = &breaks[bg.which];
    if (offsets[bg.which] + k->len * 2u > (u32)LOAF_MEMORY_BYTES) {
        ready[bg.which] = 2;
        ++decoded;
        bg.busy = 0;
        return;
    }
    i16* pcm = (i16*)(ui.memory + offsets[bg.which]);
    u32 to = bg.at + PART_SAMPLES < k->len ? bg.at + PART_SAMPLES : k->len;
    adpcm_decode_part(adpcm_of[bg.which], pcm, bg.at, to, &bg.pred, &bg.index);
    bg.at = to;
    if (bg.at >= k->len) {                                // whole: its roles, then it may be played
        k->pcm = pcm;
        auto_roles(k);
        ready[bg.which] = 1;
        ++decoded;
        bg.busy = 0;
    }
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
    ui.pattern_back = PAT_PRE;                            // the ochre click brings AMEN first
    u32 a = find_break("AMEN10 135");                     // LOAF BREAKER's first
    ui.sel = a < nbreaks ? a : 0u;
}

static void load() {
    int got = op1f_read(&op1f_card_loaf, FOLDER, SAVED, ui.file, sizeof ui.file);
    if (got != (int)sizeof ui.file || ui.file[0] != (u32)FILE_MAGIC || ui.file[1] != (u32)FILE_VERSION) {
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
    ui.p.pitch = (i32)ui.file[9] - 128;
    if (ui.p.pitch < -12 || ui.p.pitch > 12) ui.p.pitch = 0;
    ui.p.gate = ui.file[10] >= 5u && ui.file[10] <= 100u ? ui.file[10] : 100u;
    ui.p.filter = (i32)ui.file[11] - 128;
    if (ui.p.filter < -50 || ui.p.filter > 50) ui.p.filter = 0;
    ui.p.level = ui.file[12] <= 100u ? ui.file[12] : 80u;
    ui.pattern_back = ui.file[13] && ui.file[13] < (u32)PATTERNS ? ui.file[13] : (u32)PAT_PRE;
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
    int got = op1f_write(&op1f_card_loaf, FOLDER, SAVED, ui.file, sizeof ui.file);
    ui.dirty = 0;
    if (got == (int)sizeof ui.file) ++ui.writes;
    else op1f_log(2, LOG_FILE, 32, "loaf: loaf.bin not written (answer %d)", got);
}

static i32 clampi(i32 v, i32 lo, i32 hi) { return v < lo ? lo : v > hi ? hi : v; }

static void knobs(u32 ms) {
    u32 changed = 0, brk = 0;
    for (u32 k = 0; k < 8u; ++k) {
        u32 t = turned[k];
        i32 d = (i32)(t - ui.seen_turn[k]);
        ui.seen_turn[k] = t;
        if (!d) continue;
        changed = 1;
        switch (k) {
        case 0: {                                         // BREAK, by tempo
            u32 at = 0;
            while (at < nbreaks && order[at] != ui.sel) ++at;
            i32 s = clampi((i32)at + d, 0, (i32)nbreaks - 1);
            if (order[s] != ui.sel) {
                ui.sel = order[s];
                brk = 1;
            }
            break;
        }
        case 1: ui.p.pattern = (u32)clampi((i32)ui.p.pattern + d, 0, PATTERNS - 1); break;
        case 2: ui.p.chaos = (u32)clampi((i32)ui.p.chaos + 2 * d, 0, 100); break;
        case 3: ui.p.filter = clampi(ui.p.filter + 2 * d, -50, 50); break;
        case 4: ui.p.pitch = clampi(ui.p.pitch + d, -12, 12); break;
        case 5: ui.p.gate = (u32)clampi((i32)ui.p.gate + 5 * d, 5, 100); break;
        case 6: ui.p.rolls = (u32)clampi((i32)ui.p.rolls + 2 * d, 0, 100); break;
        case 7: ui.p.level = (u32)clampi((i32)ui.p.level + 2 * d, 0, 100); break;
        }
    }
    for (u32 k = 0; k < 4u; ++k) {
        u32 c = clicks[k];
        u32 n = c - ui.seen_click[k];
        ui.seen_click[k] = c;
        if (!n) continue;
        changed = 1;
        if (k == 0) free_run = free_run ? 0u : 1u;      // RUN / STOP
        else if (k == 1) {                               // the pattern off, and back
            if (ui.p.pattern) {
                ui.pattern_back = ui.p.pattern;
                ui.p.pattern = 0;
            } else ui.p.pattern = ui.pattern_back;
        } else if (k == 2) ui.p.seed = (ui.p.seed + 1u) & 255u;   // CHAOS's next variation
        else ui.p.filter = 0;
    }
    if (!changed) return;
    if (ui.p.pattern) ui.pattern_back = ui.p.pattern;
    if (brk) {
        if (!ready[ui.sel]) decode_break(ui.sel);         // asked for: now
        push(EV_BREAK, ui.sel, 0, 0);
    }
    publish();
    ui.changed_at = ms;
    ui.dirty = 1;
}

// the picture of break i: each column's peak, both ways from the middle
static void make_wave(u32 i) {
    ui.wave_of = i;
    for (u32 c = 0; c < sizeof column; ++c) column[c] = 0;
    if (i >= nbreaks || ready[i] != 1u) return;
    const Break* b = &breaks[i];
    u32 per = udiv(b->len << 8, WAVE_W);                  // samples a column, Q8
    for (u32 x = 0; x < (u32)WAVE_W; ++x) {
        u32 a = (x * per) >> 8, z = ((x + 1u) * per) >> 8, sum = 0;
        if (z > b->len) z = b->len;
        for (u32 j = a; j < z; ++j) {
            i32 v = b->pcm[j];
            sum += (u32)(v < 0 ? -v : v);
        }
        // the column's mean level, three times over (the breaks are loud and limited: their peaks fill the picture)
        u32 mean = z > a ? udiv(sum, z - a) : 0u, h = (mean * 3u * (u32)(WAVE_H / 2 - 2)) >> 15;
        if (h > (u32)(WAVE_H / 2 - 2)) h = WAVE_H / 2 - 2;
        column[x] = (u8)h;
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
    op1f_paint_box(c, x, 186, 112, 36, lit ? colour : DARKER);
    op1f_paint_box(c, x, 186, 112, 2, colour);
    text_mid(c, x + 56, 191, name, lit ? BLACK : colour, 1);
    int scale = text_w(value, 2) <= 108 ? 2 : 1;          // a long value in the small letters
    text_mid(c, x + 56, scale == 2 ? 203 : 207, value, lit ? BLACK : WHITE, scale);
}

static void paint(void* c, u32 shift) {
    op1f_paint_box(c, 0, 0, 480, 224, BLACK);
    u32 shown = st_break < nbreaks ? st_break : ui.sel;
    const Break* b = shown < nbreaks ? &breaks[shown] : 0;
    // the head: the name, the break, the clock
    text_at(c, 8, 8, "LOAF", RED, 3);
    u32 at = put(ui.text, 0, ui.sel < nbreaks ? breaks[ui.sel].name : "-");
    if (ui.sel != shown && st_running) at = put(ui.text, at, " >");     // waiting for the bar line
    text_at(c, 92, 12, ui.text, WHITE, 2);
    at = 0;
    if (!bank_ok) at = put(ui.text, 0, "NO BANK");
    else if (!ui.memory) at = put(ui.text, 0, "MEMORY...");
    else if (decoded < nbreaks) {
        at = put(ui.text, 0, "LOADING ");
        at = put_int(ui.text, at, (i32)decoded);
    } else {
        u32 why = st_why;
        at = put(ui.text, 0, why == 1u ? "TAPE " : why == 2u ? "MIDI " : why == 3u ? "RUN " : "STOP ");
        if (st_running && st_step >= 0) {
            at = put_int(ui.text, at, st_step + 1);
            at = put(ui.text, at, "/");
            at = put_int(ui.text, at, (i32)st_nsteps);
        }
    }
    text_at(c, 472 - text_w(ui.text, 2), 12, ui.text, st_running ? AMBER : GREY, 2);
    if (!op1f_stage(&op1f_card_loaf, ASK_STAGE) && ui.memory)
        text_at(c, 92, 30, "THE STAGE IS OFF (SEE THE LOG)", RED, 1);
    if (!b || ready[shown] != 1u) return;
    if (ui.wave_of != shown) make_wave(shown);
    // the slices: the one sounding lit, a key's loop in blue, a roll's in red; the roles on top
    u32 n = b->nslices;
    for (u32 s = 0; s < n; ++s) {
        i32 x0 = WAVE_X + (i32)muldiv(b->slice[s], WAVE_W, b->len), x1 = WAVE_X + (i32)muldiv(b->slice[s + 1], WAVE_W, b->len);
        unsigned bg = (s & 1u) ? DARKER : BLACK;
        if ((i32)s == st_roll) bg = OP1F_COLOUR(0x5a, 0x14, 0x0e);
        else if ((i32)s == st_key) bg = OP1F_COLOUR(0x1e, 0x30, 0x46);
        else if ((i32)s == st_slice) bg = DARK;
        op1f_paint_box(c, x0, WAVE_Y, x1 - x0, WAVE_H, bg);
        op1f_paint_box(c, x0, WAVE_Y, 1, WAVE_H, DARK);
    }
    for (u32 x = 0; x < (u32)WAVE_W; ++x)                 // the waveform, a box a column
        op1f_paint_box(c, WAVE_X + (i32)x, WAVE_Y + WAVE_H / 2 - column[x], 1, 2 * column[x] + 1, LIGHT);
    for (u32 s = 0; s < n; ++s) {                         // the roles, on top
        u8 r = b->roles[s];
        char t[2] = {(char)(r & 1u ? 'K' : r & 2u ? 'S' : r & 4u ? 'H' : r & 8u ? 'P' : 0), 0};
        if (!t[0]) continue;
        i32 x0 = WAVE_X + (i32)muldiv(b->slice[s], WAVE_W, b->len);
        op1f_paint_box(c, x0 + 1, WAVE_Y, 9, 11, BLACK);
        text_at(c, x0 + 3, WAVE_Y + 2, t, role_colour(r), 1);
    }
    if (st_slice >= 0) {                                  // the playhead
        i32 x = WAVE_X + (i32)muldiv(st_pos, WAVE_W, b->len);
        op1f_paint_box(c, x, WAVE_Y, 2, WAVE_H, WHITE);
    }
    // the pads: lit while held
    for (u32 k = 0; k < (u32)PADS; ++k) {
        i32 x = 8 + (i32)k * 47;
        u32 on = (st_pads >> k) & 1u;
        op1f_paint_box(c, x, 134, 44, 18, on ? (k < 3u ? RED : AMBER) : DARKER);
        text_mid(c, x + 22, 140, PAD_NAME[k], on ? BLACK : GREY, 1);
    }
    // the white keys: the slice each plays at the octave of the last key (the slice sounding lit)
    for (u32 w = 0; w < 14u; ++w) {
        i32 x = 8 + (i32)w * 33, sw = (i32)w + st_oct * 8;
        while (sw < 0) sw += (i32)n;
        while (sw >= (i32)n) sw -= (i32)n;
        u32 s = (u32)sw;
        u32 lit = (i32)s == st_slice || (i32)s == st_key;
        op1f_paint_box(c, x, 156, 30, 24, lit ? LIGHT : DARK);
        at = put_int(ui.text, 0, (i32)s + 1);
        text_mid(c, x + 15, 161, ui.text, lit ? BLACK : WHITE, 2);
    }
    // the knobs
    if (!shift) {
        card(c, 4, "BREAK", ui.sel < nbreaks ? breaks[ui.sel].name : "-", BLUE, 0);
        card(c, 124, "PATTERN", pattern_name(ui.p.pattern), OCHRE, ui.p.pattern != 0);
        at = put_int(ui.text, 0, (i32)ui.p.chaos);
        if (ui.p.chaos) {
            at = put(ui.text, at, " #");
            at = put_int(ui.text, at, (i32)ui.p.seed);
        }
        card(c, 244, "CHAOS", ui.p.chaos ? ui.text : "OFF", GREY, ui.p.chaos != 0);
        at = 0;
        if (ui.p.filter < 0) at = put(ui.text, put(ui.text, 0, "LP "), "");
        else if (ui.p.filter > 0) at = put(ui.text, 0, "HP ");
        else ui.text[0] = 0;
        if (ui.p.filter) put_int(ui.text, at, ui.p.filter < 0 ? -ui.p.filter : ui.p.filter);
        card(c, 364, "FILTER", ui.p.filter ? ui.text : "OFF", RED, ui.p.filter != 0);
    } else {
        at = put(ui.text, 0, ui.p.pitch > 0 ? "+" : "");
        put_int(ui.text, at, ui.p.pitch);
        card(c, 4, "PITCH", ui.text, BLUE, ui.p.pitch != 0);
        at = put_int(ui.text, 0, (i32)ui.p.gate);
        card(c, 124, "GATE", ui.p.gate < 100u ? ui.text : "OFF", OCHRE, ui.p.gate < 100u);
        put_int(ui.text, 0, (i32)ui.p.rolls);
        card(c, 244, "ROLLS", ui.p.rolls ? ui.text : "OFF", GREY, ui.p.rolls != 0);
        put_int(ui.text, 0, (i32)ui.p.level);
        card(c, 364, "LEVEL", ui.text, RED, 0);
    }
}

static u32 frames_seen, said_blocks;

extern "C" void loaf_frame(const Op1fFrame* now) OP1F_NAMED("loaf_frame");
extern "C" void loaf_frame(const Op1fFrame* now) {
    if (now->bytes < (u32)FRAME_LEVEL_4) return;
    ++frames_seen;
    if (!ui.started) {
        ui.started = 1;
        ui.wave_of = 0xffffffffu;
        read_bank();
        defaults();
        if (bank_ok) load();
        publish();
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
            decode_break(ui.sel);                         // the break picked first, then the rest a frame at a time
            push(EV_BREAK, ui.sel, 0, 0);
            op1f_log(3, LOG_FILE, 22, "loaf: memory ready at %08x; %s decoded first", (u32)ui.memory, breaks[ui.sel].name);
        }
    }
    if (ui.memory && decoded < nbreaks) {
        decode_some();
        if (decoded == nbreaks && !ui.said_ready) {
            ui.said_ready = 1;
            op1f_log(3, LOG_FILE, 23, "loaf: all %u breaks decoded, after %u frames", nbreaks, frames_seen);
        }
    }
    knobs(now->ms);
    if (ui.dirty && now->ms - ui.changed_at >= (u32)SETTLE_MS && !now->disk) save(now->disk);
    if (now->page == &op1f_card_loaf && now->canvas != 0) paint(now->canvas, now->shift);
    if (frames_seen - said_blocks >= 3600u) {             // a line now and then: the stage's blocks and what was lost
        said_blocks = frames_seen;
        op1f_log(3, LOG_FILE, 40, "loaf: %u blocks rendered, %u samples held at full scale, %u keys lost, clock %u, running %u",
                 st_blocks, st_clipped, ring_lost, tick_clock, st_running);
    }
}
