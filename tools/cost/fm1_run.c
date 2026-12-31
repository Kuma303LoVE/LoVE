/* SPDX-License-Identifier: GPL-3.0-only
 * The FM-1's machine code made C (fm1sim.py), run: fm1_run ELF SCENE BLOCKS [functions shown]: what a block costs, where. */
#include "fm1.h"
extern const struct { const char *n; uint32_t a; } FN[]; extern const char *const KINDS[]; extern const int NRUN, NKIND;
extern const struct { uint32_t va, off, n; } SEG[];
struct run { uint32_t f, at; uint8_t k[16]; };
extern const struct run RUN[];
static uint32_t sym(const char *n) { for (int i = 0; FN[i].n; i++) if (!strcmp(FN[i].n, n)) return FN[i].a; printf("no %s\n", n); exit(1); }
static uint32_t data(const char *elf, const char *nm, const char *n)
{
    char c[600]; snprintf(c, sizeof c, "%s %s | awk '$3 == \"%s\" { print $1 }'", nm, elf, n); FILE *p = popen(c, "r"); unsigned a = 0; if (fscanf(p, "%x", &a) != 1) { printf("no %s\n", n); exit(1); } pclose(p); return a;
}
typedef struct { const char *n; uint64_t cy; uint32_t a; } fc;
static int cmp(const void *a, const void *b) { uint64_t x = ((const fc *)a)->cy, y = ((const fc *)b)->cy; return x < y ? 1 : x > y ? -1 : 0; }
int main(int argc, char **argv)
{
    if (argc < 5) { printf("fm1_run ELF LLVM_NM SCENE BLOCKS [functions]\n"); return 2; }
    int sc = atoi(argv[3]), n = atoi(argv[4]), top = argc > 5 ? atoi(argv[5]) : 0;
    FILE *f = fopen(argv[1], "rb"); for (int i = 0; SEG[i].n; i++) { fseek(f, SEG[i].off, SEEK_SET); if (fread(M + SEG[i].va, 1, SEG[i].n, f) != SEG[i].n) return 1; } fclose(f);
    uint32_t bs = sym("bench_start"), bb = sym("bench_block"), at_t = data(argv[1], argv[2], "bench_t"), at_h = data(argv[1], argv[2], "bench_hash"), at_s = data(argv[1], argv[2], "bench_st"), at_n = data(argv[1], argv[2], "bench_ns");
    static uint64_t st[25][24]; static uint32_t stn[25];
    SP = MSIZE - 256u; r0 = (uint32_t)sc; CALL(bs); memset(C, 0, sizeof(uint64_t) * (size_t)NRUN); TK = 0;
    uint64_t c0 = CY, crit = 0, sum[4] = { 0 }; uint32_t worst = 0, sp = SP, *each = calloc((size_t)n, 4);
    for (int b = 0; b < n; b++) {
        r0 = (uint32_t)b; CALL(bb); if (SP != sp) { printf("the stack is off by %d\n", (int)(sp - SP)); return 1; }
        uint32_t t[4]; for (int i = 0; i < 4; i++) sum[i] += t[i] = R32(at_t + 4u * (uint32_t)i);
        uint32_t c = (t[0] > t[1] ? t[0] : t[1]) + t[2] - t[3]; crit += c; if (c > worst) worst = c; each[b] = c;
        uint32_t ns = R32(at_n); stn[ns]++; for (uint32_t i = 0; i < ns; i++) st[ns][i] += R32(at_s + 4u * i);
    }
    const double BL = 360e6 * 64 / 44100;                /* (a block's time in cycles at 360 MHz) */
    printf("scene %d: %d blocks, hash %08x\n  cycles a block (reckoned): voices %.0f + %.0f, mix %.0f of which %.0f at once with the rest; the block %.0f = %.1f %% of its time, worst %.1f %%\n",
           sc, n, R32(at_h), (double)sum[0] / n, (double)sum[1] / n, (double)sum[2] / n, (double)sum[3] / n, (double)crit / n, 100.0 * (double)crit / n / BL, 100.0 * worst / BL);
    for (int j = 1; j < 25; j++) if (stn[j]) {           /* (as many blocks went that way) */
        printf("  the mix, step by step (%u blocks):", stn[j]);
        for (int i = 0; i < j; i++) printf(i % 3 == 0 ? " alone %.0f" : i % 3 == 1 ? ", second core %.0f" : " / first %.0f,", (double)st[j][i] / stn[j]);
        printf("\n");
    }
    uint64_t k[17] = { 0 }; for (int i = 0; i < NRUN; i++) for (int j = 0; j < NKIND; j++) k[j] += C[i] * RUN[i].k[j];
    printf("  instructions a block:"); for (int j = 0; j < NKIND; j++) if (k[j]) printf(" %s %.0f", KINDS[j], (double)k[j] / n); printf(", taken %.0f\n", (double)TK / n);
    printf("  its dearest blocks:"); for (int j = 0; j < 8; j++) { int m = 0; for (int b = 1; b < n; b++) if (each[b] > each[m]) m = b; printf(" %d (%.1f %%)", m, 100.0 * each[m] / BL); each[m] = 0; } printf("\n");
    static fc L[8192]; int nl = 0; double all = (double)(CY - c0) / 100;
    for (int i = 0; FN[i].n; i++) { L[nl].n = FN[i].n; L[nl].a = FN[i].a; L[nl++].cy = 0; }
    for (int i = 0; i < NRUN; i++) if (C[i]) for (int j = 0; j < nl; j++) if (L[j].a == RUN[i].f) { L[j].cy += C[i] * W[i] / 100; break; }
    qsort(L, (size_t)nl, sizeof *L, cmp);
    for (int j = 0; j < top && j < nl; j++) printf("  %6.2f %% %8.0f  %s\n", 100.0 * (double)L[j].cy / all, (double)L[j].cy / n, L[j].n);
    if (getenv("FM1_RUNS")) { FILE *o = fopen(getenv("FM1_RUNS"), "w"); for (int i = 0; i < NRUN; i++) if (C[i]) fprintf(o, "%x %x %.2f %u\n", RUN[i].f, RUN[i].at, (double)C[i] / n, W[i] / 100); fclose(o); }
    return 0;
}
