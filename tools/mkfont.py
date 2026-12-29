#!/usr/bin/env python3
# The screen's letters, one set of outlines for every size (app/fonts.c, drawn by app/gfx.c): Barlow Condensed Bold (the
# web editor's heading face; SIL Open Font License 1.1, (c) The Barlow Project Authors, assets/fonts/OFL-BarlowCondensed.txt), its
# corners, rounded by less than a pixel, made sharp; the arrow, which it lacks, drawn here.
#   tools/mkfont.py OUT.c [PREVIEW.png]        (pip install fonttools)
# A point is two bytes, x and y (from UNDER below the baseline), in 1/99 of a capital's height. Their top bits, y's then x's:
#   0 0 a line to it   0 1 a control point (TrueType's: two in a row, the curve passes halfway)
#   1 0 a quarter of a round to it, leaving as the path arrived (straight up at an outline's start)   1 1 an outline starts there
import math, os, sys
from fontTools.ttLib import TTFont
FONT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'fonts', 'BarlowCondensed-Bold.ttf')
U, CAP, UNDER, HANDLE = 700 / 99, 99, 14, 0.45      # a unit in the font's; HANDLE: how square its rounds are (0.41: a circle)
ROUND = 30                                          # a corner's rounding in the font: shorter than this
# ASCII 32..95, then · → and the small letters of chord names and units (gfx.c code_of)
CHARS = [chr(c) for c in range(32, 96)] + ['·', '→'] + list('mbdisuoakz')
SIZES = [('font_s', 18, 13), ('font_m', 24, 17), ('font_l', 34, 24)]      # the em, a capital's height, in px
ARROW = ([[(40, 288), (330, 288), (236, 194), (322, 108), (560, 346), (322, 584), (236, 498), (330, 404), (40, 404)]], 600)

tt = TTFont(FONT); cmap = tt.getBestCmap(); glyf = tt['glyf']; hmtx = tt['hmtx']
def dist(a, b): return math.hypot(a[0] - b[0], a[1] - b[1])
def outlines(ch):
    """its outlines, each a list of ['L', from, to] and ['Q', from, control, to]"""
    if ch == ' ': return [], hmtx[cmap[32]][0]
    if ch == '→': return [[['L', c[i], c[(i + 1) % len(c)]] for i in range(len(c))] for c in ARROW[0]], ARROW[1]
    name = cmap[ord(ch)]; co, ends, on = glyf[name].getCoordinates(glyf); out, s = [], 0
    if ch in '[]': co = [(x, (y - 326) * 0.9 + 334) for x, y in co]          # (as tall as the round ones: they fit in 7 bits)
    for e in ends:
        pts = []
        for i in range(s, e + 1):
            p = i - 1 if i > s else e
            if not on[i] & 1 and not on[p] & 1: pts.append(((co[i][0] + co[p][0]) / 2, (co[i][1] + co[p][1]) / 2, 1))
            pts.append((co[i][0], co[i][1], on[i] & 1))
        s = e + 1
        while not pts[0][2]: pts = pts[1:] + pts[:1]
        n, i, seg = len(pts), 0, []
        while i < n:
            a, b = pts[i], pts[(i + 1) % n]
            if b[2]: seg.append(['L', a[:2], b[:2]]); i += 1
            else: seg.append(['Q', a[:2], b[:2], pts[(i + 2) % n][:2]]); i += 2
        out.append(sharp(seg))
    return out, hmtx[name][0]
def cross(a, b, c, d):                              # where the lines a-b and c-d meet
    D = (a[0] - b[0]) * (c[1] - d[1]) - (a[1] - b[1]) * (c[0] - d[0])
    if abs(D) < 1e-6: return None
    p, q = a[0] * b[1] - a[1] * b[0], c[0] * d[1] - c[1] * d[0]
    return ((p * (c[0] - d[0]) - (a[0] - b[0]) * q) / D, (p * (c[1] - d[1]) - (a[1] - b[1]) * q) / D)
def sharp(S):
    """the small rounds between two sides: their corner"""
    n = len(S); keep = [s[0] == 'L' or dist(s[1], s[-1]) >= ROUND for s in S]
    for i in range(n):
        if S[i][0] == 'L' and dist(S[i][1], S[i][2]) < 0.9 * ROUND and not keep[i - 1] and not keep[(i + 1) % n]: keep[i] = False
    K = [i for i in range(n) if keep[i]]
    if len(K) in (0, n): return S
    T = [list(S[i]) for i in K]
    for a in range(len(K)):
        b = (a + 1) % len(K)
        if (K[b] - K[a] - 1) % n == 0: continue
        A, B = T[a], T[b]; p = cross(A[-2], A[-1], B[1], B[2])
        if p is None or dist(p, A[-1]) > 2.2 * ROUND: p = ((A[-1][0] + B[1][0]) / 2, (A[-1][1] + B[1][1]) / 2)
        A[-1] = B[1] = p
    return T
def grid(p): return (round(p[0] / U), round(p[1] / U) + UNDER)
def quarter(a, b, up):                              # the two control points of a quarter round, leaving a upright or flat
    k = (a[0], b[1]) if up else (b[0], a[1])
    return tuple((p[0] + HANDLE * (k[0] - p[0]), p[1] + HANDLE * (k[1] - p[1])) for p in (a, b))
