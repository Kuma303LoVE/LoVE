/* SPDX-License-Identifier: GPL-3.0-only
 * The same sound to the bit? A hash of the samples for each run: every preset, HALO's DX7 voices, PULSE's kits, DUST, then random sounds,
 * effects and punch-ins, on one core or two. Two builds with the same lines give the same samples (sound_same.sh: a commit against the
 * working tree). What is faster to compute must not change one. sound_same PART [FROM]: 0..5, in the order below, 3..5 with other random runs
 * (FROM: the first's number; under the sanitizers a hunt for faults: make same_hunt) */
#include "../engine/engine.h"
#include "../engine/fm6.h"
#include "../engine/sample.h"
#include "../engine/lxr/love_lxr.h"
#include "../app/love_pads.h"
#include "../app/presets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRACKS 4                                                       /* (the FM-1's, whatever GB_NTRACK) */
int llxr_row_max(int row);
static int16_t fx[GB_FX_MEM], punch[GB_PUNCH_MEM];
static gb_sound S; static gb_bus A, B; static int8_t vis[2 * GB_VIS_RING];
static uint64_t H; static uint32_t R; static int cores;
static uint32_t rnd(void) { R = R * 1664525u + 1013904223u; return R >> 8; }
static int below(int n) { return (int)(rnd() % (uint32_t)n); }
static float unit(void) { return (float)below(128) * (1.0f / 127.0f); }
static void mix(uint32_t x) { H = (H ^ x) * 1099511628211ull; H ^= H >> 29; }

/* the second core of the mix: absent (0), its part done at once (1), as late as can be (2): the order must not be heard */
static int late; static void (*job)(void *); static void *job_a;
static int par_run(void (*fn)(void *), void *a) { if (!late) return 0; if (late == 1) fn(a); else { job = fn; job_a = a; } return 1; }
static int par_wait(void) { if (job) { void (*fn)(void *) = job; job = 0; fn(job_a); } return 0; }

