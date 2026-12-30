#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# This repository is public: nothing private goes in it. The check looks at the tracked files, and at the commits about
# to be sent (their messages, authors and every line they add), for mail addresses, paths of a computer, keys and links
# to private conversations. It names the place and stops.
#   python3 tools/leakcheck.py                       the tracked files
#   python3 tools/leakcheck.py --commits A..B        the commits
#   python3 tools/leakcheck.py FILE_OR_FOLDER ..     what a release gives (.fwsc, PDFs, a site)
# Before every push by itself: git config core.hooksPath tools/hooks
# Words of one's own to stop too, a regular expression a line, stay out of the repository: the file named by `git config love.words FILE`
# (or LOVE_PRIVATE_WORDS). A push without that file is stopped by the hook.
import os, re, subprocess, sys
WORDS = os.environ.get('LOVE_PRIVATE_WORDS') or subprocess.run(['git', 'config', 'love.words'], capture_output=True, text=True).stdout.strip()
LEAKS = [('a mail address', re.compile(rb'[\w.+-]+@(?:gmail|hotmail|outlook|yahoo|icloud|proton)\w*\.\w+', re.I)),
         ('a path of a computer', re.compile(rb'/Users/\w+|/home/\w+|[A-Z]:\\\\?Users|/mnt/(?:project|user)', re.I)),
         ('a key', re.compile(rb'\bgh[pousr]_\w{20}|github_pat_\w{10}|\bAKIA[0-9A-Z]{16}|BEGIN [A-Z ]*PRIVATE KEY')),
         ('data about how a picture or a PDF was made', re.compile(rb'Exif\x00\x00|<x[:]xmpmeta|/Author ?\((?!\))'))]
if os.path.exists(WORDS):
    LEAKS += [('a private word', re.compile(l.strip().encode())) for l in open(WORDS, encoding='utf-8') if l.strip()]
def git(*a): return subprocess.run(['git', *a], capture_output=True, check=True).stdout
def bytes_(b, where): return ['%s: %s (%s)' % (where, w, m.group()[:40].decode('latin-1')) for w, r in LEAKS for m in [r.search(b)] if m]
def labels(b):
    # a film: all of it but its packed pictures and sound (the box mdat), where any short word comes up by chance
    out, i = b'', 0
    while i + 8 <= len(b):
        n = int.from_bytes(b[i:i + 4], 'big')
        if n == 1: n = int.from_bytes(b[i + 8:i + 16], 'big')
        if n < 8: n = len(b) - i
        if b[i + 4:i + 8] != b'mdat': out += b[i:i + n]
        i += n
    return out
def look(p):
    b = open(p, 'rb').read()
    bad = bytes_(labels(b) if p.endswith('.mp4') else b, p)
    if p.endswith('.pdf'): bad += bytes_(subprocess.run(['pdftotext', p, '-'], capture_output=True, check=True).stdout, p)   # (its words are packed)
    return bad
def commits(rng):
    bad = []
    for c in git('rev-list', *rng.split()).decode().split():
        bad += bytes_(git('log', '-1', '--format=%an <%ae>%n%cn <%ce>%n%B', c), 'commit ' + c[:9])
        add = b'\n'.join(l for l in git('show', '--format=', '--text', '--unified=0', c, '--', ':/', ':(top,exclude)*.mp4').split(b'\n') if l[:1] == b'+')
        bad += bytes_(add, 'the lines commit %s adds' % c[:9])
        for l in git('ls-tree', '-r', c).decode().splitlines():
            if l.endswith('.mp4'): bad += bytes_(labels(git('cat-file', 'blob', l.split()[2])), 'the film of commit ' + c[:9])
    return bad
def main():
    a = sys.argv[1:]
    if a[:1] == ['--commits']: bad = commits(' '.join(a[1:]))
    elif a: bad = [l for x in a for q in ([os.path.join(d, f) for d, _, fs in os.walk(x) for f in fs] if os.path.isdir(x) else [x]) for l in look(q)]
    else: bad = [l for f in git('ls-files', '-z').decode().split('\0') if f and os.path.isfile(f) for l in look(f)]
    print('\n'.join(bad) or 'leakcheck: nothing private found' + ('' if os.path.exists(WORDS) else ' (no list of private words here)'))
    return bool(bad)
if __name__ == '__main__': sys.exit(main())