def upright(a, b): return abs(b[1] - a[1]) >= abs(b[0] - a[0])
def encode(S):
    """one outline: [(kind, x, y)], kind 'S' its start, 'L', 'C' a control point, 'R' a quarter round"""
    best = None
    for r in range(len(S)):                          # (begun at each of its corners: the shortest that comes out right)
        T = S[r:] + S[:r]; out = [('S',) + grid(T[0][1])]; up = True; i = 0; bad = 0
        while i < len(T):
            s = T[i]; a, b = s[1], s[-1]
            if s[0] == 'L':
                out.append(('L',) + grid(b)); up = upright(a, b); i += 1; continue
            if i + 1 < len(T) and T[i + 1][0] == 'Q':
                e = T[i + 1][3]; c1, c2 = quarter(a, e, up)
                if dist(c1, s[2]) < 14 and dist(c2, T[i + 1][2]) < 14:
                    out.append(('R',) + grid(e)); up = not up; i += 2; continue
            out.append(('C',) + grid(s[2])); out.append(('L',) + grid(b)); up = upright(s[2], b); i += 1
        # a point halfway between two controls goes without saying; so does a line back to the start; no point twice, none along a line
        j = 1
        while j < len(out) - 1:
            a, p, b = out[j - 1], out[j], out[j + 1]
            if p[0] == 'L' and a[0] == 'C' and b[0] == 'C' and abs(a[1] + b[1] - 2 * p[1]) <= 2 and abs(a[2] + b[2] - 2 * p[2]) <= 2: del out[j]; continue
            if p[0] == 'L' and a[0] != 'C' and (p[1:] == a[1:] or (b[0] == 'L' and (p[1] - a[1]) * (b[2] - a[2]) == (p[2] - a[2]) * (b[1] - a[1]))): del out[j]; continue
            j += 1
        if out[-1][0] == 'L' and out[-1][1:] == out[0][1:]: out.pop()
        if best is None or len(out) < len(best): best = out
    return best
def flat(P, n=2):
    """what gfx.c makes of it: a polygon"""
    o, cur, ctl, up = [P[0][1:]], P[0][1:], None, True
    def quad(a, c, b):
        for k in range(1, n + 1):
            t = k / n; o.append(tuple((1 - t) ** 2 * a[i] + 2 * t * (1 - t) * c[i] + t * t * b[i] for i in (0, 1)))
    for k, x, y in P[1:]:
        p = (x, y)
        if k == 'C':
            if ctl: m = ((ctl[0] + x) / 2, (ctl[1] + y) / 2); quad(cur, ctl, m); cur = m
            ctl = p; continue
        if ctl: quad(cur, ctl, p); up = upright(ctl, p); ctl = None
        elif k == 'R': c1, c2 = quarter(cur, p, up); m = ((c1[0] + c2[0]) / 2, (c1[1] + c2[1]) / 2); quad(cur, c1, m); quad(m, c2, p); up = not up
        else: o.append(p); up = upright(cur, p)
        cur = p
    if ctl: quad(cur, ctl, P[0][1:])
    return o
def advance(ch, w):                                  # a byte that gives the font's own rounded advance at the three sizes (w / 4, about)
    want = [int(w * em / 1000 + 0.5) for _, em, _ in SIZES]
    return min(range(256), key=lambda a: (sum(abs((a * em + 125) // 250 - q) for (_, em, _), q in zip(SIZES, want)), abs(a - w / 4)))

if __name__ == '__main__':
    pts, at, adv, G = bytearray(), [], [], {}
    for ch in CHARS:
        S, w = outlines(ch); at.append(len(pts)); adv.append(advance(ch, w)); G[ch] = [encode(s) for s in S]
        for P in G[ch]:
            for k, x, y in P:
                assert 0 <= x < 128 and 0 <= y < 128, (ch, x, y)
                f = 'LCRS'.index(k); pts += bytes((x | (f & 1) << 7, y | (f >> 1) << 7))
    at.append(len(pts))
    out = ['/* SPDX-License-Identifier: GPL-3.0-only', ' * Generated by tools/mkfont.py: do not edit.',
           ' * Outlines of Barlow Condensed Bold, (c) The Barlow Project Authors, SIL Open Font License 1.1. */', '#include "gfx.h"', '']
    def table(t, name, v): out.append(f'const {t} {name}[{len(v)}] = {{'); out.extend('    ' + ','.join(str(b) for b in v[i:i + 24]) + ',' for i in range(0, len(v), 24)); out.append('};')
    table('uint8_t', 'font_pts', pts); table('uint16_t', 'font_at', at); table('uint8_t', 'font_adv', adv)
    out += [f'const gfx_font {n} = {{ {em}, {cap} }};' for n, em, cap in SIZES]
    open(sys.argv[1], 'w').write('\n'.join(out) + '\n')
    print(f'{len(CHARS)} letters, {len(pts) // 2} points: {len(pts) + 2 * len(at) + len(adv)} bytes', file=sys.stderr)
