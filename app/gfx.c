/* SPDX-License-Identifier: GPL-3.0-only
 * Drawing into one tile (gfx.h). Written for this project. */
#include "gfx.h"
#include "../core/gb.h"

static uint16_t *T;
static int TX, TY, TW, TH;
#define IW (GFX_SW + 2)
static int16_t INK[GFX_TH * IW] GB_LOWRAM;               /* the shape under way (below); nothing in it between two */

static uint32_t *SG;                                     /* the signatures being made (gfx_sign); 0: drawing */

void gfx_target(uint16_t *px, int x, int y, int w, int h)
{
    if (!T) for (int i = 0; i < GFX_TH * IW; i++) INK[i] = 0;
    T = px; TX = x; TY = y; TW = w; TH = h; SG = 0;
}
void gfx_tile(int *x, int *y, int *w, int *h) { *x = TX; *y = TY; *w = TW; *h = TH; }
int gfx_visible(int x, int y, int w, int h) { return x < TX + TW && x + w > TX && y < TY + TH && y + h > TY; }

/* ---------------------------------------------------------------- what changed: a thing's mark in the signature of each cell its box
 * touches, with the part of the box in that cell */
void gfx_sign(uint32_t *sig) { SG = sig; TX = TY = 0; TW = GFX_W; TH = GFX_H; for (int i = 0; i < GFX_NC; i++) sig[i] = 1; }
static inline uint32_t mark(uint32_t h, uint32_t v) { h = (h ^ v) * 0x9E3779B1u; return h ^ h >> 15; }
static uint32_t at_mark(int x, int y) { return mark(1u, (uint32_t)x ^ (uint32_t)y << 16); }   /* (every mark begins so: two raw values in one would cancel) */
typedef uint32_t __attribute__((may_alias)) word;
uint32_t gfx_mark(uint32_t h, const void *p, int n) { for (const word *w = p; n--; ) h = mark(h, *w++); return h; }
static void sign(int x0, int y0, int x1, int y1, uint32_t k)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > GFX_W) x1 = GFX_W;
    if (y1 > GFX_H) y1 = GFX_H;
    if (x0 >= x1 || y0 >= y1) return;
    for (int y = y0, r = y0 / GFX_CH, b; y < y1; y = b, r++) {
        b = (r + 1) * GFX_CH; if (b > y1) b = y1;
        for (int x = x0, i = x0 / GFX_CW, a; x < x1; x = a, i++) {
            a = (i + 1) * GFX_CW; if (a > x1) a = x1;
            uint32_t *s = &SG[r * GFX_NX + i]; *s = mark(mark(*s, (uint32_t)(x | a << 8 | y << 16) | (uint32_t)b << 24), k);
        }
    }
}

