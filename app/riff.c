/* SPDX-License-Identifier: GPL-3.0-only
 * RIFF: ACID's arpeggiator (riff.h). Written for this project. */
#include "riff.h"
#include "harmony.h"
const char *const RIFF_NOTES[RN_N] = { "OCT", "5TH", "MIN", "MAJ", "MIN7", "DOM7", "PENTA", "BLUES", "ACID", "SCALE", "OMNI" };
const char *const RIFF_LOOP[RL_N] = { "OFF", "2", "3", "4", "5", "6", "7", "8", "10", "12", "14", "16", "24", "32" };
static const uint8_t LOOP[RL_N] = { 0, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 24, 32 };
const uint8_t RIFF_TOP[RF_N] = { HY_N - 1, RN_N - 1, 100, 100, 100, 100, RL_N - 1, HV_N - 1, RIFF_SEEDS - 1 };
/* NOTES: the semitones over the key, a bit each */
static const uint16_t SET[RN_SCALE] = { 0x001, 0x081, 0x089, 0x091, 0x489, 0x491, 0x4A9, 0x4E9, 0x48B };
static uint32_t hash(uint32_t x) { x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; return x ^ x >> 16; }
void riff_default(arp_cfg *c, uint8_t *rf)
{
    static const uint8_t D[RF_N] = { 0, RN_MIN7, 30, 25, 0, 0, 11, 0, 0 };
    *c = (arp_cfg){ .mode = AM_OFF, .rate = 5, .oct = 5, .gate = 55, .prob = 100 };
    for (int i = 0; i < RF_N; i++) rf[i] = D[i];
}
int riff_mode(int m, int d)
{
    for (int s = d < 0 ? -1 : 1; d; d -= s) {
        int x = m + s; if (x == AM_CHORD) x += s;
        if (x < 0 || x >= HM_N) break;
        m = x;
    }
    return m;
}
/* the run's notes over one octave (span semitones), from low to high (ORD: as pressed): how many */
static int notes(const arp_cfg *c, const uint8_t *rf, const uint8_t *held, int n, int scale, int root, uint32_t chord, int bass, int *T, int *span)
{
    int m = 0, k = held[0], set = rf[RF_NOTES]; *span = 12;
    if (n > 1) {
        for (int i = 0; i < n && m < HARP_KEYS; i++) T[m++] = held[i];
        if (c->mode != AM_ORD) for (int i = 1; i < m; i++) { int x = T[i], j = i; while (j > 0 && T[j - 1] > x) { T[j] = T[j - 1]; j--; } T[j] = x; }
        int lo = T[0], hi = T[0]; for (int i = 1; i < m; i++) { if (T[i] < lo) lo = T[i]; if (T[i] > hi) hi = T[i]; }
        *span = 12 * ((hi - lo) / 12 + 1); return m;
    }
    uint32_t in = 0;
    if (set == RN_OMNI && chord) {                            /* HALO's chord: from its bass nearest the key */
        int d = (bass - k % 12 + 12) % 12; k += d > 6 ? d - 12 : d;
        if (k < 0) k += 12; else if (k > 127) k -= 12;
        for (int i = 0; i < 12; i++) in |= ((chord >> ((k + i) % 12)) & 1u) << i;
    } else if (set == RN_SCALE) in = harm_over(scale, root, k);
    else in = SET[set < RN_SCALE ? set : RN_MIN];
    in |= 1u;
    for (int i = 0; i < 12; i++) if ((in >> i) & 1u) T[m++] = k + i;
    return m;
}
/* the notes that sound alike once moved (over), an octave apart too: the first of them alone */
static int alone(int *T, int m, int span, const int8_t *over)
{
    int n = 0;
    for (int i = 0; i < m; i++) {
        int j = 0; while (j < n && (T[i] + over[T[i] % 12] - T[j] - over[T[j] % 12]) % span) j++;
        if (j == n) T[n++] = T[i];
    }
    return n;
}
/* one place alone; its stress, the chance of its accent and slide */
static void place(const arp_cfg *c, const uint8_t *rf, const uint8_t *held, int n, int scale, int root, uint32_t chord, int bass, uint32_t pos, uint32_t step, int *walk, const int8_t *over, riff_hit *h, int *stress, uint32_t *chance)
{
    int T[12], span, L = LOOP[rf[RF_LOOP] < RL_N ? rf[RF_LOOP] : 0]; static const riff_hit NONE;
    *h = NONE;
    if (n < 1 || c->mode == AM_OFF) return;
    if (L) { pos %= (uint32_t)L; if (!pos) { step = 0; *walk = 0; h->first = 1; } }
    int m = notes(c, rf, held, n, scale, root, chord, bass, T, &span), s; static const int8_t FROM[1] = { 0 };
    if (over) m = alone(T, m, span, over);
    uint8_t om[OMNI_BYTES] = { 0 }; harp_hit x; uint32_t seed = hash(0x51ED27u + rf[RF_SEED] * 0x9E3779B9u);
    om[OMV_HMODE] = c->mode; om[OMV_HRATE] = c->rate; om[OMV_HSIZE] = (uint8_t)(n > 1 && c->oct < m ? m : c->oct); om[OMV_HRHY] = rf[RF_RHYTHM]; om[OMV_HMOVE] = rf[RF_MOVE];
    om[OMV_HVARY] = rf[RF_VARY];
    harp_pick_in(m, om, FROM, 1, pos, step, seed, walk, &x);
    h->go = x.go;
    if (!x.n) return;
    uint32_t r = hash(seed ^ (pos + 1u) * 0xD6E8FEB9u), q = hash(r + 1u);
    if (r % 100u >= c->prob) return;
    s = x.s[0]; int o = s >= 0 ? s / m : -((m - 1 - s) / m), y = T[s - o * m] + span * o;
    if ((r >> 8) % 100u < rf[RF_OCT]) y += (r >> 16) & 3u ? 12 : -12;
    while (y < 12) y += 12;                                   /* (a bass's range, whatever the run) */
    while (y > 108) y -= 12;
    h->on = 1; h->note = (uint8_t)y; h->twice = x.twice; *stress = x.acc; *chance = q;
}
void riff_pick(const arp_cfg *c, const uint8_t *rf, const uint8_t *held, int n, int scale, int root, uint32_t chord, int bass, uint32_t pos, uint32_t step, int *walk, const int8_t *over, riff_hit *h)
{
    riff_hit x = { 0 }; int st = 0, no, gap = 0, l, s, wk; uint32_t q = 0, nq, L = LOOP[rf[RF_LOOP] < RL_N ? rf[RF_LOOP] : 0];
    place(c, rf, held, n, scale, root, chord, bass, pos, step, walk, over, h, &st, &q);
    if (!h->on) return;
    wk = *walk; step = (h->first ? 0 : step) + h->go;
    while (gap < HARP_AHEAD && !x.on) { gap++; place(c, rf, held, n, scale, root, chord, bass, pos + (uint32_t)gap, step, &wk, over, &x, &no, &nq); step = (x.first ? 0 : step) + x.go; }
    harp_feel(c->rate == 4 || c->rate == 6 || c->rate == 8, L ? pos % L : pos, st, x.on ? gap : 0, x.note - h->note, q, &l, &s);
    h->acc = (uint8_t)harp_takes(l, rf[RF_ACCENT]); h->slide = !h->twice && harp_takes(s, rf[RF_SLIDE]);
}
