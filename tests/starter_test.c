/* SPDX-License-Identifier: GPL-3.0-only
 * The sounds DUST comes with (app/starter.c): each read whole into a slot the engine takes, every byte of it given, its CRC right, no page twice, the
 * header last; its zones sound (none silent nor cut); a flash that fails is said. starter_test OUTDIR: the slots written there. */
#include "../app/starter.h"
#include "../app/store.h"
#include "../engine/sample.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static uint8_t slot[SMP_USR_MAX] __attribute__((aligned(4))), seen[SMP_USR_MAX / 256]; static uint32_t mem[STARTER_MEM / 4], given; static int stop;
static int put(uint32_t off, const uint8_t *page)
{
    if (stop && !--stop) return -1;
    CHECK(!(off & 255u) && off + 256u <= sizeof slot && !seen[off >> 8], "page %X", off);
    CHECK(off || seen[1], "the header before the rest");
    seen[off >> 8] = 1; memcpy(slot + off, page, 256); given++; return 0;
}
int main(int argc, char **argv)
{
    for (int i = 0; i < STARTER_N; i++) {
        memset(slot, 0xFF, sizeof slot); memset(seen, 0, sizeof seen); memset(mem, 0xA5, sizeof mem); given = 0;
        uint32_t n = starter_size(i), place = (n + 4095u) & ~4095u, len, crc;
        CHECK(!starter_give(i, mem, put), "sound %d not given", i);
        memcpy(&len, slot + 16, 4); memcpy(&crc, slot + 20, 4);
        CHECK(n == 512u + len && given == (n + 255u) / 256u, "%u pages for %u bytes", given, n);
        CHECK(crc == crc32_ieee(0, slot + 512, len), "its CRC");
        int nz = smp_user_head_ok(slot, place); CHECK(nz > 0, "the engine refuses it");
        smp_user_scan(i, slot, place); char nm[10]; printf("  %-8s %2d zones, %u bytes\n", smp_user_name(i, nm), nz, n);
        for (int k = 0; k < nz; k++) {
            const smp_zone *z = smp_zone_of(SMP_USR | (uint32_t)i << 5 | (uint32_t)k); int16_t *x = malloc(2 * z->n); smp_dec d = smp_key(slot + 512 + z->off, 0); int pk = 0, flat = 0;
            smp_decode(slot + 512 + z->off, &d, (int)z->n, x, 1);
            for (uint32_t j = 0; j < z->n; j++) { int a = abs(x[j]); pk = a > pk ? a : pk; flat += a >= 32767; }
            CHECK(pk > 3000 && flat < 20, "zone %d: peak %d, %d at full scale", k + 1, pk, flat);
            if (argc > 1) { char f[300]; snprintf(f, sizeof f, "%s/%d-%02d.raw", argv[1], i, k + 1); FILE *o = fopen(f, "wb"); if (o) { fwrite(x, 2, z->n, o); fclose(o); } }
            free(x);
        }
        for (int at = 1; at < 40; at += 19) { stop = at; memset(seen, 0, sizeof seen); CHECK(starter_give(i, mem, put) == -1 && !seen[0], "a write that failed, not said"); stop = 0; }
    }
    printf("starter: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
