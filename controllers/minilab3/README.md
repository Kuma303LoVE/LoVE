# Arturia MiniLab 3

<!-- written by docs/manual/sheets.py from sheet.json: change that one -->

## Set it up

1. Plug the MiniLab 3's **DIN MIDI** out into the FM-1's **TRS MIDI** in (5-pin DIN to TRS mini-jack cable, type A).
2. In **MIDI Control Center** (Arturia, free), import the 5 `.minilab3` files, then store them in User slots 1 to 5: MAIN, DUST, HALO, ACID, PULSE.
3. Leave the MiniLab's keyboard on **channel 1**. Nothing to set on the FM-1.

## Good to know

Change program and touch a control: the FM-1 goes to the track, and so does the keyboard. The screen names what you turn. A value starts from where it stands, with no jump. Already at its end? Turn the other way.

**The big encoder** jumps from name to name at the foot of the screen, as SELECT does. With Shift, it goes to the button's next or previous page (on HOME: the track's sounds), as PRESETS does. **Shift + pad 2** goes from pads A to pads B, and back. **Shift + STOP, PLAY or REC** presses the FM-1's own buttons.

## The programs

Under each name: the CC of a knob or a fader, the note of a pad.

### MAIN

Mix the four tracks, play the punch-ins. File: [LoVE-MAIN.minilab3](LoVE-MAIN.minilab3)

| Knobs, channel 1 | DUST LO CUT | HALO LO CUT | ACID RES | PULSE LO CUT | DUST HI CUT | HALO HI CUT | ACID CUT | PULSE HI CUT |
|---|---|---|---|---|---|---|---|---|
|  | 24 | 25 | 26 | 27 | 28 | 29 | 30 | 31 |

| Faders, channel 1 | DUST | HALO | ACID | PULSE |
|---|---|---|---|---|
|  | 20 | 21 | 22 | 23 |

| PADS A, channel 15 | STUT | REV | STOP | LP | HP | GATE | ECHO | FREEZ |
|---|---|---|---|---|---|---|---|---|
|  | 60 | 62 | 64 | 67 | 69 | 76 | 77 | 70 |

| PADS B, channel 15 | 1/4 | 1/8 | 1/16 | 1/32 | HALF | -LOW | CRUSH | FLANG |
|---|---|---|---|---|---|---|---|---|
|  | 53 | 55 | 57 | 59 | 65 | 54 | 72 | 66 |

### DUST

Sampler: the faders follow the MODE. File: [LoVE-DUST.minilab3](LoVE-DUST.minilab3)

| Knobs, channel 11 | BITS | RATE | LPF | INSERT MIX | DIST | CHORUS | DELAY | REVERB |
|---|---|---|---|---|---|---|---|---|
|  | 89 | 90 | 102 | 103 | 87 | 93 | 94 | 91 |

| Faders, channel 11 | ATK / PITCH / VOL | DEC / DECAY / PITCH | SUS / TONE / DECAY | REL / START / TONE |
|---|---|---|---|---|
|  | 15 | 16 | 17 | 18 |

| PADS A, channel 11 | CELL 1 | CELL 2 | CELL 3 | CELL 4 | CELL 5 | CELL 6 | CELL 7 | CELL 8 |
|---|---|---|---|---|---|---|---|---|
|  | 60 | 61 | 62 | 63 | 64 | 65 | 66 | 67 |

| PADS B, channel 11 | CELL 9 | CELL 10 | CELL 11 | CELL 12 | CELL 13 | CELL 14 | CELL 15 | CELL 16 |
|---|---|---|---|---|---|---|---|---|
|  | 68 | 69 | 70 | 71 | 72 | 73 | 74 | 75 |

The three names under each fader are for SAMPLE, SLICE and KIT mode, in that order. In KIT, the fader sets the last cell played.

### HALO

Pads: a chord on each pad. File: [LoVE-HALO.minilab3](LoVE-HALO.minilab3)

