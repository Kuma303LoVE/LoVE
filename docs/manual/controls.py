"""LoVE's manual: which FM-1 button opens which page, as fw/main.c has them (GRPS, pg_on and the pages' knobs).

build.py draws from it the map of the buttons (@@MAP@@), the "get there" line at the
head of each menu (@@PATH BUTTON PAGE@@) and the index of the settings (@@INDEX@@). The page names and the knob labels
are the screen's. When a page moves in the firmware, change it here: tools/pagemap.py
holds this file against the screen (the twin's scenario pagetrk, part of `make twin`)."""
import html

# a page: (name on screen, [KNOB 1..4 labels], what it is, where it shows). Where: None everywhere, else its tracks: "HALO" all the
# time, "HALO OMNI" "HALO SPLIT" while that keyboard is on, "HALO OFF" while neither is; "DUST SAMPLE" "DUST SLICE" "DUST KIT" in that MODE.
# "+" at its end: a page of the same family as the one before it (PRESETS goes to every page, one by one); the others begin one (SELECT jumps to it), a tab at the foot of the screen
# a button: its pages in order
SYNTH = ("DUST", "HALO", "ACID")
TRACKS = SYNTH + ("PULSE",)
STATES = [("DUST", "SAMPLE"), ("DUST", "SLICE"), ("DUST", "KIT"), ("HALO", "OFF"), ("HALO", "OMNI"), ("HALO", "SPLIT"), ("ACID", ""), ("PULSE", "")]

EDIT_ENGINE = [   # EDIT's first pages: the engine's own
    ("SAMPLE", ["MODE", "SAMPLE", "TUNE", "LOOP"], "DUST in SAMPLE mode: the sound, its pitch, its loop", ("DUST SAMPLE",)),
    ("TONE", ["CUT", "BITS", "DRIVE", ""], "DUST in SAMPLE mode: filter, resolution, drive", ("DUST SAMPLE",), "+"),
    ("SLICE", ["MODE", "SOURCE", "PITCH", "SLICES"], "DUST in SLICE mode: the sound, its pitch, how many slices", ("DUST SLICE",)),
    ("PLAY", ["TRIG", "BACK", "DECAY", "TONE"], "DUST in SLICE mode: how slices play, backwards, length, filter", ("DUST SLICE",), "+"),
    ("KIT", ["MODE", "SOURCE", "VOLUME", "PITCH"], "DUST in KIT mode: the kit, then the volume and pitch of the last cell played", ("DUST KIT",)),
    ("PLAY", ["PLAY", "DECAY", "BACK", "TONE"], "DUST in KIT mode: how the cell plays and its length; backwards and filter for the whole kit", ("DUST KIT",), "+"),
    ("PAD", ["SOUND", "BRIGHT", "GRIT", "WIDTH"], "HALO: the DX7 voice, its brightness, grit and width", ("HALO",)),
    ("303", ["CUT", "RES", "ENV", "ACCENT"], "ACID: the filter, its resonance, its envelope, accents", ("ACID",)),
    ("FILTER", ["FILTER", "SAT", "TRACK", "MUFFLE"], "ACID: the filter (the 303's DIODE PURE ANALOG, or MINI MS20 SEM JUNO WASP), its saturation, key tracking, thickness", ("ACID",), "+"),
    ("WAVE", ["WAVE", "DRIVE", "PEDAL", "SLIDE"], "ACID: wave, distortion, its pedal, slide", ("ACID",)),
    ("SUB", ["SUB", "PW", "FM", "VOICES"], "ACID: the octave below, the square's width (or REESE's detune), bite, MONO or LEGATO", ("ACID",), "+"),
]

