// SPDX-License-Identifier: MPL-2.0
// loaf.cpp on a computer, with stand-ins for the base: the sequencer's calls, the stage at the drum's output, the
// knobs and the frame function driven on a timeline like the unit's (a block of 64 frames, ~690 a second; a frame
// function ~60 a second), the drum's output written to a WAV and the page's pictures to files for tools/page_png.py.
//
//   host/glue_test BANK_DIR OUT_DIR
#define OP1F_HOST 1
#include "../src/loaf.cpp"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <cmath>

const unsigned char* host_banks[5];
const unsigned char* host_kicks;
extern "C" const Op1fCard op1f_card_loaf = {};

static std::string out_dir;
static u32 masked;

extern "C" void op1f_log(int level, const char* file, int line, const char* format, ...) {
    (void)file;
    va_list ap;
    va_start(ap, format);
    printf("  log %d:%d ", level, line);
    vprintf(format, ap);
    printf("\n");
    va_end(ap);
}
extern "C" unsigned op1f_mask() { return masked++; }
extern "C" void op1f_unmask(unsigned was) { masked = was; }
static std::vector<u8> memory_block;
static u32 disk_frames;                                    // LOAF_GLUE_DISK: the first frames in the disk mode
static u32 writes, written_bytes;
extern "C" void* op1f_memory(const Op1fCard*, unsigned ask) {
    if (ask != (u32)ASK_MEMORY) return 0;
    if (frames_seen < 10u) return 0;                       // (cleared over the first frames, as on the unit)
    if (memory_block.empty()) memory_block.assign(LOAF_MEMORY_BYTES, 0);
    return memory_block.data();
}
extern "C" int op1f_stage(const Op1fCard*, unsigned) { return 1; }
extern "C" int op1f_page_stand_in(const Op1fCard*, unsigned, void*) { return 1; }
extern "C" int op1f_read(const Op1fCard*, unsigned, const char* name, void* buffer, unsigned room) {
    std::string p = out_dir + "/" + name;
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return OP1F_NO_FILE;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size > (long)room) {                               // as the base: too large, nothing read
        fclose(f);
        return OP1F_TOO_LARGE;
    }
    int n = (int)fread(buffer, 1, room, f);
    fclose(f);
    return n;
}
extern "C" int op1f_write(const Op1fCard*, unsigned, const char* name, const void* data, unsigned bytes) {
    if (frames_seen <= disk_frames) return OP1F_NOT_NOW;
    if (bytes > 1048576u) return OP1F_TOO_LARGE;
    ++writes;
    written_bytes += bytes;
    std::string p = out_dir + "/" + name;
    FILE* f = fopen(p.c_str(), "wb");
    fwrite(data, 1, bytes, f);
    fclose(f);
    return (int)bytes;
}

// the canvas: 480 x 224 pixels of RGB565, and the texts painted on it, kept for the picture
struct Canvas { unsigned short px[480 * 224]; std::string texts; };
static Canvas canvas;
extern "C" void op1f_paint_box(void* c, int x, int y, int w, int h, unsigned colour) {
    Canvas* k = (Canvas*)c;
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i)
            if (i >= 0 && i < 480 && j >= 0 && j < 224) k->px[j * 480 + i] = (unsigned short)colour;
}
static unsigned mix(unsigned a, unsigned b, unsigned w) {   // as the base mixes: each part by itself
    unsigned ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31, br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
    w = w + (w >> 7);
    ar = ar + ((((int)br - (int)ar) * (int)w) >> 8);
    ag = ag + ((((int)bg - (int)ag) * (int)w) >> 8);
    ab = ab + ((((int)bb - (int)ab) * (int)w) >> 8);
    return ar << 11 | ag << 5 | ab;
}
extern "C" void op1f_paint_mask(void* c, int x, int y, int w, int h, const unsigned char* cover, int stride, unsigned colour) {
    Canvas* k = (Canvas*)c;
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            int X = x + i, Y = y + j;
            if (X < 0 || X >= 480 || Y < 0 || Y >= 224 || !cover[j * stride + i]) continue;
            k->px[Y * 480 + X] = (unsigned short)mix(k->px[Y * 480 + X], colour, cover[j * stride + i]);
        }
}
extern "C" void op1f_paint_block(void* c, int x, int y, int w, int h, const unsigned short* pixels, int stride, int key) {
    Canvas* k = (Canvas*)c;
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            int X = x + i, Y = y + j;
            unsigned short p = pixels[j * stride + i];
            if (X < 0 || X >= 480 || Y < 0 || Y >= 224 || (key >= 0 && p == (unsigned short)key)) continue;
            k->px[Y * 480 + X] = p;
        }
}
extern "C" int op1f_paint_text(void* c, int x, int y, const char* text, unsigned colour, int scale) {
    Canvas* k = (Canvas*)c;
    char line[256];
    snprintf(line, sizeof line, "%d\t%d\t%u\t%d\t%s\n", x, y, colour, scale, text);
    k->texts += line;
    int n = (int)strlen(text);
    return n ? (6 * n - 1) * scale : 0;
}

