/* SPDX-License-Identifier: GPL-3.0-only
 * The sounds SAMPLE, SLICE and TEXTURE read, in place from the flash window (the PC tests: from RAM): sets of zones, a zone = where its data starts, its length,
 * its loop, its rate, the note it was recorded at, the keys it covers. While the flash window is off (a save), they stay silent (gb_flash_ok).
 *
 * How a sound is kept (LoVE, 2026-12-27): by curves. A sample goes on by itself from the two before it, along one of
 * 16 curves (smp_curve: a line, a swing, a fall...); what is written is how far from there it really is, on 4 bits. As a rule 12 dB less noise than the
 * IMA ADPCM it replaces (30 on a kick, a bass), and a third of the work. By groups of 256 samples, SMP_GRP bytes, each read without those before it:
 *    0  the two samples before the group, the nearest first (16 bits each)
 *    4  a byte for each 32 samples: its curve (bits 4..7), its step, a power of two (bits 0..3)
 *   12  4 bits a sample, the low ones first: how many steps away, -8..7
 * (the last group: as many of these as it takes, by fours of bytes). A zone's data starts on a multiple of 4. No sample leaves 16 bits, whoever writes them
 * sees to it: web/src/files.js, tools/curves.py, tests/curves.h. */
#pragma once
#include <stdint.h>
#include "engine.h"
typedef struct { uint32_t off, n, ls, le, rate; int16_t root16; uint8_t rsv[3], lo, hi, looped; } smp_zone;   /* 28 bytes */
typedef struct { char name[8]; uint16_t z0, nz; uint8_t kind, rsv[3]; } smp_set;                              /* 16 bytes */
typedef struct { uint32_t magic; uint16_t ver, nsets, nzones, rsv; uint32_t data_off, data_len, crc, rsv2[2]; } smp_head;   /* 32 */
#define SMP_GRP 140u
extern const int16_t smp_curve[16][2];      /* in 1/64: y = (y1 a + y2 b) / 64 */
GB_INLINE uint32_t smp_bytes(uint32_t n) { uint32_t m = n & 255u; return (n >> 8) * SMP_GRP + (m ? 12u + (m + 7u) / 8u * 4u : 0u); }   /* what n samples take */
/* the decoder at the nearest group's start at or before pos (d: the zone's data) */
GB_INLINE smp_dec smp_key(const uint8_t *d, uint32_t pos) { const int16_t *k = (const int16_t *)(const void *)(d + (pos >> 8) * SMP_GRP); return (smp_dec){ pos & ~255u, k[0], k[1] }; }
#define SMP_MAGIC 0x42533353u               /* "S3SB" */
enum { SK_PIANO, SK_ONESHOT, SK_SUS, SK_KIT, SK_SLICE };   /* SK_SLICE: SLICE's BREAK, after the others: not a set of SAMPLE / GRAIN */
extern const uint8_t *gb_bank;              /* the bank's image (0: none) */
extern volatile uint8_t gb_flash_ok;        /* 0 while the flash window is off: nothing may read the bank */
int smp_bank_ok(void);                      /* the bank is there and well formed (checked once: smp_bank_set) */
void smp_bank_set(const uint8_t *img);      /* (main loop, the window on) */
int smp_nsets(void);                        /* SAMPLE's and GRAIN's sets (BREAK is not one) */
int smp_break_zone(void);                   /* SLICE's BREAK: its zone, -1 if the bank has none */
const smp_set *smp_slice_set(int i);        /* (5.39) SLICE's i-th set of the bank (0 KIT, 1 LOOP), 0 if none */
const smp_set *smp_set_at(int k);
const smp_zone *smp_zone_at(int k);
const uint8_t *smp_data(void);
/* the user slots (LoVE): the sample pool's 24 (app/pool.h), each "FSMP" 2 (a header of up to 16
 * zones as ours, the data at +512) and as long as its place in the pool (`size`, whole sectors); read in place through
 * the window (fw/main.c opens it in clear above 0x93000). A zone's id: the bank's index, or SMP_USR | slot << 5 | zone */
#define SMP_USR 0x8000u
#define SMP_NUSR 24
#define SMP_USR_MAX 0x63000u                     /* a slot's place at most (app/pool.h's POOL_SLOT_MAX) */
#define SMP_USR_K(zi) (((zi) >> 5) & 31u)
void smp_user_scan(int k, const uint8_t *slot, uint32_t size);   /* slot k there, `size` bytes (0: none) */
void smp_user_drop(int k);                       /* slot k out (the editor writes it): its zones are empty */
int smp_user_head_ok(const uint8_t *head, uint32_t size);   /* a header (its first 512 bytes) well formed for a place of size: its zones, 0 if not */
int smp_user_nz(int k);
const char *smp_user_name(int k, char *b9);
const uint8_t *smp_user_slot(int k);   /* (5.42) slot k's bytes (0: empty) */
const smp_zone *smp_zone_of(uint32_t zi);
const uint8_t *smp_zone_data(uint32_t zi);          /* its data (+ z->off) */
int smp_find(int set, int note);                    /* set: the bank's, then the 24 slots; note's zone (-1: none) */
/* a block of a sample's sound, a stage at a time (sample.c; LoVE, 2026-12-27): SAMPLE and SLICE */
#define SMP_FR 22                                   /* a place between two samples: this many bits */
#define SMP_IN (1.0f / 1073741824.0f)               /* smp_play's scale: 1 = 2^30 */
#define SMP_W (2 + 8 * GB_BLOCK)                    /* a block's samples at most (8 for one), after the two it was between */
float smp_rate(const smp_zone *z, float semis);
void smp_decode(const uint8_t *d, smp_dec *s, int n, int16_t *o, int by);
void smp_play(smp_at *r, int16_t *w, uint32_t inc, int left, float *out);
float smp_tone(float *x, float lp, float c0, float c1);
#define SMP_INC(st) ((uint32_t)((st) * (float)(1 << SMP_FR) + 0.5f))
#define SMP_NEED(r, inc) ((int)(((r).ph + (inc) * GB_BLOCK) >> SMP_FR))   /* the samples a block goes through */
#ifndef __PI32V2__
int smp_bank_load(const char *path);        /* (the PC: the bank from a file, assets/samples.bin) */
#endif
