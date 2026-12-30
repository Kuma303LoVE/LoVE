/* SPDX-License-Identifier: GPL-3.0-only
 * The sounds DUST comes with: starter.h. The format, and how it is written: tools/mkstarter.c, which includes this file (the model, the transform:
 * one copy). Every decision that moves the reading of the bits is in whole numbers: the PC and the FM-1 must take the same ones; the floats only make sound. */
#include "starter.h"
#include "curves.h"
#include "store.h"

#define SF 2048                             /* a frame: one block of 2048 samples, or 2 of 1024 .. 32 of 64 */
#define NB 32                               /* its bands at most (EDGE: for a block of 2048) */
typedef struct { uint16_t a, b; } sbit;     /* a bit's chance of being 0, learnt fast and slowly */
typedef struct {
    sbit size[5], more[2][24], sign[2], nz[10][9], two[10][9], three[10][9], up[16];
} smodel;
typedef struct {
    smodel m;
    const uint8_t *p; uint32_t range, code; /* the bits' reader */
    int pn; uint16_t pat[NB]; uint8_t pe[NB];      /* the block before: its bands, where each starts, its level */
    uint8_t q0[SF + 1], q[SF];              /* its values at 2048's grid (the most: 255); this one's */
    float x[SF], re[SF / 2], im[SF / 2], acc[2 * SF];   /* a block's; the sound being added up, from half a frame before the frame */
    uint32_t rnd;
    int16_t w[256]; uint32_t wn; int s[2]; uint8_t g[SMP_GRP];   /* samples on their way to a group */
    uint8_t page[256], first[256]; uint32_t at, crc; int bad;
    int (*put)(uint32_t off, const uint8_t *page);
} swork;
_Static_assert(sizeof(swork) <= STARTER_MEM, "STARTER_MEM");
static const uint16_t EDGE[NB + 1] = { 0, 4, 8, 12, 16, 20, 24, 28, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 448, 512, 640, 768, 896, 1024, 1280, 1536, 1792, 2048 };

/* the bands of a block of 2048 >> m: at least 4 values each */
static int st_bands(int m, uint16_t *e)
{
    int n = 0; e[0] = 0;
    for (int i = 1; i <= NB; i++) { int k = EDGE[i] >> m; if (k - e[n] >= 4) e[++n] = (uint16_t)k; }
    return n;
}
/* log2 in 1/16, v >= 1, by lines */
static int st_log(int v) { int l = 31 - __builtin_clz((unsigned)v); return 16 * l + (l >= 4 ? (v >> (l - 4)) - 16 : (v << (4 - l)) - 16); }
/* each band's step in 1/16 of 1.5 dB, from the levels alone: `off` under the loudest around, that one's reach falling by `slope` (1.5 dB) an octave
 * up, 2.5 times that an octave down; never under `least` */
