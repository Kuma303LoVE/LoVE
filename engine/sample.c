/* SPDX-License-Identifier: GPL-3.0-only
 * SAMPLE: SLOOP's sample sets (docs/origin/SPEC-MOTEURS.md), written for this project. The note's zone of the set,
 * read at its pitch (linear between the decoded samples), looped where the set loops (LOOP), fewer bits (BITS), a
 * drive, a gentle low-pass (CUT). A note played again starts the sample over (the old one fades in a tail).
 *   E0 SET  the factory sets, then your 24 slots (U1..U24)   E1 TUNE +-24   E2 BITS   E3 LOOP OFF ON   E4 CUT   E6 DRV */
#include "engine.h"
#include "sample.h"
#include "slice.h"

const uint8_t *gb_bank;
volatile uint8_t gb_flash_ok = 1;
static int bank_ok;
const int16_t smp_curve[16][2] = { { 0, 0 }, { -85, -21 }, { -73, -39 }, { -33, -20 }, { -9, -26 }, { 0, 63 }, { 33, 29 }, { 37, 9 },
    { 41, -36 }, { 72, -41 }, { 81, -17 }, { 100, -54 }, { 114, -64 }, { 119, -59 }, { 127, -64 }, { 128, -64 } };   /* (learnt from 130 sounds: the set that leaves the least to write) */
