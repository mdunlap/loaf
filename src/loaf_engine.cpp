// SPDX-License-Identifier: MPL-2.0
// LOAF for the OP-1 field: the break engine (loaf_engine.h). Ported from LOAF BREAKER's app/dsp/brk.c (FLEXOR, on
// CHOPPAH by Laurens Profittlich, MPL-2.0) to integers: positions in Q12 samples, levels in Q22, times in Q4 frames,
// pitch in Q8 semitones. Nothing here divides by a runtime value with `/` or `%`, uses floating point, 64-bit
// arithmetic or a library call: the OP-1 field's packs link no runtime.
#include "loaf_engine.h"
#include "loaf_math.h"
#include "loaf_tables.h"

namespace lb {

enum : u32 { ONE = 1u << 22, ONE24 = 1u << 24 };
enum { STEPS_BAR = 16 };

// ---------------------------------------------------------------- arithmetic

u32 udiv(u32 n, u32 d) {
    if (d == 0) return 0xffffffffu;
    if (n < d) return 0;
    u32 q = 0, r = 0;
    for (int i = 31; i >= 0; --i) {
        u32 top = r >> 31;
        r = (r << 1) | ((n >> i) & 1u);
        if (top || r >= d) {
            r -= d;
            q |= 1u << i;
        }
    }
    return q;
}

static inline u32 umod(u32 n, u32 d) { return n - udiv(n, d) * d; }

u32 muldiv(u32 a, u32 b, u32 c) {
    if (c == 0) return 0xffffffffu;
    u32 al = a & 0xffffu, ah = a >> 16, bl = b & 0xffffu, bh = b >> 16;
    u32 ll = al * bl, lh = al * bh, hl = ah * bl, hh = ah * bh;
    u32 mid = (ll >> 16) + (lh & 0xffffu) + (hl & 0xffffu);
    u32 lo = (ll & 0xffffu) | (mid << 16);
    u32 hi = hh + (lh >> 16) + (hl >> 16) + (mid >> 16);
    if (hi >= c) return 0xffffffffu;
    u32 r = hi, q = 0;
    for (int i = 31; i >= 0; --i) {
        u32 top = r >> 31;
        r = (r << 1) | ((lo >> i) & 1u);
        if (top || r >= c) {
            r -= c;
            q |= 1u << i;
        }
    }
    return q;
}

static u32 hash(u32 a) {                  // CHAOS's dice: the same seed and step, the same numbers
    a ^= a >> 16;
    a *= 0x7FEB352Du;
    a ^= a >> 15;
    a *= 0x846CA68Bu;
    a ^= a >> 16;
    return a;
}

static inline u32 below(u32 h, u32 n) { return n ? umod(h, n) : 0u; }   // h % n

static u32 rand32(Engine& e) {
    u32 x = e.rng ? e.rng : 0x2545F491u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    e.rng = x;
    return x;
}

static inline i32 sat_add(i32 a, i32 b) {
    u32 s = (u32)a + (u32)b;
    if ((i32)(~((u32)a ^ (u32)b) & ((u32)a ^ s)) < 0) return a < 0 ? (i32)0x80000000u : 0x7fffffff;
    return (i32)s;
}

// 2^(s/12) in Q14 for s in Q8 semitones, held to -36 .. +24
static u32 pitch_ratio(i32 s) {
    if (s < -(36 << 8)) s = -(36 << 8);
    if (s > (24 << 8)) s = 24 << 8;
    i32 n = s >> 8, f = s & 255;
    u32 a = PITCH_Q14[n + 36];
    u32 b = n + 37 <= 60 ? PITCH_Q14[n + 37] : a;
    return a + (((b - a) * (u32)f) >> 8);
}

// a x r, r in Q14 (up to 4.0), without overflow for a under 2^32
static inline u32 mul_q14(u32 a, u32 r) { return (((a >> 16) * r) << 2) + (((a & 0xffffu) * r) >> 14); }

static inline u32 fade_in_step(u32 gain) { u32 s = ((gain >> 6) * 1489u) >> 10; return s ? s : 1u; }   // 44 frames
static inline u32 fade_out_step(u32 amp) { u32 s = ((amp >> 6) * 745u) >> 10; return s ? s : 1u; }      // 88 frames

// ---------------------------------------------------------------- the pads' settings

void padset_defaults(i32* ps) {           // LOAF BREAKER's
    for (u32 i = 0; i < (u32)PS_N; ++i) ps[i] = 0;
    ps[PS_ROLL_DIV0] = 1;                 // 1/8, 1/16, 3/8
    ps[PS_ROLL_DIV1] = 2;
    ps[PS_ROLL_DIV2] = 8;
    ps[PS_REV_SPEED] = 100;
    ps[PS_HALF_SPEED] = 50;
    ps[PS_STOP] = 2;                      // a beat down
    ps[PS_SPIN] = 2;                      // a 16th back up
    ps[PS_GATE_DIV] = 1;
    ps[PS_GATE_LEN] = 50;
    ps[PS_RND_AMOUNT] = 100;
    ps[PS_FLT_TARGET] = -46;              // -0.92
    ps[PS_FLT_RESO] = 35;
    ps[PS_FLT_SPEED] = 50;
    ps[PS_RESO] = 39;                     // (the filter's damping as it was)
}

void copy_params(Params* to, const Params* from) {
    to->pattern = from->pattern;
    to->chaos = from->chaos;
    to->rolls = from->rolls;
    to->seed = from->seed;
    to->pitch = from->pitch;
    to->gate = from->gate;
    to->filter = from->filter;
    to->level = from->level;
    to->half = from->half;
    for (u32 i = 0; i < (u32)PS_N; ++i) to->ps[i] = from->ps[i];
    for (u32 i = 0; i < (u32)KEYS; ++i) to->keys[i] = from->keys[i];
    to->shred = from->shred;
    to->shred_fire = from->shred_fire;
    to->kick_pcm = from->kick_pcm;
    to->kick_len = from->kick_len;
    to->kick_pattern = from->kick_pattern;
    to->kick_level = from->kick_level;
    to->kick_duck = from->kick_duck;
    to->kick_hits = from->kick_hits;
    copy_prog(&to->my, &from->my);
    to->my_seq = from->my_seq;
    to->my_take = from->my_take;
}

void copy_prog(Prog* to, const Prog* from) {
    u32 on = 0;
    for (u32 l = 0; l < 4u; ++l) {
        to->bits[l][0] = from->bits[l][0];
        to->bits[l][1] = from->bits[l][1];
        to->len[l] = from->len[l];
        to->rate[l] = from->rate[l];
        on |= from->bits[l][0] | from->bits[l][1];
    }
    for (u32 s = 0; s < 64u; ++s) {
        to->fx[s] = from->fx[s];
        on |= from->fx[s];
    }
    to->fxlen = from->fxlen;
    to->vary = from->vary;
    to->gaps = from->gaps;
    to->pick = from->pick;
    to->on = on ? 1 : 0;
}

static i32 clampi(i32 v, i32 lo, i32 hi) { return v < lo ? lo : v > hi ? hi : v; }

// ---------------------------------------------------------------- the patterns

const char* pattern_name(u32 p) {
    static const char* const MY_NAME[MY_N] = {"MY 1", "MY 2", "MY 3", "MY 4", "MY 5", "MY 6", "MY 7", "MY 8",
                                              "MY 9", "MY 10", "MY 11", "MY 12", "MY 13", "MY 14", "MY 15", "MY 16"};
    if (p == PAT_BREAK || p >= (u32)PATTERNS) return "BREAK";
    if (p >= (u32)PAT_MY) return MY_NAME[p - PAT_MY];
    if (p < (u32)PAT_NEW) return PL_PRE[p - PAT_PRE].name;
    if (p < (u32)PAT_SCH) return PL_NEW[p - PAT_NEW].name;
    return SCH_NAME[p - PAT_SCH];
}

static u32 bc_sch(u32 sc, u32 pos) {      // scheme sc's 16th at pos, round
    const unsigned short* l = BC_SCH[sc];
    u32 tot = 0;
    for (u32 i = 0; i < 4u; ++i) tot += BC_SEG[l[i]];
    pos = umod(pos, tot);
    u32 i = 0;
    while (pos >= BC_SEG[l[i]]) {
        pos -= BC_SEG[l[i]];
        ++i;
    }
    return BC_SEG[l[i] + 1u + pos];
}

static void set_bit(Prog& g, u32 lane, u32 s) { g.bits[lane][s >> 5] |= 1u << (s & 31u); }

void pattern_prog(Prog& g, u32 pat) {
    for (u32 l = 0; l < 4u; ++l) {
        g.bits[l][0] = g.bits[l][1] = 0;
        g.len[l] = 32;
        g.rate[l] = 0;
    }
    for (u32 s = 0; s < 64u; ++s) g.fx[s] = 0;
    g.fxlen = 32;
    g.vary = 0;
    g.gaps = 0;
    g.pick = 1;                           // FOLLOW: LOAF BREAKER's start
    g.on = 0;
    if (pat == PAT_BREAK || pat >= (u32)PAT_MY) return;
    if (pat < (u32)PAT_NEW) {
        const PlPre& q = PL_PRE[pat - PAT_PRE];
        for (u32 l = 0; l < 3u; ++l) {
            u32 b2 = q.m[l][1] ? q.m[l][1] : q.m[l][0];   // (0: bar 1 again)
            g.bits[l][0] = (u32)q.m[l][0] | (b2 << 16);
            g.rate[l] = q.rate[l];
        }
        g.vary = (u8)(q.vary > 20u ? 100u : q.vary * 5u);
        g.gaps = q.gaps;
    } else if (pat < (u32)PAT_SCH) {
        const PlNew& q = PL_NEW[pat - PAT_NEW];
        for (u32 l = 0; l < 3u; ++l) g.bits[l][0] = (u32)q.m[l][0] | ((u32)q.m[l][1] << 16);   // (0: an empty bar)
        g.vary = (u8)(q.vary > 20u ? 100u : q.vary * 5u);
        for (u32 r = 0; r < 3u; ++r) {
            u32 every = q.fx[r][2] ? q.fx[r][2] : 1u;
            for (u32 s = q.fx[r][0]; s && s <= q.fx[r][1] && s <= 32u; s += every) g.fx[s - 1u] = q.fx[r][3];
        }
    } else {
        u32 sc = pat - PAT_SCH;
        for (u32 l = 0; l < 4u; ++l) g.len[l] = 64;
        g.fxlen = 64;
        for (u32 s = 0; s < 64u; ++s) {
            u32 t = bc_sch(sc, s), k = t & 7u, f = t & 0xF8u;
            if (k >= 1u && k <= 3u) set_bit(g, k - 1u, s);
            else if (k == 4u) {               // G, the ghost: a SNARE step cut short
                set_bit(g, 1u, s);
                f = f ? f : 15u << 3;
            } else if (k == 5u) set_bit(g, 3u, s);
            else if (k >= 6u) f |= k;         // REST, STOP
            g.fx[s] = (u8)f;
        }
    }
    u32 on = 0;
    for (u32 l = 0; l < 4u; ++l) on |= g.bits[l][0] | g.bits[l][1];
    for (u32 s = 0; s < 64u; ++s) on |= g.fx[s];
    g.on = on ? 1 : 0;
}

static void build_prog(Engine& e, u32 pat) {   // the pattern into e.prog: a MY one as the page sent it
    if (pat >= (u32)PAT_MY && pat < (u32)PATTERNS) {
        copy_prog(&e.prog, &e.p.my);
        e.my_seq_built = e.p.my_seq;
    } else pattern_prog(e.prog, pat);
}

static const u8 PL_DIV[8] = {1, 2, 4, 1, 1, 1, 2, 2};   // 1/16 1/8 1/4, 1/16 x2 x3 x4, 1/8 x2 x3
static const u8 PL_RAT[8] = {1, 1, 1, 2, 3, 4, 2, 3};

// BRK SEQ's 16th at pattern step pos as a token (kind bits 0-2: 1 K 2 S 3 H 4 G 5 the loop's own 6 silence 7 tape
// stop, 0 hold; code bits 3-6, reverse bit 7); *rat a lane's ratchet. 0: nothing here (GAPS BREAK)
static int pl_tok(const Prog& g, u32 pos, u32* t, u32* rat) {
    static const u8 ORD[4] = {1, 0, 2, 3}, KIND[4] = {1, 2, 3, 5};
    u32 k = 0, vary = g.vary, fx = g.fx[umod(pos, g.fxlen ? g.fxlen : 16u)];
    *rat = 1;
    for (u32 i = 0; i < 4u && !k; ++i) {
        u32 l = ORD[i], rate = g.rate[l] & 7u, div = PL_DIV[rate], n = g.len[l] ? g.len[l] : 16u;
        if (pos & (div - 1u)) continue;
        u32 s = umod(div == 1u ? pos : div == 2u ? pos >> 1 : pos >> 2, n);
        if (!((g.bits[l][s >> 5] >> (s & 31u)) & 1u)) continue;
        k = KIND[l];
        *rat = PL_RAT[rate];
        if (vary && l == 2u && *rat == 1u && below(hash(pos * 7u + 3u), 100u) < ((vary * 86u) >> 8)) *rat = 2;
    }
    if (!k && vary) {
        u32 r = below(hash(pos * 0x9E3779B9u + 11u), 100u);
        if ((pos & 15u) == 15u && r < (vary >> 1)) k = 1;                       // a kick before the bar
        else if ((pos & 1u) && r * 5u < vary * 2u) {                         // a snare ghost, cut short
            k = 4;
            fx = fx ? fx : 15u << 3;
        }
    }
    if ((fx & 7u) >= 6u) k = fx & 7u;
    else if (!k && (fx & 0xF8u)) k = 5;
    if (!k && (g.gaps & 1u)) return 0;
    *t = k | (k ? fx & 0xF8u : 0u);
    return 1;
}

// ---------------------------------------------------------------- roles (LOAF BREAKER's Slice Map, CHOPPAH's
// MATHCORE's mc_auto_roles), heard from the first 60 ms of each slice in four bands

static u32 role_of(const Break* b, i32 s) {   // the slice's one role (kick first), or 4: none
    u32 r = s >= 0 && (u32)s < b->nslices ? b->roles[s] : 0u;
    for (u32 k = 0; k < 4u; ++k)
        if ((r >> k) & 1u) return k;
    return 4;
}

static i32 bc_role(const Break* b, u32 k) {   // K S H G: the slice of that role
    u32 n = b->nslices, r = k == 1u ? ROLE_KICK : k == 3u ? ROLE_HAT : ROLE_SNARE;
    i32 f = -1, l = -1;
    for (u32 i = 0; i < n; ++i)
        if ((b->roles[i] >> r) & 1u) {
            if (f < 0) f = (i32)i;
            l = (i32)i;
        }
    if (k == 4u && l == f) return bc_role(b, 3u);   // no second snare: a hat for the ghost
    f = k == 4u ? l : f;
    return f >= 0 ? f : (i32)below(k == 1u ? 0u : k == 3u ? 3u : 2u, n ? n : 1u);
}

static i32 bc_pick(const Break* b, u32 k, u32 st, u32 n) {   // FOLLOW: the role's last at or before the break's place
    u8 idx[MAX_SLICES];
    u32 c = 0, ns = b->nslices, r = k == 1u ? ROLE_KICK : k == 3u ? ROLE_HAT : ROLE_SNARE;
    if (k < 1u || k > 4u) return bc_role(b, k);
    for (u32 i = 0; i < ns; ++i)
        if ((b->roles[i] >> r) & 1u) idx[c++] = (u8)i;
    if (c < 2u) return bc_role(b, k);
    u32 own = n ? udiv(umod(st, n) * ns, n) : 0u;
    for (u32 i = c; i-- > 0u;)
        if (idx[i] <= own) return idx[i];
    return idx[c - 1u];
}

static i32 ch_swap(const Break* b, i32 s, u32 role, u32 h) {   // another slice of the role
    u32 n = 0;
    for (u32 i = 0; i < b->nslices; ++i)
        if ((i32)i != s && ((b->roles[i] >> role) & 1u)) ++n;
    if (!n) return s;
    u32 pick = below(h, n);
    for (u32 i = 0; i < b->nslices; ++i)
        if ((i32)i != s && ((b->roles[i] >> role) & 1u) && !pick--) return (i32)i;
    return s;
}

// one-pole coefficients 1 - exp(-2 pi f / rate), Q15, for 120, 250, 4000 and 7000 Hz, at 22,050, 32,000, 44,100 and
// 48,000 Hz (worked out beside the README); another rate takes the nearest
static const u16 ROLE_A[4][4] = {
    {1102, 2253, 22286, 28310},     // 22,050
    {763, 1570, 17828, 24478},      // 32,000
    {555, 1147, 14235, 20681},      // 44,100
    {511, 1055, 13357, 19661},      // 48,000
};

void auto_roles(Break* b) {
    u32 lo[MAX_SLICES], mid[MAX_SLICES], hr[MAX_SLICES], en[MAX_SLICES];
    u32 mxl = 0, mxm = 0, mxh = 0, mxe = 0;
    i32 best[3] = {0, 0, 0}, bs[3] = {-(1 << 30), -(1 << 30), -(1 << 30)};
    for (u32 s = 0; s < (u32)MAX_SLICES; ++s) b->roles[s] = 0;
    if (!b->pcm || !b->nslices || !b->rate) return;
    u32 n = b->nslices < (u32)MAX_SLICES ? b->nslices : (u32)MAX_SLICES;
    u32 ri = b->rate < 27000u ? 0u : b->rate < 38000u ? 1u : b->rate < 46000u ? 2u : 3u;
    i32 a_l = ROLE_A[ri][0], a_m1 = ROLE_A[ri][1], a_m2 = ROLE_A[ri][2], a_h = ROLE_A[ri][3];
    u32 w = (b->rate * 3u) >> 6;          // ~ 3/50 of a second (47 ms here; LOAF BREAKER's 60)
    w = w + (w >> 2);                     // ~ 59 ms
    for (u32 s = 0; s < n; ++s) {
        u32 z = b->slice[s + 1];
        if (z > b->slice[s] + w) z = b->slice[s] + w;
        if (z > b->len) z = b->len;
        i32 l1 = 0, m1 = 0, m2 = 0, h1 = 0;
        u32 el = 0, em = 0, eh = 0, et = 0;
        for (u32 i = b->slice[s]; i < z; ++i) {
            i32 x = b->pcm[i];                                            // Q15
            l1 += ((x - l1) * a_l) >> 15;
            m1 += ((x - m1) * a_m1) >> 15;
            m2 += ((x - m2) * a_m2) >> 15;
            h1 += ((x - h1) * a_h) >> 15;
            i32 m = (m2 - m1) >> 6, h = (x - h1) >> 6, xl = l1 >> 6, xx = x >> 6;   // Q9: squares under 2^18
            el += (u32)(xl * xl) >> 4;
            em += (u32)(m * m) >> 4;
            eh += (u32)(h * h) >> 4;
            et += (u32)(xx * xx) >> 4;
        }
        lo[s] = el;
        mid[s] = em;
        en[s] = et;
        hr[s] = et ? muldiv(eh, 1024u, et) : 0u;                          // Q10
        if (et > mxe) mxe = et;
    }
    u32 floor = muldiv(mxe, 15u, 1000u);  // the slices with a hit in them: 1.5 % of the loudest
    for (u32 s = 0; s < n; ++s) {
        if (en[s] < floor) continue;
        if (lo[s] > mxl) mxl = lo[s];
        if (mid[s] > mxm) mxm = mid[s];
        if (hr[s] > mxh) mxh = hr[s];
    }
    if (!mxe || !mxl || !mxm || !mxh) return;
    for (u32 s = 0; s < n; ++s) {
        if (en[s] < floor) continue;
        i32 nk = (i32)muldiv(lo[s], 1000u, mxl), ns = (i32)muldiv(mid[s], 1000u, mxm), nh = (i32)muldiv(hr[s], 1000u, mxh);
        i32 sc[3];
        sc[0] = nk - (ns >> 1);
        sc[1] = ns - ((7 * nk * 205) >> 11);                      // 0.7 x nk (205 / 2048 = 1 / 10)
        sc[2] = nh - ((6 * (nk > ns ? nk : ns) * 205) >> 11);
        for (u32 r = 0; r < 3u; ++r)
            if (sc[r] > bs[r]) {
                bs[r] = sc[r];
                best[r] = (i32)s;
            }
        u8 ro = 0;
        if (nk >= 450 && nk * 10 >= 8 * ns) ro |= 1u << ROLE_KICK;
        if (ns >= 500 && ns > nk) ro |= 1u << ROLE_SNARE;
        if (!ro && nh >= 600 && nk < 300 && ns < 500) ro |= 1u << ROLE_HAT;
        if (!ro && en[s] >= muldiv(mxe, 8u, 100u)) ro |= 1u << ROLE_PERC;   // a ghost, a tom, a rim
        b->roles[s] = ro;
    }
    for (u32 r = 0; r < 3u; ++r)          // each of the three at least once
        if (bs[r] > -(1 << 30)) {
            u32 any = 0;
            for (u32 s = 0; s < n; ++s) any |= (b->roles[s] >> r) & 1u;
            if (!any) b->roles[best[r]] |= (u8)(1u << r);
        }
}

// ---------------------------------------------------------------- ADPCM

static const i8 IMA_ADJ[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
static const i16 IMA_STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767};

void adpcm_decode(const u8* src, i16* dst, u32 n) {
    i32 pred = 0, index = 0;
    adpcm_decode_part(src, dst, 0, n, &pred, &index);
}

void adpcm_decode_part(const u8* src, i16* dst, u32 from, u32 to, i32* pred_io, i32* index_io) {
    i32 pred = *pred_io, index = *index_io;
    for (u32 i = from; i < to; ++i) {
        u32 code = (i & 1u) ? (u32)(src[i >> 1] >> 4) : (u32)(src[i >> 1] & 15u);
        i32 step = IMA_STEP[index], diff = step >> 3;
        if (code & 4u) diff += step;
        if (code & 2u) diff += step >> 1;
        if (code & 1u) diff += step >> 2;
        pred += (code & 8u) ? -diff : diff;
        pred = pred > 32767 ? 32767 : pred < -32768 ? -32768 : pred;
        index += IMA_ADJ[code];
        index = index < 0 ? 0 : index > 88 ? 88 : index;
        dst[i] = (i16)pred;
    }
    *pred_io = pred;
    *index_io = index;
}

// ---------------------------------------------------------------- the kick's render

static const u16 KICK_TONE_Q15[21] = {921, 1149, 1432, 1783, 2217, 2752, 3409, 4212, 5186, 6359, 7757, 9405, 11315,
                                      13489, 15904, 18505, 21204, 23876, 26369, 28529, 30237};   // 200 Hz .. 18 kHz
static const u16 KICK_LEN_SMP[KICK_LENS] = {0, 3528, 5292, 7938, 11025, 15435, 22050, 30870, 44100};   // 80 .. 1000 ms

static inline i32 adpcm_next(const u8* src, u32 k, i32* pred, i32* index) {   // sample k of a stream, decoded in order
    u32 code = (k & 1u) ? (u32)(src[k >> 1] >> 4) : (u32)(src[k >> 1] & 15u);
    i32 step = IMA_STEP[*index], diff = step >> 3;
    if (code & 4u) diff += step;
    if (code & 2u) diff += step >> 1;
    if (code & 1u) diff += step >> 2;
    i32 p = *pred + ((code & 8u) ? -diff : diff);
    *pred = p > 32767 ? 32767 : p < -32768 ? -32768 : p;
    i32 ix = *index + IMA_ADJ[code];
    *index = ix < 0 ? 0 : ix > 88 ? 88 : ix;
    return *pred;
}

void kick_job_begin(KickJob& j, const u8* codes, u32 src_len, i32 tune, u32 drive, u32 tone, u32 length, u32 room) {
    tune = clampi(tune, -12, 12);
    j.codes = codes;
    j.src_len = src_len;
    j.ratio_q16 = PITCH_Q14[tune + (i32)PITCH_Q14_LO] << 2;           // the source's samples an output's
    j.gain_q8 = 256u + (drive > 100u ? 100u : drive) * 38u;            // DRIVE 100: x 16
    j.tone_q15 = tone >= 100u ? 32767u : KICK_TONE_Q15[tone / 5u];     // (a constant divisor)
    u32 n = muldiv(src_len > 1u ? src_len - 1u : 0u, 65536u, j.ratio_q16);   // the outputs the source makes
    if (length && length < (u32)KICK_LENS) {
        u32 l = KICK_LEN_SMP[length] + 441u;                           // its length and the fade after (no division)
        if (l < n) n = l;
    }
    if (n > room) n = room;
    j.out_len = n;
    j.fade_from = n > 441u ? n - 441u : 0u;
    j.fade_step = 74u;                                                 // 32767 / 441
    j.at = 0;
    j.pos_q16 = 0;
    j.dk = 0;
    j.pred = 0;
    j.index = 0;
    j.prev = 0;
    j.cur = src_len ? adpcm_next(codes, 0, &j.pred, &j.index) : 0;
    j.lp = 0;
    j.gfade = 32767u;
    j.done = n == 0;
}

u32 kick_job_run(KickJob& j, i16* __restrict dst, u32 most) {
    u32 at = j.at, end = at + most < j.out_len ? at + most : j.out_len;
    u32 pos = j.pos_q16, dk = j.dk, gf = j.gfade;
    i32 pred = j.pred, index = j.index, prev = j.prev, cur = j.cur, lp = j.lp;
    const u32 gain = j.gain_q8, tq = j.tone_q15;
    for (; at < end; ++at) {
        u32 i = pos >> 16;
        while (dk < i + 1u && dk + 1u < j.src_len) {   // the source decoded up to sample i + 1
            prev = cur;
            cur = adpcm_next(j.codes, ++dk, &pred, &index);
        }
        i32 a = dk == i + 1u ? prev : cur, b = cur;
        i32 y = a + (((b - a) * (i32)((pos & 65535u) >> 1)) >> 15);
        if (gain > 256u) {                                // DRIVE: louder into 1.5u - 0.5u^3, flat past 1
            i32 u = (y * (i32)gain) >> 8;
            if (u > 32767) u = 32767;
            if (u < -32767) u = -32767;
            i32 u3 = (((u * u) >> 15) * u) >> 15;
            y = (3 * u - u3) >> 1;
        }
        if (tq < 32767u) {                                // TONE: a one-pole low-pass
            lp += ((y - lp) * (i32)tq) >> 15;
            y = lp;
        }
        if (at >= j.fade_from) {                          // the end faded out
            y = (y * (i32)gf) >> 15;
            gf = gf > j.fade_step ? gf - j.fade_step : 0u;
        }
        dst[at] = (i16)(y > 32767 ? 32767 : y < -32768 ? -32768 : y);
        pos += j.ratio_q16;
    }
    j.at = at;
    j.pos_q16 = pos;
    j.dk = dk;
    j.gfade = gf;
    j.pred = pred;
    j.index = index;
    j.prev = prev;
    j.cur = cur;
    j.lp = lp;
    j.done = at >= j.out_len;
    return j.done;
}

// ---------------------------------------------------------------- voices

static void voice_end(Voice* v) {
    v->amp_to = 0;
    v->amp_step = fade_out_step(v->amp);
}

#ifdef LOAF_TRACE
void (*trace)(u32 frame, i32 slice, int rev, i32 at, u32 step) = 0;
#endif

// a voice of the pair starts slice s; the other fades out. at: where (Q12), -1 the slice's start (or end, backwards)
static void voice_start(Engine& e, i32 s, int rev, i32 at, u32 gain) {
    const Break* b = e.b;
#ifdef LOAF_TRACE
    if (trace) trace(e.frames, s, rev, at, (u32)e.step);
#endif
    Voice* o = &e.v[e.cur];
    if (o->active) voice_end(o);
    e.cur ^= 1;
    Voice* n = &e.v[e.cur];
    n->b = b;
    n->slice = s;
    n->lo = (i32)(b->slice[s] << 12);
    // playing, a slice runs on into the next until the next trigger; stopped (free play) it stops at its end
    n->hi = (i32)((e.running ? b->len : b->slice[s + 1]) << 12);
    n->dir = rev ? -1 : 1;
    if (rev) {
        n->hi = (i32)(b->slice[s + 1] << 12);
        n->pos = at >= 0 ? at : n->hi - 4096;
    } else {
        n->pos = at >= 0 ? at : n->lo;
    }
    n->amp = 0;
    n->amp_to = gain;
    n->amp_step = fade_in_step(gain);
    n->loop = 0;
    n->wrap = (u8)(e.running && !rev);
    n->gate_left = -1;
    n->frac = 0;
    n->envf = 0;
    n->active = 1;
}

static void freeze_voice(Engine& e, Voice* c) {   // (part of) the slice c plays, looping
    const Break* b = c->b;
    if (c->slice < 0) return;
    u32 fl = (u32)clampi(e.p.ps[PS_FRZ_LEN], 0, 3);       // LENGTH: the slice, a half, a quarter, an eighth of it
    c->lo = (i32)(b->slice[c->slice] << 12);
    c->hi = c->lo + (i32)(((b->slice[c->slice + 1] - b->slice[c->slice]) >> fl) << 12);
    if (c->hi - c->lo < (32 << 12)) c->hi = c->lo + (32 << 12);
    c->loop = 1;
    c->wrap = 0;
    c->gate_left = -1;
    e.frz_set = 1;
}

static void trigger(Engine& e, i32 s, int rev) {
    const Break* b = e.b;
    if (!b || s < 0 || (u32)s >= b->nslices) return;
    voice_start(e, s, rev, -1, ONE);
    if (e.p.gate < 100u) {                // the gate: this much of the slice, then a short fade
        u32 w = b->slice[s + 1] - b->slice[s];
        e.v[e.cur].gate_left = (i32)(((w * e.p.gate * 41u) >> 12) << 12);
    }
    if (((e.pads_now >> PAD_FRZ) & 1u) && !e.frz_set) freeze_voice(e, &e.v[e.cur]);
}

// ---------------------------------------------------------------- the white keys

// a key's LENGTH in slices (Q8): 1/8 1/4 1/2 1 2 4 8 16, then 1.5 3 0.75 (LOAF BREAKER's BRK_KEY_SLICES)
static const u32 KEY_SL_Q8[KEY_LENS] = {32, 64, 128, 256, 512, 1024, 2048, 4096, 384, 768, 192};
// DECAY 1..15: each repeat to -40 dB in 25 .. 1970 ms, as a factor every 64 frames at 44.1 kHz (Q16)
static const u16 KEY_ENV_Q16[KEY_DECAYS] = {0, 50162, 53888, 56789, 59011, 60693, 61954, 62894, 63592, 64107, 64487,
                                            64766, 64972, 65122, 65233, 65314};

// ---------------------------------------------------------------- SHRED's moves (LOAF BREAKER's BC_MOVE, bc_at)

// SNARE RUSH, DRILL BURST, REVERSE, TAPE STOP, SLICE LOOP, 7/8 BAR, PITCH DIVE, GATE CHOP: a length, then its tokens
static const u8 BC_MOVE[72] = {
    0x04, 0x5A, 0x00, 0x00, 0x00, 0x08, 0x4B, 0x00, 0x4A, 0x00, 0x4B, 0x00, 0x52, 0x00, 0x04, 0x82,
    0x00, 0x00, 0x00, 0x08, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x41, 0x00, 0x00,
    0x00, 0x52, 0x00, 0x00, 0x00, 0x10, 0x01, 0x00, 0x02, 0x00, 0x01, 0x02, 0x00, 0x01, 0x00, 0x02,
    0x00, 0x01, 0x02, 0x00, 0x42, 0x02, 0x08, 0x62, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08,
    0x7D, 0x7D, 0x7D, 0x7D, 0x7D, 0x7D, 0x7D, 0x7D,
};
static const u8 BC_MOFF[MOVES] = {0, 5, 14, 19, 28, 37, 54, 63};

// the move's token at pattern 16th pos (1), or none (0); decide: this is the step being played (a move may start)
static int bc_at(Engine& e, u32 pos, int decide, u32* t) {
    u32 sh = e.p.shred, mv = sh & 255u, ev = (sh >> 8) & 255u, lc = (sh >> 16) & 3u, wh = shred_where(sh);
    u32 b16 = pos & 15u, bar = pos >> 4;
    if (!mv || mv > (u32)MOVES) return 0;
    if (ev >= (u32)MV_EVERY_OFF) ev = 0;
    const u8* m = &BC_MOVE[BC_MOFF[mv - 1u]];
    u32 len = m[0] ? m[0] : 1u, L = lc ? 4u << (lc - 1u) : len, at = wh == 0u ? 16u - L : 0u;
    if (decide && pos < e.bc_from && e.bc_from != 0xffffffffu) e.bc_from = 0xffffffffu;   // (the pattern from its start)
    if (decide && (wh == 2u ? !(b16 & 3u) : b16 == at)) {   // a place it may start: fired, or EVERY's
        int go = e.p.shred_fire != e.bc_seen;
        e.bc_seen = e.p.shred_fire;
        if (b16 == at) {
            u32 eb = wh ? bar : bar + 1u;  // (BAR END: the bar before EVERY's; the others its first)
            if (ev >= 1u && ev <= 5u) go |= !(eb & ((1u << (ev - 1u)) - 1u));
            else if (ev == 6u) go |= !(rand32(e) & 3u);
        }
        if (go) e.bc_from = pos;
    }
    if (e.bc_from != 0xffffffffu && pos >= e.bc_from && pos - e.bc_from < L) {
        u32 r = pos - e.bc_from + (len - below(L, len)) ;   // (round the move: it ends on its own end)
        *t = m[1u + below(r, len)];
        return 1;
    }
    return 0;
}

static void key_refresh(Engine& e, i32 s) {   // key s's settings as they are now: its length in 16ths
    const Break* b = e.b;
    u32 w = s >= 0 && s < (i32)KEYS ? e.p.keys[s] : 0u;
    e.key_steps_q8 = muldiv(b->bars * STEPS_BAR, KEY_SL_Q8[ks_len(w)], b->nslices ? b->nslices : 16u);
    if (!e.key_steps_q8) e.key_steps_q8 = 1;
    e.key_mode = ks_mode(w);
    e.key_envf = KEY_ENV_Q16[ks_decay(w)];
}

static void key_begin(Engine& e, i32 s) {   // a repeat of key s's loop: its window from the slice's start
    const Break* b = e.b;
    if (s < 0 || (u32)s >= b->nslices) return;
    key_refresh(e, s);
    u32 loop = b->bars * STEPS_BAR;
    u32 sixteenth_q12 = udiv(b->len << 8, loop) << 4;                    // a 16th in the break's samples, Q12
    e.key_lo = (i32)(b->slice[s] << 12);
    e.key_w = (i32)((e.key_steps_q8 * (sixteenth_q12 >> 8)));            // steps x a 16th (16 slices: under 2^31)
    if (e.key_w < (32 << 12)) e.key_w = 32 << 12;
    int rev = e.key_mode == KEY_REVERSE || (e.key_mode == KEY_PINGPONG && (e.key_n & 1u));
    rev ^= (int)((e.pads_now >> PAD_REV) & 1u);
    i32 hi = e.key_lo + e.key_w > (i32)(b->len << 12) ? (i32)(b->len << 12) : e.key_lo + e.key_w;
    voice_start(e, s, rev, rev ? hi - 4096 : e.key_lo, ONE);
    Voice* n = &e.v[e.cur];
    n->lo = e.key_lo;
    n->envf = e.key_envf;
    if (rev) {                            // backwards: round the window until the next repeat
        n->hi = hi;
        n->loop = (u8)(e.key_mode != KEY_ONESHOT);
        n->wrap = 0;
    } else if (e.key_mode == KEY_ONESHOT) {   // once through the window, then quiet
        n->hi = hi;
        n->wrap = 0;
    } else {                              // forwards it runs on until the next repeat
        n->hi = (i32)(b->len << 12);
        n->wrap = 1;
    }
    e.key_pitch = ks_pitch(s >= 0 && s < (i32)KEYS ? e.p.keys[s] : 0u);
}

static void key_let_go(Engine& e) {      // playing: the key's sound runs on into the loop; stopped: it ends with its window
    Voice* c = &e.v[e.cur];
    const Break* b = c->b ? c->b : e.b;
    e.key_slice = -1;
    if (!c->active) return;
    c->loop = 0;
    if (c->dir > 0) {
        i32 end = e.key_lo + e.key_w > (i32)(b->len << 12) ? (i32)(b->len << 12) : e.key_lo + e.key_w;
        c->hi = e.running ? (i32)(b->len << 12) : end;
        c->wrap = (u8)e.running;
    }
}

static void key_snapped(Engine& e) {
    i32 s = e.key_pending;
    e.key_pending = -1;
    e.key_n = 0;
    key_begin(e, s);
    e.key_left = (i32)((e.key_steps_q8 * (u32)(e.sl_q4 >> (e.p.half ? 3 : 4))) >> 4) + 16;   // Q4 frames: steps x a 16th
    if ((e.held >> s) & 1u) e.key_slice = s;
    else key_let_go(e);                   // a tap: one hit
}

// ---------------------------------------------------------------- the pads

// a roll's repeat in 16ths (Q8): 1/4 1/8 1/16 1/32 1/64 1/8T 1/16T 1/32T 3/8 3/16 3/32 (LOAF BREAKER's ROLL_STEPS)
static const u32 ROLL_Q8[ROLL_DIVS] = {1024, 512, 256, 128, 64, 341, 171, 85, 1536, 768, 384};
static inline u32 roll_q8(const Engine& e, i32 pad) {
    i32 d = e.p.ps[PS_ROLL_DIV0 + (pad < 0 ? 0 : pad > 2 ? 2 : pad)];
    return ROLL_Q8[d < 0 || d >= ROLL_DIVS ? 1 : d];
}

static void roll_begin(Engine& e) {      // the roll repeats the slice sounding, from its start
    const Voice* c = &e.v[e.cur];
    e.roll_arm = 0;
    if (!c->active || c->slice < 0) return;
    const Break* b = c->b;
    e.roll_slice = c->slice;
    e.roll_pos = c->dir > 0 ? (i32)(b->slice[c->slice] << 12) : (i32)((b->slice[c->slice + 1] << 12) - 4096);
    e.roll_left = e.roll_len + 16;       // (counted down in this frame too)
    e.roll_n = 0;
    e.roll_gain = ONE;
}

static void roll_catch(Engine& e) {      // a roll asked on a step with no hit of its own: from what sounds there
    const Voice* c = &e.v[e.cur];
    const Break* b = e.b;
    e.roll_arm = 0;
    if (c->active && c->slice >= 0 && c->b == b) {
        e.roll_slice = c->slice;
        e.roll_pos = c->pos;
    } else {
        u32 steps = b->bars * STEPS_BAR, p = e.step < 0 ? 0u : (u32)e.step;
        u32 f = udiv(p * b->nslices, steps);
        if (f >= b->nslices) return;
        u32 rem = p * b->nslices - f * steps;
        e.roll_slice = (i32)f;
        e.roll_pos = (i32)((b->slice[f] + muldiv(rem, b->slice[f + 1] - b->slice[f], steps)) << 12);
        voice_start(e, e.roll_slice, (e.pads_now >> PAD_REV) & 1u, e.roll_pos, ONE);
    }
    e.roll_left = e.roll_len + 16;       // (counted down in this frame too)
    e.roll_n = 0;
    e.roll_gain = ONE;
}

static void look_keep(Engine& e) {      // a step begun: where it plays from, kept for the rolls
    const Voice* c = &e.v[e.cur];
    u32 at = (e.look_at + 1u) & 7u;
    e.look_at = at;
    e.look_b[at] = c->active && c->slice >= 0 && c->dir > 0 ? c->b : 0;
    e.look_slice[at] = c->slice;
    e.look_pos[at] = c->pos;
}

static void look_forget(Engine& e) {
    for (u32 i = 0; i < 8u; ++i) e.look_b[i] = 0;
}

static void roll_back(Engine& e) {      // a roll of 1/16 or longer: from that long ago, at once (the first repeat now)
    u32 q8 = roll_q8(e, e.roll_pad);
    if (e.roll_slice < 0 || q8 < 256u || (q8 & 255u) || ((e.pads_now >> PAD_REV) & 1u)) return;
    u32 n = q8 >> 8;                     // 1, 2, 3, 4 or 6 steps back: the step n before this one
    u32 at = (e.look_at + 9u - n) & 7u;
    if (e.look_b[at] != e.b || !e.b) return;
    e.roll_slice = e.look_slice[at];
    e.roll_pos = e.look_pos[at];
    voice_start(e, e.roll_slice, 0, e.roll_pos, ONE);
}

static int suppressed(const Engine& e) {   // pads that own the voice: the steps count on, quiet
    u32 rolls = (1u << PAD_R8) | (1u << PAD_R16) | (1u << PAD_R32);
    u32 fz = e.frz_set ? 1u << PAD_FRZ : 0u, ts = 1u << PAD_VNL;
    if (e.roll_arm) return (e.pads_now & (fz | ts)) != 0u;
    if (e.roll_tap && e.roll_slice >= 0) return 1;
    return (e.pads_now & (rolls | fz | ts)) != 0u;
}

static void pads_changed(Engine& e, u32 now) {
    u32 on = now & ~e.pads_now, off = e.pads_now & ~now;
    Voice* c = &e.v[e.cur];
    u32 rolls = now & 7u;
    e.pads_now = now;
    for (u32 k = 0; k < 3u; ++k)          // the roll pad pressed last sets the rate
        if ((on >> k) & 1u) e.roll_pad = (i32)k;
    if (e.roll_pad < 0 || !((rolls >> e.roll_pad) & 1u)) {
        e.roll_pad = -1;
        for (u32 k = 0; k < 3u; ++k)
            if ((rolls >> k) & 1u) e.roll_pad = (i32)k;
    }
    if (rolls) {
        e.roll_len = (i32)(((u32)e.sl_q4 * roll_q8(e, e.roll_pad)) >> 8);
        e.roll_tap = 0;
        if (e.roll_slice < 0 && !e.roll_arm) {
            if (e.running) e.roll_arm = 1;    // on the grid: from the next step
            else if (c->active) {             // free play: from the slice's start, now
                roll_begin(e);
                e.roll_left = 0;
            }
        }
    } else if (e.roll_arm && e.running) {
        e.roll_tap = 1;                       // let go before its step came: the roll for that one step
    } else {
        e.roll_slice = -1;
        e.roll_arm = 0;
        e.roll_tap = 0;
    }
    if (((on >> PAD_REV) & 1u) && c->active && c->slice >= 0) {   // reverse flips the voice playing now
        c->dir = -1;
        c->lo = (i32)(c->b->slice[c->slice] << 12);
    }
    if (((off >> PAD_REV) & 1u) && c->active) {
        c->dir = 1;
        c->hi = (i32)(c->b->len << 12);
        c->wrap = (u8)e.running;
    }
    if (((on >> PAD_FRZ) & 1u) && c->active && c->slice >= 0) freeze_voice(e, c);
    if ((off >> PAD_FRZ) & 1u) {
        e.v[0].loop = e.v[1].loop = 0;
        e.frz_set = 0;
    }
    if ((on >> PAD_VNL) & 1u) {               // the vinyl slows what plays down to nothing
        e.sr_slice = -1;
        e.rat_count = 0;
        if (c->active) {
            c->gate_left = -1;
            if (c->amp_to == 0) {
                c->amp_to = ONE;
                c->amp_step = fade_in_step(ONE);
            }
            c->hi = (i32)(c->b->len << 12);
            if (c->dir > 0) c->wrap = 1;
            else {
                c->lo = 0;
                c->loop = 1;
            }
        }
    }
}

// ---------------------------------------------------------------- CHAOS on one hit (LOAF BREAKER's ch_apply: AMOUNT,
// ROLLS, SEED)

static void ch_apply(Engine& e, u32 st, i32* s, int* rev, u32* ratch, i32* dp) {
    const Break* b = e.b;
    u32 amt = e.p.chaos, rolls = e.p.rolls, seed = e.p.seed;
    if (!(amt || rolls)) return;
    u32 h = hash(seed * 0x9E3779B9u + st * 0x85EBCA6Bu + 0x1234567u);
    u32 r = role_of(b, *s);
    if (r < 4u && (h & 0xFFFFu) * 125u < amt * 65536u) {   // up to 80 % of the hits
        *s = ch_swap(b, *s, r, h >> 16);
        r = role_of(b, *s);
    }
    h = hash(h);
    if (amt > 50u && (h & 0xFFu) * 100u < (amt - 50u) * 230u) *rev ^= 1;   // from 50: up to 45 % backwards
    if (*ratch <= 1u && rolls) {
        u32 d = h >> 24, big = rolls > 50u && ((h >> 8) & 0xFFu) * 100u < (rolls - 50u) * 300u;
        if ((r == ROLE_SNARE || r == ROLE_PERC) && d * 100u < rolls * 115u) *ratch = big ? ((h >> 16) & 1u ? 6u : 4u) : 3u;
        else if (r == ROLE_HAT && d * 100u < rolls * 77u) *ratch = big ? 4u : 2u;
        if (big && *ratch > 3u) *dp = (h >> 17) & 1u ? 256 : -256;   // the big rolls climb or fall
    }
}

// ---------------------------------------------------------------- a step

static void follow_table(Engine& e) {   // the slice the loop itself plays at each step, or -1
    const Break* b = e.b;
    i8* f = e.follow;
    u32 steps = b->bars * STEPS_BAR;
    i32 prev = -1;
    for (u32 p = 0; p < steps && p < (u32)MAX_LOOP; ++p) {
        i32 s = (i32)udiv(p * b->nslices, steps);
        f[p] = (i8)(s != prev ? s : -1);
        prev = s;
    }
}

static void break_changed(Engine& e) {
    const Break* b = e.b;
    u32 loop = b->bars * STEPS_BAR;
    e.key_steps_q8 = udiv(loop << 8, b->nslices ? b->nslices : 16u);
    e.inc_base = 0;
    follow_table(e);
}

static void on_step_in(Engine& e) {
    const Break* b = e.b;
    if (e.pending) {                      // a break waiting: in at a bar line
        u32 nx = (u32)(e.step + 1);
        if ((nx & 15u) == 0u || e.step < 0) {
            e.b = e.pending;
            e.pending = 0;
            b = e.b;
            break_changed(e);
        }
    }
    if (e.pattern_pending != 0xffffffffu && (((u32)(e.step + 1) & 15u) == 0u || e.step < 0)) {
        build_prog(e, e.pattern_pending);   // the pattern asked for, from its first step at this bar
        e.p_pattern_built = e.pattern_pending;
        e.pattern_pending = 0xffffffffu;
        e.pat_org = e.steps_total;
    }
    u32 n = b->bars * STEPS_BAR;
    i32 s = e.step + 1;
    while (s >= (i32)n) s -= (i32)n;
    e.step = s;
    if (e.step == 0) ++e.bar;
    e.rat_count = 0;
    e.step_pitch = 0;
    i32 sr_keep = e.sr_slice;
    e.sr_slice = -1;
    if (e.p.ps[PS_GATE_DIV] != 0 || !(e.step & 1)) e.gate_pos = 0;   // (1/8: every other step)
    if (e.key_pending >= 0) {             // the snap: a key pressed while playing begins on this 16th
        key_snapped(e);
        if (e.roll_arm) roll_begin(e);
        return;
    }
    if (suppressed(e)) return;
    u32 have = 0, qon = 0, qrev = 0, qcut = 0, qroll = 0, qcode = 0, ratch = 1;
    i32 qslice = -1, qpitch = 0;
    e.bc_mv = 0;
    u32 pp = (e.steps_total - e.pat_org) >> (e.p.half ? 1 : 0), t = 0, rat = 1;
    int mv = (e.p.shred & 255u) ? bc_at(e, pp, 1, &t) : 0;   // a SHRED move first (it wins over the pattern for its bar)
    if (mv || e.prog.on) {                // BRK SEQ: its lanes over the break, its FX row's tokens
        e.bc_mv = (u32)mv;
        if (mv || pl_tok(e.prog, pp, &t, &rat)) {
            u32 k = t & 7u, c = (t >> 3) & 15u;
            have = 1;
            qon = k != 0u;
            qslice = k >= 1u && k <= 4u ? (mv ? bc_role(b, k) : bc_pick(b, k, (u32)e.step, n)) : -1;   // (a move: the role's first)
            qpitch = c == 13u ? -12 : c == 14u ? 12 : 0;
            qrev = (t & 0x80u) != 0u;
            qcut = c == 15u;
            qroll = c <= 9u ? c : c == 11u ? 6u : c <= 12u ? 8u : 0u;   // BRK_SROLL_*: 11 rush in 16ths, 10 and 12 in 32nds
            qcode = c;
            ratch = rat;
            if (k && k != 7u) {
                e.bc_tape = ONE24;
                e.bc_tdec = 0;
            }
            if (k == 6u) {                // REST: the voice out
                voice_end(&e.v[e.cur]);
                return;
            }
            if (k == 7u) {                // STOP: a tape stop down to nothing by the next hit
                u32 q = 1, u, rr;
                if (mv) while (q < 16u && bc_at(e, pp + q, 0, &u) && !(u & 7u)) ++q;   // (a move's: within the move)
                else while (q < 16u && (!pl_tok(e.prog, pp + q, &u, &rr) || !(u & 7u))) ++q;
                e.bc_tdec = udiv(ONE24, q * (u32)(e.sl_q4 >> 4) << (e.p.half ? 1 : 0));
            }
        } else {
            e.bc_tape = ONE24;
            e.bc_tdec = 0;
        }
    } else {
        e.bc_tape = ONE24;
        e.bc_tdec = 0;
    }
    if (e.key_slice >= 0) {               // a key looping owns the voice: the steps count on, quiet
        if (e.roll_arm) roll_begin(e);
        return;
    }
    int rev = (e.pads_now >> PAD_REV) & 1u;
    i32 sl = -1, dp = 0;
    int cut = 0;
    u32 rnd = (e.pads_now >> PAD_RND) & 1u;
    if (rnd && e.p.ps[PS_RND_AMOUNT] < 100) rnd = below(rand32(e) >> 8, 100u) < (u32)e.p.ps[PS_RND_AMOUNT];   // AMOUNT: its chance
    if (rnd) {                            // a random slice
        sl = (i32)below(rand32(e) >> 8, b->nslices);
        if (e.p.ps[PS_RND_PITCH] > 0) {   // and its pitch
            i32 pr = clampi(e.p.ps[PS_RND_PITCH], 0, 12);
            e.step_pitch = ((i32)below(rand32(e) >> 8, (u32)(2 * pr + 1)) - pr) * 256;
        }
    } else {
        if (have && !qon) {               // a hold: the slice before, and its roll, ring on
            e.sr_slice = sr_keep;
            return;
        }
        i32 f = e.follow[e.step];
        if (have && qslice >= 0) sl = qslice;
        else if (f >= 0) sl = f;
        else return;
        if (qrev) rev ^= 1;
        e.step_pitch = qpitch * 256;
        cut = (int)qcut;
        ch_apply(e, (u32)e.step, &sl, &rev, &ratch, &dp);
        if (ratch > 1u) {                 // the step's ratchet: the rest of its hits inside the step
            e.rat_count = ratch - 1u;
            e.rat_len = (i32)udiv((u32)e.sl_q4 << (e.p.half ? 1 : 0), ratch);
            e.rat_left = e.rat_len;
            e.rat_slice = sl;
            e.rat_rev = rev;
            e.rat_pitch = e.step_pitch + dp;
            e.rat_dp = dp;
        }
    }
    i32 keep = e.step_pitch;
    e.key_pitch = 0;                      // the loop's own sound now, not a key's
    if (e.p.kick_pattern == (u32)KP_BREAK && sl >= 0 && (u32)sl < b->nslices && (b->roles[sl] & 1u))
        e.kick_trig = e.frame_i;          // (BREAK: a kick with each of the break's own)
    trigger(e, sl, rev);
    e.step_pitch = keep;
    if (cut && sl >= 0) e.v[e.cur].gate_left = (i32)(((b->slice[sl + 1] - b->slice[sl]) << 12) >> 2);
    if (have && qroll && qroll < 10u && sl >= 0 && !rnd) {   // the step's ROLL
        static const u16 SR16_Q8[10] = {0, 1024, 768, 512, 384, 341, 256, 171, 128, 64};
        u32 bsl = (u32)e.sl_q4 << (e.p.half ? 1 : 0);
        e.sr_len = (i32)((bsl * SR16_Q8[qroll]) >> 8);
        e.sr_min = (i32)(bsl >> 2);
        e.sr_dp = qcode == 10u ? 256 : qcode == 11u ? 179 : qcode == 12u ? -384 : 0;   // rise, rush, dive
        e.sr_acc = qcode == 11u ? 205u : 256u;
        e.sr_left = e.sr_len;
        e.sr_slice = sl;
        e.sr_rev = rev;
        e.sr_pitch = keep;
    }
    if (e.roll_arm) roll_begin(e);
}

static void on_step(Engine& e) {
    if (e.roll_tap && e.roll_slice >= 0) {   // a tap's step: over, the steps back
        e.roll_slice = -1;
        e.roll_tap = 0;
    }
    u32 armed = e.roll_arm;
    on_step_in(e);
    if (e.roll_arm) roll_catch(e);
    if (armed && !e.roll_arm) roll_back(e);
    look_keep(e);
}

// ---------------------------------------------------------------- the calls

void init(Engine& e) {
    u8* raw = (u8*)&e;
    for (u32 i = 0; i < (u32)sizeof(Engine); ++i) raw[i] = 0;
    e.step = -1;
    e.cur = 0;
    e.key_slice = e.key_pending = -1;
    e.roll_pad = e.roll_slice = -1;
    e.sr_slice = -1;
    e.tape = ONE24;
    e.bc_tape = ONE24;
    e.gate_amp = 32767;
    e.kill_amp = 32767;
    e.pattern_pending = 0xffffffffu;
    e.fpos = 0;
    e.f_q = 20000;
    e.f_seen_pos = 0x7fffffff;
    padset_defaults(e.p.ps);
    e.rev_q14 = 16384;
    e.half_q14 = 8192;
    e.roll_gain = ONE;
    e.bc_from = 0xffffffffu;
    e.bc_seen = 0;
    e.bc_mv = 0;
    e.key_n = 0;
    e.key_pitch = 0;
    e.key_mode = 0;
    e.key_envf = 0;
    e.kick_pos = 0xffffffffu;
    e.kick_trig = 0xffffffffu;
    e.duck_q15 = 32767;
    e.bass1 = e.bass2 = 0;
    e.kick_hits_seen = 0;
    e.frame_i = 0;
    e.pitch_cache_q8 = 0x7fffffff;
    e.rng = 0x9E3779B9u;
    e.p.gate = 100;
    e.p.level = 80;
    e.level_q15 = 80u * 328u;
    e.p_pattern_built = 0xffffffffu;
}

void set_params(Engine& e, const Params& p) {
    copy_params(&e.p, &p);
    if (e.p.gate < 5u) e.p.gate = 5;
    if (e.p.gate > 100u) e.p.gate = 100;
    if (e.p.chaos > 100u) e.p.chaos = 100;
    if (e.p.rolls > 100u) e.p.rolls = 100;
    if (e.p.level > 100u) e.p.level = 100;
    u32 l = e.p.level * 328u;
    e.level_q15 = l > 32767u ? 32767u : l;
    if (e.p.half > 1u) e.p.half = 1;
    e.rev_q14 = muldiv((u32)clampi(e.p.ps[PS_REV_SPEED], 50, 200), 16384u, 100u);
    e.half_q14 = muldiv((u32)clampi(e.p.ps[PS_HALF_SPEED], 25, 75), 16384u, 100u);
    u32 take = e.p.my_take != e.my_take_seen;
    e.my_take_seen = e.p.my_take;
    if (e.p.pattern != e.p_pattern_built) {
        if (take && e.p.pattern >= (u32)PAT_MY) {   // a MY copy of what plays: in now, the pattern's place kept
            build_prog(e, e.p.pattern);
            e.p_pattern_built = e.p.pattern;
            e.pattern_pending = 0xffffffffu;
        } else if (e.running && e.step >= 0) {   // playing: in at the next bar line (LOAF BREAKER: a pattern plays out its bar)
            e.pattern_pending = e.p.pattern;
        } else {
            build_prog(e, e.p.pattern);
            e.p_pattern_built = e.p.pattern;
            e.pattern_pending = 0xffffffffu;
            e.pat_org = e.steps_total;    // a new pattern from its first step
        }
    } else {
        e.pattern_pending = 0xffffffffu;
        if (e.p.pattern >= (u32)PAT_MY && e.p.my_seq != e.my_seq_built) build_prog(e, e.p.pattern);   // an edit: at once
    }
}

void set_break(Engine& e, const Break* b) {
    if (!b || !b->pcm || !b->len || !b->nslices) return;
    if (!e.b || !e.running) {
        e.b = b;
        e.pending = 0;
        break_changed(e);
        return;
    }
    e.pending = b == e.b ? 0 : b;
}

void run(Engine& e, int on) {
    if (on) {
        e.running = 1;
        e.step = -1;
        look_forget(e);
        e.phase = 0;
        e.first = 1;                      // the first frame begins step 0
        e.steps_total = 0;
        e.pat_org = 0;
        e.bar = 0;
        e.bc_tape = ONE24;
        e.bc_tdec = 0;
    } else {
        e.running = 0;
        e.step = -1;
        e.rat_count = 0;
        e.sr_slice = -1;
        e.roll_arm = 0;
        e.roll_tap = 0;
        e.bc_tape = ONE24;
        e.bc_tdec = 0;
        if (e.pending) {
            e.b = e.pending;
            e.pending = 0;
            break_changed(e);
        }
        if (e.pattern_pending != 0xffffffffu) {
            build_prog(e, e.pattern_pending);
            e.p_pattern_built = e.pattern_pending;
            e.pattern_pending = 0xffffffffu;
        }
        for (u32 i = 0; i < 2u; ++i) {    // what sounds ends at its slice's end
            Voice* v = &e.v[i];
            if (!v->active || v->slice < 0) continue;
            v->wrap = 0;
            v->loop = 0;
            if (v->dir > 0) v->hi = (i32)(v->b->slice[v->slice + 1] << 12);
            if (v->pos >= v->hi) voice_end(v);
        }
    }
}

void key(Engine& e, int s, int down) {
    const Break* b = e.b;
    if (!b || s < 0 || (u32)s >= b->nslices) return;
    if (down) {
        e.held |= 1u << s;
        if (e.running) {
            e.key_pending = s;            // at the next 16th
        } else {
            e.key_n = 0;
            key_begin(e, s);              // free play: at once, and held, round its window
            e.key_left = (i32)((e.key_steps_q8 * (u32)(e.sl_q4 >> (e.p.half ? 3 : 4))) >> 4) + 16;
            e.key_slice = s;
        }
        return;
    }
    e.held &= ~(1u << s);
    if (e.key_slice == s) {               // the last key let go: the loop (or quiet) again
        u32 still = e.held;
        if (still) {                      // another key still held takes over, from the next 16th
            i32 t = 0;
            while (!((still >> t) & 1u)) ++t;
            if (e.running) {
                e.key_pending = t;
                return;
            }
            e.key_slice = -1;
            key(e, t, 1);
            return;
        }
        key_let_go(e);
    }
}

void pads(Engine& e, u32 mask) {
    if (mask != e.pads_now) pads_changed(e, mask & ((1u << PADS) - 1u));
}

void kill(Engine& e, int on) { e.kill = on ? 1u : 0u; }

void silence(Engine& e) {
    for (u32 i = 0; i < 2u; ++i)
        if (e.v[i].active) voice_end(&e.v[i]);
    e.held = 0;
    e.key_slice = e.key_pending = -1;
    e.roll_slice = -1;
    e.roll_arm = e.roll_tap = 0;
    e.rat_count = 0;
    look_forget(e);
    e.sr_slice = -1;
    if (e.pads_now) pads_changed(e, 0);
    e.frz_set = 0;
    e.tape = ONE24;
    e.bc_tape = ONE24;
    e.bc_tdec = 0;
}

int sounding(const Engine& e) {
    return e.v[0].active || e.v[1].active || (e.p.kick_pcm && e.kick_pos < e.p.kick_len) || e.p.kick_hits != e.kick_hits_seen ||
           e.duck_q15 < 32767u;
}

void status(const Engine& e, Status* s) {
    const Voice* c = &e.v[e.cur];
    s->step = e.step;
    s->nsteps = e.b ? e.b->bars * STEPS_BAR : 0u;
    s->slice = c->active ? c->slice : -1;
    s->pos = c->active ? (u32)(c->pos >> 12) : 0u;
    s->pads = e.pads_now;
    s->running = e.running;
    s->key = e.key_slice;
    s->roll = e.roll_slice;
    s->tape = e.tape >> 16;
    s->brk = e.b;
    s->moving = e.bc_mv;
}

// the filter (LOAF BREAKER's DJ filter and its FILTER pad): its place glides each block, to BRK FLT's knob (~80 ms, as
// LOAF BREAKER's 0.07 a block) or, FLT held, to the pad's TARGET at its SPEED (0.01 + 0.3 x SPEED a block) with the
// pad's RESO; the place on BRK FLT's scale, -50 a low-pass at ~77 Hz, 0 none, 50 a high-pass at ~1.7 kHz
static void filter_block(Engine& e) {
    u32 thrown = (e.pads_now >> PAD_FLT) & 1u;
    i32 target = (thrown ? clampi(e.p.ps[PS_FLT_TARGET], -50, 50) : clampi(e.p.filter, -50, 50)) * 256;
    i32 c = thrown ? 655 + 197 * clampi(e.p.ps[PS_FLT_SPEED], 0, 100) : 4588;   // Q16 a block
    i32 d = target - e.fpos;
    if (d > -64 && d < 64) e.fpos = target;
    else e.fpos += (d * c) >> 16;
    i32 res = clampi(thrown ? e.p.ps[PS_FLT_RESO] : e.p.ps[PS_RESO], 0, 95);
    i32 q = 32768 - res * 328;            // 2 - 2 x resonance, Q14
    if (e.fpos == e.f_seen_pos && q == e.f_seen_q) return;   // (nothing moved: the coefficients as they are)
    e.f_seen_pos = e.fpos;
    e.f_seen_q = q;
    e.f_q = q;
    i32 idx;
    if (e.fpos <= -256) {
        e.f_mode = 1;
        idx = (63 << 8) - (i32)muldiv((u32)(-e.fpos - 256), 55u, 49u);
    } else if (e.fpos >= 256) {
        e.f_mode = 2;
        idx = (i32)muldiv((u32)(e.fpos - 256), 46u, 49u);
    } else {
        e.f_mode = 0;
        e.f_lp = e.f_bp = 0;
        return;
    }
    idx = clampi(idx, 0, 63 << 8);
    i32 i = idx >> 8, f = idx & 255;
    u32 a = SVF_F_Q14[i], b = i < 63 ? SVF_F_Q14[i + 1] : a;
    e.f_coef = a + (((b - a) * (u32)f) >> 8);
    // (Chamberlin's filter is stable while f < sqrt(q^2 + 4) - q, so q < (4 - f^2) / 2f: high and damped (RESO near 0
    // up at 7 kHz) it would run away; its damping held to 90 % of that)
    u32 fc = e.f_coef ? e.f_coef : 1u;
    u32 qmax = muldiv(udiv((1u << 30) - fc * fc, 2u * fc), 9u, 10u);   // Q28 / Q14: Q14
    if ((u32)e.f_q > qmax) e.f_q = (i32)qmax;
}

// a voice over n frames at a steady speed, its samples (Q29) written into acc (add 0) or added to it: voice_tick's
// arithmetic, frame for frame, with the voice's words in locals, so that nothing but the samples is read or written
// inside the loop (on the unit the memory, not the arithmetic, is what a frame costs)
template <int PER_FRAME>
static void voice_run_t(Voice* vp, u32 inc24, const u32* __restrict incs, i32* __restrict acc, u32 n, int add) {
    u32 k = 0;
    if (vp->active) {
        const i16* __restrict pcm = vp->b->pcm;
        const i32 len = (i32)vp->b->len;
        i32 pos = vp->pos, lo = vp->lo, hi = vp->hi, gl = vp->gate_left;
        const i32 dir = vp->dir;
        u32 frac = vp->frac, amp = vp->amp, amp_to = vp->amp_to, step = vp->amp_step;
        const u32 loop = vp->loop, wrap = vp->wrap;
        u32 incf = inc24 & 4095u;
        i32 inci = (i32)(inc24 >> 12);
        u32 active = 1;
        for (; k < n; ++k) {
            if (PER_FRAME) {
                incf = incs[k] & 4095u;
                inci = (i32)(incs[k] >> 12);
            }
            u32 fr = frac + incf;
            i32 inc = inci + (i32)(fr >> 12);
            frac = fr & 4095u;
            if (amp != amp_to) {
                if (amp < amp_to) {
                    u32 a = amp + step;
                    amp = a > amp_to ? amp_to : a;
                } else {
                    amp = amp - amp_to > step ? amp - step : amp_to;
                }
            }
            if (amp == 0 && amp_to == 0) {
                active = 0;
                break;
            }
            i32 i = pos >> 12;
            if (i < 0 || i >= len) {
                active = 0;
                break;
            }
            i32 a = pcm[i];
            i32 nx = i + 1 < len ? pcm[i + 1] : (wrap ? pcm[0] : a);
            i32 smp = a + (((nx - a) * (pos & 4095)) >> 12);
            i32 out = smp * (i32)(amp >> 8);
            if (add) acc[k] += out;
            else acc[k] = out;
            if (dir > 0) {
                pos += inc;
                if (pos >= hi) {
                    i32 w = hi - lo;
                    if (loop && w > inc) {
                        while (pos >= hi) pos -= w;
                    } else if (wrap) {
                        pos -= len << 12;
                        if (pos < 0 || pos >= hi) pos = 0;
                    } else {
                        pos = hi - 1;
                        amp_to = 0;
                        step = fade_out_step(amp);
                    }
                }
            } else {
                pos -= inc;
                if (pos < lo) {
                    i32 w = hi - lo;
                    if (loop && w > inc) {
                        while (pos < lo) pos += w;
                    } else {
                        pos = lo;
                        amp_to = 0;
                        step = fade_out_step(amp);
                    }
                }
            }
            if (gl >= 0) {
                gl -= inc;
                if (gl <= 0) {
                    gl = -1;
                    amp_to = 0;
                    step = fade_out_step(amp);
                }
            }
        }
        vp->pos = pos;
        vp->frac = frac;
        vp->amp = amp;
        vp->amp_to = amp_to;
        vp->amp_step = step;
        vp->gate_left = gl;
        if (!active) {
            vp->active = 0;
            if (!add) acc[k] = 0;                         // (the frame it ended in, and those after it, nothing)
            ++k;
        }
    }
    if (!add)
        for (; k < n; ++k) acc[k] = 0;
}

static void voice_run(Voice* vp, u32 inc24, i32* acc, u32 n, int add) { voice_run_t<0>(vp, inc24, 0, acc, n, add); }

static inline u32 speed_now(Engine& e) {                  // the speed of a frame: the tempo's, the pitch's, HALF
    i32 semis = e.p.pitch * 256 + e.step_pitch;
    if (e.roll_slice >= 0 && e.p.ps[PS_ROLL_PITCH])     // the roll's pitch, a step a repeat (held to 3 octaves)
        semis += clampi((i32)e.roll_n * e.p.ps[PS_ROLL_PITCH], -36, 36) * 256;
    if (((e.pads_now >> PAD_FRZ) & 1u) && e.p.ps[PS_FRZ_PITCH]) semis += e.p.ps[PS_FRZ_PITCH] * 256;
    semis += e.key_pitch * 256;           // a key's PITCH (until the loop's own sound is back)
    if (semis != e.pitch_cache_q8) {
        e.pitch_cache_q8 = semis;
        e.pitch_ratio = pitch_ratio(semis);
    }
    u32 inc = mul_q14(e.inc_base, e.pitch_ratio);         // Q24
    if ((e.pads_now >> PAD_HLF) & 1u) inc = e.half_q14 == 8192u ? inc >> 1 : mul_q14(inc, e.half_q14);
    if (((e.pads_now >> PAD_REV) & 1u) && e.rev_q14 != 16384u) inc = mul_q14(inc, e.rev_q14);
    return inc;
}

// one frame as it always was, events and all: acc gets its sample (Q15, gated, x 2^14 so that the pass after it
// takes it as it takes the others)
static inline u32 gate_open(i32 pos, i32 per, i32 open) {   // the gate pad: open for `open` of each `per` (Q4 frames)
    if (per < 16) return 1;
    while (pos >= per + 32) pos -= per;   // (a step's last frame or two, its rounding, stays closed)
    return pos < open;
}

static void slow_frame(Engine& e, i32* acc, u32 tape_dec, u32 tape_inc, i32 half_gate, i32 gate_per) {
    if (e.running) {
        u32 due = 0;
        if (e.first) {                    // run: step 0 now
            e.first = 0;
            e.phase = 0;
            due = 1;
        } else {
            e.phase += 65536u;
            if (e.phase >= e.sl_q16) {
                e.phase -= e.sl_q16;
                due = 1;
            }
        }
        if (due) {                        // HALF TIME: the break's step every other 16th of the tempo
            if (!e.p.half || !((e.steps_total - e.pat_org) & 1u)) on_step(e);
            else e.gate_pos = 0;
            // the kick's PATTERN, a bit a 16th of the bar: 4/4, 4/4 with a push before the bar, -, 2-STEP, HALF, 8THS, 16THS
            static const u16 KICK_BITS[KICK_PATTERNS] = {0, 0x1111, 0x9111, 0, 0x0401, 0x0101, 0x5555, 0xffff};
            if (e.p.kick_pattern < (u32)KICK_PATTERNS && ((KICK_BITS[e.p.kick_pattern] >> (e.steps_total & 15u)) & 1u))
                e.kick_trig = e.frame_i;
            ++e.steps_total;
        }
        if (e.sr_slice >= 0) {            // a step's ROLL: its slice again
            e.sr_left -= 16;
            if (e.sr_left <= 0) {
                i32 nl = (i32)(((u32)e.sr_len * e.sr_acc) >> 8);
                e.sr_len = nl > e.sr_min ? nl : e.sr_min;
                e.sr_left += e.sr_len;
                trigger(e, e.sr_slice, e.sr_rev);
                e.sr_pitch += e.sr_dp;
                e.step_pitch = e.sr_pitch;
            }
        }
        if (e.rat_count) {                // the step's ratchet hits
            e.rat_left -= 16;
            if (e.rat_left <= 0) {
                e.rat_left += e.rat_len;
                --e.rat_count;
                trigger(e, e.rat_slice, e.rat_rev);
                e.step_pitch = e.rat_pitch;
                e.rat_pitch += e.rat_dp;
            }
        }
    }
    if (e.key_slice >= 0 && (!e.running || !suppressed(e))) {   // the key's loop: its window again
        e.key_left -= 16;
        if (e.key_left <= 0) {
            key_refresh(e, e.key_slice);  // (the settings as they are now: a one shot turned back to a loop loops again)
            if (e.key_mode != KEY_ONESHOT) {
                ++e.key_n;
                key_begin(e, e.key_slice);
            }
            e.key_left += (i32)((e.key_steps_q8 * (u32)(e.sl_q4 >> (e.p.half ? 3 : 4))) >> 4);
        }
    }
    if (e.roll_slice >= 0) {              // the roll: the captured spot again
        e.roll_left -= 16;
        if (e.roll_left <= 0) {
            e.roll_left += e.roll_len > 16 ? e.roll_len : 16;
            ++e.roll_n;
            voice_start(e, e.roll_slice, (e.pads_now >> PAD_REV) & 1u, e.roll_pos, e.roll_gain ? e.roll_gain : ONE);
            if (e.p.ps[PS_ROLL_DECAY] > 0) {   // DECAY: each repeat quieter, never under 2 % (LOAF BREAKER's)
                u32 g = muldiv(e.roll_gain ? e.roll_gain : ONE, (u32)(100 - clampi(e.p.ps[PS_ROLL_DECAY], 0, 90)), 100u);
                e.roll_gain = g < ONE / 50u ? ONE / 50u : g;
            }
        }
    }
    if ((e.pads_now >> PAD_VNL) & 1u) {   // tape stop: a beat down to nothing, a 16th back up
        e.tape = e.tape > tape_dec ? e.tape - tape_dec : 0u;
    } else if (e.tape < ONE24) {
        e.tape = ONE24 - e.tape > tape_inc ? e.tape + tape_inc : ONE24;
    }
    if (e.bc_tdec) e.bc_tape = e.bc_tape > e.bc_tdec ? e.bc_tape - e.bc_tdec : 0u;
    u32 inc = speed_now(e);
    if (e.tape != ONE24) inc = mul_q14(inc, e.tape >> 10);
    if (e.bc_tape != ONE24) inc = mul_q14(inc, e.bc_tape >> 10);
    voice_run(&e.v[0], inc, acc, 1, 0);
    voice_run(&e.v[1], inc, acc, 1, 1);
    i32 x = acc[0] >> 14;                 // Q15
    // the gate pad: open for half of each 16th
    u32 g = 32767;
    e.gate_pos += 16;
    if (((e.pads_now >> PAD_GAT) & 1u) && e.running) g = gate_open(e.gate_pos, gate_per, half_gate) ? 32767u : 0u;
    if (e.gate_amp != g) {                // ~1 ms to open or close
        i32 d = (i32)g - (i32)e.gate_amp;
        e.gate_amp = d > -64 && d < 64 ? g : (u32)((i32)e.gate_amp + ((d * 655) >> 15));
    }
    if (e.gate_amp < 32760u) x = (x * (i32)e.gate_amp) >> 15;
    if (e.tape < 335544u) x = (x * (i32)((e.tape >> 9) * 50u)) >> 15;   // the last 2 % of the speed: down to nothing
    acc[0] = x * 16384;
}

// how many frames from here on hold no event and no frame-by-frame change (0: this one must go the slow way)
static u32 fast_frames(Engine& e, u32 most) {
    u32 m = most;
    if (e.running) {
        if (e.first || e.phase >= e.sl_q16) return 0;
        u32 d = ((e.sl_q16 - e.phase) + 65535u) >> 16;     // the frame the next 16th falls on, from this one (1: this)
        if (d - 1u < m) m = d - 1u;
        if (e.sr_slice >= 0) {
            if (e.sr_left <= 0) return 0;
            u32 t = (((u32)e.sr_left + 15u) >> 4) - 1u;
            if (t < m) m = t;
        }
        if (e.rat_count) {
            if (e.rat_left <= 0) return 0;
            u32 t = (((u32)e.rat_left + 15u) >> 4) - 1u;
            if (t < m) m = t;
        }
    }
    if (e.key_slice >= 0 && (!e.running || !suppressed(e))) {
        if (e.key_left <= 0) return 0;
        u32 t = (((u32)e.key_left + 15u) >> 4) - 1u;
        if (t < m) m = t;
    }
    if (e.roll_slice >= 0) {
        if (e.roll_left <= 0) return 0;
        u32 t = (((u32)e.roll_left + 15u) >> 4) - 1u;
        if (t < m) m = t;
    }
    return m;
}

enum { CHUNK = 64, SVF_MAX = (1 << 17) - 1 };
static u32 seg_inc[CHUNK], seg_tape[CHUNK];               // a segment's speeds and tape, a frame each (the audio thread's)

void render_mono(Engine& e, i32* out, u32 frames, u32 period) {
    if (frames > (u32)CHUNK) {                            // (the unit's blocks are 64 frames: longer ones in parts)
        for (u32 i = 0; i < frames; i += CHUNK) render_mono(e, out + i, frames - i < (u32)CHUNK ? frames - i : (u32)CHUNK, period);
        return;
    }
    ++e.renders;
    // the tempo: a 16th is 24 96ths, 6 x period in Q16 frames; held to 20 .. 400 BPM
    if (period < 18000000u) period = 18000000u;     // 400 BPM (120 BPM: 229.7 frames a 96th, 60.2 million)
    if (period > 360000000u) period = 360000000u;   // 20 BPM
    e.sl_q16 = period * 6u;
    e.sl_q4 = (i32)(e.sl_q16 >> 12);
    const Break* b = e.b;
    if (!b) {
        for (u32 j = 0; j < frames; ++j) out[j] = 0;
        return;
    }
    // the break's speed at the tempo, worked out again only when the tempo, the break or HALF TIME changed
    if (e.sl_q16 != e.inc_sl || b != e.inc_b || e.p.half != e.inc_half) {
        u32 steps = b->bars * STEPS_BAR;
        u32 per16_q8 = udiv(b->len << 8, steps);                  // the break's samples a 16th, Q8
        e.inc_base = muldiv(per16_q8 << 4, 1u << 28, e.sl_q16);   // Q12 x 2^28 / Q16 = Q24
        if (e.p.half) e.inc_base >>= 1;   // HALF TIME: the break at half the tempo
        e.inc_sl = e.sl_q16;
        e.inc_b = b;
        e.inc_half = e.p.half;
    }
    if (e.roll_pad >= 0) e.roll_len = (i32)(((u32)e.sl_q4 * roll_q8(e, e.roll_pad)) >> 8);   // (held: the tempo and RATE followed)
    for (u32 k = 0; k < 2u; ++k) {        // a key's DECAY: its level down, a step every 64 frames (the voice follows)
        Voice* vk = &e.v[k];
        if (vk->active && vk->envf && vk->amp_to) {
            vk->amp_to = ((vk->amp_to >> 7) * vk->envf) >> 9;
            if (!vk->amp_to) vk->amp_step = fade_out_step(vk->amp);
        }
    }
    filter_block(e);
    u32 tape_dec = 0, tape_inc = 0;
    if (((e.pads_now >> PAD_VNL) & 1u) || e.tape < ONE24) {
        static const u32 STOP_Q8[7] = {64, 128, 256, 512, 1024, 2048, 4096};   // beats
        static const u32 SPIN_Q8[6] = {64, 128, 256, 512, 1024, 2048};         // 16ths
        u32 down = (((u32)e.sl_q4 >> 2) * STOP_Q8[clampi(e.p.ps[PS_STOP], 0, 6)]) >> 8;   // STOP beats (4 16ths) down
        u32 up = (((u32)e.sl_q4 >> 4) * SPIN_Q8[clampi(e.p.ps[PS_SPIN], 0, 5)]) >> 8;    // SPIN UP 16ths back up
        tape_dec = udiv(ONE24, down ? down : 1u);
        tape_inc = udiv(ONE24, up ? up : 1u);
    }
    // the gate pad: a period of 1/8, 1/16 or 1/32 (its RATE), open for LENGTH of it
    static const u32 GATE_Q8[3] = {512, 256, 128};
    i32 gate_per = (i32)(((u32)e.sl_q4 * GATE_Q8[clampi(e.p.ps[PS_GATE_DIV], 0, 2)]) >> 8);
    i32 half_gate = e.p.ps[PS_GATE_LEN] == 50 ? gate_per >> 1 : (i32)muldiv((u32)gate_per, (u32)clampi(e.p.ps[PS_GATE_LEN], 10, 90), 100u);
    i32 acc[CHUNK];
    u32 i = 0;
    while (i < frames) {
        u32 seg = fast_frames(e, frames - i);
        if (!seg) {
            e.frame_i = i;
            slow_frame(e, acc + i, tape_dec, tape_inc, half_gate, gate_per);
            ++e.frames;
            ++i;
            continue;
        }
        i32 sixteen = 16 * (i32)seg;                      // the timers on by seg frames: none of them falls due in them
        if (e.running) {
            e.phase += 65536u * seg;
            if (e.sr_slice >= 0) e.sr_left -= sixteen;
            if (e.rat_count) e.rat_left -= sixteen;
        }
        if (e.key_slice >= 0 && (!e.running || !suppressed(e))) e.key_left -= sixteen;
        if (e.roll_slice >= 0) e.roll_left -= sixteen;
        u32 inc = speed_now(e);
        u32 ramp = ((e.pads_now >> PAD_VNL) & 1u) || e.tape != ONE24 || e.bc_tdec || e.bc_tape != ONE24;
        if (!ramp) {
            voice_run(&e.v[0], inc, acc + i, seg, 0);
            voice_run(&e.v[1], inc, acc + i, seg, 1);
        } else {                          // the tape (VNL) or BRK SEQ's STOP moving: a speed a frame, as slow_frame has it
            u32 vnl = (e.pads_now >> PAD_VNL) & 1u, tape = e.tape, bct = e.bc_tape, bcd = e.bc_tdec;
            for (u32 j = 0; j < seg; ++j) {
                if (vnl) tape = tape > tape_dec ? tape - tape_dec : 0u;
                else if (tape < ONE24) tape = ONE24 - tape > tape_inc ? tape + tape_inc : ONE24;
                if (bcd) bct = bct > bcd ? bct - bcd : 0u;
                u32 v = inc;
                if (tape != ONE24) v = mul_q14(v, tape >> 10);
                if (bct != ONE24) v = mul_q14(v, bct >> 10);
                seg_inc[j] = v;
                seg_tape[j] = tape;
            }
            e.tape = tape;
            e.bc_tape = bct;
            voice_run_t<1>(&e.v[0], 0, seg_inc, acc + i, seg, 0);
            voice_run_t<1>(&e.v[1], 0, seg_inc, acc + i, seg, 1);
        }
        u32 gate_on = ((e.pads_now >> PAD_GAT) & 1u) && e.running;
        if (gate_on || e.gate_amp != 32767u || (ramp && e.tape < 335544u) || ramp) {   // the gate, the tape's last 2 %
            u32 gamp = e.gate_amp;
            i32 gpos = e.gate_pos;
            for (u32 j = 0; j < seg; ++j) {
                i32 x = acc[i + j] >> 14;
                u32 g = 32767;
                gpos += 16;
                if (gate_on) g = gate_open(gpos, gate_per, half_gate) ? 32767u : 0u;
                if (gamp != g) {
                    i32 d = (i32)g - (i32)gamp;
                    gamp = d > -64 && d < 64 ? g : (u32)((i32)gamp + ((d * 655) >> 15));
                }
                if (gamp < 32760u) x = (x * (i32)gamp) >> 15;
                if (ramp && seg_tape[j] < 335544u) x = (x * (i32)((seg_tape[j] >> 9) * 50u)) >> 15;
                acc[i + j] = x * 16384;
            }
            e.gate_amp = gamp;
            e.gate_pos = gpos;
        } else {
            e.gate_pos += sixteen;
        }
        e.frames += seg;
        i += seg;
    }
    // the pass after: the filter, KILL, the level, as each frame always had them, the state in locals; then the kick
    // (the break ducked under it) and the knee
    const u32 mode = e.f_mode, level = e.level_q15, kt = e.kill ? 0u : 32767u;
    const i32 f = (i32)e.f_coef, q = e.f_q;
    i32 lp = e.f_lp, bp = e.f_bp;
    u32 kamp = e.kill_amp, clipped = 0;
    if (e.p.kick_hits != e.kick_hits_seen) {              // the page's audition: a kick now
        e.kick_hits_seen = e.p.kick_hits;
        e.kick_trig = 0;
    }
    const i16* __restrict kpcm = e.p.kick_pcm;
    const u32 klen = kpcm ? e.p.kick_len : 0u, ktrig = kpcm ? e.kick_trig : 0xffffffffu;
    const i32 klevel = (i32)(e.p.kick_level > 100u ? 100u : e.p.kick_level) * 327;
    const u32 dfloor = 32767u - (e.p.kick_duck > 100u ? 100u : e.p.kick_duck) * 327u;   // DUCK 100: the break's bass all out
    u32 kpos = e.kick_pos < klen ? e.kick_pos : klen, dg = e.duck_q15;
    i32 b1 = e.bass1, b2 = e.bass2;
    e.kick_trig = 0xffffffffu;
    for (u32 j = 0; j < frames; ++j) {
        i32 x = acc[j] >> 14;
        if (mode) {                       // a state-variable filter (Chamberlin's), its state held to 4x full scale
            lp += (f * (bp >> 1)) >> 13;  // (every product under 2^31: f < 2^14, q <= 2^15, the state <= 2^17)
            if (lp > SVF_MAX) lp = SVF_MAX;
            if (lp < -SVF_MAX) lp = -SVF_MAX;
            i32 hp = x - lp - (((q >> 1) * (bp >> 1)) >> 12);
            if (hp > SVF_MAX) hp = SVF_MAX;
            if (hp < -SVF_MAX) hp = -SVF_MAX;
            bp += (f * (hp >> 2)) >> 12;
            if (bp > SVF_MAX) bp = SVF_MAX;
            if (bp < -SVF_MAX) bp = -SVF_MAX;
            x = mode == 1u ? lp : hp;
            if (x > 65535) x = 65535;     // (twice full scale, past the knee's top: x times KILL and LEVEL under 2^31)
            if (x < -65535) x = -65535;
        }
        if (kamp != kt) {                 // KILL: down in ~1 ms, back in ~1 ms
            i32 d = (i32)kt - (i32)kamp;
            kamp = d > -64 && d < 64 ? kt : (u32)((i32)kamp + ((d * 655) >> 15));
        }
        if (kamp < 32760u) x = (x * (i32)kamp) >> 15;
        x = (x * (i32)level) >> 15;
        if (j == ktrig) {                 // the kick from its start, the break down under it
            kpos = 0;
            if (dfloor < dg) dg = dfloor;
        }
        if (klen) {                       // the break without its bass, followed while there is a kick: two one-pole
            i32 h1 = x * 256 - b1;        // high-passes of 1/64 (~110 Hz each, 12 dB an octave; Q8, under 2^26)
            b1 += h1 >> 6;
            i32 h2 = h1 - b2;
            b2 += h2 >> 6;
            if (dg < 32767u) {            // DUCK: the break towards that under the kick (its bass down, the rest as it
                i32 bs = x - (h2 >> 8);   // was), back in ~180 ms; bs the bass taken, halved: the product under 2^31
                bs = bs > 131070 ? 131070 : bs < -131070 ? -131070 : bs;
                x -= ((bs >> 1) * (i32)(32767u - dg)) >> 14;
                dg += ((32767u - dg) >> 13) + 1u;
                if (dg > 32767u) dg = 32767u;
            }
        }
        if (kpos < klen) x += (kpcm[kpos++] * klevel) >> 15;
        if (x > 24576 || x < -24576) {    // a soft knee from 3/4 of full scale, flat at 5/4 (LOAF BREAKER's limiter and
            i32 m = x < 0 ? -x : x;       // soft clip, cheaply: the resonance's peaks rounded, not cut)
            if (m >= 40960) {
                m = 32767;
                ++clipped;
            } else {
                i32 o = m - 24576;
                m -= (o * o) >> 15;
                if (m > 32767) m = 32767;
            }
            x = x < 0 ? -m : m;
        }
        out[j] = x * 65536;
    }
    e.f_lp = lp;
    e.f_bp = bp;
    e.kill_amp = kamp;
    e.kick_pos = kpos;
    e.duck_q15 = dg;
    e.bass1 = b1;
    e.bass2 = b2;
    e.clipped += clipped;
}

void render(Engine& e, i32* left, i32* right, u32 frames, u32 period) {
    i32 o[CHUNK];
    for (u32 i = 0; i < frames; i += CHUNK) {
        u32 n = frames - i < (u32)CHUNK ? frames - i : (u32)CHUNK;
        render_mono(e, o, n, period);
        if (!e.b) continue;
        for (u32 j = 0; j < n; ++j) {
            left[i + j] = sat_add(left[i + j], o[j]);
            right[i + j] = sat_add(right[i + j], o[j]);
        }
    }
}

}  // namespace lb
