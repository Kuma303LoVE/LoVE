#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The controllers' pages: controllers/NAME/sheet.json (what each knob, fader and pad sends) -> controllers/NAME/README.md, the same
page as a PDF, and the manual's appendix D (build.py). controllers/README.md tells how to make one.

    python3 docs/manual/sheets.py            write the README.md of each controller and controllers/CC-MAP.md (nothing to install)
    python3 docs/manual/sheets.py --check    hold the sheets against the rules and the pages written (make test)
    python3 docs/manual/sheets.py --pdf      -> build/manual/LoVE-NAME-EN.pdf (Node with Playwright, Chromium)"""
import glob, html, json, os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import midi
from midi import CLS, F

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
DIR = os.path.join(ROOT, "controllers")


def sheets():
    """(folder's name, sheet) of each controller, the template left out"""
    fs = sorted(glob.glob(os.path.join(DIR, "*", "sheet.json")))
    return [(os.path.basename(os.path.dirname(f)), json.load(open(f, encoding="utf-8"))) for f in fs if os.path.basename(os.path.dirname(f)) != "template"]


def wrong(folder, s):
    """what is not right in a sheet, in words"""
    bad = []
    for k in ("controller", "maker", "setup", "programs"):
        if not s.get(k):
            bad.append(f'"{k}" is missing')
    for p in s.get("programs", []):
        n = p.get("name", "?")
        if n not in CLS:
            bad.append(f"{n}: a program is named MAIN, DUST, HALO, ACID or PULSE")
        if p.get("file") and not os.path.exists(os.path.join(DIR, folder, p["file"])):
            bad.append(f'{n}: {p["file"]} is not in the folder')
        for c in (p.get("channel"), p.get("pads channel", 1)):
            if not isinstance(c, int) or not 1 <= c <= 16:
                bad.append(f"{n}: a channel is 1 to 16, not {c}")
        for where, l in [("knobs", p.get("knobs", [])), ("faders", p.get("faders", []))] + list(p.get("pads", {}).items()):
            for e in l:
                if not (isinstance(e, list) and len(e) == 2 and isinstance(e[0], str) and isinstance(e[1], int) and 0 <= e[1] <= 127):
                    bad.append(f'{n}, {where}: ["NAME", number 0 to 127] expected, not {e}')
    return bad


def rich(t):
    """a sheet's text: **bold** and `code`, nothing else"""
    t = html.escape(F(t), quote=False)
    return re.sub(r"`(.+?)`", r"<code>\1</code>", re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", t))


def label(t):
    return "<br>".join(html.escape(re.sub(r"^(CELL|CHORD|CLIP)\b", lambda m: F(m[1]), x)) for x in t.split(" / "))


def part(s):
    """the page for the PDF and the manual: (its colour, its title, its HTML)"""
    b = "<ol>" + "".join(f"<li>{rich(x)}</li>" for x in s["setup"]) + "</ol>"
    if s.get("use"):
        b += '<div class="tip">' + "".join(f"<p>{rich(x)}</p>" for x in s["use"]) + "</div>"
    for p in s["programs"]:
        cell = lambda l: "".join(f"<div><i></i>{label(x)}</div>" for x, _ in l)
        b += (f'<div class="mlp {CLS[p["name"]]}"><div class="mt">{p["name"]} <small>{rich(p.get("what", ""))}</small></div><div class="top">'
              f'<div class="kn">{cell(p.get("knobs", []))}</div><div class="fd">{cell(p.get("faders", []))}</div></div><div class="pd">'
              + "".join(f"<b>{html.escape(k)}</b>" + "".join(f"<span>{label(x)}</span>" for x, _ in l) for k, l in p.get("pads", {}).items()) + "</div></div>")
        if p.get("note"):
            b += f'<p>{rich(p["note"])}</p>'
    return "ch-love", html.escape(f'{s["maker"]} {s["controller"]}'), b


def page(folder, s):
    """the same for the repository: controllers/NAME/README.md"""
    row = lambda l: "|" + "|".join(f" {x} " for x in l) + "|"
    grid = lambda head, l: [row([head] + [n for n, _ in l]), "|" + "---|" * (len(l) + 1), row([""] + [str(v) for _, v in l]), ""]
    o = [f'# {s["maker"]} {s["controller"]}', "", "<!-- written by docs/manual/sheets.py from sheet.json: change that one -->", "", "## Set it up", ""]
    o += [f"{i + 1}. {x}" for i, x in enumerate(s["setup"])] + [""]
    if s.get("use"):
        o += ["## Good to know", ""] + [l for x in s["use"] for l in (x, "")]
    o += ["## The programs", "", "Under each name: the CC of a knob or a fader, the note of a pad.", ""]
    for p in s["programs"]:
        o += [f'### {p["name"]}', "", p.get("what", "") + (f'. File: [{p["file"]}]({p["file"]})' if p.get("file") else ""), ""]
        ch, pc = p["channel"], p.get("pads channel")
        for h, k in (("Knobs", "knobs"), ("Faders", "faders")):
            if p.get(k):
                o += grid(f"{h}, channel {ch}", p[k])
        for k, l in p.get("pads", {}).items():
            o += grid(f"{k}, channel {pc}", l)
        if p.get("note"):
            o += [p["note"], ""]
    o += ["Anything else: [the CC map](../CC-MAP.md). A page for another controller: [how to make one](../README.md)."]
    return "\n".join(o) + "\n"


def ccpage():
    """controllers/CC-MAP.md: the CC map of the manual, readable on the repository"""
    b = "\n\n".join(f"<h2>{t}</h2>\n" + re.sub(r"<(/?)h2>", r"<\1h3>", h) for _, t, h in midi.ccmap())
    b = b.replace("<span>", "").replace("</span>", "<br>").replace("<tr>", "\n<tr>")
    return "# The MIDI CC map\n\n<!-- written by docs/manual/sheets.py from docs/manual/midi.py: change that one -->\n\n" + re.sub(r'</?div[^>]*>', "", b) + "\n"


def pdf(words=None):
    w = words or {}
    midi.WORDS.update(w.get("midi", {})); lang = w.get("lang", "en")
    for folder, s in sheets():
        n = re.sub(r"\W", "", s["controller"])
        midi.doc(f"LoVE-{n}-{lang.upper()}.pdf", f'LoVE · {s["controller"]}', midi.pages([part(s)], F("CONTROLLER SHEET")), lang)


def main():
    a = sys.argv[1:]
    out = [(os.path.join(DIR, n, "README.md"), page(n, s)) for n, s in sheets()] + [(os.path.join(DIR, "CC-MAP.md"), ccpage())]
    bad = [f"controllers/{n}: {x}" for n, s in sheets() + [("template", json.load(open(os.path.join(DIR, "template", "sheet.json"), encoding="utf-8")))] for x in wrong(n, s)]
    if "--check" in a:
        bad += [f"{os.path.relpath(f, ROOT)}: not up to date, run python3 docs/manual/sheets.py" for f, t in out if not os.path.exists(f) or open(f, encoding="utf-8").read() != t]
    if bad:
        sys.exit("\n".join(bad))
    if "--check" in a:
        print(f"sheets: {len(sheets())} controller(s), right and up to date")
    elif "--pdf" in a:
        pdf(json.load(open(a[a.index("--words") + 1], encoding="utf-8")) if "--words" in a else None)
    else:
        for f, t in out:
            open(f, "w", encoding="utf-8").write(t); print(os.path.relpath(f, ROOT))


if __name__ == "__main__":
    main()
