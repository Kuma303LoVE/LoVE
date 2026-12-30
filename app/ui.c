/* SPDX-License-Identifier: GPL-3.0-only
 * LoVE's screens (ui.h). Their layout, sizes and knobs' columns come from SLOOP 2.8.5's screens (Felucca's before it, by Leo
 * Kuroshita, Hügelton Instruments, GPL-3.0), drawn again for this firmware.
 *   - the sound's pages: a head (transport, tempo, octave, the track and its sound, battery), four 60 px columns (the knobs' label,
 *     value and gauge), a picture of what the sound does, the 16 steps, and at the foot the button's pages as tabs;
 *   - the live screens (HOME, MIX, REC): the tempo large, the transport, the four beats; the tracks; the four dials;
 *   - the sequencer's (the drums' grid, NOTES) and the layers (a button held): a title, the grid or 16 tiles as the 16 white keys (or
 *     the 27 keys), the four dials.
 * White is what you touch, red is recording. What just changed is said where the title is, or in the dials' place. */
#include "ui.h"
#include "gfx.h"
#include "charte.h"
#include "vis.h"
#include "harmony.h"           /* (OMNI: its chords' names) */
#include "../engine/engine.h"   /* (SP_*: which value is which) */
#include "../seq/seq.h"         /* (SEQ_NPAT: LAUNCH's scenes) */

/* ---------------------------------------------------------------- the colours */
/* the neutrals in five steps on black, white the accent, the tracks' colours in three strengths */
/* (less white and grey) the neutrals are tinted with the screen's track: pastels of its colour,
 * the same steps of light as the charte's N1..N4 (ui_tint, once a frame); pure white only for the knob being turned */
static uint16_t P[5] = { LV_N1, LV_N2, LV_N3, RGB(0xA4, 0xA4, 0xAE), LV_N4 }, GG[5], INK = LV_WHITE;
#define BG      RGB(0, 0, 0)               /* pure black; a name on a lit square too */
#define C_LINE  P[0]                       /* rules, separators */
#define C_DIM   P[1]                       /* inactive, empty steps, units */
#define C_GRAY  P[2]                       /* labels */
#define C_AMB   P[3]                       /* secondary text */
#define C_HI    P[4]                       /* values, curves */
#define HOT     RGB(255, 255, 255)         /* the knob being turned */
#define WHITE   INK                        /* titles, what is chosen: a white with a breath of the track */
#define TE_RED  LV_REC           /* recording, erasing */
/* the tiles' steps: 1 tiles, 2 empty steps, 3 labels, 4 secondary */
#define G1 GG[1]
#define G2 GG[2]
#define G3 GG[3]
#define G4 GG[4]
static void ui_tint(uint16_t c)
{
    static uint16_t was = 1; if (c == was) return; was = c;
    uint16_t pl = gfx_mix(HOT, c, 22u);           /* the pastel: two thirds the colour (still too white) */
    static const uint8_t A[5] = { 0, 3, 7, 15, 25 };
    for (int k = 0; k < 5; k++) GG[k] = gfx_mix(BG, pl, A[k]);
    P[0] = gfx_mix(BG, pl, 4u); P[1] = gfx_mix(BG, pl, 8u); P[2] = gfx_mix(BG, pl, 17u); P[3] = gfx_mix(BG, pl, 23u);
    P[4] = gfx_mix(HOT, c, 21u); INK = gfx_mix(HOT, c, 15u);
}
static uint16_t scale565(uint16_t c, int num, int den)
{
    int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    return (uint16_t)(((r * num / den) << 11) | ((g * num / den) << 5) | (b * num / den));
}
static uint16_t dimc(uint16_t c) { return scale565(c, 1, 3); }   /* TE_DIM */
static uint16_t litc(uint16_t c)                 /* a colour lit: a quarter of the way to white */
{
    int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    return (uint16_t)(((r + (31 - r) / 4) << 11) | ((g + (63 - g) / 4) << 5) | (b + (31 - b) / 4));
}

/* ---------------------------------------------------------------- text: Barlow Condensed Bold (tools/mkfont.py), by the top of its cell */
static int ts(int x, int y, const char *s, uint16_t c) { return gfx_text(&font_s, x, y + 2, s, c); }
static int tm(int x, int y, const char *s, uint16_t c) { return gfx_text(&font_m, x, y, s, c); }
static int tl(int x, int y, const char *s, uint16_t c) { return gfx_text(&font_l, x, y + 3, s, c); }
static int ws(const char *s) { return gfx_text_w(&font_s, s); }
static int wm(const char *s) { return gfx_text_w(&font_m, s); }
static int wl(const char *s) { return gfx_text_w(&font_l, s); }
static void tsc(int cx, int y, const char *s, uint16_t c) { gfx_text_c(&font_s, cx, y + 2, s, c); }
static void tsr(int rx, int y, const char *s, uint16_t c) { gfx_text_r(&font_s, rx, y + 2, s, c); }
/* a text in w px, y the top of its capitals: its letters as wide as they are, else narrower, down to 70 % (they stay readable);
 * too long even so, its end cut, and counted (the twin checks that none is). al: 0 from x, 1 centred, 2 up to x + w. Where it ends */
int ui_cuts; char ui_cut_last[24];
static int fit(const gfx_font *f, int x, int y, int w, const char *s, uint16_t c, int al)
{
    char b[40]; int pc = 100, n, i = 0;
    while (gfx_condense(pc), (n = gfx_text_w(f, s)) > w && pc > 70) pc -= 6;
    if (n > w) {
        for (; s[i] && i < 39; i++) { b[i] = s[i]; if (i < 23) ui_cut_last[i] = s[i]; }
        b[i] = 0; ui_cut_last[i < 23 ? i : 23] = 0; ui_cuts++;
        while (i && n > w) { do i--; while (i && ((uint8_t)b[i] & 0xC0) == 0x80); b[i] = 0; n = gfx_text_w(f, b); }   /* (a UTF-8 letter is never split) */
        s = b;
    }
    n = gfx_text(f, x + (w - n) * al / 2, y, s, c);
    gfx_condense(100);
    return n;
}
static int fs(int x, int y, int w, const char *s, uint16_t c, int al) { return fit(&font_s, x, y + 2, w, s, c, al); }
/* a text on two lines: its first in a (40 bytes), its second returned. Parted at a " · " or after a ":", else at a space, at a - . / or a
 * number, else anywhere, the nearest its middle; neither wider than w if it can be */
static const char *part(const char *s, int w, char *a)
{
    int n = 0, at = 0, to = 0, best = 1 << 30;
    while (s[n]) n++;
    for (int j = 1; j < n && j < 40; j++) {
        uint8_t p = (uint8_t)s[j - 1], q = (uint8_t)s[j];
        a[j - 1] = (char)p; a[j] = 0;
        if (p == ' ' || p == 0xB7 || (q & 0xC0) == 0x80) continue;
        int k = j + (q != ' ' ? 0 : (uint8_t)s[j + 1] == 0xC2 ? 4 : 1);
        int sc = q == ' ' ? (k > j + 1 || p == ':' ? 0 : 12) : p == '-' || p == '.' || p == '/' || (q >= '0' && q <= '9' && !(p >= '0' && p <= '9')) ? 22 : 52;
        sc += 2 * (j > n / 2 ? j - n / 2 : n / 2 - j) + (ws(a) > w || ws(s + k) > w ? 1000 : 0);
        if (sc < best) { best = sc; at = j; to = k; }
    }
    a[at] = 0;
    return s + to;
}
/* on one line from y1, or, too long for w px, on two from y2, the first less px shorter */
static void lines(int x, int y1, int y2, int w, int less, const char *s, uint16_t c, int al)
{
    char a[40];
    if (ws(s) * 7 / 8 <= w) { fs(x, y1, w, s, c, al); return; }
    const char *b = part(s, (w - less) * 6 / 5, a);
    fs(x, y2, w - less, a, c, al); fs(x, y2 + 17, w, b, c, al);
}
static void rect(int x, int y, int w, int h, uint16_t c) { if (w > 0 && h > 0) gfx_fill(x, y, w, h, c); }
static void frame1(int x, int y, int w, int h, uint16_t c)
{
    rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c); rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c);
}
static char *put_u(char *p, uint32_t v) { char t[12]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *p++ = t[--n]; return p; }

/* ---------------------------------------------------------------- shapes (gfx.h) */
static void disc(int cx, int cy, int r, uint16_t c) { gfx_ring(2 * cx + 1, 2 * cy + 1, 2 * r + 1, 2 * r + 1, 0.0f, 1.0f, c); }   /* (round the middle of a pixel) */
static void play_tri(int x, int y, int w, int h, uint16_t c)
{
    const int16_t p[8] = { (int16_t)w, (int16_t)h, 0, 0, (int16_t)(16 * w), (int16_t)(8 * h), 0, (int16_t)(16 * h) };
    gfx_shape(p, 3, x, y, c);
}

/* ---------------------------------------------------------------- shared parts */
static uint16_t tcol(const ui_view *v) { return v->col[v->trk]; }
static int hot(const ui_view *v, int k) { return v->knob[k].hot || v->hot_k == k; }
/* the battery: three bars; charging, the bars it holds and the next one blinking (full: none); x the right edge */
static void battery(const ui_view *v, int rx, int y)
{
    int bx = rx - 19, lvl = v->batt > 100 ? 0 : v->batt >= 60 ? 3 : v->batt >= 30 ? 2 : v->batt >= 8 ? 1 : 0;
    if (v->batt_usb && v->batt < 95) { if (lvl > 2) lvl = 2; if (v->blink) lvl++; }
    uint16_t c = C_GRAY;
    rect(bx, y + 4, 17, 1, c); rect(bx, y + 12, 17, 1, c); rect(bx, y + 4, 1, 9, c); rect(bx + 16, y + 4, 1, 9, c);
    rect(bx + 17, y + 6, 2, 5, c);
    for (int k = 0; k < lvl; k++) rect(bx + 2 + k * 5, y + 6, 3, 5, !v->batt_usb && v->batt < 15 ? (v->blink ? TE_RED : C_DIM) : C_HI);
}
/* a ring of 270 degrees open at the bottom, lit up to the value; the needle from its centre, 2 px wide */
static void dial(int cx, int cy, int r, int val, uint16_t c, uint16_t needle)
{
    float u = (float)val * 0.0075f - 0.375f, l = 16.0f * (float)r - 24.0f; int s = (int)(l * gfx_sin(u)), k = (int)(l * gfx_sin(u + 0.25f)), a = 16 * r;
    gfx_ring(2 * cx, 2 * cy, 2 * r + 1, 10, u, 0.375f, gfx_mix(BG, c, 9));
    gfx_ring(2 * cx, 2 * cy, 2 * r + 1, 10, -0.375f, u, c);
    int dx = k * 16 / (int)l, dy = s * 16 / (int)l;
    const int16_t p[10] = { (int16_t)(2 * r), (int16_t)(2 * r), (int16_t)(a + dx), (int16_t)(a + dy), (int16_t)(a + s + dx), (int16_t)(a - k + dy), (int16_t)(a + s - dx), (int16_t)(a - k - dy), (int16_t)(a - dx), (int16_t)(a - dy) };
    gfx_shape(p, 4, cx - r, cy - r, needle);
}
/* what is said over the page (0: nothing), and whether it is an error: in the head of a sound's page and of the menu, beside a layer's title,
 * in the dials' place on the live screens, over the title of the sequencer's */
