/* SPDX-License-Identifier: GPL-3.0-only
 * MENU > SYSTEM, CPU TEST (fw/cputest.S says what is measured): for one beta, to take out once its numbers are read. */
#pragma once
#include <stdint.h>
#define CPT_N 56
#define CPT_STOP 0xFFFFu                          /* (it stopped the FM-1) */
#define CPT_NONE 0xFFFEu                          /* (not measured: no second core) */
#define CPT_MAGIC 0x43505431u
/* kept over a restart (.noinit): an instruction this processor does not know restarts the FM-1; the next press goes on after it */
typedef struct { uint32_t magic, at, bad[2]; uint16_t v[CPT_N]; } cpt_t;   /* v: cycles x 100 at 360 MHz; bad: its result is wrong */
extern cpt_t cpt;
#ifndef HOST
/* everything measured, some 30 ms: buf its room (the code run is made there), apart: other words, for the second core; between() after each */
void cpt_run(uint8_t *buf, uint32_t room, const void *apart, void (*between)(void));
#else
static inline void cpt_run(uint8_t *buf, uint32_t room, const void *apart, void (*between)(void))   /* (the twin: made-up numbers, for the page) */
{
    (void)buf; (void)room; (void)apart;
    for (uint32_t i = 0; i < CPT_N; i++) cpt.v[i] = (uint16_t)(i < 36u ? 100u + i * 37u : 800u * (i - 30u));
    cpt.v[17] = CPT_STOP; cpt.v[50] = CPT_NONE; cpt.bad[0] = 1u << 9; cpt.bad[1] = 1u << 8; cpt.magic = CPT_MAGIC; cpt.at = CPT_N;
    between();
}
#endif
