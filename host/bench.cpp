// The stage's cost per 64-frame block, estimated as open-xy's tooling/cpu.py does: timed on the host against a
// reference loop whose Blackfin instruction count is known (590 a block), in the same run. A floor, not a device
// measurement: the Blackfin pays more for branches, multiplies and memory than a desktop core.
#include "../src/loaf_engine.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace lb;

static double reference() {
    static i32 table[256], output[64];
    for (int i = 0; i < 256; ++i) table[i] = (i < 128 ? i : 255 - i) * 16777216 - 1073741824;
    u32 phase = 0;
    i32 low = 0;
    volatile i32 sink = 0;
    double best = 1e30;
    for (int run = 0; run < 7; ++run) {
        auto begin = std::chrono::steady_clock::now();
        for (int block = 0; block < 20000; ++block) {
            for (int i = 0; i < 64; ++i) {
                phase += 42852281u;
                low += (table[phase >> 24] - low) >> 4;
                output[i] = low;
            }
            sink = sink + output[block & 63];
        }
        double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
        if (ns < best) best = ns;
    }
    return best / 20000;
}

int main() {
    // a synthetic break: noise bursts, 2 bars at 22,050 Hz, 16 slices with roles
    static std::vector<i16> pcm(160000);
    u32 x = 1;
    for (size_t i = 0; i < pcm.size(); ++i) {
        x = x * 1664525u + 1013904223u;
        pcm[i] = (i16)((i32)(x >> 16) - 32768) / (1 + (i32)(i % 10000) / 1000);
    }
    Break b;
    memset(&b, 0, sizeof b);
    b.pcm = pcm.data();
    b.len = 160000;
    b.rate = 44100;
    b.bpm_x100 = 16500;
    b.bars = 2;
    b.nslices = 16;
    for (u32 k = 0; k <= 16; ++k) b.slice[k] = k * 10000;
    for (u32 k = 0; k < 16; ++k) b.roles[k] = (u8)(1u << (k % 4));
    double ref = reference();
    struct Case { const char* name; u32 pattern, chaos, rolls, pads; i32 filter; };
    const Case cases[] = {
        {"the loop", 0, 0, 0, 0, 0},
        {"filter on", 0, 0, 0, 0, -30},
        {"BRK SEQ JUNGLE + CHAOS 80 ROLLS 80", 3, 80, 80, 0, -20},
        {"SHRED scheme RUSH + filter", 28, 50, 50, 0, 30},
        {"R32 + GAT + FLT + REV", 0, 0, 0, (1u << PAD_R32) | (1u << PAD_GAT) | (1u << PAD_FLT) | (1u << PAD_REV), 0},
        {"VNL + HLF", 0, 0, 0, (1u << PAD_VNL) | (1u << PAD_HLF), -40},
    };
    u32 period = (u32)(44100.0 * 60.0 / (170.0 * 96.0) * 262144.0);
    for (const Case& c : cases) {
        static Engine e;
        init(e);
        Params p;
        memset(&p, 0, sizeof p); padset_defaults(p.ps);
        p.pattern = c.pattern;
        p.chaos = c.chaos;
        p.rolls = c.rolls;
        p.gate = 100;
        p.filter = c.filter;
        p.level = 80;
        set_params(e, p);
        set_break(e, &b);
        run(e, 1);
        pads(e, c.pads);
        static i32 l[64], r[64];
        double best = 1e30, worst = 0;
        for (int rr = 0; rr < 7; ++rr) {
            auto begin = std::chrono::steady_clock::now();
            for (int block = 0; block < 20000; ++block) render_mono(e, l, 64, period);
            double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count() / 20000;
            if (ns < best) best = ns;
        }
        // the slowest single block (a step with its BRK SEQ look-ahead, a roll's start): timed one at a time
        for (int block = 0; block < 20000; ++block) {
            auto begin = std::chrono::steady_clock::now();
            render(e, l, r, 64, period);
            double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
            if (ns > worst && block > 100) worst = ns;
        }
        printf("%-40s ~%6.0f Blackfin instructions a block on average (the slowest block timed alone: ~%.0f, timer noise in it)\n",
               c.name, best / ref * 590.0, worst / ref * 590.0);
    }
    return 0;
}
