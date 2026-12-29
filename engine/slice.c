/* SPDX-License-Identifier: GPL-3.0-only
 * SLICE (slice.h): the voices. Note n plays slice (n - 60 + START) mod the slice count: the lowest key is slice 0.
 *   E0 SRC   BREAK U1..U24 (an empty slot: BREAK)     E1 DIV   4 8 16 32 AUTO      E2 START  0..31: the first slice
 *   E3 PITCH -24..+24 semitones (varispeed: faster is higher; the note does not change it)
 *   E4 MODE  ONE (to the slice's end, the key's release ignored), GATE (until released: the ADSR), LOOP (while held)
 *   E5 REV   backwards          E6 DECAY  a fade over the slice (127: none)          E7 TONE   a gentle low-pass
 * A new slice fades in over a block; the last 1.5 ms of one fade out (no click at the cut).
 * Backwards: the sound's data is read from the start of any group of 256 samples (sample.h), so each block is made from the nearest one before it. */
#include "engine.h"
#include "sample.h"
#include "slice.h"

slc_tab slc_tabs[SLC_SRCS] GB_LOWRAM;                      /* (written by slice_scan, len 0 until then: cleared at the start, fw/main.c) */
static const gb_pd ED[8] = { { 0, SLC_LOOP, 0 }, { 0, 4, 2 }, { 0, 31, 0 }, { -24, 24, 0 }, { 0, 2, 0 }, { 0, 1, 0 }, { 0, 127, 127 }, { 0, 127, 127 } };
enum { PH_DEAD, PH_NEW, PH_PLAY };
enum { M_ONE, M_GATE, M_LOOP };
#define SV(v) (v)->s.slc

slc_cell_t slc_cells[16];
int slice_zone(int src)
{
    if (src <= 0 || src == SLC_LOOP) { const smp_set *s = smp_slice_set(src ? 1 : 0); return s ? s->z0 : -1; }
    if (src > SMP_NUSR || !smp_user_nz(src - 1)) return -1;
    return (int)(SMP_USR | (uint32_t)(src - 1) << 5);
}
int slice_nz(int src) { if (src <= 0 || src == SLC_LOOP) { const smp_set *s = smp_slice_set(src ? 1 : 0); return s ? s->nz : 0; } return src <= SMP_NUSR ? smp_user_nz(src - 1) : 0; }
void slice_drop(int src) { if (src >= 0 && src < SLC_SRCS) { slc_tabs[src].len = 0; slc_tabs[src].non = 0xFF; slc_tabs[src].brk = 0; } }   /* (0xFF: a scan under way stops) */

/* the decoder at sample pos of a sound */
static smp_dec at_sample(const uint8_t *d, uint32_t pos) { smp_dec c = smp_key(d, pos); int16_t no; smp_decode(d, &c, (int)(pos - c.pos), &no, 0); return c; }

GB_SMALL static void slc_start(gb_voice *v, const gb_patch *p, int fresh)
{
    (void)fresh;
    SV(v).phase = PH_DEAD;
    if (!smp_bank_ok() || !gb_flash_ok) return;
    int src = gb_ev(p, 0), zi = slice_zone(src);
    if (zi < 0 || !slc_tabs[src].len) { src = 0; zi = slice_zone(0); }
    if (zi < 0 || !slc_tabs[src].len) return;
    const slc_tab *t = &slc_tabs[src];
    uint32_t len = t->len, div = (uint32_t)gb_ev(p, 1), n = div < 4u ? 4u << div : (t->non ? t->non : 1u), a, b;
    if (t->brk) n = t->brk;                               /* (3.3.6) its zones: slice j is zone j, from its start */
    int j = ((int)v->note - 60 + gb_ev(p, 2)) % (int)n; if (j < 0) j += (int)n;
    if (t->brk) { zi += j; a = 0; b = smp_zone_of((uint32_t)zi)->n; }   /* (5.39: the bank's KIT too, its zones in a row) */
    else if (div < 4u) { a = (uint32_t)((uint64_t)len * (uint32_t)j / n); b = (uint32_t)((uint64_t)len * (uint32_t)(j + 1) / n); }
    else { a = (uint32_t)t->on[j] * 4u; b = (uint32_t)j + 1u < t->non ? (uint32_t)t->on[j + 1] * 4u : len; }
    if (!t->brk && b > len) b = len;
    if (b < a + 16u) return;
    SV(v).zone = (uint16_t)zi; SV(v).src = (uint8_t)src; SV(v).a = a; SV(v).b = b;
    const slc_cell_t *c = &slc_cells[j & 15];
    SV(v).rev = (uint8_t)gb_ev(p, 5); SV(v).mode = (uint8_t)(c->trig ? c->trig - 1 : gb_ev(p, 4));
    SV(v).cpitch = c->pitch; SV(v).cdec = c->dec;
    SV(v).r = (smp_at){ 0, { 0, 0 } }; SV(v).lp = 0; SV(v).dec = 2.0f; SV(v).pos = b;   /* (its first block: it fades in) */
    SV(v).phase = PH_NEW;
}
static void slc_release(gb_voice *v, const gb_patch *p)
{
    (void)p; if (SV(v).mode == M_ONE && SV(v).phase != PH_DEAD) v->eg = EG_DEC;   /* ONE: to the slice's end */
}

