#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Writes web/voice.wasm.gz, the web editor's small voice (tools/voice/say.c): eSpeak NG 1.52.0 with American English and
# French only.   sh tools/voice/build.sh DIR   (DIR: a place to work, with Emscripten in DIR/emsdk or on the PATH; cmake, ninja)
set -e
R=$(cd "$(dirname "$0")/../.." && pwd); mkdir -p "$1"; D=$(cd "$1" && pwd); cd "$D"
[ -d espeak-ng ] || git clone -q --depth 1 -b 1.52.0 https://github.com/espeak-ng/espeak-ng.git
[ -d emsdk/upstream/emscripten ] && PATH=$D/emsdk/upstream/emscripten:$PATH
S=$D/espeak-ng
# the program on this computer, to make its files
cmake -G Ninja -S "$S" -B nat -DUSE_MBROLA=OFF -DUSE_LIBSONIC=OFF -DUSE_LIBPCAUDIO=OFF -DUSE_ASYNC=OFF -DUSE_SPEECHPLAYER=OFF -DUSE_KLATT=OFF -DCMAKE_BUILD_TYPE=Release >/dev/null
ninja -C nat espeak-ng-bin >/dev/null
rm -rf data; mkdir -p data/espeak-ng-data/lang data/d; cp -r "$S/phsource" data/; E=data/espeak-ng-data
cp "$S/espeak-ng-data/lang/gmw/en-US" $E/lang/en-us; cp "$S/espeak-ng-data/lang/roa/fr" $E/lang/   # (a name is looked up in small letters)
cp "$S"/dictsource/en_rules "$S"/dictsource/en_list "$S"/dictsource/fr_rules "$S"/dictsource/fr_list data/d/
python3 - data/phsource/phonemes <<'P'
import re, sys
s = open(sys.argv[1]).read(); parts = re.split(r'(?m)^(?=phonemetable )', s)
keep = {'base1', 'base', 'consonants', 'base2', 'en', 'en-us', 'fr'}
open(sys.argv[1], 'w').write(''.join(p for i, p in enumerate(parts) if not i or p.split()[1] in keep))
P
B=$D/nat/src/espeak-ng; export ESPEAK_DATA_PATH=$D/data
(cd data/phsource; "$B" --compile-intonations; "$B" --compile-phonemes; cd ../d; "$B" --compile=en; "$B" --compile=fr) >/dev/null 2>&1
rm -f $E/phondata-manifest
python3 - $E data.h <<'P'
import os, sys
fs = sorted(os.path.relpath(os.path.join(d, f), sys.argv[1]) for d, _, l in os.walk(sys.argv[1]) for f in l)
with open(sys.argv[2], 'w') as o:
    o.write('struct file { const char *name; const unsigned char *d; unsigned n; };\n')
    for i, f in enumerate(fs): b = open(os.path.join(sys.argv[1], f), 'rb').read(); o.write('static const unsigned char F%d[] __attribute__((aligned(4))) = {%s};\n' % (i, ','.join(map(str, b))))
    o.write('static const struct file FILES[] = {%s};\n' % ', '.join('{"%s", F%d, sizeof F%d}' % (f, i, i) for i, f in enumerate(fs)))
P
L=$S/src/libespeak-ng; C=""
for f in common mnemonics error ieee80 dictionary encoding intonation langopts numbers phoneme phonemelist readclause setlengths soundicon spect ssml synthdata synthesize tr_languages translate translateword voices wavegen speech espeak_api compiledata compiledict; do C="$C $L/$f.c"; done
emcc -Oz -flto -w -fwrapv -fvisibility=hidden -DLIBESPEAK_NG_EXPORT=1 '-DPATH_ESPEAK_DATA="/v"' -Inat/src/libespeak-ng/include -I"$S/src/include" -I"$S/src/ucd-tools/src/include" -Inat/_deps/ucd-tools-src/src/include -I. \
    "$R/tools/voice/say.c" $C "$S"/src/ucd-tools/src/*.c -Wl,--wrap=fopen,--wrap=GetFileLength \
    -sSTANDALONE_WASM --no-entry -sALLOW_MEMORY_GROWTH=1 -sEXPORTED_FUNCTIONS=_say,_say_pcm,_say_words,_say_nwords,_say_buf -o voice.wasm
gzip -9nc voice.wasm > "$R/web/voice.wasm.gz"; ls -l voice.wasm "$R/web/voice.wasm.gz"