static const smp_head *H(void) { return (const smp_head *)(const void *)gb_bank; }
GB_SMALL void smp_bank_set(const uint8_t *img)
{
    const smp_head *h = (const smp_head *)(const void *)img;
    gb_bank = img; bank_ok = 0;
    for (int k = 0; k < SLC_SRCS; k++) slice_drop(k);          /* (SLICE's tables: in RAM written before read) */
    if (!img || h->magic != SMP_MAGIC || h->ver != 5 || !h->nsets || h->nsets > 32 || h->nzones > 512) return;
    if (h->data_off < 32u + 16u * h->nsets + 28u * h->nzones || h->data_off & 3u) return;
    const smp_zone *z = (const smp_zone *)(const void *)(img + 32 + 16 * h->nsets);
    for (int i = 0; i < h->nzones; i++)
        if (z[i].off & 3u || z[i].off + smp_bytes(z[i].n) > h->data_len || !z[i].rate || z[i].ls > z[i].le) return;
    bank_ok = 1;
    slice_scan(0); slice_scan(SLC_LOOP);                       /* (SLICE's KIT, LOOP: their tables) */
#ifndef __PI32V2__
    slice_scan_all();                                          /* (the PC: at once) */
#endif
}
int smp_bank_ok(void) { return bank_ok; }
#ifndef __PI32V2__
#include <stdio.h>
int smp_bank_load(const char *path)
{
    static uint8_t img[262144];
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t n = fread(img, 1, sizeof img, f); fclose(f);
    (void)n; smp_bank_set(img);
    return bank_ok;
}
#endif
int smp_nsets(void)
{
    if (!bank_ok) return 0;
    int n = H()->nsets;
    while (n > 0 && smp_set_at(n - 1)->kind == SK_SLICE) n--;     /* (BREAK, last: SLICE's only) */
    return n;
}
int smp_break_zone(void)
{
    if (!bank_ok) return -1;
    for (int k = H()->nsets - 1; k >= 0 && smp_set_at(k)->kind == SK_SLICE; k--) if (smp_set_at(k)->nz) return smp_set_at(k)->z0;
    return -1;
}
const smp_set *smp_slice_set(int i)
{
    if (!bank_ok || i < 0) return 0;
    int k = smp_nsets() + i;
    return k < H()->nsets && smp_set_at(k)->nz ? smp_set_at(k) : 0;
}
const smp_set *smp_set_at(int k) { return (const smp_set *)(const void *)(gb_bank + 32 + 16 * k); }
const smp_zone *smp_zone_at(int k) { return (const smp_zone *)(const void *)(gb_bank + 32 + 16 * H()->nsets + 28 * k); }
const uint8_t *smp_data(void) { return gb_bank + H()->data_off; }
/* ---- the user slots */
static const uint8_t *usr[SMP_NUSR];
static uint8_t usr_n[SMP_NUSR];
int smp_user_head_ok(const uint8_t *s, uint32_t size)
{
    if (!s || size < 1024u || size > SMP_USR_MAX) return 0;
    uint32_t magic = s[0] | s[1] << 8 | s[2] << 16 | (uint32_t)s[3] << 24, len = s[16] | s[17] << 8 | s[18] << 16 | (uint32_t)s[19] << 24;   /* (magic, version, zones, a byte, a name of 8, the data's length) */
    int nz = s[6];
    if (magic != 0x504D5346u || (s[4] | s[5] << 8) != 2 || !nz || nz > 16 || len > size - 512u) return 0;   /* "FSMP" 2 (1: IMA ADPCM, before 2026-12-27) */
    for (int i = 0; i < nz; i++) {
        const uint8_t *q = s + 32 + 28 * i; smp_zone z;
        for (uint32_t j = 0; j < sizeof z; j++) ((uint8_t *)&z)[j] = q[j];
        if (z.off & 3u || z.off > len || z.n > 2u * size || z.off + smp_bytes(z.n) > len || !z.rate ||
            z.rate > 4u << 16 || z.ls > z.le || z.le >= z.n || z.lo > z.hi) return 0;
    }
    return nz;
}
GB_SMALL void smp_user_scan(int k, const uint8_t *s, uint32_t size)
{
    if (k < 0 || k >= SMP_NUSR) return;
    usr_n[k] = 0; usr[k] = s; slice_drop(k + 1);
    int nz = s ? smp_user_head_ok(s, size) : 0;
    if (!nz) return;
    usr_n[k] = (uint8_t)nz;
    slice_scan(k + 1);                                         /* (SLICE on this slot: its states and hits; the main loop scans) */
#ifndef __PI32V2__
    slice_scan_all();
#endif
}
int smp_user_nz(int k) { return k >= 0 && k < SMP_NUSR ? usr_n[k] : 0; }
const char *smp_user_name(int k, char *b)
{
    int i = 0;
    if (k >= 0 && k < SMP_NUSR && usr_n[k]) for (; i < 8 && usr[k][8 + i] >= 32 && usr[k][8 + i] < 127; i++) b[i] = (char)(usr[k][8 + i] >= 'a' && usr[k][8 + i] <= 'z' ? usr[k][8 + i] - 32 : usr[k][8 + i]);
    b[i] = 0;
    return b;
}
const uint8_t *smp_user_slot(int k) { return k >= 0 && k < SMP_NUSR && usr_n[k] ? usr[k] : 0; }   /* (5.42) its header and data */
void smp_user_drop(int k) { if (k >= 0 && k < SMP_NUSR) { usr_n[k] = 0; slice_drop(k + 1); } }
const smp_zone *smp_zone_of(uint32_t zi)
{
    static const smp_zone none = { .rate = 1u << 16, .root16 = 960, .hi = 127 };   /* (a slot being written: nothing) */
    if (zi & SMP_USR) return SMP_USR_K(zi) < SMP_NUSR && (zi & 31u) < usr_n[SMP_USR_K(zi)] ? (const smp_zone *)(const void *)(usr[SMP_USR_K(zi)] + 32 + 28 * (zi & 31u)) : &none;
    return smp_zone_at((int)zi);
}
const uint8_t *smp_zone_data(uint32_t zi) { return zi & SMP_USR ? usr[SMP_USR_K(zi) < SMP_NUSR ? SMP_USR_K(zi) : 0] + 512 : smp_data(); }
int smp_find(int set, int note)
{
    int zi = -1;
    if (set >= 0 && set < smp_nsets()) {
        const smp_set *s = smp_set_at(set);
        if (!s->nz) return -1;                                       /* (LoVE: no factory sound there) */
        for (int i = 0; i < s->nz; i++) { const smp_zone *z = smp_zone_at(s->z0 + i); if (note >= z->lo && note <= z->hi) zi = s->z0 + i; }
        if (zi < 0 && s->kind != SK_KIT) zi = s->z0;                 /* (a kit's key with no sound stays silent) */
        return zi;
    }
    int k = set - smp_nsets();
    if (k < 0 || k >= SMP_NUSR || !usr_n[k]) return -1;
    for (int i = 0; i < usr_n[k]; i++) { const smp_zone *z = smp_zone_of(SMP_USR | (uint32_t)k << 5 | (uint32_t)i); if (note >= z->lo && note <= z->hi) zi = (int)(SMP_USR | (uint32_t)k << 5 | (uint32_t)i); }
    return zi >= 0 ? zi : (int)(SMP_USR | (uint32_t)k << 5);
}
static const gb_pd ED[8] = { { 0, 4 + SMP_NUSR, 0 },   /* (LoVE: the bank's 5 sets, PIANO HORNS PERC gone, then your 24 slots) */
                              { -24, 24, 0 }, { 0, 127, 0 }, { 0, 1, 1 }, { 0, 127, 127 }, { 0, 0, 0 },
                             { 0, 127, 0 }, { 0, 0, 0 } };
