/* SPDX-License-Identifier: GPL-3.0-only
 * LoVE's web editor (web/editor.html, built by tools/mkeditor.py from web/src/): the FM-1 over USB MIDI, the
 * protocol of app/edproto.h (SysEx F0 7D 53 33 cmd, 8-to-7 bytes, F7). Written for this project.
 * core: the words, the frames, one request at a time, the device's state, the controls (knobs, faders, pads),
 * MIDI learn, the log. */
const T = { en: {} };   /* (another language: tools/mkeditor.py --words) */
const words = en => Object.assign(T.en, en);
let lang = 'en';
const L = k => (T[lang][k] !== undefined ? T[lang][k] : T.en[k] !== undefined ? T.en[k] : k);
const $ = id => document.getElementById(id);
const log = (t, c) => { const d = document.createElement('div'); d.textContent = t; if (c) d.className = c; $('log').appendChild(d); $('log').scrollTop = 1e9; };
words({
  editor: 'editor', connect: 'Connect', connected: 'Connected', fw: 'LoVE', noport: 'No FM-1 MIDI port ("LoVE FM-1"). Ports seen: ', nomidi: 'This browser has no Web MIDI: use Chrome, Edge or Opera on a computer (not Safari, not an iPhone or iPad).',
  found: 'Connected: LoVE ', oldfw: 'this page and this FM-1 are not of the same version of LoVE. Install the firmware and the page of the same beta.',
  err: ['', 'bad request', 'busy (a save under way): again in a moment', 'nothing there', 'check failed', 'not a LoVE file', 'flash error', 'no room that long in the sample memory'],
  bad: 'Refused: ', timeout: 'no answer', viewAll: 'view: everything', viewSimple: 'view: essentials', full: 'full screen', fullOff: 'exit full screen',
  tnames: ['DUST', 'HALO', 'ACID'], drums: 'PULSE', pat: 'pattern ', open: 'Open', yes: 'yes', no: 'no',
  unlock: 'Locked: hold to unlock', off: 'OFF', on: 'ON',
  tab_live: 'LIVE', tab_sound: 'Sound', tab_seq: 'Sequencer', tab_mixer: 'Mixer', tab_song: 'Song', tab_library: 'Library', tab_samples: 'Samples',
  tab_kits: 'Drum kit', tab_fm6: 'DX7 banks', tab_projects: 'Projects', tab_settings: 'Settings',
  learnHint: 'MIDI learn: tap a control of the page, then move a knob or press a pad on your controller. Right-click a control: forget it.', learned: 'Learned: ', learnWait: 'now move a knob or press a pad on the controller…',
  midiInOff: 'MIDI IN is OFF on the FM-1: the pads and the ▶ of this page play nothing there (Settings, MIDI IN).'
});
/* ---------------------------------------------------------------- frames and requests */
function frame(cmd, raw) {
  const o = [0xF0, 0x7D, 0x53, 0x33, cmd]; let acc = 0, bits = 0;
  for (const b of raw) { acc |= b << bits; bits += 8; while (bits >= 7) { o.push(acc & 127); acc >>= 7; bits -= 7; } }
  if (bits) o.push(acc & 127); o.push(0xF7); return o;
}
function unpack(d) { const o = []; let acc = 0, bits = 0; for (const b of d) { acc |= (b & 127) << bits; bits += 7; if (bits >= 8) { o.push(acc & 255); acc >>= 8; bits -= 8; } } return o; }
const u16 = (a, i) => a[i] | a[i + 1] << 8, i16 = (a, i) => (u16(a, i) << 16) >> 16, u32 = (a, i) => (a[i] | a[i + 1] << 8 | a[i + 2] << 16 | a[i + 3] << 24) >>> 0;
const w16 = v => [v & 255, v >> 8 & 255], w32 = v => [v & 255, v >> 8 & 255, v >> 16 & 255, v >>> 24];
/* the text at i, n bytes at most, up to a 0: UTF-8, as the firmware's words are ("·"); a character cut at the end left out */
const utf8 = new TextDecoder(), str = (a, i, n) => { let k = 0; while (k < n && a[i + k]) k++; return utf8.decode(Uint8Array.from(a.slice(i, i + k))).replace(/\uFFFD+$/, ''); };
const clamp = (v, a, b) => v < a ? a : v > b ? b : v;
function crc32(d) { let c = 0xFFFFFFFF; for (const b of d) { c ^= b; for (let k = 0; k < 8; k++) c = c & 1 ? (c >>> 1) ^ 0xEDB88320 : c >>> 1; } return (c ^ 0xFFFFFFFF) >>> 0; }
const PROTO = 3;                                      /* what this page speaks (app/edproto.h): the firmware's own, or none */
const ED = { INFO: 1, SOUND: 2, SET: 3, DESC: 4, READ: 5, WBEGIN: 6, WDATA: 7, WEND: 8, LOAD: 9, PATTERN: 10, SAMPLE: 13, BANK: 14, LIVE: 15, NOTES: 16, LOCKS: 17,
  SONG: 18, HOME: 19, NAMES: 20 };