BUTTONS = [
    dict(key="HOME", pages=[
        ("TRACKS", ["LEVEL", "PAN", "LO CUT", "HI CUT"], "the chosen track's volume, position and filters; SELECT sets the tempo", None)],
         hold=("MENU", "0.7 s: the FM-1's menu (chapter Settings and troubleshooting). Tapped while another button is held: keeps its layer open (LOCK)")),
    dict(key="EDIT", pages=EDIT_ENGINE + [
        ("VOICE", ["VOICES", "GLIDE", "TYPE", "NOTE"], "DUST and HALO: POLY, MONO or LEGATO, the glide, which held note plays", ("DUST", "HALO")),
        ("TRIM", ["TRIM", "DETUNE", "", ""], "HALO, and DUST in SAMPLE mode: the sound's level and detune", ("HALO", "DUST SAMPLE"), "+"),
        ("TRIM", ["TRIM", "DETUNE", "START", ""], "DUST in SLICE and KIT modes: the sound's level and detune, the slice or cell on the first key", ("DUST SLICE", "DUST KIT"), "+"),
        ("TRIM", ["TRIM", "NOTE", "", ""], "ACID: the sound's level, which held note plays", ("ACID",)),
        ("SOUND", ["SOUND", "TUNE", "LOFI", "LEVEL"], "", ("PULSE",)),
        ("SOURCE", ["MODEL", "PITCH", "WAVE", "FM RAT"], "", ("PULSE",)),
        ("HIT", ["PUNCH", "SWEEP", "SNAP", "CLICK"], "", ("PULSE",), "+"),
        ("MIX", ["PAN", "VELO", "CHOKE", "FM"], "", ("PULSE",))],
         engine=("different on each track: on DUST, SAMPLE and TONE, SLICE and PLAY, or KIT and PLAY; on HALO, PAD; on ACID, 303 and FILTER, then WAVE and SUB",),
         drums=("SOUND → SOURCE · HIT → MIX", "the chosen sound: its settings and mix, then its source and attack"),
         hold=("ERASE", "+ a key: erases its notes; the knobs shift, lengthen or transpose the pattern; OCT− undoes, OCT+ redoes. On PULSE, + a black key: mute sounds")),
    dict(key="SEQ", pages=[
        ("GRID", ["SOUND", "STEP", "FORCE", "PROB"], "PULSE, and DUST in KIT mode: the grid, a row a sound", ("PULSE", "DUST KIT")),
        ("NOTES", ["STEP", "NOTE", "LEN", "FORCE"], "DUST, HALO, ACID: the piano roll; hold OCT+ to nudge, move, copy or delete the note", SYNTH),
        ("DECAY", ["STEP", "DECAY", "RATCH", "PROB"], "DUST, HALO, ACID: the same piano roll; the step's own decay, its repeats (below x1: a slide), its chance", SYNTH),
        ("PATTERN", ["LEN", "DIV", "SWING", "GATE"], "length, speed, swing, length of the notes", None),
        ("SWING", ["SOUND", "SWING", "", ""], "PULSE: one sound's own swing (AUTO: the pattern's)", ("PULSE",))],
         hold=("STEPS", "one key per step; SELECT or OCT− OCT+: the next 16 steps; a step held: the knobs set its note; no step held: NOTE, QUANT, GATE, LEN")),
    dict(key="FX", pages=[
        ("PUNCH", ["FILTER", "", "", ""], "the 27 punch-ins on the keys; KNOB 1: the track's filter; OCT− REV THROW, OCT+ ECHO THROW", None),
        ("SENDS", ["DIST", "CHORUS", "DELAY", "REVERB"], "the amount of distortion and the track's sends to the three shared effects", None),
        ("DIST", ["TYPE", "DIST", "TONE", "MIX"], "the track's distortion: TAPE, TUBE, AMP or FUZZ, its amount, tone and balance", None, "+"),
        ("CHORUS", ["TYPE", "RATE", "DEPTH", "TONE"], "the chorus the tracks share: WARM, WIDE, STRING or DETUNE (DETUNE has no rate)", None, "+"),
        ("DELAY", ["TIME", "FDBK", "TONE", "MIX"], "the delay the tracks share; past the longest time: ping-pong", None, "+"),
        ("REVERB", ["SIZE", "DAMP", "", ""], "the reverb the tracks share", None, "+"),
        ("TRANCE", ["MODE", "PAT", "RATE", "DEPTH"], "the trance gate: chops the track in rhythm", None),
        ("INSERT", ["TYPE", "DRIVE", "TONE", "LEVEL"], "the track's insert effect; KNOB 2 to 4 change with the effect", None),
        ("MIX", ["MIX", "", "", ""], "the insert's balance", None, "+")],
         hold=("PUNCH", "+ a key: a punch-in, from any page")),
    dict(key="ENV", pages=[
        ("ENV", ["ATK", "DEC", "SUS", "REL"], "DUST: the sound's envelope", ("DUST",)),
        ("ADSR", ["ATK", "DEC", "SUS", "REL"], "HALO: the sound's envelope", ("HALO",)),
        ("MOTION", ["MOTION", "VELO", "ADSR", ""], "HALO: the envelopes' speed, the response to how hard you play, the ADSR ON or OFF", ("HALO",)),
        ("ENV", ["DEC", "ACCDEC", "SOFT", "RANGE"], "ACID: the envelope's length, the accented notes', the soft attack, DEC's range", ("ACID",)),
        ("DEST", ["FILTER", "PITCH", "", "SYNC"], "DUST: what the envelope modulates (filter, pitch), and whether it follows the tempo", ("DUST",)),
        ("DEST", ["", "PITCH", "", ""], "HALO: the sound's pitch envelope", ("HALO",)),
        ("AMP", ["ATTACK", "DECAY", "CURVE", "BEND"], "", ("PULSE",))],
         drums=("AMP", "the chosen sound's envelope: ATTACK, DECAY, CURVE, BEND")),
    dict(key="LFO", pages=[
        ("LFO", ["RATE", "WAVE", "PHASE", "FADE"], "speed, wave, starting point, fade-in", SYNTH),
        ("SYNC", ["SYNC", "TRIG", "POL", ""], "tempo sync, retrigger, polarity", SYNTH),
        ("DEST", ["PITCH", "FILTER", "", "AMP"], "DUST: what the LFO modulates: pitch, filter, volume", ("DUST",)),
        ("DEST", ["PITCH", "FILTER", "GRIT", "AMP"], "HALO: what the LFO modulates: pitch, filter, grit, volume", ("HALO",)),
        ("DEST", ["", "FILTER", "", ""], "ACID: the LFO on the filter", ("ACID",)),
        ("FILTER", ["TONE", "RESO", "TYPE", "DRIVE"], "", ("PULSE",))],
         drums=("FILTER", "the chosen sound's filter: TONE, RESO, TYPE, DRIVE")),
    dict(key="SEL", pages=[
        ("SCALE", ["ROOT", "SCALE", "KEYS", "CHORD"], "key, scale, the keyboard in the scale, a chord per key", SYNTH),
        ("PITCH", ["PITCH", "STRUM", "SMOOTH", ""], "transpose, strummed chords, how chords lead into each other", SYNTH),
        ("OMNI", ["GROUP", "BANK", "AUTO", "GLISS"], "HALO: chord progressions on the black keys, what they do once let go (AUTO: HOLD, or the next chord every 1/2, 1, 2, 4 bars), how they slide (turn on: KNOB 1, or SEL held + OCT+)", ("HALO",)),
        ("SUS", ["SUS", "STRING", "LEVEL", "ACID"], "OMNI on: how long the white keys' notes last, what they do on a new chord, the chord's volume, ACID following", ("HALO OMNI",), "+"),
        ("USER", ["ROOT", "TYPE", "LOOP", "COPY"], "OMNI on: make your USER bank, choose the length AUTO plays", ("HALO OMNI",), "+"),
        ("GLISS", ["MODE", "RATE", "NOTCH", "SPREAD"], "OMNI on: the settings of the slide chosen on the OMNI page: one chord into the next (LINK), each struck (STRIKE), or linked only if the last black key is still down (LEGATO), its rate on the tempo's grid, its notches, its voices one after the other", ("HALO OMNI",)),
        ("STRUM", ["MODE", "TIME", "CURVE", "STRINGS"], "OMNI on: the black keys' chord strummed: the order of the strings (UP, DOWN, ALT, OUT, IN, BASS, RAND), the time from the first to the last (in ms or on the tempo), faster and faster or slower and slower, how many strings (4 to 8)", ("HALO OMNI",)),
        ("RHYTHM", ["RHYTHM", "RATE", "VELO", "HUMAN"], "OMNI on: the held chord strummed again in a rhythm, that rhythm's rate, the force rising or falling from string to string, how uneven it is", ("HALO OMNI",), "+"),
        ("SPLIT", ["SPLIT", "HOLD", "POINT", "FOLLOW"], "HALO: bass on the left, melody on the right (turn on: KNOB 1, or SEL held + OCT−)", ("HALO",)),
        ("BASS", ["DROP", "EPIC", "LEVEL", "ACID"], "SPLIT on: the bass's octave, the added fifth and octave, its volume, ACID following", ("HALO SPLIT",), "+"),
        ("KIT", ["KIT", "LEVEL", "REVERB", "PAN"], "", ("PULSE",)),
        ("TUNE", ["TUNE", "DECAY", "", ""], "", ("PULSE",))],
         drums=("KIT → TUNE", "the kit, then the pitch and length of all its sounds"),
         hold=("KEY", "a key chooses the root; the knobs: PITCH, SCALE, KEYS, CHORD")),
    dict(key="ARP", pages=[
        ("HARP", ["MODE", "RATE", "SIZE", "RHYTHM"], "OMNI on: the white keys' arpeggiator: movement, speed, number of notes, rhythm", ("HALO OMNI",)),
        ("MOVE", ["HOLD", "MOVE", "DOUBLE", "LOCK"], "OMNI on: hold, a shift each time round, doubled notes, lock to the tempo", ("HALO OMNI",), "+"),
        ("GATE", ["GATE", "SWING", "ACCENT", "VARY"], "OMNI on: length of the notes, swing, accents, amount of chance", ("HALO OMNI",)),
        ("SLIDE", ["SLIDE", "GLIDE", "", ""], "OMNI on: how many notes slide into the next, how long a slide takes", ("HALO OMNI",), "+"),
        ("RIFF", ["MODE", "RATE", "SIZE", "RHYTHM"], "ACID: its own arpeggiator, a bass line from one key or several: movement, speed, number of notes, rhythm", ("ACID",)),
        ("NOTES", ["NOTES", "GATE", "SWING", "HOLD"], "ACID: the notes played over a single key (OMNI: those of HALO's chord), their length, swing, hold", ("ACID",), "+"),
        ("ACCENT", ["ACCENT", "SLIDE", "OCT", "VARY"], "ACID: how often a note is accented, slides into the next, jumps an octave; amount of chance", ("ACID",)),
        ("PROB", ["PROB", "LOOP", "MOVE", "DICE"], "ACID: how many notes play, after how many steps the line comes back the same, a shift each time round, another line drawn", ("ACID",), "+"),
        ("ARP", ["MODE", "RATE", "OCT", "GATE"], "the arpeggio: movement, speed, octaves, length of the notes", ("DUST", "HALO")),
        ("SWING", ["SWING", "PROB", "HOLD", "ORDER"], "swing, probability, hold, order of the notes", ("DUST", "HALO")),
        ("ROLL", ["RATE", "", "", ""], "", ("PULSE",))],
         drums=("ROLL", "the repeats' speed (RATE); hold ARP and a key to repeat a sound"),
         hold=("ROLL", "+ a key: the note repeats in rhythm; KNOB 1: how fast (RATE)")),
    dict(key="GLO", pages=[
        ("MIX", ["DUST", "HALO", "ACID", "PULSE"], "one knob per track; PRESETS chooses LEVEL, PAN, FILTER, CHO, DLY or REV", None),
        ("MUTE", ["", "", "", ""], "mute or solo the tracks and PULSE's sounds, as with GLO held", None),
        ("TEMPO", ["BPM", "SWING", "CLICK", ""], "tempo, swing, metronome", None),
        ("MASTER", ["VINYL", "DUCK", "FILTER", ""], "vinyl effect, ducking, the DJ filter", None),
        ("DUCK", ["DUST", "HALO", "ACID", "LEN"], "ducking track by track, and its length", None, "+"),
        ("GLUE", ["GLUE", "TRACK", "GLUED", "REDUCE"], "the mix's compressor", None, "+"),
        ("COLOUR", ["TILT", "LOW", "DRIVE", "REDUCE"], "the mix's colour: lows or highs, bass, drive", None, "+"),
        ("TEXTURE", ["SRC", "LEVEL", "TONE", "MOVE"], "the bed of sound under the mix", None),
        ("RATE", ["RATE", "WHEN", "DUCK", ""], "its rhythm, when it plays, its ducking", None, "+")],
         hold=("MUTE", "black keys 1 to 4: mute a track; 5 to 8: solo it; 9: fill; 10: one-bar fill; 11: tap tempo; white keys: mute a PULSE sound; OCT+: MIDI LEARN")),
    dict(key="SAVE", pages=[
        ("CLIPS", ["", "", "", ""], "launch, copy and edit the clips (chapter Clips and the song); PRESETS: the other scenes", None),
        ("SONG", ["LINE", "PAT", "BARS", "LINES"], "the song, line by line: the line, its pattern, its length in bars, how many lines", None),
        ("PROJECT", ["SAVE", "NEW", "LOAD", ""], "save, create or reload the project", None),
        ("USER", ["SLOT", "LOAD", "ERASE", "SAVE"], "DUST, HALO, ACID: your 32 sounds: slot, load, erase, save", SYNTH),
        ("SCENES", ["SCENE", "LOAD", "ERASE", "SAVE"], "a whole scene (the four tracks): choose it, reload it, erase it, save what plays into it", None, "+"),
        ("TOOLS", ["CLEAR", "INIT", "", ""], "empty the clip, reset the sound", None)],
         hold=("PROJECT", "1 s: saves the project")),
]

