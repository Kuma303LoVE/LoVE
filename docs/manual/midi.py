#!/usr/bin/env python3
"""The CC map, for any controller: the manual's appendix C (build.py takes it: annex), and given apart too, as the sheet one
keeps by the controller.

    pip install markdown        (and Node with Playwright, Chromium)
    python3 docs/manual/midi.py     -> build/manual/LoVE-MIDI-map-EN.pdf

The CC numbers follow app/midi.c (midi_cc, midi_cc_place) and fw/main.c (midi_control, drum_cc, surf_note)."""
import json, os, re, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(os.path.dirname(os.path.dirname(HERE)), "build", "manual")
WORDS = {}                                    # another language's, by the English (build.py --words)


def F(en):
    return WORDS.get(en, en)


CLS = {"DUST": "ch-sample", "HALO": "ch-pad", "ACID": "ch-bass", "PULSE": "ch-drums", "MAIN": "ch-love"}
DRUMS = "KICK KICK2 SNARE CLAP HAT OPEN PEDAL RIM SNR2 TOML TOMH CRASH RIDE SHAKE CONGA BELL".split()
PUNCH = "1/4 1/8 1/16 1/32 STUT REV STOP HALF LP HP PHONE CRUSH ALIAS GATE ECHO WOBBL -LOW -MID -HIGH RWND OCT+ FLANG PAN FREEZ 8T MONO FADE".split()


def cc(place):
    """midi_cc_place, the other way: the CC of a place of the full map"""
    return place + 39 if place < 25 else place + 52 if place < 39 else place + 63


def table(head, rows):
    return ("<table><thead><tr>" + "".join(f"<th>{h}</th>" for h in head) + "</tr></thead><tbody>"
            + "".join("<tr>" + "".join(f"<td>{c}</td>" for c in r) + "</tr>" for r in rows) + "</tbody></table>")


def pages(parts, label):
    """the sheets given apart: each part a page of its colour"""
    return "".join(f'<section class="chapter {cls}"><header class="chead"><div class="clabel">{label}</div><h1>{title}</h1>'
                   f'<div class="cbar"><i></i><i></i><i></i><i></i></div></header>{h}</section>' for cls, title, h in parts)


def annex(parts):
    """the same in the manual: the parts one after the other in its annex, their titles a step down"""
    down = lambda h: re.sub(r"<(/?)h2>", r"<\1h3>", h)
    return "".join((f'<h2 class="newpage">{t}</h2>' if k else f"<h2>{t}</h2>" if len(parts) > 1 else "") + down(h) for k, (_, t, h) in enumerate(parts))


def doc(name, foot, body, lang="en"):
    style = open(os.path.join(HERE, "fonts", "fonts.css")).read() + open(os.path.join(HERE, "style.css")).read()
    os.makedirs(OUT, exist_ok=True)
    with tempfile.NamedTemporaryFile("w", suffix=".html", dir=HERE, delete=False, encoding="utf-8") as f:
        f.write(f'<!doctype html><html lang="{lang}"><head><meta charset="utf-8"><title>{foot}</title><style>{style}'
                f'.chapter:first-child{{break-before:auto}}</style></head><body>{body}</body></html>')
    try:
        subprocess.run(["node", os.path.join(HERE, "render.js"), f.name, os.path.join(OUT, name), foot], check=True)
    finally:
        os.unlink(f.name)
    print(os.path.join(OUT, name))


# ---- the CC map
E = {"DUST": ["", "TUNE (SAMPLE) · SLICES", "BITS · START", "LOOP · PITCH", "CUT · TRIG", "BACK (SLICE)", "DRIVE · DECAY", "TONE (SLICE)"],
     "HALO": ["ALG", "GRIT", "BRIGHT", "RATIO", "MOTION", "VELO", "WIDTH", "SOUND"],
     "ACID": ["CUT", "RES", "ENV", "DEC", "ACCENT", "WAVE", "DRIVE", "SLIDE"]}
