/* SPDX-License-Identifier: GPL-3.0-only
 * SLICE's tables (slice.h): run in the main loop, from the flash window (fw/ram.ld .xtext), when a material comes
 * (the start, a user slot written by the editor). Two passes over its first sample:
 *   1. the largest step between two samples (what a hat, a snare, a click make) and the largest sample;
 *   2. hops of 32 samples: a hit where a hop's step peak (or its plain
 *      peak: low hits) rises past 1.75 x its follower (decaying a sixteenth / a sixty-fourth a hop: a low tone's
 *      cycles are not rises), above 1/12 (1/8) of the largest, at least 50 ms after the last hit. The slice starts
 *      a hop before (a little pre-roll, never after the hit).
 * Written for this project from SLOOP's description of its own slicer (its SLICE, facts only). */
#include "engine.h"
#include "sample.h"
#include "slice.h"

/* the scan, a slice of it at a time: the main loop calls slice_scan_poll (a user slot written by the editor: no
 * pause in the sound); slice_scan_all finishes them at once (the start, before the sound) */
static struct { int8_t src; uint8_t pass; uint32_t pending; smp_dec c; uint32_t len, last, h0, gap; int prev, pkd, pkr, thd, thr, envd, envr; } SC = { .src = -1 };
void slice_scan(int src)
{
    if (src < 0 || src >= SLC_SRCS) return;
    slc_tabs[src].len = 0; slc_tabs[src].non = 0;
    SC.pending |= 1u << src;                              /* (5.39: 32 bits; 8 left U8.. unscanned) */
    if (SC.src == src) SC.src = -1;                        /* (begun again) */
}
#define CHUNK 8192u
/* what is scanned of a sound: a hit's place is kept on 16 bits, in fours: the first 262140 samples (6 s at 44.1 kHz, 24 s at 11) */
static uint32_t scan_len(const smp_zone *z) { return z->n < 4u * 65535u ? z->n : 4u * 65535u; }
int slice_scan_poll(void)                                  /* 1 while there is scanning left */
{
    if (SC.src < 0) {
        if (!SC.pending) return 0;
        int s = 0; while (!((SC.pending >> s) & 1u)) s++;
        SC.pending &= ~(1u << s);
        int zi = slice_zone(s);
        if (zi < 0) return SC.pending != 0;
        const smp_zone *z = smp_zone_of((uint32_t)zi);
        int nz = slice_nz(s);
        if (nz >= 2 && nz <= SLC_AUTO) {                   /* (3.3.6) zones in order: they are the slices, nothing to scan (5.39: the bank's KIT too) */
            uint32_t end = 0, len = 0, ok = 1;
            for (int k = 0; k < nz && ok; k++) { const smp_zone *q = smp_zone_of((uint32_t)zi + (uint32_t)k);
                if (q->n < 64u || (k && q->off < end)) ok = 0;
                end = q->off + smp_bytes(q->n); len += q->n;
            }
            if (ok) { slc_tab *t = &slc_tabs[s]; t->non = (uint8_t)nz; t->brk = (uint8_t)nz; t->len = len; return SC.pending != 0; }
        }
        slc_tabs[s].brk = 0;
        if (z->n < 64u) return SC.pending != 0;
        SC.src = (int8_t)s; SC.pass = 1; SC.c = smp_key(smp_zone_data((uint32_t)zi) + z->off, 0); SC.len = scan_len(z); SC.prev = SC.pkd = SC.pkr = 0;
    }
    slc_tab *t = &slc_tabs[SC.src];
    if (t->non == 0xFF) { SC.src = -1; return SC.pending != 0; }   /* (its material dropped: slice_drop) */
    int zi = slice_zone(SC.src);
    if (zi < 0) { SC.src = -1; return 1; }
    const smp_zone *z = smp_zone_of((uint32_t)zi);
    const uint8_t *d = smp_zone_data((uint32_t)zi) + z->off;
    if (scan_len(z) != SC.len) { SC.src = -1; return 1; }  /* (changed under us) */
    const uint32_t len = SC.len;
    for (int left = CHUNK / 32; left && SC.c.pos < len; left--) {   /* a hop of 32 samples at a time */
        uint32_t hs = SC.c.pos; int n = len - hs > 32u ? 32 : (int)(len - hs), hd = 0, hr = 0; int16_t x[32];
        smp_decode(d, &SC.c, n, x, 1);
        for (int i = 0; i < n; i++) {                      /* its largest step, its largest sample */
            int a = x[i] - SC.prev; a = a < 0 ? -a : a; if (a > hd) hd = a;
            a = x[i] < 0 ? -x[i] : x[i]; if (a > hr) hr = a;
            SC.prev = x[i];
        }
        if (SC.pass == 1) { if (hd > SC.pkd) SC.pkd = hd; if (hr > SC.pkr) SC.pkr = hr; continue; }   /* 1: the whole sound's */
        if (hs && ((hd > SC.thd && hd * 4 > SC.envd * 7) || (hr > SC.thr && hr * 4 > SC.envr * 7)) && SC.h0 >= SC.last + SC.gap && t->non < SLC_AUTO) {   /* 2: the hits */
            t->on[t->non++] = (uint16_t)(SC.h0 / 4u);    /* (from the hop before; on a multiple of 4) */
            SC.last = SC.h0;
        }
        SC.envd = hd > SC.envd ? hd : SC.envd - SC.envd / 16;
        SC.envr = hr > SC.envr ? hr : SC.envr - SC.envr / 64;
        SC.h0 = hs;
    }
    if (SC.c.pos < len) return 1;
    if (SC.pass == 1) {
        SC.pass = 2; SC.c = smp_key(d, 0); SC.prev = 0; SC.envd = SC.envr = 0; SC.last = 0; SC.h0 = 0;
        SC.thd = SC.pkd / 12; SC.thr = SC.pkr / 8;
        SC.gap = (uint32_t)((uint64_t)z->rate * 44100u >> 16) / 20u;
        t->non = 1; t->on[0] = 0;
        return 1;
    }
    t->len = len; SC.src = -1;
    return SC.pending != 0;
}
void slice_scan_all(void) { while (slice_scan_poll()) { } }
