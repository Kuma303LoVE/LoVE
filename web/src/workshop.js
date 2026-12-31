/* The Samples page's box: the sound (SM.x, files.js) seen, heard, changed by the tools and effects of studio.js, each undone; and beside
 * it the small voice of voice.js, which puts what it sings in the box. In KIT, the box holds the cell chosen. */
words({
  wsDrop: 'DROP A SOUND HERE', wsDrop2: 'or click to choose a file, or let the voice sing one', wsUndo: '↶ UNDO', wsRedo: '↷ REDO', wsOrig: 'ORIGINAL', wsDose: 'DOSE', wsDoseOf: 'DOSE of {n}', wsWait: '…',
  wsTools: ['REVERSE', 'KEEP PART', 'CUT PART', 'TRIM', 'FADE IN', 'FADE OUT', 'LOUDER'],
  fxGrain: 'GRAIN', fxTime: 'TIME', fxSpace: 'SPACE', wsCell: 'CELL {n}', wsToCell: '→ A NEW CELL', wsKitFull: 'The 16 cells are full: empty one (✕) first.', wsAll: 'ALL OF IT', wsBounce: 'BOUNCE', wsBounceAll: 'BOUNCE ALL', wsBounceTip: 'Each sound made ready for the FM-1: effects and VOLUME fixed (VOLUME back to 100), silence at its ends taken out, as light as it can be without losing its top. What you hear then is what DUST plays.',
  wsReady: '✓ READY · {k} KB', wsBounced: '{n}: {a} KB → {b} KB, {r} kHz.', wsAllReady: 'The kit is ready: {a} KB → {b} KB.', wsLeave: 'What is here is not on the FM-1 yet: leave it?', wsPlays: '● DUST PLAYS IT', wsMode: 'DUST is in this MODE', wsOpenOn: 'DUST PLAYS {n}: OPEN IT', wsEmptyCell: 'empty', wsCellDel: 'EMPTY THE CELL',
  wsTried: 'Tried on the sound, not kept yet: another effect takes its place. BOUNCE keeps it.', wsFxHelp: 'The effects and the EQ are tried on the sound: another pad takes the place of the one lit, the same pad takes it off, and the sound under it does not change. BOUNCE keeps what you hear: it becomes the sound, and the next effect goes over it. A tool (REVERSE, CUT PART...) keeps it too. START and END: the part they change, and what BOUNCE keeps. EQ: drag a point up or down (louder, softer) or sideways (its frequency), a double click puts it back to 0.', wsEq: 'EQ', wsEqFlat: 'FLAT', wsEqBands: ['LOW', 'LOW MID', 'HIGH MID', 'HIGH'],
  voTabs: ['VOICE', 'OBJECTS'], obSets: ['NOISE · NOTE', 'BRIGHT', 'MOVE', 'PULSE', 'SPACE'], obChord: 'tuned to', obDice: '⚄ ANOTHER', obGo: 'MAKE', obOwn: 'ITS OWN',
  obHelp: 'Sounds from the riser to the hit, tuned to the chord chosen: a RISER ends on it, a DROP falls to its root. NOISE · NOTE: from breath to the chord. MOVE: how far it goes. PULSE: its beating (BUBBLES, MACHINE: how many). ANOTHER: the same settings, another throw of the dice.', voText: 'type a few words', voLang: ['ENGLISH', 'FRENCH'], voFrom: 'sings', voFroms: ['THE TEXT', 'THE SOUND IN THE BOX'], voVoice: 'voice', voChords: 'chords', voKey: 'key', voOct: 'octave', voLen: 'length',
  voLens: ['AS SAID', '1 BEAT', '2 BEATS', '1 BAR', '2 BARS', '4 BARS'], voOne: 'ONE CHORD', voEach: 'A CHORD A WORD', voClear: 'CLEAR', voHit: 'HIT', voSpace: 'SPACE', voPace: 'SPEED', voDirt: 'DIRT', voGrain: 'GRAIN', voLevel: 'level', voGo: 'SING', voNoBox: 'Nothing in the box: put a sound there first, or record your voice.', voNone: 'Nothing to sing: type a word.',
  voHelp: 'The text, or a voice of yours in the box (● RECORD), sung on the chords of OMNI\'s banks. A CHORD A WORD: click the chords in their order, each word takes the next one. HIT: a hit tuned to the chord, under the voice (OFF: the voice alone). A setting turned makes it again in its place, silently: ▶ HEAR or SING to hear it, HEAR AS I TURN to hear it each time. For another beside it, choose an empty cell first.', wsLive: 'HEAR AS I TURN', wsLiveTip: 'On: each setting turned is played at once. Off: only when you press SING, MAKE or HEAR.'
});
const liveKept = () => { try { return localStorage.getItem('love.hear') === '1'; } catch (e) { return false; } };
Object.assign(SM, { live: liveKept(), hist: [], redo: [], last: null, cell: null });
const VO = { text: 'love', pace: 50, grain: 0, dirt: 0, fr: null, from: 0, voice: 0, group: 2, bank: 12, key: 0, oct: 0, each: false, list: [0], hit: 1, level: 80, space: 30, len: 0, made: null, src: null, run: 0, tab: 0 };
const OB = { type: 0, dirt: 0, len: 0, oct: 0, set: OBJECTS[0].set.slice(), seed: 1 };
const paceOf = v => v < 50 ? 0.4 ** ((50 - v) / 50) : 3 ** ((v - 50) / 50);   /* the SPEED fader: x0.4, x1 in the middle, x3 */
const VO_BEATS = [0, 1, 2, 4, 8, 16];
/* ---------------------------------------------------------------- undo */
const cellNow = () => SM.mode === 1 && SM.cell !== null ? SM.kit[SM.cell] : null, cellVol = () => { const c = cellNow(); return c ? c.vol / 100 : 1; };   /* the chosen cell's VOLUME, 1: 100 */
const central = () => SM.last ? SM.last.base.x : SM.x;      /* the sound itself, under what is tried on it */
const wsSnap = () => ({ x: SM.x, a: SM.a, b: SM.b, ls: SM.ls, cuts: SM.cuts.slice(), bars: SM.bars, root: SM.root, name: SM.name, files: SM.files, cell: SM.cell, last: SM.last, mine: central() === VO.made });
function wsPut(s) { if (SM.mode !== 1) s = { ...s, cell: null }; const { mine, vol, ...t } = s, c = cellNow(); if (c && vol !== undefined) c.vol = vol; Object.assign(SM, t, { cuts: s.cuts.slice(), kind: null }); if (mine) VO.made = central(); wsCellSync(); }
const wsSnapV = () => ({ ...wsSnap(), vol: cellNow() ? cellNow().vol : undefined });   /* (a BOUNCE: the VOLUME too) */
const wsReady = () => cellVol() === 1 && encOf(SM.mode === 1 ? (SM.kit[SM.cell] || {}).enc : SM.enc, SM.x);
function wsCellSync() { if (SM.mode === 1 && SM.cell !== null && SM.kit[SM.cell] && SM.x) { const c = SM.kit[SM.cell]; c.x = SM.x; c.lay = SM.last; } }
function wsPush(s) { if (s.x) { SM.hist.push(s); if (SM.hist.length > 40) SM.hist.shift(); } SM.redo = []; SM.kind = null; }
function wsStep(kind) { if (SM.kind !== kind) wsPush(wsSnap()); SM.kind = kind; }   /* (the same thing turned on: one step) */
function wsFresh() { SM.hist = []; SM.redo = []; SM.last = SM.kind = null; }
function wsBack(from, to) { const s = from.pop(); if (!s) return; stopSample(); to.push(s.vol === undefined ? wsSnap() : wsSnapV()); wsPut(s); drawSamples(); }
/* what an effect or a tool gives, in the box: r = { x, a, b } */
function wsTake(r) {
  const long = r.x.length !== SM.x.length; SM.x = r.x; SM.a = clamp(r.a, 0, r.x.length); SM.b = clamp(r.b, SM.a + 1, r.x.length); SM.ls = clamp(SM.ls, SM.a, Math.max(SM.a, SM.b - 32));
  if (SM.mode === 2) { if (long) { SM.bars = barsFor(partDur()); autoCuts(SM.auto); } else normCuts(); } else SM.cuts = [];
  wsCellSync();
}
function wsTool(t) {
  if (!SM.x) return; const s = wsSnap(), cuts = SM.cuts, r = t[1](SM.x, SM.a, SM.b); if (!r || r.x.length < 64) return;
  wsPush(s); SM.last = null; wsTake(r); if (t[0] === 'REVERSE') { SM.cuts = cuts.map(c => s.a + s.b - c); normCuts(); }
  wsDraw(); hearPart();
}
/* what is tried on the sound: an effect at its DOSE, then the EQ. SM.last = { i, dose, eq, base: the sound itself and its part,
 * a, b, out: what came of it }. Another effect takes the place of the one tried; BOUNCE, or a tool, makes it the sound itself */
