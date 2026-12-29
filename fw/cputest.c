/* SPDX-License-Identifier: GPL-3.0-only
 * MENU > SYSTEM, CPU TEST: fw/cputest.S's sequences copied into RAM, run, timed. For one beta: to take out
 * once its numbers are read. From the flash window, but for the runner (cpt_go). */
#include "cputest.h"
#include "../hal/fm1/fm1.h"
#include "../hal/fm1/board.h"
#include "../hal/fm1/cpu1.h"
#include "../hal/fm1/irq.h"
#define XT __attribute__((section(".xtext.cputest"), minsize, noinline))
enum { SAME = 1, HIDE = 2, ODD = 4, BOTH = 8, APART = 16, HERE = 32, FLASH = 64, COLD = 128 };   /* (fw/cputest.S) */
extern const uint16_t cpt_seq[], cpt_seq_end[], cpt_ret[];
uint32_t cpt_go(uint32_t *f);
cpt_t cpt __attribute__((section(".noinit")));

/* the registers at a sequence's start, its words; k: how many times it was timed (a line of the window never read) */
XT static void fresh(uint32_t *f, uint32_t *ram, int how, uint32_t k, uint32_t code, uint32_t times)
{
    static const uint32_t R[6] = { 0x3F800000u, 0x3FA00000u, 0x3FC00000u, 0x3FE00000u, 0x3F000000u, 0x3F802000u };   /* 1 1.25 1.5 1.75, 0.5, 1 + 2^-10 */
    for (uint32_t i = 0; i < 6u; i++) f[i] = R[i];
    for (uint32_t i = 0; i < 64u; i++) ram[i] = 0x3E800000u + (i << 19);
    ram[63] = (uint32_t)(uintptr_t)&ram[63];
    f[6] = (how & COLD) ? 0x02063000u + k * 4096u : (how & FLASH) ? ((uint32_t)(uintptr_t)cpt_seq + 31u) & ~31u : (uint32_t)(uintptr_t)ram;
    f[7] = f[6]; f[8] = 3u; f[9] = ram[63]; f[10] = 5u; f[11] = 7u; f[16] = code; f[17] = times;
}
/* the timer's steps it took; with, the second core at it before and after; 0: the second core is not there */
XT static uint32_t timed(uint32_t *f, uint32_t *with)
{
    if (with) {
        if (!cpu1_run((cpu1_fn)(void (*)(void))cpt_go, (uint32_t)(uintptr_t)with)) return 0;
        uint32_t t0 = time_ticks(); while ((uint32_t)(time_ticks() - t0) < 240u) { }      /* (4 us: it is under way) */
    }
    irq_off();
    uint32_t t = cpt_go(f);
    irq_on();
    if (with) (void)cpu1_wait(20000u);
    return t;
}
XT static uint32_t bits(float x) { union { float f; uint32_t u; } a; a.f = x; return a.u; }
XT static float mac(float c, float a, float b) { __asm__ volatile("%0 += %1 * %2 (f)" : "+r"(c) : "r"(a), "r"(b)); return c; }
XT static float two(float c, float a, float b) { float p; __asm__ volatile("%0 = %1 * %2 (f)" : "=r"(p) : "r"(a), "r"(b)); __asm__ volatile("%0 = %0 + %1 (f)" : "+r"(c) : "r"(p)); return c; }

XT void cpt_run(uint8_t *buf, uint32_t room, const void *apart, void (*between)(void))
{
    uint32_t f[18], g[18], last[4] = { 0, 0, 0, 0 }, own = 0;
    uint32_t *ram = (uint32_t *)(void *)(buf + room - 256u);
    uint16_t *c = (uint16_t *)(void *)buf;
    uint32_t from = 0, i = 0;
    if (cpt.magic == CPT_MAGIC && cpt.at < CPT_N) { cpt.v[cpt.at] = CPT_STOP; from = cpt.at + 1u; }   /* (stopped by it: on from the next) */
    else { cpt.bad[0] = cpt.bad[1] = 0; for (uint32_t k = 0; k < CPT_N; k++) cpt.v[k] = CPT_NONE; }
    cpt.at = from; cpt.magic = CPT_MAGIC;
    for (const uint16_t *s = cpt_seq; s < cpt_seq_end; ) {
        const uint32_t len = s[0] / 2u, n = s[1] & 255u, copies = s[1] >> 8, how = s[2] & 255u;
        const uint16_t *code = s + 3, *at = code;
        s = code + len;
        if (!(how & HERE)) {                              /* each at a place of its own, the same each time: no cache to mind */
            if ((uint32_t)(uintptr_t)c & 2u) *c++ = cpt_ret[0];
            if (how & ODD) *c++ = cpt_ret[0];
            at = c;
            for (uint32_t k = 0; k < copies; k++) for (uint32_t j = 0; j < len; j++) *c++ = code[j];
            *c++ = cpt_ret[0];
            CSYNC();
        }
        const uint32_t a = (uint32_t)(uintptr_t)at;
        if (i >= from || i == 0u) {                      /* (0, the runner's own time: always) */
            cpt.at = i;
            fresh(f, ram, 0, 0, a, 1u);                      /* once: what it leaves */
            uint32_t t1 = timed(f, 0), diff = 0;
            for (uint32_t k = 0; k < 4u; k++) { diff |= last[k] ^ f[12u + k]; last[k] = f[12u + k]; }
            if ((how & SAME) && diff) cpt.bad[i >> 5] |= 1u << (i & 31u);
            if (!(how & HIDE)) {
                uint32_t times = 3600u / (t1 + 1u), best = 0xFFFFFFFFu, sum = 0;   /* (some 60 us) */
                const int two_c = (how & (BOTH | APART)) != 0;
                times = times > 64u ? 64u : times < 1u ? 1u : times;
                if (how & COLD) times = 4u;
                for (uint32_t k = 0; k < 4u; k++) {
                    fresh(f, ram, (int)how, k, a, times);
                    if (two_c) { fresh(g, ram, (int)how, k, a, times * 4u); if (how & APART) g[6] = (uint32_t)(uintptr_t)apart & ~3u; }
                    uint32_t t = timed(f, two_c ? g : 0);
                    sum += t; if (t < best) best = t;
                }
                if (two_c || (how & COLD)) best = (sum + 2u) / 4u;
                uint32_t v = best * 600u / times;                              /* cycles x 100, a run (6 to a step of the timer) */
                if (i == 0u) own = v;
                else v = v > own ? (v - own + copies * n / 2u) / (copies * n) : 0;
                cpt.v[i] = (uint16_t)(!best ? CPT_NONE : v > 65000u ? 65000u : v);
            }
        }
        if (!(how & HIDE)) i++;
        between();
    }
    cpt.at = i;                                              /* product-and-sum: is it the product, then the sum? */
    uint32_t r = 2463534242u, eq = 0;
    for (uint32_t k = 0; k < 256u; k++) {
        union { float f; uint32_t u; } x[3];
        for (int j = 0; j < 3; j++) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; x[j].u = 0x3E800000u + (r & 0x81FFFFFFu); }   /* (0.25 to 4, either sign) */
        eq += bits(mac(x[0].f, x[1].f, x[2].f)) == bits(two(x[0].f, x[1].f, x[2].f));
    }
    cpt.v[i] = (uint16_t)(eq * 100u);
    cpt.v[i + 1u] = mac(-1.00048828125f, 1.000244140625f, 1.000244140625f) != 0.0f ? 100u : 0u;   /* (1 + 2^-12, squared: 2^-24 more than its rounding) */
    cpt.at = CPT_N;
}
