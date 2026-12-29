/* SPDX-License-Identifier: GPL-3.0-only
 * The factory sounds (preset_data.c; presets.c), listed by kind. One sets a track's patch, its gain (all as loud) and its
 * sends; the level and pan stay the player's. */
#pragma once
#include "../engine/engine.h"

enum { K_BASS, K_KEYS, K_ORGAN, K_PAD, K_LEAD, K_PLUCK, K_STAB, K_VOICE, K_FX, K_KIT, K_N };
/* a sound, its values 0..127 */
typedef struct {
    const char *name;
    uint8_t engine, kind;
    int8_t e[8];                                         /* E0..E7 */
    uint8_t env[4];                                      /* ATK DEC SUS REL */
    int8_t fenv;                                         /* ENV > FILTER */
    uint8_t mono;                                        /* 1: MONO */
    uint8_t fx[4];                                       /* DIST, CHORUS, DELAY, REVERB (0..127) */
    int8_t x[8];                                         /* up to 4 (SP_*, value) pairs; -1 ends */
    uint16_t gain;                                       /* 1/1000: all as loud (make levels) */
} gb_preset;
extern const gb_preset gb_presets[];
extern const int gb_npresets;
extern const char *const gb_kind_name[K_N];

int preset_patch(gb_sound *s, int trk, int i);           /* sound i on the track: 1 (a synth track takes any synth sound; the drum track, kits), else 0 */
void preset_apply(gb_sound *s, int trk, int i);          /* and its sends (a new project) */
float preset_gain(int i);
