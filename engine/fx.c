/* SPDX-License-Identifier: GPL-3.0-only
 * The send effects: a stereo tempo delay and an eight-line feedback-delay-network reverb. Lines in 16 bits, the
 * delay's in 12 (RAM is the scarce resource); a tail that has fallen to its last bits is rounded towards zero, so a
 * loop can never hold a tiny pattern for ever (OpenPocket's lesson). Written for this project. */
#include "engine.h"

static const uint16_t REV_N[8] = { 1117, 1289, 1453, 1607, 1777, 1949, 2111, 2297 };   /* mutually prime, ~25..52 ms */
_Static_assert(GB_REV_LOW == 1117 + 1289 + 1453 + 1607 + 1777 + GB_REV_AP && GB_REV_SAMPLES == GB_REV_LOW + 1949 + 2111 + 2297, "the reverb's lines");

GB_INLINE int32_t to16(float x) { return (int32_t)(gb_hold(x, 1.0f) * 32767.0f); }   /* towards zero: tails die out (see above) */
GB_INLINE float from16(int16_t v) { return (float)v * (1.0f / 32767.0f); }

/* Silence is skipped. An effect whose input is zero and whose lines hold only zeros (every cell written as 0 in
 * the last full turn of its lines) gives zero and writes zeros: the block is not computed, only its clocks move.
 * The same numbers to the bit, at the cost of a test per sample of the input (LoVE: 8.6 % of a core when idle). */
#if defined(__clang__)
#define FX_ONCE _Pragma("clang loop unroll(disable)")
#else
#define FX_ONCE
#endif
#define DLY_QUIET ((GB_DLY_FRAMES + GB_BLOCK - 1) / GB_BLOCK)
#define REV_QUIET ((2297 + GB_BLOCK - 1) / GB_BLOCK)
GB_HOT __attribute__((noinline)) static int fx_silent(const float *a, const float *b)
{
    union { float f; uint32_t u; } x, y; uint32_t m = 0;        /* (LoVE: not by memcpy, a call each here: 8 000 cycles a block) */
    GB_UNROLL4
    for (int n = 0; n < GB_BLOCK; n++) { x.f = a[n]; y.f = b[n]; m |= x.u | y.u; }
    return (m << 1) == 0;                                       /* (-0 is 0) */
}

GB_SMALL void fx_init(gb_sound *s, int16_t *mem, int16_t *rev_low)
{
    s->dly = mem; s->dly_len = GB_DLY_FRAMES; s->dly_pos = 0;
    memset(s->dly, 0, sizeof(int16_t) * GB_DLY_MEM);
    sm_init(&s->dly_time, GB_SR * 0.375f, 120.0f);           /* a dotted eighth at 120 BPM */
    s->dly_fb = 0.45f; s->dly_damp = 0.3f; s->dly_mix = 1.0f;
    /* the lines: the first five in the block below (low RAM on the FM-1), the last three after the delay */
    int16_t *hi = mem + GB_DLY_MEM, *lo = rev_low ? rev_low : hi + (GB_REV_SAMPLES - GB_REV_LOW);
    for (int i = 0; i < 8; i++) {
        if (i < 5) { s->rev_line[i] = lo; lo += REV_N[i]; } else { s->rev_line[i] = hi; hi += REV_N[i]; }
        s->rev_n[i] = REV_N[i]; s->rev_pos[i] = 0; s->rev_lp[i] = 0.0f;
        memset(s->rev_line[i], 0, sizeof(int16_t) * REV_N[i]);
    }
    s->rev_fb = 0.82f; s->rev_damp = 0.35f;
    s->rev_ap = lo; memset(lo, 0, sizeof(int16_t) * GB_REV_AP);   /* (after the five: ap_pos 0, as snd_init left it) */
    s->dly_quiet = s->rev_quiet = 0;
}

/* The delay. Its length is a power of two, so the read index wraps with a mask (no test per sample); the time is
 * kept at GB_BLOCK + 2 frames or more, so nothing this block writes is read in this block. */
