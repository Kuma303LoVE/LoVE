#!/bin/sh
# The unit tests run as the FM-1's own machine code, on the PC (fm1sim.py): what the compiler makes of the firmware's files, with its
# flags, does what the PC's build of them does. After a change of compiler or of its flags.
# LIBC: another toolchain's C library, for one without.
#   tools/cost/fm1test.sh LLVM_BIN OUT_DIR [TEST..]      (needs `make test` done first: each must print what the PC's prints)
set -eu
TC=$1; O=$2; shift 2; [ $# -gt 0 ] || set -- seq_test harmony_test arp_test midi_test pads_test pool_test store_test starter_test ui_shots sound_same
D=tools/cost; L=${LIBC:-$(dirname "$TC")/lib/clang-runtimes/pi32v2}; mkdir -p "$O/obj"
CF="-mcpu=ac791n -ffreestanding -fno-builtin -ffunction-sections -fdata-sections"
size() { case $1 in engine/sound.c|engine/fx.c|engine/common.c|engine/drum.c|engine/cymbal.c|engine/fm6.c|engine/sample.c|engine/trackfx.c|engine/texture.c|engine/engines.c|engine/acid.c|engine/bass303.c) echo -O2;;
    engine/fm6_patches.c|engine/master.c|app/psound.c) echo -Os;; *) echo -Oz;; esac; }    # (as fw/build.sh)
one() {
    t=$1; W="$O/$t"; mkdir -p "$W"; OBJ=
    b=$t; [ $t != sound_same ] || b=same_hunt
    src=$(make -n -W tests/$t.c build/$b | tr ' ' '\n' | grep -E '^(app|seq|engine)/[a-z0-9_]*\.c$' | sort -u)
    X=; [ $t != ui_shots ] || X=-DGFX_TH=240; [ $t != sound_same ] || X=-DBANK
    for f in $src; do o="$W/$(echo $f | tr / _).o"; "$TC/clang" $CF $(size $f) $X -c $f -o "$o"; OBJ="$OBJ $o"; done
    case "$src" in *engine/sound.c*) OBJ="$OBJ $(ls build/fw/o/lxr_*.o)";; esac
    "$TC/clang" -mcpu=ac791n -isystem "$L/include" -O1 -std=gnu11 -w -Wno-error=implicit-function-declaration $X -ffunction-sections -c tests/$t.c -o "$W/test.o"
    "$TC/clang" -mcpu=ac791n -isystem "$L/include" -O1 -w $X -c $D/fm1_test.c -o "$W/under.o"
    "$TC/ld.lld" -T $D/fm1_bench.ld --gc-sections -e test_start --defsym=__heap_start=0xC00000 --defsym=__heap_end=0xE00000 -o "$W/t.elf" "$W/test.o" "$W/under.o" $OBJ \
        "$L/lib/fpu/libm.a" "$L/lib/fpu/libc.a" "$(dirname "$TC")/lib/clang/23/lib/pi32v2/libclang_rt.builtins.a"
    python3 $D/fm1sim.py "$W/t.elf" "$TC" "$W/fm1" 4 > "$W/sim.txt" 2>&1
    for k in 0 1 2 3; do cc -O1 -w -ffp-contract=off -I"$W" -c "$W/fm1$k.c" -o "$W/fm1$k.o" & done; wait
    cc -w -DSIM_HOST -I"$W" -o "$W/run" $D/fm1_test.c "$W"/fm1[0-3].o
    if [ $t = sound_same ]; then                         # (its parts)
        for p in 0 1 2 3 4 5; do "$W/run" "$W/t.elf" $p > "$W/fm1.$p" 2>&1 || echo "part $p failed" >> "$W/fm1.$p" & done; wait; cat "$W"/fm1.[0-9] > "$W/fm1.txt"; e=0
    else "$W/run" "$W/t.elf" > "$W/fm1.txt" 2>&1 && e=0 || e=$?; fi
    echo "$t: $(tail -1 "$W/sim.txt" | cut -c9-); ends with $e: $(tail -1 "$W/fm1.txt")"
}
for t in "$@"; do one $t; done