static void st_steps(const uint8_t *lv, int n, int m, const uint16_t *e, int least, int off, int slope, int16_t *o)
{
    for (int b = 0; b < n; b++) {
        int top = -9999, cb = st_log(((e[b] + e[b + 1]) << m) / 2 + 32);
        for (int j = 0; j < n; j++) {
            int d = cb - st_log(((e[j] + e[j + 1]) << m) / 2 + 32), v = 16 * lv[j] - (d > 0 ? d * slope : -d * slope * 5 / 2);
            if (v > top) top = v;
        }
        top -= 16 * off; o[b] = (int16_t)(top > 16 * least ? top : 16 * least);
    }
}
static float st_amp(int v16) { return gb_exp2((float)v16 * (1.0f / 64.0f)); }   /* 1/16 of 1.5 dB to a gain */
/* where a value's odds are read: the two before it in this block, the three round it in the one before */
static int st_near(const uint8_t *q, const uint8_t *q0, int k, int m)
{
    int pk = k << m, c = (k > 0 ? 4 * q[k - 1] : 0) + (k > 1 ? 2 * q[k - 2] : 0) + (pk ? q0[pk - 1] : 0) + 2 * q0[pk] + q0[pk + 1];
    return c < 3 ? c : c < 5 ? 3 : c < 7 ? 4 : c < 10 ? 5 : c < 14 ? 6 : c < 20 ? 7 : c < 32 ? 8 : 9;
}
static int st_over(int r16) { int v = r16 / 24; return v > 8 ? 8 : v; }   /* the band's level over its step */
/* the level expected of band b, which starts at `at` (2048's grid): between the band under it and the block before */
static int st_guess(const swork *w, const uint8_t *lv, int b, int at)
{
    int j = 0; while (j < w->pn - 1 && w->pat[j + 1] <= at) j++;
    int was = w->pn ? w->pe[j] : 8;
    return b ? (w->pn ? (was + lv[b - 1]) / 2 : lv[b - 1]) : was;
}
static void st_after(swork *w, int n, int m, const uint16_t *e, const uint8_t *lv)
{
    w->pn = n;
    for (int b = 0; b < n; b++) { w->pat[b] = (uint16_t)(e[b] << m); w->pe[b] = lv[b]; }
    for (int k = 0; k < SF; k++) w->q0[k] = w->q[k >> m];
    w->q0[SF] = w->q0[SF - 1];
}
/* the transform (MDCT): its core, a DCT-IV of n through a complex FFT of n / 2; its own inverse */
static float st_sin(float t) { t -= (float)(int)t; return gb_sin1(t < 0.0f ? t + 1.0f : t); }   /* (t in turns) */
static void st_turn(float *re, float *im, float t) { float c = st_sin(t + 0.25f), s = st_sin(t), r = *re * c - *im * s; *im = *re * s + *im * c; *re = r; }
static void st_dct(swork *w, int n)
{
    float *x = w->x, *re = w->re, *im = w->im; const int h = n / 2;
    for (int i = 0; i < h; i++) { re[i] = x[2 * i]; im[i] = x[n - 1 - 2 * i]; st_turn(&re[i], &im[i], 1.0f - (float)(4 * i + 1) / (float)(8 * n)); }
    for (int i = 1, j = 0; i < h; i++) {
        int b = h >> 1; for (; j & b; b >>= 1) j ^= b;
        j ^= b;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int l = 2; l <= h; l <<= 1)
        for (int k = 0; k < l / 2; k++) {
            float t = 1.0f - (float)k / (float)l, c = st_sin(t + 0.25f), s = st_sin(t);
            for (int i = k; i < h; i += l) {
                int j = i + l / 2; float r = re[j] * c - im[j] * s, q = re[j] * s + im[j] * c;
                re[j] = re[i] - r; im[j] = im[i] - q; re[i] += r; im[i] += q;
            }
        }
    const float g = gb_exp2(0.5f * (float)(__builtin_ctz((unsigned)n) - 1)) * 2.0f / (float)n;   /* sqrt(2 / n) */
    for (int k = 0; k < h; k++) { st_turn(&re[k], &im[k], 1.0f - (float)(4 * k + 1) / (float)(8 * n)); x[2 * k] = g * re[k]; x[n - 1 - 2 * k] = -g * im[k]; }
}
static float st_win(int i, int n) { float s = st_sin(0.25f * ((float)i + 0.5f) / (float)n); return st_sin(0.25f * s * s); }   /* a slope of n, up */
/* the gain of value i (0 .. 2h - 1) of a block of h whose slopes are l and r long */
static float st_edge(int i, int h, int l, int r)
{
    int a = i - (h / 2 - l / 2), b = i - (3 * h / 2 - r / 2);
    if (a < 0 || b >= r) return 0.0f;
    return a < l ? st_win(a, l) : b >= 0 ? st_win(r - 1 - b, r) : 1.0f;
}
/* the block in w->x (its spectrum) added to the sound, from at (in acc) */
static void st_add(swork *w, int at, int h, int l, int r)
{
    st_dct(w, h);
    for (int i = h / 2 - l / 2; i < 3 * h / 2 + r / 2; i++) {
        float v = i < h / 2 ? w->x[i + h / 2] : i < 3 * h / 2 ? -w->x[3 * h / 2 - 1 - i] : -w->x[i - 3 * h / 2];
        w->acc[at - h / 2 + i] += v * st_edge(i, h, l, r);
    }
}
static float st_lb(float x)                 /* log2, to 0.01, x > 0 */
{
    union { float f; uint32_t u; } v = { x }; const int e = (int)(v.u >> 23) - 127; v.u = (v.u & 0x7FFFFFu) | 0x3F800000u;
    return (float)e + (v.f - 1.0f) * (1.3465f - 0.3465f * v.f);
}
static float st_noise(swork *w) { w->rnd = w->rnd * 1664525u + 1013904223u; return (float)(int32_t)w->rnd * (1.0f / 2147483648.0f); }
static float st_value(int v, float step) { return ((float)v - (v == 1 ? 0.09f : 0.06f)) * step; }   /* (a bit under: where the values that gave v mostly are) */

