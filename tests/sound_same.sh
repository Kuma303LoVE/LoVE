#!/bin/sh
# The same sound to the bit as a commit's? sound_same.sh [COMMIT, or else origin/main]: that commit's engines and the working tree's, each with
# tests/sound_same.c, a hash a run. For what must only be faster or smaller (about a minute)
set -eu
cd "$(dirname "$0")/.."; C=${1:-origin/main}; O=$PWD/build/same; rm -rf "$O"; mkdir -p "$O/old"
git archive "$C" | tar x -C "$O/old"
make -s build/liblxr.a & make -s -C "$O/old" build/liblxr.a & wait
for w in old new; do
    T=$PWD; [ $w = new ] || T=$O/old
    mkdir -p "$O/$w.o" "$O/$w/tests"; [ $w = new ] || cp tests/sound_same.c "$O/old/tests/"
    for f in $(sed -n 's/^ENGINE = //p' "$T/Makefile") app/love_pads.c app/presets.c app/preset_data.c tests/sound_same.c; do
        case $f in *.c) echo "$T/$f $O/$w.o/$(basename "$f" .c).o" ;; esac
    done
done | xargs -P 4 -L 1 sh -c 'cc -O2 -std=gnu11 -w -ffp-contract=off -c "$0" -o "$1"'
cc -o "$O/old.run" "$O"/old.o/*.o "$O/old/build/liblxr.a" -lm; cc -o "$O/new.run" "$O"/new.o/*.o build/liblxr.a -lm
for p in 0 1 2 3 4 5; do echo "old $p"; echo "new $p"; done | xargs -P 4 -L 1 sh -c "\"$O/\$0.run\" \$1 > \"$O/\$0.\$1\""
cat "$O"/old.[0-5] > "$O/old.txt"; cat "$O"/new.[0-5] > "$O/new.txt"
if diff "$O/old.txt" "$O/new.txt" > "$O/diff.txt"; then echo "the same sound as $C to the bit: $(wc -l < "$O/new.txt") runs"
else echo "NOT the same sound as $C: $(grep -c '^>' "$O/diff.txt") of $(wc -l < "$O/new.txt") runs"; grep '^>' "$O/diff.txt" | head -20; exit 1; fi
