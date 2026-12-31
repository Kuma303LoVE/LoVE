/* SPDX-License-Identifier: GPL-3.0-only
 * LoVE in a web page: fw/main.c as it is, compiled to WebAssembly by tools/mkplay.py, on a board made of nothing but memory. The
 * page's audio asks for halves of the sound (web_half); the firmware's main loop goes round until it has made one. Time is
 * simulated, a half lasts as long as on the FM-1. No system, no library: the page imports nothing into it. */
#include "../app/gfx.h"
#include "../app/ui.h"
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define EXPORT(n) __attribute__((export_name(#n), visibility("default"))) n
static uint64_t tw_ns; static int tw_quiet_half;
static void tw_screen(void) {}
void tw_loop_top(void) {}
void tw_charge(uint32_t ns) { (void)ns; }
#include "play_main.c"                                    /* (fw/main.c, its endless loop cut into passes: tools/mkplay.py) */
static uint64_t tw_ns_now(void) { return tw_ns; }

/* ---- time */
static uint32_t mhz = 60;
void time_init(uint32_t m) { mhz = m; }
uint32_t time_ticks(void) { tw_ns += 50; return (uint32_t)(tw_ns * mhz / 1000u); }
uint32_t time_mhz(void) { return mhz; }
void time_wait_us(uint32_t us) { tw_ns += (uint64_t)us * 1000u; }

/* ---- the flash: 1 MB, its window the same bytes; an erase or a write is done at once. `web_dirty`: writes since the start */
#define FL 0x100000u
static uint8_t fl[FL]; uint8_t *host_win = fl + 0x4000; static uint32_t dirty;
int flash_open(void) { return 0; }
int flash_read(uint32_t a, void *d, uint32_t n) { if (a > FL || n > FL - a) return -1; tw_ns += n * 400ull; memcpy(d, fl + a, n); return 0; }
int flash_busy(void) { return 0; }
void flash_wait_idle(void) {}
int flash_erase_start(uint32_t a) { if ((a & 4095u) || a < FLASH_DATA || a >= FL) return -1; memset(fl + a, 0xFF, 4096); dirty++; return 0; }
int flash_program_start(uint32_t a, const void *s, uint32_t n)
{
    if (!n || (a & 255u) + n > 256u || a < FLASH_DATA || a + n > FL) return -1;
    for (uint32_t i = 0; i < n; i++) fl[a + i] &= ((const uint8_t *)s)[i];
    dirty++; return 0;
}
int flash_xip_on(void) { return 1; }
void flash_plain_from(uint32_t a) { (void)a; }
void flash_xip_forget(uint32_t a, uint32_t n) { (void)a; (void)n; }

/* ---- the screen: 240 x 240, RGB565; `shown`: tiles sent since the start */
static uint16_t lcd[240 * 240]; static uint32_t shown;
void lcd_init(void) {}
void lcd_fill(int x, int y, int w, int h, uint16_t c)
{
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) if (i >= 0 && i < 240 && j >= 0 && j < 240) lcd[j * 240 + i] = c;
    shown++;
}
void lcd_tile_start(int x, int y, int w, int h, const void *px)
{
    const uint8_t *b = px;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++, b += 2) if (x + i >= 0 && x + i < 240 && y + j >= 0 && y + j < 240) lcd[(y + j) * 240 + x + i] = (uint16_t)(b[0] << 8 | b[1]);
    shown++;
}
int lcd_tile_busy(void) { return 0; }

/* ---- the panel: buttons and keys (hal/fm1/fm1.h's ids), 7 encoders, 41 lights of 0..4 */
static uint32_t btn, key, btn_seen, key_seen; static int enc[7], steps; static uint8_t led[41], lvl[41], lit[41];
void panel_init(void) {}
int panel_step(void) { tw_ns += 60000; return ++steps % 11 == 0; }
void panel_dark(void) {}
void panel_ticking(void) {}
void panel_tick(void) {}
void panel_glow_us(int us) { (void)us; }
uint32_t panel_keys(void) { return key; }
uint32_t panel_buttons(void) { return btn; }
uint32_t panel_key_edges(uint32_t *rel) { uint32_t p = key & ~key_seen; *rel = key_seen & ~key; key_seen = key; return p; }
uint32_t panel_button_edges(uint32_t *rel) { uint32_t p = btn & ~btn_seen; *rel = btn_seen & ~btn; btn_seen = btn; return p; }
int panel_enc_take(int e) { int v = enc[e]; enc[e] = 0; return v; }
void panel_led(int i, int on) { if (i >= 0 && i < 41) led[i] = on ? 4 : 0; }
void panel_glow(int i) { if (i >= 0 && i < 41) lvl[i] = 1; }
void panel_glow_clear(void) { memset(lvl, 0, sizeof lvl); }
void panel_level(int i, int l) { if (i >= 0 && i < 41) { lvl[i] = (uint8_t)l; led[i] = l >= 4 ? 4 : 0; } }
int panel_map(const uint8_t b[14], const uint8_t e[7], const int8_t d[7]) { (void)b; (void)e; (void)d; return 0; }
uint32_t panel_raw_buttons(void) { return btn; }
int panel_raw_enc_take(int e) { return panel_enc_take(e); }
static int pot = 800;
void adc_init(void) {}
int32_t adc_read(uint32_t ch) { return ch == 3u ? 650 : pot; }

/* ---- the sound: the half made goes to `out`, left then right, -1..1 */
static int32_t *ab; static uint32_t aw, made; static int af; static uint64_t due; static float out[2 * HALF_FRAMES];
int audio_start(int32_t *b, uint32_t w) { ab = b; aw = w; af = 0; due = tw_ns; return AUDIO_OK; }
int audio_half_free(void) { return ab && tw_ns >= due; }
int32_t *audio_free_half(void) { tw_quiet_half = 0; return ab + (uint32_t)af * aw; }
void audio_half_done(void)
{
    const int32_t *h = ab + (uint32_t)af * aw;
    for (uint32_t i = 0; i < 2u * HALF_FRAMES; i++) out[i] = (float)h[i] * (1.0f / 8388608.0f);
    af ^= 1; made++;
    due += (uint64_t)aw / 2u * 544u * 1000u / 24u;
    if (due + 24000000ull < tw_ns) due = tw_ns;            /* (far behind: a project opened) */
}

/* ---- the second core: its job done when it is waited for */
static cpu1_fn job; static uint32_t job_arg, jobs;
int cpu1_start(void) { return 0; }
int cpu1_run(cpu1_fn f, uint32_t a) { job = f; job_arg = a; return 1; }
int cpu1_wait(uint32_t t) { (void)t; if (job) { cpu1_fn f = job; job = 0; f(job_arg); jobs++; } return 0; }
void cpu1_stop(void) { job = 0; }
void cpu0_traps_quiet(void) {}
uint32_t cpu1_jobs(void) { return jobs; }
uint32_t cpu1_core_id(void) { return 1; }
void sys_download_mode(void) {}
void sys_supplies_stock(void) {}
uint32_t sys_reset_bits(void) { return 1; }
void sys_wdt_arm(void) {}
void sys_wdt_feed(void) {}
void sys_wdt_stop(void) {}
void irq_start(void (*fn)(void)) { (void)fn; }
void irq_off(void) {}
void irq_on(void) {}

/* ---- MIDI: the page's, as USB MIDI packets */
#define QN 1024u
static uint8_t qi[QN][4], qo[QN][4]; static uint32_t ir, iw, on;
void usb_midi_open(void) {}
void usb_midi_poll(void) { tw_ns += 1000; }
int usb_midi_ready(void) { return 1; }
int usb_host_live(void) { return 1; }
int usb_midi_take(uint8_t p[4]) { if (ir == iw) return 0; memcpy(p, qi[ir++ % QN], 4); return 1; }
int usb_midi_put(const uint8_t p[4]) { if (on >= QN) return 0; memcpy(qo[on++], p, 4); return 1; }
void usb_tick(void) {}
void usb_by_tick(void) {}
void usb_audio_put(const int32_t *lr, uint32_t n) { (void)lr; (void)n; }
void usb_audio_rate(int m) { (void)m; }
void trs_midi_open(void) {}
int trs_midi_byte(void) { return -1; }

/* ---- the page's side */
uint8_t *EXPORT(web_flash)(void) { return fl; }
uint32_t EXPORT(web_dirty)(void) { return dirty; }
uint32_t EXPORT(web_bank)(void) { return 0x4000u + SMP_BANK_AT; }   /* (where assets/samples-none.bin goes before web_start) */
uint16_t *EXPORT(web_lcd)(void) { return lcd; }
uint32_t EXPORT(web_shown)(void) { return shown; }
uint8_t *EXPORT(web_leds)(void) { for (int i = 0; i < 41; i++) lit[i] = led[i] ? led[i] : lvl[i]; return lit; }
float *EXPORT(web_out)(void) { return out; }
void EXPORT(web_press)(int id, int down)                   /* 0..13 the buttons, 14..40 the keys */
{
    uint32_t *w = id < 14 ? &btn : &key, m = 1u << (id < 14 ? id : id - 14);
    if (id < 0 || id > 40) return;
    if (down) *w |= m; else *w &= ~m;
}
void EXPORT(web_pot)(int v) { pot = v < 0 ? 0 : v > 1023 ? 1023 : v; }   /* the MASTER knob */
void EXPORT(web_turn)(int e, int d) { if (e >= 0 && e < 7) enc[e] += d; }
void EXPORT(web_midi)(uint32_t p) { if (iw - ir < QN) { uint8_t b[4] = { (uint8_t)p, (uint8_t)(p >> 8), (uint8_t)(p >> 16), (uint8_t)(p >> 24) }; memcpy(qi[iw++ % QN], b, 4); } }
uint8_t *EXPORT(web_state)(void)                           /* what the page's own drawing shows: the track, PLAY, REC, the four knobs' values 0..100 (255 none); for its three moves: OMNI on, the chord heard (1..10, 0 none), HARP (0 off, 1 on, 2 playing), ACID (0 FREE, 1 FOLLOW, 2 ROOT) */
{
    static uint8_t o[11];
    o[0] = (uint8_t)trk; o[1] = V.playing; o[2] = V.recording;
    for (int i = 0; i < 4; i++) o[3 + i] = V.knob[i].label && V.knob[i].label[0] && V.knob[i].bar >= 0 ? (uint8_t)V.knob[i].bar : 255;
    o[7] = (uint8_t)om_omni(); o[8] = lo_n ? (uint8_t)(om_cur + 1) : 0; o[9] = (uint8_t)(harp_on() ? 1 + (H.n > 0) : 0); o[10] = om[OMV_ACID];
    return o;
}
/* the page's three moves. 1: the project a visitor plays them on: the small loop without HALO's own clip, HALO chosen, its black keys the
 * chords of TRANCE (over the loop's own bass, in A minor), a chord and a run of HARP kept when let go (one mouse, one finger), PLAY on.
 * 2: SEL opens on SUS, where ACID's FOLLOW and ROOT are. STOP ends the chord and the run too: the visitor never turned HOLD on (web_half). All of it by the firmware's own functions; the visitor's moves are the real ones */
static int in_moves;
static int same_name(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
void EXPORT(web_moves)(int n)
{
    if (n == 2) { int at, g = grp_at(PG_OMNI2, 1, &at); grp_last[g] = (uint8_t)at; return; }
    int b = 0, s = 0; transport(0); new_project(1); seq_pat_erase(&Q, 1, 0); harm[1].root = harm[2].root = 9;
    while (s < gb_npresets && !same_name(gb_presets[s].name, "TINE EP")) s++;
    while (b < omni_user() && !same_name(omni_bank_name(b), "TRANCE")) b++;
    snd_load(1, s); select_track(1); om_toggle(OM_OMNI); om_set(OMV_BANK, b); om_set(OMV_HOLD, 1); om_set(OMV_HHOLD, 1); transport(1); in_moves = 1;
}
/* a page's name for the panel: the screen's, with its button's before it where two buttons have a page of that name */
static const char *web_word(int pg)
{
    static const struct { uint8_t pg; const char *w; } W[] = { { PG_ENVDEST, "ENV DEST" }, { PG_LFODEST, "LFO DEST" }, { PG_INSMIX, "FX MIX" }, { PG_RIFF2, "ARP NOTES" }, { PG_ARP2, "ARP SWING" }, { PG_OMNI3, "SEL USER" },
        { PG_GLISS, "GLISS" }, { PG_HADSR, "ADSR" } };
    for (unsigned i = 0; i < sizeof W / sizeof *W; i++) if (W[i].pg == pg) return W[i].w;
    return pg_word(pg);
}
/* what is on the screen, for the page's panel: "page|track|mode|button|KNOB 1|2|3|4|SELECT's family before|after|MIX's row|MENU's section|PRESETS: P where it
 * turns pages|the page before|after", the names as the screen writes them. Pages of their own: +FX.. a button held, STEP a step held, SHEET, CLIP HELD, REC READY, TAKE, MENU */
const char *EXPORT(web_info)(void)
{
    static char o[256]; char *p = o; uint32_t L = lay(); int at = 0, own = 0, g = grp_at(sticky, trk, &at), en = S.trk[trk].patch.engine;
    static const uint8_t HB[7] = { BTN_FX, BTN_SEQ, BTN_SEL, BTN_ARP, BTN_EDIT, BTN_GLO, BTN_SAVE }; static const char *const HN[7] = { "+FX", "+SEQ", "+SEL", "+ARP", "+EDIT", "+GLO", "+SAVE" };
    const char *c = 0; int b = g >= 0 ? GRPS[g].btn : sticky == PG_TRACKS ? BTN_HOME : -1;
    if (splash_on || rescue || cal_step >= 0) return "";
    if (hold_step >= 0) c = "STEP", b = BTN_SEQ;
    else if (ln_hold >= 0) c = "CLIP HELD", b = BTN_SAVE;
    else if ((L & HOME_BIT) && home_sec && shown_after()) c = "MENU", b = BTN_HOME;
    else for (int i = 0; i < 7 && !c; i++) if ((L >> HB[i]) & 1u && (HB[i] == BTN_SEQ || shown_after())) c = HN[i], b = HB[i];
    if (!c) { c = ft_on ? "TAKE" : (recording_armed || countin) && !Q.playing && sticky == armed_page ? "REC READY" : ne_sheet || dg_sheet ? "SHEET" : 0; if (c && (ft_on || c[0] == 'S')) own = 1;   }   /* (SELECT still goes through the pages) */
    if (!c) { own = 1; c = web_word(sticky); }
    p = put_s(p, c); *p++ = '|'; p = put_s(p, TRK_NAME[trk]); *p++ = '|';
    p = put_s(p, trk == 0 ? en == ENG_SAMPLE ? "SAMPLE" : dust_kit(&S.trk[0].patch) ? "KIT" : "SLICE" : trk != 1 ? "" : om[OMV_MODE] == OM_OMNI ? "OMNI" : om[OMV_MODE] == OM_SPLIT ? "SPLIT" : "OFF"); *p++ = '|';
    if (b >= 0) p = put_u(p, (uint32_t)b);
    for (int i = 0; i < 4; i++) { static const char *const CK[4] = { "ERASE", "SIZE", "PITCH", "SHIFT" }; *p++ = '|';
        if (ln_hold >= 0) { if (i != 2 || ln_sone < 0 || !is_drum(ln_sone)) p = put_s(p, CK[i]); } else if (V.knob[i].label && !V.knob[i].btn) p = put_s(p, V.knob[i].label); }
    int menu = c[0] == 'M' && b == BTN_HOME, f = g >= 0 ? fam_of(g, at) : 0, h = home_sec; while (menu && !HOME_FAM(h)) h--;
    for (int d = -1; d <= 1; d += 2) { *p++ = '|'; int k = -1, w = f;
        if (menu) { w = h; do w += d; while (w > 0 && w < HOME_NSEC && !HOME_FAM(w)); if (w > 0 && w < HOME_NSEC) p = put_s(p, HOME_SEC[w]); }
        else if (own && g >= 0) { while (k < 0) { do w += d; while (w >= 0 && w < GRPS[g].n && !(GRPS[g].fam >> w & 1u)); if (w < 0 || w >= GRPS[g].n) break; k = fam_first(g, w); } if (k >= 0) p = put_s(p, pg_word(GRPS[g].l[k])); } }
    *p++ = '|'; p = put_u(p, mix_row); *p++ = '|'; if (home_sec) p = put_s(p, HOME_SEC[home_sec]);
    *p++ = '|'; if (menu || (own && g >= 0)) *p++ = 'P';
    for (int d = -1; d <= 1; d += 2) { *p++ = '|'; int k = at + d;
        if (menu) { k = home_sec + d; if (k >= h && k < HOME_NSEC && (k == h || !HOME_FAM(k))) p = put_s(p, HOME_SEC[k]); }
        else if (own && g >= 0) { while (k >= f && k < GRPS[g].n && !pg_shown(GRPS[g].l[k])) k += d; if (k >= f && k < GRPS[g].n && fam_of(g, k) == f) p = put_s(p, pg_word(GRPS[g].l[k])); } }
    *p = 0; return o;
}
void EXPORT(web_start)(void) { app_main(60); }
int EXPORT(web_half)(void)                                 /* one half made: its 256 frames in web_out; 0: none after a long while */
{
    uint32_t m = made; int was = Q.playing; on = 0;
    for (int i = 0; i < 100000; i++) { app_pass(); if (in_moves && was && !Q.playing) { was = 0; harp_stop(); au.on = 0; om_down = 0; lo_end_free(1, 0); } if (made != m) return 1; }
    return 0;
}