static const char *SAY; static int BAD;
/* the four knobs along the foot, from y0: a dial (a ring: it has no place of its own; a bar: a button), its label, its value, white while
 * turned; from FOOT_Y, the values large if the four fit. says: what is said takes their place, over a line of the track's colour */
#define FOOT_Y 180
static void dials(const ui_view *v, int y0, int says)
{
    if (!gfx_visible(0, y0, GFX_W, GFX_H - y0)) return;
    uint16_t c = tcol(v);
    if (says && SAY) { lines(4, y0 + 18, y0 + 5, 232, 0, SAY, BAD ? TE_RED : WHITE, 1); rect(4, y0 + 40, 232, 2, BAD ? TE_RED : c); return; }
    const gfx_font *f = y0 > FOOT_Y ? &font_s : &font_m;
    for (int k = 0; k < 4; k++) if (v->knob[k].label && wm(v->knob[k].value) > 56) f = &font_s;
    for (int k = 0; k < 4; k++) {
        const ui_knob *n = &v->knob[k]; int cx = 30 + 60 * k, r = y0 > FOOT_Y ? 11 : 12;
        if (!n->label || !n->label[0]) continue;
        if (n->btn) rect(cx - 22, y0 + 9, 44, 5, c);
        else if (n->bar >= 0) dial(cx, y0 + 12, r, n->bar, c, hot(v, k) ? LV_ROSE : WHITE);
        else gfx_ring(2 * cx, 2 * y0 + 24, 2 * r, 4, 0.0f, 1.0f, gfx_mix(BG, c, 12));
        fs(cx - 29, y0 + 22, 58, n->label, C_GRAY, 1);
        fit(f, cx - 29, y0 + (y0 > FOOT_Y ? 52 : 57) - f->cap, 58, n->value, hot(v, k) ? HOT : C_HI, 1);
    }
}
/* over the top of the page: large if it fits so, else on two lines; under it a line of rose */
static void said(void)
{
    if (!gfx_visible(0, 0, GFX_W, 43)) return;
    uint16_t c = BAD ? TE_RED : WHITE;
    rect(0, 0, GFX_W, 43, BG); rect(4, 40, 232, 2, BAD ? TE_RED : LV_ROSE);
    if (wm(SAY) <= 232) tm(4, 12, SAY, c); else lines(4, 12, 1, 232, 0, SAY, c, 0);
}
static void say_head(void) { fs(4, 1, 232, SAY, BAD ? TE_RED : C_HI, 0); }   /* (one line; a longer one: said, once the page is drawn) */
static void play_icon(int x, int y, int playing)
{
    if (playing) play_tri(x, y, 13, 14, WHITE);
    else rect(x, y + 1, 12, 12, G3);
}
/* the header of the live screens: the tempo large, the transport, bar.beat, the four beats; REC, or the scene playing (the one waiting
 * for the bar, blinking) over the battery */
static void te_header(const ui_view *v)
{
    if (!gfx_visible(0, 0, GFX_W, 40)) return;
    char b[16];
    *put_u(b, v->bpm) = 0;
    tl(4, 4, b, G4);
    ts(4 + wl(b) + 4, 16, "BPM", G3);
    play_icon(104, 6, v->playing);
    if (v->playing) { char *p = put_u(b, v->bar); *p++ = '.'; *put_u(p, v->beat) = 0; ts(122, 5, b, WHITE); }
    else ts(122, 5, v->song ? "SONG" : "LOOP", G3);
    for (int k = 0; k < 4; k++) rect(104 + k * 9, 26, 7, 7, v->playing && v->beat == k + 1 ? (k ? WHITE : TE_RED) : G2);
    rect(0, 39, 240, 1, G1);
    if (v->recording || v->armed) {
        disc(224, 12, 8, v->recording || v->blink ? TE_RED : dimc(TE_RED));
        ts(176, 4, "REC", TE_RED);
        return;
    }
    int nx = v->pat_next != 255; uint16_t bc = nx ? LV_ROSE : v->playing ? tcol(v) : dimc(tcol(v));
    *put_u(b, (nx ? v->pat_next : v->pat_badge) + 1u) = 0;
    if (!nx || v->blink) rect(208, 1, 28, 21, bc); else frame1(208, 1, 28, 21, bc);
    gfx_text_c(&font_m, 222, 3, b, !nx || v->blink ? BG : bc);   /* (caps 17 px centred in 21; the battery under it) */
    battery(v, 236, 20);
    if (v->gr10) {                                       /* GLUE and the limiter at work: GR, a bar of 12 dB */
        int w = v->gr10 >= 120 ? 30 : v->gr10 / 4;
        ts(150, 21, "GR", G3); rect(176, 30, 30, 5, G1); rect(176, 30, w, 5, v->gr10 >= 60 ? TE_RED : LV_ROSE);
    }
}

/* ---------------------------------------------------------------- the sound's pages */
#define H_HEAD 20
#define Y_LABEL 26
#define Y_VALUE 44
#define Y_GAUGE 64
#define Y_SEP_END 70
#define Y_GRAPH 74
#define H_GRAPH 124
#define G_OY 24
#define Y_FOOT 202
/* the pictures' curves: a pen over their foot YB (their base line 2 px under), h in 1/16 px */
#define YB (Y_GRAPH + 108)
static int QX, QH; static uint16_t QC, QF;               /* where it is; its colour, what is under it (0: nothing) */
static void from(int x, int h, uint16_t c, uint16_t fill) { QX = x; QH = h; QC = c; QF = fill; }
static void to(int x, int h, int kind) { gfx_curve(QX, QH, x, h, kind, YB, QC, QF); QX = x; QH = h; }
static void base_line(void) { rect(8, YB + 2, 224, 1, C_LINE); }
/* the status line: the transport, REC, the tempo, the octave, the track (its name on its colour, beside it its sound, or the one of PULSE's
 * the knobs are on), the battery; what is said takes it */
static void draw_head(const ui_view *v)
{
    if (!gfx_visible(0, 0, GFX_W, H_HEAD + 1)) return;
    char b[8];
    rect(0, H_HEAD, 240, 1, C_LINE);
    if (SAY) { say_head(); return; }
    if (v->playing) play_tri(4, 4, 11, 10, WHITE);
    else rect(4, 5, 8, 8, C_HI);
    if (v->recording || v->armed) disc(21, 9, 4, v->recording || v->blink ? TE_RED : C_GRAY);
    *put_u(b, v->bpm) = 0;
    int x = ts(34, 1, b, C_HI) + 10;
    if (v->octave) {
        char *p = b; *p++ = v->octave > 0 ? '+' : '-';
        *put_u(p, (uint32_t)(v->octave > 0 ? v->octave : -v->octave)) = 0;
        ts(x + 2, 1, "OCT", C_GRAY); ts(x + 30, 1, b, C_HI); x += 54;
    }
    const char *en = v->kind[v->trk], *sn = v->cell ? v->cell : v->sound[v->trk];
    int tw = ws(en) + 8, tx = 208 - tw;
    rect(tx, 1, tw, 18, tcol(v)); ts(tx + 4, 1, en, BG);
    if (tx - 6 - x > 20) fs(x, 1, tx - 6 - x, sn, C_AMB, 2);
    battery(v, 236, 1);
}
/* one column: LABEL / value / gauge, in the track's colour (white while turned, dim when it does nothing) */
static int small(char c) { return c >= 'a' && c <= 'z'; }
static void column(const ui_view *v, int c)
{
    const ui_knob *k = &v->knob[c];
    int x0 = c * 60 + 4;
    char b[16];
    if (!k->label || !k->label[0] || !gfx_visible(x0, Y_LABEL, 56, Y_SEP_END - Y_LABEL)) return;
    uint16_t tc = k->col ? k->col : tcol(v); ui_tint(tc);
    uint16_t vc = hot(v, c) ? HOT : C_HI;
    if (k->value[0] == '-' && k->value[1] == '-') vc = C_DIM;
    fs(x0, Y_LABEL, 54, k->label, C_GRAY, 0);
    int n = 0, e = 0; for (; k->value[n]; n++) if (k->value[n] >= '0' && k->value[n] <= '9') e = n + 1;
    const char *u = k->value + e; if (!e || !(small(u[0]) || (u[0] && small(u[1])))) u = k->value + n;   /* its unit, after its last figure: ms, s, k, dB, Hz */
    for (n = 0; k->value + n < u; n++) b[n] = k->value[n];
    b[n] = 0;
    int uw = *u ? 1 + ws(u) : 0;
    if (uw || wm(b) <= 54) { int x = fit(&font_m, x0, Y_VALUE - 1, 54 - uw, b, vc, 0); if (uw) ts(x + 1, Y_VALUE + 1, u, vc == HOT ? HOT : C_GRAY); }   /* (a word larger where it fits, a number always: turned, it keeps its size) */
    else fs(x0, Y_VALUE + 1, 54, k->value, vc, 0);
    if (k->bar >= 0) {
        int gy = Y_GAUGE, fx = k->bar * 52 / 100;
        rect(x0, gy + 1, 52, 1, C_LINE);
        rect(x0, gy, fx, 3, vc == C_DIM ? C_DIM : dimc(tc));
        if (k->own) rect(x0 + (k->own - 1) * 52 / 100, gy - 1, 1, 5, C_GRAY);   /* where the sound itself is */
        rect(x0 + fx, gy - 1, 1, 5, vc == C_DIM ? C_HI : vc);
    }
}
static void columns(const ui_view *v)
{
    for (int i = 1; i < 4; i++)                                   /* (none beside a knob with nothing) */
        if (v->knob[i - 1].label && v->knob[i - 1].label[0] && v->knob[i].label && v->knob[i].label[0]) rect(i * 60 - 1, H_HEAD + 4, 1, Y_SEP_END - H_HEAD - 4, C_LINE);
    for (int c = 0; c < 4; c++) column(v, c);
    ui_tint(tcol(v));
}
static void graph_wave(const ui_view *v);
static void graph_bars(const ui_view *v, uint16_t c, int num);
/* a chord's name as a chart writes it, from the top of its capitals y: the root big, its # or b small at its shoulder;
 * under: what follows below it, small (OMNI's cells), or on the same line in font_m; centred in w */
