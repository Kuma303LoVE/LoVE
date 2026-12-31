/* SPDX-License-Identifier: GPL-3.0-only
 * What a block of sound costs on the FM-1: LoVE's engines, built by its compiler, run on the PC (fm1sim.py, fm1cost.sh).
 * Scenes: 0 a full moment: HALO's 12 notes, an ACID line with its DIST, PULSE on 16ths (kick clap hats crash), the reverb, the delay,
 * the chorus, two filters, GLUE; 1 a usual one: 4 notes, ACID, kick and hats, the three effects; 2 nothing played, 3 HALO's 12 notes
 * alone, 4 ACID alone (14 REESE, 24 808, 34 SQUARE; + 50 with SUB), 5 PULSE alone, 6 DUST alone, 4 notes of a looped sample (16 with BITS and
 * DRV), 7 its loop in 16 slices, 4 at once (17 backwards). Built for the PC too (HOSTBENCH): the same hash = the same samples. */
#include "../../engine/engine.h"
#include "../../engine/fm6.h"
#include "../../engine/sample.h"
#include "../../engine/slice.h"
#include "../../app/love_pads.h"
#define SIXTEENTH 82                                     /* (blocks: 126 BPM) */
static int16_t fxmem[GB_FX_MEM + 8], pmem[GB_HIST + 2 * GB_MODL + GB_CHO + GB_REV_LOW + 64];
static gb_sound S; static gb_bus A, B;
static int32_t out[GB_BLOCK * 2];
uint32_t bench_hash, bench_t[5];                         /* the last block's cycles: the first core's voices, the second's, the mix, what it saves by its second core; voices */
uint32_t bench_st[24], bench_ns;                         /* the mix step by step: alone, then a job on the second core, the first core's own work meanwhile, alone.. */
static uint32_t par_t, par_c, st_at;
static void step(uint32_t v) { if (bench_ns < 24u) bench_st[bench_ns++] = v; }
__attribute__((noinline)) uint32_t sim_clock(void) { uint32_t r = 0; __asm__ volatile("" : "+r"(r)); return r; }   /* (fm1sim.py: the cycles so far) */
static int par_run(void (*fn)(void *), void *arg) { uint32_t t = sim_clock(); step(t - st_at); fn(arg); par_t = sim_clock(); par_c = par_t - t; step(par_c); return 1; }
static int par_wait(void) { uint32_t c = sim_clock(); step(c - par_t); st_at = c; c -= par_t; bench_t[3] += c < par_c ? c : par_c; return 0; }
static int scene, last;
#define KEY(k) GB_OWNER(OWN_KEY, k)
#define SEQ GB_OWNER(OWN_SEQ, 0)
static void hit(int n, float v) { snd_note_on(&S, SEQ, 3, n, v); snd_note_off(&S, SEQ, 3, n); }
static void put(int t, int k, int v) { gb_patch_set(&S.trk[t].patch, k, v); }
/* DUST's material: 1.5 s of a plucked tone in some noise, in a slot as the editor writes it (22 050 Hz; engine/sample.h), but one curve all along, its step
 * from the level: what reading it costs depends on neither */
