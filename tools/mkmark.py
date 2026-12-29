#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# The start's logo on paper and on the web, as the FM-1 draws it (without the city): the heart by app/vis.c itself, the title of
# app/logo_px.h (tools/mklogo.py), the tracks' colours of app/charte.h. Out: docs/manual/love-logo.png (heart, title, the tracks'
# bars; transparent), web/love-heart.png (the heart alone, square, transparent), web/love-title.png (the title alone, 1 x), web/love-mark.png
# (the heart on N0, square: the installer's icon).
# Written for this project.   python3 tools/mkmark.py   (a C compiler, Pillow)
import os, re, subprocess, tempfile
from PIL import Image, ImageChops
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
def rd(p): return open(os.path.join(ROOT, p), encoding="utf-8").read()
def rgb(c): r, g, b = c >> 11 & 31, c >> 5 & 63, c & 31; return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)

TRACKS = [tuple(int(re.search(r"#define LV_%s\s.*#([0-9A-F]{6})" % n, rd("app/charte.h")).group(1)[i:i + 2], 16) for i in (0, 2, 4))
          for n in ("DUST", "HALO", "ACID", "PULSE")]
lp = rd("app/logo_px.h")
LW, LH = int(re.search(r"LOGO_W (\d+)", lp).group(1)), int(re.search(r"LOGO_H (\d+)", lp).group(1))
PAL = [int(x, 16) for x in re.findall(r"0x([0-9A-F]{4})", re.search(r"LOGO_PAL\[16\] = \{([^}]*)\}", lp).group(1))]
RLE = [int(x) for x in re.findall(r"\d+", re.search(r"LOGO_RLE\[\d+\] = \{([^}]*)\}", lp, re.S).group(1))]

SRC = r"""
#include "app/vis.c"
#include <stdio.h>
#include <stdlib.h>
static uint16_t px[GFX_W * GFX_H];
int main(int argc, char **argv)                         /* the heart, a cell atoi(argv[1]) / 16 px, over black, then over white */
{
    for (int w = 0; w < 2; w++) {
        gfx_target(px, 0, 0, GFX_W, GFX_H); gfx_fill(0, 0, GFX_W, GFX_H, w ? WH : 0);
        heart(GFX_W / 2, GFX_H / 2, atoi(argv[1]), -1000, 32, 0, 0);
        for (int i = 0; i < GFX_W * GFX_H; i++) { unsigned char c[3] = { (unsigned char)((px[i] >> 11) * 255 / 31), (unsigned char)(((px[i] >> 5) & 63) * 255 / 63), (unsigned char)((px[i] & 31) * 255 / 31) }; fwrite(c, 1, 3, stdout); }
    }
    return 0;
}
"""
tmp = tempfile.mkdtemp()
subprocess.run(["cc", "-O2", "-std=gnu11", "-w", "-I" + ROOT, "-x", "c", "-", "-x", "none", "-o", tmp + "/heart"] + [os.path.join(ROOT, f) for f in ("app/gfx.c", "app/fonts.c")] + ["-lm"],
               input=SRC, text=True, check=True, cwd=ROOT)
def heart(w):                                          # w px wide (52 cells), its edges transparent
    b = subprocess.run([tmp + "/heart", str(w * 16 // 52)], capture_output=True, check=True).stdout; n = len(b) // 2; side = int((n / 3) ** 0.5)
    k, h = (Image.frombytes("RGB", (side, side), b[i:i + n]) for i in (0, n))
    a = ImageChops.invert(ImageChops.subtract(h, k)).convert("L").point(lambda v: 0 if v < 6 else 255 if v > 250 else v)
    out = Image.new("RGBA", k.size); kp, ap, op = k.load(), a.load(), out.load()
    for y in range(side):
        for x in range(side):
            v = ap[x, y]
            if v: op[x, y] = tuple(min(255, c * 255 // v) for c in kp[x, y]) + (v,)
    return out.crop(out.getbbox())

def title(im, x0, y0, q):
    x = y = 0
    for v in RLE:
        c, n = v >> 4, (v & 15) + 1
        while n:
            m = min(LW - x, n)
            if c: im.paste(rgb(PAL[c]) + (255,), (x0 + x * q, y0 + y * q, x0 + (x + m) * q, y0 + (y + 1) * q))
            x += m; n -= m
            if x == LW: x = 0; y += 1

S = 2                                                  # the screen's 240 px, 2 x
im = Image.new("RGBA", (240 * S, 210 * S), (0, 0, 0, 0))   # as the start: the heart's middle at y 52, the title at 146, the bars at 194
h = heart(208); im.paste(h, (120 * S - h.width // 2, 56 * S - h.height // 2))
title(im, (120 - LW) * S, (146 - LH) * S, 2 * S)
for k, c in enumerate(TRACKS): im.paste(c + (255,), ((64 + 29 * k) * S, 194 * S, (89 + 29 * k) * S, 197 * S))
im = im.crop(im.getbbox())
im.save(os.path.join(ROOT, "docs/manual/love-logo.png"), optimize=True)
t = Image.new("RGBA", (LW, LH), (0, 0, 0, 0)); title(t, 0, 0, 1); t.crop(t.getbbox()).save(os.path.join(ROOT, "web/love-title.png"), optimize=True)
q = Image.new("RGBA", (52, 52), (0, 0, 0, 0)); h = heart(52); q.paste(h, ((52 - h.width) // 2, (52 - h.height) // 2)); q.save(os.path.join(ROOT, "web/love-heart.png"), optimize=True)
m = Image.new("RGBA", (128, 128), (10, 10, 12, 255)); h = heart(104); m.alpha_composite(h, ((128 - h.width) // 2, (128 - h.height) // 2 + 2))
m.save(os.path.join(ROOT, "web/love-mark.png"), optimize=True)
print("logo", im.size, "heart", Image.open(os.path.join(ROOT, "web/love-heart.png")).size)