static void chord_name(int x, int y, int w, const char *s, const char *rest, int under, uint16_t c)
{
    const gfx_font *f = under ? &font_s : &font_m;
    char r[2] = { s[0], 0 }, a[2] = { s[1] == 'b' || s[1] == '#' ? s[1] : 0, 0 };
    int wr = gfx_text_w(&font_l, r), wa = a[0] ? gfx_text_w(f, a) : 0, wx = under ? 0 : gfx_text_w(f, rest);
    x += (w - wr - wa - wx) / 2;
    gfx_text(&font_l, x, y, r, c);
    if (a[0]) gfx_text(f, x + wr, y, a, c);
    if (under) fit(&font_s, x + (wr + wa - w) / 2, y + 28, w, rest, c, 1);
    else gfx_text(f, x + wr + wa, y + font_l.cap - f->cap, rest, c);
}
/* OMNI: the bank's chords as the black keys lie, the left octave's five over the right's, the surprise the
 * last: the one that sounds lit, AUTO's next half lit (nothing sounding: the one the white keys play). Below, the 16 white
 * keys: those to land on marked, those that ring lit */
static void graph_chords(const ui_view *v)
{
    static const uint8_t X[5] = { 4, 50, 96, 145, 191 };
    uint16_t c = tcol(v);
    for (int i = 0; i < 10; i++) {
        int x = X[i % 5], y = Y_GRAPH + 4 + i / 5 * 47;
        if (!gfx_visible(x, y, 44, 45)) continue;
        int lit = i == v->om_cur && v->om_on, half = i == v->om_next || (i == v->om_cur && !v->om_on);
        const char *sx = omni_suffix[v->om_ch[i] / 12];
        uint16_t t = lit ? BG : v->dim ? C_GRAY : C_HI;
        rect(x, y, 44, 45, gfx_mix(BG, c, lit ? 32u : half ? 15u : v->dim ? 4u : 7u));
        chord_name(x + 1, sx[0] ? y + 2 : y + 10, 42, omni_note(v->om_ch[i] % 12, v->om_key, v->om_min), sx, 1, t);
    }
    for (int w = 0; w < 16; w++) {
        int on = (v->om_lit >> w) & 1u, mark = (v->om_lit >> (16 + w)) & 1u;
        rect(4 + w * 29 / 2 + w / 8, Y_GRAPH + 106, 13, 12, on ? c : gfx_mix(BG, C_HI, v->dim ? 3u : mark ? 12u : 5u));
    }
}
/* GLISS: the four notes, high ones
 * up, from the chord before (left of the line: the new one struck) to where they stay. Still: drawn again when a knob or the chord moves */
static void graph_gliss(const ui_view *v)
{
    uint16_t c = v->dim ? C_GRAY : tcol(v); int lo = 127, hi = 0;
    for (int i = 0; i < 4; i++) { const omni_path *p = &v->om_path[i];
        for (int k = -2; k < p->n; k++) { int x = k < -1 ? p->was : k < 0 ? p->from : p->way[k] & 127; if (x < lo) lo = x; if (x > hi) hi = x; } }
#define GX(t) (38 + (t) * 164 / v->om_span)               /* (t: half legs) */
#define GH(n) (((n) - lo) * 104 / (hi > lo ? hi - lo : 1) * 16)
    base_line();
    for (int t = 0; t <= v->om_span; t += 2) rect(GX(t), Y_GRAPH + 4, 1, 106, gfx_mix(BG, C_HI, t ? 3u : 8u));   /* (the grid: RATE) */
    for (int i = 0; i < 4; i++) {
        const omni_path *p = &v->om_path[i]; int t = p->lead;
        from(0, GH(p->was), c, 0); to(38, QH, GC_LINE); to(38, GH(p->from), GC_LINE); to(GX(t), QH, GC_LINE);
        for (int k = 0; k < p->n; k++, t += 2) { int x = GX(t + 2); to(p->way[k] & OG_FULL ? x : GX(t) + (x - GX(t)) * 5 / 11, GH(p->way[k] & 127), GC_EASE); to(x, QH, GC_LINE); }
        to(GFX_W, QH, GC_LINE);
    }
}
/* STRUM: the strings, high ones up, each struck in its turn from left to right, as tall as it is loud, ringing on from there; under them,
 * in a rhythm, its 16 places, struck from the bass up or (hung from the top) down. Still, as GLISS's */
static void graph_strum(const ui_view *v)
{
    uint16_t c = v->dim ? C_GRAY : tcol(v); int h = v->st_rhy ? 78 : 112;
    for (int i = 0; i < v->st_n; i++) {
        int x = 14 + v->st_x[i], g = h / v->st_n, y = Y_GRAPH + 4 + h - g / 2 - i * g, a = 2 + v->st_v[i] * (g - 4) / 100;
        rect(8, y, x - 8, 1, gfx_mix(BG, C_HI, 5u));
        rect(x, y, 232 - x, 1, gfx_mix(BG, c, 16u));
        rect(x - 1, y - a / 2, 4, a, c);
    }
    if (!v->st_rhy) return;
    for (int i = 0; i < 16; i++) {
        int x = 8 + i * 14 + i / 4, p = v->st_pl[i], k = p & 3, y = Y_GRAPH + 90, t = k == 2 ? 26 : 15;
        if (p & 8) break;
        if (!k) { rect(x, y + 25, 11, 1, C_LINE); continue; }
        rect(x, p & 4 ? y : y + 26 - t, 11, t, k == 2 ? c : gfx_mix(BG, c, 18u));
    }
}
/* the FM-1's 27 keys. SPLIT: the chord held over them, the left hand's side in the track's colour, the melody's plain, what
 * sounds lit. SEL: the notes of the scale, its root lit */
static uint16_t key_col(const ui_view *v, int k, int black)
{
    uint16_t c = tcol(v); int lit = v->om_lit >> k & 1;
    if (v->om == 1) return !lit ? gfx_mix(BG, C_HI, black ? 2u : 4u) : (53 + k) % 12 == v->om_key ? c : gfx_mix(BG, c, black ? 11u : 14u);
    if (lit) return black ? litc(c) : c;
    return k < v->om_pt ? gfx_mix(BG, c, black ? 9u : v->dim ? 7u : 14u) : gfx_mix(BG, C_HI, black ? 3u : v->dim ? 4u : 7u);
}
static void graph_split(const ui_view *v)
{
    static const uint8_t W[16] = { 0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26 };
    uint16_t c = tcol(v);
    if (v->om_name[0]) chord_name(8, Y_GRAPH + 14, 224, v->om_name, v->om_name + 1 + (v->om_name[1] == 'b' || v->om_name[1] == '#'), 0, v->om_on ? C_HI : gfx_mix(BG, c, 16u));
    int y = Y_GRAPH + 54, i;
    if (!gfx_visible(0, y, GFX_W, 62)) return;
    for (i = 0; i < 16; i++) rect(8 + i * 14, y, 13, 62, key_col(v, W[i], 0));
    for (i = 0; i < 15; i++) if (W[i + 1] - W[i] == 2) {
        int k = W[i] + 1, x = 8 + i * 14 + 9;
        rect(x, y, 9, 38, BG);
        rect(x + 1, y, 7, 37, key_col(v, k, 1));
    }
}
static void graph_big(const ui_view *v)
{
    if (!gfx_visible(0, Y_GRAPH, GFX_W, H_GRAPH)) return;
    if (v->om) { if (v->om == 5) graph_strum(v); else if (v->om == 4) graph_gliss(v); else if (v->om == 3) graph_chords(v); else graph_split(v); return; }
    if (v->chop_n && !v->wave) {                     /* KIT: 16 cells, a sound */
        uint16_t c = tcol(v);                        /* each, in the white keys' order (4 a row); the one last played lit. SEL: their chords */
        int n = v->chop_n < 16 ? v->chop_n : 16;
        for (int j = 0; j < n; j++) {
            int x = 4 + (j & 3) * 58, y = Y_GRAPH + 2 + (j >> 2) * 30, hit = v->chop_lit >> j & 1;
            rect(x, y, 56, 28, gfx_mix(BG, c, hit ? 32u : 7u));
            int k = (j + v->chop_s) % n, i = 0; char b[12];   /* (the sound it plays; by the name given in the editor) */
            if (v->kit_sheet) for (; i < 6 && v->kit_sheet[10 * k + i] >= ' ' && v->kit_sheet[10 * k + i] < 127; i++) b[i] = (char)v->kit_sheet[10 * k + i];
            else for (; v->tile[k].text[i]; i++) b[i] = v->tile[k].text[i];   /* (SEL: the chord or the note it plays) */
            b[i] = 0; if (!i || b[0] == ' ') *put_u(b, (uint32_t)k + 1u) = 0;
            fs(x + 1, y + 5, 54, b, hit ? BG : C_HI, 1);
            if (v->kit_vol) rect(x + 3, y + 24, 50 * v->kit_vol[k] / 100, 2, hit ? gfx_mix(BG, c, 12u) : gfx_mix(BG, c, 14u));   /* its volume */
        }
        return;
    }
    if (v->wave) { graph_wave(v); return; }
    /* no picture (nothing moves by itself): the four knobs as
     * faders, as FX's sends, the knob turned white; drawn again only when a value moves */
    graph_bars(v, tcol(v), 1);
}
/* the four knobs as faders (num: amounts only) */
static void graph_bars(const ui_view *v, uint16_t c, int num)
{
    int oy = Y_GRAPH + G_OY;
    if (!gfx_visible(0, oy, GFX_W, 100)) return;
    for (int i = 0; i < 4; i++) {
        if (!v->knob[i].label || v->knob[i].bar < 0) continue;
        const char *val = v->knob[i].value;   /* (a fader for an amount; a name, POLY, SIN, OFF: none) */
        if (num && !((val[0] >= '0' && val[0] <= '9') || ((val[0] == '-' || val[0] == '+') && val[1] >= '0' && val[1] <= '9'))) continue;
        int h = v->knob[i].bar * 80 / 100, x = i * 60 + 28;
        rect(x, oy + 10, 1, 80, C_LINE);
        uint16_t k = hot(v, i) ? HOT : v->knob[i].col ? v->knob[i].col : c;
        rect(x, oy + 90 - h, 1, h, k);
        rect(x - 3, oy + 90 - h, 7, 1, k);
    }
}
/* the arpeggiator: what it plays of the chord held, 16 steps */
static void graph_arp(const ui_view *v, uint16_t c)
{
    int oy = Y_GRAPH + G_OY;
    if (!gfx_visible(0, oy, GFX_W, 100)) return;
    for (int i = 0; i < v->arp_n && i < 16; i++) {
        int x = 6 + i * 14 + i / 4 * 4;
        if (v->arp_seq[i] == 255) { rect(x, oy + 85, 8, 1, C_DIM); continue; }
        int y = oy + 80 - v->arp_seq[i] * 60 / 100;
        if ((v->arp_tie >> i) & 1u) rect(x + 8, y + 2, 6 + (i % 4 == 3) * 4, 2, scale565(c, 3, 5));   /* (a slide: on to the next) */
        rect(x, y, 8, 6, (v->arp_soft >> i) & 1u ? scale565(c, 3, 5) : c);
    }
}
/* the button's pages as GLO > MIX's rows: the one shown lit and
 * underlined in the track's colour, the others dim; spread over x0..236, or (too many) a window round the one shown, a
 * dim mark at a side cut */