static std::vector<u8> read_file(const std::string& p) {
    std::vector<u8> v;
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return v;
    fseek(f, 0, SEEK_END);
    v.resize(ftell(f));
    fseek(f, 0, SEEK_SET);
    if (fread(v.data(), 1, v.size(), f) != v.size()) v.clear();
    fclose(f);
    return v;
}

// the unit's timeline
static double now_s;
static u32 tape_playing;
static std::vector<short> wav;
static u32 frame_no;
static u32 period_of(double bpm) { return (u32)(44100.0 * 60.0 / (bpm * 96.0) * 262144.0); }
static double bpm = 170.0;
static u32 instrument_called = 1;

static void shot(const char* name, u32 shift) {
    canvas.texts.clear();
    Op1fFrame f;
    memset(&f, 0, sizeof f);
    f.bytes = 40;
    f.frame = ++frame_no;
    f.ms = (u32)(now_s * 1000.0);
    f.mode = 7;
    f.shift = shift;
    f.page = &op1f_card_loaf;
    f.canvas = &canvas;
    loaf_frame(&f);
    std::string base = out_dir + "/" + name;
    FILE* p = fopen((base + ".rgb565").c_str(), "wb");
    fwrite(canvas.px, 2, 480 * 224, p);
    fclose(p);
    p = fopen((base + ".texts").c_str(), "wb");
    fwrite(canvas.texts.data(), 1, canvas.texts.size(), p);
    fclose(p);
    printf("picture %s at %.2f s\n", name, now_s);
}

static void advance(double seconds) {                        // blocks and frames until then
    double end = now_s + seconds;
    static double next_frame = 0;
    static u32 block_no;
    while (now_s < end) {
        static i32 l[64], r[64], ml[64], mr[64];
        for (int i = 0; i < 64; ++i) ml[i] = mr[i] = 0;
        for (u32 host = 0; host < 2; ++host) {
            if (!instrument_called) break;                // (a firmware that runs no instrument place while it is quiet)
            for (int i = 0; i < 64; ++i) l[i] = r[i] = 0;
            Op1fBlock b;
            b.bytes = 36;
            b.point = OP1F_AT_INSTRUMENT;
            b.host = host;
            b.frames = 64;
            b.left = l;
            b.right = r;
            b.period = period_of(bpm);
            b.playing = tape_playing;
            b.block = block_no;
            loaf_process(&b);
            for (int i = 0; i < 64; ++i) {               // the instruments go into the master's sum
                ml[i] += l[i];
                mr[i] += r[i];
            }
        }
        {
            Op1fBlock b;
            b.bytes = 36;
            b.point = OP1F_AT_MASTER_IN;
            b.host = 2;
            b.frames = 64;
            b.left = ml;
            b.right = mr;
            b.period = period_of(bpm);
            b.playing = tape_playing;
            b.block = block_no;
            loaf_process(&b);
            for (int i = 0; i < 64; ++i) {
                wav.push_back((short)(ml[i] >> 16));
                wav.push_back((short)(mr[i] >> 16));
            }
        }
        ++block_no;
        if (block_no % 3 == 0) {                             // the sequencer's pulses, about as often (96 a beat)
            Op1fTick t;
            memset(&t, 0, sizeof t);
            t.bytes = 32;
            t.host = 1;
            t.clock = tape_playing ? OP1F_CLOCK_TAPE : OP1F_CLOCK_OWN;
            loaf_tick(&t);
        }
        now_s += 64.0 / 44100.0;
        if (now_s >= next_frame) {
            next_frame += 1.0 / 60.0;
            Op1fFrame f;
            memset(&f, 0, sizeof f);
            f.bytes = 40;
            f.frame = ++frame_no;
            f.ms = (u32)(now_s * 1000.0);
            f.mode = 1;
            f.disk = frame_no <= disk_frames;
            loaf_frame(&f);
        }
    }
}

