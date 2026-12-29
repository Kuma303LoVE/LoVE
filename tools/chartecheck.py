#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# One charte for the FM-1 and the web editor: the colours of app/charte.h (their hex comments, checked against their
# RGB() values) must be the ones web/src/editor.css and core.js use, and its surfaces' pastels those of the screen
# (app/ui.c ui_tint). Its texts are measured: light enough over what they are written on. -v: by how much.
import re, sys
h = open('app/charte.h').read()
C = {}
for name, r, g, b, hx in re.findall(r'#define (LV_\w+)\s+RGB\(0x(\w\w), 0x(\w\w), 0x(\w\w)\)\s+/\* #(\w{6}) \*/', h):
    if (r + g + b).upper() != hx.upper(): sys.exit('chartecheck: %s: RGB and comment differ' % name)
    C[name] = '#' + hx.upper()
need = {'--rose': 'LV_ROSE', '--bad': 'LV_REC', '--on': 'LV_N0', '--t1': 'LV_DUST', '--t2': 'LV_HALO', '--t3': 'LV_ACID', '--t4': 'LV_PULSE'}
css, core, ui = open('web/src/editor.css').read(), open('web/src/core.js').read(), open('app/ui.c').read()
bad = 0
def differ(*a): global bad; print('chartecheck: ' + ' '.join(map(str, a))); bad = 1
for var, lv in need.items():
    m = re.search(re.escape(var) + r':(#\w{6})[;}]', css)
    if not m or m.group(1).upper() != C[lv]: differ('editor.css', var, 'is', m and m.group(1), 'the charte says', C[lv])
# the same in core.js, for what is drawn on a canvas
js = re.search(r"THEX = \[(.*?)\], ROSE = '(.*?)', REDC = '(.*?)'", core)
if re.findall(r'#\w{6}', js.group(0)) != [C['LV_' + k] for k in ('DUST', 'HALO', 'ACID', 'PULSE', 'ROSE', 'REC')]: differ('core.js', js.group(0))
# the pastels of a track: core.js STEP, the steps of ui_tint
step = {k: int(v) for k, v in re.findall(r'(\w+): (\d+)', re.search(r'const STEP = \{(.*?)\}', core).group(1))}
f = ui[ui.index('static void ui_tint'):]; f = f[:f.index('\n}')]
P = {int(k): int(v) for k, v in re.findall(r'P\[(\d)\] = gfx_mix\(\w+, \w+, (\d+)u\)', f)}
A = [int(x) for x in re.search(r'A\[5\] = \{(.*?)\}', f).group(1).split(',')]
screen = {'soft': int(re.search(r'pl = gfx_mix\(HOT, c, (\d+)u\)', f).group(1)), 'tile': A[1], 'key': A[2], 'lit': A[3], 'line': P[0]}
for k, v in screen.items():
    if step.get(k) != v: differ('core.js STEP', k, 'is', step.get(k), 'the screen has', v)
# the texts, measured on what they are written over (WCAG 2 contrast)
def rgb(h): return [int(h[i:i + 2], 16) for i in (1, 3, 5)]
def mix(a, b, k): return [round(x + (y - x) * k / 32) for x, y in zip(a, b)]
def lum(c): return sum(w * (x / 12.92 if x <= .04045 else ((x + .055) / 1.055) ** 2.4) for w, x in zip((.2126, .7152, .0722), [v / 255 for v in c]))
def ratio(a, b): a, b = sorted((lum(a), lum(b)), reverse=True); return (a + .05) / (b + .05)
least = {}
for n in ('LV_DUST', 'LV_HALO', 'LV_ACID', 'LV_PULSE', 'LV_ROSE'):
    K, W, c = [0] * 3, [255] * 3, rgb(C[n]); p = mix(W, c, step['soft'])
    T = {k: mix(K, p, step[k]) for k in ('tile', 'key', 'label', 'second')} | {k: mix(W, c, step[k]) for k in ('value', 'ink')} | {'soft': p, 'black': K, 'on': rgb(C['LV_N0'])}
    for text, over, want in (('ink', 'key', 7), ('value', 'key', 7), ('second', 'black', 7), ('second', 'key', 4.5), ('label', 'black', 4.5), ('label', 'tile', 4.5), ('on', 'soft', 7)):
        r = ratio(T[text], T[over]); least[text, over] = min(r, least.get((text, over), 99))
        if r < want: differ(n, text, 'over', over, 'is %.1f to 1, %s wanted' % (r, want))
if '-v' in sys.argv: print('\n'.join('%-7s over %-6s %.1f to 1 at least' % (*k, r) for k, r in least.items()))
if bad: sys.exit(1)
print('chartecheck: the web editor is on the charte (%d colours), its texts readable' % len(C))