static void draw_tabs(const ui_view *v, int x0, int y)
{
    int n = v->ntab, at = v->tab_at, room = 236 - x0, w[10], s = 0, e;
    if (!n || !gfx_visible(x0, y, GFX_W - x0, 20)) return;
    for (int k = 0; k < n; k++) w[k] = ws(v->tab[k]);
    for (;;) {                                           /* the first shown: the one shown and the next fit after it */
        int t = 0; e = at + 1 < n ? at + 1 : at;
        for (int k = s; k <= e; k++) t += w[k] + 8;
        if (t - 8 <= room - (s ? 6 : 0) - (e < n - 1 ? 6 : 0) || s == at) break;
        s++;
    }
    int t = 0; e = s;
    while (e < n && t + w[e] <= room - (s ? 6 : 0) - (e < n - 1 ? 6 : 0)) t += w[e++] + 8;
    int gap = 8;
    if (!s && e == n && n > 1) { gap = (room - t + 8 * n) / (n - 1); if (gap > 16) gap = 16; }   /* (all of them: spread as MIX's) */
    int x = x0;
    if (s) { rect(x, y + 6, 2, 6, G3); x += 6; }
    for (int k = s; k < e; k++) {
        ts(x, y, v->tab[k], k == at ? C_HI : G3);
        if (k == at) rect(x, y + 17, w[k], 2, tcol(v));
        x += w[k] + gap;
    }
    if (e < n) rect(234, y + 6, 2, 6, G3);
}
/* the foot: the 16 steps in view as thin bars (the playhead under), then the button's pages */
static void draw_foot(const ui_view *v)
{
    if (!gfx_visible(0, Y_FOOT - 2, GFX_W, 40)) return;
    rect(0, Y_FOOT - 2, 240, 1, C_LINE);
    for (int i = 0; i < 16; i++) {
        uint8_t f = v->cells[v->trk][i];
        int sx = 6 + i * 14 + i / 4 * 4;
        if (f & UC_OUT) continue;
        if (f & UC_NOTE) rect(sx, Y_FOOT + 2, 2, 9, tcol(v));
        else rect(sx, Y_FOOT + 9, 2, 2, C_DIM);
        if (f & UC_PLAY) rect(sx - 1, Y_FOOT + 13, 3, 3, WHITE);
    }
    draw_tabs(v, 4, Y_FOOT + 18);
}
/* (show what the sound does, no sentence) the sample drawn: its peaks as one stroke over a faint fill;
 * SAMPLE: its loop lit; a break of yours: its cuts, the slice played lit */
static void graph_wave(const ui_view *v)
{
    if (!gfx_visible(0, Y_GRAPH, GFX_W, H_GRAPH)) return;
    uint16_t c = tcol(v); int top = YB - 96;
    if (v->wv_ls != 255) rect(8 + 2 * v->wv_ls, top, 2 * (v->wv_le - v->wv_ls + 1), 98, gfx_mix(BG, c, 5u));
    for (int j = 0; j < v->wcut_n; j++) {
        int a = v->wcut[j], b = v->wcut[j + 1];
        if (j == v->wv_hit) rect(8 + 2 * a, top, 2 * (b - a), 98, gfx_mix(BG, c, 9u));
        if (j) rect(8 + 2 * a, top, 1, 98, C_LINE);
    }
    gfx_poly(v->wave, 8, 112, YB, c, gfx_mix(BG, c, 7u));
}
/* the sound chosen's filter (FILTERS, FILTER) or envelope (ENVELOPES, AMP):
 * one clean 2 px stroke in the track's colour over a faint fill */
static void graph_drums(const ui_view *v, uint16_t c)
{
    if (!gfx_visible(0, Y_GRAPH, GFX_W, H_GRAPH)) return;
    int a = v->shape_a, b = v->shape_b;
    base_line();
    if (a > 100) return;                                   /* (a sound without: the line alone) */
    from(8, 0, c, gfx_mix(BG, c, 7u));
    if (v->shape_kind == 2) {                              /* ENVELOPE: up in ATTACK, down in DECAY (by its root: short ones seen), CURVE bends */
        int sq = 0; while ((sq + 1) * (sq + 1) <= b * 100) sq++;
        int at = 2 + a * 48 / 100, cu = v->shape_c / 34;
        to(8 + at, 92 * 16, GC_LINE); to(16 + at + sq * (208 - at) / 100, 0, cu ? GC_FALL - 1 + cu : GC_LINE);
    } else {                                               /* FILTER: TYPE's shape, TONE the cutoff, RESO the peak at it */
        static const uint8_t F[7][5] = {                   /* px: high before it, at it, after it; how wide it goes there, and from there */
            { 60, 60, 0, 18, 45 }, { 0, 60, 60, 45, 18 }, { 0, 60, 0, 45, 45 }, { 0, 60, 0, 27, 27 },   /* LP HP BP BP2 */
            { 60, 8, 60, 18, 18 }, { 40, 80, 40, 22, 22 }, { 60, 60, 0, 18, 27 } };                     /* NOTCH PEAK LP2 */
        const uint8_t *f = F[v->shape_c]; int x = 8 + a * 222 / 100;
        from(-60, 16 * f[0], c, QF); to(x - f[3], QH, GC_LINE);
        to(x, 16 * f[1] + (f[1] == 60 ? b * 512 / 100 : 0), GC_EASE); to(x + f[4], 16 * f[2], GC_EASE); to(GFX_W + 60, QH, GC_LINE);
    }
}
/* the synths' ADSR: HALO's as it is heard (ev), else
 * drawn from its four values; its parts A D S R: those of the knobs being turned lit, on their length of the base line too;
 * behind it the sound's own, once a knob has left it */
static void graph_adsr(const ui_view *v, uint16_t c)
{
    static const char N[4][4] = { "ATK", "DEC", "SUS", "REL" };
    if (!gfx_visible(0, Y_GRAPH, GFX_W, H_GRAPH)) return;
    int e[5] = { 0, 2 + v->prm[SP_ATK] * 26 / 100, 0, 109 - v->prm[SP_REL] * 28 / 100, 112 }, sus = v->prm[SP_SUS] * 1472 / 100, lit = 0;   /* (the columns where they begin, 2 px each) */
    e[2] = e[1] + 3 + v->prm[SP_DEC] * 26 / 100;
    if (v->ev_on) for (int j = 0; j < 3; j++) e[j + 1] = v->ev_part[j];
    for (int k = 0; k < 4; k++) if (hot(v, k) && v->knob[k].label) for (int j = 0; j < 4; j++) {
        const char *l = v->knob[k].label; int i = 0; while (i < 3 && l[i] == N[j][i]) i++;
        if (i == 3 && !l[3]) lit |= 1 << j;
    }
    base_line();
    for (int g = 0, two = v->ev_on > 1; ; g++) {           /* (two: what is under it, the sound's own, then its strokes) */
        from(8, 0, c, 0);
        for (int j = 0; j < 4; j++) {
            int x = 8 + 2 * e[j], w = e[j + 1] - e[j], in = (lit >> j) & 1; uint16_t col = g < two ? 0 : in ? HOT : c, fill = g ? 0 : gfx_mix(BG, c, in ? 12u : 7u);
            if (j) rect(x, YB + 2, 1, 4, C_DIM);
            if (in) rect(x, YB + 2, 2 * w, 2, HOT);
            if (v->ev_on) gfx_poly(v->ev[0] + e[j], x, w + (j < 3), YB, col, fill);
            else { QC = col; QF = fill; to(x + 2 * w, !j ? 92 * 16 : j < 3 ? sus : 0, j & 1 ? GC_FALL : GC_LINE); }   /* (attack straight; decay and release fall as the voice does) */
        }
        if (g == two) break;
        gfx_poly(v->ev[1], 8, 112, YB, gfx_mix(BG, c, 12u), 0);
    }
}
static void graph_lfo(const ui_view *v, uint16_t c)       /* two cycles, 40 px up and down */
{
    if (!gfx_visible(0, Y_GRAPH, GFX_W, H_GRAPH)) return;
    enum { MID = 46 * 16, TOP = 86 * 16, LOW = 6 * 16 };
    int wv = (v->prm[SP_LWAVE] * 4 + 50) / 100; uint32_t r = 0x2545F491u;
    base_line();
    from(8, !wv ? MID : wv == 1 ? LOW : TOP, c, gfx_mix(BG, c, 7u));
    if (!wv) for (int k = 1; k <= 56; k++) to(8 + 4 * k, MID + (int)(640.0f * gfx_sin((float)k * (1.0f / 28.0f))), GC_LINE);
    else if (wv > 3) for (int x = 8; x < 232; x += 38) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; int h = MID + ((int)(r >> 25) - 64) * 10; if (x > 8) to(x, h, GC_LINE); else QH = h; to(x + 38, h, GC_LINE); }
    else for (int x = 64, k = 0; k < 4; x += 56, k++) {   /* (half a cycle) */
        if (wv == 1) to(x, k & 1 ? LOW : TOP, GC_LINE);
        else if (wv == 3) { to(x, QH, GC_LINE); if (k < 3) to(x, TOP + LOW - QH, GC_LINE); }
        else if (k & 1) { to(x, LOW, GC_LINE); if (k < 3) to(x, TOP, GC_LINE); }
    }
}
/* DIST: the wave that comes out, over the one that went in; CHORUS: where its left and its right go */
static void graph_two(const ui_view *v, uint16_t c)
{
    if (!gfx_visible(0, Y_GRAPH, GFX_W, H_GRAPH)) return;
    rect(8, YB - 46, 224, 1, C_LINE);
    for (int g = 1; g >= 0; g--) gfx_poly(v->ev[g], 8, 112, YB, g ? gfx_mix(BG, c, 15u) : c, 0);
}
static void page_frame(const ui_view *v)
{
    draw_head(v);
    uint16_t c = tcol(v);
    columns(v);
    switch (v->page) {
    case UI_ENV: graph_adsr(v, c); break;
    case UI_LFO: graph_lfo(v, c); break;
    case UI_FX: graph_bars(v, c, 0); break;
    case UI_ARP: graph_arp(v, v->dim ? C_DIM : c); break;
    case UI_SLICER:                                      /* a step that plays a full bar; GATE a closed
                                                            step as high as it stays open; STUT hatched (it repeats); the playing one */
        if (gfx_visible(0, Y_GRAPH, GFX_W, H_GRAPH))
            for (int i = 0; i < 16; i++) {
                int x = 6 + i * 14 + i / 4 * 2, y0 = Y_GRAPH + 14, h = 90; uint16_t col = v->slc_mode ? c : C_DIM;
                if ((v->slc_pat >> i) & 1u) rect(x, y0, 11, h, col);
                else if (v->slc_mode == 2) for (int y = y0; y < y0 + h; y += 4) rect(x, y, 11, 1, col);
                else { int o = h * (100 - v->slc_depth) / 100; rect(x, y0 + h - 1, 11, 1, C_LINE); if (o) rect(x, y0 + h - o, 11, o, C_DIM); }
                if (v->slc_mode && i == v->slc_at) rect(x, y0 + h + 4, 11, 3, WHITE);
            }
        break;
    default: if (v->shape_kind == 3) graph_two(v, c); else if (v->shape_kind) graph_drums(v, c); else graph_big(v); break;
    }
    draw_foot(v);
}

