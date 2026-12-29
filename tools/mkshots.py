#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# The screens shown by the README and the web page (docs/img/*.png), taken from the PC twin: the FM-1's own drawing,
# each pixel doubled.   make build/twin && python3 tools/mkshots.py        (Pillow; build/fw/fw.area not needed)
import os, subprocess, tempfile
from PIL import Image
SHOTS = {  # name: (the twin's scene, its picture)
    'boot': ('boot', 'boot-beat'), 'home': ('boot', 'playing'), 'dust': ('instpages', 'slice-edit-1'), 'halo': ('omni', 'omni'),
    'acid': ('instpages', 't3-edit-2'), 'pulse': ('dmixer', 'denvs'), 'clips': ('scenes', 'scenes'), 'strum': ('omnistrum', 'strum-rhythm')}
os.makedirs('docs/img', exist_ok=True)
with tempfile.TemporaryDirectory() as tmp:
    run = {s: subprocess.Popen(['./build/twin', s, os.path.join(tmp, s), '-', '1'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
           for s in {s for s, _ in SHOTS.values()} if not os.makedirs(os.path.join(tmp, s))}
    for p in run.values(): p.wait()
    for name, (s, pic) in SHOTS.items():
        im = Image.open(os.path.join(tmp, s, pic + '.ppm')).convert('RGB')
        im.resize((im.width * 2, im.height * 2), Image.NEAREST).save('docs/img/%s.png' % name, optimize=True)
        print('docs/img/%s.png' % name)
