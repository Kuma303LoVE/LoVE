/* SPDX-License-Identifier: GPL-3.0-only
 * A sound written the way engine/sample.h keeps it: the start's (app/starter.c), the PC tests' and the bench's (the editor's own:
 * web/src/files.js, the tools': tools/curves.py). For each 32 samples: the curves ranked by the largest step they would leave, the best four
 * tried with the steps round the right one, the least error kept. */
#pragma once
#include <stdint.h>
#include "../engine/sample.h"
#define CURVES_SAME 0x0098E36Eu                    /* what a given sound gives (tests/sound_test.c format_test; the same number in tools/curves.py and tests/editor_e2e.js) */
/* a group, m samples (256, fewer for the last) after s[0] (the nearest) and s[1], to g (on a multiple of 4); s: its last two */
static uint32_t curves_group(const int16_t *x, uint32_t m256, int *s, uint8_t *g)
{
    int s1 = s[0], s2 = s[1];
    for (uint32_t i = 0; i < smp_bytes(m256); i++) g[i] = 0;
    ((int16_t *)(void *)g)[0] = (int16_t)s1; ((int16_t *)(void *)g)[1] = (int16_t)s2;
    for (uint32_t at = 0; at < m256; at += 32u) {
        const int m = m256 - at < 32u ? (int)(m256 - at) : 32; const int16_t *q = x + at;
        int pk[16], id[17]; int8_t code[32], best[32]; int64_t be = INT64_MAX; int bh = 0, b1 = 0, b2 = 0;
        for (int f = 0; f < 16; f++) {
            int u1 = s1, u2 = s2, j = f; pk[f] = 0;
            for (int i = 0; i < m; i++) { int r = q[i] - ((u1 * smp_curve[f][0] + u2 * smp_curve[f][1]) >> 6); r = r < 0 ? -r : r; if (r > pk[f]) pk[f] = r; u2 = u1; u1 = q[i]; }
            for (; j > 0 && pk[id[j - 1]] > pk[f]; j--) id[j] = id[j - 1];
            id[j] = f;
        }
        for (int t = 0; t < 5; t++) {                          /* (the fifth: no curve at the largest step, which can always follow) */
            int f = t < 4 ? id[t] : 0, k0 = 0; while (k0 < 12 && 2 * pk[f] > 15 << k0) k0++;
            if (t == 4) { if (be < INT64_MAX) break; k0 = 12; }
            for (int k = k0 > 2 ? k0 - 2 : 0; k <= k0 + 1 && k < 13; k++) {
                int y1 = s1, y2 = s2, i; int64_t e = 0;
                for (i = 0; i < m && e < be; i++) {
                    int p = y1 * smp_curve[f][0] + y2 * smp_curve[f][1], c = (64 * q[i] + 32 - p + (32 << k)) >> (6 + k); c = c < -8 ? -8 : c > 7 ? 7 : c;
                    int y = (p + c * (64 << k)) >> 6;
                    if (y > 32767 || y < -32768) { c += y > 0 ? -1 : 1; y = (p + c * (64 << k)) >> 6; if (c < -8 || c > 7 || y > 32767 || y < -32768) break; }   /* (never past 16 bits) */
                    e += (int64_t)(y - q[i]) * (y - q[i]); y2 = y1; y1 = y; code[i] = (int8_t)c;
                }
                if (i == m && e < be) { be = e; bh = f << 4 | k; b1 = y1; b2 = y2; for (i = 0; i < m; i++) best[i] = code[i]; }
            }
        }
        g[4 + (at >> 5)] = (uint8_t)bh; s1 = b1; s2 = b2;
        for (int i = 0; i < m; i++) g[12 + (at + (uint32_t)i) / 2u] |= (uint8_t)((best[i] & 15) << 4 * (i & 1));
    }
    s[0] = s1; s[1] = s2;
    return smp_bytes(m256);
}