static void fresh(uint32_t seed)
{
    snd_init(&S, fx, punch); H = 14695981039346656037ull; R = seed;
    gb_par_run = par_run; gb_par_wait = par_wait; late = (int)(seed % 3u);
}
static void run(int blocks)
{
    int32_t o[GB_BLOCK * 2];
    while (blocks--) {
        if (cores == 2) { snd_split(&S); snd_render_voices(&S, &A, 0, 2); snd_render_voices(&S, &B, 1, 2); snd_mix(&S, &A, &B, o); }
        else snd_render(&S, o);
        for (int i = 0; i < GB_BLOCK * 2; i++) mix((uint32_t)o[i]);
        if (S.usb_full) for (int i = 0; i < GB_BLOCK; i += 7) { union { float f; uint32_t u; } l = { S.usb_l[i] }, r = { S.usb_r[i] }; mix(l.u); mix(r.u); }
    }
}
static void say(const char *what, int n) { printf("%s %d: %016llx\n", what, n, (unsigned long long)H); fflush(stdout); }
static void on(int key, int t, int n, float v) { snd_note_on(&S, GB_OWNER(OWN_KEY, key), t, n, v); }
static void off(int key) { for (int t = 0; t < TRACKS; t++) for (int n = 0; n < 128; n++) snd_note_off(&S, GB_OWNER(OWN_KEY, key), t, n); }
static void turn(int t, int k) { gb_patch *p = &S.trk[t].patch; const gb_pd *d = gb_pd_of(p->engine, k); gb_patch_set(p, k, d->min + below(d->max - d->min + 1)); }
static void any_patch(int t, int eng)
{
    gb_patch_default(&S.trk[t].patch, eng);
    for (int k = 0; k < SP_N; k++) if (!below(3)) turn(t, k);
    if (eng == ENG_DRUM) gb_patch_set(&S.trk[t].patch, SP_VOICE, 0);
}
static int any_note(int t) { return S.trk[t].patch.engine == ENG_DRUM ? below(16) : 30 + below(50); }
/* a hand on the mixer and the effects, on anything they have */
static void any_setting(void)
{
    gb_track *k = &S.trk[below(TRACKS)];
    switch (below(44)) {
    case 0: sm_set(&k->send_dly, unit()); break;
    case 1: sm_set(&k->send_rev, unit()); break;
    case 2: sm_set(&k->send_cho, unit()); break;
    case 3: for (int t = 0; t < TRACKS; t++) sm_set(&S.trk[t].send_dly, 0.0f); break;
    case 4: for (int t = 0; t < TRACKS; t++) sm_set(&S.trk[t].send_rev, 0.0f); break;
    case 5: for (int t = 0; t < TRACKS; t++) sm_set(&S.trk[t].send_cho, 0.0f); break;
    case 6: sm_set(&k->filt, 2.0f * unit() - 1.0f); break;
    case 7: sm_set(&k->lcut, unit()); break;
    case 8: sm_set(&k->pan, unit()); break;
    case 9: k->mute ^= 1; break;
    case 10: k->wheel = unit(); break;
    case 11: k->bend = (float)below(5) - 2.0f; break;
    case 12: k->dst_type = (uint8_t)below(GB_DST_N); k->dst_tone = (uint8_t)below(128); gb_patch_set(&k->patch, SP_DIST, below(128)); break;
    case 13: sm_set(&S.dly_time, 100.0f + (float)below(32000)); break;
    case 14: sm_jump(&S.dly_time, 100.0f + (float)below(32000)); break;
    case 15: S.dly_fb = 0.95f * unit(); break;
    case 16: S.dly_damp = 0.95f * unit(); break;
    case 17: S.dly_mix = 1.5f * unit(); break;
    case 18: S.dly_pp ^= 1; break;
    case 19: S.rev_fb = 0.97f * unit(); break;
    case 20: S.rev_damp = 0.95f * unit(); break;
    case 21: S.freeze ^= 1; break;
    case 22: S.cho_type = (uint8_t)below(GB_CHO_N); break;
    case 23: S.cho_depth = unit(); break;
    case 24: S.cho_rate = 0.05f + 9.0f * unit(); break;
    case 25: S.cho_tone = unit(); break;
    case 26: sm_set(&S.throw_dly, (float)below(2)); break;
    case 27: sm_set(&S.throw_rev, (float)below(2)); break;
    case 28: S.glue = unit(); break;
    case 29: S.tilt = 2.0f * unit() - 1.0f; break;
    case 30: S.odrive = unit(); break;
    case 31: S.duck = unit(); break;
    case 32: S.dust = below(3) ? 0.0f : unit(); break;
    case 33: S.lowcut = (uint8_t)below(3); break;
    case 34: sm_set(&S.mfilt, below(2) ? 0.0f : 2.0f * unit() - 1.0f); break;
    case 35: S.playing ^= 1; break;
    case 36: sm_set(&S.master, unit()); break;
    case 37: case 38: case 39: snd_punch_hit(&S, below(PK_N), unit()); break;
    case 40: case 41: case 42: snd_punch(&S, -1); break;
    default: if (!below(8)) { snd_all_off(&S); run(700); } break;       /* (the tails to their end) */
    }
}

