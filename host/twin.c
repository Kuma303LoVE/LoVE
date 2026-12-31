/* SPDX-License-Identifier: GPL-3.0-only
 * The PC twin (twin.h): fw/main.c as it is, included here so that the scenarios see its state; the scenarios run
 * in their own thread, taking turns with the firmware (never at the same time): a scenario waits in simulated
 * time, the firmware runs meanwhile.
 *   twin SCENARIO OUTDIR [FLASH_IN] [SEED]    (FLASH_IN: an image of the flash; none: blank, the firmware installed)
 * Exit: 0 all expectations met, 1 one failed, 70+ a breach the twin caught. */
#include "../app/gfx.h"
#include "../app/ui.h"
#include "twin.h"
/* (each tile drawn costs CPU time when TWIN_DRAW_US is set: gfx_finish ends every tile; a view signed as much, and kept for the
 * scenarios: V itself may be half filled when their turn comes) */
static ui_view tw_view;
#define gfx_finish(px, n) (tw_draw_cost(), gfx_finish(px, n))
#define gfx_sign(s) (tw_view = V, tw_draw_cost(), gfx_sign(s))
static void tw_screen(void);
#include "../fw/main.c"
#undef gfx_finish
#undef gfx_sign
#define V tw_view
static uint64_t tw_ns_now(void) { return tw_ns; }
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <unistd.h>
#ifdef TW_FPE
#include <fenv.h>
#endif
const char *tw_job_name(void) { static char b[96]; snprintf(b, sizeof b, "%s (now %s)", ay_last_job ? ay_last_job : "?", twp_cur); return b; }

static const char *tw_out = "build/twin";
static int tw_fails, tw_checks;
static uint64_t tw_seed = 1;
static uint32_t tw_rnd(void) { tw_seed ^= tw_seed << 13; tw_seed ^= tw_seed >> 7; tw_seed ^= tw_seed << 17; return (uint32_t)(tw_seed >> 11); }
static double tw_s(void) { return (double)tw_ns * 1e-9; }
#define EXPECT(c, ...) do { tw_checks++; if (!(c)) { tw_fails++; printf("[%8.3f] FAIL %s:%d: ", tw_s(), __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fflush(stdout); } } while (0)

/* ---- the firmware and the scenario, taking turns */
static pthread_mutex_t tw_mx = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t tw_cv = PTHREAD_COND_INITIALIZER;
static int tw_turn;                         /* 0 the firmware, 1 the scenario */
static uint64_t tw_wake; static int tw_done, tw_audio_on;
static void tw_give(int to)                 /* hand over, and wait for the turn to come back */
{
    pthread_mutex_lock(&tw_mx);
    tw_turn = to; pthread_cond_broadcast(&tw_cv);
    while (tw_turn == to) pthread_cond_wait(&tw_cv, &tw_mx);
    pthread_mutex_unlock(&tw_mx);
}
static void tw_safe_point(void) { if (!tw_done && tw_ns >= tw_wake) tw_give(1); }
extern uint8_t tw_glow[41], tw_lvl[41];
static void wait_ms(double ms) { tw_wake = tw_ns + (uint64_t)(ms * 1e6); tw_give(0); }
static void wait_until(uint64_t ns) { if (ns > tw_ns) { tw_wake = ns; tw_give(0); } }

/* ---- what the firmware said (its messages), its sound */
static char tw_msgs[8192][40]; static uint32_t tw_nmsg, tw_seen_gen;
static double tw_peak, tw_sq; static uint64_t tw_sqn; static int tw_wild; static FILE *tw_wav; static uint32_t tw_wav_n;
void twin_tick(void)
{
    static uint32_t m_at, i_at;                     /* (two kinds: the popup, msg; the title's line, info) */
    if (msg_gen != tw_seen_gen) {
        tw_seen_gen = msg_gen;
        if (msg_live && msg_at != m_at) { m_at = msg_at; memcpy(tw_msgs[tw_nmsg % 8192], msg, 40); tw_msgs[tw_nmsg % 8192][39] = 0; tw_nmsg++;
            printf("[%8.3f] %s %s\n", tw_s(), msg_bad ? "!!" : "**", msg); fflush(stdout); }
        if (info_live && info_at != i_at) { i_at = info_at; memcpy(tw_msgs[tw_nmsg % 8192], info, 40); tw_msgs[tw_nmsg % 8192][39] = 0; tw_nmsg++;
            printf("[%8.3f]    %s\n", tw_s(), info); fflush(stdout); }
    }
    if (!tw_audio_on) tw_safe_point();
}
static uint32_t tw_hash = 2166136261u;
static double tw_cost_avg; static int tw_spikes; static double tw_spike_max;
void twin_audio(const int32_t *lr, uint32_t frames)
{
    tw_audio_on = 1;
    for (uint32_t i = 0; i < 2 * frames; i++) tw_hash = (tw_hash ^ (uint32_t)lr[i]) * 16777619u;   /* (the sound to the bit: TWIN_HASH) */
    {   /* the cost: a half that takes 25 times the usual (and over 5 ms on the PC) is a spike, as on the FM-1 a PEAK */
        double c = (double)tw_half_cpu_ns;
        if (tw_cost_avg > 0.0 && c > 25.0 * tw_cost_avg && c > 5e6) {
            if (tw_spikes++ < 5) printf("[%8.3f] !! TWIN: a half cost %.1f ms, %.0f times the usual\n", (double)tw_ns * 1e-9, c * 1e-6, c / tw_cost_avg);
            if (c / tw_cost_avg > tw_spike_max) tw_spike_max = c / tw_cost_avg;
        }
        tw_cost_avg = tw_cost_avg <= 0.0 ? c : tw_cost_avg + (gb_minf((float)c, (float)(4.0 * tw_cost_avg)) - tw_cost_avg) * 0.01;
    }
    for (uint32_t i = 0; i < 2 * frames; i++) {
        double a = fabs((double)lr[i]) / 8388608.0;
        if (a > tw_peak) tw_peak = a;
        tw_sq += a * a; tw_sqn++;
        if (a > 1.01) tw_wild++;
    }
    if (tw_wav) { for (uint32_t i = 0; i < 2 * frames; i++) { int v = lr[i] >> 8; v = v > 32767 ? 32767 : v < -32768 ? -32768 : v; int16_t s = (int16_t)v; fwrite(&s, 2, 1, tw_wav); } tw_wav_n += frames; }
    {   /* the interface's pass (fw/main.c t_ui): 3 s without one while the sound goes on is what a player calls a
         * freeze (the screen still, the buttons dead) */
        static int said; uint32_t now = (uint32_t)(tw_ns * lsb / 1000u), lim = 3000000u * lsb;
        if (t_ui && lsb && (uint32_t)(now - t_ui) > lim && !said && cal_step < 0) {
            said = 1; tw_checks++; tw_fails++;
            printf("[%8.3f] FAIL the interface stood still %.1f s (the sound going on): a freeze\n", tw_s(), (double)(uint32_t)(now - t_ui) / (lsb * 1e6));
        }
    }
    tw_safe_point();
}
/* the panel at the end of a pass (each with TWIN_SCREEN=1, else one in 8): a cell signed as the panel's must look as the page
 * drawn whole now, else a way to draw does not sign all it shows (app/gfx.h gfx_sign) */
static uint32_t tw_passes;
static void tw_screen(void)
{
    static int all = -1, said; if (all < 0) all = getenv("TWIN_SCREEN") != 0;
    if (tw_passes++ % 8u && !all) return;
    static uint32_t s[GFX_NC]; static uint16_t t[TILE_W * GFX_TH];   /* (sig_lcd: whole, the pass done) */
    gfx_sign(s); ui_draw(&V);
    int bad = -1;
    for (int y = 0; y < GFX_H; y += GFX_TH) for (int x = 0; x < GFX_W; x += TILE_W) {
        gfx_target(t, x, y, TILE_W, GFX_TH); ui_draw(&V);
        for (int j = 0; j < GFX_TH; j++) for (int i = 0; i < TILE_W; i++) {
            int c = (y + j) / GFX_CH * GFX_NX + (x + i) / GFX_CW;
            if (s[c] == sig_lcd[c] && t[j * TILE_W + i] != tw_lcd[(y + j) * GFX_W + x + i] && bad < 0) bad = (y + j) * GFX_W + x + i;
        }
    }
    tw_checks++;
    if (bad >= 0) { tw_fails++; if (said++ < 5) printf("[%8.3f] FAIL the panel is not the page (view %d) at %d,%d: something drawn, not signed\n", tw_s(), V.page, bad % GFX_W, bad / GFX_W); }
}
static uint32_t tw_erases, tw_writes, tw_unerased;
static int tw_stray;
void twin_flash_op(int kind, uint32_t a, uint32_t n)
{
    (void)n; if (kind == 1) tw_erases++; else tw_writes++;
    /* the flash's map (app/store.h): a pool's sector only for the sample or the bank being written; nothing at 0xE0000 (an
     * erase apart) nor past 0xFC000 */
    int ok = a < 0xFC000u && (a < 0xE0000u || a >= 0xE5000u || kind == 1);
    if (a >= pool_room[0][0] && a < pool_room[0][1]) ok = 0;
    if (a >= pool_room[1][0] && a < pool_room[1][1]) ok = 0;
    if ((ed_sm.on || ed_sm.phase) && a >= ed_sm.at && a < ed_sm.at + ed_sm.size) ok = 1;
    if (st_place && !tw_audio_on && a >= st_place && a < st_place + POOL_SLOT_MAX) ok = 1;   /* (the start: the sounds DUST comes with) */
    if (ed_bk.phase && a >= ed_bk.at && a < ed_bk.at + 2u * POOL_SECT) ok = 1;
    if (!ok && tw_stray++ < 5) printf("[%8.3f] !! TWIN: %s out of its place, flash 0x%05X\n", tw_s(), kind == 1 ? "an erase" : "a write", a);
}
void twin_flash_unerased(uint32_t a) { if (tw_unerased++ < 5) printf("[%8.3f] !! TWIN: a write over bits not erased at flash 0x%05X\n", tw_s(), a); }
void twin_fail_hook(void) { fflush(stdout); }
static void tw_save_flash(void)
{
    char fn[512]; snprintf(fn, sizeof fn, "%s/flash.bin", tw_out);
    FILE *f = fopen(fn, "wb"); if (f) { fwrite(tw_flash, 1, TW_FLASH, f); fclose(f); }
}
static void tw_wav_close(void);
void twin_end(int code)
{
    tw_wav_close();
    tw_save_flash();
    if (tw_unerased) { printf("TWIN: %u bytes written over bits not erased\n", tw_unerased); if (!code) code = 72; }
    if (tw_spikes) { printf("TWIN: %d halves far costlier than the usual (up to %.0f times)\n", tw_spikes, tw_spike_max); if (!code) code = 74; }
    if (tw_stray) { printf("TWIN: %d erases or writes out of their place\n", tw_stray); if (!code) code = 73; }
    if (tw_wild) { printf("TWIN: %d samples beyond full scale\n", tw_wild); }
    if (tw_underruns) { printf("TWIN: %u halves made too late (the last played again: a crackle), the last at %.3f s\n", tw_underruns, tw_underrun_at * 1e-9); if (!code && getenv("TWIN_BYTE_NS")) code = 75; }
    printf("TWIN: %.1f s simulated, %d checks, %d failed; flash: %u erases, %u writes; window: %d stale reads; core 2: %u jobs\n",
           tw_s(), tw_checks, tw_fails, tw_erases, tw_writes, tw_stale_reads, cpu1_jobs());
    if (getenv("TWIN_HASH")) printf("TWIN: sound hash %08x\n", tw_hash);
    fflush(stdout);
    if (getenv("TWIN_PROF")) {                   /* the main loop's jobs, the worst first */
        for (int i = 0; i < twp_k; i++) for (int j = i + 1; j < twp_k; j++) if (twp[j].max > twp[i].max) { __typeof__(twp[0]) x = twp[i]; twp[i] = twp[j]; twp[j] = x; }
        for (int i = 0; i < twp_k; i++) printf("PROF %-18s worst %8.1f us at %8.3f s, mean %7.1f us, %u times, %u over 40 us\n", twp[i].l, twp[i].max * 1e-3, twp[i].at * 1e-9, (double)twp[i].sum / twp[i].n * 1e-3, twp[i].n, twp[i].over);
        printf("PROF the longest stretch without the sound served: %.1f us at %.3f s, in %s\n", ay_gap_max * 1e-3, ay_gap_at * 1e-9, ay_gap_job ? ay_gap_job : "?");
        fflush(stdout);
    }
    tw_denormals();
    _exit(code ? code : tw_fails ? 1 : 0);
}

/* ---- the scenario's hands */
enum { B_OCTD = BTN_OCT_DOWN, B_OCTU = BTN_OCT_UP, B_FX = BTN_FX, B_SEL = BTN_SEL, B_ENV = BTN_ENV, B_LFO = BTN_LFO, B_EDIT = BTN_EDIT,
       B_GLO = BTN_GLO, B_HOME = BTN_HOME, B_SAVE = BTN_SAVE, B_ARP = BTN_ARP, B_SEQ = BTN_SEQ, B_PLAY = BTN_PLAY, B_REC = BTN_REC };
static void press(int b) { tw_btn |= 1u << b; wait_ms(30); }
static void release(int b) { tw_btn &= ~(1u << b); wait_ms(30); }
static void tap(int b) { press(b); wait_ms(50); release(b); wait_ms(150); }
static void hold(int b, double ms) { press(b); wait_ms(ms); release(b); wait_ms(150); }
static void keydown(int k) { tw_keys |= 1u << k; wait_ms(20); }
static void keyup(int k) { tw_keys &= ~(1u << k); wait_ms(20); }
static void tapkey(int k) { keydown(k); wait_ms(80); keyup(k); wait_ms(80); }
static void turn(int e, int n) { int s = n < 0 ? -1 : 1; for (int i = 0; i < abs(n); i++) { tw_enc[e] += s; wait_ms(8); } wait_ms(60); }
static void shot(const char *name)
{
    char fn[512]; snprintf(fn, sizeof fn, "%s/%s.ppm", tw_out, name);
    FILE *f = fopen(fn, "wb"); if (!f) return;
    fprintf(f, "P6 240 240 255\n");
    for (int i = 0; i < 240 * 240; i++) { uint16_t c = tw_lcd[i]; unsigned char p[3] = { (unsigned char)((c >> 11) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31) }; fwrite(p, 1, 3, f); }
    fclose(f);
}
static void tw_wav_close(void)
{
    if (!tw_wav) return;
    uint32_t bytes = tw_wav_n * 4u; fseek(tw_wav, 0, SEEK_SET);
    uint8_t h[44]; memcpy(h, "RIFF", 4); uint32_t v = 36 + bytes; memcpy(h + 4, &v, 4); memcpy(h + 8, "WAVEfmt ", 8);
    v = 16; memcpy(h + 16, &v, 4); uint16_t s = 1; memcpy(h + 20, &s, 2); s = 2; memcpy(h + 22, &s, 2);
    v = 44118; memcpy(h + 24, &v, 4); v = 44118 * 4; memcpy(h + 28, &v, 4); s = 4; memcpy(h + 32, &s, 2); s = 16; memcpy(h + 34, &s, 2);
    memcpy(h + 36, "data", 4); memcpy(h + 40, &bytes, 4); fwrite(h, 1, 44, tw_wav); fclose(tw_wav); tw_wav = 0;
}
static void wav_on(const char *name)
{
    tw_wav_close(); char fn[512]; snprintf(fn, sizeof fn, "%s/%s.wav", tw_out, name);
    tw_wav = fopen(fn, "wb"); tw_wav_n = 0; uint8_t z[44] = { 0 }; if (tw_wav) fwrite(z, 1, 44, tw_wav);
}
static uint32_t msg_mark(void) { return tw_nmsg; }
static int said_since(uint32_t mark, const char *text)
{
    for (uint32_t i = mark; i < tw_nmsg; i++) if (strstr(tw_msgs[i % 8192], text)) return 1;
    return 0;
}
static int wait_msg(uint32_t mark, const char *text, double ms)
{
    for (double t = 0; t < ms; t += 20) { if (said_since(mark, text)) return 1; wait_ms(20); }
    return said_since(mark, text);
}
static double peak_over(double ms) { tw_peak = 0; wait_ms(ms); return tw_peak; }
static double rms_over(double ms) { tw_sq = 0; tw_sqn = 0; wait_ms(ms); return tw_sqn ? sqrt(tw_sq / (double)tw_sqn) : 0.0; }
static int tw_ed_busy(int cmd, const uint8_t *raw, uint32_t n, uint8_t *rep, uint32_t *rn, double timeout_ms);
static void wait_saved(double ms) { for (double t = 0; t < ms && (saving || save_said); t += 10) wait_ms(10); }

/* ---- the web editor, as editor-love.html talks to it */
static uint8_t tw_rx[4096]; static uint32_t tw_rxn; static int tw_rx_in;
static int tw_ed(int cmd, const uint8_t *raw, uint32_t n, uint8_t *rep, uint32_t *rn, double timeout_ms)
{
    static uint8_t fr[1400];
    uint32_t fl = ed_frame(cmd, raw, n, fr, sizeof fr);
    if (!fl) return -100;
    if (getenv("TWIN_ED")) printf("[%8.3f]    ed > %d (%u bytes) saving %d sm.on %d phase %d\n", tw_s(), cmd, n, saving, ed_sm.on, ed_sm.phase);
    for (uint32_t i = 0; i < fl; ) { uint8_t pk[4]; i += (uint32_t)ed_usb_packet(fr, fl, i, pk); tw_usb_put_in(pk); }
    for (double t = 0; t < timeout_ms; t += 2) {
        wait_ms(2);
        uint8_t pk[64][4]; uint32_t k = tw_usb_take_out(pk, 64);
        for (uint32_t j = 0; j < k; j++) {
            int nb = midi_usb_bytes(pk[j]);
            for (int b = 0; b < nb; b++) {
                uint8_t c = pk[j][1 + b];
                if (c == 0xF0) { tw_rx_in = 1; tw_rxn = 0; }
                if (tw_rx_in && tw_rxn < sizeof tw_rx) tw_rx[tw_rxn++] = c;
                if (c == 0xF7 && tw_rx_in) {
                    tw_rx_in = 0;
                    int r = ed_parse(tw_rx, tw_rxn, rep, 700, rn);
                    if (r >= 0) return r;
                }
            }
        }
    }
    return -101;                                          /* (no answer) */
}

/* ---- the checks that hold at any moment */
static seq_t tw_q2; static seq_hist tw_h2; static gb_sound tw_s2; static int16_t tw_fx2[GB_FX_MEM]; static psounds tw_ps2;
static uint8_t tw_pb[STORE_PMAX], tw_pb2[STORE_PMAX];
static void check_project_roundtrip(const char *when)
{
    if (saving || sbuf_held()) return;
    project_extra x0; proj_extra(&x0);
    int n = project_part(&Q, &S, &x0, tw_pb, 0, STORE_PMAX, 0);   /* (made whole here, as the save makes it a part at a time) */
    EXPECT(n <= (int)STORE_PMAX, "%s: the project is larger than its place (%d)", when, n);
    EXPECT(n > 0, "%s: the project did not make its bytes", when);
    if (n <= 0) return;
    seq_init(&tw_q2, rate_hz, 120.0f, &tw_h2); snd_init(&tw_s2, tw_fx2, 0);
    static seq_patbuf tw_keep2[NTRK]; for (int t = 0; t < NTRK; t++) seq_buf_init(&tw_keep2[t]);
    static uint8_t tw_uk2[UKIT_N][16][GB_DV_N], tw_scn2[SEQ_NPAT][PRJ_SCN], tw_cln2[NTRK * SEQ_NPAT * PRJ_CLN], tw_om2[OMNI_BYTES], tw_kd2[16], tw_ky2[16]; static int8_t tw_kp2[16];
    project_extra x2; memset(&x2, 0, sizeof x2); x2.ps = &tw_ps2; x2.keep = tw_keep2;   /* (a place for all that proj_extra gives) */
    x2.ukit = tw_uk2; x2.scn = tw_scn2; x2.cln = tw_cln2; x2.omni = tw_om2; x2.kpit = tw_kp2; x2.kdec = tw_kd2; x2.kply = tw_ky2;
    EXPECT(project_load(&tw_q2, &tw_s2, &x2, tw_pb, (uint32_t)n) == 0, "%s: the project's bytes do not load", when);
    for (int t = 0; t < NTRK; t++) {                      /* (as load_after goes on, the current one's as saved, else the track's) */
        int k = x2.preset16[t] & 0x7FFF, cur = tw_q2.t[t].cur;
        int po = x2.preset16[t] != 0xFFFF && trk_takes(t, snd_eng(k)) ? (x2.preset16[t] & 0x8000 ? -k - 2 : k) : -1;
        if (!x2.pscur_got[t]) ps_take(&tw_ps2, t, cur, &tw_s2.trk[t].patch, tw_s2.trk[t].patch.p, po);
        for (int i = 0; i < SEQ_NPAT; i++) if (i != cur && !((x2.ps_mask[t] >> i) & 1u)) ps_copy(&tw_ps2, t, cur, i);
        tw_ps2.cur[t] = (uint8_t)cur;
        if (!x2.keep_got[t]) seq_pat_assign(&tw_q2, &tw_keep2[t].h, &tw_q2.t[t].pat[cur]);
    }
    int n2 = project_save(&tw_q2, &tw_s2, &x2, tw_pb2, sizeof tw_pb2);
    if (n2 != n || memcmp(tw_pb, tw_pb2, (size_t)n)) {
        char fn[512]; snprintf(fn, sizeof fn, "%s/roundtrip-a.bin", tw_out); FILE *f = fopen(fn, "wb"); if (f) { fwrite(tw_pb, 1, (size_t)n, f); fclose(f); }
        snprintf(fn, sizeof fn, "%s/roundtrip-b.bin", tw_out); f = fopen(fn, "wb"); if (f && n2 > 0) { fwrite(tw_pb2, 1, (size_t)n2, f); fclose(f); }
    }
    int diff = -1; for (int i = 0; i < n && i < n2; i++) if (tw_pb[i] != tw_pb2[i]) { diff = i; break; }
    EXPECT(n2 == n && diff < 0, "%s: saved, loaded, saved again: not the same (%d / %d bytes, first difference at %d)", when, n, n2, diff);
}

/* ---- what must survive a restart: written at a scenario's end and at the next start, compared by host/twin.sh */
static void digest(const char *name)
{
    char fn[512]; snprintf(fn, sizeof fn, "%s/%s", tw_out, name);
    FILE *f = fopen(fn, "w"); if (!f) return;
    fprintf(f, "project used %X bpm %.2f\nhome", proj_used, Q.bpm);
    for (int i = 0; i < HS_N; i++) fprintf(f, " %d", hs[i]);
    fprintf(f, "\ncal %d midi %d %d %d %d %d remote %d fxch %d bend %d\nsounds", cal_ok, MC.in, MC.sync, MC.out, MC.clk_out, MC.dmap, m_rmch, m_fxch, m_bend);
    for (int k = 0; k < US_N; k++) if (us_used(k)) fprintf(f, " %d:%s", k + 1, us_name(k));
    fprintf(f, "\nfavs"); for (int i = 0; i < US_NFAV; i++) fprintf(f, " %d", us_fav[i]);
    fprintf(f, "\ntracks"); for (int t = 0; t < NTRK; t++) fprintf(f, " %d/%d/%d/%s/%.3f", S.trk[t].patch.engine, preset_of[t], seq_count(&Q, t), trk_snd(t), (double)S.trk[t].patch.gain);
    { uint32_t at, n = 0, c = 0; if (store_proj_find(&at, &n, &c) == 0) fprintf(f, "\nsaved %u %08X", n, c); }   /* (the saved project, byte for byte) */
    fprintf(f, "\n");
    fclose(f);
}
/* the project saved: SAVE on TRACKS, LAUNCH; SAVE again, PROJECT; KNOB 1: SAVE */
/* LAUNCH: COPY (key 9), then the pattern's key: what plays copied into it (SAVE held meanwhile) */
/* LAUNCH's keys: four white keys a track (1-4 DUST ... 13-16 PULSE), its scenes from ln_top; the first
 * four black keys those scenes; let go: launched; held, another tapped: copied there */
static int clip_key(int t, int r) { ln_top = r / 4 * 4; return white_key[4 * t + r - ln_top]; }
static int scene_key(int r) { static const int8_t BW[4] = { 0, 1, 2, 4 }; ln_top = r / 4 * 4; return white_key[BW[r - ln_top]] + 1; }
static void copy_into(int w)                    /* what plays (DUST's scene) copied into scene w; into itself: the project saved */
{
    int src = Q.t[0].cur;
    if (w == src) { save_project(1); return; }
    press(B_SAVE); wait_ms(300); int sk = scene_key(src); keydown(sk); wait_ms(100); tapkey(scene_key(w)); wait_ms(100); keyup(sk); wait_ms(100); release(B_SAVE);
}
/* to page pg of the button open, as the hand goes: SELECT to its family, PRESETS to it in the family */
static void walk_pg(int pg)
{
    int at, to, g = grp_at(sticky, trk, &at), h = grp_at(pg, trk, &to); if (g < 0 || h != g || !pg_shown(pg)) return;
    for (int i = 0; i < 12 && fam_of(g, at) != fam_of(g, to); i++) { turn(ENC_SELECT, fam_of(g, to) > fam_of(g, at) ? 1 : -1); wait_ms(80); grp_at(sticky, trk, &at); }
    for (int i = 0; i < 8 && sticky != pg; i++) { turn(ENC_PRESETS, to > at ? 1 : -1); wait_ms(80); if (grp_at(sticky, trk, &at) != g) return; }
}
static void open_pg(int b, int pg) { tap(b); wait_ms(150); walk_pg(pg); }
static void menu_to(int sec)                /* the menu open: SELECT to the section's family, PRESETS to it */
{
#define FAM_(x) ({ int f_ = (x); while (!HOME_FAM(f_)) f_--; f_; })
    for (int i = 0; i < 9 && FAM_(home_sec) != FAM_(sec); i++) { turn(ENC_SELECT, sec > home_sec ? 1 : -1); wait_ms(60); }
    if (sec != home_sec) { turn(ENC_PRESETS, sec - home_sec); wait_ms(60); }
}
static void open_menu(int sec)              /* HOME held: the menu; SELECT to a section (MIDI, DUCK... GLO's were) */
{
    press(B_HOME); wait_ms(900); release(B_HOME); wait_ms(100);
    menu_to(sec); wait_ms(150);
}
static void proj_key(int w)                 /* HOME's OPEN NEW SAVE keys gone: SAVE > PROJECT's knobs */
{
    if (sticky != PG_PROJ) { open_pg(B_SAVE, PG_PROJ); }
    turn(w == HK_SAVE ? ENC_KNOB1 : w == HK_NEW ? ENC_KNOB2 : ENC_KNOB3, 1);
}
static void proj_save_keys(void)
{
    if (sticky != PG_PROJ) { open_pg(B_SAVE, PG_PROJ); }   /* (SAVE = LAUNCH; SELECT: SONG, PROJECT) */
    turn(ENC_KNOB1, 1);
}
static void save_and_wait(void)
{
    /* (SAVE on TRACKS the SONG screen, SAVE there saves) */
    if (sticky != PG_TRACKS && sticky != PG_CLIPS && sticky != PG_SONG) { tap(B_HOME); wait_ms(80); }
    uint32_t m = msg_mark(); proj_save_keys();
    EXPECT(wait_msg(m, "SAVED", 4000), "SAVE > PROJECT > SAVE: no PROJECT SAVED");
    wait_saved(4000); wait_ms(300);
}

/* ---- the scenarios */
static void boot_wait(void) { for (int i = 0; i < 2000 && !tw_audio_on; i++) wait_ms(5); wait_ms(400); }

static void sc_boot(void)                     /* a blank FM-1: it starts, it plays, it saves, it comes back */
{
    boot_wait();
    EXPECT(tw_audio_on, "no sound started");
    shot("boot");                                         /* (the start's logo; no popup with the version after it) */
    EXPECT(splash_on, "the start: no logo");
    wait_ms(700); shot("boot-love"); wait_ms(500); shot("boot-beat");   /* (the heart, the wordmark, the tracks' colours; the beat) */
    for (int i = 0; i < 400 && splash_on; i++) wait_ms(10);
    wait_ms(100);
    EXPECT(!splash_on && !msg_live && !said_since(0, VERSION), "a popup at the start (none, unless something is wrong)");
    check_project_roundtrip("at the start");
    uint32_t m = msg_mark();
    tap(B_PLAY); double pk = peak_over(3000);
    printf("[%8.3f]    the demo plays: peak %.3f\n", tw_s(), pk);
    EXPECT(Q.playing && pk > 0.02, "PLAY: nothing heard (peak %.4f)", pk);   /* (0.05 -> 0.02: the demo peaked at 0.051, 0.0485 with its sampled drums at their right speed; this asks for sound, not a level) */
    shot("playing");
    tap(B_PLAY); wait_ms(800);
    EXPECT(!Q.playing, "PLAY again did not stop");
    proj_save_keys();                                     /* SAVE, SAVE, KNOB 1: the project written */
    EXPECT(wait_msg(m, "SAVED", 3000), "SAVE > PROJECT: no PROJECT SAVED");
    wait_saved(2000);
    check_project_roundtrip("after the save");
}
static void sc_reboot(void)                   /* after sc_boot's flash: the project comes back as it was */
{
    boot_wait();
    digest("boot-state.txt");
    EXPECT(proj_used != 0, "no project found after the restart");
    for (int k = 0; k < SMP_NUSR; k++) EXPECT(!pool.size[k] || smp_user_nz(k), "slot %d: nothing to play, its place still taken (%u)", k + 1, pool.size[k]);
    shot("reboot");
    check_project_roundtrip("after the restart");
}
static void sc_pages(void)                    /* every button's pages, each drawn */
{
    boot_wait();
    static const struct { int b; const char *n; int taps; } P[] = {
        { B_EDIT, "edit", 7 }, { B_ENV, "env", 3 }, { B_LFO, "lfo", 4 }, { B_FX, "fx", 8 }, { B_GLO, "glo", 6 },
        { B_SEL, "sel", 3 }, { B_ARP, "arp", 3 }, { B_SEQ, "seq", 3 }, { B_SAVE, "save", 2 } };
    for (unsigned i = 0; i < sizeof P / sizeof P[0]; i++) {
        for (int k = 0; k < P[i].taps; k++) {
            tap(P[i].b); wait_ms(300);
            char nm[64]; snprintf(nm, sizeof nm, "page-%s-%d", P[i].n, k + 1); shot(nm);
            for (int e = ENC_KNOB1; e <= ENC_KNOB4; e++) { turn(e, 3); turn(e, -3); }
        }
        tap(B_HOME); wait_ms(200);
    }
    hold(B_HOME, 900); shot("home-held");                 /* (the menu, open) */
    turn(ENC_SELECT, 1); wait_ms(300); shot("home-menu"); tap(B_HOME); wait_ms(300);
    for (int t = 0; t < 5; t++) { turn(ENC_ALGORITHM, 1); wait_ms(100); }
    EXPECT(trk == NTRK - 1, "ALGORITHM: not stopped on the last track (shown %d)", trk + 1);   /* (it no longer goes round) */
    turn(ENC_ALGORITHM, 1); wait_ms(100);
    EXPECT(trk == NTRK - 1, "ALGORITHM went round past the last track (shown %d)", trk + 1);
    for (int t = 0; t < 6; t++) { turn(ENC_ALGORITHM, -1); wait_ms(100); }
    EXPECT(trk == 0, "ALGORITHM: not stopped on the first track (shown %d)", trk + 1);
    for (int p = 0; p < 20; p++) turn(ENC_PRESETS, 1);
    shot("presets");
    check_project_roundtrip("after the pages");
}
static int preset_named(const char *n);
/* a factory sound on a track, DUST's too (what its MODEs start from: no list offers those) */
static void fact_on(int t, int i)
{
    preset_patch(&S, t, i);
    if (S.trk[t].patch.engine == ENG_SLICE) gb_patch_set(&S.trk[t].patch, SP_X0, gb_ev(&S.trk[t].patch, 0) ? 1 : 127);   /* (its MODE: SLICE, KIT on KIT 16) */
    snd_on(t, i, 0);
}
static void sc_instpages(void)                /* each track's sound pages, drawn: EDIT ENV LFO SEL ARP */
{
    boot_wait();
    static const struct { int b; const char *n; int taps; } P[] = {
        { B_EDIT, "edit", 6 }, { B_ENV, "env", 2 }, { B_LFO, "lfo", 3 }, { B_SEL, "sel", 2 }, { B_ARP, "arp", 2 } };
    for (int t = 0; t < NTRK; t++) {
        for (unsigned i = 0; i < sizeof P / sizeof P[0]; i++) {
            for (int k = 0; k < P[i].taps; k++) {
                tap(P[i].b); wait_ms(300);
                char nm[64]; snprintf(nm, sizeof nm, "t%d-%s-%d", t + 1, P[i].n, k + 1); shot(nm);
                if (k == 0) { turn(ENC_KNOB3, 2); wait_ms(100); snprintf(nm, sizeof nm, "t%d-%s-%d-turned", t + 1, P[i].n, k + 1); shot(nm); turn(ENC_KNOB3, -2); }
            }
            tap(B_HOME); wait_ms(200);
        }
        turn(ENC_ALGORITHM, 1); wait_ms(200);
    }
    /* the heart through a beat, playing */
    turn(ENC_ALGORITHM, -2); wait_ms(300); tap(B_EDIT); wait_ms(600); tap(B_PLAY);   /* (HALO) */
    for (int k = 0; k < 8; k++) { wait_ms(60); char nm[32]; snprintf(nm, sizeof nm, "heart-%d", k); shot(nm); }
    tap(B_PLAY); tap(B_HOME); wait_ms(200);
    /* and DUST on SLICE: its two pages */
    /* by its MODE, knob 1 of EDIT: SAMPLE -> SLICE (LOOP 16, a part of the loop on each key) -> KIT (a sound a key) */
    turn(ENC_ALGORITHM, -(NTRK - 1)); wait_ms(300); open_pg(B_EDIT, PG_OSC); wait_ms(300);
    turn(ENC_KNOB1, 1); wait_ms(300); tapkey(5); wait_ms(300); shot("slice-edit-1");
    EXPECT(S.trk[0].patch.engine == ENG_SLICE && preset_of[0] == preset_named("LOOP 16"), "MODE: not SLICE, LOOP 16");
    turn(ENC_KNOB2, -3); wait_ms(200);   /* SOURCE turned: the MODE stays (no slot of yours: the LOOP still) */
    EXPECT(dust_slice(&S.trk[0].patch) && gb_ev(&S.trk[0].patch, 0) == SLC_LOOP, "SLICE: SOURCE left SLICE (%d)", gb_ev(&S.trk[0].patch, 0));
    turn(ENC_KNOB1, 1); wait_ms(300); shot("kit-edit-1");
    EXPECT(S.trk[0].patch.engine == ENG_SLICE && preset_of[0] == preset_named("KIT 16"), "MODE: not KIT, KIT 16");
    turn(ENC_KNOB2, 3); wait_ms(200);
    EXPECT(dust_kit(&S.trk[0].patch) && gb_ev(&S.trk[0].patch, 0) == 0, "KIT: SOURCE left KIT (%d)", gb_ev(&S.trk[0].patch, 0));
    tapkey(4); wait_ms(300); shot("kit-played");
    turn(ENC_KNOB3, -20); turn(ENC_KNOB4, 12); wait_ms(300); shot("kit-volume");
    EXPECT(kvol[2] < 100 && kvol[0] == 100 && kpit[2] == 12 && kpit[0] == 0, "KIT: the played cell's VOLUME/PITCH not turned (%d %d)", kvol[2], kpit[2]);
    turn(ENC_PRESETS, 1); wait_ms(300); turn(ENC_KNOB1, 3); wait_ms(300); shot("kit-edit-2");
    EXPECT(kply[2] == 4 && kply[0] == 1, "KIT: the cell's PLAY not TOGGLE (%d)", kply[2]);
    tapkey(0); wait_ms(600); turn(ENC_KNOB1, 3); wait_ms(100);   /* (OPERA, full: TOGGLE) */
    tapkey(0); wait_ms(400); { double on = peak_over(120);
    tapkey(0); wait_ms(400); double off = peak_over(120);
    printf("[%8.3f]    KIT TOGGLE: %.4f held on, %.4f after the 2nd tap\n", tw_s(), on, off);
    EXPECT(on > 0.001 && off < on * 0.1, "KIT TOGGLE: not on after one tap, off after two (%.4f %.4f)", on, off); }
    tapkey(0); wait_ms(100); dust_mode(-1); wait_ms(300);   /* a TOGGLE on: stopped by another MODE */
    EXPECT(!ktog && dust_slice(&S.trk[0].patch), "MODE: KIT's TOGGLE left on (%x), or not SLICE", ktog);
    dust_mode(-1); wait_ms(300);
    EXPECT(S.trk[0].patch.engine == ENG_SAMPLE && preset_of[0] == preset_named("SOFT KEYS"), "MODE: not back to SAMPLE");
    tap(B_HOME); wait_ms(200);
}
/* core 2 lost once (TWIN_C1FAIL): started again, not left broken until a power-off */
static void sc_core2(void)
{
    boot_wait();
    tap(B_PLAY); wait_ms(3000);
    EXPECT(c1_lost, "core 2 was not lost (TWIN_C1FAIL unset?)");
    EXPECT(two, "core 2 not started again after it was lost");
    tap(B_PLAY);
}
/* a value set from the web editor: the FM-1 shows its page, on its track, the knob turned */
static void sc_follow(void)
{
    boot_wait(); wait_ms(3000);
    uint8_t rep[600]; uint32_t rn;
    uint8_t a[4] = { 1, SP_E2, 20, 0 };
    EXPECT(tw_ed(ED_SET, a, 4, rep, &rn, 2000) == ED_SET, "ED_SET not answered");
    wait_ms(300);
    EXPECT(trk == 1 && sticky == PG_OSC && hot_k == 1, "HALO's BRIGHT set: track %d, page %d, knob %d", trk, sticky, hot_k);
    shot("follow-bright");
    uint8_t b[4] = { 2, SP_E7, 1, 0 };                   /* ACID's SLIDE: its MORE page (EDIT 2), knob 4 (WAVE DRIVE PEDAL SLIDE) */
    EXPECT(tw_ed(ED_SET, b, 4, rep, &rn, 2000) == ED_SET, "ED_SET not answered");
    wait_ms(300);
    EXPECT(trk == 2 && sticky == PG_FILTER && hot_k == 3, "ACID's SLIDE set: track %d, page %d, knob %d", trk, sticky, hot_k);
    shot("follow-slide");
}
/* MENU > LOAD: each track's voices measured (the twin's clock: a step each read), the bars drawn */
static void sc_load(void)
{
    boot_wait();
    for (int i = 0; i < 400 && splash_on; i++) wait_ms(10);
    tap(B_PLAY); trk = 1; for (int k = 0; k < 4; k++) keydown(k * 2); wait_ms(2500);
    open_menu(HOME_LOAD); wait_ms(300);
    EXPECT(menu_on && home_sec == HOME_LOAD && V.page == UI_MENU, "MENU: no LOAD section (%d)", home_sec);
    for (int t = 0; t < 4; t++) load_trk[t] = (uint8_t)(t == 1 ? 34 : t == 2 ? 12 : t == 3 ? 6 : 8);   /* (the FM-1's own figures, for the picture) */
    load_mix = 22; load_avg = 71; load_max = 93; load_c2 = 38; wait_ms(120); shot("menu-load");
    turn(ENC_KNOB1, -1); wait_ms(150); EXPECT(!hs[HS_CORE2], "LOAD: KNOB 1 not 2ND CORE"); turn(ENC_KNOB1, 1); wait_ms(150);
    for (int k = 0; k < 4; k++) keyup(k * 2);
    for (int sec = 1; sec < HOME_NSEC; sec++) { char n[16]; snprintf(n, sizeof n, "menu-%d", sec); menu_to(sec); wait_ms(150); shot(n); }
    tap(B_HOME); wait_ms(200);
}
static void sc_record(void)                   /* REC: notes played go in; SEQ steps; undo; save and back */
{
    boot_wait();
    /* a new project takes on the steps (QUANT ON); the same chord played on 3 loops in a row is written once */
    {
        EXPECT(Q.t[trk].quant == 100, "a new project records as played, not on the steps (QUANT %d)", Q.t[trk].quant);
        int n0 = seq_count(&Q, trk);
        tap(B_PLAY); wait_ms(300); tap(B_REC); wait_ms(300);
        uint32_t len = (uint32_t)Q.t[trk].pat[Q.t[trk].cur].steps * SEQ_TPS;
        for (int pass = 0; pass < 3; pass++) {
            uint32_t loop = Q.tick / len;
            while (Q.tick / len == loop) wait_ms(1);          /* the loop's start */
            wait_ms(30 + pass * 9);                            /* (a little later each time, as a hand plays) */
            keydown(0); keydown(4); keydown(7); wait_ms(300); keyup(0); keyup(4); keyup(7); wait_ms(100);
        }
        tap(B_REC); wait_ms(300);
        int n1 = seq_count(&Q, trk);
        printf("[%8.3f]    a chord on 3 loops: %d events written\n", tw_s(), n1 - n0);
        EXPECT(n1 - n0 == 3, "the same chord on 3 loops: %d events (3)", n1 - n0);
        press(B_EDIT); tap(B_OCTD); release(B_EDIT); wait_ms(300);   /* (the take undone) */
        EXPECT(seq_count(&Q, trk) == n0, "the chord's take not undone (%d)", seq_count(&Q, trk));
        tap(B_PLAY); wait_ms(500);
    }
    /* SEQ held on the drums, KNOB 1 turns the sound shown: a step is written with that one */
    {
        int t0 = trk; trk = 3;
        tapkey(0); wait_ms(200);
        int played = last_chord[3][0], want = (played + 1) % 16, st = -1;
        for (int w = 0; w < 16 && st < 0; w++) if (!seq_step_has(&Q, 3, w, -1)) st = w;
        press(B_SEQ); wait_ms(300);
        turn(ENC_KNOB1, 1); wait_ms(200);
        tapkey(white_key[st]); wait_ms(200);
        release(B_SEQ); wait_ms(300);
        EXPECT(st >= 0 && seq_step_has(&Q, 3, st, want) && !seq_step_has(&Q, 3, st, played), "SEQ held, KNOB 1 to sound %d (played %d): step %d has %d / %d", want, played, st + 1, seq_step_has(&Q, 3, st, want), seq_step_has(&Q, 3, st, played));
        press(B_EDIT); tap(B_OCTD); release(B_EDIT); wait_ms(300);
        trk = t0;
    }
    tap(B_PLAY); wait_ms(500);
    tap(B_REC); wait_ms(300);
    for (int i = 0; i < 8; i++) { tapkey(i * 2); wait_ms(150); }
    tap(B_REC); wait_ms(300);
    int n = seq_count(&Q, trk);
    printf("[%8.3f]    recorded on track %d: %d events\n", tw_s(), trk + 1, n);
    EXPECT(n >= 8, "REC: the notes played are not in the pattern (%d)", n);
    press(B_EDIT); tap(B_OCTD); release(B_EDIT); wait_ms(300);   /* undo */
    int n2 = seq_count(&Q, trk);
    EXPECT(n2 < n, "EDIT + OCT-: nothing undone (%d -> %d)", n, n2);
    press(B_EDIT); tap(B_OCTU); release(B_EDIT); wait_ms(300);   /* redo */
    EXPECT(seq_count(&Q, trk) == n, "EDIT + OCT+: not redone (%d)", seq_count(&Q, trk));
    tap(B_PLAY); wait_ms(300);
    shot("recorded");
    /* REC held: it erases, and only that; held then let go early: nothing */
    {
        uint32_t m = msg_mark(); int n3 = seq_count(&Q, trk);
        hold(B_REC, 1000);
        EXPECT(!recording_armed && !Q.recording && seq_count(&Q, trk) == n3 && said_since(m, "ERASE CANCELLED"), "REC held 1 s: armed %d, recording %d, %d -> %d events", recording_armed, Q.recording, n3, seq_count(&Q, trk));
        tap(B_PLAY); wait_ms(300); m = msg_mark();
        press(B_REC); wait_ms(1200);
        EXPECT(!Q.recording && !recording_armed && said_since(m, "HOLD REC"), "REC held: recording started before the erase (%d %d)", Q.recording, recording_armed);
        wait_ms(1300); release(B_REC); wait_ms(200);
        EXPECT(seq_count(&Q, trk) == 0 && !Q.recording && !recording_armed && said_since(m, "CLIP ERASED"), "REC held 2.5 s: %d events left, recording %d, armed %d", seq_count(&Q, trk), Q.recording, recording_armed);
        press(B_EDIT); tap(B_OCTD); release(B_EDIT); wait_ms(300);   /* (undone: the take back) */
        EXPECT(seq_count(&Q, trk) == n3, "the erase not undone (%d of %d)", seq_count(&Q, trk), n3);
        tap(B_PLAY); wait_ms(300);
    }
    /* SAVE held: the launcher on the keys, a track a column of 4 (white keys), the scenes on black keys 1-4:
     * the clip playing full, the others faint (cued: blinking); a scene's key the same (launched full) */
    {
        int was = Q.playing; if (!was) { tap(B_PLAY); wait_ms(300); }
        press(B_SAVE); wait_ms(300);
        int grid = 1, scenes = 1, lit = 0;
        for (int w = 0; w < 16; w++) {
            int r = ln_top + w % 4; const seq_track *q = &Q.t[w / 4];
            int want = q->cur == r && !q->mute ? 4 : 1;
            if (q->cue || (q->next == r && q->next != q->cur)) continue;
            if (tw_lvl[14 + white_key[w]] != want) grid = 0;
            if (want == 4) lit++;
        }
        for (int b = 0; b < 4; b++) {
            int r = ln_top + b, at = 0, moving = 0;
            for (int t = 0; t < NTRK; t++) { at += Q.t[t].cur == r; moving |= Q.t[t].cue || Q.t[t].next != SEQ_NONE; }
            if (moving) continue;
            if (tw_lvl[15 + white_key[b < 3 ? b : 4]] != (at == NTRK ? 4 : 1)) scenes = 0;
            if (at == NTRK) scenes |= 2;
        }
        scenes = scenes == 3;
        wait_ms(1000); release(B_SAVE); wait_ms(300);   /* (held, not a tap: a tap opens LAUNCH) */
        if (!was) { tap(B_PLAY); wait_ms(300); }
        EXPECT(grid && scenes && lit > 0, "SAVE held: the launcher's lights (grid %d, scenes %d, clips playing lit %d)", grid, scenes, lit);
    }
    /* a track changed while recording: REC stops (the default); MENU > REC, TRACK KEEP: the take goes on there */
    {
        int t0 = trk; uint32_t m = msg_mark();
        EXPECT(!rec_keep, "REC KEEP is not off by default");
        tap(B_PLAY); wait_ms(300); tap(B_REC); wait_ms(300);
        EXPECT(Q.recording && Q.rec_trk == t0, "REC not on (%d)", Q.recording);
        turn(ENC_ALGORITHM, 1); wait_ms(200);
        EXPECT(trk != t0 && !Q.recording && said_since(m, "REC STOPPED"), "track changed: REC still on (%d)", Q.recording);
        turn(ENC_ALGORITHM, -1); wait_ms(200);
        tap(B_PLAY); wait_ms(300);
        /* on GLO's pages SELECT turns the pages (not the tempo: KNOB 1 is it, on TEMPO) */
        tap(B_GLO); wait_ms(150);
        { float bpm0 = Q.bpm; EXPECT(sticky == PG_MIX, "GLO: not MIX (%d)", sticky);   /* (MIX TEMPO MASTER GLUE COLOUR; MUTE: GLO held) */
          turn(ENC_SELECT, 1); wait_ms(150);
          EXPECT(sticky == PG_MUTE && Q.bpm == bpm0, "MIX: SELECT not on to MUTE (page %d, %.1f -> %.1f)", sticky, bpm0, Q.bpm);   /* (MIX > MUTE > TEMPO...) */
          turn(ENC_SELECT, 1); wait_ms(150);
          EXPECT(sticky == PG_TEMPO && Q.bpm == bpm0, "MUTE: SELECT not on to TEMPO (page %d, %.1f -> %.1f)", sticky, bpm0, Q.bpm);
          turn(ENC_SELECT, 10); wait_ms(150);
          EXPECT(sticky == PG_TEX1 && Q.bpm == bpm0, "SELECT: not on to GLO's last family, TEXTURE (%d)", sticky);
          turn(ENC_PRESETS, 1); wait_ms(150); EXPECT(sticky == PG_TEX2 && Q.bpm == bpm0, "TEXTURE, PRESETS: not RATE (%d)", sticky);
          turn(ENC_SELECT, -2); wait_ms(150);
          EXPECT(sticky == PG_TEMPO, "SELECT: not back to TEMPO (%d)", sticky);
          turn(ENC_KNOB1, 2); wait_ms(150);
          EXPECT(Q.bpm != bpm0, "TEMPO: KNOB 1 not the tempo"); turn(ENC_KNOB1, -2); wait_ms(150); }
        tap(B_HOME); wait_ms(200);
        open_menu(3);
        EXPECT(menu_on && home_sec == 3 && V.page == UI_MENU && V.knob[0].label, "MENU: no REC section (%d)", home_sec);
        shot("glo-rec");
        turn(ENC_KNOB1, 1); wait_ms(200);
        EXPECT(rec_keep == 1, "TRK CHG: not KEEP REC");
        tap(B_HOME); wait_ms(200);
        tap(B_PLAY); wait_ms(300); tap(B_REC); wait_ms(300); m = msg_mark();
        turn(ENC_ALGORITHM, 1); wait_ms(200);
        EXPECT(trk != t0 && Q.recording && Q.rec_trk == trk && said_since(m, TRK_NAME[trk]), "KEEP REC: the take did not go on there (rec %d on %d, track %d)", Q.recording, Q.rec_trk, trk);
        tap(B_REC); wait_ms(200); tap(B_PLAY); wait_ms(300);
        turn(ENC_ALGORITHM, -1); wait_ms(200);
        EXPECT(trk == t0, "back on the track (%d)", trk);
    }
    check_project_roundtrip("after recording");
    uint32_t m = msg_mark(); proj_save_keys();
    EXPECT(wait_msg(m, "SAVED", 3000), "no PROJECT SAVED");
    wait_saved(3000);
}
static void sc_powercut(void)                 /* the power cut during a save: the start after it finds a project */
{
    boot_wait();
    tap(B_PLAY); wait_ms(300); tap(B_REC); for (int i = 0; i < 6; i++) tapkey(3 + i); tap(B_REC); tap(B_PLAY);
    proj_save_keys();
    for (int i = 0; i < 400 && !saving; i++) wait_ms(1);
    uint64_t t0 = tw_ns;
    double at = (double)(tw_rnd() % 9000) / 10.0;          /* somewhere in the save (~0.7 s: 13 erases, the pages, the reading back) */
    wait_until(t0 + (uint64_t)(at * 1e6));
    printf("[%8.3f]    POWER CUT (%.1f ms into the save; saving %d, an operation under way: %d)\n", tw_s(), at, saving, tw_flash_busy_now());
    tw_flash_cut();
    twin_end(0);
}
/* 8 loops of 8 bars on every track, each its own sound, all kept. The sequencer full to its
 * limits: 40 patterns of 128 steps, 128 notes each (played: off the grid, every velocity and length, conditions,
 * ratchets), 32 locks each, each pattern its own sound, a full song; saved, opened again, the same byte for byte */
static void fill_max(void)
{
    for (int t = 0; t < NTRK; t++) for (int i = 0; i < SEQ_NPAT; i++) {
        seq_pat *pt = &Q.t[t].pat[i];
        pt->steps = SEQ_MAXSTEPS; uint32_t tick = 0;
        int full = i < 8 && seq_room(&Q, pt, SEQ_PATEV, SEQ_POOLLK / 32);   /* (the pool holds 8 full patterns a track) */
        for (int e = 0; full && e < SEQ_PATEV; e++) {
            seq_ev *v = &pt->ev[e];
            tick += tw_rnd() % 95u; if (tick > (uint32_t)SEQ_MAXSTEPS * SEQ_TPS - 1u) tick = (uint32_t)SEQ_MAXSTEPS * SEQ_TPS - 1u;
            v->tick = (uint16_t)tick; v->len = (uint16_t)(1u + tw_rnd() % 3000u); v->note = (uint8_t)(tw_rnd() % 128u); v->vel = (uint8_t)(1u + tw_rnd() % 127u);
            v->cond = (uint8_t)(tw_rnd() % 3u ? SEQ_ALWAYS : SEQ_CHANCE + 1u + tw_rnd() % 9u); v->ratchet = (uint8_t)((1u + tw_rnd() % 4u) | (tw_rnd() % 4u == 0 ? 0x10u : 0u));
        }
        pt->n = full ? SEQ_PATEV : 0;
        pt->nlock = full ? SEQ_POOLLK / 32 : 0;
        for (int l = 0; l < pt->nlock; l++) { pt->lk[l].step = (uint8_t)(l * 4); pt->lk[l].param = (uint8_t)(tw_rnd() % 48u); pt->lk[l].value = (uint8_t)tw_rnd(); }
        float own[GB_NPARAM]; for (int k = 0; k < GB_NPARAM; k++) own[k] = (float)(tw_rnd() % 256u) / 255.0f;
        if (i != Q.t[t].cur) ps_take(&PS, t, i, &S.trk[t].patch, own, is_drum(t) ? KT_BASE : -1);   /* (PULSE: always on a kit) */
    }
    Q.song_n = SEQ_SONG; Q.song_len = 8u * SEQ_SONG;
    for (int i = 0; i < SEQ_SONG; i++) { Q.song[i].bar = (uint16_t)(i * 8); Q.song[i].mute = (uint8_t)(tw_rnd() & 31u); for (int t = 0; t < SEQ_NTRK; t++) Q.song[i].pat[t] = (uint8_t)(tw_rnd() % SEQ_NPAT); }
    if (Q.hist) Q.hist->n_undo = Q.hist->n_redo = 0;
    for (int t = 0; t < NTRK; t++) commit_trk(t);         /* (as it is now, saved: what a save writes) */
}
static void sc_bigproj(void)
{
    boot_wait(); wait_ms(3000);
    fill_max();
    uint32_t c0, n0 = proj_measure(&c0);
    printf("[%8.3f]    the fullest project: %u bytes, %u %% of its place (%u)\n", tw_s(), n0, n0 * 100u / STORE_PMAX, STORE_PMAX);
    EXPECT(n0 <= STORE_PMAX, "the fullest project does not fit (%u > %u)", n0, STORE_PMAX);
    uint32_t m = msg_mark(); double t0 = tw_s(); save_project(1);
    EXPECT(wait_msg(m, "PROJECT SAVED", 20000), "the fullest project: no PROJECT SAVED");
    printf("[%8.3f]    saved in %.2f s\n", tw_s(), tw_s() - t0);
    uint32_t at, n1 = 0, c1 = 0;
    EXPECT(store_proj_find(&at, &n1, &c1) == 0 && n1 == n0 && c1 == c0, "the flash does not hold it (%u %08X, %u %08X)", n1, c1, n0, c0);
    load_project(); wait_ms(300);
    uint32_t c2, n2 = proj_measure(&c2);
    EXPECT(n2 == n0 && c2 == c0, "opened again, it is not the same (%u %08X, %u %08X)", n2, c2, n0, c0);
    check_project_roundtrip("the fullest project");
    /* changed while it is being written: written again, from what it is then */
    fill_max(); uint32_t c3; proj_measure(&c3);
    m = msg_mark(); save_project(1); for (int i = 0; i < 300 && !store_proj_given(); i++) wait_ms(1);   /* (no erase first, the writing starts at once) */
    Q.t[2].pat[5].ev[7].vel ^= 1u; uint32_t c4, n4 = proj_measure(&c4);
    EXPECT(wait_msg(m, "SAVING AGAIN", 20000), "changed during its save: not written again");
    EXPECT(wait_msg(m, "PROJECT SAVED", 30000), "changed during its save: no PROJECT SAVED after");
    wait_saved(20000);
    EXPECT(store_proj_find(&at, &n1, &c1) == 0 && n1 == n4 && c1 == c4 && c1 != c3, "the save kept is not the project as it is now");
    /* the editor: the fullest project read from the flash, written back through it, opened */
    static uint8_t file[STORE_PMAX]; uint8_t raw[700], rep[700]; uint32_t rn, flen = 0, total = 1, crc = 0;
    for (uint32_t off = 0; off < total; ) {
        raw[0] = 0; raw[1] = 0; raw[2] = (uint8_t)off; raw[3] = (uint8_t)(off >> 8); raw[4] = (uint8_t)(off >> 16); raw[5] = 0; raw[6] = 128; raw[7] = 1;
        int r = tw_ed_busy(ED_READ, raw, 8, rep, &rn, 2000);
        EXPECT(r == ED_READ, "READ at %u: %d", off, r); if (r != ED_READ) return;
        total = rep[6] | rep[7] << 8 | rep[8] << 16 | (uint32_t)rep[9] << 24; crc = rep[10] | rep[11] << 8 | rep[12] << 16 | (uint32_t)rep[13] << 24;
        memcpy(file + off, rep + 14, rn - 14); off += rn - 14; flen = off;
        if (rn == 14) break;
    }
    EXPECT(flen == n4 && crc32_ieee(0, file, flen) == crc && crc == c4, "the editor's read of the fullest project (%u of %u)", flen, n4);
    file[100] ^= 0;                                       /* (as it is) */
    raw[0] = 0; raw[1] = 0; raw[2] = (uint8_t)flen; raw[3] = (uint8_t)(flen >> 8); raw[4] = (uint8_t)(flen >> 16); raw[5] = 0;
    EXPECT(tw_ed_busy(ED_WBEGIN, raw, 6, rep, &rn, 2000) == ED_WBEGIN, "WBEGIN (the fullest)");
    for (uint32_t off = 0; off < flen; off += 384) {
        uint32_t k = flen - off < 384 ? flen - off : 384;
        raw[0] = (uint8_t)off; raw[1] = (uint8_t)(off >> 8); raw[2] = (uint8_t)(off >> 16); raw[3] = 0; memcpy(raw + 4, file + off, k);
        if (tw_ed_busy(ED_WDATA, raw, 4 + k, rep, &rn, 2000) != ED_WDATA) { EXPECT(0, "WDATA %u (the fullest)", off); return; }
    }
    m = msg_mark();
    raw[0] = (uint8_t)crc; raw[1] = (uint8_t)(crc >> 8); raw[2] = (uint8_t)(crc >> 16); raw[3] = (uint8_t)(crc >> 24);
    EXPECT(tw_ed_busy(ED_WEND, raw, 4, rep, &rn, 3000) == ED_WEND, "WEND (the fullest)");
    EXPECT(wait_msg(m, "PROJECT RECEIVED", 20000), "the fullest from the editor: no PROJECT RECEIVED");
    uint32_t c5, n5 = proj_measure(&c5);
    EXPECT(n5 == n4 && c5 == c4, "the fullest from the editor, opened: not the same");
    /* a damaged file from the editor: refused, the project kept */
    file[40] ^= 0xFF;
    raw[0] = 0; raw[1] = 0; raw[2] = (uint8_t)flen; raw[3] = (uint8_t)(flen >> 8); raw[4] = (uint8_t)(flen >> 16); raw[5] = 0;
    tw_ed_busy(ED_WBEGIN, raw, 6, rep, &rn, 2000);
    for (uint32_t off = 0; off < flen; off += 384) {
        uint32_t k = flen - off < 384 ? flen - off : 384;
        raw[0] = (uint8_t)off; raw[1] = (uint8_t)(off >> 8); raw[2] = (uint8_t)(off >> 16); raw[3] = 0; memcpy(raw + 4, file + off, k);
        tw_ed_busy(ED_WDATA, raw, 4 + k, rep, &rn, 2000);
    }
    uint32_t cbad = c4;                                   /* (the file changed on the way: its CRC is not the one sent) */
    raw[0] = (uint8_t)cbad; raw[1] = (uint8_t)(cbad >> 8); raw[2] = (uint8_t)(cbad >> 16); raw[3] = (uint8_t)(cbad >> 24);
    int r = tw_ed_busy(ED_WEND, raw, 4, rep, &rn, 3000); wait_saved(20000); wait_ms(500);
    EXPECT(store_proj_find(&at, &n1, &c1) == 0 && n1 == n4 && c1 == c4, "a damaged file from the editor replaced the project (%d)", r);
}
static void sc_bigcut(void)                   /* the power cut during the save of the fullest project */
{
    boot_wait(); wait_ms(3000);
    fill_max();
    save_project(1);
    for (int i = 0; i < 400 && !saving; i++) wait_ms(1);
    uint64_t t0 = tw_ns;
    double at = (double)(tw_rnd() % 16000) / 10.0;        /* somewhere in the save (~1.4 s: 13 erases, 200 writes, the reading back) */
    wait_until(t0 + (uint64_t)(at * 1e6));
    printf("[%8.3f]    POWER CUT (%.1f ms into the save; saving %d, an operation under way: %d)\n", tw_s(), at, saving, tw_flash_busy_now());
    tw_flash_cut();
    twin_end(0);
}
static void sc_after_cut(void)
{
    boot_wait();
    EXPECT(tw_audio_on, "no start after the cut");
    EXPECT(proj_used != 0, "no project after the cut");
    int ev = 0; for (int t = 0; t < NTRK; t++) ev += seq_count(&Q, t);
    EXPECT(ev > 0, "after the cut: the project came back empty (the one before it, or the one saved, expected)");
    check_project_roundtrip("after the cut");
    shot("after-cut");
}
/* a user slot as the editor sends it: the bank's first sound */
static uint8_t tw_slot[0x14000];
static uint32_t make_slot(void)
{
    memset(tw_slot, 0xFF, sizeof tw_slot);
    memcpy(tw_slot, "FSMP", 4); tw_slot[4] = 2; tw_slot[5] = 0; tw_slot[6] = 1; memcpy(tw_slot + 8, "TWIN\0\0\0\0", 8);
    smp_zone z = *smp_zone_at(smp_set_at(0)->z0); if (z.n > 102400u) { z.n = 102400u; if (z.le >= z.n) z.le = z.ls = z.n - 1u; }
    uint32_t nb = smp_bytes(z.n);
    memcpy(tw_slot + 512, smp_data() + z.off, nb); z.off = 0; z.lo = 0; z.hi = 127;
    memcpy(tw_slot + 32, &z, 28);
    uint32_t len = nb; tw_slot[16] = (uint8_t)len; tw_slot[17] = (uint8_t)(len >> 8); tw_slot[18] = (uint8_t)(len >> 16); tw_slot[19] = 0;
    uint32_t c = crc32_ieee(0, tw_slot + 512, len);
    tw_slot[20] = (uint8_t)c; tw_slot[21] = (uint8_t)(c >> 8); tw_slot[22] = (uint8_t)(c >> 16); tw_slot[23] = (uint8_t)(c >> 24);
    return len;
}
static void sc_dswing(void)                   /* PULSE SEQ > SWING: a sound's own swing; 7 velocity notches */
{
    boot_wait();
    while (!is_drum(trk)) { turn(ENC_ALGORITHM, 1); wait_ms(200); }
    open_pg(B_SEQ, PG_GRID);
    EXPECT(sticky == PG_GRID, "PULSE SEQ: not GRID (%d)", sticky);
    turn(ENC_SELECT, 1); wait_ms(200); turn(ENC_SELECT, 1); wait_ms(200);
    EXPECT(sticky == PG_GROOVE, "PULSE SEQ + SELECT x2: not SWING (%d)", sticky);
    EXPECT(!strcmp(V.knob[1].value, "AUTO"), "a sound's swing: not AUTO at first");
    turn(ENC_KNOB1, 2); wait_ms(150);
    int n = last_note & 15;
    turn(ENC_KNOB2, 1); wait_ms(150);
    EXPECT(Q.nsw[n] == 1, "KNOB 2 from AUTO: not 0 (%d)", Q.nsw[n]);
    turn(ENC_KNOB2, 15); wait_ms(150);
    EXPECT(Q.nsw[n] > 20 && Q.nsw_trk == trk, "KNOB 2: the sound's swing %d (track %d)", Q.nsw[n], Q.nsw_trk);
    shot("dswing");
    turn(ENC_KNOB2, -60); wait_ms(150);
    EXPECT(Q.nsw[n] == 0, "KNOB 2 all the way down: not AUTO (%d)", Q.nsw[n]);
    turn(ENC_KNOB2, 10); wait_ms(150);
    /* the GRID's LEVEL: OFF then 7 notches */
    tap(B_SEQ); wait_ms(200); EXPECT(sticky == PG_GROOVE, "SEQ again: not where it was (%d)", sticky);
    turn(ENC_SELECT, -2); wait_ms(200);
    EXPECT(sticky == PG_GRID, "SELECT back: not GRID (%d)", sticky);
    int seen = 0, last = -1;
    for (int i = 0; i < 9; i++) { turn(ENC_KNOB3, 1); wait_ms(120); int v = 0; if (seq_hit_get(&Q, trk, dg_cur, last_note & 15, &v, 0) && v != last) { seen++; last = v; } }
    EXPECT(seen == 7 && last == 127, "GRID LEVEL: %d notches, the last %d", seen, last);
    shot("dswing-level");
}
static void sc_patlen(void)                   /* the pattern's length: SEQ, SELECT -> PATTERN, KNOB 1 LEN */
{
    boot_wait();
    for (int t = 0; t < NTRK; t++) {
        open_pg(B_SEQ, is_drum(trk) ? PG_GRID : PG_NOTES);
        EXPECT(sticky == PG_NOTES || sticky == PG_GRID, "track %d: SEQ is not NOTES/GRID (%d)", t + 1, sticky);
        turn(ENC_SELECT, sticky == PG_NOTES ? 2 : 1); wait_ms(200);
        EXPECT(sticky == PG_PAT, "track %d: SEQ + SELECT is not PATTERN (%d)", t + 1, sticky);
        int was = Q.t[trk].pat[Q.t[trk].cur].steps;
        turn(ENC_KNOB1, -4); wait_ms(200);
        char nm[24]; snprintf(nm, sizeof nm, "patlen-%d", t + 1); shot(nm);
        EXPECT(Q.t[trk].pat[Q.t[trk].cur].steps != was, "track %d: LEN did not change (%d)", t + 1, was);
        tap(B_HOME); wait_ms(200); turn(ENC_ALGORITHM, 1); wait_ms(300);
    }
}
/* SEQ held: SELECT walks the blocks of 16 steps (1-16 .. 49-64), bounded by the length; the tempo stays */
static void sc_seqblocks(void)
{
    boot_wait();
    for (int t = 0; t < 2; t++) {                    /* a synth track, then PULSE */
        if (t) { while (!is_drum(trk)) { turn(ENC_ALGORITHM, 1); wait_ms(200); } }
        seq_set_len(&Q, trk, 64); page = 0; float bpm = Q.bpm;
        press(B_SEQ); wait_ms(200);
        turn(ENC_SELECT, 1); wait_ms(150);
        EXPECT(page == 1, "track %d: SEQ + SELECT is not 17-32 (%d)", trk + 1, page);
        turn(ENC_SELECT, 5); wait_ms(150);
        EXPECT(page == 3, "track %d: not bounded at 49-64 (%d)", trk + 1, page);
        shot(t ? "seqblocks-drums-49" : "seqblocks-49");
        turn(ENC_SELECT, -1); wait_ms(150);
        EXPECT(page == 2, "track %d: SELECT back is not 33-48 (%d)", trk + 1, page);
        tapkey(0); wait_ms(150);
        EXPECT(t || seq_step_get(&Q, trk, 32, 0, 0, 0), "track %d: key 1 did not place step 33", trk + 1);
        shot(t ? "seqblocks-drums-33" : "seqblocks-33");
        EXPECT(Q.bpm == bpm, "SEQ + SELECT changed the tempo");
        release(B_SEQ); wait_ms(200);
        seq_set_len(&Q, trk, 40); page = 0;
        press(B_SEQ); wait_ms(200); turn(ENC_SELECT, 6); wait_ms(150);
        EXPECT(page == 2, "track %d: 40 steps, not bounded at 33-48 (%d)", trk + 1, page);
        turn(ENC_SELECT, -6); wait_ms(150);
        EXPECT(page == 0, "track %d: not bounded at 1-16 (%d)", trk + 1, page);
        release(B_SEQ); wait_ms(300);
    }
}
/* a KIT of yours sent by the editor with its cells' sheet: their names on the screen, their settings taken */
static void kit_sent(void)
{
    uint32_t len = make_slot(); smp_zone z; memcpy(&z, tw_slot + 32, 28);
    uint32_t g = z.n / 256u / 16u, n = g * 256u; EXPECT(g > 0, "the sound sent is too short for 16 cells (%u)", z.n);
    for (int c = 0; c < 16; c++) { smp_zone a = z; a.n = n; a.off = (uint32_t)c * g * SMP_GRP; a.ls = a.le = n - 1u; a.looped = 0; a.lo = a.hi = (uint8_t)(36 + c); memcpy(tw_slot + 32 + 28 * c, &a, 28); }
    tw_slot[6] = 16; memcpy(tw_slot + 24, "KCEL", 4);
    static const char *NM[16] = { "KICK", "SNARE", "GABBER", "WWWWWW", "", "VOX" };
    uint8_t *sh = tw_slot + 512 + len; memset(sh, 0, 160);
    for (int c = 0; c < 16; c++) { uint8_t *q = sh + 10 * c; if (c < 6 && NM[c]) memcpy(q, NM[c], strlen(NM[c])); q[6] = (uint8_t)(100 - c); q[7] = (uint8_t)(int8_t)(c - 8); q[8] = (uint8_t)(127 - c); q[9] = (uint8_t)(1 + c % 4); }
    len += 160; tw_slot[16] = (uint8_t)len; tw_slot[17] = (uint8_t)(len >> 8); tw_slot[18] = (uint8_t)(len >> 16);
    smp_user_scan(0, tw_slot, 512u + len); wait_ms(300);
}
static void sc_kitsheet(void)
{
    boot_wait(); kit_sent();
    tap(B_EDIT); wait_ms(300); turn(ENC_KNOB1, 2); wait_ms(300);
    EXPECT(dust_kit(&S.trk[0].patch), "DUST not on KIT");
    /* MODE to KIT lands on the kit of yours, its sheet taken, not NONE */
    EXPECT(gb_ev(&S.trk[0].patch, 0) == 1 && kply[3] == 4, "MODE KIT: not on the kit of yours (%d)", gb_ev(&S.trk[0].patch, 0));
    turn(ENC_KNOB2, 1); wait_ms(300);
    EXPECT(gb_ev(&S.trk[0].patch, 0) == 1, "KIT: SOURCE not the slot (%d)", gb_ev(&S.trk[0].patch, 0));
    EXPECT(kvol[0] == 100 && kvol[5] == 95 && kpit[0] == -8 && kpit[15] == 7 && kdec[3] == 124 && kply[2] == 3 && kply[3] == 4, "the sheet not taken (%d %d %d %d %d %d)", kvol[5], kpit[0], kpit[15], kdec[3], kply[2], kply[3]);
    tapkey(1); wait_ms(300); shot("kitsheet");
    turn(ENC_KNOB2, -1); wait_ms(300);       /* the factory KIT: as it was (the cells kept, the names its own) */
    EXPECT(gb_ev(&S.trk[0].patch, 0) == 0 && dust_kit(&S.trk[0].patch), "KIT: back to the factory KIT (%d)", gb_ev(&S.trk[0].patch, 0));
    /* SOUNDS' KITS SLICES SAMPLES list your slots; chosen from SAMPLE: KIT on it */
    fact_on(0, preset_named("SOFT KEYS")); wait_ms(200);
    { int16_t o[16]; sb_list(0, SB_SMP, 0, o); EXPECT(o[0] == SM_BASE && sb_cat_ok(SB_SMP) && !sb_cat_ok(SB_SMP + 1) && !sb_cat_ok(SB_SMP + 2) && !sb_cat_ok(SB_FACT), "KITS: the kit not listed (%d), an empty SLICES/SAMPLES, or FACTORY on DUST", o[0]); }
    choose_preset(1); wait_ms(300);
    EXPECT(dust_kit(&S.trk[0].patch) && gb_ev(&S.trk[0].patch, 0) == 1 && preset_of[0] == SM_BASE && kply[3] == 4, "PRESETS: not KIT on the slot (%d %d)", gb_ev(&S.trk[0].patch, 0), preset_of[0]);
    shot("kitsheet-sounds");
    { float g = S.trk[0].patch.gain; save_project(0); wait_saved(5000); load_project(); wait_ms(300);
      EXPECT(preset_of[0] == SM_BASE && dust_kit(&S.trk[0].patch) && S.trk[0].patch.gain == g, "the KIT after the project opened: sound %d, level %.3f (%.3f)", preset_of[0], (double)S.trk[0].patch.gain, (double)g); }
}
/* SEQ on DUST's KIT: PULSE's GRID, a sound a row by its name; NOTES after it; gone with the KIT */
static void sc_dustgrid(void)
{
    boot_wait(); new_project(0); wait_ms(200); kit_sent(); trk = 0;
    tap(B_SEQ); wait_ms(200); EXPECT(sticky == PG_NOTES, "SEQ on SAMPLE: page %d, not NOTES", sticky);
    tap(B_EDIT); wait_ms(300); turn(ENC_KNOB1, 2); wait_ms(300); EXPECT(kit_on(0) && gb_ev(&S.trk[0].patch, 0) == 1, "not the kit sent");
    grp_last[grp_of(BTN_SEQ, 0)] = 0; tap(B_SEQ); wait_ms(300);
    EXPECT(sticky == PG_GRID && V.page == UI_DRUMS && V.drum_n == 16 && !strcmp(V.knob[0].label, "SOUND") && !strcmp(V.knob[3].label, "PROB"), "SEQ on KIT: page %d, %d rows, %s", sticky, V.drum_n, V.knob[0].label);
    tapkey(DB_KEY[4]); wait_ms(60);
    tapkey(DB_KEY[0]); wait_ms(100); EXPECT(last_notes[0] == 60 && !strcmp(V.cell, "KICK") && !strcmp(V.knob[0].value, "KICK"), "1st black key: %d %s", last_notes[0], V.cell);
    for (int i = 0; i < 16; i += 4) { tapkey(white_key[i]); wait_ms(60); }
    tapkey(DB_KEY[1]); wait_ms(100); EXPECT(!strcmp(V.cell, "SNARE"), "2nd black key: %s", V.cell);
    tapkey(white_key[4]); wait_ms(60); tapkey(white_key[12]); wait_ms(60);
    tapkey(DB_KEY[2]); wait_ms(60); for (int i = 2; i < 16; i += 4) { tapkey(white_key[i]); wait_ms(60); }
    EXPECT(seq_count(&Q, 0) == 10 && seq_step_has(&Q, 0, 4, 60) && seq_step_has(&Q, 0, 4, 61) && seq_step_has(&Q, 0, 2, 62), "the white keys: %d notes, not 10", seq_count(&Q, 0));
    EXPECT(V.drum_row[0] == 0x1111 && V.drum_row[1] == 0x1010 && V.drum_row[2] == 0x4444, "rows %x %x %x", V.drum_row[0], V.drum_row[1], V.drum_row[2]);
    tapkey(DB_KEY[1]); wait_ms(1700); shot("dustgrid");
    tapkey(DB_KEY[0]); wait_ms(60); tapkey(DB_KEY[0]); wait_ms(60); EXPECT(last_notes[0] == 71, "the 1st black key again: %d, not the 12th sound", last_notes[0]);
    tapkey(DB_KEY[8]); tapkey(DB_KEY[8]); wait_ms(60); EXPECT(last_notes[0] == 68, "the 9th black key twice: %d", last_notes[0]);
    tapkey(DB_KEY[1]); wait_ms(60); turn(ENC_KNOB1, -2); wait_ms(100); EXPECT(last_notes[0] == 75, "KNOB 1 goes round: %d", last_notes[0]);
    /* a TOGGLE sound picked with KNOB 1: once through, not left on */
    tapkey(DB_KEY[2]); wait_ms(60); turn(ENC_KNOB1, 1); wait_ms(100); EXPECT(last_notes[0] == 63 && kply[3] == 4 && !ktog, "KNOB 1 on a TOGGLE: %d, on %x", last_notes[0], ktog);
    /* a note an octave of pads up is the same sound: seen on its row, taken off there */
    seq_add(&Q, 0, 7 * SEQ_TPS, SEQ_TPS, 76, 100); tapkey(DB_KEY[0]); wait_ms(100); EXPECT(V.drum_row[0] == 0x1191, "note 76: row 1 %x", V.drum_row[0]);
    tapkey(white_key[7]); wait_ms(100); EXPECT(!seq_step_has(&Q, 0, 7, -1) && V.drum_row[0] == 0x1111, "note 76 not taken off");
    tapkey(white_key[8]); wait_ms(60); EXPECT(!seq_step_has(&Q, 0, 8, 60), "step 9 not cleared");
    /* FORCE, PROB, the sheet; a step's DECAY goes with its only sound */
    tapkey(white_key[7]); wait_ms(60); turn(ENC_KNOB3, -4); wait_ms(100); { int v = 0; seq_hit_get(&Q, 0, 7, 60, &v, 0); EXPECT(v == DG_LV[0], "FORCE: %d", v); }
    dec_put(7, 40); int dk = DEC_K[0][ENG_SLICE];
    press(B_OCTU); wait_ms(600); release(B_OCTU); wait_ms(100); EXPECT(dg_sheet, "OCT+ held: no sheet");
    turn(ENC_KNOB1, 2); turn(ENC_KNOB2, 2); wait_ms(100); EXPECT(dg_cur == 9 && seq_step_has(&Q, 0, 9, 60) && seq_lock_get(&Q, 0, 9, dk) == 40 && seq_lock_get(&Q, 0, 7, dk) < 0, "MOVE: step %d, DECAY %d %d", dg_cur + 1, seq_lock_get(&Q, 0, 9, dk), seq_lock_get(&Q, 0, 7, dk));
    turn(ENC_KNOB1, 1); tap(B_OCTU); wait_ms(100); EXPECT(dg_cur == 10 && seq_step_has(&Q, 0, 9, 60) && seq_step_has(&Q, 0, 10, 60), "COPY: step %d", dg_cur + 1);
    turn(ENC_KNOB1, 2); tap(B_OCTU); wait_ms(100); EXPECT(!dg_sheet && !seq_step_has(&Q, 0, 10, 60) && seq_step_has(&Q, 0, 10, 62), "DELETE");
    tapkey(white_key[9]); wait_ms(100); EXPECT(seq_lock_get(&Q, 0, 9, dk) < 0, "the hit taken off left its DECAY");
    EXPECT(seq_count(&Q, 0) == 9, "%d notes, not 9", seq_count(&Q, 0));
    /* PRESETS: NOTES, by the sounds' names; DECAY, PATTERN, and back */
    turn(ENC_PRESETS, 1); wait_ms(200); EXPECT(sticky == PG_NOTES, "PRESETS after GRID: %d", sticky);
    ne_step = 4; ne_sub = 1; wait_ms(1700); EXPECT(V.nr_kit && !strcmp(V.knob[1].value, "SNARE"), "NOTES: %s", V.knob[1].value); shot("dustgrid-notes");
    turn(ENC_SELECT, 1); wait_ms(100); EXPECT(sticky == PG_NOTES2, "SELECT after NOTES: %d", sticky); turn(ENC_SELECT, 1); wait_ms(100); EXPECT(sticky == PG_PAT, "then %d", sticky);
    turn(ENC_SELECT, -3); wait_ms(100); EXPECT(sticky == PG_GRID, "back: %d", sticky);
    /* the other tracks: the notes' page of each, and back */
    turn(ENC_ALGORITHM, 1); wait_ms(100); EXPECT(trk == 1 && sticky == PG_NOTES, "HALO: %d", sticky); turn(ENC_ALGORITHM, 2); wait_ms(100); EXPECT(trk == 3 && sticky == PG_GRID, "PULSE: %d", sticky);
    turn(ENC_ALGORITHM, -3); wait_ms(100); EXPECT(!trk && sticky == PG_GRID, "DUST again: %d", sticky);
    /* recording: the keys play and are written, seen on the grid */
    tapkey(DB_KEY[0]); wait_ms(60); tap(B_REC); wait_ms(60); EXPECT(!grid_on(), "REC armed: the keys still write"); tap(B_REC); wait_ms(60);
    tap(B_PLAY); wait_ms(700); shot("dustgrid-play"); tap(B_PLAY); wait_ms(100);
    /* the first white keys only in a kit of fewer sounds; the MODE turned away: NOTES */
    dust_mode(-1); wait_ms(200); EXPECT(!kit_on(0) && sticky == PG_NOTES && V.page == UI_NOTES && !V.nr_kit, "off KIT: page %d", sticky);
}
/* DUST's MODE kept: a break of yours (2 zones, as the editor sends
 * one) on SLICE stays SLICE; SOURCE turned on SLICE and KIT stays in its MODE; MODE keeps the slot; the MODE saved with the sound */
static void sc_dustmodes(void)
{
    boot_wait();
    uint32_t len = make_slot(); smp_zone z; memcpy(&z, tw_slot + 32, 28);
    smp_zone a = z, b = z; a.n = b.n = z.n / 512u * 256u; a.ls = a.le = b.ls = b.le = a.n - 1u; a.looped = b.looped = 0; b.off = smp_bytes(a.n); a.lo = a.hi = 60; b.lo = b.hi = 61;
    memcpy(tw_slot + 32, &a, 28); memcpy(tw_slot + 60, &b, 28); tw_slot[6] = 2;
    smp_user_scan(0, tw_slot, 512u + len); wait_ms(300);
    gb_patch *q = &S.trk[0].patch; trk = 0;
    EXPECT(smp_user_nz(0) == 2, "the break: not 2 zones (%d)", smp_user_nz(0));
    fact_on(0, preset_named("USR SLICE")); gb_patch_set(q, SP_E0, 1); base[0][SP_E0] = q->p[SP_E0];   /* (as the editor sends a break) */
    tap(B_EDIT); wait_ms(300); tapkey(1); wait_ms(300); shot("break-slice");
    EXPECT(dust_slice(q), "a break of yours: not SLICE");
    turn(ENC_KNOB2, 1); wait_ms(200); EXPECT(dust_slice(q) && gb_ev(q, 0) == SLC_LOOP, "SLICE: SOURCE + not the LOOP (%d)", gb_ev(q, 0));
    turn(ENC_KNOB2, -1); wait_ms(200); EXPECT(dust_slice(q) && gb_ev(q, 0) == 1, "SLICE: SOURCE - not the break (%d)", gb_ev(q, 0));
    turn(ENC_KNOB2, -1); wait_ms(200); EXPECT(dust_slice(q) && gb_ev(q, 0) == 1, "SLICE: SOURCE went to the KIT (%d)", gb_ev(q, 0));
    dust_mode(1); wait_ms(300); shot("break-kit");
    EXPECT(dust_kit(q) && gb_ev(q, 0) == 1, "MODE KIT: the slot not kept (%d)", gb_ev(q, 0));
    turn(ENC_KNOB2, -1); wait_ms(200); EXPECT(dust_kit(q) && gb_ev(q, 0) == 0, "KIT: SOURCE - not the KIT (%d)", gb_ev(q, 0));
    turn(ENC_KNOB2, 5); wait_ms(200); EXPECT(dust_kit(q) && gb_ev(q, 0) == 1, "KIT: SOURCE + not the slot (%d)", gb_ev(q, 0));
    check_project_roundtrip("KIT on a slot");
    EXPECT(dust_kit(&tw_s2.trk[0].patch), "KIT on a slot: saved, loaded, not KIT");
    dust_mode(-1); wait_ms(300); EXPECT(dust_slice(q) && gb_ev(q, 0) == 1, "MODE SLICE: the slot not kept (%d)", gb_ev(q, 0));
    check_project_roundtrip("SLICE on a break");
    EXPECT(tw_s2.trk[0].patch.engine == ENG_SLICE && !dust_kit(&tw_s2.trk[0].patch), "SLICE on a break: saved, loaded, not SLICE");
    /* SAMPLE is for an instrument: a break is not one, so SAMPLE · NONE; one sound of yours: SAMPLE on it, SOUNDS on it */
    dust_mode(-1); wait_ms(300); EXPECT(q->engine == ENG_SAMPLE && gb_ev(q, 0) < smp_nsets() && preset_of[0] < SM_BASE && !strcmp(snd_name(preset_origin(preset_of[0])), "NONE"), "MODE SAMPLE: a break taken as an instrument (%d)", gb_ev(q, 0));
    tw_slot[6] = 1; smp_user_scan(0, tw_slot, 512u + len); wait_ms(300);
    turn(ENC_KNOB2, 1); wait_ms(200); EXPECT(gb_ev(q, 0) == smp_nsets() && preset_of[0] == SM_BASE, "SAMPLE: SOURCE + not on the sound of yours (%d %d)", gb_ev(q, 0), preset_of[0]);
    turn(ENC_KNOB2, -1); wait_ms(200); EXPECT(gb_ev(q, 0) == smp_nsets(), "SAMPLE: SOURCE - left the sound of yours for a NONE (%d)", gb_ev(q, 0));
    { int w = preset_named("WARM PAD");                     /* a hidden factory sample: never its name, never a favourite */
      EXPECT(!strcmp(snd_name(w), snd_name(SM_BASE)) && !fav_ok(w), "WARM PAD: its name shown (%s) or a favourite", snd_name(w)); }
    tap(B_HOME); wait_ms(200);
}
/* the sounds DUST comes with (app/starter.h): in the first free slots at the first start, played, erased for good; what is yours left as it was */
static int starter_slot(const char *name) { char b[10]; for (int k = 0; k < SMP_NUSR; k++) if (smp_user_nz(k) && !strcmp(smp_user_name(k, b), name)) return k; return -1; }
static void tw_pool_put(const pool_dir *d) { uint8_t b[POOL_DIR_BYTES]; uint32_t n = pool_write(d, b); memset(tw_flash + POOL_DIR_A, 0xFF, 2 * POOL_SECT); memcpy(tw_flash + POOL_DIR_A, b, n); }
static void sc_starter(void)                  /* a new FM-1: both there, heard; the kit erased as the editor does it */
{
    boot_wait(); printf("[%8.3f]    the sound on\n", tw_s());
    int f = starter_slot("SHAKU"), c = starter_slot("OBJECT"); gb_patch *q = &S.trk[0].patch; trk = 0;
    EXPECT(f == 0 && c == 1 && pool.given == STARTER_SET && smp_user_nz(1) == 16, "the flute in slot %d, the kit in %d", f + 1, c + 1);
    EXPECT(sm_kind(0) == 2 && sm_kind(1) == 0, "their kinds: %d %d", sm_kind(0), sm_kind(1));
    for (int i = 0; i < 400 && splash_on; i++) wait_ms(10);
    EXPECT(!msg_live && !msg_forever, "the start's message still there");
    snd_load(0, SM_BASE); wait_ms(300); keydown(12); double pk = peak_over(500); keyup(12); wait_ms(500);
    EXPECT(q->engine == ENG_SAMPLE && pk > 0.01, "the flute: not heard (%.4f)", pk); tap(B_EDIT); wait_ms(300); shot("starter-flute");
    snd_load(0, SM_BASE + 1); wait_ms(300); EXPECT(dust_kit(q) && gb_ev(q, 0) == 2, "the kit not a KIT"); shot("starter-kit");
    for (int i = 0; i < 16; i++) { int n = smp_zone_of(SMP_USR | 1u << 5 | (uint32_t)i)->lo; snd_note_on(&S, GB_OWNER(OWN_KEY, 0), 0, n, 0.8f); pk = peak_over(250); snd_note_off(&S, GB_OWNER(OWN_KEY, 0), 0, n); wait_ms(200); EXPECT(pk > 0.003, "the kit's sound %d: not heard (%.4f)", i + 1, pk); }
    uint32_t fr = pool_free(&pool); uint8_t raw[2] = { 4, 1 }, rep[700]; uint32_t rn;
    EXPECT(tw_ed(ED_SAMPLE, raw, 2, rep, &rn, 3000) == ED_SAMPLE && !smp_user_nz(1) && pool_free(&pool) >= fr + 200u * 1024u, "the kit not erased, or its room not given back (%u, %u)", fr, pool_free(&pool));
    proj_save_keys(); wait_saved(4000); wait_ms(300);
}
static void sc_starter2(void)                 /* the start after: the flute there, the kit not back */
{
    boot_wait(); EXPECT(starter_slot("SHAKU") == 0 && starter_slot("OBJECT") < 0 && !pool.size[1] && !st_place, "what was erased came back, or the flute went");
}
static pool_dir tw_mine; static uint8_t tw_was[TW_FLASH];
static void starter_mine(int slots, uint32_t kb)  /* a FM-1 of the beta before: slots of yours, no mark; kb: the second one's place */
{
    smp_bank_set(tw_flash + 0x4000 + SMP_BANK_AT); uint32_t len = make_slot(), at = pool_room[0][0]; memset(&tw_mine, 0, sizeof tw_mine); tw_mine.gen = 7;
    memset(tw_flash + 0xE5000u - 0x5000u - 0x20000u, 0x5A, 0x20000u);     /* (another firmware's leavings in the free room: erased first) */
    for (int k = 0; k < slots; k++) {
        uint32_t size = k == 1 ? kb * 1024u : (512u + len + 4095u) & ~4095u;
        if (at + size > pool_room[0][1]) { at = pool_room[1][0]; }
        tw_mine.at[k] = at; tw_mine.size[k] = size; memset(tw_flash + at, 0xFF, size); memcpy(tw_flash + at, tw_slot, 512u + len); at += size;
    }
    tw_pool_put(&tw_mine);
}
static void starter_same(int slots) { for (int k = 0; k < slots; k++) EXPECT(pool.at[k] == tw_mine.at[k] && pool.size[k] == tw_mine.size[k] && smp_user_nz(k) && !memcmp(tw_flash + tw_mine.at[k], tw_was + tw_mine.at[k], tw_mine.size[k]), "slot %d of yours changed", k + 1); }
static void sc_starterfull(void)              /* yours first: 2 slots there, room for the flute alone */
{
    boot_wait(); starter_same(2);
    EXPECT(starter_slot("SHAKU") == 2 && starter_slot("OBJECT") < 0 && pool.given == STARTER_SET && pool.gen == 8, "the flute in slot %d, the kit in %d", starter_slot("SHAKU") + 1, starter_slot("OBJECT") + 1);
}
static void sc_startercut(void)               /* the power cut while they are written: yours whole, and the next start (sc_startercut2) does it all again */
{
    while (!st_place) wait_ms(1);
    double at = (double)(tw_rnd() % 24000) / 10.0; wait_ms(at);
    printf("[%8.3f]    POWER CUT (%.1f ms after they began; the sound on: %d)\n", tw_s(), at, tw_audio_on); tw_flash_cut(); twin_end(0);
}
static void sc_startercut2(void)
{
    boot_wait(); int f = starter_slot("SHAKU"), c = starter_slot("OBJECT");
    EXPECT(f == 1 && c == 2 && pool.given == STARTER_SET && smp_user_nz(0) == 1, "after the cut: the flute in slot %d, the kit in %d", f + 1, c + 1);
    for (int k = 1; k < 3; k++) { const uint8_t *h = tw_flash + pool.at[k]; EXPECT(crc32_ieee(0, h + 512, ed_r32(h + 16)) == ed_r32(h + 20), "slot %d: not whole", k + 1); }
}
static int send_sample(int k, uint32_t len, int chunk)
{
    uint8_t raw[700], rep[700]; uint32_t rn;
    raw[0] = 1; raw[1] = (uint8_t)k; { uint32_t t = 512u + len; for (int i = 0; i < 4; i++) raw[2 + i] = (uint8_t)(t >> (8 * i)); }
    int r = tw_ed(ED_SAMPLE, raw, 6, rep, &rn, 3000);
    if (r != ED_SAMPLE) { printf("    BEGIN: %d (%d)\n", r, rn ? rep[0] : -1); return -1; }
    for (uint32_t off = 0; off < len; off += (uint32_t)chunk) {
        uint32_t m = len - off < (uint32_t)chunk ? len - off : (uint32_t)chunk;
        raw[0] = 2; raw[1] = (uint8_t)k; raw[2] = (uint8_t)off; raw[3] = (uint8_t)(off >> 8); raw[4] = (uint8_t)(off >> 16); raw[5] = (uint8_t)(off >> 24);
        memcpy(raw + 6, tw_slot + 512 + off, m);
        r = tw_ed(ED_SAMPLE, raw, 6 + m, rep, &rn, 3000);
        if (r != ED_SAMPLE) { printf("    DATA at %u: %d (%d)\n", off, r, rn ? rep[0] : -1); return -1; }
    }
    raw[0] = 3; raw[1] = (uint8_t)k; memcpy(raw + 2, tw_slot, 480);
    r = tw_ed(ED_SAMPLE, raw, 482, rep, &rn, 5000);
    if (r != ED_SAMPLE) { printf("    END: %d (%d)\n", r, rn ? rep[0] : -1); return -1; }
    return rn >= 3 ? rep[2] : -1;
}
static void sc_sample(void)                   /* an editor sends a sample while the FM-1 sits idle (the autosave) */
{
    boot_wait();
    uint32_t len = make_slot();
    tw_ns += 25000000000ull;                              /* (25 s on: the autosave is due as soon as it may) */
    sys_wdt_feed();                                       /* (the jump is the twin's, not a stall of the loop: the watchdog fed) */
    wait_ms(100);
    uint8_t rep[700]; uint32_t rn;
    EXPECT(tw_ed(ED_INFO, 0, 0, rep, &rn, 2000) == ED_INFO, "the editor's INFO not answered");
    int nz = send_sample(1, len, 384);
    printf("[%8.3f]    the sample sent: %u bytes, zones %d\n", tw_s(), len, nz);
    EXPECT(nz == 1, "the slot was not taken (%d)", nz);
    EXPECT(smp_user_nz(1) == 1, "USR2 empty after the editor's sample");
    EXPECT(pool.size[1] >= 512u + len && pool.from != 2, "the pool's directory has no place for it (%u, from %d)", pool.size[1], pool.from);
    const uint8_t *w = (const uint8_t *)(FLASH_WIN + pool.at[1] - 0x4000u);
    for (int i = 0; i < 200 && !flash_xip_on(); i++) wait_ms(1);   /* (idle, the next save's bank may be erasing) */
    EXPECT(!memcmp(w + 512, tw_slot + 512, len), "the slot's data in the flash is not what was sent");
    {   /* RENAME: the name changed, the sound kept */
        uint8_t rr[10] = { 6, 1, 'k', 'i', 't', ' ', 'u', '2', 0, 0 };
        EXPECT(tw_ed(ED_SAMPLE, rr, 10, rep, &rn, 3000) == ED_SAMPLE, "RENAME not answered");
        char nb[10]; smp_user_name(1, nb);
        for (int i = 0; i < 200 && !flash_xip_on(); i++) wait_ms(1);
        EXPECT(!strcmp(nb, "KIT U2") && smp_user_nz(1) == 1 && !memcmp(w + 512, tw_slot + 512, len), "RENAME: not KIT U2 (%s), or the sound lost", nb);
    }
    /* played: SAMPLE on USR2 */
    trk = 0; gb_patch *p = &S.trk[0].patch; gb_patch_default(p, ENG_SAMPLE); gb_patch_set(p, SP_E0, smp_nsets() + 1); base_from_sound();
    keydown(12); double pk = peak_over(300); keyup(12); wait_ms(500);
    gb_patch_set(p, SP_E0, 0); base_from_sound();                  /* (the same sound from the bank: the reference) */
    keydown(12); double ref = peak_over(300); keyup(12); wait_ms(500);
    printf("[%8.3f]    the sample sent: peak %.4f (from the bank: %.4f)\n", tw_s(), pk, ref);
    EXPECT(pk > 0.5 * ref && ref > 0.001, "the sample sent is not heard as the bank's (%.4f, %.4f)", pk, ref);
    /* and SLICE on it */
    gb_patch_default(p, ENG_SLICE); gb_patch_set(p, SP_E0, 2); gb_patch_set(p, SP_E0 + 1, 4); base_from_sound();
    keydown(white_key[5]); pk = peak_over(300); keyup(white_key[5]);   /* (SLICE on the white keys, the pads) */
    EXPECT(pk > 0.001, "SLICE on the sample sent is silent (%.4f)", pk);
    check_project_roundtrip("after the sample");
    /* the pool: a sample longer than the old rooms (322 KB) into slot 6, slot 2 erased; the directory in the
     * flash says what the FM-1 plays (as the next start reads it); LIST tells the room */
    static uint8_t big[512 + 330000];
    memcpy(big, tw_slot, 512);
    for (uint32_t i = 0; i < 330000u; i++) big[512 + i] = tw_slot[512 + i % (len / SMP_GRP * SMP_GRP)];
    smp_zone bz; memcpy(&bz, big + 32, 28); bz.n = 330000u / SMP_GRP * 256u; bz.ls = 0; bz.le = bz.n - 1u; memcpy(big + 32, &bz, 28);
    { uint32_t c = crc32_ieee(0, big + 512, 330000u); for (int i = 0; i < 4; i++) { big[16 + i] = (uint8_t)(330000u >> (8 * i)); big[20 + i] = (uint8_t)(c >> (8 * i)); } }
    uint8_t raw[700]; raw[0] = 1; raw[1] = 5; { uint32_t t = 512u + 330000u; for (int i = 0; i < 4; i++) raw[2 + i] = (uint8_t)(t >> (8 * i)); }
    int r = tw_ed(ED_SAMPLE, raw, 6, rep, &rn, 3000);
    for (uint32_t off = 0; r == ED_SAMPLE && off < 330000u; off += 384u) {
        uint32_t m = 330000u - off < 384u ? 330000u - off : 384u;
        raw[0] = 2; raw[1] = 5; for (int i = 0; i < 4; i++) raw[2 + i] = (uint8_t)(off >> (8 * i));
        memcpy(raw + 6, big + 512 + off, m);
        r = tw_ed(ED_SAMPLE, raw, 6 + m, rep, &rn, 3000);
    }
    if (r == ED_SAMPLE) { raw[0] = 3; raw[1] = 5; memcpy(raw + 2, big, 480); r = tw_ed(ED_SAMPLE, raw, 482, rep, &rn, 5000); }
    EXPECT(r == ED_SAMPLE && smp_user_nz(5) == 1, "the 322 KB sample not taken (%d, %d)", r, rn ? rep[0] : -1);
    EXPECT(pool.size[5] >= 512u + 330000u, "its place %u", pool.size[5]);
    raw[0] = 4; raw[1] = 1;
    EXPECT(tw_ed(ED_SAMPLE, raw, 2, rep, &rn, 3000) == ED_SAMPLE && !smp_user_nz(1) && !pool.size[1], "slot 2 not erased");
    { uint8_t a[POOL_DIR_BYTES], b2[POOL_DIR_BYTES]; pool_dir d;
      int ra = !flash_read(POOL_DIR_A, a, POOL_DIR_BYTES), rb = !flash_read(POOL_DIR_B, b2, POOL_DIR_BYTES);
      pool_pick(&d, ra ? a : 0, rb ? b2 : 0);
      EXPECT(d.from != 2 && d.gen == pool.gen && !memcmp(d.at, pool.at, sizeof d.at) && !memcmp(d.size, pool.size, sizeof d.size), "the directory in the flash is not the pool played (gen %u / %u)", d.gen, pool.gen); }
    raw[0] = 0;
    EXPECT(tw_ed(ED_SAMPLE, raw, 1, rep, &rn, 3000) == ED_SAMPLE && rn == 9u + 17u * SMP_NUSR && rep[1] == SMP_NUSR && rep[2] == 0, "LIST (%u bytes)", rn);
    uint32_t fr = (uint32_t)(rep[5] | rep[6] << 8);
    printf("[%8.3f]    the pool: %u KB, %u KB free, %u KB in one; slot 6: %u KB in a place of %u\n", tw_s(), rep[3] | rep[4] << 8, fr, rep[7] | rep[8] << 8,
           rep[9 + 17 * 5 + 9] | rep[9 + 17 * 5 + 10] << 8, rep[9 + 17 * 5 + 11] | rep[9 + 17 * 5 + 12] << 8);
    EXPECT(fr * 1024u == pool_free(&pool) / 1024u * 1024u && fr < POOL_TOTAL / 1024u - 320u, "free %u KB", fr);
    {                                                           /* READ: the slot back, as a backup takes it */
        static uint8_t back[512 + 330000]; uint32_t got = 0, tot = 1; int ok = 1;
        while (ok && got < tot) {
            raw[0] = 5; raw[1] = 5; for (int i = 0; i < 4; i++) raw[2 + i] = (uint8_t)(got >> (8 * i)); raw[6] = 384 & 255; raw[7] = 384 >> 8;
            ok = tw_ed(ED_SAMPLE, raw, 8, rep, &rn, 3000) == ED_SAMPLE && rn >= 10u;
            if (ok) { tot = rep[6] | rep[7] << 8 | rep[8] << 16 | (uint32_t)rep[9] << 24; if (tot > sizeof back || rn == 10u) ok = 0; else { memcpy(back + got, rep + 10, rn - 10u); got += rn - 10u; } }
        }
        EXPECT(ok && tot == 512u + 330000u && !memcmp(back, big, 480) && !memcmp(back + 512, big + 512, 330000u), "READ: the 322 KB slot not read back whole (%u of %u)", got, tot);
    }
    gb_patch_set(p, SP_E0, 6); base_from_sound();               /* SLICE on it */
    keydown(white_key[5]); pk = peak_over(300); keyup(white_key[5]);   /* (SLICE on the white keys, the pads) */
    EXPECT(pk > 0.001, "SLICE on the 322 KB sample is silent (%.4f)", pk);
    wait_saved(5000); tw_flash[pool.at[5] + 4] = 1;             /* (as a beta of before 6.0 left it: sample-reboot) */
}
/* as the editor does: a request answered BUSY asked again, 250 ms later (a project goes to the flash as it comes) */
static int tw_ed_busy(int cmd, const uint8_t *raw, uint32_t n, uint8_t *rep, uint32_t *rn, double timeout_ms)
{
    for (int i = 0; i < 80; i++) {
        int r = tw_ed(cmd, raw, n, rep, rn, timeout_ms);
        if (!(r == ED_NONE && *rn >= 1 && rep[0] == ED_ERR_BUSY)) return r;
        wait_ms(250);
    }
    return -102;
}
static void sc_editor(void)                   /* the editor reads and writes projects, sounds, banks */
{
    boot_wait();
    uint8_t raw[700], rep[700]; uint32_t rn;
    for (int t = 0; t < NTRK; t++) { raw[0] = (uint8_t)t; EXPECT(tw_ed(ED_SOUND, raw, 1, rep, &rn, 2000) == ED_SOUND, "SOUND %d", t); }
    for (int e = 0; e < ENG_N; e++) { raw[0] = (uint8_t)e; EXPECT(tw_ed(ED_DESC, raw, 1, rep, &rn, 2000) == ED_DESC, "DESC %d", e); }
    /* the project read whole (kind 2: as it is now) */
    static uint8_t file[STORE_PMAX]; uint32_t flen = 0, total = 1, crc = 0;
    for (uint32_t off = 0; off < total; ) {
        raw[0] = 2; raw[1] = 0; raw[2] = (uint8_t)off; raw[3] = (uint8_t)(off >> 8); raw[4] = 0; raw[5] = 0; raw[6] = 128; raw[7] = 1;
        int r = tw_ed(ED_READ, raw, 8, rep, &rn, 2000);
        EXPECT(r == ED_READ, "READ at %u: %d", off, r); if (r != ED_READ) return;
        total = rep[6] | rep[7] << 8 | rep[8] << 16 | (uint32_t)rep[9] << 24; crc = rep[10] | rep[11] << 8 | rep[12] << 16 | (uint32_t)rep[13] << 24;
        memcpy(file + off, rep + 14, rn - 14); off += rn - 14; flen = off;
        if (rn == 14) break;
    }
    EXPECT(flen == total && crc32_ieee(0, file, flen) == crc, "the project read is not whole (%u of %u)", flen, total);
    /* written back (the one project; to the flash as it comes, the requests asked again while BUSY) */
    raw[0] = 0; raw[1] = 0; raw[2] = (uint8_t)flen; raw[3] = (uint8_t)(flen >> 8); raw[4] = 0; raw[5] = 0;
    EXPECT(tw_ed_busy(ED_WBEGIN, raw, 6, rep, &rn, 2000) == ED_WBEGIN, "WBEGIN");
    for (uint32_t off = 0; off < flen; off += 300) {
        uint32_t m = flen - off < 300 ? flen - off : 300;
        raw[0] = (uint8_t)off; raw[1] = (uint8_t)(off >> 8); raw[2] = 0; raw[3] = 0; memcpy(raw + 4, file + off, m);
        EXPECT(tw_ed_busy(ED_WDATA, raw, 4 + m, rep, &rn, 2000) == ED_WDATA, "WDATA %u", off);
    }
    uint32_t c = crc32_ieee(0, file, flen); raw[0] = (uint8_t)c; raw[1] = (uint8_t)(c >> 8); raw[2] = (uint8_t)(c >> 16); raw[3] = (uint8_t)(c >> 24);
    uint32_t m = msg_mark();
    EXPECT(tw_ed_busy(ED_WEND, raw, 4, rep, &rn, 3000) == ED_WEND, "WEND");
    EXPECT(wait_msg(m, "PROJECT RECEIVED", 6000), "no PROJECT RECEIVED");
    EXPECT(proj_used == 1u, "no project saved after the editor's write");
    { uint32_t at, n2, c2; EXPECT(store_proj_find(&at, &n2, &c2) == 0 && n2 == flen && c2 == c, "the project in the flash is not the one sent (%u, %u)", n2, flen); }
    /* opened again */
    raw[0] = 0; EXPECT(tw_ed_busy(ED_LOAD, raw, 1, rep, &rn, 3000) == ED_LOAD, "LOAD");
    wait_ms(300);
    raw[0] = 1; raw[1] = FB_NBK; raw[2] = 0; raw[3] = 0; raw[4] = 128; raw[5] = 1;
    EXPECT(tw_ed(ED_BANK, raw, 6, rep, &rn, 2000) != ED_BANK, "a 9th bank's read not refused");
    /* a sample sent while a USER SOUND is chosen on the panel: the panel waits (EDITOR BUSY), nothing lost */
    check_project_roundtrip("after the editor");
    save_and_wait();
}
/* MIDI from a computer: notes in, the clock (SYNC EXT), program changes, the notes the sequencer sends out */
static void midi_send(uint8_t a, uint8_t b, uint8_t c)
{
    uint8_t m[3] = { a, b, c }, pk[4]; int n = a >= 0xF8 ? 1 : (a & 0xF0) == 0xC0 || (a & 0xF0) == 0xD0 ? 2 : 3;
    midi_usb_packet(m, n, pk); tw_usb_put_in(pk);
}
static uint32_t out_count(uint8_t status_hi, int drain)
{
    static uint8_t pk[4096][4]; uint32_t n = tw_usb_take_out(pk, 4096), c = 0;
    for (uint32_t i = 0; i < n; i++) if ((pk[i][1] & 0xF0) == status_hi && pk[i][3]) c++;
    (void)drain; return c;
}
static void sc_midi(void)
{
    boot_wait();
    out_count(0, 1);
    /* notes in on each channel: synths 1..4, drums 10 */
    /* channels 1-3: SAMPLE PAD BASS (tracks 0 1 2), 4 and 10: the drums (track 3); each note heard, and on
     * the right track */
    static const int CH[5] = { 0, 1, 2, 3, 9 }, TK[5] = { 0, 1, 2, 3, 3 };
    for (int i = 0; i < 5; i++) {
        int nn = TK[i] == 3 ? 36 : 48;               /* (the drums' kick, PULSE's loudest; its tom is over in ~45 ms) */
        midi_send((uint8_t)(0x90 | CH[i]), (uint8_t)nn, 100); wait_ms(20);
        int on = -1; for (int v = 0; v < GB_NVOICE; v++) if (S.v[v].state != V_FREE) on = S.v[v].track;
        double pk = peak_over(300); midi_send((uint8_t)(0x80 | CH[i]), (uint8_t)nn, 0); wait_ms(400);
        printf("[%8.3f]    MIDI note on channel %d: track %d, peak %.3f\n", tw_s(), CH[i] + 1, on, pk);
        EXPECT(pk > 0.002, "a note on channel %d not heard (%.4f)", CH[i] + 1, pk);
        EXPECT(on == TK[i], "a note on channel %d played track %d, not %d", CH[i] + 1, on, TK[i]);
    }
    /* out: each track on its channel (KEYS: what the keys play): SAMPLE PAD BASS on 1-3, the drums on 10 */
    MC.out = MIDI_OUT_KEYS;
    { static uint8_t pk[4096][4]; tw_usb_take_out(pk, 4096);
      for (int t = 0; t < NTRK; t++) { trk = t; wait_ms(100); tapkey(white_key[4]); wait_ms(150);
        uint32_t n = tw_usb_take_out(pk, 4096); int ch = -1; for (uint32_t i = 0; i < n; i++) if ((pk[i][1] & 0xF0) == 0x90 && pk[i][3]) ch = pk[i][1] & 15;
        EXPECT(ch == midi_ch_of_track(t) && ch == (t == 3 ? 9 : t), "track %d's keys out on channel %d, not %d", t, ch + 1, midi_ch_of_track(t) + 1); }
      trk = 0; }
    wait_ms(1500);
    { int held = 0; for (int v = 0; v < GB_NVOICE; v++) if (S.v[v].state == V_ON) held++;
      EXPECT(held == 0, "notes still held after their note-offs (%d voices)", held); }
    for (int i = 0; i < 80 && snd_voices(&S); i++) wait_ms(100);   /* (a pad's release: SOFT PAD rings a few seconds) */
    EXPECT(snd_voices(&S) == 0, "notes left on after their note-offs, 9 s on (%d voices)", snd_voices(&S));
    /* a program change: track 1's sound changes */
    int before = preset_of[1];                       /* (on HALO; DUST's programs are your slots, none in the twin) */
    midi_send(0xC1, 5, 0); wait_ms(200);
    printf("[%8.3f]    program change 5: track 2's preset %d -> %d\n", tw_s(), before, preset_of[1]);
    EXPECT(preset_of[1] != before, "a program change did nothing");
    /* the clock: SYNC EXT, START, 24 pulses a beat at 100 BPM, then STOP */
    MC.sync = MIDI_SYNC_EXT;
    midi_send(0xFA, 0, 0);
    double iv = 60000.0 / 100.0 / 24.0;
    uint64_t t0 = tw_ns;                                  /* (each pulse at its own time: the twin's turns come every half) */
    for (int i = 0; i < 24 * 8; i++) { midi_send(0xF8, 0, 0); wait_until(t0 + (uint64_t)((i + 1) * iv * 1e6)); }
    printf("[%8.3f]    under the clock: playing %d, %.1f BPM\n", tw_s(), Q.playing, Q.bpm);
    EXPECT(Q.playing && fabs(Q.bpm - 100.0) < 1.0, "the clock not followed (playing %d, %.2f BPM)", Q.playing, Q.bpm);
    midi_send(0xFC, 0, 0); wait_ms(100);
    EXPECT(!Q.playing, "STOP not followed");
    MC.sync = MIDI_SYNC_INT;
    /* the sequencer's notes out (OUT SEQ) */
    MC.out = MIDI_OUT_SEQ; out_count(0, 1);
    tap(B_PLAY); wait_ms(3000); tap(B_PLAY); wait_ms(300);
    uint32_t on = out_count(0x90, 1);
    printf("[%8.3f]    notes sent out in 3 s of the demo: %u\n", tw_s(), on);
    EXPECT(on > 4, "the sequencer sent no notes out (%u)", on);
    /* MIDI files' worth of junk: never a crash */
    for (int i = 0; i < 20000; i++) { uint8_t pk[4] = { (uint8_t)(tw_rnd() & 15), (uint8_t)tw_rnd(), (uint8_t)(tw_rnd() & 127), (uint8_t)(tw_rnd() & 127) }; tw_usb_put_in(pk); if (i % 64 == 0) wait_ms(2); }
    wait_ms(2000);
    midi_send(0xB0, 123, 0); for (int c = 0; c < 16; c++) midi_send((uint8_t)(0xB0 | c), 123, 0);
    wait_ms(3000);
    check_project_roundtrip("after MIDI");
}
/* on each of the
 * 4 tracks' channels: CC 7 and CC 11 the level, CC 10 the pan, the sends, the bend, the sustain pedal, a program change
 * (the drums: a kit); MIDI LEARN of CC 1 and CC 11 and the keys' pressure; the sequencer's notes out on each track's
 * channel; REMOTE (PLAY) and the FX channel (a punch-in) */
static void sc_midi2(void)
{
    boot_wait(); wait_ms(500);
    static const int CH[4] = { 0, 1, 2, 9 }, TK[4] = { 0, 1, 2, 3 };
    for (int i = 0; i < 4; i++) {
        int c = CH[i], t = TK[i]; gb_track *k = &S.trk[t];
        midi_send((uint8_t)(0xB0 | c), 7, 20); wait_ms(150); float l7 = k->level.tgt;
        midi_send((uint8_t)(0xB0 | c), 11, 100); wait_ms(150); float l11 = k->level.tgt;
        midi_send((uint8_t)(0xB0 | c), 10, 0); wait_ms(100); float pan = k->pan.tgt;
        midi_send((uint8_t)(0xB0 | c), 91, 127); midi_send((uint8_t)(0xB0 | c), 94, 64); wait_ms(100); float rev = k->send_rev.tgt, dly = k->send_dly.tgt;
        midi_send((uint8_t)(0xB0 | c), 10, 64); midi_send((uint8_t)(0xB0 | c), 91, 0); midi_send((uint8_t)(0xB0 | c), 94, 0); midi_send((uint8_t)(0xB0 | c), 7, 57);
        int pb = 1; if (!is_drum(t)) { midi_send((uint8_t)(0xE0 | c), 0, 127); wait_ms(80); pb = k->bend > 1.5f; midi_send((uint8_t)(0xE0 | c), 0, 64); wait_ms(80); pb = pb && fabsf(k->bend) < 0.01f; }
        /* the sustain pedal: a note let go keeps sounding until the pedal is up */
        midi_send((uint8_t)(0xB0 | c), 64, 127); midi_send((uint8_t)(0x90 | c), 50, 100); wait_ms(100); midi_send((uint8_t)(0x80 | c), 50, 0); wait_ms(300);
        int held = 0; for (int v = 0; v < GB_NVOICE; v++) if (S.v[v].state == V_ON && S.v[v].track == t) held = 1;
        midi_send((uint8_t)(0xB0 | c), 64, 0); wait_ms(300);
        int still = 0; for (int v = 0; v < GB_NVOICE; v++) if (S.v[v].state == V_ON && S.v[v].track == t) still = 1;
        /* a program change: the synths a sound, the drums a kit */
        int p0 = preset_of[t], k0 = kit_now();
        int pg = 3;                                  /* (program 3, unless it is the track's sound already) */
        { int16_t o[16]; if (!is_drum(t) && sb_list(t, SB_FACT, 0, o) > pg && o[pg] == p0) pg = 2; }   /* (the track's own sounds) */
        midi_send((uint8_t)(0xC0 | c), (uint8_t)pg, 0); wait_ms(200);
        int pc = is_drum(t) ? kit_now() == kit_at(pg) && kit_now() != k0 : preset_of[t] != p0;   /* (PULSE: the kits as PRESETS lists them) */
        printf("[%8.3f]    channel %2d, track %d: CC7 %.2f, CC11 %.2f, pan %.2f, sends %.2f %.2f, bend %d, sustain %d/%d, program %d\n", tw_s(), c + 1, t + 1, l7, l11, pan, rev, dly, pb, held, !still, pc);
        EXPECT(fabsf(l7 - 20 / 127.0f) < 0.01f && fabsf(l11 - 100 / 127.0f) < 0.01f, "channel %d: CC 7 / CC 11 not the level (%.2f %.2f)", c + 1, l7, l11);
        EXPECT(pan < 0.01f && rev > 0.99f && fabsf(dly - 64 / 127.0f) < 0.01f, "channel %d: pan or sends not set", c + 1);
        EXPECT(pb, "channel %d: the bend not followed", c + 1);
        if (!is_drum(t)) EXPECT(held && !still, "channel %d: the sustain pedal (held %d, ended %d)", c + 1, held, !still);
        if (t) EXPECT(pc, "channel %d: a program change did nothing", c + 1);   /* (DUST: your slots, none in the twin) */
    }
    wait_ms(1500);
    EXPECT(snd_voices(&S) == 0, "notes left on (%d voices)", snd_voices(&S));
    /* CC 1 by itself: how much of the track's LFO is heard; the keys' pressure the same */
    { gb_track *k = &S.trk[1]; float p0 = k->patch.p[SP_LPIT]; midi_send(0xB1, 1, 0); wait_ms(100); float a = k->wheel;
      midi_send(0xB1, 1, 100); wait_ms(100); float b = k->wheel;
      midi_send(0xB1, 1, 20); midi_send(0xD1, 30, 0); wait_ms(100); float c = k->wheel; midi_send(0xD1, 0, 0); wait_ms(100); EXPECT(fabsf(k->wheel - 20 / 127.0f) < 0.01f, "the pressure let go: %.2f", k->wheel);
      printf("[%8.3f]    CC 1: LFO amount %.2f -> %.2f, the pressure -> %.2f\n", tw_s(), a, b, c);
      EXPECT(a == 0.0f && fabsf(b - 100 / 127.0f) < 0.01f && fabsf(c - 30 / 127.0f) < 0.01f && k->patch.p[SP_LPIT] == p0,
             "CC 1 or the pressure not the LFO's amount (%.2f %.2f %.2f)", a, b, c);
      midi_send(0xB1, 1, 127); }
    /* MIDI LEARN: CC 1 to track 3's level, CC 11 to track 1's reverb send; then the pressure plays CC 1's part */
    ml_on = 1; ml_pick = 1; ml_trk = 2; ml_code = ML_LEVEL; midi_send(0xB0, 1, 10); wait_ms(150);
    ml_pick = 1; ml_trk = 0; ml_code = ML_REV; midi_send(0xB0, 11, 10); wait_ms(150); ml_on = 0;
    int l1 = 0, l11 = 0; for (int i = 0; i < ML_N; i++) { if ((ml_tab[i] & 127) == 1 && ((ml_tab[i] >> 7) & 7) == 2) l1 = 1; if ((ml_tab[i] & 127) == 11 && (ml_tab[i] >> 10) == ML_REV) l11 = 1; }
    midi_send(0xB5, 1, 90); midi_send(0xB7, 11, 70); wait_ms(150);
    float lv = S.trk[2].level.tgt, rv = S.trk[0].send_rev.tgt;
    midi_send(0xD0, 33, 0); wait_ms(150); float lp = S.trk[2].level.tgt;
    printf("[%8.3f]    learnt: CC 1 %d, CC 11 %d; track 3 level %.2f, track 1 reverb %.2f, the pressure -> %.2f\n", tw_s(), l1, l11, lv, rv, lp);
    EXPECT(l1 && l11, "CC 1 or CC 11 not learnt");
    EXPECT(fabsf(lv - 90 / 127.0f) < 0.01f && fabsf(rv - 70 / 127.0f) < 0.01f && fabsf(lp - 33 / 127.0f) < 0.01f, "the learnt CCs, or the pressure, did nothing");
    for (int i = 0; i < ML_N; i++) ml_tab[i] = 0;
    /* the MiniLab's mixer, any channel: CC 20-23 the levels, 24-27 the LO CUTs (own high-pass, 0 off), 28-31 the HI CUTs (the
     * track's filter's low-pass side, 64 off); ACID's knobs its RES and CUTOFF */
    /* (taken softly: the value moves at once and meets the control at the travel's end; a sweep 0 -> 127 first joins them) */
#define PICK(st, c, v) do { midi_send(st, c, 0); midi_send(st, c, 127); midi_send(st, c, v); } while (0)
    { PICK(0xB5, 21, 40); PICK(0xB0, 24, 127); PICK(0xB0, 25, 127); PICK(0xB0, 29, 0); wait_ms(150);
      float lv2 = S.trk[1].level.tgt, hp = S.trk[0].lcut.tgt, lp = S.trk[1].filt.tgt;
      midi_send(0xB0, 24, 0); midi_send(0xB0, 29, 127); wait_ms(150); float off0 = S.trk[0].lcut.tgt, off1 = S.trk[1].filt.tgt;
      int ec = gb_edesc[S.trk[2].patch.engine].cut, er = gb_edesc[S.trk[2].patch.engine].res;
      PICK(0xB0, 30, 100); PICK(0xB0, 26, 30); wait_ms(150);
      float ac = ec >= 0 ? S.trk[2].patch.p[ec] : -1, ar = er >= 0 ? S.trk[2].patch.p[er] : -1;
      printf("[%8.3f]    mixer CCs: level %.2f, low cut %.2f, high cut %.2f, off %.2f %.2f, ACID cutoff %.2f res %.2f, its filter %.2f\n", tw_s(), lv2, hp, lp, off0, off1, ac, ar, S.trk[2].filt.tgt);
      EXPECT(fabsf(lv2 - 40 / 127.0f) < 0.01f && hp > 0.98f && lp < -0.99f && off0 == 0.0f && off1 == 0.0f, "the mixer CCs: levels or cuts wrong");
      EXPECT(fabsf(ac - 100 / 127.0f) < 0.01f && fabsf(ar - 30 / 127.0f) < 0.01f && S.trk[2].filt.tgt == 0.0f, "the mixer CCs: ACID's cutoff/res wrong"); }
    /* the sequencer's notes out: each track on its own channel */
    { static uint8_t pk[4096][4]; for (int t = 0; t < NTRK; t++) { Q.t[t].pat[Q.t[t].cur].n = 0; seq_step_toggle(&Q, t, 0, is_drum(t) ? 0 : 48, 100); seq_step_toggle(&Q, t, 8, is_drum(t) ? 2 : 55, 100); }
      MC.out = MIDI_OUT_SEQ; tw_usb_take_out(pk, 4096); tap(B_PLAY); wait_ms(2500); tap(B_PLAY); wait_ms(300);
      uint32_t n = tw_usb_take_out(pk, 4096); int seen[16] = { 0 };
      for (uint32_t i = 0; i < n; i++) if ((pk[i][1] & 0xF0) == 0x90 && pk[i][3]) seen[pk[i][1] & 15]++;
      printf("[%8.3f]    notes out by channel: 1:%d 2:%d 3:%d 4:%d 10:%d\n", tw_s(), seen[0], seen[1], seen[2], seen[3], seen[9]);
      for (int i = 0; i < 4; i++) EXPECT(seen[CH[i]] > 0, "the sequencer sent nothing on channel %d", CH[i] + 1); }
    /* REMOTE (channel 16): CC 112 is PLAY; the FX channel (15): a note holds its punch-in */
    m_rmch = 16; m_fxch = 15;
    midi_send(0xBF, 112, 127); wait_ms(100); midi_send(0xBF, 112, 0); wait_ms(400); int rp = Q.playing;
    midi_send(0xBF, 112, 127); wait_ms(100); midi_send(0xBF, 112, 0); wait_ms(300);
    midi_send(0x9E, 53, 100); wait_ms(300); int fx = mfx_key >= 0; midi_send(0x8E, 53, 0); wait_ms(200);
    printf("[%8.3f]    REMOTE PLAY %d, then %d; FX channel punch-in %d, then %d\n", tw_s(), rp, Q.playing, fx, mfx_key);
    EXPECT(rp && !Q.playing, "REMOTE: CC 112 is not PLAY");
    EXPECT(fx && mfx_key < 0, "the FX channel: no punch-in");
    m_rmch = 0; m_fxch = 0; MC.out = MIDI_OUT_KEYS;
    check_project_roundtrip("after MIDI 2");
}
/* OCT- held at power-on: RESCUE, then PLAY: an empty project, the projects kept */
static void sc_rescue(void)
{
    tw_btn = 1u << B_OCTD; wait_ms(600); tw_btn = 0;
    wait_ms(300); shot("rescue");
    EXPECT(rescue, "OCT- at power-on: no RESCUE");
    tap(B_PLAY); boot_wait();
    uint32_t at0, n0 = 0, c0 = 0; int had = store_proj_find(&at0, &n0, &c0) == 0;
    EXPECT(said_since(0, "SAFE START"), "no SAFE START");
    EXPECT(project_empty(), "the safe start's project is not empty");
    EXPECT(had && proj_used && safe_hold, "the project not kept aside (%d, %u, %d)", had, proj_used, safe_hold);
    shot("safe-start");
    /* left alone (the autosave), then a note played, SAVE once: the project there before is still there, unchanged */
    tapkey(5); wait_ms(30000);
    uint32_t at1, n1 = 0, c1 = 0; int still = store_proj_find(&at1, &n1, &c1) == 0;
    EXPECT(still && n1 == n0 && c1 == c0, "SAFE START: the project was overwritten (%u -> %u bytes)", n0, n1);
    proj_save_keys(); wait_ms(3000);                       /* (SAVE > PROJECT; HOME's OPEN NEW SAVE keys gone) */
    store_proj_find(&at1, &n1, &c1);
    EXPECT(n1 == n0 && c1 == c0 && said_since(0, "AGAIN: SAVE OVER IT"), "SAFE START: SAVE once wrote over the project");
    turn(ENC_KNOB3, 1); wait_ms(1500);                     /* (LOAD instead: the saved one back) */
    EXPECT(!project_empty() && !safe_hold, "OPEN: the saved project not back");
}
/* OCT- and OCT+ held at power-on: the calibration, every button then every knob; then it plays, it is kept */
static void sc_calib(void)
{
    tw_btn = 3u; wait_ms(600);
    boot_wait(); tw_btn = 0; wait_ms(300);
    EXPECT(cal_step == 0, "OCT- + OCT+ at power-on: no calibration (%d)", cal_step);
    shot("calibration");
    static const int ORDER[14] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 };
    for (int i = 0; i < 14; i++) { tap(ORDER[i]); wait_ms(100); }
    for (int e = 0; e < 7; e++) { turn(e, 1); wait_ms(100); }
    EXPECT(cal_ok && cal_step < 0, "the calibration not done (step %d, ok %d)", cal_step, cal_ok);
    wait_ms(2000);
    tap(B_PLAY); double pk = peak_over(2000); tap(B_PLAY);
    EXPECT(pk > 0.02, "after the calibration, PLAY: nothing (%.4f)", pk);
    save_and_wait();
}
/* the device's settings (HOME + SELECT), your sounds, your favourites: changed, saved, and back after a restart */
static void sc_settings(void)
{
    boot_wait();
    /* HOME tapped: no menu, no flash of it; HOME + SELECT: the menu, open when let go */
    { int flash = 0; press(B_HOME); for (int i = 0; i < 25; i++) { wait_ms(10); flash += V.page != UI_TRACKS && sticky == PG_TRACKS; } release(B_HOME); wait_ms(300);
      EXPECT(!menu_on && !flash, "HOME tapped: the menu (%d) or a flash of it (%d frames)", menu_on, flash); }
    press(B_HOME); wait_ms(150); turn(ENC_SELECT, 1); wait_ms(100); release(B_HOME); wait_ms(300);
    EXPECT(menu_on && home_sec == 2, "HOME + SELECT, let go: the menu not open on AUDIO (open %d, section %d)", menu_on, home_sec);
    tap(B_HOME); wait_ms(300);
    EXPECT(!menu_on, "HOME: the menu not closed");
    hold(B_HOME, 900);
    EXPECT(menu_on, "HOME held 0.9 s: no menu");
    turn(ENC_SELECT, -6); wait_ms(100);                 /* (from its first page) */
    for (int pg = 0; pg < 5; pg++) { menu_to(pg + 1); for (int e = ENC_KNOB1; e <= (pg >= 3 ? ENC_KNOB1 : ENC_KNOB4); e++) turn(e, 1); char nm[32];   /* (SYSTEM: not CALIBRATION, LEARN) */ snprintf(nm, sizeof nm, "settings-%d", pg + 1); shot(nm); wait_ms(200); }
    tap(B_HOME); wait_ms(300);                          /* (HOME closes it) */
    EXPECT(!menu_on, "HOME: the menu not closed");
    /* a sound of yours: track 1's into place 3 (SAVE > USER, KNOB 1 the place, KNOB 4 SAVE) */
    tap(B_EDIT); wait_ms(150); tap(B_SAVE); wait_ms(150);
    EXPECT(sticky == PG_CLIPS, "SAVE tapped on a page: not LAUNCH (%d)", sticky);
    turn(ENC_SELECT, 3); wait_ms(300); shot("user-sounds");
    EXPECT(sticky == PG_USER, "SAVE, SELECT right x 3: not USER (%d)", sticky);
    turn(ENC_KNOB1, 2); turn(ENC_KNOB4, 1); wait_ms(1500);
    printf("[%8.3f]    your sounds: place 3 %s (%s)\n", tw_s(), us_used(2) ? "used" : "empty", us_name(2));
    EXPECT(us_used(2), "USER SOUNDS: SAVE did not keep the sound in place 3");
    tap(B_HOME); wait_ms(200); sticky = PG_SND; sb_back = -1; sb_was = 1; wait_ms(300); shot("favs");   /* (FAV is SOUNDS' KNOB 4) */
    turn(ENC_KNOB4, 1); wait_ms(2500); wait_saved(4000);  /* FAV: the track's sound a favourite (kept a moment later) */
    EXPECT(us_fav[0] == US_BASE + 2, "FAV did not add the track's sound (%d)", us_fav[0]);
    tap(B_HOME); wait_ms(300);
    save_and_wait();
}
/* the sounds people reach first: SLICE's four (each key a slice), the arpeggiator, the piano roll from the editor */
static int preset_named(const char *n) { for (int i = 0; i < gb_npresets; i++) if (!strcmp(gb_presets[i].name, n)) return i; return -1; }
static void sc_play(void)
{
    boot_wait();
    trk = 0;
    static const char *const SL[4] = { "KIT 16", "LOOP 16", "LOOP REV", "USR SLICE" };
    for (int i = 0; i < 4; i++) {
        int np = preset_named(SL[i]); EXPECT(np >= 0, "no preset %s", SL[i]); if (np < 0) continue;
        fact_on(0, np); wait_ms(200);
        int quiet = 0;
        for (int k = 0; k < 16; k++) { keydown(white_key[k]); double pk = peak_over(120); keyup(white_key[k]); wait_ms(40); if (pk < 0.001) quiet++; }   /* (a slice a white key) */   /* (the DAC 6 dB lower, the threshold too) */
        printf("[%8.3f]    %s: %d of 16 keys silent\n", tw_s(), SL[i], quiet);
        EXPECT(quiet <= 2, "%s: %d keys silent", SL[i], quiet);
        char nm[32]; snprintf(nm, sizeof nm, "slice-%d", i + 1); shot(nm);
    }
    /* SLICE: the white keys are pads, slices 1-16, the black keys
     * free; a controller's pads (channel 10, 36-51) play the slices while SAMPLE is selected, the drums otherwise */
    {   fact_on(0, preset_named("KIT 16")); wait_ms(200); trk = 0; oct = 0;
        int ok = 0, bad = -1;
        for (int w = 0; w < 16; w++) {
            keydown(white_key[w]); wait_ms(15); int got = -1;
            for (int v = 0; v < GB_NVOICE; v++) if (S.v[v].state != V_FREE && S.v[v].track == 0 && S.v[v].note == 60 + w) got = S.v[v].note;
            keyup(white_key[w]); wait_ms(60);
            if (got == 60 + w) ok++; else if (bad < 0) bad = w;
        }
        EXPECT(ok == 16, "SLICE pads: %d of 16 white keys on their slice (the first wrong: %d)", ok, bad);
        int blk = -1; for (int k = 0; k < 27; k++) if (white_of[k] < 0) { blk = k; break; }
        wait_ms(400); keydown(blk); wait_ms(15); int any = 0; for (int v = 0; v < GB_NVOICE; v++) if (S.v[v].state != V_FREE && S.v[v].track == 0) any = 1; keyup(blk);
        EXPECT(!any, "SLICE pads: a black key played");
        wait_ms(400); ok = 0; bad = -1;
        for (int i = 0; i < 16; i++) {
            tw_trs_put(0x99); tw_trs_put((uint8_t)(36 + i)); tw_trs_put(100); wait_ms(15); int got = -1, drum = 0;
            for (int v = 0; v < GB_NVOICE; v++) if (S.v[v].state != V_FREE) { if (S.v[v].track == 0 && S.v[v].note == 60 + i) got = S.v[v].note; if (S.v[v].track == 3) drum = 1; }   /* (the last slice may still ring) */
            tw_trs_put(0x89); tw_trs_put((uint8_t)(36 + i)); tw_trs_put(0); wait_ms(60);
            if (got == 60 + i && !drum) ok++; else if (bad < 0) bad = i;
        }
        printf("[%8.3f]    MPC: 16 white keys, 16 pads (channel 10) on KIT 16's slices: %d of 16 pads\n", tw_s(), ok);
        EXPECT(ok == 16, "SLICE pads: %d of 16 controller pads on their slice (the first wrong: %d)", ok, bad);
        wait_ms(1500); midi_send(0x99, 36, 100); wait_ms(15);
        { int dr = 0, du = 0; for (int v = 0; v < GB_NVOICE; v++) if (S.v[v].state != V_FREE) { if (S.v[v].track == 3) dr = 1; if (S.v[v].track == 0) du = 1; }
          EXPECT(dr && !du, "a computer's drums (USB, channel 10) played DUST's slices"); }
        midi_send(0x89, 36, 0);
        trk = 3; wait_ms(400); midi_send(0x99, 36, 100); wait_ms(15);
        int drum = 0; for (int v = 0; v < GB_NVOICE; v++) if (S.v[v].state != V_FREE && S.v[v].track == 3) drum = 1;
        midi_send(0x89, 36, 0); wait_ms(300); trk = 0;
        EXPECT(drum, "a controller pad with DRUMS selected: not the drums");
        wait_ms(1500); EXPECT(snd_voices(&S) == 0, "MPC pads: %d voices left on", snd_voices(&S)); }
    /* the arpeggiator: a chord held, notes come one after another */
    trk = 1; arpc[1].mode = AM_UP; arpc[1].rate = 3;
    tap(B_PLAY); wait_ms(300);
    uint32_t v0 = 0; keydown(0); keydown(4); keydown(7);
    for (int i = 0; i < 40; i++) { wait_ms(25); v0 += (uint32_t)snd_voices(&S); }
    keyup(0); keyup(4); keyup(7); tap(B_PLAY);
    EXPECT(v0 > 0, "ARP: nothing played");
    arpc[1].mode = AM_OFF;
    /* the piano roll (the editor): a pattern written, read back the same */
    uint8_t raw[700], rep[700]; uint32_t rn;
    raw[0] = 1; raw[1] = 255; raw[2] = 0; raw[3] = 0; raw[4] = 16; raw[5] = 0; raw[6] = 4;
    for (int i = 0; i < 4; i++) { uint8_t *o = raw + 7 + 8 * i; uint32_t t = (uint32_t)i * 4u * SEQ_TPS; o[0] = (uint8_t)t; o[1] = (uint8_t)(t >> 8); o[2] = (uint8_t)SEQ_TPS; o[3] = 0; o[4] = (uint8_t)(60 + i * 3); o[5] = 100; o[6] = SEQ_ALWAYS; o[7] = 1; }
    int r = tw_ed(ED_NOTES, raw, 7 + 32, rep, &rn, 2000);
    EXPECT(r == ED_NOTES && (rep[2] | rep[3] << 8) == 4, "NOTES: the pattern not written (%d, %d)", r, rn > 3 ? rep[2] | rep[3] << 8 : -1);
    raw[0] = 1; raw[1] = 255; raw[2] = 0; raw[3] = 0;
    r = tw_ed(ED_PATTERN, raw, 4, rep, &rn, 2000);
    int ok = r == ED_PATTERN && rep[10] == 4;
    for (int i = 0; ok && i < 4; i++) ok = rep[11 + 8 * i + 4] == 60 + i * 3 && (rep[11 + 8 * i] | rep[12 + 8 * i] << 8) == i * 4 * SEQ_TPS;
    EXPECT(ok, "PATTERN: the piano roll's notes not read back");
    trk = 1; wait_ms(100); open_pg(B_SEQ, PG_NOTES2); wait_ms(300); shot("notes-page");
    tap(B_PLAY); double pk = peak_over(2500); tap(B_PLAY);
    EXPECT(pk > 0.002, "the piano roll's pattern not heard");
    save_and_wait();
}
/* FX > DIST and FX > CHORUS: their knobs, heard on every track (PULSE too), kept with the project */
static void sc_fxpages(void)
{
    boot_wait(); tap(B_HOME); wait_ms(200);
    static const char *const T[4] = { "TAPE", "TUBE", "AMP", "FUZZ" }, *const C[4] = { "WARM", "WIDE", "STRING", "DETUNE" };
    tap(B_FX); wait_ms(250); turn(ENC_SELECT, 1); wait_ms(250); turn(ENC_PRESETS, 1); wait_ms(250); EXPECT(sticky == PG_DIST, "FX: not DIST after SENDS (%d)", sticky);
    turn(ENC_KNOB1, -4); wait_ms(200);
    for (int i = 0; i < 4; i++) {
        if (!i) { shot("dist-off"); turn(ENC_KNOB2, 60); wait_ms(200); EXPECT(base[trk][SP_DIST] > 0.4f, "DST did not turn"); }
        EXPECT(S.trk[trk].dst_type == i && !strcmp(V.knob[0].value, T[i]), "TYPE %d: %s", i, V.knob[0].value);
        char n[16]; snprintf(n, sizeof n, "dist-%s", T[i]); wait_ms(1200); shot(n); if (i < 3) turn(ENC_KNOB1, 1); wait_ms(200);
    }
    turn(ENC_KNOB3, -20); turn(ENC_KNOB4, -30); wait_ms(1500); shot("dist-tone-mix"); EXPECT(S.trk[trk].dst_tone < 64 && S.trk[trk].dst_mix < 127, "TONE, MIX");
    int t0 = trk; while (!is_drum(trk)) { turn(ENC_ALGORITHM, 1); wait_ms(200); }
    EXPECT(sticky == PG_DIST, "PULSE: DIST left (%d)", sticky); turn(ENC_KNOB2, 60); wait_ms(1500); shot("dist-pulse");
    play_on(GB_OWNER(OWN_KEY, 0), trk, 0, 1.0f); wait_ms(60); EXPECT(S.trk[trk].dst_w > 0.9f, "PULSE: DIST not heard (%.2f)", S.trk[trk].dst_w);
    open_pg(B_FX, PG_CHO);
    EXPECT(sticky == PG_CHO, "FX 4: not CHORUS (%d)", sticky);
    for (int i = 0; i < 4; i++) {
        EXPECT(S.cho_type == i && !strcmp(V.knob[0].value, C[i]), "CHORUS TYPE %d: %s", i, V.knob[0].value);
        char n[16]; snprintf(n, sizeof n, "cho-%s", C[i]); wait_ms(1200); shot(n); if (i < 3) turn(ENC_KNOB1, 1); wait_ms(200);
    }
    turn(ENC_KNOB3, 20); turn(ENC_KNOB4, -20); wait_ms(200); EXPECT(S.cho_depth > 0.5f && fxv[5] < 90, "DEPTH, TONE");
    turn(ENC_PRESETS, 1); wait_ms(1200); shot("dly"); EXPECT(sticky == PG_DLY, "not DELAY"); turn(ENC_PRESETS, 1); wait_ms(1200); shot("reverb"); EXPECT(sticky == PG_REV, "not REVERB"); open_pg(B_FX, PG_INSMIX); wait_ms(1200); shot("insert2"); EXPECT(sticky == PG_INSMIX, "FX: not INSERT's MIX (%d)", sticky);
    turn(ENC_KNOB1, -10); wait_ms(100); EXPECT(base[trk][SP_IMIX] < 1.0f, "INSERT 2: KNOB 1 is not MIX");
    check_project_roundtrip("FXPAGES"); EXPECT(S.trk[t0].dst_type == 3 && S.trk[t0].dst_tone < 64 && S.trk[t0].dst_mix < 127 && fxv[4] == 3 && fxv[5] < 90, "not kept with the project");
    uint8_t raw[4] = { 53, 0 }, rep[512]; uint32_t rn = 0; tw_ed(ED_HOME, raw, 2, rep, &rn, 2000); EXPECT(S.trk[0].dst_type == 0 && rep[50] == 3 && rep[53] == 0, "editor: DIST's TYPE");
}
/* what each button opens, as asked for: GLO > MUTE by the keys, FX's sends, PULSE's own pages; a button
 * reopens the page it showed last */
static void sc_kept(void)
{
    boot_wait(); tap(B_HOME); wait_ms(200);
    tap(B_GLO); wait_ms(250); turn(ENC_SELECT, 1); wait_ms(250); shot("glo-mute");
    EXPECT(sticky == PG_MUTE, "GLO, SELECT: not MUTE (%d)", sticky);
    int kb = -1; for (int k = 0; k < 27; k++) if (white_of[k] < 0 && punch_of_key(k) == 16) kb = k;
    int m0 = Q.t[0].mute; tapkey(kb); wait_ms(200);
    EXPECT(Q.t[0].mute != m0, "MUTE: the 1st black key did not mute DUST");
    tapkey(kb); wait_ms(200); uint16_t d0 = *dmute_p(); tapkey(0); wait_ms(200);
    EXPECT(*dmute_p() != d0, "MUTE: the 1st white key did not mute PULSE's KICK"); tapkey(0);
    tap(B_HOME); wait_ms(200); tap(B_FX); wait_ms(250); tap(B_FX); wait_ms(250); EXPECT(sticky == PG_PUNCH, "FX tapped again: PUNCH left (%d)", sticky); turn(ENC_SELECT, 1); wait_ms(250);
    EXPECT(sticky == PG_FX, "FX, SELECT: not the sends (%d)", sticky);
    float c0 = S.trk[trk].send_cho.tgt; turn(ENC_KNOB2, 10); wait_ms(200); shot("fx-sends");
    EXPECT(S.trk[trk].send_cho.tgt > c0, "FX: KNOB 2 did not turn CHO");
    turn(ENC_PRESETS, 1); wait_ms(250); EXPECT(sticky == PG_DIST, "FX, PRESETS: not DIST (%d)", sticky);
    tap(B_HOME); wait_ms(200);
    while (!is_drum(trk)) { turn(ENC_ALGORITHM, 1); wait_ms(200); }
    tap(B_SEL); wait_ms(250); EXPECT(sticky == PG_KIT, "PULSE SEL: not KIT (%d)", sticky);   /* (SEL = the kit, EDIT = the sound) */
    turn(ENC_SELECT, 1); wait_ms(250); EXPECT(sticky == PG_ENV, "PULSE SEL, SELECT: not TUNE (%d)", sticky);
    tap(B_ARP); wait_ms(250); EXPECT(sticky == PG_ROLL, "PULSE ARP: not ROLL (%d)", sticky);
    tap(B_ARP); wait_ms(250); EXPECT(sticky == PG_ROLL, "PULSE ARP again: not ROLL, its only page (%d)", sticky);
    tap(B_LFO); wait_ms(250); EXPECT(sticky == PG_DFILT, "PULSE LFO: not FILTER (%d)", sticky);   /* (FILTERS in FILTER, ENVELOPES in AMP) */
    tap(B_ENV); wait_ms(250); tap(B_ENV); wait_ms(250); EXPECT(sticky == PG_DAMP, "PULSE ENV twice: not AMP, its only page (%d)", sticky);
    tap(B_EDIT); wait_ms(250); EXPECT(sticky == PG_DSOUND, "PULSE EDIT: not SOUND (%d)", sticky);
    turn(ENC_SELECT, 1); wait_ms(250); EXPECT(sticky == PG_DSHAPE, "PULSE EDIT, SELECT: not SOURCE (%d)", sticky);
    tap(B_SEL); wait_ms(250); EXPECT(sticky == PG_ENV, "PULSE SEL: not the page it showed last, TUNE (%d)", sticky);
}
/* every page of every button (GRPS) on every track: so a page added is gone through too. It has its tab lit, something on
 * its knobs or a picture, no text cut; and with it open, another track chosen: a page that track has, from the same
 * button; back on the first: the page left there */
static const int PAGE_B[] = { B_EDIT, B_ENV, B_LFO, B_SEL, B_ARP, B_SEQ, B_FX, B_GLO, B_SAVE };
static const char *const PAGE_BN[] = { "EDIT", "ENV", "LFO", "SEL", "ARP", "SEQ", "FX", "GLO", "SAVE" };
static int page_bare(void)                        /* the page shown has nothing to turn, though it is no picture of its own */
{
    int n = 0; for (int k = 0; k < 4; k++) n += V.knob[k].label && V.knob[k].label[0];
    return !n && V.page != UI_LAUNCH && V.page != UI_SONG && V.page != UI_KEYS && sticky != PG_ROLL;
}
static void page_seen(void) { V.ntab = 0; for (int i = 0; i < 50 && !V.ntab; i++) wait_ms(10); }   /* (until the page asked for is the one shown) */
static void sc_pagetrk(void)
{
    static const struct { uint8_t t, mode; const char *name; } S0[] = { { 0, 0, "SAMPLE" }, { 0, 1, "SLICE" }, { 0, 2, "KIT" }, { 1, OM_OFF, "OFF" }, { 1, OM_OMNI, "OMNI" }, { 1, OM_SPLIT, "SPLIT" }, { 2, 0, "" }, { 3, 0, "" } };
    boot_wait(); wait_ms(3500); int n = 0; seq_song_set_count(&Q, 1);   /* (SONG with a line: its four knobs) */
    for (unsigned s = 0; s < sizeof S0 / sizeof *S0; s++) for (unsigned g = 0; g < sizeof PAGE_B / sizeof *PAGE_B; g++) {
        int t = S0[s].t, gr = grp_of(PAGE_B[g], t);
        if (!g) {
            if (!t) dust_on(S0[s].mode, -1); else om[OMV_MODE] = t == 1 ? S0[s].mode : OM_OFF;
            tap(B_HOME); select_track(t); wait_ms(60);
            printf("@P %s|%s|HOME|1/1|TRACKS|%s|%s|%s|%s\n", TRK_NAME[t], S0[s].name, V.knob[0].label, V.knob[1].label, V.knob[2].label, V.knob[3].label);
        }
        for (int i = 0; i < GRPS[gr].n; i++) {
            int pg = GRPS[gr].l[i], cut = ui_cuts;
            select_track(t); if (!pg_shown(pg)) continue;
            n++; go_page(pg); page_seen();
            printf("@P %s|%s|%s|%d/%d.%d/%d|%s", TRK_NAME[t], S0[s].name, PAGE_BN[g], V.tab_at + 1, V.ntab, V.tab_in + 1, V.tab_n[V.tab_at], V.tab[V.tab_at]);
            for (int k = 0; k < 4; k++) printf("|%s", V.knob[k].label && !V.knob[k].btn ? V.knob[k].label : "");
            printf("\n");
            EXPECT(sticky == pg && V.ntab && V.tab_at < V.ntab && !page_bare(), "%s, %s: page %d, %d tabs, %s", TRK_NAME[t], PG_NAME[pg], sticky, V.ntab, page_bare() ? "nothing on its knobs" : "its knobs shown");
            EXPECT(ui_cuts == cut, "%s, %s: '%s' cut", TRK_NAME[t], PG_NAME[pg], ui_cut_last);
            for (int u = 0; u < NTRK; u++) if (u != t) {
                select_track(u); page_seen(); int at, to = sticky, b = grp_at(to, u, &at);
                EXPECT(pg_shown(to) && b >= 0 && GRPS[b].btn == GRPS[gr].btn && V.ntab && !page_bare(), "%s, %s open, then %s: page %s", TRK_NAME[t], PG_NAME[pg], TRK_NAME[u], PG_NAME[to]);
                select_track(t); wait_ms(20);
                EXPECT(sticky == pg, "%s, %s open, %s chosen, back: page %s", TRK_NAME[t], PG_NAME[pg], TRK_NAME[u], PG_NAME[sticky]);
            }
        }
    }
    printf("[%8.3f]    %d pages\n", tw_s(), n);
}
/* every value of each engine as the screen writes it, and what the editor is told of them, for tests/values_test.js: its page must say the
 * same. @E an engine, @D its ED_DESC, @S its ED_SOUND (bytes), then @V a value, those it is read with (INSERT's TYPE, the two SYNCs), its texts */
static void val_texts(int t, int e, int k)
{
    const gb_pd *d = gb_pd_of(e, k); char b[24];
    if (!pdesc_of(e, k)->name[0]) return;
    EXPECT(strlen(pdesc_of(e, k)->name) < 8, "%s: a name too long for the editor", pdesc_of(e, k)->name);
    EXPECT(pdesc_of(e, k)->fmt != PF_PCT || (d->min == 0 && d->max == 127), "%s: a percent of %d..%d", pdesc_of(e, k)->name, d->min, d->max);
    printf("@V %d %d %d %d", k, gb_pv(base[t], SP_ITYPE), gb_pv(base[t], SP_LSYNC), gb_pv(base[t], SP_ESYNC));
    for (int v = d->min; v <= d->max; v++) { param_text(b, e, k, gb_nv(v, d->min, d->max)); printf("|%s", b); }
    printf("\n");
}
static void val_put(int t, int k, int v) { gb_patch_set(&S.trk[t].patch, k, v); base_of_track(t); }
static void sc_values(void)
{
    static const uint8_t EN[5][2] = { { 1, ENG_FM6 }, { 0, ENG_SAMPLE }, { 0, ENG_SLICE }, { 2, ENG_ACID }, { 3, ENG_DRUM } };
    boot_wait(); wait_ms(500);
    for (int i = 0; i < 5; i++) {
        int t = EN[i][0], e = EN[i][1]; uint8_t raw[2], rep[700]; uint32_t rn = 0;
        if (!t) dust_on(e == ENG_SLICE ? 1 : 0, -1); else if (t < 3) snd_load(t, preset_named(t == 1 ? "SOFT PAD" : "ACID 303"));
        select_track(t); wait_ms(60); val_put(t, SP_ITYPE, 1);
        printf("@E %d\n", e);
        raw[0] = (uint8_t)e; EXPECT(tw_ed(ED_DESC, raw, 1, rep, &rn, 2000) == ED_DESC, "DESC"); printf("@D"); for (uint32_t j = 0; j < rn; j++) printf(" %d", rep[j]); printf("\n");
        raw[0] = (uint8_t)t; EXPECT(tw_ed(ED_SOUND, raw, 1, rep, &rn, 2000) == ED_SOUND && rep[1] == e, "SOUND"); printf("@S"); for (uint32_t j = 0; j < rn; j++) printf(" %d", rep[j]); printf("\n");
        for (int k = 0; k < SP_N; k++) val_texts(t, e, k);
        for (unsigned j = 0; j < sizeof LOCKABLE; j++) if (lock_name(LOCKABLE[j])[0]) {   /* (@L: a lock of it, 0..255) */
            printf("@L %d", LOCKABLE[j]); for (int v = 0; v < 256; v++) { char b[24]; *lock_text(b, LOCKABLE[j], v) = 0; printf("|%s", b); } printf("\n");
        }
        for (int ty = 0; ty <= 6; ty += ty ? 1 : 5) { val_put(t, SP_ITYPE, ty); for (int k = SP_IA; k <= SP_IC; k++) val_texts(t, e, k); }   /* OFF, CRUSH, PHASR */
        val_put(t, SP_LSYNC, 7); val_texts(t, e, SP_LRATE); val_put(t, SP_LSYNC, 0);
        val_put(t, SP_ESYNC, 1); val_texts(t, e, SP_ATK); val_texts(t, e, SP_REL); val_put(t, SP_ESYNC, 0);
        if (e == ENG_ACID) { val_put(t, SP_E5, 1); val_texts(t, e, SP_A_PW); val_put(t, SP_E5, 0); }
    }
    gb_patch *p = &S.trk[MIDI_DRUM_TRACK].patch;               /* PULSE: every knob of each MODEL (@K model knob its last value) */
    for (int m = 0; m < DRUM_NMODEL; m++) {
        dk_turn(p, 2, GB_DK_MODEL, m - drum_knob_get(p, 2, GB_DK_MODEL)); EXPECT(drum_knob_get(p, 2, GB_DK_MODEL) == m, "MODEL %d", m);
        for (int f = 1; f < GB_DK_N; f++) if (drum_knob_name(p, 2, f)) {
            int hi = drum_knob_max(p, 2, f), y = f == GB_DK_PAN ? GB_DY_PAN : f == GB_DK_VELO ? GB_DY_VELO : -1; dk_turn(p, 2, f, -300); printf("@K %d %d %d", m, f, hi);
            for (int v = drum_knob_min(f); v <= hi; v++) {
                char b[24]; if (y >= 0) p->dy[2][y] = (int8_t)v; else dk_turn(p, 2, f, v - drum_knob_get(p, 2, f));   /* (those two go by 2) */
                *dk_text(b, p, 2, f) = 0; EXPECT(drum_knob_get(p, 2, f) == v, "model %d knob %d at %d, not %d", m, f, drum_knob_get(p, 2, f), v); printf("|%s", b);
            }
            printf("\n");
        }
    }
}
/* how loud, to be read (nothing is checked): the demo playing, each track alone, the drums, the synths, all; every fader at the top, a wav each */
static void sc_levels(void)
{
    static const char *const MIX[3] = { "drums", "synths", "all" };
    boot_wait(); for (int t = 0; t < NTRK; t++) sm_set(&S.trk[t].level, 1.0f);
    tap(B_PLAY); wait_ms(1000);
    for (int i = 0; i < NTRK + 3; i++) {
        for (int t = 0; t < NTRK; t++) Q.t[t].mute = (uint8_t)(i < NTRK ? t != i : i == NTRK ? !is_drum(t) : i == NTRK + 1 && is_drum(t));
        const char *nm = i < NTRK ? TRK_NAME[i] : MIX[i - NTRK]; wait_ms(300); tw_peak = 0; wav_on(nm); double r = rms_over(4000), pk = tw_peak; tw_wav_close();
        printf("[%8.3f]    %-7s peak %.3f, RMS %.4f\n", tw_s(), nm, pk, r);
    }
}
/* the keyboard, page by page: the keys play on every page but those whose keys have a role of their own (CLIPS, SONG, PUNCH, MUTE, PULSE's GRID).
 * @K: the page, a key, what it plays, to be compared before and after a change of the pages */
static void sc_pagekeys(void)
{
    static const struct { uint8_t t, mode; } S0[] = { { 0, 0 }, { 0, 1 }, { 0, 2 }, { 1, OM_OFF }, { 1, OM_OMNI }, { 1, OM_SPLIT }, { 2, 0 }, { 3, 0 } }; static const uint8_t K[3] = { 5, 8, 12 };
    boot_wait(); wait_ms(3500);
    for (unsigned s = 0; s < sizeof S0 / sizeof *S0; s++) for (int pg = 0, at; pg < PG_NPG; pg++) {
        int t = S0[s].t, own = pg == PG_CLIPS || pg == PG_SONG || pg == PG_PUNCH || pg == PG_MUTE || pg == PG_GRID, n = 0;
        if (!t) dust_on(S0[s].mode, -1); else om[OMV_MODE] = t == 1 ? S0[s].mode : OM_OFF;
        tap(B_HOME); select_track(t); wait_ms(30);
        if (pg != PG_TRACKS && pg != PG_SND && (grp_at(pg, t, &at) < 0 || !pg_shown(pg))) continue;
        go_page(pg); wait_ms(30);
        if (getenv("PAGE_SHOTS")) { char n[24]; snprintf(n, sizeof n, "%d-%d-%02d", t, S0[s].mode, pg); wait_ms(150); shot(n); }
        for (int k = 0; k < 3; k++) {
            keydown(K[k]); wait_ms(30); n += key_nn[K[k]] > 0; printf("@K %d %d %d %d %d:", t, S0[s].mode, pg, K[k], key_trk[K[k]]);
            for (int i = 0; i < key_nn[K[k]]; i++) printf(" %d", key_notes[K[k]][i]);
            printf("\n"); keyup(K[k]); wait_ms(20);
        }
        EXPECT(own ? !n || pg == PG_GRID : n, "%s, %s: %d keys of 3 play", TRK_NAME[t], PG_NAME[pg], n);
        if (pg == PG_MUTE) { for (int i = 0; i < NTRK; i++) Q.t[i].mute = 0; }
    }
}
/* what a page's knobs do whatever is around: PRESETS never the sound but on HOME; MENU's knobs over any page; the drums' GRID while it
 * records; REC over CLIPS; one turn of several notches never answers the question it has just asked */
static void sc_pagesafe(void)
{
    boot_wait(); wait_ms(3500); select_track(2); wait_ms(60);
    static const uint8_t P[] = { PG_RIFF, PG_RIFF2, PG_RIFF3, PG_RIFF4, PG_SEL, PG_PUNCH, PG_LFO };
    for (unsigned i = 0; i < sizeof P; i++) { tap(B_HOME); go_page(P[i]); wait_ms(60); int was = preset_of[trk]; turn(ENC_PRESETS, 1); wait_ms(100); EXPECT(preset_of[trk] == was, "%s: PRESETS took the sound away", PG_NAME[P[i]]); }
    { tap(B_HOME); wait_ms(60); int was = preset_of[trk]; turn(ENC_PRESETS, 1); wait_ms(100); EXPECT(preset_of[trk] != was, "HOME: PRESETS does nothing"); }
    static const uint8_t U[] = { PG_SEL, PG_RIFF, PG_RIFF4, PG_ROLL, PG_GRID, PG_SONG, PG_PUNCH, PG_LFO };
    int s = 1; while (s < HOME_NSEC - 1 && HOME_PG[s] != PG_REC) s++;
    for (unsigned i = 0; i < sizeof U; i++) {
        tap(B_HOME); select_track(U[i] == PG_ROLL || U[i] == PG_GRID ? 3 : 1); wait_ms(60); go_page(U[i]); wait_ms(60);
        open_menu(s); wait_ms(60); int k = rec_keep; turn(ENC_KNOB1, k ? -1 : 1); wait_ms(60);
        EXPECT(rec_keep != k, "MENU > REC over %s: KNOB 1 does nothing", PG_NAME[U[i]]); turn(ENC_KNOB1, k ? 1 : -1); wait_ms(60);
    }
    /* the drums' GRID while it records: its keys play, its knobs are SEQ's: said, and done */
    tap(B_HOME); select_track(3); wait_ms(60); go_page(PG_GRID); wait_ms(60); tap(B_REC); wait_ms(60); tap(B_PLAY); wait_ms(1500); tapkey(3); wait_ms(300); go_page(PG_GRID); wait_ms(1700);
    { int c = dg_cur, q = Q.t[3].quant, g = Q.t[3].gate; EXPECT(Q.recording, "not recording"); turn(ENC_KNOB2, -3); turn(ENC_KNOB3, -3); wait_ms(60);
      EXPECT(!strcmp(V.knob[1].label, "QUANT") && !strcmp(V.knob[2].label, "GATE") && Q.t[3].quant < q && Q.t[3].gate < g && dg_cur == c, "GRID while it records: %s %s shown, QUANT %d to %d, GATE %d to %d, step %d to %d", V.knob[1].label, V.knob[2].label, q, Q.t[3].quant, g, Q.t[3].gate, c, dg_cur);
      turn(ENC_KNOB2, 3); turn(ENC_KNOB3, 3); }
    tap(B_PLAY); wait_ms(300);
    /* REC armed over CLIPS: its own screen, and its tempo on SELECT: no scene moved out of sight */
    select_track(1); wait_ms(60); go_page(PG_CLIPS); wait_ms(60); tap(B_REC); wait_ms(1700);
    { float bpm = Q.bpm; int top = ln_top; turn(ENC_SELECT, 3); wait_ms(60); EXPECT(V.page != UI_LAUNCH && Q.bpm > bpm && ln_top == top, "REC over CLIPS: page %d, tempo %.0f to %.0f, scenes from %d to %d", V.page, (double)bpm, (double)Q.bpm, top, ln_top); }
    tap(B_REC); wait_ms(1700);
    /* TOOLS, CLEAR: one notch asks; three at once ask too, and erase nothing */
    for (int i = 0; i < 4; i++) { uint8_t nn = (uint8_t)(60 + i); seq_step_write(&Q, 1, i * 4, &nn, 1, 100); }
    { seq_pat *p = &Q.t[1].pat[Q.t[1].cur]; int n = p->n; uint32_t m = msg_mark(); go_page(PG_TOOLS); wait_ms(60); turn(ENC_KNOB1, 3); wait_ms(100);
      EXPECT(p->n == n, "TOOLS: one turn of three notches cleared the clip (%d notes, %d before)", p->n, n); EXPECT(said_since(m, "AGAIN: "), "TOOLS: CLEAR does not ask");
      wait_ms(800); turn(ENC_KNOB1, 1); wait_ms(100); EXPECT(!p->n, "TOOLS: CLEAR asked and turned again: %d notes left", p->n); }
}
/* what would lose something is asked, what loses nothing is done at once: SAVE > USER, SAVE > SCENES, MENU's LEARN CLEAR and calibration */
#define TURN1(k, wanted, what) do { uint32_t m_ = msg_mark(); wait_ms(700); turn(k, 2); wait_ms(100); EXPECT(said_since(m_, "AGAIN: ") == (wanted), "%s: %s", what, (wanted) ? "not asked" : "asked for nothing"); } while (0)
static void sc_asks(void)
{
    boot_wait(); wait_ms(3500); select_track(2); go_page(PG_USER); wait_ms(60);
    TURN1(ENC_KNOB4, 0, "USER: SAVE in an empty slot"); wait_ms(3500); EXPECT(us_used(0), "USER: SAVE did nothing");
    char was[16]; memcpy(was, us_name(0), 13); snd_load(2, preset_named("REESE")); wait_ms(100);
    TURN1(ENC_KNOB4, 1, "USER: SAVE over a sound"); wait_ms(100); EXPECT(!strcmp(us_name(0), was), "USER: SAVE, one turn, wrote over '%s': '%s'", was, us_name(0));
    TURN1(ENC_KNOB4, 0, "USER: SAVE, the second turn"); wait_ms(3500); EXPECT(!strcmp(us_name(0), "REESE"), "USER: SAVE, turned twice, kept '%s'", us_name(0));
    TURN1(ENC_KNOB3, 1, "USER: ERASE"); EXPECT(us_used(0), "USER: ERASE, one turn, erased");
    go_page(PG_SCENES); wait_ms(60); turn(ENC_KNOB1, 1); wait_ms(60);
    TURN1(ENC_KNOB4, 0, "SCENES: SAVE in an empty scene"); wait_ms(3500); EXPECT(scn_used(1), "SCENES: SAVE did nothing");
    TURN1(ENC_KNOB4, 1, "SCENES: SAVE over a scene"); go_arm = 0; TURN1(ENC_KNOB3, 1, "SCENES: ERASE"); go_arm = 0; EXPECT(scn_used(1), "SCENES: ERASE, one turn, erased");
    TURN1(ENC_KNOB2, 0, "SCENES: LOAD another scene"); wait_ms(200); EXPECT(Q.t[2].cur == 1 && Q.t[3].cur == 1, "SCENES: LOAD: ACID on %d, PULSE on %d", Q.t[2].cur + 1, Q.t[3].cur + 1);
    { uint8_t nn = 40; seq_pat *q = &Q.t[2].pat[1]; int n = q->n; seq_step_write(&Q, 2, 1, &nn, 1, 100); EXPECT(q->n != n, "no note written"); int c = q->n;
      TURN1(ENC_KNOB2, 1, "SCENES: LOAD, the scene playing, changed"); EXPECT(q->n == c, "SCENES: LOAD, one turn, lost the change");
      TURN1(ENC_KNOB2, 0, "SCENES: LOAD, the second turn"); EXPECT(q->n == n, "SCENES: LOAD, turned twice: %d notes, %d saved", q->n, n); }
    open_menu(5); wait_ms(60); EXPECT(HOME_PG[home_sec] == PG_MIDI2, "MENU's fifth section is not MIDI 2"); TURN1(ENC_KNOB4, 0, "LEARN CLEAR, no CC learnt");
    ml_tab[3] = 1; TURN1(ENC_KNOB4, 1, "LEARN CLEAR"); EXPECT(ml_count() == 1, "LEARN CLEAR, one turn, forgot them"); TURN1(ENC_KNOB4, 0, "LEARN CLEAR, the second turn"); EXPECT(!ml_count(), "LEARN CLEAR, turned twice: %d left", ml_count());
    tap(B_HOME); open_menu(HOME_SYS); wait_ms(60); TURN1(ENC_KNOB2, 1, "MENU's calibration"); EXPECT(cal_step < 0, "the calibration started, unasked"); shot("asks-calibration");
}
/* HALO's SOUND, its page's first knob: the voice alone. Its name is the one shown, its level its own, the sound's other settings stay; no
 * place of a bank that is not there; PRESETS goes on from it; the editor's the same */
static void voice_is(const char *when, int f, float gain, int trim)
{
    const gb_patch *p = &S.trk[1].patch; wait_ms(60);
    EXPECT(preset_of[1] == -f - 2 && !strcmp(V.sound[1], snd_name(f)) && fabsf(p->gain - gain) < 0.001f && gb_pv(base[1], SP_TRIM) == trim,
           "%s: sound %d '%s', gain %.3f, TRIM %d; %d '%s', %.3f, %d wanted", when, preset_of[1], V.sound[1], (double)p->gain, gb_pv(base[1], SP_TRIM), -f - 2, snd_name(f), (double)gain, trim);
}
static void sc_halosound(void)
{
    boot_wait(); select_track(1); int k = preset_named("SOFT PAD"); snd_load(1, k); go_page(PG_OSC); wait_ms(60);
    turn(ENC_KNOB2, 5); int br = gb_pv(base[1], SP_E2), wd = gb_pv(base[1], SP_E6);
    turn(ENC_KNOB1, 1); voice_is("SOUND right", preset_named("WOOD BARS"), 2.011f, 0);
    turn(ENC_KNOB1, 2); voice_is("SOUND at F8", preset_named("NYLON PICK"), 1.463f, 0);
    turn(ENC_KNOB1, 1); voice_is("past it, no bank there", LP_BASE, 1.0f, love_pads_trim[0]); EXPECT(!strcmp(V.knob[0].value, "P1"), "SOUND reads %s, not P1", V.knob[0].value);
    turn(ENC_KNOB1, -1); voice_is("and back", preset_named("NYLON PICK"), 1.463f, 0);
    EXPECT(gb_pv(base[1], SP_E2) == br && br && gb_pv(base[1], SP_E6) == wd && wd, "SOUND moved BRIGHT (%d, %d) or WIDTH (%d, %d)", br, gb_pv(base[1], SP_E2), wd, gb_pv(base[1], SP_E6));
    snd_load(1, LP_BASE + 16); base[1][SP_TRIM] = S.trk[1].patch.p[SP_TRIM] = gb_nv(love_pads_trim[16] + 6, -64, 63); wait_ms(60);
    turn(ENC_KNOB1, 3); voice_is("your 3 dB more kept", LP_BASE + 19, 1.0f, love_pads_trim[19] + 6);
    tap(B_HOME); wait_ms(100); turn(ENC_PRESETS, 1); wait_ms(100); EXPECT(preset_of[1] == LP_BASE + 20, "PRESETS after SOUND: %d, not the next one (%d)", preset_of[1], LP_BASE + 20);
    uint8_t raw[4] = { 1, SP_E7, 10, 0 }, rep[16]; uint32_t rn;                     /* (B3, from the editor: not there) */
    EXPECT(tw_ed(ED_SET, raw, 4, rep, &rn, 2000) == ED_SET && rep[2] == 7, "the editor's SOUND on a place with no voice: %d, not 7 (F8)", rep[2]);
    voice_is("from the editor", preset_named("NYLON PICK"), 1.463f, 0);
}
/* PULSE's kit is its clip's: a cell turned in a clip on another kit never writes into yours */
static void sc_kitclip(void)
{
    boot_wait(); select_track(3); tap(B_HOME); wait_ms(100); gb_patch *p = &S.trk[3].patch; uint8_t was[GB_DV_N];
#define KIT_SHOWN(name) do { wait_ms(100); EXPECT(!strcmp(V.sound[3], name), "PULSE shows '%s', not '%s'", V.sound[3], name); } while (0)
    seq_step_toggle(&Q, 3, 0, 0, 100); kit_choose(UKIT_N + 3); KIT_SHOWN("808");
    pat_go(1, 0, 3); wait_ms(600); kit_choose(1); dk_turn(p, 0, GB_DK_LOFI, 2); KIT_SHOWN("KIT 1"); EXPECT(!kit_blank(0), "KIT 1's kick turned: still INIT");
    memcpy(was, ukit[0][0], GB_DV_N);
    pat_go(0, 0, 3); wait_ms(600); KIT_SHOWN("808");
    dk_turn(p, 0, GB_DK_LOFI, 3); KIT_SHOWN("KIT 2"); EXPECT(!memcmp(ukit[0][0], was, GB_DV_N), "the 808's kick turned in clip 1: written into KIT 1");
    pat_go(2, 0, 3); wait_ms(600); kit_choose(3); wait_ms(100); memcpy(was, ukit[2][0], GB_DV_N);   /* (KIT 3, nothing turned yet: clip 3's all the same) */
    pat_go(3, 0, 3); wait_ms(600); kit_choose(UKIT_N + 4); dk_turn(p, 0, GB_DK_LOFI, 3); KIT_SHOWN("KIT 4");
    EXPECT(!memcmp(ukit[2][0], was, GB_DV_N), "the 909's kick turned in clip 4: written into KIT 3");
    memcpy(was, ukit[3][0], GB_DV_N); go_page(PG_TOOLS); for (int i = 0; i < 2; i++) { wait_ms(500); turn(ENC_KNOB2, 1); }
    KIT_SHOWN("INIT"); EXPECT(!kit_now() && !memcmp(ukit[3][0], was, GB_DV_N), "TOOLS > INIT on PULSE: kit %d, or KIT 4 changed", kit_now());
#undef KIT_SHOWN
}
/* a slot of yours on DUST, in each MODE; the project saved: its name and its level are there again at the next start (dustslot-reboot) */
static void sc_dustslot(void)
{
    boot_wait(); uint32_t len = make_slot(); int nz = send_sample(0, len, 384); wait_ms(500); EXPECT(nz > 0 && sm_kind(0) >= 0, "the slot: %d zones, kind %d", nz, sm_kind(0));
    for (int to = 2; to >= 0; to--) {
        dust_on(to, 0); wait_ms(100); const gb_patch *p = &S.trk[0].patch;
        EXPECT(preset_of[0] == SM_BASE && !strcmp(trk_snd(0), usr_label(0)) && fabsf(p->gain - snd_gain(SM_BASE, to)) < 0.001f && (p->engine == ENG_SLICE) == (to > 0) && dust_kit(p) == (to == 2),
               "DUST's MODE %d on the slot: sound %d '%s', gain %.3f, engine %d", to, preset_of[0], trk_snd(0), (double)p->gain, p->engine);
    }
    save_and_wait();
}
/* the TRANCE GATE and the INSERT on every track, every mode, the demo playing: their sound bounded, their cost too */
static void sc_fx(void)
{
    boot_wait();
    tap(B_PLAY); wait_ms(500);
    for (int mode = 1; mode <= 2; mode++) for (int pat = 1; pat <= 16; pat += 5) for (int rate = 0; rate < 6; rate += 2) {
        for (int t = 0; t < NTRK; t++) { gb_patch *p = &S.trk[t].patch; gb_patch_set(p, SP_SLCR, mode); gb_patch_set(p, SP_SLPAT, pat); gb_patch_set(p, SP_SLRATE, rate); gb_patch_set(p, SP_SLDEPTH, 127); }
        base_from_sound(); wait_ms(700);
    }
    for (int ty = 1; ty <= 8; ty++) {
        for (int t = 0; t < NTRK; t++) { gb_patch *p = &S.trk[t].patch; gb_patch_set(p, SP_ITYPE, ty); gb_patch_set(p, SP_IMIX, 127); }
        base_from_sound(); wait_ms(700);
    }
    EXPECT(!tw_wild, "the effects went beyond full scale");
    /* DLY: TIME past 1/4. turns PING-PONG on (PING), back down off; the longest time that fits */
    int dl = NDIV - 1; while (dly_frames(DIV[dl].b24) > DLY_MAX) dl--;
    open_pg(B_FX, PG_DLY);
    EXPECT(sticky == PG_DLY && !S.dly_pp, "DLY: page %d, ping-pong %d", sticky, S.dly_pp);
    turn(ENC_KNOB1, 30); wait_ms(1500); shot("dly-ping");
    EXPECT(S.dly_pp && dly_div == dl && !tw_wild, "DLY: ping-pong %d, time %d", S.dly_pp, dly_div);
    turn(ENC_KNOB1, -dl - 1);
    EXPECT(!S.dly_pp && dly_div == dl, "DLY: ping-pong %d, time %d", S.dly_pp, dly_div);
    tap(B_PLAY);
}
/* the editor: its LIVE page, its sequencer (cond, ratchet, locks), the song, the settings, the lists */
static int live(int op, int a, int b, int c, uint8_t *rep)
{
    uint8_t raw[4] = { (uint8_t)op, (uint8_t)a, (uint8_t)b, (uint8_t)c }; uint32_t rn;
    int r = tw_ed(ED_LIVE, raw, 4, rep, &rn, 2000);
    EXPECT(r == ED_LIVE && rn == 1 + 45 + 22 * NTRK + 17 + 9, "LIVE op %d: %d (%u bytes)", op, r, rn);
    return r;
}
/* the start's logo; then HOME tapped on TRACKS while the demo plays: TRACKS stays, the sound's cost unchanged */
static int cmp_d(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static double cost20(void) { double c[20]; for (int i = 0; i < 20; i++) { wait_ms(50); c[i] = (double)tw_half_cpu_ns; } qsort(c, 20, sizeof c[0], cmp_d); return 20.0 * 0.5 * (c[9] + c[10]); }
static void sc_vis(void)
{
    boot_wait();
    EXPECT(splash_on, "the start: no logo");
    wait_ms(300); shot("splash-0.7s"); wait_ms(700); shot("splash-1.7s");
    uint32_t m = msg_mark(); wait_ms(1200);
    EXPECT(!splash_on && !said_since(m, "SLOOP"), "the logo did not end by itself, or a popup with the version after it");
    tap(B_PLAY); wait_ms(600);
    EXPECT(Q.playing, "PLAY");
    double c0 = cost20();                                /* (the PC's own time, a half's: its median over 20, x 20) */
    for (int k = 0; k < 4; k++) { tap(B_HOME); wait_ms(300); EXPECT(sticky == PG_TRACKS && V.page == UI_TRACKS && !menu_on, "HOME on TRACKS: not TRACKS (page %d)", V.page); }
    {   /* LO CUT / HI CUT, together: LO CUT the track's own high-pass, HI CUT its filter's low-pass side */
        gb_smooth *f = &S.trk[trk].filt, *lc = &S.trk[trk].lcut;
        turn(ENC_KNOB3, 3); wait_ms(100); EXPECT(lc->tgt > 0.0f && V.knob[2].label, "LO CUT: no high-pass (%f)", (double)lc->tgt);
        turn(ENC_KNOB4, -3); wait_ms(100); EXPECT(lc->tgt > 0.0f && f->tgt == 0.0f, "HI CUT down from OFF: the LO CUT lost (%f)", (double)lc->tgt);
        turn(ENC_KNOB4, 5); wait_ms(100); EXPECT(f->tgt < 0.0f, "HI CUT: no low-pass (%f)", (double)f->tgt);
        EXPECT(lc->tgt > 0.0f, "HI CUT turned: the LO CUT lost (%f)", (double)lc->tgt);
        turn(ENC_KNOB3, 2); wait_ms(100); EXPECT(f->tgt < 0.0f, "LO CUT turned: the HI CUT lost (%f)", (double)f->tgt);
        shot("home-cut");
        turn(ENC_KNOB4, -50); wait_ms(300); EXPECT(f->tgt == 0.0f, "HI CUT down: not OFF (%f)", (double)f->tgt);
        turn(ENC_KNOB3, -50); wait_ms(300); EXPECT(lc->tgt == 0.0f, "LO CUT down: not OFF (%f)", (double)lc->tgt);
    }
    {   /* GLO > MIX: the 4 tracks, a KNOB a track; row FILTER: the DJ filter, HP right, LP left, a stop at OFF */
        gb_smooth *f = &S.trk[trk].filt; int kb = ENC_KNOB1 + trk;
        tap(B_GLO); wait_ms(200); EXPECT(sticky == PG_MIX && V.page == UI_TRACKS && V.mx_row == 1, "GLO: not MIX (%d)", sticky);
        { float bpm0 = Q.bpm; turn(ENC_PRESETS, 2); wait_ms(100); EXPECT(Q.bpm == bpm0 && mix_row == 2 && sticky == PG_MIX, "MIX: PRESETS x2 not FILTER, or the tempo moved (%d)", mix_row); }
        turn(kb, 3); wait_ms(100); EXPECT(f->tgt > 0.0f, "MIX FILTER: no high-pass (%f)", (double)f->tgt);
        for (int i = 0; i < 20 && f->tgt > 0.0f; i++) { turn(kb, -1); wait_ms(60); }
        EXPECT(f->tgt == 0.0f, "MIX FILTER: no stop at OFF (%f)", (double)f->tgt);
        turn(kb, -5); wait_ms(100); EXPECT(f->tgt < 0.0f, "MIX FILTER: no low-pass (%f)", (double)f->tgt);
        shot("mix-filter");
        for (int i = 0; i < 80 && f->tgt < 0.0f; i++) { turn(kb, 1); wait_ms(30); }
        turn(ENC_PRESETS, 3); wait_ms(100); EXPECT(sticky == PG_MIX && mix_row == 5, "MIX: PRESETS not REV (%d %d)", sticky, mix_row);
        turn(ENC_PRESETS, 1); wait_ms(100); EXPECT(sticky == PG_MUTE, "MIX: PRESETS past REV not MUTE (%d)", sticky); turn(ENC_PRESETS, -1); wait_ms(100); EXPECT(sticky == PG_MIX && mix_row == 5, "back from MUTE: %d, row %d", sticky, mix_row);
        turn(ENC_SELECT, 1); wait_ms(100); EXPECT(sticky == PG_MUTE, "MIX REV, SELECT: not MUTE (%d)", sticky);   /* (MIX > MUTE > TEMPO) */
        turn(ENC_SELECT, 1); wait_ms(100); EXPECT(sticky == PG_TEMPO, "MUTE, SELECT: not TEMPO (%d)", sticky);
        tap(B_HOME); wait_ms(300); EXPECT(sticky == PG_TRACKS && V.mx_row == 0, "HOME: not the tracks' view (%d)", sticky);
    }
    shot("home-tracks");
    double c1 = cost20();
    for (int k = 0; k < 2 && !(c1 < c0 * 1.6 + 2e5); k++) { double c = cost20(); if (c < c1) c1 = c; }   /* (measured again before concluding: the PC busy now and then) */
    printf("[%8.3f]    the sound's cost, before / after HOME: %.0f / %.0f us a half\n", tw_s(), c0 / 20e3, c1 / 20e3);
    EXPECT(c1 < c0 * 1.6 + 2e5, "HOME costs the sound: %.0f -> %.0f", c0, c1);
    /* SAVE tapped on TRACKS: CLIPS; SAVE on it: it stays */
    tap(B_SAVE); wait_ms(700); EXPECT(sticky == PG_CLIPS, "SAVE tapped: not LAUNCH (%d)", sticky);
    turn(ENC_SELECT, 2); wait_ms(300); EXPECT(sticky == PG_PROJ, "CLIPS, SELECT right x2: not PROJECT (page %d)", sticky);
    m = msg_mark(); turn(ENC_KNOB1, 1); EXPECT(wait_msg(m, "SAVED", 4000) && sticky == PG_PROJ, "PROJECT > SAVE: not saved (page %d)", sticky); wait_saved(3000);
    tap(B_HOME); wait_ms(300); EXPECT(sticky == PG_TRACKS, "HOME from the SONG pages: not TRACKS");
}
/* serve: the twin as an FM-1 on stdin / stdout for the web editor in a browser (tests/editor_e2e.js): each line
 * in, "M" and the hex of MIDI bytes sent to it ("S name": a screenshot; "Q": the end); each USB packet out, "M" and
 * its bytes. Simulated time kept near the clock's, so the page's polling sees a playing FM-1. */
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
static double wall_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9; }
static void serve_in(const uint8_t *m, uint32_t n)
{
    if (!n) return;
    if (m[0] == 0xF0) { for (uint32_t i = 0; i < n; ) { uint8_t pk[4]; i += (uint32_t)ed_usb_packet(m, n, i, pk); tw_usb_put_in(pk); } return; }
    for (uint32_t i = 0; i < n; ) {
        uint8_t st = m[i]; int len = midi_msg_len(st); if (len <= 0 || i + (uint32_t)len > n) break;
        uint8_t pk[4] = { (uint8_t)(st >> 4), st, len > 1 ? m[i + 1] : 0, len > 2 ? m[i + 2] : 0 }; tw_usb_put_in(pk); i += (uint32_t)len;
    }
}
static void sc_serve(void)
{
    boot_wait();
    fcntl(0, F_SETFL, fcntl(0, F_GETFL) | O_NONBLOCK);
    char line[8192]; size_t ln = 0; double w0 = wall_s(); uint64_t n0 = tw_ns;
    printf("READY\n"); fflush(stdout);
    for (;;) {
        char c; ssize_t r;
        while ((r = read(0, &c, 1)) == 1) {
            if (c != '\n') { if (ln < sizeof line - 1) line[ln++] = c; continue; }
            line[ln] = 0; ln = 0;
            if (line[0] == 'Q') return;
            if (line[0] == 'S') { shot(line + 2); printf("SHOT %s\n", line + 2); fflush(stdout); continue; }
            if (line[0] == 'M') { uint8_t m[2048]; uint32_t n = 0; for (char *p = line + 1; *p && n < sizeof m; ) { while (*p == ' ') p++; if (!*p) break; m[n++] = (uint8_t)strtoul(p, &p, 16); } serve_in(m, n); }
        }
        if (r == 0) return;                                   /* (stdin closed) */
        wait_ms(2);
        uint8_t pk[64][4]; uint32_t k = tw_usb_take_out(pk, 64);
        for (uint32_t j = 0; j < k; j++) { int nb = midi_usb_bytes(pk[j]); if (nb <= 0) continue; printf("M"); for (int b = 0; b < nb; b++) printf(" %02x", pk[j][1 + b]); printf("\n"); }
        if (k) fflush(stdout);
        double ahead = (double)(tw_ns - n0) * 1e-9 - (wall_s() - w0);
        if (ahead > 0.002) usleep((useconds_t)(ahead * 1e6));
    }
}
static void sc_editor2(void)
{
    boot_wait();
    uint8_t rep[700], raw[700]; uint32_t rn;
    EXPECT(tw_ed(ED_INFO, 0, 0, rep, &rn, 2000) == ED_INFO && rep[0] == ED_PROTO && !strcmp((char *)rep + 2, VERSION), "INFO: protocol %d, '%s'", rep[0], (char *)rep + 2);
    live(5, 1, 0, 0, rep); wait_ms(800); live(0, 0, 0, 0, rep);
    EXPECT(rep[1] & 1, "LIVE: PLAY not playing");
    EXPECT(rep[1 + 45 + 22 * 3 + 13] > 0 || rep[1 + 45 + 13] > 0, "LIVE: no meter moves");
    live(4, 1, 0, 100, rep); EXPECT(fabsf(S.trk[1].level.tgt - 100.0f / 127.0f) < 0.01f, "LIVE: level not set");
    live(4, 2, 6, 1, rep); EXPECT(Q.t[2].mute, "LIVE: mute not set"); live(4, 2, 0, 90, rep); EXPECT(Q.t[2].mute, "LIVE: a muted track's level set opened it");
    live(4, 2, 6, 0, rep); live(4, 0, 7, 1, rep); EXPECT(solo[0], "LIVE: solo"); live(4, 0, 7, 0, rep);
    live(6, 255, 1, 0, rep); wait_ms(2500); EXPECT(Q.t[0].cur == 1, "LIVE: the pattern queued did not come (%d)", Q.t[0].cur);
    live(6, 255, 0, 0, rep); wait_ms(2500);
    live(7, 1, 0, 0, rep); EXPECT(rep[1 + 13] == 1, "LIVE: the punch-in"); wait_ms(300); live(7, 255, 0, 0, rep);
    live(8, 100, 0, 0, rep); wait_ms(100); EXPECT(fabsf(S.master.tgt - 0.5f * (100.f / 126.f) * (100.f / 126.f)) < 0.01f, "LIVE: master");
    live(8, 127, 0, 0, rep);
    live(9, 3, 0, 0, rep); EXPECT(trk == 3, "LIVE: select");
    int np = preset_named("GLASS BELL"); live(10, 1, np & 255, np >> 8, rep); EXPECT(np >= 0 && preset_of[1] == np, "LIVE: preset (%d %d)", preset_of[1], np);
    live(13, 1250 & 255, 1250 >> 8, 30, rep); EXPECT(fabsf(Q.bpm - 125.0f) < 0.01f && Q.swing == 30, "LIVE: bpm swing");
    live(12, 1, 0, 0, rep); wait_ms(100); EXPECT(S.throw_rev.tgt > 0.5f, "LIVE: throw"); live(12, 0, 0, 0, rep);
    /* the virtual panel: GLO held + black key 1 mutes track 1 (as on the FM-1) */
    int m0 = Q.t[0].mute, kb1 = 0; while (white_of[kb1] >= 0) kb1++;
    live(1, B_GLO, 1, 0, rep); wait_ms(60); live(2, kb1, 1, 0, rep); wait_ms(60); live(2, kb1, 0, 0, rep); wait_ms(60); live(1, B_GLO, 0, 0, rep); wait_ms(200);
    EXPECT(Q.t[0].mute != m0, "LIVE: GLO + black key 1 from the editor did not mute track 1");
    if (Q.t[0].mute) seq_mute(&Q, 0, 0);
    live(3, ENC_ALGORITHM, 1, 0, rep); wait_ms(200);
    live(16, 1, 0, SEQ_DIV_8, rep); EXPECT(Q.t[1].div == SEQ_DIV_8 && rep[1 + 45 + 22 + 18] == SEQ_DIV_8, "LIVE: DIV");
    live(16, 1, 0, SEQ_DIV_16, rep);
    live(11, 2, 3, (uint8_t)-2, rep); EXPECT(rep[1 + 45 + 22 * NTRK + 2] == ((3 + 8) << 4 | (-2 + 4)), "LIVE: a drum pad's TUNE DECAY back (%02x)", rep[1 + 45 + 22 * NTRK + 2]);
    live(11, 2, 0, 0, rep);
    {   /* GLUE COLOUR DUCK from the editor, and back in the state */
        float g = S.glue, ti = S.tilt; uint8_t dk = S.duck_trk[1];
        live(22, 0, 40, 0, rep); live(22, 2, 130, 0, rep); live(22, 6, 55, 0, rep);
        uint8_t *x = rep + 1 + 45 + 22 * NTRK + 17;
        EXPECT(x[0] == 40 && x[2] == 130 && x[6] == 55 && S.duck_trk[1] == 55, "LIVE: GLUE COLOUR DUCK (%d %d %d)", x[0], x[2], x[6]);
        S.glue = g; S.tilt = ti; S.duck_trk[1] = dk;
    }
    live(5, 0, 0, 0, rep); wait_ms(300);
    /* a pattern with conditions, ratchets, locks */
    raw[0] = 1; raw[1] = 3; raw[2] = 0; raw[3] = 0; raw[4] = 32; raw[5] = 0; raw[6] = 3;
    for (int i = 0; i < 3; i++) { uint8_t *o = raw + 7 + 8 * i; uint32_t t = (uint32_t)i * 4u * SEQ_TPS; o[0] = (uint8_t)t; o[1] = (uint8_t)(t >> 8); o[2] = SEQ_TPS; o[3] = 0; o[4] = (uint8_t)(50 + i); o[5] = 90; o[6] = i == 1 ? SEQ_FILL : SEQ_CHANCE + 5; o[7] = (uint8_t)(i == 2 ? 3 | SEQ_ACCENT : 1); }
    EXPECT(tw_ed(ED_NOTES, raw, 7 + 24, rep, &rn, 2000) == ED_NOTES && (rep[2] | rep[3] << 8) == 3, "NOTES");
    raw[0] = 1; raw[1] = 3; raw[2] = 2; raw[3] = 4; raw[4] = 6; raw[5] = 200; raw[6] = 8; raw[7] = SEQ_LK_LEVEL; raw[8] = 50;
    EXPECT(tw_ed(ED_LOCKS, raw, 9, rep, &rn, 2000) == ED_LOCKS && rep[2] == 2, "LOCKS");
    raw[0] = 1; raw[1] = 3; raw[2] = 0; raw[3] = 0;
    EXPECT(tw_ed(ED_PATTERN, raw, 4, rep, &rn, 2000) == ED_PATTERN, "PATTERN");
    EXPECT(rep[10] == 3 && rep[11 + 8 + 6] == SEQ_FILL && rep[11 + 16 + 7] == (3 | SEQ_ACCENT) && (rep[2] | rep[3] << 8) == 32, "PATTERN: the notes");
    EXPECT(rn == 11 + 24 + 1 + 6 && rep[35] == 2 && rep[36 + 3] == 8 && rep[36 + 4] == SEQ_LK_LEVEL, "PATTERN: the locks (%u)", rn);
    /* the song */
    raw[0] = 0; raw[1] = 2; raw[2] = 8; raw[3] = 0;
    uint8_t *e = raw + 4; memset(e, 0, 16); e[0] = 0; e[3] = 0; e[4] = 1; e[8] = 4; e[11] = 2; e[12] = 3;
    EXPECT(tw_ed(ED_SONG, raw, 4 + 16, rep, &rn, 2000) == ED_SONG && rep[1] == 2 && Q.song_len == 8 && Q.song[1].bar == 4 && Q.song[1].pat[1] == 3, "SONG");
    /* the settings */
    raw[0] = HS_ACCEL; raw[1] = 0; EXPECT(tw_ed(ED_HOME, raw, 2, rep, &rn, 2000) == ED_HOME && hs[HS_ACCEL] == 0 && rep[HS_ACCEL] == 0, "HOME");
    raw[0] = 41; raw[1] = 4; tw_ed(ED_HOME, raw, 2, rep, &rn, 2000); EXPECT(dly_div == 4, "HOME: the delay's division");
    { static const uint8_t to[3][2] = { { 69, 99 }, { 70, 1 }, { 71, 10 } }; for (int i = 0; i < 3; i++) { memcpy(raw, to[i], 2); tw_ed(ED_HOME, raw, 2, rep, &rn, 2000); } }
    EXPECT(rep[rn - 5] == 95 && rep[rn - 4] == 1 && rep[rn - 3] == 30 && S.dly_pp, "HOME: the delay's FDBK %d, PING %d, the reverb's SIZE %d, not as far as their knobs go (95, 1, 30)", rep[rn - 5], rep[rn - 4], rep[rn - 3]);
    /* a PULSE cell's LEVEL, after its engine's knobs */
    raw[0] = 19; raw[1] = 3; raw[2] = GB_DK_N; raw[3] = (uint8_t)-7; { const uint8_t *x = rep + 1 + 45 + 22 * NTRK + 26 + 17 + 8 * GB_DK_N;
        EXPECT(tw_ed(ED_LIVE, raw, 4, rep, &rn, 2000) == ED_LIVE && x + 8 == rep + rn && !memcmp(x, "LEVEL", 6) && (int8_t)x[6] == -7 && x[7] == GB_DLEV_MAX && gb_dlev(S.trk[3].patch.ddec[3]) == -7, "LIVE: a cell's LEVEL: '%.6s' %d", x, (int8_t)x[6]); }
    /* the lists */
    for (int t = 0; t < NTRK; t++) {                      /* (each track's sounds: SOUNDS' own, every category in its order) */
        int at = 0, bad = 0, want = 0, titles = 0, more = 1;
        for (int c = 0; c < SB_NCAT; c++) { int16_t o[16]; for (int i = 0, m = sb_list(t, c, 0, o); i < m; i++) { if (i && !(i & 15)) sb_list(t, c, i, o); want += o[i & 15] >= 0; } }
        for (int cat = -1, k = 0; more && !bad; ) {
            raw[0] = (uint8_t)(8 + t); raw[1] = (uint8_t)k; raw[2] = (uint8_t)(k >> 8); if (tw_ed(ED_NAMES, raw, 3, rep, &rn, 2000) != ED_NAMES) { bad = 1; break; }
            int cnt = rep[5], total = rep[3] | rep[4] << 8;
            for (int i = 0; i < cnt; i++) { const uint8_t *x = rep + 6 + 15 * i; int f = x[0] | x[1] << 8; char nm[14] = ""; memcpy(nm, x + 2, 13);
                if (f == 0xFFFF) { titles++; do cat++; while (cat < SB_NCAT && strcmp(sb_cat_name(cat), nm)); bad += cat == SB_NCAT; } else { at++; bad += strncmp(nm, snd_name(f), 13) || !trk_takes(t, snd_eng(f)); } }
            k += cnt; more = cnt && k < total;
        }
        printf("[%8.3f]    NAMES: track %d, %d sounds in %d categories\n", tw_s(), t + 1, at, titles);
        EXPECT(!bad && at == want && (t == 0 || (at > 0 && titles > 0)), "NAMES: track %d's sounds not SOUNDS' (%d, %d wanted, %d wrong)", t + 1, at, want, bad);
    }
    /* a sound kept among yours from the page: its name, its level and its arpeggio with it, there again when it is chosen */
    snd_load(2, preset_named("REESE")); float g = S.trk[2].patch.gain; arpc[2].mode = AM_CONV; arpc[2].rate = 6; arpc[2].gate = 30;
    raw[0] = 25; raw[1] = 2; raw[2] = 4; raw[3] = K_LEAD; memcpy(raw + 4, "MINE", 4);
    EXPECT(tw_ed(ED_LIVE, raw, 8, rep, &rn, 2000) == ED_LIVE, "LIVE: a sound kept: not answered"); wait_saved(5000);
    snd_load(2, preset_named("ACID 303")); arpc[2].rate = 3; arpc[2].gate = 50; live(10, 2, (US_BASE + 4) & 255, (US_BASE + 4) >> 8, rep);
    EXPECT(preset_of[2] == US_BASE + 4 && !strcmp(us_name(4), "MINE") && fabsf(S.trk[2].patch.gain - g) < 0.001f && arpc[2].mode == AM_CONV && arpc[2].rate == 6 && arpc[2].gate == 30,
           "LIVE: the sound kept back on its track: %d '%s', gain %.3f (%.3f), ARP %d RATE %d GATE %d", preset_of[2], us_name(4), (double)S.trk[2].patch.gain, (double)g, arpc[2].mode, arpc[2].rate, arpc[2].gate);
    save_and_wait();
}
/* a save under every factory sound. While the project is written the flash window is off, and nothing may
 * read through it: not a sample, not the bank's header. Every sound in turn on a synth track (a kit on the drums), a note held, the project
 * saved while it sounds: the twin stops at the first read of the window. */
static void sc_banksave(void)
{
    boot_wait();
    int saves = 0;
    for (int i = 0; i < gb_npresets; i++) {
        int t = gb_presets[i].engine == ENG_DRUM ? 2 : 0;
        if (is_drum(t) != (gb_presets[i].engine == ENG_DRUM)) continue;
        S.trk[t].patch.engine = gb_presets[i].engine;
        preset_apply(&S, t, i); snd_on(t, i, 0);
        trk = t;
        keydown(3); keydown(7); wait_ms(120);
        uint32_t m = msg_mark(); save_project(1);
        wait_ms(40); keyup(3); keydown(5);                   /* (a note begun during the save, too) */
        EXPECT(wait_msg(m, "SAVED", 5000), "sound %s: no PROJECT SAVED", gb_presets[i].name);
        wait_saved(5000); keyup(7); keyup(5); wait_ms(60); saves++;
    }
    for (int tx = 1; tx <= 12; tx++) {                       /* the texture's sources (the user slots among them) */
        S.tx[0] = (uint8_t)tx; S.tx[1] = 100;
        uint32_t m = msg_mark(); save_project(1);
        EXPECT(wait_msg(m, "SAVED", 5000), "texture %d: no PROJECT SAVED", tx); wait_saved(5000); saves++;
    }
    printf("[%8.3f]    banksave: %d saves\n", tw_s(), saves);
}
/* the punch-ins chained, as hands do on a stage: FX held,
 * key after key, the next pressed before the last let go, at every speed; FX let go in the middle; the transport,
 * the tempo, the sends changed under them. The sound bounded, no spike, the firmware answering all along */
static int key_of_punch(int pk) { for (int k = 0; k < 27; k++) if (punch_of_key(k) == pk) return k; return 0; }
static void sc_punch(void)
{
    boot_wait();
    tap(B_PLAY); wait_ms(800);
    {   /* FX let go before the key: the punch-in goes on until the key is let go */
        int k = key_of_punch(PK_ECHO);
        press(B_FX); wait_ms(100); keydown(k); wait_ms(300); release(B_FX); wait_ms(300);
        EXPECT(punch_key == k, "FX let go, the key held: the punch-in stopped");
        keyup(k); wait_ms(200);
        EXPECT(punch_key < 0, "the key let go: the punch-in goes on");
    }
    static const int CH[][4] = { { PK_GATE, PK_ECHO, PK_LOOP16, PK_LOOP32 }, { PK_ECHO, PK_LOOP8, PK_REVERSE, PK_GATE },
                                 { PK_LOOP16, PK_TAPESTOP, PK_ECHO, PK_FREEZE }, { PK_REWIND, PK_ECHO, PK_HALF, PK_GATE },
                                 { PK_STUTTER, PK_FLANGER, PK_ECHO, PK_LOOP4 }, { PK_ECHO, PK_ECHO, PK_LOOP16, PK_ECHO } };
    double secs = getenv("TWIN_SECS") ? atof(getenv("TWIN_SECS")) : 120.0;
    uint64_t end = tw_ns + (uint64_t)(secs * 1e9); int chains = 0;
    while (tw_ns < end) {
        int c = (int)(tw_rnd() % 7), speed = (int)(tw_rnd() % 4);
        static const double HOLD[4] = { 40, 160, 600, 2200 };
        int lockit = getenv("TWIN_LOCK") ? 1 : (int)(tw_rnd() % 2);   /* (FX locked, HOME: how that freeze came) */
        press(B_FX);
        if (lockit) { tap(B_HOME); release(B_FX); EXPECT(locked & (1u << BTN_FX), "FX + HOME did not lock the layer"); }
        int prev = -1;
        for (int i = 0; i < 4 + (int)(tw_rnd() % 6); i++) {
            int pk = c < 6 && i < 4 ? CH[c][i] : (int)(tw_rnd() % PK_N), k = key_of_punch(pk);
            keydown(k);
            if (prev >= 0 && (tw_rnd() & 1)) keyup(prev);         /* (legato: the last let go after the next, or before) */
            wait_ms(HOLD[speed] * (0.5 + (double)(tw_rnd() % 100) / 100.0));
            if (prev >= 0) keyup(prev);
            prev = k;
            if (!lockit && tw_rnd() % 9 == 0) { release(B_FX); wait_ms(tw_rnd() % 300); press(B_FX); }
            if (tw_rnd() % 11 == 0) tap(B_PLAY);
            if (tw_rnd() % 13 == 0) turn(ENC_SELECT, (int)(tw_rnd() % 9) - 4);
            if (tw_rnd() % 15 == 0) { press(B_OCTU); wait_ms(200); release(B_OCTU); }
        }
        if (lockit) { if (tw_rnd() & 1) { keyup(prev); tap(B_FX); } else { tap(B_FX); keyup(prev); } }   /* (FX tapped: the lock let go) */
        else if (tw_rnd() & 1) { keyup(prev); release(B_FX); } else { release(B_FX); keyup(prev); }
        wait_ms(tw_rnd() % 700);
        if (!Q.playing && tw_rnd() % 2) tap(B_PLAY);
        chains++;
    }
    printf("[%8.3f]    punch: %d chains\n", tw_s(), chains);
    tw_btn = 0; tw_keys = 0; wait_ms(2000);
    EXPECT(S.pk.fx < 0 && S.pk.want < 0, "a punch-in stayed on (fx %d, want %d)", S.pk.fx, S.pk.want);
    EXPECT(S.pk.lend == 0, "the delay's memory was not given back (%d)", S.pk.lend);
    EXPECT(!tw_wild, "the sound went beyond full scale (%d samples)", tw_wild);
    if (Q.playing) tap(B_PLAY);
}
/* the restart report: a crumb as a run stopped in the mix with ECHO held would leave it, read as the next start */
static void sc_crumb(void)
{
    boot_wait();
    crumb.magic = CRUMB_MAGIC; crumb.fx = PK_ECHO + 1; crumb.blocks = 689u * 200u; crumb.load = 97u; crumb.voices = 24u; crumb_at(W_MIX);
    crumb_report(); printf("[%8.3f]    crumb: \"%s\"\n", tw_s(), crash_msg);
    EXPECT(!strcmp(crash_msg, "RESTART IN MIX/FX · ECHO · 3 MIN · CPU 97% · 24 V · R01"), "the report reads \"%s\"", crash_msg);
    /* the longest: still whole */
    crumb.fx = PK_TAPESTOP + 1; crumb.blocks = 689u * 3540u; crumb.load = 999u; crumb.voices = 99u; crumb_report();
    { int n = (int)strlen(crash_msg); printf("[%8.3f]    crumb: \"%s\" (%d bytes)\n", tw_s(), crash_msg, n);
      EXPECT(n < (int)sizeof crash_msg - 1 && strstr(crash_msg, " · R01"), "the longest report cut: \"%s\"", crash_msg); }
    /* HOME > SYSTEM shows it, until a power-off */
    { int was = sticky; splash_on = 0; sticky = PG_TRACKS; wait_ms(100); open_menu(HOME_SYS); wait_ms(3000); EXPECT(V.note == crash_msg, "SYSTEM does not show the last stop (page %d note %s)", V.page, V.note ? V.note : "-"); wait_ms(400); shot("system-crash"); tap(B_HOME); wait_ms(200); sticky = was; wait_ms(100); }
    crumb.load = 1000u; crumb.voices = 100u;
    crumb.magic ^= 1u; crumb_report();
    EXPECT(crash_msg[0] == 0, "a crumb without its magic was reported: \"%s\"", crash_msg);
    crumb.magic = CRUMB_MAGIC; crumb.fx = 0; crumb.blocks = 689u * 9u; crumb_at(W_SCREEN); crumb_report();
    EXPECT(!strcmp(crash_msg, "RESTART IN SCREEN · 9 S · R01"), "the report reads \"%s\"", crash_msg);
}
/* a value gone wrong in the effects (what a float trap would have turned into a restart): one block silent,
 * the effects cleared, the sound back */
static void sc_nan(void)
{
    boot_wait(); tap(B_PLAY); wait_ms(1500);
    S.rev_lp[0] = NAN; S.dly_lp[1] = INFINITY;
    wait_ms(30);
    int bad = 0; for (int n = 0; n < GB_BLOCK; n++) bad += !isfinite(snd_last_l[n]) || !isfinite(snd_last_r[n]);
    EXPECT(!bad, "the output still carries %d values gone wrong", bad);
    EXPECT(isfinite(S.rev_lp[0]) && isfinite(S.dly_lp[1]), "the effects kept the values gone wrong");
    wait_ms(2500);
    float pk = 0; for (int n = 0; n < GB_BLOCK; n++) pk = fmaxf(pk, fabsf(snd_last_l[n]));
    printf("[%8.3f]    nan: the output's peak again %.3f\n", tw_s(), pk);
    EXPECT(pk > 0.001f, "the sound did not come back (peak %.4f)", pk);
    /* values gone wrong that the lines' clearing does not reach: the master's gain, a track's level and send, the
     * chorus's phase: put right too, or the guard would clear 200 KB at every block */
    uint32_t p0 = S.panics;
    S.master.cur = S.master.tgt = NAN; S.trk[1].level.cur = INFINITY; S.trk[2].send_rev.tgt = NAN; S.cho_ph = NAN;
    wait_ms(3000);
    printf("[%8.3f]    nan: %u panics for the second lot\n", tw_s(), S.panics - p0);
    EXPECT(S.panics - p0 <= 3u, "the guard caught them again and again (%u)", S.panics - p0);
    EXPECT(isfinite(S.master.cur) && isfinite(S.trk[1].level.cur) && isfinite(S.trk[2].send_rev.tgt) && isfinite(S.cho_ph), "a value stayed wrong");
    tw_pot = 900; wait_ms(1500);                          /* (MASTER turned: its gain from the knob again) */
    pk = 0; for (int n = 0; n < GB_BLOCK; n++) pk = fmaxf(pk, fabsf(snd_last_l[n]));
    printf("[%8.3f]    nan: the output's peak again %.3f\n", tw_s(), pk);
    EXPECT(pk > 0.001f, "the sound did not come back after the second lot (peak %.4f)", pk);
    tap(B_PLAY);
}
static void set_sound(int t, const char *name)
{
    int np = preset_named(name); EXPECT(np >= 0, "no sound %s", name); if (np < 0) return;
    S.trk[t].patch.engine = gb_presets[np].engine; preset_apply(&S, t, np); snd_on(t, np, 0);
}
static void note(int t, int step, int n, int vel, int len16)
{
    seq_step_toggle(&Q, t, step, n, vel);
    seq_pat *pt = &Q.t[t].pat[Q.t[t].cur];
    for (int i = 0; i < pt->n; i++) if (pt->ev[i].tick == (uint32_t)(step * SEQ_TPS) && pt->ev[i].note == n) pt->ev[i].len = (uint16_t)(len16 * SEQ_TPS - 2);
}
/* LAUNCH shows the four scenes on the keys, each its name and colour from the editor (LIVE op 23,
 * NAMES kind 5), kept with the project */
static void sc_scenes(void)
{
    boot_wait(); wait_ms(800);
    static const char *const NM[4] = { "intro", "  DROP!", "BREAK1LONGER", "" };
    uint8_t raw[16], rep[1024]; uint32_t rn;
    for (int i = 0; i < 4; i++) { raw[0] = 23; raw[1] = (uint8_t)i; raw[2] = (uint8_t)(i == 3 ? 0 : 2 * i + 1); int n = 3; for (const char *c = NM[i]; *c && n < 16; c++) raw[n++] = (uint8_t)*c; tw_ed(ED_LIVE, raw, (uint32_t)n, rep, &rn, 2000); }
    EXPECT(!memcmp(scn[0], "INTRO\0", 6) && scn[0][6] == 1 && !memcmp(scn[1], "DROP!\0", 6) && !memcmp(scn[2], "BREAK1", 6) && scn[2][6] == 5 && !scn[3][0] && !scn[3][6],
           "scenes' names: %.6s %.6s %.6s", (const char *)scn[0], (const char *)scn[1], (const char *)scn[2]);
    raw[0] = 5; raw[1] = 0; raw[2] = 0;
    EXPECT(tw_ed(ED_NAMES, raw, 3, rep, &rn, 2000) == ED_NAMES && (rep[3] | rep[4] << 8) == SEQ_NPAT && rep[6 + 15] == 3 && !memcmp(rep + 6 + 15 + 2, "DROP!", 6), "NAMES 5: the scenes");
    static const char *const CN[3] = { "bass a", "KICKS", "x" };
    for (int i = 0; i < 3; i++) { raw[0] = 24; raw[1] = (uint8_t)((i == 2 ? 1 : i == 0 ? 2 : 3) << 4 | (i == 2 ? 1 : 0)); int n = 2; for (const char *c = CN[i]; *c && n < 16; c++) raw[n++] = (uint8_t)*c; tw_ed(ED_LIVE, raw, (uint32_t)n, rep, &rn, 2000); }
    EXPECT(!memcmp(cln[2][0], "BASS A", 6) && !memcmp(cln[3][0], "KICKS", 6) && !memcmp(cln[1][1], "X", 2), "clips' names: %.6s %.6s", (const char *)cln[2][0], (const char *)cln[3][0]);
    raw[0] = 6; raw[1] = 2 * SEQ_NPAT; raw[2] = 0;
    EXPECT(tw_ed(ED_NAMES, raw, 3, rep, &rn, 2000) == ED_NAMES && (rep[3] | rep[4] << 8) == NTRK * SEQ_NPAT && !memcmp(rep + 6 + 2, "BASS A", 6), "NAMES 6: the clips");
    note(0, 0, 60, 100, 1); note(3, 0, 36, 100, 1); tap(B_PLAY); wait_ms(600);
    tap(B_SAVE); wait_ms(400); EXPECT(sticky == PG_CLIPS, "SAVE on TRACKS: not LAUNCH (%d)", sticky); shot("scenes");
    check_project_roundtrip("scenes");
    turn(ENC_PRESETS, 1); wait_ms(300); shot("scenes2");
    tap(B_PLAY);
}
/* SAVE > PROJECT, the 3rd SAVE page: SAVE (KNOB 4) writes the project; NEW (KNOB 2) asks, then does it */
static void sc_saveproj(void)
{
    boot_wait(); wait_ms(800);
    tap(B_SAVE); wait_ms(200); EXPECT(sticky == PG_CLIPS, "SAVE on TRACKS: not LAUNCH (%d)", sticky); shot("launch");
    tap(B_SAVE); wait_ms(200); EXPECT(sticky == PG_CLIPS, "SAVE again: not LAUNCH, its first page (%d)", sticky);
    turn(ENC_SELECT, 2); wait_ms(200); EXPECT(sticky == PG_PROJ, "CLIPS, SELECT right x2: not PROJECT (%d)", sticky); shot("project");
    turn(ENC_KNOB1, 1); for (int i = 0; i < 400 && !(proj_used && !saving); i++) wait_ms(10); wait_ms(300);
    EXPECT(proj_used && !saving, "PROJECT > SAVE: nothing saved (used %d, saving %d)", proj_used, saving);
    tempo(130.0f); wait_ms(100);
    turn(ENC_KNOB2, 1); wait_ms(200); EXPECT(Q.bpm > 125.0f, "PROJECT > NEW: done at the first turn");
    wait_ms(500); turn(ENC_KNOB2, 1); wait_ms(400);
    EXPECT(Q.bpm < 125.0f, "PROJECT > NEW asked again: not a new project (%.0f BPM)", Q.bpm);
    tap(B_SAVE); wait_ms(200); EXPECT(sticky == PG_CLIPS, "SAVE on PROJECT: not LAUNCH again (%d)", sticky);
    turn(ENC_SELECT, 2); wait_ms(200); EXPECT(sticky == PG_PROJ, "SELECT: not PROJECT (%d)", sticky);
    turn(ENC_SELECT, -1); wait_ms(200); EXPECT(sticky == PG_SONG, "PROJECT, SELECT left: not SONG 2/3 (%d)", sticky);
    turn(ENC_SELECT, -1); wait_ms(200); EXPECT(sticky == PG_CLIPS, "SONG 2/3, SELECT left: not SONG 1/3 (%d)", sticky);
    turn(ENC_SELECT, 1); wait_ms(200); EXPECT(sticky == PG_SONG, "CLIPS, SELECT right: not SONG (%d)", sticky);
    turn(ENC_SELECT, 1); wait_ms(200); EXPECT(sticky == PG_PROJ, "SONG 2/3, SELECT right: not PROJECT (%d)", sticky);
    turn(ENC_SELECT, 1); wait_ms(200); EXPECT(sticky == PG_USER, "PROJECT, SELECT right: not USER (%d)", sticky);
    tap(B_EDIT); wait_ms(200); for (int i = 0; i < 4; i++) { tap(B_SAVE); wait_ms(200); EXPECT(sticky == PG_CLIPS, "SAVE taps: not LAUNCH (%d)", sticky); }
    /* SAVE held 1 s alone: the project saved; held 0.7 s: nothing saved; tapped after: CLIPS */
    tempo(141.0f); wait_ms(1500); EXPECT(state_sig() != sig_saved, "a tempo changed: still as saved");
    press(B_SAVE); wait_ms(700); release(B_SAVE); wait_ms(300); EXPECT(state_sig() != sig_saved && !saving, "SAVE held 0.7 s: saved");
    tap(B_EDIT); wait_ms(200);
    press(B_SAVE); wait_ms(1300); release(B_SAVE); for (int i = 0; i < 400 && saving; i++) wait_ms(10); wait_ms(1500);
    EXPECT(state_sig() == sig_saved, "SAVE held 1 s: not saved");
    tap(B_SAVE); wait_ms(200); EXPECT(sticky == PG_CLIPS, "SAVE tapped after: not LAUNCH (%d)", sticky);
}
/* the punch-ins as fast as hands go, every one in turn
 * and at random, legato and staccato, FX held or locked, for TWIN_SECS, on the fullest project (fill_max: every
 * track 128 notes, 128 steps), on the drums' grid and the other pages, the tracks changed under them */
static void sc_punchbig(void)
{
    boot_wait(); wait_ms(800);
    fill_max(); wait_ms(100);
    int dr = 0; for (int t = 0; t < NTRK; t++) if (is_drum(t)) { dr = t; break; }
    trk = dr; sticky = PG_GRID; page = 0;
    tap(B_PLAY); wait_ms(800);
    double secs = getenv("TWIN_SECS") ? atof(getenv("TWIN_SECS")) : 60.0;
    uint64_t end = tw_ns + (uint64_t)(secs * 1e9); int n = 0;
    while (tw_ns < end) {
        int lockit = (int)(tw_rnd() % 3) == 0;
        if (tw_rnd() % 4 == 0) { trk = (int)(tw_rnd() % NTRK); sticky = (int)(tw_rnd() % 3) == 0 ? PG_GRID : sticky; page = (int)(tw_rnd() % 8); }
        press(B_FX);
        if (lockit) { tap(B_HOME); release(B_FX); }
        int prev = -1, len = 8 + (int)(tw_rnd() % 40), order = (int)(tw_rnd() % 3);
        for (int i = 0; i < len; i++) {
            int k = order == 0 ? i % 27 : order == 1 ? 26 - i % 27 : (int)(tw_rnd() % 27);
            keydown(k);
            if (prev >= 0 && prev != k && (tw_rnd() & 1)) keyup(prev);
            wait_ms(15 + tw_rnd() % (tw_rnd() % 4 ? 120 : 1500));
            if (prev >= 0 && prev != k) keyup(prev);
            if (tw_rnd() % 11 == 0) turn(ENC_KNOB1 + (int)(tw_rnd() % 4), tw_rnd() & 1 ? 1 : -1);
            if (tw_rnd() % 13 == 0) turn(ENC_SELECT, tw_rnd() & 1 ? 1 : -1);
            prev = k; n++;
            if (tw_rnd() % 17 == 0) { tw_keys = 0; wait_ms(1 + tw_rnd() % 40); }
        }
        tw_keys = 0;
        if (lockit) tap(B_FX); else release(B_FX);
        wait_ms(tw_rnd() % 300);
    }
    printf("[%8.3f]    punchbig: %d punch-ins\n", tw_s(), n);
    tw_btn = 0; tw_keys = 0; wait_ms(2000);
    EXPECT(S.pk.fx < 0 && S.pk.want < 0, "a punch-in stayed on (fx %d, want %d)", S.pk.fx, S.pk.want);
    EXPECT(S.pk.lend == 0, "the delay's memory was not given back (%d)", S.pk.lend);
    EXPECT(!S.panics, "the sound panicked (%u)", S.panics);
    if (Q.playing) tap(B_PLAY);
}
/* FX + 1/4 held on every page that browses sounds (SOUNDS
 * from PRESETS, EDIT's last page, SAVE > PRESETS, the drums' kits), playing and stopped; every punch key; PRESETS turned meanwhile */
static void sc_punchsnd(void)
{
    boot_wait(); wait_ms(800);
    for (int pass = 0; pass < 4; pass++) {
        tap(B_HOME); wait_ms(150);
        if (pass == 0) { turn(ENC_PRESETS, 1); wait_ms(200); }
        else if (pass == 1) { turn(ENC_PRESETS, 1); wait_ms(100); turn(ENC_KNOB2, 1); wait_ms(100); }   /* (SOUNDS kept by a knob) */
        else if (pass == 2) { tap(B_EDIT); wait_ms(100); tap(B_SAVE); wait_ms(150); }
        else { trk = 3; tempo(40.0f); turn(ENC_PRESETS, 1); wait_ms(200); }   /* (the slowest tempo: 1/4 the longest) */
        if (pass & 1) { tap(B_PLAY); wait_ms(300); }
        printf("[%8.3f]    pass %d: page %d\n", tw_s(), pass, sticky);
        for (int k = 0; k < 16; k++) {
            press(B_FX); wait_ms(60); keydown(white_key[k]); wait_ms(k == 0 ? 2500 : 300); keyup(white_key[k]); wait_ms(60); release(B_FX); wait_ms(120);
        }
        turn(ENC_PRESETS, 2); wait_ms(200); press(B_FX); keydown(white_key[0]); wait_ms(800); turn(ENC_PRESETS, -1); wait_ms(800); keyup(white_key[0]); release(B_FX);
        if (Q.playing) { tap(B_PLAY); wait_ms(200); }
        EXPECT(!S.panics, "pass %d: the sound panicked (%u)", pass, S.panics);
    }
    trk = 0;
}
/* each page playing a full project (fill_max), the drum track and a synth one: the halves made late under the cost model */
static void sc_pagecost(void)
{
    boot_wait(); wait_ms(800);
    fill_max(); wait_ms(100);
    tap(B_PLAY); wait_ms(1000);
    int dr = -1, sy = -1; for (int t = 0; t < NTRK; t++) { if (is_drum(t) && dr < 0) dr = t; if (!is_drum(t) && sy < 0) sy = t; }
    for (int w = 0; w < 2; w++) {
        int t = w ? sy : dr; if (t < 0) continue;
        for (int pg = 0; pg < PG_NPG; pg++) {
            int at; if (pg != PG_TRACKS && (grp_at(pg, t, &at) < 0 || !pg_on(pg, t))) continue;
            trk = t; sticky = pg; page = 0; wait_ms(200);
            uint32_t u = tw_underruns;
            wait_ms(1500);
            char nm[48]; snprintf(nm, sizeof nm, "%s-%02d-%s", w ? "synth" : "drum", pg, PG_NAME[pg][0] ? PG_NAME[pg] : "?");
            for (char *c = nm; *c; c++) if (*c == ' ' || *c == '/') *c = '_';
            printf("[%8.3f]    %-24s %u halves late\n", tw_s(), nm, tw_underruns - u);
        }
    }
}
/* what the screen costs, gesture by gesture: tiles drawn (a view signed counts as one), pixels sent, how long a click takes to show;
 * priced with TWIN_HALF_US (a half of sound) and TWIN_DRAW_US (a tile) */
static void ui_cost(const char *n)
{
    static uint32_t d, p; static uint64_t t;
    if (n) printf("[%8.3f]    %-26s %6.0f tiles drawn a second, %7.0f px sent a second\n", tw_s(), n, (tw_draws - d) / ((tw_ns - t) * 1e-9), (tw_px_sent - p) / ((tw_ns - t) * 1e-9));
    d = tw_draws; p = tw_px_sent; t = tw_ns;
}
static void ui_late(const char *n, int e)
{
    double first = 0, last = 0; int k = 0;
    for (int i = 0; i < 24; i++) {
        wait_ms(1100 + tw_rnd() % 40);
        uint64_t t0 = tw_ns; tw_tile_first = 0; tw_enc[e] += i % 8 < 4 ? 1 : -1; wait_ms(130);
        if (tw_tile_first) { first += (tw_tile_first - t0) * 1e-6; last += (tw_tile_last - t0) * 1e-6; k++; }
    }
    printf("[%8.3f]    %-26s a click seen after %.1f ms, the screen done after %.1f ms (%d clicks)\n", tw_s(), n, k ? first / k : 0.0, k ? last / k : 0.0, k);
}
static void sc_uicost(void)
{
    boot_wait(); wait_ms(3000); tap(B_HOME); wait_ms(1500);
    ui_cost(0); wait_ms(2000); ui_cost("HOME, still");
    int acid = 0, halo = 0; for (int t = 0; t < NTRK; t++) { if (S.trk[t].patch.engine == ENG_ACID) acid = t; if (S.trk[t].patch.engine == ENG_FM6) halo = t; }
    trk = acid; sticky = PG_OSC; wait_ms(300);
    ui_cost(0); for (int i = 0; i < 40; i++) { tw_enc[ENC_KNOB1] += i % 20 < 10 ? 1 : -1; wait_ms(50); } ui_cost("ACID 303, CUT turned");
    ui_late("ACID 303, CUT", ENC_KNOB1);
    trk = halo; sticky = PG_HADSR; wait_ms(300);
    ui_cost(0); for (int i = 0; i < 40; i++) { tw_enc[ENC_KNOB4] += i % 20 < 10 ? 1 : -1; wait_ms(50); } ui_cost("HALO ADSR, REL turned");
    ui_late("HALO ADSR, REL", ENC_KNOB4);
    sticky = PG_FX; wait_ms(300); ui_late("FX sends, REV", ENC_KNOB4);
    ui_cost(0); for (int i = 0; i < 10; i++) { tap(i & 1 ? B_EDIT : B_FX); } ui_cost("5 pages a second");
    tap(B_HOME); tap(B_PLAY); wait_ms(500); ui_cost(0); wait_ms(4000); ui_cost("HOME, playing");
    trk = MIDI_DRUM_TRACK; sticky = PG_GRID; wait_ms(500); ui_cost(0); wait_ms(4000); ui_cost("PULSE GRID, playing");
    trk = halo; sticky = PG_HADSR; wait_ms(500); ui_cost(0); wait_ms(4000); ui_cost("HALO ADSR, playing");
    tap(B_SAVE); wait_ms(500); ui_cost(0); wait_ms(4000); ui_cost("LAUNCH, playing");
    printf("[%8.3f]    %u halves late\n", tw_s(), tw_underruns);
}
/* with the FM-1's slow
 * work priced in simulated time (TWIN_BYTE_NS: each byte of a project written or read; TWIN_HALF_US: each half's
 * sound): playing, a project saved every way (SAVE + a key held, SAVE twice, HOME + SAVE), the largest project too,
 * opened, a new one, the pages walked; a half made late (the output playing the last one again) fails it */
static void sc_savecrackle(void)
{
    boot_wait(); wait_ms(800);
    if (!getenv("TWIN_BYTE_NS")) printf("[%8.3f]    (TWIN_BYTE_NS not set: the FM-1's slow work is not priced)\n", tw_s());
    uint32_t u0 = tw_underruns;
    tap(B_PLAY); wait_ms(1000);
    for (int k = 0; k < 3; k++) {                                      /* SAVE + a key held 1.5 s: a pattern and the project */
        seq_step_toggle(&Q, 3, 4 + k, 0, 100); wait_ms(100);
        press(B_SAVE); wait_ms(200); keydown(white_key[k]); wait_ms(1700); keyup(white_key[k]); wait_ms(100); release(B_SAVE);
        if (said_since(0, "AGAIN")) { press(B_SAVE); wait_ms(200); keydown(white_key[k]); wait_ms(1700); keyup(white_key[k]); wait_ms(100); release(B_SAVE); }
        wait_ms(300); wait_saved(8000); wait_ms(300);
    }
    printf("[%8.3f]    3 pattern saves while playing: %u halves late\n", tw_s(), tw_underruns - u0);
    uint32_t u1 = tw_underruns;
    proj_key(HK_SAVE); wait_ms(300); wait_saved(8000); wait_ms(300);
    printf("[%8.3f]    HOME + SAVE while playing: %u halves late\n", tw_s(), tw_underruns - u1);
    uint32_t u2 = tw_underruns;
    for (int p = 0; p < 40; p++) { tap(p % 3 == 0 ? B_EDIT : p % 3 == 1 ? B_FX : B_SEQ); wait_ms(120); turn(ENC_SELECT, 1); wait_ms(80); turn(ENC_KNOB1 + p % 4, p & 1 ? 1 : -1); wait_ms(80); }
    tap(B_HOME); wait_ms(300);
    printf("[%8.3f]    40 pages and knobs while playing: %u halves late\n", tw_s(), tw_underruns - u2);
    uint32_t u3 = tw_underruns;
    fill_max(); wait_ms(100);                                           /* (the largest project, its save while it plays) */
    proj_key(HK_SAVE); wait_ms(300); wait_saved(30000); wait_ms(300);
    printf("[%8.3f]    the largest project saved while playing: %u halves late\n", tw_s(), tw_underruns - u3);
    uint32_t u4 = tw_underruns;
    proj_key(HK_OPEN); wait_ms(200); proj_key(HK_OPEN); wait_ms(1500);
    printf("[%8.3f]    HOME + OPEN (the largest project) while playing: %u halves late\n", tw_s(), tw_underruns - u4);
    uint32_t u5 = tw_underruns;
    tap(B_PLAY); wait_ms(1000);
    proj_key(HK_NEW); wait_ms(200); proj_key(HK_NEW); wait_ms(1500);
    printf("[%8.3f]    HOME + NEW while playing: %u halves late\n", tw_s(), tw_underruns - u5);
    if (Q.playing) { tap(B_PLAY); wait_ms(500); }
    /* a save while it plays that would have to erase (the bank prepared while stopped, full): it waits for the stop,
     * no half with the flash off; at the stop, written */
    if (!Q.playing) tap(B_PLAY);
    wait_ms(500); EXPECT(Q.playing, "not playing");
    uint32_t d0 = dark_halves, m = msg_mark(); int waited = 0;
    for (int k = 0; k < 30 && !waited; k++) {
        seq_step_toggle(&Q, 3, k % 16, 0, 100); wait_ms(100);
        proj_key(HK_SAVE); wait_ms(300); wait_saved(8000); wait_ms(200);
        waited = said_since(m, "SAVED WHEN YOU STOP");
    }
    uint32_t dd = dark_halves - d0;
    printf("[%8.3f]    saves while playing until one must wait: %s, %u halves with the flash off\n", tw_s(), waited ? "it waits" : "never", dd);
    EXPECT(waited && dd == 0, "a save needing an erase while it plays: waited %d, %u halves with the flash off", waited, dd);
    uint32_t cn; uint32_t nn = proj_measure(&cn);
    tap(B_PLAY); wait_ms(500); wait_saved(10000); wait_ms(300);
    uint32_t at = 0, n1 = 0, c1 = 0; store_proj_find(&at, &n1, &c1);
    EXPECT(n1 == nn && c1 == cn, "stopped: the save that waited not written (%u %08X, %u %08X)", n1, c1, nn, cn);
    if (getenv("TWIN_BYTE_NS")) EXPECT(tw_underruns == u0, "%u halves made late (a crackle)", tw_underruns - u0);
}
/* each synth track of a new
 * project, then each of its sounds' kinds, a chord held with ARP on: heard, stopped and playing */
static void sc_arpall(void)
{
    boot_wait(); wait_ms(800);
    for (int pass = 0; pass < 2; pass++) {
        if (pass) { tap(B_PLAY); wait_ms(300); }
        for (int t = 0; t < NTRK; t++) {
            if (is_drum(t)) continue;
            select_track(t); wait_ms(150);
            for (int u = 0; u < NTRK; u++) solo[u] = u == t;
            double off = peak_over(300), held[4];
            if (!pass) {                                     /* the chord held without ARP: what the sound gives by
                                                                itself (SOFT PAD swells in slowly: its ARP is quiet too) */
                keydown(0); keydown(4); keydown(7);
                for (int w = 0; w < 4; w++) held[w] = peak_over(1000);
                keyup(0); keyup(4); keyup(7);
                for (int i = 0; i < 60 && snd_voices(&S); i++) wait_ms(100);
            } else for (int w = 0; w < 4; w++) held[w] = 0.0;
            arpc[t].mode = AM_UP; arpc[t].rate = 3;
            keydown(0); keydown(4); keydown(7);
            double pk[4]; for (int w = 0; w < 4; w++) pk[w] = peak_over(1000);
            uint32_t v = (uint32_t)snd_voices(&S);
            keyup(0); keyup(4); keyup(7); wait_ms(300);
            arpc[t].mode = AM_OFF;
            for (int u = 0; u < NTRK; u++) solo[u] = 0;
            printf("[%8.3f]    %s, track %d (%s): ARP peaks %.4f %.4f %.4f %.4f (%.4f without; held %.4f %.4f %.4f %.4f), %u voices\n", tw_s(), pass ? "playing" : "stopped", t + 1, gb_presets[preset_of[t]].name, pk[0], pk[1], pk[2], pk[3], off, held[0], held[1], held[2], held[3], v);
            if (!pass) for (int w = 0; w < 4; w++) EXPECT(pk[w] > 0.0015, "track %d (%s) silent with ARP, second %d (%.4f; held without ARP: %.4f)", t + 1, gb_presets[preset_of[t]].name, w + 1, pk[w], held[w]);
        }
        if (pass) { tap(B_PLAY); wait_ms(300); }
    }
}
/* (SONG: step 1 played when the track's engine changes between patterns)
 * track 1: pattern 1 the 808 (E808), pattern 2 RHODES (FM), a note on step 1 of each; a song of 1 bar each, played:
 * every bar's step 1 heard */
static void sc_songeng(void)
{
    boot_wait(); wait_ms(800);
    select_track(0); wait_ms(150);
    int rh = preset_named("GLASS BELL"); EXPECT(rh >= 0, "no GLASS BELL");   /* (FM6, a quick attack, after the SAMPLE track's LOFI FLUTE) */
    for (int w = 0; w < 2; w++) {
        seq_queue(&Q, 0, w); wait_ms(100);
        Q.t[0].pat[w].n = 0; Q.t[0].pat[w].nlock = 0; seq_step_toggle(&Q, 0, 0, 48, 110);
        if (w == 1 && rh >= 0) { fact_on(0, rh); wait_ms(100); }
        commit_trk(0); wait_ms(100);
    }
    EXPECT(PS.s[0][0].engine != PS.s[0][1].engine, "the two patterns' engines the same (%d)", PS.s[0][0].engine);
    seq_song_set_count(&Q, 2); seq_song_set_len(&Q, 0, 1); seq_song_set_len(&Q, 1, 1);
    seq_song_set_pat(&Q, 0, 0, 0); seq_song_set_pat(&Q, 1, 0, 1);
    for (int u = 0; u < NTRK; u++) solo[u] = u == 0;
    seq_song_play(&Q, 1); wait_ms(300); tw_peak = 0; tap(B_PLAY);
    int quiet = 0;
    for (int bar = 0; bar < 6; bar++) {
        double pk;
        if (!bar) { wait_ms(150); pk = tw_peak; }        /* (bar 1: from PLAY on) */
        else { while (Q.tick % SEQ_BAR > SEQ_BAR / 2 || seq_bar(&Q) != (uint32_t)bar) wait_ms(1); pk = peak_over(150); }
        printf("[%8.3f]    bar %d (pattern %d, engine %d): step 1 peak %.4f\n", tw_s(), bar + 1, Q.t[0].cur + 1, S.trk[0].patch.engine, pk);
        if (pk < 0.003) quiet++;
        while (seq_bar(&Q) == (uint32_t)bar) wait_ms(1);
    }
    tap(B_PLAY); seq_song_play(&Q, 0);
    for (int u = 0; u < NTRK; u++) solo[u] = 0;
    EXPECT(!quiet, "%d bars of 6: step 1 silent after the engine changed", quiet);
}
/* SEL CHORD 7TH on track 1, REC,
 * one white key: the 4 notes of its chord written; and with ARP on: what it plays written */
static void sc_chordrec(void)
{
    boot_wait(); wait_ms(800);
    select_track(0); wait_ms(150);
    for (int st = 0; st < 3; st++) {
        static const int8_t SV[3] = { 0, 40, -40 };
        harm[0].chord = CH_7TH; strum[0] = SV[st];
        Q.t[0].pat[Q.t[0].cur].n = 0; Q.t[0].quant = 0;   /* (as played: the strum's order seen) */
        tap(B_PLAY); wait_ms(300); tap(B_REC); wait_ms(300);
        uint32_t len = (uint32_t)Q.t[0].pat[Q.t[0].cur].steps * SEQ_TPS, loop = Q.tick / len;
        while (Q.tick / len == loop) wait_ms(1);
        wait_ms(40); keydown(white_key[0]); wait_ms(400); keyup(white_key[0]); wait_ms(200);
        tap(B_REC); wait_ms(300); tap(B_PLAY); wait_ms(300);
        int n = seq_count(&Q, 0);
        const seq_pat *P = &Q.t[0].pat[Q.t[0].cur]; int hi = 0, lo = 0;
        for (int i = 0; i < P->n; i++) { if (P->ev[i].note > P->ev[hi].note) hi = i; if (P->ev[i].note < P->ev[lo].note) lo = i; }
        printf("[%8.3f]    CHORD 7TH, STRUM %d, one key recorded: %d notes written, the lowest at %u, the highest at %u\n", tw_s(), SV[st], n, n ? P->ev[lo].tick : 0, n ? P->ev[hi].tick : 0);
        EXPECT(n == 4, "CHORD 7TH, STRUM %d: %d notes written (4)", SV[st], n);
        if (n == 4 && SV[st]) EXPECT(SV[st] > 0 ? P->ev[lo].tick < P->ev[hi].tick : P->ev[hi].tick < P->ev[lo].tick, "STRUM %d: the wrong note first", SV[st]);
    }
    harm[0].chord = CH_OFF; strum[0] = 0;
}
/* what
 * midiImport + patWrite send (ED_NOTES: cond 0, ratchet 1, the playing pattern), then each track alone, playing */
static double solo_peak(int t, double ms) { for (int u = 0; u < NTRK; u++) solo[u] = u == t; wait_ms(200); double pk = peak_over(ms); for (int u = 0; u < NTRK; u++) solo[u] = 0; return pk; }
static void midi_pat(int t, int pt, int steps, int base)
{
    uint8_t raw[7 + 8 * 16], rep[64]; uint32_t rn;
    raw[0] = (uint8_t)t; raw[1] = (uint8_t)pt; raw[2] = 0; raw[3] = 0; raw[4] = (uint8_t)steps; raw[5] = 0; raw[6] = 16;
    for (int i = 0; i < 16; i++) {
        uint8_t *o = raw + 7 + 8 * i; uint32_t at = (uint32_t)i * (uint32_t)steps / 16u * SEQ_TPS, len = SEQ_TPS * 2;
        o[0] = (uint8_t)at; o[1] = (uint8_t)(at >> 8); o[2] = (uint8_t)len; o[3] = (uint8_t)(len >> 8);
        o[4] = (uint8_t)(base < 0 ? i : base + (i % 8) * 2); o[5] = 96; o[6] = 0; o[7] = 1;
    }
    int r = tw_ed(ED_NOTES, raw, 7 + 8 * 16, rep, &rn, 2000);
    EXPECT(r == ED_NOTES && (rep[2] | rep[3] << 8) == 16, "track %d: the notes not written (%d)", t, r);
}
static void sc_midiimp(void)
{
    boot_wait(); wait_ms(800);
    for (int pass = 0; pass < 2; pass++) {
        if (pass) { home_do(HK_NEW); wait_ms(100); home_do(HK_NEW); wait_ms(800); printf("[%8.3f]    a new project\n", tw_s()); }
        for (int t = 0; t < NTRK; t++) midi_pat(t, 255, 16, is_drum(t) ? -1 : 48);
        wait_ms(300);
        tap(B_PLAY); wait_ms(300);
        for (int t = 0; t < NTRK; t++) {
            double pk = solo_peak(t, 2500);
            printf("[%8.3f]    pass %d, track %d (%s, pattern %d, %d notes): peak %.4f\n", tw_s(), pass, t, preset_of[t] >= 0 ? snd_name(preset_of[t]) : "-", Q.t[t].cur + 1, Q.t[t].pat[Q.t[t].cur].n, pk);
            EXPECT(pk > 0.001, "pass %d, track %d: the imported notes not heard (peak %.4f)", pass, t, pk);
        }
        tap(B_PLAY); wait_ms(300);
    }
    tap(B_PLAY); wait_ms(300);   /* written while it plays */
    midi_pat(1, 255, 16, 60); wait_ms(800);
    { double pk = solo_peak(1, 2500); printf("[%8.3f]    track 1 written while playing: %d notes, peak %.4f\n", tw_s(), Q.t[1].pat[Q.t[1].cur].n, pk);
      EXPECT(pk > 0.001, "written while playing: not heard (peak %.4f)", pk); }
    tap(B_PLAY); wait_ms(300);
}
/* every button's pages: tapped, then SELECT right to the last, then left
 * back to the first, on a synth track and on the drums */
static void sc_selwalk(void)
{
    static const uint8_t S0[][2] = { { 0, 0 }, { 0, 1 }, { 1, OM_OFF }, { 1, OM_OMNI }, { 1, OM_SPLIT }, { 2, 0 }, { 3, 0 } };
    boot_wait(); wait_ms(800);
    for (unsigned s = 0; s < sizeof S0 / sizeof *S0; s++) {
        int t = S0[s][0]; if (!t) dust_on(S0[s][1], -1); else om[OMV_MODE] = t == 1 ? S0[s][1] : OM_OFF;
        for (unsigned g = 0; g < sizeof PAGE_B / sizeof *PAGE_B; g++) {
            tap(B_HOME); select_track(t); wait_ms(60); tap(PAGE_B[g]); wait_ms(100);
            int gr = grp_of(PAGE_B[g], t), snd = preset_of[t], kit = kit_now(), bpm = (int)Q.bpm, f0 = -1, seen = 0, want = 0; const uint8_t *l = GRPS[gr].l;
            for (int i = 0; i < GRPS[gr].n; i++) want += pg_shown(l[i]);
            for (int k = 0; k < 9; k++) { turn(ENC_SELECT, -1); wait_ms(20); }
            for (int i = 0, k = 0; i < GRPS[gr].n; i++) if (fam_of(gr, i) == i && (k = fam_first(gr, i)) >= 0) {   /* SELECT: each family's first page, whatever was left */
                if (f0 >= 0) { turn(ENC_SELECT, 1); wait_ms(20); } f0 = i;
                EXPECT(sticky == l[k], "button %s, %s: SELECT to %s, not %s", PAGE_BN[g], TRK_NAME[t], PG_NAME[sticky], PG_NAME[l[k]]);
            }
            { int last = sticky; turn(ENC_SELECT, 1); wait_ms(20); EXPECT(sticky == last, "%s, %s: SELECT past the last family: %s", PAGE_BN[g], TRK_NAME[t], PG_NAME[sticky]); }
            for (int k = 0; k < 9; k++) { turn(ENC_SELECT, -1); wait_ms(20); }
            int end = -1;
            for (int j = 0; j < GRPS[gr].n; j++) if (pg_shown(l[j])) {   /* PRESETS: every page, one by one (NOTES, MIX, CLIPS: their own use of it, SELECT there) */
                if (end >= 0) { turn(IS_NOTES(end) || end == PG_MIX || end == PG_CLIPS ? ENC_SELECT : ENC_PRESETS, 1); wait_ms(20); }
                EXPECT(sticky == l[j], "button %s, %s: PRESETS to %s, not %s", PAGE_BN[g], TRK_NAME[t], PG_NAME[sticky], PG_NAME[l[j]]); seen++; end = l[j];
                tap(PAGE_B[g]); wait_ms(20); EXPECT(PAGE_B[g] == B_SAVE || sticky == end, "%s tapped again: %s, not %s", PAGE_BN[g], PG_NAME[sticky], PG_NAME[end]); if (sticky != end) { go_page(end); wait_ms(20); }
            }
            if (!IS_NOTES(end) && end != PG_MIX && end != PG_CLIPS) { turn(ENC_PRESETS, 1); wait_ms(20); EXPECT(sticky == end, "%s, %s: PRESETS past the last page: %s", PAGE_BN[g], TRK_NAME[t], PG_NAME[sticky]); }
            EXPECT(seen == want, "%s, %s: %d pages reached of %d", PAGE_BN[g], TRK_NAME[t], seen, want);
            EXPECT(preset_of[t] == snd && kit_now() == kit && (int)Q.bpm == bpm, "%s, %s: the sound, the kit or the tempo moved with the pages", PAGE_BN[g], TRK_NAME[t]);
        }
    }
    tap(B_HOME);
}
/* the tour: every page and layer as the firmware fills it, as text (title, sub, the knobs, the tiles): two versions' compared show what a change moved */
static void dumpv(const char *tag)
{
    static ui_view tv; memset(&tv, 0, sizeof tv); fill_view(&tv);
    printf("@@ %-16s | %-14s | %-30s |", tag, tv.title, tv.sub);
    for (int i = 0; i < 4; i++) printf(" %s=%s ;", tv.knob[i].label ? tv.knob[i].label : "-", tv.knob[i].label ? tv.knob[i].value : "");
    if (tv.page == UI_LAYER || tv.page == UI_KEYS || tv.page == UI_MENU) { printf(" tiles:"); for (int i = 0; i < 16; i++) if (tv.tile[i].text[0]) printf(" %d:%s", i + 1, tv.tile[i].text); }
    printf("  [page %d sticky %d]\n", tv.page, sticky);
}
/* (the tail 0.7 s after the key, as a share of the note held) */
/* what is left of HALO's note 0.6 to 1.1 s after its key (its voices' level, the most: its layers beat; not the reverb's) */
static double halo_lv(int ms) { float l = 0; for (; ms > 0; ms -= 10) { for (int i = 0; i < GB_NVOICE; i++) if (S.v[i].state != V_FREE && S.v[i].track == 1) l = gb_maxf(l, S.v[i].level); wait_ms(10); } return l; }
static double halo_tail(void) { keydown(5); wait_ms(1000); double h = halo_lv(500); keyup(5); wait_ms(600); double p = halo_lv(500); wait_ms(2500); printf("[%8.3f]    held %.5f, 0.6 s after the key %.5f\n", tw_s(), h, p); return h > 0 ? p / h : 0; }
/* HALO's ADSR: ENV opens it, on the sound's own
 * curve and times; each knob from the sound's place, back on it untouched; heard at once on a note held; a controller's fader shows
 * the same page over any other, also from the keyboard's channel; recorded, kept with the project; no such page on the others */
static void trs3(uint8_t st, uint8_t a, uint8_t b); static void trs_sweep(int ch, int cc, int a, int b);
static const char *const ADSR_N[4] = { "ATK", "DEC", "SUS", "REL" };
static int adsr_shown(int hot) { int ok = V.page == UI_ENV; for (int i = 0; i < 4; i++) ok &= V.knob[i].label && !strcmp(V.knob[i].label, ADSR_N[i]) && (hot < 0 || V.knob[i].hot == (i == hot)); return ok; }
static void sc_haloadsr(void)
{
    static const int8_t K[4] = { SP_X0, SP_X1, SP_X2, SP_REL }; static const uint8_t CC[4] = { 108, 109, 110, 50 };
#define PLACE(i) ((int)(base[1][K[i]] * 127.0f + 0.5f))
    boot_wait(); new_project(0); wait_ms(300); trk = 1; wait_ms(100); gb_patch_set(&S.trk[1].patch, SP_E7, 3); base_of_track(1); wait_ms(100);
    tap(B_HOME); wait_ms(200); tap(B_ENV); wait_ms(200);
    EXPECT(sticky == PG_HADSR && adsr_shown(-1) && V.ev_on == 1, "ENV: not the ADSR (page %d)", sticky);
    for (int i = 0; i < 4; i++) EXPECT(V.knob[i].own && V.knob[i].bar == V.knob[i].own - 1, "%s: not at the sound's place (%d, %d)", ADSR_N[i], V.knob[i].bar, V.knob[i].own);
    shot("halo-adsr");
    { static uint8_t rep[700]; uint8_t t = 1; uint32_t rn = 0; int ok = tw_ed(ED_SOUND, &t, 1, rep, &rn, 2000) == ED_SOUND && rn == 20 + 2 * GB_NPARAM + 20;   /* (the web editor: the same four) */
      for (int i = 0; i < 4 && ok; i++) ok = rep[20 + 2 * GB_NPARAM + 5 * i] == HP.own[i]; EXPECT(ok, "the editor: not the sound's own ADSR (%u bytes)", (unsigned)rn); }
    for (int i = 0; i < 4; i++) {                        /* a click off the sound's own, and back: untouched again */
        int own = HP.own[i], d = own > 120 ? -1 : 1; char was[10]; strcpy(was, V.knob[i].value);
        turn(ENC_KNOB1 + i, d); wait_ms(100); EXPECT(PLACE(i) == own + d + (i == 3 && own + d == 60 ? d : 0) && V.ev_on == 2, "%s a click: %d from %d", ADSR_N[i], PLACE(i), own);
        turn(ENC_KNOB1 + i, -d); wait_ms(100); EXPECT(PLACE(i) == (i == 3 ? 60 : 0) && V.ev_on == 1 && !strcmp(V.knob[i].value, was), "%s back: %d %s (%s)", ADSR_N[i], PLACE(i), V.knob[i].value, was);
    }
    turn(ENC_KNOB1 + 3, -80); wait_ms(100);              /* REL all its way: every place, never 60 (the sound's own) */
    { int at = PLACE(3), bad = 0, n = 0; EXPECT(at == 1, "REL down: %d", at); while (n++ < 300 && PLACE(3) < 127 && !(PLACE(3) == 60 && HP.own[3] == 127)) { turn(ENC_KNOB1 + 3, 1); int x = PLACE(3), y = x == 60 ? HP.own[3] : x; bad += y <= at || y > at + 4 + (at < 60 && y > 60); at = y; } EXPECT(at == 127 && !bad, "REL's way up: %d, %d bad steps", at, bad); }
    while (PLACE(3) > 95) turn(ENC_KNOB1 + 3, -1);
    double b = halo_tail(); gb_patch_set(&S.trk[1].patch, SP_REL, 60); base_of_track(1); double a = halo_tail(); EXPECT(b > 0.05 && a < 0.01, "REL at 95: %.3f of the note left after 0.6 s, %.3f before", b, a);
    keydown(5); wait_ms(1500); double h0 = peak_over(200); turn(ENC_KNOB1 + 2, -30); wait_ms(100); double h1 = peak_over(200); shot("halo-adsr-sus"); turn(ENC_KNOB1 + 2, 60); wait_ms(100); double h2 = peak_over(200); keyup(5); wait_ms(800);
    EXPECT(h1 < 0.8 * h0 && h2 > 1.1 * h1, "SUS on a note held: %.4f, down %.4f, up %.4f", h0, h1, h2);
    turn(ENC_KNOB1, 25); turn(ENC_KNOB1 + 3, 25); wait_ms(100); shot("halo-adsr-long"); check_project_roundtrip("HALO's ADSR");
    turn(ENC_SELECT, 1); wait_ms(200); EXPECT(sticky == PG_ENV && !strcmp(V.knob[0].label, "MOTION") && !strcmp(V.knob[1].label, "VELO"), "ENV, SELECT: page %d", sticky); shot("halo-env");
    turn(ENC_SELECT, 1); wait_ms(200); EXPECT(sticky == PG_ENVDEST, "ENV, SELECT again: page %d", sticky); turn(ENC_SELECT, -2); wait_ms(200); EXPECT(sticky == PG_HADSR, "ENV back: page %d", sticky);
    /* its switch, ENV 2 KNOB 3: OFF the sound's own envelopes, the four values kept; a value turned puts it on */
#define SW_OFF gb_pv(base[1], SP_H_OFF)
    { for (int i = 0; i < 4; i++) gb_patch_set(&S.trk[1].patch, K[i], i == 3 ? 60 : 0); base_of_track(1); wait_ms(100); double own = halo_tail();
      while (HP.at[3] < 95) { turn(ENC_KNOB1 + 3, 1); wait_ms(20); } wait_ms(100); int at = PLACE(3); double on = halo_tail(); static uint8_t c0[2][FM6_PIC]; memcpy(c0, V.ev, sizeof c0);
      turn(ENC_SELECT, 1); wait_ms(100); EXPECT(!strcmp(V.knob[2].label, "ADSR") && !strcmp(V.knob[2].value, "ON") && V.knob[2].bar == 100, "the switch: %s %s", V.knob[2].label, V.knob[2].value);
      turn(ENC_KNOB1 + 2, 1); wait_ms(60); EXPECT(!SW_OFF, "ON turned right: off"); turn(ENC_KNOB1 + 2, -1); wait_ms(100); EXPECT(SW_OFF && !strcmp(V.knob[2].value, "OFF") && !V.knob[2].bar, "turned left: %s", V.knob[2].value); shot("halo-switch-off");
      double off = halo_tail(); EXPECT(on > 0.05 && own < 0.01 && fabs(off - own) < 0.002, "REL's tail: own %.3f, ON %.3f, OFF %.3f", own, on, off);
      check_project_roundtrip("HALO's ADSR off"); EXPECT(SW_OFF && PLACE(3) == at, "after the project: off %d, REL %d (%d)", SW_OFF, PLACE(3), at);
      turn(ENC_SELECT, -1); wait_ms(150); EXPECT(sticky == PG_HADSR && !memcmp(V.ev[0], c0[1], FM6_PIC) && !memcmp(V.ev[1], c0[0], FM6_PIC) && !strcmp(V.tab[0], "ADSR OFF"), "OFF: not the sound's own curve in front (%s)", V.tab[0]); shot("halo-adsr-off");
      turn(ENC_SELECT, 1); wait_ms(100); turn(ENC_KNOB1 + 2, 1); wait_ms(100); double again = halo_tail(); EXPECT(!SW_OFF && PLACE(3) == at && fabs(again - on) < 0.05, "ON again: REL %d (%d), tail %.3f (%.3f)", PLACE(3), at, again, on);
      turn(ENC_KNOB1 + 2, -1); turn(ENC_SELECT, -1); wait_ms(100); turn(ENC_KNOB1 + 3, 1); wait_ms(100); EXPECT(!SW_OFF && PLACE(3) > at && PLACE(3) < at + 6 && !strcmp(V.tab[0], "ADSR"), "REL turned while off: off %d, REL %d (%d)", SW_OFF, PLACE(3), at);
      trs_sweep(11, 84, 127, 0); wait_ms(60); EXPECT(SW_OFF, "CC 84 down: still on"); trs_sweep(11, 84, 0, 127); wait_ms(60); EXPECT(!SW_OFF, "CC 84 up: still off");
      trs_sweep(11, 84, 127, 0); trs_sweep(11, 72, 90, 60); wait_ms(60); EXPECT(!SW_OFF, "the REL fader while off: still off"); wait_ms(1700); }
#undef SW_OFF
    /* the MiniLab's faders, over HOME */
    for (int i = 0; i < 4; i++) gb_patch_set(&S.trk[1].patch, K[i], i == 3 ? 60 : 0); base_of_track(1); tap(B_HOME); wait_ms(200); int home = V.page;
    for (int i = 0; i < 4; i++) {
        int own = halo_pic(1)->own[i]; trs3(0xBB, CC[i], 64); EXPECT(PLACE(i) == (i == 3 ? 60 : 0), "CC %d: the first message moved %s", CC[i], ADSR_N[i]);
        trs3(0xBB, CC[i], own < 100 ? 70 : 58); EXPECT(own < 100 ? HP.at[i] >= own : HP.at[i] <= own, "CC %d: %s went back (%d from %d)", CC[i], ADSR_N[i], HP.at[i], own);
        wait_ms(400); trs_sweep(11, CC[i], own < 100 ? 70 : 58, 90); wait_ms(60); EXPECT(adsr_shown(i) && V.ev_on == 2, "CC %d: not the ADSR, %s lit (page %d)", CC[i], ADSR_N[i], V.page);
        if (i == 0) shot("halo-adsr-fader");
        trs_sweep(11, CC[i], 90, 127); EXPECT(HP.at[i] == 127 || (own == 127 && !HP.moved), "CC %d at its top: %d", CC[i], HP.at[i]); trs_sweep(11, CC[i], 127, 0); EXPECT(HP.at[i] == 1, "CC %d down: %d", CC[i], HP.at[i]); trs_sweep(11, CC[i], 0, 80);
    }
    trs_sweep(11, 43, 20, 60); wait_ms(60); EXPECT(V.page == UI_ENV && !adsr_shown(-1), "MOTION with the ADSR: page %d", V.page); shot("halo-adsr-motion");
    wait_ms(1700); EXPECT(V.page == home, "HOME not back: %d", V.page);
    trs_sweep(11, 108, 80, 60); wait_ms(60); EXPECT(adsr_shown(0), "the ADSR again"); tap(B_EDIT); wait_ms(100); EXPECT(V.page != UI_ENV, "a button pressed: the ADSR still there");
    /* the same faders on the keyboard's channel (a program whose channel was not set); its transport as it was */
    { float x = base[1][SP_X0], y = base[1][SP_X1]; trs_sweep(0, 108, 60, 20); trs_sweep(0, 109, 80, 30); EXPECT(base[1][SP_X0] < x - 0.1f && base[1][SP_X1] < y - 0.1f, "CC 108 109 on channel 1: %.2f %.2f from %.2f %.2f", base[1][SP_X0], base[1][SP_X1], x, y);
      EXPECT(!Q.recording && !recording_armed && !countin && !Q.playing, "a fader pressed REC");
      trs_sweep(0, 109, 30, 80); wait_ms(300); x = base[1][SP_X0]; y = base[1][SP_X1]; float bpm = Q.bpm;   /* (the faders at rest at 20 and 80: the buttons that have their CC) */
      for (int i = 0; i < 4; i++) { trs3(0xB0, 109, 127); wait_ms(60); trs3(0xB0, 109, 0); wait_ms(340); }
      EXPECT(Q.bpm > 130 && Q.bpm < 142 && Q.bpm != bpm, "TAP over a fader at rest: %.1f", (double)Q.bpm); trs3(0xB0, 108, 127); trs3(0xB0, 108, 0); wait_ms(100);
      EXPECT(Q.recording || recording_armed || countin, "REC over a fader at rest: nothing"); EXPECT(base[1][SP_X0] == x && base[1][SP_X1] == y, "REC, TAP moved ATK, DEC"); tap(B_REC); wait_ms(200); if (Q.playing) tap(B_PLAY);
      trs3(0xB0, 109, 81); trs3(0xB0, 109, 88); EXPECT(base[1][SP_X1] > y && !Q.recording && !recording_armed, "the DEC fader after TAP: %.2f from %.2f", (double)base[1][SP_X1], (double)y);
      trs_sweep(0, 108, 20, 127); trs_sweep(0, 108, 126, 100); EXPECT(!Q.recording && !recording_armed && !countin && base[1][SP_X0] > 0.6f, "ATK to its top pressed REC (%.2f)", (double)base[1][SP_X0]); }
    { static const uint8_t C[5] = { 73, 75, 47, 48, 49 }, P[5] = { SP_X0, SP_X1, SP_X0, SP_X1, SP_X2 };   /* (ATTACK, DECAY of any controller; the values' own numbers) */
      for (int i = 0; i < 5; i++) { float o = base[1][SP_ATK]; trs_sweep(11, C[i], 90, 0); float x = base[1][P[i]]; trs_sweep(11, C[i], 0, 90); EXPECT(base[1][P[i]] > x + 0.3f && base[1][SP_ATK] == o, "CC %d: %.2f from %.2f", C[i], (double)base[1][P[i]], (double)x); } }
    /* DUST as an instrument: its ADSR too */
    trs_sweep(10, 15, 0, 60); wait_ms(60); EXPECT(trk == 0 && S.trk[0].patch.engine != ENG_SAMPLE ? 1 : adsr_shown(0), "DUST's ATK: page %d", V.page); shot("dust-adsr-fader");
    /* recorded (MOTION REC), a step's lock: from the sound's own, REL never on 60 */
    select_track(1); new_project(0); wait_ms(200); select_track(1); seq_step_toggle(&Q, 1, 0, 60, 100); tap(B_HOME); open_pg(B_ENV, PG_HADSR); wait_ms(100);
    tap(B_REC); wait_ms(100); if (!Q.playing) tap(B_PLAY); wait_ms(200); for (int i = 0; i < 8; i++) { turn(ENC_KNOB1, 2); wait_ms(120); }
    { const seq_pat *p = &Q.t[1].pat[Q.t[1].cur]; EXPECT(p->nlock > 2 && seq_lock_get(&Q, 1, 0, SP_X0) >= -1, "ATK not recorded: %d locks", p->nlock); tap(B_PLAY); wait_ms(200); if (Q.recording || recording_armed) tap(B_REC); seq_undo(&Q); }
    { int seen = 0, none = 0; lock_param = SP_E4; for (int i = 0; i < 80; i++) { const int8_t *ls = LOCKABLE; int nl = (int)sizeof LOCKABLE, j = 0; while (j < nl && ls[j] != lock_param) j++; for (int n = nl; n--; ) { j = (j + 1) % nl; if (lock_name(ls[j])[0]) break; } lock_param = ls[j]; none += !lock_name(lock_param)[0]; for (int k = 0; k < 4; k++) seen |= (lock_param == K[k]) << k; } EXPECT(seen == 15 && !none, "a step's locks: the ADSR %x, %d without a name", seen, none); }
    for (int i = 0; i < 4; i++) { int o = lock_own(1, K[i]); EXPECT(gb_iv((float)o / 255.0f, 0, 127) == halo_pic(1)->at[i], "%s's lock starts at %d, the sound at %d", ADSR_N[i], o, HP.at[i]); }
    select_track(1); tap(B_HOME); open_pg(B_ENV, PG_HADSR);
    { static const uint8_t T[6] = { 0, 1, 2, 3, 1, 0 }, PG[4] = { PG_ENV, PG_HADSR, PG_ENV, PG_DAMP }; EXPECT(sticky == PG_HADSR, "ENV on HALO: page %d", sticky);
      for (int i = 0; i < 6; i++) { select_track(T[i]); wait_ms(100); EXPECT(sticky == PG[T[i]], "track %d chosen with the envelope open: page %d", T[i], sticky); } }
    for (int t = 0; t < NTRK; t++) if (t != 1) { select_track(1); tap(B_HOME); tap(B_ENV); tap(B_HOME); select_track(t); wait_ms(100); tap(B_ENV); wait_ms(150); EXPECT(sticky == (t == 3 ? PG_DAMP : PG_ENV), "track %d: ENV opens page %d", t, sticky);
        for (int i = 0; i < 3; i++) { turn(ENC_SELECT, i ? 1 : -3); wait_ms(100); EXPECT(sticky != PG_HADSR, "track %d has HALO's ADSR", t); } }
    /* a voice of HALO's factory bank and its ADSR, back with the project (its own tremolo: a whole second compared) */
    select_track(1); snd_load(trk, HB_BASE + 30); wait_ms(100); tap(B_HOME); open_pg(B_ENV, PG_HADSR); wait_ms(100); turn(ENC_KNOB1, 9); wait_ms(100);
    { int at = PLACE(0), was = preset_of[1]; float g = S.trk[1].patch.gain; char nm[11]; strcpy(nm, snd_name(HB_BASE + 30)); keydown(5); wait_ms(1200); double a = peak_over(1000); keyup(5); wait_ms(1500);
      save_project(0); wait_saved(5000); select_track(1); snd_load(trk, HB_BASE + 1); wait_ms(100); load_project(); wait_ms(500); select_track(1); keydown(5); wait_ms(1200); double b = peak_over(1000); keyup(5);
      EXPECT(was == -(HB_BASE + 30) - 2 && preset_of[1] == was && fm6_bk[1] == FB_NBK && PLACE(0) == at && S.trk[1].patch.gain == g, "%s after the project opened: sound %d (%d), ATK %d (%d), gain %.2f (%.2f)", nm, preset_of[1], was, PLACE(0), at, (double)S.trk[1].patch.gain, (double)g);
      EXPECT(a > 0.001 && fabs(b / a - 1.0) < 0.1, "%s after the project opened: %.4f, %.4f before", nm, b, a);
      snd_load(trk, LP_BASE + 7); g = S.trk[1].patch.gain; wait_ms(100); int c = (Q.t[1].cur + 1) % SEQ_NPAT; ps_take(&PS, 1, c, &S.trk[1].patch, base[1], preset_of[1]); PS.s[1][c].gain = 750;   /* (its level kept too low) */
      save_project(0); wait_saved(5000); load_project(); wait_ms(300);
      EXPECT(preset_of[1] == LP_BASE + 7 && S.trk[1].patch.gain == g && PS.s[1][c].preset == LP_BASE + 7 && PS.s[1][c].gain == 1000, "a DX7 pad after the project opened: sound %d, level %.2f (%.2f), its clip's %d", preset_of[1], (double)S.trk[1].patch.gain, (double)g, PS.s[1][c].gain); }
#undef PLACE
}
static void sc_tour(void)
{
    boot_wait(); wait_ms(1500);
    set_sound(0, "SUB BASS"); trk = 0; wait_ms(300); tap(B_PLAY); wait_ms(1500); shot("home"); tap(B_PLAY); wait_ms(300);
    gb_patch_set(&S.trk[0].patch, SP_SLCR, 1); gb_patch_set(&S.trk[0].patch, SP_SLPAT, 3); base_of_track(0);
    static const struct { int b, n; const char *nm; } G[] = { { B_EDIT, 7, "EDIT" }, { B_FX, 8, "FX" }, { B_LFO, 4, "LFO" }, { B_ENV, 4, "ENV" },
        { B_SEL, 3, "SEL" }, { B_ARP, 3, "ARP" }, { B_GLO, 12, "GLO" }, { B_SAVE, 5, "SAVE" }, { B_SEQ, 4, "SEQ" } };
    for (int pass = 0; pass < 4; pass++) {   /* DUST, PULSE, then HALO and ACID */
        if (pass == 1) { for (int t = 0; t < NTRK; t++) if (is_drum(t)) trk = t; printf("@@ ---- the drum track (%d)\n", trk); }
        if (pass >= 2) { int e = pass == 2 ? ENG_FM6 : ENG_ACID; trk = -1; for (int t = 0; t < NTRK && trk < 0; t++) if (S.trk[t].patch.engine == e) trk = t;
            if (trk < 0) { printf("@@ ---- no %s track\n", pass == 2 ? "HALO" : "ACID"); continue; } printf("@@ ---- the %s track (%d)\n", pass == 2 ? "HALO" : "ACID", trk); }
        dumpv("TRACKS");
        for (unsigned g = 0; g < sizeof G / sizeof *G; g++) {
            tap(B_HOME); wait_ms(200); char tg[32];
            for (int i = 0; i < G[g].n; i++) { if (!i) { tap(G[g].b); wait_ms(100); turn(ENC_SELECT, -9); turn(ENC_PRESETS, -9); } else { int was = sticky; turn(ENC_PRESETS, 1); wait_ms(100); if (sticky == was) turn(ENC_SELECT, 1); } wait_ms(250); snprintf(tg, sizeof tg, "%s x%d", G[g].nm, i + 1); dumpv(tg); if (!pass && G[g].b == B_FX && i == 3) { tap(B_PLAY); wait_ms(900); shot("trancegate"); tap(B_PLAY); } }
            tap(B_EDIT); wait_ms(200); tap(G[g].b); wait_ms(250); snprintf(tg, sizeof tg, "%s from EDIT", G[g].nm); dumpv(tg);
            if (G[g].b == B_SAVE) for (int i = 0; i < 5; i++) { tap(B_SAVE); wait_ms(250); snprintf(tg, sizeof tg, "SAVE again x%d", i + 1); dumpv(tg); if (!pass && sticky == PG_PROJ) shot("save-project"); }
        }
        tap(B_HOME); wait_ms(300);
        for (unsigned g = 0; g < sizeof G / sizeof *G; g++) { char tg[32]; press(G[g].b); wait_ms(700); snprintf(tg, sizeof tg, "%s held", G[g].nm); dumpv(tg); release(G[g].b); wait_ms(400); }
        press(B_HOME); wait_ms(1200); dumpv("HOME held");
        for (int i = 0; i < 12; i++) { turn(ENC_SELECT, 1); wait_ms(200); char tg[32]; snprintf(tg, sizeof tg, "HOME sel+%d", i + 1); dumpv(tg); }
        turn(ENC_SELECT, -14); wait_ms(200); dumpv("HOME sel-14"); release(B_HOME); wait_ms(400); tap(B_HOME); wait_ms(300);
    }
}
static void sc_monkey(void)
{
    boot_wait();
    double secs = getenv("TWIN_SECS") ? atof(getenv("TWIN_SECS")) : 120.0;
    uint64_t end = tw_ns + (uint64_t)(secs * 1e9), next_check = tw_ns + 10000000000ull;
    static const int W[] = { B_PLAY, B_PLAY, B_REC, B_SEQ, B_SEQ, B_EDIT, B_EDIT, B_ENV, B_LFO, B_FX, B_GLO, B_SEL, B_ARP, B_SAVE, B_OCTD, B_OCTU, B_HOME };
    int acts = 0;
    while (tw_ns < end) {
        int a = (int)(tw_rnd() % 100);
        if (a < 25) tap(W[tw_rnd() % (sizeof W / sizeof W[0])]);
        else if (a < 45) { int k = (int)(tw_rnd() % 27); if (tw_rnd() & 1) tapkey(k); else { keydown(k); keydown((k + 4) % 27); wait_ms(tw_rnd() % 400); keyup(k); keyup((k + 4) % 27); } }
        else if (a < 65) turn((int)(tw_rnd() % 7), (int)(tw_rnd() % 9) - 4);
        else if (a < 80) {                                 /* a layer held, things done in it */
            int b = W[tw_rnd() % (sizeof W / sizeof W[0])];
            if (b == B_REC || b == B_PLAY) b = B_SEQ;
            press(b);
            for (int i = 0; i < 1 + (int)(tw_rnd() % 4); i++) {
                if (tw_rnd() & 1) tapkey((int)(tw_rnd() % 27)); else turn((int)(tw_rnd() % 7), (int)(tw_rnd() % 7) - 3);
                if (tw_rnd() % 5 == 0) tap(tw_rnd() & 1 ? B_OCTD : B_OCTU);
            }
            wait_ms(tw_rnd() % 900);
            release(b);
        }
        else if (a < 85) { tap(B_SAVE); wait_ms(60); tap(B_SAVE); }
        else if (a < 88) { tw_pot = (int)(tw_rnd() % 1024); wait_ms(50); }
        else if (a < 90) { press(B_HOME); wait_ms(700); if (tw_rnd() & 1) tapkey((int)(tw_rnd() % 16)); else tap(B_SEL); release(B_HOME); }
        else wait_ms(tw_rnd() % 1500);
        acts++;
        if (tw_ns >= next_check) {
            next_check = tw_ns + 10000000000ull;
            char w[48]; snprintf(w, sizeof w, "monkey %.0f s", tw_s());
            check_project_roundtrip(w);
            EXPECT(!tw_wild, "the sound went beyond full scale (%d samples)", tw_wild);
            static int shots; char nm[32]; snprintf(nm, sizeof nm, "monkey-%02d", shots++ % 100); shot(nm);
        }
    }
    printf("[%8.3f]    monkey: %d actions\n", tw_s(), acts);
    tw_btn = 0; tw_keys = 0; wait_ms(500);
    if (cal_step >= 0) { printf("[%8.3f]    monkey: it ended in the calibration: left\n", tw_s()); cal_step = -1; wait_ms(200); }   /* (a soak's last action; SAVE does nothing there) */
    if (Q.playing) tap(B_PLAY);
    wait_ms(3000);
    check_project_roundtrip("monkey's end");
    tw_btn = 0; wait_ms(300); tap(B_HOME); wait_ms(300);
    save_and_wait();                                      /* (then the next start must find all of it: host/twin.sh) */
}

/* a DX7 bank sent as the editor sends it, its voices found on the FM-1 by name; SOUNDS (PRESETS
 * shows it); the favourites; the lights (faint ones never a full light a frame in N) */
static void tw_vmem(uint8_t *m, int k)        /* a voice that sounds: six carriers, voice k its own ratios; its name */
{
    memset(m, 0, 128);
    for (int o = 0; o < 6; o++) {
        uint8_t *b = m + 17 * o;
        b[0] = 99; b[1] = 60; b[2] = 40; b[3] = 60; b[4] = 99; b[5] = 90; b[6] = 80; b[7] = 0;
        b[12] = 7 << 3; b[14] = (uint8_t)(o < 2 ? 99 : 70); b[15] = (uint8_t)(((1 + (o * (k + 1)) % 7) << 1));
    }
    for (int i = 0; i < 4; i++) { m[102 + i] = 99; m[106 + i] = 50; }
    m[110] = 31; m[111] = 8; m[117] = 24;
    char nm[11]; snprintf(nm, sizeof nm, "Twin Vc %-2d", k + 1); memcpy(m + 118, nm, 10);
}
static int preset_named(const char *n);
static int sb_goto(int cat) { for (int i = 0; i < SB_NCAT + 2 && sb_cat != cat; i++) turn(ENC_KNOB1, 1); return sb_cat == cat; }
/* PULSE is all synthesis: a sample slot sent is no kit of the drum track's (YOUR KITS gone, kits of
 * samples are DUST's KIT); PRESETS on the drums walks PULSE's kits only, and the drums still play */
static void sc_ukit(void)
{
    boot_wait();
    uint32_t len = make_slot();
    EXPECT(send_sample(1, len, 384) >= 0, "the slot not sent");
    wait_ms(1500);
    int dt = -1; for (int t = 0; t < NTRK; t++) if (is_drum(t)) dt = t;
    trk = dt; tap(B_HOME); wait_ms(200);
    int bad = 0;
    for (int i = 0; i < 60; i++) { turn(ENC_PRESETS, 1); int k; if (snd_fam(preset_of[trk], &k) != SF_KIT || (sticky == PG_SND && sb_cat != SB_SMP)) bad++; }
    EXPECT(!bad, "PRESETS on the drums: %d steps out of PULSE's kits (category %d)", bad, sb_cat);
    EXPECT(!snd_load(trk, SM_BASE), "a slot of yours taken as a kit");
    shot("ukit");
    snd_note_on(&S, GB_OWNER(OWN_KEY, 0), trk, 0, 1.0f); double pk = peak_over(300);
    EXPECT(pk > 0.01, "the drums silent (peak %.4f)", pk);
}
static void sc_sounds(void)
{
    boot_wait();
    uint8_t raw[700], rep[700]; uint32_t rn, m;
    /* the bank: 20 voices in B1..B20, as editor-love.html writes it (begin, the bytes, end) */
    static uint8_t img[XB_LEN];
    memset(img, 0, sizeof img);
    for (int k = 0; k < 20; k++) tw_vmem(img + 16 + 128 * k, k);
    xb_head(img, 0xFFFFFu);
    raw[0] = 2; raw[1] = 0; raw[2] = (uint8_t)XB_LEN; raw[3] = (uint8_t)(XB_LEN >> 8);
    EXPECT(tw_ed(ED_BANK, raw, 4, rep, &rn, 2000) == ED_BANK, "BANK begin");
    for (uint32_t off = 0; off < XB_LEN; off += 300) {
        uint32_t k = XB_LEN - off < 300 ? XB_LEN - off : 300;
        raw[0] = 3; raw[1] = 0; raw[2] = (uint8_t)off; raw[3] = (uint8_t)(off >> 8); memcpy(raw + 4, img + off, k);
        EXPECT(tw_ed(ED_BANK, raw, 4 + k, rep, &rn, 2000) == ED_BANK, "BANK data %u", off);
    }
    m = msg_mark(); raw[0] = 4; raw[1] = 0; EXPECT(tw_ed(ED_BANK, raw, 2, rep, &rn, 5000) == ED_BANK, "BANK end");
    EXPECT(wait_msg(m, "DX7 SAVED", 4000), "no DX7 SAVED");
    wait_ms(800);
    EXPECT(fb_used[0] == 0xFFFFFu && fbb_ok(19) && !fbb_ok(20), "the bank's voices: %X", fb_used[0]);
    EXPECT(!strcmp(snd_name(FB_BASE), "TWIN VC 1") && !strcmp(snd_name(FB_BASE + 19), "TWIN VC 20"), "the voices' names: '%s' '%s'", snd_name(FB_BASE), snd_name(FB_BASE + 19));
    /* PRESETS on TRACKS: SOUNDS shows where the knob is, the keys play as ever, and it goes back by itself */
    select_track(1); wait_ms(150);                       /* (the PAD track, FM6's: the DX7 voices) */
    tap(B_HOME); wait_ms(200);
    int before = sticky, p0 = preset_of[trk];
    sm_set(&S.trk[trk].send_rev, 0.55f); sm_set(&S.trk[trk].send_dly, 0.3f);   /* the mixer's sends stay through a preset */
    turn(ENC_PRESETS, 1); wait_ms(200);
    EXPECT(fabsf(S.trk[trk].send_rev.tgt - 0.55f) < 0.001f && fabsf(S.trk[trk].send_dly.tgt - 0.3f) < 0.001f, "PRESETS reset the sends (REV %.2f DLY %.2f)", S.trk[trk].send_rev.tgt, S.trk[trk].send_dly.tgt);
    EXPECT(sticky == PG_SND && sb_back == before, "PRESETS did not open SOUNDS (page %d, back %d)", sticky, sb_back);
    EXPECT(preset_of[trk] != p0, "PRESETS did not change the sound");
    shot("sounds-presets");
    int p1 = preset_of[trk];
    tapkey(white_key[5]); wait_ms(100);
    EXPECT(preset_of[trk] == p1, "SOUNDS opened by PRESETS: a key changed the sound");
    turn(ENC_PRESETS, 2); turn(ENC_PRESETS, -1);
    EXPECT(sticky == PG_SND, "SOUNDS closed while PRESETS turned");
    wait_ms(4600);
    EXPECT(sticky == before, "SOUNDS did not go back by itself (page %d)", sticky);
    /* PRESETS walks every sound once: the factory synth sounds, the 20 voices */
    {
        static uint8_t seen[3000]; int n = 0, start = preset_of[trk], back = 0, bank = 0, pads = 0;
        memset(seen, 0, sizeof seen);
        for (int i = 0; i < 400 && !back; i++) {
            tw_enc[ENC_PRESETS] += 1; wait_ms(12);
            int f = preset_of[trk];
            if (f == start && i) { back = 1; break; }
            EXPECT(f >= 0 && f < 3000, "PRESETS: sound %d", f);
            if (f >= 0 && f < 3000 && !seen[f]) { seen[f] = 1; n++; if (f >= LP_BASE) pads++; else if (f >= FB_BASE) bank++; }
        }
        int nf = 0; for (int i = 0; i < gb_npresets; i++) nf += trk_takes(trk, gb_presets[i].engine);   /* (the track's own) */
        int nu = 0; for (int k = 0; k < US_N; k++) nu += us_used(k);
        printf("[%8.3f]    PRESETS all round: %d sounds (%d factory, %d of yours, %d DX7 voices, %d pads)\n", tw_s(), n + 1, nf, nu, bank, pads);
        EXPECT(back && bank == 20 && pads == LOVE_PADS_N && n + 1 >= nf + nu + 20 + LOVE_PADS_N, "PRESETS all round: %d sounds, %d voices, %d pads, back %d", n + 1, bank, pads, back);
        for (int i = 0; i < 30; i++) { tw_enc[ENC_PRESETS] -= 1; wait_ms(12); }
        wait_ms(4600);
    }
    /* the DX7 category: its tiles are the voices, by name; one chosen: that voice, heard */
    tap(B_HOME); wait_ms(200);
    turn(ENC_PRESETS, 1); wait_ms(200); turn(ENC_KNOB2, 0); tw_enc[ENC_KNOB2] += 1; wait_ms(200);   /* (PRESETS, then a knob: it stays) */
    EXPECT(sticky == PG_SND && sb_back < 0, "PRESETS + a knob: SOUNDS not kept (page %d)", sticky);
    EXPECT(sb_goto(SB_BANK), "no DX7 category");
    wait_ms(200); shot("sounds-dx7");
    EXPECT(!strncmp(V.tile[2].text, "TWIN VC 3", 9), "DX7 tile 3: '%s'", V.tile[2].text);
    int tine = preset_named("TINE EP"); snd_load(trk, tine); wait_ms(50);
    /* (PTCH turned to B6 by hand: the voice the engine waits for is the one read) */
    gb_patch_set(&S.trk[trk].patch, SP_E7, FM6_NFACTORY + 5); base[trk][SP_E7] = S.trk[trk].patch.p[SP_E7]; wait_ms(60);
    EXPECT(fm6_user_id[trk] == FM6_NFACTORY + 5, "PTCH on B6: the voice read is %d", fm6_user_id[trk]);
    snd_load(trk, tine); wait_ms(50);
    keydown(white_key[10]); double ref = peak_over(400); keyup(white_key[10]); wait_ms(600);
    snd_load(trk, sb_o[2]); wait_ms(50);   /* (the keys only play; a tile is chosen by PRESETS/the editor) */
    keydown(white_key[2]); double pk = peak_over(400); keyup(white_key[2]); wait_ms(300);
    printf("[%8.3f]    voice 3: peak %.4f (the factory TINE EP: %.4f)\n", tw_s(), pk, ref);
    EXPECT(preset_of[trk] == FB_BASE + 2 && S.trk[trk].patch.engine == ENG_FM6 && fm6_ptch(trk) == FM6_NFACTORY + 2, "the key did not choose voice 3 (%d)", preset_of[trk]);
    EXPECT(fm6_user_id[trk] == FM6_NFACTORY + 2, "voice 3 was not read for the note (%d)", fm6_user_id[trk]);
    EXPECT(pk > 0.3 * ref && ref > 0.001, "voice 3 is not heard (peak %.4f, a factory sound %.4f)", pk, ref);
    EXPECT(V.sound[trk] && !strcmp(V.sound[trk], "TWIN VC 3"), "the track's name is not the voice's");
    /* on SOUNDS the keys always play, never pick: after PRESETS, after a knob, after SELECT */
    { turn(ENC_PRESETS, 1); wait_ms(150); int pp = preset_of[trk];
      EXPECT(sb_back < 0, "PRESETS on EDIT's SOUNDS: left it (%d)", sb_back);
      wait_ms(100); shot("sounds-keysplay");
      tapkey(white_key[6]); wait_ms(100);
      EXPECT(preset_of[trk] == pp, "PRESETS then a key: the key chose another sound (%d, was %d)", preset_of[trk], pp);
      turn(ENC_PRESETS, -1); wait_ms(100); turn(ENC_KNOB2, 1); turn(ENC_KNOB2, -1); turn(ENC_SELECT, 1); turn(ENC_SELECT, -1); wait_ms(100);
      EXPECT(sb_goto(SB_BANK), "back to DX7"); pp = preset_of[trk]; tapkey(white_key[5]); wait_ms(100);
      EXPECT(preset_of[trk] == pp, "a knob, SELECT, then a key: the key chose a sound (%d, was %d)", preset_of[trk], pp);
      snd_load(trk, sb_o[2]); wait_ms(100); }
    turn(ENC_SELECT, 1); wait_ms(200);
    EXPECT(sb_cat == SB_BANK && sb_pg == 1 && sb_o[3] == FB_BASE + 19 && sb_o[4] < 0, "DX7 page 2: %d %d", sb_pg, sb_o[3]);
    shot("sounds-dx7-2");
    turn(ENC_SELECT, -1);
    /* a favourite: KNOB 4; kept a moment later; FAVS: its key */
    m = msg_mark(); turn(ENC_KNOB4, 1);
    EXPECT(us_fav[0] == FB_BASE + 2 || us_fav[1] == FB_BASE + 2 || us_fav[2] == FB_BASE + 2, "the voice is not a favourite");
    EXPECT(wait_msg(m, "FAVOURITES KEPT", 6000), "the favourites were not kept");
    wait_saved(4000);
    EXPECT(sb_goto(SB_FACT), "no FACTORY category");   /* (a synth track's factory sounds in one category) */
    wait_ms(200); shot("sounds-pad");
    EXPECT(!strcmp(sb_cat_name(sb_cat), "FACTORY"), "the category: %s", sb_cat_name(sb_cat));
    { int16_t o[16]; int n = sb_list(1, SB_FACT, 0, o), c = -1, w = sb_where(HB_BASE + 30, &c);   /* (HALO's factory bank, its 32 voices, after the FM6 sounds) */
      EXPECT(n >= 40 && c == SB_FACT && w == n - 2, "FACTORY: %d sounds, HALO's 31st at %d (category %d)", n, w, c);
      snd_load(trk, HB_BASE + 4); wait_ms(100);
      EXPECT(preset_of[trk] == HB_BASE + 4 && fm6_ptch(trk) == FM6_NFACTORY + 4 && fm6_user_id[trk] == FM6_NFACTORY + 4 && !strcmp(snd_name(HB_BASE + 4), "DISCOBASS"), "HALO's 5th not on the track (%d %d %d %s)", preset_of[trk], fm6_ptch(trk), fm6_user_id[trk], snd_name(HB_BASE + 4));
      snd_load(trk, HB_BASE + 30); wait_ms(100);
      EXPECT(fm6_ptch(trk) == FM6_NFACTORY + FM6_NBANK - 1 && fm6_sl[trk] == 30 && fm6_bk[trk] == FB_NBK && fm6_user_id[trk] == FM6_NFACTORY + FM6_NBANK - 1, "HALO's 31st: PTCH %d slot %d", fm6_ptch(trk), fm6_sl[trk]);
      turn(ENC_SELECT, 1); turn(ENC_SELECT, 1); wait_ms(200); EXPECT(sb_cat == SB_FACT && sb_pg == 2, "FACTORY's 3rd page: %d %d", sb_cat, sb_pg); shot("sounds-halo-factory"); turn(ENC_SELECT, -1); turn(ENC_SELECT, -1); wait_ms(200); }
    for (int w = 0; w < 16; w++) if (sb_o[w] >= 0 && gb_presets[sb_o[w]].kind == K_PAD) { snd_load(trk, sb_o[w]); break; }
    wait_ms(100);
    int pad = preset_of[trk];
    EXPECT(pad >= 0 && pad < gb_npresets && gb_presets[pad].kind == K_PAD, "PAD's first key: sound %d", pad);
    m = msg_mark(); turn(ENC_KNOB4, 1); turn(ENC_KNOB4, 1);
    EXPECT(said_since(m, "ALREADY A FAVOURITE"), "a favourite added twice");
    EXPECT(sb_goto(SB_FAV), "no FAVS category");
    wait_ms(200); shot("sounds-favs");
    int at = -1, at2 = -1; for (int i = 0; i < US_NFAV; i++) { if (us_fav[i] == FB_BASE + 2) at = i; if (us_fav[i] == pad) at2 = i; }
    EXPECT(at >= 0 && at2 >= 0 && at != at2, "the two favourites: %d %d", at, at2);
    if (at >= 0) { snd_load(trk, sb_o[at]); wait_ms(100); EXPECT(preset_of[trk] == FB_BASE + 2, "FAVS: the voice's key gave %d", preset_of[trk]); }
    if (at >= 0 && at < US_NFAV - 1) { turn(ENC_KNOB3, 1); EXPECT(us_fav[at + 1] == FB_BASE + 2, "MOVE did not move the favourite"); turn(ENC_KNOB3, -1); EXPECT(us_fav[at] == FB_BASE + 2, "MOVE back"); }
    if (at2 >= 0) { snd_load(trk, sb_o[at2]); turn(ENC_KNOB4, -1); EXPECT(us_fav[at2] != pad, "FAV left did not remove it"); turn(ENC_KNOB4, 1); }
    wait_ms(2000); wait_saved(4000);
    /* SELECT walks the pages, category after category, round to the first */
    { int cats = 0, last = -1, c0 = ui_cuts; EXPECT(sb_goto(SB_FAV), "FAVS"); for (int i = 0; i < 40; i++) { if (sb_cat != last) { last = sb_cat; cats++; } turn(ENC_SELECT, 1); wait_ms(60); if (sb_cat == SB_FAV && i) break; }
      EXPECT(ui_cuts == c0, "every sound's name whole on its tile: %d cut, the last '%s'", ui_cuts - c0, ui_cut_last);
      printf("[%8.3f]    SELECT through SOUNDS: %d categories\n", tw_s(), cats); EXPECT(cats >= 8, "SELECT: %d categories", cats); }   /* (HALO: FAVS, FACTORY, YOURS, a DX7 bank of yours, the 4 of the firmware) */
    EXPECT(sb_cat == SB_FAV && sb_pg == 0, "SELECT all round: not back on FAVS"); EXPECT(sticky == PG_SND, "SELECT through SOUNDS: left it (page %d)", sticky);   /* (SOUNDS no more on EDIT) */
    /* the DX7 pads: a category a bank, 32 each; a key: that pad, read from the flash, heard */
    { EXPECT(sb_goto(SB_LP0), "no PADS CLASSIC category"); wait_ms(200); shot("sounds-pads");
      EXPECT(sb_n == 32 && sb_o[0] == LP_BASE && V.tile[0].text && !strncmp(V.tile[0].text, snd_name(LP_BASE + 0), 8), "PADS CLASSIC: %d sounds, the first %d '%s'", sb_n, sb_o[0], V.tile[0].text ? V.tile[0].text : "-");
      snd_load(trk, sb_o[1]); wait_ms(150);
      EXPECT(preset_of[trk] == LP_BASE + 1 && fm6_ptch(trk) == FM6_NFACTORY + FM6_NBANK + 1 && fm6_user_id[trk] == FM6_NFACTORY + FM6_NBANK + 1, "pad 2 not on the track (%d %d %d)", preset_of[trk], fm6_ptch(trk), fm6_user_id[trk]);
      keydown(white_key[7]); double pp = peak_over(1500); keyup(white_key[7]); wait_ms(1500);
      printf("[%8.3f]    pad %s: peak %.4f\n", tw_s(), snd_name(LP_BASE + 1), pp);
      EXPECT(pp > 0.002, "pad 2 not heard (%.4f)", pp);
      turn(ENC_SELECT, 1); turn(ENC_SELECT, 1); wait_ms(100);
      EXPECT(sb_cat == SB_LP0 + 1 && sb_pg == 0, "SELECT after PADS CLASSIC's 2 pages: category %d page %d", sb_cat, sb_pg); }
    /* the 4th DX7 bank, KEYS: its first is a piano, heard */
    { EXPECT(sb_goto(SB_LP0 + 3), "no KEYS DX7 category"); wait_ms(200); shot("sounds-keys");
      EXPECT(sb_n == 32 && sb_o[0] == LP_BASE + 96 && V.tile[0].text && !strncmp(V.tile[0].text, "PIANO", 5), "KEYS DX7: %d sounds, the first %d '%s'", sb_n, sb_o[0], V.tile[0].text ? V.tile[0].text : "");
      snd_load(trk, sb_o[0]); wait_ms(150);
      EXPECT(preset_of[trk] == LP_BASE + 96 && fm6_ptch(trk) == FM6_NFACTORY + FM6_NBANK + 96, "the piano not on the track (%d %d)", preset_of[trk], fm6_ptch(trk));
      keydown(white_key[7]); double kp = peak_over(800); keyup(white_key[7]); wait_ms(800);
      printf("[%8.3f]    keys %s: peak %.4f\n", tw_s(), snd_name(LP_BASE + 96), kp);
      EXPECT(kp > 0.002, "the piano not heard (%.4f)", kp); }
    /* the drum track: the kits */
    tap(B_HOME); wait_ms(200);
    for (int i = 0; i < NTRK && !is_drum(trk); i++) { turn(ENC_ALGORITHM, 1); wait_ms(100); }
    EXPECT(is_drum(trk), "no drum track chosen");
    int k0 = kit_now(), s0 = sticky; turn(ENC_PRESETS, 1); wait_ms(200);   /* on PULSE, PRESETS walks the kits */
    EXPECT(kit_pos(kit_now()) == kit_pos(k0) + 1 && sticky == PG_SND && sb_n == UKIT_N + DRUM_NFKIT + 1 && sb_o[kit_pos(kit_now())] == KT_BASE + kit_now(), "the drum track's PRESETS: kit %d (from %d), page %d, %d places", kit_now(), k0, sticky, sb_n);
    EXPECT(V.list_base == 0 && !strcmp(V.tile[kit_pos(kit_now())].text, kit_now() > UKIT_N ? drum_fkit_names[kit_now() - UKIT_N - 1] : "INIT"), "the kit not named in the list");
    shot("sounds-kits");
    turn(ENC_PRESETS, -1); wait_ms(200);
    EXPECT(kit_now() == k0 && sticky == PG_SND, "PRESETS back: kit %d (%d)", kit_now(), k0);
    wait_ms(4500); EXPECT(sticky == s0, "the list not gone after 4 s (page %d)", sticky);
    for (int i = 0; i < NTRK && is_drum(trk); i++) { turn(ENC_ALGORITHM, -1); wait_ms(100); }
    /* the lights: HOME > LIGHTS on, every button glows faint in every frame, none is ever a full light for it */
    tap(B_HOME); wait_ms(200);
    hs[HS_LIGHTS] = 2; hs[HS_KEYS] = 2; home_apply();
    { int full = 0, faint = 0;
      for (int i = 0; i < 400; i++) { wait_ms(1); full += tw_led[BTN_FX] + tw_led[BTN_SEL] + tw_led[BTN_ARP] + tw_led[14 + white_key[1]]; faint += tw_glow[BTN_FX] && tw_glow[BTN_ARP] && tw_glow[14 + white_key[1]]; }
      printf("[%8.3f]    lights: faint %d of 400 ms, full %d\n", tw_s(), faint, full);
      EXPECT(full == 0 && faint >= 398, "LIGHTS: full %d, faint %d", full, faint); }   /* (put out by the interrupt) */
    hs[HS_LIGHTS] = 0; hs[HS_KEYS] = 0; home_apply();
    /* a second bank, named, in the sample pool: its own category by its name; its voice B2 plays, not bank 1's */
    {   static uint8_t im2[XB_LEN];
        memset(im2, 0, sizeof im2);
        for (int k = 0; k < 5; k++) tw_vmem(im2 + 16 + 128 * k, 40 + k);
        tw_vmem(im2 + 16 + 128 * 29, 69);
        memcpy(im2 + XB_NAME, "MY  PADS", 8);
        xb_head(im2, 0x2000001Fu);
        raw[0] = 2; raw[1] = 1; raw[2] = (uint8_t)XB_LEN; raw[3] = (uint8_t)(XB_LEN >> 8);
        EXPECT(tw_ed(ED_BANK, raw, 4, rep, &rn, 2000) == ED_BANK, "BANK 2 begin");
        for (uint32_t off = 0; off < XB_LEN; off += 300) {
            uint32_t k = XB_LEN - off < 300 ? XB_LEN - off : 300;
            raw[0] = 3; raw[1] = 1; raw[2] = (uint8_t)off; raw[3] = (uint8_t)(off >> 8); memcpy(raw + 4, im2 + off, k);
            EXPECT(tw_ed(ED_BANK, raw, 4 + k, rep, &rn, 2000) == ED_BANK, "BANK 2 data %u", off);
        }
        m = msg_mark(); raw[0] = 4; raw[1] = 1; EXPECT(tw_ed(ED_BANK, raw, 2, rep, &rn, 5000) == ED_BANK, "BANK 2 end");
        EXPECT(wait_msg(m, "MY  PADS SAVED", 4000), "no MY  PADS SAVED");
        wait_ms(1500);
        EXPECT(pool.size[POOL_BK] == 2u * POOL_SECT && fb_at[1] == pool.at[POOL_BK] + 16u && fb_used[1] == 0x2000001Fu && !strcmp(fb_bn[1], "MY  PADS"), "bank 2: pool %X at %X used %X '%s'", pool.size[POOL_BK], fb_at[1], fb_used[1], fb_bn[1]);
        raw[0] = 0; EXPECT(tw_ed(ED_BANK, raw, 1, rep, &rn, 2000) == ED_BANK && rn == 2 + 16 * FB_NBK && rep[1] == FB_NBK && rep[2 + 16 + 4] == 1 && !memcmp(rep + 2 + 16 + 5, "MY  PADS", 8), "BANK status: no bank 2 by name");
        raw[0] = 4; raw[1] = 20;                          /* (a bank put in the pool left the samples' editor busy until a restart) */
        EXPECT(tw_ed(ED_SAMPLE, raw, 2, rep, &rn, 3000) == ED_SAMPLE, "a sample slot not emptied after a bank in the pool (%d)", rn ? rep[0] : -1);
        EXPECT(pool.at[POOL_BK] >= pool_room[1][0], "bank 2 in the samples' big room (%X)", pool.at[POOL_BK]);
        select_track(1); wait_ms(150); tap(B_HOME); wait_ms(200);
        turn(ENC_PRESETS, 1); wait_ms(200); tw_enc[ENC_KNOB2] += 1; wait_ms(200);
        EXPECT(sb_goto(SB_BANK + 1), "no MY  PADS category");
        wait_ms(200); shot("sounds-bank2");
        EXPECT(!strcmp(sb_cat_name(sb_cat), "MY  PADS") && sb_n == 32 && !strncmp(V.tile[1].text, "TWIN VC 42", 10), "bank 2's page: '%s' %d '%s'", sb_cat_name(sb_cat), sb_n, V.tile[1].text);
        snd_load(trk, sb_o[1]); wait_ms(150);
        EXPECT(preset_of[trk] == FB2_BASE + 1 && fm6_ptch(trk) == FM6_NFACTORY + 1 && fm6_bk[trk] == 1 && fm6_user_id[trk] == FM6_NFACTORY + 1, "bank 2's B2 not on the track (%d %d %d)", preset_of[trk], fm6_bk[trk], fm6_user_id[trk]);
        EXPECT(V.sound[trk] && !strcmp(V.sound[trk], "TWIN VC 42"), "the track's name is not bank 2's voice");
        turn(ENC_SELECT, 1); wait_ms(150); snd_load(trk, sb_o[13]); wait_ms(150);   /* (slot 30: past PTCH's 27, the sound says which) */
        EXPECT(preset_of[trk] == FB2_BASE + 29 && fm6_ptch(trk) == FM6_NFACTORY + 26 && fm6_sl[trk] == 29 && fm6_user_id[trk] == FM6_NFACTORY + 26 && !strcmp(snd_name(FB2_BASE + 29), "TWIN VC 70"), "bank 2's B30 (%d %d %d '%s')", preset_of[trk], fm6_sl[trk], fm6_user_id[trk], snd_name(FB2_BASE + 29));
        { double pk = 0; keydown(white_key[3]); pk = peak_over(400); keyup(white_key[3]); wait_ms(300); EXPECT(pk > 0.001, "B30 not heard (%.4f)", pk); }
        EXPECT(sb_goto(SB_BANK), "DX7 again"); snd_load(trk, sb_o[1]); wait_ms(150);
        EXPECT(preset_of[trk] == FB_BASE + 1 && fm6_bk[trk] == 0 && fm6_user_id[trk] == FM6_NFACTORY + 1, "bank 1's B2 after bank 2's (%d %d)", preset_of[trk], fm6_bk[trk]);
    }
    tap(B_HOME); wait_ms(300);
    save_and_wait();
}
/* the free take (REC on an empty project, a drum loop played freely, REC on the next "1" a little late or
 * early, as a hand presses it): each hit on its step, none moved to the step before, no hole at the loop's end */
static void ft_play(double step_ms, double rec_ms, int bars, int *bad, int *n_ev, int kind)
{
    /* kind 0: a beat; 1: a kick and a snare only (any grid fits them); 2: the beat, then the "1" played again before REC */
    static const struct { int step, key; } H0[] = { { 0, 0 }, { 2, 4 }, { 4, 2 }, { 6, 4 }, { 7, 0 }, { 8, 0 }, { 10, 4 }, { 12, 2 }, { 14, 4 }, { 15, 2 } },
        H1[] = { { 0, 0 }, { 12, 2 } };
    const struct { int step, key; } *H = kind == 1 ? (const void *)H1 : (const void *)H0;
    const int NH = kind == 1 ? 2 : (int)(sizeof H0 / sizeof H0[0]);
    new_project(0); trk = 3; wait_ms(300);
    tap(B_REC); wait_ms(300);
    uint64_t t0 = tw_ns + 200000000u; uint32_t r = 7;
    for (int b = 0; b < bars; b++) for (int i = 0; i < NH; i++) {
        r = r * 1103515245u + 12345u; double jit = (double)((r >> 16) % 41) - 20.0;   /* +-20 ms */
        if (b == 0 && i == 0) jit = 0;
        wait_until(t0 + (uint64_t)(((b * 16 + H[i].step) * step_ms + jit) * 1e6));
        tw_keys |= 1u << H[i].key; wait_ms(40); tw_keys &= ~(1u << H[i].key);
    }
    if (kind == 2) { wait_until(t0 + (uint64_t)((bars * 16 * step_ms + 15) * 1e6)); tw_keys |= 1u; wait_ms(40); tw_keys &= ~1u; }
    wait_until(t0 + (uint64_t)((bars * 16 * step_ms + rec_ms) * 1e6));
    tw_btn |= 1u << B_REC; wait_ms(60); tw_btn &= ~(1u << B_REC); wait_ms(400);
    const seq_pat *p = &Q.t[3].pat[Q.t[3].cur];
    int steps = p->steps, got[128] = { 0 }; *bad = 0; *n_ev = p->n;
    for (int i = 0; i < p->n; i++) {
        int32_t t = p->ev[i].tick, g = (t + SEQ_TPS / 2) / SEQ_TPS;
        int32_t x = Q.t[3].quant ? g : -1;
        if (x >= 0) got[x % steps]++;
        else { double fs = (double)t / SEQ_TPS; int nr = (int)(fs + 0.5) % steps; if (fabs(fs - (int)(fs + 0.5)) > 0.25) (*bad)++; got[nr]++; }
    }
    for (int b = 0; b < steps / 16; b++) for (int i = 0; i < NH; i++) { int s = b * 16 + H[i].step; if (got[s]) got[s]--; else (*bad)++; }
    for (int s = 0; s < steps; s++) if (got[s]) *bad += got[s];
    printf("[%8.3f]    free take (%s) %d bar(s), a step %.1f ms, REC %+.0f ms: %d bars %.1f BPM QUANT %d, %d events, %d off their step\n",
           tw_s(), kind == 1 ? "kick, snare" : kind == 2 ? "the 1 again" : "a beat", bars, step_ms, rec_ms, steps / 16, Q.bpm, Q.t[3].quant, p->n, *bad);
    tap(B_PLAY); wait_ms(200);
}
/* the drums' gestures: the DRUMS grid (white keys the steps, silent; KNOB STEP HIT LEVEL; the
 * sheet), a drum step held (KNOB 1 its sound, LEVEL and RATCHET that sound alone), the live mutes (EDIT + a black key,
 * then the white keys), the hits lighting their keys, HOME held: the menu, open when let go */
/* a save while it plays: the flash window off for an erase silences what is read from the flash (samples,
 * kits): a stutter. The next save's bank erased beforehand (stopped, untouched): a save then writes pages only */
/* LAUNCH, a clip held + a knob: KNOB 1 ERASE, KNOB 2 LENGTH, KNOB 3 PITCH, KNOB 4 SHIFT; undo EDIT + OCT- */
#define SAID(t) EXPECT(info_live && !strcmp(info, t), "the screen says '%s', not '%s'", info, t)
static void sc_clipknobs(void)
{
    boot_wait();
    new_project(0); wait_ms(200);
    int a = 2; trk = a; tap(B_HOME); wait_ms(200);
    seq_add(&Q, a, 0, SEQ_TPS, 48, 100);              /* (clip 1, playing: one note) */
    seq_pat_assign(&Q, &Q.t[a].pat[2], &Q.t[a].pat[0]); Q.t[a].pat[2].ev[0].note = 50;   /* (clip 3: another, not playing) */
    tap(B_SAVE); wait_ms(300);
    int ck = clip_key(a, 2), st = Q.t[a].pat[2].steps;
    keydown(ck); wait_ms(200); shot("clipknobs-held");
    turn(ENC_KNOB3, 2); turn(ENC_KNOB4, 1); turn(ENC_KNOB2, 1); wait_ms(100);
    EXPECT(Q.t[a].pat[2].ev[0].note == 52 && Q.t[a].pat[2].ev[0].tick == SEQ_TPS && Q.t[a].pat[2].steps == 2 * st,
           "clip held + KNOB 3/4/2: note %d (52), tick %d (%d), steps %d (%d)", Q.t[a].pat[2].ev[0].note, Q.t[a].pat[2].ev[0].tick, SEQ_TPS, Q.t[a].pat[2].steps, 2 * st);
    EXPECT(Q.t[a].pat[0].ev[0].note == 48 && Q.t[a].cur == 0, "clip 1 touched (%d) or launched (%d)", Q.t[a].pat[0].ev[0].note, Q.t[a].cur);
    turn(ENC_KNOB1, 1); wait_ms(100); shot("clipknobs-erased");
    keyup(ck); wait_ms(300);
    EXPECT(!pat_used(a, 2) && !Q.t[a].pat[2].made && Q.t[a].cur == 0 && Q.t[a].next != 2, "clip held + KNOB 1: not erased (%d notes) or launched (next %d)", Q.t[a].pat[2].n, Q.t[a].next);
    press(B_EDIT); wait_ms(100); tap(B_OCTD); wait_ms(100); release(B_EDIT); wait_ms(200);
    EXPECT(Q.t[a].pat[2].n == 1 && Q.t[a].pat[2].ev[0].note == 50 && Q.t[a].pat[2].steps == st, "EDIT + OCT-: the hold not undone in one (%d notes, note %d, %d steps)", Q.t[a].pat[2].n, Q.t[a].pat[2].n ? Q.t[a].pat[2].ev[0].note : -1, Q.t[a].pat[2].steps);
    for (int i = 0; i < 80; i++) seq_add(&Q, a, (i % st) * SEQ_TPS, SEQ_TPS, 50 + i / st, 100);   /* (clip 1: 81 notes, x2 = 162) */
    uint32_t m = msg_mark(); ck = clip_key(a, 0);
    keydown(ck); wait_ms(200); turn(ENC_KNOB2, 1); wait_ms(100); keyup(ck); wait_ms(200);
    EXPECT(said_since(m, "CLIP MEMORY FULL") && Q.t[a].pat[0].n == SEQ_PATEV && Q.t[a].pat[0].steps == 2 * st, "SIZE x2 on 81 notes: %d copied out of sight, nothing said", Q.t[a].pat[0].n);
    /* a whole scene: one click asks, a second one erases; one undo gives its 4 clips, their names and what
     * played back, and says so */
    new_project(0); wait_ms(200);
    for (int t = 0; t < NTRK; t++) { seq_add(&Q, t, 0, SEQ_TPS, 48 + t, 100); cln[t][0][0] = (char)('A' + t); }
    seq_mute(&Q, 1, 1); tap(B_PLAY); wait_ms(200); tap(B_SAVE); wait_ms(300); ck = scene_key(0); keydown(ck); wait_ms(200);
    m = msg_mark(); turn(ENC_KNOB1, 1); wait_ms(60); turn(ENC_KNOB1, 1); wait_ms(60); turn(ENC_KNOB1, 1); wait_ms(100);
    EXPECT(Q.t[0].pat[0].n == 1 && said_since(m, "AGAIN: ERASE SCENE 1"), "a scene held + KNOB 1, a quick turn: erased unasked (%d notes)", Q.t[0].pat[0].n); shot("clipknobs-scene-again");
    wait_ms(500); turn(ENC_KNOB1, 1); wait_ms(100); keyup(ck); wait_ms(200);
    for (int t = 0; t < NTRK; t++) EXPECT(!pat_used(t, 0) && !cln[t][0][0] && (Q.t[t].mute & SEQ_STOPPED), "scene erased: track %d has %d notes, mute %d", t, Q.t[t].pat[0].n, Q.t[t].mute);
    press(B_EDIT); wait_ms(100); tap(B_OCTD); wait_ms(100); wait_ms(100); SAID("UNDONE: SCENE 1"); release(B_EDIT); wait_ms(2600);
    for (int t = 0; t < NTRK; t++) EXPECT(Q.t[t].pat[0].n == 1 && Q.t[t].pat[0].ev[0].note == 48 + t && cln[t][0][0] == 'A' + t && Q.t[t].mute == (t == 1 ? SEQ_MUTED : 0),
                                          "scene's erase undone: track %d has %d notes, name %c, mute %d", t, Q.t[t].pat[0].n, cln[t][0][0] ? cln[t][0][0] : '-', Q.t[t].mute);
    /* a scene launched: what is muted by hand stays so, a stopped clip comes back; that clip launched alone: its track back */
    seq_step_toggle(&Q, 0, 4, 60, 100); seq_copy(&Q, 0, 0, 1); tap(B_SAVE); wait_ms(200);
    for (int t = 0; t < NTRK; t++) if (t != 1) Q.t[t].mute = SEQ_STOPPED;
    tapkey(scene_key(1)); for (int i = 0; i < 500 && Q.t[0].cur != 1; i++) wait_ms(10); wait_ms(50);
    for (int t = 0; t < NTRK; t++) EXPECT(Q.t[t].cur == 1 && Q.t[t].mute == (t == 1 ? SEQ_MUTED : 0), "scene 2 launched: track %d on %d, mute %d", t, Q.t[t].cur + 1, Q.t[t].mute);
    tapkey(clip_key(1, 1)); for (int i = 0; i < 500 && Q.t[1].mute; i++) wait_ms(10);
    EXPECT(!Q.t[1].mute, "HALO's clip launched alone: its track still muted");
    /* SAVE held: ALGORITHM the tempo, SELECT the scenes */
    { float b0 = Q.bpm; press(B_SAVE); wait_ms(150); turn(ENC_ALGORITHM, 2); turn(ENC_SELECT, 1); wait_ms(100); EXPECT(Q.bpm > b0 && ln_top == 1, "SAVE held: tempo %.0f (%.0f before), scenes from %d", Q.bpm, b0, ln_top + 1); release(B_SAVE); wait_ms(100); }
}
/* (as in Live) a clip keeps its changes when left for another; held + the F# on the right: back as it was
 * when launched or last saved, its sound too */
static void sc_sections(void)
{
    boot_wait();
    new_project(0); wait_ms(200);
    /* (HALO: DUST's PRESETS list your sample slots since PR #81, none in a new twin) */
    int t = 1; trk = t; tap(B_HOME); wait_ms(200);
    seq_add(&Q, t, 0, SEQ_TPS, 60, 100); seq_add(&Q, t, 4 * SEQ_TPS, SEQ_TPS, 62, 100);
    /* a long press launches, never saves: SAVE + 1 held 2 s, nothing written */
    press(B_SAVE); wait_ms(300); keydown(white_key[0]); wait_ms(2000); keyup(white_key[0]); release(B_SAVE); wait_ms(300);
    EXPECT(keep[t].h.n == 0 && save_key < 0, "SAVE + 1 held 2 s: saved (%d notes kept)", keep[t].h.n);
    /* saved: COPY, then 1 (the one playing) */
    copy_into(0); wait_saved(5000); wait_ms(300);
    EXPECT(keep[t].h.n == 2, "COPY + 1: the pattern as saved has %d notes (2)", keep[t].h.n);
    /* changed, not saved: a note more, another sound */
    seq_add(&Q, t, 8 * SEQ_TPS, SEQ_TPS, 64, 100);
    int po = preset_of[t]; turn(ENC_PRESETS, 3); wait_ms(200);
    EXPECT(Q.t[t].pat[0].n == 3 && preset_of[t] != po, "the change: %d notes, sound %d (%d)", Q.t[t].pat[0].n, preset_of[t], po);
    /* the autosave keeps what plays (its saved version too): opened again, the same */
    save_project(0); wait_saved(5000); load_project(); wait_ms(300);
    EXPECT(Q.t[t].pat[0].n == 3 && keep[t].h.n == 2 && preset_of[t] != po, "opened again: %d notes playing (3), %d saved (2), sound %d", Q.t[t].pat[0].n, keep[t].h.n, preset_of[t]);
    /* held + the F# on the right: back as saved, notes and sound (P1* shown before) */
    tap(B_HOME); wait_ms(200);
    EXPECT(pat_mod(trk) && V.pat_badge == 0, "the pattern changed: not seen so (pattern %d)", V.pat_badge + 1);
    { int ck = clip_key(t, 0); press(B_SAVE); wait_ms(200); keydown(ck); wait_ms(100); tapkey(white_key[14] + 1); wait_ms(100); tapkey(white_key[14] + 1); wait_ms(100); keyup(ck); wait_ms(200); release(B_SAVE); wait_ms(300); }
    EXPECT(Q.t[t].pat[0].n == 2 && preset_of[t] == po, "held + F#: %d notes (2), sound %d (%d)", Q.t[t].pat[0].n, preset_of[t], po);
    shot("sections-back");
    /* (as in Live) changed again, then another clip played: the first keeps its change */
    seq_add(&Q, t, 8 * SEQ_TPS, SEQ_TPS, 64, 100);
    tap(B_PLAY); wait_ms(100);
    press(B_SAVE); wait_ms(200); tapkey(clip_key(t, 1)); wait_ms(200); release(B_SAVE);
    for (int i = 0; i < 400 && Q.t[t].cur != 1; i++) wait_ms(10);
    EXPECT(Q.t[t].cur == 1 && Q.t[t].pat[0].n == 3, "clip 2 played: clip 1 has %d notes (3: as it was left)", Q.t[t].pat[0].n);
    /* copied into another pattern: COPY, 3 while 2 plays (3 empty: at once) */
    seq_add(&Q, t, 2 * SEQ_TPS, SEQ_TPS, 67, 100);
    { int sk = scene_key(Q.t[t].cur); press(B_SAVE); wait_ms(300); keydown(sk); wait_ms(100); tapkey(scene_key(2)); wait_ms(100); keyup(sk); wait_ms(100); release(B_SAVE); } wait_saved(5000); wait_ms(200);
    EXPECT(Q.t[t].pat[2].n == 1 && Q.t[t].cur == 1, "COPY + 3: pattern 3 has %d notes (1), playing %d", Q.t[t].pat[2].n, Q.t[t].cur + 1);
    /* over a saved pattern: COPY, 1: AGAIN; the key again within 3 s: copied */
    seq_add(&Q, t, 6 * SEQ_TPS, SEQ_TPS, 69, 100);
    uint32_t m = msg_mark();
    int sk2 = scene_key(Q.t[t].cur);
    press(B_SAVE); wait_ms(200); keydown(sk2); wait_ms(100); tapkey(scene_key(0)); wait_ms(200);
    EXPECT(said_since(m, "AGAIN: OVER 1") && Q.t[t].pat[0].n == 3, "scene 2 held, 1 tapped over a written clip: no AGAIN (%d notes)", Q.t[t].pat[0].n);
    shot("sections-again");
    tapkey(scene_key(0)); wait_ms(200); keyup(sk2); wait_ms(100); release(B_SAVE); wait_saved(5000);
    EXPECT(Q.t[t].pat[0].n == 2 && Q.t[t].pat[0].ev[0].note == 67 && Q.t[t].pat[0].ev[1].note == 69,
           "the key again: pattern 1 is not what played (%d notes, %d)", Q.t[t].pat[0].n, Q.t[t].pat[0].ev[0].note);
    /* LAUNCH, ALGORITHM right: the SONG screen */
    tap(B_HOME); wait_ms(200); tap(B_SAVE); wait_ms(200); turn(ENC_SELECT, 1); wait_ms(200);
    EXPECT(sticky == PG_SONG, "CLIPS, SELECT right: not the SONG screen (%d)", sticky);
    { uint32_t w = msg_mark(); int n = Q.song_n; tapkey(white_key[0]); wait_ms(200); EXPECT(!n && said_since(w, "NO SONG YET") && !Q.song_play, "SONG screen, key 1, no song: not said (%d lines)", n); }
    tapkey(white_key[1]); wait_ms(200); EXPECT(Q.song_rec, "SONG screen, key 2: no SONG REC"); for (int i = 0; i < 500 && !Q.song_n; i++) wait_ms(10); tapkey(white_key[1]); wait_ms(500);
    { uint32_t w = msg_mark(); int n = Q.song_n; tapkey(white_key[1]); wait_ms(600); EXPECT(n && Q.song_n == n && !Q.song_rec && said_since(w, "AGAIN: OVER THE SONG"), "SONG REC over a song: not asked (%d lines, %d)", n, Q.song_n);
      tapkey(white_key[1]); wait_ms(600); EXPECT(Q.song_rec, "SONG REC over a song, asked and tapped again: nothing"); for (int i = 0; i < 500 && !Q.song_n; i++) wait_ms(10); tapkey(white_key[0]); wait_ms(200);
      EXPECT(!Q.song_rec && Q.song_play && Q.song_n, "SONG screen, key 1 while it records: the song not played (%d %d %d)", Q.song_rec, Q.song_play, Q.song_n); tapkey(white_key[0]); wait_ms(200); EXPECT(!Q.song_play, "key 1 again: not LOOP"); }
    tap(B_HOME); wait_ms(200);
    /* LAUNCH, hands free: SAVE tapped on TRACKS; a press, the scene on the bar; 15 CLIPS; 9 COPY */
    seq_add(&Q, 3, 0, SEQ_TPS, 0, 100); seq_copy(&Q, 3, 0, 3);
    tap(B_HOME); wait_ms(200); tap(B_SAVE); wait_ms(300);
    EXPECT(sticky == PG_CLIPS, "SAVE on TRACKS: not LAUNCH (%d)", sticky);
    tapkey(scene_key(3)); wait_ms(300); shot("launch-scenes");
    EXPECT(Q.t[t].next == 3 || Q.t[t].cur == 3, "LAUNCH, scene 4: not queued (next %d)", Q.t[t].next);
    { int c3 = Q.t[2].cur; tapkey(clip_key(2, 2)); wait_ms(300);
      EXPECT((Q.t[2].next == 2 || Q.t[2].cur == 2) && (Q.t[t].next == 3 || Q.t[t].cur == 3), "LAUNCH, ACID's clip 3: not queued alone (ACID %d, was %d)", Q.t[2].next, c3); }
    { int t0 = trk; turn(ENC_PRESETS, 2); wait_ms(200); EXPECT(ln_top == 2 && trk == t0 && sticky == PG_CLIPS && V.page == UI_LAUNCH, "CLIPS, PRESETS: not scrolled (%d)", ln_top);
      shot("launch-scroll"); turn(ENC_PRESETS, -2); wait_ms(200); }
    {   /* 16 scenes: SELECT to the last four, scene 16 launched, a clip copied there */
      int d = 3; turn(ENC_PRESETS, 20); wait_ms(200);
      EXPECT(ln_top == SEQ_NPAT - 4, "LAUNCH: the last scenes not reached (%d)", ln_top); shot("launch-16");
      int c = Q.t[d].cur;
      seq_copy(&Q, d, c, 15); tapkey(scene_key(15)); wait_ms(300);
      EXPECT(Q.t[d].pat[15].n == Q.t[d].pat[c].n && (Q.t[d].next == 15 || Q.t[d].cur == 15), "LAUNCH, scene 16: not queued (next %d, %d notes)", Q.t[d].next, Q.t[d].pat[15].n);
      shot("launch-16-on"); turn(ENC_PRESETS, -20); wait_ms(200);
      EXPECT(ln_top == 0, "LAUNCH: back to the first scenes (%d)", ln_top); tapkey(scene_key(3)); wait_ms(300); }
    { int d = 3, c = Q.t[d].cur, sk = scene_key(c); keydown(sk); wait_ms(300); EXPECT(ln_hold == sk, "LAUNCH, a scene held: not held"); shot("launch-copy");
      tapkey(scene_key(5)); wait_ms(200); keyup(sk); wait_ms(300);
      EXPECT(Q.t[d].pat[5].n == Q.t[d].pat[c].n && Q.t[d].pat[5].n && Q.t[d].next != 5 && Q.t[d].cur != 5, "LAUNCH, scene %d held, 6 tapped: PULSE not copied (%d notes) or launched", c + 1, Q.t[d].pat[5].n); }
    { uint32_t b0 = seq_bar(&Q); while (seq_bar(&Q) == b0) wait_ms(5);   /* (just past a bar line: the next one is a bar away) */
      wait_ms(20); int d = 3, c = Q.t[d].cur;                    /* the clip playing tapped: stopped on the bar; again: back */
      tapkey(clip_key(d, c)); wait_ms(300); EXPECT(Q.t[d].cue == 1 && !Q.t[d].mute, "LAUNCH, PULSE's playing clip tapped: not stopping on the bar (cue %d, mute %d)", Q.t[d].cue, Q.t[d].mute);
      for (int i = 0; i < 400 && !Q.t[d].mute; i++) wait_ms(10);
      EXPECT(Q.t[d].mute && Q.t[d].cur == c, "LAUNCH, PULSE's clip: not stopped on the bar"); wait_ms(150); shot("launch-stopped");
      tapkey(clip_key(d, c)); wait_ms(100); EXPECT(Q.t[d].cue == 2 || !Q.t[d].mute, "LAUNCH, PULSE's stopped clip tapped: not coming back (cue %d)", Q.t[d].cue);
      for (int i = 0; i < 400 && Q.t[d].mute; i++) wait_ms(10);
      EXPECT(!Q.t[d].mute && Q.t[d].cur == c, "LAUNCH, PULSE's clip: not back on the bar");
      /* held + the F# on the right: back as saved (changed: CHANGES LOST, the F# again) */
      int ck = clip_key(d, c), n0 = keep[d].h.n; seq_add(&Q, d, 2 * SEQ_TPS, SEQ_TPS, 1, 100);
      keydown(ck); wait_ms(100); tapkey(white_key[14] + 1); wait_ms(100); tapkey(white_key[14] + 1); wait_ms(100); keyup(ck); wait_ms(200);
      EXPECT(Q.t[d].pat[c].n == n0 && !Q.t[d].mute && Q.t[d].cue == 0, "LAUNCH, PULSE's clip held + F#: not back as saved (%d notes, %d)", Q.t[d].pat[c].n, n0); }
    { int h = 1;                                                 /* an empty cell tapped: a clip made there, kept by the project */
      EXPECT(!pat_used(h, 6) && !Q.t[h].pat[6].made, "HALO's 7: not empty");
      tapkey(clip_key(h, 6)); wait_ms(300);
      EXPECT(Q.t[h].pat[6].made && (Q.t[h].next == 6 || Q.t[h].cur == 6) && (V.tile[6].trks >> 1 & 1), "LAUNCH, an empty cell tapped: no clip made (made %d, shown %02x)", Q.t[h].pat[6].made, V.tile[6].trks);
      shot("launch-made");
      save_project(0); wait_saved(5000); load_project(); wait_ms(300);
      EXPECT(Q.t[h].pat[6].made && !Q.t[h].pat[5].made, "the clip made, empty: not kept by the project (%d %d)", Q.t[h].pat[6].made, Q.t[h].pat[5].made); }
    { int d = 3;                                                 /* PULSE: 1 a kick, copied to 2, a hat on 2, 1 played, 2 again: the hat there */
      if (!Q.playing) tap(B_PLAY);
      tapkey(clip_key(d, 0)); for (int i = 0; i < 400 && Q.t[d].cur != 0; i++) wait_ms(10);
      Q.t[d].pat[0].n = 0; Q.t[d].pat[0].nlock = 0; seq_add(&Q, d, 0, SEQ_TPS, 0, 100);   /* (a kick alone, on the clip playing) */
      int ck = clip_key(d, 0); keydown(ck); wait_ms(100); tapkey(clip_key(d, 1)); wait_ms(100); tapkey(clip_key(d, 1)); wait_ms(100); keyup(ck); wait_ms(200);
      tapkey(clip_key(d, 1)); for (int i = 0; i < 400 && Q.t[d].cur != 1; i++) wait_ms(10);
      seq_add(&Q, d, 2 * SEQ_TPS, SEQ_TPS, 2, 100);
      tapkey(clip_key(d, 0)); for (int i = 0; i < 400 && Q.t[d].cur != 0; i++) wait_ms(10);
      tapkey(clip_key(d, 1)); for (int i = 0; i < 400 && Q.t[d].cur != 1; i++) wait_ms(10);
      EXPECT(Q.t[d].cur == 1 && Q.t[d].pat[1].n == 2 && Q.t[d].pat[0].n == 1, "PULSE 2 played again: %d hits (2: the kick, the hat), 1 has %d", Q.t[d].pat[1].n, Q.t[d].pat[0].n); }
    tap(B_PLAY); wait_ms(200);
}
static void sc_savestutter(void)
{
    boot_wait();
    printf("[%8.3f]    stopped, untouched: the next bank erased beforehand\n", tw_s());
    for (int i = 0; i < 200 && !store_proj_ready(); i++) wait_ms(100);
    EXPECT(store_proj_ready(), "the next save's bank not prepared after 20 s stopped");
    seq_step_toggle(&Q, 3, 2, 0, 100); wait_ms(100);           /* (a change: the save writes) */
    tap(B_PLAY); wait_ms(500);
    uint32_t d0 = dark_halves; save_and_wait(); uint32_t d1 = dark_halves - d0;
    printf("[%8.3f]    a save while it plays, prepared: %u halves with the flash off\n", tw_s(), d1);
    EXPECT(d1 == 0, "a save while it plays (prepared): %u halves with the flash off (a stutter)", d1);
    seq_step_toggle(&Q, 3, 3, 0, 100); wait_ms(100);
    d0 = dark_halves; save_and_wait(); uint32_t d2 = dark_halves - d0;   /* (not prepared again: it plays) */
    printf("[%8.3f]    a save right after, not prepared: %u halves with the flash off\n", tw_s(), d2);
    tap(B_PLAY); wait_ms(300);
}
/* the CPU over its time (TWIN_HALF_US, host/twin.sh) while it plays and saves: CPU OVERLOAD is said, and nothing
 * of the window runs while a save has it off (said from the sound's loop, the window off: a freeze) */
/* (the monkey's seed 6) REC armed while stopped (REC READY), the menu opened and closed: SAVE still saves */
static void sc_recsave(void)
{
    boot_wait();
    seq_step_toggle(&Q, 3, 2, 0, 100); wait_ms(100);
    tap(B_REC); wait_ms(300);
    printf("[%8.3f]    armed %d sticky %d\n", tw_s(), (int)recording_armed, sticky);
    press(B_HOME); wait_ms(700); release(B_HOME); wait_ms(300); tap(B_HOME); wait_ms(300);
    save_and_wait();
    tap(B_REC); wait_ms(300); save_and_wait();
}
extern uint32_t tw_half_us;
static void sc_oversave(void)
{
    boot_wait();
    tap(B_PLAY); wait_ms(500);
    for (int k = 0; k < 3; k++) {
        /* an erase of 300 ms (a slow part's: TWIN_ERASE_MS, host/twin.sh) under way, the window off, and the sound over
         * its time meanwhile (a heavy moment): the load guard's CPU OVERLOAD comes while the window is off */
        while (!flash_xip_on()) wait_ms(1);
        tw_erase_r = 1; tw_erase_at = 0xE1000u;            /* (started at the main loop's top, as the firmware's: tw_loop_top) */
        while (tw_erase_at) wait_ms(1);
        EXPECT(tw_erase_r == 0, "an erase in the staging area refused");   /* (0xE0000, left empty: erasable) */
        tw_half_us = 6200; wait_ms(200); tw_half_us = 0;
        wait_ms(5500);                                     /* (CPU OVERLOAD said at most every 5 s) */
    }
    EXPECT(said_since(0, "OVERLOAD"), "the CPU over its time: no CPU OVERLOAD said");
    seq_step_toggle(&Q, 3, 2, 0, 100); wait_ms(100); save_and_wait();
    tap(B_PLAY); wait_ms(300);
}
/* playing, a pattern
 * saved after another (SAVE held + its key held 1.5 s): how many audio halves the flash window was off (the samples and
 * kits silent meanwhile) */
static void sc_savepat(void)
{
    boot_wait();
    for (int i = 0; i < 200 && !store_proj_ready(); i++) wait_ms(100);
    tap(B_PLAY); wait_ms(800);
    uint32_t total = 0;
    for (int k = 0; k < 8; k++) {
        seq_step_toggle(&Q, 3, k, 0, 100); wait_ms(100);              /* (a change: the save writes) */
        uint32_t d0 = dark_halves;
        copy_into(k);
        wait_ms(300); wait_saved(8000); wait_ms(500);
        uint32_t d = dark_halves - d0; total += d;
        { uint32_t a = 0, n = 0; store_proj_find(&a, &n, 0); printf("[%8.3f]    pattern %d saved while playing: %u halves with the flash off (%.0f ms); the copy at %05X, %u bytes\n", tw_s(), k + 1, d, d * 1.451, a, n); }
    }
    EXPECT(total == 0, "8 pattern saves while playing: %u halves with the flash off (a stutter)", total);
    tap(B_PLAY); wait_ms(300);
    /* the autosave (stopped, untouched 2.5 s): PLAY pressed while it writes; then 8 more saves while it plays */
    for (int round = 0; round < 3; round++) {
        seq_step_toggle(&Q, 3, 9 + round, 0, 100);
        int seen = 0; for (int i = 0; i < 2500 && !seen; i++) { wait_ms(10); seen = saving; }   /* (at most every 20 s) */
        uint32_t d0 = dark_halves; tap(B_PLAY); wait_ms(300); wait_saved(8000); wait_ms(300);
        uint32_t d = dark_halves - d0;
        printf("[%8.3f]    round %d: the autosave %s, PLAY pressed then: %u halves with the flash off\n", tw_s(), round, seen ? "writing" : "not seen", d);
        EXPECT(seen && d == 0, "round %d: PLAY during the autosave: %u halves with the flash off (seen %d)", round, d, seen);
        uint32_t t2 = 0;
        for (int k = 0; k < 8; k++) {
            seq_step_toggle(&Q, 3, k, 0, 100); wait_ms(100); uint32_t d1 = dark_halves;
            copy_into(k);
            wait_ms(300); wait_saved(8000); wait_ms(300); t2 += dark_halves - d1;
        }
        printf("[%8.3f]    round %d: 8 more saves while playing: %u halves with the flash off\n", tw_s(), round, t2);
        EXPECT(t2 == 0, "round %d: 8 saves while playing: %u halves with the flash off", round, t2);
        tap(B_PLAY); wait_ms(6000);                                   /* (stopped: the other bank prepared meanwhile) */
    }
}
/* GLO > MUTE: the 4 tracks, the 16 drum sounds; PULSE's pages on EDIT SEL ARP */
static void sc_dmixer(void)
{
    boot_wait();
    new_project(0); wait_ms(200);
    int dt = -1; for (int t = 0; t < NTRK; t++) if (is_drum(t)) dt = t;
    gb_patch *p = &S.trk[dt].patch;
    tap(B_HOME); wait_ms(300); shot("home-tracks5");
    press(B_GLO); wait_ms(700);                                    /* (the controls map) GLO held: MUTE, from anywhere */
    EXPECT(V.page == UI_KEYS && !strcmp(V.btile[0].text, "DUST") && !strcmp(V.btile[4].text, "SOLO 1") && !strcmp(V.btile[8].text, "FILL"), "GLO held: not MUTE (view %d)", V.page);
    keydown(white_key[2]); wait_ms(50); keyup(white_key[2]); wait_ms(100);
    EXPECT(((p->dmute >> 2) & 1u) && V.tile[2].style == T_EMPTY, "MUTE: a white key, its drum sound not muted (%04x)", p->dmute);
    { int k = 0, j = 0; for (; k < 27; k++) if (white_of[k] < 0 && j++ == 1) break;   /* the 2nd black key: HALO */
      keydown(k); wait_ms(50); keyup(k); wait_ms(100);
      EXPECT(Q.t[1].mute && V.btile[1].style == T_EMPTY, "MUTE: the 2nd black key, HALO not muted"); }
    { int k = 0, j = 0; for (; k < 27; k++) if (white_of[k] < 0 && j++ == 6) break;   /* the 7th black key: ACID's solo */
      keydown(k); wait_ms(50); keyup(k); wait_ms(100);
      EXPECT(solo[2], "MUTE: the 7th black key, ACID not solo"); }
    wait_ms(1500); shot("mute");
    tap(B_OCTU); wait_ms(100); EXPECT(ml_on, "GLO held + OCT+: no MIDI LEARN"); tap(B_OCTU); wait_ms(100);
    release(B_GLO); wait_ms(300);
    EXPECT(sticky == PG_TRACKS && Q.t[1].mute && V.mute[1], "GLO let go: not back on TRACKS, or HALO's mute lost");
    keydown(white_key[0]); wait_ms(100); EXPECT(V.page == UI_TRACKS && !((p->dmute) & 1u), "TRACKS: a key mutes instead of playing (%04x)", p->dmute); keyup(white_key[0]); wait_ms(100);
    S.trk[0].send_rev.tgt = 0.6f; S.trk[3].pan.tgt = 0.8f;
    tap(B_GLO); wait_ms(300); EXPECT(sticky == PG_MIX, "GLO: not MIX (%d)", sticky); shot("mix-level");
    turn(ENC_PRESETS, 5); wait_ms(300); EXPECT(mix_row == 5, "MIX: PRESETS x5 not REV (%d)", mix_row); shot("mix-rev");
    turn(ENC_SELECT, 3); wait_ms(300); EXPECT(sticky == PG_MASTER, "MIX, SELECT: not on to MASTER (%d)", sticky); shot("mix-master");   /* (MIX MUTE TEMPO MASTER) */
    tap(B_FX); wait_ms(300);                                       /* FX tapped: PUNCH, the keys without FX held */
    EXPECT(sticky == PG_PUNCH && V.page == UI_KEYS, "FX: not PUNCH (page %d, view %d)", sticky, V.page);
    keydown(white_key[0]); wait_ms(200);
    EXPECT(punch_key == white_key[0], "PUNCH page: a key held, no punch-in (%d)", punch_key);
    keyup(white_key[0]); wait_ms(200);
    EXPECT(punch_key < 0, "PUNCH page: the key let go, the punch-in still on (%d)", punch_key);
    turn(ENC_SELECT, 1); wait_ms(200);
    EXPECT(sticky == PG_FX, "PUNCH, SELECT: not the sends (%d)", sticky);
    turn(ENC_SELECT, -3); wait_ms(150);
    EXPECT(sticky == PG_PUNCH, "SELECT back: not on PUNCH (%d)", sticky);
    while (trk != dt) { turn(ENC_ALGORITHM, dt > trk ? 1 : -1); wait_ms(100); }
    open_pg(B_EDIT, PG_DSHAPE); wait_ms(200);   /* (EDIT = SOUND, SOURCE HIT, MIX) */
    EXPECT(sticky == PG_DSHAPE, "PULSE EDIT: SOUND SOURCE, not on SOURCE (%d)", sticky);
    turn(ENC_PRESETS, 1); wait_ms(200); EXPECT(sticky == PG_DMOTION, "PULSE EDIT: not HIT after SOURCE (%d)", sticky);
    turn(ENC_PRESETS, 1); wait_ms(200); EXPECT(sticky == PG_DMIX, "PULSE EDIT: not MIX (%d)", sticky);
    tap(B_SEL); wait_ms(200); EXPECT(sticky == PG_KIT, "PULSE SEL: not KIT (%d)", sticky);   /* (SEL = the kit, no EDIT page twice) */
    turn(ENC_SELECT, 1); wait_ms(200); EXPECT(sticky == PG_ENV, "PULSE SEL: not TUNE (%d)", sticky);
    turn(ENC_SELECT, 1); wait_ms(200); EXPECT(sticky == PG_ENV, "PULSE SEL past TUNE: not TUNE (%d)", sticky);
    tap(B_EDIT); wait_ms(200); EXPECT(sticky == PG_DMIX, "PULSE EDIT from SEL: not the page shown last, MIX (%d)", sticky);
    int n = last_note & 15;
    tap(B_LFO); wait_ms(300);                           /* LFO: the sound's FILTER (FILTERS merged in it) */
    EXPECT(sticky == PG_DFILT && V.knob[0].label && !strcmp(V.knob[0].label, "TONE"), "LFO: not FILTER (page %d)", sticky);
    int t0 = drum_knob_get(p, n, GB_DK_TONE);
    turn(ENC_KNOB1, -6); wait_ms(100);
    EXPECT(drum_knob_get(p, n, GB_DK_TONE) == t0 - 6, "FILTER: TONE %d (%d)", drum_knob_get(p, n, GB_DK_TONE), t0 - 6);
    turn(ENC_KNOB1, -50); turn(ENC_KNOB2, 80); wait_ms(2500); shot("dfilters");   /* (a cutoff lower, a resonance: its shape) */
    tap(B_ENV); wait_ms(300);                           /* ENV: AMP, the envelope (ENVELOPES merged in it) */
    EXPECT(sticky == PG_DAMP && V.knob[1].label && !strcmp(V.knob[1].label, "DECAY"), "ENV: not AMP with DECAY (page %d)", sticky);
    int a0 = drum_knob_get(p, n, GB_DK_ATTACK), d0 = drum_knob_get(p, n, GB_DK_DECAY);
    turn(ENC_KNOB1, 4); turn(ENC_KNOB2, -3); wait_ms(100);
    EXPECT(drum_knob_get(p, n, GB_DK_ATTACK) == a0 + 4 && drum_knob_get(p, n, GB_DK_DECAY) == d0 - 3, "AMP: ATTACK %d (%d), DECAY %d (%d)",
           drum_knob_get(p, n, GB_DK_ATTACK), a0 + 4, drum_knob_get(p, n, GB_DK_DECAY), d0 - 3);
    wait_ms(2500); shot("denvs");
    turn(ENC_ALGORITHM, -1); wait_ms(300);
    EXPECT(trk == 2 && sticky == PG_ENV && !V.cell && V.knob[0].label && !strcmp(V.knob[0].label, "DEC"), "ACID from the drums' AMP: not its own ENV (track %d, page %d, %s)", trk + 1, sticky, V.knob[0].label ? V.knob[0].label : "-");
}
static void sc_shape(void)
{
    boot_wait();
    new_project(0); wait_ms(200);
    int dt = -1; for (int t = 0; t < NTRK; t++) if (is_drum(t)) dt = t;
    while (trk != dt) { turn(ENC_ALGORITHM, dt > trk ? 1 : -1); wait_ms(100); }
    tap(B_SEQ); wait_ms(300);
    tapkey(3); wait_ms(150);                                       /* (the grid: a black key picks SNARE) */
    open_pg(B_EDIT, PG_DSHAPE); wait_ms(200);
    EXPECT(sticky == PG_DSHAPE && V.cell && !strcmp(V.cell, "SNARE"), "EDIT, SELECT on the drums: not SNARE's SOURCE (page %d, %s)", sticky, V.cell ? V.cell : "-");
    gb_patch *p = &S.trk[dt].patch;
    int n = last_note & 15, pi0 = drum_knob_get(p, n, GB_DK_PITCH), k0 = drum_knob_get(p, 0, GB_DK_PITCH);
    turn(ENC_KNOB2, 3); wait_ms(100);
    EXPECT(drum_knob_get(p, n, GB_DK_PITCH) == pi0 + 3 && drum_knob_get(p, 0, GB_DK_PITCH) == k0, "PITCH: %d (%d), the kick's %d (%d)",
           drum_knob_get(p, n, GB_DK_PITCH), pi0 + 3, drum_knob_get(p, 0, GB_DK_PITCH), k0);
    EXPECT(V.knob[0].label && !strcmp(V.knob[0].label, "MODEL") && V.knob[1].label && !strcmp(V.knob[1].label, "PITCH"), "the 1st page's knobs' names");
    shot("shape");
    tap(B_LFO); wait_ms(200);                                     /* (FILTER on LFO, AMP on ENV) */
    EXPECT(sticky == PG_DFILT && V.knob[0].label && !strcmp(V.knob[0].label, "TONE"), "SEL: not FILTER (page %d)", sticky);
    int t0 = drum_knob_get(p, n, GB_DK_TONE);
    turn(ENC_KNOB1, -4); wait_ms(100);
    shot("filter");
    open_pg(B_EDIT, PG_DMOTION); wait_ms(200);
    EXPECT(sticky == PG_DMOTION && V.knob[0].label && !strcmp(V.knob[0].label, "PUNCH"), "SEL: not HIT (page %d)", sticky);
    int u0 = drum_knob_get(p, n, GB_DK_PUNCH);
    turn(ENC_KNOB1, 3); wait_ms(100);
    EXPECT(drum_knob_get(p, n, GB_DK_TONE) == t0 - 4 && drum_knob_get(p, n, GB_DK_PUNCH) == u0 + 3, "TONE %d (%d), PUNCH %d (%d)",
           drum_knob_get(p, n, GB_DK_TONE), t0 - 4, drum_knob_get(p, n, GB_DK_PUNCH), u0 + 3);
    shot("hit");
    tap(B_ENV); wait_ms(200);
    EXPECT(sticky == PG_DAMP, "ENV: not AMP (page %d)", sticky);
    shot("amp");
    open_pg(B_EDIT, PG_DMIX); wait_ms(200);
    EXPECT(sticky == PG_DMIX && V.knob[0].label && !strcmp(V.knob[0].label, "PAN"), "ARP: not MIX (page %d)", sticky);
    shot("mix");
    gb_patch keep = *p;
    save_project(0); wait_saved(5000);
    drum_dv_default(p->dv[n], n);
    load_project(); wait_ms(300);
    EXPECT(!memcmp(S.trk[dt].patch.dv, keep.dv, sizeof keep.dv), "the project opened again: the sound's values not kept");
    tap(B_ENV); wait_ms(200); tap(B_EDIT); wait_ms(200);
    EXPECT(sticky == PG_DMIX, "EDIT from ENV: not the page it showed last, MIX (page %d)", sticky);
    tap(B_EDIT); wait_ms(200);
    EXPECT(sticky == PG_DMIX, "EDIT again: MIX left (page %d)", sticky);   /* (KIT on SEL, FILTERS on LFO) */
}
/* the SNARE's SOURCE page: MODEL goes no further than BELL; the cell's name follows its MODEL */
static void sc_dsample(void)
{
    boot_wait();
    new_project(0); wait_ms(200);
    int dt = -1; for (int t = 0; t < NTRK; t++) if (is_drum(t)) dt = t;
    while (trk != dt) { turn(ENC_ALGORITHM, dt > trk ? 1 : -1); wait_ms(100); }
    tap(B_SEQ); wait_ms(300);
    tapkey(3); wait_ms(150);
    open_pg(B_EDIT, PG_DSHAPE); wait_ms(200);
    gb_patch *p = &S.trk[dt].patch; int n = last_note & 15;
    turn(ENC_KNOB1, 9); wait_ms(150);                  /* (BELL last, LoVE's cowbell) */
    EXPECT(p->dv[n][0] == 6 && V.pad_names[n] && !strcmp(V.pad_names[n], "BELL") && V.pad_names[0] && !strcmp(V.pad_names[0], "KICK"),
           "MODEL past BELL (6): model %d, the cell's name %s, the kick's %s", p->dv[n][0], V.pad_names[n] ? V.pad_names[n] : "-", V.pad_names[0] ? V.pad_names[0] : "-");
    for (int i = 0; i < 16; i++) { uint8_t d[GB_DV_N]; drum_dv_default(d, i); EXPECT(d[0] == PAD_MODEL[i], "PAD_MODEL[%d] %d, the engine's %d", i, PAD_MODEL[i], d[0]); }
    shot("dsample-cym");
    turn(ENC_KNOB1, -2); wait_ms(150);
    EXPECT(p->dv[n][0] == 4 && V.pad_names[n] && !strcmp(V.pad_names[n], "OPEN"), "MODEL OPEN HAT: the cell's name %s", V.pad_names[n] ? V.pad_names[n] : "-");
}
/* HALO playing a chord, PRESETS turned through its
 * sounds, the FM-1's slow work priced: no half late */
static void sc_halopre(void)
{
    boot_wait(); wait_ms(800);
    int h = -1; for (int t = 0; t < NTRK; t++) if (trk_takes(t, ENG_FM6) && h < 0) h = t;
    trk = h; for (int st = 0; st < 16; st += 2) seq_step_toggle(&Q, h, st, 0, 100);
    tap(B_PLAY); wait_ms(500);
    keydown(white_key[0]); keydown(white_key[2]); keydown(white_key[4]);
    uint32_t u = tw_underruns;
    wav_on("halopre"); wait_ms(1000);
    for (int i = 0; i < 20; i++) { printf("CHANGE %.4f %u from %d %s ", tw_s(), tw_wav_n, preset_of[h], snd_name(preset_origin(preset_of[h]))); turn(ENC_PRESETS, 1); printf("to %d %s\n", preset_of[h], snd_name(preset_origin(preset_of[h]))); wait_ms(600); }
    for (int i = 0; i < 60; i++) { turn(ENC_PRESETS, 1); wait_ms(150); }
    for (int i = 0; i < 40; i++) { turn(ENC_PRESETS, -1); wait_ms(150); }
    keyup(white_key[0]); keyup(white_key[2]); keyup(white_key[4]);
    EXPECT(tw_underruns == u, "120 HALO presets while playing: %u halves late", tw_underruns - u);
}
static void sc_ukits(void)              /* PULSE: INIT never changed, 4 kits of yours from it */
{
    boot_wait();
    new_project(0); wait_ms(200);
    for (int k = 0; k < UKIT_N; k++) kit_clear(k);
    int dt = -1; for (int t = 0; t < NTRK; t++) if (is_drum(t)) dt = t;
    while (trk != dt) { turn(ENC_ALGORITHM, dt > trk ? 1 : -1); wait_ms(100); }
    tap(B_SEQ); wait_ms(300);
    tapkey(3); wait_ms(150);
    open_pg(B_EDIT, PG_DSHAPE); wait_ms(200);
    gb_patch *p = &S.trk[dt].patch; int n = last_note & 15;
    EXPECT(kit_now() == 0, "a new project not on INIT (%d)", kit_now());
    turn(ENC_KNOB1, 9); wait_ms(100);
    EXPECT(kit_now() == 1 && ukit[0][n][0] == 6 && p->dv[n][0] == 6, "INIT edited: not KIT 1 (%d)", kit_now());
    sticky = PG_KIT; wait_ms(200);
    EXPECT(V.knob[0].value && !strcmp(V.knob[0].value, "KIT 1"), "KIT shows '%s'", V.knob[0].value ? V.knob[0].value : "");
    shot("ukits");
    turn(ENC_KNOB1, -1); wait_ms(100);
    EXPECT(kit_now() == UKIT_N + 5 && V.knob[0].value && !strcmp(V.knob[0].value, "BREAK"), "KIT 1, left: not BREAK (%d)", kit_now());
    shot("ukits-break");
    turn(ENC_KNOB1, -1); wait_ms(100);                  /* (the KIT knob: INIT 606 707 808 909 BREAK KIT 1..4) */
    { uint8_t fk[16][GB_DV_N]; drum_kit_factory(fk, 3);
      EXPECT(kit_now() == UKIT_N + 4 && !memcmp(fk, p->dv, sizeof fk) && V.knob[0].value && !strcmp(V.knob[0].value, "909"), "BREAK, left: not 909 (%d)", kit_now()); }
    shot("ukits-909");
    turn(ENC_KNOB1, -4); wait_ms(100);
    { uint8_t d[GB_DV_N]; drum_dv_default(d, n); EXPECT(kit_now() == 0 && !memcmp(d, p->dv[n], GB_DV_N), "INIT not INIT's"); }
    shot("ukits-init");
    tap(B_HOME); wait_ms(100); turn(ENC_PRESETS, 3); wait_ms(100);   /* PRESETS on HOME walks the kits too */
    EXPECT(kit_now() == UKIT_N + 3 && sticky == PG_SND, "PRESETS right 3 from INIT: not 808 (%d, page %d)", kit_now(), sticky);
    shot("ukits-presets-808");
    turn(ENC_PRESETS, -5); wait_ms(100);
    EXPECT(kit_now() == 0, "PRESETS left past INIT: not INIT (%d)", kit_now());
    wait_ms(4500); EXPECT(sticky == PG_TRACKS, "the list not gone back to HOME (page %d)", sticky); open_pg(B_SEL, PG_KIT); wait_ms(100);
    turn(ENC_KNOB1, 1 + DRUM_NFKIT); wait_ms(100);
    EXPECT(kit_now() == 1 && p->dv[n][0] == 6, "KIT 1 not back");
    turn(ENC_KNOB1, 1); wait_ms(100);
    EXPECT(kit_now() == 2 && p->dv[n][0] != 6, "KIT 2 not INIT's copy");
    turn(ENC_KNOB1, -1); wait_ms(100);
    wait_ms(2600);
    save_and_wait();
    new_project(0); wait_ms(200);
    EXPECT(kit_now() == 0 && ukit[0][n][0] == 6, "NEW: your kits lost");
    load_project(); wait_ms(300);
    EXPECT(kit_now() == 1 && ukit[0][n][0] == 6 && S.trk[dt].patch.dv[n][0] == 6, "opened again: KIT 1 lost (%d)", kit_now());
}
/* on the cell the level never climbs with the noise; a charger
 * (no computer) seen, the level only climbs; the charger out, the level of the cell again */
static void sc_charge(void)
{
    extern int tw_usb_on; extern int32_t tw_batt;
    tw_usb_on = 0; tw_batt = 560; wait_ms(20000);
    EXPECT(V.batt_usb == 0 && V.batt <= 100, "on the cell: charging %d, level %d", V.batt_usb, V.batt);
    int b0 = V.batt, up = 0;
    for (int i = 0; i < 40; i++) { tw_batt = i & 1 ? 556 : 566; wait_ms(1000); if (V.batt > b0) up = V.batt; }
    EXPECT(!up && V.batt_usb == 0, "on the cell: the level climbed %d -> %d with noise (charging %d)", b0, up, V.batt_usb);
    int b1 = V.batt, dn = 0, prev = 255;
    for (int i = 0; i < 60; i++) { tw_batt = 582 + (i * 7) % 13; wait_ms(1000); if (V.batt_usb) { if (prev != 255 && V.batt < prev) dn = 1; prev = V.batt; } }
    EXPECT(V.batt_usb && !dn && V.batt <= 100, "charger: charging %d, level fell %d (%d -> %d)", V.batt_usb, dn, b1, V.batt);
    shot("charging");
    tw_batt = 566; wait_ms(40000);
    EXPECT(V.batt_usb == 0 && V.batt <= 100, "charger out: still charging %d, level %d", V.batt_usb, V.batt);
    shot("charger-out");
    tw_usb_on = 1; tw_batt = 600; wait_ms(1500);
    EXPECT(V.batt_usb != 0, "computer: not charging");
}

static void sc_pulseplay(void)          /* steps set on the PULSE grid, then PLAY: they stay */
{
    boot_wait(); wait_ms(3000);
    int dt = -1; for (int t = 0; t < NTRK; t++) if (is_drum(t)) dt = t;
    while (trk != dt) { turn(ENC_ALGORITHM, dt > trk ? 1 : -1); wait_ms(100); }
    tap(B_SEQ); wait_ms(300);
    tapkey(white_key[0]); wait_ms(150); tapkey(white_key[4]); wait_ms(150); tapkey(white_key[8]); wait_ms(150);
    int n0 = seq_count(&Q, dt);
    EXPECT(n0 >= 3, "grid: %d steps set", n0);
    int tot0 = 0;
    for (int t = 0; t < NTRK; t++) {               /* each synth track's NOTES, then PLAY */
        if (is_drum(t)) continue;
        while (trk != t) { turn(ENC_ALGORITHM, t > trk ? 1 : -1); wait_ms(100); }
        tap(B_SEQ); wait_ms(300);
        for (int i = 0; i < 4; i++) { tapkey(white_key[i]); wait_ms(150); }
        EXPECT(seq_count(&Q, t) >= 4, "track %d NOTES: %d notes (page %d)", t, seq_count(&Q, t), sticky);
        tot0 += seq_count(&Q, t);
    }
    tap(B_PLAY); wait_ms(1500);
    EXPECT(Q.playing, "PLAY: not playing");
    { int tot = 0; for (int t = 0; t < NTRK; t++) if (!is_drum(t)) tot += seq_count(&Q, t); EXPECT(tot == tot0, "PLAY: the synth notes went (%d of %d)", tot, tot0); }
    EXPECT(seq_count(&Q, dt) == n0, "PLAY: the steps went (%d of %d)", seq_count(&Q, dt), n0);
    tap(B_PLAY); wait_ms(300);
    EXPECT(seq_count(&Q, dt) == n0, "STOP: the steps went (%d of %d)", seq_count(&Q, dt), n0);
}
static void sc_drums285(void)
{
    boot_wait();
    new_project(0); wait_ms(200);
    int dt = -1; for (int t = 0; t < NTRK; t++) if (is_drum(t)) dt = t;
    while (trk != dt) { turn(ENC_ALGORITHM, dt > trk ? 1 : -1); wait_ms(100); }
    seq_clear(&Q, dt); wait_ms(100);
    tap(B_SEQ); wait_ms(300);
    EXPECT(sticky == PG_GRID && V.page == UI_DRUMS, "SEQ on the drums: not the DRUMS grid (page %d, view %d)", sticky, V.page);
    /* the grid: a black key picks SNARE (G#3: SNARE / SNARE 2), white key 5 sets step 5, silently; again clears it */
    tapkey(3); wait_ms(150);
    EXPECT((last_note & 15) == 2, "G#3 on the grid: not SNARE (%d)", last_note & 15);
    double pk0 = tw_peak; tw_peak = 0;
    tapkey(white_key[4]); wait_ms(200);
    EXPECT(seq_step_has(&Q, dt, 4, 2) && seq_count(&Q, dt) == 1, "grid key 5: step 5 not set with the snare (%d events)", seq_count(&Q, dt));
    EXPECT(tw_peak < 0.02, "grid key 5: it sounded (peak %.3f)", tw_peak); (void)pk0;
    EXPECT(dg_cur == 4, "grid: the step picked %d (4)", dg_cur);
    tapkey(white_key[4]); wait_ms(200);
    EXPECT(!seq_step_has(&Q, dt, 4, 2), "grid key 5 again: not cleared");
    /* KNOB 2 the step, KNOB 3 the hit, KNOB 4 the level */
    turn(ENC_KNOB2, 3); wait_ms(100);
    EXPECT(dg_cur == 7, "KNOB 2: step %d (7)", dg_cur);
    turn(ENC_KNOB3, 1); wait_ms(100);
    EXPECT(seq_step_has(&Q, dt, 7, 2), "KNOB 3 (LEVEL) right: no hit on step 8");
    { int v = 0; seq_hit_get(&Q, dt, 7, 2, &v, 0); EXPECT(v < 50, "LEVEL from OFF: not GHOST (%d)", v); }
    turn(ENC_KNOB3, 6); wait_ms(100);
    { int v = 0; seq_hit_get(&Q, dt, 7, 2, &v, 0); EXPECT(v > 115, "LEVEL right 6 more: not HARD (%d)", v); }
    turn(ENC_KNOB3, -7); wait_ms(100);
    EXPECT(!seq_step_has(&Q, dt, 7, 2), "LEVEL to OFF: the hit stays");
    turn(ENC_KNOB3, 1); wait_ms(100);
    turn(ENC_KNOB4, 3); wait_ms(100);
    { int c = 0; seq_step_info(&Q, dt, 7, &c, 0); EXPECT(c == SEQ_CHANCE + 5, "PROB right 3: not 50 %% (%d)", c); }
    shot("drums-grid-285");
    /* the sheet: OCT+ held, RATCHET x2, OCT- closes */
    press(B_OCTU); wait_ms(600); release(B_OCTU); wait_ms(100);
    EXPECT(dg_sheet, "OCT+ held on the grid: no sheet");
    turn(ENC_KNOB2, 1); wait_ms(100);
    { int r = 0; seq_hit_get(&Q, dt, 7, 2, 0, &r); EXPECT(r == 2, "sheet RATCHET +1: x%d", r); }
    shot("drums-sheet-285");
    tap(B_OCTD); wait_ms(100);
    EXPECT(!dg_sheet, "OCT- did not close the sheet");
    /* a drum step held: a kick and a hat on step 1; KNOB 1 picks the hat, LEVEL lowers the hat alone */
    seq_step_toggle(&Q, dt, 0, 0, 100); seq_step_toggle(&Q, dt, 0, 4, 100); wait_ms(50);
    shown_note(0);
    press(B_SEQ); wait_ms(200); keydown(white_key[0]); wait_ms(200);
    turn(ENC_KNOB1, 1); wait_ms(150);
    EXPECT((last_note & 15) == 2 || (last_note & 15) == 4, "a step held, KNOB 1: sound %d", last_note & 15);
    while ((last_note & 15) != 4) { turn(ENC_KNOB1, 1); wait_ms(100); }
    turn(ENC_KNOB2, -4); wait_ms(150);   /* 7 notches: NORM -> GHOST */
    keyup(white_key[0]); wait_ms(100); release(B_SEQ); wait_ms(200);
    { int vk = 0, vh = 0; seq_hit_get(&Q, dt, 0, 0, &vk, 0); seq_hit_get(&Q, dt, 0, 4, &vh, 0);
      EXPECT(vk == 100 && vh < 50 && seq_step_has(&Q, dt, 0, 0) && seq_step_has(&Q, dt, 0, 4), "a step held, the hat's LEVEL: kick %d hat %d (100, ghost)", vk, vh); }
    /* the live mutes: EDIT + a black key, then white key 3 (the snare): muted, not erased */
    int n0 = seq_count(&Q, dt);
    press(B_EDIT); wait_ms(200); tapkey(1); wait_ms(100);
    EXPECT(dm_mode, "EDIT + a black key: not MUTE");
    tapkey(white_key[2]); wait_ms(100); shot("drums-mute-285"); release(B_EDIT); wait_ms(200);
    EXPECT(((dm_live >> 2) & 1) && seq_count(&Q, dt) == n0, "EDIT + key 3 in MUTE: snare muted %d, events %d (%d)", (dm_live >> 2) & 1, seq_count(&Q, dt), n0);
    press(B_EDIT); wait_ms(200); tapkey(white_key[2]); wait_ms(100); tapkey(1); wait_ms(100); release(B_EDIT); wait_ms(200);
    EXPECT(!((dm_live >> 2) & 1) && !dm_mode, "MUTE: the snare back %d, back to erasing %d", (dm_live >> 2) & 1, !dm_mode);
    /* the hits light their keys: the kick on step 1, playing, on the TRACKS page */
    tap(B_HOME); wait_ms(200);
    tap(B_PLAY); int lit = 0; for (int i = 0; i < 300; i++) { wait_ms(10); lit += tw_led[14 + white_key[0]]; } tap(B_PLAY); wait_ms(200);
    EXPECT(lit > 0, "the kick's key never lit while it played");
    /* HOME held 0.7 s: the menu; let go, it stays; HOME closes it */
    press(B_HOME); wait_ms(900);
    EXPECT(menu_on && V.page != UI_TRACKS && home_sec >= 1, "HOME held: not the menu (section %d)", home_sec);
    release(B_HOME); wait_ms(300);
    EXPECT(menu_on, "HOME held 0.9 s and let go: the menu closed");
    turn(ENC_SELECT, 1); wait_ms(100);
    EXPECT(home_sec == 2, "the menu open: SELECT, section %d (2)", home_sec);
    tap(B_HOME); wait_ms(200);
    EXPECT(!menu_on, "HOME: the menu not closed");
    /* FX held + HOME tapped: FX locked, and the FX page never gives way to the menu's (it flashed) */
    tap(B_HOME); wait_ms(200);
    { int other = 0; press(B_FX); wait_ms(500); press(B_HOME); for (int i = 0; i < 20; i++) { wait_ms(10); other += V.page != UI_LAYER && V.page != UI_KEYS; } release(B_HOME); for (int i = 0; i < 20; i++) { wait_ms(10); other += V.page != UI_LAYER && V.page != UI_KEYS; } release(B_FX); wait_ms(300);
      EXPECT((locked & (1u << BTN_FX)) && !other && !menu_on, "FX + HOME: locked %d, another page %d frames, menu %d", (locked >> BTN_FX) & 1, other, menu_on);
      tap(B_HOME); wait_ms(300); EXPECT(!locked && !menu_on && sticky != PG_TRACKS + 99, "HOME: FX not let go (%d)", locked); }
    /* SAVE = CLIPS: SAVE + a key held saves nothing; SAVE tapped, tapped
     * again: the page stays; SAVE > PROJECT > SAVE writes the change, a big SAVED, SAVE lit */
    {
        seq_step_toggle(&Q, dt, 9, 2, 100); wait_ms(100);          /* (a change, so that a save writes) */
        int cur = Q.t[trk].cur; uint32_t at0, n0 = 0, c0 = 0; store_proj_find(&at0, &n0, &c0);
        press(B_SAVE); wait_ms(500); keydown(white_key[cur]); wait_ms(1700); keyup(white_key[cur]); wait_ms(100); release(B_SAVE); wait_ms(300);
        { uint32_t a, n, c = 0; store_proj_find(&a, &n, &c); EXPECT(c == c0 && !V.saved, "SAVE + a key held 1.7 s: saved (%d)", V.saved); }
        tap(B_HOME); wait_ms(200); tap(B_SAVE); wait_ms(300);
        EXPECT(sticky == PG_CLIPS, "SAVE tapped: not LAUNCH (%d)", sticky);
        tap(B_SAVE); wait_ms(300);
        EXPECT(sticky == PG_CLIPS, "SAVE tapped again: LAUNCH lost (%d)", sticky);
        proj_save_keys();
        int big = 0, save_lit = 0;
        for (int i = 0; i < 400 && !big; i++) { wait_ms(10); big = V.saved == 1; }
        if (big) { wait_ms(150); shot("save-saved"); save_lit = tw_led[B_SAVE]; }
        uint32_t at1, n1 = 0, c1 = 0; store_proj_find(&at1, &n1, &c1);
        EXPECT(big && save_lit && c1 != c0 && seq_step_has(&Q, dt, 9, 2), "SAVE > PROJECT > SAVE: SAVED shown %d, SAVE lit %d, written %d", big, save_lit, c1 != c0);
        wait_ms(2500); EXPECT(!V.saved, "the SAVED banner stayed");
        tap(B_HOME); wait_ms(200);
    }
    /* on TRACKS a knob never turns the track's swing (SEQ + KNOB 3, SEQ > PATTERN) */
    {
        tap(B_HOME); wait_ms(200);
        int s0 = Q.t[trk].swing; float p0 = S.trk[trk].pan.tgt;
        turn(ENC_KNOB2, 5); wait_ms(200);
        EXPECT(sticky == PG_TRACKS && Q.t[trk].swing == s0 && S.trk[trk].pan.tgt > p0 && V.knob[1].label && !strcmp(V.knob[1].label, "PAN"), "TRACKS KNOB 2: track swing %d -> %d, pan %.2f -> %.2f", s0, Q.t[trk].swing, p0, S.trk[trk].pan.tgt);
        shot("tracks-pan");
        turn(ENC_KNOB2, -5); wait_ms(100);
        open_pg(B_SEQ, PG_PAT);   /* SEQ > PATTERN: KNOB 3 SWG */
        EXPECT(sticky == PG_PAT || is_drum(trk), "SEQ twice: not PATTERN (%d)", sticky);
        if (sticky == PG_PAT) { turn(ENC_KNOB3, 5); wait_ms(150); EXPECT(Q.t[trk].swing > s0, "PATTERN KNOB 3: the track's swing %d -> %d", s0, Q.t[trk].swing); shot("pattern-swg"); turn(ENC_KNOB3, -5); }
        tap(B_HOME); wait_ms(150);
    }
    /* the USB cable pulled while it runs: the battery's level at once */
    {
        extern int tw_usb_on;
        wait_ms(300); int on_usb = V.batt_usb != 0;
        tw_usb_on = 0; wait_ms(1500);
        EXPECT(on_usb && V.batt_usb == 0 && V.batt <= 100, "USB pulled: still on USB %d (was %d), level %d", V.batt_usb, on_usb, V.batt);
        shot("usb-pulled");
        tw_usb_on = 1; wait_ms(500);
        EXPECT(V.batt_usb != 0, "USB back: not shown");
    }
}

/* each track, REC while it plays, then REC READY at a stop (the
 * first note starts it), keys played up to 20 ticks off their step: QUANT ON, every hit heard on its step;
 * QUANT OFF, as played */
static void (*qr_prev)(seq_t *, int, int, int);
static int qr_trk = -1, qr_n, qr_off, qr_G = SEQ_TPS;
static void qr_on(seq_t *s, int t, int n, int v)
{
    if (t == qr_trk && s->playing) { int o = (int)(s->tick % (uint32_t)qr_G); if (o > qr_G / 2) o -= qr_G; if (o < 0) o = -o; if (o > qr_off) qr_off = o; qr_n++; }
    qr_prev(s, t, n, v);
}
static void qr_hits(uint32_t from)
{
    static const int ST[] = { 0, 3, 4, 6, 8, 11, 12, 14 }, J[] = { -20, 15, 18, -12, 9, -17, 20, -6 };
    for (int i = 0; i < 8; i++) {
        int32_t x = (int32_t)from + ST[i] * SEQ_TPS + J[i]; uint32_t at = x < 0 ? 0u : (uint32_t)x;
        while (Q.tick < at) wait_ms(0.5);
        tw_keys |= 1u << (i & 1 ? 2 : 0); wait_ms(40); tw_keys &= ~((1u << 2) | 1u);
    }
}
static void sc_quantrec(void)
{
    boot_wait();
    for (int how = 1; how >= 0; how--) for (int t = 0; t < NTRK; t++) for (int q = 1; q >= 0; q--) {
        new_project(0); trk = t; wait_ms(300);
        seq_add(&Q, (t + 1) % NTRK, 15 * SEQ_TPS, SEQ_TPS / 2, 60, 1);   /* (another track's note: no free take) */
        qr_prev = Q.note_on; Q.note_on = qr_on;
        Q.t[t].quant = (uint8_t)(q * 100);
        if (how == 0) { tap(B_PLAY); wait_ms(100); tap(B_REC); qr_hits(SEQ_BAR); }
        else { tap(B_REC); wait_ms(100); EXPECT(recording_armed || Q.recording, "track %d: REC not armed", t + 1); qr_hits(0); }
        uint32_t end = (Q.tick / SEQ_BAR + 1) * SEQ_BAR; while (Q.tick < end) wait_ms(1);
        tap(B_REC);
        int n = seq_count(&Q, t);
        qr_trk = t; qr_n = 0; qr_off = 0; end += 2 * SEQ_BAR; while (Q.tick < end) wait_ms(1); qr_trk = -1;
        printf("[%8.3f]    %s, track %d QUANT %s: %d events, %d heard, farthest %d ticks off the step\n", tw_s(),
               how ? "REC READY" : "REC playing", t + 1, q ? "ON" : "OFF", n, qr_n, qr_off);
        EXPECT(n >= 7 && qr_n >= 14, "track %d: %d events, %d heard", t + 1, n, qr_n);
        if (q) EXPECT(qr_off <= 3, "%s, track %d QUANT ON: a hit %d ticks off its step", how ? "REC READY" : "REC", t + 1, qr_off);
        else EXPECT(qr_off >= 8, "track %d QUANT OFF: no hit off its step (%d)", t + 1, qr_off);
        Q.note_on = qr_prev; tap(B_PLAY); wait_ms(200);
    }
    /* REC READY, KNOB 4: OFF 1/16 1/8 1/4 16T 8T */
    for (int t = 0; t < NTRK; t += 3) for (int gi = 1; gi < SEQ_NQGRID; gi++) {
        new_project(0); trk = t; wait_ms(300);
        seq_add(&Q, (t + 1) % NTRK, 15 * SEQ_TPS, SEQ_TPS / 2, 60, 1);
        tap(B_REC); wait_ms(150);
        uint32_t m = msg_mark(); turn(ENC_KNOB4, -1); wait_ms(100);
        EXPECT(!Q.t[t].quant && said_since(m, "QUANT OFF"), "track %d REC KNOB 4 down: QUANT %d", t + 1, Q.t[t].quant);
        turn(ENC_KNOB4, 1 + gi); wait_ms(100);
        EXPECT(Q.t[t].quant == 100 && Q.t[t].qgrid == gi && V.page == UI_REC && !strcmp(V.knob[3].value, seq_qgrid_name[gi]), "track %d REC KNOB 4: QUANT %d grid %d (%d), shown %s", t + 1, Q.t[t].quant, Q.t[t].qgrid, gi, V.knob[3].value);
        qr_prev = Q.note_on; Q.note_on = qr_on;
        qr_hits(0);
        uint32_t end = (Q.tick / SEQ_BAR + 1) * SEQ_BAR; while (Q.tick < end) wait_ms(1);
        tap(B_REC);
        qr_G = seq_qgrid_ticks[gi]; qr_trk = t; qr_n = 0; qr_off = 0; end += 2 * SEQ_BAR; while (Q.tick < end) wait_ms(1); qr_trk = -1; qr_G = SEQ_TPS;
        printf("[%8.3f]    track %d QUANT %s: %d heard, farthest %d ticks off the grid\n", tw_s(), t + 1, seq_qgrid_name[gi], qr_n, qr_off);
        EXPECT(qr_n >= 8 && qr_off <= 3, "track %d QUANT %s: %d heard, a hit %d ticks off the grid", t + 1, seq_qgrid_name[gi], qr_n, qr_off);
        Q.note_on = qr_prev; tap(B_PLAY); wait_ms(200);
        if (gi == SEQ_NQGRID - 1) check_project_roundtrip("QUANT 8T");
    }
}
/* the groovebox's finish: a knob's moves recorded as locks; the MiniLab's faders taken over softly; the
 * changes not yet saved shown; GLUE COLOUR DUCK from the editor */
static void sc_groove(void)
{
    boot_wait();
    new_project(0); trk = 1; sticky = 0; page = 0; wait_ms(300);
    tap(B_EDIT); wait_ms(100);
    tap(B_PLAY); wait_ms(100); tap(B_REC); wait_ms(200);
    EXPECT(Q.recording && Q.rec_trk == 1, "REC playing on HALO (%d %d)", Q.recording, Q.rec_trk);
    uint32_t m = msg_mark();
    for (int i = 0; i < 8; i++) { turn(ENC_KNOB1, 3); wait_ms(120); }
    int nl = Q.t[1].pat[Q.t[1].cur].nlock;
    printf("[%8.3f]    motion: %d locks on HALO\n", tw_s(), nl);
    EXPECT(nl >= 4 && said_since(m, "MOTION REC"), "motion rec: %d locks", nl);
    tap(B_REC); tap(B_PLAY); wait_ms(200);
    nl = Q.t[1].pat[Q.t[1].cur].nlock; turn(ENC_KNOB1, 3);
    EXPECT(Q.t[1].pat[Q.t[1].cur].nlock == nl, "a knob turned without REC wrote a lock");
    /* HOME's LEVEL recorded too */
    tap(B_HOME); wait_ms(100); tap(B_PLAY); wait_ms(100); tap(B_REC); wait_ms(200);
    turn(ENC_KNOB1, -5); wait_ms(200);
    { const seq_pat *pp = &Q.t[1].pat[Q.t[1].cur]; int lv = 0; for (int i = 0; i < pp->nlock; i++) if ((pp->lk[i].param & ~SEQ_LK_MOVE) == SEQ_LK_LEVEL) lv++;
      EXPECT(lv >= 1, "HOME LEVEL turned while recording: no LEVEL lock"); }
    tap(B_REC); tap(B_PLAY); wait_ms(200);
    /* the faders: the first message tells the place, then the level goes with the hand over the way left, no jump */
    sm_set(&S.trk[0].level, 0.5f);
    mix_cc(20, 120, MIDI_FROM_USB); EXPECT(gb_absf(S.trk[0].level.tgt - 0.5f) < 0.01f, "fader 1 far up: the level jumped (%.2f)", S.trk[0].level.tgt);
    mix_cc(20, 60, MIDI_FROM_USB); EXPECT(gb_absf(S.trk[0].level.tgt - 0.25f) < 0.01f, "fader 1 half way down: the level %.2f, not half", S.trk[0].level.tgt);
    mix_cc(20, 0, MIDI_FROM_USB); EXPECT(S.trk[0].level.tgt == 0.0f, "fader 1 down: the level %.2f", S.trk[0].level.tgt);
    mix_cc(20, 50, MIDI_FROM_USB); EXPECT(gb_absf(S.trk[0].level.tgt - 50.0f / 127.0f) < 0.01f, "fader 1 and the level met: does not follow (%.2f)", S.trk[0].level.tgt);
    sm_set(&S.trk[1].filt, 0.0f); mix_cc(29, 127, MIDI_FROM_USB); EXPECT(S.trk[1].filt.tgt == 0.0f, "HI CUT fader at the top, the filter off: moved");
    mix_cc(29, 64, MIDI_FROM_USB); EXPECT(S.trk[1].filt.tgt < -0.3f, "HI CUT fader down: not taken (%.2f)", S.trk[1].filt.tgt);
    sm_set(&S.trk[1].lcut, 0.0f); mix_was[5] = 0; mix_cc(25, 0, MIDI_FROM_USB); mix_cc(25, 90, MIDI_FROM_USB); EXPECT(S.trk[1].lcut.tgt > 0.6f && S.trk[1].filt.tgt < -0.3f, "LO CUT fader up: not taken, or the HI CUT lost (%.2f)", S.trk[1].lcut.tgt);
    /* not yet saved: SAVE flashes once a second; written: no more */
    save_project(1); while (saving) wait_ms(10); wait_ms(1200);
    EXPECT(!unsaved, "just saved, still shown unsaved");
    /* (at rest already, the autosave may write the note within that second: shown unsaved first, then kept) */
    seq_add(&Q, 0, 3 * SEQ_TPS, SEQ_TPS, 64, 100);
    { int shown = 0; for (int i = 0; i < 120; i++) { wait_ms(10); if (unsaved) shown = 1; }
      EXPECT(shown, "a note added: never shown unsaved");
      for (int i = 0; i < 400 && (unsaved || saving); i++) wait_ms(10);
      EXPECT(!unsaved && !saving && state_sig() == sig_saved, "a note added at rest: not saved by itself"); }
    save_project(1); while (saving) wait_ms(10); wait_ms(1200);
    EXPECT(!unsaved, "saved again, still shown unsaved");
    /* the editor: GLUE COLOUR DUCK */
    { uint8_t rep[400]; uint8_t raw[4] = { 22, 0, 40, 0 }; uint32_t rn; float g = S.glue;
      int r = tw_ed(ED_LIVE, raw, 4, rep, &rn, 2000); raw[1] = 3; raw[2] = 70; tw_ed(ED_LIVE, raw, 4, rep, &rn, 2000); raw[1] = 8; raw[2] = 2; tw_ed(ED_LIVE, raw, 4, rep, &rn, 2000);
      const uint8_t *x = rep + 1 + 45 + 22 * NTRK + 17;
      EXPECT(r == ED_LIVE && rn == 1 + 45 + 22 * NTRK + 17 + 9 && x[0] == 40 && x[3] == 70 && x[8] == 2 && S.duck_len == 2 && gb_absf(S.lowsh + 0.3f) < 0.01f,
             "LIVE 22: GLUE %d LOW %d LEN %d (%u bytes)", x[0], x[3], x[8], rn);
      S.glue = g; }
}
static void sc_freetake(void)
{
    boot_wait();
    static const double REC[] = { -60, 0, 50, 100, 150, 200 };
    static const double STEP[] = { 163.0435, 156.25, 170.0 };   /* 92 BPM (the tempo set), 96, 88.2 */
    for (int s = 0; s < 3; s++) for (int bars = 1; bars <= 2; bars++) for (int i = 0; i < 6; i++) {
        int bad, n; ft_play(STEP[s], REC[i], bars, &bad, &n, 0);
        EXPECT(bad == 0, "free take (a step %.1f ms, %d bar(s), REC %+.0f ms): %d hits off their step", STEP[s], bars, REC[i], bad);
    }
    for (int i = 0; i < 6; i++) {
        int bad, n; ft_play(STEP[0], REC[i], 1, &bad, &n, 1);
        EXPECT(bad == 0, "free take, a kick and a snare (REC %+.0f ms): %d hits off their step", REC[i], bad);
        ft_play(STEP[0], REC[i] > 50 ? REC[i] : 100, 1, &bad, &n, 2);
        EXPECT(bad == 0 && n == 10, "free take, the 1 played again (REC %+.0f ms): %d off, %d events (10)", REC[i], bad, n);
    }
    /* NOTES draws a note where it plays: a note a third of a step late, QUANT ON: on its step */
    {
        new_project(0); trk = 0; wait_ms(200);
        seq_add(&Q, 0, 4 * SEQ_TPS + SEQ_TPS / 3, SEQ_TPS, 60, 100);
        Q.t[0].quant = 100; tap(B_SEQ); wait_ms(300);          /* (SEQ tapped, NOTES) */
        EXPECT(sticky == PG_NOTES && V.page == UI_NOTES && V.nr_n == 1 && V.nr[0].x == 16, "NOTES, QUANT ON: page %d, %d notes, x %d (16: step 5)", sticky, V.nr_n, V.nr[0].x);
        Q.t[0].quant = 0; wait_ms(300);
        EXPECT(V.nr_n == 1 && V.nr[0].x == 17, "NOTES, QUANT OFF: x %d (17: as played)", V.nr[0].x);
        tap(B_SEQ); wait_ms(200);
    }
}
/* NOTES 2 (SEQ tapped twice) on DUST, HALO and ACID: a step's DECAY, RATCH, PROB, straight on the knobs, on that step alone; a
 * note moved, copied, erased from the sheet takes its DECAY along; heard: the step's note dies away sooner, long after the step too */
static int tail_kit, tail_early;                                     /* (DUST: 1 a KIT, 2 a SLICE) */
static double tail_of(int t, int dec)                    /* the level from a half to a whole second into a 12 steps' note, its DECAY dec (-1: none) */
{
    new_project(0); trk = t; wait_ms(200);
    if (t == 0) snd_load(0, tail_kit ? preset_named(tail_kit == 1 ? "KIT 16" : "LOOP 16") : 0);
    seq_add(&Q, t, 0, 12 * SEQ_TPS, 48, 110); ne_step = ne_sub = 0;
    if (t == 2) for (int i = 0; i < 3; i++) { static const float A[3] = { 0.05f, 0.3f, 0.9f }; base[2][SP_E0 + i] = S.trk[2].patch.p[SP_E0 + i] = A[i]; }   /* (its DEC closes the filter: CUT low, ENV up) */
    if (dec >= 0) dec_put(0, dec);
    sm_set(&S.trk[t].send_rev, 0); sm_set(&S.trk[t].send_dly, 0); sm_set(&S.trk[t].send_cho, 0);
    seq_play(&Q, 1); double q = rms_over(200); wait_ms(300); double p = rms_over(500); if (getenv("TAIL")) printf("  %d: %.5f then %.5f\n", dec, q, p); seq_play(&Q, 0); wait_ms(300); return tail_early ? q : p;
}
static void sc_noteprob(void)
{
    boot_wait();
    for (int t = 0; t < 3; t++) {
        int c = -1, d = -1; uint8_t k[2];
        new_project(0); trk = t; wait_ms(200); ne_step = ne_sub = 0; ne_row = 1; k[0] = DEC_K[0][S.trk[t].patch.engine]; k[1] = DEC_K[1][S.trk[t].patch.engine];
        seq_add(&Q, t, 0, SEQ_TPS, 48, 100); seq_add(&Q, t, 4 * SEQ_TPS, 2 * SEQ_TPS, 50, 100); seq_add(&Q, t, 8 * SEQ_TPS, SEQ_TPS, 53, 100); seq_add(&Q, t, 12 * SEQ_TPS, 3 * SEQ_TPS, 55, 100);
        open_pg(B_SEQ, PG_NOTES); wait_ms(300);
        if (t == 2) shot("notes-1");
        turn(ENC_SELECT, 1); wait_ms(300);
        EXPECT(sticky == PG_NOTES2 && V.page == UI_NOTES && !strcmp(V.knob[1].label, "DECAY") && !strcmp(V.knob[2].label, "RATCH") && !strcmp(V.knob[3].label, "PROB") && !strcmp(V.knob[3].value, "100%") && !strcmp(V.knob[1].value, "--"),
               "track %d, SEQ, SELECT: page %d, %s %s %s", t + 1, sticky, V.knob[1].label, V.knob[2].label, V.knob[3].label);
        turn(ENC_KNOB4, 3); wait_ms(150);
        seq_step_info(&Q, t, 0, &c, 0); seq_step_info(&Q, t, 4, &d, 0);
        EXPECT(c == SEQ_CHANCE + 5 && d == SEQ_ALWAYS && !strcmp(V.knob[3].value, "50 %"), "track %d: PROB right 3: %d, step 5 %d, shown %s (50 %%, step 5 alone)", t + 1, c, d, V.knob[3].value);
        turn(ENC_KNOB4, 20); wait_ms(100); seq_step_info(&Q, t, 0, &c, 0); EXPECT(c == SEQ_NOFILL, "track %d: PROB to its end: %d (NO FILL)", t + 1, c);
        turn(ENC_KNOB4, -6); wait_ms(100); seq_step_info(&Q, t, 0, &c, 0); EXPECT(c == SEQ_CHANCE + 5, "track %d: PROB back 6: %d (50 %%)", t + 1, c);
        turn(ENC_KNOB3, 2); wait_ms(100); { int r = 0; seq_step_info(&Q, t, 0, 0, &r); EXPECT(r == 3, "track %d: RATCH right 2: x%d", t + 1, r); }
        turn(ENC_KNOB3, -3); wait_ms(100); EXPECT(seq_step_flags(&Q, t, 0) & SEQ_SLIDE, "track %d: RATCH below x1: no slide", t + 1);
        turn(ENC_KNOB2, -4); wait_ms(100);
        { int x = seq_lock_get(&Q, t, 0, k[0]); EXPECT(x >= 2 && seq_lock_get(&Q, t, 4, k[0]) < 0 && strcmp(V.knob[1].value, "--"), "track %d: DECAY: lock %d, shown %s", t + 1, x, V.knob[1].value);
          seq_step_cond(&Q, t, 4, SEQ_CHANCE + 9); seq_step_cond(&Q, t, 8, SEQ_CHANCE + 3); seq_step_cond(&Q, t, 12, SEQ_FILL); wait_ms(200);
          char nm[24]; snprintf(nm, sizeof nm, "noteprob-%d", t + 1); wait_ms(1700); shot(nm);
          /* the sheet: MOVE, COPY, DELETE, the DECAY along */
          press(B_OCTU); wait_ms(600); release(B_OCTU); wait_ms(100); EXPECT(ne_sheet && !strcmp(V.knob[0].value, "MOVE"), "track %d: OCT+ held on NOTES 2: no sheet", t + 1);
          turn(ENC_KNOB2, 1); wait_ms(100); EXPECT(ne_step == 1 && seq_step_has(&Q, t, 1, 48) && seq_lock_get(&Q, t, 1, k[0]) == x && seq_lock_get(&Q, t, 0, k[0]) < 0 && seq_lock_get(&Q, t, 0, k[1]) < 0, "track %d: MOVE: on step %d, its DECAY %d (%d)", t + 1, ne_step + 1, seq_lock_get(&Q, t, 1, k[0]), x);
          turn(ENC_KNOB1, 1); wait_ms(100); tap(B_OCTU); wait_ms(100); EXPECT(seq_count(&Q, t) == 5 && ne_row == 1 && seq_lock_get(&Q, t, 1, k[0]) == x && seq_lock_get(&Q, t, ne_step, k[0]) == x, "track %d: COPY: %d notes, line %d, DECAY %d", t + 1, seq_count(&Q, t), ne_row, seq_lock_get(&Q, t, ne_step, k[0]));
          int at = ne_step; turn(ENC_KNOB1, 2); wait_ms(100); tap(B_OCTU); wait_ms(100); EXPECT(seq_count(&Q, t) == 4 && !ne_sheet && seq_lock_get(&Q, t, at, k[0]) < 0, "track %d: DELETE: %d notes", t + 1, seq_count(&Q, t)); }
        ne_step = 1; ne_sub = 0; wait_ms(100); turn(ENC_KNOB2, 4); wait_ms(100); EXPECT(seq_lock_get(&Q, t, 1, k[0]) < 0 && seq_lock_get(&Q, t, 1, k[1]) < 0 && !strcmp(V.knob[1].value, "--"), "track %d: DECAY turned back: still %s", t + 1, V.knob[1].value);
    }
    for (int t = 0; t < 3; t++) { double own = tail_of(t, -1), sh = tail_of(t, 70), ln = tail_of(t, 230); printf("track %d, %d, from 0.5 s to 1 s: own %.4f, DECAY short %.4f, long %.4f\n", t + 1, preset_of[t], own, sh, ln); EXPECT(sh < own * 0.8 && sh < ln * 0.45, "track %d: DECAY not heard", t + 1); }
    for (tail_kit = 1; tail_kit < 3; tail_kit++) { tail_early = 1; double own = tail_of(0, -1), sh = tail_of(0, 12); printf("DUST %s: own %.4f, DECAY short %.4f\n", tail_kit == 1 ? "KIT" : "SLICE", own, sh); EXPECT(own > 0 && sh < own * 0.7, "DUST's %s: DECAY not heard", tail_kit == 1 ? "KIT" : "SLICE"); }
    tail_kit = tail_early = 0;
}
/* patterns switched on the bar, eight times (where other grooveboxes leave a hole of some 35 ms),
 * each with its own sound (a DX7 pad, then a piano): no half late, the new pattern's first hit heard at once, its sound on */
static void sc_patswitch(void)
{
    boot_wait();
    new_project(0); wait_ms(200);
    int pt = 1, dt = 3; trk = pt;
    snd_load(pt, dx7_id(96)); ps_take(&PS, pt, 1, &S.trk[pt].patch, base[pt], preset_of[pt]);
    snd_load(pt, dx7_id(0));
    seq_add(&Q, pt, 0, 4 * SEQ_TPS, 60, 110); seq_add(&Q, dt, 0, SEQ_TPS, 0, 120);
    seq_copy(&Q, pt, 0, 1); seq_copy(&Q, dt, 0, 1); commit_trk(pt); commit_trk(dt);
    tap(B_PLAY); wait_ms(600);
    uint32_t u0 = tw_underruns; int heard = 0, sound = 0;
    for (int i = 0; i < 8; i++) {
        int w = (i + 1) & 1;
        seq_queue(&Q, -1, w);
        for (int k = 0; k < 1000 && Q.t[pt].cur != w; k++) wait_ms(5);   /* (a bar at 92 BPM: 2.6 s) */
        double pk = peak_over(60);
        heard += pk > 0.01; sound += preset_of[pt] == LP_BASE + (w ? 96 : 0);
        if (i < 2) printf("[%8.3f]    pattern %d on the bar: peak %.4f in its first 60 ms, sound %d\n", tw_s(), w + 1, pk, preset_of[pt]);
    }
    EXPECT(heard == 8, "the new pattern's first hit heard %d times of 8", heard);
    EXPECT(sound == 8, "the new pattern's own sound on %d times of 8", sound);
    EXPECT(tw_underruns == u0, "%u halves late while switching patterns", tw_underruns - u0);
    tap(B_PLAY); wait_ms(200);
}
/* GLO > DUCK: each synth track's depth, LEN; kept with the
 * project; heard: a PAD at depth 0 is not pumped by the kick, at 100 it is */
static double duck_dip(int depth)
{
    S.duck_trk[1] = (uint8_t)depth; S.duck = 1.0f;
    keydown(white_key[7]); wait_ms(1500);                /* (the pad settled) */
    S.duck_pos = 1e9f; double hi = peak_over(60);
    S.duck_pos = 0.0f; double lo = peak_over(60);        /* (the kick's dip, as a kick would start it) */
    keyup(white_key[7]); wait_ms(1500);
    return hi > 0 ? lo / hi : 1.0;
}
static void sc_duck(void)
{
    boot_wait();
    new_project(0); wait_ms(200);
    trk = 1; tap(B_HOME); wait_ms(200);
    open_pg(B_GLO, PG_DUCK);   /* (the controls map: GLO > DUCK, from the MENU) */
    EXPECT(sticky == PG_DUCK && V.knob[3].label && !strcmp(V.knob[3].label, "LEN"), "GLO: no DUCK page (%d)", sticky);
    shot("duck");
    turn(ENC_KNOB1 + 1, -60); turn(ENC_KNOB1 + 3, 1); wait_ms(200);
    EXPECT(S.duck_trk[1] < 100 && S.duck_trk[0] == 100 && S.duck_len == 2, "DUCK: PAD %d, SAMPLE %d, LEN %d", S.duck_trk[1], S.duck_trk[0], S.duck_len);
    tap(B_HOME); wait_ms(200);
    S.duck_trk[1] = 0; S.duck = 0.6f;
    check_project_roundtrip("DUCK");
    EXPECT(S.duck_trk[1] == 0 && S.duck_trk[0] == 100 && S.duck_len == 2, "DUCK not kept: PAD %d SAMPLE %d LEN %d", S.duck_trk[1], S.duck_trk[0], S.duck_len);
    tap(B_HOME); wait_ms(200); tap(B_EDIT); wait_ms(200);   /* (HOME's keys mute; notes played on EDIT) */
    double r0 = duck_dip(0), r1 = duck_dip(100);
    printf("[%8.3f]    DUCK on the PAD: depth 0 keeps %.2f of its level after the kick, depth 100 %.2f\n", tw_s(), r0, r1);
    EXPECT(r0 > 0.85 && r1 < 0.8 && r1 < r0 * 0.7, "DUCK's depth not heard: %.2f at 0, %.2f at 100", r0, r1);   /* (the pad moves by itself: compared) */
}
/* ACID's filter: DIODE (the default), PURE, ANALOG, then the other synths' on an EDIT page of the ACID track, kept */
static int knob_named(const char *n) { for (int i = 0; i < 4; i++) if (V.knob[i].label && !strcmp(V.knob[i].label, n)) return i; return -1; }
static void sc_acidflt(void)
{
    boot_wait();
    new_project(0); wait_ms(200);
    trk = 2; tap(B_HOME); wait_ms(200);
    int kn = -1;
    tap(B_EDIT); wait_ms(200); kn = knob_named("FILTER");
    if (kn < 0) { open_pg(B_EDIT, PG_FILTER); wait_ms(200); open_pg(B_EDIT, PG_AFLT); wait_ms(200); kn = knob_named("FILTER"); }
    EXPECT(kn >= 0, "ACID: no FILTER on EDIT's pages");
    if (kn < 0) return;
    EXPECT(gb_iv(S.trk[2].patch.p[SP_FTYPE], 0, 7) == 0 && !strcmp(V.knob[kn].value, "DIODE"), "ACID's FILTER not DIODE at first (%d '%s')", gb_iv(S.trk[2].patch.p[SP_FTYPE], 0, 7), V.knob[kn].value);
    turn(ENC_KNOB1 + kn, 1); wait_ms(150);
    EXPECT(gb_iv(S.trk[2].patch.p[SP_FTYPE], 0, 7) == 1 && !strcmp(V.knob[kn].value, "PURE"), "FILTER +1: %d '%s'", gb_iv(S.trk[2].patch.p[SP_FTYPE], 0, 7), V.knob[kn].value);
    turn(ENC_KNOB1 + kn, 1); wait_ms(150); shot("acid-filter");
    EXPECT(gb_iv(S.trk[2].patch.p[SP_FTYPE], 0, 7) == 2 && !strcmp(V.knob[kn].value, "ANALOG"), "FILTER +2: %d '%s'", gb_iv(S.trk[2].patch.p[SP_FTYPE], 0, 7), V.knob[kn].value);
    {   /* the others: named, heard, about as loud as the 303's, the end of the list */
        static const char *const N[] = { "MINI", "MS20", "SEM", "JUNO", "WASP" }; double p0; keydown(white_key[3]); p0 = peak_over(300); keyup(white_key[3]); wait_ms(300);
        for (int i = 0; i < 5; i++) {
            turn(ENC_KNOB1 + kn, 1); wait_ms(150); EXPECT(gb_iv(S.trk[2].patch.p[SP_FTYPE], 0, 7) == 3 + i && !strcmp(V.knob[kn].value, N[i]), "FILTER %s: %d '%s'", N[i], gb_iv(S.trk[2].patch.p[SP_FTYPE], 0, 7), V.knob[kn].value);
            if (!i) shot("acid-mini");
            keydown(white_key[3]); double p1 = peak_over(300); keyup(white_key[3]); wait_ms(300); EXPECT(p1 > p0 * 0.25 && p1 < p0 * 4.0, "%s: %.4f, ANALOG %.4f", N[i], p1, p0);
        }
        turn(ENC_KNOB1 + kn, 1); wait_ms(100); EXPECT(gb_iv(S.trk[2].patch.p[SP_FTYPE], 0, 7) == 7, "past WASP: %d", gb_iv(S.trk[2].patch.p[SP_FTYPE], 0, 7)); turn(ENC_KNOB1 + kn, -5); wait_ms(100);
    }
    {   /* SAT, beside it: the squeeze full at first, down to 0 (clean), kept */
        int ks = knob_named("SAT");
        EXPECT(ks >= 0 && gb_pv(S.trk[2].patch.p, SP_A_SAT) == 127 && !strcmp(V.knob[ks].value, "100"), "ACID: no SAT 100 by FILTER (%d %d)", ks, gb_pv(S.trk[2].patch.p, SP_A_SAT));
        if (ks >= 0) { turn(ENC_KNOB1 + ks, -127); wait_ms(150); shot("acid-sat"); }
        EXPECT(gb_pv(S.trk[2].patch.p, SP_A_SAT) == 0, "SAT not down to 0 (%d)", gb_pv(S.trk[2].patch.p, SP_A_SAT));
    }
    check_project_roundtrip("ACID FILTER");
    EXPECT(gb_iv(S.trk[2].patch.p[SP_FTYPE], 0, 7) == 2, "ACID's FILTER not kept (%d)", gb_iv(S.trk[2].patch.p[SP_FTYPE], 0, 7));
    EXPECT(gb_pv(S.trk[2].patch.p, SP_A_SAT) == 0, "ACID's SAT not kept (%d)", gb_pv(S.trk[2].patch.p, SP_A_SAT));
    keydown(white_key[3]); double pk = peak_over(300); keyup(white_key[3]); wait_ms(300);
    EXPECT(pk > 0.002, "ACID on ANALOG silent (%.4f)", pk);
    trk = 1; tap(B_HOME); wait_ms(200); int other = 0;
    open_pg(B_EDIT, PG_OSC); for (int i = 0; i < 8; i++) { turn(i & 1 ? ENC_PRESETS : ENC_SELECT, 1); wait_ms(60); if (knob_named("FILTER") >= 0 && sticky == PG_AFLT) other = 1; }
    EXPECT(!other, "HALO: a FILTER (DIODE/PURE/ANALOG) page");
}
/* GLO > GLUE: the master's compressor, a track left out of it, kept in the project; at work: the meter on TRACKS */
static void sc_glue(void)
{
    boot_wait();
    new_project(0); wait_ms(200);
    trk = 1; tap(B_HOME); wait_ms(200);
    open_pg(B_GLO, PG_GLUE);
    EXPECT(sticky == PG_GLUE && V.ntab && !strcmp(V.tab[V.tab_at], "GLUE"), "GLO: no GLUE page (%d)", sticky);
    EXPECT(S.glue == 0.0f && S.glue_excl == 0, "a new project: GLUE %.2f, out 0x%x", S.glue, (unsigned)S.glue_excl);
    turn(ENC_KNOB1, 80); turn(ENC_KNOB1 + 1, -2); turn(ENC_KNOB1 + 2, -1); wait_ms(200);
    shot("glue");
    EXPECT(S.glue > 0.5f && glue_sel == 1 && S.glue_excl == 2u, "GLUE: %.2f, track %d, out 0x%x (HALO out: 0x2)", S.glue, glue_sel, (unsigned)S.glue_excl);
    check_project_roundtrip("GLUE");
    EXPECT(S.glue > 0.5f && S.glue_excl == 2u, "GLUE not kept: %.2f, out 0x%x", S.glue, (unsigned)S.glue_excl);
    turn(ENC_KNOB1 + 2, 1); EXPECT(S.glue_excl == 0, "GLUED IN: out 0x%x", (unsigned)S.glue_excl);
    S.glue = 1.0f; tap(B_HOME); wait_ms(200);
    trk = 3; tap(B_EDIT); wait_ms(200); int most = 0;   /* (HOME's keys mute; the kicks played on EDIT) */
    for (int r = 0; r < 6; r++) { keydown(white_key[0]); keydown(white_key[2]); wait_ms(60); if (V.gr10 > most) most = V.gr10; keyup(white_key[0]); keyup(white_key[2]); wait_ms(140); if (V.gr10 > most) most = V.gr10; }
    shot("glue-meter");
    printf("[%8.3f]    GLUE at 100, kicks: the meter on TRACKS up to -%d.%d dB\n", tw_s(), most / 10, most % 10);
    EXPECT(most >= 5, "GLUE at work, no meter on TRACKS (%d)", most);
    S.glue = 0.0f; wait_ms(1500);
    EXPECT(V.gr10 == 0 || S.lim_gain < 0.99f, "GLUE off: the meter left on (%d)", V.gr10);
}
/* GLO > COLOUR: flat in a new project; TILT LOW DRIVE set, shown, kept in the project */
static void sc_colour(void)
{
    boot_wait();
    new_project(0); wait_ms(200);
    trk = 2; tap(B_HOME); wait_ms(200);
    open_pg(B_GLO, PG_COLOR);
    EXPECT(sticky == PG_COLOR && V.ntab && !strcmp(V.tab[V.tab_at], "COLOUR"), "GLO: no COLOUR page (%d)", sticky);
    EXPECT(S.tilt == 0.0f && S.lowsh == 0.0f && S.odrive == 0.0f, "a new project: colour %.2f %.2f %.2f", S.tilt, S.lowsh, S.odrive);
    turn(ENC_KNOB1, -30); turn(ENC_KNOB1 + 1, 25); turn(ENC_KNOB1 + 2, 60); turn(ENC_KNOB1 + 2, -200); turn(ENC_KNOB1 + 2, 60); wait_ms(200);
    shot("colour");
    EXPECT(S.tilt < -0.2f && S.lowsh > 0.2f && S.odrive > 0.5f && S.odrive <= 1.0f, "COLOUR: TILT %.2f LOW %.2f DRIVE %.2f", S.tilt, S.lowsh, S.odrive);
    EXPECT(!strcmp(V.knob[0].value, "-30") || V.knob[0].value[0] == '-', "TILT shown '%s'", V.knob[0].value);
    float t0 = S.tilt, l0 = S.lowsh, d0 = S.odrive;
    check_project_roundtrip("COLOUR");
    EXPECT(fabsf(S.tilt - t0) < 0.006f && fabsf(S.lowsh - l0) < 0.006f && fabsf(S.odrive - d0) < 0.006f, "COLOUR not kept: %.2f %.2f %.2f (%.2f %.2f %.2f)", S.tilt, S.lowsh, S.odrive, t0, l0, d0);
    S.tilt = S.lowsh = S.odrive = 0.0f;   /* (a new project's flat: checked at the start; new_project here, past 3 s, would be a half late) */
}
/* a controller's LoVE programs on the TRS jack: nothing set on the FM-1; the track follows, each value is
 * taken softly and named on the screen; PULSE's groups, HALO's ADSR and chords, the clips, scenes and punch-ins */
static void trs3(uint8_t a, uint8_t b, uint8_t c) { tw_trs_put(a); tw_trs_put(b); tw_trs_put(c); wait_ms(12); }
static void trs_sweep(int ch, int cc, int a, int b) { int d = a < b ? 1 : -1; for (int v = a; v != b + d; v += d) { tw_trs_put((uint8_t)(0xB0 | ch)); tw_trs_put((uint8_t)cc); tw_trs_put((uint8_t)v); wait_ms(4); } wait_ms(60); }
static int held_on(int t) { int n = 0; for (int i = 0; i < MH; i++) n += mh[i].on && mh[i].trk == t; return n; }
/* what each knob and fader of the tracks' programs does to the sound:
 * a wav at 0, 64, 127 each, for tools/surfhear.py. TWIN_T: the track (4 runs side by side) */
static void surf_hop(int t, int cc, int to) { static int at; int d = to > at ? 8 : -8; while (at != to) { at = (d > 0 ? at + d > to : at + d < to) ? to : at + d; tw_trs_put((uint8_t)(0xBA + t)); tw_trs_put((uint8_t)cc); tw_trs_put((uint8_t)at); wait_ms(4); } }
static void sc_surfhear(void)
{
    const uint8_t XC = (uint8_t)(getenv("XCC") ? atoi(getenv("XCC")) : 41), CC[4][12] = { { 89, 90, 102, 103, 87, 93, 94, 91, 15, 16, 17, 18 }, { XC, 43, 45, 55, 19, 93, 94, 91, 108, 109, 110, 50 },
                                       { 39, 40, 41, 43, 45, 93, 94, 91, 42, 48, 46, 108 }, { 33, 34, 35, 36, 116, 117, 118, 119, 15, 16, 17, 18 } };
    int t = getenv("TWIN_T") ? atoi(getenv("TWIN_T")) & 3 : 2;
    boot_wait(); new_project(0); wait_ms(3000);
    if (!t) { for (int i = 0; i < gb_npresets; i++) if (gb_presets[i].engine == ENG_SAMPLE) { fact_on(0, i); break; } base_from_sound(); }
    int mode = getenv("TWIN_MODE") ? atoi(getenv("TWIN_MODE")) : 0;   /* 0 stopped, 1 playing, 2 playing, REC on (another track's) */
    if (mode) { if (mode == 2) seq_record(&Q, 1, (t + 1) & 3); tap(B_PLAY); wait_ms(300); }
    gb_track *k = &S.trk[t]; gb_smooth *sm[5] = { &k->send_cho, &k->send_dly, &k->send_rev, &k->filt, &k->lcut };
    if (getenv("TWIN_SND")) { int sn = atoi(getenv("TWIN_SND")); if (t == 3) kit_choose(sn); else if (sn >= 200) snd_load(t, dx7_id(sn - 200)); else midi_program(t, atoi(getenv("TWIN_SND")), 0); wait_ms(300); }   /* (another of the track's sounds) */
    int one = getenv("TWIN_I") ? atoi(getenv("TWIN_I")) : -1;   /* (one knob only) */
    for (int i = 0; i < 12; i++) {
        if (one >= 0 && i != one) continue;
        float b0[SP_N], s0[5]; uint8_t g0[sizeof drum_grp]; gb_patch p0 = k->patch;
        memcpy(b0, base[t], sizeof b0); memcpy(g0, drum_grp, sizeof g0); for (int j = 0; j < 5; j++) s0[j] = sm[j]->tgt;
        for (int j = 0; j < 3; j++) {
            int to = j == 2 ? 127 : j * 64;
            surf_hop(t, CC[t][i], 0); surf_hop(t, CC[t][i], 127); surf_hop(t, CC[t][i], to); wait_ms(150);   /* (as turned: from end to end, then there) */
            { int seen = 0; const char *nm = "?"; for (int x = 0; x < 4; x++) if (sv[x].id == CC[t][i] && sv[x].at == sv_at && V.knob[x].label) { seen = 1; nm = V.knob[x].label; }
              EXPECT(seen && trk == t && sv[0].id, "track %d CC %d: not on the screen (track %d)", t, CC[t][i], trk); if (j == 2) printf("NAME %d %d %d %s %s\n", t, i, CC[t][i], nm, sv_at ? "" : "-"); }
            char w[40]; snprintf(w, sizeof w, "h-%d-%02d-%d", t, i, j); wav_on(w);
            if (t == 3) { for (int n = 0; n < 16; n++) if ((int)DRUM_GRP(n) == i % 4) { trs3(0x9D, (uint8_t)(36 + n), n & 1 ? 127 : 90); wait_ms(60); trs3(0x8D, (uint8_t)(36 + n), 0); wait_ms(240); } }
            else {                                           /* (a long note, the next one before its end: SLIDE; then an accent) */
                uint8_t c = (uint8_t)(10 + t), n = t == 2 ? 36 : 60;
                trs3(0x90 | c, n, 90); wait_ms(600); trs3(0x90 | c, n + 5, 90); wait_ms(30); trs3(0x80 | c, n, 0); wait_ms(350); trs3(0x80 | c, n + 5, 0); wait_ms(100);
                trs3(0x90 | c, n, 127); wait_ms(400); trs3(0x80 | c, n, 0);
            }
            wait_ms(500); tw_wav_close(); wait_ms(1200);
        }
        memcpy(base[t], b0, sizeof b0); memcpy(drum_grp, g0, sizeof g0); k->patch = p0; for (int j = 0; j < 5; j++) sm_set(sm[j], s0[j]);
        wait_ms(800);
    }
}
static void sc_surf(void)
{
    boot_wait(); new_project(0); wait_ms(4000);
    trk = 0; trs3(0x90, 60, 100); EXPECT(held_on(0) == 1, "channel 1: the track chosen, DUST"); trs3(0x80, 60, 0);
    /* ACID: the track follows; the cutoff waits for its value, then its page and its name */
    int c0 = (int)(base[2][0] * 127 + .5f);
    trs3(0xBC, 39, c0 > 64 ? 5 : 120);
    EXPECT(trk == 2, "ACID not chosen (%d)", trk); EXPECT((int)(base[2][0] * 127 + .5f) == c0, "the cutoff jumped");
    { float b = base[2][0]; trs3(0xBC, 39, c0 > 64 ? 4 : 121); EXPECT(base[2][0] != b && fabsf(base[2][0] - b) < 0.1f, "one step of the knob: %f to %f", b, base[2][0]); }   /* (at once, no jump) */
    trs_sweep(12, 39, 0, 127); trs_sweep(12, 39, 126, 90); shot("surf-acid");
    EXPECT((int)(base[2][0] * 127 + .5f) == 90, "cutoff %f", base[2][0] * 127);
    EXPECT(V.page == UI_GENERIC && V.knob[0].label && !strcmp(V.knob[0].label, "CUT"), "not shown");
    trs_sweep(12, 93, 60, 0); trs_sweep(12, 93, 0, 50); trs_sweep(12, 39, 90, 80); shot("surf-two");
    EXPECT(!strcmp(V.knob[1].label, "CHORUS") && !strcmp(V.knob[0].label, "CUT"), "two at once"); trs_sweep(12, 39, 80, 90);
    printf("[%8.3f]    ACID: %s %s\n", tw_s(), V.knob[0].label ? V.knob[0].label : "?", V.knob[0].value);
    static const uint8_t AC[12] = { 42, 48, 46, 108, 39, 40, 41, 43, 45, 93, 94, 91 };
    static const int8_t AK[9] = { SP_E3, SP_A_ACCDEC, SP_E7, SP_A_SUB, SP_E0, SP_E1, SP_E2, SP_E4, SP_E6 };
    for (int i = 0; i < 12; i++) { trs_sweep(12, AC[i], 0, 127); trs_sweep(12, AC[i], 127, 33 + i);
        int v = i < 9 ? (int)(base[2][AK[i]] * 127 + .5f) : (int)((i == 9 ? S.trk[2].send_cho.tgt : i == 10 ? S.trk[2].send_dly.tgt : S.trk[2].send_rev.tgt) * 127 + .5f);
        EXPECT(v == 33 + i, "ACID CC %d: %d", AC[i], v); }
    shot("surf-reverb");
    /* the keys, on channel 1: ACID now; a note held through a change of program ends */
    trs3(0x90, 40, 100); EXPECT(held_on(2) == 1 && !held_on(0), "the keys not ACID's");
    trs3(0x9D, 36, 100); EXPECT(trk == 3 && held_on(3) == 1, "PULSE's pad 1"); trs3(0x8D, 36, 0);
    trs3(0x80, 40, 0); EXPECT(!held_on(2) && !held_on(3), "a note left on");
    for (int i = 0; i < 16; i++) { trs3(0x9D, (uint8_t)(36 + i), 100); EXPECT(last_notes[3] == i, "pad %d plays %d", i, last_notes[3]); trs3(0x8D, (uint8_t)(36 + i), 0); }
    /* PULSE's groups: heard, the kit as it was */
    gb_patch kit = S.trk[3].patch; wait_ms(1500);
    trs3(0x9D, 36, 100); double p1 = peak_over(300); trs3(0x8D, 36, 0); wait_ms(1500);
    trs_sweep(13, 15, 127, 40); shot("surf-kicks");
    trs3(0x9D, 36, 100); double p2 = peak_over(300); trs3(0x8D, 36, 0); wait_ms(1500);
    trs3(0x9D, 38, 100); double s1 = peak_over(300); trs3(0x8D, 38, 0);
    printf("[%8.3f]    kick %.4f, KICKS at 40 %.4f, snare %.4f\n", tw_s(), p1, p2, s1);
    EXPECT(p2 < p1 * 0.3 && s1 > p2, "the kicks' level"); EXPECT(!memcmp(&kit, &S.trk[3].patch, sizeof kit) && drum_grp[0][1] == 100, "the kit changed");
    for (int i = 0; i < 4; i++) { trs_sweep(13, 33 + i, 0, 127); trs_sweep(13, 33 + i, 127, 100); trs_sweep(13, 116 + i, 100, 0); trs_sweep(13, 116 + i, 1, 20 + i); }
    shot("surf-four"); EXPECT(!strcmp(V.knob[3].label, "O TONE"), "the last four side by side (%s)", V.knob[3].label ? V.knob[3].label : "-");
    { static const char G[] = "0011222113322333"; for (int i = 0; i < 16; i++) EXPECT((int)DRUM_GRP(i) == G[i] - '0', "%s in group %d", PAD[i], (int)DRUM_GRP(i)); }
    EXPECT(drum_grp[1][0] == 100 && drum_grp[1][3] == 100 && drum_grp[2][3] == 23, "decay, tone (%d %d %d)", drum_grp[1][0], drum_grp[1][3], drum_grp[2][3]);
    /* HALO: its chords (C major: C E G), its ADSR */
    trs3(0x9E, 112, 100); EXPECT(trk == 1 && held_on(1) == 3, "chord I: %d notes on track %d", held_on(1), trk);
    trs3(0x9E, 117, 100); EXPECT(held_on(1) == 6, "two chords: %d", held_on(1)); trs3(0x8E, 112, 0); EXPECT(held_on(1) == 3, "the first let go: %d", held_on(1));
    trs3(0x8E, 117, 0); EXPECT(!held_on(1), "chords left on");
    static const uint8_t AD[4] = { 108, 109, 110, 50 }; static const int8_t KD[4] = { SP_X0, SP_X1, SP_X2, SP_REL };
    for (int i = 0; i < 4; i++) { trs_sweep(11, AD[i], 0, 127); EXPECT(base[1][KD[i]] > 0.99f, "HALO CC %d", AD[i]); }
    shot("surf-halo");
    /* DUST: its faders, its CRUSH */
    trs_sweep(10, 15, 0, 100); trs_sweep(10, 89, 0, 90); EXPECT(trk == 0 && gb_pv(base[0], SP_ITYPE) == 5, "DUST's CRUSH (%d)", gb_pv(base[0], SP_ITYPE)); shot("surf-dust");
    /* MAIN: the mixer as before, no page changed; the punch-ins; the clips, the scenes */
    /* every pad: MAIN's 8 punch-ins, HALO's 8 chords, the clips, the scenes, DUST's 16 notes */
    { static const uint8_t PI[8] = { 60, 62, 64, 67, 69, 76, 77, 70 };
      for (int i = 0; i < 8; i++) { trs3(0x9E, PI[i], 100); EXPECT(mfx_key == PI[i] - 53 && S.pk.want >= 0, "punch-in pad %d", i + 1); trs3(0x8E, PI[i], 0); EXPECT(mfx_key < 0, "punch-in %d left on", i + 1); }
      for (int i = 0; i < 8; i++) { trs3(0x9E, (uint8_t)(112 + i), 100); EXPECT(trk == 1 && held_on(1) == 3, "chord %d: %d notes", i + 1, held_on(1)); trs3(0x8E, (uint8_t)(112 + i), 0); EXPECT(!held_on(1), "chord %d left on", i + 1); }
      for (int i = 0; i < 16; i++) { trs3(0x9A, (uint8_t)(60 + i), 100); EXPECT(trk == 0 && held_on(0) == 1, "DUST pad %d", i + 1); trs3(0x8A, (uint8_t)(60 + i), 0); }
      for (int t = 0; t < NTRK; t++) for (int c = 0; c < SEQ_NPAT; c++) Q.t[t].pat[c].made = 1;
      for (int c = 0; c < 8; c++) { seq_queue(&Q, 3, c); seq_step_toggle(&Q, 3, 0, 0, 100); } wait_ms(100);
      for (int i = 0; i < 24; i++) { int t = i < 8 ? 1 : 2, c = i < 8 ? i : i - 8; trs3(0x9E, (uint8_t)(16 * t + c), 100); trs3(0x8E, (uint8_t)(16 * t + c), 0); EXPECT(trk == t && Q.t[t].cur == c, "track %d clip %d: %d", t, c + 1, Q.t[t].cur); }
      for (int i = 7; i >= 0; i--) { trs3(0x9E, (uint8_t)(96 + i), 100); trs3(0x8E, (uint8_t)(96 + i), 0); EXPECT(Q.t[0].cur == i && Q.t[1].cur == i && Q.t[2].cur == i && Q.t[3].cur == i, "scene %d", i + 1); } }
    int st = sticky, tr = trk; trs_sweep(0, 22, 0, 127); trs_sweep(0, 22, 126, 77); trs_sweep(0, 27, 0, 40); trs_sweep(0, 31, 127, 90); trs_sweep(0, 30, 0, 127); trs_sweep(0, 22, 78, 77); shot("surf-main"); EXPECT(fabsf(S.trk[2].level.tgt - 77 / 127.0f) < .01f && trk == tr && sticky == st, "MAIN: ACID's level");
    trs3(0x9E, 60, 100); EXPECT(mfx_key == 7, "no punch-in"); trs3(0x8E, 60, 0); EXPECT(mfx_key < 0, "punch-in left");
    trs3(0x9E, 33, 100); trs3(0x8E, 33, 0); EXPECT(Q.t[2].cur == 1 && trk == 2, "ACID's clip 2 (%d)", Q.t[2].cur);
    trs3(0x9E, 98, 100); trs3(0x8E, 98, 0); EXPECT(Q.t[0].cur == 2 && Q.t[3].cur == 2, "scene 3");
    /* the same programs, their knobs on the keys' channel (1): the track follows by the CC, the value is named */
    { static const uint8_t P[8][2] = { { 1, 55 }, { 2, 45 }, { 3, 33 }, { 0, 89 }, { 2, 39 }, { 2, 93 }, { 2, 19 }, { 3, 117 } };
      for (int i = 0; i < 8; i++) { if (i == 1) { trs_sweep(0, 39, 0, 20); wait_ms(1600); } trs_sweep(0, P[i][1], 0, 127); EXPECT(trk == P[i][0] && sv_at && sv[0].id, "CC %d on channel 1: track %d", P[i][1], trk); } wait_ms(1600); }
    /* nothing mixed up: a CC with nothing to turn, a panic leave the track shown; the mixer on a program's channel; MIDI BANK by the
     * keys' channel; the pads' channel turns no track's value; REMOTE and FX CH never on a program's channel */
    trk = 1; for (int c = 10; c < 14; c++) { trs3((uint8_t)(0xB0 | c), 123, 0); trs3((uint8_t)(0xB0 | c), 120, 0); trs3((uint8_t)(0xB0 | c), 2, 50); trs3((uint8_t)(0xB0 | c), 111, 50); } EXPECT(trk == 1, "a panic changed the track: %d", trk);
    trs_sweep(12, 21, 0, 127); trs_sweep(12, 21, 126, 50); EXPECT(fabsf(S.trk[1].level.tgt - 50 / 127.0f) < .01f && trk == 1, "the mixer on channel 13: %f, track %d", S.trk[1].level.tgt, trk);
    { float b0 = base[1][SP_E2]; trs3(0xBE, 41, 10); trs3(0xBE, 41, 100); EXPECT(base[1][SP_E2] == b0, "a CC on the pads' channel turned HALO's"); }
    trs3(0xB0, 0, 9); { tw_trs_put(0xC0); tw_trs_put(5); wait_ms(300); } EXPECT(preset_of[1] == dx7_id(5), "Bank Select 9 on the keys' channel: %d", preset_of[1]); trs3(0xB0, 0, 0);
    EXPECT(!own_ch(11) && !own_ch(15) && own_ch(10) == 10 && own_ch(16) == 16 && !own_ch(200), "own_ch"); wait_ms(1600);
    /* REC on: the track follows too, the take goes on there */
    seq_record(&Q, 1, trk); trs_sweep(12, 45, 100, 0); trs_sweep(12, 45, 1, 100); shot("surf-drive"); EXPECT(trk == 2 && Q.recording && Q.rec_trk == 2, "REC on: track %d, recording %d on %d", trk, Q.recording, Q.rec_trk);
    EXPECT(V.knob[0].label && strstr(V.knob[0].label, "DRIVE"), "DRIVE not named (%s)", V.knob[0].label ? V.knob[0].label : "-");
    trs_sweep(12, 93, 100, 0); trs_sweep(12, 93, 1, 100); shot("surf-cho"); EXPECT(V.knob[1].label && !strcmp(V.knob[1].label, "CHORUS"), "CHORUS not named (%s)", V.knob[1].label ? V.knob[1].label : "-"); seq_record(&Q, 0, trk);
    /* ACID's PEDAL, the one DRIVE is: its CC, its place beside DRIVE (MORE), kept with the project */
    trs_sweep(12, 82, 100, 0); trs_sweep(12, 82, 1, 127); EXPECT(gb_pd_of(ENG_ACID, SP_A_DIST)->max == 3 && base[2][SP_A_DIST] > 0.99f && knob_named("PEDAL") >= 0 && !strcmp(V.knob[knob_named("PEDAL")].value, "METAL"), "PEDAL not METAL");
    trk = 2; wait_ms(1600); tap(B_HOME); wait_ms(100); { int kd = -1; open_pg(B_EDIT, PG_FILTER); wait_ms(200); kd = knob_named("PEDAL");
      EXPECT(kd == 2 && sticky == PG_FILTER && !strcmp(V.knob[1].label, "DRIVE"), "no PEDAL beside DRIVE"); turn(ENC_KNOB3, -1); wait_ms(200); shot("acid-pedal"); EXPECT(!strcmp(V.knob[2].value, "TURBO"), "PEDAL -1: %s", V.knob[2].value); }
    check_project_roundtrip("PEDAL"); EXPECT((int)(S.trk[2].patch.p[SP_A_DIST] * 3 + .5f) == 2, "PEDAL not kept");
    /* HALO's LFO RATE, no depth yet: heard */
    trs_sweep(11, 55, 0, 60); EXPECT(gb_pv(base[1], SP_LAMP) == 64, "HALO's LFO has no depth");
    /* the tracks' own channels: a value at once, the track shown stays */
    midi_send(0xB2, 40, 11); wait_ms(100); EXPECT((int)(base[2][1] * 127 + .5f) == 11, "the full map");
    /* the load: knobs turned by the program while a full project plays */
    fill_max(); trk = 2; wait_ms(100); tap(B_PLAY); wait_ms(1000);
    uint32_t u = tw_underruns; for (int i = 0; i < 6; i++) { trs_sweep(12, 39, 0, 127); trs_sweep(12, 93, 127, 0); trs_sweep(11, 45, 0, 127); }
    printf("[%8.3f]    18 sweeps while playing: %u halves late\n", tw_s(), tw_underruns - u);
    /* its transport, on the keys' channel: STOP PLAY REC TAP as the buttons, on the press alone, no sound touched */
    if (Q.playing) { tap(B_PLAY); wait_ms(100); }
    if (Q.recording || recording_armed) { tap(B_REC); wait_ms(100); }
    { static float was[4][GB_NPARAM]; memcpy(was, base, sizeof was); int t0 = trk; uint8_t rc = rec_count; rec_count = 0;
#define CC1(c) do { trs3(0xB0, c, 127); wait_ms(60); trs3(0xB0, c, 0); wait_ms(60); } while (0)
      CC1(106); EXPECT(!Q.playing, "STOP started it");
      CC1(107); EXPECT(Q.playing && !Q.recording, "PLAY"); CC1(107); EXPECT(Q.playing, "PLAY again stopped it");
      CC1(108); EXPECT(Q.recording, "REC while playing"); CC1(108); EXPECT(Q.playing && !Q.recording, "REC again");
      CC1(106); EXPECT(!Q.playing, "STOP");
      CC1(108); EXPECT(recording_armed && !Q.playing, "REC arms"); CC1(107); EXPECT(Q.playing && Q.recording, "PLAY armed"); CC1(106); EXPECT(!Q.playing && !Q.recording, "STOP the take");
      rec_count = 1; seq_step_toggle(&Q, 3, 0, 60, 100); wait_ms(100);
      CC1(108); CC1(107); EXPECT(countin, "count-in"); CC1(107); EXPECT(countin, "PLAY let the count-in go"); CC1(106); EXPECT(!countin && !Q.playing, "STOP the count-in"); CC1(108);
      EXPECT(!recording_armed, "REC OFF"); rec_count = rc; CC1(105);
      for (int i = 0; i < 4; i++) { trs3(0xB0, 109, 127); wait_ms(20); trs3(0xB0, 109, 0); wait_ms(440); }
      EXPECT(fabsf(Q.bpm - 120.0f) < 2.0f, "TAP: %f", Q.bpm);
      EXPECT(!memcmp(was, base, sizeof was), "a sound moved"); (void)t0;
      trs3(0xBC, 108, 64); trs3(0xBC, 108, 90); trs3(0xBB, 108, 64); trs3(0xBB, 108, 90); wait_ms(80); EXPECT(!recording_armed && !Q.recording && !Q.playing, "a fader is REC"); }
}
/* a project a newer firmware wrote (an older beta flashed to compare): not read, never lost: nothing is saved over
 * it by itself, a save asked for says how, SAVE held asks twice */
static void sc_keptproj(void)
{
    boot_wait(); new_project(0); wait_ms(200);
    seq_step_toggle(&Q, 3, 0, 0, 100); save_project(1); wait_ms(3000);
    typedef struct { uint32_t magic, seq, len, dcrc; uint8_t slot, pad[3]; uint32_t hcrc; } H; H h;   /* (app/store.c's header, 256 bytes before) */
    static uint8_t img[STORE_PMAX]; uint32_t at, n, c;
    EXPECT(store_proj_find(&at, &n, &c) == 0, "no project saved");
    memcpy(img, tw_flash + at, n); img[4]++;              /* its version one more, its sums right */
    memcpy(&h, tw_flash + at - 256, sizeof h); h.dcrc = crc32_ieee(0, img, n); h.hcrc = crc32_ieee(0, &h, 20);
    memcpy(tw_flash + at, img, n); memcpy(tw_flash + at - 256, &h, sizeof h);
    uint32_t m = msg_mark(); load_project(); wait_ms(300); shot("keptproj");
    EXPECT(said_since(m, "PROJECT NOT READ: KEPT") && safe_hold, "an unread project opened as if there were none");
    m = msg_mark(); sm_set(&S.trk[0].level, 0.7f); turn(ENC_ALGORITHM, 1); wait_msg(m, "AUTOSAVE OFF", 5000); wait_ms(200); shot("keptproj-off");
    EXPECT(said_since(m, "AUTOSAVE OFF: HOLD SAVE TWICE"), "the autosave held back, not said");
    m = msg_mark(); wait_ms(30000);                       /* (longer than the autosave waits) */
    EXPECT(!said_since(m, "AUTOSAVE OFF: HOLD SAVE TWICE"), "said again with nothing touched");
    store_proj_find(&at, &n, &c); EXPECT(tw_flash[at + 4] == img[4], "the autosave went over the project not read");
    m = msg_mark(); save_project(1); wait_ms(200); EXPECT(said_since(m, "NOT SAVED: HOLD SAVE"), "a save refused without the way to do it");
    load_project(); wait_ms(3500); EXPECT(fabsf(S.trk[0].level.tgt - 0.7f) < 0.01f, "OPEN, still not read, lost what was made since");
    press(B_SAVE); wait_ms(1300); release(B_SAVE); wait_ms(300); store_proj_find(&at, &n, &c); EXPECT(tw_flash[at + 4] == img[4], "SAVE held once went over it");
    press(B_SAVE); wait_ms(1300); release(B_SAVE); wait_ms(3000); store_proj_find(&at, &n, &c);
    EXPECT(tw_flash[at + 4] == img[4] - 1 && !safe_hold, "SAVE held twice did not save");
    /* from then on the autosave goes by itself, and soon after a change made once all is at rest */
    wait_ms(30000);
    for (int i = 0; i < 3; i++) {
        m = msg_mark(); sm_set(&S.trk[0].level, 0.3f + 0.1f * (float)i); turn(ENC_ALGORITHM, 1); int s = 0;
        while (s < 6 && !said_since(m, "PROJECT SAVED (AUTO)")) { wait_ms(1000); s++; }
        printf("[%8.3f]    autosave %d: %d s after the change\n", tw_s(), i, s);
        EXPECT(s < 6, "change %d: no autosave within 6 s after SAVE held twice", i); wait_ms(30000);
    }
}
/* every note started ends: ARP turned on under held keys, KBD HOLD past its 16 notes, ALL NOTES OFF on what HOLD keeps */
static void sc_allend(void)
{
    boot_wait(); new_project(0); wait_ms(200);
    while (trk != 1) { turn(ENC_ALGORITHM, 1); wait_ms(200); }
    keydown(0); keydown(4); keydown(7); wait_ms(300); arpc[1].mode = 1; wait_ms(100);
    keyup(0); keyup(4); keyup(7); arpc[1].mode = 0; wait_ms(9000);
    EXPECT(!snd_voices(&S), "ARP turned on under three keys: %d voices left", snd_voices(&S)); snd_all_off(&S);
    arpc[1].hold = 1; harm[1].chord = CH_OFF + 1; wait_ms(100);
    for (int k = 0; k < 24; k++) if (white_of[k] >= 0) keydown(k);
    wait_ms(100); for (int k = 0; k < 24; k++) keyup(k);
    wait_ms(100); EXPECT(kh_n == 16, "KBD HOLD kept %d notes", kh_n);
    arpc[1].hold = 0; harm[1].chord = CH_OFF; keydown(26); wait_ms(100); keyup(26); wait_ms(9000);
    EXPECT(!snd_voices(&S), "KBD HOLD, 5 notes a key: %d voices left", snd_voices(&S)); snd_all_off(&S);
    for (int arp = 0; arp < 2; arp++) {
        arpc[1].mode = (uint8_t)arp; arpc[1].hold = 1; wait_ms(50); keydown(0); keydown(4); wait_ms(200); keyup(0); keyup(4); wait_ms(700);
        midi_send(0xB1, 123, 0); wait_ms(9000);
        EXPECT(!snd_voices(&S), "ALL NOTES OFF, %s: %d voices left", arp ? "the arpeggiator latched" : "KBD HOLD", snd_voices(&S));
    }
}
/* what belongs to one project, one track or one take stays there */
static void sc_ownthings(void)
{
    boot_wait(); new_project(0); wait_ms(200);
    int t = 1; sm_set(&S.trk[t].level, 0.9f); seq_add(&Q, t, 0, 12 * SEQ_TPS, 60, 100);   /* NEW while a LEVEL lock plays */
    for (int st = 0; st < 16; st++) seq_lock_set(&Q, t, st, SEQ_LK_LEVEL, 60);
    tap(B_PLAY); wait_ms(700); new_project(0); wait_ms(100);
    seq_add(&Q, t, 0, SEQ_TPS, 60, 100); if (!Q.playing) tap(B_PLAY); wait_ms(800); tap(B_PLAY); wait_ms(200);
    EXPECT(S.trk[t].level.tgt < 0.5f, "the old project's level back in the new one (%.2f)", S.trk[t].level.tgt);
    /* your sounds, HALO's and ACID's: PRESETS on each goes through its own, never stops at the other's */
    user_save(0, 1, -1, 0); wait_ms(1500); user_save(1, 2, -1, 0); wait_ms(1500); trk = 1; user_save(2, 1, -1, 0); wait_ms(1500);
    for (t = 1; t <= 2; t++) {
        trk = t; tap(B_HOME); wait_ms(200); tap(B_EDIT); wait_ms(200); { int16_t o[16]; sb_list(t, SB_FACT, 0, o); snd_load(t, o[0]); } sb_cat = SB_FAV; tap(B_HOME); wait_ms(100);
        int seen = 0; for (int i = 0; i < 60; i++) { turn(ENC_PRESETS, 1); wait_ms(40); int f = preset_of[t]; if (f >= US_BASE && f < US_BASE + 32) seen |= 1 << (f - US_BASE); }
        EXPECT(seen == (t == 1 ? 5 : 2), "PRESETS on track %d: your places %x reached", t + 1, seen);
    }
    /* MOTION REC: the knobs of a take, one undo with it */
    new_project(0); wait_ms(200); trk = 1; seq_step_toggle(&Q, 1, 0, 60, 100); tap(B_EDIT); wait_ms(200);
    tap(B_REC); wait_ms(100); if (!Q.playing) tap(B_PLAY); wait_ms(200);
    for (int i = 0; i < 12; i++) { turn(ENC_KNOB1 + (i & 1), i % 5 < 3 ? 1 : -1); wait_ms(160); }
    const seq_pat *p = &Q.t[1].pat[Q.t[1].cur]; int nl = p->nlock; tap(B_PLAY); wait_ms(200); seq_undo(&Q);
    EXPECT(nl > 2 && !p->nlock && p->n == 1, "MOTION REC undone: %d locks of %d left, %d notes (1)", p->nlock, nl, p->n);
}
/* the delay in time with the tempo, even past its memory (0.74 s: 1/4 below 81 BPM), and after ECHO */
static void sc_dlytime(void)
{
    boot_wait(); new_project(0); wait_ms(200);
    for (int bpm = 60; bpm <= 140; bpm += 10) for (int d = 0; d < NDIV; d++) {
        seq_set_bpm(&Q, (float)bpm); dly_div = d; wait_ms(60);
        float want = rate_hz * 60.0f / Q.bpm * (float)DIV[d].b24 / 24.0f, r = want / S.dly_time.tgt;
        EXPECT(S.dly_time.tgt < 32767.0f && (fabsf(r - 1.0f) < 0.001f || fabsf(r - 2.0f) < 0.001f || fabsf(r - 4.0f) < 0.001f), "%d BPM, %s: %.0f frames, %.0f wanted", bpm, DIV[d].name, S.dly_time.tgt, want);
    }
    /* the time shown is the one played; KNOB 1 passes over the times that do not fit, and past them PING */
    seq_set_bpm(&Q, 120.0f); dly_div = 8; S.dly_pp = 0; EXPECT(dly_real() == 6, "120 BPM, 1/4.: %d shown, 1/8. played", dly_real());
    dly_turn(1); EXPECT(!S.dly_pp && dly_div == 7, "past 1/8.: %d %d", S.dly_pp, dly_div); dly_turn(1); EXPECT(S.dly_pp == 1 && dly_div == 0, "past 1/4, 1/4. too long: %d %d", S.dly_pp, dly_div); dly_turn(-1); EXPECT(!S.dly_pp && dly_div == 7, "back: %d %d", S.dly_pp, dly_div);
    seq_set_bpm(&Q, 30.0f); dly_div = 8; EXPECT(dly_real() == -1, "30 BPM, 1/4.: %d", dly_real()); dly_turn(9); EXPECT(dly_frames(DIV[dly_div].b24) <= DLY_MAX, "30 BPM: %s", DIV[dly_div].name); S.dly_pp = 0;
    dly_div = 4; seq_set_bpm(&Q, 120.0f); wait_ms(100); snd_punch(&S, PK_ECHO); wait_ms(300); float e = S.dly_time.tgt;
    seq_set_bpm(&Q, 90.0f); wait_ms(300); EXPECT(S.dly_time.tgt == e, "ECHO held: its time changed (%.0f, %.0f)", e, S.dly_time.tgt);
    snd_punch(&S, -1); wait_ms(300); float want = rate_hz * 60.0f / 90.0f * 0.5f;
    EXPECT(fabsf(S.dly_time.tgt - want) < 2.0f, "ECHO let go: %.0f frames, %.0f wanted", S.dly_time.tgt, want);
}
/* HALO's two split keyboards: OMNI, a scenario of its own (the
 * chords, the white keys, HOLD, the pages, MIDI, the pads, REC); OMNI against SPLIT (omnisplit); the banks and AUTO (omniauto) */
static int seq_has(int t, int n) { const seq_pat *p = &Q.t[t].pat[Q.t[t].cur]; for (int i = 0; i < p->n; i++) if (p->ev[i].note == n) return 1; return 0; }
static int om_heard(void) { int n = held_on(1); for (int k = 0; k < 27; k++) n += key_trk[k] == 1 ? key_nn[k] : 0; for (int e = 0; e < lo_n; e++) n += lo[e].arp ? 0 : lo[e].nn; return n; }   /* HALO's notes held now */
static int low_voices(void) { int n = 0; for (int i = 0; i < GB_NVOICE; i++) n += S.v[i].state == V_ON && S.v[i].track == 1 && S.v[i].owner == GB_OWN_LOW; return n; }   /* the low part's voices that sound */
static int pg_btn(int pg) { int at, g = grp_at(pg, trk, &at); return g < 0 ? -1 : GRPS[g].btn; }   /* (the button a page is under) */
static int to_page(int pg) { open_pg(B_SEL, pg); return sticky == pg; }
static void sel_oct(int up) { press(B_SEL); wait_ms(100); tap(up ? B_OCTU : B_OCTD); release(B_SEL); wait_ms(200); }
#define pad15(n) do { trs3(0x9E, (uint8_t)(n), 100); trs3(0x8E, (uint8_t)(n), 0); } while (0)
static void sc_omni(void)
{
    boot_wait(); new_project(0); wait_ms(1500);
    turn(ENC_ALGORITHM, 1); wait_ms(200); EXPECT(trk == 1, "HALO not chosen");
    harm[1].scale = 1;                                    /* C major */
    /* one gesture: SEL held, OCT+; its page opens; again: off, and the page left comes back */
    int o0 = oct, p0 = sticky; sel_oct(1); EXPECT(om[OMV_MODE] == OM_OMNI && oct == o0 && sticky == PG_OMNI, "SEL + OCT+: mode %d, octave %d, page %d", om[OMV_MODE], oct, sticky); SAID("OMNI · BLACK CHORDS · WHITE NOTES");
    sel_oct(1); EXPECT(!om[OMV_MODE] && sticky == p0, "again: mode %d, page %d (left %d)", om[OMV_MODE], sticky, p0); SAID("OMNI OFF"); sel_oct(1); shot("omni-said"); wait_ms(2500); shot("omni-page");
    /* C on G#3: its bass and three notes; every white key one note, over the chord, which none of them ever cuts */
    keydown(3); EXPECT(om_heard() == 4 && om_root == 0 && low_voices() == 4, "C: %d notes, root %d", om_heard(), om_root);
    { char b[16]; om_label(b); EXPECT(!strcmp(b, "C"), "named %s", b); }
    int last = 0; for (int w = 0; w < 16; w++) {
        int k = white_key[w]; keydown(k); EXPECT(key_nn[k] == 1 && key_notes[k][0] == omni_string(0, OC_MAJ, 53 + k, OMNI_FM1, 0) && key_notes[k][0] > last, "white key %d: %d notes, %d (after %d)", w + 1, key_nn[k], key_notes[k][0], last);
        last = key_notes[k][0]; EXPECT(low_voices() == 4, "white key %d: the chord cut (%d voices)", w + 1, low_voices()); keyup(k); }
    EXPECT(om_heard() <= 4 + OM_NRING, "a strum: %d notes held", om_heard()); shot("omni-strum"); wait_ms(3500); EXPECT(om_heard() == 4 && low_voices() == 4, "after the strum: %d", om_heard());
    keydown(7); EXPECT(om_heard() == 5, "a string: %d notes", om_heard()); wait_ms(120); shot("omni");
    keyup(7); EXPECT(om_heard() == 5, "the string cut short"); wait_ms(2200); EXPECT(om_heard() == 4, "SUS: still %d notes after 2.2 s", om_heard());
    keyup(3); EXPECT(om_heard() == 0, "the chord left on (%d)", om_heard());
    keydown(3); keydown(8); keyup(8); EXPECT(om_heard() == 4, "a second chord let go, the first key down: %d", om_heard()); keyup(3); EXPECT(!om_heard(), "both let go: %d", om_heard());
    /* ENV, LFO held: minor, 7th; let go: no page opened; tapped alone: their pages */
    press(B_ENV); keydown(3); EXPECT(om_type == OC_MIN, "ENV: type %d", om_type); keyup(3); release(B_ENV); wait_ms(100); EXPECT(sticky == PG_OMNI, "ENV opened a page");
    press(B_ENV); press(B_LFO); keydown(3); EXPECT(om_type == OC_MIN7, "ENV LFO: type %d", om_type); keyup(3); release(B_ENV); release(B_LFO); wait_ms(100); EXPECT(sticky == PG_OMNI, "ENV LFO opened a page");
    tap(B_ENV); wait_ms(200); EXPECT(sticky == PG_HADSR, "ENV alone: not its page"); tap(B_HOME); wait_ms(100);
    EXPECT(to_page(PG_OMNI), "OMNI not reached (%d)", sticky);
    /* HOLD: the chord stays, another replaces it, the same again stops it */
    turn(ENC_KNOB3, 1); EXPECT(om[OMV_HOLD] && !om[SPV_HOLD] && !om[OMV_AUTO], "HOLD: %d", om[OMV_HOLD]); tapkey(3); EXPECT(om_heard() == 4, "HOLD: %d notes", om_heard()); tapkey(8); EXPECT(om_heard() == 4 && om_root == 2 && om_type == OC_MIN, "HOLD, Dm: %d notes", om_heard());
    tapkey(8); EXPECT(!om_heard(), "the same button again: %d notes", om_heard());
    /* KEY, SCALE, PITCH turned: the chord held moves with them */
    tapkey(3); harm[1].root = 2; wait_ms(60); EXPECT(om_root == 2 && om_heard() == 4 && lo[0].n[0] == 38, "KEY D: root %d, bass %d", om_root, lo[0].n[0]); harm[1].root = 0; harm[1].transpose = 5; wait_ms(60); EXPECT(om_heard() == 4 && lo[0].n[0] == 41, "PITCH +5: bass %d", lo[0].n[0]); harm[1].transpose = 0; wait_ms(60); tapkey(3); EXPECT(!om_heard(), "left on: %d", om_heard());
    /* page 2: STRING FOLLOW: a string sounding goes to the new chord; ACID FOLLOW */
    EXPECT(to_page(PG_OMNI2), "OMNI 2 not reached"); turn(ENC_KNOB2, 1); tapkey(3); keydown(9); int s0 = key_notes[9][0]; tapkey(8); EXPECT(key_notes[9][0] != s0 && key_notes[9][0] == omni_string(2, OC_MIN, 62, OMNI_FM1, 0), "FOLLOW: the string stayed on %d", s0); keyup(9); shot("omni-2"); turn(ENC_KNOB2, -1); wait_ms(1800);
    /* the chord goes on under another track; its keys play ACID, its SEL is its own */
    turn(ENC_ALGORITHM, 1); wait_ms(100); tapkey(3); EXPECT(trk == 2 && om_heard() == 4 && om_root == 2, "ACID's keys touched the chord"); wait_ms(100); EXPECT(V.om < 2 && sticky == PG_SEL, "ACID shows HALO's OMNI (page %d)", sticky); turn(ENC_ALGORITHM, -1); wait_ms(100); EXPECT(sticky == PG_OMNI2, "back on HALO: page %d", sticky);
    /* page 3: the last button's chord changed: ROOT, TYPE */
    EXPECT(to_page(PG_OMNI3), "OMNI 3 not reached"); turn(ENC_KNOB1, 2); EXPECT(omni_ch(om, 3) == OMNI_CH(2, OC_MIN) && om_root == 2, "a fixed bank written on"); SAID("FIXED BANK · KNOB 4 COPIES IT"); wait_ms(100); shot("omni-3-fixed");
    { uint8_t u0[OMNI_BTN]; memcpy(u0, om + OMV_PADS, sizeof u0); om[OMV_BANK] = 3; om[OMV_PADS + 5] = u0[5] = 7;   /* USER as it was, back while the copy is untouched */
      turn(ENC_KNOB4, 1); EXPECT(om[OMV_BANK] == omni_user() && om[OMV_UBASE] == 3 && om[OMV_PADS + 5] != 7, "COPY: bank %d", om[OMV_BANK]); SAID("SOUL COPIED TO USER");
      turn(ENC_KNOB4, -1); EXPECT(om[OMV_BANK] == 3 && !om[OMV_UBASE] && !memcmp(u0, om + OMV_PADS, sizeof u0), "UNDO: bank %d", om[OMV_BANK]); SAID("USER AS BEFORE"); om[OMV_BANK] = 0; }
    turn(ENC_KNOB4, 1); SAID("CLASSIC COPIED TO USER"); wait_ms(2500); shot("omni-3-copied");
    turn(ENC_KNOB1, 2); turn(ENC_KNOB2, 1); EXPECT(om[OMV_PADS + 3] == OMNI_CH(4, OC_SUS2) && om_heard() == 4 && om_root == 4, "the button: %d, %d notes", om[OMV_PADS + 3], om_heard()); wait_ms(200); shot("omni-3");
    turn(ENC_KNOB4, -1); EXPECT(om[OMV_BANK] == omni_user() && om[OMV_PADS + 3] == OMNI_CH(4, OC_SUS2), "USER written on, then lost"); turn(ENC_KNOB2, -1);
    /* ACID's sequence over E minor; its notes end with it */
    EXPECT(to_page(PG_OMNI2), "OMNI 2 not reached"); turn(ENC_KNOB4, 1); wait_ms(100); EXPECT(om[OMV_ACID] == AF_FOLLOW && om_sh[0] == -1 && !om_sh[4] && om_sh[9] == -2, "ACID on E minor: C + %d, E + %d, A + %d", om_sh[0], om_sh[4], om_sh[9]); turn(ENC_KNOB4, 1); EXPECT(om[OMV_ACID] == AF_ROOT && om_sh[0] == 4 && om_sh[4] == 3, "ACID over E: C + %d, E + %d", om_sh[0], om_sh[4]);
    for (int st = 0; st < 16; st += 2) seq_step_toggle(&Q, 2, st, 36, 100);
    tap(B_PLAY); wait_ms(1500); tapkey(1); wait_ms(1200); tapkey(1); tap(B_PLAY); wait_ms(700); EXPECT(!held_on(2) && !om_heard(), "ACID: %d notes left on, HALO %d", held_on(2), om_heard());
    EXPECT(!ac_n, "%d of ACID's notes still in the list", ac_n);
    seq_clear(&Q, 2); turn(ENC_KNOB4, -2);
    /* a MIDI keyboard counts from its C: its first black key is the first chord, its C the first white note */
    trs3(0x9B, 51, 100); trs3(0x8B, 51, 0); EXPECT(om_heard() == 4 && om_root == 0, "MIDI: the C button (%d notes, root %d)", om_heard(), om_root);
    trs3(0x9B, 48, 100); EXPECT(om_heard() == 5 && held_on(1) == 1, "MIDI: a string"); for (int i = 0; i < MH; i++) if (mh[i].on && mh[i].trk == 1) EXPECT(mh[i].note == omni_string(0, OC_MAJ, 53, OMNI_FM1, 0), "MIDI: its C plays %d", mh[i].note);
    trs3(0x8B, 48, 0); wait_ms(2300); EXPECT(om_heard() == 4, "MIDI: the string rings on (%d)", om_heard());
    pad15(114); EXPECT(om_root == 7 && om_heard() == 4, "pad 3: not G"); pad15(114); EXPECT(!om_heard(), "pad 3 again: %d", om_heard());
    /* STRUM: the chord's notes one after the other; let go before its end: none left on */
    { om_set(OMV_SMODE, SM_UP); om_set(OMV_SSTR, 4); keydown(3); int n1 = low_voices(); wait_ms(500); EXPECT(n1 < 4 && low_voices() == 4, "STRUM: %d voices at once, then %d", n1, low_voices()); keyup(3); tapkey(3); turn(ENC_ALGORITHM, 0); keydown(8); keyup(8); wait_ms(700); tapkey(8); wait_ms(600); EXPECT(!low_voices(), "STRUM: %d left on", low_voices()); om_set(OMV_SMODE, 0); }
    /* recorded as plain notes */
    om_set(OMV_HOLD, 0); seq_clear(&Q, 1); seq_clear(&Q, 2); seq_step_toggle(&Q, 3, 0, 0, 100);
    tap(B_REC); wait_ms(100); tap(B_PLAY); wait_ms(300); keydown(3); wait_ms(200); keydown(7); wait_ms(200); keyup(7); keyup(3); wait_ms(2500); tap(B_PLAY); wait_ms(400);
    EXPECT(seq_has(1, 36) && seq_has(1, 55) && seq_has(1, 60) && seq_has(1, 64) && seq_has(1, omni_string(0, OC_MAJ, 60, OMNI_FM1, 0)), "REC: %d notes, not the chord and its string", Q.t[1].pat[Q.t[1].cur].n);
    EXPECT(!om_heard(), "left on after REC: %d", om_heard());
    check_project_roundtrip("OMNI");
    { uint8_t k[OMNI_BYTES]; memcpy(k, om, sizeof k); save_project(1); wait_ms(3000); omni_default(om); load_project(); wait_ms(1500); EXPECT(!memcmp(k, om, sizeof k), "OMNI not kept with the project"); }
    new_project(0); EXPECT(!om[OMV_MODE], "NEW: OMNI still on");
    /* a controller's pads 120-127: the modes and their settings, from another track */
    wait_ms(300); turn(ENC_ALGORITHM, 1); pad15(122); EXPECT(trk == 1 && !om[OMV_MODE], "HOLD with no mode: track %d mode %d", trk, om[OMV_MODE]); SAID("OMNI OR SPLIT FIRST");
    pad15(120); EXPECT(om[OMV_MODE] == OM_OMNI, "pad OMNI: %d", om[OMV_MODE]); SAID("OMNI · BLACK CHORDS · WHITE NOTES");
    pad15(122); EXPECT(om[OMV_HOLD], "pad HOLD"); SAID("HOLD ON"); wait_ms(100); shot("omni-pads");
    { int c0 = omni_ch(om, 1); trs3(0x9E, 123, 100); SAID("MINOR"); keydown(3); keyup(3); EXPECT(om_type == OC_MIN, "MINOR held: %d", om_type);
      trs3(0x9E, 124, 100); SAID("MINOR 7TH"); keydown(3); keyup(3); EXPECT(om_type == OC_MIN7, "m7: %d", om_type); trs3(0x8E, 123, 0); pad15(115); EXPECT(om_type == OC_7, "7TH, a chord pad: %d", om_type);
      trs3(0x8E, 124, 0); keydown(3); keyup(3); EXPECT(om_type == c0 / 12 && omni_ch(om, 1) == c0 && om_heard() == 4, "let go: %d, %d notes", om_type, om_heard()); }
    pad15(126); SAID("HARP UP"); EXPECT(om[OMV_HMODE] == AM_UP && om_heard() == 4, "HARP: %d", om[OMV_HMODE]); pad15(126); SAID("HARP OFF"); arpc[1].mode = AM_UP; wait_ms(400); EXPECT(A.n == 4 && lo_n == 1, "the chord held goes to the ARP: %d", A.n); pad15(126); SAID("ARP OFF"); wait_ms(300); EXPECT(!A.n && om_heard() == 4, "ARP off: %d in it, %d heard", A.n, om_heard());
    pad15(125); EXPECT(om[OMV_AUTO] == OA_1, "AUTO"); SAID("AUTO 1BAR"); pad15(125); EXPECT(!om[OMV_AUTO], "AUTO off"); SAID("AUTO OFF"); pad15(127); EXPECT(om[OMV_ACID] && !om[SPV_ACID], "ACID"); SAID("ACID FOLLOW"); pad15(127); SAID("ACID FREE");
    /* the MiniLab's big knob: SELECT (the families, the tempo on HOME), OMNI's BANK and the sound left alone; with Shift PRESETS (the pages, the sound on HOME) */
#define BIG(cc, x) do { trs3(0xB0, (cc), (x)); wait_ms(100); } while (0)
    { int p1 = preset_of[1], b0 = om[OMV_BANK], bpm = (int)Q.bpm; wait_ms(300); EXPECT(sticky == PG_OMNI, "page %d", sticky);
      BIG(114, 65); EXPECT(sticky == PG_GLISS, "the big knob: page %d", sticky); shot("omni-knob"); BIG(114, 63); EXPECT(sticky == PG_OMNI, "back: page %d", sticky);
      BIG(112, 65); EXPECT(sticky == PG_OMNI2, "with Shift: page %d", sticky); BIG(112, 63); EXPECT(sticky == PG_OMNI, "back: page %d", sticky);
      tap(B_EDIT); wait_ms(200); int s0 = sticky; BIG(114, 65); EXPECT(sticky != s0 && pg_btn(sticky) == pg_btn(s0), "EDIT: page %d", sticky); BIG(114, 63); EXPECT(sticky == s0, "EDIT, back: page %d", sticky);
      EXPECT(om[OMV_BANK] == b0 && preset_of[1] == p1 && (int)Q.bpm == bpm && om_heard() == 4, "the pages moved more: bank %d, sound %d, %d notes", om[OMV_BANK], preset_of[1], om_heard());
      tap(B_HOME); wait_ms(200); BIG(112, 65); EXPECT(om[OMV_BANK] == b0 && preset_of[1] != p1 && sticky == PG_SND, "HOME, Shift: the sound %d, bank %d, page %d", preset_of[1], om[OMV_BANK], sticky);
      tap(B_HOME); wait_ms(200); BIG(114, 65); EXPECT((int)Q.bpm > bpm, "HOME: the tempo, as SELECT"); tempo((float)bpm); wait_ms(100);
      tap(B_EDIT); wait_ms(200); s0 = sticky; BIG(114, 1); EXPECT(sticky != s0, "1, one up: page %d", sticky); BIG(114, 127); EXPECT(sticky == s0, "127, one down: page %d", sticky); tap(B_HOME); wait_ms(200); }   /* (last: from here 65 is one down) */
#undef BIG
    pad15(120); EXPECT(!om[OMV_MODE] && !om_heard(), "OMNI again: %d, %d left on", om[OMV_MODE], om_heard()); SAID("OMNI OFF");
    trs3(0x9E, 112, 100); EXPECT(held_on(1) == 3, "off: the chord pads as before, %d", held_on(1)); trs3(0x8E, 112, 0); EXPECT(!held_on(1), "chord left on");
}
/* SPLIT, then the two modes one after the other: nothing of one in the other (notes, settings, pages, sounds left on) */
static int pages_of(int *l) { int n = 0; for (unsigned i = 0; i < sizeof GRP_SEL; i++) if (pg_shown(GRP_SEL[i])) l[n++] = GRP_SEL[i]; return n; }
static void sc_omnisplit(void)
{
    int l[10], n;
    boot_wait(); new_project(0); wait_ms(1500); turn(ENC_ALGORITHM, 1); wait_ms(200);
    for (int k = 0; k < 4; k++) if (k != 1) for (int o = 0; o < 2; o++) {   /* SEL + OCT from another track: HALO with that keyboard, no octave moved; again from there, still on */
        for (int g = 0; g < 2; g++) { tap(B_HOME); select_track(k); wait_ms(60); int o0 = oct; sel_oct(o); EXPECT(trk == 1 && oct == o0 && om[OMV_MODE] == (o ? OM_OMNI : OM_SPLIT) && sticky == (o ? PG_OMNI : PG_SPLIT), "SEL + OCT from %s: track %d, mode %d, page %d", TRK_NAME[k], trk, om[OMV_MODE], sticky); }
        sel_oct(o); EXPECT(!om[OMV_MODE], "off again: %d", om[OMV_MODE]);
    }
    /* REC armed on a page: its screen takes the knobs; the page's button gives them back, REC still armed */
    tap(B_SEL); go_page(PG_OMNI); wait_ms(60); tap(B_REC); wait_ms(100); EXPECT(recording_armed && armed_page == PG_OMNI, "REC not armed on OMNI");
    tap(B_SEL); wait_ms(60); EXPECT(recording_armed && sticky == PG_OMNI && armed_page < 0, "SEL under REC: page %d, armed on %d", sticky, armed_page);
    { int s0 = preset_of[1]; turn(ENC_PRESETS, 1); wait_ms(60); EXPECT(sticky == PG_SPLIT && preset_of[1] == s0, "PRESETS under REC: page %d", sticky); turn(ENC_PRESETS, -1); wait_ms(60); }
    tap(B_REC); wait_ms(60); EXPECT(!recording_armed, "REC not let go");
    tap(B_HOME); wait_ms(60);
    n = pages_of(l); EXPECT(n == 4 && l[2] == PG_OMNI && l[3] == PG_SPLIT, "both off: %d pages", n);
    EXPECT(to_page(PG_SPLIT), "SPLIT not reached"); wait_ms(100); shot("split-off"); EXPECT(to_page(PG_OMNI), "OMNI not reached"); wait_ms(100); shot("omni-off");
    int o0 = oct; sel_oct(0); EXPECT(om[OMV_MODE] == OM_SPLIT && oct == o0 && sticky == PG_SPLIT, "SEL + OCT-: %d, octave %d, page %d", om[OMV_MODE], oct, sticky); SAID("SPLIT · BASS LEFT · MELODY RIGHT");
    shot("split-said"); n = pages_of(l); EXPECT(n == 5 && l[2] == PG_OMNI && l[3] == PG_SPLIT && l[4] == PG_SPLIT2, "SPLIT on: %d pages, %d %d", n, l[2], l[3]);
    EXPECT(to_page(PG_OMNI), "OMNI not reached with SPLIT on"); wait_ms(100); shot("omni-split-on"); turn(ENC_KNOB1, -1); EXPECT(om[OMV_MODE] == OM_SPLIT, "OMNI's KNOB 1 to the left: mode %d", om[OMV_MODE]);
    turn(ENC_KNOB1, 1); EXPECT(om[OMV_MODE] == OM_OMNI && sticky == PG_OMNI, "OMNI's KNOB 1: mode %d, page %d", om[OMV_MODE], sticky); shot("omni-from-split");
    EXPECT(to_page(PG_SPLIT), "SPLIT not reached with OMNI on"); turn(ENC_KNOB1, 1); EXPECT(om[OMV_MODE] == OM_SPLIT && sticky == PG_SPLIT, "SPLIT's KNOB 1: mode %d, page %d", om[OMV_MODE], sticky);
    turn(ENC_KNOB2, 1); EXPECT(om[SPV_HOLD] && !om[OMV_HOLD], "SPLIT's HOLD: %d %d", om[SPV_HOLD], om[OMV_HOLD]);
    keydown(4); EXPECT(om_heard() == 1 && om_root == 9 && lo[0].n[0] == 45, "A2: %d", lo[0].n[0]); keyup(4); EXPECT(om_heard() == 1, "HOLD");
    keydown(7); EXPECT(key_nn[7] == 1 && key_notes[7][0] == 57, "WHITE: C4 plays %d", key_notes[7][0]); keyup(7); tapkey(8); EXPECT(!key_nn[8] && om_heard() == 1, "a black key on WHITE");
    keydown(3); EXPECT(om_heard() == 1 && lo[0].nn == 1, "SPLIT, a black key: %d notes", om_heard()); keyup(3);   /* (OMNI's chord button) */
    keydown(0); keydown(4); keydown(6); EXPECT(om_heard() == 3, "three low notes: %d", om_heard()); keyup(0); keyup(4); keyup(6); EXPECT(om_heard() == 3 && om_root == 5, "held: %d, root %d", om_heard(), om_root);
    { char b[16]; om_label(b); EXPECT(!strcmp(b, "F"), "F A B: %s", b); } wait_ms(200); shot("split");
    keydown(4); keyup(4); EXPECT(om_heard() == 1, "a new low note: %d", om_heard());
    turn(ENC_KNOB4, -1); EXPECT(om[SPV_FOLLOW] == OF_SNAP, "FOLLOW: %d", om[SPV_FOLLOW]); turn(ENC_KNOB4, 1);
    press(B_SEL); wait_ms(100); tapkey(12); trs3(0x9B, 67, 100); trs3(0x8B, 67, 0); release(B_SEL); wait_ms(100);
    EXPECT(om[SPV_POINT] == 65 && om[SPV_XPOINT] == 67, "the points %d %d", om[SPV_POINT], om[SPV_XPOINT]);
    trs3(0x9B, 64, 100); trs3(0x8B, 64, 0); EXPECT(om_root == 4 && om_heard() == 1, "MIDI low: root %d", om_root);
    EXPECT(to_page(PG_SPLIT2), "SPLIT 2 not reached"); turn(ENC_KNOB2, 1); keydown(2); EXPECT(om_heard() == 3, "EPIC: %d", om_heard()); keyup(2); trs3(0x9B, 72, 100); EXPECT(om_heard() == 6, "EPIC, MIDI: %d", om_heard()); trs3(0x8B, 72, 0); EXPECT(om_heard() == 3, "EPIC, MIDI, off: %d", om_heard()); wait_ms(100); shot("split-2");
    trs3(0x9E, 112, 100); EXPECT(om_heard() == 3 && lo[0].src == OM_SRC_PADS, "a pad's chord: %d", om_heard()); trs3(0x8E, 112, 0);
    trs3(0xBB, 123, 0); EXPECT(!om_heard(), "ALL NOTES OFF: %d", om_heard());
    /* the arpeggiator takes the low part, the melody free */
    turn(ENC_KNOB2, -1); arpc[1].mode = 1; keydown(0); keydown(4); keydown(14); wait_ms(600); EXPECT(A.n == 2 && key_nn[14] == 1 && !((key_arp >> 14) & 1), "ARP: %d notes", A.n); keyup(0); keyup(4); keyup(14); wait_ms(300); EXPECT(A.n == 2, "ARP, HOLD: %d", A.n);
    /* straight to OMNI, the low part held in the ARP: all of it ends, SPLIT's settings stay SPLIT's */
    uint8_t sp[OMNI_BYTES]; memcpy(sp, om, sizeof sp); sel_oct(1); EXPECT(om[OMV_MODE] == OM_OMNI && !om_heard() && !A.n && sticky == PG_OMNI, "SPLIT to OMNI: %d notes, %d in the ARP, page %d", om_heard(), A.n, sticky); arpc[1].mode = 0; wait_ms(300); EXPECT(!A.n && !lo_n, "ARP left on");
    n = pages_of(l); EXPECT(n == 9 && l[2] == PG_OMNI && l[3] == PG_OMNI2 && l[5] == PG_GLISS && l[7] == PG_STRUM2, "OMNI on: %d pages", n);
    EXPECT(!memcmp(sp + 1, om + 1, sizeof sp - 1), "the change of mode changed a setting");
    keydown(3); EXPECT(om_heard() == 4, "OMNI's chord: %d", om_heard()); keydown(4); EXPECT(key_nn[4] == 1 && om_heard() == 5, "a white key, SPLIT's low side: %d", key_nn[4]); keyup(4); keyup(3); wait_ms(2500); EXPECT(!om_heard(), "SPLIT's HOLD holds OMNI's chord: %d", om_heard());
    turn(ENC_KNOB3, 1); om_set(OMV_LEVEL, 40); om_set(OMV_ACID, 1); om_set(OMV_SUS, 20); om_set(OMV_BANK, 3); EXPECT(!memcmp(sp + SPV_HOLD, om + SPV_HOLD, SPV_ACID - SPV_HOLD + 1), "OMNI's settings changed SPLIT's");
    press(B_SEL); wait_ms(100); tapkey(14); release(B_SEL); EXPECT(om[SPV_POINT] == 65, "SEL + a key on OMNI moved SPLIT's point");
    /* and back with the chord held, a finger on a key: nothing left, no note of the other mode */
    tapkey(3); keydown(7); EXPECT(om_heard() == 5, "OMNI, held: %d", om_heard()); memcpy(sp, om, sizeof sp); sel_oct(0); EXPECT(om[OMV_MODE] == OM_SPLIT && !om_heard(), "OMNI to SPLIT: %d left on", om_heard()); keyup(7); EXPECT(!memcmp(sp + 1, om + 1, sizeof sp - 1) && !om_heard(), "a setting changed");
    keydown(3); EXPECT(om_heard() == 1, "SPLIT after OMNI, a black key: %d notes", om_heard()); keyup(3); sel_oct(0); EXPECT(!om[OMV_MODE] && !om_heard(), "SPLIT off: %d", om_heard()); SAID("SPLIT OFF");
    keydown(3); EXPECT(om_heard() == 1 && key_nn[3] == 1 && !lo_n, "both off: %d", om_heard()); keyup(3); EXPECT(!om_heard(), "both off, let go: %d", om_heard());
    /* by the pads, from one to the other */
    pad15(121); EXPECT(om[OMV_MODE] == OM_SPLIT, "pad SPLIT: %d", om[OMV_MODE]); SAID("SPLIT · BASS LEFT · MELODY RIGHT");
    { int d0 = om[SPV_DROP], e0 = om[SPV_EPIC], f0 = om[SPV_FOLLOW]; pad15(123); EXPECT(om[SPV_DROP] == ((d0 + 1) & 3), "DROP"); pad15(124); EXPECT(om[SPV_EPIC] == !e0, "EPIC"); pad15(125); EXPECT(om[SPV_FOLLOW] == (f0 + 1) % OF_N, "FOLLOW"); wait_ms(100); shot("split-pads"); }
    keydown(2); EXPECT(om_heard() >= 1, "SPLIT: nothing heard"); pad15(120); EXPECT(om[OMV_MODE] == OM_OMNI && !om_heard(), "pad OMNI on SPLIT: %d left on", om_heard()); keyup(2); pad15(120); EXPECT(!om[OMV_MODE] && !om_heard(), "off: %d", om_heard());
    /* a page of one opened, the other turned on by its pad: its own page */
    sel_oct(1); EXPECT(to_page(PG_OMNI3), "OMNI 3 not reached"); pad15(121); EXPECT(sticky == PG_SPLIT, "SPLIT by its pad: page %d", sticky); pad15(121);
    check_project_roundtrip("SPLIT");
}
/* ACID over OMNI's chords (OMNI 2's ACID, FOLLOW then ROOT): whatever plays it (the clip, a key held, RIFF, MIDI), under AUTO, the keys, the clip's
 * chords, bank after bank, every 5 ms the note heard is one a bass plays under the chord; a chord changes under it: it goes with it, nothing left on */
static int ob_bad, ob_n; static uint32_t ob_t; static int ob_r = -1, ob_ty;
static void ob_look(int ms, const char *who)
{
    for (int i = 0; i < ms; i += 5) {
        wait_ms(5);
        if (om_root != ob_r || om_type != ob_ty) { ob_r = om_root; ob_ty = om_type; ob_t = time_ticks(); }
        if (time_ticks() - ob_t < 40000u * lsb) continue;     /* (a slide's time) */
        for (int q = 0; q < GB_NVOICE; q++) if (S.v[q].state == V_ON && S.v[q].track == 2) {
            int x = (S.v[q].note - om_out(om_root) + 120) % 12; ob_n++;
            if (omni_bass(om_type, x) && !ob_bad++) printf("[%8.3f]    %s, %s: ACID %d over %s %s at %u\n", tw_s(), who, omni_bank_name(om[OMV_BANK]), S.v[q].note, harm_note_name[om_root], omni_type_name[om_type], (unsigned)Q.tick);
        }
    }
}
static void sc_omnibass(void)
{
    static const uint8_t SC[3] = { 1, 2, 0 }, BK[8] = { 0, 4, 6, 8, 18, 30, 38, 43 }, K[8] = { 3, 5, 8, 10, 13, 15, 17, 1 };
    static const char *const WHO[4] = { "the clip", "a key", "RIFF", "MIDI" };
    boot_wait(); new_project(0); wait_ms(1200); turn(ENC_ALGORITHM, 1); wait_ms(100); sel_oct(1); seq_set_bpm(&Q, 240.0f); om_set(OMV_LOOP, 2);
    int all = 0;
    for (int go = 0; go < 24; go++) {                         /* who plays ACID, who plays the chords, FOLLOW or ROOT */
        int who = go & 3, way = (go >> 2) % 3, b0 = ob_bad, n0 = ob_n, sc = SC[(go + way) % 3], b = BK[go % 8]; seq_clear(&Q, 1); seq_clear(&Q, 2);
        om_set(OMV_ACID, go < 12 ? AF_FOLLOW : AF_ROOT); harm[1].scale = (uint8_t)sc; harm[1].root = (uint8_t)(go % 5 * 2); om_set(OMV_BANK, b); wait_ms(50);
        int k = 36 + harm[1].root; seq_set_len(&Q, 2, 32);
        if (!who) {                                           /* every note there is, one held over the bar, one struck a little before it */
            for (int i = 0; i < 11; i++) seq_add(&Q, 2, (uint32_t)i * SEQ_TPS, 90, k + i, 100);
            seq_add(&Q, 2, 12 * SEQ_TPS, 8 * SEQ_TPS, k + 11, 100); seq_add(&Q, 2, 22 * SEQ_TPS, 200, k + 6, 127); seq_add(&Q, 2, 32 * SEQ_TPS - 30, 200, k + 1, 100);
        }
        om_set(OMV_AUTO, way ? OA_OFF : OA_1); om_set(OMV_HOLD, way == 1);
        if (way == 2) { seq_set_len(&Q, 1, 128); for (int i = 0; i < 8; i++) { int r, ty; uint8_t c[5]; om_chord(i, &r, &ty); int m = om_chord_notes((om_tonic() + r) % 12, ty, c); for (int j = 0; j < m; j++) seq_add(&Q, 1, (uint32_t)i * SEQ_BAR, SEQ_BAR - 8, c[j], 100); } }
        else tapkey(1);
        tap(B_PLAY); wait_ms(60); gb_owner o = GB_OWNER(who == 3 ? OWN_MIDI : OWN_KEY, 0); int n = k + 13 + go % 11;
        if (who == 1 || who == 3) { play_on(o, 2, n, 0.8f); play_on(o, 2, n + 1, 0.8f); }
        if (who == 2) { arpc[2].mode = AM_UPDN; arpc[2].rate = 5; rf[RF_NOTES] = (uint8_t)(go / 4 * 2); riff_add(n, 100); }
        if (way == 1) for (int i = 0; i < 4; i++) { ob_look(700, WHO[who]); tapkey(K[(i + go) % 8]); }
        else ob_look(3300, WHO[who]);
        if (who == 1 || who == 3) { play_off(o, 2, n + 1); ob_look(100, "the key under it"); play_off(o, 2, n); }
        if (who == 2) { riff_remove(n); wait_ms(50); arpc[2].mode = AM_OFF; }
        tap(B_PLAY); wait_ms(100); if (lo_n) om_stop(); wait_ms(200); EXPECT(!held_on(2) && !ac_n && !S.trk[2].mono_n, "%s: ACID left on, %d in the list", WHO[who], ac_n);
        EXPECT(ob_bad == b0 && ob_n - n0 > 150, "%s, chords by %s, %s: %d wrong of %d", WHO[who], way ? way == 1 ? "hand" : "the clip" : "AUTO", go < 12 ? "FOLLOW" : "ROOT", ob_bad - b0, ob_n - n0); all += ob_n - n0;
    }
    printf("[%8.3f]    %d looks, %d wrong\n", tw_s(), all, ob_bad);
}
/* the banks of progressions, AUTO: in time, recorded on the grid, followed by ACID; the clip then leads the white keys */
static void sc_omniauto(void)
{
    boot_wait(); new_project(0); wait_ms(1500); turn(ENC_ALGORITHM, 1); wait_ms(200); harm[1].scale = 1; sel_oct(1); seq_set_bpm(&Q, 120.0f);
    /* BANK turned while a chord is held: its own chord there, heard at once */
    turn(ENC_KNOB3, 1); tapkey(1); for (int g = 0, j = 0; g < omni_groups(); j + 1 < omni_group_size(g) ? j++ : (g++, j = 0)) {   /* GROUP, then BANK in it */
        char nm[24]; int b = omni_group_bank(g, j); if (!b) continue; turn(j ? ENC_KNOB2 : ENC_KNOB1, 1); int r = (om_tonic() + omni_ch(om, 0) % 12) % 12; EXPECT(om[OMV_BANK] == b && om_heard() == 4 && om_root == r && om_type == omni_ch(om, 0) / 12 && low_voices() == 4, "bank %s: %d notes, root %d", omni_bank_name(b), om_heard(), om_root);
        wait_ms(b == 4 || b == 9 ? 2500 : 100); snprintf(nm, sizeof nm, "bank-%02d", b + 1); shot(nm); }
    /* a bank of a mode: over SEL's ROOT, whatever its SCALE; ACID's line follows in the mode */
    { static const char *const M[5] = { "MAJ 1", "DOR 2", "PHRY 3", "LYD 2", "LOC 4" };
      int b; om_set(OMV_ACID, AF_ROOT);
      for (int m = 0; m < 5; m++) for (int sc = 0; sc < SCALE_N; sc++) {
        for (b = 0; strcmp(omni_bank_name(b), M[m]); b++);
        harm[1].root = 6; harm[1].scale = (uint8_t)sc; om_set(OMV_BANK, b); wait_ms(20); int r = (6 + omni_ch(om, 0) % 12) % 12;
        EXPECT(om_tonic() == 6 && om_root == r && om_heard() == 4 && !((om_sh[6] + 6 - r) % 12), "%s over F#, SCALE %d: root %d, ACID F# + %d", omni_bank_name(b), sc, om_root, om_sh[6]); }
      for (int g = 5; g < 12; g++) { b = omni_group_bank(g, 1); om_set(OMV_BANK, b); wait_ms(80); char nm[24]; snprintf(nm, sizeof nm, "mode-%d", g - 4); shot(nm); }
      harm[1].root = 0; harm[1].scale = 1; om_set(OMV_ACID, 0); wait_ms(60); }
    om_set(OMV_BANK, omni_group_bank(1, 0)); turn(ENC_KNOB2, 80); EXPECT(om[OMV_BANK] == omni_group_bank(1, omni_group_size(1) - 1), "BANK out of its group: %s", omni_bank_name(om[OMV_BANK]));
    turn(ENC_KNOB1, 1); turn(ENC_KNOB1, -1); EXPECT(om[OMV_BANK] == omni_group_bank(1, omni_group_size(1) - 1) && om[OMV_MODE] == OM_OMNI, "GROUP back: %s", omni_bank_name(om[OMV_BANK]));
    turn(ENC_KNOB1, -20); turn(ENC_KNOB2, -80); EXPECT(!om[OMV_BANK] && om[OMV_MODE] == OM_OMNI && om_heard() == 4, "BANK back: %d", om[OMV_BANK]); tapkey(1); EXPECT(!om_heard(), "left on: %d", om_heard());
    /* AUTO's knob: OFF, HOLD, 1/2 BAR.. and back, the chord going on all the way, let go */
    EXPECT(om[OMV_HOLD], "HOLD"); turn(ENC_KNOB3, -1); EXPECT(!om[OMV_HOLD], "HOLD off"); turn(ENC_KNOB3, 1); tapkey(1); turn(ENC_KNOB3, 1); EXPECT(om[OMV_AUTO] == OA_HALF && !om[OMV_HOLD] && au.on && om_heard() == 4, "AUTO from HOLD: %d, %d notes", om[OMV_AUTO], om_heard());
    turn(ENC_KNOB3, 9); EXPECT(om[OMV_AUTO] == OA_4, "AUTO, its last: %d", om[OMV_AUTO]); turn(ENC_KNOB3, -4); EXPECT(!om[OMV_AUTO] && om[OMV_HOLD] && om_heard() == 4, "back to HOLD: %d, %d notes", om[OMV_AUTO], om_heard()); turn(ENC_KNOB3, -1); EXPECT(!om[OMV_HOLD] && !om_heard(), "OFF: %d notes", om_heard());
    /* stopped: a chord a bar, from the key; 1 2 3 4 1 2 3 5 */
    om_set(OMV_BANK, 1); turn(ENC_KNOB3, 3); EXPECT(om[OMV_AUTO] == OA_1, "AUTO: %d", om[OMV_AUTO]); wait_ms(100); shot("auto-0");
    uint8_t want[8]; for (int i = 0; i < 8; i++) want[i] = (uint8_t)omni_at(i);
    tapkey(1); for (int i = 0; i < 9; i++) { EXPECT(om_cur == want[i & 7] && om_heard() == 4 && low_voices() == 4, "stopped, chord %d: button %d, %d notes", i + 1, om_cur, om_heard()); if (i == 2) { wait_ms(1000); shot("auto-1"); wait_ms(1000 - 0); } else wait_ms(2000); }
    tapkey(1 + 2); wait_ms(100); EXPECT(om_cur == 1 && au.on, "another button: from there (%d)", om_cur); wait_ms(1000); tapkey(3); EXPECT(!om_heard() && !au.on, "the lit button again: %d notes", om_heard());
    /* a chord starts REC: HALO's empty clip takes the progression whole, on the bar lines; ACID over each root from its first
     * note; the loop come round, the clip plays it and AUTO leaves it the chords: four voices, never eight */
    static const uint8_t PR[8] = { 0, 7, 9, 5, 0, 7, 9, 5 };   /* POP: C G Am F, C G Am Fm */
    om_set(OMV_ACID, AF_ROOT); om_set(OMV_LOOP, 1); for (int st = 0; st < 16; st += 4) seq_step_toggle(&Q, 2, st, 36, 100);
    seq_clear(&Q, 1); seq_step_toggle(&Q, 1, 0, 60, 100); seq_step_toggle(&Q, 1, 0, 60, 100); tap(B_REC); wait_ms(100);
    keydown(1); keyup(1); EXPECT(Q.playing && Q.recording && au.on, "REC armed: the chord did not start it");
    const seq_pat *p = &Q.t[1].pat[Q.t[1].cur]; EXPECT(p->steps == 128, "the clip: %d steps", p->steps);
    int bar = -1, done = 0; while (Q.tick < 10 * SEQ_BAR + 700) {
        wait_ms(5); int b = (int)(Q.tick / SEQ_BAR); if (b == bar || Q.tick % SEQ_BAR < 16 || Q.tick % SEQ_BAR > 60) continue;   /* (ACID's note is short) */
        bar = b;
        int an = 0, hv = 0; for (int q = 0; q < GB_NVOICE; q++) if (S.v[q].state == V_ON) { if (S.v[q].track == 2) an = S.v[q].note; if (S.v[q].track == 1) hv++; }
        EXPECT(an % 12 == PR[b & 7] && hv == 4 && om_root == PR[b & 7], "bar %d: ACID %d, %d HALO voices, root %d", b + 1, an, hv, om_root);
        EXPECT(b < 8 ? au.on == 1 && lo_n == 1 : !au.on && !lo_n, "bar %d: AUTO %d, %d held", b + 1, au.on, lo_n); done++;
        if (b == 2) { wait_ms(300); shot("auto-rec"); } if (b == 9) { wait_ms(400); keydown(white_key[4]); EXPECT(key_notes[white_key[4]][0] == omni_string(7, OC_MAJ, 53 + white_key[4], OMNI_FM1, 0), "a white key over the clip: %d", key_notes[white_key[4]][0]); keyup(white_key[4]); shot("clip-leads"); }
    }
    EXPECT(done == 11 && p->n == 33, "%d bars, %d notes recorded", done, p->n);
    int off = 0, fm = 0; for (int i = 0; i < p->n; i++) { const seq_ev *e = &p->ev[i]; if (e->note == omni_string(7, OC_MAJ, 53 + white_key[4], OMNI_FM1, 0) && e->tick % SEQ_BAR) continue; if (e->tick % SEQ_BAR || e->len != SEQ_BAR) { off++; printf("[%8.3f]    %d at %u, %u long\n", tw_s(), e->note, (unsigned)e->tick, (unsigned)e->len); } fm += e->tick == 7 * SEQ_BAR && e->note % 12 == 8; }
    EXPECT(!off && fm == 1, "%d notes off the bar lines, bar 8's third %d", off, fm);
    tap(B_REC); wait_ms(100); tap(B_PLAY); wait_ms(700); EXPECT(!om_heard() && !au.on && !held_on(2), "STOP: %d notes left on", om_heard()); { int v = 0; for (int q = 0; q < GB_NVOICE; q++) v += S.v[q].state == V_ON; EXPECT(!v, "%d voices left on", v); }
    /* played again: the clip leads; a chord by hand goes over it, let go it leads again */
    tap(B_PLAY); wait_ms(2600); EXPECT(om_root == 7 && !lo_n, "the clip again: root %d", om_root); om_set(OMV_AUTO, 0); keydown(5); EXPECT(om_root == 9 && lo_n, "by hand: root %d", om_root); wait_ms(1500); keyup(5); wait_ms(2000); EXPECT(om_root == 5 && !lo_n, "the clip after it: root %d", om_root); tap(B_PLAY); wait_ms(300);
    /* PLAY while AUTO runs: its chord again on the downbeat, the next a bar later; the button again: ends */
    seq_clear(&Q, 1); om_set(OMV_AUTO, OA_HALF); tapkey(1); wait_ms(1200); int c0 = om_cur; tap(B_PLAY); wait_ms(200); EXPECT(om_cur == c0 && om_heard() == 4 && au.on == 1 && au.at == SEQ_BAR / 2, "PLAY: button %d (%d), next at %u", om_cur, c0, (unsigned)au.at);
    wait_ms(900); EXPECT(om_cur != c0 && om_heard() == 4, "1/2: button %d", om_cur); wait_ms(500); tapkey(1 + 0 * c0); wait_ms(100); EXPECT(au.on, "AUTO: another button ended it"); wait_ms(420); tapkey(1); EXPECT(!om_heard() && !au.on, "ended: %d", om_heard()); tap(B_PLAY); wait_ms(200);
    /* LOOP 16, then the surprise, the tenth button: back to the first */
    om_set(OMV_LOOP, 2); { int a = 0, seen = 0; for (int i = 0; i < 17; i++) { seen |= 1 << omni_at(a); a = omni_step(a, 2); } EXPECT(seen == 0x1FF, "LOOP 16: %x", seen); }
    tapkey(22); EXPECT(om_cur == 9 && om_heard() == 4, "the surprise: %d", om_cur); wait_ms(1000); EXPECT(om_cur == 0, "then: %d", om_cur); wait_ms(300); tapkey(1); wait_ms(100); EXPECT(!om_heard(), "left on: %d", om_heard());
    tapkey(25); wait_ms(100); EXPECT(!om_heard(), "the eleventh black key plays %d notes", om_heard());
}
#undef PADN
#undef SAID
/* one key, SOFT PAD: heard with the ARP, with ATK at the top, with
 * OMNI before any chord */
static void sc_halomute(void)
{
    static const char *const W[4] = { "as it is", "ARP", "ATK at the top", "OMNI, no chord yet" };
    boot_wait(); wait_ms(1500);
    for (int c = 0; c < 4; c++) {
        new_project(0); wait_ms(400); if (trk != 1) turn(ENC_ALGORITHM, 1); wait_ms(100);
        if (c == 1) arpc[1].mode = AM_UP;
        if (c == 2) for (int v = 64; v < 128; v += 3) { trs3(0xBB, 108, (uint8_t)v); wait_ms(4); }
        if (c == 3) { om_set(OMV_MODE, OM_OMNI); }
        keydown(7); wait_ms(c == 2 ? 2500 : 700); double k = peak_over(600); keyup(7); wait_ms(1500);
        trs3(0x9B, 60, 100); wait_ms(c == 2 ? 2500 : 700); double m = peak_over(600); trs3(0x8B, 60, 0); wait_ms(800);
        printf("[%8.3f]    HALO, %s: key %.4f, MIDI %.4f\n", tw_s(), W[c], k, m);
        EXPECT(k > 0.0025 && m > 0.0025, "HALO, %s: silent (key %.4f, MIDI %.4f)", W[c], k, m);
    }
}
/* the MAIN program's 16
 * pads and the clips' pads over a project with one scene: nothing erased, an empty place never launched; what MIDI holds ends
 * though the track changes; a pad's pressure and the bend leave no trace */
static void sc_surfsafe(void)
{
    static const uint8_t PI[24] = { 60, 62, 64, 67, 69, 76, 77, 70, 96, 97, 98, 99, 100, 101, 102, 103, 53, 55, 57, 59, 65, 54, 72, 66 };   /* (96-103: MAIN's before; its pads B since: 1/4 1/8 1/16 1/32 HALF -LOW CRUSH FLANG) */
    boot_wait(); new_project(0); wait_ms(500);
    for (int t = 0; t < NTRK; t++) for (int i = 0; i < 4; i++) seq_step_toggle(&Q, t, i * 4, is_drum(t) ? 0 : 48 + i, 100);
    seq_copy(&Q, 2, 0, 5);                                    /* (scene 6: ACID alone; its clip 6) */
    wait_ms(100); seq_ev ev[4][4]; for (int t = 0; t < NTRK; t++) memcpy(ev[t], Q.t[t].pat[0].ev, sizeof ev[t]);
#define KEPT(w) do { for (int t = 0; t < NTRK; t++) EXPECT(Q.t[t].pat[0].n == 4 && !memcmp(ev[t], Q.t[t].pat[0].ev, sizeof ev[t]), "%s: track %d lost its notes", w, t + 1); } while (0)
    for (int play = 0; play < 2; play++) {
        if (play) tap(B_PLAY);
        for (int i = 0; i < 24; i++) {
            char b[24]; snprintf(b, sizeof b, "%s pad %d", play ? "playing" : "stopped", i + 1);
            uint32_t g = msg_gen; trs3(0x9E, PI[i], 100); wait_ms(60); EXPECT((i >= 8 && i < 16) || mfx_key == PI[i] - 53, "%s: no punch-in", b); trs3(0x8E, PI[i], 0); wait_ms(play ? 2800 : 60); KEPT(b); (void)g;
            int want = i == 13 ? 5 : 0;
            for (int t = 0; t < NTRK; t++) EXPECT(Q.t[t].cur == want && !Q.t[t].mute, "%s: track %d on clip %d", b, t + 1, Q.t[t].cur + 1);
            if (i == 13) { trs3(0x9E, 96, 100); trs3(0x8E, 96, 0); wait_ms(play ? 2800 : 60); }
        }
        trs3(0x9E, 34, 100); trs3(0x8E, 34, 0); wait_ms(play ? 2800 : 60); EXPECT(Q.t[2].cur == 0 && !Q.t[2].pat[2].made, "an empty clip's pad: ACID on %d", Q.t[2].cur + 1);
        trs3(0x9E, 37, 100); trs3(0x8E, 37, 0); wait_ms(play ? 2800 : 60); EXPECT(Q.t[2].cur == 5, "ACID's clip 6: %d", Q.t[2].cur + 1);
        trs3(0x9E, 32, 100); trs3(0x8E, 32, 0); wait_ms(play ? 2800 : 60); EXPECT(Q.t[2].cur == 0, "ACID's clip 1: %d", Q.t[2].cur + 1); KEPT("clips");
        if (play) tap(B_PLAY);
    }
    shot("surfsafe");
    /* two punch-ins held, the last let go: the first again */
    trs3(0x9E, 60, 100); trs3(0x9E, 62, 100); trs3(0x8E, 62, 0); EXPECT(mfx_key == 7, "the pad still held: %d", mfx_key); trs3(0x8E, 60, 0); EXPECT(mfx_key < 0, "a punch-in left on");
    /* how hard the pad is hit: the filters go as far as that, the stutters and all that cuts are whole */
    { static const uint8_t N[6] = { 67, 69, 77, 60, 53, 54 }; float a[6][2];
      for (int i = 0; i < 6; i++) for (int h = 0; h < 2; h++) { trs3(0x9E, N[i], h ? 120 : 20); wait_ms(1000); a[i][h] = i < 2 ? S.pk.amt : S.pk.mix; trs3(0x8E, N[i], 0); wait_ms(200); }
      for (int i = 0; i < 6; i++) EXPECT(i < 3 ? a[i][0] < 0.45f && a[i][1] > 0.99f : a[i][0] > 0.99f && a[i][1] > 0.99f, "note %d: soft %.2f, hard %.2f", N[i], a[i][0], a[i][1]); }
    /* the keys (TRS, channel 1): the track chosen, from the start; a sequencer's channels 2-4: channel 1 DUST's, till a program */
    surf_on = 1; trk = 1; trs3(0x90, 60, 100); EXPECT(held_on(1) == 1 && !held_on(0), "the keys not on HALO"); 
    trs3(0x92, 40, 100); EXPECT(!held_on(1), "HALO's note left on"); trs3(0x82, 40, 0); trs3(0x80, 60, 0);
    trs3(0x90, 60, 100); EXPECT(held_on(0) == 1, "channel 1 of a sequencer: DUST"); trs3(0xBB, 45, 60); EXPECT(!held_on(0), "DUST's note left on"); trs3(0x80, 60, 0);
    /* HALO split: the left hand's note let go once another track is chosen */
    om[OMV_MODE] = OM_SPLIT; om[SPV_HOLD] = 0; trk = 1; trs3(0x90, 40, 100); EXPECT(om_heard() > 0, "SPLIT: nothing low"); trs3(0xBC, 39, 60); EXPECT(trk == 2, "not ACID"); trs3(0x80, 40, 0); EXPECT(!lo_n, "the left hand left on"); om[OMV_MODE] = 0; om_stop();
    /* the bend held while the track changes; a pad's pressure; a program's keys */
    trk = 1; trs3(0xE0, 0, 127); EXPECT(S.trk[1].bend > 1.5f, "no bend"); trs3(0xBC, 39, 61); trs3(0xE0, 0, 100); trs3(0xE0, 0, 64); EXPECT(fabsf(S.trk[1].bend) < .01f && fabsf(S.trk[2].bend) < .01f, "a bend left: %f %f", S.trk[1].bend, S.trk[2].bend);
    trk = 1; trs3(0xBB, 1, 64); tw_trs_put(0xDE); tw_trs_put(90); wait_ms(20); EXPECT(fabsf(S.trk[1].wheel - 64 / 127.0f) < .01f, "a pad's pressure moved the LFO");
    tw_trs_put(0xDB); tw_trs_put(90); wait_ms(20); float w1 = S.trk[1].wheel; tw_trs_put(0xDB); tw_trs_put(0); wait_ms(20); EXPECT(w1 > .7f && fabsf(S.trk[1].wheel - 64 / 127.0f) < .01f, "the pressure let go: %f", S.trk[1].wheel);
    int p2 = preset_of[2]; trk = 2; tw_trs_put(0xCE); tw_trs_put(3); wait_ms(100); EXPECT(preset_of[2] == p2, "the pads' channel changed a sound");
    /* a fader that sends REC's CC on channel 1 (its channel not set): one press at most, never a stream of them */
    trk = 1; if (recording_armed) { tap(B_REC); wait_ms(100); } trs_sweep(0, 108, 1, 60); EXPECT(!recording_armed, "a fader is REC");
    /* REC armed: an empty clip's pad makes one, to record into */
    tap(B_REC); wait_ms(100); EXPECT(recording_armed, "REC not armed"); trs3(0x9E, 34, 100); trs3(0x8E, 34, 0); EXPECT(Q.t[2].cur == 2, "REC armed: no new clip"); tap(B_REC); wait_ms(100); KEPT("the end");
    check_project_roundtrip("the pads"); KEPT("saved, loaded");
}
/* nothing of a controller closes HALO's filter unseen: a knob whose value the controller itself
 * changed (its program, its power), the factory program's knob 1 (CC 74, channel 1) */
static void sc_filtshut(void)
{
    boot_wait(); wait_ms(1500); new_project(0); wait_ms(300); if (trk != 1) turn(ENC_ALGORITHM, 1);
    for (int v = 90; v <= 100; v++) trs3(0xBB, 19, (uint8_t)v);
    wait_ms(2500); trs3(0xBB, 19, 1); wait_ms(50);
    EXPECT(S.trk[1].filt.tgt > -0.05f, "HI CUT: the controller's own jump closed the filter (%.2f)", S.trk[1].filt.tgt);
    for (int v = 30; v >= 0; v--) { trs3(0xBB, 19, (uint8_t)v); wait_ms(8); }
    EXPECT(S.trk[1].filt.tgt < -0.9f, "HI CUT turned down: %.2f", S.trk[1].filt.tgt);
    for (int v = 0; v < 128; v++) { trs3(0xBB, 19, (uint8_t)v); wait_ms(4); }
    EXPECT(S.trk[1].filt.tgt == 0.0f, "HI CUT turned up: %.2f", S.trk[1].filt.tgt);
    wait_ms(2500); trs3(0xB0, 74, 3); wait_ms(50);
    EXPECT(S.trk[1].filt.tgt > -0.05f, "CC 74 on the keys' channel: one step closed the filter (%.2f)", S.trk[1].filt.tgt);
    trs3(0xB0, 74, 2); wait_ms(50);
    EXPECT(S.trk[1].filt.tgt < 0.0f && sv_live(time_ticks()), "CC 74 turned: %.2f, on screen %d", S.trk[1].filt.tgt, sv_live(time_ticks()));
}
/* OMNI's HARP: the white keys arpeggiated, over the chord whatever it becomes, on the grid; the keys, MIDI, the pad, HOLD, REC, a save, kept */
static int hp_n, hp_x[400]; static uint32_t hp_t[400];
static void hp_run(int ms) { hp_n = 0; uint32_t was = H.nsnd ? H.off_at : 0; for (int i = 0; i < ms; i++) { wait_ms(1); if (H.nsnd && H.off_at != was && hp_n < 400) { hp_t[hp_n] = Q.playing ? Q.tick : roll_clock; hp_x[hp_n++] = H.snd[0]; } was = H.nsnd ? H.off_at : was; } }
static int hp_page(int pg) { open_pg(B_ARP, pg); return sticky == pg; }
#define SAID(t) EXPECT(info_live && !strcmp(info, t), "the screen says '%s', not '%s'", info, t)
static void sc_omniharp(void)
{
    boot_wait(); new_project(0); wait_ms(1500); turn(ENC_ALGORITHM, 1); wait_ms(200); harm[1].scale = 1;
    EXPECT(!pg_shown(PG_HARP) && pg_shown(PG_ARP), "HARP shown, OMNI off"); sel_oct(1);
    tap(B_ARP); wait_ms(200); EXPECT(sticky == PG_HARP, "ARP on OMNI: page %d", sticky); shot("harp-off");
    turn(ENC_KNOB1, 1); EXPECT(om[OMV_HMODE] == AM_UP, "MODE: %d", om[OMV_HMODE]); wait_ms(60); shot("harp");
    /* stopped: at once, SIZE strings up from the key, again and again; the chord apart, whole */
    keydown(3); int k = white_key[3]; keydown(k); hp_run(1500);
    EXPECT(hp_n >= 10 && om_heard() >= 4 && low_voices() == 4, "UP: %d notes, the chord %d", hp_n, low_voices());
    for (int i = 0; i < hp_n; i++) EXPECT(hp_x[i] == omni_string_note(0, OC_MAJ, 3 + (i + 1) % 6), "UP, note %d: %d", i, hp_x[i]);   /* (the first with the key) */
    keydown(8); keyup(3); hp_run(400); for (int i = 1; i < hp_n; i++) EXPECT(omni_string_note(2, OC_MIN, 0) % 12 == hp_x[i] % 12 || omni_string_note(2, OC_MIN, 1) % 12 == hp_x[i] % 12 || omni_string_note(2, OC_MIN, 2) % 12 == hp_x[i] % 12, "a new chord: %d", hp_x[i]);
    keyup(k); wait_ms(60); EXPECT(!H.nsnd && !om_end[k] && om_heard() == 4, "the key let go: %d", om_heard()); keyup(8); EXPECT(!om_heard(), "left on: %d", om_heard());
    /* always right with the chord on the black keys: every bank's chords, struck at any moment, not one note of another chord 2 ms later */
    om_set(OMV_HMODE, AM_RND); om_set(OMV_HVARY, 80); om_set(OMV_HMOVE, 1); om_set(OMV_HDBL, HD_BOTH); om_set(OMV_HGATE, 100); keydown(k);
    for (int i = 0, bad = 0, held = -1; i < 160; i++) {
        om[OMV_BANK] = (uint8_t)(i % omni_user()); int b = OM_BLACK[(i * 7) % OMNI_BTN]; if (b == held) continue;
        keydown(b); if (held >= 0) keyup(held); held = b; if (i & 1) wait_ms(i % 37); wait_ms(5);
        uint32_t up = 0; for (int q = 0; q < 3; q++) up |= 1u << (omni_string_note(om_root, om_type, q) % 12);
        for (int j = 0; j < 30; j++) { for (int q = 0; q < H.nsnd; q++) bad += !((up >> (H.snd[q] % 12)) & 1u); wait_ms(1); }
        if (i == 159 || bad) { EXPECT(!bad, "chord %d: %d notes that are not its own", i, bad); if (bad || i == 159) { keyup(b); break; } }
    }
    for (int q = 0; q < OMNI_BTN; q++) keyup(OM_BLACK[q]); keyup(k); wait_ms(30); EXPECT(!om_heard(), "the chords: %d left on", om_heard());
    { uint8_t z[OMNI_BYTES]; omni_default(z); memcpy(om + OMV_HMODE, z + OMV_HMODE, 12); om_set(OMV_BANK, 1); om_set(OMV_BANK, 0); tapkey(3); }
    /* every mode sounds, ends */
    for (int m = 1; m < HM_N; m++) { om_set(OMV_HMODE, m); keydown(k); hp_run(500); EXPECT(hp_n >= 3, "%s: %d notes", harp_mode(m), hp_n); if (m == AM_CONV || m == HM_CD || m == HM_SHUF) { char b[16]; snprintf(b, sizeof b, "harp-%d", m); shot(b); } keyup(k); wait_ms(30); EXPECT(!om_heard(), "%s left on", harp_mode(m)); }
    om_set(OMV_HMODE, AM_UP);
    /* its pages; ARP's own after them; another track: ARP */
    EXPECT(hp_page(PG_HARP2), "HARP 2"); turn(ENC_KNOB4, 5); EXPECT(om[OMV_HVARY] >= 10, "VARY %d", om[OMV_HVARY]); shot("harp-2"); om_set(OMV_HVARY, 0);
    EXPECT(hp_page(PG_HARP3), "HARP 3"); turn(ENC_KNOB1, 1); EXPECT(om[OMV_HHOLD], "HOLD"); shot("harp-3"); EXPECT(hp_page(PG_ARP), "ARP"); shot("harp-arp"); hp_page(PG_HARP);
    /* HARP 4: SLIDE: the voice goes on to the next note; GLIDE; none left on; at 0, every note struck */
    om_set(OMV_HHOLD, 0); EXPECT(hp_page(PG_HARP4), "HARP 4"); turn(ENC_KNOB1, 20); EXPECT(om[OMV_HSLIDE] > 40, "SLIDE %d", om[OMV_HSLIDE]); wait_ms(1200); shot("harp-4"); hp_page(PG_HARP);
    for (int sl = 0; sl <= 100; sl += 50) {
        om_set(OMV_HSLIDE, sl); om_set(OMV_HMODE, AM_UPDN); int h0 = S.vis_hit[1]; keydown(k); hp_run(3000); int st = (uint8_t)(S.vis_hit[1] - h0); keyup(k); wait_ms(40);
        EXPECT(hp_n >= 15 && (sl ? st < hp_n * (sl > 50 ? 30 : 75) / 100 : st >= hp_n) && !om_heard(), "SLIDE %d: %d notes, %d struck, %d left on", sl, hp_n, st, om_heard());
    }
    {   /* on a sound that dies away though held, a slide never starts it again: its level goes on down */
        gb_patch kp = S.trk[1].patch; int pr = 0, up = 0, n = 0, was = sticky; tap(B_HOME); wait_ms(100); while (pr < 168 && strncmp(snd_name(preset_origin(preset_of[1])), "GRANDPIANO", 10)) { turn(ENC_PRESETS, 1); pr++; } EXPECT(pr < 168, "no GRANDPIANO"); go_page(was); wait_ms(100);
        om_set(OMV_HSLIDE, 60); keydown(k); float l0 = 0; int s0 = -1, h0 = S.vis_hit[1];
        for (int i = 0; i < 4000; i++) { wait_ms(1); float l = 0; int x = H.nsnd ? H.snd[0] : -1; for (int j = 0; j < GB_NVOICE; j++) if (S.v[j].state == V_ON && S.v[j].track == 1 && S.v[j].note == x) l = fm6_loud(&S.v[j]); if (x >= 0 && s0 >= 0 && x != s0 && S.vis_hit[1] == h0) { n++; up += l > l0 * 1.05f; } s0 = x; l0 = l; h0 = S.vis_hit[1]; }
        EXPECT(n > 5 && !up, "a piano: %d slides, %d struck again", n, up); keyup(k); S.trk[1].patch = kp; wait_ms(60);
    }
    for (int l = 1; l >= 0; l--) {   /* HOLD, other keys at any moment, a little late too: no place struck twice */
        om_set(OMV_HSLIDE, 0); om_set(OMV_HHOLD, 1); om_set(OMV_HLOCK, l); tapkey(white_key[1]); int n = 0, h0 = S.vis_hit[1]; uint32_t t0 = roll_clock;
        for (int i = 0; i < 40; i++) { tapkey(white_key[1 + i % 5]); wait_ms(30 + i * 13 % 47); n += (uint8_t)(S.vis_hit[1] - h0); h0 = S.vis_hit[1]; }
        int m = (int)((roll_clock - t0) / HARP_TICKS[om[OMV_HRATE]]) + 1; EXPECT(n > m / 2 && n <= m, "HOLD, other keys, LOCK %d: %d struck in %d places", l, n, m); om_set(OMV_HHOLD, 0); om_set(OMV_HLOCK, 1); harp_stop(); wait_ms(60);
    }
    {   /* VARY's second strike: halfway between two places, SWING or not */
        om_set(OMV_HSLIDE, 0); om_set(OMV_HVARY, 100); om_set(OMV_HSWING, 40); keydown(k); hp_run(6000); int n = 0, bad = 0; uint32_t iv = HARP_TICKS[om[OMV_HRATE]];
        for (int i = 1; i + 1 < hp_n; i++) if (hp_t[i + 1] - hp_t[i - 1] < iv * 13 / 10 && hp_t[i] - hp_t[i - 1] < iv * 7 / 10 && hp_x[i] == hp_x[i - 1]) { int d = (int)(hp_t[i + 1] - hp_t[i]) - (int)(hp_t[i] - hp_t[i - 1]); n++; bad += d < -10 || d > 10; }
        EXPECT(n > 1 && !bad, "VARY, SWING: %d struck twice, %d off the middle", n, bad); keyup(k); om_set(OMV_HVARY, 0); om_set(OMV_HSWING, 0); wait_ms(60);
    }
    om_set(OMV_HSLIDE, 60); keydown(3); keydown(k); for (int i = 0; i < 12; i++) { keydown(OM_BLACK[4 + i % 3]); hp_run(97 + i * 13); keyup(OM_BLACK[4 + i % 3]); } keyup(k); keyup(3); wait_ms(60); EXPECT(!om_heard(), "slides over new chords: %d left on", om_heard());
    om_set(OMV_HSLIDE, 0); om_set(OMV_HMODE, AM_UP); om_set(OMV_HHOLD, 1);
    /* HOLD: it goes on; a new key replaces it; under another track too */
    tapkey(k); hp_run(400); EXPECT(hp_n >= 2 && H.n == 1, "HOLD: %d", hp_n); tapkey(white_key[6]); EXPECT(H.n == 1 && H.key[0] == 6, "HOLD, another: %d keys", H.n);
    turn(ENC_ALGORITHM, 1); hp_run(300); EXPECT(hp_n >= 2 && sticky == PG_RIFF, "under ACID: %d notes, page %d", hp_n, sticky); turn(ENC_ALGORITHM, -1);
    om_set(OMV_HHOLD, 0); EXPECT(!H.n && !om_heard(), "HOLD off: %d", om_heard());
    /* MIDI, the pad ARP */
    trs3(0x9B, 53, 100); hp_run(400); EXPECT(hp_n >= 2 && H.key[0] == 3, "MIDI: %d notes, string %d", hp_n, H.key[0]); trs3(0x8B, 53, 0); wait_ms(40); EXPECT(!om_heard(), "MIDI left on");
    trs3(0x9E, 126, 100); trs3(0x8E, 126, 0); SAID("HARP OFF"); EXPECT(om[OMV_HMODE] == AM_OFF && arpc[1].mode == AM_OFF, "the pad"); trs3(0x9E, 126, 100); trs3(0x8E, 126, 0); SAID("HARP UP"); EXPECT(om[OMV_HMODE] == AM_UP && arpc[1].mode == AM_OFF, "the pad again");
    /* playing, AUTO, REC: a note each 1/16, on it; the bar's first is already the new chord's; the clip played back leads it */
    om_set(OMV_AUTO, OA_1); om_set(OMV_HHOLD, 1); rec_mode = 1; tap(B_REC); wait_ms(100); keydown(1); keyup(1); wait_ms(50); tapkey(white_key[0]);
    for (int b = 0; b < 4; b++) { hp_run(1000); for (int i = 1; i < hp_n; i++) EXPECT((hp_t[i] - 1) % SEQ_TPS < 6, "off the grid: tick %u", hp_t[i]); }
    while (Q.tick % SEQ_BAR < SEQ_BAR - 40) wait_ms(1); int first = 0; { uint32_t a = (Q.tick / SEQ_BAR + 1) * SEQ_BAR; hp_run(120); for (int i = 0; i < hp_n && !first; i++) if (hp_t[i] >= a) first = hp_x[i]; }
    EXPECT(first == omni_string_note(om_root, om_type, 0), "the bar's first note: %d, not %d's %d", first, om_root, omni_string_note(om_root, om_type, 0));
    { const seq_pat *q = &Q.t[1].pat[Q.t[1].cur]; int in = 0; for (int i = 0; i < q->n; i++) in += q->ev[i].tick % SEQ_TPS < 6; EXPECT(q->n > 20 && in == q->n, "REC: %d of %d on the grid", in, q->n); }
    {   /* a take with slides: in the clip, played back as slides */
        om_set(OMV_AUTO, 0); om_stop(); om_set(OMV_HSLIDE, 60); om_set(OMV_HMODE, AM_UPDN); seq_clear(&Q, 1); harp_stop(); tapkey(white_key[0]); hp_run(4200); om_set(OMV_HMODE, AM_OFF); seq_record(&Q, 0, 1); wait_ms(50);
        const seq_pat *q = &Q.t[1].pat[Q.t[1].cur]; int sl = 0; for (int i = 0; i < q->n; i++) sl += (q->ev[i].ratchet & SEQ_SLIDE) != 0;
        int h0 = S.vis_hit[1], most = 0; for (int i = 0; i < 2600; i++) { wait_ms(1); int c = 0; for (int j = 0; j < GB_NVOICE; j++) c += S.v[j].state == V_ON && S.v[j].track == 1; if (c > most) most = c; } int st = (uint8_t)(S.vis_hit[1] - h0);
        EXPECT(sl > 3 && sl < q->n && st > 4 && st < q->n - 2 && most <= 2, "the clip: %d notes, %d slides, %d struck in a bar, %d voices", q->n, sl, st, most);
        om_set(OMV_HSLIDE, 0); om_set(OMV_HMODE, AM_UP); seq_record(&Q, 1, 1);
    }
    /* LOCK: keys struck anywhere fall on the grid; off: at once, where they are struck; a chord a little late is the run's own, its take too */
    om_set(OMV_AUTO, 0); om_set(OMV_HHOLD, 0); seq_record(&Q, 0, 1); seq_clear(&Q, 1); keydown(3);
    for (int l = 1; l >= 0; l--) { int off = 0, n = 0; om_set(OMV_HLOCK, l); for (int i = 0; i < 24; i++) { wait_ms(37 + i * 7 % 60); keydown(k); hp_run(260); keyup(k); for (int j = 0; j < hp_n; j++) { n++; off += (hp_t[j] - 1) % SEQ_TPS > 5 && !(j == 0 && (hp_t[j] - 1) % SEQ_TPS <= SEQ_TPS / 3 + 12); } }
        EXPECT(n > 24 && (l ? !off : off > n / 3), "LOCK %d: %d of %d off the grid", l, off, n); }
    om_set(OMV_HLOCK, 1); keyup(3);
    /* a save (the window off) does not stop it */
    keydown(k); save_project(1); hp_run(1500); { uint32_t gap = 0; for (int i = 1; i < hp_n; i++) if (hp_t[i] - hp_t[i - 1] > gap) gap = hp_t[i] - hp_t[i - 1]; EXPECT(hp_n > 8 && gap < 3 * SEQ_TPS, "during a save: %d notes, a hole of %u ticks", hp_n, gap); } keyup(k);
    tap(B_PLAY); wait_ms(300); { uint8_t kp[OMNI_BYTES]; memcpy(kp, om, sizeof kp); save_project(1); wait_ms(2500); omni_default(om); load_project(); wait_ms(1500); EXPECT(!memcmp(kp, om, sizeof kp) && !H.n, "not kept with the project"); }
    sel_oct(1); EXPECT(!om[OMV_MODE] && !pg_shown(PG_HARP) && !om_heard(), "OMNI off: %d", om_heard());
}
/* its listening tests: HARP_EX=1..12, a file each, four chords by AUTO with a run over them */
static void sc_harphear(void)
{
    static const struct { const char *nm, *snd, *bank; uint8_t bpm, h[12]; } T[] = {   /* MODE RATE SIZE RHYTHM · GATE SWING ACCENT VARY · HOLD MOVE DOUBLE LOCK */
        { "01-UP", "GRANDPIANO", "POP", 110, { AM_UP, 5, 6, 0, 70, 0, 50, 0, 1, 0, 0, 1 } },
        { "02-RANDOM", "RHODOS", "LOFI", 88, { AM_RND, 5, 9, 0, 70, 30, 60, 0, 1, 0, 0, 1 } },
        { "03-CONVERGE", "DIGI PAD", "AMBIENT", 96, { AM_CONV, 5, 8, 0, 80, 0, 50, 0, 1, 0, 0, 1 } },
        { "04-DIVERGE", "PROPHET600", "SYNTH", 104, { AM_DIVG, 5, 8, 0, 60, 0, 50, 0, 1, 0, 0, 1 } },
        { "05-CONVERGE-DIVERGE-3-3-2", "NYLON PICK", "BOSSA", 120, { HM_CD, 5, 7, 3, 80, 0, 50, 0, 1, 0, 0, 1 } },
        { "06-STAIRS-MOVE", "SYN-ORCH", "TRANCE", 138, { HM_STAIRS, 5, 6, 0, 50, 0, 60, 0, 1, 1, 0, 1 } },
        { "07-SHUFFLE-VARY", "WURLITZER", "GARAGE", 130, { HM_SHUF, 5, 7, 8, 60, 40, 60, 40, 1, 0, 0, 1 } },
        { "08-THIRDS-HARM", "STRG ENS 1", "DISCO", 118, { HM_THIRDS, 5, 8, 0, 70, 0, 50, 0, 1, 0, 1, 1 } },
        { "09-CHORDS-CLAVE", "HAMMOND2", "HOUSE", 124, { AM_CHORD, 5, 6, 4, 50, 0, 40, 0, 1, 0, 0, 1 } },
        { "10-WALK-32", "SPACEMUSIC", "SPACE", 84, { AM_WALK, 7, 12, 0, 60, 0, 70, 0, 1, 0, 0, 1 } },
        { "11-BROKEN-8T", "GRANDPIANO", "MIN 5", 72, { HM_BROKEN, 4, 6, 0, 90, 0, 50, 0, 1, 0, 0, 1 } },
        { "12-PINKY-ROLL-OCT", "ANALOG PAD", "MELODIC", 124, { AM_PINKY, 5, 7, 5, 60, 0, 60, 20, 1, 0, 2, 1 } } };
    int e = getenv("HARP_EX") ? atoi(getenv("HARP_EX")) - 1 : 0; if (e < 0 || e >= (int)(sizeof T / sizeof T[0])) return;
    boot_wait(); new_project(0); wait_ms(1500); turn(ENC_ALGORITHM, 1); wait_ms(200);
    for (int i = 0; i < 168 && strncmp(snd_name(preset_origin(preset_of[1])), T[e].snd, strlen(T[e].snd)); i++) turn(ENC_PRESETS, 1);
    EXPECT(!strncmp(snd_name(preset_origin(preset_of[1])), T[e].snd, strlen(T[e].snd)), "no sound %s", T[e].snd);
    seq_set_bpm(&Q, T[e].bpm); sel_oct(1); int b = 0; while (b < omni_user() && strcmp(omni_bank_name(b), T[e].bank)) b++; EXPECT(b < omni_user(), "no bank %s", T[e].bank);
    om_set(OMV_BANK, b); om_set(OMV_AUTO, OA_1); om_set(OMV_LOOP, 1); om_set(OMV_LEVEL, 45); for (int i = 0; i < 12; i++) om_set(OMV_HMODE + i, T[e].h[i]);
    if (getenv("HARP_SLIDE")) om_set(OMV_HSLIDE, atoi(getenv("HARP_SLIDE")));
    wait_ms(500); wav_on(T[e].nm); wait_ms(50); tap(B_PLAY); keydown(1); keyup(1); tapkey(white_key[4]);
    wait_ms((int)(8 * 4 * 60000.0 / T[e].bpm)); om_set(OMV_HMODE, 0); om_set(OMV_AUTO, 0); om_stop(); wait_ms(2000);
}
/* its listening tests: a file a bank (OMNI_BANK: that one, 1..20, 22..34 more of dance music, 35..66 the modes, over C): its two progressions played by AUTO,
 * a DX7 sound and a tempo of its style, the white keys over them; 21: with PULSE and ACID (FOLLOW). OMNI_LIST: HALO's sounds, named */
/* ACID's RIFF: its pages; one key, several; one voice, accents, slides, rests; HOLD, REC, a save, kept; the keys let go, nothing left on.
 * RIFF_EX=1..6: its listening tests, SND_EX=0..: a factory sound of ACID by the same line (from the first with another synth's filter) */
static void rf_run(int ms) { hp_n = 0; int was = F.on ? F.snd : -1; uint32_t o = F.off_at; for (int i = 0; i < ms; i++) { wait_ms(1); if (F.on && (F.snd != was || F.off_at != o) && hp_n < 400) { hp_t[hp_n] = Q.playing ? Q.tick : roll_clock; hp_x[hp_n++] = F.snd | (F.nvel == 127) << 8 | F.tie << 9; } was = F.on ? F.snd : -1; o = F.off_at; } }
static int rf_voices(void) { int n = 0; for (int i = 0; i < GB_NVOICE; i++) n += S.v[i].state == V_ON && S.v[i].track == 2; return n; }
static void sc_acidriff(void)
{
    boot_wait(); new_project(0); wait_ms(1500); select_track(2); wait_ms(200);
    EXPECT(!pg_shown(PG_ARP) && pg_shown(PG_RIFF), "ACID: ARP, not RIFF"); tap(B_ARP); wait_ms(200); EXPECT(sticky == PG_RIFF, "ARP on ACID: page %d", sticky); shot("riff-off");
    turn(ENC_KNOB1, 1); EXPECT(arpc[2].mode == AM_UP, "MODE %d", arpc[2].mode); wait_ms(60); shot("riff");
    /* one key: NOTES over it, the first at once */
    rf[RF_ACCENT] = rf[RF_SLIDE] = 0; int k = white_key[3]; keydown(k); rf_run(1300); int lo = 127; for (int i = 0; i < hp_n; i++) if ((hp_x[i] & 127) < lo) lo = hp_x[i] & 127;
    EXPECT(hp_n >= 9, "one key: %d notes", hp_n); for (int i = 0; i < hp_n; i++) { int d = (hp_x[i] & 127) - lo; EXPECT(d == 0 || d == 3 || d == 7 || d == 10 || d == 12, "MIN7: %d", d); }
    keyup(k); wait_ms(60); EXPECT(!F.on && !rf_voices(), "the key let go: %d", rf_voices());
    /* several: their own notes */
    keydown(white_key[0]); keydown(white_key[2]); keydown(white_key[4]); rf_run(900); { uint32_t m = 0; for (int i = 0; i < hp_n; i++) m |= 1u << (hp_x[i] & 127) % 12; int c = __builtin_popcount(m); EXPECT(c == 3, "three keys: %d notes", c); }
    keyup(white_key[0]); keyup(white_key[2]); keyup(white_key[4]); wait_ms(60); EXPECT(!F.on && !rf_voices(), "three keys let go: %d", rf_voices());
    /* the 303's line */
    rf[RF_ACCENT] = 60; rf[RF_SLIDE] = 50; rf[RF_OCT] = 20; arpc[2].prob = 80; F.ready = 0; keydown(k); rf_run(4000); { int a = 0, s = 0; for (int i = 0; i < hp_n; i++) { a += hp_x[i] >> 8 & 1; s += hp_x[i] >> 9 & 1; } EXPECT(a > 3 && a < hp_n && s > 3 && s < hp_n, "%d notes, %d accents, %d slides", hp_n, a, s); }
    { int most = 0; for (int i = 0; i < 600; i++) { wait_ms(2); int n = rf_voices(); if (n > most) most = n; } EXPECT(most == 1, "%d voices at once", most); } keyup(k); wait_ms(60); EXPECT(!F.on && !rf_voices(), "left on: %d", rf_voices());
    /* everything its knobs can do sounds, and ends */
    for (int m = 1; m < HM_N; m++) { if (m == AM_CHORD) continue; arpc[2].mode = (uint8_t)m; rf[RF_NOTES] = (uint8_t)(m % RN_N); rf[RF_RHYTHM] = (uint8_t)(m % HY_N); F.ready = 0; keydown(k); rf_run(900); EXPECT(hp_n >= 2, "%s: %d notes", harp_mode(m), hp_n); keyup(k); wait_ms(40); EXPECT(!F.on && !rf_voices(), "%s left on", harp_mode(m)); }
    riff_default(&arpc[2], rf); arpc[2].mode = AM_UP; F.ready = 0;
    static const int P[] = { PG_RIFF2, PG_RIFF3, PG_RIFF4 }; for (int i = 0; i < 3; i++) { char b[16]; EXPECT(hp_page(P[i]), "RIFF %d", i + 2); snprintf(b, sizeof b, "riff-%d", i + 2); if (i == 1) { turn(ENC_KNOB3, 20); wait_ms(1200); } shot(b); }
    hp_page(PG_RIFF2); turn(ENC_KNOB4, 1); EXPECT(arpc[2].hold, "HOLD"); tapkey(k); rf_run(500); EXPECT(hp_n >= 3 && F.n == 1, "HOLD: %d", hp_n); tapkey(white_key[5]); EXPECT(F.n == 1, "HOLD, another key: %d", F.n);
    {   /* HOLD, other keys at any moment: the run goes on in time, no place struck twice */
        int bad = 0, n = 0; uint32_t was = 0; arpc[2].gate = 55; for (int i = 0; i < 40; i++) { tapkey(white_key[i % 6]); rf_run(150 + i * 13 % 97); for (int j = 0; j < hp_n; j++) { if (was) { uint32_t d = hp_t[j] - was, e = (d + 48) % 96; if (d < 48) continue; n++; bad += e < 38 || e > 58; } was = hp_t[j]; } }
        EXPECT(n > 60 && !bad, "HOLD, other keys: %d notes, %d off the run's time", n, bad);
        tapkey(white_key[5]); wait_ms(100);
    }
    select_track(1); rf_run(400); EXPECT(hp_n >= 2, "under HALO: %d", hp_n); select_track(2); hp_page(PG_RIFF2); turn(ENC_KNOB4, -1); wait_ms(40); EXPECT(!F.n && !rf_voices(), "HOLD off: %d", rf_voices());
    /* recorded: on the grid, its slides and accents in the clip; played back without it, one voice; PLAY and STOP under it */
    rf[RF_SLIDE] = 50; arpc[2].hold = 1; rec_mode = 1; tap(B_REC); wait_ms(100); tapkey(k); rf_run(6000); { const seq_pat *q = &Q.t[2].pat[Q.t[2].cur]; int in = 0, sl = 0, ac = 0; for (int i = 0; i < q->n; i++) { in += q->ev[i].tick % SEQ_TPS < 6; sl += (q->ev[i].ratchet & SEQ_SLIDE) != 0; ac += q->ev[i].vel > 120; }
        EXPECT(q->n >= 10 && in == q->n && sl > 1 && sl < q->n && ac > 0, "REC: %d notes, %d on the grid, %d slides, %d accents", q->n, in, sl, ac); }
    save_project(1); rf_run(1500); { uint32_t gap = 0; for (int i = 1; i < hp_n; i++) if (hp_t[i] - hp_t[i - 1] > gap) gap = hp_t[i] - hp_t[i - 1]; EXPECT(hp_n > 7 && gap < 3 * SEQ_TPS, "during a save: %d notes, a hole of %u ticks", hp_n, gap); }
    tap(B_PLAY); rf_run(600); EXPECT(hp_n >= 3, "after STOP: %d", hp_n); arpc[2].hold = 0; riff_stop(); wait_ms(300); EXPECT(!rf_voices(), "stopped: %d", rf_voices());
    rf[RF_SEED] = 41; rf[RF_LOOP] = 7; rf[RF_NOTES] = RN_BLUES; { uint8_t w[RF_N]; arp_cfg c = arpc[2]; memcpy(w, rf, sizeof w); check_project_roundtrip("RIFF"); EXPECT(!memcmp(w, rf, sizeof w) && !memcmp(&c, &arpc[2], sizeof c), "not kept with the project"); }
}
static void sc_riffhear(void)
{
    static const struct { const char *nm, *snd; uint8_t bpm, key, a[7], r[RF_N]; } T[] = {   /* MODE RATE SIZE GATE SWING PROB HOLD · RHYTHM NOTES ACCENT SLIDE OCT VARY LOOP MOVE DICE */
        { "01-UP-MIN7-ACID303", "ACID 303", 128, 0, { AM_UP, 5, 5, 55, 0, 100, 1 }, { 0, RN_MIN7, 30, 25, 0, 0, 11, 0, 0 } },
        { "02-RANDOM-ACID-LOOP16", "ACID 303", 132, 0, { AM_RND, 5, 6, 55, 0, 90, 1 }, { 0, RN_ACID, 45, 45, 15, 0, 11, 0, 6 } },
        { "03-OCTAVES-JUNO", "JUNO", 122, 0, { AM_UPDN, 5, 3, 45, 0, 100, 1 }, { 0, RN_OCT, 40, 25, 0, 0, 0, 0, 0 } },
        { "04-WALK-PENTA-MINIMOOG", "MINIMOOG", 104, 0, { AM_WALK, 5, 8, 65, 30, 85, 1 }, { 0, RN_PENTA, 35, 35, 0, 0, 11, 0, 12 } },
        { "05-332-SH101", "SH-101", 126, 0, { AM_PINKY, 5, 6, 50, 0, 100, 1 }, { 3, RN_MIN, 40, 40, 0, 0, 0, 0, 0 } },
        { "06-BLUES-MS20", "MS-20", 112, 0, { HM_BROKEN, 5, 7, 55, 40, 85, 1 }, { 0, RN_BLUES, 40, 35, 10, 20, 12, 0, 22 } } };
    static const int NOTE[4] = { 0, 0, 3, 1 };
    boot_wait(); new_project(0); wait_ms(1500); select_track(2); wait_ms(200); const char *g = getenv("RIFF_EX"), *z = getenv("SND_EX");
    if (g) {
        int e = atoi(g) - 1; if (e < 0 || e >= (int)(sizeof T / sizeof T[0])) return;
        snd_load(2, preset_named(T[e].snd)); seq_set_bpm(&Q, T[e].bpm); const uint8_t *a = T[e].a; arpc[2] = (arp_cfg){ .mode = a[0], .rate = a[1], .oct = a[2], .gate = a[3], .swing = a[4], .prob = a[5], .hold = a[6] }; memcpy(rf, T[e].r, sizeof rf); F.ready = 0;
        wait_ms(500); wav_on(T[e].nm); wait_ms(50); for (int i = 0; i < 4; i++) { keydown(NOTE[i]); keyup(NOTE[i]); wait_ms((int)(4 * 60000.0 / T[e].bpm)); } riff_stop(); wait_ms(700); return;
    }
    int e = z ? atoi(z) : 0, p = preset_named("MINIMOOG") + e; if (p >= gb_npresets) return;
    char b[40]; snprintf(b, sizeof b, "%02d-%s", e + 1, gb_presets[p].name); for (char *c = b; *c; c++) if (*c == ' ') *c = '-';
    /* the same line for all: long notes, then a run with accents and slides */
    static const int8_t L[16] = { 0, 0, 12, 0, 3, 0, 10, 12, 0, 0, 7, 0, 3, 5, 0, 10 }; static const uint8_t AC[16] = { 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1 }, SL[16] = { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0 };
    snd_load(2, p); wait_ms(300); wav_on(b); wait_ms(50); int was = -1;
    for (int i = 0; i < 3; i++) { static const int N[3] = { 36, 39, 31 }; play_on(1, 2, N[i], 0.75f); wait_ms(420); play_off(1, 2, N[i]); wait_ms(60); }
    for (int i = 0; i < 48; i++) { int n = 33 + L[i % 16], a = AC[i % 16], s = SL[i % 16]; play_on(1, 2, n, a ? 1.0f : 0.7f); if (was >= 0) play_off(1, 2, was); was = -1; wait_ms(s ? 116 : 64); if (s) was = n; else { play_off(1, 2, n); wait_ms(52); } }
    if (was >= 0) play_off(1, 2, was);
    wait_ms(700);
}
/* OMNI's GLISS: each preset by the keys, strummed, by AUTO, by HALO's clip; the voices there in time, none left on.
 * GLISS_EX=1..16: its listening test, a file, that preset over four chords by AUTO */
static float gl_far(void) { float f = 0; for (int i = 0; i < GB_NVOICE; i++) { const gb_voice *v = &S.v[i]; if (v->state == V_ON && v->track == 1) f = fmaxf(f, fabsf(v->pitch - v->pitch_tgt)); } return f; }
static void gl_walk(int flip)                                /* every preset by the keys, in its own MODE or (flip) the other */
{
    for (int k = 1; k < OG_N; k++) {
        sticky = PG_OMNI; turn(ENC_KNOB4, 1); EXPECT(om[OMV_GLISS] == k, "GLISS %d", om[OMV_GLISS]); sticky = PG_GLISS; if (flip) turn(ENC_KNOB1, om[OMV_GMODE] ? -1 : 1); EXPECT(om[OMV_GMODE] == ((k > OG_LINK) ^ flip), "%s: MODE", omni_gliss_name[k]); wait_ms(100);
        { char b[16]; snprintf(b, sizeof b, "gliss-%d", k); shot(b); }
        omni_path gp; { static const uint8_t A4[4] = { 41, 57, 60, 65 }; omni_gliss(om, 0, A4, A4, 1, 0, om[OMV_GMODE] != 1, &gp); } int ms = (int)(omni_gliss_half(om, &gp) * 0.5f * GLISS_TICKS[om[OMV_GRATE]] * 60000.0f / (384.0f * Q.bpm)); keydown(1); wait_ms(ms + ms / 20 + 30); EXPECT(gl_far() == 0, "%s: not there after %d ms (%.2f)", omni_gliss_name[k], ms, gl_far());
        for (int j = 0; j < 6; j++) {                 /* one chord into the next, some before the last is there */
            int a = OM_BLACK[j], c = OM_BLACK[j + 1]; if (!j) keydown(a);
            int h0 = S.vis_hit[1]; keydown(c); EXPECT((S.vis_hit[1] != h0) == (om[OMV_GMODE] != 0), "%s: %s", omni_gliss_name[k], om[OMV_GMODE] ? "not struck" : "struck again"); keyup(a); EXPECT(gl_far() > 0.5f, "%s: no glide (%.2f)", omni_gliss_name[k], gl_far()); EXPECT(low_voices() == 4 && om_heard() == 4, "%s: %d voices", omni_gliss_name[k], low_voices());
            if (j & 1) { wait_ms(ms + ms / 20 + 30); EXPECT(gl_far() < 0.02f, "%s: late (%.2f)", omni_gliss_name[k], gl_far()); } else wait_ms(ms / 3);
            for (int q = 0; q < 4; q++) { int on = 0; for (int i = 0; i < GB_NVOICE; i++) on += S.v[i].state == V_ON && S.v[i].owner == GB_OWN_LOW && S.v[i].note == lo[0].n[q]; EXPECT(on == 1, "%s: note %d on %d voices", omni_gliss_name[k], lo[0].n[q], on); }
        }
        for (int j = 0; j < OMNI_BTN; j++) keyup(OM_BLACK[j]);
        wait_ms(20); EXPECT(!om_heard() && !low_voices(), "%s left on: %d", omni_gliss_name[k], low_voices());
    }
}
static void gl_linked(int mode)
{
    /* the chords linked: AUTO's, then the clip's own (recorded), on their way before the change, there on it, nothing struck; AUTO off on the way: back */
    om_set(OMV_GLISS, OG_SLOW); om_set(OMV_GMODE, mode); om_set(OMV_AUTO, OA_1); rec_mode = 1; tap(B_REC); wait_ms(100); keydown(1); keyup(1);
    for (int z = 0; z < 2; z++) { int n = 0, at = 0, pre = 0, h0 = S.vis_hit[1]; while (Q.tick < (z ? 8u : 1u) * SEQ_BAR - 100) wait_ms(1); if (z) { wait_ms(300); h0 = S.vis_hit[1]; }   /* (the clip's first chord, after its empty bars: struck) */
        while (Q.tick < (z ? 11u : 4u) * SEQ_BAR + 60) { uint32_t b = om_root * 16u + om_type; float f = gl_far(); pre += gl.pre && f > 0.5f; wait_ms(1); if (om_root * 16u + om_type != b) { n++; at += f < 0.1f; } if (!z && Q.tick > 4 * SEQ_BAR + 40 && Q.recording) { seq_record(&Q, 0, 1); om_set(OMV_AUTO, 0); om_stop(); } }
        EXPECT(n >= 3 - z && at >= n - 1 && pre > 200 && S.vis_hit[1] - h0 <= (z ? 0 : 1), "%s linked: %d chords, %d reached on time, %d ms on the way, %d notes struck", z ? "the clip" : "AUTO", n, at, pre, S.vis_hit[1] - h0); }
}
static void sc_omniglissb(void) { boot_wait(); new_project(0); wait_ms(1500); turn(ENC_ALGORITHM, 1); wait_ms(200); harm[1].scale = 1; sel_oct(1); EXPECT(to_page(PG_GLISS), "GLISS not reached"); gl_walk(1);
    /* LEGATO: the next chord pressed with the last one's key still down: linked; let go before: struck (HOLD on too) */
    om_set(OMV_GLISS, OG_SLIDE); om_set(OMV_GMODE, 2);
    for (int h = 0; h < 2; h++) { om_set(OMV_HOLD, h); keydown(1); wait_ms(700); for (int j = 1; j < 9; j++) { int tied = j & 1, h0 = S.vis_hit[1]; if (!tied) { keyup(OM_BLACK[j - 1]); wait_ms(60); } keydown(OM_BLACK[j]); if (tied) keyup(OM_BLACK[j - 1]);
        EXPECT((S.vis_hit[1] == h0) == tied, "LEGATO, HOLD %d, chord %d: %s", h, j, tied ? "struck, though tied" : "not struck"); EXPECT(low_voices() == 4 && gl_far() > 0.3f, "LEGATO: %d voices, %.2f", low_voices(), gl_far()); wait_ms(700); EXPECT(gl_far() == 0, "LEGATO: not there"); } keyup(OM_BLACK[8]); om_stop(); wait_ms(1500); }
    om_set(OMV_HOLD, 0); gl_linked(2);
    /* the clip, its chords cut short (GATE 50): struck */
    Q.t[1].gate = 50; while (Q.tick < 16 * SEQ_BAR + 100) wait_ms(1); { int h0 = S.vis_hit[1], c0 = om_root * 16 + om_type, n = 0; for (int i = 0; i < 9000; i++) { wait_ms(1); int c = om_root * 16 + om_type; n += c != c0; c0 = c; } EXPECT(n >= 3 && S.vis_hit[1] - h0 >= 4 * n, "LEGATO, the clip's chords let go: %d of them, %d notes struck", n, S.vis_hit[1] - h0); } tap(B_PLAY); }
/* a take: what it writes (WRITE), over what was there (PASS); the knobs' motion holds from a point to the next, a controller's too; a chord's
 * GLISS stays in its clip; OMNI: a chord in the place of another, no echo of its own notes, ACID written as heard */
static int rm_n(int t, int note) { const seq_pat *p = &Q.t[t].pat[Q.t[t].cur]; int n = 0; for (int i = 0; i < p->n; i++) n += note < 0 || p->ev[i].note == note; return n; }
static void rm_to(uint32_t at) { while (Q.playing && Q.tick < at) wait_ms(1); }
static void rm_take(int t) { if (Q.playing) tap(B_PLAY); wait_ms(100); trk = t; tap(B_REC); wait_ms(100); if (!Q.playing) tap(B_PLAY); wait_ms(20); EXPECT(Q.recording && Q.rec_trk == t, "no take on %d", t + 1); }
static void sc_recmodes(void)
{
    boot_wait(); new_project(0); wait_ms(300); rec_mode = 1; seq_set_bpm(&Q, 120.0f);
    /* REC held + KNOB 1, 2: WRITE, PASS; REC itself not touched */
    keydown(26); keyup(26); wait_ms(300); press(B_REC); wait_ms(60); turn(ENC_KNOB1, 1); EXPECT(rec_wr == RW_NOTES, "REC + KNOB 1: WRITE %d", rec_wr); turn(ENC_KNOB2, 1); EXPECT(Q.rec_pass == SEQ_REPLACE, "REC + KNOB 2: PASS %d", Q.rec_pass);
    wait_ms(2500); release(B_REC); wait_ms(100); EXPECT(!recording_armed && !Q.recording, "REC held + a knob: armed"); rec_wr = RW_ALL;
    /* REPLACE: a loop after what is played, nothing else is left; ONCE: REC goes off by itself */
    for (int i = 0; i < 16; i += 2) seq_step_toggle(&Q, 2, i, 40, 100);
    rm_take(2); rm_to(4 * SEQ_TPS); keydown(3); int nt = key_notes[3][0]; wait_ms(60); keyup(3); rm_to(2 * SEQ_BAR + SEQ_BAR / 2);
    EXPECT(rm_n(2, 40) == 0 && rm_n(2, nt) == 1, "REPLACE: %d of the old notes, %d of the new", rm_n(2, 40), rm_n(2, nt));
    tap(B_REC); Q.rec_pass = SEQ_ONCE; wait_ms(100); rm_take(2); rm_to(2 * SEQ_TPS); keydown(5); wait_ms(60); keyup(5); rm_to(SEQ_BAR + SEQ_TPS); EXPECT(Q.recording, "ONCE: off too soon"); rm_to(SEQ_BAR + 3 * SEQ_TPS); EXPECT(!Q.recording && Q.playing, "ONCE: still on"); Q.rec_pass = SEQ_OVER;
    /* a key still down at REC off: written */
    seq_clear(&Q, 2); rm_take(2); rm_to(4 * SEQ_TPS); keydown(4); rm_to(8 * SEQ_TPS); tap(B_REC); wait_ms(60); { const seq_pat *p = &Q.t[2].pat[Q.t[2].cur]; EXPECT(p->n == 1 && p->ev[0].len > 3 * SEQ_TPS && p->ev[0].len < 6 * SEQ_TPS, "a key held at REC off: %d notes, %d long", p->n, p->n ? p->ev[0].len : 0); } keyup(4);
    /* a note played early, QUANT on: not heard twice */
    seq_clear(&Q, 3); Q.t[3].quant = 100; rm_take(3); rm_to(4 * SEQ_TPS - 30); { int h0 = S.vis_hit[3]; keydown(0); wait_ms(5); keyup(0); rm_to(5 * SEQ_TPS); EXPECT(S.vis_hit[3] - h0 == 1 && rm_n(3, -1) == 1, "early, QUANT: struck %d times, %d notes", S.vis_hit[3] - h0, rm_n(3, -1)); }
    tap(B_REC); tap(B_PLAY); wait_ms(200);
    /* WRITE: NOTES no knob, MOTION no note; the motion holds between its points, from the value before at the loop's start; a controller's too */
    seq_clear(&Q, 2); trk = 2; tap(B_EDIT); wait_ms(100); const seq_pat *p = &Q.t[2].pat[Q.t[2].cur];
    rec_wr = RW_NOTES; rm_take(2); midi_send(0xB2, 74, 20); keydown(3); wait_ms(100); keyup(3); wait_ms(50); EXPECT(p->n == 1 && !p->nlock, "NOTES: %d notes, %d locks", p->n, p->nlock); tap(B_REC); wait_ms(100);
    int cut = gb_edesc[ENG_ACID].cut; seq_clear(&Q, 2); rec_wr = RW_MOTION; rm_take(2); rm_to(4 * SEQ_TPS + 20); midi_send(0xB2, 74, 100); keydown(3); wait_ms(100); keyup(3); rm_to(8 * SEQ_TPS + 20); midi_send(0xB2, 74, 60); wait_ms(50);
    EXPECT(!p->n && p->nlock == 3, "MOTION: %d notes, %d points", p->n, p->nlock); tap(B_REC);
    for (int st = 1; st < 16; st += 3) { rm_to(2 * SEQ_BAR + (uint32_t)st * SEQ_TPS + 40); int v = gb_iv(S.trk[2].patch.p[cut], 0, 127), w = st < 4 ? 20 : st < 8 ? 100 : 60; EXPECT(abs(v - w) <= 1, "the motion, step %d: %d, not %d", st + 1, v, w); }
    /* the hand over it, REC off: till PLAY */
    midi_send(0xB2, 74, 90); rm_to(3 * SEQ_BAR + 6 * SEQ_TPS); EXPECT(abs(gb_iv(S.trk[2].patch.p[cut], 0, 127) - 90) <= 1 && p->nlock == 3, "the hand over the motion: %d", gb_iv(S.trk[2].patch.p[cut], 0, 127));
    tap(B_PLAY); wait_ms(100); tap(B_PLAY); wait_ms(100); rm_to(6 * SEQ_TPS); EXPECT(abs(gb_iv(S.trk[2].patch.p[cut], 0, 127) - 100) <= 1, "PLAY: the motion not back"); tap(B_PLAY); wait_ms(100); check_project_roundtrip("motion"); rec_wr = RW_ALL;
    /* OMNI: GLISS in the clip, whatever is chosen since; a chord over another takes its place, the next keeps its own GLISS */
    seq_clear(&Q, 2); trk = 1; harm[1].scale = 1; wait_ms(100); sel_oct(1); om_set(OMV_ACID, 0); om_set(OMV_HOLD, 0); om_set(OMV_GLISS, OG_SLOW); p = &Q.t[1].pat[Q.t[1].cur];
    rm_take(1); rm_to(20); keydown(1); rm_to(7 * SEQ_TPS); keyup(1); rm_to(8 * SEQ_TPS); keydown(3); rm_to(15 * SEQ_TPS); keyup(3); tap(B_REC); wait_ms(50); int nl = p->nlock;
    EXPECT(p->n == 8 && nl == 5 && seq_move_get(p, 9, SEQ_LK_GLISS, 0) == OG_SLOW, "GLISS in the clip: %d notes, %d points", p->n, nl);
    tap(B_PLAY); wait_ms(100); om_set(OMV_GLISS, OG_RISE); EXPECT(seq_move_get(p, 0, SEQ_LK_GLISS, 0) == OG_SLOW, "GLISS chosen stopped: the clip's changed"); tap(B_PLAY); rm_to(SEQ_BAR + 2 * SEQ_TPS); EXPECT(gl_in && om[OMV_GLISS] == OG_SLOW && om_yours()[OMV_GLISS] == OG_RISE, "the clip's GLISS: %d", om[OMV_GLISS]);
    { uint32_t s0 = state_sig(); rm_to(SEQ_BAR + 12 * SEQ_TPS); EXPECT(s0 == state_sig(), "the clip's GLISS shows the project unsaved"); }
    int old = p->ev[0].note; rm_take(1); rm_to(30); keydown(5); EXPECT(!gl_in && om[OMV_GLISS] == OG_RISE, "by hand: not yours"); rm_to(6 * SEQ_TPS); keyup(5); wait_ms(60); tap(B_REC); wait_ms(50);
    { int c = 0, o = 0; for (int i = 0; i < p->n; i++) if (p->ev[i].tick < 4 * SEQ_TPS) { c++; o += p->ev[i].note == old; } EXPECT(p->n == 8 && c == 4 && !o, "a chord over another: %d notes, %d on the beat, %d old", p->n, c, o); }
    EXPECT(seq_move_get(p, 3, SEQ_LK_GLISS, 0) == OG_RISE && seq_move_get(p, 8, SEQ_LK_GLISS, 0) == OG_SLOW, "each its GLISS: %d, %d", seq_move_get(p, 3, SEQ_LK_GLISS, 0), seq_move_get(p, 8, SEQ_LK_GLISS, 0)); tap(B_PLAY); wait_ms(100); EXPECT(om[OMV_GLISS] == OG_RISE, "STOP: yours not back"); check_project_roundtrip("GLISS in a clip");
    /* CHORDS: the white keys only heard */
    seq_clear(&Q, 1); om_set(OMV_GLISS, 0); rec_wr = RW_CHORDS; rm_take(1); rm_to(20); keydown(1); keydown(white_key[4]); rm_to(4 * SEQ_TPS); keyup(white_key[4]); keyup(1); rm_to(8 * SEQ_TPS); tap(B_REC); EXPECT(p->n == 4 && !p->nlock, "CHORDS: %d notes, %d locks", p->n, p->nlock); rec_wr = RW_ALL; tap(B_PLAY); wait_ms(800);
    /* ACID over the clip's chord: played back as it was played */
    seq_clear(&Q, 1); om_set(OMV_HOLD, 1); om_set(OMV_ACID, 1); tapkey(5); wait_ms(100); { int any = 0; for (int i = 0; i < 12; i++) any |= om_sh[i]; EXPECT(any, "ACID does not follow (root %d)", om_root); } seq_clear(&Q, 2);
    rm_take(2); rm_to(2 * SEQ_TPS); { int k3 = white_key[3]; keydown(k3); int n = key_notes[k3][0]; wait_ms(100); keyup(k3); wait_ms(30); tap(B_REC); const seq_pat *a = &Q.t[2].pat[Q.t[2].cur]; int g = a->n ? a->ev[0].note : -1; EXPECT(a->n == 1 && g == n, "ACID over OMNI: played %d, back %d", n, g); } tap(B_PLAY); om_stop(); om_set(OMV_HOLD, 0); wait_ms(800);
    /* OMNI's notes sent, and sent back by the computer: one chord, not chords of chords */
    MC.out = MIDI_OUT_SEQ; static uint8_t pk[4096][4]; tw_usb_take_out(pk, 4096); midi_send(0x91, 54, 100); int out = 0;
    for (int i = 0; i < 40; i++) { wait_ms(10); uint32_t n = tw_usb_take_out(pk, 4096); for (uint32_t j = 0; j < n; j++) if ((pk[j][1] & 0xE0) == 0x80) { out++; tw_usb_put_in(pk[j]); } }
    EXPECT(out == 4 && low_voices() == 4, "echo: %d notes sent, %d voices", out, low_voices()); midi_send(0x81, 54, 0);
    for (int i = 0; i < 40; i++) { wait_ms(10); uint32_t n = tw_usb_take_out(pk, 4096); for (uint32_t j = 0; j < n; j++) if ((pk[j][1] & 0xE0) == 0x80) { out++; tw_usb_put_in(pk[j]); } }
    EXPECT(out == 8 && !om_heard(), "echo, let go: %d messages, %d held", out, om_heard());
}
static void sc_omnigliss(void)
{
    static const char *const SND[OG_N] = { 0, "PROPHET600", "WARM STG", "WARM STG", "STRINGS 1", "DIGI PAD", "PROPHET600", "WARM STG", "WARM STG", "STRINGS 1", "SAWS PAD1B", "PROPHET600", "RHODOS", "SAWS PAD1B", "STRG ENS 1", "SYN-ORCH", "ANALOG PAD" };
    int ex = getenv("GLISS_EX") ? atoi(getenv("GLISS_EX")) : 0, as = getenv("GLISS_AS") ? atoi(getenv("GLISS_AS")) : ex;   /* (GLISS_AS=0..16: that sound with another preset; GLISS_RT=0..10 a RATE; GLISS_MODE=0 LINK 1 STRIKE 2 LEGATO; GLISS_BEAT=1: playing, on its grid, HALO alone) */
    boot_wait(); new_project(0); wait_ms(1500); turn(ENC_ALGORITHM, 1); wait_ms(200); harm[1].scale = 1;
    if (ex > 0 && ex < OG_N) {
        for (int i = 0; i < 168 && strncmp(snd_name(preset_origin(preset_of[1])), SND[ex], strlen(SND[ex])); i++) turn(ENC_PRESETS, 1);
        EXPECT(!strncmp(snd_name(preset_origin(preset_of[1])), SND[ex], strlen(SND[ex])), "no sound %s", SND[ex]);
        int bpm = ex == OG_XSLOW ? 48 : 96; seq_set_bpm(&Q, (float)bpm); sel_oct(1); om_set(OMV_AUTO, OA_1); om_set(OMV_LOOP, 1); om_set(OMV_GLISS, as); if (getenv("GLISS_RT")) om_set(OMV_GRATE, atoi(getenv("GLISS_RT"))); if (getenv("GLISS_MODE")) om_set(OMV_GMODE, atoi(getenv("GLISS_MODE"))); wait_ms(400);
        int beat = getenv("GLISS_BEAT") != 0, rt = om[OMV_GRATE]; if (beat) { if (rt >= 6) om_set(OMV_AUTO, rt >= 7 ? OA_4 : OA_2); }
        char nm[40]; snprintf(nm, sizeof nm, "%02d-%s", ex, omni_gliss_name[as]); strcat(nm, om[OMV_GMODE] == 2 ? "-LEGATO" : om[OMV_GMODE] ? "-STRIKE" : "-LINK"); if (beat) { strcat(nm, "-"); strcat(nm, GLISS_RATE[rt]); } for (char *p = nm; *p; p++) if (*p == ' ' || *p == '/') *p = '-';
        wav_on(nm); wait_ms(50);
        if (om[OMV_GMODE] == 2) {                     /* LEGATO, by hand: a chord a bar, two by two: the second tied to the first (its key still down), the next one apart */
            om_set(OMV_AUTO, 0); int bar = 240000 / bpm; for (int j = 0; j < 8; j++) { keydown(OM_BLACK[j]); if (j & 1) { wait_ms(80); keyup(OM_BLACK[j - 1]); wait_ms(bar * 3 / 4 - 80); keyup(OM_BLACK[j]); wait_ms(bar / 4); } else wait_ms(bar); }
            wait_ms(2500); return; }
        if (beat) tap(B_PLAY); keydown(1); keyup(1); wait_ms((rt >= 7 && beat ? 16 : 8) * 240000 / bpm - 100); if (beat) tap(B_PLAY); om_set(OMV_AUTO, 0); om_stop(); wait_ms(2500); return;
    }
    sel_oct(1); EXPECT(to_page(PG_GLISS), "GLISS not reached"); wait_ms(100); shot("gliss-off");
    keydown(1); EXPECT(gl_far() == 0, "OFF glides"); keydown(3); keyup(1); EXPECT(gl_far() == 0, "OFF glides"); keyup(3); wait_ms(2500);
    gl_walk(0);
    /* struck again on the way, no voice jumps: SLOWER goes on from where each has got to, a note both chords have too */
    om_set(OMV_GLISS, OG_SLOWER); keydown(1); wait_ms(1600); for (int j = 1; j < 8; j++) {
        float p[4], q[4]; for (int z = 0; z < 2; z++) { float *x = z ? q : p; int n = 0; for (int i = 0; i < GB_NVOICE; i++) if (S.v[i].state == V_ON && S.v[i].owner == GB_OWN_LOW && n < 4) { int a = n++; while (a && x[a - 1] > S.v[i].pitch) { x[a] = x[a - 1]; a--; } x[a] = S.v[i].pitch; } EXPECT(n == 4, "%d voices", n); if (!z) { keydown(OM_BLACK[j]); keyup(OM_BLACK[j - 1]); } }
        for (int i = 0; i < 4; i++) EXPECT(fabsf(p[i] - q[i]) < 0.8f, "chord %d, voice %d jumps from %.2f to %.2f", j, i, p[i], q[i]); wait_ms(400); }
    for (int j = 0; j < OMNI_BTN; j++) keyup(OM_BLACK[j]);
    /* CO+DI: the four at one pitch halfway */
    om_set(OMV_GLISS, OG_CD); keydown(1); wait_ms(1000); keydown(3); keyup(1); { float best = 99; for (int m = 0; m < 900; m++) { wait_ms(1); float lo_ = 200, hi = 0; for (int i = 0; i < GB_NVOICE; i++) if (S.v[i].state == V_ON && S.v[i].owner == GB_OWN_LOW) { lo_ = fminf(lo_, S.v[i].pitch); hi = fmaxf(hi, S.v[i].pitch); } best = fminf(best, hi - lo_); } EXPECT(best < 0.5f, "CO+DI: never nearer than %.2f", best); } keyup(3); wait_ms(300);
    /* GATHER: notches (each rest on a note), a rest all together, then the chord; its voices' pitches, for a picture: gather.txt */
    for (int g = 0; g < 3; g++) { static const uint8_t K[3] = { OG_GATHER, OG_BLOOM, OG_STEPS }; om_set(OMV_GLISS, K[g]); keydown(1); wait_ms(2200); keydown(3); keyup(1);
        char fn[300]; snprintf(fn, sizeof fn, "%s/%s.txt", tw_out, omni_gliss_name[K[g]]); FILE *tf = fopen(fn, "w"); int rest = 0, off = 0, one = 0; float was_[4] = { 0 };
        for (int m = 0; m < 2100; m += 5) { wait_ms(5); float lo_ = 200, hi = 0; for (int q = 0; q < 4; q++) for (int i = 0; i < GB_NVOICE; i++) if (S.v[i].state == V_ON && S.v[i].owner == GB_OWN_LOW && S.v[i].note == lo[0].n[q]) { float p = S.v[i].pitch; fprintf(tf, "%.3f ", p); lo_ = fminf(lo_, p); hi = fmaxf(hi, p); if (p == was_[q]) { rest++; off += fabsf(p - roundf(p)) > 0.01f; } was_[q] = p; } fprintf(tf, "\n"); one += hi - lo_ < 0.02f; }
        fclose(tf); EXPECT(rest > 100 && off < 8, "%s: %d rests, %d between notes", omni_gliss_name[K[g]], rest, off); EXPECT(K[g] == OG_STEPS || one > 30, "%s: together %d ms", omni_gliss_name[K[g]], one * 5); EXPECT(gl_far() == 0, "%s: not there", omni_gliss_name[K[g]]); keyup(3); wait_ms(300); }
    /* TIME; a strum; the white keys go straight */
    om_set(OMV_GLISS, OG_SLIDE); int v0 = om[OMV_GRATE]; turn(ENC_KNOB2, 2); EXPECT(om[OMV_GRATE] == v0 + 2, "RATE %d", om[OMV_GRATE]); turn(ENC_KNOB3, 2); turn(ENC_KNOB4, -2); EXPECT(om[OMV_GNOTCH] == 2 && om[OMV_GSPRD] == 2, "NOTCH %d, SPREAD %d", om[OMV_GNOTCH], om[OMV_GSPRD]); wait_ms(1500); shot("gliss-mod");
    EXPECT(to_page(PG_OMNI), "OMNI not reached"); shot("gliss-chords"); turn(ENC_KNOB4, 1); EXPECT(!om[OMV_GNOTCH] && om[OMV_GSPRD] == 4 && om[OMV_GRATE] != v0 + 2, "another preset: not its own settings"); wait_ms(100); shot("gliss-pick"); EXPECT(V.om == 4, "GLISS turned on the OMNI page: not its picture (%d)", V.om); wait_ms(2500); EXPECT(V.om == 3, "then the chords again (%d)", V.om);
    turn(ENC_KNOB4, -20); EXPECT(!om[OMV_GLISS], "OFF: %d", om[OMV_GLISS]); EXPECT(to_page(PG_GLISS), "GLISS not reached"); turn(ENC_KNOB2, 1); EXPECT(om[OMV_GLISS] == OG_SLIDE && om[OMV_GRATE] == v0 + 1, "OFF, a setting turned: %d, RATE %d", om[OMV_GLISS], om[OMV_GRATE]); turn(ENC_KNOB2, -1);
    om_set(OMV_SMODE, SM_UP); om_set(OMV_SSTR, 4); keydown(1); wait_ms(400); keydown(3); keyup(1); wait_ms(90); EXPECT(gl_far() > 0.1f, "a strum does not glide"); wait_ms(400); EXPECT(low_voices() == 4 && gl_far() == 0, "a strum: %d voices", low_voices()); keyup(3); om_set(OMV_SMODE, 0);
    wait_ms(300); keydown(white_key[4]); EXPECT(gl_far() == 0, "a white key glides"); keyup(white_key[4]);
    /* RATE on the machine's grid: playing, a chord struck anywhere, each leg ends on a line of 1/8 (GATHER: 5 legs) */
    om_set(OMV_GLISS, OG_GATHER); om_set(OMV_GRATE, 4); tap(B_PLAY); wait_ms(100); { int off = 0, n = 0; for (int j = 0; j < 14; j++) { int b = OM_BLACK[j % 7]; keydown(b); wait_ms(3); int legs = -1;
        for (int m = 0; m < 1900; m++) { int w = -1; for (int i = 0; i < GB_NVOICE; i++) if (S.v[i].state == V_ON && S.v[i].owner == GB_OWN_LOW) w = S.v[i].nway ? S.v[i].iway : 9; if (legs >= 0 && w != legs) { int d = (int)(Q.tick % 192u); n++; off += d > 6 && d < 186; } legs = w; wait_ms(1); } keyup(b); wait_ms(37 + j * 29 % 190); }
        EXPECT(n >= 65 && !off, "the grid: %d of %d legs off it", off, n); } tap(B_PLAY); wait_ms(300);
    /* AUTO recorded; the clip then glides by itself, as it was played */
    om_set(OMV_GLISS, OG_XSLOW); om_set(OMV_AUTO, OA_1); keydown(1); keyup(1); { int at = 0, n = 0; for (int i = 0; i < 9000; i++) { int b = om_cur; float f = gl_far(); wait_ms(1); if (om_cur != b) { n++; at += f < 0.02f; } } EXPECT(n >= 3 && at == n, "XSLOW under AUTO: %d chords of %d reached", at, n); } om_set(OMV_AUTO, 0); om_stop(); wait_ms(300);
}
static void sc_omniglissa(void)                              /* AUTO, the clip */
{
    boot_wait(); new_project(0); wait_ms(1500); turn(ENC_ALGORITHM, 1); wait_ms(200); harm[1].scale = 1; sel_oct(1);
    gl_linked(0);
    tap(B_PLAY); wait_ms(300); seq_clear(&Q, 1); om_stop(); wait_ms(1500);
    om_set(OMV_HOLD, 1); om_set(OMV_AUTO, OA_1); keydown(1); keyup(1); for (int i = 0; i < 4000 && !(gl.pre && gl_far() < 0.5f); i++) wait_ms(1); EXPECT(gl.pre, "never on its way"); om_set(OMV_AUTO, 0); wait_ms(600); EXPECT(gl_far() == 0, "not back"); for (int i = 0; i < GB_NVOICE; i++) if (S.v[i].state == V_ON && S.v[i].track == 1) EXPECT(S.v[i].pitch == S.v[i].note, "left on %.2f, note %d", S.v[i].pitch, S.v[i].note); om_stop(); om_set(OMV_HOLD, 0); wait_ms(500);
    om_set(OMV_GLISS, OG_RISE); om_set(OMV_AUTO, OA_1); rec_mode = 1; tap(B_REC); wait_ms(100); keydown(1); keyup(1);
    while (Q.tick < 2 * SEQ_BAR - 20) wait_ms(1); { float f = 0; for (int i = 0; i < 100; i++) { wait_ms(1); f = fmaxf(f, gl_far()); } EXPECT(f > 6, "AUTO does not glide (%.2f)", f); }
    while (Q.tick < 4 * SEQ_BAR + 40) wait_ms(1); seq_record(&Q, 0, 1); om_set(OMV_AUTO, 0); om_stop(); wait_ms(100);
    { float f = 0; int hits = 0; for (int i = 0; i < 9000; i++) { wait_ms(1); float g = gl_far(); hits += g > 6 && f <= 6; f = g; } EXPECT(hits >= 3, "the clip: %d chords glide", hits); }
    tap(B_PLAY); wait_ms(400); om_set(OMV_GLISS, OG_OPEN); om_set(OMV_GRATE, 7); om_set(OMV_GSPRD, 6); { uint8_t kp[OMNI_BYTES]; memcpy(kp, om, sizeof kp); save_project(1); wait_ms(2500); omni_default(om); load_project(); wait_ms(1500); EXPECT(!memcmp(kp, om, sizeof kp), "not kept with the project"); }
}
/* OMNI's STRUM: its pages, each mode by the keys, a rhythm, with GLISS, by AUTO, recorded and by HALO's clip, a save; no voice left on */
static float st_t[16]; static int st_nt[16], st_k;             /* the notes struck: when (ms), which */
static void st_listen(int ms)                                 /* what HALO starts in the next ms */
{
    st_k = 0; static uint32_t age[GB_NVOICE]; for (int i = 0; i < GB_NVOICE; i++) age[i] = S.v[i].age;
    double t0 = tw_s(); while (tw_s() < t0 + ms * 0.001) { wait_ms(1); for (int i = 0; i < GB_NVOICE; i++) if (S.v[i].state == V_ON && S.v[i].track == 1 && S.v[i].age != age[i]) { age[i] = S.v[i].age; if (st_k < 16) { st_t[st_k] = (float)(tw_s() - t0) * 1000.0f; st_nt[st_k++] = S.v[i].note; } } }
}
static int st_on(void) { int n = 0; for (int i = 0; i < GB_NVOICE; i++) n += S.v[i].state == V_ON && S.v[i].track == 1; return n; }
static void sc_omnistrum(void)
{
    boot_wait(); new_project(0); wait_ms(1500); turn(ENC_ALGORITHM, 1); wait_ms(200); harm[1].scale = 1; sel_oct(1);
    EXPECT(to_page(PG_STRUM), "STRUM not reached"); wait_ms(100); shot("strum-off"); keydown(1); wait_ms(5); EXPECT(low_voices() == 4, "OFF: %d voices", low_voices()); keyup(1); wait_ms(300);
    turn(ENC_KNOB2, 1); EXPECT(om[OMV_SMODE] == SM_UP && om[OMV_STIME] == 7, "OFF, TIME turned: MODE %d, TIME %d", om[OMV_SMODE], om[OMV_STIME]); turn(ENC_KNOB2, 3);
    for (int m = 1; m < SM_N; m++) {
        om_set(OMV_SMODE, m); wait_ms(100); { char b[16]; snprintf(b, sizeof b, "strum-%d", m); shot(b); }
        for (int z = 4; z <= 8; z += 2) {
            om_set(OMV_SSTR, z); tw_keys |= 2u; st_listen(280); float d = st_k ? st_t[st_k - 1] - st_t[0] : 0;
            EXPECT(st_k == z && low_voices() == z && d > 160 && d < 176, "%s, %d strings: %d struck, %d on, over %.0f ms", STRUM_MODE[m], z, st_k, low_voices(), d);
            int up = 0; for (int i = 1; i < st_k; i++) up += st_nt[i] > st_nt[i - 1];
            if (m == SM_UP) EXPECT(up == z - 1, "UP: %d rise", up); if (m == SM_DOWN) EXPECT(!up, "DOWN: %d rise", up);
            keyup(1); wait_ms(250); EXPECT(!low_voices() && !om_heard(), "%s: %d left on", STRUM_MODE[m], low_voices());
        }
    }
    /* let go on its way: the rest never sounds; another chord on its way: that one alone */
    om_set(OMV_SMODE, SM_UP); om_set(OMV_SSTR, 8); keydown(1); wait_ms(60); keyup(1); wait_ms(300); EXPECT(!low_voices(), "let go early: %d on", low_voices());
    keydown(1); wait_ms(60); keydown(3); keyup(1); wait_ms(300); EXPECT(low_voices() == 8, "a chord over another: %d on", low_voices()); keyup(3); wait_ms(200);
    /* the white keys beside eight strings, HARP too */
    om_set(OMV_SUS, 100); keydown(1); wait_ms(250); for (int i = 0; i < 9; i++) { tapkey(white_key[i]); wait_ms(20); EXPECT(low_voices() == 8, "white note %d: the chord has %d voices", i, low_voices()); } keyup(1); wait_ms(6000); om_set(OMV_SUS, 30);
    /* the second page, the rhythm by hand, stopped: FOLK at 1/8, ALT down on the off places */
    EXPECT(to_page(PG_STRUM2), "STRUM 2 not reached"); om_set(OMV_SMODE, SM_ALT); om_set(OMV_STIME, 3); om_set(OMV_SSTR, 6); turn(ENC_KNOB1, 4); turn(ENC_KNOB3, -20); turn(ENC_KNOB4, 10); EXPECT(om[OMV_SRHY] == 4 && om[OMV_SVEL] < 100 && om[OMV_SHUM] > 0, "STRUM 2's knobs: %d %d %d", om[OMV_SRHY], om[OMV_SVEL], om[OMV_SHUM]); wait_ms(1600); shot("strum-rhythm");
    om_set(OMV_SVEL, 100); om_set(OMV_SHUM, 0); seq_set_bpm(&Q, 120); tw_keys |= 2u;
    { static const char F[9] = "x.xx.xxx"; double b0 = tw_s(); for (int p = 0; p < 16; p++) { st_listen((int)((b0 + 0.2 + p * 0.25 - tw_s()) * 1000.0)); EXPECT(st_k == (F[p & 7] == 'x' ? 6 : 0), "FOLK, place %d: %d struck", p, st_k); if (st_k == 6) EXPECT((st_nt[0] < st_nt[5]) == !(p & 1), "FOLK, place %d: the wrong way", p); EXPECT(low_voices() == 6, "place %d: %d on", p, low_voices()); } }
    keyup(1); wait_ms(500); EXPECT(!low_voices(), "the rhythm goes on: %d", low_voices());
    /* playing, AUTO: on the grid, nothing twice at a change of chord; OFF: silent on the beat */
    om_set(OMV_SMODE, SM_UP); om_set(OMV_STIME, 0); om_set(OMV_SSTR, 4); om_set(OMV_AUTO, OA_1);
    for (int y = 1; y < ST_YN; y++) { om_set(OMV_SRHY, y); tap(B_PLAY); keydown(1); keyup(1); while (Q.tick < SEQ_BAR - 40) wait_ms(1);
        int bad = 0, n = 0, h = S.vis_hit[1], was = 0; uint32_t g = 0; while (Q.tick < 5 * SEQ_BAR - 40) { wait_ms(1); int d = (uint8_t)(S.vis_hit[1] - h); h = S.vis_hit[1]; n += d; if (d && !was) { g = Q.tick; bad += (g % 192u) > 16u || !strum_place(om, g / 192u); } was = d; }
        int want = 0; for (uint32_t p = 8; p < 40; p++) want += 4 * (strum_place(om, p) > 0); EXPECT(!bad && n == want, "AUTO, %s: %d off their place, %d struck of %d", STRUM_RHYTHM[y], bad, n, want);
        tap(B_PLAY); om_stop(); wait_ms(500); EXPECT(!st_on(), "AUTO, %s: %d left on", STRUM_RHYTHM[y], st_on()); }
    /* with GLISS: LINK, the chord goes into the next, the strings over it struck; STRIKE */
    om_set(OMV_AUTO, 0); om_set(OMV_SRHY, 0); om_set(OMV_SSTR, 7); om_set(OMV_STIME, 6);
    for (int g = 0; g < 2; g++) { om_set(OMV_GLISS, g ? OG_RISE : OG_SLIDE); om_set(OMV_SRHY, 0); keydown(1); wait_ms(900); for (int j = 1; j < 8; j++) { int h = S.vis_hit[1]; keydown(OM_BLACK[j]); keyup(OM_BLACK[j - 1]); wait_ms(100); EXPECT((uint8_t)(S.vis_hit[1] - h) == (g ? 7 : 3) && low_voices() == 7, "GLISS %d: %d struck, %d on", g, (uint8_t)(S.vis_hit[1] - h), low_voices()); wait_ms(800); EXPECT(gl_far() == 0, "GLISS: not there"); } keyup(OM_BLACK[7]); wait_ms(300); EXPECT(!low_voices(), "GLISS: %d left on", low_voices()); }
    om_set(OMV_GLISS, 0);
    /* recorded: the chord's four notes on their beat; the clip strums them, STRINGS and all, GLISS or not; stopped: nothing left on */
    om_set(OMV_AUTO, OA_1); om_set(OMV_LOOP, 0); rec_mode = 1; tap(B_REC); wait_ms(100); keydown(1); keyup(1); while (Q.tick < 4 * SEQ_BAR + 40) wait_ms(1); seq_record(&Q, 0, 1); om_set(OMV_AUTO, 0); om_stop();
    { const seq_pat *p = &Q.t[1].pat[Q.t[1].cur]; int off = 0; for (int i = 0; i < p->n; i++) off += p->ev[i].tick % SEQ_BAR != 0; EXPECT(p->n == 16 && !off, "recorded: %d notes, %d off the beat", p->n, off); }
    for (int g = 0; g < 4; g++) { om_set(OMV_GLISS, g & 1 ? OG_SLIDE : 0); om_set(OMV_SRHY, g & 2 ? 4 : 0); while (Q.tick % SEQ_BAR < SEQ_BAR - 60) wait_ms(1); wait_ms(2300);
        for (int b = 0; b < 4; b++) { while (Q.tick % SEQ_BAR < SEQ_BAR - 40) wait_ms(1); int h = S.vis_hit[1]; while (Q.tick % SEQ_BAR > 60) wait_ms(1); wait_ms(80); int d = (uint8_t)(S.vis_hit[1] - h); EXPECT(d == (g & 1 ? 3 : 7), "the clip, GLISS %d RHYTHM %d: %d struck", g & 1, g & 2, d); wait_ms(200); EXPECT(st_on() == 7, "the clip: %d on", st_on()); } }
    tap(B_PLAY); wait_ms(500); EXPECT(!st_on(), "the clip stopped: %d left on", st_on());
    /* the clip's notes let go one before the other, the next chord over the rest: no string over them left on */
    { om_set(OMV_GLISS, 0); om_set(OMV_SRHY, 0); om_set(OMV_SSTR, 8); om_set(OMV_STIME, 0); seq_pat *p = &Q.t[1].pat[Q.t[1].cur]; for (int i = 0; i < p->n; i++) p->ev[i].len = (uint16_t)(i % 4 == 1 ? SEQ_BAR / 2 : SEQ_BAR + 60);
      tap(B_PLAY); for (int b = 0; b < 6; b++) { while (Q.tick % SEQ_BAR > SEQ_BAR - 40) wait_ms(1); while (Q.tick % SEQ_BAR < SEQ_BAR - 40) wait_ms(1); EXPECT(st_on() <= 8, "ends that differ, bar %d: %d on", b, st_on()); } tap(B_PLAY); wait_ms(500); EXPECT(!st_on(), "ends that differ: %d left on", st_on());
      /* a strum longer than the clip's chord, than AUTO's: every string heard all the same */
      for (int i = 0; i < p->n; i++) p->ev[i].len = SEQ_BAR / 4; om_set(OMV_STIME, ST_TN - 1); tap(B_PLAY); wait_ms(50); for (int b = 0; b < 3; b++) { while (Q.tick % SEQ_BAR < SEQ_BAR - 20) wait_ms(1); st_listen(1200); EXPECT(st_k == 8, "a long strum, the clip's bar %d: %d struck", b, st_k); } tap(B_PLAY); wait_ms(500); EXPECT(!st_on(), "a long strum, the clip: %d left on", st_on()); seq_clear(&Q, 1); }
    om_set(OMV_AUTO, OA_HALF); tap(B_PLAY); keydown(1); keyup(1); while (Q.tick % SEQ_BAR < SEQ_BAR - 20) wait_ms(1); st_listen(1010); EXPECT(st_k == 8, "a long strum, AUTO 1/2: %d struck", st_k); tap(B_PLAY); om_stop(); om_set(OMV_AUTO, 0); wait_ms(500);
    /* a chord held: STRINGS turned, STRUM off and on; its rhythm from PLAY's first beat; the ARP takes its four notes */
    om_set(OMV_STIME, 3); om_set(OMV_SSTR, 4); tw_keys |= 2u; wait_ms(200); om_set(OMV_SSTR, 8); wait_ms(100); EXPECT(low_voices() == 8, "STRINGS 8, held: %d", low_voices()); om_set(OMV_SSTR, 5); wait_ms(100); EXPECT(low_voices() == 5, "STRINGS 5, held: %d", low_voices());
    om_set(OMV_SMODE, 0); wait_ms(50); om_set(OMV_SMODE, SM_UP); om_set(OMV_SRATE, 1); om_set(OMV_SRHY, 1); st_listen(1000); EXPECT(st_k >= 15, "OFF, on again, RHYTHM: %d struck", st_k);
    om_set(OMV_SRATE, 0); { int h = S.vis_hit[1]; tap(B_PLAY); while (!Q.playing || Q.tick < 150) wait_ms(1); int n = (uint8_t)(S.vis_hit[1] - h); EXPECT(n == 5 || n == 10, "PLAY, a chord held: %d struck by its first beat", n); } tap(B_PLAY); wait_ms(200); om_set(OMV_SRHY, 0);
    arpc[1].mode = AM_UP; wait_ms(300); EXPECT(A.n == 4, "the ARP on a chord of 5 strings: %d", A.n); arpc[1].mode = AM_OFF; wait_ms(400); EXPECT(low_voices() == 5, "the ARP off: %d strings", low_voices()); keyup(1); wait_ms(300); EXPECT(!st_on(), "let go: %d left on", st_on());
    /* the chord's arpeggiator has the chord: no strum; SEL 2 says so; kept with the project */
    om_set(OMV_GLISS, 0); arpc[1].mode = AM_UP; keydown(1); wait_ms(300); keyup(1); wait_ms(300); arpc[1].mode = AM_OFF; EXPECT(!st_on(), "ARP: %d left on", st_on());
    EXPECT(to_page(PG_SEL2), "SEL 2"); shot("sel2-omni"); { int s0 = strum[1]; turn(ENC_KNOB2, 3); EXPECT(strum[1] == s0, "SEL 2 turns its own STRUM"); }
    { uint8_t kp[OMNI_BYTES]; om_set(OMV_SCURVE, 160); om_set(OMV_SHUM, 40); memcpy(kp, om, sizeof kp); save_project(1); wait_ms(2500); omni_default(om); load_project(); wait_ms(1500); EXPECT(!memcmp(kp, om, sizeof kp), "not kept with the project"); }
}
/* its listening tests: STRUM_EX=1..12, a file each: four chords by AUTO, HALO alone */
static void sc_strumhear(void)
{
    static const struct { const char *nm, *snd, *bank; uint8_t bpm, bars, s[8], gl; } T[] = {   /* MODE TIME CURVE STRINGS · RHYTHM RATE VELO HUMAN */
        { "01-UP-60ms", "NYLON PICK", "POP", 100, 1, { SM_UP, 6, 100, 6, 0, 1, 100, 20 }, 0 },
        { "02-DOWN-130ms", "RHODOS", "LOFI", 84, 1, { SM_DOWN, 9, 100, 6, 0, 1, 60, 25 }, 0 },
        { "03-ALT-CURVE", "GRANDPIANO", "CLASSIC", 92, 1, { SM_ALT, 11, 180, 8, 0, 1, 130, 20 }, 0 },
        { "04-HARPE-1-2", "GRANDPIANO", "AMBIENT", 76, 1, { SM_UP, 19, 100, 8, 0, 1, 70, 10 }, 0 },
        { "05-OUT-1-8", "DIGI PAD", "AMBIENT", 90, 1, { SM_OUT, 17, 100, 8, 0, 1, 100, 0 }, 0 },
        { "06-IN-220ms", "WURLITZER", "SOUL", 88, 1, { SM_IN, 11, 100, 6, 0, 1, 100, 15 }, 0 },
        { "07-BASS-1-8", "RHODOS", "GARAGE", 128, 1, { SM_BASS, 17, 100, 6, 0, 1, 80, 10 }, 0 },
        { "08-RAND-1-4", "SPACEMUSIC", "SPACE", 84, 1, { SM_RAND, 18, 100, 8, 0, 1, 100, 60 }, 0 },
        { "09-FOLK-ALT", "NYLON PICK", "POP", 104, 1, { SM_ALT, 4, 100, 6, 4, 1, 60, 30 }, 0 },
        { "10-BOSSA", "NYLON PICK", "BOSSA", 124, 1, { SM_BASS, 5, 100, 5, 7, 3, 80, 25 }, 0 },
        { "11-FUNK-1-16", "WURLITZER", "DISCO", 108, 1, { SM_ALT, 2, 100, 5, 8, 3, 60, 30 }, 0 },
        { "12-GLISS-LINK", "WARM STG", "AMBIENT", 84, 1, { SM_UP, 18, 100, 8, 0, 1, 100, 10 }, OG_SLOW } };
    int e = getenv("STRUM_EX") ? atoi(getenv("STRUM_EX")) - 1 : 0; if (e < 0 || e >= (int)(sizeof T / sizeof T[0])) return;
    boot_wait(); new_project(0); wait_ms(1500); turn(ENC_ALGORITHM, 1); wait_ms(200);
    for (int i = 0; i < 168 && strncmp(snd_name(preset_origin(preset_of[1])), T[e].snd, strlen(T[e].snd)); i++) turn(ENC_PRESETS, 1);
    EXPECT(!strncmp(snd_name(preset_origin(preset_of[1])), T[e].snd, strlen(T[e].snd)), "no sound %s", T[e].snd);
    seq_set_bpm(&Q, T[e].bpm); sel_oct(1); int b = 0; while (b < omni_user() && strcmp(omni_bank_name(b), T[e].bank)) b++; EXPECT(b < omni_user(), "no bank %s", T[e].bank);
    om_set(OMV_BANK, b == omni_user() ? 0 : b); om_set(OMV_AUTO, OA_1); om_set(OMV_LOOP, 1); om_set(OMV_GLISS, T[e].gl); for (int i = 0; i < 8; i++) om_set(OMV_SMODE + i, T[e].s[i]);
    wait_ms(500); wav_on(T[e].nm); wait_ms(50); tap(B_PLAY); keydown(1); keyup(1); wait_ms((int)(8 * 4 * 60000.0 / T[e].bpm) - 100); om_set(OMV_AUTO, 0); om_stop(); tap(B_PLAY); wait_ms(2000);
}
static void sc_omnihear(void)
{
    /* the white keys (a..p) on a bar's 32 places, one bar then the other; a chord of half a bar takes the first half */
    static const char *const FIG[6][2] = {
        { "fghijkl.........j.......i.......", "lkjihgf.........h.......i......." },     /* the strum, up then down */
        { "g...i...h...j...i...k...j...h...", "j...h...i...g...h...k...i...j..." },     /* eighths */
        { "j.....i.....h.......k.....i.....", "h.....i.....j...........i...h..." },     /* off the beat */
        { "........j.....k.......i.........", "....h...i...j...............k..." },     /* few */
        { "g.i.k.g.i.k.g.i.g.i.k.g.i.k.j.i.", "g.h.i.j.k.j.i.h.g.h.i.j.k.l.k.j." },     /* sixteenths */
        { "........g...h...i...............", "........k...........i...h......." } };   /* slow */
    static const struct { const char *snd; uint8_t bpm, au, fig, n; } T[] = {              /* n chords: 8 = A then B, 16 = LOOP 16 */
        { "SOFT PAD", 100, OA_HALF, 0, 16 }, { "GRANDPIANO", 104, OA_HALF, 1, 16 }, { "RHODOS", 106, OA_1, 2, 8 }, { "WURLITZER", 84, OA_HALF, 2, 16 }, { "DL RHODES4", 72, OA_HALF, 3, 16 },
        { "FMRHODES18", 78, OA_HALF, 3, 16 }, { "VIBRAPHON2", 126, OA_1, 2, 16 }, { "NYLON PICK", 128, OA_1, 2, 16 }, { "STRG ENS 1", 118, OA_1, 2, 16 }, { "HAMMOND2", 122, OA_1, 2, 16 },
        { "RHODES PAD", 120, OA_1, 3, 16 }, { "ANALOG PAD", 130, OA_1, 4, 16 }, { "SAWS PAD1B", 138, OA_1, 4, 16 }, { "SYN-ORCH", 142, OA_1, 1, 16 }, { "WARM STG", 168, OA_2, 3, 8 },
        { "DIGI PAD", 80, OA_1, 5, 8 }, { "PROPHET600", 100, OA_1, 1, 8 }, { "STRINGS 1", 76, OA_1, 5, 8 }, { "SOFT CHOIR", 84, OA_1, 5, 8 }, { "SPACEMUSIC", 76, OA_1, 0, 8 }, { "HAMMOND2", 122, OA_1, 2, 16 },
        { "RHODOS", 132, OA_1, 2, 16 }, { "WURLITZER", 122, OA_1, 2, 16 }, { "PROPHET600", 116, OA_1, 4, 16 }, { "SAWS PAD1B", 126, OA_1, 4, 16 }, { "ANALOG PAD", 123, OA_1, 1, 16 },
        { "SAWS PAD1B", 128, OA_1, 1, 16 }, { "SAWS PAD1B", 75, OA_HALF, 4, 16 }, { "WARM STG", 174, OA_2, 3, 8 }, { "HAMMOND2", 122, OA_1, 3, 16 }, { "RHODES PAD", 120, OA_1, 2, 16 },
        { "DL RHODES4", 82, OA_1, 3, 8 }, { "SYN-ORCH", 150, OA_1, 1, 16 }, { "DIGI PAD", 92, OA_1, 5, 8 },
        { "GRANDPIANO", 112, OA_1, 1, 16 }, { "SAWS PAD1B", 126, OA_1, 4, 16 }, { "DL RHODES4", 96, OA_1, 3, 16 }, { "SOFT PAD", 90, OA_1, 0, 16 },
        { "RHODOS", 118, OA_1, 2, 16 }, { "HAMMOND2", 122, OA_1, 2, 16 }, { "PROPHET600", 116, OA_1, 1, 16 }, { "DIGI PAD", 96, OA_1, 5, 16 },
        { "ANALOG PAD", 130, OA_1, 4, 16 }, { "NYLON PICK", 100, OA_1, 1, 16 }, { "SYN-ORCH", 138, OA_1, 1, 16 }, { "DIGI PAD", 84, OA_1, 5, 8 },
        { "SPACEMUSIC", 92, OA_1, 0, 16 }, { "STRG ENS 1", 116, OA_1, 1, 16 }, { "RHODES PAD", 120, OA_1, 3, 16 }, { "SOFT CHOIR", 88, OA_1, 5, 16 },
        { "HAMMOND2", 112, OA_1, 2, 16 }, { "WURLITZER", 108, OA_1, 2, 16 }, { "RHODOS", 120, OA_1, 3, 16 }, { "STRINGS 1", 92, OA_1, 5, 16 },
        { "RHODES PAD", 120, OA_1, 3, 16 }, { "SAWS PAD1B", 132, OA_1, 4, 16 }, { "WARM STG", 124, OA_1, 1, 16 }, { "STRINGS 1", 84, OA_1, 5, 8 },
        { "GRANDPIANO", 72, OA_1, 1, 8 }, { "HAMMOND2", 122, OA_1, 2, 16 }, { "PROPHET600", 104, OA_1, 1, 16 }, { "DL RHODES4", 80, OA_HALF, 3, 16 },
        { "PROPHET600", 128, OA_1, 4, 16 }, { "SYN-ORCH", 134, OA_1, 1, 16 }, { "SAWS PAD1B", 140, OA_1, 4, 16 }, { "SPACEMUSIC", 84, OA_1, 5, 8 } };
    boot_wait(); new_project(0); wait_ms(1500); turn(ENC_ALGORITHM, 1); wait_ms(200);
    if (getenv("OMNI_LIST")) { for (int i = 0; i < 168; i++) { printf("%d %d %s\n", i, preset_of[1], snd_name(preset_origin(preset_of[1]))); turn(ENC_PRESETS, 1); } return; }
    int only = getenv("OMNI_BANK") ? atoi(getenv("OMNI_BANK")) : 1, x = only - 1, bank = only == 21 ? 9 : only > 21 ? only - 2 : x;
    if (x < 0 || x >= (int)(sizeof T / sizeof T[0]) || bank >= omni_user()) return;
    for (int i = 0; i < 168; i++) { const char *a = snd_name(preset_origin(preset_of[1])); if (!strncmp(a, T[x].snd, strlen(T[x].snd))) break; turn(ENC_PRESETS, 1); }
    EXPECT(!strncmp(snd_name(preset_origin(preset_of[1])), T[x].snd, strlen(T[x].snd)), "no sound %s", T[x].snd);
    seq_set_bpm(&Q, T[x].bpm); sel_oct(1); om_set(OMV_BANK, bank); om_set(OMV_AUTO, T[x].au); om_set(OMV_LOOP, T[x].n == 16 ? 2 : 0);
    if (only == 21) {                                /* the 909: four on the floor, claps, hats off the beat; ACID on the root */
        kit_choose(8);
        for (int st = 0; st < 16; st++) {
            if (!(st & 3)) seq_step_toggle(&Q, 3, st, 0, 110);
            if ((st & 7) == 4) seq_step_toggle(&Q, 3, st, 3, 96);
            if ((st & 3) == 2) seq_step_toggle(&Q, 3, st, 5, 80);
            seq_step_toggle(&Q, 3, st, 4, st & 1 ? 50 : 70);
            if ((0x4A4Au >> st) & 1u) seq_step_toggle(&Q, 2, st, st == 14 ? 48 : 36, 100);
        }
        om_set(OMV_ACID, AF_ROOT);
    }
    wait_ms(600); char w[32]; snprintf(w, sizeof w, "%02d", only); wav_on(w); wait_ms(100);
    double iv = T[x].au == OA_HALF ? 2 : T[x].au == OA_1 ? 4 : 8, beat = 60000.0 / T[x].bpm;   /* (a chord's beats) */
    if (only == 21) tap(B_PLAY);
    double t0 = tw_s(); keydown(1); keyup(1);
    for (int c = 0; c < T[x].n; c++) {
        if (c == 4 && T[x].n == 8) { while (tw_s() < t0 + (c * iv * beat - 3) / 1000) wait_ms(1); keydown(13); keyup(13); }   /* B's first button */
        int half = (int)iv * 8 > 32 ? 32 : (int)iv * 8;
        for (int q = 0; q < (int)iv * 8; q++) {
            char f = FIG[T[x].fig][T[x].au == OA_HALF ? c >> 1 & 1 : c & 1][q % half]; static int on = -1;
            while (tw_s() < t0 + ((c * iv + q / 8.0) * beat) / 1000) wait_ms(1);
            if (f == '.' || getenv("OMNI_BARE")) continue;       /* (OMNI_BARE: the chords alone, to weigh them) */
            if (on >= 0) tw_keys &= ~(1u << on);
            on = white_key[f - 'a']; tw_keys |= 1u << on; wait_ms(12); tw_keys &= ~(1u << on); on = -1;
        }
        if (c == 1) shot("omnihear");
    }
    while (tw_s() < t0 + (T[x].n * iv * beat - 20) / 1000) wait_ms(1);
    EXPECT(low_voices() == 4 && lo_n == 1, "%d chord notes", low_voices()); if (Q.playing) tap(B_PLAY);
    if (lo_n) for (int k = 0; k < 27; k++) if (omni_button(53 + k, OMNI_FM1) == om_cur) tapkey(k);
    EXPECT(!lo_n, "the chord left on"); wait_ms(3500); tw_wav_close(); EXPECT(!om_heard(), "left on: %d", om_heard());
}
/* the MIDI map, whole: every CC on every channel, what it moves printed (tools/midimap.py holds it against the manual's
 * table): one value a CC, on the channel's own track, nothing that has no name */
#define MM_N 160
static float mm_v[NTRK][MM_N];
static void mm_snap(float v[NTRK][MM_N])
{
    memset(v, 0, sizeof mm_v);
    for (int t = 0; t < NTRK; t++) {
        gb_track *k = &S.trk[t]; float *p = v[t]; gb_smooth *s[7] = { &k->level, &k->pan, &k->send_dly, &k->send_rev, &k->send_cho, &k->filt, &k->lcut };
        for (int i = 0; i < SP_N; i++) p[i] = base[t][i];
        for (int i = 0; i < 7; i++) p[50 + i] = s[i]->tgt;
        p[57] = k->wheel;
        if (is_drum(t)) { for (int i = 0; i < 16; i++) { p[64 + i] = k->patch.ddec[i]; p[80 + i] = (float)drum_knob_get(&k->patch, i, GB_DK_DECAY); p[96 + i] = (float)drum_knob_get(&k->patch, i, GB_DK_TONE); }
                          for (int i = 0; i < 12; i++) p[112 + i] = drum_grp[i / 4][i & 3]; }
        if (!t) for (int i = 0; i < 16; i++) { p[64 + i] = kvol[i]; p[80 + i] = kpit[i]; p[96 + i] = kdec[i]; }
    }
}
static void mm_name(int t, int i, char *b)
{
    static const char *const M[8] = { "LEVEL", "PAN", "DELAY", "REVERB", "CHORUS", "HICUT", "LOCUT", "WHEEL" };
    static const char *const D[3] = { "LEVEL", "DECAY", "TONE" }, *const C[3] = { "VOLUME", "PITCH", "DECAY" };
    if (i < 50) { const char *n = pdesc_of(S.trk[t].patch.engine, i)->name; sprintf(b, "p%d:%s", i, n ? n : "?"); }
    else if (i < 58) sprintf(b, "%s", M[i - 50]);
    else if (i < 112) sprintf(b, "%s%d:%s", t ? "sound" : "cell", (i - 64) & 15, (t ? D : C)[(i - 64) >> 4]);
    else sprintf(b, "group%d:%s", (i - 112) & 3, D[(i - 112) >> 2]);
}
static void sc_midimap(void)
{
    static const struct { const char *w; uint8_t src, ch, trk; } W[] = {
        { "usb", MIDI_FROM_USB, 0, 2 }, { "usb", MIDI_FROM_USB, 1, 2 }, { "usb", MIDI_FROM_USB, 2, 1 }, { "usb", MIDI_FROM_USB, 3, 1 }, { "usb", MIDI_FROM_USB, 9, 1 },
        { "trs", MIDI_FROM_TRS, 10, 2 }, { "trs", MIDI_FROM_TRS, 11, 2 }, { "trs", MIDI_FROM_TRS, 12, 1 }, { "trs", MIDI_FROM_TRS, 13, 1 }, { "trs", MIDI_FROM_TRS, 14, 1 },
        { "trs", MIDI_FROM_TRS, 0, 0 }, { "trs", MIDI_FROM_TRS, 0, 1 }, { "trs", MIDI_FROM_TRS, 0, 2 }, { "trs", MIDI_FROM_TRS, 0, 3 } };
    static float was[NTRK][MM_N], b0[NTRK][GB_NPARAM]; static gb_track k0[NTRK]; static uint8_t g0[sizeof drum_grp];
    boot_wait(); new_project(0); wait_ms(1000);
    for (int mode = 0; mode < 3; mode++) {                    /* DUST: SAMPLE, SLICE, KIT */
        int ok = -1; for (int i = 0; i < gb_npresets && ok < 0; i++) if (gb_presets[i].engine == (mode ? ENG_SLICE : ENG_SAMPLE)) { fact_on(0, i); base_from_sound(); if (!mode || dust_kit(&S.trk[0].patch) == (mode == 2)) ok = i; }
        EXPECT(ok >= 0, "DUST mode %d: no sound", mode); wait_ms(200);
        for (int t = 0; t < NTRK; t++) k0[t] = S.trk[t]; memcpy(b0, base, sizeof b0); memcpy(g0, drum_grp, sizeof g0);
        for (unsigned w = 0; w < sizeof W / sizeof W[0]; w++) {
            if (mode && !(W[w].ch == 0 && W[w].src == MIDI_FROM_USB) && W[w].ch != 10) continue;
            for (int cc = 1; cc < 120; cc++) {
                if (cc == 64) continue;
                for (int t = 0; t < NTRK; t++) { S.trk[t].patch = k0[t].patch; S.trk[t].wheel = k0[t].wheel;
                    gb_smooth *a[7] = { &S.trk[t].level, &S.trk[t].pan, &S.trk[t].send_dly, &S.trk[t].send_rev, &S.trk[t].send_cho, &S.trk[t].filt, &S.trk[t].lcut },
                              *b[7] = { &k0[t].level, &k0[t].pan, &k0[t].send_dly, &k0[t].send_rev, &k0[t].send_cho, &k0[t].filt, &k0[t].lcut };
                    for (int i = 0; i < 7; i++) sm_set(a[i], b[i]->tgt); }
                memcpy(base, b0, sizeof b0); memcpy(drum_grp, g0, sizeof g0); kcell_reset(); memset(mix_was, 0, sizeof mix_was); surf_pid = 0;
                trk = W[w].trk; if (W[w].src == MIDI_FROM_TRS) surf_on = 1;
                mm_snap(was); rm_pr = rm_rel = 0;
                uint8_t moved[NTRK][MM_N] = { { 0 } }; uint32_t bt = 0; int sel = 0;
                for (int v = 60, d = 8, n = 0; n < 34; n++) {
                    midi_msg m = { (uint8_t)(0xB0 | W[w].ch), (uint8_t)cc, (uint8_t)v, W[w].src }; midi_in(&m, time_ticks()); bt |= rm_pr | (uint32_t)(ee[ENC_PRESETS] != 0) << 31; sel |= ee[ENC_SELECT] != 0; rm_pr = rm_rel = 0; ee[ENC_PRESETS] = ee[ENC_SELECT] = 0;
                    mm_snap(mm_v); for (int t = 0; t < NTRK; t++) for (int i = 0; i < MM_N; i++) if (fabsf(mm_v[t][i] - was[t][i]) > 0.004f) moved[t][i] = 1;
                    if (v + d > 127) d = -8; if (v + d < 0) d = 8; v += d;
                }
                printf("MAP %d %s %d %d %d", mode, W[w].w, W[w].ch + 1, W[w].trk, cc);
                for (int t = 0; t < NTRK; t++) for (int i = 0; i < MM_N; i++) if (moved[t][i]) { char b[40]; mm_name(t, i, b); printf(" %s/%s", TRK_NAME[t], b); }
                if (bt >> 31) printf(" PRESETS"); if (sel) printf(" SELECT"); if (bt << 1) printf(" BUTTON%x", bt & 0x7FFFFFFFu); if (trk != W[w].trk) printf(" >%s", TRK_NAME[trk]); printf("\n");
                memset(sv, 0, sizeof sv);
            }
        }
    }
}
static const struct { const char *name; void (*fn)(void); } SC[] = {
    { "midimap", sc_midimap }, { "halosound", sc_halosound }, { "kitclip", sc_kitclip }, { "dustgrid", sc_dustgrid }, { "dustslot", sc_dustslot }, { "levels", sc_levels }, { "pagetrk", sc_pagetrk }, { "omnistrum", sc_omnistrum }, { "strumhear", sc_strumhear }, { "pagekeys", sc_pagekeys }, { "pagesafe", sc_pagesafe }, { "asks", sc_asks }, { "values", sc_values },
    { "omni", sc_omni }, { "omnisplit", sc_omnisplit }, { "omniauto", sc_omniauto }, { "omnibass", sc_omnibass }, { "omniharp", sc_omniharp }, { "harphear", sc_harphear }, { "filtshut", sc_filtshut }, { "halomute", sc_halomute }, { "haloadsr", sc_haloadsr }, { "omnihear", sc_omnihear }, { "omnigliss", sc_omnigliss }, { "recmodes", sc_recmodes }, { "omniglissa", sc_omniglissa }, { "omniglissb", sc_omniglissb },
    { "surf", sc_surf }, { "surfsafe", sc_surfsafe }, { "surfhear", sc_surfhear }, { "keptproj", sc_keptproj }, { "allend", sc_allend }, { "ownthings", sc_ownthings }, { "dlytime", sc_dlytime },
    { "freetake", sc_freetake }, { "drums285", sc_drums285 }, { "shape", sc_shape }, { "dmixer", sc_dmixer }, { "savestutter", sc_savestutter }, { "savepat", sc_savepat }, { "oversave", sc_oversave }, { "recsave", sc_recsave }, { "sections", sc_sections }, { "clipknobs", sc_clipknobs }, { "patswitch", sc_patswitch }, { "duck", sc_duck }, { "glue", sc_glue }, { "colour", sc_colour }, { "acidflt", sc_acidflt }, { "acidriff", sc_acidriff }, { "riffhear", sc_riffhear },
    { "boot", sc_boot }, { "load", sc_load }, { "reboot", sc_reboot }, { "sounds", sc_sounds }, { "ukit", sc_ukit }, { "pages", sc_pages }, { "instpages", sc_instpages }, { "dustmodes", sc_dustmodes }, { "patlen", sc_patlen }, { "noteprob", sc_noteprob }, { "dswing", sc_dswing }, { "seqblocks", sc_seqblocks }, { "kitsheet", sc_kitsheet }, { "core2", sc_core2 }, { "follow", sc_follow }, { "pulseplay", sc_pulseplay }, { "charge", sc_charge }, { "dsample", sc_dsample }, { "ukits", sc_ukits }, { "record", sc_record }, { "quantrec", sc_quantrec }, { "groove", sc_groove },
    { "powercut", sc_powercut }, { "aftercut", sc_after_cut }, { "sample", sc_sample },
    { "starter", sc_starter }, { "starter2", sc_starter2 }, { "starterfull", sc_starterfull }, { "startercut", sc_startercut }, { "startercut2", sc_startercut2 }, { "editor", sc_editor },
    { "uicost", sc_uicost }, { "monkey", sc_monkey }, { "midi", sc_midi }, { "rescue", sc_rescue }, { "calib", sc_calib }, { "settings", sc_settings }, { "play", sc_play }, { "fx", sc_fx }, { "editor2", sc_editor2 }, { "serve", sc_serve }, { "vis", sc_vis }, { "banksave", sc_banksave }, { "punch", sc_punch }, { "tour", sc_tour }, { "saveproj", sc_saveproj }, { "scenes", sc_scenes }, { "selwalk", sc_selwalk }, { "punchsnd", sc_punchsnd }, { "midiimp", sc_midiimp }, { "arpall", sc_arpall }, { "chordrec", sc_chordrec }, { "songeng", sc_songeng }, { "midi2", sc_midi2 }, { "savecrackle", sc_savecrackle }, { "pagecost", sc_pagecost }, { "punchbig", sc_punchbig }, { "bigproj", sc_bigproj }, { "bigcut", sc_bigcut }, { "crumb", sc_crumb }, { "nan", sc_nan }, { "kept", sc_kept }, { "fxpages", sc_fxpages }, { "halopre", sc_halopre } };
static void (*tw_sc)(void);
static void *tw_script(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&tw_mx); while (tw_turn != 1) pthread_cond_wait(&tw_cv, &tw_mx); pthread_mutex_unlock(&tw_mx);
    tw_sc();
    digest("end-state.txt");
    tw_done = 1;
    twin_end(0);
    return 0;
}
/* the RAM the FM-1 never clears (fw/ram.ld .lowbss, .bootbss: m-bootloader's and the loader's left-overs): garbage
 * at the start, as there; what reads it before writing it shows (TWIN_RAM=zero: cleared, as before) */
extern uint8_t __start_twlow[], __stop_twlow[];
__attribute__((no_sanitize_address)) static void garble(void *p, size_t n)
{
    volatile uint8_t *b = p; for (size_t i = 0; i < n; i++) b[i] = (uint8_t)(tw_rnd() >> 3);
}
static void garble_all(void)
{
    if (getenv("TWIN_RAM") && !strcmp(getenv("TWIN_RAM"), "zero")) return;
    garble(__start_twlow, (size_t)(__stop_twlow - __start_twlow));
    garble(&S, sizeof S); garble(&busA, sizeof busA); garble(&busB, sizeof busB); garble(abuf, sizeof abuf); garble(&Q, sizeof Q);
    garble(&HIST, sizeof HIST); garble(pmem, sizeof pmem); garble(sbuf, sizeof sbuf); garble(&PS, sizeof PS); garble(&tb, sizeof tb);
    garble(ft_ev, sizeof ft_ev);
}
int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "twin SCENARIO OUTDIR [FLASH] [SEED]\n"); return 2; }
#ifdef TW_FPE
    feenableexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW);   /* (as an FM-1 with its float traps on would: a fault) */
#endif
    for (unsigned i = 0; i < sizeof SC / sizeof SC[0]; i++) if (!strcmp(SC[i].name, argv[1])) tw_sc = SC[i].fn;
    if (!tw_sc) { fprintf(stderr, "no scenario %s\n", argv[1]); return 2; }
    tw_out = argv[2];
    if (argc > 4) tw_seed = strtoull(argv[4], 0, 0) * 0x9E3779B97F4A7C15ull + 1;
    srand((unsigned)tw_seed);
    memset(tw_flash, 0xFF, TW_FLASH);
    FILE *f = argc > 3 && strcmp(argv[3], "-") ? fopen(argv[3], "rb") : 0;
    if (f) { size_t n = fread(tw_flash, 1, TW_FLASH, f); fclose(f); (void)n; }
    else {                                             /* blank: m-bootloader's place, the firmware's area installed */
        FILE *a = fopen("build/fw/fw.area", "rb");
        if (!a) { fprintf(stderr, "build/fw/fw.area: build the firmware first\n"); return 2; }
        size_t n = fread(tw_flash + 0x4000, 1, TW_FLASH - 0x4000, a); fclose(a); (void)n;
        memset(tw_flash, 0x00, 0x4000);
        /* the FM-1 ships no factory samples (fw/build.sh: assets/samples-none.bin); the twin puts the
         * test bank in the bank's place, its sounds the scenarios' material (DUST's default sound, the slots sent) */
        FILE *tb = fopen("assets/samples.bin", "rb");
        if (tb) { size_t m = fread(tw_flash + 0x4000 + SMP_BANK_AT, 1, TW_FLASH - 0x4000 - SMP_BANK_AT, tb); fclose(tb); (void)m; }
    }
    /* the sounds DUST comes with: for their own scenarios; the others' FM-1 had them and erased them */
    if (!f && tw_sc == sc_starterfull) starter_mine(2, 300);
    else if (!f && tw_sc == sc_startercut) starter_mine(1, 0);
    else if (!f && tw_sc != sc_starter) { pool_dir d; memset(&d, 0, sizeof d); d.given = STARTER_SET; tw_pool_put(&d); }
    memcpy(tw_was, tw_flash, TW_FLASH);
    tw_flash_init();
    garble_all();
    tw_turn = 0; tw_wake = 0;
    pthread_t th; pthread_create(&th, 0, tw_script, 0);
    app_main(60);
    return 0;
}
