/* SPDX-License-Identifier: GPL-3.0-only
 * Under a unit test run as the FM-1's machine code (fm1test.sh): what it prints and its end, fm1sim.py's hooks; a file it writes is
 * printed as a sum. Built with -DSIM_HOST: the PC's side, the made-up C run from main. */
#ifndef SIM_HOST
#include <stdint.h>
#include <stdio.h>
__attribute__((noinline)) void sim_putc(int c) { __asm__ volatile("" :: "r"(c)); }
__attribute__((noinline, noreturn)) void sim_exit(int c) { __asm__ volatile("" :: "r"(c)); for (;;) ; }
__attribute__((noinline)) int sim_arg(void) { int r = 0; __asm__ volatile("" : "+r"(r)); return r; }   /* (its one argument, a number; -1: none) */
static int out(char c, FILE *f) { (void)f; sim_putc((uint8_t)c); return 0; }
static uint32_t sum, len;
static int into(char c, FILE *f) { (void)f; sum = (sum ^ (uint8_t)c) * 16777619u; len++; return 0; }
static FILE so = FDEV_SETUP_STREAM(out, NULL, NULL, _FDEV_SETUP_WRITE), file = FDEV_SETUP_STREAM(into, NULL, NULL, _FDEV_SETUP_WRITE);
FILE *const stdout = &so, *const stderr = &so, *const stdin = &so;
FILE *fopen(const char *n, const char *how) { if (how[0] != 'w') return NULL; printf("file %s: ", n); sum = 2166136261u; len = 0; return &file; }
int fclose(FILE *f) { if (f == &file) printf("%u bytes, sum %08x\n", (unsigned)len, (unsigned)sum); return 0; }
void _exit(int c) { sim_exit(c); }
void exit(int c) { sim_exit(c); }
void abort(void) { sim_exit(134); }
#ifdef BANK                                              /* (sound_same: the PC's reader of the tests' samples) */
__asm__(".section .rodata.bank,\"a\"\n.balign 4\nbank_bin: .incbin \"assets/samples.bin\"\n.text\n");
extern const uint8_t bank_bin[]; void smp_bank_set(const uint8_t *b); void slice_scan_all(void); int smp_bank_ok(void);
int smp_bank_load(const char *n) { (void)n; smp_bank_set(bank_bin); slice_scan_all(); return smp_bank_ok(); }
#endif
int main(int, char **);
void test_start(void) { static char n[12], *av[3] = { (char *)"test", n, 0 }; int a = sim_arg(); if (a >= 0) sprintf(n, "%d", a); sim_exit(main(1 + (a >= 0), av)); }
#else
#include "fm1.h"
extern const struct { const char *n; uint32_t a; } FN[];
extern const struct { uint32_t va, off, n; } SEG[];
int ARG = -1;
int main(int argc, char **argv)
{
    if (argc > 2) ARG = atoi(argv[2]);
    FILE *f = fopen(argv[1], "rb"); if (argc < 2 || !f) return 2;
    for (int i = 0; SEG[i].n; i++) { fseek(f, SEG[i].off, SEEK_SET); if (fread(M + SEG[i].va, 1, SEG[i].n, f) != SEG[i].n) return 2; }
    SP = MSIZE - 256u;
    for (int i = 0; FN[i].n; i++) if (!strcmp(FN[i].n, "test_start")) CALL(FN[i].a);
    return 2;
}
#endif
