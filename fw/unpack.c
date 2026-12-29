/* SPDX-License-Identifier: GPL-3.0-only
 * The firmware's RAM image, packed in the flash (tools/rampack.py), unpacked into RAM at the start. Called by fw/xip.S from
 * the flash window, on m-bootloader's stack, interrupts off. Nothing here reads or writes a word off its boundary, or calls
 * anything outside this file; it keeps data in its registers, on the stack (few words) and in WORK_AT's table.
 * LZMA (30 KB of flash less than LZ4): Igor Pavlov's format (public domain), its raw stream as xz writes it with
 * lc 3, lp 1, pb 1: matches of any distance, and every bit of what is left coded by how likely it is where it stands, so in less
 * than a bit when it is expected. Before it, each call's 22-bit distance is made an address (tools/rampack.py): the
 * calls to one function are then alike, and pack better; put back here once all is out.
 * The packed image: [the unpacked length, u32][two sums of the unpacked image's words, u32 each][the stream]. The
 * sums: a, multiplied, the word added, its high bits folded down; b, a mixed in and multiplied, at each word: only
 * multiplies, adds, shifts and exclusive ors, which the firmware has always used. (Plain sums of the words
 * let a damaged image through: a byte's top bit wrong in a literal that a match copies an even number of words
 * further is the same error twice, and cancels: tests/unpack_test.c found one in 4000.)
 * Returns 0 when the image in RAM has the length and the sum it should; anything else: fw/xip.S goes back to
 * m-bootloader (its menu) instead of running a damaged image.
 * Written for this project after the LZMA specification (lzma-specification.txt, public domain). */
#include <stdint.h>
#ifndef RAM_AT
#define RAM_AT 0x01C30000u          /* (tests/unpack_test.c gives its own) */
#define WORK_AT 0x01C60000u         /* the probabilities, 28 KB: over the image, where the .bss will be; .noinit (fw/ram.ld) is over them */
#endif
#define IMG_MAX 0x30000u            /* (the image ends under WORK_AT) */
#define UNPK __attribute__((section(".stubc")))
typedef uint16_t __attribute__((may_alias)) half; typedef uint32_t __attribute__((may_alias)) word;   /* (the image, read by other sizes than it was written) */

/* the probabilities' places (each 16 bits, 2048 = one), as the specification has them */
enum { P_MATCH = 0, P_REP = 192, P_REP0 = 204, P_REP1 = 216, P_REP2 = 228, P_LONG = 240, P_SLOT = 432, P_DIST = 687, P_ALIGN = 802,
       P_LEN = 818, P_REPLEN = 1332, P_LIT = 1846, P_N = P_LIT + (0x300 << 4) };
typedef struct { uint32_t range, code; const uint8_t *s, *end; } rcd;

/* a bit as likely to be 0 as *p says (0: of even odds, nothing learnt); past the end of the stream: zeros (the sums tell) */
UNPK __attribute__((noinline)) static uint32_t rc_bit(rcd *r, uint16_t *p)
{
    uint32_t bound, bit;
    if (r->range < 1u << 24) { r->range <<= 8; r->code = r->code << 8 | (r->s < r->end ? *r->s : 0u); r->s++; }
    if (!p) {
        r->range >>= 1; bit = r->code >= r->range;
        if (bit) r->code -= r->range;
        return bit;
    }
    bound = (r->range >> 11) * *p; bit = r->code >= bound;
    if (bit) { r->range -= bound; r->code -= bound; *p = (uint16_t)(*p - (*p >> 5)); }
    else { r->range = bound; *p = (uint16_t)(*p + ((2048u - *p) >> 5)); }
    return bit;
}
/* n bits down a tree of probabilities: 1, then a bit at each fork */
UNPK __attribute__((noinline)) static uint32_t rc_tree(rcd *r, uint16_t *p, uint32_t n)
{
    uint32_t m = 1;
    while (n) { m = m << 1 | rc_bit(r, p + m); n--; }
    return m;
}
UNPK __attribute__((noinline)) static uint32_t rc_len(rcd *r, uint16_t *p, uint32_t ps)   /* a match's length, less 2 */
{
    if (!rc_bit(r, p)) return rc_tree(r, p + 2 + (ps << 3), 3) - 8u;
    if (!rc_bit(r, p + 1)) return rc_tree(r, p + 130 + (ps << 3), 3);
    return rc_tree(r, p + 258, 8) - 256u + 16u;
}