let out = null, inp = null, waiting = null, queue = Promise.resolve();
function onMsg(e) {
  const d = e.data; if (d.length < 6 || d[0] !== 0xF0 || d[1] !== 0x7D || d[2] !== 0x53 || d[3] !== 0x33) return;
  const w = waiting; waiting = null; if (w && w(d[4], unpack(d.slice(5, d.length - 1))) === false) waiting = w;   /* (a late answer to a request given up: not this one's) */
}
/* one request at a time: its answer (the same command), or an error */
let ask = function (cmd, raw = []) {
  const p = queue.then(() => new Promise((res, rej) => {
    if (!out) { rej(new Error(L('timeout'))); return; }
    const t = setTimeout(() => { waiting = null; rej(new Error(L('timeout'))); }, 3000);
    waiting = (c, b) => { if (c !== 0 && c !== cmd) return false; clearTimeout(t); if (c === 0) rej(new Error(L('err')[b[0]] || ('code ' + b[0]))); else res(b); };
    out.send(frame(cmd, raw));
  }));
  queue = p.catch(() => {});
  return p;
};
const fail = e => log(L('bad') + (e && e.message || e), 'bad');
/* ---------------------------------------------------------------- the device */
const NTRK = 4, SHOWN = [0, 1, 2, 3], DRUM_T = 3;                  /* the 4 tracks: DUST HALO ACID PULSE */
const TCOL = ['var(--t1)', 'var(--t2)', 'var(--t3)', 'var(--t4)'];
/* the page's neutrals are pastels of the track it shows, of 32: the surfaces by the steps of the FM-1's screen (app/ui.c
 * ui_tint), over black; the texts lighter than there, small as they are on a page: label and second over black, value and ink over white; soft = what is
 * filled. tools/chartecheck.py measures them (WCAG: 7 to 1, the faintest 4.5). White itself: the knob being turned */
const THEX = ['#33A0FF', '#9152FF', '#F05CFF', '#FFA24A'], ROSE = '#FF4FB0', REDC = '#FF2A3D', REDT = '#FF7A86';
const STEP = { soft: 22, tile: 3, key: 7, lit: 15, line: 4, label: 25, second: 31, value: 13, ink: 9 };
const mixc = (a, b, k) => '#' + [1, 3, 5].map(i => { const x = parseInt(a.substr(i, 2), 16), y = parseInt(b.substr(i, 2), 16); return Math.round(x + (y - x) * k / 32).toString(16).padStart(2, '0'); }).join('');
const tintOf = {};
function tints(c) {
  if (tintOf[c]) return tintOf[c];
  const p = mixc('#ffffff', c, STEP.soft), o = { acc: c, soft: p };
  for (const k of ['tile', 'key', 'lit', 'line', 'label', 'second']) o[k] = mixc('#000000', p, STEP[k]);
  for (const k of ['value', 'ink']) o[k] = mixc('#ffffff', c, STEP[k]);
  return tintOf[c] = o;
}
function wear(e, c) { const o = tints(c); for (const k in o) e.style.setProperty('--' + k, o[k]); return e; }   /* an element, and what is in it, in a track's colours */
/* the colours tell whose a thing is: what serves the four tracks (the bar, the tabs, the tools, the mix, the settings) keeps one, COMMON,
 * whatever the track; what is a track's own (its notes, its sound, its clips, a page of it alone) has that track's */
