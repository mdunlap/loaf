/* SPDX-License-Identifier: MPL-2.0 */
/* LOAF BREAKER's eleven built-in kicks, rendered by its own DSP (app/dsp/kick.c, the KICK EQ of brk_fx.c) as a fresh
 * FM-1 plays them: kick_preset() and the app's part of each preset (app.c KT_X: its SYNTH, its LAB and its KICK EQ),
 * every other kick section off as on a new unit. One hit each at 44.1 kHz, its tail trimmed below -66 dB and held to
 * 1.5 s, as 16-bit WAVs and one bank for loaf kicks.pack: IMA ADPCM (ima_encode.c's look-ahead coder), as
 *   "KCK1", the count, then a slot each (name[12], samples, offset from the bank's start), then the codes.
 *
 *   cc -std=c99 -O2 -I$LOAF/app/dsp tools/render_kicks.c $LOAF/app/dsp/{kick,brk_fx,brk_math,...}.c -lm
 *   render_kicks OUT_DIR */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "brk.h"
#include "brk_fx.h"
#include "kick.h"

/* app.c's KT_X (LOAF BREAKER 0.9.47 on): on, SYNTH (KS_*), TAIL MODE, NOTE, CURVE, TAIL FILTER, its time, TAIL + DRIVE,
 * KICK EQ LOW MID HIGH */
typedef struct {
    uint8_t on;
    int8_t syn[KS_N];
    uint8_t mode, note, curve, filt, ftime, drive;
    float eq[3];
} kt_x_t;
#define KT_DB(d) (0.5f + (d) / 24.0f)
static const kt_x_t KT_X[KICK_PRESETS] = {
    {1, {10, 0, -50, 0, 0, 0, 0, 0}, 1, 0, 0, 0, 0, 0, {0.5f, 0.5f, 0.5f}},       /* 909 */
    {1, {0, 0, -30, 0, 25, 10, 0, 0}, 1, 0, 0, 0, 0, 0, {0.5f, 0.5f, 0.5f}},      /* TECHNO */
    {1, {15, 0, 0, 0, 0, 0, 30, 0}, 1, 0, 0, 20, 60, 0, {0.5f, 0.5f, 0.5f}},      /* EARLY HC */
    {0, {0}, 0, 0, 0, 0, 0, 0, {0.5f, 0.5f, 0.5f}},                               /* ROTTERDAM */
    {1, {0}, 1, 0, 0, 35, 60, 0, {0.5f, 0.5f, 0.5f}},                             /* INDUSTRIAL */
    {0, {0}, 0, 0, 0, 0, 0, 0, {0.5f, 0.5f, 0.5f}},                               /* DISTORTO */
    {1, {20, 12, -50, 0, 0, 0, 0, 0}, 1, 0, 0, 0, 0, 100, {KT_DB(5.0f), 0.5f, 0.5f}},   /* TERROR */
    {1, {20, 12, -50, 0, 0, 0, 0, 0}, 0, 0, 0, 0, 0, 100, {KT_DB(5.0f), 0.5f, 0.5f}},   /* SPINE */
    {1, {10, 0, -40, 0, 0, 0, 0, 0}, 1, 0, 0, 20, 60, 40, {0.5f, 0.5f, 0.5f}},    /* 909 DRIVE */
    {1, {0}, 1, 0, 0, 15, 60, 70, {0.5f, 0.5f, 0.5f}},                            /* GABBER */
    {1, {15, 10, -40, 0, 0, 0, 0, 0}, 1, 8, 0, 15, 60, 85, {0.5f, 0.5f, 0.5f}},   /* MILLENNIUM */
    {1, {0, 0, 0, 0, 20, 0, 0, 0}, 1, 0, 0, 45, 55, 0, {0.5f, 0.5f, 0.5f}},       /* DOOMCORE */
};

