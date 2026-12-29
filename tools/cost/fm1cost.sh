#!/bin/sh
# What a block of sound costs on the FM-1, reckoned from its own machine code run on the PC (fm1sim.py): after a fw/build.sh,
#   tools/cost/fm1cost.sh LLVM_BIN OUT_DIR [SCENE..]     (scenes: fm1_bench.c). The same hash as the PC's build = the same samples
set -eu
TC=$1; O=$2; shift 2; [ $# -gt 0 ] || set -- 0 1 2
D=tools/cost; B=build/fw/o; mkdir -p "$O"
"$TC/clang" -mcpu=ac791n -O2 -ffreestanding -fno-builtin -ffunction-sections -fdata-sections -c $D/fm1_bench.c -o "$O/bench.o"
OB="$O/bench.o"; for f in sound fx common drum cymbal fm6 sample trackfx texture engines acid bass303 libc fm6_patches master slice slice_scan love_pads; do OB="$OB $B/$f.o"; done
"$TC/ld.lld" -T $D/fm1_bench.ld --gc-sections -e bench_start -u bench_block -u bench_t -u bench_hash -u bench_st -u bench_ns -o "$O/bench.elf" $OB $B/lxr_*.o "$(dirname "$TC")/lib/clang/23/lib/pi32v2/libclang_rt.builtins.a"
python3 $D/fm1sim.py "$O/bench.elf" "$TC" "$O/fm1" 8
cp $D/fm1_run.c "$O/"
ls "$O"/fm1[0-7].c "$O/fm1_run.c" | xargs -P 8 -I{} sh -c 'cc -O1 -w -ffp-contract=off -I'"$O"' -c {} -o {}.o'
cc -o "$O/fm1_run" "$O"/fm1*.c.o
for s in "$@"; do "$O/fm1_run" "$O/bench.elf" "$TC/llvm-nm" $s ${BLOCKS:-1312} ${TOP:-24} > "$O/scene$s.txt" & done; wait
for s in "$@"; do cat "$O/scene$s.txt"; done