/* the odds: a new sound's; one bit's after it was b */
static void st_new(smodel *m) { sbit *p = (sbit *)(void *)m; for (uint32_t i = 0; i < sizeof *m / sizeof *p; i++) p[i].a = p[i].b = 32768; }
static uint32_t st_odds(const sbit *p) { uint32_t q = ((uint32_t)p->a + p->b) >> 1; return q < 64u ? 64u : q > 65472u ? 65472u : q; }
static void st_learn(sbit *p, int b)
{
    if (b) { p->a = (uint16_t)(p->a - (p->a >> 4)); p->b = (uint16_t)(p->b - (p->b >> 7)); }
    else { p->a = (uint16_t)(p->a + ((65535 - p->a) >> 4)); p->b = (uint16_t)(p->b + ((65535 - p->b) >> 7)); }
}
#ifndef MKSTARTER
/* ---- the reading */
__asm__(".pushsection .starter_bin,\"a\"\n.balign 4\n.globl starter_bin\nstarter_bin:\n.incbin \"assets/starter.bin\"\n.popsection\n");
extern const uint8_t starter_bin[];
static void st_shift(swork *w) { while (w->range < 1u << 24) { w->range <<= 8; w->code = w->code << 8 | *w->p++; } }
static int st_bit(swork *w, sbit *p)
{
    uint32_t r = (w->range >> 16) * st_odds(p); int b = w->code >= r;
    if (b) { w->code -= r; w->range -= r; } else w->range = r;
    st_learn(p, b); st_shift(w);
    return b;
}
static int st_half(swork *w) { w->range >>= 1; int b = w->code >= w->range; if (b) w->code -= w->range; st_shift(w); return b; }   /* an even bit */
static void st_block(swork *w, int m, const uint8_t *set)
{
    uint16_t e[NB + 1]; uint8_t lv[NB]; int16_t step[NB]; const int n = st_bands(m, e);
    for (int b = 0; b < n; b++) {
        int c = b ? 1 : 0, d = 0;
        if (st_bit(w, &w->m.more[c][0])) { int s = st_bit(w, &w->m.sign[c]); for (d = 1; d < 90 && st_bit(w, &w->m.more[c][d < 20 ? d : 20]); d++) { } if (s) d = -d; }
        d += st_guess(w, lv, b, e[b] << m); lv[b] = (uint8_t)(d < 0 ? 0 : d);
    }
    st_steps(lv, n, m, e, set[0], set[1], set[2], step);
    for (int k = 0; k < SF; k++) w->q[k] = 0;
    for (int b = 0; b < n; b++) {
        const int over = 16 * lv[b] - step[b]; const float s = 3.46f * st_amp(step[b]), hiss = 1.73f * st_amp(16 * lv[b]); float left = (float)(e[b + 1] - e[b]) * hiss * hiss; int zeros = 0;
        for (int k = e[b]; k < e[b + 1]; k++) {
            if (!lv[b]) { w->x[k] = 0.0f; continue; }
            if (over < 16) { w->x[k] = st_noise(w) * hiss; continue; }     /* (a band under what is heard round it: its level alone) */
            int c = st_near(w->q, w->q0, k, m), o = st_over(over), v = 0;
            if (st_bit(w, &w->m.nz[c][o])) {
                v = 1;
                if (st_bit(w, &w->m.two[c][o])) {
                    v = 2;
                    if (st_bit(w, &w->m.three[c][o])) {
                        for (v = 3; v < 17 && st_bit(w, &w->m.up[v - 3]); v++) { }
                        if (v == 17) { int l = 0, z = 1; while (l < 15 && st_half(w)) l++; while (l--) z = 2 * z + st_half(w); v = 16 + z; }
                    }
                }
            }
            w->q[k] = (uint8_t)(v < 255 ? v : 255);
            w->x[k] = !v ? 0.0f : st_half(w) ? -st_value(v, s) : st_value(v, s);
            zeros += !v; left -= 3.0f * w->x[k] * w->x[k];
        }
        if (left <= 0.0f || !lv[b] || over < 16) continue;
        /* what the band's level still lacks: a hiss where it was rounded to nothing, then a bit more of it all (2 dB at most) */
        const float all = (float)(e[b + 1] - e[b]) * hiss * hiss; float a = 0.0f;
        if (zeros) { const float most = 0.3f * s; a = left / (float)zeros; if (a > most * most) a = most * most; left -= a * (float)zeros; a = gb_exp2(0.5f * st_lb(a)); }
        const float g = left > 0.0f ? gb_minf(gb_exp2(0.5f * st_lb(all / (all - left))), 1.26f) : 1.0f;
        for (int k = e[b]; k < e[b + 1]; k++) w->x[k] = g * (w->q[k] ? w->x[k] : st_noise(w) * a);
    }
    st_after(w, n, m, e, lv);
}
/* ---- to the pool */
static uint32_t st16(const uint8_t *b) { return b[0] | (uint32_t)b[1] << 8; }
static uint32_t st32(const uint8_t *b) { return st16(b) | st16(b + 2) << 16; }
static void st_out(swork *w, const uint8_t *b, uint32_t n)       /* the data's bytes, by pages */
{
    w->crc = crc32_ieee(w->crc, b, n);
    while (n--) { w->page[w->at++ & 255u] = *b++; if (!(w->at & 255u) && !w->bad) w->bad = w->put(w->at - 256u, w->page); }
}
static void st_none(swork *w, uint32_t upto) { static const uint8_t z; while (w->at < upto) st_out(w, &z, 1); }
static void st_group(swork *w, uint32_t n) { st_out(w, w->g, curves_group(w->w, n, w->s, w->g)); w->wn = 0; }
static void st_samples(swork *w, int i, int upto)                /* acc's, whole numbers: groups of 256 along the curves */
{
    for (; i < upto; i++) {
        float v = w->acc[i] + (w->acc[i] < 0.0f ? -0.5f : 0.5f);
        w->w[w->wn++] = (int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int)v);
        if (w->wn == 256u) st_group(w, 256u);
    }
}
/* a sound's bytes: all it takes here (u32), a slot's header (32 bytes and 28 a zone, its CRC left out), the sheet of a kit (160, if the header says so),
 * three settings a zone (st_steps), then the bits of all its zones in one go */
