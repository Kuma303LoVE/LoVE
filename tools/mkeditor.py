#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# The web editor in one file: web/src/editor.css, body.html and the scripts, inlined into web/editor.html (a page
# that works opened from the disk, with nothing else). Written for this project.
import base64, json, os, re, sys
SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'web', 'src')
JS = ['core.js', 'curves.js', 'pool.js', 'live.js', 'sound.js', 'seq.js', 'gen.js', 'mixer.js', 'library.js', 'studio.js', 'voice.js', 'objects.js', 'files.js', 'workshop.js', 'projects.js', 'kit.js', 'halobank.js', 'banks.js', 'main.js']
def rd(n):
    with open(os.path.join(SRC, n), encoding='utf-8') as f: return f.read()
def png(n):
    with open(os.path.join(SRC, '..', n), 'rb') as f: return 'data:image/png;base64,' + base64.b64encode(f.read()).decode()
def fonts():
    # the letters inside the page (docs/manual/fonts, OFL): it asks nothing of any other site, and has them offline
    d = os.path.join(SRC, '..', '..', 'docs', 'manual', 'fonts'); css = ''
    for fam, w, n in (('Barlow Condensed', '600', 'BarlowCondensed-600'), ('Barlow Condensed', '700', 'BarlowCondensed-700')):
        with open(os.path.join(d, n + '.woff2'), 'rb') as f: b = base64.b64encode(f.read()).decode()
        css += "@font-face{font-family:'%s';font-weight:%s;font-display:swap;src:url(data:font/woff2;base64,%s) format('woff2')}\n" % (fam, w, b)
    return css
def omni():
    # OMNI's chords as the firmware has them (app/harmony.c): the banks (a chord: 12 x its type + its root), their groups, each type's notes and name
    with open(os.path.join(SRC, '..', '..', 'app', 'harmony.c'), encoding='utf-8') as f: c = f.read()
    with open(os.path.join(SRC, '..', '..', 'app', 'harmony.h'), encoding='utf-8') as f: h = f.read()
    types = [t.strip()[3:] for t in re.search(r'enum\s*\{\s*(OC_MAJ.*?),?\s*OC_N\s*\}', h, re.S)[1].split(',')]
    roots = re.search(r'enum \{ (rC, .*?) \};', c)[1].split(', ')
    banks = [[n, [12 * types.index(t) + roots.index(r) for r, t in re.findall(r'C_\((\w+), (\w+)\)', b)]] for n, b in re.findall(r'\{ "([^"]+)", \w+, \w+, \{ (C_.*?) \} \}', c)]
    groups = [[n, [int(x) for x in b.split(',')]] for n, b in re.findall(r'\{ "(\w+)", \d+, \{ ([\d, ]+) \} \}', c)]
    tones = [[int(x) for x in t.split(',')] for t in re.findall(r'\{ ([\d, ]+) \}', re.search(r'TONES\[OC_N\]\[3\] = \{(.*?)\};', c, re.S)[1])]
    suffix = re.findall(r'"([^"]*)"', re.search(r'omni_suffix\[OC_N\] = \{(.*?)\};', c, re.S)[1])
    assert len(types) == len(tones) == len(suffix) and all(len(b[1]) == 10 for b in banks) and sorted(x for g in groups for x in g[1]) == list(range(len(banks))), 'harmony.c'
    return json.dumps({'banks': banks, 'groups': groups, 'tones': tones, 'suffix': suffix}, separators=(',', ':'))
def scripts():
    js = '\n'.join(rd(n) for n in JS); a = '/*OMNI*/{ banks: [], groups: [], tones: [], suffix: [] }'
    assert a in js
    with open(os.path.join(SRC, '..', 'voice.wasm.gz'), 'rb') as f: v = base64.b64encode(f.read()).decode()
    return js.replace(a, omni()) + "\nconst VOICE_WASM = '" + v + "';\n"
def main():
    #   mkeditor.py [OUT] [--words FILE.json]: the page in another language too, FILE named by its two letters
    a = sys.argv[1:]; w = a.index('--words') if '--words' in a else len(a); f = a[w + 1] if w < len(a) else None; a = a[:w]
    out = a[0] if a else os.path.join(SRC, '..', 'editor.html')
    js = scripts()
    if f:
        with open(f, encoding='utf-8') as j: js = js.replace('const T = { en: {} };', 'const T = { en: {}, %s: %s };' % (os.path.basename(f)[:2], j.read().strip()), 1)
    for bad in ('</script', '<!--'):
        assert bad not in js.lower(), bad
    html = ('<!DOCTYPE html>\n<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">\n'
            '<title>LoVE editor</title>\n<link rel="icon" href="' + png('love-heart.png') + '">\n<style>\n' + rd('editor.css').replace('/*FONTS*/\n', fonts()) + '</style></head>\n<body>\n' + rd('body.html').replace('__HEART__', png('love-heart.png')).replace('__TITLE__', png('love-title.png')) +
            '<script>\n"use strict";\n' + js + '</script></body></html>\n')
    with open(out, 'w', encoding='utf-8') as f: f.write(html)
    print('%s: %d bytes' % (out, len(html.encode())))
if __name__ == '__main__': main()