_Static_assert((GB_DLY_FRAMES & (GB_DLY_FRAMES - 1)) == 0, "the delay's length must be a power of two");
GB_HOT uint32_t dl_write(int16_t *m, uint32_t i, const float *l, const float *r, uint32_t c)
{
    uint32_t pk = 0;
    GB_UNROLL4
    for (uint32_t n = 0; n < c; n++) pk = gb_peak(gb_peak(pk, l[n]), r[n]);   /* the loudest */
    /* a soft block counts in 16 bits' steps, towards zero (tails die out); a louder one in its own, to the nearest */
    float st = 4096.0f, h = 0.0f, p = gb_of_bits(pk);
    if (p > 2047.0f / 32767.0f) { st = (float)(1 + (int32_t)gb_minf(p * (32767.0f * 4096.0f / 2047.0f), 65534.0f)); h = 0.5f; }
    m[GB_DLY_FRAMES * 3 / 2 + i / GB_BLOCK] = pk < 0x7F800000u ? (int16_t)(uint16_t)st : 0;   /* (a value gone wrong: a silent block) */
    float k = 32767.0f * 4096.0f / st; uint32_t nz = 0;
    int16_t *lo = m + i; uint8_t *hi = (uint8_t *)(m + GB_DLY_FRAMES) + i;
    GB_UNROLL4
    for (uint32_t n = 0; n < c; n++) {
        float a = gb_hold(l[n] * k, 2047.0f), b = gb_hold(r[n] * k, 2047.0f);
        uint32_t w = ((uint32_t)(int32_t)(a + __builtin_copysignf(h, a)) & 0xFFFu) | (uint32_t)(int32_t)(b + __builtin_copysignf(h, b)) << 12;
        lo[n] = (int16_t)w; hi[n] = (uint8_t)(w >> 16); nz |= w;
    }
    return nz;
}
#define DLY_MIN ((float)(GB_BLOCK + 2))
/* (LoVE) Each effect in two halves, for the two cores (snd_mix): *_give reads its lines, what it gives back this block, *_take
 * writes what the tracks send it. Every line is longer than a block: nothing written in a block is read in it, so whatever
 * is done between the halves, the numbers are the same */