const COMMON = THEX[1];
function wearTrk(e, t) { wear(e, THEX[t]).style.color = 'var(--value)'; return e; }   /* a part of a page, its plain text too (it takes the page's otherwise) */
const trkName = t => t === DRUM_T ? L('drums') : L('tnames')[t];
const ENGINES = ['FM6', 'DRUM', 'SAMPLE', 'SLICE', 'ACID'];   /* (engine.h ENG_*, in order) */
const trkOfEng = e => [1, 3, 0, 0, 2][e] ?? 0;               /* the track that plays it (fw/main.c trk_takes) */
const PADS = ['KICK', 'KICK2', 'SNARE', 'CLAP', 'HAT', 'OPEN', 'PEDAL', 'RIM', 'SNR 2', 'TOM L', 'TOM H', 'CRASH', 'RIDE', 'SHAKE', 'CONGA', 'BELL'];
const GM_PAD = [36, 35, 38, 39, 42, 46, 44, 37, 40, 41, 48, 49, 51, 70, 63, 56];
const BTN = { OCTD: 0, OCTU: 1, FX: 2, SEL: 3, ENV: 4, LFO: 5, EDIT: 6, GLO: 7, HOME: 8, SAVE: 9, ARP: 10, SEQ: 11, PLAY: 12, REC: 13 };
const ENC = { SELECT: 0, ALGORITHM: 1, K1: 2, K2: 3, K3: 4, K4: 5, PRESETS: 6 };
/* the FM-1's 27 keys F3..G5: which are white, the white index, a punch-in each (fw/main.c punch_of_key) */
const KEYS = []; { let w = 0; for (let k = 0; k < 27; k++) { const n = (53 + k) % 12, white = [0, 2, 4, 5, 7, 9, 11].includes(n); KEYS.push({ white, wi: white ? w++ : -1, note: 53 + k }); } }
const WHITE_KEY = KEYS.map((k, i) => k.white ? i : -1).filter(i => i >= 0);
const BLK_FX = [0, 16, 0, 17, 0, 18, 0, 0, 19, 0, 20, 0, 0, 21, 0, 22, 0, 23, 0, 0, 24, 0, 25, 0, 0, 26, 0];
const FX_KEY = []; for (let k = 0; k < 27; k++) FX_KEY[KEYS[k].white ? KEYS[k].wi : BLK_FX[k]] = k;
const PUNCH = ['1/4', '1/8', '1/16', '1/32', 'STUT', 'REV', 'STOP', 'HALF', 'LP', 'HP', 'PHONE', 'CRUSH', 'ALIAS', 'GATE', 'ECHO', 'WOBBL', '-LOW', '-MID', '-HIGH', 'RWND', 'OCT+', 'FLANG', 'PAN', 'FREEZ', '8T', 'MONO', 'FADE'];
const DIVS = ['1/32', '16T', '1/16', '8T', '1/8', '4T', '1/4', '1/2', '1BAR', '2BAR'];
let info = null;                                       /* INFO: protocol, a project saved, version */
let LV = null;                                         /* the LIVE state (ED_LIVE), refreshed ~6 times a second */
let curTrk = 0;                                        /* the track chosen on the FM-1 (its trk) */
function parseLive(b) {
  const o = b.slice(1), s = { op: b[0], playing: !!(o[0] & 1), rec: !!(o[0] & 2), armed: !!(o[0] & 4), song: !!(o[0] & 8), songRec: !!(o[0] & 16), fill: !!(o[0] & 32), countin: !!(o[0] & 64), aSong: !!(o[0] & 128),
    bpm: u16(o, 1) / 10, bar: u16(o, 3), beat: o[5], trk: o[6], models: o[7], used: o[8], cpu: o[9], peak: o[10], voices: o[11], master: o[12], punch: o[13],
    dust: o[14], duck: o[15], mfilt: o[16], swing: o[17], thr: o[18], msgGen: o[19], msgKind: o[20], msg: str(o, 21, 24), t: [] };
  for (let t = 0; t < NTRK; t++) { const q = 45 + 22 * t;
    s.t.push({ cur: o[q], next: o[q + 1], mute: o[q + 2], solo: o[q + 3], level: o[q + 4], pan: o[q + 5], cho: o[q + 6], dly: o[q + 7], rev: o[q + 8], filt: o[q + 9],
      eng: o[q + 10], preset: u16(o, q + 11), meter: o[q + 13], used: u16(o, q + 14), step: o[q + 16], steps: o[q + 17], div: o[q + 18], gate: o[q + 19], swing: o[q + 20], quant: o[q + 21] }); }
  s.pads = []; for (let i = 0; i < 16; i++) { const x = o[45 + 22 * NTRK + i]; s.pads.push({ tune: (x >> 4) - 8, dec: (x & 15) - 4 }); }
  { const g = 45 + 22 * NTRK + 17; s.tone = { glue: o[g], excl: o[g + 1], tilt: o[g + 2] - 100, low: o[g + 3] - 100, drive: o[g + 4], duck: [o[g + 5], o[g + 6], o[g + 7]], len: o[g + 8] }; }
  { const g = 45 + 22 * NTRK + 26; if (b[0] === 19) {                                      /* a PULSE cell (op 19): its 16 MODELs, each knob's name, value, max */
      s.cell = { lane: o[g], models: o.slice(g + 1, g + 17), k: [] };
      for (let f = 0; f < 22; f++) { const q = g + 17 + 8 * f, min = CELL_MIN[f] || 0; s.cell.k.push({ name: str(o, q, 6), v: min ? (o[q + 6] << 24) >> 24 : o[q + 6], min, max: o[q + 7] }); } } }
  s.pkit = o[45 + 22 * NTRK + 16] & 15; s.kitsUsed = o[45 + 22 * NTRK + 16] >> 4;       /* PULSE's kit: 0 INIT, 1..4 yours, 5.. the factory's */
  return s;
}
const CELL_MIN = { 16: -64, 18: -64, 21: -12 };        /* a PULSE cell's knobs that go below 0: PAN VELO LEVEL */
const liveHooks = [];                                  /* the pages drawn from the state */
let liveBusy = 0;                                      /* a transfer under way: no polling */
async function live(op = 0, a = 0, b = 0, c = 0) {
  if (!info) return null;
  const r = await ask(ED.LIVE, [op, a & 255, b & 255, c & 255]);
  LV = parseLive(r); curTrk = LV.t[LV.trk] ? LV.trk : curTrk;
  for (const h of liveHooks) try { h(LV); } catch (e) { console.error(e); }
  return LV;
}
const act = (op, a, b, c) => live(op, a, b, c).catch(fail);
/* the FM-1's panel from here: a button or a key down then up; a knob turned */
const btnDown = (b, on) => act(1, b, on ? 1 : 0);
const keyDown = (k, on) => act(2, k, on ? 1 : 0);
const turn = (e, d) => act(3, e, d & 255);
async function press(b, ms = 60) { await live(1, b, 1); await sleep(ms); await live(1, b, 0); }
async function layerKey(b, k) { await live(1, b, 1); await sleep(40); await live(2, k, 1); await sleep(50); await live(2, k, 0); await sleep(30); await live(1, b, 0); }
const sleep = ms => new Promise(r => setTimeout(r, ms));
/* notes to the FM-1 as MIDI: the synths on channels 1-4 (as shown), the drums on 10, by its DRUM MAP (setting 36: GM, or
 * PADS, 36 and up in the pads' order) */
