// SPDX-License-Identifier: MPL-2.0
// LOAF for the OP-1 field: the break engine. A port of LOAF BREAKER's break engine (FLEXOR's firmware for the M-VAVE
// FM-1, built on CHOPPAH by Laurens Profittlich; https://github.com/FLEXOR-R/loaf-breaker, MPL-2.0) to integer
// arithmetic, for a Blackfin with no floating point and no division: a break cut into slices, played in time by a
// 16th-note clock, its slices on the white keys, the performance pads on the black keys, CHAOS, and BRK SEQ's
// patterns and schemes.
//
// The engine is plain C++ with no platform code: the pack (loaf.cpp) and the host tests (host/) build the same file.
// Every call is made from one thread, the audio thread's stage: the pack queues keys and settings and hands them over
// at the start of a block.
#pragma once

namespace lb {

typedef unsigned int u32;
typedef int i32;
typedef short i16;
typedef unsigned short u16;
typedef unsigned char u8;
typedef signed char i8;

enum { SR = 44100, MAX_SLICES = 32, MAX_LOOP = 64 };

// the black keys, left to right: LOAF BREAKER's first ten (CHOPPAH's), DUB left out
enum { PAD_R8, PAD_R16, PAD_R32, PAD_REV, PAD_FRZ, PAD_HLF, PAD_VNL, PAD_GAT, PAD_RND, PAD_FLT, PADS };
enum { ROLE_KICK, ROLE_SNARE, ROLE_HAT, ROLE_PERC };

// the patterns: 0 the break as it is, then BRK SEQ's twelve presets, its fourteen newer ones, SHRED's fourteen schemes,
// then the sixteen of one's own (MY 1-16, LOAF BREAKER's BP1-BP16: made on SEQ › STEP, the page's, Params.my)
enum { PAT_BREAK = 0, PAT_PRE = 1, PAT_NEW = 13, PAT_SCH = 27, PAT_MY = 41, MY_N = 16, PATTERNS = PAT_MY + MY_N };

// a break in memory: mono 16-bit PCM at its own rate, its tempo, its slices' starts (slice[nslices] = len) and each
// slice's roles (a bit a role, ROLE_*)
struct Break {
    const i16* pcm;
    u32 len, rate, bpm_x100, bars, nslices;
    u32 slice[MAX_SLICES + 1];
    u8 roles[MAX_SLICES];
    char name[13];
};

// the pads' own settings, tuned with the knobs while a pad is held (LOAF BREAKER's padset and FILTER pad), and
// BRK FLT's resonance
enum {
    PS_ROLL_DIV0, PS_ROLL_DIV1, PS_ROLL_DIV2,   // R8 R16 R32's rates: ROLL_DIVS's (1/4 1/8 1/16 1/32 1/64 1/8T 1/16T 1/32T 3/8 3/16 3/32)
    PS_ROLL_DECAY,               // 0..90: each repeat this much quieter (%)
    PS_ROLL_PITCH,               // -12..12 semitones a repeat
    PS_REV_SPEED,                // 50..200 %
    PS_FRZ_LEN,                  // 0 the slice, 1 1/2, 2 1/4, 3 1/8
    PS_FRZ_PITCH,                // -12..12
    PS_HALF_SPEED,               // 25..75 %
    PS_STOP,                     // VNL: down in 1/4 1/2 1 2 4 8 16 beats (0..6)
    PS_SPIN,                     // VNL: back up in 1/4 1/2 1 2 4 8 16ths (0..5)
    PS_GATE_DIV,                 // 0 1/8, 1 1/16, 2 1/32
    PS_GATE_LEN,                 // 10..90 % of each
    PS_RND_AMOUNT,               // 0..100: the chance a step plays a random slice
    PS_RND_PITCH,                // 0..12 semitones of random pitch
    PS_FLT_TARGET,               // -50..50: where FLT throws the filter, low-pass to the left, high-pass to the right
    PS_FLT_RESO,                 // 0..95: its resonance
    PS_FLT_SPEED,                // 0..100: how fast it gets there
    PS_RESO,                     // 0..95: BRK FLT's own resonance
    PS_N
};
enum { ROLL_DIVS = 11 };
void padset_defaults(i32* ps);

// a white key's own loop (LOAF BREAKER's keyset), held and tuned with K1-K4: LENGTH (KEY_LENS), PITCH, MODE, DECAY;
// a word a key, 0 the defaults (one slice, no pitch, LOOP, no decay)
enum { KEY_LOOP, KEY_PINGPONG, KEY_REVERSE, KEY_ONESHOT, KEY_MODES, KEY_LENS = 11, KEY_DECAYS = 16, KEYS = 16 };
static inline u32 ks_len(u32 w) { u32 l = (w & 15u) ^ 3u; return l < (u32)KEY_LENS ? l : 3u; }   // 0..10: 3 one slice
static inline i32 ks_pitch(u32 w) { return (i32)((w >> 8) & 255u) - 128 == -128 ? 0 : (i32)((w >> 8) & 255u) - 128; }
static inline u32 ks_mode(u32 w) { u32 m = (w >> 24) & 3u; return m; }
static inline u32 ks_decay(u32 w) { return (w >> 16) & 15u; }
static inline u32 ks_pack(u32 len, i32 pitch, u32 mode, u32 decay) {
    return ((len ^ 3u) & 15u) | (pitch ? (u32)(pitch + 128) << 8 : 0u) | (decay & 15u) << 16 | (mode & 3u) << 24;
}

// the kick (LOAF BREAKER's, rendered from its built-in kicks by the glue into a buffer): on the 16ths of its PATTERN,
// or with the break's own kicks (BREAK), the break ducked under it; added after the break's filter and LEVEL
enum { KP_OFF, KP_44, KP_PUSH, KP_BREAK, KP_2STEP, KP_HALF, KP_8THS, KP_16THS, KICK_PATTERNS };

// the kick's render, in parts (the frame function's): one of the built-in kicks (IMA ADPCM, loaf kicks.pack) into a
// buffer, retuned (TUNE, -12..12 semitones), driven into a soft clip (DRIVE 0..100, 0 as LOAF BREAKER made it),
// darkened (TONE 0..100, 100 open) and cut (LENGTH: 0 all of it, else KICK_LEN_MS's, with a 10 ms fade)
enum { KICK_LENS = 9 };
struct KickJob {
    const u8* codes;
    u32 src_len, ratio_q16, gain_q8, tone_q15, out_len, fade_from, fade_step;
    u32 at, pos_q16, dk, gfade;
    i32 pred, index, prev, cur, lp;
    u32 done;
};
void kick_job_begin(KickJob& j, const u8* codes, u32 src_len, i32 tune, u32 drive, u32 tone, u32 length, u32 room);
u32 kick_job_run(KickJob& j, i16* dst, u32 most);   // 1: done (j.out_len samples in dst)

// SHRED's moves (LOAF BREAKER's HOME › SHRED): a breakcore move over a bar's last 16ths
enum { MOVES = 8, MV_EVERY_OFF = 7 };
static inline u32 shred_where(u32 sh) { u32 w = (sh >> 24) & 3u; return w == 3u ? 0u : w; }   // (no % 3: a runtime call)
static inline u32 shred_pack(u32 move, u32 every, u32 length, u32 where) {
    return (move & 255u) | (every & 255u) << 8 | (length & 3u) << 16 | (where & 3u) << 24;
}

struct Prog {                // a BRK SEQ pattern: KICK SNARE HAT LOOP lanes, the FX row
    u32 bits[4][2];
    u8 len[4];               // steps a lane, 1..64
    u8 rate[4];
    u8 fx[64];
    u8 fxlen, vary, gaps, pick;
    u8 on, spare[3];
};
void copy_prog(Prog* to, const Prog* from);   // field by field (no memcpy is linked); on worked out again
void pattern_prog(Prog& g, u32 pat);           // a built-in pattern's lanes (a MY pattern, or BREAK: empty, 32 steps)

// the settings, as the page sets them
struct Params {
    u32 pattern;     // 0 .. PATTERNS - 1
    u32 chaos;       // 0..100: hits swapped for others of their role, reversed above 50
    u32 rolls;       // 0..100: CHAOS's rolls, snares in three, hats in two
    u32 seed;        // 0..255: which variation
    i32 pitch;       // -12..12 semitones
    u32 gate;        // 5..100: how much of each slice sounds (100: all)
    i32 filter;      // -50..50: low-pass to the left, high-pass to the right, 0 none
    u32 level;       // 0..100
    u32 half;        // 1: HALF TIME, the break at half the tempo (LOAF BREAKER's BREAK TIME HALF)
    i32 ps[PS_N];    // the pads' settings
    u32 keys[KEYS];  // the white keys' own loops (ks_*), for the break playing
    u32 shred;       // shred_pack: MOVE (0 off, 1..MOVES), EVERY (0 by key, 1..5 every 1..16 bars, 6 random), LENGTH, WHERE
    u32 shred_fire;  // a count: one more, a move at this bar's end (or the next)
    const i16* kick_pcm;   // the kick, rendered (0: none)
    u32 kick_len;
    u32 kick_pattern;      // KP_*
    u32 kick_level;        // 0..100
    u32 kick_duck;         // 0..100: how far the break's bass (under ~110 Hz) goes down under each kick
    u32 kick_hits;         // a count: one more, a kick now (the page's audition)
    Prog my;               // pattern (when a MY one): its lanes, as the page has them
    u32 my_seq;            // a count: one more, my changed (an edit: heard at once, the pattern's place kept)
    u32 my_take;           // a count: one more, pattern is a copy of what plays just made (in at once, not at the bar)
};
void copy_params(Params* to, const Params* from);   // word by word (no memcpy is linked)

// what the page shows, a copy
struct Status {
    i32 step;        // in the loop, -1 before the first
    u32 nsteps;      // the loop's 16ths
    i32 slice;       // the slice sounding, -1 none
    u32 pos;         // the playhead, in the break's samples
    u32 pads;        // the pads held, a bit a pad
    u32 running;
    i32 key;         // the white key's slice looping, -1 none
    i32 roll;        // the slice a roll repeats, -1 none
    u32 tape;        // the tape's speed, 0..256
    const Break* brk;
    u32 moving;      // 1: a SHRED move plays this 16th
};

struct Voice {
    const Break* b;
    i32 pos, lo, hi;         // Q12 samples
    i32 dir;                 // 1 or -1
    i32 slice;
    i32 gate_left;           // Q12 samples to play before the fade, -1 none
    u32 amp, amp_to, amp_step;   // Q22
    u32 frac;                // Q24 position's low 12 bits
    u8 active, loop, wrap, spare;
    u32 envf;                // a key's DECAY: amp_to times this (Q16) every 64 frames, 0 none
};

struct Engine {
    const Break* b;
    const Break* pending;
    Params p;
    u32 p_pattern_built;
    u32 pattern_pending;     // a pattern asked while the loop runs: in at the next bar line, 0xffffffff none
    u32 my_seq_built, my_take_seen;
    Prog prog;
    // the clock
    u32 running;
    u32 phase, sl_q16;       // frames into this 16th, frames a 16th (Q16)
    i32 sl_q4;               // frames a 16th (Q4), for the timers
    i32 step;
    u32 steps_total, pat_org, bar, first;
    i8 follow[MAX_LOOP];             // the slice the loop plays at each step, -1 none
    // voices
    Voice v[2];
    i32 cur;
    u32 inc_base;            // Q24 samples a frame at the tempo
    u32 inc_sl, inc_half;    // what inc_base was worked out for
    const Break* inc_b;
    i32 pitch_q8, pitch_cache_q8;
    u32 pitch_ratio;         // Q14
    // the white keys
    u32 held;                // a bit a slice
    i32 key_slice, key_pending;
    i32 key_left;            // Q4 frames
    u32 key_steps_q8;        // 16ths a repeat (one slice)
    i32 key_lo, key_w;       // Q12
    // the pads
    u32 pads_now;
    i32 roll_pad, roll_slice, roll_pos, roll_left, roll_len;
    u32 roll_arm, roll_tap, roll_n;
    // the last 8 steps as they began (a roll of 1/16 or longer repeats what just played, from at once)
    const Break* look_b[8];
    i32 look_slice[8], look_pos[8];
    u32 look_at;
    u32 frz_set;
    u32 tape;                // Q24, 1 << 24 running
    u32 gate_amp;            // Q15
    i32 gate_pos;            // Q4 frames since the step
    // a step's ratchet and its roll
    u32 rat_count;
    i32 rat_left, rat_len, rat_slice, rat_rev, rat_pitch, rat_dp;
    i32 sr_slice, sr_left, sr_len, sr_min, sr_rev, sr_pitch, sr_dp;
    u32 sr_acc;              // Q8
    i32 step_pitch;          // Q8 semitones, the hit's
    u32 bc_tape, bc_tdec;    // Q24: BRK SEQ's STOP
    u32 rng;
    // the filter
    i32 f_lp, f_bp;
    u32 f_coef, f_mode;      // Q14; 0 none, 1 low-pass, 2 high-pass
    i32 fpos;                // the filter's place, Q8 of -50..50 (BRK FLT's scale): gliding to BRK FLT or to FLT's TARGET
    i32 f_q;                 // its damping, Q14 (2 - 2 x resonance)
    i32 f_seen_pos, f_seen_q;
    u32 rev_q14, half_q14;   // REV's and HLF's speeds, Q14
    u32 roll_gain;           // Q22: the roll's next repeat's level
    u32 key_n;               // the key's repeats (PING-PONG, ONE SHOT)
    i32 key_pitch;           // its PITCH, semitones, until the loop's own sound comes back
    u32 key_mode, key_envf;
    u32 bc_from, bc_seen;    // SHRED: the move playing's first 16th (0xffffffff none), the fires seen
    u32 bc_mv;               // 1: this 16th is a move's
    u32 kick_pos, kick_trig; // the kick's place (kick_len: quiet); the frame of this block it starts on (none: ~0)
    u32 duck_q15, kick_hits_seen, frame_i;   // the break's bass's level under the kick; the auditions heard; this frame
    i32 bass1, bass2;      // the two high-passes' low parts (~110 Hz, Q8): DUCK takes the break towards them under the kick
    u32 level_q15;
    u32 kill, kill_amp;      // KILL: the break silent (Q15 fade), the clock running on
    // counters
    u32 renders, clipped, frames;
};

void init(Engine& e);
void set_params(Engine& e, const Params& p);
void set_break(Engine& e, const Break* b);   // stopped: now; running: at the next bar
void run(Engine& e, int on);                 // on: from step 0 at the next frame
void key(Engine& e, int slice, int down);
void pads(Engine& e, u32 mask);
void kill(Engine& e, int on);                // the break silent while on, the loop running on
void silence(Engine& e);                     // every voice out, the pads and keys let go
int sounding(const Engine& e);
// a block: `frames` mono samples mixed into left and right (Q1.31), the tempo as `period` (1/96 of a beat in frames
// x 2^18, as the stage is handed it)
void render(Engine& e, i32* left, i32* right, u32 frames, u32 period);
// the same block written (not added) as one channel of Q1.31 samples into out
void render_mono(Engine& e, i32* out, u32 frames, u32 period);
void status(const Engine& e, Status* s);

const char* pattern_name(u32 p);
void auto_roles(Break* b);                   // the Slice Map, heard from the audio
u32 udiv(u32 n, u32 d);                      // n / d, by shifts (no runtime is linked)
u32 muldiv(u32 a, u32 b, u32 c);             // a * b / c without overflow, c != 0

#ifdef LOAF_TRACE
extern void (*trace)(u32 frame, i32 slice, int rev, i32 at, u32 step);
#endif

// IMA ADPCM, as LOAF BREAKER's bank holds it: n samples from src into dst
void adpcm_decode(const u8* src, i16* dst, u32 n);
// samples from..to-1 of the same stream, its state carried between the parts (start a stream with 0, 0)
void adpcm_decode_part(const u8* src, i16* dst, u32 from, u32 to, i32* pred, i32* index);

}  // namespace lb
