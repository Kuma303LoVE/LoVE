#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# LoVE in a web page: the firmware's own sources compiled to WebAssembly (host/web.c), nothing of the firmware changed.
#   python3 tools/mkplay.py OUT.wasm [OUT.html --slots assets/play]        (clang and wasm-ld, 18 or later)
import glob, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
MOVES = 3                                                                          # the moves the page shows first: a chord, HARP, ACID's FOLLOW (the last from the beta that has its right notes: after 6.4)
O = 'build/play'; os.makedirs(O, exist_ok=True)
CC = os.environ.get('CLANG', 'clang'); LD = os.environ.get('WASM_LD', 'wasm-ld')
# the main loop cut into passes: the page cannot wait for a function that never returns
s = open('fw/main.c', encoding='utf-8').read()
i = s.index('int app_main(uint32_t arg)'); head, m = s[:i], s[i:]
loop = '    uint32_t t_wdt = time_ticks();\n    for (;;) {\n'
if m.count(loop) != 1 or len(re.findall(r'^    for \(;;\)', m, re.M)) != 1: sys.exit('mkplay: the main loop is no longer written as expected')
m = m.replace(loop, '    t_wdt = time_ticks();\n    return 0;\n}\nstatic void app_pass(void)\n{\n    for (int once = 0; once < 1; once++) {\n')
open(O + '/play_main.c', 'w', encoding='utf-8').write(head + 'static uint32_t t_wdt;\n' + m)
mk = open('Makefile').read()
var = lambda n: re.search(r'^%s = (.*)$' % n, mk, re.M).group(1)
src = [f for f in (var('TWINSRC') + ' ' + var('ENGINE')).split() if f.endswith('.c') and not f.startswith('host/')] + ['core/libc.c', 'host/web.c']
lxr = sorted(set(glob.glob('engine/lxr/Src/**/*.c', recursive=True))) + ['engine/lxr/' + f for f in ('tack/lxr_core.c', 'love_lxr.c', 'fxstub.c', 'fxbus.c', 'stubs.c')]
base = [CC, '--target=wasm32', '-O2', '-std=gnu11', '-w', '-ffp-contract=off', '-ffreestanding', '-fno-builtin-memcpy', '-fno-builtin-memset', '-mbulk-memory', '-msimd128', '-fvisibility=hidden']
fw = base + ['-DBUILD="%s"' % subprocess.run(['sh', 'tools/buildid.sh'], capture_output=True, text=True, check=True).stdout.strip(), '-DHOST', '-Ihost/webinc', '-I' + O, '-Ifw']
lx = base + ['-DPLAT_WEB'] + [f.replace('\\', '') for f in re.sub(r'\\\n', ' ', re.search(r'^LXRFLAGS = ((?:.*\\\n)*.*)$', mk, re.M).group(1)).split() if f not in ('-DPLAT_HOST', '-fcommon', '-O2', '-std=gnu11', '-w')] + ['-Ihost/webinc']
# WebAssembly checks a call's arguments: the engine's empty stand-ins (written "void f() {}") take the ones they are given
ARGS = dict(seq_setMute='int a, int b', seq_midiNoteOff='int a', Delay_setMode='int a, int b', Delay_tempoChanged='int a', seq_setRunning='int a', seq_recordAutomation='int a, int b, int c',
            seq_addNote='int a, int b, int c', Compressor_setRatio='int a, int b', Reverb_setLowCut='int a, float b', seq_sendMidiNoteOn='int a, int b, int c', Ringmod_setWave='int a, int b', usb_sendMidi='int a', menu_switchSubPage='int a, int b', uart_sendMidi='int a', sync_midiStartStop='int a', seq_setNextPattern='int a')
for i, f in enumerate(lxr):
    if f.endswith('stub.c') or f.endswith('stubs.c'):
        t = re.sub(r'^void (\w+)\(\) \{\}', lambda m: 'void %s(%s) {}' % (m[1], ARGS.get(m[1], '')), open(f).read(), flags=re.M)
        lxr[i] = O + '/' + os.path.basename(f); open(lxr[i], 'w').write(t)