function noteOut(t, n, vel, on) {
  if (!out) return; const ch = t === DRUM_T ? 9 : SHOWN.indexOf(t);
  const k = t !== DRUM_T ? n : HOME.r && HOME.r[32 + 4] === 1 ? 36 + (n & 15) : GM_PAD[n & 15];
  out.send(on ? [0x90 | ch, k & 127, clamp(vel, 1, 127)] : [0x80 | ch, k & 127, 0]);
}
function allNotesOff() { if (!out) return; for (let c = 0; c < 16; c++) out.send([0xB0 | c, 123, 0]); }
/* ---------------------------------------------------------------- the controls */
const learnable = {};                                  /* id -> { el, apply(v 0..127) } */
let learnMode = false, learnSel = null, learnMap = {};
try { learnMap = JSON.parse(localStorage.getItem('love.learn') || '{}'); } catch (e) { learnMap = {}; }
function learnReg(id, el, apply) {
  learnable[id] = { el, apply };
  el.addEventListener('pointerdown', ev => { if (!learnMode) return; ev.stopPropagation(); ev.preventDefault(); for (const k in learnable) learnable[k].el.classList.remove('learn'); learnSel = id; el.classList.add('learn'); log(id + ': ' + L('learnWait')); }, true);
  el.addEventListener('contextmenu', ev => { if (!learnMode) return; ev.preventDefault(); for (const k in learnMap) if (learnMap[k] === id) delete learnMap[k]; saveLearn(); });
}
const saveLearn = () => { try { localStorage.setItem('love.learn', JSON.stringify(learnMap)); } catch (e) {} };
function ctlIn(e) {                                    /* a controller's message: learnt, or played */
  const d = e.data; if (d.length < 3 || d[0] >= 0xF0) return;
  const ty = d[0] & 0xF0, key = (ty === 0xB0 ? 'cc' : 'n') + (d[0] & 15) + ':' + d[1];
  if (ty !== 0xB0 && ty !== 0x90 && ty !== 0x80) return;
  if (learnMode && learnSel && (ty === 0xB0 || (ty === 0x90 && d[2]))) { learnMap[key] = learnSel; saveLearn(); learnable[learnSel].el.classList.remove('learn'); log(L('learned') + learnSel + ' ← ' + key, 'ok'); learnSel = null; return; }
  const id = learnMap[key]; if (!id || !learnable[id]) return;
  learnable[id].apply(ty === 0x80 ? 0 : d[2], ty);
}
/* a knob: drag up / down (Shift: fine), wheel, double-click: its default */
function knob(o) {
  const el = document.createElement('div'); el.className = 'knob';
  const min = o.min ?? 0, max = o.max ?? 127, span = max - min || 1, mid = min < 0 ? 0 : Math.ceil(min + span / 2); let v = o.value ?? min;   /* mid: a bipolar knob's middle, straight up */
  el.innerHTML = '<svg viewBox="0 0 42 42"><circle cx="21" cy="21" r="16" fill="none" class="ring" stroke-width="5" stroke-dasharray="75.4 25.13" transform="rotate(135 21 21)"/><path fill="none" class="arc" stroke-width="5"/><line class="needle" x1="21" y1="21" x2="21" y2="5" stroke-width="2.5"/></svg><div class="l"></div><div class="v"></div>';
  const arc = el.querySelector('path'), ln = el.querySelector('line'), vt = el.querySelector('.v'), lt = el.querySelector('.l');
  if (TCOL.includes(o.color)) wear(el, THEX[TCOL.indexOf(o.color)]); lt.textContent = o.label || '';
  if (o.tip) el.title = o.tip;
  const mark = document.createElementNS('http://www.w3.org/2000/svg', 'line');   /* a place shown on the ring: HALO's own ADSR */
  el.mark = x => { for (const [a, b] of Object.entries({ x1: 21, y1: 0, x2: 21, y2: 3, class: 'own', 'stroke-width': 1.5, transform: `rotate(${-135 + 270 * (x - min) / span} 21 21)` })) mark.setAttribute(a, b); ln.after(mark); draw(); };
  const draw = () => {
    const a0 = -135, a = !o.bip ? a0 + 270 * (v - min) / span : v < mid ? 135 * (v - mid) / (mid - min) : 135 * (v - mid) / (max - mid), c = (x, y) => [21 + 16 * Math.sin(x * Math.PI / 180), 21 - 16 * Math.cos(x * Math.PI / 180)];
    const from = o.bip ? 0 : a0, [x0, y0] = c(Math.min(from, a)), [x1, y1] = c(Math.max(from, a)), big = Math.abs(a - from) > 180 ? 1 : 0;
    arc.setAttribute('d', Math.abs(a - from) < 0.5 ? '' : `M${x0} ${y0} A16 16 0 ${big} 1 ${x1} ${y1}`);
    ln.setAttribute('transform', `rotate(${a} 21 21)`); vt.textContent = o.fmt ? o.fmt(v) : Math.round(v);
  };
  const setV = (x, send) => { x = clamp(Math.round(x), min, max); if (x === v) return; v = x; draw(); if (send && o.onChange) o.onChange(v); };
  el.set = x => { if (dragging) return; v = clamp(x, min, max); draw(); }; el.get = () => v; el.draw = draw;
  let dragging = false, y0 = 0, v0 = 0;
  el.addEventListener('pointerdown', ev => { if (learnMode) return; dragging = true; y0 = ev.clientY; v0 = v; el.classList.add('hot'); el.setPointerCapture(ev.pointerId); });
  el.addEventListener('pointermove', ev => { if (!dragging) return; const d = (y0 - ev.clientY) * span / (ev.shiftKey ? 600 : 150); setV(v0 + d, true); });
  for (const e of ['pointerup', 'pointercancel']) el.addEventListener(e, () => { dragging = false; el.classList.remove('hot'); if (o.onRelease) o.onRelease(v); });
  el.addEventListener('wheel', ev => { ev.preventDefault(); setV(v + (ev.deltaY < 0 ? 1 : -1) * Math.max(1, Math.round(span / 64)), true); }, { passive: false });
  el.addEventListener('dblclick', () => { if (o.def !== undefined) setV(o.def, true); });
  if (o.id) learnReg(o.id, el, x => setV(o.bip ? (x <= 64 ? min + x * (mid - min) / 64 : mid + (x - 64) * (max - mid) / 63) : min + x * span / 127, true));
  draw(); if (o.mark !== undefined) el.mark(o.mark); return el;
}
/* a fader: drag (Shift: fine), double-click: its default; a meter beside it */
function fader(o) {
  const el = document.createElement('div'); el.className = 'fader'; el.innerHTML = '<div class="fill"></div><div class="cap"></div>';
  const fill = el.children[0], cap = el.children[1], max = o.max ?? 127; let v = o.value ?? 0, dragging = false;
  if (TCOL.includes(o.color)) wear(el, THEX[TCOL.indexOf(o.color)]);
  const draw = () => { const f = v / max, h = 150 - 3; cap.style.bottom = (f * h) + 'px'; fill.style.height = (f * 100) + '%'; };
  const setV = (x, send) => { x = clamp(Math.round(x), 0, max); if (x === v) return; v = x; draw(); if (send && o.onChange) o.onChange(v); };
  el.set = x => { if (!dragging) { v = x; draw(); } };
  let y0 = 0, v0 = 0;
  el.addEventListener('pointerdown', ev => { if (learnMode) return; dragging = true; y0 = ev.clientY; v0 = v; el.setPointerCapture(ev.pointerId); });
  el.addEventListener('pointermove', ev => { if (dragging) setV(v0 + (y0 - ev.clientY) * max / (ev.shiftKey ? 500 : 136), true); });
  for (const e of ['pointerup', 'pointercancel']) el.addEventListener(e, () => { dragging = false; });
  el.addEventListener('dblclick', () => { if (o.def !== undefined) setV(o.def, true); });
  if (o.tip) el.title = o.tip;
  if (o.id) learnReg(o.id, el, x => setV(x * max / 127, true));
  draw(); return el;
}
function button(text, onClick, cls = '', tip = '', id = '') {
  const b = document.createElement('button'); b.className = 'btn ' + cls; b.textContent = text; if (tip) b.title = tip;
  if (onClick) b.onclick = ev => { if (!learnMode) onClick(ev); };
  if (id) learnReg(id, b, (x, ty) => { if (x >= 64 || ty === 0x90) onClick(); });
  return b;
}
/* a button that acts while held (pointer, or a controller's note / CC held) */
function holdButton(text, down, up, cls = '', tip = '', id = '') {
  const b = document.createElement('button'); b.className = 'btn ' + cls; b.textContent = text; if (tip) b.title = tip; let on = false;
  const d = () => { if (on) return; on = true; b.classList.add('on'); down(); }, u = () => { if (!on) return; on = false; b.classList.remove('on'); up(); };
  b.addEventListener('pointerdown', ev => { if (learnMode) return; b.setPointerCapture(ev.pointerId); d(); });
  b.addEventListener('pointerup', u); b.addEventListener('pointercancel', u);
  if (id) learnReg(id, b, x => x >= 64 ? d() : u());
  b.hold = { d, u }; return b;
}
function el(tag, cls, text) { const e = document.createElement(tag); if (cls) e.className = cls; if (text !== undefined) e.textContent = text; return e; }
function card(parent, title, sub, help, cls = '') {
  const c = el('div', 'card ' + cls), h = el('h3'); h.append(title);
  if (help) { const hb = el('button', 'help', '?'), box = el('div', 'helpbox', help); hb.onclick = () => box.classList.toggle('on'); h.appendChild(hb); c.append(h, box); }
  else c.appendChild(h);
  if (sub) c.appendChild(el('div', 'sub', sub));
  parent.appendChild(c); return c;
}
function select(items, value, onChange) {
  const s = el('select', 'sel'); for (const [v, t] of items) { const o = document.createElement('option'); o.value = v; o.textContent = t; s.appendChild(o); }
  if (value !== undefined) s.value = value; if (onChange) s.onchange = () => onChange(s.value); return s;
}
function fill(sel, items) { const keep = sel.value; sel.innerHTML = ''; items.forEach(([v, t]) => { const o = document.createElement('option'); o.value = v; o.textContent = t; sel.appendChild(o); }); if (keep !== '') sel.value = keep; if (sel.selectedIndex < 0) sel.selectedIndex = 0; }
function save(bytes, name, type = 'application/octet-stream') {
  const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([bytes], { type })); a.download = name;
  document.body.appendChild(a); a.click(); a.remove();
}
function pick(then, accept) { const f = $('file'); f.value = ''; f.accept = accept || ''; f.onchange = async () => { if (f.files[0]) then(new Uint8Array(await f.files[0].arrayBuffer()), f.files[0].name); }; f.click(); }
/* a debounced sender per key: the last value goes, ~25 a second at most */
const pend = {};
function soon(key, fn, ms = 40) { clearTimeout(pend[key]); pend[key] = setTimeout(fn, ms); }
/* your 32 sounds, the kinds */
const NAMES = { user: [], kinds: [] };
/* each clip's own sound: CS[t][p] = { k: its number (-1 none), ed: edited, name } */
const CS = [];
let CLIP_N = 16;                                    /* clips a track */
async function clipSounds() {
  let first = 0, total = 1, N = CLIP_N;
  while (first < total) { const b = await ask(ED.NAMES, [4, first & 255, first >> 8]); total = u16(b, 3); N = CLIP_N = Math.max(1, total / 4 | 0); const n = b[5]; if (!n) break;
    for (let i = 0; i < n; i++) { const o = 6 + 15 * i, k = first + i, t = Math.floor(k / N), p = k % N, v = b[o] | (b[o + 1] & 0x7F) << 8;
      (CS[t] = CS[t] || [])[p] = { k: v === 0x7FFF ? -1 : v, ed: !!(b[o + 1] & 0x80) && v !== 0x7FFF, name: str(b, o + 2, 13) }; }
    first += n; }
  return CS;
}
/* a list of names (ED_NAMES): each { v: its number, name } */
async function namesOf(kind) {
  const list = []; let first = 0, total = 1;
  while (first < total) { const b = await ask(ED.NAMES, [kind, first & 255, first >> 8]), n = b[5]; total = u16(b, 3); if (!n) break;
    for (let i = 0; i < n; i++) list.push({ v: u16(b, 6 + 15 * i), name: str(b, 8 + 15 * i, 13) }); first += n; }
  return list;
}
async function readNames() {
  NAMES.user = (await namesOf(2)).map((x, i) => ({ i, used: x.v, name: x.name }));
  NAMES.kinds = (await namesOf(3)).map((x, i) => ({ i, name: x.name }));
}
/* PULSE's 16 sounds by the names the FM-1 gives them: the pad's own, or what its MODEL plays now. Read again when a MODEL is another */
const PADN = PADS.slice(), padHooks = []; let padSig = -1;
liveHooks.push(st => {
  if (st.models === padSig) return; padSig = st.models;
  namesOf(7).then(l => { l.forEach((x, i) => { PADN[i] = x.name; }); for (const h of padHooks) h(); }).catch(() => { padSig = -1; });
});
/* each track's sounds, as the FM-1's own SOUNDS page lists them: { v: a sound's number, name, cat: its category }. Read again when a page shows
 * them: your sounds, favourites, samples and banks change */
