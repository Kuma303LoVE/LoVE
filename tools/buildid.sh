#!/bin/sh
# The build's number, on the start's screen: a sum of everything the firmware is made of, its compiler's version too. Two firmwares that differ never say
# the same (but once in 65536), the same sources always do, on any computer (fw/build.sh, tools/mkplay.py).
cd "$(dirname "$0")/.." && find app assets/starter.bin assets/samples-none.bin core engine fw hal/fm1 seq tools/toolchain.sh -type f \( -name '*.[chS]' -o -name '*.ld' -o -name '*.bin' -o -name '*.sh' \) |
  LC_ALL=C sort | xargs cat | cksum | awk '{ printf "%04X\n", $1 % 65536 }'