| Knobs, channel 12 | BRIGHT | MOTION | WIDTH | LFO RATE | HI CUT | CHORUS | DELAY | REVERB |
|---|---|---|---|---|---|---|---|---|
|  | 41 | 43 | 45 | 55 | 19 | 93 | 94 | 91 |

| Faders, channel 12 | ATK | DEC | SUS | REL |
|---|---|---|---|---|
|  | 108 | 109 | 110 | 50 |

| PADS A, channel 15 | CHORD 1 | CHORD 2 | CHORD 3 | CHORD 4 | CHORD 5 | CHORD 6 | CHORD 7 | CHORD 8 |
|---|---|---|---|---|---|---|---|---|
|  | 112 | 113 | 114 | 115 | 116 | 117 | 118 | 119 |

| PADS B, channel 15 | OMNI | SPLIT | HOLD | MINOR / DROP | 7TH / EPIC | AUTO / FOLLOW | ARP | ACID |
|---|---|---|---|---|---|---|---|---|
|  | 120 | 121 | 122 | 123 | 124 | 125 | 126 | 127 |

Pads B: OMNI or SPLIT turns that keyboard on, the same pad again turns it off. Where a pad has two names, the first is on OMNI, the second on SPLIT; MINOR and 7TH act while the pad is held. **On OMNI**, the black keys play the chords and the white keys the notes of the chord: progression A on the first octave, B on the second, whose last black key is the surprise. Pads A play the same chords: 1 to 4 progression A, 5 to 8 progression B. **On SPLIT**, the bass is on the left, the melody on the right: hold SEL on the FM-1 and press a key of the controller to split there.

### ACID

303 bass. File: [LoVE-ACID.minilab3](LoVE-ACID.minilab3)

| Knobs, channel 13 | CUT | RES | ENV | ACCENT | DRIVE | CHORUS | DELAY | REVERB |
|---|---|---|---|---|---|---|---|---|
|  | 39 | 40 | 41 | 43 | 45 | 93 | 94 | 91 |

| Faders, channel 13 | DEC | ACCDEC | SLIDE | SUB |
|---|---|---|---|---|
|  | 42 | 48 | 46 | 108 |

| PADS A, channel 15 | CLIP 1 | CLIP 2 | CLIP 3 | CLIP 4 | CLIP 5 | CLIP 6 | CLIP 7 | CLIP 8 |
|---|---|---|---|---|---|---|---|---|
|  | 32 | 33 | 34 | 35 | 36 | 37 | 38 | 39 |

| PADS B, channel 15 | CLIP 9 | CLIP 10 | CLIP 11 | CLIP 12 | CLIP 13 | CLIP 14 | CLIP 15 | CLIP 16 |
|---|---|---|---|---|---|---|---|---|
|  | 40 | 41 | 42 | 43 | 44 | 45 | 46 | 47 |

### PULSE

Drums: a column for each group. File: [LoVE-PULSE.minilab3](LoVE-PULSE.minilab3)

| Knobs, channel 14 | KICKS DECAY | SNARES DECAY | CYMB DECAY | OTHER DECAY | KICKS TONE | SNARES TONE | CYMB TONE | OTHER TONE |
|---|---|---|---|---|---|---|---|---|
|  | 33 | 34 | 35 | 36 | 116 | 117 | 118 | 119 |

| Faders, channel 14 | KICKS | SNARES | CYMB | OTHER |
|---|---|---|---|---|
|  | 15 | 16 | 17 | 18 |

| PADS A, channel 14 | KICK | KICK2 | SNARE | CLAP | HAT | OPEN | PEDAL | RIM |
|---|---|---|---|---|---|---|---|---|
|  | 36 | 37 | 38 | 39 | 40 | 41 | 42 | 43 |

| PADS B, channel 14 | SNR2 | TOML | TOMH | CRASH | RIDE | SHAKE | CONGA | BELL |
|---|---|---|---|---|---|---|---|---|
|  | 44 | 45 | 46 | 47 | 48 | 49 | 50 | 51 |

Anything else: [the CC map](../CC-MAP.md). A page for another controller: [how to make one](../README.md).