static inline __attribute__((always_inline)) uint16_t mix(uint16_t bg, uint16_t fg, unsigned a)
{
    uint32_t b = (bg | (uint32_t)bg << 16) & 0x07E0F81Fu, f = (fg | (uint32_t)fg << 16) & 0x07E0F81Fu;
    uint32_t r = ((((f - b) * a) >> 5) + b) & 0x07E0F81Fu;
    return (uint16_t)(r | r >> 16);
}
uint16_t gfx_mix(uint16_t bg, uint16_t fg, unsigned a) { return mix(bg, fg, a); }
void gfx_fill_a(int x, int y, uint16_t c, unsigned a)    /* a 0..32, (x, y) on the screen */
{
    if (x < TX || x >= TX + TW || y < TY || y >= TY + TH || !a) return;
    if (SG) { sign(x, y, x + 1, y + 1, c | a << 16); return; }
    uint16_t *p = &T[(y - TY) * TW + (x - TX)];
    *p = a >= 32 ? c : mix(*p, c, a);
}
void gfx_fill(int x, int y, int w, int h, uint16_t c)    /* (two pixels at a time, eight a turn: most of a screen is this) */
{
    if (SG) { sign(x, y, x + w, y + h, c); return; }
    int x0 = x > TX ? x : TX, y0 = y > TY ? y : TY;
    int x1 = x + w < TX + TW ? x + w : TX + TW, y1 = y + h < TY + TH ? y + h : TY + TH;
    if (x1 <= x0) return;
    for (uint16_t *r = &T[(y0 - TY) * TW + (x0 - TX)]; y0 < y1; y0++, r += TW) {
        uint16_t *p = r; int n = x1 - x0;
        if ((uintptr_t)p & 2u) { *p++ = c; n--; }
        word *q = (word *)p; uint32_t cc = c * 0x10001u;
        for (; n > 7; n -= 8, q += 4) q[0] = q[1] = q[2] = q[3] = cc;
        for (; n > 1; n -= 2) *q++ = cc;
        if (n) *(uint16_t *)q = c;
    }
}
static void gfx_frame(int x, int y, int w, int h, int t, uint16_t c)   /* an outline t px thick, inside the box */
{
    gfx_fill(x, y, w, t, c); gfx_fill(x, y + h - t, w, t, c);
    gfx_fill(x, y + t, t, h - 2 * t, c); gfx_fill(x + w - t, y + t, t, h - 2 * t, c);
}
/* rounded corners: how much of each pixel a quarter disc covers (0..32), its top left corner, radius 1 to RMAX one after the other */
#define RMAX 6
static const uint8_t COV[91] = {
    26,12,30,30,32,0,18,30,18,32,32,30,32,32,0,6,22,32,6,30,32,32,22,32,32,32,32,32,32,32,
    0,0,10,24,32,0,20,32,32,32,10,32,32,32,32,24,32,32,32,32,32,32,32,32,32,0,0,0,14,26,
    32,0,2,26,32,32,32,0,26,32,32,32,32,14,32,32,32,32,32,26,32,32,32,32,32,32,32,32,32,32,
    32,
};
/* the corners of the box: covered by radius r, less that of radius r2 (0: none) */
static void corners(int x, int y, int w, int h, int r, int r2, uint16_t c)
{
    if (SG) { sign(x, y, x + w, y + h, mark(mark(at_mark(x, y), (uint32_t)w ^ (uint32_t)h << 16), c | (uint32_t)(r | r2 << 4) << 16)); return; }
    const uint8_t *a = COV + (r - 1) * r * (2 * r - 1) / 6, *b = COV + (r2 - 1) * r2 * (2 * r2 - 1) / 6;
    int d = r - r2;                                      /* the inner disc's corner is d px in */
    for (int k = 0; k < 4; k++) {
        int ox = k & 1 ? x + w - r : x, oy = k & 2 ? y + h - r : y;
        if (!gfx_visible(ox, oy, r, r)) continue;
        for (int j = 0; j < r; j++) for (int i = 0; i < r; i++) {
            int ci = k & 1 ? r - 1 - i : i, cj = k & 2 ? r - 1 - j : j;   /* mirrored to the top left */
            int v = a[cj * r + ci];
            if (r2 && ci >= d && cj >= d) v -= b[(cj - d) * r2 + (ci - d)];
            if (v > 0) gfx_fill_a(ox + i, oy + j, c, (unsigned)v);
        }
    }
}
void gfx_rfill(int x, int y, int w, int h, int r, uint16_t c)
{
    if (!gfx_visible(x, y, w, h)) return;
    if (r > RMAX) r = RMAX;
    gfx_fill(x + r, y, w - 2 * r, h, c);
    gfx_fill(x, y + r, r, h - 2 * r, c); gfx_fill(x + w - r, y + r, r, h - 2 * r, c);
    corners(x, y, w, h, r, 0, c);
}
void gfx_rframe(int x, int y, int w, int h, int r, int t, uint16_t c)
{
    if (!gfx_visible(x, y, w, h)) return;
    if (r > RMAX) r = RMAX;
    if (r <= t) { gfx_frame(x, y, w, h, t, c); return; }
    gfx_fill(x + r, y, w - 2 * r, t, c); gfx_fill(x + r, y + h - t, w - 2 * r, t, c);
    gfx_fill(x, y + r, t, h - 2 * r, c); gfx_fill(x + w - t, y + r, t, h - 2 * r, c);
    corners(x, y, w, h, r, r - t, c);
}