#define SMPS 32768
static uint32_t slot[(512 + SMPS / 256 * SMP_GRP) / 4], bank[12];
static void material(void)
{
    uint8_t *b = (uint8_t *)slot; smp_zone z = { .n = SMPS, .ls = SMPS / 4, .le = SMPS - 1, .rate = 1u << 15, .root16 = 960, .hi = 127, .looped = 1 };
    int y1 = 0, y2 = 0, amp = 24000, k = 0; uint32_t ph = 0, r = 1;
    slot[0] = 0x504D5346u; b[4] = 2; b[6] = 1; slot[4] = SMPS / 256 * SMP_GRP; __builtin_memcpy(b + 32, &z, sizeof z);
    for (int i = 0; i < SMPS; i++) {
        if (i % 32 == 0) amp -= amp >> 8;
        ph += 21474836u; r = r * 1664525u + 1013904223u;       /* (110 Hz) */
        int t = (int)(ph >> 16) - 32768, x = ((t < 0 ? -t : t) * 2 - 32768) * amp / 32768 + ((int)(r >> 16) - 32768) * amp / 262144;
        uint8_t *g = b + 512 + (i >> 8) * SMP_GRP;
        if (i % 256 == 0) { ((int16_t *)(void *)g)[0] = (int16_t)y1; ((int16_t *)(void *)g)[1] = (int16_t)y2; }
        if (i % 32 == 0) { for (k = 0; 15 << k < amp; ) k++; g[4 + (i >> 5 & 7)] = (uint8_t)(13 << 4 | k); }
        int p = y1 * smp_curve[13][0] + y2 * smp_curve[13][1], c = (64 * x - p + (32 << k)) >> (6 + k); c = c < -8 ? -8 : c > 7 ? 7 : c;
        y2 = y1; y1 = (p + c * (64 << k)) >> 6;
        g[12 + (i & 255) / 2] |= (uint8_t)((c & 15) << 4 * (i & 1));
    }
    smp_head *h = (smp_head *)bank; h->magic = SMP_MAGIC; h->ver = 5; h->nsets = 1; h->data_off = 48;
    smp_set *q = (smp_set *)(bank + 8); q->kind = SK_SLICE;    /* (no sound of the firmware's own) */
    smp_bank_set((const uint8_t *)bank); smp_user_scan(0, b, sizeof slot); slice_scan_all();
}
void bench_start(int sc)
{
    int body = sc / 1000, flt = sc / 100 % 10, sub, alt; sc %= 100;   /* + 100 x ACID's FILTER, 1 PURE .. 7 WASP; + 1000: its BODY */
    sub = sc >= 50; alt = sc / 10 % 5;
    sc %= 10;
    scene = sc; last = -1; bench_hash = 2166136261u;
    snd_init(&S, fxmem, pmem); sm_jump(&S.master, 1.0f); S.beat = 60.0f / 126.0f * 44100.0f;
    gb_par_run = par_run; gb_par_wait = par_wait;
    int halo = sc == 0 || sc == 3 ? 12 : sc == 1 ? 4 : 0, acid = sc == 0 || sc == 1 || sc == 4, fx = sc == 0 || sc == 1;
    gb_patch_default(&S.trk[1].patch, ENG_FM6); gb_patch_default(&S.trk[2].patch, ENG_ACID); gb_patch_default(&S.trk[3].patch, ENG_DRUM);
    gb_patch_default(&S.trk[0].patch, ENG_SAMPLE);
    int pt = FM6_NFACTORY + FM6_NBANK; put(1, SP_E7, pt); fm6_user_set(1, pt, love_pads[3]);
    S.trk[1].patch.poly = 12;
    if (sc == 0) { put(2, SP_DIST, 70); put(1, SP_LSHP, 40); sm_jump(&S.trk[1].filt, -0.3f); sm_jump(&S.trk[2].lcut, 0.2f); S.glue = 0.5f; }
    if (fx) {
        for (int t = 1; t < 4; t++) { sm_jump(&S.trk[t].send_rev, 0.4f); sm_jump(&S.trk[t].send_dly, t < 3 ? 0.3f : 0.0f); }
        sm_jump(&S.trk[1].send_cho, 0.6f); S.dly_fb = 0.4f; S.rev_fb = 0.8f;
    }
    if (!acid) S.trk[2].mute = 1;
    if (sc == 4) { put(2, SP_E5, alt); if (sub) put(2, SP_A_SUB, 80); }
    if (flt) { put(2, SP_FTYPE, flt); put(2, SP_E1, 100); }
#ifdef SP_A_BODY
    if (body) put(2, SP_A_BODY, 1);
#endif
    if (sc >= 6) {
        material(); S.trk[1].mute = 1;
        if (sc == 7) { gb_patch_default(&S.trk[0].patch, ENG_SLICE); put(0, SP_E0, 1); put(0, SP_E5, alt); }
        else {
            put(0, SP_E3, 1); if (alt) { put(0, SP_E2, 40); put(0, SP_E6, 60); }
            for (int k = 0; k < 4; k++) snd_note_on(&S, KEY(k), 0, 48 + 7 * k, 0.8f);
        }
    }
    static const int8_t chord[12] = { 36, 43, 48, 52, 55, 59, 60, 64, 67, 71, 74, 79 };
    for (int k = 0; k < halo; k++) snd_note_on(&S, KEY(k), 1, chord[k], 0.8f);
}
void bench_block(int b)                                  /* block b: its notes, the sound, as fw/main.c render_block */
{
    static const uint8_t line[16] = { 36, 36, 48, 36, 39, 36, 43, 46, 36, 48, 36, 41, 36, 39, 43, 36 };
    if (b % SIXTEENTH == 0) {
        int st = b / SIXTEENTH % 16;
        if (scene == 0 || scene == 1 || scene == 4) {
            int n = line[st], slide = st % 4 == 3;
            if (!slide && last >= 0) snd_note_off(&S, SEQ, 2, last);
            snd_note_on(&S, SEQ, 2, n, st % 8 == 4 ? 1.0f : 0.8f);
            if (slide && last >= 0 && last != n) snd_note_off(&S, SEQ, 2, last);
            last = n;
        }
        if (scene == 0 || scene == 1 || scene == 5) {
            if (st % 4 == 0) hit(0, 1.0f);
            if (scene != 1 && st % 8 == 4) hit(2, 1.0f);
            if (scene != 1 && st == 0) hit(12, 0.9f);
            hit(st % 4 == 2 ? 5 : 4, 0.7f);
        }
        if (scene == 7) for (int k = 0; k < 4; k++) { snd_note_on(&S, SEQ, 0, 60 + (st + 4 * k) % 16, 0.8f); snd_note_off(&S, SEQ, 0, 60 + (st + 4 * k) % 16); }
    }
    uint32_t t = sim_clock(), u; bench_t[3] = 0;
    snd_split(&S);
    snd_render_voices(&S, &A, 0, 2); u = sim_clock(); bench_t[0] = u - t; t = u;
    snd_render_voices(&S, &B, 1, 2); u = sim_clock(); bench_t[1] = u - t; t = u;
    bench_ns = 0; st_at = t; snd_mix(&S, &A, &B, out); u = sim_clock(); bench_t[2] = u - t; step(u - st_at);
    bench_t[4] = (uint32_t)snd_voices(&S);
    uint32_t h = bench_hash;
    for (int i = 0; i < GB_BLOCK * 2; i++) { h = (h ^ (uint32_t)out[i]) * 16777619u; h ^= h >> 15; }
    bench_hash = h;
}
#ifdef HOSTBENCH
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) { int n = argc > 2 ? atoi(argv[2]) : 1312; bench_start(argc > 1 ? atoi(argv[1]) : 0); for (int b = 0; b < n; b++) bench_block(b); printf("%08x\n", bench_hash); return 0; }
#endif