const SNDS = [[], [], [], []];
async function sndsRead(t) {
  let cat = ''; const list = [];
  for (const x of await namesOf(8 + t)) if (x.v === 0xFFFF) cat = x.name; else list.push({ ...x, cat });
  return SNDS[t] = list;
}
const sndCats = t => [...new Set(SNDS[t].map(x => x.cat))];
/* DUST's slot k by its sample's name (U3: none in it) */
const slotName = k => (SNDS[0].find(x => x.v === SLOT_SND + k) || { name: 'U' + (k + 1) }).name;
/* a sound by its number, whatever the track */
const sndName = v => { for (const l of SNDS) { const x = l.find(x => x.v === v); if (x) return x.name; } return '#' + v; };
/* a track's sound put on it by its number, as PRESETS does; DUST's: one of your slots, in the MODE it was made for */
const sndLoad = (t, v) => retryBusy(() => live(10, t, v & 255, v >> 8), 80);
const SLOT_SND = 2250, slotOnDust = k => sndLoad(0, SLOT_SND + k);
/* what a slot was made for, as SOUNDS sorts them: 0 SAMPLE 1 KIT 2 SLICE (-1: empty) */
const slotKind = k => { const x = SNDS[0].find(x => x.v === SLOT_SND + k && x.cat !== 'FAVS'); return x ? ['SAMPLES', 'KITS', 'SLICES'].indexOf(x.cat) : -1; };
/* ---------------------------------------------------------------- the device's files and patterns */
async function fileRead(kind, slot, onPart) {             /* kind 0 a project's place, 1 your sounds, 2 the project now */
  let off = 0, total = 1, crc = 0, buf = null; liveBusy++;
  try {
    while (off < total) {
      const b = await ask(ED.READ, [kind, slot, ...w32(off), ...w16(384)]);
      total = u32(b, 6); crc = u32(b, 10); if (!buf) buf = new Uint8Array(total);
      const data = b.slice(14); if (!data.length && off < total) throw new Error('short');
      buf.set(data, off); off += data.length; if (onPart) onPart(off / total);
    }
  } finally { liveBusy--; }
  if (crc32(buf) !== crc) throw new Error(L('err')[4]);
  return buf;
}
async function fileWrite(kind, slot, data, onPart) {
  liveBusy++;
  try {
    /* each request asked again while the FM-1 answers busy: a project goes to the flash as it comes */
    await retryBusy(() => ask(ED.WBEGIN, [kind, slot, ...w32(data.length)]), 80);
    for (let off = 0; off < data.length; off += 384) { await retryBusy(() => ask(ED.WDATA, [...w32(off), ...data.slice(off, off + 384)]), 80); if (onPart) onPart(off / data.length); }
    await retryBusy(() => ask(ED.WEND, w32(crc32(data))), 80);
  } finally { liveBusy--; }
}
/* the FM-1 busy saving what was just sent: again until it is done */
async function retryBusy(fn, tries = 40) {
  for (let i = 0, lost = 0; ; i++) { try { return await fn(); } catch (e) {   /* (an answer lost, "no answer": tried again twice too) */
    const busy = (/busy/i.test(e.message) || e.message === L('err')[2]), gone = e.message === L('timeout') && out && lost++ < 2;
    if (i >= tries || !(busy || gone)) throw e; await sleep(gone ? 600 : 250); } }
}
/* a pattern: its notes (tick, len, note, vel, cond, ratchet), its locks (mo 1: a point of its motion, held up to the value's next one) */
async function patRead(t, pt = 255) {
  const P = { t, pt, steps: 16, bpm: 120, notes: [], locks: [] }; let first = 0, total = 1;
  while (first < total) {
    const b = await ask(ED.PATTERN, [t, pt, first & 255, first >> 8]); let o = 11;
    P.pt = b[1]; P.steps = u16(b, 2); P.bpm = u16(b, 4) || P.bpm; total = u16(b, 6); const cnt = b[10];
    for (let i = 0; i < cnt; i++, o += 8) P.notes.push({ at: u16(b, o), len: u16(b, o + 2), note: b[o + 4], vel: b[o + 5], cond: b[o + 6], rat: b[o + 7] });
    first += cnt;
    if (first >= total) for (let i = b[o++] || 0; i > 0; i--, o += 3) P.locks.push({ step: b[o], param: b[o + 1] & 127, value: b[o + 2], mo: b[o + 1] >> 7 });
    if (!cnt) break;
  }
  return P;
}
async function patWrite(t, pt, steps, notes) {
  const ns = notes.filter(n => n.at < steps * 96).sort((a, b) => a.at - b.at || a.note - b.note).slice(0, 128); let i = 0, tot = 0;
  do {
    const part = ns.slice(i, i + 60), raw = [t, pt, i & 255, i >> 8, steps & 255, steps >> 8, part.length];
    for (const n of part) raw.push(n.at & 255, n.at >> 8, n.len & 255, n.len >> 8, n.note & 127, clamp(n.vel, 1, 127), n.cond || 0, n.rat || 1);
    const b = await ask(ED.NOTES, raw); tot = u16(b, 2); i += 60;
  } while (i < ns.length);
  return tot;
}
const LOCKS_MAX = 64;                                   /* a pattern's room (seq/seq.h SEQ_LOCKS) */
async function locksWrite(t, pt, locks) {
  const raw = [t, pt, Math.min(LOCKS_MAX, locks.length)]; for (const l of locks.slice(0, LOCKS_MAX)) raw.push(l.step, l.param | (l.mo ? 128 : 0), l.value);
  return ask(ED.LOCKS, raw);
}
const SEQ_SLIDE = 0x10, SEQ_ACCENT = 0x20;
const LK_MIX = ['LEVEL', 'PAN', 'CHORUS', 'DELAY', 'REVERB', 'FILTER', 'LO CUT',   /* locks 48..54 (fw/main.c LK_NAME) */
  'GLISS', 'GLISS RATE', 'GLISS NOTCH', 'GLISS SPREAD', 'GLISS MODE'];                       /* 55..59: OMNI's, written with its chords; their values as they are */
