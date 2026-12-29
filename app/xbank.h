/* SPDX-License-Identifier: GPL-3.0-only
 * Your DX7 banks (xbank.c), written by the web editor: 8, each an image in the sample pool (app/pool.h, slots POOL_B1 and
 * POOL_BK..), two sectors: "S3F6", 3 (u16), 32 (u16), the voices used (u32, bit k = B(k+1)), the CRC-32 of what follows; then
 * 32 packed voices of 128 bytes (the DX7's own, VMEM); then the bank's name (10 characters, 0-padded, and 6 zero bytes) */
#pragma once
#include <stdint.h>
#define XB_NV 32u
#define XB_NAME (16u + XB_NV * 128u)                    /* where the name is */
#define XB_LEN (XB_NAME + 16u)
void xb_head(uint8_t *img, uint32_t used);              /* the header of an image whose body is there */
int xb_check(const uint8_t *img, uint32_t *used);       /* 0: the image (XB_LEN bytes) is whole */
