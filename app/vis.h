/* SPDX-License-Identifier: GPL-3.0-only
 * The start's title screen (vis.c), drawn a tile at a time like every screen. Written for this project; portable (the
 * PC draws the same). */
#pragma once
#include <stdint.h>

#define VIS_SPLASH_MS 2600u
void vis_splash(uint32_t ms, const uint16_t *col);   /* what it shows ms after the start (col: the tracks' four colours, kept) */
void vis_splash_draw(void);