static float dly_y[2][GB_BLOCK] GB_BOOTRAM, dly_mx;         /* the taps, their level (written before read, each block) */
static uint8_t dly_on, dly_in;                              /* taps to add; the line takes this block */
GB_HOT void dly_give(gb_sound *s)
{
    /* the time glides (no click when it changes, G3); clamped at the block's two ends, so not per sample */
    const float tmax = (float)(GB_DLY_FRAMES - 2);
    float st = sm_step(&s->dly_time);
    float t0 = gb_clampf(s->dly_time.cur, DLY_MIN, tmax), t1 = gb_clampf(s->dly_time.cur + st * GB_BLOCK, DLY_MIN, tmax);
    float tm = t0, dt = (t1 - t0) * (1.0f / GB_BLOCK);
    sm_end(&s->dly_time, st);
    dly_on = 0; dly_in = s->pk.lend == 0;
    if (s->pk.lend == 2) return;                                /* its memory lent to a punch-in */
    int lend = s->pk.lend == 1;                                 /* lent from the next block: this one fades out */
    if (lend) s->dly_quiet = 0;
    else if (s->dly_quiet >= DLY_QUIET) {                       /* (all at 0, its filters settled: nothing to read) */
        float k = 1.0f - gb_clampf(s->dly_damp, 0.0f, 0.95f), z = 0.0f, a = s->dly_lp[0], b = s->dly_lp[1];
        if (a + (z + GB_BIAS - a) * k == a && b + (z + GB_BIAS - b) * k == b) return;
    }
    dly_on = 1; dly_mx = lend ? 1.0f : gb_clampf(s->dly_mix, 0.0f, 1.5f);
    const int16_t *d = s->dly;
    const uint32_t mask = GB_DLY_FRAMES - 1, pos = s->dly_pos;
    float a = 0.0f, b = 0.0f, *yl = dly_y[0], *yr = dly_y[1];
    if (dt == 0.0f) {                                           /* the time still, as it is but for a turn of TIME: a frame after the other, */
        const uint32_t di = (uint32_t)tm; const float fr = tm - (float)di;   /* by runs that count in the same step */
        uint32_t i = (pos - di - 1u) & mask;
        dl_read(d, i, &a, &b);
        for (int n = 0; n < GB_BLOCK;) {
            i = (i + 1u) & mask;
            int run = GB_BLOCK - (int)(i & (GB_BLOCK - 1u)); if (run > GB_BLOCK - n) run = GB_BLOCK - n;
            const float q = dl_step(d, i);
            GB_UNROLL4
            for (int j = 0; j < run; j++) {
                float a1 = a, b1 = b;
                dl_frame(d, i + (uint32_t)j, q, &a, &b);
                yl[n + j] = a + (a1 - a) * fr; yr[n + j] = b + (b1 - b) * fr;
            }
            n += run; i += (uint32_t)run - 1u;
        }
    } else {
        uint32_t last = ~0u;                                    /* the frame read last: the next one's older neighbour */
        for (int n = 0; n < GB_BLOCK; n++) {                    /* the taps, interpolated */
            tm += dt;
            uint32_t di = (uint32_t)tm; float fr = tm - (float)di;
            uint32_t r0 = (pos + (uint32_t)n - di) & mask, r1 = (r0 - 1u) & mask;
            if (r1 != last) dl_read(d, r1, &a, &b);
            float a1 = a, b1 = b;
            dl_read(d, r0, &a, &b); last = r0;
            yl[n] = a + (a1 - a) * fr; yr[n] = b + (b1 - b) * fr;
        }
    }
    if (lend) {
        for (int n = 0; n < GB_BLOCK; n++) { float g = 1.0f - (float)(n + 1) * (1.0f / GB_BLOCK); yl[n] *= g; yr[n] *= g; }
        s->pk.lend = 2;
    }
}
GB_HOT void dly_take(gb_sound *s, const float *dl, const float *dr)
{
    if (!dly_in) return;
    int quiet = fx_silent(dl, dr);
    if (!dly_on && quiet) { s->dly_pos = (s->dly_pos + GB_BLOCK) & (GB_DLY_FRAMES - 1u); return; }
    float fb = gb_maxf(gb_clampf(s->dly_fb, 0.0f, 0.95f), 0.7f * s->throw_dly.cur);   /* (the echo throw: 70 % at least) */
    if (s->pk.fx == PK_ECHO) fb = gb_maxf(fb, 0.55f * s->pk.mix);
    float yl[GB_BLOCK], yr[GB_BLOCK], lp0 = s->dly_lp[0], lp1 = s->dly_lp[1], k = 1.0f - gb_clampf(s->dly_damp, 0.0f, 0.95f);
    if (dly_on) {                                               /* the feedback softened */
        const float *tl = dly_y[0], *tr = dly_y[1];
        GB_UNROLL4
        for (int n = 0; n < GB_BLOCK; n++) { lp0 += (tl[n] + GB_BIAS - lp0) * k; lp1 += (tr[n] + GB_BIAS - lp1) * k; yl[n] = lp0; yr[n] = lp1; }
        s->dly_lp[0] = lp0; s->dly_lp[1] = lp1;
    } else for (int n = 0; n < GB_BLOCK; n++) { yl[n] = lp0; yr[n] = lp1; }
    /* (LoVE) PING-PONG: both sides into the left line alone (at -3 dB), so the crossed feedback throws each echo
     * to the other side: a mono sound bounces left, right, left. Off: each side to its own line (as before, exactly) */
    float pp = s->dly_pp ? 1.0f : 0.0f, ca = 1.0f - 0.29289f * pp, cb = 0.70711f * pp, cc = 1.0f - pp;
    GB_UNROLL2
    for (int n = 0; n < GB_BLOCK; n++) {                        /* in, crossed: left's echo feeds the right */
        float x = dl[n] * ca + dr[n] * cb + yr[n] * fb;
        yr[n] = dr[n] * cc + yl[n] * fb; yl[n] = x;
    }
    uint32_t nz = dl_write(s->dly, s->dly_pos, yl, yr, GB_BLOCK);
    s->dly_quiet = quiet && nz == 0 ? (uint16_t)(s->dly_quiet + (s->dly_quiet < DLY_QUIET)) : 0;
    s->dly_pos = (s->dly_pos + GB_BLOCK) & (GB_DLY_FRAMES - 1u);
}