# places 8.. of a synth: (DUST, HALO, ACID)
REST = [("ATK", "ATK", "SOFT"), ("DEC", "DEC", "ACCDEC"), ("SUS", "SUS", "PW"), ("REL", "REL", "SAT"), ("ENV > FILTER", "", ""), ("ENV > PITCH", "ENV > PITCH", ""),
        ("", "", ""), ("TRIM",) * 3, ("LFO RATE",) * 3, ("LFO WAVE",) * 3, ("LFO PHASE",) * 3, ("LFO FADE",) * 3,
        ("LFO > PITCH", "LFO > PITCH", ""), ("LFO > FILTER",) * 3, ("", "LFO > GRIT", ""), ("LFO > AMP", "LFO > AMP", "FM"),
        ("LFO SYNC",) * 3, ("LFO TRIG",) * 3, ("LFO POL",) * 3, ("ENV SYNC", "", "RANGE"), ("VOICES",) * 3, ("GLIDE", "GLIDE", ""),
        ("GLIDE TYPE", "GLIDE TYPE", "PEDAL"), ("NOTE",) * 3, ("", "ADSR ON / OFF", ""), ("DETUNE", "DETUNE", ""), ("", "", "FILTER (DIODE PURE ANALOG MINI MS20 SEM JUNO WASP)"),
        ("DIST",) * 3, ("INSERT TYPE",) * 3, ("INSERT KNOB 2",) * 3, ("INSERT KNOB 3",) * 3, ("INSERT KNOB 4",) * 3,
        ("INSERT MIX",) * 3, ("TRANCE MODE",) * 3, ("TRANCE PAT",) * 3, ("TRANCE RATE",) * 3, ("TRANCE DEPTH",) * 3,
        ("", "ATK", "SUB"), ("", "DEC", "TRACK"), ("", "SUS", "MUFFLE")]