#define SS(v) (v)->s.smp
static void smp_start(gb_voice *v, const gb_patch *p, int fresh)
{
    (void)fresh;
    int set = gb_ev(p, 0), zi;
    SS(v).zone = 0xFFFF; SS(v).ended = 1;
    if (!bank_ok || !gb_flash_ok) return;                      /* (a save: silent) */
    if ((zi = smp_find(set, v->note)) < 0) return;
    SS(v).c = SS(v).c0 = smp_key(smp_zone_data((uint32_t)zi) + smp_zone_of((uint32_t)zi)->off, 0);
    SS(v).zone = (uint16_t)zi; SS(v).ended = 0; SS(v).r = (smp_at){ 0, { 0, 0 } }; SS(v).lp = 0.0f; SS(v).primed = 0;
}
/* ---- a block's stages, SLICE's too (LoVE, 2026-12-27): the sound decoded as far as the block goes, read at its pitch, then what shapes it. Each goes
 * through the whole block alone, its few states in registers: a sample at a time through all of them, most of the time went in fetching them */
/* how fast it is read, in samples a sample: `semis` from the pitch it was recorded at (the decoding bounded: 8) */
float smp_rate(const smp_zone *z, float semis) { return gb_minf(gb_exp2(gb_clampf(semis, -96.0f, 96.0f) * (1.0f / 12.0f)) * (float)z->rate * (1.0f / 65536.0f), 8.0f); }
/* n samples on from s (d: the sound's data), each to o, o then moving by `by`: 1; -1: read backwards; 0: only passed over */
GB_HOT __attribute__((noinline)) void smp_decode(const uint8_t *d, smp_dec *s, int n, int16_t *o, int by)
{
    uint32_t y1 = (uint32_t)s->y1, y2 = (uint32_t)s->y2, pos = s->pos;
    s->pos = pos + (uint32_t)n;
#define NEXT(P) do { uint32_t y = (uint32_t)((int32_t)(y1 * a + y2 * b + ((uint32_t)((int32_t)(c << (28 - 4 * (P))) >> 28) << k)) >> 6); \
        *o = (int16_t)y; o += by; y2 = y1; y1 = y; } while (0)
    while (n > 0) {                                            /* 32 samples a turn: a curve, a step */
        const uint8_t *g = d + (pos >> 8) * SMP_GRP; const uint32_t *q = (const uint32_t *)(const void *)(g + 12) + (pos >> 3 & 31u);
        uint32_t h = g[4u + (pos >> 5 & 7u)], k = (h & 15u) + 6u, a = (uint32_t)smp_curve[h >> 4][0], b = (uint32_t)smp_curve[h >> 4][1];
        do {
            uint32_t c = *q++ >> 4u * (pos & 7u);
            if (!(pos & 7u) && n >= 8) { NEXT(0); NEXT(1); NEXT(2); NEXT(3); NEXT(4); NEXT(5); NEXT(6); NEXT(7); pos += 8u; n -= 8; }
            else do { NEXT(0); c >>= 4; pos++; n--; } while (n > 0 && pos & 7u);
        } while (n > 0 && pos & 31u);
    }
#undef NEXT
    s->y1 = (int16_t)y1; s->y2 = (int16_t)y2;
}
/* the block, w's samples (from its third on: the first two are where the voice was) read at `inc` a sample, a line between two of them. Its last 1.5 ms fade
 * out if the sound stops there (a click); left: how many samples there were to go before the block, -1: no end */
GB_HOT __attribute__((noinline)) void smp_play(smp_at *r, int16_t *w, uint32_t inc, int left, float *out)
{
    uint32_t ph = r->ph; const int n = SMP_NEED(*r, inc);
    w[0] = r->s[0]; w[1] = r->s[1]; r->s[0] = w[n]; r->s[1] = w[n + 1];
    GB_UNROLL4
    for (int i = 0; i < GB_BLOCK; i++) {
        ph += inc;
        const int16_t *q = w + (ph >> SMP_FR); int a = q[0], f = (int)((ph >> (SMP_FR - 15)) & 32767u);
        out[i] = (float)(a * 32768 + (q[1] - a) * f);
    }
    const float fade = 0.0015f * GB_SR / (float)(1 << SMP_FR) * (float)inc, k = 1.0f / fade;
    if (left >= 0 && (float)(left - n) < fade) {
        uint32_t at = r->ph;
        GB_ROLLED
        for (int i = 0; i < GB_BLOCK; i++) {
            at += inc;
            float g = (float)(left - (int)(at >> SMP_FR)) * k;
            if (g < 1.0f) out[i] *= g > 0.0f ? g : 0.0f;
        }
    }
    r->ph = ph & ((1u << SMP_FR) - 1u);
}
/* the low-pass (CUT, CUTOFF: 0..127 at the block's two ends; open, it is not there), then the engine's level (LoVE 2026-12-20, DUST a bit under the
 * other tracks: +3 dB) */
