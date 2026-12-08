// SPDX-License-Identifier: MPL-2.0
// The engine on a computer: reads the bank, plays a scenario, writes a WAV and checks a few things.
//
//   host/loaf_host BANK OUT.wav SCENARIO [BREAK] [BPM]
//
// Scenarios: loop, keys, pads, rolls, chaos, pattern:N, stopped, swap, all
#include "../src/loaf_engine.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>

using namespace lb;

struct Slot { char name[12]; u32 bpm_x100, rate, len, off, bytes; u8 bars, nslices; u16 rsv; u32 slice[33]; };
static_assert(sizeof(Slot) == 168, "slot");

static std::vector<u8> bank;
static std::vector<std::vector<i16>> pcm;
static std::vector<Break> breaks;

static void load_bank(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    bank.resize(n);
    if (fread(bank.data(), 1, n, f) != (size_t)n) exit(1);
    fclose(f);
    u32 nslots = bank[6] | bank[7] << 8;
    pcm.resize(nslots);
    breaks.resize(nslots);
    for (u32 i = 0; i < nslots; ++i) {
        Slot s;
        memcpy(&s, &bank[16 + 168 * i], 168);
        pcm[i].resize(s.len);
        adpcm_decode(&bank[s.off], pcm[i].data(), s.len);
        Break& b = breaks[i];
        memset(&b, 0, sizeof b);
        b.pcm = pcm[i].data();
        b.len = s.len;
        b.rate = s.rate;
        b.bpm_x100 = s.bpm_x100;
        b.bars = s.bars;
        b.nslices = s.nslices;
        for (u32 k = 0; k <= s.nslices; ++k) b.slice[k] = s.slice[k];
        memcpy(b.name, s.name, 12);
        auto_roles(&b);
    }
}

static void write_wav(const char* path, const std::vector<i16>& lr) {
    FILE* f = fopen(path, "wb");
    u32 data = lr.size() * 2, riff = 36 + data, sr = SR, br = SR * 4, fmt = 16;
    u16 pcmf = 1, ch = 2, ba = 4, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f);
    fwrite(&pcmf, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f);
    fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    fwrite(lr.data(), 2, lr.size(), f);
    fclose(f);
}

static Engine eng;
static std::vector<i16> out;
static u32 period;
static u32 frames_done;
static double peak, sum2;
static u32 nsum;

static void render_frames(u32 n) {
    i32 l[64], r[64];
    while (n) {
        u32 k = n > 64 ? 64 : n;
        for (u32 i = 0; i < k; ++i) l[i] = r[i] = 0;
        render(eng, l, r, k, period);
        for (u32 i = 0; i < k; ++i) {
            out.push_back((i16)(l[i] >> 16));
            out.push_back((i16)(r[i] >> 16));
            double x = l[i] / 2147483648.0;
            if (fabs(x) > peak) peak = fabs(x);
            sum2 += x * x;
            ++nsum;
        }
        n -= k;
        frames_done += k;
    }
}

static double bpm_now;
static u32 sixteenths(double n) { return (u32)(n * 44100.0 * 60.0 / bpm_now / 4.0 + 0.5); }

