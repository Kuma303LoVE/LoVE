/* SPDX-License-Identifier: GPL-3.0-only
 * Writes assets/starter.bin, the sounds DUST comes with (app/starter.c reads it), from slots as the web editor sends them (engine/sample.h).
 *   gcc -O2 -o build/mkstarter tools/mkstarter.c -lm && build/mkstarter assets/starter.bin SLOT:SETTINGS ...
 *   SETTINGS: three numbers a zone, LEAST/OFF/SLOPE (app/starter.c st_steps), zones apart by commas
 * How a sound is kept: frames of 2048 samples, each one block or up to 32 equal ones (short round an attack, so what is lost does not spread before it);
 * a block's spectrum in bands, each its level (1.5 dB), and from the levels alone the step its values are rounded to: rough where a louder band beside it
 * covers what is lost, and a band all covered is only its level, filled with noise. Then a range coder, the odds of each bit learnt on the way.
 * Checked on the way out: the reader gives the slots back, the sizes the same. */
#define MKSTARTER
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../app/starter.c"
const int16_t smp_curve[16][2] = { { 0, 0 }, { -85, -21 }, { -73, -39 }, { -33, -20 }, { -9, -26 }, { 0, 63 }, { 33, 29 }, { 37, 9 },
    { 41, -36 }, { 72, -41 }, { 81, -17 }, { 100, -54 }, { 114, -64 }, { 119, -59 }, { 127, -64 }, { 128, -64 } };   /* engine/sample.c's */
float gb_exp2(float x) { return gb_exp2f(x); }
float gb_sin1(float t) { return gb_sin_turn(t); }
uint32_t crc32_ieee(uint32_t c, const void *d, uint32_t n) { (void)d; (void)n; return c; }

/* the bits' writer */
static uint8_t out[1 << 20]; static int on; static uint64_t low; static uint32_t range; static int held, nheld;
static void shift_low(void)
{
    if ((uint32_t)low < 0xFF000000u || low >> 32) { int c = held; do { out[on++] = (uint8_t)(c + (int)(low >> 32)); c = 0xFF; } while (--nheld); held = (int)(low >> 24 & 255); }
    nheld++; low = (low & 0x00FFFFFFu) << 8;
}
static void norm(void) { while (range < 1u << 24) { range <<= 8; shift_low(); } }
static void bit(sbit *p, int b) { uint32_t r = (range >> 16) * st_odds(p); if (b) { low += r; range -= r; } else range = r; st_learn(p, b); norm(); }
static void half(int b) { range >>= 1; if (b) low += range; norm(); }

