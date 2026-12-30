/* SPDX-License-Identifier: GPL-3.0-only
 * The factory sounds (presets.h); some are SLOOP 2.8.5's, their values (docs/origin/facts.json). A sound's number is its place here,
 * kept in projects and in your sounds: a new one goes at the end. DUST's are what its modes start from, not listed. PULSE 2..5 hold
 * their places, never listed. The last number, the gain that makes them all as loud, is written by `make levels`. */
#include "presets.h"

const char *const gb_kind_name[K_N] = { "BASS", "KEYS", "ORGAN", "PAD", "LEAD", "PLUCK", "STAB", "VOICE", "FX", "KIT" };
const gb_preset gb_presets[] = {
    { "SUB BASS",    ENG_SAMPLE, K_BASS, { 0, 0, 0, 0, 112, 0, 16, 0 }, { 0, 127, 127, 20 }, 0, 1, { 0, 0, 0, 0 }, { -1 }, 1078 },
    { "SOFT KEYS",   ENG_SAMPLE, K_KEYS, { 1, 0, 0, 0, 122, 0, 0, 0 }, { 0, 127, 127, 40 }, 0, 0, { 0, 18, 10, 30 }, { -1 }, 1002 },
    { "CHORD STAB",  ENG_SAMPLE, K_STAB, { 2, 0, 0, 0, 118, 0, 8, 0 }, { 0, 127, 127, 30 }, 0, 0, { 0, 0, 24, 26 }, { -1 }, 1518 },
    { "WARM PAD",    ENG_SAMPLE, K_PAD, { 3, 0, 0, 1, 104, 0, 0, 0 }, { 44, 90, 120, 70 }, 0, 0, { 0, 30, 10, 50 }, { -1 }, 656 },
    { "VOX AAH",     ENG_SAMPLE, K_VOICE, { 4, 0, 0, 1, 112, 0, 0, 0 }, { 24, 90, 120, 52 }, 0, 0, { 0, 20, 0, 40 }, { -1 }, 738 },
    { "DEEP SUB",    ENG_SAMPLE, K_BASS, { 0, -12, 0, 0, 92, 0, 40, 0 }, { 0, 127, 127, 30 }, 0, 1, { 0, 0, 0, 0 }, { -1 }, 704 },
    { "TINE EP",     ENG_FM6, K_KEYS, { 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 127, 0 }, 0, 0, { 0, 45, 25, 35 }, { -1 }, 464 },
    { "GLASS BELL",  ENG_FM6, K_PLUCK, { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, 127, 0 }, 0, 0, { 0, 10, 30, 70 }, { -1 }, 804 },
    { "ROUND BASS",  ENG_FM6, K_BASS, { 0, 0, 0, 0, 0, 0, 0, 2 }, { 0, 0, 127, 0 }, 0, 1, { 0, 0, 10, 10 }, { -1 }, 939 },
    { "BRASS SECT",  ENG_FM6, K_STAB, { 0, 0, 0, 0, 0, 0, 0, 3 }, { 0, 0, 127, 0 }, 0, 0, { 0, 25, 20, 40 }, { -1 }, 722 },
    { "SOFT PAD",    ENG_FM6, K_PAD, { 0, 0, 0, 0, 0, 0, 30, 4 }, { 0, 0, 127, 0 }, 0, 0, { 0, 60, 30, 70 }, { -1 }, 760 },
    { "WOOD BARS",   ENG_FM6, K_PLUCK, { 0, 0, 0, 0, 0, 0, 0, 5 }, { 0, 0, 127, 0 }, 0, 0, { 0, 0, 25, 40 }, { -1 }, 2011 },
    { "DRAWBARS",    ENG_FM6, K_ORGAN, { 0, 0, 0, 0, 0, 0, 0, 6 }, { 0, 0, 127, 0 }, 0, 0, { 10, 40, 0, 30 }, { -1 }, 844 },
    { "NYLON PICK",  ENG_FM6, K_PLUCK, { 0, 0, 0, 0, 0, 0, 0, 7 }, { 0, 0, 127, 0 }, 0, 0, { 0, 20, 35, 30 }, { -1 }, 1463 },
    { "PULSE",       ENG_DRUM, K_KIT, { 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0 }, 0, 0, { 0, 0, 0, 0 }, { -1 }, 1000 },
    { "PULSE 2",     ENG_DRUM, K_KIT, { 1, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0 }, 0, 0, { 0, 0, 0, 0 }, { -1 }, 1000 },
    { "PULSE 3",     ENG_DRUM, K_KIT, { 2, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0 }, 0, 0, { 0, 0, 0, 0 }, { -1 }, 1000 },
    { "PULSE 4",     ENG_DRUM, K_KIT, { 3, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0 }, 0, 0, { 0, 0, 0, 0 }, { -1 }, 1000 },
    { "PULSE 5",     ENG_DRUM, K_KIT, { 4, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0 }, 0, 0, { 0, 0, 0, 0 }, { -1 }, 1000 },
    { "KIT 16",      ENG_SLICE, K_FX, { 0, 2, 0, 0, 0, 0, 127, 127 }, { 0, 127, 127, 30 }, 0, 0, { 0, 0, 0, 12 }, { -1 }, 1123 },
    { "LOOP 16",     ENG_SLICE, K_FX, { 25, 2, 0, 0, 1, 0, 90, 110 }, { 0, 127, 127, 12 }, 0, 0, { 10, 0, 20, 10 }, { -1 }, 2303 },
    { "LOOP REV",    ENG_SLICE, K_FX, { 25, 2, 0, -2, 0, 1, 127, 100 }, { 0, 127, 127, 30 }, 0, 0, { 0, 0, 30, 30 }, { -1 }, 2257 },
    { "USR SLICE",   ENG_SLICE, K_FX, { 1, 4, 0, 0, 0, 0, 127, 127 }, { 0, 127, 127, 30 }, 0, 0, { 0, 0, 0, 12 }, { -1 }, 891 },
    { "ACID 303",    ENG_ACID, K_BASS, { 64, 80, 64, 50, 64, 0, 0, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 12, 8 }, { -1 }, 2266 },
    { "ACID SQR",    ENG_ACID, K_BASS, { 56, 88, 72, 44, 72, 3, 0, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 12, 8 }, { -1 }, 2595 },
    { "DEEP 303",    ENG_ACID, K_BASS, { 36, 50, 40, 70, 40, 0, 0, 30 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 12, 8 }, { -1 }, 2424 },
    { "SCREAM 303",  ENG_ACID, K_BASS, { 70, 115, 100, 40, 100, 0, 70, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 12, 8 }, { -1 }, 1223 },
    { "808 BASS",    ENG_ACID, K_BASS, { 112, 10, 8, 104, 40, 2, 56, 52 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 12, 8 }, { SP_A_WIDE, 1, SP_VOICE, 2, -1 }, 1382 },
    { "REESE",       ENG_ACID, K_BASS, { 52, 40, 36, 96, 30, 1, 30, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 12, 8 }, { SP_A_WIDE, 1, SP_A_PW, 80, SP_VOICE, 2, -1 }, 1785 },
    { "CLEAN SQR",   ENG_ACID, K_BASS, { 60, 56, 56, 50, 48, 3, 0, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 12, 8 }, { SP_FTYPE, 1, -1 }, 2624 },
    /* the other synths' filters (engine/bass303.c): each with sounds of its own */
    { "MINI BASS",   ENG_ACID, K_BASS, { 50, 40, 54, 58, 44, 0, 0, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 8, 6 }, { SP_FTYPE, 3, SP_A_SUB, 60, -1 }, 1597 },
    { "MINI FAT",    ENG_ACID, K_BASS, { 44, 52, 44, 76, 40, 1, 0, 26 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 0, 6 }, { SP_FTYPE, 3, SP_A_SUB, 80, SP_A_PW, 44, -1 }, 1534 },
    { "MINI PLUCK",  ENG_ACID, K_BASS, { 38, 64, 96, 30, 60, 3, 0, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 20, 14 }, { SP_FTYPE, 3, SP_A_WIDE, 1, -1 }, 3094 },
    { "MINI SING",   ENG_ACID, K_BASS, { 62, 116, 64, 60, 60, 0, 0, 52 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 24, 16 }, { SP_FTYPE, 3, SP_A_SAT, 70, SP_A_TRACK, 64, -1 }, 1234 },
    { "MS20 BASS",   ENG_ACID, K_BASS, { 46, 72, 72, 44, 60, 0, 0, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 8, 6 }, { SP_FTYPE, 4, -1 }, 1460 },
    { "MS20 SCREAM", ENG_ACID, K_BASS, { 54, 120, 98, 46, 96, 3, 30, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 14, 10 }, { SP_FTYPE, 4, -1 }, 893 },
    { "MS20 DIRT",   ENG_ACID, K_BASS, { 42, 98, 64, 50, 80, 0, 64, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 0, 6 }, { SP_FTYPE, 4, SP_A_DIST, 1, SP_A_FM, 46, -1 }, 1521 },
    { "SEM ROUND",   ENG_ACID, K_BASS, { 50, 44, 42, 72, 40, 3, 0, 26 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 8, 8 }, { SP_FTYPE, 5, SP_A_SUB, 56, -1 }, 1619 },
    { "SEM RUBBER",  ENG_ACID, K_BASS, { 42, 108, 84, 36, 60, 0, 0, 34 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 14, 8 }, { SP_FTYPE, 5, SP_A_SUB, 30, -1 }, 1382 },
    { "JUNO BASS",   ENG_ACID, K_BASS, { 48, 46, 48, 62, 44, 3, 0, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 44, 0, 8 }, { SP_FTYPE, 6, SP_A_SUB, 90, SP_A_PW, 88, -1 }, 2199 },
    { "JUNO ACID",   ENG_ACID, K_BASS, { 50, 112, 86, 44, 72, 0, 0, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 16, 10 }, { SP_FTYPE, 6, -1 }, 2256 },
    { "WASP STING",  ENG_ACID, K_BASS, { 72, 104, 92, 44, 84, 3, 0, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 14, 10 }, { SP_FTYPE, 7, -1 }, 1703 },
    { "WASP BUZZ",   ENG_ACID, K_BASS, { 74, 86, 56, 60, 70, 0, 34, 21 }, { 0, 64, 127, 8 }, 0, 1, { 0, 0, 0, 6 }, { SP_FTYPE, 7, SP_A_SUB, 70, -1 }, 1078 },
};
const int gb_npresets = (int)(sizeof gb_presets / sizeof gb_presets[0]);