/* ---------------------------------------------------------------- TRACKS */
static void page_home(const ui_view *v)              /* HOME: every track, its sound, its steps, its level */
{
    te_header(v);
    for (int i = 0; i < UI_NTRK; i++) {
        int y = 40 + i * 36, sel = i == v->trk, silent = v->mute[i] || !v->level[i];
        if (!gfx_visible(0, y, GFX_W, 36)) continue;
        uint16_t col = v->col[i], dm = dimc(col), on = litc(col), off = scale565(col, 1, 5), offt = scale565(col, 3, 5);   /* (lit brighter, off darker) */
        ui_tint(col);                                /* each row in its own track's pastels, never another's */
        char nm[2] = { (char)('1' + i), 0 };
        rect(2, y + 2, 26, 28, sel ? on : off);
        tsc(15, y + 8, nm, sel ? BG : offt);
        /* the track's name by its number, as its square: lit (its colour, black) when chosen, else dim; its sound */
        int nx = 30 + ws(v->kind[i]) + 8 + 6; rect(30, y + 2, nx - 36, 15, sel ? on : off); ts(34, y + 1, v->kind[i], sel ? BG : offt);
        fs(nx, y + 1, 196 - nx, v->sound[i], sel ? WHITE : G4, 0);
        if (v->rec[i]) { rect(200, y + 2, 36, 15, TE_RED); ts(206, y + 1, "REC", WHITE); }
        else if (v->solo[i]) { rect(200, y + 2, 36, 15, WHITE); ts(202, y + 1, "SOLO", BG); }
        else if (v->mute[i]) ts(204, y + 1, "MUTE", G3);
        for (int j = 0; j < 16; j++) {
            uint8_t f = v->cells[i][j];
            int x = 34 + j * 10;
            if (f & UC_OUT) continue;
            uint16_t cc = (f & UC_NOTE) ? (silent ? G3 : sel ? col : dm) : G1;
            rect(x, y + 21, 8, 9, cc);
            if ((f & UC_NOTE) && !sel && !silent) rect(x, y + 21, 8, 2, col);
            if (f & UC_PLAY) rect(x, y + 31, 8, 2, WHITE);
        }
        rect(198, y + 23, 38, 5, G1);
        if (!silent) rect(198, y + 23, v->level[i] * 38 / 100, 5, sel ? col : G3);
    }
    ui_tint(tcol(v));
    dials(v, 184, 1);
}

static void page_mix(const ui_view *v)               /* GLO > MIX: the 4 tracks side by side, as the editor's */
{
    static const char *const ROW[6] = { "LEVEL", "PAN", "FILTER", "CHO", "DLY", "REV" };
    te_header(v);
    for (int i = 0; i < UI_NTRK; i++) {
        int cx = 30 + 60 * i, x0 = cx - 28, sel = i == v->trk, silent = v->mute[i] || !v->level[i];
        if (!gfx_visible(x0, 40, 56, 160)) continue;
        uint16_t col = v->col[i], on = litc(col), off = scale565(col, 1, 5), offt = scale565(col, 3, 5);
        ui_tint(col);                                    /* (each strip in its own track's pastels) */
        rect(x0, 42, 56, 15, sel ? on : off);            /* its name, lit when chosen */
        tsc(cx, 41, v->kind[i], sel ? BG : offt);
        rect(cx - 9, 62, 10, 80, G1); rect(cx + 4, 62, 4, 80, G1);   /* the fader, the meter beside it */
        { int h = v->level[i] * 80 / 100; rect(cx - 9, 142 - h, 10, h, silent ? G3 : col); }
        { int h = v->mx_vu[i] * 80 / 100; rect(cx + 4, 142 - h, 4, h, v->mx_vu[i] >= 98 ? TE_RED : on); }
        int r = v->mx_row - 1;
        if (r) {                                         /* the row turned: where it stands */
            rect(cx - 24, 147, 48, 5, G1);
            if (r == 1) { rect(cx - 1, 145, 2, 9, G2); rect(cx - 2 + v->mx_pan[i] * 44 / 100, 146, 4, 7, C_HI); }
            else if (r == 2) { int f = v->mx_flt[i] * 24 / 100; rect(f < 0 ? cx + f : cx, 147, f < 0 ? -f : f, 5, C_HI); rect(cx - 1, 145, 2, 9, G2); }
            else rect(cx - 24, 147, v->mx_snd[i][r - 3] * 48 / 100, 5, C_HI);
        }
        fs(x0, 155, 56, v->knob[i].value, hot(v, i) ? HOT : C_HI, 1);
        if (v->mute[i]) { rect(cx - 26, 175, 24, 15, col); tsc(cx - 14, 174, "M", BG); }
        else { frame1(cx - 26, 175, 24, 15, G2); tsc(cx - 14, 174, "M", G3); }
        if (v->solo[i]) { rect(cx + 2, 175, 24, 15, WHITE); tsc(cx + 14, 174, "S", BG); }
        else { frame1(cx + 2, 175, 24, 15, G2); tsc(cx + 14, 174, "S", G3); }
    }
    ui_tint(tcol(v));
    if (SAY) { dials(v, 196, 1); return; }
    if (!gfx_visible(0, 214, GFX_W, 26)) return;
    int w = 0; for (int k = 0; k < 6; k++) w += ws(ROW[k]);
    int gap = (232 - w) / 5, x = 4;
    for (int k = 0; k < 6; k++) {                        /* the rows SELECT turns, the one on the knobs lit */
        int wk = ws(ROW[k]);
        ts(x, 218, ROW[k], k == v->mx_row - 1 ? C_HI : G3);
        if (k == v->mx_row - 1) rect(x, 235, wk, 2, tcol(v));
        x += wk + gap;
    }
}

/* ---------------------------------------------------------------- REC: armed, its count-in, a free take */
static void rec_rows(const ui_view *v, int y0)
{
    for (int i = 0; i < UI_NTRK; i++) {
        int y = y0 + i * 19, armed = i == v->trk;
        if (!gfx_visible(0, y, GFX_W, 21)) continue;
        if (armed) { rect(0, y, 240, 18, TE_RED); rect(1, y + 1, 238, 16, BG); }
        rect(4, y + 2, 11, 14, armed ? v->col[i] : dimc(v->col[i]));
        ts(22, y + 1, v->kind[i], armed ? WHITE : G3);
        for (int j = 0; j < 16; j++) {
            uint8_t f = v->cells[i][j];
            rect(106 + j * 8, y + 4, 6, 11, (f & UC_NOTE) ? (armed ? v->col[i] : dimc(v->col[i])) : (f & UC_OUT) ? BG : G1);
        }
    }
}
static void page_rec(const ui_view *v)
{
    char b[16];
    te_header(v);
    if (v->rec_kind == 4) {                              /* a free take: its seconds, the loop it would make */
        if (gfx_visible(0, 42, GFX_W, 106)) {
            int n = v->take_secs > 99 ? 99 : v->take_secs;
            disc(18, 72, 9, v->blink ? TE_RED : dimc(TE_RED));
            *put_u(b, (uint32_t)n) = 0; tl(108 - wl(b), 60, b, WHITE);   /* (the seconds in the large type) */
            ts(112, 86, "s", G3);
            rect(132, 48, 1, 54, G1);
            if (v->take_bars) {
                *put_u(b, v->take_bars) = 0;
                tl(146, 46, b, tcol(v));
                ts(146 + wl(b) + 6, 60, v->take_bars == 1 ? "BAR" : "BARS", G3);
                *put_u(b, v->take_bpm) = 0;
                int x = ts(146, 84, b, WHITE); ts(x + 4, 84, "BPM", G3);
            } else tl(146, 46, "--", G3);
            tsc(120, 122, "PRESS REC ON THE 1", TE_RED);
        }
        rec_rows(v, 148);
        if (SAY) fs(4, 224, 232, SAY, BAD ? TE_RED : WHITE, 1);
        else { ts(4, 224, "REC: CLOSE", G3); tsr(236, 224, "PLAY: DROP", G3); }
        return;
    }
    if (gfx_visible(0, 42, GFX_W, 64)) {
        static const char *const L1[3] = { "PLAY FREELY", "PLAY A NOTE", "PRESS PLAY" };
        static const char *const L2[3] = { "THEN REC ON THE 1", "IT STARTS THE LOOP", "4 CLICKS, THEN REC" };
        static const char *const L3[3] = { "THE TEMPO FOLLOWS", "PLAY: GO  REC: OFF", "REC: CANCEL" };
        if (v->rec_kind == 3) {
            b[0] = (char)('0' + v->count_n % 10); b[1] = 0; tl(100, 58, b, WHITE);
            disc(60, 73, 12, TE_RED);
            ts(144, 56, "COUNT-IN", G4);
            ts(144, 76, "REC: CANCEL", G3);
        } else {
            int m = v->rec_kind % 3;
            disc(28, 72, 18, v->blink ? TE_RED : dimc(TE_RED));
            disc(28, 72, 7, BG);
            ts(60, 48, L1[m], WHITE);
            ts(60, 66, L2[m], G4);
            ts(60, 84, L3[m], G3);
        }
    }
    rec_rows(v, 106);
    dials(v, 184, 1);
}