enum { MOST = 2 * BRK_SR, KEEP = 3 * BRK_SR / 2, BLOCK = 64, LOOK = 2 };
static const int STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767};
static const int ADJ[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
static void decode_one(int code, int* pred, int* index) {
    int st = STEP[*index], d = st >> 3;
    if (code & 4) d += st;
    if (code & 2) d += st >> 1;
    if (code & 1) d += st >> 2;
    int p = *pred + ((code & 8) ? -d : d);
    *pred = p > 32767 ? 32767 : p < -32768 ? -32768 : p;
    int i = *index + ADJ[code & 7];
    *index = i < 0 ? 0 : i > 88 ? 88 : i;
}
static int greedy(int x, int pred, int index) {
    int d = x - pred, st = STEP[index], c = 0;
    if (d < 0) c = 8, d = -d;
    if (d >= st) c |= 4, d -= st;
    if (d >= st >> 1) c |= 2, d -= st >> 1;
    if (d >= st >> 2) c |= 1;
    return c;
}
static double encode(const int16_t* x, uint32_t len, uint8_t* code) {   /* the SNR, dB */
    int pred = 0, index = 0;
    double es = 0, ee = 0;
    memset(code, 0, (len + 1) / 2);
    for (uint32_t k = 0; k < len; ++k) {
        int best = greedy(x[k], pred, index);
        double be = 1e300;
        for (int c = 0; c < 16; ++c) {
            int p = pred, ix = index;
            decode_one(c, &p, &ix);
            double e = (double)(x[k] - p) * (x[k] - p);
            for (uint32_t j = 1; j <= (uint32_t)LOOK && k + j < len; ++j) {
                decode_one(greedy(x[k + j], p, ix), &p, &ix);
                e += (double)(x[k + j] - p) * (x[k + j] - p);
            }
            if (e < be) be = e, best = c;
        }
        decode_one(best, &pred, &index);
        code[k >> 1] |= (uint8_t)(best << (4 * (k & 1)));
        es += (double)x[k] * x[k];
        ee += (double)(x[k] - pred) * (x[k] - pred);
    }
    return 10.0 * log10(es / (ee > 0 ? ee : 1));
}
static uint8_t codes[KICK_PRESETS_ON][KEEP / 2 + 4];
static uint32_t lens[KICK_PRESETS_ON];
static char names[KICK_PRESETS_ON][12];
static float buf[MOST];
static int16_t pcm[MOST];
static int16_t rumble[4096];

static void wav(const char* path, const int16_t* s, uint32_t n) {
    FILE* f = fopen(path, "wb");
    uint32_t data = n * 2, riff = 36 + data, sr = BRK_SR, br = BRK_SR * 2, fmt = 16;
    uint16_t pcmf = 1, ch = 1, al = 2, bits = 16;
    fwrite("RIFF", 1, 4, f), fwrite(&riff, 4, 1, f), fwrite("WAVEfmt ", 1, 8, f), fwrite(&fmt, 4, 1, f);
    fwrite(&pcmf, 2, 1, f), fwrite(&ch, 2, 1, f), fwrite(&sr, 4, 1, f), fwrite(&br, 4, 1, f), fwrite(&al, 2, 1, f);
    fwrite(&bits, 2, 1, f), fwrite("data", 1, 4, f), fwrite(&data, 4, 1, f), fwrite(s, 2, n, f);
    fclose(f);
}

int main(int argc, char** argv) {
    const char* out = argc > 1 ? argv[1] : ".";
    char path[512];
    brk_fx_init();
    for (uint32_t o = 0; o < KICK_PRESETS_ON; o++) {
        uint32_t p = KICK_PRESET_ORD[o];
        const kt_x_t* x = &KT_X[p];
        kick_t k;
        kick_lab_t lab;
        kick_x2_t x2;
        kick_px_t px;
        kick_wr_t wr;
        kick_ps_t ps;
        int8_t syn[KS_N];
        float eq[8];
        memset(&lab, 0, sizeof lab), memset(&x2, 0, sizeof x2), memset(&px, 0, sizeof px);
        memset(&wr, 0, sizeof wr), memset(&ps, 0, sizeof ps), memset(syn, 0, sizeof syn);
        kick_init();
        kick_rumble_buf(rumble, 4096u);
        kick_defaults(&k);               /* (its volume, 0.8) */
        kick_preset(&k, p);
        for (uint32_t i = 0; i < 8u; i++) eq[i] = 0.5f;
        if (x->on) {
            for (uint32_t j = 0; j < KS_N; j++) syn[j] = x->syn[j];
            lab.mode = x->mode, lab.note = x->note, lab.curve = x->curve, lab.filt = x->filt, lab.ftime = x->ftime;
            lab.drive = x->drive;
            for (uint32_t j = 0; j < 3u; j++) eq[j] = x->eq[j];
        }
        kick_set(&k);
        kick_set_synth(syn);
        kick_set_clean_sub(0.0f);
        kick_set_lab(&lab);
        kick_set_x2(&x2);
        kick_set_px(&px);
        kick_set_wr(&wr);
        kick_set_ps(&ps);
        kick_set_stack(0, 0, 0);
        kick_set_solo(0);
        kick_set_bass(0.0f, 0.0f, 0.5f, 0.5f);
        brk_fx_set_kick_eq(eq);
        brk_fx_set_kick_eq_q(0, 0);
        memset(buf, 0, sizeof buf);
        for (uint32_t i = 0; i < MOST; i += BLOCK) {
            uint16_t at = 0;
            kick_set_beat((float)BRK_SR * 60.0f / 170.0f);
            kick_render(buf + i, BLOCK, &at, i == 0 ? 1u : 0u);
            brk_fx_kick_eq(buf + i, BLOCK);
        }
        uint32_t n = MOST, peak = 0;
        for (uint32_t i = 0; i < MOST; i++) {
            float v = buf[i] * 32767.0f;
            v = v > 32767.0f ? 32767.0f : v < -32768.0f ? -32768.0f : v;
            pcm[i] = (int16_t)lrintf(v);
            if ((uint32_t)abs(pcm[i]) > peak) peak = (uint32_t)abs(pcm[i]);
        }
        while (n > BRK_SR / 20u && abs(pcm[n - 1]) < 16) n--;   /* (the tail below -66 dB off, 50 ms at least) */
        if (n > KEEP) n = KEEP;                                 /* (1.5 s at most) */
        uint32_t fade = n < 441u ? n : 441u;                    /* (and 10 ms faded out at its end) */
        for (uint32_t i = 0; i < fade; i++) pcm[n - fade + i] = (int16_t)(pcm[n - fade + i] * (int32_t)(fade - i) / (int32_t)fade);
        snprintf(path, sizeof path, "%s/kick_%02u.wav", out, o);
        wav(path, pcm, n);
        strncpy(names[o], KICK_PRESET_NAME[p], 11);
        lens[o] = n;
        double snr = encode(pcm, n, codes[o]);
        printf("%-11s %6u samples (%4u ms), peak %5u, %6u bytes, SNR %.1f dB\n", KICK_PRESET_NAME[p], n, n * 1000u / BRK_SR,
               peak, (n + 1) / 2, snr);
    }
    snprintf(path, sizeof path, "%s/kicks_ima.bin", out);
    FILE* bank = fopen(path, "wb");
    uint32_t count = KICK_PRESETS_ON, magic = 0x314B434Bu, at = 8u + 20u * count, total = 0;   /* "KCK1" */
    fwrite(&magic, 4, 1, bank);
    fwrite(&count, 4, 1, bank);
    for (uint32_t o = 0; o < count; o++) {
        fwrite(names[o], 1, 12, bank);
        fwrite(&lens[o], 4, 1, bank);
        fwrite(&at, 4, 1, bank);
        at += ((lens[o] + 1) / 2 + 3) & ~3u;
    }
    for (uint32_t o = 0; o < count; o++) {
        uint32_t b = ((lens[o] + 1) / 2 + 3) & ~3u;
        fwrite(codes[o], 1, b, bank);
        total += b;
    }
    fclose(bank);
    printf("kicks_ima.bin: %u bytes\n", 8u + 20u * count + total);
    return 0;
}