# (page, knob): what else it is called there: PULSE's after the model of the chosen sound, OMNI's first while OMNI is off (its switch)
ALSO = {("SOURCE", "FM RAT"): ("COLOUR", "SPREAD", "BODY"), ("HIT", "PUNCH"): ("CLAPS",), ("HIT", "SWEEP"): ("SPREAD",),
        ("MIX", "FM"): ("NOISE", "RING", "WASH", "ROOM"), ("OMNI", "GROUP"): ("OMNI",)}

OTHERS = [("ALGORITHM", "turned: chooses the track"),
          ("PRESETS", "turned: the button's next or previous page; on the TRACKS screen: the sound, in the SOUNDS list; on NOTES: the zoom; on MIX: the row; on the CLIPS screen: the scenes"),
          ("SELECT", "turned: jumps to the next or previous name at the foot of the screen; on the TRACKS screen: the tempo"),
          ("KNOB 1–4", "the four values shown"),
          ("PLAY", "play and stop"), ("REC", "record; held 2 s: erases the track's clip; held + KNOB 1 and 2: what a take writes (WRITE), over the clip or in its place (PASS)", "+"),
          ("OCT− OCT+", "the keyboard's octave; on PULSE, held: soft or hard hits")]

T = dict(tap="TAPPED", hold="HELD", drums="ON PULSE", go="GET THERE", tapped="tapped", until="to", other="ENCODERS AND OTHER BUTTONS", at=": ")
WORDS = {}                                    # another language's texts, by the English (build.py --words; its T too)