/* ---------------------------------------------------------------- the layers: 16 tiles as the 16 white keys */
/* its title, and beside it what is said, else a line on it (PUNCH: its FADE over it); locked open: LOCK */
static void layer_title(const ui_view *v)
{
    if (!gfx_visible(0, 0, GFX_W, 40)) return;
    int x = fit(&font_l, 4, 7, 146, v->title, v->title_col ? v->title_col : tcol(v), 0) + 10;
    if (v->head_r[0] && !SAY) { ts(x, 2, v->head_r, G3); fs(x, 16, 236 - x, v->sub, G3, 0); }
    else lines(x, 16, 2, 236 - x, v->locked ? 46 : 0, SAY ? SAY : v->sub, !SAY ? G3 : BAD ? TE_RED : WHITE, 0);
    if (v->locked) { rect(194, 2, 42, 15, WHITE); tsc(215, 2, "LOCK", BG); }
    rect(0, 39, 240, 1, G1);
}
static const uint8_t AFTER[11] = { 0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14 };   /* the white key each black one follows */
static void tile_mark_cond(int x, int flags, uint16_t fg, int y)
{
    if (flags & TF_FILL) { rect(x + 4, y + 7, 2, 7, fg); rect(x + 4, y + 7, 5, 2, fg); rect(x + 4, y + 10, 4, 2, fg); }
    else if (flags & TF_NOFILL) for (int d = 0; d < 6; d++) { rect(x + 4 + d, y + 7 + d, 2, 2, fg); rect(x + 9 - d, y + 7 + d, 2, 2, fg); }
}
/* SOUNDS as a list, as an iPod classic's: seven rows of the page's 16 (the key that picks each on the
 * left: its number in the category), the sound playing on a band of the track's colour, shaded top to foot; the favourites a rose dot; a thin
 * bar on the right for where the rows are among the 16 */
static void list_rows(const ui_view *v)
{
    enum { Y0 = 41, RH = 20, NR = 7 };
    int n = 0, cur = -1;
    for (int i = 0; i < 16; i++) if (v->tile[i].style != T_NONE) { n = i + 1; if (v->tile[i].style == T_WHITE) cur = i; }
    int top = cur < 0 ? 0 : cur - NR / 2;
    if (top > n - NR) top = n - NR;
    if (top < 0) top = 0;
    uint16_t col = v->title_col ? v->title_col : tcol(v);
    int lum = 2 * ((col >> 11) << 3) + 5 * (((col >> 5) & 63) << 2) + ((col & 31) << 3);
    uint16_t ink = lum > 1100 ? BG : WHITE;
    char k[8];
    for (int r = 0; r < NR; r++) {
        int i = top + r, y = Y0 + r * RH;
        if (i >= n || !gfx_visible(0, y, GFX_W, RH)) continue;
        const ui_tile *t = &v->tile[i];
        int on = t->style == T_WHITE;
        if (on) for (int l = 0; l < RH; l++) rect(0, y + l, 232, 1, gfx_mix(col, l < RH / 2 ? WHITE : BG, l < RH / 2 ? 7 - l : (l - RH / 2) * 3 / 2));
        else rect(10, y + RH - 1, 214, 1, G1);
        *put_u(k, (uint32_t)(v->list_base + i + 1)) = 0;
        ts(6, y + 2, k, on ? ink : G3);
        char nm[24]; int l = 0;                          /* (DX7 names: " -RHODES- ", "VOICE    1": one space) */
        for (const char *q = t->text; *q && l < 23; q++) if (*q != ' ' || (l && q[1] && q[1] != ' ')) nm[l++] = *q;
        nm[l] = 0;
        int x = fs(32, y + 2, 164, l ? nm : "--", on ? ink : t->style == T_EMPTY ? G3 : WHITE, 0);
        if (t->flags & TF_EDIT) ts(x + 5, y + 2, "*", ink);
        if (t->flags & TF_DOT) disc(212, y + RH / 2, 3, on ? ink : LV_ROSE);
        if (on) ts(222, y + 2, ">", ink);
    }
    if (n > NR && gfx_visible(234, Y0, 6, NR * RH)) {
        rect(235, Y0, 3, NR * RH, G1);
        rect(235, Y0 + top * RH * NR / n, 3, NR * NR * RH / n, col);
    }
}
static void tiles(const ui_view *v)
{
    for (int i = 0; i < 16; i++) {
        const ui_tile *t = &v->tile[i];
        int r = i / 4, c = i % 4, x = 2 + c * 60, y = 40 + r * 36 + 2;
        if (!gfx_visible(x, y, 56, 34) || t->style == T_NONE) continue;   /* (34: a Q's tail) */
        uint16_t col = t->col ? t->col : tcol(v), bg = G1, fg = G3, top = 0;
        int blink_off = (t->flags & TF_BLINK) && !v->blink;
        switch (t->style) {
        case T_ON: bg = col; fg = BG; break;
        case T_WHITE: bg = WHITE; fg = BG; break;
        case T_RED: bg = TE_RED; fg = WHITE; break;
        case T_FRAME: bg = G1; fg = col; top = col; break;
        case T_DIM: bg = G1; fg = G4; break;
        default: bg = G1; fg = G3; break;               /* T_EMPTY */
        }
        if (blink_off) { bg = G1; fg = col; top = col; }
        if (t->flags & TF_BAR) top = t->style == T_ON ? WHITE : col;
        if (t->flags & TF_PLAY) top = WHITE;
        rect(x, y, 56, 32, bg);
        if (top) rect(x, y, 56, 3, top);
        char a[40], tn[16];
        const char *s = t->text; while (*s == ' ') s++;
        int l = 0, spc = 0; for (int q = 0; s[q] && l < 15; q++) if (s[q] != ' ' || s[q + 1] != ' ') { spc |= s[q] == ' '; tn[l++] = s[q]; }
        while (l && tn[l - 1] == ' ') l--;
        tn[l] = 0;                                       /* (DX7 names: " -RHODES- ", "VOICE    1": one space) */
        if (l < 2 || ws(tn) <= (spc ? 52 : 56)) tsc(x + 28, y + 7, tn, fg);   /* (one line while it fits at its own width, else two) */
        else { const char *b = part(tn, 68, a); fs(x, y + 2, 56, a, fg, 1); fs(x, y + 16, 56, b, fg, 1); }
        if (t->flags & TF_DOT) rect(x + 50, y + 5, 3, 3, fg);
        tile_mark_cond(x, t->flags, fg, y - 2);
    }
}
/* the 27 keys as a keyboard, four rows of four white keys with the black keys between them (PUNCH, MUTE, KEY) */
static void key_tiles(const ui_view *v)
{
    for (int r = 0; r < 4; r++) {
        int y0 = 40 + r * 36;
        if (!gfx_visible(0, y0, GFX_W, 38)) continue;
        for (int c = 0; c < 4; c++) {
            const ui_tile *t = &v->tile[r * 4 + c];
            int x = 2 + c * 60, on = t->style == T_WHITE, off = t->style == T_EMPTY;   /* (MUTE: EMPTY, muted) */
            ui_tint(t->col ? t->col : tcol(v));
            rect(x, y0 + 19, 56, 17, on ? WHITE : off ? BG : G1);
            if (!on && !off) rect(x, y0 + 19, 56, 2, dimc(t->col ? t->col : tcol(v)));
            if (off) frame1(x, y0 + 19, 56, 17, G1);
            fs(x, y0 + 20, 56, t->text, on ? BG : off ? C_DIM : G4, 1);
        }
        for (int i = 0; i < 11; i++) {
            const ui_tile *t = &v->btile[i];
            int w = AFTER[i], x;
            if (w / 4 != r) continue;
            x = w % 4 < 3 ? 60 * (w % 4 + 1) - 26 : 238 - 52;
            int on = t->style == T_WHITE;
            ui_tint(t->col ? t->col : tcol(v));
            if (!on) rect(x, y0, 52, 17, G2);
            rect(x + 1, y0 + 1, 50, 15, on ? WHITE : BG);
            fs(x + 1, y0 + 1, 50, t->text, on ? BG : t->style == T_EMPTY ? C_DIM : G3, 1);
        }
    }
    ui_tint(tcol(v));
}

/* ---------------------------------------------------------------- SONG: the song, line by line */
static void page_song(const ui_view *v)
{
    layer_title(v);
    if (gfx_visible(0, 40, GFX_W, 144)) {
        char b[16];
        for (int i = 0; i < v->sg_n; i++) {
            const ui_songrow *r = &v->sg[i];
            int y = 44 + i * 27, sel = r->flags & SR_SEL;
            rect(2, y, 236, 24, sel ? G2 : G1);
            if (sel) rect(2, y, 3, 24, WHITE);
            *put_u(b, r->num) = 0; ts(10, y + 4, b, sel ? WHITE : G3);
            *put_u(b, (uint32_t)r->pat + 1u) = 0;
            rect(50, y + 3, 22, 18, r->flags & SR_EMPTY ? G1 : tcol(v)); tsc(61, y + 4, b, r->flags & SR_EMPTY ? G3 : BG);
            char *p = put_u(b, r->bars); const char *u = r->bars == 1 ? " BAR" : " BARS"; while (*u) *p++ = *u++; *p = 0;
            ts(84, y + 4, b, sel ? WHITE : G4);
            if (r->flags & SR_MIX) ts(170, y + 4, "MIX", G3);
            if (r->flags & SR_MUTE) ts(200, y + 4, "OFF", TE_RED);
            if (r->flags & SR_PLAY) { rect(2, y + 22, 236, 2, WHITE); }
        }
        if (!v->sg_n) tsc(120, 100, "EMPTY: KEY 2, THEN PLAY", G3);
    }
    dials(v, 184, 0);
}