# the sounds DUST comes with: bytes of the program, no .incbin here
t, n = re.subn(r'^__asm__\(".*?assets/starter\.bin.*$', lambda m: '_Alignas(4) const uint8_t starter_bin[] = {%s};' % ','.join(map(str, open('assets/starter.bin', 'rb').read())), open('app/starter.c', encoding='utf-8').read(), flags=re.M)
if n != 1: sys.exit('mkplay: assets/starter.bin is no longer taken in as expected')
open(O + '/starter.c', 'w', encoding='utf-8').write(t); src[src.index('app/starter.c')] = O + '/starter.c'; fw.append('-Iapp')
def cc(a):
    f, flags = a; o = '%s/%s.o' % (O, f.replace('/', '_')); r = subprocess.run(flags + ['-c', f, '-o', o], capture_output=True, text=True)
    return o, (f + '\n' + r.stderr) if r.returncode else ''
with ThreadPoolExecutor(os.cpu_count()) as ex: res = list(ex.map(cc, [(f, fw) for f in src] + [(f, lx) for f in lxr]))
bad = [e for _, e in res if e]
if bad: sys.exit('\n'.join(bad))
subprocess.run([LD, '--no-entry', '--fatal-warnings', '--gc-sections', '--strip-all', '-z', 'stack-size=262144', '-o', sys.argv[1]] + [o for o, _ in res], check=True)
print('%s: %d bytes' % (sys.argv[1], os.path.getsize(sys.argv[1])))
# the page: mkplay.py OUT.wasm OUT.html [--slots FOLDER] (DUST's samples: files 0, 1, 2.. as the editor makes them, and CREDITS.txt, shown at the page's foot)
if len(sys.argv) > 2 and not sys.argv[2].startswith('-'):
    import base64, gzip, struct, zlib
    sys.path.insert(0, 'tools'); import mkeditor
    opt = lambda n: sys.argv[sys.argv.index(n) + 1] if n in sys.argv else ''
    seg = [(0x4000 + 0x55000, open('assets/samples-none.bin', 'rb').read())]      # (SMP_BANK_AT where HOST is defined: fw/main.c)
    if opt('--slots'):
        at, d = 0x7D000, struct.pack('<IIHHB3x', 0x4C50564C, 1, 1, 24, 1)          # the pool and its directory (app/pool.h), marked as having had DUST's own sounds
        names = sorted((n for n in os.listdir(opt('--slots')) if n.isdigit()), key=int)
        for n in names:
            b = open(os.path.join(opt('--slots'), n), 'rb').read(); size = (len(b) + 4095) & ~4095
            seg.append((at, b)); d += struct.pack('<II', at, size); at += size
        if at > 0xE0000: sys.exit('mkplay: too many samples for the FM-1')
        d = d.ljust(16 + 8 * 24, b'\0'); seg.append((0xF4000, d + struct.pack('<I', zlib.crc32(d))))
    tips, at = {}, None                                                             # web/play.tips.txt: {page: {k: knobs, c: controls}}
    for l in open('web/play.tips.txt', encoding='utf-8'):
        l = l.strip()
        if l.startswith('['): at = tips.setdefault(l[1:-1], {'k': {}, 'c': {}})
        elif l and l[0] != '#':
            k, v = l.split(' = ', 1); kind = 'c' if ' | ' in v or v == '-' or 'BUTTONS' in list(tips)[-1] else 'k'
            if k in at[kind]: sys.exit('play.tips.txt: twice: ' + l)
            at[kind][k] = v
    z = lambda b: base64.b64encode(gzip.compress(b, 9, mtime=0)).decode()
    t = open('web/play.tmpl.html', encoding='utf-8').read().replace('/*FONTS*/\n', mkeditor.fonts())
    for k, v in {'HEART': 'data:image/png;base64,' + base64.b64encode(open('web/love-heart.png', 'rb').read()).decode(), 'VERSION': re.search(r'^#define VERSION "([^"]*)"', s, re.M).group(1),
                 'NMOVES': str(MOVES), 'MOVES': {2: 'two', 3: 'three'}[MOVES],
                 'TIPS': __import__('json').dumps(tips, ensure_ascii=False).replace('<', '\\u003c'), 'CREDITS': opt('--slots') and ' ' + open(os.path.join(opt('--slots'), 'CREDITS.txt'), encoding='utf-8').read().strip(), 'WASM': z(open(sys.argv[1], 'rb').read()), 'SEED': z(b''.join(struct.pack('<II', a, len(b)) + b for a, b in seg))}.items(): t = t.replace('__%s__' % k, v)
    open(sys.argv[2], 'w', encoding='utf-8').write(t); print('%s: %d bytes' % (sys.argv[2], len(t)))
