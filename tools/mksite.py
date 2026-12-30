#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# The public web site, ready to be put online as it is: the home page (site/index.tmpl.html), the installer, the web
# editor, the .fwsc and the manual. Everything is in the folder: no page asks anything of another site.
#   fw/build.sh first, python3 docs/manual/build.py for the PDFs, then:
#   python3 tools/mksite.py OUT --repo owner/name --manual MANUAL.pdf [--video DEMO.mp4] [--play PLAY.html, from tools/mkplay.py] [--one PAGE.html: the home page alone, pictures inside]
import argparse, base64, hashlib, os, re, shutil, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkeditor
a = argparse.ArgumentParser(); a.add_argument('out'); a.add_argument('--repo', default='Kuma303LoVE/LoVE')
a.add_argument('--manual', required=True, metavar='PDF'); a.add_argument('--one')
a.add_argument('--video', metavar='MP4', help='the demo: without it, the page has no video')
a.add_argument('--play', metavar='HTML', help='LoVE playable in the browser: without it, no link to it'); a = a.parse_args()
ver = re.search(r'^#define VERSION "([^"]*)"', open('fw/main.c', encoding='utf-8').read(), re.M).group(1)
fwsc = 'LoVE-%s.fwsc' % ver.replace(' ', '-').lower()
repo = 'https://github.com/' + a.repo
if os.path.exists(a.out): sys.exit(a.out + ' is already there: give a new folder')
os.makedirs(os.path.join(a.out, 'img'))
shutil.copy('build/fw/LoVE.fwsc', os.path.join(a.out, fwsc))
shutil.copy(a.manual, a.out)
shutil.copy('web/editor.html', os.path.join(a.out, 'editor.html'))
inst = open('build/fw/installer-fm1.html', encoding='utf-8').read().replace('href="manual/"', 'href="%s"' % os.path.basename(a.manual))
open(os.path.join(a.out, 'install.html'), 'w', encoding='utf-8').write(inst)
open(os.path.join(a.out, '.nojekyll'), 'w').close()
b64 = lambda p: 'data:image/%s;base64,' % ('jpeg' if p.endswith('.jpg') else 'png') + base64.b64encode(open(p, 'rb').read()).decode()
def page(inline):
    t = open('site/index.tmpl.html', encoding='utf-8').read().replace('/*FONTS*/\n', mkeditor.fonts())
    t = re.sub(r'<!--/?VIDEO-->', '', t) if a.video else re.sub(r'<!--VIDEO-->.*?<!--/VIDEO-->\n?', '', t, flags=re.S)
    t = re.sub(r'<!--/?PLAY-->', '', t) if a.play else re.sub(r'<!--PLAY-->.*?<!--/PLAY-->', '', t, flags=re.S)
    for k, v in {'HEART': b64('web/love-heart.png'), 'REPO': repo, 'VERSION': ver, 'FWSC': fwsc, 'SHA': hashlib.sha256(open('build/fw/LoVE.fwsc', 'rb').read()).hexdigest(),
                 'POSTER': b64('docs/img/demo.jpg') if inline else 'img/demo.jpg', 'MANUAL': os.path.basename(a.manual)}.items(): t = t.replace('__%s__' % k, v)
    return re.sub(r'__IMG_(\w+?)__', lambda m: b64('docs/img/%s.png' % m[1]) if inline else 'img/%s.png' % m[1], t)
t = page(False); left = re.findall(r'__[A-Z_]+__', t)
if left: sys.exit('left in the page: %s' % left)
for n in set(re.findall(r'img/(\w+)\.png', t)): shutil.copy('docs/img/%s.png' % n, os.path.join(a.out, 'img'))
if a.video: shutil.copy(a.video, os.path.join(a.out, 'LoVE-demo.mp4')); shutil.copy('docs/img/demo.jpg', os.path.join(a.out, 'img'))
if a.play: shutil.copy(a.play, os.path.join(a.out, 'play.html'))
open(os.path.join(a.out, 'index.html'), 'w', encoding='utf-8').write(t)
if a.one: open(a.one, 'w', encoding='utf-8').write(page(True))
print('%s: %s' % (a.out, ', '.join(sorted(os.listdir(a.out)))))
