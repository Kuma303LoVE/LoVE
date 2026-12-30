// SPDX-License-Identifier: GPL-3.0-only
// The web page's first moves, made on the firmware itself: from web_moves on, each touch the page asks for (web/play.tmpl.html, move) does what the page waits for.
//   node tests/play_moves_test.js OUT.wasm        (from tools/mkplay.py)
const fs = require('fs'), x = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2])), {}).exports;
new Uint8Array(x.memory.buffer, x.web_flash(), 0x100000).fill(255);
new Uint8Array(x.memory.buffer, x.web_flash()).set(fs.readFileSync('assets/samples-none.bin'), x.web_bank());
let bad = 0; const ok = (c, m) => { console.log((c ? 'ok    ' : 'WRONG ') + m); bad += !c; };
const run = n => { for (let i = 0; i < n; i++) x.web_half(); }, tap = b => { x.web_press(b, 1); run(8); x.web_press(b, 0); run(60); }, turn = (e, d) => { x.web_turn(e, d); run(60); };
const page = () => { let s = '', a = x.web_info(); const b = new Uint8Array(x.memory.buffer); while (b[a]) s += String.fromCharCode(b[a++]); return s.split('|')[0]; };
const st = () => { const [track, play, , , , , , omni, chord, harp, follow] = new Uint8Array(x.memory.buffer, x.web_state(), 11); return { track, play, omni, chord, harp, follow }; };
x.web_pot(800); x.web_start(); run(1200); x.web_moves(1); run(200);
let s = st(); ok(s.track === 1 && s.play && s.omni && !s.chord && !s.harp && !s.follow, 'the start: HALO, OMNI, PLAY, nothing held, HARP off, ACID free');
[1, 3, 5, 8, 10, 13, 15, 17, 20, 22].forEach((k, i) => { tap(14 + k); if (st().chord !== i + 1) ok(0, 'the black key ' + (i + 1)); }); run(200); ok(st().chord === 10, 'ten black keys, ten chords, the last one kept');
tap(10); ok(page() === 'HARP', 'ARP opens HARP'); turn(2, 1); ok(st().harp === 1, 'KNOB 1: HARP on');
tap(14 + 7); run(200); ok(st().harp === 2, 'a white key: a pattern, kept'); tap(15); ok(st().harp === 2 && st().chord === 1, 'another chord under it');
x.web_moves(2); tap(3); ok(page() === 'OMNI 2', 'SEL opens OMNI 2'); turn(5, 1); ok(st().follow === 1, 'KNOB 4: ACID on FOLLOW'); turn(5, 1); ok(st().follow === 2, 'KNOB 4 again: ROOT');
tap(12); s = st(); ok(!s.play && !s.chord && s.harp === 1, 'STOP: the chord and the pattern end'); tap(12); tap(21); ok(st().play && st().harp === 2, 'PLAY again, a white key: a pattern');
tap(13); ok(new Uint8Array(x.memory.buffer, x.web_state(), 11)[2] === 1, 'REC takes it into the clip');
process.exit(bad ? 1 : 0);