def ccmap():
    b = (F('<p>A setting has <b>one CC</b>, the same whatever the controller. Pick the track’s <b>channel</b>, then the setting’s <b>CC</b>. '
           'Nothing to set on the FM-1: MIDI IN stays on <b>TRACKS</b>.</p>')
         + F("<h2>Channels</h2>")
         + table([F("Channel"), F("Track"), F("What happens")], [
             ["1 · 2 · 3 · 4", "DUST · HALO · ACID · PULSE", F("the value applies at once, the screen stays as it is: for a computer or a sequencer (PULSE listens to channel 10 too)")],
             ["11 · 12 · 13 · 14", "DUST · HALO · ACID · PULSE", F("for a controller in your hands: the FM-1 goes to the track, a value starts from where it stands and follows the knob from the first step, the screen shows up to 4 settings at a time")],
             ["15", F("the pads"), F("punch-ins, clips, scenes, chords")]])
         + '<div class="tip"><p>' + F('<b>Keyboard</b>: leave it on channel 1: it plays the chosen track. (A sequencer that plays channels 2 to 4 too: channel 1 is then DUST.) '
                                     'This holds for a controller plugged into the TRS MIDI in.') + '</p></div>'
         + F("<h2>CCs shared by every track</h2>")
         + table(["CC", F("Setting"), F("Good to know")], [
             ["7 · 11", "LEVEL", F("the track’s volume")], ["10", "PAN", F("64 = centre")],
             ["14", "LO CUT", F("0 = open")], ["19", "HI CUT", F("127 = open")],
             ["93 · 94 · 91", "CHORUS · DELAY · REVERB", F("effect sends")], ["1", "MOD", F("how much of the LFO is heard (not PULSE)")],
             ["64", "SUSTAIN", F("64 or more: held")],
             ["74 · 71", "CUTOFF · RESONANCE", F("the sound’s, if it has them; CC 74 otherwise sets the track’s filter (64 = neutral)")],
             ["73 · 75 · 72", "ATK · DEC · REL", F("as CC 47, 48, 50")],
             ["106 · 107 · 108 · 109", "STOP · PLAY · REC · TAP", F("on channel 1, from the TRS in only: the FM-1’s buttons, on the press")],
             ["114 · 112", "SELECT · PRESETS", F("as SELECT and PRESETS on the FM-1; on channel 1, from the TRS in only.")],
             ["76 · 5", "LFO RATE · GLIDE", F("as CC 55, 81")],
             ["0 + Program Change", F("THE SOUND"), F("DUST: your filled slots, in order; PULSE: its 10 kits; HALO and ACID: the FACTORY list of SOUNDS, then your own sounds. CC 0 sent first: 8 for your sounds, 9 to 12 for HALO’s DX7 voices (32 a bank)")],
             ["120 · 123 · 121", F("ALL OFF · RESET"), ""]])
         + F("<h2>The mixer, on any channel</h2>")
         + table(["CC", "DUST · HALO · ACID · PULSE"], [["20 · 21 · 22 · 23", "LEVEL"], ["24 · 25 · 26 · 27", F("LO CUT (ACID: RES)")],
                                                         ["28 · 29 · 30 · 31", F("HI CUT (ACID: CUT)")]]))
    out = [("ch-love", F("Channels and shared CCs"), b)]
    rows = [[cc(k), *(E[t][k] or "·" for t in ("DUST", "HALO", "ACID"))] for k in range(8)]
    rows += [[cc(8 + i), *(x or "·" for x in r)] for i, r in enumerate(REST) if any(r)]
    b = (F('<p>Channel 1 or 11 for DUST, 2 or 12 for HALO, 3 or 13 for ACID. A dot: this track has no such setting. The names are the screen’s.</p>')
         + table(["CC", "DUST", "HALO", "ACID"], rows)
         + F("<h2>DUST: four faders that follow the MODE</h2>")
         + table(["CC", "SAMPLE", "SLICE", F("KIT (the cell played)")],
                 [["15", "ATK", "PITCH", "VOLUME"], ["16", "DEC", "DECAY", "PITCH"], ["17", "SUS", "TONE", "DECAY"], ["18", "REL", "START", F("the kit’s TONE")]])
         + F('<p>In the table, two names with a dot between: in SAMPLE mode, then in SLICE or KIT. The sound itself is picked by Program Change, not by CC.</p>')
         + '<div class="tip"><p>' + F('<b>HALO</b>: ATK, DEC, SUS and REL (CC 108, 109, 110, 50; also 47, 48, 49) set the DX7 sound’s envelope, in real times. Each starts from the sound’s own value, which the screen shows with its curve; untouched, the sound stays as it is.') + '</p></div>')
    out.append(("ch-pad", F("DUST, HALO, ACID: every setting"), b))
    b = (F('<p>Channel 4, 10 or 14.</p><h2>By group</h2>')
         + table([F("Group"), F("Sounds"), "Volume", "Decay", "Tone"], [
             ["KICKS", "KICK KICK2", 15, 33, 116], ["SNARES", "SNARE CLAP RIM SNR2", 16, 34, 117],
             ["CYMB", "HAT OPEN PEDAL CRASH RIDE", 17, 35, 118], ["OTHER", "TOML TOMH SHAKE CONGA BELL", 18, 36, 119]])
         + F('<p>On top of the kit, which is left unchanged. Volume: 100 = as the kit. Decay and Tone: 64 = as the kit. These settings are not kept when switched off.</p><h2>Sound by sound</h2>')
         + table([F("Sound"), F("Pad note"), "LEVEL", "DECAY", "TONE"], [[d, 36 + i, cc(i), cc(16 + i), cc(32 + i)] for i, d in enumerate(DRUMS)])
         + F('<p>Here the kit is changed, and kept with the project. Notes 36 to 51: always on channel 14; on channels 4 and 10, with DR MAP on PADS (menu MIDI 2).</p>'))
    out.append(("ch-drums", "PULSE", b))
    white = [n for n in range(53, 80) if n % 12 in (0, 2, 4, 5, 7, 9, 11)]; black = [n for n in range(53, 80) if n not in white]
    pk = sorted(list(zip(white, PUNCH)) + list(zip(black, PUNCH[16:])))
    to = F("to")
    b = (table(["Notes", F("Effect")], [[f"0 {to} 15", F("DUST’s clips 1 to 16")], [f"16 {to} 31", F("HALO’s clips 1 to 16")],
                                                 [f"32 {to} 47", F("ACID’s clips 1 to 16")], [f"80 {to} 95", F("PULSE’s clips 1 to 16")],
                                                 [f"96 {to} 111", F("scenes 1 to 16 (an empty scene is not launched)")],
                                                 [f"112 {to} 119", F("the 8 chords of HALO’s scale, from the 1st degree to the octave (scale and chord type: SEL button); on OMNI: the BANK’s two progressions, A then B, 4 chords each")],
                                                 ["120 · 121", F("OMNI · SPLIT, HALO’s two keyboards, one at a time; the same pad again: off")],
                                                 ["122", F("HOLD: the chord (OMNI) or the bass (SPLIT) goes on")],
                                                 ["123 · 124", F("OMNI: MINOR · 7TH, while the pad is held; SPLIT: DROP · EPIC")],
                                                 ["125", F("OMNI: AUTO, the progression plays by itself; SPLIT: FOLLOW (OFF, SNAP, WHITE)")],
                                                 ["126 · 127", F("HALO’s ARP (on OMNI: HARP, the white keys’ arpeggiator) · ACID follows the chord or the bass")],
                                                 [f"53 {to} 79", F("punch-ins, while the pad is held; how hard it is hit doses LP, HP, PHONE, CRUSH, ALIAS, ECHO, WOBBL, OCT+, FLANG and PAN, the others are always whole")]])
         + F("<h2>The punch-ins, note by note</h2>") + '<div class="punch">' + "".join(f"<span>{n} · {p}</span>" for n, p in pk) + "</div>")
    out.append(("ch-love", F("The pads, channel 15"), b))
    return [(c, t, f'<div class="ccmap">{h}</div>') for c, t, h in out]


def main(words=None):
    """the sheet alone; words: another language's (build.py --words)"""
    s = (words or {}).get("sheet") or {"file": "LoVE-MIDI-map-EN.pdf", "foot": "LoVE · MIDI map", "label": "MIDI MAP"}
    WORDS.update((words or {}).get("midi", {}))
    doc(s["file"], s["foot"], pages(ccmap(), s["label"]), (words or {}).get("lang", "en"))


if __name__ == "__main__":
    main(json.load(open(sys.argv[2], encoding="utf-8")) if sys.argv[1:2] == ["--words"] else None)