/* the block's n samples, to o: forwards, backwards; where it begins again (LOOP: else n), -1 past its end */
static int slc_fill(gb_voice *v, const uint8_t *d, int loop, int16_t *o, int n)
{
    int again = n, done = 0;
    while (done < n) {
        int k = (int)(SV(v).rev ? SV(v).pos - SV(v).a : SV(v).b - SV(v).c.pos); if (k > n - done) k = n - done;
        if (k <= 0) {
            if (!loop) { while (done < n) o[done++] = 0; return -1; }
            SV(v).c = SV(v).c0; SV(v).pos = SV(v).b; again = done;
        } else if (!SV(v).rev) smp_decode(d, &SV(v).c, k, o + done, 1);
        else { smp_dec c = at_sample(d, SV(v).pos -= (uint32_t)k); smp_decode(d, &c, k, o + done + k - 1, -1); }
        done += k;
    }
    return again;
}

static int slc_render(gb_voice *v, const gb_patch *p, const gb_mod *m, float *out)
{
    for (int i = 0; i < GB_BLOCK; i++) out[i] = 0.0f;
    if (SV(v).phase == PH_DEAD) { v->eg = EG_IDLE; return 0; }
    if (!gb_flash_ok) return 1;                            /* (a save: the flash is not to be read; silent, waiting) */
    const smp_zone *z = smp_zone_of(SV(v).zone);
    const uint8_t *d = smp_zone_data(SV(v).zone) + z->off;
    uint32_t a = SV(v).a, b = SV(v).b;
    if (!slc_tabs[SV(v).src].len || z->n < b) goto dead;   /* (its slot rewritten) */
    if (SV(v).phase == PH_NEW) { if (!SV(v).rev) SV(v).c = SV(v).c0 = at_sample(d, a); SV(v).phase = PH_PLAY; }
    /* playing: the material's rate x PITCH (the note does not change it: its bends, LFO, glide do) */
    uint32_t inc = SMP_INC(smp_rate(z, gb_clampf(m->pitch - (float)v->note + (float)gb_ev(p, 3) + (float)SV(v).cpitch, -48.0f, 36.0f))), ph = SV(v).r.ph;
    float dv = SV(v).cdec ? (float)SV(v).cdec : m->ke[6], dc = SV(v).dec;   /* (LoVE) CUTOFF and DECAY glided (gb_track.ks) */
    float dk = dv >= 127.0f ? 1.0f : gb_exp2(-1.442695f / (0.001f * GB_SR) * gb_exp2(dv * (-13.287712f / 127.0f)));   /* (a time constant: gb_time_ms) */
    int loop = SV(v).mode == M_LOOP && v->state == V_ON, n = SMP_NEED(SV(v).r, inc), left = loop ? -1 : (int)(SV(v).rev ? SV(v).pos - a : b - SV(v).c.pos);
    int16_t w[SMP_W];
    int again = slc_fill(v, d, loop, w + 2, n);
    smp_play(&SV(v).r, w, inc, left, out);
    if (dc > 1.0f) { dc = 1.0f; for (int i = 0; i < GB_BLOCK; i++) out[i] *= (float)i * (1.0f / GB_BLOCK); }
    if (dk < 1.0f) for (int i = 0, top = again < 0 ? n : again; i < GB_BLOCK; i++) {
        ph += inc; if ((int)(ph >> SMP_FR) > top) { dc = 1.0f; top = n; }   /* (LOOP: its DECAY from the top) */
        out[i] *= dc; dc *= dk;
    }
    SV(v).dec = dc;
    SV(v).lp = smp_tone(out, SV(v).lp, m->ke[7] + m->cut0, m->ke[7] + m->cut);   /* (LoVE) from the block's start to its end */
    if (again >= 0 && dc >= 1e-4f) return 1;
dead:
    SV(v).phase = PH_DEAD; v->eg = EG_IDLE;
    return 0;
}
const gb_engine gb_eng_slice = { "SLICE", ED, 0, 2, slc_start, slc_render, slc_release, 0, 0 };