/* ---------------------------------------------------------------- shapes in vectors
 * A pixel is lit as much as the shape covers it, worked out, not sampled: each edge leaves in the pixels it crosses what it uncovers
 * to their right, and a row's running sum is what is inside. Only the tile's rows */
static int SX, SW, SY, SE, R0, R1;                       /* the box: from the left, wide; its rows in the tile, those with something */
static int box(int x, int y, int w, int h)               /* a shape begun, in this box; 0: not in the tile */
{
    if (!gfx_visible(x, y, w, h)) return 0;
    SX = x; SW = w < GFX_SW ? w : GFX_SW; SY = y > TY ? y : TY; SE = y + h < TY + TH ? y + h : TY + TH; R0 = SE; R1 = SY;
    return 1;
}
static void edge(int x0, int y0, int x1, int y1)         /* its edges one after the other, in 1/256 px */
{
    int s = 0, y, end, g = 0, k = 0, w = SW * 256;
    if (y0 > y1) { y = y0; y0 = y1; y1 = y; y = x0; x0 = x1; x1 = y; s = -1; }
    y = y0 > SY * 256 ? y0 : SY * 256; end = y1 < SE * 256 ? y1 : SE * 256;
    if (y >= end) return;
    if (y >> 8 < R0) R0 = y >> 8;
    if ((end + 255) >> 8 > R1) R1 = (end + 255) >> 8;
    if (x0 != x1) { g = (x1 - x0) * 256 / (y1 - y0); k = (y1 - y0) * 256 / (x1 > x0 ? x1 - x0 : x0 - x1); }   /* across a row; down for a pixel across */
    int a = x0 - SX * 256 + ((y - y0) * g >> 8), b;
    for (int16_t *row = INK + ((y >> 8) - TY) * IW; y < end; row += IW, a = b) {
        int h = 256 - (y & 255); if (h > end - y) h = end - y;
        y += h; b = a + (h * g >> 8);
        int l = a < b ? a : b, r = a < b ? b : a;
        for (int last = 0; !last; ) {                    /* (the pixels it crosses) */
            int e = r, q = h;
            last = (unsigned)(l ^ r) < 256u;
            if (!last) { e = (l | 255) + 1; q = (e - l) * k >> 8; if (q > h) q = h; }
            int x = (l + e) >> 1, v = (q ^ s) - s; x = x < 0 ? 0 : x > w ? w : x;
            int u = v * (x & 255) >> 8; int16_t *p = row + (x >> 8);   /* (what it uncovers: from here in this pixel, all of the next) */
            p[0] = (int16_t)(p[0] + v - u); p[1] = (int16_t)(p[1] + u);
            h -= q; l = e;
        }
    }
}
static void ink(uint16_t c)
{
    for (int y = R0; y < R1; y++) {
        int16_t *k = INK + (y - TY) * IW; uint16_t *p = &T[(y - TY) * TW]; int v = 0, a = 0;
        for (int x = SX - TX, e = x + SW + 2; x < e; x++, k++) {
            if (*k) { v += *k; *k = 0; a = ((v < 0 ? -v : v) + 4) >> 3; }
            if (a && (unsigned)x < (unsigned)TW) p[x] = a > 31 ? c : mix(p[x], c, (unsigned)a);
        }
    }
}
void gfx_shape(const int16_t *p, int n, int x, int y, uint16_t c)
{
    if (SG) { uint32_t k = mark(at_mark(x, y), c); for (int i = 2; i < 2 * n + 2; i++) k = mark(k, (uint32_t)p[i]); sign(x, y, x + p[0], y + p[1], k); return; }
    if (!box(x, y, p[0], p[1])) return;
    for (int i = 0; i < n; i++) { const int16_t *a = p + 2 + 2 * i, *b = p + 2 + 2 * (i + 1 < n ? i + 1 : 0); edge((x * 16 + a[0]) * 16, (y * 16 + a[1]) * 16, (x * 16 + b[0]) * 16, (y * 16 + b[1]) * 16); }
    ink(c);
}
float gfx_sin(float t)                                   /* (a parabola, corrected) */
{
    t -= (float)(int)t; if (t < 0.0f) t += 1.0f;
    float x = t < 0.5f ? 2.0f * t : 2.0f * t - 1.0f, y = 4.0f * x * (1.0f - x);
    y = 0.225f * (y * y - y) + y; return t < 0.5f ? y : -y;
}
void gfx_ring(int cx, int cy, int r, int t, float from, float to, uint16_t c)
{
    if (SG) {
        union { float f; uint32_t u; } a, b; a.f = from; b.f = to; int x = (cx - r) >> 1, y = (cy - r) >> 1;
        sign(x, y, x + r + 2, y + r + 2, mark(mark(mark(at_mark(cx, cy), a.u), b.u), c | (uint32_t)(r | t << 8) << 16)); return;
    }
    if (!box((cx - r) >> 1, (cy - r) >> 1, r + 2, r + 2)) return;
    int n = 1 + (int)((to - from) * 24.0f), px = 0, py = 0, bx = 0, by = 0;
    for (int i = 0; i < 2 * n + 2; i++) {                /* out along its outside, back along its inside */
        float a = from + (to - from) * (float)(i <= n ? i : 2 * n + 1 - i) / (float)n, R = 128.0f * (float)(i <= n ? r : r - t);
        int x = cx * 128 + (int)(R * gfx_sin(a)), y = cy * 128 - (int)(R * gfx_sin(a + 0.25f));
        if (i) edge(px, py, x, y); else { bx = x; by = y; }
        px = x; py = y;
    }
    edge(px, py, bx, by); ink(c);
}
/* a picture's curve, 2 px thick, a pixel's column at a time: between where it comes in and where it goes out, each pixel as much as
 * the stroke covers it, no further up or down than it goes a pixel to the left or to the right */
