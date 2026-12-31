# LoVE

**A four-track groovebox firmware for the M-VAVE FM-1.** Free, open source, non-commercial. In beta.

<p>
<img src="docs/img/home.png" width="180" alt="The four tracks playing">
<img src="docs/img/halo.png" width="180" alt="HALO: ten chords on the black keys">
<img src="docs/img/acid.png" width="180" alt="ACID: the filter's curve">
<img src="docs/img/clips.png" width="180" alt="Clips and scenes">
</p>

| Track | What it plays |
|---|---|
| **DUST** | samples, your own sent from the web editor (it comes with a flute and a kit): one sound across the keys, a loop cut in slices, or a kit with a sound per key |
| **HALO** | pads, keys and basses with a six-operator FM synth and 160 DX7 sounds. Its OMNI mode puts chords on the black keys, with strumming, glides and an arpeggiator |
| **ACID** | a 303-style bass with eight filters, accent, slide, drive, and an arpeggiator that writes bass lines from one key |
| **PULSE** | 16 synthesized drum sounds and 10 kits |

And around them: a step sequencer with 16 clips per track, scenes, knob recording, effects you hold with a key, a master
section, and an editor that runs in your browser.

## Before you install

- **Back up your FM-1 first.** That file is your way back to the firmware you have now.
- **A new beta may not open the projects of the one before.** Record or finish what matters before you update.
- **LoVE has been tried on a newer FM-1 (chip `0xB36014`, logo under the screen).** It has not been tried on an older one, without
  that logo: its memory chip is another one. If yours is older, wait for a first report, or be ready to restore your backup.
- Installing any third-party firmware is at your own risk.

## Install

The steps, and how to go back, are in **[INSTALL.md](docs/INSTALL.md)**. In short, with
[M-Flasher](https://github.com/jvitkauskas/m-flasher) on Windows, macOS or Linux: back up, then install the `.fwsc` file
of the [latest release](https://github.com/Kuma303LoVE/LoVE/releases).

The manual: [docs/manual/en.md](docs/manual/en.md) (a PDF with each release).

## Test it with us

Fifteen minutes with an FM-1 are enough: **[TESTING.md](TESTING.md)** has three things to try, then
[tell us how it went](https://github.com/Kuma303LoVE/LoVE/issues/new/choose). A report that says "it all works" helps too.

## Your MIDI controller

[controllers](controllers/README.md) has a page and ready-made programs for the Arturia MiniLab 3. **Another controller? Make its page and
share it**: the [CC map](controllers/CC-MAP.md), a template and a form are there, and the firmware needs no change.

## Build

- Firmware: `EDITOR_E2E=0 INSTALLER_E2E=0 sh fw/build.sh toolchain/bin` (the compiler: `sh tools/toolchain.sh toolchain`) makes `build/fw/LoVE.fwsc` and the installer page.
- Tests: `make test`. The firmware on a PC, for screenshots: `make build/twin`, then `./build/twin <scene> <folder> - 1`.
- Web editor: `python3 tools/mkeditor.py web/editor.html`.
- LoVE playable in a web page: `python3 tools/mkplay.py build/love.wasm build/play.html --slots assets/play` (clang and wasm-ld 18).

## Credits and licences

LoVE is under the GPL-3.0 ([LICENSE](LICENSE)). It is a modified version, made in December 2026, of
[SLOOP 3](https://github.com/isod89/sloop3-fm1) (GPL-3.0). Its factory sounds' values come from
[SLOOP 2.8.5](https://github.com/isod89/sloop-fm1), whose first versions were built on
[Felucca](https://github.com/hugelton/Felucca) by Leo Kuroshita (Hügelton Instruments).

- **Drums**: the open-source LXR firmware (GPL-3.0, Sonic Potions and Erica Synths) through the FM-1 port Tack, modified. Its terms are in [engine/lxr](engine/lxr/NOTICE.md).
- **HALO's split keyboards** follow the behaviour of [OFFWORLD](https://github.com/swtdr34mz-afk/offworld) (MPL-2.0),
  [FoMni](https://github.com/charlesvestal/fm1-fomni) (GPL-3.0; its layout comes from Chordian, CC0) and
  [DRIFT](https://github.com/i-am-maxpower/drift-fm1) (GPL-3.0), written again for LoVE.
- **DX7 sounds**: where each one comes from is in [docs/PADS-DX7.md](docs/PADS-DX7.md).
- **[m-bootloader](https://github.com/jvitkauskas/m-bootloader)**, **[M-Flasher](https://github.com/jvitkauskas/m-flasher)**
  and the [pi32v2 toolchain](https://github.com/jvitkauskas/pi32v2-llvm) are by Julius Vitkauskas. LoVE contains none of their code.
- **Fonts**: [Barlow Condensed](https://github.com/jpt/barlow) and [Inter](https://github.com/rsms/inter), SIL Open Font License 1.1.
- **DUST's two sounds**, a flute and a kit: Fluid R3 GM (Frank Wen, MIT), Sonic Pi's samples (CC0) and a voice by CMU Flite: [docs/SOUNDS-DUST.md](docs/SOUNDS-DUST.md).
  The samples used by the tests are synthesized by `tools/mklovebank.py`.
  Those of the web page that plays LoVE: [assets/play](assets/play/CREDITS.txt).
- **The web editor's voice**: [eSpeak NG](https://github.com/espeak-ng/espeak-ng) 1.52.0 (GPL-3.0), its source untouched, with English and French only; built by `tools/voice/build.sh`.

LoVE is not made, approved or supported by M-VAVE, SLOOP, Erica Synths, Sonic Potions, Yamaha or Arturia. Product names belong to their owners.