def tr(s):
    return WORDS.get(s, s)


def _btn(key):
    return next(b for b in BUTTONS if b["key"] == key)


def shown(b, track, mode):
    """the button's pages on that track, in that mode (STATES), in the tabs' order"""
    return [p for p in b["pages"] if p[3] is None or track in p[3] or f"{track} {mode}" in p[3]]


def families(b, track, mode):
    """those pages, family by family (a family's first page hidden there: the next one begins it)"""
    fams, on = [], shown(b, track, mode)
    for p in b["pages"]:
        if p[4:] != ("+",):
            fams.append([])
        if p in on:
            fams[-1].append(p)
    return [f for f in fams if f]


def place(b, p):
    """a page's place among its button's on each of its tracks: {'ACID': '3/3'}, its family's; in a family of several, its own too: '1/3 · 2/2'
    ('': alone there). On DUST in the MODE that shows it, on HALO with its own keyboard on; without one, OMNI and SPLIT off"""
    at = {}
    for t in TRACKS:
        modes = [m for u, m in STATES if u == t]
        l = families(b, t, next((m for m in modes if m != "OFF" and f"{t} {m}" in (p[3] or ())), modes[0]))
        for i, f in enumerate(l):
            if p in f:
                own = f"{f.index(p) + 1}/{len(f)}" if len(f) > 1 else ""
                at[t] = " · ".join(x for x in (f"{i + 1}/{len(l)}" if len(l) > 1 else "", own) if x)
    return at


