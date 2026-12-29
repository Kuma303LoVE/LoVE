# SPDX-License-Identifier: GPL-3.0-only
# A sound as DUST keeps it (engine/sample.h): each sample goes on by itself from the two before it, along one of 16 curves, and 4 bits say how far from there it
# is. write(x): the bytes; read(b, n): the samples back, as the FM-1 reads them; size(n): what n samples take; most(b): the other way.
# For each 32 samples: the curves ranked by the largest step they would leave, the best four tried with the steps round the right one, the least error kept (the
# same search in web/src/files.js and tests/curves.h; every curve and step tried: 0.1 dB better, 13 times longer).
import struct, sys

GROUP = 140                                     # 256 samples: the two before them, 8 x (curve, step), 128 bytes of codes
CURVE = [(0, 0), (-85, -21), (-73, -39), (-33, -20), (-9, -26), (0, 63), (33, 29), (37, 9),
         (41, -36), (72, -41), (81, -17), (100, -54), (114, -64), (119, -59), (127, -64), (128, -64)]   # engine/sample.c smp_curve

def size(n): return n // 256 * GROUP + (12 + (n % 256 + 7) // 8 * 4 if n % 256 else 0)
def most(b): return b // GROUP * 256 + max(0, b % GROUP - 12) // 4 * 8     # how many samples fit in b bytes

def _try(q, s1, s2, f, k, best):
    """32 samples along curve f with step 2^k: (error, codes, the last two), None when it does no better than best."""
    a, b = CURVE[f]; r = 6 + k; e = 0; codes = []
    for x in q:
        p = s1 * a + s2 * b
        c = min(7, max(-8, (64 * x + 32 - p + (32 << k)) >> r)); y = (p + (c << r)) >> 6
        if not -32768 <= y <= 32767:             # never past 16 bits: the FM-1 does not check
            c += -1 if y > 0 else 1; y = (p + (c << r)) >> 6
            if not -8 <= c <= 7 or not -32768 <= y <= 32767: return None
        e += (y - x) * (y - x)
        if e >= best: return None
        s2 = s1; s1 = y; codes.append(c & 15)
    return e, codes, s1, s2

def write(x):
    """x: whole numbers, -32768..32767."""
    x = [int(v) for v in x]; n = len(x); o = bytearray(size(n)); s1 = s2 = 0
    for at in range(0, n, 32):
        q = x[at:at + 32]; g = at // 256 * GROUP
        if at % 256 == 0: struct.pack_into('<hh', o, g, s1, s2)
        rank = []
        for f, (a, b) in enumerate(CURVE):
            u1, u2, pk = s1, s2, 0
            for v in q: pk = max(pk, abs(v - ((u1 * a + u2 * b) >> 6))); u2 = u1; u1 = v
            rank.append((pk, f))
        rank.sort(); got = None; best = 1 << 62
        for pk, f in rank[:4]:
            k0 = 0
            while k0 < 12 and 2 * pk > 15 << k0: k0 += 1
            for k in range(max(0, k0 - 2), min(12, k0 + 1) + 1):
                t = _try(q, s1, s2, f, k, best)
                if t: best = t[0]; got = (f << 4 | k,) + t[1:]
        if not got: got = (12,) + _try(q, s1, s2, 0, 12, best)[1:]
        h, codes, s1, s2 = got; o[g + 4 + at // 32 % 8] = h
        for i, c in enumerate(codes): o[g + 12 + (at % 256 + i) // 2] |= c << 4 * (i & 1)
    return bytes(o)

def read(b, n):
    y1 = y2 = 0; out = []
    for i in range(n):
        g = i // 256 * GROUP; h = b[g + 4 + i // 32 % 8]; c = b[g + 12 + i % 256 // 2] >> 4 * (i & 1) & 15
        y = (y1 * CURVE[h >> 4][0] + y2 * CURVE[h >> 4][1] + ((c - 16 if c > 7 else c) << 6 + (h & 15))) >> 6
        y2 = y1; y1 = y; out.append(y)
    return out

if __name__ == '__main__':                      # the same sound as tests/sound_test.c format_test and tests/editor_e2e.js: the same bytes (tests/curves.h CURVES_SAME)
    r = 1; x = []; h = 2166136261
    for i in range(5000):
        a = 28000 - 5 * i; t = i * i // 7 & 1023; r = (r * 1664525 + 1013904223) & 0xFFFFFFFF
        x.append((((t if t < 512 else 1023 - t) * 2 - 511) * a >> 9) + (((r >> 16) - 32768) * a >> 18))
    b = write(x)
    for v in b: h = (h ^ v) * 16777619 & 0xFFFFFFFF
    y = read(b, len(x)); snr = sum(v * v for v in x) / sum((v - w) ** 2 for v, w in zip(x, y))
    ok = h == 0x0098E36E and len(b) == size(len(x)) and snr > 300
    print('curves: %d bytes, %08x: %s' % (len(b), h, 'the same as the others' if ok else 'NOT the same as the others')); sys.exit(not ok)
