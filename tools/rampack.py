#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# The firmware's RAM image packed for the flash (3.2; LoVE, 2026-12-27: LZMA in place of LZ4, 30 KB less); fw/unpack.c unpacks it
# into RAM at the start. Each `call` (0xEA80 to 0xEABF, then its distance's low half) first has its distance, counted from the
# next instruction in half-words, made the address it goes to: the calls to one function are then alike, 1.4 KB less.
# Then one LZMA stream (raw, lc 3 lp 1 pb 1: what fw/unpack.c is made for), by Python's own lzma module (xz's encoder).
# The file: [the unpacked length, u32][two sums of its words, u32 each: fw/unpack.c][the stream].
# Written for this project.   rampack.py IN OUT   (prints the sizes; unpacks what it made and compares)
import lzma, struct, sys

LC, LP, PB, IMG_MAX = 3, 1, 1, 0x30000                  # (fw/unpack.c: P_LIT's contexts, pos & 1; its table starts at IMG_MAX)

def calls(b, sign):
    b = bytearray(b); i = 0
    while i + 4 <= len(b):
        h, lo = struct.unpack_from("<HH", b, i)
        if h & 0xFFC0 == 0xEA80:
            v = (((h & 0x3F) << 16 | lo) + sign * (i // 2 + 2)) & 0x3FFFFF
            struct.pack_into("<HH", b, i, 0xEA80 | v >> 16, v & 0xFFFF); i += 2
        i += 2
    return bytes(b)

def filters(nice):
    return [{"id": lzma.FILTER_LZMA1, "dict_size": 1 << 18, "lc": LC, "lp": LP, "pb": PB, "mode": lzma.MODE_NORMAL,
             "nice_len": nice, "mf": lzma.MF_BT4, "depth": 1000}]

if __name__ == "__main__":
    src = open(sys.argv[1], "rb").read()
    src += bytes(-len(src) % 4)
    assert len(src) <= IMG_MAX, "the RAM image runs into the unpacker's table (fw/unpack.c WORK_AT)"
    f = calls(src, 1)
    p = min((lzma.compress(f, format=lzma.FORMAT_RAW, filters=filters(n)) for n in (32, 48, 64, 96, 128, 273)), key=len)
    assert calls(lzma.decompress(p, format=lzma.FORMAT_RAW, filters=filters(64)), -1) == src, "the packed image does not unpack to itself"
    a = b = 0
    for w in struct.unpack("<%dI" % (len(src) // 4), src): a = (a * 0x01000193 + w) & 0xFFFFFFFF; a ^= a >> 15; b = ((b ^ a) * 0x9E3779B1) & 0xFFFFFFFF
    open(sys.argv[2], "wb").write(struct.pack("<III", len(src), a, b) + p)      # (fw/unpack.c: the length; its two sums of the words)
    print(f"{sys.argv[2]}: {len(src)} bytes packed into {len(p)} ({100 * len(p) // len(src)} %)")