static void key_event(int k, int down, int oct = 0, int shift = 0) {
    Op1fKey e;
    memset(&e, 0, sizeof e);
    e.bytes = 32;
    e.what = down ? OP1F_DOWN : OP1F_UP;
    e.host = 1;
    e.key = k;
    e.note = (unsigned)(53 + k + 12 * oct);
    e.velocity = down ? 100 : 0;
    e.shift = (unsigned)shift;
    int took = loaf_key(&e);
    if (!took) printf("key %d not taken!\n", k);
}

static void turn(u32 knob, int detents, u32 shift = 0) {
    Op1fInput e;
    memset(&e, 0, sizeof e);
    e.bytes = 40;
    e.what = OP1F_TURN;
    e.key = knob;
    e.turn = detents * 1024;
    e.mode = 7;
    e.shift = shift;
    e.mine = 1;
    e.thread = OP1F_KEY_THREAD;
    if (!loaf_input(&e)) printf("turn not taken!\n");
}

static int button(u32 key, int down, int shift = 0) {    // a key of the unit, as the page's input function has it
    Op1fInput e;
    memset(&e, 0, sizeof e);
    e.bytes = 40;
    e.what = down ? (shift ? OP1F_DOWN_SHIFT : OP1F_DOWN) : OP1F_UP;
    e.key = key;
    e.mode = 7;
    e.shift = (unsigned)shift;
    e.mine = 1;
    return loaf_input(&e);
}
static void press(u32 key, int shift = 0) {
    int a = button(key, 1, shift);
    button(key, 0, shift);
    printf("button %u%s: %s\n", key, shift ? " with shift" : "", a == 1 ? "taken" : a == 2 ? "watched" : "the unit's");
}