const LK_GLISS = 55, GLISS_VALS = [
  ['OFF', 'SLIDE', 'SLOW', 'SLOWER', 'XSLOW', '1 BY 1', 'CROSS', 'CO+DI', 'GATHER', 'BLOOM', 'DIVE', 'STEPS', 'SCOOP', 'RISE', 'FALL', 'OPEN', 'MEET'],
  ['1/32', '16T', '1/16', '8T', '1/8', '4T', '1/4', '1/2', '1BAR', '2BAR', '4BAR'], ['OFF', '2', '3', '4'], ['-4', '-3', '-2', '-1', '0', '+1', '+2', '+3', '+4'], ['LINK', 'STRIKE', 'LEGATO']];
const lockMax = k => k < LK_GLISS ? 255 : GLISS_VALS[k - LK_GLISS].length - 1;
/* ---------------------------------------------------------------- the values as the FM-1 writes them. Every one of them, of each engine, is held
 * against the firmware's own words: tests/values_test.js */
const pct7 = v => Math.floor((v * 100 + 63) / 127);     /* a value kept 0..127, as a percent */
const plus = v => (v > 0 ? '+' : '') + v;
const dbText = h => plus(h / 2) + 'dB';                 /* half dB */
const msText = ms => ms < 999.5 ? Math.floor(ms + 0.5) + 'ms' : (Math.floor(ms / 100 + 0.5) / 10).toFixed(1) + 's';
const hzText = hz => { const t = Math.floor(hz * 100 + 0.5); return (t < 1000 ? (t / 100).toFixed(2) : Math.floor((t + 50) / 100)) + 'Hz'; };
const cutText = hz => hz < 1000 ? Math.floor(hz + 0.5) + 'Hz' : (Math.floor(hz / 100 + 0.5) / 10).toFixed(1) + 'k';
const panText = x => { const p = Math.floor(x * 100 + 0.5) - 50; return p ? (p < 0 ? 'L' : 'R') + Math.abs(p) : 'C'; };            /* 0..1 */
const filtText = x => { const p = Math.round(Math.abs(x) * 100); return p ? (x < 0 ? 'LP ' : 'HP ') + p : 'OFF'; };              /* -1..1: a one-knob filter */
/* a value's choices (fw/main.c SP_UI, ACID_UI, FM6_UI, INS_UI; app/engdesc.c): by engine first, then what they all have; null = a number */
const OFF_ON = ['OFF', 'ON'], SYNCS = ['OFF', '4BAR', '2BAR', '1BAR', '1/2', '1/4', '1/8', '8T', '1/16', '16T', '1/32'];
const ENG_LISTS = { ACID: { 5: ['SAW', 'REESE', '808', 'SQR'], 27: ['303', 'WIDE'], 30: ['OD', 'DS', 'TURBO', 'METAL'], 34: ['DIODE', 'PURE', 'ANALOG', 'MINI', 'MS20', 'SEM', 'JUNO', 'WASP'] },
  FM6: { 32: ['ON', 'OFF'] }, SAMPLE: { 3: OFF_ON }, SLICE: { 1: ['4', '8', '16', '32', 'AUTO'], 4: ['ONE', 'GATE', 'LOOP'], 5: OFF_ON } };
