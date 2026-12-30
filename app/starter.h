/* SPDX-License-Identifier: GPL-3.0-only
 * The sounds DUST comes with (starter.c): a flute and a kit, put once in free slots of the sample pool, yours from then on: played, renamed,
 * written over, erased as any other. The firmware keeps them in assets/starter.bin, 7.5 times smaller than in the pool: a sound's spectrum,
 * block by block, its precision set by what the ear hears of each band (tools/mkstarter.c writes it and tells the format). */
#pragma once
#include <stdint.h>
#define STARTER_SET 1                       /* the set's number: a pool whose directory says it was given (pool_dir.given) never gets it again */
#define STARTER_N 2
#define STARTER_MEM 40000u                  /* the room it works in, on a word */
uint32_t starter_size(int i);               /* what sound i takes in the pool (its header, 512 bytes, and its data) */
/* sound i, by pages of 256 bytes from its byte 256 on, then the first page (so a slot half written has no header):
 * put(off, page): 0 = written. Gives 0, or -1 */
int starter_give(int i, void *mem, int (*put)(uint32_t off, const uint8_t *page));