GB_HOT __attribute__((noinline)) float smp_tone(float *x, float lp, float c0, float c1)
{
    const float g = 0.708f * SMP_IN;
    float k = (4000.0f + gb_clampf(c0, 0.0f, 127.0f) * (28767.0f / 127.0f)) * (1.0f / 32768.0f);
    float dk = ((4000.0f + gb_clampf(c1, 0.0f, 127.0f) * (28767.0f / 127.0f)) * (1.0f / 32768.0f) - k) * (1.0f / GB_BLOCK);
    if (k > 0.9999f && dk == 0.0f) {
        lp = x[GB_BLOCK - 1];
        GB_UNROLL4
        for (int i = 0; i < GB_BLOCK; i++) x[i] *= g;
        return lp;
    }
    GB_UNROLL4
    for (int i = 0; i < GB_BLOCK; i++) { k += dk; lp += (x[i] - lp) * k; x[i] = lp * g; }
    return gb_flush(lp);
}
GB_HOT static int smp_render(gb_voice *v, const gb_patch *p, const gb_mod *m, float *out)
{
    if (SS(v).ended || !bank_ok || !gb_flash_ok) {             /* (a save: the flash is not to be read; silent, waiting) */
        for (int i = 0; i < GB_BLOCK; i++) out[i] = 0.0f;
        return !SS(v).ended && bank_ok;
    }
    const smp_zone *z = smp_zone_of(SS(v).zone);
    const uint8_t *d = smp_zone_data(SS(v).zone) + z->off;
    smp_dec *c = &SS(v).c;
    int loop = z->looped && gb_ev(p, 3) && (z->looped != 2 || v->state == V_ON), bits = gb_ev(p, 2) / 10;   /* (a user slot's LOOP+TAIL: loops while held, then on to its end) */
    float drv = m->ke[6];                                      /* (LoVE: DRIVE and CUTOFF glided, gb_track.ks) */
    int16_t w[SMP_W], *o = w + 2;
    if (!SS(v).primed) { smp_decode(d, c, 1, &SS(v).r.s[1], 0); SS(v).primed = 1; }
    uint32_t inc = SMP_INC(smp_rate(z, m->pitch + (float)gb_ev(p, 1) - (float)z->root16 * (1.0f / 16.0f)));
    int n = SMP_NEED(SS(v).r, inc), left = loop ? -1 : (int)(z->n - c->pos), end = loop ? (int)z->le + 1 : (int)z->n;
    while (n > 0) {
        if (c->pos == z->ls) SS(v).c0 = *c;                    /* (where the loop comes back to) */
        int k = (c->pos < z->ls ? (int)z->ls : end) - (int)c->pos; k = k < n ? k : n;
        if (k > 0) { smp_decode(d, c, k, o, 1); o += k; n -= k; }
        else if (loop) *c = SS(v).c0;
        else { SS(v).ended = 1; while (n-- > 0) *o++ = 0; }
    }
    smp_play(&SS(v).r, w, inc, left, out);
    if (bits) { float q = (float)(32768 << bits), r = 1.0f / q; GB_ROLLED for (int i = 0; i < GB_BLOCK; i++) out[i] = (float)(int)(out[i] * r) * q; }
    if (drv > 0.0f) { float a = SMP_IN + drv * (600.0f / 32768.0f) * SMP_IN; GB_UNROLL2 for (int i = 0; i < GB_BLOCK; i++) out[i] = gb_softclip(out[i] * a) * (1.0f / SMP_IN); }
    SS(v).lp = smp_tone(out, SS(v).lp, m->ke[4] + m->cut0, m->ke[4] + m->cut);   /* (LoVE) the cutoff from the block's start to its end (ENV > FLT, LFO > FLT) */
    return !SS(v).ended;
}
const gb_engine gb_eng_sample = { "SAMPLE", ED, 0, 2, smp_start, smp_render, 0, 0, 0 };
