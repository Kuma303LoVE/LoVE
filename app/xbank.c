/* SPDX-License-Identifier: GPL-3.0-only
 * Your DX7 banks as bytes (xbank.h). Written for this project. */
#include "xbank.h"
#include "store.h"

static const uint8_t HEAD[8] = { 'S', '3', 'F', '6', 3, 0, XB_NV, 0 };
static void w32(uint8_t *b, uint32_t v) { for (int i = 0; i < 4; i++) b[i] = (uint8_t)(v >> 8 * i); }
static uint32_t r32(const uint8_t *b) { return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24; }
void xb_head(uint8_t *img, uint32_t used)
{
    for (int i = 0; i < 8; i++) img[i] = HEAD[i];
    w32(img + 8, used); w32(img + 12, crc32_ieee(0, img + 16, XB_LEN - 16));
}
int xb_check(const uint8_t *img, uint32_t *used)
{
    for (int i = 0; i < 8; i++) if (img[i] != HEAD[i]) return -1;
    if (crc32_ieee(0, img + 16, XB_LEN - 16) != r32(img + 12)) return -1;
    if (used) *used = r32(img + 8);
    return 0;
}
