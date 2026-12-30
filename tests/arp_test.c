/* SPDX-License-Identifier: GPL-3.0-only
 * The arpeggiator's modes: C, E and G held. */
#include "../app/arp.h"
#include "../app/harp.h"
#include "../app/strum.h"
#include "../app/riff.h"
#include "../app/harmony.h"
#include <stdio.h>
#include <string.h>
static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void run(int mode, int oct, int ord, const uint8_t *held, int n, int steps, char *got)
{
    arp_cfg c = { (uint8_t)mode, 3, (uint8_t)oct, 50, 0, 100, 0, (uint8_t)ord };
    uint32_t r = 1; int w = 0; got[0] = 0;
    static const char *const NM[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int k = 0; k < steps; k++) {
        uint8_t o[4]; int m = arp_pick(&c, held, n, (uint32_t)k, &r, &w, o);
        for (int i = 0; i < m; i++) { strcat(got, NM[o[i] % 12]); if (o[i] >= 72) strcat(got, "'"); if (i + 1 < m) strcat(got, "+"); }
        strcat(got, " ");
    }
}
int main(void)
{
    printf("arp: the modes, C E G held\n");
    const uint8_t ceg[3] = { 60, 64, 67 }, gce[3] = { 67, 60, 64 };
    static const struct { int mode; const char *want; } T[] = {
        { AM_UP, "C E G C " }, { AM_DN, "G E C G " }, { AM_UPDN, "C E G E C " }, { AM_DNUP, "G E C E G " },
        { AM_UP8, "C E G C' C " }, { AM_CONV, "C G E C " }, { AM_DIVG, "E G C E " }, { AM_PINKY, "C G E G C " },
        { AM_THUMB, "C E C G C " }, { AM_REPEAT, "G G G " } };
    char got[256];
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
        int steps = 0; for (const char *p = T[i].want; *p; p++) steps += *p == ' ';
        run(T[i].mode, 1, 0, ceg, 3, steps, got);
        CHECK(!strcmp(got, T[i].want), "%s: '%s' (want '%s')", ARP_MODE[T[i].mode], got, T[i].want);
    }
    run(AM_ORD, 1, 0, gce, 3, 4, got);  CHECK(!strcmp(got, "G C E G "), "ORD: '%s'", got);
    run(AM_UP, 1, 1, gce, 3, 3, got);   CHECK(!strcmp(got, "G C E "), "UP, ORD PLAY: '%s'", got);
    run(AM_UP, 2, 0, ceg, 3, 7, got);   CHECK(!strcmp(got, "C E G C' E' G' C "), "UP, 2 octaves: '%s'", got);
    run(AM_CHORD, 2, 0, ceg, 3, 3, got); CHECK(!strcmp(got, "C+E+G C'+E'+G' C+E+G "), "CHORD: '%s'", got);
    /* WALK: one step at a time, never out of the notes held */
    arp_cfg c = { AM_WALK, 3, 2, 50, 0, 100, 0, 0 }; uint32_t r = 7; int w = 0, prev = -1, ok = 1;
    for (int k = 0; k < 200; k++) { uint8_t o[4]; arp_pick(&c, ceg, 3, (uint32_t)k, &r, &w, o); if (w < 0 || w > 5 || (prev >= 0 && (w - prev > 1 || prev - w > 1))) ok = 0; prev = w; }
    CHECK(ok, "WALK left its path");
    uint8_t one = 60, o[4]; uint32_t rr = 1; int ww = 0;
    for (int m = 1; m < AM_N; m++) { if (m == AM_UP8) continue;   /* (its C' is meant) */
        arp_cfg cc = { (uint8_t)m, 3, 1, 50, 0, 100, 0, 0 }; for (int k = 0; k < 8; k++) if (arp_pick(&cc, &one, 1, (uint32_t)k, &rr, &ww, o) < 1 || o[0] != 60) { CHECK(0, "%s with one note held", ARP_MODE[m]); break; } }
    /* HARP, on the strings: each mode from the string 0, SIZE 5 */
    {
        uint8_t om[OMNI_BYTES]; int8_t k0[1] = { 0 }, two[2] = { 4, 0 }; int wk = 0; harp_hit h;
        static const struct { int m; const char *want; } W[] = { { AM_UP, "012340" }, { AM_DN, "432104" }, { AM_UPDN, "0123432101" }, { AM_DNUP, "4321012343" }, { AM_CONV, "041320" }, { AM_DIVG, "231402" },
            { AM_REPEAT, "0000" }, { AM_UP8, "0123460" }, { AM_PINKY, "041424340" }, { AM_THUMB, "010203040" }, { HM_CD, "0413231404" }, { HM_THIRDS, "0213240" }, { HM_STAIRS, "0121232340" }, { HM_BROKEN, "02124232" } };
        omni_default(om); om[OMV_HSIZE] = 5;
        harp_pick(om, k0, 1, 0, 0, 1, &wk, &h); CHECK(!h.n, "OFF plays");
        for (unsigned i = 0; i < sizeof W / sizeof W[0]; i++) {
            om[OMV_HMODE] = (uint8_t)W[i].m; int j = 0; char g[24];
            for (; W[i].want[j]; j++) { harp_pick(om, k0, 1, (uint32_t)j, (uint32_t)j, 1, &wk, &h); g[j] = (char)('0' + h.s[0]); } g[j] = 0;
            CHECK(!strcmp(g, W[i].want), "HARP %s: %s (want %s)", harp_mode(W[i].m), g, W[i].want);
        }
        /* two keys: those strings, then an octave up; ORD as pressed */
        for (int m = 1; m < HM_N; m++) for (int z = 3; z <= HARP_KEYS && m != AM_REPEAT && m != AM_CHORD; z++) {   /* no string twice running, whatever the size */
            int was = -99, bad = 0, w = 0; uint8_t o[OMNI_BYTES]; memcpy(o, om, sizeof o); o[OMV_HMODE] = (uint8_t)m; o[OMV_HSIZE] = (uint8_t)z; o[OMV_HRHY] = o[OMV_HVARY] = o[OMV_HMOVE] = 0;
            for (uint32_t p = 0; p < 96; p++) { harp_pick(o, k0, 1, p, p, 5, &w, &h); bad += h.s[0] == was; was = h.s[0]; } CHECK(!bad, "%s of %d: %d twice running", harp_mode(m), z, bad);
        }
        om[OMV_HMODE] = AM_UP; { static const int U[5] = { 0, 3, 4, 6, 7 }; for (int i = 0; i < 5; i++) { harp_pick(om, two, 2, 0, (uint32_t)i, 1, &wk, &h); CHECK(h.s[0] == U[i], "two keys, %d: %d", i, h.s[0]); } }
        om[OMV_HMODE] = AM_ORD; { static const int U[5] = { 4, 0, 7, 3, 10 }; for (int i = 0; i < 5; i++) { harp_pick(om, two, 2, 0, (uint32_t)i, 1, &wk, &h); CHECK(h.s[0] == U[i], "ORD, %d: %d", i, h.s[0]); } }
        /* RND, WALK, SHUFFL never strike a string twice running; SHUFFL plays them all; the same seed, the same run */
        for (int q = 0; q < 3; q++) {
            static const int M[3] = { AM_RND, AM_WALK, HM_SHUF }; int was = -9, bad = 0, all = 0; om[OMV_HMODE] = (uint8_t)M[q];
            for (int i = 0; i < 400; i++) { harp_pick(om, k0, 1, (uint32_t)i, (uint32_t)i, 77, &wk, &h); bad += h.s[0] == was || h.s[0] < 0 || h.s[0] > 4; was = h.s[0]; all |= 1 << was; if (q == 2 && i % 5 == 4) { bad += all != 31; all = 0; } }
            CHECK(!bad, "%s: %d bad", harp_mode(M[q]), bad);
        }
        /* everything it can be set to: never past its strings, never more than four at once, each mode and rhythm sounds */
        for (int m = 1; m < HM_N; m++) for (int y = 0; y < HY_N; y++) for (int sz = 2; sz <= HARP_KEYS; sz += 5) for (int d = 0; d < HD_N * HV_N; d++) for (int rt = 5; rt < 7; rt++) {
            om[OMV_HMODE] = (uint8_t)m; om[OMV_HRHY] = (uint8_t)y; om[OMV_HSIZE] = (uint8_t)sz; om[OMV_HDBL] = (uint8_t)(d % HD_N); om[OMV_HMOVE] = (uint8_t)(d / HD_N); om[OMV_HRATE] = (uint8_t)rt; om[OMV_HVARY] = (uint8_t)(d * 4);
            uint32_t st = 0; int n = 0, bad = 0; for (uint32_t p = 0; p < 48; p++) { harp_pick(om, two, 1 + (d & 1), p, st, 5, &wk, &h); st += h.go; n += h.n; if (h.n > 4) bad++; for (int i = 0; i < h.n; i++) if (h.s[i] < -8 || h.s[i] > 50) bad++; }
            if (bad || !n) { CHECK(0, "%s %s SIZE %d: %d notes, %d bad", harp_mode(m), HARP_RHYTHM[y], sz, n, bad); }
        }
        CHECK(omni_string_note(0, OC_MAJ, 0) == 43 && omni_string_note(0, OC_MAJ, 3) == 55 && omni_string_note(0, OC_MAJ, -3) == 31, "the strings by number");
    }
    /* STRUM: each mode's order, six strings; what CURVE, VELO and HUMAN may do; the strings; the rhythms */
    {
        static const char *const W[SM_N] = { 0, "012345", "543210", "012345", 0, "051423", "0", 0 };
        uint8_t om[OMNI_BYTES]; float w[ST_MAX], v[ST_MAX]; omni_default(om);
        for (int m = 1; m < SM_N; m++) for (int cu = 0; cu <= 200; cu += 50) for (int n = 1; n <= ST_MAX; n++) {
            om[OMV_SMODE] = (uint8_t)m; om[OMV_SCURVE] = (uint8_t)cu; strum_pick(om, n, 0, 3, w, v);
            int bad = 0, first = 0, last = 0; for (int i = 0; i < n; i++) { bad += w[i] < 0 || w[i] > 1.0001f || v[i] != 1.0f; first += w[i] < 0.0001f; last += w[i] > 0.9999f; for (int j = 0; j < i; j++) bad += w[i] == w[j] && m != SM_BASS; }
            CHECK(!bad && first == 1 && (n == 1 || last == (m == SM_BASS ? n - 1 : 1)), "STRUM %s, %d strings, CURVE %d: %d bad, %d first, %d last", STRUM_MODE[m], n, cu - 100, bad, first, last);
            if (n == 6 && W[m]) for (int k = 0; W[m][k]; k++) { int r = 0; for (int i = 0; i < 6; i++) r += w[i] < w[W[m][k] - '0']; CHECK(r == k, "STRUM %s: string %c is number %d", STRUM_MODE[m], W[m][k], r); }
        }
        om[OMV_SMODE] = SM_ALT; om[OMV_SCURVE] = 100; strum_pick(om, 4, 1, 3, w, v); CHECK(w[3] == 0 && w[0] == 1, "ALT, the second: down");
        om[OMV_SMODE] = SM_UP; om[OMV_SCURVE] = 200; strum_pick(om, 4, 0, 3, w, v); CHECK(w[1] - w[0] > 2 * (w[3] - w[2]), "CURVE 100: not faster and faster");
        om[OMV_SCURVE] = 0; strum_pick(om, 4, 0, 3, w, v); CHECK(w[3] - w[2] > 2 * (w[1] - w[0]), "CURVE -100: not slower and slower");
        om[OMV_SVEL] = 200; strum_pick(om, 4, 0, 3, w, v); CHECK(v[3] == 1 && v[0] < 0.3f, "VELO 100"); om[OMV_SVEL] = 0; strum_pick(om, 4, 0, 3, w, v); CHECK(v[0] == 1 && v[3] < 0.3f, "VELO -100");
        om[OMV_SHUM] = 100; { int bad = 0, same = 0; float w0 = -1; for (uint32_t s = 0; s < 500; s++) { strum_pick(om, 8, s, s, w, v); for (int i = 0; i < 8; i++) bad += w[i] < 0 || w[i] > 1.2f || v[i] <= 0 || v[i] > 1; same += w[3] == w0; w0 = w[3]; } CHECK(!bad && same < 5, "HUMAN: %d bad, %d the same", bad, same); }
        for (int y = 1; y < ST_YN; y++) for (int rt = 0; rt < ST_RN; rt++) { int n = 0, hi = 0; om[OMV_SRHY] = (uint8_t)y; om[OMV_SRATE] = (uint8_t)rt; for (uint32_t p = 0; p < 48; p++) { int x = strum_place(om, p); n += x > 0; hi += x == 2; } CHECK(n && hi && hi <= n, "RHYTHM %s: %d struck, %d stressed", STRUM_RHYTHM[y], n, hi); }
        for (int rt = 0; rt < 12; rt++) for (int ty = 0; ty < OC_N; ty++) { uint8_t c[4]; int was = -1, bad = 0; omni_chord(rt, ty, c); for (int i = 0; i < ST_MAX; i++) { int x = strum_string(c, i); bad += x <= was || x > 100; was = x; } CHECK(!bad, "the strings of %d %s do not rise", rt, omni_type_name[ty]); }
        { char b[8]; CHECK(!strcmp(strum_time(0, b), "8ms") && !strcmp(strum_time(14, b), "450ms") && !strcmp(strum_time(ST_TN - 1, b), "1BAR") && strum_ms(ST_TN - 1, 120.0f) == 2000.0f, "TIME: %s", b); }
    }
    /* RIFF: every mode, NOTES, LOOP, rhythm: in range, on its notes, the same again; SLIDE, ACCENT, PROB at their ends; LOOP comes back */
    {
        arp_cfg c; uint8_t rf[RF_N]; riff_hit h, g; const uint8_t K[3] = { 40, 47, 43 };
        riff_default(&c, rf); CHECK(c.mode == AM_OFF, "RIFF: on at first");
        for (int m = 1; m < HM_N; m++) for (int nt = 0; nt < RN_N; nt++) for (int l = 0; l < RL_N; l++) {
            if (m == AM_CHORD) continue;
            c.mode = (uint8_t)m; c.oct = (uint8_t)(1 + (nt + l) % HARP_KEYS); c.prob = 100; rf[RF_NOTES] = (uint8_t)nt; rf[RF_LOOP] = (uint8_t)l; rf[RF_RHYTHM] = (uint8_t)((m + l) % HY_N); rf[RF_MOVE] = (uint8_t)(l % HV_N); rf[RF_VARY] = (uint8_t)(l * 7); rf[RF_SLIDE] = 100; rf[RF_ACCENT] = (uint8_t)(l & 1 ? 100 : 0); rf[RF_OCT] = (uint8_t)(l * 7);
            int wk = 0, w2 = 0, n = 0, bad = 0, off = 0, acc = 0, dif = 0; uint32_t st = 0; int nk = l % 3 == 2 ? 3 : 1;
            for (uint32_t p = 0; p < 96; p++) { riff_pick(&c, rf, K, nk, 1, 0, 0x091, 0, p, st, &wk, 0, &h); riff_pick(&c, rf, K, nk, 1, 0, 0x091, 0, p, st, &w2, 0, &g); dif += h.note != g.note || h.on != g.on; if (h.first) st = 0; st += h.go; n += h.on; if (!h.on) continue; acc += h.acc; bad += h.note < 12 || h.note > 108; if (nk == 3) { int pc = h.note % 12; off += pc != 4 && pc != 11 && pc != 7; } }
            /* (two places of a rhythm may be two rests) */
            CHECK((n || l == 1) && !bad && !off && !dif && acc == (l & 1 ? n : 0), "RIFF %s %s LOOP %s: %d notes, %d bad, %d off, %d accents, %d not the same", harp_mode(m), RIFF_NOTES[nt], RIFF_LOOP[l], n, bad, off, acc, dif);
        }
        riff_default(&c, rf); c.mode = AM_RND; c.prob = 70; rf[RF_LOOP] = 7; int wk = 0, a[64]; uint32_t st = 0; for (uint32_t p = 0; p < 64; p++) { riff_pick(&c, rf, K, 1, 1, 0, 0, 0, p, st, &wk, 0, &h); if (h.first) st = 0; st += h.go; a[p] = h.on ? h.note : 0; }
        int same = 1; for (int i = 8; i < 64; i++) same &= a[i] == a[i - 8];
        CHECK(same, "LOOP 8 does not come back");
        /* accents and slides where a player puts them: about as many as asked for, the beats and the pushes first, a slide up to a beat, always to another note */
        for (int amt = 20; amt <= 60; amt += 20) {
            int na = 0, ns = 0, strong = 0, into = 0, bad = 0, tot = 0;
            for (int sd = 0; sd < 40; sd++) for (int nt = 0; nt < RN_SCALE; nt++) {
                riff_default(&c, rf); c.mode = AM_RND; rf[RF_NOTES] = (uint8_t)nt; rf[RF_SEED] = (uint8_t)sd; rf[RF_LOOP] = 0; rf[RF_ACCENT] = rf[RF_SLIDE] = (uint8_t)amt; int k = 0, tie = -1; uint32_t t = 0;
                for (uint32_t p = 0; p < 32; p++) { riff_pick(&c, rf, K, 1, 1, 0, 0, 0, p, t, &k, 0, &h); t += h.go; if (!h.on) continue; bad += tie == h.note; tie = h.slide ? h.note : -1; tot++; na += h.acc; ns += h.slide; strong += h.acc && (0x4C49u >> (p & 15) & 1u); into += h.slide && (p & 3) == 3; }
            }
            CHECK(!bad && na * 100 > tot * (amt - 14) && na * 100 < tot * (amt + 18) && ns * 100 > tot * (amt - 14) && ns * 100 < tot * (amt + 18), "ACCENT, SLIDE %d: %d and %d of %d notes, %d slides to the same note", amt, na, ns, tot, bad);
            CHECK(strong * 10 > na * (amt < 50 ? 6 : 5) && into * 10 > ns * (amt < 50 ? 5 : 3), "ACCENT, SLIDE %d: %d of %d accents, %d of %d slides in their places", amt, strong, na, into, ns);
        }
        c.prob = 0; riff_pick(&c, rf, K, 1, 1, 0, 0, 0, 1, 1, &wk, 0, &h); CHECK(!h.on, "PROB 0 plays");
        for (int d = -1; d < 2; d += 2) { int m = d < 0 ? HM_N - 1 : 0; for (int i = 0; i < 40; i++) { m = riff_mode(m, d); CHECK(m != AM_CHORD && m >= 0 && m < HM_N, "RIFF's MODE turned: %d", m); } }
    }
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
