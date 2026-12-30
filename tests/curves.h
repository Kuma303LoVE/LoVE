/* SPDX-License-Identifier: GPL-3.0-only
 * A whole sound written the way engine/sample.h keeps it, for the PC's tests and the bench: app/curves.h, group after group. */
#pragma once
#include "../app/curves.h"
static uint32_t curves(const int16_t *x, uint32_t n, uint8_t *o)   /* to o (on a multiple of 4), its bytes given back */
{
    int s[2] = { 0, 0 };
    for (uint32_t at = 0; at < n; at += 256u) curves_group(x + at, n - at < 256u ? n - at : 256u, s, o + (at >> 8) * SMP_GRP);
    return smp_bytes(n);
}
