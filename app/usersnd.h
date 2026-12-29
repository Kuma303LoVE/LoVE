/* SPDX-License-Identifier: GPL-3.0-only
 * Your sounds (usersnd.c): 32 places for a synth track's sound, kept in flash beside the projects (store.h, two
 * copies of a sector, saved as a project is). PRESETS goes through them after the factory sounds; SAVE > USER loads,
 * saves and erases them. Written for this project. */
#pragma once
#include <stdint.h>
#include "../engine/engine.h"
#include "arp.h"

#define US_N 32
#define US_BASE 1000                     /* a track's preset_of: US_BASE + place (edited: -(US_BASE + place) - 2) */
#define US_REC 80
#define US_NFAV 16
#define US_LEN (8 + US_N * US_REC)              /* the places */
#define US_FILE (US_LEN + 2 + 2 * US_NFAV)      /* then your favourites: "FV", 16 x u16 (a sound's number as in SOUNDS, 0xFFFF none) */
#define US_LEN_OK(n) ((n) >= US_FILE && (n) <= US_FILE + 40)   /* (to beta 6.0: 40 bytes more, nothing in them) */
/* a place: used (0xA5), engine, kind, transpose, name (12), DIST CHO DLY REV, the arpeggio (us_arp_get; 0: none), the
 * gain (x 1000), poly, unison, the 48 values (0..255), 4 spare */
typedef struct { uint8_t used, engine, kind; int8_t trans; char name[12]; uint8_t fx[4], arp[4]; uint16_t gain; uint8_t poly, unison, p[GB_NPARAM]; } us_sound;

void us_from_bytes(const uint8_t *bank, int n);             /* the names, which are used, the favourites, from a bank's n bytes (n < 0, not a bank: none) */
int us_used(int k);
extern uint8_t us_eng[US_N];                                /* a place's engine (ENG_*), where us_used: which track takes it */
extern uint16_t us_fav[US_NFAV];                            /* your favourites: first in SOUNDS */
void us_fav_put(uint8_t *bank);                             /* the favourites into a bank's bytes of US_FILE, before a save */
const char *us_name(int k);                                 /* (a place's name, kept in RAM) */
int us_get(const uint8_t *bank, int k, us_sound *s);        /* a place of a bank's bytes: 1 if used */
void us_put(uint8_t *bank, int k, const us_sound *s);       /* (s 0: erased); the bank's header too */
void us_apply(gb_sound *snd, int t, const us_sound *s);     /* onto a track (its engine, values, gain; the sends stay the mixer's) */
void us_take(const gb_sound *snd, int t, const float *own, const char *name, us_sound *s);   /* a track's sound as a place */
void us_arp_get(const us_sound *s, arp_cfg *c);             /* its arpeggio: MODE RATE OCT GATE, the rest as it was */
void us_arp_put(us_sound *s, const arp_cfg *c);