int main(int argc, char **argv)
{
    int part = argc > 1 ? atoi(argv[1]) : 0, from = argc > 2 ? atoi(argv[2]) : 0;
    cores = 2;
    if (part == 0) for (cores = 1; cores <= 2; cores++) for (int e = 0; e < ENG_N; e++) {   /* every preset, three notes */
        fresh(1);
        for (int i = 0; i < gb_npresets; i++) if (gb_presets[i].engine == e) {
            preset_apply(&S, 1, i);
            for (int k = 0; k < 3; k++) { on(0, 1, 36 + 9 * k + i % 12, 0.4f + 0.3f * (float)k); run(24); off(0); run(12); }
            snd_all_off(&S); run(6);
        }
        say(cores == 1 ? "presets, one core, engine" : "presets, engine", e);
    }
    if (part == 1) {                                                   /* HALO's voices, four notes */
        fresh(2);
        for (int v = 0; v < LOVE_PADS_N; v++) {
            gb_patch *p = &S.trk[1].patch; const int bank = FM6_NFACTORY + FM6_NBANK;
            gb_patch_default(p, ENG_FM6); gb_patch_set(p, SP_E7, bank); gb_patch_set(p, SP_TRIM, love_pads_trim[v]); fm6_user_set(1, bank, love_pads[v]);
            for (int k = 0; k < 4; k++) on(k, 1, 41 + 7 * k + v % 12, 0.8f);
            run(40); for (int k = 0; k < 4; k++) off(k);
            run(30);
            if (v % 32 == 31) say("HALO, voices to", v);
        }
    }
    if (part == 2) {                                                   /* PULSE: the kits, then each cell's knobs anywhere */
        for (int kit = -1; kit < DRUM_NFKIT; kit++) {
            fresh(3); gb_patch *p = &S.trk[3].patch; gb_patch_default(p, ENG_DRUM);
            if (kit >= 0) drum_kit_factory(p->dv, kit);
            for (int l = 0; l < 16; l++) { on(l, 3, l, 0.9f); run(70); off(l); run(20); }
            for (int i = 0; i < 64; i++) { int l = below(16); on(l, 3, l, 0.3f + 0.7f * unit()); run(6); }
            say("PULSE, kit", kit);
        }
        fresh(4); gb_patch *p = &S.trk[3].patch; gb_patch_default(p, ENG_DRUM);
        for (int i = 0; i < 900; i++) {
            int l = below(16); drum_dv_default(p->dv[l], l); if (below(2)) drum_dv_model(p->dv[l], l, below(7));
            for (int k = 1; k < GB_DV_N; k++) if (!below(3)) p->dv[l][k] = (uint8_t)below(gb_clampi(llxr_row_max(k - 1), 0, 127) + 1);
            on(l, 3, l, 0.9f); run(25 + below(40));
            if (i % 300 == 299) say("PULSE, any sound to", i);
        }
    }
    if (part == 3 || part == 4) for (int seed = from; seed < from + 8; seed++) {  /* four tracks at once, any sound, any effect (4: DUST on SLICE, longer notes) */
        if (!smp_bank_load("assets/samples.bin")) { printf("no assets/samples.bin\n"); return 1; }
        fresh(100000u * (uint32_t)part + (uint32_t)seed); S.beat = 24000.0f - 900.0f * (float)(seed % 16);
        any_patch(0, part == 3 ? ENG_SAMPLE : ENG_SLICE); gb_patch_set(&S.trk[0].patch, SP_E0, below(8)); any_patch(1, ENG_FM6); any_patch(2, ENG_ACID); any_patch(3, ENG_DRUM);
        for (int i = 0; i < 900; i++) {
            int t = below(TRACKS);
            on(i % 40, t, any_note(t), 0.2f + unit()); if (below(4)) off(part == 3 ? below(40) : (i + 9) % 40);
            if (!below(3)) turn(t, SP_E0 + 8 + below(SP_N - SP_E0 - 8));
            any_setting(); run(1 + below(9));
        }
        run(200); say(part == 3 ? "all at once" : "all at once, SLICE", seed);
    }
    if (part == 5) for (int seed = from; seed < from + 12; seed++) {              /* plain sounds, the effects and the punch-ins above all, the other outputs */
        fresh(500000u + (uint32_t)seed); S.beat = 24000.0f - 900.0f * (float)(seed % 16);
        memset(vis, 0, sizeof vis); S.vis_ring = seed & 1 ? vis : 0; S.vis_w = 0; S.usb_full = (uint8_t)(seed & 1);
        gb_patch_default(&S.trk[0].patch, ENG_FM6); gb_patch_default(&S.trk[1].patch, ENG_FM6); gb_patch_default(&S.trk[2].patch, ENG_ACID); gb_patch_default(&S.trk[3].patch, ENG_DRUM);
        for (int t = 0; t < TRACKS; t++) { sm_jump(&S.trk[t].send_dly, unit()); sm_jump(&S.trk[t].send_rev, unit()); sm_jump(&S.trk[t].send_cho, unit()); }
        for (int i = 0; i < 1500; i++) {
            int t = below(TRACKS);
            if (below(3)) on(i % 12, t, any_note(t), 0.3f + 0.9f * unit());
            if (below(2)) off((i + 5) % 12);
            any_setting(); run(1 + below(9));
        }
        for (int i = 0; i < 2 * GB_VIS_RING; i++) mix((uint32_t)vis[i]);
        run(900); say("the effects", seed);
    }
    return 0;
}