static u32 trace_on;
static void tr(u32 frame, i32 slice, int rev, i32 at, u32 step) {
    if (!trace_on) return;
    printf("  %7.3f 16ths  step %2d  slice %2d%s%s\n", frame / (44100.0 * 60.0 / bpm_now / 4.0), (int)step, slice, rev ? " rev" : "",
           at >= 0 ? " (at a place)" : "");
}

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: loaf_host BANK OUT.wav SCENARIO [BREAK] [BPM]\n");
        return 2;
    }
    load_bank(argv[1]);
    trace = tr;
    trace_on = getenv("TRACE") != 0;
    std::string sc = argv[3];
    int bi = argc > 4 ? atoi(argv[4]) : 10;
    if (bi < 0 || bi >= (int)breaks.size()) bi = 10;
    const Break& b = breaks[bi];
    bpm_now = argc > 5 ? atof(argv[5]) : b.bpm_x100 / 100.0;
    period = (u32)(44100.0 * 60.0 / (bpm_now * 96.0) * 262144.0);
    init(eng);
    Params p;
    memset(&p, 0, sizeof p);
    padset_defaults(p.ps);
    p.gate = 100;
    p.level = 80;
    p.seed = 7;
    set_params(eng, p);
    set_break(eng, &b);
    printf("break %d %s: %u samples at %u Hz, %.2f BPM, %u bars, %u slices; tempo %.2f\nroles:", bi, b.name, b.len, b.rate,
           b.bpm_x100 / 100.0, b.bars, b.nslices, bpm_now);
    for (u32 s = 0; s < b.nslices; ++s) {
        u8 r = b.roles[s];
        printf(" %s%s%s%s", r & 1 ? "K" : "", r & 2 ? "S" : "", r & 4 ? "H" : "", r & 8 ? "P" : r ? "" : ".");
    }
    printf("\n");
    u32 bar = sixteenths(16);
    if (sc == "loop") {
        run(eng, 1);
        render_frames(bar * 4);
    } else if (sc == "stopped") {          // free play: a key held for a beat, another tapped
        render_frames(sixteenths(1));
        key(eng, 4, 1);
        render_frames(sixteenths(4));
        key(eng, 4, 0);
        render_frames(sixteenths(2));
        key(eng, 9, 1);
        render_frames(64);
        key(eng, 9, 0);
        render_frames(sixteenths(6));
    } else if (sc == "keys") {             // the loop; a key held a beat at bar 2; a tap at bar 3
        run(eng, 1);
        render_frames(bar + sixteenths(0.3));
        key(eng, 4, 1);
        render_frames(sixteenths(4));
        key(eng, 4, 0);
        render_frames(bar - sixteenths(4.3) + sixteenths(5.5));
        key(eng, 12, 1);
        render_frames(200);
        key(eng, 12, 0);
        render_frames(bar * 2);
    } else if (sc == "pads") {             // each pad held for half a bar in turn, the loop between
        run(eng, 1);
        render_frames(bar);
        for (int pad = 0; pad < PADS; ++pad) {
            pads(eng, 1u << pad);
            render_frames(bar / 2);
            pads(eng, 0);
            render_frames(bar / 2);
        }
    } else if (sc == "rolls") {
        run(eng, 1);
        render_frames(bar);
        for (int pad = 0; pad < 3; ++pad) {
            pads(eng, 1u << pad);
            render_frames(sixteenths(4));
            pads(eng, 0);
            render_frames(sixteenths(4));
        }
        pads(eng, 1u << PAD_R16);
        render_frames(30);
        pads(eng, 0);                      // a tap
        render_frames(bar);
    } else if (sc == "chaos") {
        p.chaos = 60;
        p.rolls = 60;
        set_params(eng, p);
        run(eng, 1);
        render_frames(bar * 4);
    } else if (sc.rfind("pattern:", 0) == 0) {
        p.pattern = (u32)atoi(sc.c_str() + 8);
        set_params(eng, p);
        printf("pattern %u %s\n", p.pattern, pattern_name(p.pattern));
        run(eng, 1);
        render_frames(bar * 4);
    } else if (sc == "swap") {             // a break asked mid-bar comes in at the bar line
        run(eng, 1);
        render_frames(bar + bar / 3);
        set_break(eng, &breaks[(bi + 7) % breaks.size()]);
        render_frames(bar * 2);
    } else if (sc == "shred") {           // each move fired by its key, then EVERY 1 BAR, LENGTH and WHERE
        run(eng, 1);
        render_frames(bar);
        static const char* const MN[MOVES] = {"SNARE RUSH", "DRILL BURST", "REVERSE", "TAPE STOP", "SLICE LOOP", "7/8 BAR",
                                              "PITCH DIVE", "GATE CHOP"};
        for (u32 m = 1; m <= (u32)MOVES; ++m) {
            p.shred = shred_pack(m, 0, 0, 0);
            ++p.shred_fire;
            set_params(eng, p);
            u32 moving = 0;
            for (u32 q = 0; q < 2u * 16u; ++q) {
                render_frames(sixteenths(1));
                Status st;
                status(eng, &st);
                moving += st.moving;
            }
            printf("  move %u %-12s fired by key: %u 16ths of it in 2 bars\n", m, MN[m - 1], moving);
        }
        struct { u32 ev, lc, wh; const char* name; } cases[] = {{1, 0, 0, "EVERY 1 BAR"}, {2, 3, 0, "EVERY 2 BARS, 1 BAR long"},
                                                                {1, 1, 1, "EVERY 1 BAR, 1/4 BAR, BAR START"}, {6, 0, 0, "RANDOM"}};
        for (auto& c : cases) {
            p.shred = shred_pack(1, c.ev, c.lc, c.wh);
            set_params(eng, p);
            u32 moving = 0;
            for (u32 q = 0; q < 8u * 16u; ++q) {
                render_frames(sixteenths(1));
                Status st;
                status(eng, &st);
                moving += st.moving;
            }
            printf("  SNARE RUSH %-32s %u 16ths of 128\n", c.name, moving);
        }
        p.shred = 0;
        set_params(eng, p);
        render_frames(bar);
    } else if (sc == "kick") {            // the kicks (build/kicks/kicks_ima.bin): each rendered, then patterns, DUCK
        FILE* kf = fopen("build/kicks/kicks_ima.bin", "rb");
        if (!kf) { fprintf(stderr, "no build/kicks/kicks_ima.bin\n"); return 1; }
        static std::vector<u8> kb(400000);
        size_t got = fread(kb.data(), 1, kb.size(), kf);
        fclose(kf);
        u32 count = kb[4] | kb[5] << 8;
        static i16 kbuf[66150];
        static KickJob job;
        auto slot = [&](u32 i, u32* len) { const u8* q = &kb[8 + 20 * i]; *len = q[12] | q[13] << 8 | q[14] << 16 | (u32)q[15] << 24;
                                           u32 off = q[16] | q[17] << 8 | q[18] << 16 | (u32)q[19] << 24; return &kb[off]; };
        printf("  %u kicks, %zu bytes\n", count, got);
        struct { u32 pre; i32 tune; u32 drive, tone, len; } rs[] = {{6, 0, 0, 100, 0}, {6, -5, 60, 70, 4}, {0, 12, 0, 100, 0}, {8, -12, 100, 0, 8}};
        for (auto& r : rs) {
            u32 len;
            const u8* codes = slot(r.pre, &len);
            kick_job_begin(job, codes, len, r.tune, r.drive, r.tone, r.len, 66150);
            u32 parts = 0;
            while (!kick_job_run(job, kbuf, 16384)) ++parts;
            int peak = 0; double sq = 0;
            for (u32 i = 0; i < job.out_len; ++i) { if (abs(kbuf[i]) > peak) peak = abs(kbuf[i]); sq += (double)kbuf[i] * kbuf[i]; }
            printf("  kick %u TUNE %+d DRIVE %u TONE %u LENGTH %u: %u samples (%u ms) in %u parts, peak %d, rms %.0f\n", r.pre, r.tune, r.drive,
                   r.tone, r.len, job.out_len, job.out_len * 10 / 441, parts + 1, peak, sqrt(sq / (job.out_len + 1)));
        }
        u32 len;
        const u8* codes = slot(6, &len);                  // TERROR as it is
        kick_job_begin(job, codes, len, 0, 0, 100, 0, 66150);
        while (!kick_job_run(job, kbuf, 16384)) {}
        p.kick_pcm = kbuf;
        p.kick_len = job.out_len;
        p.kick_level = 80;
        run(eng, 1);
        render_frames(bar);
        static const char* const PN[KICK_PATTERNS] = {"OFF", "4/4", "4/4 PUSH", "BREAK", "2-STEP", "HALF", "8THS", "16THS"};
        for (u32 pat = 0; pat < (u32)KICK_PATTERNS; ++pat) {
            p.kick_pattern = pat;
            set_params(eng, p);
            u32 starts = 0, was = eng.kick_pos;
            for (u32 q = 0; q < 2u * 16u * 8u; ++q) {    // 2 bars in 32nds: a kick started where its place went back
                render_frames(sixteenths(1) / 2);
                if (eng.kick_pos < was) ++starts;
                was = eng.kick_pos;
            }
            printf("  pattern %-9s %3u kicks in 8 bars\n", PN[pat], starts);
        }
        for (u32 duck = 0; duck <= 100; duck += 50) {     // the break's level between the kicks, DUCK 0 / 50 / 100
            p.kick_pattern = KP_44;
            p.kick_duck = duck;
            p.kick_level = 0;                             // (the kick silent: the break alone heard)
            set_params(eng, p);
            size_t at = out.size();
            render_frames(bar * 2);
            double sq = 0, lo2 = 0, hi2 = 0, l1 = 0, l2 = 0, h1 = 0, h2 = 0;   // all, under ~120 Hz, over ~400 Hz
            const double a = 1.0 - exp(-2.0 * M_PI * 120.0 / 44100.0), c = 1.0 - exp(-2.0 * M_PI * 400.0 / 44100.0);
            for (size_t i = at; i < out.size(); ++i) {
                double x = out[i];
                sq += x * x;
                l1 += a * (x - l1); l2 += a * (l1 - l2); lo2 += l2 * l2;
                h1 += c * (x - h1); h2 += c * (h1 - h2); hi2 += (x - h2) * (x - h2);
            }
            double n = (double)(out.size() - at);
            printf("  DUCK %3u: the break's rms %.0f, its bass %.0f, its top %.0f\n", duck, sqrt(sq / n), sqrt(lo2 / n), sqrt(hi2 / n));
        }
        p.kick_pattern = KP_OFF;
        p.kick_duck = 0;
        p.kick_level = 80;
        run(eng, 0);
        set_params(eng, p);
        render_frames(bar / 2);
        ++p.kick_hits;                                    // stopped: the audition
        set_params(eng, p);
        size_t at = out.size();
        render_frames(bar / 2);
        int peak = 0;
        for (size_t i = at; i < out.size(); ++i) if (abs(out[i]) > peak) peak = abs(out[i]);
        printf("  stopped, the audition: peak %d\n", peak);
        p.kick_pcm = 0;
        set_params(eng, p);
    } else if (sc == "keyrms") {          // a 1-slice LOOP held, RMS a 16th
        for (u32 k = 0; k < (u32)KEYS; ++k) p.keys[k] = 0;
        set_params(eng, p);
        render_frames(bar / 4);
        key(eng, 5, 1);
        printf("  rms a 16th:");
        for (int q = 0; q < 16; ++q) {
            size_t at = out.size();
            render_frames(sixteenths(1));
            double sq = 0;
            for (size_t i = at; i < out.size(); ++i) sq += (double)out[i] * out[i];
            printf(" %.0f", sqrt(sq / (double)(out.size() - at)));
        }
        printf("\n");
        key(eng, 5, 0);
    } else if (sc == "keyloops") {        // a key held in each MODE, at LENGTHs, PITCH and DECAY
        struct { u32 len; i32 pitch; u32 mode, decay; const char* name; } cases[] = {
            {3, 0, KEY_LOOP, 0, "1 slice LOOP"}, {0, 0, KEY_LOOP, 0, "1/8 slice LOOP"}, {5, 0, KEY_PINGPONG, 0, "4 slices PING-PONG"},
            {4, 0, KEY_REVERSE, 0, "2 slices REVERSE"}, {3, 0, KEY_ONESHOT, 0, "1 slice ONE SHOT"}, {10, 7, KEY_LOOP, 0, "3/32 +7"},
            {3, 0, KEY_LOOP, 3, "1 slice DECAY 47 ms"}, {6, -5, KEY_LOOP, 12, "8 slices -5 DECAY 773 ms"}};
        for (int playing = 0; playing < 2; ++playing) {
            run(eng, playing);
            render_frames(bar / 4);
            for (auto& c : cases) {
                for (u32 k = 0; k < (u32)KEYS; ++k) p.keys[k] = 0;
                p.keys[5] = ks_pack(c.len, c.pitch, c.mode, c.decay);
                set_params(eng, p);
                size_t at = out.size();
                key(eng, 5, 1);
                render_frames(bar / 2);
                double sq0 = 0, sq1 = 0;
                size_t mid = at + (out.size() - at) / 2;
                for (size_t i = at; i < out.size(); ++i) (i < mid ? sq0 : sq1) += (double)out[i] * out[i];
                key(eng, 5, 0);
                render_frames(bar / 4);
                printf("  %s %-26s rms first half %6.0f, second %6.0f\n", playing ? "playing" : "stopped", c.name,
                       sqrt(sq0 / (double)(mid - at + 1)), sqrt(sq1 / (double)(out.size() - mid + 1)));
            }
        }
        for (u32 k = 0; k < (u32)KEYS; ++k) p.keys[k] = 0;
        set_params(eng, p);
    } else if (sc == "rollback") {        // R32 at 3/8 pressed mid-bar: the first repeat at once, from 6 steps back
        run(eng, 1);
        render_frames(bar + sixteenths(5.5));
        trace_on = 1;
        printf("  R32 (3/8) pressed at %.1f 16ths\n", (bar + sixteenths(5.5)) / (44100.0 * 60.0 / bpm_now / 4.0));
        pads(eng, 1u << PAD_R32);
        render_frames(sixteenths(14));
        pads(eng, 0);
        printf("  let go\n");
        render_frames(sixteenths(2));
        render_frames(sixteenths(14));
        printf("  R8 (1/8) pressed at %.1f 16ths\n", (double)frames_done / (44100.0 * 60.0 / bpm_now / 4.0));
        pads(eng, 1u << PAD_R8);
        render_frames(sixteenths(6));
        pads(eng, 0);
        printf("  let go\n");
        render_frames(sixteenths(2));
        render_frames(sixteenths(5.5));
        printf("  R16 (1/16) pressed at %.1f 16ths\n", (double)frames_done / (44100.0 * 60.0 / bpm_now / 4.0));
        pads(eng, 1u << PAD_R16);
        render_frames(sixteenths(4));
        pads(eng, 0);
        printf("  let go\n");
        render_frames(sixteenths(2));
        trace_on = 0;
    } else if (sc == "padset") {          // the held pads' settings at their ends (LOAF BREAKER's padset)
        auto with = [&](int idx, i32 v) { p.ps[idx] = v; set_params(eng, p); };
        auto section = [&](const char* name, u32 mask, u32 frames) {
            size_t at = out.size();
            pads(eng, mask);
            render_frames(frames);
            double sq = 0; int peak = 0;
            for (size_t i = at; i < out.size(); ++i) { sq += (double)out[i] * out[i]; if (abs(out[i]) > peak) peak = abs(out[i]); }
            printf("  %-34s rms %6.0f peak %6d\n", name, sqrt(sq / (double)(out.size() - at + 1)), peak);
        };
        run(eng, 1);
        section("plain", 0, bar);
        with(PS_FLT_RESO, 95);
        section("FLT LP -46 RESO 95 SPEED 50", 1u << PAD_FLT, bar);
        section("  let go (glides back)", 0, bar / 2);
        with(PS_FLT_TARGET, 40);
        with(PS_FLT_SPEED, 100);
        section("FLT HP 40 RESO 95 SPEED 100", 1u << PAD_FLT, bar);
        with(PS_FLT_TARGET, -20);
        with(PS_FLT_RESO, 0);
        with(PS_FLT_SPEED, 0);
        section("FLT LP -20 RESO 0 SPEED 0", 1u << PAD_FLT, bar);
        section("  let go", 0, bar / 2);
        with(PS_ROLL_DIV1, 7);
        with(PS_ROLL_DECAY, 30);
        with(PS_ROLL_PITCH, 2);
        section("R16 at 1/32T DECAY 30 PITCH +2", 1u << PAD_R16, bar);
        section("  let go", 0, bar / 2);
        with(PS_ROLL_DIV1, 0);
        with(PS_ROLL_PITCH, -3);
        section("R16 at 1/4 PITCH -3", 1u << PAD_R16, bar);
        with(PS_GATE_DIV, 2);
        with(PS_GATE_LEN, 20);
        section("GAT 1/32 LENGTH 20", 1u << PAD_GAT, bar);
        with(PS_GATE_DIV, 0);
        with(PS_GATE_LEN, 90);
        section("GAT 1/8 LENGTH 90", 1u << PAD_GAT, bar);
        with(PS_STOP, 6);
        section("VNL STOP 16 beats", 1u << PAD_VNL, bar);
        with(PS_SPIN, 0);
        section("  let go, SPIN UP 1/64", 0, bar / 2);
        with(PS_STOP, 0);
        section("VNL STOP 1/4 beat", 1u << PAD_VNL, bar / 2);
        with(PS_SPIN, 5);
        section("  let go, SPIN UP 1/2", 0, bar);
        with(PS_FRZ_LEN, 3);
        with(PS_FRZ_PITCH, -5);
        section("FRZ 1/8 PITCH -5", 1u << PAD_FRZ, bar);
        with(PS_RND_AMOUNT, 50);
        with(PS_RND_PITCH, 7);
        section("RND 50% PITCH 7", 1u << PAD_RND, bar * 2);
        with(PS_REV_SPEED, 200);
        section("REV 200%", 1u << PAD_REV, bar);
        with(PS_HALF_SPEED, 25);
        section("HLF 25%", 1u << PAD_HLF, bar);
        p.filter = -30;
        with(PS_RESO, 95);
        section("BRK FLT -30 RESO 95", 0, bar * 2);
        p.filter = 30;
        with(PS_RESO, 95);
        section("BRK FLT +30 RESO 95", 0, bar);
        p.filter = -50;
        with(PS_RESO, 95);
        section("BRK FLT -50 RESO 95", 0, bar);
        p.filter = 0;
        with(PS_RESO, 39);
        section("BRK FLT off", 0, bar);
    } else if (sc == "filter") {
        run(eng, 1);
        for (int k = -50; k <= 50; k += 10) {
            p.filter = k;
            set_params(eng, p);
            render_frames(bar / 2);
        }
    } else if (sc == "half") {             // HALF TIME a bar, a pattern asked mid-bar, KILL a beat
        run(eng, 1);
        render_frames(bar);
        p.half = 1;
        set_params(eng, p);
        render_frames(bar * 2);
        p.half = 0;
        p.pattern = 1;
        set_params(eng, p);
        render_frames(bar / 3);
        kill(eng, 1);
        render_frames(sixteenths(4));
        kill(eng, 0);
        render_frames(bar * 2);
    } else if (sc == "all") {              // every pattern a bar each
        run(eng, 1);
        for (u32 q = 0; q < (u32)PATTERNS; ++q) {
            p.pattern = q;
            set_params(eng, p);
            render_frames(bar);
        }
    } else {
        fprintf(stderr, "unknown scenario %s\n", sc.c_str());
        return 2;
    }
    run(eng, 0);
    render_frames(sixteenths(4));
    silence(eng);
    render_frames(2000);
    write_wav(argv[2], out);
    printf("%s: %.2f s, peak %.3f, rms %.3f, clipped %u, renders %u\n", argv[2], frames_done / 44100.0, peak,
           sqrt(sum2 / (nsum ? nsum : 1)), eng.clipped, eng.renders);
    return 0;
}
