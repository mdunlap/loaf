// SPDX-License-Identifier: MPL-2.0
// A bank of 16-bit PCM breaks (tools/prep_breaks.py --pcm16, brk_bank.h's layout, the slots' rsv bit 0 set) made into
// a bank of IMA ADPCM breaks, as LOAF BREAKER's and loaf.cpp's decoder read them (each break from predictor 0, index 0,
// two codes a byte, the first in the low nibble). The encoder looks LOOK samples ahead: each sample's code is the one
// of the sixteen whose error, with the next LOOK samples coded greedily after it, is the least. Any IMA decoder plays
// the result; it is about 1.3 dB cleaner than the greedy encoder at 44.1 kHz.
//
//   tools/ima_encode IN_PCM16_BANK OUT_IMA_BANK
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LOOK = 2, SLOT = 168 };
static const int STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767};
static const int ADJ[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

static inline void decode_one(int code, int* pred, int* index) {
    int s = STEP[*index], d = s >> 3;
    if (code & 4) d += s;
    if (code & 2) d += s >> 1;
    if (code & 1) d += s >> 2;
    int p = *pred + ((code & 8) ? -d : d);
    *pred = p > 32767 ? 32767 : p < -32768 ? -32768 : p;
    int i = *index + ADJ[code & 7];
    *index = i < 0 ? 0 : i > 88 ? 88 : i;
}

static inline int greedy(int x, int pred, int index) {
    int d = x - pred, s = STEP[index], c = 0;
    if (d < 0) {
        c = 8;
        d = -d;
    }
    if (d >= s) { c |= 4; d -= s; }
    if (d >= s >> 1) { c |= 2; d -= s >> 1; }
    if (d >= s >> 2) c |= 1;
    return c;
}

static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static uint32_t crc32(const uint8_t* p, size_t n) {
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return ~c;
}

int main(int argc, char** argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: ima_encode IN_PCM16_BANK OUT_IMA_BANK\n");
        return 2;
    }
    FILE* f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* in = malloc(size);
    if (fread(in, 1, size, f) != (size_t)size) return 1;
    fclose(f);
    if (rd32(in) != 0x31424843u) { fprintf(stderr, "not a bank\n"); return 1; }
    uint32_t n = in[6] | in[7] << 8;
    size_t table = 16 + (size_t)SLOT * n, cap = table + (size_t)size;
    uint8_t* out = calloc(1, cap);
    memcpy(out, in, table);
    size_t at = table;
    double all_s = 0, all_e = 0, worst = 1e9;
    for (uint32_t i = 0; i < n; ++i) {
        uint8_t* s = out + 16 + (size_t)SLOT * i;
        uint32_t len = rd32(s + 20), off = rd32(s + 24);
        if (!((s[34] | s[35] << 8) & 1u)) { fprintf(stderr, "slot %u is not 16-bit PCM\n", i); return 1; }
        const int16_t* x = (const int16_t*)(in + off);
        at = (at + 3) & ~(size_t)3;
        uint8_t* code = out + at;
        int pred = 0, index = 0;
        double es = 0, ee = 0;
        for (uint32_t k = 0; k < len; ++k) {
            int best = greedy(x[k], pred, index);
            double be = 1e300;
            for (int c = 0; c < 16; ++c) {               // each code, then LOOK more coded greedily
                int p = pred, ix = index;
                decode_one(c, &p, &ix);
                double e = (double)(x[k] - p) * (x[k] - p);
                for (uint32_t j = 1; j <= (uint32_t)LOOK && k + j < len; ++j) {
                    decode_one(greedy(x[k + j], p, ix), &p, &ix);
                    e += (double)(x[k + j] - p) * (x[k + j] - p);
                }
                if (e < be) {
                    be = e;
                    best = c;
                }
            }
            decode_one(best, &pred, &index);
            code[k >> 1] |= (uint8_t)(best << (4 * (k & 1)));
            es += (double)x[k] * x[k];
            ee += (double)(x[k] - pred) * (x[k] - pred);
        }
        uint32_t bytes = (len + 1) / 2;
        wr32(s + 24, (uint32_t)at);
        wr32(s + 28, bytes);
        s[34] = s[35] = 0;                               // rsv: IMA ADPCM
        at += bytes;
        double snr = 10 * log10(es / (ee > 0 ? ee : 1));
        if (snr < worst) worst = snr;
        all_s += es;
        all_e += ee;
        char name[13] = {0};
        memcpy(name, s, 12);
        printf("%-12s %6u samples at %u Hz  %6u bytes  SNR %.1f dB\n", name, len, rd32(s + 16), bytes, snr);
    }
    wr32(out + 8, (uint32_t)(at - 16));
    wr32(out + 12, crc32(out + 16, at - 16));
    f = fopen(argv[2], "wb");
    fwrite(out, 1, at, f);
    fclose(f);
    printf("%u breaks, %zu bytes; SNR %.1f dB in all, %.1f the least\n", n, at, 10 * log10(all_s / all_e), worst);
    return 0;
}