const SP_LISTS = { 17: ['SIN', 'TRI', 'SAW', 'SQR', 'S&H'], 24: SYNCS, 25: ['NOTE', 'FREE'], 26: ['BI', 'UNI'], 27: OFF_ON, 28: ['POLY', 'MONO', 'LEG', 'UNI'],
  30: ['RATE', 'TIME'], 31: ['LAST', 'LOW', 'HIGH'], 36: ['OFF', 'SOFT', 'HARD', 'FOLD', 'FUZZ', 'CRUSH', 'PHASR', 'FLANG', 'CHOR'], 41: ['OFF', 'GATE', 'STUT'],
  43: ['1/8', '1/16', '1/32', '8T', '16T', '32T'] };
const spList = (eng, k) => (ENG_LISTS[eng] || {})[k] || SP_LISTS[k] || null;
const ENV_NOTES = ['0', '1/96', '1/64', '1/48', '1/43', '1/32', '1/24', '1/21', '1/16', '1/12', '1/11', '1/8', '1/6', '3/16', '1/4', '1/3', '3/8', '1/2', '2/3', '3/4', '1', '1.5', '2', '3', '4'];
const CRUSH_RATES = ['689Hz', '919Hz', '1.1k', '1.4k', '1.8k', '2.2k', '2.8k', '3.4k', '4.4k', '5.5k', '7.4k', '8.8k', '11k', '15k', '22k', '44k'];
/* how a value reads (app/engdesc.h PF_*; ED_DESC says which), and the INSERT's three by its TYPE: their names, how they read */
const PF = { NUM: 0, PCT: 1, BI: 2, TIME: 3, HZ: 4, CUT: 5, SEMI: 6, DB: 7, LVL: 8, LIST8: 9, LIST: 10, ALG: 11, VOICE: 12, SLOT: 13 };
const INSERT = [[['DRIVE', PF.PCT], ['TONE', PF.CUT], ['LEVEL', PF.LVL]], [['BITS', PF.LIST8], ['RATE', PF.LIST8], ['LPF', PF.CUT]], [['RATE', PF.HZ], ['DEPTH', PF.PCT], ['FDBK', PF.PCT]]];
const insOf = (s, k) => k >= 37 && k <= 39 ? INSERT[s.v[36] < 5 ? 0 : s.v[36] === 5 ? 1 : 2][k - 37] : null;
/* a value's name: the INSERT's three by its TYPE, the 303's PW its two saws' detune on REESE */
const pName = (s, k) => insOf(s, k) ? insOf(s, k)[0] : s.d.name === 'ACID' && k === 10 ? (s.v[5] === 1 ? 'DETUNE' : 'PW') : s.d.p[k].name;
/* HALO's ATK DEC SUS REL lie over the sound's own (s.own: its place, its ms or %): a place of 1..127 each, 0 (REL: 60) kept at the sound's */
const HALO_OFF = 32, HALO_K = [45, 46, 47, 11], HALO_END = [[2, 5000], [10, 10000], [0, 100], [10, 10000]];
const haloI = (s, k) => s.own ? HALO_K.indexOf(k) : -1;
function haloText(o, i, x) {
  const up = x > o.x, a = !x || x === o.x ? 0 : up ? (x - o.x) / (127 - o.x) : (o.x - x) / (o.x - 1), end = HALO_END[i][up ? 1 : 0];
  if (i === 2) return String(Math.floor(o.v + (end - o.v) * a + 0.5));
  return msText(o.v * Math.pow((up ? Math.max(end, o.v) : Math.min(end, o.v)) / o.v, a));
}
/* value k of sound s, were it x (in its units) */
function valText(s, k, x) {
  const d = s.d.p[k], ins = insOf(s, k), hi = haloI(s, k), eng = s.d.name; x = Math.round(x);
  if (hi >= 0) return haloText(s.own[hi], hi, hi === 3 && x === 60 ? 0 : x);
  if (eng === 'SAMPLE' && k === 2) return String(16 - Math.floor(x / 10));   /* BITS: those left */
  switch (ins ? ins[1] : d.fmt) {
    case PF.PCT: return String(pct7(x));
    case PF.BI: case PF.SEMI: return plus(x);
    case PF.TIME: return (k === 29 || k === 19) && !x ? 'OFF' : s.v[27] && (k === 8 || k === 9 || k === 11) ? ENV_NOTES[x * 25 >> 7] : msText(10000 ** (x / 127));   /* (GLIDE, the LFO's FADE; ATK DEC REL under SYNC) */
    case PF.HZ: return k === 16 && s.v[24] ? SYNCS[s.v[24]] : hzText(0.05 * 800 ** (x / 127));
    case PF.CUT: return cutText(30 * 2 ** (x * 9.0588936 / 127));
    case PF.DB: return dbText(x);
    case PF.LVL: return x ? dbText(x - 112) : 'OFF';
    case PF.LIST8: return k === 37 ? String((x >> 3) + 1) : CRUSH_RATES[x >> 3];
    case PF.LIST: return spList(eng, k)[x - d.min];
    case PF.ALG: return x ? String(x) : 'OWN';
    case PF.VOICE: return x < 8 ? 'F' + (x + 1) : x < 35 ? 'B' + (x - 7) : 'P' + (x - 34);   /* HALO's voices: FACTORY's, a bank's, the 128 DX7 ones */
    case PF.SLOT: { const k = x - (eng === 'SLICE' ? 1 : d.max - 23); return k < 0 || k > 23 ? 'NONE' : slotName(k); }
    default: return d.min < 0 ? plus(x) : String(x);
  }
}
/* a step's lock (0..255) on value k, or on the mix */
function lockText(s, k, v) {
  if (k >= LK_GLISS) return GLISS_VALS[k - LK_GLISS][v] || String(v);
  const x = v / 255;
  if (k < 48) { const d = s.d.p[k]; return valText(s, k, Math.floor(d.min + x * (d.max - d.min) + 0.5)); }
  return k === 49 ? panText(x) : k === 53 ? filtText(2 * x - 1) : String(Math.floor(x * 100 + 0.5));
}
/* the 16 patterns of the TRANCE GATE (engine/trackfx.c SL_PAT: bit i = step i), PAT 1..16 */
const SL_PAT = [0x5555, 0xB6DB, 0x5249, 0xB777, 0x6D6D, 0x0F0F, 0x1111, 0x54A5, 0x5333, 0xA929, 0xAAFF, 0xD501, 0xAAAA, 0xAB6B, 0xBB5D, 0x7597];
/* a step's condition, as words */
function condName(c) {
  if (!c) return L('always'); if (c === 1) return 'FILL'; if (c === 2) return '!FILL';
  if ((c & 0xC0) === 0x40) return (c & 15) * 10 + '%';
  if (c & 0x80) { const x = c & 0x7F, B = x >> 3, A = (x & 7) + 1; return A + ':' + B; }
  return '?';
}
const CONDS = [0, 1, 2, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x80 + 16, 0x80 + 17, 0x80 + 24, 0x80 + 25, 0x80 + 26, 0x80 + 32, 0x80 + 33, 0x80 + 34, 0x80 + 35];
words({ always: 'always' });