static const uint8_t *st_at(int i) { const uint8_t *b = starter_bin; while (i-- > 0) b += st32(b); return b; }
uint32_t starter_size(int i) { return 512u + st32(st_at(i) + 4 + 16); }
static int st_size(swork *w) { int m = 0; while (m < 5 && st_bit(w, &w->m.size[m])) m++; return m; }
int starter_give(int i, void *mem, int (*put)(uint32_t off, const uint8_t *page))
{
    swork *w = mem; const uint8_t *b = st_at(i) + 4, *z = b + 32; const uint32_t len = st32(b + 16); const int nz = b[6];
    const uint8_t *sheet = z + 28 * nz, *set = sheet + (b[24] == 'K' ? 160 : 0);
    for (uint32_t k = 0; k < sizeof *w; k++) ((uint8_t *)mem)[k] = 0;
    st_new(&w->m); w->put = put; w->at = 512u; w->rnd = 1;
    w->p = set + 3 * nz; w->range = ~0u; for (int k = 0; k < 5; k++) w->code = w->code << 8 | *w->p++;
    for (int k = 0; k < 32 + 28 * nz; k++) (k < 256 ? w->first : w->page)[k & 255] = b[k];
    w->bad = put(256u, w->page);
    for (int k = 0; k < nz && !w->bad; k++, set += 3) {          /* a zone: its place, its frames */
        const int n = (int)st32(z + 28 * k + 4), nf = (n + SF - 1) / SF;
        st_none(w, 512u + st32(z + 28 * k));
        w->pn = 0; w->s[0] = w->s[1] = 0;
        for (int j = 0; j <= SF; j++) w->q0[j] = 0;
        for (int j = 0; j < 2 * SF; j++) w->acc[j] = 0.0f;
        for (int f = 0, was = 0, now = st_size(w), next; f < nf && !w->bad; f++, was = SF >> now, now = next) {
            next = f < nf - 1 ? st_size(w) : -1;                 /* (its last slope is its neighbour's too) */
            const int h = SF >> now, last = next < 0 ? 0 : SF >> next;
            for (int j = 0; j < 1 << now; j++) {
                int l = j ? h : was, r = j < (1 << now) - 1 ? h : last;
                st_block(w, now, set);
                st_add(w, SF / 2 + j * h, h, l < h ? l : h, r < h ? r : h);
            }
            st_samples(w, f ? 0 : SF / 2, next < 0 ? SF / 2 + n - f * SF : SF);
            for (int j = 0; j < SF; j++) { w->acc[j] = w->acc[j + SF]; w->acc[j + SF] = 0.0f; }
        }
        if (w->wn) st_group(w, w->wn);
    }
    if (b[24] == 'K') { st_none(w, 512u + len - 160u); st_out(w, sheet, 160u); }   /* (its cells' sheet: the data's end) */
    if (w->bad || w->at != 512u + len) return -1;
    for (int k = 0; k < 4; k++) w->first[20 + k] = (uint8_t)(w->crc >> 8 * k);
    st_none(w, (w->at + 255u) & ~255u);
    return w->bad || put(0, w->first) ? -1 : 0;
}
#endif
