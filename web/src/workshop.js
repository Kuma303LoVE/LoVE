/* The Samples page's box: the sound (SM.x, files.js) seen, heard, changed by the tools and effects of studio.js, each undone; and beside
 * it the small voice of voice.js, which puts what it sings in the box. In KIT, the box holds the cell chosen. */
words({
  wsDrop: 'DROP A SOUND HERE', wsDrop2: 'or click to choose a file, or let the voice sing one', wsUndo: '↶ UNDO', wsRedo: '↷ REDO', wsOrig: 'ORIGINAL', wsDose: 'DOSE', wsDoseOf: 'DOSE of {n}', wsWait: '…',
  wsTools: ['REVERSE', 'KEEP PART', 'CUT PART', 'TRIM', 'FADE IN', 'FADE OUT', 'LOUDER'],
  fxGrain: 'GRAIN', fxTime: 'TIME', fxSpace: 'SPACE', wsCell: 'CELL {n}', wsToCell: '→ A NEW CELL', wsKitFull: 'The 16 cells are full: empty one (✕) first.', wsEdit: 'EDIT',
  wsFxHelp: 'START and END choose the part the tools and the effects change. A pad puts its effect on, DOSE says how much of the last one; another pad goes over it.',
  voTabs: ['VOICE', 'OBJECTS'], obSets: ['NOISE · NOTE', 'BRIGHT', 'MOVE', 'PULSE', 'SPACE'], obChord: 'tuned to', obDice: '⚄ ANOTHER', obGo: 'MAKE', obOwn: 'ITS OWN',
  obHelp: 'Sounds from the riser to the hit, tuned to the chord chosen: a RISER ends on it, a DROP falls to its root. NOISE · NOTE: from breath to the chord. MOVE: how far it goes. PULSE: its beating (BUBBLES, MACHINE: how many). ANOTHER: the same settings, another throw of the dice.', voText: 'type a few words', voLang: ['ENGLISH', 'FRENCH'], voFrom: 'sings', voFroms: ['THE TEXT', 'THE SOUND IN THE BOX'], voVoice: 'voice', voChords: 'chords', voKey: 'key', voOct: 'octave', voLen: 'length',
  voLens: ['AS SAID', '1 BEAT', '2 BEATS', '1 BAR', '2 BARS', '4 BARS'], voOne: 'ONE CHORD', voEach: 'A CHORD A WORD', voClear: 'CLEAR', voHit: 'HIT', voSpace: 'SPACE', voLevel: 'level', voGo: 'SING', voNoBox: 'Nothing in the box: put a sound there first, or record your voice.', voNone: 'Nothing to sing: type a word.',
  voHelp: 'The text, or a voice of yours in the box (● RECORD), sung on the chords of OMNI\'s banks. A CHORD A WORD: click the chords in their order, each word takes the next one. HIT: a hit tuned to the chord, under the voice (OFF: the voice alone). A setting turned is heard at once; an effect put on it since, SING starts again.'
});
Object.assign(SM, { hist: [], redo: [], last: null, cell: null });
const VO = { text: 'love', fr: null, from: 0, voice: 0, group: 2, bank: 12, key: 0, oct: 0, each: false, list: [0], hit: 1, level: 80, space: 50, len: 0, made: null, src: null, run: 0, tab: 0 };
const OB = { type: 0, len: 0, oct: 0, set: OBJECTS[0].set.slice(), seed: 1 };
const VO_BEATS = [0, 1, 2, 4, 8, 16];
/* ---------------------------------------------------------------- undo */
const wsSnap = () => ({ x: SM.x, a: SM.a, b: SM.b, ls: SM.ls, cuts: SM.cuts.slice(), bars: SM.bars, root: SM.root, name: SM.name, files: SM.files, cell: SM.cell });
function wsPut(s) { if (SM.mode !== 1) s = { ...s, cell: null }; Object.assign(SM, s, { cuts: s.cuts.slice() }); wsCellSync(); }
function wsCellSync() { if (SM.mode === 1 && SM.cell !== null && SM.kit[SM.cell] && SM.x) SM.kit[SM.cell].x = SM.x; }
function wsPush(s) { if (s.x) { SM.hist.push(s); if (SM.hist.length > 40) SM.hist.shift(); } SM.redo = []; }
function wsFresh() { SM.hist = []; SM.redo = []; SM.last = null; }
function wsBack(from, to) { const s = from.pop(); if (!s) return; stopSample(); to.push(wsSnap()); wsPut(s); SM.last = null; drawSamples(); }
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
async function wsFx(i, dose) {                            /* the pad: a new effect; the DOSE: the last one again, from what it was put on */
  if (!SM.x) return; const again = dose !== undefined && SM.last;
  if (again) wsPut(SM.last.base); else { wsPush(wsSnap()); SM.last = { i, base: wsSnap() }; dose = FXS[i].d; }
  const l = SM.last; l.dose = dose; SM.prog.textContent = L('wsWait'); await sleep(0); if (SM.last !== l) return;
  const r = fxOn(SM.x, SM.a, SM.b, FXS[i], dose, TB.bpm); wsTake({ x: r.x, a: SM.a, b: r.b }); SM.prog.textContent = '';
  wsDraw(); hearPart(FXS[i].tail);
}
/* a cell of the KIT in the box; the box in a cell */
function wsCell(k) { const c = SM.kit[k]; if (!c) return; stopSample(); SM.cell = k; SM.x = c.x; SM.files = []; wholeSound(); wsFresh(); drawSamples(); }
function wsNewCell(x, name) {
  const k = SM.kit.findIndex(c => !c); if (k < 0) { log(L('wsKitFull'), 'bad'); return -1; }
  SM.kit[k] = { x, name: kitNm(name) || String(k + 1), vol: 100, pit: 0, dec: 127, ply: 1 }; return k;
}
/* ---------------------------------------------------------------- the box */
function wsBox() {
  const w = el('div', 'shopbox'), hold = el('div', 'wave'); SM.info = el('div', 'dim'); w.appendChild(SM.info);
  const cv = el('canvas', 'roll'); cv.style.height = '150px'; SM.cv = cv; SM.headEl = el('i', 'head'); hold.append(cv, SM.headEl); waveEvents(cv); w.appendChild(hold);
  if (!SM.x) { const d = el('div', 'drop'); d.append(el('b', '', L('wsDrop')), el('span', '', L('wsDrop2'))); d.onclick = pickFiles; hold.appendChild(d); }
  hold.ondragover = e => { e.preventDefault(); hold.classList.add('over'); }; hold.ondragleave = () => hold.classList.remove('over'); hold.addEventListener('drop', () => hold.classList.remove('over'));   /* (the file itself: main.js) */
  SM.toolsEl = el('div', ''); w.appendChild(SM.toolsEl); wsTools(); return w;
}
function wsTools() {
  const E = SM.toolsEl; if (!E) return; E.innerHTML = ''; const off = !SM.x, set = b => { b.disabled = off; return b; };
  const r = el('div', 'tools'); r.append(set(button(L('hearIt'), () => hearPart(), 'sm')), set(button(L('stopIt'), stopSample, 'sm')));
  const u = button(L('wsUndo'), () => wsBack(SM.hist, SM.redo), 'sm'), d = button(L('wsRedo'), () => wsBack(SM.redo, SM.hist), 'sm'), o = button(L('wsOrig'), () => { const s = SM.hist[0]; if (!s) return; stopSample(); wsPush(wsSnap()); wsPut(s); SM.last = null; drawSamples(); }, 'sm');
  u.disabled = o.disabled = !SM.hist.length; d.disabled = !SM.redo.length; r.append(u, d, o, set(button(L('wav'), saveWav, 'sm')));
  if (SM.mode === 1) { if (SM.cell !== null) r.append(el('b', '', L('wsCell').replace('{n}', SM.cell + 1))); r.append(set(button(L('wsToCell'), () => { const k = wsNewCell(SM.x.slice(SM.a, SM.b), SM.cell !== null && SM.kit[SM.cell] ? SM.kit[SM.cell].name : SM.name); if (k >= 0) wsCell(k); }, 'sm'))); }
  E.appendChild(r);
  const t = el('div', 'tools'); TOOLS.forEach((x, i) => t.appendChild(set(button(L('wsTools')[i], () => wsTool(x), 'sm')))); E.appendChild(t);
  const last = SM.last && SM.last.i !== undefined ? SM.last : null, g = el('div', 'wsfx');
  for (const [name, i0] of FXROWS) { g.appendChild(el('span', 'dim', L(name))); for (let i = i0; i < i0 + 8; i++) g.appendChild(set(button(FXS[i].n, () => wsFx(i), 'sm' + (last && last.i === i ? ' on' : '')))); }
  E.appendChild(g);
  const dr = el('label', 'wsdose'), s = el('input'), v = el('b', ''); s.type = 'range'; s.min = 0; s.max = 100; s.disabled = !last; s.value = last ? Math.round(last.dose * 100) : 50;
  const say = () => { const f = last && FXS[last.i]; v.textContent = !f ? '-' : f.step ? f.step(s.value / 100) : s.value; }; say();
  s.oninput = say; s.onchange = () => wsFx(last.i, s.value / 100);
  dr.append(el('span', 'dim', last ? L('wsDoseOf').replace('{n}', FXS[last.i].n) : L('wsDose')), s, v); E.appendChild(dr);
  E.appendChild(el('div', 'dim', L('wsFxHelp')));
}
function wsDraw() { wsTools(); redraw(); }
/* where it plays, over the wave */
function wsHead(s, from, len) {
  const t0 = SM.ctx.currentTime, h = SM.headEl; if (!h) return;
  const go = () => { if (SM.src !== s || !SM.x || !h.isConnected) { h.style.display = 'none'; return; } let p = (SM.ctx.currentTime - t0) * SR; if (s.loop && p > len) { const a = s.loopStart * SR; p = a + (p - a) % Math.max(1, len - a); } if (p > len) { h.style.display = 'none'; return; }
    h.style.display = 'block'; h.style.left = ((from + p) / SM.x.length * 100) + '%'; requestAnimationFrame(go); }; go();
}
/* ---------------------------------------------------------------- the voice */
/* the box given what the voice or the objects made; again: in the place of the one before */
function wsMade(r, nm, again) {
  if (!again) {
    if (SM.mode === 1) { const k = wsNewCell(r.x, nm); if (k < 0) return; SM.cell = k; wsFresh(); }
    else { wsPush(wsSnap()); }
  }
  /* its name, while it has not been typed: the text's, the object's */
  const c = SM.mode === 1 && SM.kit[SM.cell]; if (c) { if (again && c.name === kitNm(VO.nm)) c.name = kitNm(nm); }
  else if (DEF_NM.test(SM.name) || SM.name === SM.fileNm) SM.name = SM.fileNm = nm.normalize('NFD').toUpperCase().replace(/[^A-Z0-9 ]/g, '').slice(0, 8).trim() || defName(SM.mode, SM.slot);
  VO.nm = nm;
  SM.last = null; SM.files = []; SM.x = VO.made = r.x; VO.by = VO.tab; wholeSound(); SM.root = r.root; if (SM.mode === 2) { SM.bars = barsFor(partDur()); autoCuts(SM.auto); }
  wsCellSync(); drawSamples(); hearPart();
}
const wsStale = () => !VO.made || SM.x !== VO.made || VO.by !== VO.tab;
async function obMake(again) {
  if (again && wsStale()) return; const run = ++VO.run; SM.prog.textContent = L('wsWait'); await sleep(0); if (run !== VO.run) return;
  try { const beats = VO_BEATS[OB.len], [matter, bright, move, pulse, space] = OB.set;
    wsMade(objectMake({ type: OB.type, chord: OMNI.banks[VO.bank][1][VO.list[0]], key: VO.key, oct: OB.oct, len: beats ? beatN(TB.bpm, beats) : 0, bpm: TB.bpm, matter, bright, move, pulse, space, seed: OB.seed }), OBJECTS[OB.type].n, again); } catch (e) { fail(e); } finally { SM.prog.textContent = ''; }
}
async function voSing(again) {                            /* again: a setting turned */
  if (again && wsStale()) return;
  const run = ++VO.run; let x, words = null; SM.prog.textContent = L('wsWait'); await sleep(0);
  try {
    if (VO.from) { if (!again && SM.x && SM.x !== VO.made) VO.src = SM.x.slice(SM.a, SM.b); x = VO.src; if (!x) { log(L('voNoBox'), 'bad'); return; } }
    else { const s = VO.text.trim() && await sayText(VO.text.trim(), VO.fr); if (!s) { log(L('voNone'), 'bad'); return; } x = s.x; words = s.words; }
    if (run !== VO.run || (again && wsStale())) return;
    const bank = OMNI.banks[VO.bank][1], beats = VO_BEATS[VO.len];
    const r = voiceMake({ x, words, chords: VO.list.map(i => bank[i]), key: VO.key, oct: VO.oct, voice: VO.voice, len: beats ? Math.round(beats * 60 / TB.bpm * SR) : 0, hit: VO.hit - 1, hitLevel: VO.level / 100, space: VO.space / 100 });
    wsMade(r, VO.from ? 'VOICE' : VO.text, again);
  } catch (e) { fail(e); } finally { if (run === VO.run) SM.prog.textContent = ''; }
}
const voTurn = () => soon('voice', () => VO.tab ? obMake(true) : voSing(true), 120);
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
    const g = el('div', 'vokinds'); OBJECTS.forEach((o, i) => g.appendChild(button(o.n, () => { OB.type = i; OB.set = o.set.slice(); draw2(); obMake(!wsStale()); }, 'sm' + (i === OB.type ? ' on' : '')))); w.appendChild(g);
    L('obSets').forEach((t, k) => { const i = el('input'); i.type = 'range'; i.min = 0; i.max = 100; i.value = Math.round(OB.set[k] * 100); i.onchange = () => { OB.set[k] = i.value / 100; voTurn(); }; const r = el('label', 'wsdose'); r.append(el('span', 'dim', t), i); w.appendChild(r); });
    chords(L('obChord'), false);
    line(L('voOct'), select([-1, 0, 1].map(n => [n, plus(n)]), OB.oct, v => { OB.oct = +v; voTurn(); }), el('span', 'dim', L('voLen')), select([L('obOwn'), ...L('voLens').slice(1)].map((t, i) => [i, t]), OB.len, v => { OB.len = +v; voTurn(); }));
    line('', button(L('obGo'), () => obMake(), 'pri big'), button(L('obDice'), () => { OB.seed = OB.seed % 999 + 1; obMake(!wsStale()); }, 'big')); return w;
  }
  const tx = el('input', 'txt'); tx.value = VO.text; tx.maxLength = 120; tx.placeholder = L('voText'); tx.id = 'votext'; tx.style.width = '100%'; tx.oninput = () => VO.text = tx.value; tx.onkeydown = e => { e.stopPropagation(); if (e.key === 'Enter') voSing(); };
  line(L('voFrom'), select(L('voFroms').map((t, i) => [i, t]), VO.from, v => { VO.from = +v; drawSamples(); }), ...(VO.from ? [] : [select(L('voLang').map((t, i) => [i, t]), VO.fr, set('fr', 1))]));
  if (!VO.from) w.appendChild(tx);
  const vr = line(L('voVoice')); VOICES.forEach((v, i) => vr.appendChild(button(v.n, () => { VO.voice = i; draw2(); voTurn(); }, 'sm' + (i === VO.voice ? ' on' : ''))));
  chords(L('voChords'), VO.each); const bank = OMNI.banks[VO.bank][1];
  const one = button(L('voOne'), () => { VO.each = false; VO.list = VO.list.slice(0, 1); draw2(); voTurn(); }, 'sm' + (VO.each ? '' : ' on')), each = button(L('voEach'), () => { VO.each = true; VO.fresh = false; draw2(); }, 'sm' + (VO.each ? ' on' : ''));
  const er = line('', one, each); if (VO.each) { er.append(el('b', '', VO.list.map(i => chordName(bank[i], VO.key)).join(' · ')), button(L('voClear'), () => { VO.list = VO.list.slice(0, 1); VO.fresh = true; draw2(); }, 'sm')); }
  line(L('voOct'), select([-1, 0, 1].map(n => [n, plus(n)]), VO.oct, set('oct', 1)), el('span', 'dim', L('voLen')), select(L('voLens').map((t, i) => [i, t]), VO.len, set('len', 1)));
  line(L('voHit'), select([[0, L('off')], ...HITS.map((h, i) => [i + 1, h.n])], VO.hit, v => { VO.hit = +v; voTurn(); }), el('span', 'dim', L('voLevel')), range('level', 0, 100));
  line(L('voSpace'), range('space', 0, 100));
  w.appendChild(button(L('voGo'), () => voSing(), 'pri big'));
  return w;
}