static swork W; static float X[1 << 20]; static int N;             /* the zone's samples */
static void spectrum(int at, int h, int l, int r)                  /* the block at `at` into W.x */
{
    float w[2 * SF];
    for (int i = 0; i < 2 * h; i++) { int t = at - h / 2 + i; w[i] = t >= 0 && t < N ? X[t] * st_edge(i, h, l, r) : 0.0f; }
    for (int i = 0; i < h / 2; i++) { W.x[i] = -w[3 * h / 2 - 1 - i] - w[3 * h / 2 + i]; W.x[h / 2 + i] = w[i] - w[h - 1 - i]; }
    st_dct(&W, h);
}
static void levels(int n, const uint16_t *e, uint8_t *lv)
{
    for (int b = 0; b < n; b++) { double s = 0; for (int k = e[b]; k < e[b + 1]; k++) s += W.x[k] * W.x[k]; int v = (int)floor(4 * log2(sqrt(s / (e[b + 1] - e[b])) + 1e-9) + 0.5); lv[b] = (uint8_t)(v < 0 ? 0 : v); }
}
static double cost(int m, const uint8_t *set)                      /* about how many bits the block in W.x takes */
{
    uint16_t e[NB + 1]; uint8_t lv[NB]; int16_t st[NB]; int n = st_bands(m, e); double c = 2 * n; levels(n, e, lv); st_steps(lv, n, m, e, set[0], set[1], set[2], st);
    for (int b = 0; b < n; b++) if (lv[b] && 16 * lv[b] - st[b] >= 16) for (int k = e[b]; k < e[b + 1]; k++) c += 1.2 * log2(1 + pow(fabs(W.x[k]) / (3.46 * st_amp(st[b])) * 1.6, 2));
    return c;
}
static void put_size(int m) { for (int j = 0; j < m; j++) bit(&W.m.size[j], 1); if (m < 5) bit(&W.m.size[m], 0); }
static void put_block(int m, const uint8_t *set)
{
    uint16_t e[NB + 1]; uint8_t lv[NB]; int16_t st[NB]; const int n = st_bands(m, e); levels(n, e, lv);
    for (int b = 0; b < n; b++) {
        int c = b ? 1 : 0, d = lv[b] - st_guess(&W, lv, b, e[b] << m), a = abs(d);
        bit(&W.m.more[c][0], d != 0); if (!d) continue;
        bit(&W.m.sign[c], d < 0); for (int i = 1; i < a; i++) bit(&W.m.more[c][i < 20 ? i : 20], 1);
        bit(&W.m.more[c][a < 20 ? a : 20], 0);
    }
    st_steps(lv, n, m, e, set[0], set[1], set[2], st); memset(W.q, 0, sizeof W.q);
    for (int b = 0; b < n; b++) {
        int over = 16 * lv[b] - st[b]; if (!lv[b] || over < 16) continue;
        for (int k = e[b]; k < e[b + 1]; k++) {
            int v = (int)(fabsf(W.x[k]) / (3.46f * st_amp(st[b])) + 0.42f), c = st_near(W.q, W.q0, k, m), o = st_over(over);
            bit(&W.m.nz[c][o], v > 0);
            if (v > 0) bit(&W.m.two[c][o], v > 1);
            if (v > 1) bit(&W.m.three[c][o], v > 2);
            if (v > 2) { for (int i = 3; i < v && i < 17; i++) bit(&W.m.up[i - 3], 1); if (v < 17) bit(&W.m.up[v - 3], 0); else { int z = v - 16, l = 31 - __builtin_clz((unsigned)z); for (int j = 0; j < l; j++) half(1); if (l < 15) half(0); while (l--) half(z >> l & 1); } }
            if (v) half(W.x[k] < 0);
            W.q[k] = (uint8_t)(v < 255 ? v : 255);
        }
    }
    st_after(&W, n, m, e, lv);
}
static int frame_size(int f, const uint8_t *set)                   /* the cheapest; at an attack, blocks of 128 at most */
{
    int from = 0, best = 0; double quiet = 1, least = 1e30;
    for (int u = -8; u < SF / 64; u++) {
        double e = 1; for (int k = 0; k < 64; k++) { int t = f * SF + u * 64 + k; if (t >= 0 && t < N) e += X[t] * X[t]; }
        e /= 64; if (u >= 0 && e > 12 * quiet && e > 900 && (f || u > 1)) from = 4;
        quiet = 0.75 * quiet + 0.25 * e; if (e < quiet) quiet = 0.8 * quiet + 0.2 * e;
    }
    for (int m = from; m < 6; m++) { double c = 0; int h = SF >> m; for (int j = 0; j < 1 << m; j++) { int at = f * SF + j * h; spectrum(at, h, at ? h : 0, h); c += cost(m, set); } if (c < least) { least = c; best = m; } }
    return best;
}
int main(int argc, char **argv)
{
    static uint8_t slot[1 << 19]; FILE *o = argc > 2 ? fopen(argv[1], "wb") : 0; int all = 0; if (!o) { fprintf(stderr, "mkstarter OUT SLOT:SETTINGS ...\n"); return 2; }
    for (int a = 2; a < argc; a++) {
        char *s = strrchr(argv[a], ':'); if (!s) return 2;
        *s++ = 0; FILE *f = fopen(argv[a], "rb"); if (!f) { perror(argv[a]); return 1; }
        size_t got = fread(slot, 1, sizeof slot, f); fclose(f);
        const int nz = slot[6], kit = !memcmp(slot + 24, "KCEL", 4); uint32_t len; memcpy(&len, slot + 16, 4);
        if (memcmp(slot, "FSMP\2", 5) || !nz || nz > 16 || got < 512 + len) { fprintf(stderr, "%s: not a slot\n", argv[a]); return 1; }
        uint8_t head[4 + 480 + 160 + 48]; int n = 4; memset(slot + 20, 0, 4);
        memcpy(head + n, slot, 32 + 28 * nz); n += 32 + 28 * nz;
        if (kit) { memcpy(head + n, slot + 512 + len - 160, 160); n += 160; }
        uint8_t *set = head + n; for (int k = 0; k < 3 * nz; k++) { set[k] = (uint8_t)strtol(s, &s, 10); if (*s) s++; } n += 3 * nz;
        memset(&W, 0, sizeof W); st_new(&W.m); on = 0; low = 0; range = ~0u; held = 0; nheld = 1;
        for (int k = 0; k < nz; k++, set += 3) {
            const uint32_t *z = (const uint32_t *)(void *)(slot + 32 + 28 * k); const uint8_t *d = slot + 512 + z[0]; int y1 = 0, y2 = 0, was = on; N = (int)z[1];
            for (int i = 0; i < N; i++) { const uint8_t *g = d + i / 256 * 140; int h = g[4 + i / 32 % 8], c = g[12 + i % 256 / 2] >> 4 * (i & 1) & 15;
                int y = (y1 * smp_curve[h >> 4][0] + y2 * smp_curve[h >> 4][1] + (c > 7 ? c - 16 : c) * (64 << (h & 15))) >> 6; y2 = y1; y1 = y; X[i] = (float)y; }
            int nf = (N + SF - 1) / SF, *size = malloc(sizeof(int) * (size_t)(nf + 1)); for (int j = 0; j < nf; j++) size[j] = frame_size(j, set);
            W.pn = 0; memset(W.q0, 0, sizeof W.q0); put_size(size[0]);
            for (int j = 0; j < nf; j++) {
                int m = size[j], h = SF >> m, l0 = j ? SF >> size[j - 1] : 0, r0 = j < nf - 1 ? SF >> size[j + 1] : 0; if (j < nf - 1) put_size(size[j + 1]);
                for (int i = 0; i < 1 << m; i++) { int l = i ? h : l0, r = i < (1 << m) - 1 ? h : r0; spectrum(j * SF + i * h, h, l < h ? l : h, r < h ? r : h); put_block(m, set); }
            }
            free(size); printf("  %-8.8s %2d: %6d samples, %5d bytes\n", (char *)slot + 8, k + 1, N, on - was);
        }
        for (int i = 0; i < 5; i++) shift_low();
        while ((n + on) & 3) out[on++] = 0;
        uint32_t t = (uint32_t)(n + on); memcpy(head, &t, 4); fwrite(head, 1, (size_t)n, o); fwrite(out, 1, (size_t)on, o); all += (int)t;
    }
    fclose(o); printf("%s: %d bytes\n", argv[1], all); return 0;
}
