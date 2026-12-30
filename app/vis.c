/* SPDX-License-Identifier: GPL-3.0-only
 * The start's title screen (vis.h): LoVE's heart, its name in their own light, the version and the build. Written for this project. */
#include "vis.h"
#include "gfx.h"
#include "ui.h"
#include "logo_px.h"

#define ROSE RGB(255, 79, 176)
#define WH   RGB(255, 255, 255)
/* ---------------------------------------------------------------- the heart: a real
 * volume, 52 x 48 cells of p/16 px, each lit as the surface there faces: the heart's shape x^2 + (5y/4 - |x|^1/2)^2 < 1
 * (the top's dip softened) raised as a dome, lit from the top left, a shine where it faces the light, its rim dark. No
 * table: a few multiplications a cell, no libm */
static float rsq(float x)                                     /* 1 / sqrt(x), x > 0: a seed and one Newton step */
{
    union { float f; uint32_t u; } b; b.f = x; b.u = 0x5F375A86u - (b.u >> 1);
    return b.f * (1.5f - 0.5f * x * b.f * b.f);
}
static void spark(int x, int y, int l, unsigned a)            /* a star of light, 4 points of l px, a 0..32 */
{
    uint16_t tip = gfx_mix(0, ROSE, a * 3u / 8u), arm = gfx_mix(0, ROSE, a * 3u / 4u);
    gfx_fill(x - l, y, 2 * l + 2, 2, tip); gfx_fill(x, y - l, 2, 2 * l + 2, tip);
    gfx_fill(x - l / 2, y, l + 2, 2, arm); gfx_fill(x, y - l / 2, 2, l + 2, arm); gfx_fill(x, y, 2, 2, gfx_mix(0, gfx_mix(ROSE, WH, 26u), a));
}
static void ring(int cx, int cy, int r, unsigned a, int front)   /* three sparks on a ring round the heart, seen from a little above: those behind it, or in front */
{
    for (int k = 0; a && k < 3; k++) {
        float q = 0.125f + (float)k * (1.0f / 3.0f), z = gfx_sin(q);   /* z > 0: in front of the heart */
        if ((z > 0.0f) != front) continue;
        int x = cx + (int)((float)r * gfx_sin(q + 0.25f)), y = cy + (int)((float)r * z * 0.2857f);
        spark(x, y, front ? 5 + (int)(z * 8.0f) : 3, (unsigned)((float)a * (front ? 1.0f : 0.5f + 0.5f * z)));
    }
}
/* a light of colour c round (cx, cy), out to R px each side, 4 R / k up and down (a large k: a streak): a (1 - d^2/R^2) 16ths, 4 x 4 ordered dither */
static void halo(int cx, int cy, int R, int k, uint16_t c, unsigned a16)
{
    static const uint8_t BY[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    int H = 4 * R / k + 1, tx, ty, tw, th;
    if (!a16 || !gfx_visible(cx - R, cy - H, 2 * R, 2 * H)) return;
    gfx_tile(&tx, &ty, &tw, &th);
    int x0 = cx - R > tx ? cx - R : tx, x1 = cx + R < tx + tw ? cx + R : tx + tw;
    int y0 = cy - H > ty ? cy - H : ty, y1 = cy + H < ty + th ? cy + H : ty + th, D2 = R * R;
    for (int y = y0; y < y1; y++) {
        int dy = (y - cy) * k / 4;
        for (int x = x0; x < x1; x++) {
            int dx = x - cx, e = D2 - dx * dx - dy * dy; if (e <= 0) continue;
            int a = (int)((unsigned)(e * 256 / D2) * a16 / 16u);   /* (in 16ths) */
            a = (a + BY[(y & 3) * 4 + (x & 3)]) >> 4; if (a) gfx_fill(x, y, 1, 1, gfx_mix(0, c, (unsigned)a));
        }
    }
}
/* centred on cx, cy: a light at column sweep, in of its 32 blocks shown, its glow (0..16), its sparks (0..32) */
static void heart(int cx, int cy, int p, int sweep, unsigned in, unsigned glow, unsigned sparks)
{
    int R = 5 * p / 2, H = 7 * p / 4, tx, ty, tw, th;          /* the box: the heart, its glow, its ring */
    if (!gfx_visible(cx - R, cy - H, 2 * R, 2 * H)) return;
    gfx_tile(&tx, &ty, &tw, &th);
    halo(cx, cy - p / 4, R, 7, ROSE, glow);
    ring(cx, cy, 2 * p, sparks, 0);
    const float cr = (float)(ROSE >> 11) * (255.0f / 31.0f), cg = (float)((ROSE >> 5) & 63) * (255.0f / 63.0f), cb = (float)(ROSE & 31) * (255.0f / 31.0f);
    for (int k = 0; k < 52; k++) {
        int xa = cx - 256 + ((k - 26) * p + 4096) / 16, xb = cx - 256 + ((k - 25) * p + 4096) / 16;
        if (xb <= xa || xb <= tx || xa >= tx + tw) continue;
        float x = ((float)k - 25.5f) * (1.0f / 24.8f), q = x * x + 0.025f;
        float s = q * rsq(q); s = s * rsq(s); float s3 = 0.5f / (s * s * s);   /* (|x|^1/2, softened) */
        for (int r = 0; r < 48; r++) {
            int ya = cy - 100 + ((r - 24) * p + 1600) / 16, yb = cy - 100 + ((r - 23) * p + 1600) / 16;
            if (yb <= ya || yb <= ty || ya >= ty + th) continue;
            float Y = 1.25f * (28.7f - (float)r) * (1.0f / 20.4f) - s, d2 = x * x + Y * Y;
            if (d2 >= 1.0f) continue;
            if (in < 32u && ((unsigned)(r / 4 * 7 + k / 4 * 13 + (r / 4 * k / 4) % 5) * 37u % 32u) >= in) continue;   /* (the blocks come in, scattered) */
            float nz = (1.0f - d2) * rsq(1.0f - d2), nx = x - Y * x * s3, ny = 1.25f * Y, iv = rsq(nx * nx + ny * ny + nz * nz);
            nx *= iv; ny *= iv; nz *= iv;
            float l = -0.501f * nx + 0.602f * ny + 0.622f * nz, h = -0.278f * nx + 0.334f * ny + 0.901f * nz;
            float rim = 0.743f * nx - 0.637f * ny - 0.212f * nz, f = 1.0f - (nz > 0.0f ? nz : 0.0f);
            l = l < 0.0f ? 0.0f : l; h = h < 0.0f ? 0.0f : h; rim = rim < 0.0f ? 0.0f : rim * f * f * 0.55f;
            float m = l * (1.2f - 0.2f * l), t = l > 0.75f ? (l - 0.75f) * 1.5f : 0.0f;   /* (shade: deep, a little bluer, to the body; light: to a pastel) */
            h *= h; h *= h; h *= h; float h4 = h * h; h = h4 * h4 * h * 1.2f; if (h > 1.0f) h = 1.0f;   /* (the shine: h^40) */
            float rr = 0.18f * cr + 0.82f * cr * m, gg = 0.18f * cg + 0.82f * cg * m, bb = (0.18f * cb + 20.0f) + (0.82f * cb - 20.0f) * m;
            rr += (cr + (255.0f - cr) * 0.55f - rr) * t + cr * rim; gg += (cg + (255.0f - cg) * 0.55f - gg) * t + cg * rim; bb += (cb + (255.0f - cb) * 0.55f - bb) * t + cb * rim;
            rr += (255.0f - rr) * h; gg += (255.0f - gg) * h; bb += (255.0f - bb) * h;
            int sw = k / 2 + r / 4 - 2 * sweep; if (sw >= 0 && sw < 5) { float w = sw == 2 ? 0.6f : sw & 1 ? 0.4f : 0.2f; rr += (255.0f - rr) * w; gg += (255.0f - gg) * w; bb += (255.0f - bb) * w; }   /* a light passing over it */
            uint16_t col = RGB(rr > 255.0f ? 255 : (int)rr, gg > 255.0f ? 255 : (int)gg, bb > 255.0f ? 255 : (int)bb);
            float a = (1.0f - d2) * 14.0f;                       /* (its edge smoothed over what is behind) */
            if (a >= 1.0f) gfx_fill(xa, ya, xb - xa, yb - ya, col);
            else for (int yy = ya; yy < yb; yy++) for (int xx = xa; xx < xb; xx++) gfx_fill_a(xx, yy, col, (unsigned)(a * 32.0f));
        }
    }
    ring(cx, cy, 2 * p, sparks, 1);
}
static float ease(float x) { x = x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; return 1.0f - (1.0f - x) * (1.0f - x) * (1.0f - x); }
static float back(float x) { x = x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; float c = 1.7f; return 1.0f + (c + 1.0f) * (x - 1.0f) * (x - 1.0f) * (x - 1.0f) + c * (x - 1.0f) * (x - 1.0f); }
/* ---------------------------------------------------------------- the title (tools/mklogo.py), 2 x 2 px a pixel,
 * stretched in from its middle line (s 0..1), a light passing over it at column sw (in its own pixels) */
static void title(int x0, int cy, float s, int sw)
{
    if (s <= 0.02f) return;
    int y = 0, x = 0;
    for (unsigned i = 0; i < sizeof LOGO_RLE; i++) {
        int c = LOGO_RLE[i] >> 4, n = (LOGO_RLE[i] & 15) + 1;
        while (n > 0) {
            int m = LOGO_W - x < n ? LOGO_W - x : n;
            if (c) {
                int yt = cy + (int)((float)(2 * y - LOGO_H) * s), yb = cy + (int)((float)(2 * y + 2 - LOGO_H) * s);
                if (yb > yt) {
                    int a = sw + y / 2, b = a + 5;          /* the light: a slanted band, as the letters */
                    for (int j = x; j < x + m; ) {
                        int lit = j >= a && j < b, e = lit ? (b < x + m ? b : x + m) : j < a ? (a < x + m ? a : x + m) : x + m;
                        gfx_fill(x0 + 2 * j, yt, 2 * (e - j), yb - yt, lit && c > 2 ? gfx_mix(LOGO_PAL[c], WH, 20u) : LOGO_PAL[c]);
                        j = e;
                    }
                }
            }
            x += m; n -= m; if (x == LOGO_W) { x = 0; y++; }
        }
    }
}
/* the start (vis_splash_draw for ms since the start), as the film's end: the heart comes in block by block, the title
 * stretches open under it, in a light of its own that runs out to the sides; a light passes over both, the heart beats with its sparks;
 * under the title what LoVE is, then its version and build */
static uint32_t SPL_MS; static const char *SPL_VER;
void vis_splash(uint32_t ms, const char *ver) { SPL_MS = ms; SPL_VER = ver; }
void vis_splash_draw(void)
{
    gfx_fill(0, 0, GFX_W, GFX_H, 0);
    float t = (float)SPL_MS * 0.001f, sw = (t - 1.0f) * 90.0f;   /* sw: the light, over the heart, then the title */
    float o = ease((t - 0.4f) / 0.45f), b = t - 1.45f; while (b > 0.3f) b -= 0.6f;   /* o: the title open; b: how far from a beat, one each 0.6 s */
    b = 1.0f - (b < 0.0f ? -b : b) / 0.18f; if (b < 0.0f) b = 0.0f;
    unsigned in = t < 0.5f ? (unsigned)(t * 64.0f) : 32u;
    int p = b > 0.4f ? 8 : 7;
    const uint16_t light = RGB(150, 140, 255);
    halo(120, 144, 118, 9, light, (unsigned)(o * 12.0f));
    halo(120, 109, 120, 60, light, (unsigned)(o * 16.0f)); halo(120, 176, 120, 60, light, (unsigned)(o * 16.0f));   /* (from the letters' top and foot: two streaks) */
    heart(120, 52, 4 * p, (int)(sw / (float)p) - 4, in, in / 3u + (unsigned)(10.0f * b), t < 1.0f ? 0u : 12u + (unsigned)(20.0f * b));
    title(120 - LOGO_W, 146, back((t - 0.4f) / 0.45f), (int)(sw * 0.5f) - 70);
    gfx_text_c(&font_s, 120, 195, "FREE · OPEN SOURCE", gfx_mix(0, gfx_mix(ROSE, WH, 26u), (unsigned)(32.0f * ease((t - 0.8f) / 0.4f))));
    gfx_text_c(&font_s, 120, 217, SPL_VER, gfx_mix(0, ROSE, (unsigned)(32.0f * ease((t - 0.9f) / 0.4f))));
}
