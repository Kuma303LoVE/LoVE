#!/usr/bin/env python3
"""The buttons' pages held against the manual's: the tabs and the knobs the PC twin shows (scenario pagetrk) and docs/manual/controls.py.
    ./build/twin pagetrk DIR - 1 > pages.txt; python3 tools/pagemap.py pages.txt
Each page of each button, on each track and in each of its modes: its place, its name, its four knobs."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "manual"))
import controls as C

bad, seen = [], {}
for line in open(sys.argv[1], encoding="utf-8"):
    if line.startswith("@P "):
        track, mode, key, at, tab, *knobs = line[3:].rstrip("\n").split("|")
        seen.setdefault((track, mode, key), []).append((at, tab, knobs))
for (track, mode, key), pages in seen.items():
    b, on = C._btn(key), f"{track} {mode}".strip()
    fams = C.families(b, track, mode)
    want = [p for f in fams for p in f]
    places = [f"{i + 1}/{len(fams)}.{j + 1}/{len(f)}" for i, f in enumerate(fams) for j in range(len(f))]
    if len(pages) != len(want):
        bad.append(f"{on}, {key}: {len(pages)} pages on the screen, {len(want)} in the manual")
    for i, ((at, tab, knobs), p) in enumerate(zip(pages, want)):
        name = p[0] if tab.startswith(p[0] + " ") and p[0] == "GLISS" else tab                  # (GLISS: its preset beside it)
        if (at != places[i] and key != "HOME") or name != p[0]:
            bad.append(f"{on}, {key} {at}: {tab} on the screen, {p[0]} {places[i]} in the manual")
        elif any(k != w and k not in C.ALSO.get((p[0], w), ()) for k, w in zip(knobs, p[1])):
            bad.append(f"{on}, {key} {tab}: {' · '.join(k or '-' for k in knobs)} on the screen, {' · '.join(k or '-' for k in p[1])} in the manual")
for track, mode in C.STATES:
    for b in C.BUTTONS:
        if (track, mode, b["key"]) not in seen:
            bad.append(f"{track} {mode}, {b['key']}: not tried")
print("\n".join(bad))
print(f"{sum(map(len, seen.values()))} pages tried, {len(bad)} wrong")
sys.exit(bool(bad) or not seen)
