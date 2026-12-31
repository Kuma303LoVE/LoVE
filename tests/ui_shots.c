/* SPDX-License-Identifier: GPL-3.0-only
 * LoVE's screens drawn on the PC (ui.c, gfx.c), as the firmware draws them: a tile at a time. Checks, on every kind of page and of picture, that
 * the tiles put together give exactly the screen drawn whole, and that what changes on a screen is signed otherwise (gfx_sign: the firmware
 * draws those cells alone); writes each screen (build/shots/NAME.ppm). What the pages really show: the twin's (host/twin.c). */
#include "../app/ui.h"
#include "../app/gfx.h"
#include "../app/charte.h"
#include "../app/vis.h"
#include "../engine/engine.h"
#include <stdio.h>
#include <string.h>

#define TW 120
#define TH 16
static uint16_t whole[GFX_W * GFX_H], tiled[GFX_W * GFX_H], tbuf[TW * TH];
static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("  FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

/* a screen, then one thing of it changed, 60 times: each cell that looks otherwise is signed otherwise */
static unsigned long seed = 1; static unsigned rnd(unsigned n) { seed = seed * 1103515245u + 12345u; return (unsigned)(seed >> 16 & 0x7FFF) % n; }
static long redrawn, needed;                       /* (cells signed otherwise; those that do look otherwise) */
static void change(ui_view *u)
{
    int k = (int)rnd(4), i = (int)rnd(16), t = (int)rnd(UI_NTRK); ui_knob *n = &u->knob[k]; ui_tile *l = rnd(3) ? &u->tile[i] : &u->btile[i % 11];
    static const char *const SAY[4] = { 0, "QUANT 1/16 · Q", "SAVED", "A LONG LINE SAID OVER THE PAGE" };
#define FLIP(x, n) (x) ^= (1u << rnd(n))
#define PICK(x, n) (x) = (uint8_t)rnd(n)
    switch (rnd(38)) {
    case 0: if (n->value[0]) snprintf(n->value, sizeof n->value, "%u", rnd(200)); break;
    case 1: n->bar = (int8_t)(n->bar > 50 ? n->bar - 1 : n->bar + 1); break;
    case 2: n->hot ^= 1; break;
    case 3: PICK(u->hot_k, 5); break;
    case 4: PICK(l->style, 7); break;
    case 5: FLIP(l->flags, 7); break;
    case 6: FLIP(l->trks, 8); break;
    case 7: if (l->text[0]) l->text[rnd((unsigned)strlen(l->text))] = (char)('A' + rnd(26)); break;
    case 8: FLIP(u->cells[t][i], 3); break;
    case 9: u->blink ^= 1; break;
    case 10: u->beat = (uint8_t)(1 + rnd(4)); break;
    case 11: u->bpm++; break;
    case 12: u->trk = (uint8_t)t; break;
    case 13: PICK(u->shape_a, 101); PICK(u->shape_b, 101); break;
    case 14: for (int j = 0; j < 48; j++) PICK(u->prm[j], 101); break;
    case 15: u->ev[rnd(2)][rnd(112)] ^= 1; break;
    case 16: PICK(u->level[t], 101); break;
    case 17: FLIP(u->drum_row[i], 16); break;
    case 18: u->playing ^= 1; break;
    case 19: u->info = SAY[rnd(4)]; break;
    case 20: u->toast = SAY[rnd(4)]; break;
    case 21: PICK(u->batt, 101); break;
    case 22: u->mute[t] ^= 1; break;
    case 23: u->solo[t] ^= 1; break;
    case 24: PICK(u->mx_vu[t], 101); break;
    case 25: u->mx_pan[t] = (int8_t)((int)rnd(101) - 50); u->mx_flt[t] = (int8_t)((int)rnd(201) - 100); PICK(u->mx_snd[t][rnd(3)], 101); break;
    case 26: if (u->ntab) PICK(u->tab_at, u->ntab); break;
    case 27: u->recording ^= 1; break;
    case 28: u->pat_next = rnd(2) ? 255 : (uint8_t)i; break;
    case 29: u->gr10 = (uint16_t)rnd(130); break;
    case 30: u->dim ^= 1; break;
    case 31: FLIP(u->om_lit, 32); PICK(u->om_cur, 10); u->om_on ^= 1; break;
    case 32: FLIP(u->chop_lit, 16); break;
    case 33: FLIP(u->arp_soft, 16); FLIP(u->arp_tie, 16); PICK(u->arp_seq[i], 101); break;
    case 34: PICK(u->drum_cur, 16); PICK(u->nr_cur, 16); PICK(u->nr_play, 64); PICK(u->slc_at, 16); break;
    case 35: PICK(u->ln_prog[t], 101); u->ln_next[t] = rnd(2) ? 255 : (uint8_t)i; break;
    case 36: PICK(u->ld[rnd(8)], 121); break;
    default: PICK(u->wv_hit, 5); break;
    }
}
static void changes(const ui_view *v, const char *name)
{
    static uint16_t was[GFX_W * GFX_H], now[GFX_W * GFX_H]; static uint32_t s[2][GFX_NC]; ui_view u = *v; int bad = -1, cut = -1;
    for (int r = 0; r <= 60; r++) {
        if (r) change(&u);
        gfx_sign(s[1]); ui_draw(&u); gfx_target(now, 0, 0, GFX_W, GFX_H); ui_draw(&u);
        for (int c = 0; c < GFX_NC; c++) {               /* (and each cell drawn alone is that part of the whole) */
            int x = c % GFX_NX * GFX_CW, y = c / GFX_NX * GFX_CH, d = 0; gfx_target(tbuf, x, y, GFX_CW, GFX_CH); ui_draw(&u);
            for (int j = 0; j < GFX_CH; j++) d |= memcmp(&now[(y + j) * GFX_W + x], &tbuf[j * GFX_CW], GFX_CW * 2);
            if (d && cut < 0) cut = c;
        }
        for (int c = 0; r && c < GFX_NC; c++) {
            int x = c % GFX_NX * GFX_CW, d = 0; for (int y = c / GFX_NX * GFX_CH, e = y + GFX_CH; y < e; y++) d |= memcmp(&now[y * GFX_W + x], &was[y * GFX_W + x], GFX_CW * 2);
            redrawn += s[0][c] != s[1][c]; needed += d != 0; if (d && s[0][c] == s[1][c]) bad = c;
        }
        memcpy(was, now, sizeof was); memcpy(s[0], s[1], sizeof s[0]);
    }
    CHECK(bad < 0, "%s: something changed at %d,%d and was not signed", name, bad % GFX_NX * GFX_CW, bad / GFX_NX * GFX_CH);
    CHECK(cut < 0, "%s: the cell at %d,%d drawn alone is not the whole screen's", name, cut % GFX_NX * GFX_CW, cut / GFX_NX * GFX_CH);
}
/* every value from 0 to 999 in one place: two that look otherwise in a cell are never signed the same there (50 and 47 were, two
 * small numbers in one word cancelling) */
static void values(const gfx_font *f)
{
    enum { N = 1000 }; static uint32_t s[N][GFX_NC]; static uint64_t px[N][GFX_NC]; int bad = 0;
    for (int i = 0; i < N; i++) {
        char b[8]; snprintf(b, sizeof b, "%d", i);
        gfx_sign(s[i]); gfx_text(f, 64, 43, b, 0xFFFF); gfx_target(whole, 0, 0, GFX_W, GFX_H); gfx_fill(0, 0, GFX_W, GFX_H, 0); gfx_text(f, 64, 43, b, 0xFFFF);
        for (int c = 0; c < GFX_NC; c++) { uint64_t h = 1; for (int y = 0; y < GFX_CH; y++) for (int x = 0; x < GFX_CW; x++) h = (h ^ whole[(c / GFX_NX * GFX_CH + y) * GFX_W + c % GFX_NX * GFX_CW + x]) * 0x100000001B3ull; px[i][c] = h; }
    }
    for (int i = 0; i < N; i++) for (int j = 0; j < i; j++) for (int c = 4 * GFX_NX; c < 9 * GFX_NX; c++) if (s[i][c] == s[j][c] && px[i][c] != px[j][c] && !bad++) printf("  %d and %d signed the same\n", j, i);
    CHECK(!bad, "%d pairs of values signed the same", bad);
}
static void still(const ui_view *v, const char *name)
{
    gfx_target(whole, 0, 0, GFX_W, GFX_H); ui_draw(v);
    for (int k = 0; k < 2; k++) {                       /* (the largest tiles the firmware draws, then a cell at a time) */
        int w = k ? GFX_CW : TW, h = k ? GFX_CH : TH, bad = -1;
        for (int ty = 0; ty < GFX_H; ty += h) for (int tx = 0; tx < GFX_W; tx += w) {
            gfx_target(tbuf, tx, ty, w, h); ui_draw(v);
            for (int y = 0; y < h; y++) memcpy(&tiled[(ty + y) * GFX_W + tx], &tbuf[y * w], (size_t)w * 2);
        }
        for (int i = 0; i < GFX_W * GFX_H; i++) if (whole[i] != tiled[i]) { bad = i; break; }
        CHECK(bad < 0, "%s: the tiles %d x %d differ from the whole screen at %d,%d", name, w, h, bad % GFX_W, bad / GFX_W);
    }
    char fn[64]; snprintf(fn, sizeof fn, "build/shots/%s.ppm", name);
    FILE *f = fopen(fn, "wb"); fprintf(f, "P6 %d %d 255\n", GFX_W, GFX_H);
    for (int i = 0; i < GFX_W * GFX_H; i++) {
        uint16_t c = whole[i];
        unsigned char rgb[3] = { (unsigned char)((c >> 11) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
static void shoot(const ui_view *v, const char *name) { changes(v, name); still(v, name); }
static void knob(ui_view *v, int i, const char *l, const char *val, int bar)
{
    v->knob[i].label = l; snprintf(v->knob[i].value, sizeof v->knob[i].value, "%s", val); v->knob[i].bar = (int8_t)bar;
}
/* the four knobs: "LABEL value bar" each (_: a space), 0 none */
static void knobs(ui_view *v, const char *const k[4])
{
    static char L[64][12]; static int at;
    for (int i = 0; i < 4; i++) {
        memset(&v->knob[i], 0, sizeof v->knob[i]); if (!k[i]) continue;
        char *l = L[at++ & 63], val[12] = ""; int bar = -1; sscanf(k[i], "%11s %11s %d", l, val, &bar);
        for (char *p = l; *p; p++) if (*p == '_') *p = ' ';
        for (char *p = val; *p; p++) if (*p == '_') *p = ' ';
        knob(v, i, l, val, bar);
    }
}
#define KNOBS(...) knobs(&v, (const char *const[4]){ __VA_ARGS__ })
/* the foot's families: "SENDS.4" = one of four pages; the one shown: at + 10 x its page */
static void tabs(ui_view *v, int at, const char *const *t, int n)
{
    static char nm[10][16]; v->ntab = (uint8_t)n; v->tab_at = (uint8_t)(at % 10); v->tab_in = (uint8_t)(at / 10);
    for (int i = 0; i < n; i++) { char *d; snprintf(nm[i], sizeof nm[i], "%s", t[i]); v->tab[i] = nm[i]; v->tab_n[i] = 1; if ((d = strchr(nm[i], '.'))) { *d = 0; v->tab_n[i] = (uint8_t)atoi(d + 1); } }
}
#define TABS(at, ...) do { static const char *const T_[] = { __VA_ARGS__ }; tabs(&v, at, T_, (int)(sizeof T_ / sizeof *T_)); } while (0)
static void title(ui_view *v, const char *t, const char *sub) { snprintf(v->title, sizeof v->title, "%s", t); snprintf(v->sub, sizeof v->sub, "%s", sub); }
static void tile(ui_tile *t, const char *text, int style, int flags) { snprintf(t->text, sizeof t->text, "%s", text); t->style = (uint8_t)style; t->flags = (uint8_t)flags; t->col = 0; }
static const uint16_t COL[UI_NTRK] = LV_TRACKS;
static ui_view base(void)                          /* what every page has: the four tracks, the head */
{
    static const char *const K[UI_NTRK] = { "DUST", "HALO", "ACID", "PULSE" }, *const S[UI_NTRK] = { "AMEN 170", "SOFT PAD", "ACID 303", "808" };
    static const char *const P[UI_NTRK] = { "x.xx.x.xx.x.x.x.", "x...............", "..x...x...x.x...", "x...x...x...x..." };
    ui_view v; memset(&v, 0, sizeof v);
    v.bpm = 124; v.bar = 2; v.beat = 4; v.playing = v.blink = 1; v.batt = 72; v.pat_next = v.hot_k = v.ln_copy = 255; v.drum_cur = v.drum_at = -1; v.wv_ls = 255;
    for (int t = 0; t < UI_NTRK; t++) {
        v.col[t] = COL[t]; v.kind[t] = K[t]; v.sound[t] = S[t]; v.level[t] = (uint8_t)(81 - t * 6); v.ln_next[t] = 255;
        for (int i = 0; i < 16; i++) v.cells[t][i] = (uint8_t)((P[t][i] == 'x' ? UC_NOTE : 0) | (i == 6 ? UC_PLAY : 0));
    }
    return v;
}
static const char *const DRUM[16] = { "KICK", "KICK2", "SNARE", "CLAP", "HAT", "OPEN", "PEDAL", "RIM", "SNR 2", "TOM L", "TOM H", "CRASH", "RIDE", "SHAKE", "CONGA", "BELL" };
/* HOME, GLO > MIX, REC */
static void live_shots(void)
{
    ui_view v = base(); v.page = UI_TRACKS; v.trk = 1; v.gr10 = 34; v.mute[3] = 1; v.cells[2][15] = UC_OUT; KNOBS("LEVEL 75 75", "PAN -12 38", "LO_CUT 120Hz 30", "HI_CUT OFF 100");
    shoot(&v, "home"); v.batt = 22; shoot(&v, "home-batt-22"); v.batt = 5; shoot(&v, "home-batt-5"); v.batt = 40; v.batt_usb = 1; v.playing = 0; v.solo[1] = 1; shoot(&v, "home-usb");
    v.playing = v.recording = v.rec[1] = 1; shoot(&v, "home-rec"); v.recording = 0; v.pat_next = 2; v.pat_badge = 0; shoot(&v, "home-next");
    static const char *const V[6][4] = { { "A 81 81", "B 75 75", "C 69 69", "D 63 63" }, { "A 0 50", "B -12 38", "C +20 70", "D 0 50" }, { "A OFF 50", "B LP_42 29", "C HP_30 65", "D OFF 50" }, { "A 0 0", "B 40 40", "C 10 10", "D 0 0" }, { "A 12 12", "B 30 30", "C 0 0", "D 5 5" }, { "A 0 0", "B 25 25", "C 0 0", "D 60 60" } };
    v = base(); v.page = UI_TRACKS; v.solo[2] = v.mute[0] = 1;
    for (int t = 0; t < UI_NTRK; t++) { v.mx_pan[t] = (int8_t)(t * 20 - 30); v.mx_flt[t] = (int8_t)(60 - t * 45); v.mx_vu[t] = (uint8_t)(30 + t * 23); for (int k = 0; k < 3; k++) v.mx_snd[t][k] = (uint8_t)(t * 25 + k * 8); }
    for (int r = 0; r < 6; r++) { char n[16]; v.mx_row = (uint8_t)(r + 1); knobs(&v, V[r]); v.trk = (uint8_t)(r % 4); snprintf(n, sizeof n, "mix-%d", r + 1); shoot(&v, n); }
    v = base(); v.page = UI_REC; v.trk = 2; v.armed = 1; KNOBS("MODE TEMPO 100", "BARS 2 25", "START CLICK 100", "QUANT 1/16 60");
    for (int r = 0; r < 4; r++) { char n[16]; v.rec_kind = (uint8_t)r; v.count_n = 3; v.playing = r == 3; snprintf(n, sizeof n, "rec-%d", r); shoot(&v, n); }
    v.rec_kind = 4; v.take_secs = 3; shoot(&v, "rec-take"); v.take_bars = 2; v.take_bpm = 96; shoot(&v, "rec-take-2");
}
/* a sound's pages: a picture of each kind */
static void page_shots(void)
{
    ui_view v = base(); v.trk = 1; v.octave = -1;
    v.page = UI_GENERIC; TABS(0, "PAD", "VOICE.2"); KNOBS("SOUND B12 40", "BRIGHT +10 60", "GRIT 0 0", "WIDTH 45 45"); v.knob[1].own = 51; v.hot_k = 1; shoot(&v, "faders"); v.hot_k = 255;
    v.trk = 2; TABS(0, "303.2", "WAVE.2", "TRIM"); KNOBS("CUT 1.2k 62", "RES 80 80", "ENV 45 45", "ACCENT 60 60"); v.shape_kind = 1; v.shape_a = 62; v.shape_b = 80;
    for (int t = 0; t < 7; t++) { char n[16]; v.shape_c = (uint8_t)t; snprintf(n, sizeof n, "filter-%d", t); shoot(&v, n); }
    v.trk = 3; v.cell = "SNARE"; TABS(0, "AMP"); KNOBS("ATTACK 5 4", "DECAY 60 47", "CURVE 0 50", "BEND 0 50"); v.shape_kind = 2; v.shape_a = 20; v.shape_b = 47;
    for (int c = 0; c < 3; c++) { char n[16]; v.shape_c = (uint8_t)(c * 50); snprintf(n, sizeof n, "amp-%d", c); shoot(&v, n); }
    v.shape_a = 255; shoot(&v, "amp-none"); v.cell = 0; v.shape_kind = 0;
    v = base(); v.page = UI_GENERIC; v.trk = 1; TABS(2, "PUNCH", "SENDS.4", "DIST", "INSERT.2", "TRANCE"); KNOBS("TYPE TUBE 33", "DIST 40 40", "TONE 0 50", "MIX 100 100"); v.shape_kind = 3;
    for (int i = 0; i < 112; i++) { v.ev[0][i] = (uint8_t)(92 + (i % 56 < 28 ? 80 : -80)); v.ev[1][i] = (uint8_t)(92 + (i % 56 < 28 ? i % 28 : 28 - i % 28) * 3); }
    shoot(&v, "curves");
    v = base(); v.page = UI_ENV; TABS(0, "ENV", "DEST"); KNOBS("ATK 5ms 20", "DEC 300ms 40", "SUS 60 60", "REL 200ms 35"); v.prm[SP_ATK] = 20; v.prm[SP_DEC] = 40; v.prm[SP_SUS] = 60; v.prm[SP_REL] = 35; shoot(&v, "env"); v.hot_k = 1; shoot(&v, "env-turned");
    v.trk = 1; v.ev_part[0] = 12; v.ev_part[1] = 40; v.ev_part[2] = 80; for (int i = 0; i < 112; i++) { v.ev[0][i] = (uint8_t)(i < 12 ? i * 15 : i < 80 ? 180 - (i - 12) : 112 - (i - 80) * 3); v.ev[1][i] = (uint8_t)(180 - i); }
    v.ev_on = 1; shoot(&v, "adsr"); v.ev_on = 2; shoot(&v, "adsr-own");
    v = base(); v.page = UI_LFO; v.trk = 1; TABS(0, "LFO", "SYNC", "DEST"); KNOBS("RATE 3.7Hz 72", "WAVE SIN 0", "PHASE 0 0", "FADE 0 0"); for (int w = 0; w < 5; w++) { char n[16]; v.prm[SP_LWAVE] = (uint8_t)(w * 25); snprintf(n, sizeof n, "lfo-%d", w); shoot(&v, n); }
    v.page = UI_FX; TABS(1, "PUNCH", "SENDS.4", "DIST", "INSERT.2", "TRANCE"); KNOBS("DIST 10 10", "CHORUS 40 40", "DELAY 30 30", "REVERB 25 25"); shoot(&v, "sends");
    v.page = UI_ARP; TABS(0, "ARP", "SWING"); KNOBS("MODE UPDN 21", "RATE 1/16 50", "OCT 1 0", "GATE 50 50"); v.arp_n = 16; for (int i = 0; i < 16; i++) v.arp_seq[i] = (uint8_t)(i % 5 == 4 ? 255 : i % 4 * 33); shoot(&v, "arp"); v.arp_soft = 0x5A5A; shoot(&v, "arp-accent"); v.dim = 1; shoot(&v, "arp-off"); v.dim = 0; v.arp_tie = 0x0A0A; TABS(2, "RIFF", "RIFF 2", "RIFF 3", "RIFF 4"); KNOBS("ACCENT 30 30", "SLIDE 25 25", "OCT 0 0", "VARY 0 0"); shoot(&v, "riff"); v.arp_tie = 0;
    v.page = UI_SLICER; TABS(4, "PUNCH", "SENDS.4", "DIST", "INSERT.2", "TRANCE"); KNOBS("MODE GATE 50", "PAT 3 18", "RATE 1/16 50", "DEPTH 70 70"); v.slc_pat = 0xB6DB; v.slc_depth = 70; v.slc_at = 5; for (int m = 0; m < 3; m++) { char n[16]; v.slc_mode = (uint8_t)m; snprintf(n, sizeof n, "trance-%d", m); shoot(&v, n); }
    /* DUST's sample, its cuts; the KIT's cells, SEL's chords */
    static uint8_t peak[112]; for (int i = 0; i < 112; i++) peak[i] = (uint8_t)(170 - i % 28 * 6);
    static const uint8_t vol[16] = { 100, 80, 60, 100, 40, 100, 100, 20, 100, 100, 70, 100, 100, 100, 100, 90 }; static char sheet[161]; for (int i = 0; i < 16; i++) snprintf(sheet + 10 * i, 11, "%-10s", i == 5 ? "" : DRUM[i]);
    v = base(); v.page = UI_GENERIC; TABS(0, "SAMPLE.2", "VOICE.2"); KNOBS("MODE SAMPLE 0", "SAMPLE AMEN 10", "TUNE 0 50", "LOOP ON 100"); v.wave = peak; v.wv_ls = 30; v.wv_le = 90; shoot(&v, "sample");
    v.wv_ls = 255; v.wcut_n = 8; for (int i = 0; i <= 8; i++) v.wcut[i] = (uint8_t)(i * 14); v.wv_hit = 3; shoot(&v, "slices"); v.wave = 0; v.wcut_n = 0;
    v.chop_n = 16; v.chop_lit = 0x0024; v.kit_sheet = (const uint8_t *)sheet; v.kit_vol = vol; shoot(&v, "kit"); v.chop_s = 3; shoot(&v, "kit-start");
    v.kit_sheet = v.kit_vol = 0; v.chop_s = 0; v.trk = 1; static const char *const CH[16] = { "Gm", "A", "A#", "C", "Dm", "Edim", "F", "Gm", "A", "A#", "C", "Dm", "Edim", "F", "Gm", "A" }; for (int i = 0; i < 16; i++) tile(&v.tile[i], CH[i], 0, 0); shoot(&v, "sel-chords"); v.chop_n = 0;
    /* SEL's scale, SPLIT, OMNI, GLISS */
    TABS(2, "SCALE", "PITCH", "OMNI.3", "GLISS", "STRUM.2"); KNOBS("GROUP DUB 20", "BANK 12 18", "AUTO HOLD 20", "GLISS SLIDE 10");
    v.om = 1; v.om_key = 2; v.om_lit = 0x2AB5AB5; shoot(&v, "scale"); v.om = 2; v.om_pt = 11; v.om_lit = 0x100409; snprintf(v.om_name, sizeof v.om_name, "Bbm7"); shoot(&v, "split"); v.om_on = 1; shoot(&v, "split-on");
    static const uint8_t CHD[10] = { 0, 17, 26, 38, 55, 3, 9, 20, 65, 71 }; memcpy(v.om_ch, CHD, 10); v.om = 3; v.om_cur = 2; v.om_next = 3; shoot(&v, "omni"); v.dim = 1; v.om_on = 0; v.om_next = 255; shoot(&v, "omni-off"); v.dim = 0;
    v.om = 4; TABS(3, "SCALE", "PITCH", "OMNI.3", "GLISS SLOW", "STRUM.2"); KNOBS("MODE LINK 0", "RATE 1/8 40", "NOTCH OFF 0", "SPREAD 0 50");
    for (int k = 0; k < 4; k++) { omni_path *p = &v.om_path[k]; p->was = p->from = (uint8_t)(48 + 4 * k); p->n = 2; p->way[0] = (uint8_t)(55 + k); p->way[1] = (uint8_t)((50 + 5 * k) | (k == 2 ? OG_FULL : 0)); p->lead = (uint8_t)k; }
    v.om_span = 7; shoot(&v, "gliss"); v.dim = 1; shoot(&v, "gliss-off");
}
/* a button held, the sequencer, SAVE, the menu */
static void layer_shots(void)
{
    ui_view v = base(); v.page = UI_LAYER; title(&v, "STEPS", "DUST · 1/4"); KNOBS("NOTE A1 40", "QUANT 50 50", "GATE 100 50", "LEN 16 12");
    for (int i = 0; i < 16; i++) { char n[3] = { (char)(i < 9 ? '1' + i : '1'), (char)(i < 9 ? 0 : '0' + (i + 1) % 10), 0 }; tile(&v.tile[i], i % 3 ? n : "A1", i % 3 ? T_EMPTY : T_ON, i == 6 ? TF_PLAY : i == 3 ? TF_DOT | TF_FILL : i == 9 ? TF_NOFILL : 0); }
    shoot(&v, "steps"); title(&v, "STEP 6", "LOCK CUT 80 · 1 OF 2"); tile(&v.tile[5], "A1", T_WHITE, TF_BAR); v.locked = 1; shoot(&v, "step-held"); v.info = "QUANT 1/16"; shoot(&v, "steps-said"); v.info = 0; v.locked = 0;
    static const char *const SND[16] = { "SOFT PAD", " -RHODES- ", "VOICE    1", "GLASS", "CHOIR 2", "", "DEEP", "WARM STR", "BELLS", "ORGAN", "TINE", "AIRY", "SPACE", "NIGHT", "SLOW", "END" };
    title(&v, "FACTORY", "HALO · 17-32 / 40"); v.trk = 1; v.list = 1; v.list_base = 16; for (int i = 0; i < 16; i++) tile(&v.tile[i], SND[i], i == 9 ? T_WHITE : SND[i][0] ? T_DIM : T_EMPTY, i == 9 ? TF_EDIT : i == 7 ? TF_DOT : 0);
    shoot(&v, "sounds"); for (int i = 5; i < 16; i++) v.tile[i].style = T_NONE;
    shoot(&v, "sounds-few"); v.list = 0;
    static const char *const PW[16] = { "1/4", "1/8", "1/16", "1/32", "STUT", "REV", "STOP", "HALF", "LP", "HP", "PHONE", "CRUSH", "ALIAS", "GATE", "ECHO", "WOBBL" }, *const PB[11] = { "-LOW", "-MID", "-HIGH", "RWND", "OCT+", "FLANG", "PAN", "FREEZ", "8T", "MONO", "FADE" };
    v = base(); v.page = UI_KEYS; title(&v, "PUNCH", "OCT- REV · OCT+ DLY"); snprintf(v.head_r, sizeof v.head_r, "FADE 3"); for (int i = 0; i < 16; i++) tile(&v.tile[i], PW[i], i == 2 ? T_WHITE : T_DIM, 0); for (int i = 0; i < 11; i++) tile(&v.btile[i], PB[i], i == 7 ? T_WHITE : T_DIM, 0);
    TABS(0, "PUNCH", "SENDS.4", "DIST", "INSERT.2", "TRANCE"); KNOBS("FILTER LP_42 29", 0, 0, 0); shoot(&v, "punch"); v.locked = 1; shoot(&v, "punch-locked");
    v = base(); v.page = UI_KEYS; title(&v, "MUTE", "BLACK 1-4 TRACKS · 5-8 SOLO"); for (int i = 0; i < 16; i++) tile(&v.tile[i], DRUM[i], i == 3 ? T_EMPTY : T_DIM, 0); for (int i = 0; i < 11; i++) { tile(&v.btile[i], i < 8 ? (const char *const[4]){ "DUST", "HALO", "ACID", "PULSE" }[i % 4] : i == 8 ? "FILL" : i == 9 ? "BAR" : "TAP", i == 1 ? T_EMPTY : T_DIM, 0); if (i < 8) v.btile[i].col = COL[i % 4]; } shoot(&v, "mute");
    v = base(); v.page = UI_DRUMS; v.trk = 3; title(&v, "GRID", ""); v.cell = "HAT"; for (int i = 0; i < 16; i++) v.drum_row[i] = (uint16_t)(0x1111u << i % 4 | (i == 4 ? 0x4444 : 0)); v.drum_sel = 4; v.drum_at = 6; v.drum_cur = 2; v.drum_lvl = 0x1B1B1B1B; v.drum_rat = 0x00030201; KNOBS("SOUND HAT 26", "STEP 3 12", "FORCE NORM 57", "PROB 100_% 100"); shoot(&v, "grid"); v.toast = "PATTERN FULL"; v.toast_kind = 1; shoot(&v, "grid-error");
    v = base(); v.page = UI_NOTES; v.trk = 2; title(&v, "NOTES 1-16", ""); KNOBS("STEP 9 56", "NOTE A2 35", "LEN 2 12", "FORCE NORM 75");
    { static const uint8_t X[] = { 0, 8, 16, 24, 28, 32, 40, 48, 56, 16, 16 }, L[] = { 6, 6, 4, 2, 2, 8, 8, 4, 8, 4, 4 }, P[] = { 45, 45, 48, 52, 50, 45, 55, 52, 57, 52, 55 }, F[] = { 0, NR_SLIDE, NR_ACC, NR_GHOST, NR_SOFT, NR_SEL, 0, 0, NR_ACC, 0, 0 };
      v.nr_n = sizeof X; for (int i = 0; i < v.nr_n; i++) v.nr[i] = (ui_note){ X[i], L[i], P[i], F[i] }; }
    v.nr_lo = 43; v.nr_hi = 58; v.nr_cur = 8; v.nr_play = 37; shoot(&v, "notes"); v.nr_bar = 24; shoot(&v, "notes-16t"); v.nr_bar = 0;
    v.nr_cols = 32; v.nr_play = 18; title(&v, "SHEET 9", ""); KNOBS("LINE MOVE 60", "STEP 9 25", "OCT+ -- -1", "OCT- CLOSE -1"); v.knob[2].btn = v.knob[3].btn = 1; shoot(&v, "notes-sheet");
    v = base(); v.page = UI_SONG; v.trk = 1; title(&v, "SONG", "SAVE 2/6"); KNOBS("LINE 3/5 50", "PAT 2 14", "BARS 2 3", "LINES 5 5"); v.sg_n = 5; for (int i = 0; i < 5; i++) { static const uint8_t F[5] = { SR_PLAY, 0, SR_SEL | SR_MIX, SR_EMPTY, SR_MUTE }; v.sg[i] = (ui_songrow){ (uint8_t)(i + 1), (uint8_t)(i % 3), F[i], (uint16_t)(1 << i) }; }
    shoot(&v, "song"); v.sg_n = 0; KNOBS(0, 0, 0, "LINES 0 0"); shoot(&v, "song-empty");
    static uint8_t scn[16][7], cln[4 * 16 * 6]; memcpy(scn[1], "DROP\0\0\5", 7); memcpy(scn[3], "BREAK\0\1", 7); memcpy(cln + (16 + 1) * 6, "PAD\0\0", 6); memcpy(cln + (32 + 2) * 6, "BASS 2", 6);
    v = base(); v.page = UI_LAUNCH; v.trk = 2; title(&v, "CLIPS", "SCENE 3 ON THE BAR"); v.ln_scn = (const uint8_t (*)[7])scn; v.ln_cln = cln; for (int i = 0; i < 16; i++) v.tile[i].trks = (uint8_t)(i < 5 ? (i == 1 ? 0xFF : 15 >> i % 3) : 0);
    v.tile[4].flags = TF_BAR; for (int t = 0; t < 4; t++) v.ln_prog[t] = (uint8_t)(t * 30); v.ln_next[2] = 2; shoot(&v, "clips"); v.ln_copy = 2 * 5 + 2; v.ln_top = 1; shoot(&v, "clips-copy"); v.ln_copy = 255; v.ln_top = 12; v.tile[12].style = T_FRAME; v.tile[12].flags = TF_BLINK; shoot(&v, "clips-end");
    v = base(); v.page = UI_MENU; TABS(4, "PANEL", "AUDIO", "REC", "MIDI.3", "SYSTEM.2"); KNOBS("IN TRACKS -1", "OUT SEQ -1", 0, 0); knob(&v, 2, "CALIBRATION", "", -1); v.note = "THE PROJECT KEEPS THESE SETTINGS, SAVE TO KEEP THEM"; shoot(&v, "menu"); v.toast = "A LONG LINE SAID OVER THE MENU, ON TWO LINES"; shoot(&v, "menu-said");
    v = base(); v.page = UI_MENU; TABS(14, "PANEL", "AUDIO", "REC", "MIDI.3", "SYSTEM.2"); v.ld_on = 1; static const uint8_t LD[8] = { 6, 21, 13, 11, 14, 38, 27, 52 }; memcpy(v.ld, LD, 8); shoot(&v, "load"); v.ld[6] = 255; shoot(&v, "load-core2-off");
    static uint16_t num[56]; static const uint32_t wrong[2] = { 0x00000110, 0x00000002 }; for (int i = 0; i < 56; i++) num[i] = (uint16_t)(i == 3 ? 0xFFFF : i == 4 ? 0xFFFE : i * i * 37); v.page = UI_NUMS; v.nums = num; v.nums_bad = wrong; shoot(&v, "cpu-test");
    /* what is said, over each kind of page */
    v = base(); v.page = UI_TRACKS; KNOBS("LEVEL 75 75", "PAN -12 38", "LO_CUT OFF 0", "HI_CUT OFF 100"); v.info = "PATTERN 3 ON THE BAR"; shoot(&v, "info"); v.toast = "AGAIN: ERASE THE WHOLE CLIP OF THIS TRACK"; shoot(&v, "toast-two-lines"); v.toast = "CPU OVERLOAD: VOICES CUT"; v.toast_kind = 1; shoot(&v, "error"); v.saving = 1; shoot(&v, "saving"); v.saving = 0; v.toast = 0; v.saved = 1; shoot(&v, "saved"); v.saved = 2; shoot(&v, "save-failed");
    v = base(); v.page = UI_GENERIC; KNOBS("MODE KIT 100", "SOURCE NONE 0", "VOLUME 100 50", "PITCH 0 50"); v.info = "A LONG LINE SAID OVER THE HEAD OF A PAGE"; shoot(&v, "said-over-a-page");
}
static void splash_shots(void)
{
    static const uint16_t ms[7] = { 200, 500, 800, 1200, 1450, 1700, 2500 };
    ui_view v; memset(&v, 0, sizeof v); v.page = UI_SPLASH;
    for (int i = 0; i < 7; i++) { char n[16]; vis_splash(ms[i], "0.9 B6.6 · BUILD 4F2A"); snprintf(n, sizeof n, "start-%04u", ms[i]); still(&v, n); }
}
int main(void)
{
    gb_tables_init(); values(&font_s); values(&font_m); values(&font_l);
    live_shots(); page_shots(); layer_shots(); splash_shots();
    printf("cells: %ld signed otherwise, %ld look otherwise\n", redrawn, needed);
    printf("ui: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
