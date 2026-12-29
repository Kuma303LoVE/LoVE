/* SPDX-License-Identifier: GPL-3.0-only
 * STRUM: how
 * the chord of an OMNI black key is struck, one string after the other, and again in a rhythm while it is held (strum.c). The
 * firmware keeps the clock and the notes; portable, no state (tests/arp_test.c). Its settings are OMNI's bytes (harmony.h, OMV_S*) */
#pragma once
#include <stdint.h>
/* MODE: the strings' order. UP from the bass, DOWN to it, ALT one then the other (in a RHYTHM: down on the off places, as a hand
 * goes), OUT from the middle, IN to it, BASS alone then the others together, RAND */
enum { SM_OFF, SM_UP, SM_DOWN, SM_ALT, SM_OUT, SM_IN, SM_BASS, SM_RAND, SM_N };
#define ST_TN 21                                  /* TIME, the first string to the last: ms, then the tempo's lengths */
#define ST_YN 9                                   /* RHYTHM; 0: ONCE */
#define ST_RN 5                                   /* RATE: a place of the rhythm */
#define ST_MAX 8                                  /* STRINGS, 4 (the chord) to 8 */
extern const char *const STRUM_MODE[SM_N], *const STRUM_RHYTHM[ST_YN], *const STRUM_RATE[ST_RN];
extern const uint16_t STRUM_TICKS[ST_RN];
const char *strum_time(int i, char *b);           /* TIME's name (b: 8 bytes) */
float strum_ms(int i, float bpm);
int strum_string(const uint8_t *c, int i);        /* the string i, from 0: the chord's four notes, then its upper three again an octave up, and so on */
int strum_place(const uint8_t *om, uint32_t pos); /* the rhythm's place pos: 0 a rest, 1 struck softer, 2 struck */
/* n strings, low to high: when each is struck, 0..1 of TIME (HUMAN: a little off), how hard, 0..1. turn: ALT's way, down if odd; seed: this strum's chance */
void strum_pick(const uint8_t *om, int n, uint32_t turn, uint32_t seed, float *when, float *vel);