/* ---------------------------------------------------------------- CLIPS (SAVE) */
/* the clips as the editor's session grid: a column a track (its name on top), a row a scene (its number or its name, its
 * colour), six of the 16 shown, the four on the keys lit (SELECT moves them). A clip with notes: a faint cell, its name or a ▶; the one
 * playing: full, in its track's colour, its loop's progress dark along its foot; the one waiting for the bar: framed, blinking; a clip
 * held (to copy it): framed white. Under the grid the keys: four white ones a track, a black one after each four's first for the scenes */
/* a scene's colour, chosen in the editor (web/src/live.js SCN_COL, same order) */
static const uint16_t SCN_COL[9] = { 0, LV_ROSE, RGB(255, 64, 64), RGB(255, 150, 40), RGB(255, 220, 60), RGB(90, 220, 110), RGB(60, 210, 230), RGB(61, 140, 255), RGB(235, 235, 235) };
static void page_launch(const ui_view *v)
{
    enum { X0 = 64, CW = 44, KY = 184, ROWS = 6, RH = 20, Y0 = 62 };
    layer_title(v);
    char b[8];
    if (gfx_visible(0, 40, GFX_W, 18)) {
        for (int t = 0; t < 4; t++) tsc(X0 + t * CW + CW / 2 - 1, 40, v->kind[t], t == v->trk ? litc(v->col[t]) : v->col[t]);
        for (int i = 0; i < SEQ_NPAT; i++)               /* (where the four on the keys are among the 16: lit; a scene with clips: grey) */
            rect(4 + i * 3, 45, 2, 9, i >= v->ln_top && i < v->ln_top + 4 ? C_HI : v->tile[i].trks & 15 ? G3 : G1);
    }
    int w0 = v->ln_top < 1 ? 0 : v->ln_top - 1 > SEQ_NPAT - ROWS ? SEQ_NPAT - ROWS : v->ln_top - 1;
    for (int r = w0; r < w0 + ROWS && r < SEQ_NPAT; r++) {
        int y = Y0 + (r - w0) * RH, in = r >= v->ln_top && r < v->ln_top + 4;
        if (!gfx_visible(0, y, GFX_W, RH)) continue;
        const ui_tile *t = &v->tile[r];
        const uint8_t *sn = v->ln_scn ? v->ln_scn[r] : 0;
        int ask = (t->flags & TF_BLINK) && t->style == T_FRAME, q = 0, named = sn && sn[0];
        for (int j = 0; j < 4; j++) q |= v->ln_next[j] == r;
        uint16_t nc = ask ? (v->blink ? WHITE : G3) : !in ? G3 : q && !v->blink ? G3 : C_HI;
        if (t->flags & TF_BAR) rect(0, y + 1, 2, RH - 4, LV_ROSE);   /* (in the chain) */
        int x = 6;
        if (sn && sn[6] && sn[6] <= 8) { disc(8, y + 9, 4, in ? SCN_COL[sn[6]] : gfx_mix(BG, SCN_COL[sn[6]], 10)); x = 15; }
        if (named) { for (int i = 0; i < 6; i++) b[i] = (char)sn[i]; b[6] = 0; } else *put_u(b, (uint32_t)r + 1u) = 0;
        fs(x, y + 1, X0 - 3 - x, b, nc, 0);
        for (int j = 0; j < 4; j++) {
            int x = X0 + j * CW, has = (t->trks >> j) & 1, play = (t->trks >> (4 + j)) & 1;
            uint16_t c = v->mute[j] ? G4 : j == v->trk ? litc(v->col[j]) : v->col[j];
            if (!in) c = gfx_mix(BG, c, 14);
            rect(x, y, CW - 2, RH - 2, play ? c : has ? gfx_mix(BG, c, in ? 6 : 10) : in ? G1 : gfx_mix(BG, G1, 16));
            const uint8_t *cn = v->ln_cln ? v->ln_cln + ((size_t)j * SEQ_NPAT + (size_t)r) * 6u : 0;
            if (cn && cn[0]) { for (int i = 0; i < 6; i++) b[i] = (char)cn[i]; b[6] = 0; fs(x + 4, y - 1, CW - 8, b, play ? BG : has ? c : G3, 0); }
            else if (has || play) play_tri(x + 6, y + (RH - 2 - 9) / 2, 5, 9, play ? BG : c);
            if (play) rect(x, y + RH - 4, (CW - 2) * v->ln_prog[j] / 100, 2, gfx_mix(c, BG, 20));
            if (v->ln_next[j] == r && v->blink) { frame1(x, y, CW - 2, RH - 2, c); frame1(x + 1, y + 1, CW - 4, RH - 4, c); }
            if (v->ln_copy / 5 == r && (v->ln_copy % 5 == 0 || v->ln_copy % 5 == j + 1)) { frame1(x, y, CW - 2, RH - 2, WHITE); frame1(x + 1, y + 1, CW - 4, RH - 4, WHITE); }
        }
    }
    if (!gfx_visible(0, KY, GFX_W, GFX_H - KY)) return;
    for (int i = 0; i < 16; i++) {                       /* the white keys: four a track, in its colour, each its scene's number */
        rect(i * 15, KY, 14, 56, G2);
        rect(i * 15, KY + 50, 14, 6, v->col[i / 4]);
        *put_u(b, (uint32_t)(v->ln_top + i % 4) + 1u) = 0; tsc(i * 15 + 7, KY + 33, b, C_HI);
    }
    for (int j = 0; j < 11; j++) {                       /* the black keys */
        int a = AFTER[j], x = a * 15 + 9;
        rect(x - 1, KY, 12, 30, BG); rect(x, KY, 10, 29, G1);
        if (j < 4) play_tri(x + 3, KY + 16, 5, 9, WHITE);             /* (the first four: the scenes) */
    }
}
/* MENU > SYSTEM, CPU TEST (fw/cputest.S; for one beta): 56 numbers to photograph, "!" one whose result is wrong */
static void page_nums(const ui_view *v)
{
    char b[12];
    ts(4, 0, "CPU TEST", C_HI); tsr(236, 0, "HOME CLOSES IT", C_GRAY);
    for (int i = 0; i < 56; i++) {
        int x = 2 + i / 14 * 60, y = 16 + i % 14 * 16, n = v->nums[i];
        if (!gfx_visible(x, y, 58, 16)) continue;
        *put_u(b, (uint32_t)i) = 0; ts(x, y, b, C_GRAY);
        char *p = b; if ((v->nums_bad[i >> 5] >> (i & 31)) & 1u) *p++ = '!';
        if (n == 0xFFFF) for (const char *q = "STOP"; *q; ) *p++ = *q++;
        else if (n == 0xFFFE) *p++ = '-';
        else {
            p = put_u(p, (uint32_t)(n / 100));
            if (n < 10000) { *p++ = '.'; *p++ = (char)('0' + n / 10 % 10); }
            if (n < 1000) *p++ = (char)('0' + n % 10);
        }
        *p = 0; tsr(x + 56, y, b, C_HI);
    }
}
/* MENU (HOME held): its sections as tabs, their place at the top right; LOAD: where the time goes; else a knob's setting a row */
static void page_menu(const ui_view *v)
{
    char b[16];
    if (gfx_visible(0, 0, GFX_W, 21)) {
        if (SAY) say_head();
        else { ts(4, 1, "MENU", C_HI); char *p = put_u(b, v->tab_at + 1u); *p++ = '/'; *put_u(p, v->ntab) = 0; tsr(236, 1, b, C_GRAY); }
        rect(0, H_HEAD, 240, 1, C_LINE);
    }
    if (v->note && gfx_visible(0, 190, GFX_W, 50)) lines(4, 213, 203, 232, 0, v->note, C_GRAY, 0);
    int x = 4;
    for (int i = v->tab_at < 2 ? 0 : v->tab_at - 2; i < v->ntab; i++) {   /* (from two before the one shown) */
        int w = ws(v->tab[i]);
        if (x + w > 236) break;
        if (i == v->tab_at) rect(x - 2, H_HEAD + 3, w + 4, 18, C_LINE);
        ts(x, H_HEAD + 4, v->tab[i], i == v->tab_at ? WHITE : C_DIM);
        x += w + 6;
    }
    if (v->ld_on) {                                      /* LOAD: where a half's time goes, a bar each (85 %: the guard cuts voices) */
        static const char *const LN[3] = { "MIX FX", "CORE 1", "CORE 2" };
        for (int r = 0; r < 7; r++) {
            int y = H_HEAD + 28 + r * 24 + (r >= 5 ? 12 : 0), pc = v->ld[r];
            if (!gfx_visible(0, y, GFX_W, 20)) continue;
            uint16_t c = r < 4 ? v->col[r] : C_HI;
            ts(4, y, r < 4 ? v->kind[r] : LN[r - 4], r < 4 ? c : C_GRAY);
            if (r == 6 && pc == 255) { tsr(236, y, "OFF", C_DIM); continue; }
            rect(60, y + 4, 116, 9, scale565(c, 1, 5));
            rect(60, y + 4, (pc > 100 ? 100 : pc) * 116 / 100, 9, c);
            if (r >= 5) rect(60 + 99, y + 1, 1, 15, C_GRAY);
            char *p = put_u(b, (uint32_t)pc);
            if (r == 5) { *p++ = '/'; p = put_u(p, v->ld[7]); }
            *p++ = '%'; *p = 0; tsr(236, y, b, C_HI);
        }
        return;
    }
    for (int r = 0; r < 4; r++) {                        /* KNOB r + 1: its row, the value large */
        const ui_knob *k = &v->knob[r];
        int y = H_HEAD + 25 + r * 48;
        if (!k->label || !k->label[0] || !gfx_visible(0, y, GFX_W, 50)) continue;
        int cur = hot(v, r);
        rect(4, y + 2, 4, 42, cur ? WHITE : tcol(v));
        char kk[3] = { 'K', (char)('1' + r), 0 };
        int xv = ts(14, y, kk, tcol(v));
        fs(xv + 6, y, 230 - xv, k->label, cur ? WHITE : C_GRAY, 0);
        fit(&font_l, 14, y + 19, 222, k->value, cur ? WHITE : C_HI, 0);
    }
}

