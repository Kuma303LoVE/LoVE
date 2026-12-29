#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# The web editor in one file: web/src/editor.css, body.html and the scripts, inlined into web/editor.html (a page
# that works opened from the disk, with nothing else). Written for this project.
import base64, os, sys
SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'web', 'src')
JS = ['core.js', 'curves.js', 'pool.js', 'live.js', 'sound.js', 'seq.js', 'gen.js', 'mixer.js', 'library.js', 'files.js', 'projects.js', 'kit.js', 'halobank.js', 'banks.js', 'main.js']
def rd(n):
    with open(os.path.join(SRC, n), encoding='utf-8') as f: return f.read()
def png(n):
    with open(os.path.join(SRC, '..', n), 'rb') as f: return 'data:image/png;base64,' + base64.b64encode(f.read()).decode()
def fonts():
    # the letters inside the page (docs/manual/fonts, OFL): it asks nothing of any other site, and has them offline
    d = os.path.join(SRC, '..', '..', 'docs', 'manual', 'fonts'); css = ''
    for fam, w, n in (('Barlow Condensed', '600', 'BarlowCondensed-600'), ('Barlow Condensed', '700', 'BarlowCondensed-700'), ('Barlow Condensed', '800', 'BarlowCondensed-800'), ('Inter', '400 700', 'Inter')):
        with open(os.path.join(d, n + '.woff2'), 'rb') as f: b = base64.b64encode(f.read()).decode()
        css += "@font-face{font-family:'%s';font-weight:%s;font-display:swap;src:url(data:font/woff2;base64,%s) format('woff2')}\n" % (fam, w, b)
    return css
def main():
    #   mkeditor.py [OUT] [--words FILE.json]: the page in another language too, FILE named by its two letters
    a = sys.argv[1:]; w = a.index('--words') if '--words' in a else len(a); f = a[w + 1] if w < len(a) else None; a = a[:w]
    out = a[0] if a else os.path.join(SRC, '..', 'editor.html')
    js = '\n'.join(rd(n) for n in JS)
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