UNPK __attribute__((used)) int xip_unpack(const uint8_t *s, const uint8_t *end)
{
    uint32_t h[3];
    for (int i = 0; i < 3; i++) { h[i] = (uint32_t)s[0] | (uint32_t)s[1] << 8 | (uint32_t)s[2] << 16 | (uint32_t)s[3] << 24; s += 4; }
    const uint32_t len = h[0];
    if (len > IMG_MAX || (len & 3u)) return 1;
    uint8_t *const d0 = (uint8_t *)(uintptr_t)RAM_AT, *d = d0, *const dend = d0 + len;
    uint16_t *const pr = (uint16_t *)(uintptr_t)WORK_AT;
    for (int i = 0; i < P_N; i++) pr[i] = 1024;
    rcd r = { 0xFFFFFFFFu, 0, s + 1, end };                          /* (its first byte is always 0) */
    for (int i = 0; i < 4; i++) r.code = r.code << 8 | *r.s++;
    uint32_t st = 0, rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;           /* what came before (12 states); the last four distances, less 1 */
    while (d < dend) {
        uint32_t pos = (uint32_t)(d - d0), ps = pos & 1u, n;
        if (!rc_bit(&r, pr + P_MATCH + (st << 4) + ps)) {            /* a byte */
            uint32_t m = 1;
            uint16_t *p = pr + P_LIT + 0x300u * (ps << 3 | (pos ? d[-1] >> 5 : 0u));
            if (st >= 7u) {                                            /* (after a match: against the one the match would have given) */
                if (rep0 >= pos) return 2;
                uint32_t mb = d[-(int32_t)rep0 - 1];
                do { uint32_t b = (mb >> 7) & 1u, x; mb <<= 1; x = rc_bit(&r, p + ((1u + b) << 8) + m); m = m << 1 | x; if (x != b) break; } while (m < 0x100u);
            }
            while (m < 0x100u) m = m << 1 | rc_bit(&r, p + m);
            *d++ = (uint8_t)m;
            st = st < 4u ? 0u : st < 10u ? st - 3u : st - 6u;
            continue;
        }
        if (!rc_bit(&r, pr + P_REP + st)) {                            /* a match: its length, its distance */
            rep3 = rep2; rep2 = rep1; rep1 = rep0;
            n = rc_len(&r, pr + P_LEN, ps);
            st = st < 7u ? 7u : 10u;
            uint32_t slot = rc_tree(&r, pr + P_SLOT + ((n < 3u ? n : 3u) << 6), 6) - 64u;
            rep0 = slot;
            if (slot >= 4u) {
                uint32_t nb = (slot >> 1) - 1u, m = 1, k = 0; uint16_t *p;
                rep0 = 2u | (slot & 1u);
                if (slot < 14u) { rep0 <<= nb; p = pr + P_DIST + rep0 - slot; }
                else {
                    while (nb > 4u) { rep0 = rep0 << 1 | rc_bit(&r, 0); nb--; }
                    rep0 <<= 4; p = pr + P_ALIGN;
                }
                for (; k < nb; k++) { uint32_t x = rc_bit(&r, p + m); m = m << 1 | x; rep0 += x << k; }   /* (its low bits first) */
            }
        } else {                                                       /* one of the last four distances again */
            if (!rc_bit(&r, pr + P_REP0 + st)) {
                if (!rc_bit(&r, pr + P_LONG + (st << 4) + ps)) {       /* (one byte of it) */
                    if (rep0 >= pos) return 2;
                    *d = d[-(int32_t)rep0 - 1]; d++;
                    st = st < 7u ? 9u : 11u;
                    continue;
                }
            } else {
                uint32_t x;
                if (!rc_bit(&r, pr + P_REP1 + st)) x = rep1;
                else {
                    if (!rc_bit(&r, pr + P_REP2 + st)) x = rep2; else { x = rep3; rep3 = rep2; }
                    rep2 = rep1;
                }
                rep1 = rep0; rep0 = x;
            }
            n = rc_len(&r, pr + P_REPLEN, ps);
            st = st < 7u ? 8u : 11u;
        }
        n += 2u;
        if (rep0 >= pos || n > (uint32_t)(dend - d)) return 3;
        const uint8_t *m = d - rep0 - 1;
        while (n) { *d++ = *m++; n--; }
    }
    if (r.s > end) return 5;                                           /* (a cut image refused) */
    half *w = (half *)(uintptr_t)RAM_AT;                                /* the calls: addresses back to distances (tools/rampack.py) */
    for (uint32_t i = 0; i + 2u <= len / 2u; i++)
        if ((w[i] & 0xFFC0u) == 0xEA80u) {
            uint32_t v = ((uint32_t)(w[i] & 0x3Fu) << 16 | w[i + 1]) - (i + 2u);
            w[i] = (half)(0xEA80u | ((v >> 16) & 0x3Fu)); w[i + 1] = (half)v; i++;
        }
    uint32_t a = 0, b = 0;
    for (const word *x = (const word *)(uintptr_t)RAM_AT, *xe = x + len / 4u; x < xe; x++) { a = a * 0x01000193u + *x; a ^= a >> 15; b = (b ^ a) * 0x9E3779B1u; }
    return a == h[1] && b == h[2] ? 0 : 4;
}
