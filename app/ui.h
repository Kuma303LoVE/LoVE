/* SPDX-License-Identifier: GPL-3.0-only
 * LoVE's screens (ui.c): what each shows. The firmware fills a ui_view, zeroed at each pass (fw/main.c fill_view); ui_draw draws it into the
 * current tile (gfx.h). The PC draws the same screens (tests/ui_shots.c, host/twin.c). Nothing here that no screen shows: any byte that
 * changes has the page gone through again.
 * White is what you touch, red is recording, rose a lock or what waits for the bar. */
#pragma once
#include <stdint.h>
#include "harmony.h"                              /* omni_path (GLISS) */

#define UI_NTRK 4
enum {
    UI_TRACKS,                 /* HOME: the 4 tracks; mx_row: GLO > MIX, their strips */
    UI_LAYER,                  /* a layer held (or a page of tiles): a title and 16 tiles as the 16 white keys, or a list (SOUNDS) */
    UI_KEYS,                   /* the 27 keys: PUNCH (FX), MUTE (GLO), KEY (SEL) */
    UI_GENERIC,                /* a page of four knobs: with a picture (shape_kind, om, chop_n, wave), else the amounts as faders */
    UI_ENV, UI_LFO, UI_FX, UI_ARP, UI_SLICER,   /* the same, each its own picture: the envelope, the LFO, the sends as bars, the arpeggio's notes, TRANCE's gates */
    UI_DRUMS,                  /* SEQ on PULSE: 16 sounds x 16 steps */
    UI_NOTES,                  /* SEQ on a synth track: the clip as a piano roll, a step edited */
    UI_SONG,                   /* SAVE > SONG: its entries, each its clip and its bars */
    UI_LAUNCH,                 /* SAVE > CLIPS: the clips as the editor's session grid, a column a track, a row a scene */
    UI_REC,                    /* REC armed, its count-in, a free take */
    UI_MENU,                   /* HOME held: the sections (tab, tab_at), knob i: its row i */
    UI_NUMS,                   /* (for one beta) MENU > SYSTEM, CPU TEST: the numbers, four columns (nums, nums_bad) */
    UI_SPLASH                  /* the start: the logo drawn in (vis.h) */
};
/* a step (HOME, the foot of a sound's page) */
enum { UC_NOTE = 1, UC_OUT = 2, UC_PLAY = 4 };
/* a tile */
enum { T_EMPTY, T_ON, T_DIM, T_FRAME, T_WHITE, T_RED, T_NONE };
enum { TF_PLAY = 1, TF_DOT = 2, TF_FILL = 4, TF_NOFILL = 8, TF_BAR = 16, TF_BLINK = 32, TF_EDIT = 64 };   /* EDIT (SOUNDS): changed since it was chosen */

