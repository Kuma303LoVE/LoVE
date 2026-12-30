/* SPDX-License-Identifier: GPL-3.0-only
 * RIFF, ACID's arpeggiator (riff.c): HARP's runs, rhythms, VARY and MOVE for one voice, a bass's: its notes come from the keys held or,
 * from one key alone, from NOTES over it; then what a 303's line has: accents, slides, octave jumps, rests; LOOP brings the same bar of
 * chance back, SEED is which one. Portable, no state (tests/arp_test.c); the firmware keeps the keys and the clock.
 * Its settings: an arp_cfg (mode: HARP's; rate: HARP_RATE's; oct: SIZE; gate swing prob hold) and RF_* */
#pragma once
#include <stdint.h>
#include "harp.h"
enum { RF_RHYTHM, RF_NOTES, RF_ACCENT, RF_SLIDE, RF_OCT, RF_VARY, RF_LOOP, RF_MOVE, RF_SEED, RF_N };
enum { RN_OCT, RN_5TH, RN_MIN, RN_MAJ, RN_MIN7, RN_DOM7, RN_PENTA, RN_BLUES, RN_ACID, RN_SCALE, RN_OMNI, RN_N };   /* NOTES; SCALE: SEL's; OMNI: HALO's chord */
#define RL_N 14                                   /* LOOP */
#define RIFF_SEEDS 100
extern const char *const RIFF_NOTES[RN_N], *const RIFF_LOOP[RL_N];
extern const uint8_t RIFF_TOP[RF_N];              /* each one's highest */
typedef struct { uint8_t note, on, acc, slide, twice, go, first; } riff_hit;   /* on: a note (0: a rest); slide: into the next one; twice: again half a step later; go: the run goes on; first: LOOP starts over here (its step is 0) */
void riff_default(arp_cfg *c, uint8_t *rf);
/* what the place pos of the grid plays, the run at its note step. held: the keys, as pressed; scale, root: SEL's; chord: OMNI's pitch classes
 * (0: none), its bass; walk: moved; over: how far each pitch class is moved as it sounds (ACID over OMNI's chord), 0: none: two notes it makes one are one */
void riff_pick(const arp_cfg *c, const uint8_t *rf, const uint8_t *held, int n, int scale, int root, uint32_t chord, int bass, uint32_t pos, uint32_t step, int *walk, const int8_t *over, riff_hit *h);
int riff_mode(int m, int d);                      /* MODE turned: no CHORD, a 303 has one voice */