/* ---------------------------------------------------------------- the sequencer's screens: PULSE's grid, NOTES */
#define DIM  gfx_mix(BG, WHITE, 20)
#define LINE gfx_mix(BG, WHITE, 9)
static void page_drums(const ui_view *v)
{
    /* every sound of the kit, its 16 steps: the sound the keys write on in its colour, the others dim */
    if (gfx_visible(0, 0, GFX_W, 46)) {
        gfx_text(&font_l, 4, 7, v->title, tcol(v));
        gfx_text_r(&font_m, 236, 7 + font_l.cap - font_m.cap, v->cell, WHITE);
        gfx_fill(0, 39, 240, 1, LINE);
    }
    for (int r = 0; r < 16; r++) {
        int y = 46 + r * 8;
        if (!gfx_visible(0, y - 3, GFX_W, 11)) continue;
        int sel = r == v->drum_sel;
        if (sel) gfx_fill(0, y - 1, GFX_W, 9, G1);
        for (int i = 0; i < 16; i++) {
            int x = 6 + i * 14 + (i / 4) * 2, on = (v->drum_row[r] >> i) & 1;
            uint16_t f = on ? WHITE : i == v->drum_at && !sel ? LINE : G2;
            if (on && sel) {                                 /* the sound picked: its level a shade, GHOST darkest */
                static const uint8_t SH[4] = { 12, 18, 25, 32 };
                f = gfx_mix(G2, tcol(v), SH[v->drum_lvl >> (2 * i) & 3]);
            }
            gfx_fill(x, y, 12, 7, f);
            if (on && sel) { int rt = (int)(v->drum_rat >> (2 * i)) & 3; for (int j = 0; j < rt; j++) gfx_fill(x + 2 + j * 3, y + 5, 2, 2, BG); }   /* its ratchets: notches */
            if (sel && i == v->drum_cur) gfx_rframe(x - 1, y - 1, 14, 9, 1, 1, WHITE);   /* the step picked */
            if (i == v->drum_at && r == 0) gfx_fill(x, y - 3, 12, 2, WHITE);   /* the playhead, above the grid */
        }
    }
}
static void page_notes(const ui_view *v)
{
    /* the whole screen, as the grid: the page's name in the track's colour, the track's on it, then the roll from under the title to the
     * dials; the black keys' rows a shade darker, each C ruled and named */
    uint16_t c = tcol(v);
    if (gfx_visible(0, 0, GFX_W, 46)) {
        int w = wm(v->kind[v->trk]) + 14;
        fit(&font_l, 4, 7, 224 - w, v->title, c, 0);
        gfx_rfill(236 - w, 5, w, 28, 6, c); gfx_text_c(&font_m, 236 - w / 2, 11, v->kind[v->trk], BG);
        gfx_fill(0, 39, 240, 1, LINE);
    }
    const int x0 = 30, w = 206, y0 = 45, h = FOOT_Y - 4 - y0;
    if (!gfx_visible(0, y0 - 2, GFX_W, h + 4)) return;
    int lo = v->nr_lo, hi = v->nr_hi > v->nr_lo ? v->nr_hi : v->nr_lo + 1, rows = hi - lo + 1, rh = h / rows;
    if (rh < 3) rh = 3;
    int top = y0 + (h - rh * rows) / 2;
    /* the lines by the track's DIV: a beat (16T: every 6 steps, 8T: 3), the bars darker; many steps: a bar */
    int cols = v->nr_cols ? v->nr_cols : 16, bar = v->nr_bar ? v->nr_bar : 16, rule = bar % 4 ? bar / 2 : bar / 4;
    if (rule < 1) rule = 1;
    if (cols > 32 || cols / rule > 16) rule = bar;
    for (int n = lo; n <= hi; n++) {
        int y = top + (hi - n) * rh, k = n % 12;
        int black = k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
        gfx_fill(x0, y, w, rh, black ? BG : G1);
        if (k == 0) gfx_fill(x0, y + rh - 1, w, 1, LINE);
    }
    if (v->nr_cur < cols) { int cx = x0 + v->nr_cur * w / cols, cw = x0 + (v->nr_cur + 1) * w / cols - cx;
        gfx_fill(cx, top, cw < 2 ? 2 : cw, rh * rows, gfx_mix(G2, WHITE, 5)); }
    for (int b = 0; b <= cols; b += rule) gfx_fill(x0 + b * w / cols, top, 1, rh * rows, b % bar ? LINE : DIM);
    /* the names: each C, else the lowest; the edited note's row in white */
    int named = 0, sel_p = -1;
    for (int i = 0; i < v->nr_n && i < UI_NOTES_MAX; i++) if (v->nr[i].flags & NR_SEL) sel_p = v->nr[i].pitch;
    int ys[16], ny = 0;                                   /* (the edited note's name first; no name over another) */
    for (int pass = 0; pass < 2; pass++) for (int n = lo; n <= hi; n++) {
        if (pass == 0 ? n != sel_p : (n == sel_p || (n % 12 && !(n == lo && !named && hi - lo < 12)))) continue;
        if (n % 12 == 0) named = 1;
        char b[8], *p = b; { const char *q = harm_note_name[n % 12]; while (*q) *p++ = *q++; }   /* (the octave below C0: -1) */
        if (n < 12) { *p++ = '-'; *p++ = '1'; } else p = put_u(p, (uint32_t)(n / 12 - 1));
        *p = 0;
        int y = top + (hi - n) * rh + rh / 2 - font_s.cap / 2;
        if (y < y0) y = y0;
        if (y > top + rows * rh - font_s.cap) y = top + rows * rh - font_s.cap;
        int clash = 0; for (int i = 0; i < ny; i++) if (y - ys[i] < font_s.cap + 2 && ys[i] - y < font_s.cap + 2) clash = 1;
        if (clash || ny >= 16) continue;
        ys[ny++] = y;
        fit(&font_s, 0, y, 28, b, n == sel_p ? WHITE : DIM, 2);
    }
    for (int i = 0; i < v->nr_n && i < UI_NOTES_MAX; i++) {
        const ui_note *n = &v->nr[i];
        if (n->pitch < lo || n->pitch > hi) continue;
        int x = x0 + n->x * w / 64, nw = n->len * w / 64, y = top + (hi - n->pitch) * rh;
        if (nw < 4) nw = 4;
        if (x + nw > x0 + w) nw = x0 + w - x;
        int bh = rh > 3 ? rh - 1 : rh, by = y;
        int ch = n->flags / NR_PROB;
        if (ch) {                                         /* now and then: its frame, filled from the bottom by its chance */
            uint16_t k = (n->flags & (NR_GHOST | NR_SOFT)) ? gfx_mix(BG, c, 18) : c; int in = bh - 2, fh = ch == 7 ? 0 : (in * ch + 3) / 7;
            gfx_fill(x, by, nw, bh, BG); gfx_rframe(x, by, nw, bh, 2, 1, k); if (fh < 1 && ch < 7) fh = 1;
            if (fh) gfx_fill(x + 1, by + bh - 1 - fh, nw - 2, fh, k);
        } else if (n->flags & NR_GHOST) gfx_rframe(x, by, nw, bh, 2, 1, c);
        else gfx_rfill(x, by, nw, bh, 2, (n->flags & NR_SOFT) ? gfx_mix(BG, c, 18) : c);
        if (n->flags & NR_ACC) gfx_fill(x + 1, by, nw - 2, bh > 5 ? 3 : 1, WHITE);
        if (n->flags & NR_SLIDE) gfx_fill(x + nw, by + bh / 2, 8, 2, WHITE);
        if (n->flags & NR_SEL) gfx_rframe(x - 2, by - 2, nw + 4, bh + 4, 3, 2, WHITE);
    }
    if (v->nr_play < 64) gfx_fill(x0 + v->nr_play * w / 64, top, 2, rh * rows, WHITE);
}

/* ---------------------------------------------------------------- the big SAVED (a save you can see) */
static void saved_banner(const ui_view *v)
{
    if (!v->saved || !gfx_visible(4, 2, 232, 50)) return;
    rect(4, 2, 232, 50, v->saved == 1 ? C_HI : TE_RED);   /* the screen's track, in pastel, never white */
    if (v->saved == 1) {
        static const int16_t CHECK[14] = { 28, 28, 0, 196, 160, 356, 448, 4, 448, 92, 160, 444, 0, 284 };
        gfx_shape(CHECK, 6, 30, 12, BG);
        tl(136 - wl("SAVED") / 2, 11, "SAVED", BG);
    } else tl(120 - wl("SAVE FAILED") / 2, 11, "SAVE FAILED", WHITE);
}

void ui_draw(const ui_view *v)
{
    if (v->page == UI_SPLASH) { vis_splash_draw(); return; }
    SAY = v->saving ? "SAVING" : v->toast ? v->toast : v->info; BAD = !v->saving && v->toast && v->toast_kind;
    if (SAY && !SAY[0]) SAY = 0;
    ui_tint(tcol(v));
    gfx_fill(0, 0, GFX_W, GFX_H, BG);
    switch (v->page) {
    case UI_TRACKS: if (v->mx_row) page_mix(v); else page_home(v); break;
    case UI_LAYER: layer_title(v); if (v->list) list_rows(v); else tiles(v); dials(v, 184, 0); break;
    case UI_KEYS: {                                      /* FX > PUNCH, GLO > MUTE: the tabs right of the knobs */
        layer_title(v); key_tiles(v); dials(v, 184, 0);
        int k = 4; while (k > 0 && !(v->knob[k - 1].label && v->knob[k - 1].label[0])) k--;
        if (k < 3 && v->ntab > 1) draw_tabs(v, 4 + 60 * k, 218);
        break; }
    case UI_DRUMS: page_drums(v); dials(v, FOOT_Y, 0); if (SAY) said(); break;
    case UI_NOTES: page_notes(v); dials(v, FOOT_Y, 0); if (SAY) said(); break;
    case UI_REC: page_rec(v); break;
    case UI_SONG: page_song(v); break;
    case UI_LAUNCH: page_launch(v); break;
    case UI_MENU: page_menu(v); if (SAY && ws(SAY) * 7 / 8 > 232) said(); break;
    case UI_NUMS: page_nums(v); break;
    default: page_frame(v); if (SAY && ws(SAY) * 7 / 8 > 232) said(); break;
    }
    saved_banner(v);
}