const wsBase = () => ({ x: SM.x, a: SM.a, b: SM.b, ls: SM.ls, cuts: SM.cuts.slice(), bars: SM.bars });
function wsRender(n) {
  const B = n.base; Object.assign(SM, B, { cuts: B.cuts.slice() }); const eq = n.eq && n.eq.some(b => b[1]) ? n.eq : null;
  if (n.i === undefined && !eq) { SM.last = null; wsCellSync(); return; }
  const x = HQ.get(B.x) || B.x, a = Math.min(B.a, x.length - 1), b = B.b >= B.x.length ? x.length : Math.min(B.b, x.length); let r = { x, b };
  if (n.i !== undefined) r = fxOn(r.x, a, r.b, FXS[n.i], n.dose, TB.bpm); if (eq) r = fxOn(r.x, a, r.b, EQFX, eq);
  SM.last = null; wsTake({ x: r.x, a, b: r.b }); Object.assign(n, { a: SM.a, b: SM.b, out: SM.x }); SM.last = n; wsCellSync();
}
async function wsLay(ch, kind, hear, part) {               /* ch: what changes; part: START and END moved since are the part it is put on */
  if (!SM.x) return; const l = SM.last, base = l ? { ...l.base } : wsBase(), ma = l && SM.a !== l.a, mb = l && SM.b !== l.b, ua = SM.a, ub = SM.b;
  if (part) { if (ma) base.a = Math.min(ua, base.x.length - 1); if (mb) base.b = Math.min(ub, base.x.length); if (base.b - base.a < 64) { base.a = 0; base.b = base.x.length; } }
  wsStep(kind); const n = { ...(l || {}), a: SM.a, b: SM.b, ...ch, base }; SM.last = n; SM.prog.textContent = L('wsWait'); await sleep(0); if (SM.last !== n) return;
  wsRender({ ...n }); if (!part && (ma || mb)) { if (ma) SM.a = Math.min(ua, SM.x.length - 1); if (mb) SM.b = clamp(ub, SM.a + 1, SM.x.length); }
  SM.prog.textContent = ''; wsDraw(); if (hear || SM.live) hearPart(SM.last && SM.last.i !== undefined && FXS[SM.last.i].tail);
}
/* a pad: its effect in the place of the one tried, or, lit, taken off; the DOSE of the one tried */
function wsFx(i, dose) {
  if (dose !== undefined) return SM.last && SM.last.i !== undefined ? wsLay({ dose }, 'fx' + SM.last.i) : undefined;
  const off = SM.last && SM.last.i === i; return wsLay(off ? { i: undefined } : { i, dose: FXS[i].d }, off ? 'off' : 'fx' + i, true, !off);
}
const wsEq = bands => wsLay({ eq: bands }, 'eq');
const eqX = (f, W) => Math.log(f / EQLO) / Math.log(EQHI / EQLO) * W;
/* the sound's spectrum as it was before the EQ, 0..1, a value a point */
function eqSpec(x, a, b, n) {
  const N = 2048, m = new Float64Array(N / 2), hop = Math.max(N, Math.floor((b - a) / 12)); for (let s = a; s < b; s += hop) { const re = new Float64Array(N), im = new Float64Array(N); for (let i = 0; i < N && s + i < b; i++) re[i] = x[s + i] * (0.5 - 0.5 * Math.cos(2 * Math.PI * i / N)); fft(re, im, false); for (let k = 1; k < N / 2; k++) m[k] += re[k] * re[k] + im[k] * im[k]; }
  const o = Array.from({ length: n }, (_, i) => { const lo = EQLO * (EQHI / EQLO) ** (i / n) * N / SR, hi = EQLO * (EQHI / EQLO) ** ((i + 1) / n) * N / SR; let p = 0; for (let k = Math.max(1, Math.floor(lo)); k <= hi; k++) p = Math.max(p, m[k] || 0); return 10 * Math.log10(p * lo + 1e-12); }), top = Math.max(...o); return o.map(v => Math.max(0, 1 + (v - top) / 60));
}
function eqBox(off) {
  const w = el('div', 'wseq'), hd = el('div', 'row'), cv = el('canvas'), H = 120, bands = (SM.last && SM.last.eq || EQ0).map(b => b.slice()), src = SM.last ? SM.last.base : SM; let on = -1, spec = null;
  const val = el('span', 'dim'), flat = button(L('wsEqFlat'), () => wsEq(EQ0.map(b => b.slice())), 'sm'); flat.disabled = off || !bands.some(b => b[1]); hd.append(el('b', '', L('wsEq')), val, el('span', 'grow'), flat); w.append(hd, cv); cv.id = 'wseq';
  const at = (b, W) => [eqX(b[0], W), H / 2 - b[1] / EQMAX * (H / 2 - 12)], say = () => { val.textContent = bands.map(([f, g], i) => L('wsEqBands')[i] + ' ' + (f < 1000 ? Math.round(f) + ' Hz' : (f / 1000).toFixed(1) + ' kHz') + ' ' + (g > 0 ? '+' : '') + g + ' dB').join(' · '); };
  const draw = () => { const W = cv.clientWidth || 700, d = (typeof devicePixelRatio !== 'undefined' && devicePixelRatio) || 1, T = tints(THEX[0]), g = cv.getContext('2d'); cv.width = W * d; cv.height = H * d; g.setTransform(d, 0, 0, d, 0, 0); g.fillStyle = '#000'; g.fillRect(0, 0, W, H); say();
    if (SM.x && src.x) { spec = spec || eqSpec(src.x, src.a, src.b, 120); g.fillStyle = T.tile; spec.forEach((v, i) => g.fillRect(i * W / 120, H - v * H, W / 120 + 0.5, v * H)); }
    g.fillStyle = T.line; g.fillRect(0, H / 2, W, 1); g.font = "600 15px 'Barlow Condensed'"; for (const f of [100, 1000, 5000]) { const x = eqX(f, W); g.fillStyle = T.line; g.fillRect(x, 0, 1, H); g.fillStyle = T.label || T.acc; g.fillText(f < 1000 ? f + ' Hz' : f / 1000 + ' kHz', x + 4, H - 5); }
    g.strokeStyle = T.acc; g.lineWidth = 2; g.beginPath(); for (let x = 0; x <= W; x += 2) { const y = H / 2 - Math.max(-EQMAX * 1.2, Math.min(EQMAX * 1.2, eqGain(bands, EQLO * (EQHI / EQLO) ** (x / W)))) / EQMAX * (H / 2 - 12); if (x) g.lineTo(x, y); else g.moveTo(x, y); } g.stroke();
    if (!off) bands.forEach((b, i) => { const [x, y] = at(b, W); g.fillStyle = i === on ? T.ink : T.value; g.fillRect(x - 6, y - 6, 12, 12); }); };
  const near = e => { const r = cv.getBoundingClientRect(), x = e.clientX - r.left; return bands.map((b, i) => [Math.abs(eqX(b[0], r.width) - x), i]).sort((p, q) => p[0] - q[0])[0][1]; }; let was = '', x0 = 0, f0 = 0;
  cv.onpointerdown = e => { if (off || e.button) return; on = near(e); was = JSON.stringify(bands); x0 = e.clientX; f0 = bands[on][0]; cv.setPointerCapture(e.pointerId); draw(); };
  cv.onpointermove = e => { if (on < 0) return; const r = cv.getBoundingClientRect(), b = bands[on], dx = e.clientX - x0; b[1] = clamp(Math.round((H / 2 - (e.clientY - r.top)) / (H / 2 - 12) * EQMAX), -EQMAX, EQMAX);
    b[0] = Math.abs(dx) < 8 ? f0 : clamp(f0 * (EQHI / EQLO) ** (dx / r.width), on ? bands[on - 1][0] * 1.3 : 40, on < 3 ? bands[on + 1][0] / 1.3 : 9000); draw(); };
  cv.onpointerup = cv.onpointercancel = () => { if (on < 0) return; on = -1; if (JSON.stringify(bands) !== was) wsEq(bands); else draw(); };
  cv.ondblclick = e => { if (off) return; const i = near(e); if (!bands[i][1]) return; bands[i] = EQ0[i].slice(); wsEq(bands); };
  setTimeout(draw, 0); return w;
}
/* a cell of the KIT in the box; the box in a cell */
function wsCell(k) { const c = SM.kit[k]; stopSample(); SM.cell = k; SM.x = c ? c.x : null; SM.files = []; if (c) wholeSound(); wsFresh(); if (c && c.lay && c.lay.out === c.x) SM.last = c.lay; drawSamples(); }
function wsNewCell(x, name) {
  const k = SM.cell !== null && !SM.kit[SM.cell] ? SM.cell : SM.kit.findIndex(c => !c); if (k < 0) { log(L('wsKitFull'), 'bad'); return -1; }
  kDo(); SM.kit[k] = { x, name: kitFree(name, k), vol: 100, pit: 0, dec: 127, ply: 1 }; return k;
}
/* ---------------------------------------------------------------- the box */
function wsBox() {
  const w = el('div', 'shopbox'), hold = el('div', 'wave'); SM.boxInfo = el('span', 'dim');
  const rb = button(SM.rec ? L('smpRecStop') : L('smpRec'), () => recSample(rb), SM.rec ? 'red on' : 'red'), nl = el('label', 'dim'), nc = el('input'); nc.type = 'checkbox'; nc.checked = SM.norm; nl.append(nc, ' ' + L('norm'));
  nc.onchange = async () => { SM.norm = nc.checked; if (SM.mode === 1 || !SM.files.length || SM.hist.length) return; const { a, b, ls, cuts, bars } = SM; await loadFiles(SM.files); if (SM.x && b <= SM.x.length) { Object.assign(SM, { a, b, ls, cuts, bars }); drawSamples(); } };   /* (else: the files that come after) */
  const lv = el('label', 'dim'); { const l = lv, i = el('input'); i.type = 'checkbox'; i.id = 'wslive'; i.checked = SM.live; l.title = L('wsLiveTip'); i.onchange = () => { SM.live = i.checked; try { localStorage.setItem('love.hear', SM.live ? '1' : '0'); } catch (e) {} }; l.append(i, ' ' + L('wsLive')); }
  const src = el('div', 'tools'); src.style.marginTop = '0'; if (SM.mode === 1) src.append(el('b', '', L('wsCell').replace('{n}', SM.cell + 1))); src.append(button(L('smpChoose'), pickFiles), rb, nl, lv, SM.boxInfo); w.appendChild(src);
  const cv = el('canvas', 'roll'); cv.style.height = '150px'; SM.cv = cv; SM.headEl = el('i', 'head'); hold.append(cv, SM.headEl); waveEvents(cv); w.appendChild(hold);
  if (!SM.x) { const d = el('div', 'drop'); d.append(el('b', '', L('wsDrop')), el('span', '', L('wsDrop2'))); d.onclick = pickFiles; hold.appendChild(d); }
  hold.ondragover = e => { e.preventDefault(); hold.classList.add('over'); }; hold.ondragleave = () => hold.classList.remove('over'); hold.addEventListener('drop', () => hold.classList.remove('over'));   /* (the file itself: main.js) */
  SM.toolsEl = el('div', ''); w.appendChild(SM.toolsEl); wsTools(); return w;
}
function wsTools() {
  const E = SM.toolsEl; if (!E) return; E.innerHTML = ''; const off = !SM.x, set = b => { b.disabled = off; return b; };
  const r = el('div', 'tools'); r.append(set(button(L('hearIt'), () => hearPart(), 'sm')), set(button(L('stopIt'), stopSample, 'sm')));
  const u = button(L('wsUndo'), () => wsBack(SM.hist, SM.redo), 'sm'), d = button(L('wsRedo'), () => wsBack(SM.redo, SM.hist), 'sm'), o = button(L('wsOrig'), () => { const s = SM.hist[0]; if (!s) return; const v = SM.hist.find(q => q.vol !== undefined); stopSample(); wsPush(v ? wsSnapV() : wsSnap()); wsPut(v ? { ...s, vol: v.vol } : s); drawSamples(); }, 'sm');
  u.disabled = o.disabled = !SM.hist.length; d.disabled = !SM.redo.length; r.append(u, d, o, set(button(L('wav'), saveWav, 'sm')));
  if (SM.mode === 1) r.append(set(button(L('wsToCell'), () => { const k = wsNewCell(SM.x.slice(SM.a, SM.b), SM.kit[SM.cell] ? SM.kit[SM.cell].name : SM.name); if (k >= 0) wsCell(k); }, 'sm')));
  const rd = wsReady(); r.append(el('span', 'grow'), rd ? el('b', '', L('wsReady').replace('{k}', kbOf(rd.data.length))) : set(button(L('wsBounce'), wsBounce, 'pri' + (SM.last || cellVol() < 1 ? ' on' : ''), L(SM.last ? 'wsTried' : 'wsBounceTip'))));
  E.appendChild(r);
  const t = el('div', 'tools'); t.appendChild(set(button(L('wsAll'), () => { SM.a = 0; SM.b = SM.x.length; redraw(); }, 'sm'))); TOOLS.forEach((x, i) => t.appendChild(set(button(L('wsTools')[i], () => wsTool(x), 'sm')))); E.appendChild(t);
  const last = SM.last && SM.last.i !== undefined ? SM.last : null, g = el('div', 'wsfx');
  for (const [name, i0] of FXROWS) { g.appendChild(el('span', 'dim', L(name))); for (let i = i0; i < i0 + 8; i++) g.appendChild(set(button(FXS[i].n, () => wsFx(i), 'sm' + (last && last.i === i ? ' on' : '')))); }
  E.appendChild(g);
  const dr = el('label', 'wsdose'), s = el('input'), v = el('b', ''); s.type = 'range'; s.min = 0; s.max = 100; s.disabled = !last; s.value = last ? Math.round(last.dose * 100) : 50;
  const say = () => { const f = last && FXS[last.i]; v.textContent = !f ? '-' : f.step ? f.step(s.value / 100) : s.value; }; say();
  s.oninput = say; s.onchange = () => wsFx(last.i, s.value / 100);
  dr.append(el('span', 'dim', last ? L('wsDoseOf').replace('{n}', FXS[last.i].n) : L('wsDose')), s, v); E.append(dr, eqBox(off));
  E.appendChild(el('div', 'dim', L('wsFxHelp')));
}
function wsDraw() { wsTools(); redraw(); }
/* ---------------------------------------------------------------- BOUNCE: a sound made ready for the FM-1. Its ends' silence out (not of a loop), as loud as it
 * was, at the lowest rate that keeps its top, in DUST's own bytes; given back as DUST will play it */
