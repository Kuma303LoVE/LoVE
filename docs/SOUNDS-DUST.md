# The sounds DUST comes with

At its first start, LoVE puts two sounds in the first free slots of your samples: they are yours from then on, to play, rename, write over or erase. Erased, they do not come back, and your own samples are never moved nor touched: a sound there is no room for is left out.

| Slot | What it is | Room |
|---|---|---|
| **SHAKU** | a Japanese flute (shakuhachi), one note, for DUST's SAMPLE mode | 68 KB |
| **OBJECT** | a kit of 16: kick, snare, a voice saying "love", a door, a till, a printer, a phone, a bell, a crow, a riser..., for its KIT mode | 200 KB |

In the firmware they take 35 KB: `app/starter.c` reads them, `tools/mkstarter.c` writes them.

## Where they come from

All of them were cut, filtered, pitched or given some room for LoVE.

- **The flute**: the shakuhachi of the Fluid R3 GM soundfont, by Frank Wen, under the MIT licence:

  > Copyright (c) 2000-2002, 2008 Frank Wen
  >
  > Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
  >
  > The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
  >
  > THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

- **The drums and the objects**: the samples of [Sonic Pi](https://github.com/sonic-pi-net/sonic-pi/blob/dev/etc/samples/README.md), taken from freesound.org, public domain (CC0).
- **The voice**: made with [CMU Flite](https://github.com/festvox/flite), Carnegie Mellon University, copyright (c) 1999-2017 (a licence of the BSD kind).
- **The riser**: made for LoVE.
