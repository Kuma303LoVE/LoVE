// SPDX-License-Identifier: GPL-3.0-only
// The web page's panel held against the firmware: every page of every button, on every track and in each of its modes, then each button held,
// the menu, a step, a clip, REC: each knob the screen names must have its text (web/play.tips.txt), and each text a knob.
//   node tests/play_tips_test.js OUT.wasm OUT.html [-v]        (both from tools/mkplay.py)
const fs = require('fs'), [, , W, H, V] = process.argv;
const TIPS = JSON.parse(/const TIPS = (.*), ROWS/.exec(fs.readFileSync(H, 'utf8'))[1]);
const x = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(W)), {}).exports;
new Uint8Array(x.memory.buffer, x.web_flash(), 0x100000).fill(255);
new Uint8Array(x.memory.buffer, x.web_flash()).set(fs.readFileSync('assets/samples-none.bin'), x.web_bank());
x.web_pot(800); x.web_start();
const run = n => { for (let i = 0; i < n; i++) x.web_half(); }, B = { 'OCT-': 0, 'OCT+': 1, FX: 2, SEL: 3, ENV: 4, LFO: 5, EDIT: 6, GLO: 7, HOME: 8, SAVE: 9, ARP: 10, SEQ: 11, PLAY: 12, REC: 13 };
const info = () => { let s = '', a = x.web_info(); const b = new Uint8Array(x.memory.buffer); while (b[a]) s += String.fromCharCode(b[a++]); return s; };
const down = b => { x.web_press(B[b] ?? b, 1); run(8); }, up = b => { x.web_press(B[b] ?? b, 0); run(8); }, tap = b => { down(b); up(b); }, turn = (e, d) => { x.web_turn(e, d); run(8); };
const seen = new Set(), used = new Set(), bad = []; let n = 0;
function see(want) {
  const s = info(); if (seen.has(s)) return s; seen.add(s); n++; if (V) console.log(s);
  const [pg, t, m, ...r] = s.split('|'), from = [`${t} ${m}:${pg}`, `${t}:${pg}`, pg, `${t} ${m}:*`, `${t}:*`, '*'];
  if (want && pg !== want) bad.push(`${want} expected: ${s}`);
  for (const l of r.slice(1, 5)) if (l && l !== '--') { const k = from.slice(0, 3).find(k => TIPS[k]?.k[l]); if (k) used.add(k + '/' + l); else bad.push(`no text: ${t} ${m} ${pg} ${l}`); }
  for (const l of ['PRESETS', 'ALGORITHM', 'SELECT', 'OCT', 'KEYS']) { if (l === 'PRESETS' && r[9] === 'P' && !from.some(k => /^(ROW|SCENES|GRID ZOOM) /.test(TIPS[k]?.c[l] || ''))) continue; const k = from.find(k => TIPS[k]?.c[l]); if (k) used.add(k + '/' + l); else bad.push(`no text: ${t} ${m} ${pg} ${l}`); }
  return s;
}
const turns = () => info().split('|')[12] === 'P', fams = f => { for (let i = 0; i < 12; i++) turn(0, -1); for (let i = 0; i < 10; i++) { f(); turn(0, 1); } };
// (a family's pages: PRESETS, all the way back, then on)
const family = f => { for (let i = 0; i < 6; i++) turn(6, -1); for (let i = 0; i < 6; i++) { f(); turn(6, 1); } }, first = () => { for (let i = 0; i < 12; i++) turn(0, -1); for (let i = 0; i < 6; i++) turn(6, -1); };
const pages = b => { tap(b); fams(() => family(() => { const s = see(); if (s.split('|')[0] === 'INSERT') for (let k = 0; k < 9; k++) { turn(2, 1); see(); } })); };
const held = () => { for (const b of ['FX', 'SEL', 'ARP', 'EDIT', 'GLO', 'SAVE', 'SEQ']) { tap('HOME'); down(b); turn(2, 1); see('+' + b); up(b); }
  tap('HOME'); down('SEQ'); down(16); see('STEP'); up(16); up('SEQ'); };
run(1200);
const track = t => { tap('HOME'); for (let i = 0; i < 4; i++) turn(1, -1); for (let i = 0; i < t; i++) turn(1, 1); see('TRACKS'); };
const all = () => { for (const b of ['EDIT', 'SEQ', 'FX', 'ENV', 'LFO', 'SEL', 'ARP', 'GLO', 'SAVE']) { tap('HOME'); pages(b); if (b === 'SAVE') { tap('HOME'); tap('SAVE'); see('CLIPS'); } } held(); };
track(0); for (let i = 0; i < 3; i++) { tap('HOME'); tap('EDIT'); first(); turn(2, i ? 1 : -4); all(); }
track(1); all(); down('SEL'); tap('OCT+'); up('SEL'); all(); down('SEL'); tap('OCT+'); tap('OCT-'); up('SEL'); all(); down('SEL'); tap('OCT-'); up('SEL');
track(2); all(); track(3); all();
// PULSE's 16 sounds, SOURCE's knobs by the MODEL chosen, HIT and MIX with it
tap('EDIT'); for (let i = 0; i < 16; i++) { first(); see('SOUND'); turn(0, 1); for (let w = 0; w < 9; w++) { turn(4, 1); see('SOURCE'); turn(6, 1); see('HIT'); turn(6, -1); turn(0, -1); turn(6, 1); see('MIX'); turn(6, -1); turn(0, 1); } first(); turn(2, 1); }
for (const t of [0, 1, 2, 3]) { track(t); tap('SEQ'); for (let i = 0; i < 4; i++) turn(0, -1); down('OCT+'); run(90); for (let i = 0; i < 6; i++) { see('SHEET'); turn(2, i < 1 ? -5 : 1); } up('OCT+'); see('SHEET'); tap('OCT-'); }
track(1); tap('HOME'); turn(6, 1); see('SOUNDS'); for (let i = 0; i < 9; i++) { turn(2, 1); see(); } turn(5, 1); see(); for (let i = 0; i < 9; i++) { turn(2, -1); see(); }
tap('SAVE'); first(); turn(0, 1); turn(5, 2); see('SONG'); tap('SAVE'); down(14); run(90); turn(3, 1); see('CLIP HELD'); up(14);
tap('HOME'); down('HOME'); run(140); up('HOME'); fams(() => family(() => see('MENU'))); tap('HOME');
tap('HOME'); tap('REC'); see('REC READY'); tap('REC');
tap('FX'); first(); turn(0, 1); for (let i = 0; i < 6; i++) turn(6, -1); turn(6, 1); turn(6, 1); for (let i = 0; i < 24; i++) { turn(2, 1); see('DELAY'); }
// (not reached here: shown by an empty project alone, by the ear's favourites, or no knob's)
const BY_HAND = /^(\*\/MASTER|TAKE\/|REC READY\/MODE)/;
for (const k in TIPS) if (!/BUTTONS/.test(k)) for (const g of ['k', 'c']) for (const l in TIPS[k][g]) if (!used.has(k + '/' + l) && !BY_HAND.test(k + '/' + l)) bad.push(`a text no page shows: ${k} ${l}`);
console.log([...new Set(bad)].join('\n')); console.log(`${n} screens, ${new Set(bad).size} wrong`); process.exit(bad.length ? 1 : 0);