static struct { const uint8_t *h; int x0, h0, x1, h1, kind, base; } Q;
static int at(int x)                                     /* the curve at column x's left edge, 1/256 px over its foot */
{
    x = x < Q.x0 ? 0 : x > Q.x1 ? Q.x1 - Q.x0 : x - Q.x0;
    if (Q.h) return 64 * (Q.h[x >> 1] + Q.h[(x + 1) >> 1]);
    float t = (float)x / (float)(Q.x1 - Q.x0);
    if (Q.kind == GC_EASE) t = t * t * (3.0f - 2.0f * t);
    for (int k = Q.kind; k >= GC_FALL; k--) t = t * (2.0f - t);
    return Q.h0 * 16 + (int)((float)((Q.h1 - Q.h0) * 16) * t);
}
static void sign_curve(int x, int e, uint32_t k, uint16_t fill)   /* (a cell's column at a time: its heights there; under them, the fill alone) */
{
    for (int n; x < e; x = n) {
        int top = 0, low = 1 << 24; uint32_t m = k;
        n = (x / GFX_CW + 1) * GFX_CW; if (n > e) n = e;
        for (int i = x - 1; i < n + 2; i++) { int v = at(i); m = mark(m, (uint32_t)v); if (v > top) top = v; if (v < low) low = v; }
        low = Q.base + 4 - (low >> 8);
        sign(x, Q.base - (top >> 8) - 2, n, low, m);
        if (fill) sign(x, low, n, Q.base, fill);
    }
}
static int part(int v, int k) { v = v * k >> 16; return v < 0 ? 0 : v > 32 ? 32 : v; }
static void curve(int hi, uint16_t c, uint16_t fill)
{
    int x = Q.x0 > TX ? Q.x0 : TX, e = Q.x1 < TX + TW ? Q.x1 : TX + TW, foot = (Q.base + 1 - TY) * 256;   /* (rows: the tile's) */
    if (x < GFX_SIDE) x = GFX_SIDE;
    if (e > GFX_W - GFX_SIDE) e = GFX_W - GFX_SIDE;
    if (!gfx_visible(x, Q.base - hi, e - x, hi + 3)) return;
    if (SG) { sign_curve(x, e, mark(at_mark(0, Q.base), c | (uint32_t)fill << 16), fill); return; }
    int under = Q.base - TY < TH ? Q.base - TY : TH;
    for (int p = at(x - 1), a = at(x), b = at(x + 1), n; x < e; x++, p = a, a = b, b = n) {
        n = at(x + 2);
        if (fill && !(a | b)) continue;                  /* (on its foot: the base line alone) */
        int top = a > b ? a : b, low = a > b ? b : a, d = top - low, up = p > n ? p : n, dn = p > n ? n : p;
        int y = (foot - (up > top ? up : top) - 256) >> 8, end = (foot - (dn < low ? dn : low) + 511) >> 8, f = (foot - low - d / 2) >> 8;
        if (f < 0) f = 0;
        if (fill) for (uint16_t *t = &T[f * TW + x - TX]; f < under; f++, t += TW) *t = fill;
        if (y < 0) y = 0;
        if (end > TH) end = TH;
        if (y >= end || !c) continue;
        int h = d < 256 ? 256 + d * d / 512 : d + 128, k = (32 << 16) / (d + 256);
        uint16_t *t = &T[y * TW + x - TX];
        for (top += (y + 1) * 256 - foot; y < end; y++, top += 256, t += TW) {
            int m = part(top + h, k) - part(top - h, k);
            if (m) *t = m > 31 ? c : mix(*t, c, (unsigned)m);
        }
    }
}
void gfx_curve(int x0, int h0, int x1, int h1, int kind, int base, uint16_t c, uint16_t fill)
{
    int t = (h0 > h1 ? h0 : h1) >> 4;
    Q.h = 0; Q.x0 = x0; Q.h0 = h0; Q.x1 = x1; Q.h1 = h1; Q.kind = kind; Q.base = base;
    if (x1 > x0) curve(t + 1, c, fill); else gfx_fill(x0, base - t, 2, t - ((h0 < h1 ? h0 : h1) >> 4) + 2, c);   /* (a jump) */
}
void gfx_poly(const uint8_t *h, int x0, int n, int base, uint16_t c, uint16_t fill) { Q.h = h; Q.x0 = x0; Q.x1 = x0 + 2 * n - 2; Q.base = base; curve(127, c, fill); }