def _same(at):
    """the tracks of each place: [('3/5', ['DUST', 'HALO']), ('4/6', ['ACID'])]"""
    pos = {}
    for t in TRACKS:
        if t in at:
            pos.setdefault(at[t], []).append(t)
    return list(pos.items())


def where(key, page):
    """'4/11' or, where the tracks differ, 'DUST HALO 3/5 · ACID 4/6'"""
    b, at = _btn(key), {}
    for p in b["pages"]:
        if p[0] == page:
            at.update(place(b, p))
    pos = [(n, ts) for n, ts in _same(at) if n]
    return pos[0][0] if len(pos) == 1 else " · ".join(f"{' '.join(ts)} {n}" for n, ts in pos)


def path(key, page):
    L = T
    w = where(key, page) if page else ""
    tail = f" {L['until']} <b>{html.escape(page)}</b> <i>{w}</i>" if page else ""
    return f'<p class="path"><span class="pl">{L["go"]}</span><kbd>{key}</kbd> {L["tapped"]}{tail}</p>'


def _knobs(ks):
    ks = [k for k in ks if k]
    return f'<span class="kn">{" · ".join(html.escape(k) for k in ks)}</span>' if ks else ""


def card(b):
    L = T
    rows = []
    if b.get("engine"):
        rows.append(f'<li><b>1–2</b><i></i><em>{tr(b["engine"][0])}</em></li>')
    for p in b["pages"]:
        if p in EDIT_ENGINE or not p[2]:                 # (EDIT's first two: the line above; PULSE's own: the card's "drums" line)
            continue
        ps = _same(place(b, p))
        w = ps[0][0] if len(ps) == 1 else ""
        # several places: a line of its own under the page's text
        wh = "".join(f'<span class="wh">{", ".join(ts)}{L["at"]}{n}</span>' for n, ts in ps) if len(ps) > 1 else ""
        rows.append(f'<li><b>{html.escape(p[0])}</b><i>{w}</i>{_knobs(p[1])}<em>{html.escape(tr(p[2]))}{wh}</em></li>')
    out = [f'<div class="bcard"><div class="bh"><kbd>{b["key"]}</kbd></div>',
           f'<div class="bl">{L["tap"]}</div><ol>{"".join(rows)}</ol>']
    if b.get("drums"):
        out.append(f'<div class="bx"><span>{L["drums"]}</span> <b>{b["drums"][0]}</b> {html.escape(tr(b["drums"][1]))}</div>')
    if b.get("hold"):
        out.append(f'<div class="bx hold"><span>{L["hold"]}</span> <b>{b["hold"][0]}</b> {html.escape(tr(b["hold"][1]))}</div>')
    return "".join(out) + "</div>"


