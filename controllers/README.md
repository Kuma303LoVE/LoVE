# Controllers

Ready-made pages to play LoVE from a MIDI controller: what each knob, fader and pad does, with program files to load when
the controller has them.

| Controller | Page | Programs |
|---|---|---|
| Arturia MiniLab 3 | [minilab3](minilab3/README.md) | 5 files for MIDI Control Center |

**Yours is not in the list? Make its page and share it.** Any controller that sends CCs and notes can have one, and
nothing changes in the firmware: a setting has the same CC whatever sends it.

## Make a page

1. **Look at the [CC map](CC-MAP.md).** Each track has its channel (11 DUST, 12 HALO, 13 ACID, 14 PULSE), each setting its CC.
   Pads go on channel 15: punch-ins, clips, scenes and chords.
2. **Set up your controller** with its maker's software. The simplest is one program per track, plus a MAIN one for the mix.
   Knobs: absolute values, 0 to 127. Leave the keyboard on channel 1.
3. **Try it on the FM-1.** The screen names what you turn. If nothing moves, hold HOME, go to MIDI and look at GOT:
   it shows the channel and the number the FM-1 received.
4. **Save the program files** from the maker's software, if it can.

Good first choices, as on the MiniLab 3: BRIGHT, MOTION and WIDTH for HALO; CUT, RES, ENV and ACCENT for ACID; the
effect sends (CC 93, 94, 91) at the same place in every program.

## Share it

**The easy way:** [fill in the form](https://github.com/Kuma303LoVE/LoVE/issues/new?template=controller.yml). Write what each
knob, fader and pad sends, and attach your program files in a ZIP. We turn it into a page.

**With a pull request:**

1. Copy [template/sheet.json](template/sheet.json) to `controllers/your-controller/sheet.json`, and put your program files beside it.
2. Fill it in: `["NAME", number]` for each knob, fader and pad. Programs are named MAIN, DUST, HALO, ACID or PULSE. Remove what your controller doesn't have.
3. Run `python3 docs/manual/sheets.py` (Python alone, nothing to install). It checks the sheet and writes the page.
4. Add your controller to the table above.

Share only files you made yourself, and look inside them first: some software writes a user name or a serial number there.
What you share here is under the project's licence, the GPL-3.0.