/* ---------------------------------------------------------------- text */
static int code_of(const char **ps)                      /* a letter's place among the outlines (tools/mkfont.py) */
{
    const uint8_t *s = (const uint8_t *)*ps;
    int c = *s++;
    if (c > 95 || c < 32) {
        if (c == 0xE2 && s[0] == 0x86 && s[1] == 0x92) { s += 2; c = 97; }                      /* → */
        else if (c == 0xC2 && s[0] == 0xB7) { s++; c = 96; }                                    /* · */
        else if (c == 0xE2 && s[0] && s[1]) { s += 2; c = '-'; }                                /* − – —: a dash */
        else {                                           /* (the few small letters there are: chord names, units, the wordmark's o) */
            static const char SMALL[] = "mbdisuoakz";
            int k = c >= 'a' && c <= 'z' ? c - 32 : '?';
            for (int i = 0; SMALL[i]; i++) if (c == SMALL[i]) k = 98 + i;
            if (c >= 0x80) while ((*s & 0xC0) == 0x80) s++;
            c = k;
        }
    }
    *ps = (const char *)s;
    return c - 32;
}
static int CX = 100;                                     /* the letters' width, in % (fitting: condensed) */
static int adv(const gfx_font *f, int k)
{
    int a = (font_adv[k] * f->em + 125) / 250;
    return CX == 100 ? a : (a * CX + 50) / 100;
}
int gfx_text_w(const gfx_font *f, const char *s)
{
    int w = 0;
    while (*s) w += adv(f, code_of(&s));
    return w;
}
void gfx_condense(int pct) { CX = pct < 50 ? 50 : pct > 100 ? 100 : pct; }
static int OX, OY, MX, MY, PX, PY;                       /* a letter's place, its scale, the pen */
static void pen(int x, int y, int down)                  /* (in quarters of the outlines' unit) */
{
    int a = OX + (x * MX >> 12), b = OY - ((y - 4 * 14) * MY >> 12);
    if (down) edge(PX, PY, a, b);
    PX = a; PY = b;
}
static void bend(int x0, int y0, int cx, int cy, int x1, int y1) { pen((x0 + 2 * cx + x1) >> 2, (y0 + 2 * cy + y1) >> 2, 1); pen(x1, y1, 1); }
static void letter(int k)
{
    const uint8_t *p = font_pts + font_at[k], *e = font_pts + font_at[k + 1];
    int x = 0, y = 0, ax = 0, ay = 0, bx = 0, by = 0, cx = 0, cy = 0, ctl = 0, up = 1, open = 0;   /* where it is, was, began; a curve's control point */
    for (;; p += 2) {
        int kind = p < e ? p[0] >> 7 | (p[1] >> 7) << 1 : 3;
        ax = x; ay = y;
        if (kind == 3) {                                 /* an outline closed, the next begun */
            if (open) { if (ctl) bend(ax, ay, cx, cy, bx, by); else pen(bx, by, 1); }
            if (p >= e) return;
        }
        x = (p[0] & 127) * 4; y = (p[1] & 127) * 4;
        if (kind == 3) { bx = x; by = y; pen(x, y, 0); ctl = 0; up = open = 1; continue; }
        if (kind == 1) {                                 /* a control point: two in a row, the curve passes halfway */
            int qx = x, qy = y;
            if (ctl) { x = (cx + qx) >> 1; y = (cy + qy) >> 1; bend(ax, ay, cx, cy, x, y); } else { x = ax; y = ay; }
            cx = qx; cy = qy; ctl = 1; continue;
        }
        if (ctl) { bend(ax, ay, cx, cy, x, y); ax = cx; ay = cy; ctl = 0; }
        else if (kind == 2) {                            /* a quarter of a round: leaves as the path arrived, two bends */
            int kx = up ? ax : x, ky = up ? y : ay, ux = ax + (kx - ax) * 29 / 64, uy = ay + (ky - ay) * 29 / 64, vx = x + (kx - x) * 29 / 64, vy = y + (ky - y) * 29 / 64;
            bend(ax, ay, ux, uy, (ux + vx) >> 1, (uy + vy) >> 1); bend((ux + vx) >> 1, (uy + vy) >> 1, vx, vy, x, y); up = !up; continue;
        } else pen(x, y, 1);
        up = (y > ay ? y - ay : ay - y) >= (x > ax ? x - ax : ax - x);
    }
}
void (*gfx_between)(void);
int gfx_text(const gfx_font *f, int x, int y, const char *s, uint16_t c)
{
    if (gfx_between) gfx_between();
    int over = f->cap / 6, h = f->cap + 2 * over, in = gfx_visible(TX, y - over, 1, h);   /* (what goes over the capitals, and under the line) */
    MX = f->em * 1854 * CX / 100; MY = f->cap * 2648; OY = (y + f->cap) * 256;
    while (*s) {
        int k = code_of(&s), w = adv(f, k);
        if (!in || !k) { }
        else if (SG) sign(x, y - over, x + w + 2, y - over + h, mark(mark(at_mark(x, y), (uint32_t)(k | CX << 8 | f->em << 16)), c));
        else if (box(x, y - over, w + 2, h)) { OX = x * 256; letter(k); ink(c); }
        x += w;
    }
    return x;
}
void gfx_text_c(const gfx_font *f, int cx, int y, const char *s, uint16_t c) { gfx_text(f, cx - gfx_text_w(f, s) / 2, y, s, c); }
void gfx_text_r(const gfx_font *f, int rx, int y, const char *s, uint16_t c) { gfx_text(f, rx - gfx_text_w(f, s), y, s, c); }

void gfx_finish(uint16_t *px, int n)
{
    word *w = (word *)px;
    for (int i = 0; i < n / 2; i++) { uint32_t v = w[i]; w[i] = ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu); }   /* (each pixel's high byte first) */
}
