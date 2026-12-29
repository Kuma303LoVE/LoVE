/* SPDX-License-Identifier: GPL-3.0-only
 * Drawing into one tile of the screen (gfx.c). The screen (240 x 240) is drawn a tile at a time into a small
 * buffer: the whole interface is drawn for each tile, clipped to it, so nothing keeps a picture of the screen.
 * Only what changed is drawn: the page is gone through once more before, signed instead of drawn (gfx_sign). Colours are RGB565.
 * In vectors: letters, dials, curves are outlines, each pixel lit as much as it is covered.
 * Text: UTF-8, capitals (small letters are drawn as capitals, but m b d i s u o a k z for chord names and units), '→', '·'.
 * Text is placed by the top of its capitals: a box of height h centres it with y = box_y + (h - font->cap) / 2.
 * Portable: the PC renders the same screens (tests/ui_shots.c). */
#pragma once
#include <stdint.h>

typedef struct { uint8_t em, cap; } gfx_font;    /* a size: the em, a capital's height, in px (one set of outlines: fonts.c) */
extern const gfx_font font_s, font_m, font_l;    /* capitals 13, 17 and 24 px high */
extern const uint8_t font_pts[], font_adv[];     /* tools/mkfont.py: the points, the advances */
extern const uint16_t font_at[];                 /* each letter's first point */

#define GFX_W 240
#define GFX_H 240
#ifndef GFX_TH
#define GFX_TH 16                                /* the tallest tile */
#endif
#ifndef RGB
#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#endif

void gfx_target(uint16_t *px, int x, int y, int w, int h);   /* the tile drawn into now */
/* what changed: from gfx_sign to gfx_target nothing is drawn: each thing leaves its mark (what it is, where) in the signature of the
 * cells it touches. A cell signed as the last time looks the same. (A new way to draw must sign too: the twin checks every page) */
#define GFX_CW 20                                /* a cell: a third of a knob's column wide */
#define GFX_CH 8
#define GFX_NX (GFX_W / GFX_CW)
#define GFX_NC (GFX_NX * (GFX_H / GFX_CH))
void gfx_sign(uint32_t *sig);                                /* GFX_NC of them */
uint32_t gfx_mark(uint32_t h, const void *p, int n);         /* n words, one mark */
extern void (*gfx_between)(void);                /* called between two texts (the sound served while a page is drawn: fw/main.c); 0: nothing */
int gfx_visible(int x, int y, int w, int h);                 /* does the box touch the tile */
void gfx_tile(int *x, int *y, int *w, int *h);               /* the tile drawn into */
void gfx_fill(int x, int y, int w, int h, uint16_t c);
void gfx_rfill(int x, int y, int w, int h, int r, uint16_t c);   /* rounded corners of radius r */
void gfx_rframe(int x, int y, int w, int h, int r, int t, uint16_t c);
void gfx_fill_a(int x, int y, uint16_t c, unsigned a32);     /* a pixel, a32 0..32 of it covered */
#define GFX_SW 38                                /* (a shape: at most so wide, and a tile high) */
void gfx_shape(const int16_t *p, int n, int x, int y, uint16_t c);   /* n points in 1/16 px from (x, y), round its box: the first two */
void gfx_ring(int cx, int cy, int r, int t, float from, float to, uint16_t c);   /* all in half px: t of a ring of radius r, turns from the top, clockwise; t = r: a disc */
/* a picture's curve, 2 px thick: a piece from (x0, h0) to (x1, h1), h in 1/16 px over its foot base; or through n heights, in half px,
 * 2 px apart. c, fill: its colour, what is under it (0: none); nothing GFX_SIDE px from the sides */
#define GFX_SIDE 8
enum { GC_LINE, GC_EASE, GC_FALL, GC_FALL2 };    /* straight; flat at both ends; falls (or rises) fast, then flattens (as (1 - t)^2, ^4) */
void gfx_curve(int x0, int h0, int x1, int h1, int kind, int base, uint16_t c, uint16_t fill);
void gfx_poly(const uint8_t *h, int x0, int n, int base, uint16_t c, uint16_t fill);
float gfx_sin(float t);                                      /* sin of t turns, to 0.1 % */
int gfx_text_w(const gfx_font *f, const char *s);
void gfx_condense(int pct);                                  /* the letters drawn narrower (100: as they are), until reset */
int gfx_text(const gfx_font *f, int x, int y, const char *s, uint16_t c);   /* returns where the text ends */
void gfx_text_c(const gfx_font *f, int cx, int y, const char *s, uint16_t c);   /* centred on cx */
void gfx_text_r(const gfx_font *f, int rx, int y, const char *s, uint16_t c);   /* ending at rx */
uint16_t gfx_mix(uint16_t bg, uint16_t fg, unsigned a32);     /* fg over bg, a32 0..32 */
void gfx_finish(uint16_t *px, int n);                        /* the tile drawn: its bytes swapped for the panel */