/* The reverb: eight lines, a Householder matrix (energy-preserving), damping in each line. Every line is longer
 * than a block, so the block is done line by line: read the 64 outputs of each line (each in its own short loop,
 * its filter in a register), mix, then write the 64 inputs back to the same places. The same numbers as sample by
 * sample, without eight indexes to test and eight filters to keep in memory at every sample. */
static float rev_y[8][GB_BLOCK] GB_LOWRAM, rev_s[2][GB_BLOCK] GB_BOOTRAM;   /* the lines' ends, the even and the odd ones' sums (written before read, each block) */
static uint8_t rev_on, rev_fz;                              /* something to read; FREEZE as this block started (the first core may turn it while the second writes) */
/* (LoVE, after Griesinger's and Dattorro's plate as Mutable Instruments' Rings has it, MIT) the input diffused
 * first: four allpasses in a row turn a hit into a dense wash before it reaches the lines, so a snare's reverb is
 * a bloom, not a flutter of separate echoes. Allpasses: the tail's level, length and colour as they were */
static const uint16_t AP_N[4] = { 139, 197, 293, 487 };
_Static_assert(GB_REV_AP == 139 + 197 + 293 + 487, "the allpasses");
GB_HOT __attribute__((noinline)) static int32_t rev_diffuse(gb_sound *s, float *x)
{
    int16_t *b = s->rev_ap; int32_t nz = 0;
    FX_ONCE
    for (int a = 0; a < 4; a++) {
        uint32_t len = AP_N[a], pos = s->ap_pos[a];
        for (int n = 0; n < GB_BLOCK;) {                        /* (one or two runs: the wrap is between them) */
            int run = (int)(len - pos) < GB_BLOCK - n ? (int)(len - pos) : GB_BLOCK - n;
            int16_t *c = b + pos; float *d = x + n;
            GB_UNROLL4
            for (int j = 0; j < run; j++) {                     /* y = d - g x, the line takes x + g y (g 0.625) */
                float y = from16(c[j]) - 0.625f * d[j];
                int32_t v = to16(d[j] + 0.625f * y); c[j] = (int16_t)v; nz |= v;
                d[j] = y;
            }
            n += run; pos += (uint32_t)run; if (pos >= len) pos = 0;
        }
        s->ap_pos[a] = (uint16_t)pos; b += len;
    }
    return nz;
}
GB_HOT __attribute__((noinline)) static void rev_read(const int16_t *line, uint32_t pos, uint32_t len, float *lpp, float k, float *y)
{
    float lp = *lpp;
    int n = 0;
    while (n < GB_BLOCK) {                                     /* one or two runs: the wrap is between them */
        int run = (int)(len - pos) < GB_BLOCK - n ? (int)(len - pos) : GB_BLOCK - n;
        const int16_t *src = line + pos;
        GB_UNROLL4
        for (int j = 0; j < run; j++) { lp += (from16(src[j]) - lp) * k; y[n + j] = lp; }
        n += run; pos += (uint32_t)run; if (pos >= len) pos = 0;
    }
    *lpp = gb_flush(lp);                                       /* (no bias here: the lines' filters are heard, and what is
                                                                  heard reaches the master's filter: a trace of it kept that one busy) */
}
GB_HOT __attribute__((noinline)) static uint32_t rev_write(int16_t *line, uint32_t pos, uint32_t len, const float *y, const float *sum, const float *in, float g, int32_t *nzp)
{
    int n = 0; int32_t nz = 0;
    while (n < GB_BLOCK) {
        int run = (int)(len - pos) < GB_BLOCK - n ? (int)(len - pos) : GB_BLOCK - n;
        int16_t *dst = line + pos;
        GB_UNROLL4
        for (int j = 0; j < run; j++) { int32_t v = to16((y[n + j] - sum[n + j]) * g + in[n + j]); dst[j] = (int16_t)v; nz |= v; }
        n += run; pos += (uint32_t)run; if (pos >= len) pos = 0;
    }
    *nzp |= nz;
    return pos;
}
GB_HOT void rev_give(gb_sound *s, int half)                             /* half 0: four of its lines, 1: the others, then the sums */
{
    if (!half) {
        float a = 0.0f; rev_fz = s->freeze;
        FX_ONCE
        for (int i = 0; i < 8; i++) a += gb_absf(s->rev_lp[i]);
        rev_on = !(a == 0.0f && s->rev_quiet >= REV_QUIET);     /* (lines and filters at 0: nothing to read) */
    }
    if (!rev_on) return;
    const float k = rev_fz ? 0.85f : 1.0f - gb_clampf(s->rev_damp, 0.0f, 0.95f);   /* (FREEZE: a little damping, it never rings) */
    for (int i = half * 4; i < half * 4 + 4; i++) rev_read(s->rev_line[i], s->rev_pos[i], s->rev_n[i], &s->rev_lp[i], k, rev_y[i]);
    if (!half) return;
    FX_ONCE
    for (int j = 0; j < 2; j++) {                               /* (LoVE: + GB_BIAS - GB_BIAS: a sum far below hearing becomes an exact 0, not a denormal for the products below) */
        const float *y0 = rev_y[j], *y1 = rev_y[j + 2], *y2 = rev_y[j + 4], *y3 = rev_y[j + 6]; float *o = rev_s[j];
        GB_UNROLL4
        for (int n = 0; n < GB_BLOCK; n++) o[n] = ((y0[n] + y1[n] + y2[n] + y3[n]) + GB_BIAS) - GB_BIAS;
    }
}
GB_HOT void rev_take(gb_sound *s, const float *rl, const float *rr)
{
    int quiet = fx_silent(rl, rr);
    if (!rev_on) {
        if (quiet) {                                            /* nothing in either: its positions move */
            FX_ONCE
            for (int i = 0; i < 8; i++) { uint32_t p = s->rev_pos[i] + GB_BLOCK; s->rev_pos[i] = p >= s->rev_n[i] ? p - s->rev_n[i] : p; }
            return;
        }
        memset(rev_y, 0, sizeof rev_y); memset(rev_s, 0, sizeof rev_s);
    }
    float g = rev_fz ? 0.995f : gb_clampf(s->rev_fb, 0.0f, 0.97f), sum[GB_BLOCK], inp[GB_BLOCK], inm[GB_BLOCK];
    GB_UNROLL4
    for (int n = 0; n < GB_BLOCK; n++) {
        sum[n] = (rev_s[0][n] + rev_s[1][n]) * 0.25f;          /* 2/N */
        inp[n] = (rl[n] + rr[n]) * 0.35f;
    }
    int32_t nz = rev_diffuse(s, inp);
    GB_UNROLL4
    for (int n = 0; n < GB_BLOCK; n++) inm[n] = -inp[n];
    for (int i = 0; i < 8; i++)
        s->rev_pos[i] = rev_write(s->rev_line[i], s->rev_pos[i], s->rev_n[i], rev_y[i], sum, i & 1 ? inm : inp, g, &nz);
    s->rev_quiet = quiet && nz == 0 ? (uint16_t)(s->rev_quiet + (s->rev_quiet < REV_QUIET)) : 0;
}
/* the echoes and the reverb into the mix */
GB_HOT void fx_add(float *ml, float *mr)
{
    if (dly_on) {
        const float mx = dly_mx, *a = dly_y[0], *b = dly_y[1];
        GB_UNROLL4
        for (int n = 0; n < GB_BLOCK; n++) { ml[n] += a[n] * mx; mr[n] += b[n] * mx; }
    }
    if (rev_on) {
        const float *a = rev_s[0], *b = rev_s[1];
        GB_UNROLL4
        for (int n = 0; n < GB_BLOCK; n++) { ml[n] += a[n] * 0.5f; mr[n] += b[n] * 0.5f; }
    }
}
