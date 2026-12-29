/* SPDX-License-Identifier: GPL-3.0-only
 * STRUM: OMNI's chords strummed (strum.h). Written for this project. */
#include "strum.h"
#include "harmony.h"
const char *const STRUM_MODE[SM_N] = { "OFF", "UP", "DOWN", "ALT", "OUT", "IN", "BASS", "RAND" };
const char *const STRUM_RHYTHM[ST_YN] = { "ONCE", "FULL", "BEAT", "UPBEAT", "FOLK", "BALLAD", "3-3-2", "BOSSA", "FUNK" };
const char *const STRUM_RATE[ST_RN] = { "1/4", "1/8", "8T", "1/16", "16T" };
const uint16_t STRUM_TICKS[ST_RN] = { 384, 192, 128, 96, 64 };
static const uint16_t MS[ST_TN - 6] = { 8, 12, 16, 24, 32, 45, 60, 80, 100, 130, 170, 220, 280, 350, 450 };
/* the places of 16 struck (the first: bit 0), those stressed */
static const uint16_t RHY[ST_YN][2] = { { 0, 0 }, { 0xFFFF, 0x1111 }, { 0x5555, 0x1111 }, { 0xAAAA, 0x2222 }, { 0xEDED, 0x1111 }, { 0xF1F1, 0x1111 },
    { 0x4949, 0x0909 }, { 0x1449, 0x0401 }, { 0x6CC9, 0x4481 } };
static uint32_t hash(uint32_t x) { x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; return x ^ x >> 16; }
const char *strum_time(int i, char *b)
{
    static const char *const T[6] = { "1/32", "1/16", "1/8", "1/4", "1/2", "1BAR" };
    if (i >= ST_TN - 6) return T[i - (ST_TN - 6)];
    int n = MS[i], k = 0;
    if (n >= 100) b[k++] = (char)('0' + n / 100);
    if (n >= 10) b[k++] = (char)('0' + n / 10 % 10);
    b[k++] = (char)('0' + n % 10); b[k++] = 'm'; b[k++] = 's'; b[k] = 0;
    return b;
}
float strum_ms(int i, float bpm) { return i < ST_TN - 6 ? (float)MS[i] : 7500.0f / bpm * (float)(1 << (i - (ST_TN - 6))); }
int strum_string(const uint8_t *c, int i) { return i < 4 ? c[i] : c[1 + (i - 4) % 3] + 12 * (1 + (i - 4) / 3); }
int strum_place(const uint8_t *om, uint32_t pos)
{
    int y = om[OMV_SRHY], r = om[OMV_SRATE]; uint32_t p = r == 2 || r == 4 ? pos % 12u : pos & 15u;   /* (triplets: a bar, or two, of 12) */
    if (!((RHY[y][0] >> p) & 1u)) return 0;
    return 1 + (int)(y == 1 && (r == 2 || r == 4) ? p % 3u == 0 : (RHY[y][1] >> p) & 1u);
}
void strum_pick(const uint8_t *om, int n, uint32_t turn, uint32_t seed, float *when, float *vel)
{
    int m = om[OMV_SMODE], at[ST_MAX], last = n > 1 ? n - 1 : 1;
    float c = (float)om[OMV_SCURVE] * 0.01f - 1.0f, v = (float)om[OMV_SVEL] * 0.01f - 1.0f, h = (float)om[OMV_SHUM] * 0.01f;
    if (n > ST_MAX) n = ST_MAX;
    for (int i = 0; i < n; i++) {
        int in = i < (n + 1) / 2 ? 2 * i : 2 * (n - 1 - i) + 1;   /* (from the edges in, the bass first) */
        at[i] = m == SM_DOWN || (m == SM_ALT && (turn & 1u)) ? n - 1 - i : m == SM_IN ? in : m == SM_OUT ? n - 1 - in : m == SM_BASS ? (i > 0) * last : i;
    }
    if (m == SM_RAND) for (int i = n - 1; i > 0; i--) { int j = (int)(hash(seed * 31u + (uint32_t)i) % (uint32_t)(i + 1)), x = at[i]; at[i] = at[j]; at[j] = x; }
    for (int i = 0; i < n; i++) {
        float x = (float)at[i] / (float)last, y = 1.0f - x, w = x;
        uint32_t r = hash(seed * 0x9E3779B9u + (uint32_t)i * 0x85EBCA6Bu + 1u);
        w += c > 0.0f ? c * (1.0f - y * y * y - x) : -c * (x * x * x - x);   /* CURVE: over 0 faster and faster, under it slower and slower */
        w += h * 0.5f / (float)last * ((float)(r & 1023u) * (1.0f / 512.0f) - 1.0f);
        when[i] = w < 0.0f ? 0.0f : w;
        vel[i] = (1.0f - 0.75f * (v < 0.0f ? -v * x : v * y)) * (1.0f - 0.35f * h * (float)(r >> 12 & 1023u) * (1.0f / 1024.0f));   /* VELO: over 0 louder and louder, under it softer */
    }
}