def map_html():
    cards = "".join(card(b) for b in BUTTONS)
    others = "".join(f"<li><kbd>{html.escape(k)}</kbd> {html.escape(tr(v))}</li>" for k, v in OTHERS)
    return (f'<div class="bmap">{cards}<div class="bcard other"><div class="bl">{T["other"]}</div>'
            f'<ul>{others}</ul></div></div>')


def index_html():
    """every knob label, A to Z, and where it is"""
    ent = {}                                                        # label: {(button, page, knob): its place on each track}
    for b in BUTTONS:
        for p in b["pages"]:
            for i, k in enumerate(p[1]):
                for n in (k, *ALSO.get((p[0], k), ())):
                    if n:
                        ent.setdefault(n, {}).setdefault((b["key"], p[0], i + 1), {}).update(place(b, p))
    rows = []
    for k, v in sorted(ent.items(), key=lambda e: e[0].lstrip("0123456789")):
        ls = []
        for (key, page, i), at in v.items():
            ps = _same(at)
            w = ", ".join(((" ".join(["/".join(ts), n])) if len(ps) > 1 or len(at) < 3 else n).strip() for n, ts in ps)    # (few tracks, or places: named)
            ls.append(f'<kbd>{key}</kbd> {html.escape(page)} {w} · K{i}')
        rows.append(f'<li><b>{html.escape(k)}</b> {" ; ".join(ls)}</li>')
    return f'<ul class="kindex">{"".join(rows)}</ul>'
