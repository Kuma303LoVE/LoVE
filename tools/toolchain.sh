#!/bin/sh
# The compiler LoVE is built with, its one place: pi32v2-llvm (https://github.com/jvitkauskas/pi32v2-llvm), fetched, checked, unpacked in DIR.
#   tools/toolchain.sh DIR          (then fw/build.sh DIR/bin)
# Another version gives another .fwsc: before changing it, tools/cost/fm1test.sh (the unit tests run as the FM-1's own code) and tools/cost/fm1cost.sh.
set -eu
V=23.1.8-6 SHA=18573c12d80b9c94d69b5a977e6a1f971d8c79729eec958a7bf882fe6d35a983
D=$1; mkdir -p "$D"
curl -fsSLo "$D/toolchain.tar.xz" "https://github.com/jvitkauskas/pi32v2-llvm/releases/download/pi32v2-$V/pi32v2-llvm-$V-linux-x64.tar.xz"
echo "$SHA  $D/toolchain.tar.xz" | sha256sum -c
tar -xJf "$D/toolchain.tar.xz" -C "$D" --strip-components=1; rm "$D/toolchain.tar.xz"