static void click(u32 knob) {
    Op1fInput e;
    memset(&e, 0, sizeof e);
    e.bytes = 40;
    e.what = OP1F_DOWN;
    e.key = 54 + knob;
    e.mine = 1;
    loaf_input(&e);
    e.what = OP1F_UP;
    loaf_input(&e);
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: glue_test BUILD_DIR OUT_DIR\n");
        return 2;
    }
    std::string dir = argv[1];
    out_dir = argv[2];
    // the breaks past loaf's own and the kicks: files in loaf's folder (version 12), split at the first start; or
    // LOAF_GLUE_AGAIN: a start after that (the split files and the index kept); LOAF_GLUE_PACKS: the packs of versions
    // 1 to 11 still on the unit and no files; LOAF_GLUE_NO_FILES: neither; LOAF_GLUE_DISK=n: the first n frames in the
    // disk mode (no writes)
    static std::vector<u8> banks[5];
    banks[0] = read_file(dir + "/bank_core.bin");
    host_banks[0] = banks[0].data();
    int packs = getenv("LOAF_GLUE_PACKS") != 0, no_files = packs || getenv("LOAF_GLUE_NO_FILES") != 0;
    int again = getenv("LOAF_GLUE_AGAIN") != 0;
    disk_frames = getenv("LOAF_GLUE_DISK") ? (u32)atoi(getenv("LOAF_GLUE_DISK")) : 0u;
    static std::vector<u8> kicks = read_file(dir + "/kicks/kicks_ima.bin");
    for (int k = 1; k < 5; ++k) {
        banks[k] = read_file(dir + "/bank_" + std::to_string(k + 1) + ".bin");
        host_banks[k] = packs && !banks[k].empty() ? banks[k].data() : 0;
    }
    host_kicks = packs && !kicks.empty() ? kicks.data() : 0;
    if (!again) {                                          // a first start: no split files, no index
        remove((out_dir + "/" + INDEX_FILE).c_str());
        for (u32 k = 2; k <= 4; ++k)
            for (u32 j = 0; j < (u32)BANK_MOST_BREAKS; ++j) {
                char name[12];
                break_file(name, k, j);
                remove((out_dir + "/" + name).c_str());
            }
    }
    for (int k = 0; k <= FILE_BANKS; ++k) {
        const char* n = k < FILE_BANKS ? BANK_FILE[k] : KICKS_FILE;
        std::string to = out_dir + "/" + n;
        remove(to.c_str());
        if (no_files) continue;
        const std::vector<u8>& b = k < FILE_BANKS ? banks[k + 1] : kicks;
        FILE* o = fopen(to.c_str(), "wb");
        fwrite(b.data(), 1, b.size(), o);
        fclose(o);
    }
    remove((out_dir + "/loaf.bin").c_str());
    if (getenv("LOAF_OLD_FILE")) {                           // an older loaf.bin to start from
        std::vector<u8> old = read_file(getenv("LOAF_OLD_FILE"));
        FILE* o = fopen((out_dir + "/loaf.bin").c_str(), "wb");
        fwrite(old.data(), 1, old.size(), o);
        fclose(o);
    }

    advance(0.2);                                            // the start: the memory, the files (one a frame)
    shot("page_loading", 0);
    shot("page_preparing", 0);
    advance(2.0);                                            // (the first start: a break a frame written)
    printf("start: frame %u (started %u), %u breaks from %u bank(s), %u kicks, banks in files %u %u %u, %u written (%u bytes), %u split\n",
           frames_seen, ui.started, nbreaks, banks_found, kick_count(), prep.table_ok[0], prep.table_ok[1], prep.table_ok[2], writes,
           written_bytes, prep.written);
    printf("settings: %s, pattern %u, chaos %u, BRK FLT %d, HALF %u, slots %u %u %u %u %u %u %u %u, slot %u; ROLLS %d %d %d; FLT TARGET %d RESO %d; SHRED %08x; keys of TAPE 140: %08x %08x\n",
           breaks[ui.sel].name, ui.p.pattern, ui.p.chaos, ui.p.filter, ui.p.half, ui.slots[0], ui.slots[1], ui.slots[2], ui.slots[3],
           ui.slots[4], ui.slots[5], ui.slots[6], ui.slots[7], ui.slot_now, ui.p.ps[PS_ROLL_DIV0], ui.p.ps[PS_ROLL_DIV1], ui.p.ps[PS_ROLL_DIV2], ui.p.ps[PS_FLT_TARGET], ui.p.ps[PS_FLT_RESO], ui.p.shred,
           find_break("TAPE 140") < nbreaks ? keysets[find_break("TAPE 140")][4] : 0u, find_break("TAPE 140") < nbreaks ? keysets[find_break("TAPE 140")][7] : 0u);
    if (getenv("LOAF_OLD_FILE")) {
        u32 on = 0;
        for (u32 i = 0; i < (u32)MY_N; ++i) on += ui.my[i].on;
        printf("MY read: %u holding steps; MY 1 K %08x S %08x %08x HAT %u steps, FX %02x %02x\n", on, ui.my[0].bits[0][0],
               ui.my[0].bits[1][0], ui.my[0].bits[1][1], ui.my[0].len[2], ui.my[0].fx[0], ui.my[0].fx[20]);
        printf("kick read: %s, PATTERN %u, DRIVE %u, LEVEL %u, DUCK %u, KIL %u\n", kick_count() ? kick_name(ui.kpre) : "-", ui.kpat, ui.kdrive,
               ui.klevel, ui.kduck, kick_kill);
        return 0;
    }
    // no run(ON): loaf chosen and on, but its screen not entered since the start (the base says run(ON) only there)
    advance(2.0);
    key_event(7, 1);                                         // stopped: a white key (C, the fifth) at once, held
    advance(0.3);
    key_event(7, 0);
    advance(0.3);
    tape_playing = 1;                                        // the tape: the loop from its first 16th
    advance(2.0);
    shot("page_loop", 0);
    turn(1, 3);                                              // PATTERN: JUNGLE, at the next bar (the ochre knob)
    turn(2, 20);                                             // CHAOS 40
    advance(3.0);
    key_event(12, 1);                                        // a white key held (F, the eighth: slice 8) for a beat
    advance(0.15);
    shot("page_key", 0);
    advance(0.25);
    key_event(12, 0);
    advance(1.0);
    key_event(3, 1);                                         // R16
    key_event(22, 1);                                        // FLT
    advance(0.3);
    shot("page_pads", 0);
    advance(0.4);
    key_event(3, 0);
    key_event(22, 0);
    advance(0.2);
    // a pad held: K1-K4 tune it (LOAF BREAKER), the page's knobs untouched
    i32 filter_was = ui.p.filter;
    key_event(22, 1);                                        // FLT held
    advance(0.05);
    turn(1, 8);                                              // RESO +40
    turn(0, -2);                                             // TARGET -4
    turn(2, 6);                                              // SPEED +30
    advance(0.3);
    shot("page_flt_held", 0);
    key_event(22, 0);
    key_event(3, 1);                                         // R16 held
    advance(0.05);
    turn(0, 1);                                              // RATE: faster (1/16 to 1/32)
    turn(3, 6);                                              // DECAY 30
    turn(2, 2);                                              // PITCH +2
    advance(0.3);
    shot("page_r16_held", 0);
    key_event(3, 0);
    key_event(8, 1);                                         // REV held: K4 LATCH on
    advance(0.05);
    turn(3, 1);
    advance(0.1);
    key_event(8, 0);
    advance(0.3);
    printf("held pads: FLT TARGET %d RESO %d SPEED %d; R16 RATE %d DECAY %d PITCH %d; REV latched %u; BRK FLT %d (was %d)\n",
           ui.p.ps[PS_FLT_TARGET], ui.p.ps[PS_FLT_RESO], ui.p.ps[PS_FLT_SPEED], ui.p.ps[PS_ROLL_DIV1], ui.p.ps[PS_ROLL_DECAY],
           ui.p.ps[PS_ROLL_PITCH], (pad_latch >> PAD_REV) & 1u, ui.p.filter, filter_was);
    // a white key held: K1-K4 its loop, for the break playing; SEL puts it back
    key_event(7, 1);                                         // the fifth white key (slice 5) held
    advance(0.05);
    turn(0, 2);                                              // LENGTH: two longer (1 slice, 3/16 ... -> 2 slices)
    turn(1, -3);                                             // PITCH -3
    turn(2, 1);                                              // MODE: PING-PONG
    turn(3, 4);                                              // DECAY 64 ms
    advance(0.4);
    shot("page_key_held", 0);
    {
        u32 kb = keys_break(), w = keysets[kb][4];
        printf("key 5 of %s: LENGTH %u PITCH %d MODE %u DECAY %u (the engine's: %08x)\n", breaks[kb].name, ks_len(w), ks_pitch(w),
               ks_mode(w), ks_decay(w), params.keys[4]);
    }
    key_event(12, 1);                                        // another white key held too (slice 8): it takes the knobs
    turn(1, 2);
    key_event(12, 0);
    button(K_SHIFT, 1);                                      // SEL with slice 5 held (focus back on it): its loop reset
    button(K_SHIFT, 0);
    advance(0.05);
    printf("after SEL: key 5 %08x, key 8 %08x\n", keysets[keys_break()][4], keysets[keys_break()][7]);
    key_event(7, 0);
    turn(1, 2);                                              // no key held: the page's knob again
    advance(0.1);
    // SHRED: T1 three times, its knobs; SEL + RND fires the move
    press(K_T1);
    press(K_T1);
    advance(0.05);                                           // (the page turned before the knobs are)
    turn(0, 1);                                              // MOVE: DRILL BURST
    turn(3, 1);                                              // WHERE: BAR START
    advance(0.1);
    shot("page_shred", 0);
    key_event(20, 1, 0, 1);                                  // SEL + RND: SHR, held
    turn(2, 1);                                              // LENGTH 1/4 BAR while held
    advance(0.2);
    shot("page_shr_held", 0);
    key_event(20, 0, 0, 1);
    u32 moving = 0;
    for (int q = 0; q < 300; ++q) {
        advance(0.005);
        moving += st_moving;
    }
    printf("SHRED %08x fired %u, a move heard in %u of 300 looks\n", ui.p.shred, ui.p.shred_fire, moving);
    press(K_T1);                                             // back to PERFORM
    // the kick: T3 (EDIT's first page), TERROR, 4/4, DUCK; its picture; KIL
    press(K_T3);
    advance(0.05);
    turn(0, 2);                                              // KICK: ROTTERDAM -> INDUSTRIAL -> TERROR
    turn(1, 1);                                              // PATTERN 4/4
    turn(3, 10, 1);                                          // DRIVE 20 (shift + red)
    advance(0.6);                                            // (rendered in parts meanwhile)
    shot("page_kick", 0);
    {                                                        // the grey knob: DUCK; pressed, OFF and back
        u32 d0 = ui.kduck;
        turn(2, 2);
        advance(0.05);
        u32 d1 = ui.kduck;
        click(2);
        advance(0.05);
        u32 d2 = ui.kduck, sent = ui.p.kick_duck;
        click(2);
        advance(0.05);
        printf("DUCK: %u, turned %u, pressed %u (the engine's %u), pressed again %u\n", d0, d1, d2, sent, ui.kduck);
    }
    printf("kick: %s, PATTERN %u, DRIVE %u, LEVEL %u, DUCK %u; rendered %u samples (asked %u, done %u); the engine's pattern %u\n",
           kick_count() ? kick_name(ui.kpre) : "-", ui.kpat, ui.kdrive, ui.klevel, ui.kduck, ui.p.kick_len, ui.kseq, ui.kdone_seq, params.kick_pattern);
    {
        u32 starts = 0, was = eng.kick_pos;
        for (int q = 0; q < 400; ++q) {
            advance(0.005);
            if (eng.kick_pos < was) ++starts;
            was = eng.kick_pos;
        }
        printf("kick: %u kicks heard in 2 s of the loop\n", starts);
    }
    key_event(8, 1, 0, 1);                                   // SEL + REV: KIL
    key_event(8, 0, 0, 1);
    advance(0.3);
    printf("KIL: the engine's pattern %u\n", params.kick_pattern);
    key_event(8, 1, 0, 1);                                   // and back
    key_event(8, 0, 0, 1);
    advance(0.1);
    press(K_T3);                                             // T3 again: EDIT BREAK
    advance(0.3);
    printf("T3 again: %s\n", PAGE_NAME[ui.page]);
    {
        u32 was_run = free_run;
        click(3);                                            // EDIT BREAK's K4 is BREAK: its click is RUN / STOP
        advance(0.05);
        printf("BREAK's click: free run %u -> %u\n", was_run, free_run);
        click(3);
        advance(0.05);
    }
    shot("page_break", 0);
    press(K_T4);                                             // LFO: MIX
    advance(0.3);
    shot("page_mix", 0);
    press(K_T1);                                             // HOME: PERFORM, then CHAOS
    advance(0.05);
    press(K_T1);
    advance(0.3);
    shot("page_chaos", 0);
    press(K_T1);
    key_event(8, 1);                                         // REV held again: LATCH off
    turn(3, -1);
    key_event(8, 0);
    advance(0.2);
    key_event(8, 1, 0, 1);                                   // SEL + REV: latched
    key_event(8, 0, 0, 1);
    advance(0.5);
    shot("page_sel", 1);
    key_event(8, 1, 0, 1);                                   // and off again
    key_event(8, 0, 0, 1);
    press(K_T2);                                             // SEQ: BRK SEQ's page
    advance(0.6);
    shot("page_brkseq", 0);
    {                                                        // T2 again: STEP, an edit making the pattern MY 1
        u32 was = ui.p.pattern, slot = ui.slot_now;
        press(K_T2);
        advance(0.05);
        printf("STEP: page %u (STEP %u), pattern %s, step_mode %u\n", ui.page, (u32)PG_STEP, pattern_name(ui.p.pattern), step_mode);
        u32 k0 = ui.p.pattern >= (u32)PAT_MY ? 0u : eng.prog.bits[0][0];
        u32 org = eng.pat_org;
        press(SLOT_KEY[0]);                                  // button 1: the half bar's first step, KICK
        advance(0.05);
        printf("STEP: button 1 made %s of %s (slot %u now %s), its K steps %08x (were %08x), the stage's %s %08x, place kept %u\n",
               pattern_name(ui.p.pattern), pattern_name(was), slot + 1, slot < 8u ? pattern_name(ui.slots[slot]) : "-",
               ui.my[0].bits[0][0], k0, pattern_name(eng.p_pattern_built), eng.prog.bits[0][0], eng.pat_org == org);
        press(K_DROP);                                       // the SNARE lane
        advance(0.05);
        turn(0, 2);                                          // TEMPLATE: two patterns on with a snare
        advance(0.05);
        printf("STEP: lane %s, TEMPLATE %s: %u hits of %u, %08x %08x\n", LANE_NAME[ui.lane], pattern_name(ui.tmpl[1]),
               lane_hits(&ui.my[0], 1), lane_len(&ui.my[0], 1), ui.my[0].bits[1][0], ui.my[0].bits[1][1]);
        turn(2, 3);                                          // SHIFT +3
        advance(0.05);
        printf("STEP: SHIFT %d: %08x %08x\n", ui.shifted[1], ui.my[0].bits[1][0], ui.my[0].bits[1][1]);
        press(K_DROP);                                       // HAT: LENGTH 16, HITS 5 (a turn a frame, as a hand)
        advance(0.05);
        turn(0, 1, 1);                                       // SEL + K1 LENGTH: 32 -> 64, then 16
        advance(0.05);
        printf("STEP: HAT LENGTH %u\n", lane_len(&ui.my[0], 2));
        turn(0, -2, 1);
        advance(0.05);
        turn(1, 50);
        advance(0.05);
        turn(1, -50);
        advance(0.05);
        turn(1, 5);
        advance(0.05);
        printf("STEP: HAT LENGTH %u, HITS %u: %08x\n", lane_len(&ui.my[0], 2), lane_hits(&ui.my[0], 2), ui.my[0].bits[2][0]);
        press(K_DROP);
        press(K_DROP);                                       // FX: ROLL 1/32 on 4 steps (lane and knobs in one frame)
        turn(2, 2, 1);
        turn(1, 4);
        turn(3, 20);                                         // the cursor to step 21, its click: on
        click(3);
        press(K_LEFT);                                       // the half bar before: step 13
        press(SLOT_KEY[1]);                                  // button 2: the half bar's second step
        key_event(4, 1);                                     // a white key plays as ever on STEP
        advance(0.05);
        printf("STEP: white key 3 held: the slice looping %d (step_mode %u)\n", st_key, step_mode);
        key_event(4, 0);
        advance(0.05);
        printf("STEP: FX %s, %u hits, cursor %u; FX row:", FX_NAME[ui.fxsel], lane_hits(&ui.my[0], 4), ui.cur + 1);
        for (u32 q = 0; q < lane_len(&ui.my[0], 4); ++q) printf(" %02x", ui.my[0].fx[q]);
        u32 same = 1;
        for (u32 l = 0; l < 4u; ++l) same &= eng.prog.bits[l][0] == ui.my[0].bits[l][0] && eng.prog.bits[l][1] == ui.my[0].bits[l][1];
        for (u32 q = 0; q < 64u; ++q) same &= eng.prog.fx[q] == ui.my[0].fx[q];
        printf("\nSTEP: the stage plays the edits: %s\n", same ? "yes" : "NO");
        advance(0.5);
        shot("page_step", 0);
        press(K_T2);                                         // back to BRK SEQ
        advance(0.05);
    }
    for (int k = 0; k < 6; ++k) press(K_DROP);               // six breaks on at once: decoded as they are needed, the last at the bar
    advance(0.05);
    printf("picked %s, playing %s, %u decoded so far\n", breaks[ui.sel].name, st_break < nbreaks ? breaks[st_break].name : "-", decoded);
    press(K_RIGHT);                                          // OCT+: pitch +1
    press(K_T1);                                             // HOME
    turn(3, -15);                                            // FILTER LP 30
    advance(3.0);
    shot("page_home", 0);
    printf("picked %s, playing %s, waiting %s, %u decoded; the cache:", breaks[ui.sel].name, st_break < nbreaks ? breaks[st_break].name : "-",
           st_pending < nbreaks ? breaks[st_pending].name : "-", decoded);
    for (u32 c = 0; c < (u32)CACHE; ++c) printf(" %s", cache_brk[c] < nbreaks ? breaks[cache_brk[c]].name : "-");
    printf("\n");
    press(K_HELP);
    shot("page_help", 0);
    press(K_HELP);
    instrument_called = 0;                                   // the firmware stops calling the drum's place: the master plays
    advance(1.5);
    shot("page_master", 0);
    instrument_called = 1;
    tape_playing = 0;                                        // the tape stopped: the loop stops
    advance(1.0);
    press(K_PLAY);                                           // PLAY: on its own
    advance(2.0);
    shot("page_run", 0);
    press(K_STOP);
    advance(1.0);
    loaf_run(1, OP1F_RUN_STOP);
    advance(0.5);
    // 1-8: the eight effects (the SEL layer's without SEL, LATCH, SEED)
    {
        u32 chaos = ui.p.chaos, half = ui.p.half, pat = ui.p.pattern, seed = ui.p.seed, kl = kill_latch, kk = kick_kill;
        press(SLOT_KEY[0]);                                  // 1 CHS
        press(SLOT_KEY[1]);                                  // 2 KBR
        press(SLOT_KEY[2]);                                  // 3 BTM
        press(SLOT_KEY[3]);                                  // 4 KIL
        press(SLOT_KEY[4]);                                  // 5 BSQ
        press(SLOT_KEY[7]);                                  // 8 SEED
        advance(0.1);
        printf("1-8: CHS chaos %u -> %u, KBR %u -> %u, BTM half %u -> %u, KIL %u -> %u, BSQ pattern %u -> %u, SEED %u -> %u\n", chaos,
               ui.p.chaos, kl, kill_latch, half, ui.p.half, kk, kick_kill, pat, ui.p.pattern, seed, ui.p.seed);
        shot("page_effects", 0);
        press(SLOT_KEY[0]); press(SLOT_KEY[1]); press(SLOT_KEY[2]); press(SLOT_KEY[3]); press(SLOT_KEY[4]);   // all back
        advance(0.1);
        printf("1-8 again: chaos %u, KBR %u, half %u, KIL %u, pattern %u\n", ui.p.chaos, kill_latch, ui.p.half, kick_kill, ui.p.pattern);
        u32 fires = sel_presses[8], shred = ui.p.shred;
        button(SLOT_KEY[5], 1);                              // 6 SHR held: fired, SHRED's knobs
        advance(0.05);
        turn(1, 1);                                          // EVERY
        advance(0.05);
        shot("page_shr_button", 0);
        printf("6 held: shr_down %u, fired %u, SHRED %08x -> %08x\n", shr_down, sel_presses[8] - fires, shred, ui.p.shred);
        button(SLOT_KEY[5], 0);
        advance(0.05);
        press(SLOT_KEY[6]);                                  // 7 LATCH, then FLT (key 22) pressed: latched on
        key_event(22, 1);
        advance(0.05);
        key_event(22, 0);
        advance(0.1);
        u32 on = (pad_latch >> 9) & 1u, sounding = (st_pads >> 9) & 1u;
        key_event(22, 1);                                    // pressed again: lets go
        key_event(22, 0);
        advance(0.1);
        printf("7 LATCH %u: FLT latched %u (playing %u), again %u\n", latch_mode, on, sounding, (pad_latch >> 9) & 1u);
        key_event(22, 1);
        key_event(22, 0);
        press(SLOT_KEY[6]);                                  // LATCH off: every latched pad lets go
        advance(0.1);
        printf("7 again: LATCH %u, latched %03x\n", latch_mode, pad_latch);
    }
    // a knob pressed while a key or a pad is held: that setting back (PITCH to 0)
    {
        key_event(12, 1);                                    // a white key held (slice 8), its PITCH up 5, pressed
        advance(0.05);
        turn(1, 5);
        advance(0.05);
        i32 up = ks_pitch(keysets[keys_break()][7]);
        click(1);
        advance(0.05);
        printf("key held: PITCH %d, the ochre knob pressed: %d\n", up, ks_pitch(keysets[keys_break()][7]));
        key_event(12, 0);
        key_event(3, 1);                                     // R16 held, its PITCH (grey) up 4, pressed
        advance(0.05);
        turn(2, 4);
        advance(0.05);
        i32 rp = ui.p.ps[PS_ROLL_PITCH];
        click(2);
        advance(0.05);
        printf("R16 held: PITCH %d, the grey knob pressed: %d\n", rp, ui.p.ps[PS_ROLL_PITCH]);
        key_event(3, 0);
        advance(0.05);
    }
    // the WAV
    FILE* f = fopen((out_dir + "/glue.wav").c_str(), "wb");
    u32 data = (u32)wav.size() * 2, riff = 36 + data, sr = 44100, br = 44100 * 4, fmt = 16;
    unsigned short pcmf = 1, ch = 2, ba = 4, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f);
    fwrite(&pcmf, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f);
    fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    fwrite(wav.data(), 2, wav.size(), f);
    fclose(f);
    double peak = 0;
    for (short s : wav) peak = std::max(peak, (double)abs(s) / 32768.0);
    printf("glue.wav: %.2f s, peak %.3f; %u blocks rendered (%u at the drum's place, %u at the master), %u keys lost, settings written %u time(s), woken %u\n",
           wav.size() / 2 / 44100.0, peak, st_blocks, st_inst_calls, st_master_calls, ring_lost, ui.writes, woken);
    // the sound in each second: silence where it should play is the failure this test is for
    for (size_t i = 0; i + 88200 <= wav.size(); i += 88200) {
        double e2 = 0;
        for (size_t j = i; j < i + 88200; ++j) e2 += (double)wav[j] * wav[j];
        printf("%s%.0f", i ? " " : "rms a second: ", sqrt(e2 / 88200));
    }
    printf("\n");
    return 0;
}
