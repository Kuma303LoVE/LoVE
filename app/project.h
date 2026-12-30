/* SPDX-License-Identifier: GPL-3.0-only
 * A project as bytes (project.c): the tempo, each track's sound, mix, mute, grid pull and pattern, and every
 * pattern that is not empty. Little-endian, versioned; a load checks every length before using it. */
#pragma once
#include <stdint.h>
#include "../engine/engine.h"
#include "../seq/seq.h"
#include "psound.h"
#include "store.h"
#include "riff.h"
#define PRJ_HOME 80
#define PRJ_SCN 7                                    /* a scene's name (6 characters, 0 ends it) and colour (0 none, 1..8) */
#define PRJ_CLN 6                                    /* a clip's name (6 characters, 0 ends it) */
#define PRJ_NUKIT 4                                  /* PULSE's kits of yours */
/* what the firmware keeps beside the sound and the sequencer */
#define PRJ_FXV 6
typedef struct {
    uint8_t dly_div;
    uint8_t harm[SEQ_NTRK][5];                       /* root, scale, keys, chord, transpose + 64 */
    uint8_t fade;                                    /* the punch-ins' fade, 0..15 */
    uint8_t arp[SEQ_NTRK][8];                        /* each track's arpeggiator (mode, rate, oct, gate,
                                                        swing, prob, hold, order) */
    int8_t strum[SEQ_NTRK]; uint8_t vlead[SEQ_NTRK];  /* SEL 2 (STRUM < 0 from the highest note down) */
    uint8_t midi[8];                                 /* MENU > MIDI, SYNC, REC */
    psounds *ps;                                     /* each pattern's own sound (0: none kept, none read) */
    uint16_t ps_mask[SEQ_NTRK];                      /* (load) the patterns whose own sound was read into ps */
    uint8_t home[PRJ_HOME];                          /* the FM-1's settings (fw/main.c proj_rest, home_from) */
    uint16_t preset16[SEQ_NTRK];                     /* each track's sound (0xFFFF none, bit 15 edited) */
    uint8_t tex[8];                                  /* TEXTURE (SRC LEVEL TONE MOVE RATE WHEN DUCK; 0xFF none) */
    uint8_t fxv[PRJ_FXV];                            /* the delay's TONE, MIX, the reverb's DAMP, the chorus's RATE, TYPE, TONE (0..127; 0xFF none) */
    seq_patbuf *keep;                                /* each track's current pattern as last saved (SEQ_NTRK of them;
                                                        0: none kept, none read); the sound as last saved: x->ps's current one */
    uint8_t keep_got[SEQ_NTRK], pscur_got[SEQ_NTRK]; /* (load) read from the file (else: the pattern, the sound as they are) */
    uint8_t (*ukit)[16][GB_DV_N];                    /* PULSE's kits of yours (PRJ_NUKIT; 0: none kept, none read) */
    uint8_t pkit;                                    /* the kit PULSE plays (0 INIT, 1.. yours, PRJ_NUKIT + 1.. 606 707 808 909 BREAK) */
    uint8_t kvol[16];                                /* DUST's KIT, each sound's volume 0..100 */
    uint8_t *cln;                                    /* each clip's name, [SEQ_NTRK][SEQ_NPAT][PRJ_CLN] (0: not kept) */
    uint8_t *omni;                                   /* HALO's split keyboards, OMNI_BYTES (harmony.h; 0: not kept) */
    uint8_t riff[RF_N];                              /* ACID's RIFF beside its arp (riff.h) */
    uint8_t (*scn)[PRJ_SCN];                         /* each scene's name and colour (SEQ_NPAT; 0: not kept) */
    int8_t *kpit; uint8_t *kdec, *kply;              /* each KIT cell's PITCH, DECAY (127 off), PLAY 1..4, 16 each (0: not kept) */
} project_extra;
int project_save(const seq_t *q, const gb_sound *s, const project_extra *x, uint8_t *buf, uint32_t cap);   /* its length, or -1 */
/* the file's bytes [lo, lo + n) into buf (a part: a page, a chunk), its whole length returned, its CRC (32,
 * IEEE) in *crc when asked */
int project_part(const seq_t *q, const gb_sound *s, const project_extra *x, uint8_t *buf, uint32_t lo, uint32_t n, uint32_t *crc);
/* called often while a project is written or read (between its patterns, every 32 notes): the FM-1's sound
 * served meanwhile (fw/main.c audio_yield). 0: nothing */
extern void (*project_yield)(void);
/* a project read through fetch (the flash: n bytes at the file's offset off into dst, 0 = read), len bytes long;
 * check_only: only checked, nothing loaded */
typedef int (*project_fetch)(uint32_t off, void *dst, uint32_t n);
int project_load_from(seq_t *q, gb_sound *s, project_extra *x, project_fetch fetch, uint32_t len, int check_only);
int project_load(seq_t *q, gb_sound *s, project_extra *x, const uint8_t *buf, uint32_t len);