const kbOf = b => (b / 1024).toFixed(b < 10240 ? 1 : 0);
/* the lowest of the three rates that loses less than a 20 000th of the sound, its top counted as the ear does */
function rateNeeded(x) {
  const n = 2048, tot = new Float64Array(n / 2);
  for (let s = 0; s < Math.max(1, x.length - n / 2); s += n) { const re = new Float64Array(n), im = new Float64Array(n); for (let i = 0; i < n; i++) re[i] = ((x[s + i] || 0) - 0.5 * (x[s + i - 1] || 0)) * (0.5 - 0.5 * Math.cos(2 * Math.PI * i / n)); fft(re, im, false); for (let k = 0; k < n / 2; k++) tot[k] += re[k] * re[k] + im[k] * im[k]; }
  let all = 0; for (const v of tot) all += v; for (const r of [...RATES].reverse()) { let up = 0; for (let k = Math.floor(r * 0.45 / SR * n); k < n / 2; k++) up += tot[k]; if (r === SR || up <= all / 20000) return r; }
}
const HQ = new WeakMap();                                    /* a sound as DUST will play it -> the same before: what is tried on it next starts from there, no loss added up */
const louder = (x, g) => g === 1 ? x : x.map(v => v * g);
async function bounceOf(x, o = {}) {
  let i = 0, j = x.length; const p = peakOf(x); if (!o.whole && p > 1e-4) { while (i < j && Math.abs(x[i]) < p * 0.002) i++; while (j > i && Math.abs(x[j - 1]) < p * 0.002) j--; i = Math.max(0, i - 8); j = Math.min(x.length, Math.max(j + 64, i + 64)); }
  let y = x.slice(i, j); if (!o.whole) fadeEnds(y, 0, j < x.length ? 60 : 24);
  const rate = o.rate || rateNeeded(y); let z = await resample(y, rate); if (peakOf(z) > 0.99) z = toPeak(z.slice(), 0.98);
  const data = toCurves(z), d = ofCurves(data, z.length), back = rate === SR ? d : speed(d, rate / SR).slice(0, y.length);
  HQ.set(back, y); return { x: back, cut: i, enc: { x: back, data, n: z.length, rate } };
}
async function wsBounce() {
  if (!SM.x || SM.busyB) return; SM.busyB = true; const s = wsSnapV(), vol = cellVol(), was = curveBytes(SM.b - SM.a), loop = !SM.mode && SM.loop; SM.prog.textContent = L('wsWait'); await sleep(0);
  try {
    const r = await bounceOf(louder(SM.x.slice(SM.a, SM.b), vol), { whole: loop || SM.mode === 2, rate: SM.mode === 2 ? SR : 0 }); if (SM.x !== s.x || SM.cell !== s.cell || cellVol() !== vol) return;
    wsPush(s); SM.last = null; SM.x = r.x; SM.a = 0; SM.b = r.x.length; SM.ls = clamp(s.ls - s.a - r.cut, 0, Math.max(0, SM.b - 32)); SM.cuts = s.cuts.map(c => c - s.a);
    if (SM.mode === 1) { const c = SM.kit[SM.cell]; c.x = r.x; c.enc = r.enc; c.lay = null; c.vol = 100; } else SM.enc = r.enc;
    log(L('wsBounced').replace('{n}', SM.mode === 1 ? SM.kit[SM.cell].name : SM.name).replace('{a}', kbOf(was)).replace('{b}', kbOf(r.enc.data.length)).replace('{r}', r.enc.rate / 1000), 'ok');
    SM.prog.textContent = ''; if (SM.mode === 1) drawSamples(); else wsDraw(); hearPart();
  } catch (e) { fail(e); } finally { SM.busyB = false; SM.prog.textContent = ''; }
}
async function wsBounceAll() {                            /* every cell not ready yet, whole */
  if (SM.busyB) return; SM.busyB = true; let a = 0, b = 0; const kit = SM.kit, todo = c => c && (!encOf(c.enc, c.x) || c.vol < 100); if (kit.some(todo)) kDo(kit.filter(todo));
  try { for (let k = 0; k < 16; k++) { const c = kit[k]; if (!c) continue; a += encOf(c.enc, c.x) ? c.enc.data.length : curveBytes(c.x.length);
      if (todo(c)) { SM.prog.textContent = (k + 1) + ' / 16'; await sleep(0); const x = c.x, v = c.vol, r = await bounceOf(louder(HQ.get(x) || x, v / 100)); if (c.x !== x || c.vol !== v) continue; if (kit === SM.kit && k === SM.cell) { SM.hist = [wsSnapV()]; SM.redo = []; SM.last = null; } c.x = r.x; c.enc = r.enc; c.lay = null; c.vol = 100; } b += c.enc.data.length; }
    if (kit === SM.kit && SM.mode === 1 && SM.kit[SM.cell]) { SM.x = SM.kit[SM.cell].x; wholeSound(); }
    if (a) log(L('wsAllReady').replace('{a}', kbOf(a)).replace('{b}', kbOf(b)), 'ok'); drawSamples();
  } catch (e) { fail(e); } finally { SM.busyB = false; SM.prog.textContent = ''; }
}
/* ---------------------------------------------------------------- the KIT's 16 cells: click one, it is heard and opens in the box; files dropped on it; one dragged onto another */
function drawCells(E) {
  E.style.cssText = ''; const g = el('div', 'cells'); E.appendChild(g);
  SM.kit.forEach((c, k) => {
    const d = el('div', 'kcell' + (c ? ' has' : '') + (k === SM.cell ? ' on' : '')), h = el('div', 'row'); h.append(el('span', 'dim', String(k + 1)), el('b', '', c ? c.name : ''), el('span', 'grow')); if (c && encOf(c.enc, c.x)) h.append(el('span', 'ok', '✓')); else if (c && c.lay && c.lay.out === c.x) { const t = el('span', 'dim', 'FX'); t.title = L('wsTried'); h.append(t); } d.appendChild(h);
    if (c) { const cv = el('canvas'); d.appendChild(cv); cellWave(cv, c.x, k === SM.cell, c.vol / 100); d.draggable = true; d.ondragstart = e => { e.dataTransfer.setData('text/x-love-cell', String(k)); e.dataTransfer.effectAllowed = 'move'; }; } else d.appendChild(el('span', 'dim', L('wsEmptyCell')));
    d.onclick = () => { if (k !== SM.cell) wsCell(k); if (SM.kit[k]) hearCell(SM.kit[k]); };
    d.ondblclick = kRename; onCtx(d, (x, y) => cellMenu(k, x, y));
    d.ondragover = e => { e.preventDefault(); d.classList.add('over'); }; d.ondragleave = () => d.classList.remove('over');
    d.ondrop = e => { e.preventDefault(); d.classList.remove('over'); const f = [...e.dataTransfer.files], from = e.dataTransfer.getData('text/x-love-cell');
      if (f.length) kitFiles(f, k); else if (from !== '' && +from !== k) { kDo(); [SM.kit[k], SM.kit[+from]] = [SM.kit[+from], SM.kit[k]]; wsCell(k); } };
    g.appendChild(d);
  });
  const c = SM.kit[SM.cell]; if (!c) { E.appendChild(kitTools()); return; }
  /* the chosen cell: its name, how it plays, as on the FM-1's KIT pages */
  const H = L('kitCols'), r = el('div', 'tools cellset'), nm = el('input', 'txt'); nm.id = 'cellname'; nm.value = c.name; nm.maxLength = 6; nm.style.cssText = 'width:96px;text-transform:uppercase;font-weight:bold';
  nm.oninput = () => { c.name = kitNm(nm.value); c.src = null; const b = g.children[SM.cell].querySelector('b'); b.textContent = c.name; }; nm.onkeydown = e => { e.stopPropagation(); if (e.key === 'Enter') nm.blur(); }; nm.onblur = () => { c.name = kitFree(nm.value, SM.kit.indexOf(c)); nm.value = c.name; };
  const knob = (key, lo, hi, show) => { const w = el('label', 'cellk'), i = el('input'), v = el('b', '', show(c[key])); i.type = 'range'; i.min = lo; i.max = hi; i.value = c[key]; i.oninput = () => { c[key] = +i.value; v.textContent = show(c[key]); if (key === 'vol') { if (SM.src && SM.vg) SM.vg.gain.value = c.vol / 100; cellWave(g.children[SM.cell].querySelector('canvas'), c.x, true, c.vol / 100); drawWave(); wsTools(); } }; i.onchange = () => { if (SM.live) hearCell(c); }; w.append(i, v); return w; };
  r.append(el('span', 'dim', H[0]), nm, el('span', 'dim', H[1]), select(PLY.map((t, i) => [i + 1, t]), c.ply, v => c.ply = +v), el('span', 'dim', H[2]), knob('vol', 0, 100, String), el('span', 'dim', H[3]), knob('pit', -24, 24, plus), el('span', 'dim', H[4]), knob('dec', 1, 127, x => x >= 127 ? 'OFF' : String(x)),
    el('span', 'grow'), button(L('wsCellDel'), () => kDelete(), 'sm red')); E.append(r, kitTools());
}
function cellWave(cv, x, on, vol = 1) { const W = cv.width = 160, H = cv.height = 34, g = cv.getContext('2d'), T = tints(THEX[0]); g.fillStyle = on ? '#0A0A0C' : T.acc; const p = peakOf(x) || 1; for (let i = 0; i < W; i++) { let m = 0; const a = Math.floor(i / W * x.length), b = Math.max(a + 1, Math.floor((i + 1) / W * x.length)); for (let j = a; j < b; j += 1 + (b - a >> 6)) m = Math.max(m, Math.abs(x[j] || 0)); const h = Math.max(1, m / p * H * vol); g.fillRect(i, (H - h) / 2, 1, h); } }
/* where it plays, over the wave */
function wsHead(s, from, len) {
  const t0 = SM.ctx.currentTime, h = SM.headEl; if (!h) return;
  const go = () => { if (SM.src !== s || !SM.x || !h.isConnected) { h.style.display = 'none'; return; } let p = (SM.ctx.currentTime - t0) * SR; if (s.loop && p > len) { const a = s.loopStart * SR; p = a + (p - a) % Math.max(1, len - a); } if (p > len) { h.style.display = 'none'; return; }
    h.style.display = 'block'; h.style.left = ((from + p) / SM.x.length * 100) + '%'; requestAnimationFrame(go); }; go();
}
/* ---------------------------------------------------------------- the voice */
/* the box given what the voice or the objects made; again: in the place of the one before (what is tried on it goes on the new one) */
function wsMade(r, nm, again, hear) {
  const l = again && SM.last;
  if (!again) {
    if (SM.mode === 1) { const k = wsNewCell(r.x, nm); if (k < 0) return; SM.cell = k; wsFresh(); }
    else { wsPush(wsSnap()); }
  } else wsStep('vo');
  /* its name, while it has not been typed: the text's, the object's */
  const c = SM.mode === 1 && SM.kit[SM.cell]; if (c) { if (again && c.name === VO.cellNm) c.name = kitFree(nm, SM.cell); VO.cellNm = c.name; }
  else if (DEF_NM.test(SM.name) || SM.name === SM.fileNm) SM.name = SM.fileNm = nm.normalize('NFD').toUpperCase().replace(/[^A-Z0-9 ]/g, '').slice(0, 8).trim() || defName(SM.mode, SM.slot);
  VO.nm = nm;
  SM.last = null; SM.files = []; SM.x = VO.made = r.x; VO.by = VO.tab; wholeSound(); SM.root = r.root; if (SM.mode === 2) { SM.bars = barsFor(partDur()); autoCuts(SM.auto); }
  wsCellSync(); if (l) wsRender({ ...l, base: wsBase() }); drawSamples(); if (!again || hear || SM.live) hearPart();
}
const wsStale = () => !VO.made || central() !== VO.made || VO.by !== VO.tab;
async function obMake(again, hear) {
  if (again && wsStale()) return; const run = ++VO.run; SM.prog.textContent = L('wsWait'); await sleep(0); if (run !== VO.run) return;
  try { const beats = VO_BEATS[OB.len], [matter, bright, move, pulse, space] = OB.set;
    wsMade(objectMake({ type: OB.type, chord: OMNI.banks[VO.bank][1][VO.list[0]], key: VO.key, oct: OB.oct, len: beats ? beatN(TB.bpm, beats) : 0, bpm: TB.bpm, matter, bright, move, pulse, space, dirt: OB.dirt / 100, seed: OB.seed }), OBJECTS[OB.type].n, again, hear); } catch (e) { fail(e); } finally { SM.prog.textContent = ''; }
}
async function voSing(again, hear) {                            /* again: a setting turned */
  if (again && wsStale()) return;
  const run = ++VO.run; let x, words = null, slow = 1; SM.prog.textContent = L('wsWait'); await sleep(0);
  try {
    if (VO.from) { if (!again && SM.x && SM.x !== VO.made) VO.src = SM.x.slice(SM.a, SM.b); x = VO.src; if (!x) { log(L('voNoBox'), 'bad'); return; } }
    else { const s = VO.text.trim() && await sayText(VO.text.trim(), VO.fr, paceOf(VO.pace)); if (!s) { log(L('voNone'), 'bad'); return; } x = s.x; words = s.words; slow = s.slow; }
    if (run !== VO.run || (again && wsStale())) return;
    const bank = OMNI.banks[VO.bank][1], beats = VO_BEATS[VO.len];
    const r = voiceMake({ x, words, slow, chords: VO.list.map(i => bank[i]), key: VO.key, oct: VO.oct, voice: VO.voice, len: beats ? Math.round(beats * 60 / TB.bpm * SR) : 0, hit: VO.hit - 1, hitLevel: VO.level / 100, space: VO.space / 100, grain: VO.grain / 100, dirt: VO.dirt / 100 });
    wsMade(r, VO.from ? 'VOICE' : VO.text, again, hear);
  } catch (e) { fail(e); } finally { if (run === VO.run) SM.prog.textContent = ''; }
}
/* a setting turned: made again in its place, silently (HEAR AS I TURN: heard); the button: heard, a new one if it is another text or nothing here is its own */
const voTurn = () => soon('voice', () => VO.tab ? obMake(true) : voSing(true), 120);
const voGo = () => { const own = !wsStale(); return VO.tab ? obMake(own, true) : voSing(own && (!!VO.from || VO.nm === VO.text), true); };
function voBox() {
  if (VO.fr === null) VO.fr = lang === 'fr' ? 1 : 0;
  const w = el('div', 'shopvoice'), hd = el('div', 'row'), hb = el('button', 'help', '?'), box = el('div', 'helpbox', L(VO.tab ? 'obHelp' : 'voHelp')); hb.onclick = () => box.classList.toggle('on'); L('voTabs').forEach((t, i) => hd.append(button(t, () => { VO.tab = i; draw2(); }, i === VO.tab ? 'on' : ''))); hd.append(el('span', 'grow'), hb); w.append(hd, box);
  const set = (k, num) => v => { VO[k] = num ? +v : v; voTurn(); }, line = (t, ...e) => { const r = el('div', 'tools'); if (t) { const s = el('span', 'dim', t); s.style.minWidth = '52px'; r.append(s); } r.append(...e); w.appendChild(r); return r; };
  const range = (k, lo, hi) => { const i = el('input'); i.type = 'range'; i.min = lo; i.max = hi; i.value = VO[k]; i.style.width = '110px'; i.onchange = () => { VO[k] = +i.value; voTurn(); }; return i; };
  const draw2 = () => { const n = voBox(); (w.isConnected ? w : document.querySelector('.shopvoice')).replaceWith(n); };
  const chords = (label, each) => {                       /* OMNI's bank and its ten chords */
    line(label, select(OMNI.groups.map((g, i) => [i, g[0]]), VO.group, v => { VO.group = +v; VO.bank = OMNI.groups[VO.group][1][0]; draw2(); voTurn(); }), select(OMNI.groups[VO.group][1].map(b => [b, OMNI.banks[b][0]]), VO.bank, v => { VO.bank = +v; draw2(); voTurn(); }), el('span', 'dim', L('voKey')), select(ROOTS.map((n, i) => [i, n]), VO.key, v => { VO.key = +v; draw2(); voTurn(); }));
    const g = el('div', 'vochords'); OMNI.banks[VO.bank][1].forEach((c, i) => g.appendChild(button(chordName(c, VO.key), () => { if (!each) VO.list = [i]; else if (VO.fresh) { VO.list = [i]; VO.fresh = false; } else if (VO.list.length < 16) VO.list.push(i); draw2(); voTurn(); }, 'sm' + ((each ? VO.list.includes(i) : VO.list[0] === i) ? ' on' : '')))); w.appendChild(g);
  };
  if (VO.tab) {                                           /* the objects */
    const g = el('div', 'vokinds'); OBJECTS.forEach((o, i) => g.appendChild(button(o.n, () => { OB.type = i; OB.set = o.set.slice(); draw2(); voGo(); }, 'sm' + (i === OB.type ? ' on' : '')))); w.appendChild(g);
    { const t = el('div', 'tools'); t.append(button(L('obGo'), voGo, 'pri'), button(L('obDice'), () => { OB.seed = OB.seed % 999 + 1; voGo(); })); w.appendChild(t); }
    L('obSets').forEach((t, k) => { const i = el('input'); i.type = 'range'; i.min = 0; i.max = 100; i.value = Math.round(OB.set[k] * 100); i.onchange = () => { OB.set[k] = i.value / 100; voTurn(); }; const r = el('label', 'wsdose'); r.append(el('span', 'dim', t), i); w.appendChild(r); });
    { const i = el('input'); i.type = 'range'; i.min = 0; i.max = 100; i.value = OB.dirt; i.id = 'obdirt'; i.onchange = () => { OB.dirt = +i.value; voTurn(); }; const r = el('label', 'wsdose'); r.append(el('span', 'dim', L('voDirt')), i); w.appendChild(r); }
    chords(L('obChord'), false);
    line(L('voOct'), select([-1, 0, 1].map(n => [n, plus(n)]), OB.oct, v => { OB.oct = +v; voTurn(); }), el('span', 'dim', L('voLen')), select([L('obOwn'), ...L('voLens').slice(1)].map((t, i) => [i, t]), OB.len, v => { OB.len = +v; voTurn(); }));
    return w;
  }
  const tx = el('input', 'txt'); tx.value = VO.text; tx.maxLength = 120; tx.placeholder = L('voText'); tx.id = 'votext'; tx.oninput = () => VO.text = tx.value; tx.onkeydown = e => { e.stopPropagation(); if (e.key === 'Enter') voGo(); };
  line(L('voFrom'), select(L('voFroms').map((t, i) => [i, t]), VO.from, v => { VO.from = +v; drawSamples(); }), ...(VO.from ? [] : [select(L('voLang').map((t, i) => [i, t]), VO.fr, set('fr', 1))]));
  tx.style.cssText = 'flex:1;min-width:0'; const go = button(L('voGo'), voGo, 'pri'); { const t = el('div', 'tools'); t.append(...(VO.from ? [go] : [tx, go])); w.appendChild(t); }
  if (!VO.from) {                                         /* how fast it is said; a double click: as said */
    const f = range('pace', 0, 100), n = el('b'), say = () => { n.textContent = '×' + paceOf(+f.value).toFixed(1); }; f.id = 'vopace'; f.style.flex = '1'; f.oninput = say; f.ondblclick = () => { f.value = VO.pace = 50; say(); voTurn(); }; say();
    line(L('voPace'), f, n);
  }
  const vr = line(L('voVoice')); VOICES.forEach((v, i) => vr.appendChild(button(v.n, () => { VO.voice = i; draw2(); voTurn(); }, 'sm' + (i === VO.voice ? ' on' : ''))));
  chords(L('voChords'), VO.each); const bank = OMNI.banks[VO.bank][1];
  const one = button(L('voOne'), () => { VO.each = false; VO.list = VO.list.slice(0, 1); draw2(); voTurn(); }, 'sm' + (VO.each ? '' : ' on')), each = button(L('voEach'), () => { VO.each = true; VO.fresh = false; draw2(); }, 'sm' + (VO.each ? ' on' : ''));
  const er = line('', one, each); if (VO.each) { er.append(el('b', '', VO.list.map(i => chordName(bank[i], VO.key)).join(' · ')), button(L('voClear'), () => { VO.list = VO.list.slice(0, 1); VO.fresh = true; draw2(); }, 'sm')); }
  line(L('voOct'), select([-1, 0, 1].map(n => [n, plus(n)]), VO.oct, set('oct', 1)), el('span', 'dim', L('voLen')), select(L('voLens').map((t, i) => [i, t]), VO.len, set('len', 1)));
  line(L('voHit'), select([[0, L('off')], ...HITS.map((h, i) => [i + 1, h.n])], VO.hit, v => { VO.hit = +v; voTurn(); }), el('span', 'dim', L('voLevel')), range('level', 0, 100));
  line(L('voSpace'), range('space', 0, 100));
  { const i = range('grain', 0, 100); i.id = 'vograin'; line(L('voGrain'), i); }
  { const i = range('dirt', 0, 100); i.id = 'vodirt'; line(L('voDirt'), i); }
  return w;
}