typedef struct { const char *label; char value[10]; int8_t bar; uint8_t hot, btn, own; uint16_t col; } ui_knob;   /* bar 0..100, -1 none; btn: a button, not a knob (the sheets' OCT+ OCT-); own: the sound's own place on it + 1 (0: none); col: its own colour (another track's, or dim), 0 the chosen track's */
typedef struct { char text[11]; uint8_t style, flags; uint16_t col; uint8_t trks; } ui_tile;   /* trks (CLIPS, a scene): bit t the track has notes there, bit 4+t it plays it */
/* a note of the NOTES page: where (quarter steps in the 16 shown), how long, its pitch, NR_* */
typedef struct { uint8_t x, len, pitch, flags; } ui_note;
enum { NR_SEL = 1, NR_ACC = 2, NR_SLIDE = 4, NR_SOFT = 8, NR_GHOST = 16, NR_PROB = 32 };   /* NR_PROB x 1..6: plays now and then, filled that many sevenths; x 7: in or out of a fill, hollow; 0 always */
#define UI_NOTES_MAX 64
/* a row of SONG: the entry's number, its clip (the track's), its bars, SR_* */
typedef struct { uint8_t num, pat, flags; uint16_t bars; } ui_songrow;
enum { SR_SEL = 1, SR_MIX = 2, SR_EMPTY = 4, SR_PLAY = 8, SR_MUTE = 16 };
typedef struct {
    uint8_t page, trk, blink;
    /* the heads: the tempo, the bar and the beat; song: PLAY plays the song; octave: 0 not shown; batt: 0..100 % (255: not read yet), batt_usb: a
     * computer or a charger; the scene playing, the one waiting for the bar (255 none); gr10: what GLUE and the limiter take off, tenths of a dB */
    uint16_t bpm, bar; uint8_t beat, playing, recording, armed, song; int8_t octave;
    uint8_t batt, batt_usb, pat_badge, pat_next; uint16_t gr10;
    /* each track: its colour, its sound's name, its own, its steps */
    uint16_t col[UI_NTRK];
    const char *sound[UI_NTRK], *kind[UI_NTRK];
    uint8_t mute[UI_NTRK], solo[UI_NTRK], rec[UI_NTRK], level[UI_NTRK];
    uint8_t cells[UI_NTRK][16];
    /* MIX (GLO): each track's pan (-50..50), filter (-100 LP .. 100 HP), CHO DLY REV (0..100), its meter (0..100); mx_row: 0 HOME, else the row
     * the knobs turn + 1 (LEVEL PAN FILTER CHO DLY REV) */
    int8_t mx_pan[UI_NTRK], mx_flt[UI_NTRK]; uint8_t mx_snd[UI_NTRK][3], mx_vu[UI_NTRK], mx_row;
    /* a title (the layers, the grid, NOTES), a line beside it, a readout over that line (PUNCH: its FADE), LOCK (the layer kept open); the tiles,
     * the black keys' (UI_KEYS, low to high); list: SOUNDS, its rows numbered from list_base + 1 */
    char title[16], sub[40], head_r[12]; uint16_t title_col; uint8_t locked, list; uint16_t list_base;
    ui_tile tile[16], btile[11];
    /* the four knobs; hot_k: the one just turned (255 none), its value white */
    ui_knob knob[4]; uint8_t hot_k;
    /* the button's families of pages as tabs, how many pages each has, the family open, the page of it shown (ntab 0: none); cell: PULSE's sound the page is on, its name (0: the page is the track's) */
    const char *tab[10]; uint8_t tab_n[10], ntab, tab_at, tab_in; const char *cell;
    /* what is said over the page: toast, what matters (toast_kind: an error); info, what just changed; saving; saved: 1 SAVED, 2 SAVE FAILED, large;
     * note: a line that stays at the menu's foot */
    const char *toast, *info, *note; uint8_t toast_kind, saving, saved;
    /* the pictures. shape_kind: 1 a filter (a cutoff, b resonance, c its TYPE 0..6), 2 an envelope (a attack, b decay, c its CURVE), 0..100; 3 two curves (ev) */
    uint8_t shape_kind, shape_a, shape_b, shape_c;
    uint8_t prm[48];                               /* the sound's own values (engine.h SP_*), 0..100 over each range */
    union { ui_note nr[UI_NOTES_MAX]; uint8_t ev[2][112]; };   /* (ev: LoVE, UI_ENV: HALO's envelope as it is heard, 0..184 half px high; the sound's own) */
    uint8_t ev_on, ev_part[3];                     /* UI_ENV: ev holds a curve (2: and it left the sound's own); the columns where D, S, R begin */
    uint8_t dim;                                   /* what the picture shows is off (ARP OFF, GLISS OFF): dim */
    uint8_t arp_n, arp_seq[16]; uint16_t arp_soft, arp_tie;   /* UI_ARP: the notes it would play, 0..100 high (255: a rest); those not stressed (HARP's ACCENT); those that slide into the next (RIFF) */
    uint16_t slc_pat; uint8_t slc_mode, slc_depth, slc_at;   /* UI_SLICER: the pattern (bit i), OFF GATE STUT, 0..100, the step playing */
    const uint8_t *wave; uint8_t wv_ls, wv_le, wv_hit, wcut_n, wcut[17];   /* the sample drawn: 112 peaks 0..180, in half px, its loop (255 none), a break's cuts (columns), the slice played */
    uint8_t chop_n, chop_s; uint16_t chop_lit; const uint8_t *kit_sheet, *kit_vol;   /* the 16 white keys as cells (DUST's KIT; SEL: the chords they play): how many, the sound of the first, those lit; their names, 6 letters at most, every 10 bytes (0: numbers), their volumes */
    uint8_t om, om_on, om_pt; char om_name[12];    /* the keys drawn: 1 SEL's scale, 2 SPLIT, 3 OMNI, 4 its GLISS, 5 its STRUM; the low part sounds; SPLIT: the right hand's first key, the chord */
    uint32_t om_lit;                               /* the keys that sound, or the scale's (OMNI: the 16 white keys, then those to land on) */
    uint8_t om_ch[10], om_cur, om_next, om_key, om_min;   /* OMNI: its chords as heard (root + 12 * type), the one the white keys play and AUTO's next (255 none); the key they are spelled in, minor */
    omni_path om_path[4]; uint8_t om_span;         /* GLISS, each note's way (harmony.h), all of them in om_span half legs */
    uint8_t st_n, st_x[8], st_v[8], st_rhy, st_pl[16];   /* STRUM: its strings, when each is struck (0..200), how hard (0..100); a rhythm: its places, 0 a rest, 1 soft, 2 struck, + 4 from the top down, 8 none */
    /* PULSE's grid: each sound's steps (bit i), the sound, the playhead, the step picked (-1 none), its sound's levels and ratchets (2 bits a step) */
    uint16_t drum_row[16]; uint8_t drum_sel; int8_t drum_at, drum_cur; uint32_t drum_lvl, drum_rat;
    const char *pad_names[16];                     /* PULSE: each cell's name, as it plays now (KICK, SNARE, U5) */
    uint8_t nr_n, nr_lo, nr_hi, nr_cur, nr_play, nr_cols, nr_bar;   /* UI_NOTES: the notes (nr: x, len in 64ths of the steps shown), the pitches shown, the
                                                      step edited (0 .. nr_cols - 1), the playhead (64ths; 255 none), the steps shown (0: 16), the steps in
                                                      a bar (the track's DIV; 0: 16) */
    ui_songrow sg[5]; uint8_t sg_n;                /* UI_SONG: the rows shown */
    /* CLIPS: each clip's name, [track][scene][6] (0 ends it), each scene's name (6 characters) and colour (0 none, 1..8); each track's clip waiting
     * for the bar (255 none), its loop 0..100 played; the first scene on the keys; the clip held to copy (row * 5 + track + 1, 0 the scene; 255 none) */
    const uint8_t *ln_cln, (*ln_scn)[7]; uint8_t ln_next[4], ln_prog[4], ln_top, ln_copy;
    uint8_t rec_kind;                              /* UI_REC: 0 armed, free take; 1 armed, a note starts; 2 armed, PLAY counts in; 3 counting in (count_n 4..1); 4 a free take (take_*) */
    uint8_t count_n, take_secs, take_bars; uint16_t take_bpm;
    uint8_t ld_on, ld[8];                          /* MENU > LOAD: % of a half, the 4 tracks' voices, the rest, core 1 (mean), core 2 (255 off), core 1's worst */
    const uint16_t *nums; const uint32_t *nums_bad;   /* (for one beta) UI_NUMS: 56 numbers x 100 (0xFFFF STOP, 0xFFFE none), those wrong (bit = number) */
} ui_view;

void ui_draw(const ui_view *v);
extern int ui_cuts; extern char ui_cut_last[24];   /* texts cut at their end since start (too wide even condensed), the last */
