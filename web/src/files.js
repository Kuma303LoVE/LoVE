/* Samples: audio files into the pool's 24 slots (pool.js; a slot: engine/sample.h, its sounds by curves.js, at 22.05 kHz),
 * heard, trimmed, looped first. */
words({
  onTitle: 'On your FM-1', onSounds: ' sounds', onKB: ' KB', rootBig: 'ROOT NOTE (the note this sound plays: any note is fine, the FM-1 tunes it on every key)', detect: 'DETECT', detected: 'Root note found: {n} ({c} cents)', noPitch: 'No clear note in this sound: set it by ear.', onTabs: ['SAMPLE · instruments', 'KIT · a sound a key', 'SLICE · a break in slices'], onOpened: '{n} opened: change it, then SEND puts it back in U{k}.', onFree: '{f} KB free', onNew: '+ NEW', onNoneHere: 'none of this kind on the FM-1',
  onPlay: 'PLAY ON DUST', onRen: 'RENAME', onRenAsk: 'New name for U{k} (8 letters at most, shown on the FM-1):', onRenDone: 'U{k} renamed {n}.', onDel: 'DELETE', onSureDel: 'Delete {n} from the FM-1? It is gone for good (keep a backup first if you want it).', onPlayed: 'DUST now plays {n}.', kitWhere: 'On the FM-1: DUST, EDIT, MODE (KNOB 1) on KIT: DUST plays your kit (SOURCE, KNOB 2, goes from one kit of yours to the next); the white keys = cells 1 to 16. The kit DUST takes opens here by itself.', kitPlayed: 'DUST plays {n} as its KIT: white keys = cells 1 to 16 (on the FM-1: EDIT, MODE KIT, SOURCE {n}).',
  onFactory: 'No factory sounds: DUST plays only your samples, all in this list.',
  smpTitle: 'Your samples (24 slots)', smpHelp: 'An instrument (one sound on every key, its root note), a kit (up to 16 files, one per pad, in the pads\' order) or a BREAK cut into slices for SLICE. The FM-1 keeps 24 samples in 420 KB, each as long as it needs: one may take up to 396 KB, about 33 s at 22 kHz, 46 s at 16 kHz, 67 s at 11 kHz (QUALITY AUTO: the best that fits the room left).\nInstrument: drag START and END (and LOOP) on the sound; ▶ hears the part kept.\nBREAK: START and END around the bars, then AUTO (a slice per hit), GRID (equal slices) or by hand: double-click adds a cut or takes one out, drag one to move it, click a slice (or its number) to hear it; SNAP puts the cuts on the 16ths of the bars. Up to 16 slices. Once sent: DUST plays it with SLICE (its SOURCE this slot; slice 1 on the lowest key), the break as its pattern playing, the tempo of the break.\n● RECORD takes the computer\'s audio input.',
  smpChoose: 'Choose audio files…', smpNone: 'Nothing to send yet: choose a file, record, or open one of the FM-1\'s.', smpSend: 'Send to the FM-1', smpErase: 'Empty the slot', slot: 'slot', mode: 'as', modes: ['SAMPLE (an instrument)', 'KIT (a sound a key)', 'SLICE (a break in slices)'], kitHelp: 'KIT: a sound in each of the 16 cells (cell 1 = the lowest white key on DUST). Drop files on a cell: the ones after go in the next cells. Click a cell: it is heard, and opens in the box; drag it onto another: they change places.', kitCols: ['NAME', 'PLAY', 'VOLUME', 'PITCH', 'DECAY'], loop: 'loop', loops: ['no loop', 'loop'],
  quality: 'quality', quals: ['AUTO', '22 kHz', '16 kHz', '11 kHz'], smpRec: '● RECORD', smpRecStop: '■ STOP', noMic: 'No audio input: ', wav: '⇩ WAV',
  brkAuto: 'AUTO', brkUpTo: 'up to', brkGrid: 'GRID', brkSnap: 'SNAP 1/16', brkClear: 'CLEAR', bars: 'bars', slicesN: ' slices', max16: '16 slices at most.',
  after: 'Once sent:', onTrk: 'DUST plays it (SLICE)', patOn: 'the break as its pattern', tempoOn: 'its tempo', surePat: 'And replace the notes of the pattern playing on {t}?', brkDone: 'Ready: {t} plays the break ({how}, U{k}): press PLAY.',
  root: 'root note', sname: 'name', norm: 'normalize', smpSure: 'Replace slot U{k} on the FM-1?', smpDone: 'Sample sent: U', tooLong: 'Too long: cut at ', sec: ' s', emptySlot: 'empty',
  zones: ' zone(s)', start: 'START', end: 'END', lstart: 'LOOP', hearIt: '▶ hear', stopIt: '■', files: ' file(s)', noAudio: 'This file could not be read as audio: ',
  cur: 'saved', used: 'saved', now: '⇩ THE PROJECT NOW',
  got: 'Saved: ', bkDone: 'Backup: ', bkBad: 'Not a LoVE backup (.s3b).',
  sureBk: 'Write this backup on the FM-1: its project and your sounds? What is there now is replaced.', restored: 'Restored: ', oneP: 'PROJECT'
});
/* ---------------------------------------------------------------- samples */
const SM = { kit: Array(16).fill(null), doKit: true, slots: null, slot: 0, mode: 1, loop: 0, root: 60, name: 'KIT', norm: true, files: [], x: null, a: 0, b: 0, ls: 0, src: null,
  cuts: [], bars: 1, auto: 16, grid: 16, quality: 0, fileNm: '', doTrack: true, doPat: true, doTempo: true, playing: -1, ctx: null, rec: null, enc: null, open: -1, on: -1, clean: null, follow: true, map: false, dm: -1, lastOf: [] };
async function readSlots(first) { SM.readAt = performance.now(); await readPool(); if (!POOL.ok) return; SM.slots = POOL.slots; if (first) SM.slot = firstEmpty(SM.slot); drawSlots(); showInfo(); }
function drawSlots() {                                     /* what is on the FM-1, where it goes, the memory */
  const pick = k => { SM.slot = k; if (DEF_NM.test(SM.name)) { SM.name = defName(SM.mode, k); if (SM.nmEl) SM.nmEl.value = SM.name; } drawSlots(); showInfo(); };
  if (SM.tabsEl) [...SM.tabsEl.children].forEach((b, m) => { b.textContent = (m === SM.dm ? '● ' : '') + L('onTabs')[m]; b.title = m === SM.dm ? L('wsMode') : ''; });
  if (SM.onEl) { SM.onEl.innerHTML = ''; SM.onEl.append(...onFm1()); }
  if (SM.slotSel) { fill(SM.slotSel, Array.from({ length: POOL.slots.length || POOL_N }, (_, k) => { const s = POOL.slots[k]; return [k, 'U' + (k + 1) + ' ' + (s && s.nz ? s.name : L('emptySlot'))]; })); SM.slotSel.value = SM.slot; SM.slotSel.onchange = () => pick(+SM.slotSel.value); }
  const E = SM.slotsEl; if (!E) return; E.innerHTML = '';
  E.append(poolMap(SM.slot, pick), slotGrid(SM.slot, pick));
}
/* the three modes as three tabs (SAMPLE, KIT, SLICE), each listing what of its kind is on the FM-1: edit it (read back into
 * this page), play it on DUST, delete it */
const DEF_NM = /^(SAMPLE|KIT|BREAK|KIT U\d+)?$/;                 /* a name not chosen: the mode's own */
const defName = (m, k) => m === 1 ? 'KIT U' + (k + 1) : m === 2 ? 'BREAK' : 'SAMPLE';
function modeTabs() {
  const t = SM.tabsEl = el('div', 'tools'); t.style.cssText = 'gap:4px;margin:2px 0 8px';
  [0, 1, 2].forEach(m => t.appendChild(button(L('onTabs')[m], () => { if (SM.mode !== m) smTab(m); }, SM.mode === m ? 'on' : '')));
  return t;
}
/* another tab: what is not sent yet comes along (a file loaded, then seen as a break); else that kind's slot last open, or its first one */
function smTab(m) {
  const mine = POOL.slots.map((s, k) => k).filter(k => POOL.slots[k].nz && slotKind(k) === m), last = SM.lastOf[m], to = mine.includes(SM.on) ? SM.on : mine.includes(last) ? last : mine[0];
  if (!smDirty()) { SM.mode = m; if (to !== undefined) { openSlot(to); return; } smNew(); drawSamples(); return; }
  SM.mode = m; SM.open = -1; SM.cell = m === 1 ? 0 : null;
  if (m === 1) { SM.x = SM.kit[0] ? SM.kit[0].x : null; if (SM.x) wholeSound(); wsFresh(); }
  if (DEF_NM.test(SM.name)) SM.name = defName(m, SM.slot); if (m === 2 && SM.x && !SM.cuts.length) { SM.bars = SM.bars || barsFor(partDur()); autoCuts(SM.auto); }
  drawSamples();
}
function onFm1() {                                        /* this kind's slots on the FM-1, a button each: ● the one DUST plays, lit the one open here */
  const o = [], mine = POOL.slots.map((s, k) => k).filter(k => POOL.slots[k].nz && slotKind(k) === SM.mode), cur = mine.includes(SM.open) ? SM.open : -1;
  o.push(el('span', 'dim', L('onTitle')));
  if (!mine.length) o.push(el('span', 'dim', '— ' + L('onNoneHere')));
  for (const k of mine) o.push(button((k === SM.on ? '● ' : '') + slotLabel(k), () => { if (k === SM.open && !smDirty()) return; if (smDirty() && !confirm(L('wsLeave'))) return; openSlot(k); }, k === cur ? 'on' : '', 'U' + (k + 1) + ' · ' + POOL.slots[k].kb + ' KB · ' + POOL.slots[k].nz + L('onSounds')));
  o.push(button(L('onNew'), () => { if (smDirty() && !confirm(L('wsLeave'))) return; smNew(); drawSamples(); }));
  if (cur >= 0) o.push(el('span', 'grow'), SM.on === cur ? el('b', '', L('wsPlays')) : button(L('onPlay'), async () => { try { await slotOnDust(cur); SM.on = SM.seen = cur; drawSlots(); log(L(SM.mode === 1 ? 'kitPlayed' : 'onPlayed').replace(/\{n\}/g, slotLabel(cur)), 'ok'); } catch (e) { fail(e); } }),
    button(L('onDel'), async () => { if (!confirm(L('onSureDel').replace('{n}', slotLabel(cur)))) return; try { await retryBusy(() => ask(ED.SAMPLE, [4, cur]), 80); smNew(); await readSlots(); drawSamples(); } catch (e) { fail(e); } }, 'red'));
  if (SM.on >= 0 && SM.on !== SM.open && SM.open >= 0 && smDirty()) o.push(button(L('wsOpenOn').replace('{n}', slotLabel(SM.on)), () => { if (confirm(L('wsLeave'))) openSlot(SM.on); }, 'pri'));
  return o;
}
function smNew() { SM.open = -1; SM.slot = firstEmpty(SM.slot); SM.x = null; SM.cell = SM.mode === 1 ? 0 : null; wsFresh(); SM.files = []; SM.cuts = []; SM.kit = Array(16).fill(null); SM.name = defName(SM.mode, SM.slot); SM.clean = smSig(); }
/* what is here, to know if it is on the FM-1 as it is: SM.clean = the same when it was opened or sent */
const smSig = () => [SM.mode, SM.name, ...(SM.mode === 1 ? SM.kit.flatMap(c => c ? [c.x, c.name, c.vol, c.pit, c.dec, c.ply] : [null]) : [SM.x, SM.a, SM.b, SM.loop, SM.loop ? SM.ls : 0, SM.mode ? 0 : SM.root, ...SM.cuts])];
function smDirty() { if (SM.mode === 1 ? !SM.kit.some(c => c) : !SM.x) return false; const a = smSig(), b = SM.clean; return !b || a.length !== b.length || a.some((v, i) => v !== b[i]); }
/* what DUST plays now: its slot k (-1: none) by its engine's SOURCE, its MODE m (0 SAMPLE 1 KIT 2 SLICE) */
async function dustSlot() {
  const s = await getSound(0), k = s.d.p.findIndex(d => d && d.fmt === PF.SLOT); if (k < 0) return { k: -1, m: -1 };
  const v = s.v[k] - (s.d.name === 'SLICE' ? 1 : s.d.p[k].max - 23); const ok = v >= 0 && v < POOL_N && POOL.slots[v] && POOL.slots[v].nz, kind = ok ? slotKind(v) : -1;
  return { k: ok ? v : -1, m: s.d.name === 'SAMPLE' ? 0 : kind > 0 ? kind : SM.dm > 0 ? SM.dm : 2 };
}
/* the page follows the FM-1: what DUST plays is opened here when DUST takes another, unless something here is not sent yet */
let dustAt = 0;
async function followDust(now) {
  if (!SM.follow || !POOL.ok || SM.busy || liveBusy || tab !== 'samples' || (!now && performance.now() - dustAt < 1500)) return; dustAt = performance.now(); SM.busy = true;
  try { const { k, m } = await dustSlot(), other = m !== SM.dm; if (k !== SM.on || other) { SM.on = k; SM.dm = m; drawSlots(); }
    if (k >= 0 && k !== SM.seen) { SM.seen = k; if (k !== SM.open && !smDirty()) await openSlot(k); else drawSlots(); } else if (k < 0) SM.seen = -1;
    if (other && m >= 0 && m !== SM.mode && !smDirty()) smTab(m); } catch (e) { /* again next time */ } finally { SM.busy = false; }
}
liveHooks.push(() => { followDust(); });
/* a slot renamed: only its header rewritten on the FM-1, the sound kept */
async function renameSlot(k) {
  const v = prompt(L('onRenAsk').replace('{k}', k + 1), slotLabel(k)); if (v === null) return;
  const nm = v.toUpperCase().replace(/[^A-Z0-9 .#+-]/g, '').trim().slice(0, 8); if (!nm) return;
  try { await retryBusy(() => ask(ED.SAMPLE, [6, k, ...Array.from({ length: 8 }, (_, i) => i < nm.length ? nm.charCodeAt(i) : 0)]), 80);
    if (SM.slot === k) { SM.name = nm; if (SM.nmEl) SM.nmEl.value = nm; } log(L('onRenDone').replace('{k}', k + 1).replace('{n}', nm), 'ok'); readSlots(); }
  catch (e) { fail(e); }
}
/* a slot read back into the page, as it was sent: SAMPLE its sound, SLICE its slices end to end, KIT its cells and sheet */
async function openSlot(k) {
  try {
    const d = await smpRead(k), dv = new DataView(d.buffer, d.byteOffset, d.byteLength), nz = d[6], len = dv.getUint32(16, true), kcel = d[24] === 0x4B && d[25] === 0x43 && d[26] === 0x45 && d[27] === 0x4C;
    const parts = [];
    for (let i = 0; i < nz; i++) {
      const b = 32 + 28 * i, off = dv.getUint32(b, true), n = dv.getUint32(b + 4, true), R = dv.getUint32(b + 16, true) * 44100 / 65536;
      const raw = d.slice(512 + off, 512 + off + curveBytes(n)), y = ofCurves(raw, n);
      const m = Math.max(1, Math.round(n * 22050 / R)), x = new Float32Array(m);   /* back at 22.05 kHz */
      for (let j = 0; j < m; j++) { const t = j * R / 22050, a = Math.floor(t), f = t - a; x[j] = (y[a] || 0) * (1 - f) + (y[a + 1] || 0) * f; }
      parts.push({ x, enc: { x, data: raw, n, rate: Math.round(R) }, ls: Math.round(dv.getUint32(b + 8, true) * 22050 / R), root: dv.getInt16(b + 20, true) >> 4, looped: d[b + 27] });
    }
    if (!parts.length) return;
    SM.slot = SM.open = k; SM.files = []; SM.cell = null; SM.enc = null; wsFresh(); SM.name = slotLabel(k).slice(0, 8);
    if (nz === 1) { SM.mode = 0; const p = parts[0]; SM.x = p.x; SM.enc = p.enc; SM.a = 0; SM.b = p.x.length; SM.loop = p.looped ? 1 : 0; SM.ls = p.looped ? p.ls : Math.floor(p.x.length * 0.1); SM.root = p.root; SM.cuts = []; }
    else if (slotKind(k) === 1) {
      SM.mode = 1; SM.kit = Array(16).fill(null); const sh = kcel ? d.slice(512 + len - 160, 512 + len) : null;
      parts.forEach((p, i) => { if (i >= 16) return; const q = 10 * i, nm = sh ? String.fromCharCode(...sh.slice(q, q + 6)).replace(/\0.*$/, '').trim() : '';
        if (p.x.length <= 600 && !p.x.some(v => Math.abs(v) > 1e-3)) return;   /* (an empty cell: sent silent) */
        SM.kit[i] = { x: p.x, enc: p.enc, name: nm || 'SON' + (i + 1), vol: sh ? sh[q + 6] : 100, pit: sh ? (sh[q + 7] << 24 >> 24) : 0, dec: sh ? sh[q + 8] || 127 : 127, ply: sh ? sh[q + 9] || 1 : 1 }; });
      SM.cell = Math.max(0, SM.kit.findIndex(c => c)); SM.x = (SM.kit[SM.cell] || parts[0]).x; wholeSound();
    } else {
      SM.mode = 2; let tot = 0; for (const p of parts) tot += p.x.length; const x = new Float32Array(tot); SM.cuts = []; let o = 0;
      parts.forEach((p, i) => { x.set(p.x, o); o += p.x.length; if (i + 1 < parts.length) SM.cuts.push(o); });
      SM.x = x; SM.a = 0; SM.b = tot; SM.bars = barsFor(partDur());
    }
    SM.lastOf[SM.mode] = k; SM.clean = smSig(); drawSamples(); log(L('onOpened').replace('{n}', slotLabel(k)).replace('{k}', k + 1), 'ok');
  } catch (e) { fail(e); }
}
const noteName = m => ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'][m % 12] + (Math.floor(m / 12) - 1) + (m % 12 === 0 ? ' (do)' : '');
/* the sound's pitch (Hz, 0: none clear): YIN on 4096 samples after its attack, 40..1500 Hz */
function detectPitch(x) {
  const W = 2048, at = Math.min(Math.floor(x.length * 0.15), Math.max(0, x.length - 2 * W)); if (x.length < at + 2 * W) return 0;
  const lo = Math.floor(22050 / 1500), hi = Math.ceil(22050 / 40), d = new Float32Array(hi + 2); let run = 0, best = 0;
  for (let t = 1; t <= hi + 1; t++) { let s = 0; for (let i = 0; i < W; i++) { const v = x[at + i] - x[at + i + t]; s += v * v; } run += s; d[t] = run ? s * t / run : 1; }
  for (let t = lo; t <= hi; t++) if (d[t] < 0.15 && d[t] <= d[t + 1]) { best = t; break; }
  if (!best) return 0;
  const a = d[best - 1], b = d[best], c = d[best + 1], sh = (a - c) / (2 * (a - 2 * b + c) || 1);
  return 22050 / (best + (Math.abs(sh) < 1 ? sh : 0));
}
async function decodeTo(file, rate, norm) {
  const ab = await file.arrayBuffer(), ac = new (window.OfflineAudioContext || window.webkitOfflineAudioContext)(1, 1, rate);
  const buf = await ac.decodeAudioData(ab), n = Math.ceil(buf.duration * rate), oc = new OfflineAudioContext(1, Math.max(1, n), rate);
  const src = oc.createBufferSource(); src.buffer = buf; src.connect(oc.destination); src.start();
  const r = await oc.startRendering(); const x = r.getChannelData(0); let pk = 0; for (const v of x) pk = Math.max(pk, Math.abs(v));
  return pk > 1 || (norm && pk > 0.001) ? x.map(v => v / pk * (norm ? 0.98 : 1)) : x;
}
const GM_IN = [36, 35, 38, 39, 42, 46, 44, 37, 40, 43, 48, 49, 51, 70, 63, 56];
/* a break cut into slices for SLICE (AUTO on its hits, a GRID, or by hand), its bars and tempo, a quality that fits long
 * sounds (22, 16 or 11 kHz), the audio input recorded, REVERSE, a WAV out; once sent, DUST in SLICE on it, the break as its
 * pattern, the tempo. It is sent a zone a slice, each its own sound */
const RATES = [22050, 16000, 11025], CUTMIN = 256;
const bounds = () => [SM.a, ...SM.cuts, SM.b];
/* what goes, in samples at 22.05 kHz: the part kept, the KIT's cells up to its last (an empty one: a short silence), the break's slices; what that takes at a
 * rate, and the room there is for it in the chosen slot (bytes: less its header, the cells' sheet) */
const encOf = (e, x) => e && e.x === x ? e : null;           /* (its bytes for the FM-1, made by BOUNCE or read from it: good while the sound is the same) */
const outParts = () => SM.mode === 1 ? SM.kit.slice(0, SM.kit.reduce((m, c, i) => c ? i + 1 : m, 0)).map(c => c ? { len: c.x.length, x: () => c.x, enc: encOf(c.enc, c.x) } : { len: 512, x: () => new Float32Array(512) })
  : bounds().slice(1).map((v, j) => ({ len: v - bounds()[j], x: () => SM.x.slice(bounds()[j], v), enc: !SM.mode && SM.a === 0 && SM.b === SM.x.length ? encOf(SM.enc, SM.x) : null }));
const partLens = () => outParts().map(p => p.len);
const partBytes = (p, r) => p.enc && p.enc.rate <= r ? p.enc.data.length : curveBytes(Math.ceil(p.len * r / 22050));
const smpNeed = r => outParts().reduce((t, p) => t + partBytes(p, r), 0);
const smpRoom = () => (POOL.ok ? slotRoom(SM.slot) : 0x14000) - 512 - (SM.mode === 1 ? 160 : 0);
const partDur = () => (SM.b - SM.a) / 22050;
const bpmOf = () => SM.bars * 240 / partDur();
function barsFor(dur) { let best = 1, bd = 1e9; for (const n of [1, 2, 4, 8]) { const bpm = n * 240 / dur; if (bpm < 60 || bpm > 200) continue; const d = Math.abs(Math.log(bpm / 112)); if (d < bd) { bd = d; best = n; } } return best; }
function normCuts() {
  const c = SM.cuts.map(v => Math.round(v)).filter(v => v >= SM.a + CUTMIN && v <= SM.b - CUTMIN).sort((p, q) => p - q), o = [];
  for (const v of c) if (!o.length || v - o[o.length - 1] >= CUTMIN) o.push(v);
  SM.cuts = o.slice(0, 15);
}
/* AUTO: the hits (a rise of the bright part, or of the whole), the strongest first, 70 ms apart at least */
function autoCuts(max) {
  const x = SM.x, a = SM.a, b = SM.b, hop = 128, W = 512, nf = Math.floor((b - a - W) / hop);
  SM.cuts = []; if (nf < 8) return;
  const hf = new Float32Array(nf), lo = new Float32Array(nf), odf = new Float32Array(nf);
  for (let f = 0; f < nf; f++) { let eh = 0, el2 = 0; const s = a + f * hop; for (let i = s + 1; i < s + W; i++) { const d = x[i] - x[i - 1]; eh += d * d; el2 += x[i] * x[i]; } hf[f] = Math.log(eh + 1e-7); lo[f] = Math.log(el2 + 1e-7); }
  let mx = 0;
  for (let f = 3; f < nf; f++) { odf[f] = Math.max(0, hf[f] - (hf[f - 1] + hf[f - 2] + hf[f - 3]) / 3) + 0.5 * Math.max(0, lo[f] - (lo[f - 1] + lo[f - 2] + lo[f - 3]) / 3); mx = Math.max(mx, odf[f]); }
  const gap = Math.round(0.07 * 22050 / hop), cand = [];
  for (let f = 3; f < nf; f++) { const v = odf[f]; if (v < mx * 0.15) continue; let pk = true; for (let k = -3; k <= 3; k++) if (k && f + k >= 0 && f + k < nf && odf[f + k] > v) pk = false; if (pk) cand.push([f, v]); }
  cand.sort((p, q) => q[1] - p[1]); const keep = [];
  for (const [f] of cand) { if (keep.length >= max - 1) break; if (keep.some(g => Math.abs(g - f) < gap)) continue; keep.push(f); }
  SM.cuts = keep.map(f => onsetIn(a + f * hop, a + f * hop + W)); normCuts();
}
function onsetIn(s, e) {                                   /* the hit in a window: its first sharp step, a little before, at a zero */
  const x = SM.x; let pk = 0; for (let i = s + 1; i < e; i++) pk = Math.max(pk, Math.abs(x[i] - x[i - 1]));
  let i = s + 1; while (i < e && Math.abs(x[i] - x[i - 1]) < pk * 0.5) i++;
  i = Math.max(SM.a, i - 44); for (let k = 0; k < 66 && i > SM.a + 1; k++, i--) if (x[i] * x[i - 1] <= 0) break;
  return i;
}
function gridCuts(n) { SM.cuts = []; for (let i = 1; i < n; i++) SM.cuts.push(SM.a + (SM.b - SM.a) * i / n); normCuts(); }
function snapCuts() { const st = (SM.b - SM.a) / (SM.bars * 16); SM.cuts = SM.cuts.map(c => SM.a + Math.round((c - SM.a) / st) * st); normCuts(); }
const rateFor = () => SM.quality ? RATES[SM.quality - 1] : RATES.find(r => smpNeed(r) <= smpRoom()) || RATES[2];
function showInfo() {
  if (!SM.info) return; if (SM.boxInfo) SM.boxInfo.textContent = SM.x ? (SM.files[0] ? SM.files[0].name + ' · ' : '') + partDur().toFixed(2) + L('sec') : ''; if (SM.mode === 1 ? !SM.kit.some(c => c) : !SM.x) { SM.info.textContent = ''; return; }
  const n = partLens().reduce((t, m) => t + m, 0), r = rateFor(), b = smpNeed(r), room = smpRoom();
  let t = (n / 22050).toFixed(2) + L('sec') + ' · ' + (r / 1000).toFixed(r % 1000 ? 2 : 0) + ' kHz · ' + Math.ceil(b / 1024) + ' / ' + Math.floor(room / 1024) + ' KB';
  if (b > room) t += ' · ' + L('tooLong') + (curveMost(room) / r).toFixed(1) + L('sec');
  if (SM.mode === 2) t += ' · ' + (SM.cuts.length + 1) + L('slicesN') + ' · ' + bpmOf().toFixed(1) + ' BPM';
  SM.info.textContent = t; if (SM.bpmEl) SM.bpmEl.textContent = '≈ ' + bpmOf().toFixed(1) + ' BPM';
}
function redraw() { drawWave(); drawPads(); showInfo(); }
const pickFiles = () => { const f = $('files'); f.value = ''; f.onchange = () => loadFiles([...f.files]); f.click(); };
function drawSamples() {
  const P = $('tab_samples'); P.innerHTML = '';
  const c = card(P, L('smpTitle'), '', L('smpHelp'), 'wide'); if (SM.mode === 1 && SM.cell === null) SM.cell = 0;
  const top = el('div', 'smptop'); SM.onEl = el('div', 'tools'); top.append(modeTabs(), SM.onEl); c.appendChild(top);
  const r = el('div', 'tools smpwork'), nm = el('input', 'txt'); SM.nmEl = nm; nm.maxLength = 8; nm.value = SM.name; nm.style.width = '110px'; nm.oninput = () => SM.name = nm.value;
  const q = select(L('quals').map((t, i) => [i, t]), SM.quality, v => { SM.quality = +v; showInfo(); }); SM.slotSel = select([], SM.slot); SM.info = el('span', 'dim'); SM.prog = el('b', '');
  r.append(el('span', 'dim', L('sname')), nm); if (SM.mode === 1) r.append(button(L('wsBounceAll'), wsBounceAll, '', L('wsBounceTip')));
  r.append(SM.info, el('span', 'grow'), SM.prog, el('span', 'dim', L('quality')), q, button(L('smpSend'), uploadSamples, 'pri'), SM.slotSel); c.appendChild(r);
  SM.padsEl = el('div', ''); if (SM.mode === 1) c.appendChild(SM.padsEl);
  const shop = el('div', 'shop'); shop.append(wsBox(), voBox()); c.appendChild(shop);   /* the sound, and the voice beside it (workshop.js) */
  if (SM.mode === 0) {                                    /* the root note, plain: a note name, found by ear or by DETECT */
    const rr = el('div', 'tools'); rr.style.marginTop = '6px';
    const ns = select(Array.from({ length: 97 }, (_, i) => [i + 12, noteName(i + 12)]), Math.round(SM.root), v => { SM.root = +v; });
    rr.append(el('b', '', L('rootBig')), ns, button(L('detect'), () => { const f = SM.x && detectPitch(SM.x.subarray(SM.a, SM.b)); if (!f) { log(L('noPitch'), 'bad'); return; }
      const m = 69 + 12 * Math.log2(f / 440); SM.root = Math.round(m * 16) / 16; ns.value = Math.round(SM.root);
      log(L('detected').replace('{n}', noteName(Math.round(m))).replace('{c}', Math.round((m - Math.round(m)) * 100)), 'ok'); }, 'sm'),
      select(L('loops').map((t, i) => [i, t]), SM.loop, v => { SM.loop = +v; drawWave(); })); c.appendChild(rr);
  }
  if (SM.mode === 2) {                                    /* the break's tools */
    const bt = el('div', 'tools'); bt.style.marginTop = '6px';
    const au = select([8, 12, 16].map(n => [n, L('brkUpTo') + ' ' + n]), SM.auto, v => SM.auto = +v);
    const gr = select([4, 8, 16].map(n => [n, String(n)]), SM.grid, v => SM.grid = +v);
    const ba = select([1, 2, 4, 8].map(n => [n, n + ' ' + L('bars')]), SM.bars || 1, v => { SM.bars = +v; showInfo(); });
    SM.bpmEl = el('span', 'dim');
    bt.append(button(L('brkAuto'), () => { if (SM.x) { autoCuts(SM.auto); redraw(); } }, 'sm'), au, button(L('brkGrid'), () => { if (SM.x) { gridCuts(SM.grid); redraw(); } }, 'sm'), gr,
      button(L('brkSnap'), () => { if (SM.x) { snapCuts(); redraw(); } }, 'sm'), button(L('brkClear'), () => { SM.cuts = []; redraw(); }, 'sm'), el('span', 'dim', '·'), ba, SM.bpmEl);
    c.appendChild(bt);
  }
  if (SM.mode === 2) { SM.padsEl = el('div', 'row'); SM.padsEl.style.cssText = 'flex-wrap:wrap;gap:4px;margin-top:6px'; c.appendChild(SM.padsEl); }
  if (SM.mode === 2) {                                    /* once sent */
    const r3 = el('div', 'tools'); const ck = (k, t) => { const l = el('label', 'dim'), i = el('input'); i.type = 'checkbox'; i.checked = SM[k]; i.onchange = () => SM[k] = i.checked; l.append(i, ' ' + t); return l; };
    r3.append(el('span', 'dim', L('after')), ck('doTrack', L('onTrk')), ck('doPat', L('patOn')), ck('doTempo', L('tempoOn')));
    c.appendChild(r3);
  }
  if (SM.mode === 1) c.appendChild(el('div', 'dim', L('kitWhere')));
  const d = el('details', 'onslots'); d.open = SM.map; d.ontoggle = () => SM.map = d.open; d.append(el('summary', '', L('poolTitle'))); SM.slotsEl = el('div', ''); d.append(SM.slotsEl, button(L('smpErase'), eraseSlot, 'red')); c.appendChild(d); drawSlots();
  if (!SM.clean) SM.clean = smSig();
  if (info && (!SM.slots || performance.now() - (SM.readAt || -1e9) > 3000)) readSlots(!SM.slots).then(() => followDust(true)); redraw();
}
function wholeSound() { SM.a = 0; SM.b = SM.x.length; SM.ls = Math.floor(SM.b * 0.1); SM.cuts = []; }   /* (START and END around all of it) */
async function kitFill(k, f) {                            /* a cell of the KIT: its file, its sound, its name */
  try { const x = await decodeTo(f, 22050, SM.norm), o = SM.kit[k]; SM.kit[k] = { x, name: kitFree((f.name || '').replace(/\.[^.]*$/, ''), k), vol: o ? o.vol : 100, pit: o ? o.pit : 0, dec: o ? o.dec : 127, ply: o ? o.ply : 1 }; SM.files = [f]; SM.cell = k; SM.x = x; wholeSound(); wsFresh(); }
  catch (e) { log(L('noAudio') + (f.name || ''), 'bad'); }
}
/* files into the cells: from cell `from` on (dropped there), else into the empty ones from the chosen one on */
async function kitFiles(files, from) {
  let k = from ?? SM.cell ?? 0, first = null; const seek = () => { if (from === undefined) { let n = 0; while (n < 16 && SM.kit[k % 16]) { k++; n++; } if (n === 16) return false; k %= 16; } return k < 16; };
  for (const f of files) { if (!seek()) { log(L('wsKitFull'), 'bad'); break; } await kitFill(k, f); if (first === null && SM.kit[k]) first = k; k++; }
  if (first !== null) wsCell(first); else drawSamples();
}
async function loadFiles(files) {
  if (SM.mode === 1) return kitFiles(files);
  if (SM.x) wsPush(wsSnap()); SM.last = null; SM.files = files; SM.x = null; SM.cuts = []; if (!files.length) return;
  try { SM.x = await decodeTo(files[0], 22050, SM.norm); wholeSound();
    if (DEF_NM.test(SM.name) || SM.name === SM.fileNm) SM.name = SM.fileNm = (files[0].name || '').replace(/\.[^.]*$/, '').toUpperCase().replace(/[^A-Z0-9 ]/g, '').slice(0, 8).trim() || defName(SM.mode, SM.slot);   /* (a name not typed: the file's) */
    SM.bars = barsFor(partDur()); if (SM.mode === 2) autoCuts(SM.auto);
    drawSamples();
  } catch (e) { log(L('noAudio') + (files[0].name || ''), 'bad'); }
}
function drawWave() {
  const cv = SM.cv; if (!cv) return; const W = cv.clientWidth || 800, H = 150, dpr = (typeof devicePixelRatio !== 'undefined' && devicePixelRatio) || 1;
  cv.width = W * dpr; cv.height = H * dpr; const g = cv.getContext('2d'); g.setTransform(dpr, 0, 0, dpr, 0, 0);
  const T = tints(THEX[0]); g.fillStyle = '#000'; g.fillRect(0, 0, W, H); const x = SM.x; if (!x) return;
  const n = x.length, px = i => i / n * W;
  if (SM.mode === 2) { const bd = bounds(); for (let k = 0; k + 1 < bd.length; k++) { g.fillStyle = k === SM.playing ? T.lit : k & 1 ? '#000' : T.line; g.fillRect(px(bd[k]), 0, px(bd[k + 1]) - px(bd[k]), H); } }
  else { g.fillStyle = T.tile; g.fillRect(px(SM.a), 0, px(SM.b) - px(SM.a), H); }
  g.strokeStyle = T.acc; g.beginPath();
  for (let i = 0; i < W; i++) { let mn = 1, mx = -1; const s0 = Math.floor(i / W * n), s1 = Math.max(s0 + 1, Math.floor((i + 1) / W * n)); for (let j = s0; j < s1; j++) { if (x[j] < mn) mn = x[j]; if (x[j] > mx) mx = x[j]; } g.moveTo(i + 0.5, H / 2 - mx * H / 2); g.lineTo(i + 0.5, H / 2 - mn * H / 2); }
  g.stroke();
  const mark = (i, c, t) => { g.fillStyle = c; g.fillRect(px(i) - 1, 0, 2, H); g.font = "600 15px 'Barlow Condensed'"; g.fillText(t, px(i) + 4, 12); };
  const plate = (i, t, right) => { g.font = "600 15px 'Barlow Condensed'"; const w = g.measureText(t).width + 8; g.fillStyle = '#000'; g.fillRect(right ? px(i) - w - 2 : px(i), 0, w + 2, 18); };   /* (the words read over the wave) */
  plate(SM.a, L('start')); mark(SM.a, T.ink, L('start')); plate(SM.b, L('end'), true); g.textAlign = 'right'; g.fillStyle = REDT; g.fillRect(px(SM.b) - 2, 0, 2, H); g.fillText(L('end'), px(SM.b) - 6, 13); g.textAlign = 'left';
  if (!SM.mode && SM.loop) mark(SM.ls, T.value, L('lstart'));
  if (SM.mode === 2) { SM.cuts.forEach(c => { g.fillStyle = T.value; g.fillRect(px(c) - 1, 0, 2, H); }); g.font = "700 15px 'Barlow Condensed'"; g.fillStyle = T.value;
    const bd = bounds(); for (let k = 0; k + 1 < bd.length; k++) g.fillText(String(k + 1), px(bd[k]) + 4, H - 6); }
}
function sliceAt(i) { const bd = bounds(); for (let k = 0; k + 1 < bd.length; k++) if (i >= bd[k] && i < bd[k + 1]) return k; return -1; }
function waveEvents(cv) {
  let which = null;
  const at = ev => { const rc = cv.getBoundingClientRect(); return { i: clamp(Math.round((ev.clientX - rc.left) / rc.width * SM.x.length), 0, SM.x.length), pxOf: v => v / SM.x.length * rc.width, x: ev.clientX - rc.left }; };
  cv.addEventListener('pointerdown', ev => { if (!SM.x) return; const p = at(ev);
    const hs = [['a', SM.a], ['b', SM.b]]; if (!SM.mode && SM.loop) hs.push(['ls', SM.ls]); if (SM.mode === 2) SM.cuts.forEach((c, k) => hs.push([k, c]));
    const d = hs.map(([k, v]) => [k, Math.abs(p.pxOf(v) - p.x)]).sort((u, w) => u[1] - w[1]);
    if (SM.mode === 2 && d[0][1] > 8) { const k = sliceAt(p.i); if (k >= 0) playSlice(k); return; }   /* (between the marks: hear that slice) */
    which = d[0][0]; cv.setPointerCapture(ev.pointerId); move(ev); });
  const move = ev => { if (which === null) return; const i = at(ev).i;
    if (which === 'a') SM.a = Math.min(i, SM.b - 64); else if (which === 'b') SM.b = Math.max(i, SM.a + 64); else if (which === 'ls') SM.ls = i;
    else { const lo = which ? SM.cuts[which - 1] : SM.a, hi = which + 1 < SM.cuts.length ? SM.cuts[which + 1] : SM.b; SM.cuts[which] = clamp(i, lo + CUTMIN, hi - CUTMIN); }
    SM.ls = clamp(SM.ls, SM.a, SM.b - 32); drawWave(); showInfo(); };
  cv.addEventListener('pointermove', move);
  for (const e of ['pointerup', 'pointercancel']) cv.addEventListener(e, () => { if (which === 'a' || which === 'b') { normCuts(); redraw(); } which = null; });
  cv.addEventListener('dblclick', ev => { if (!SM.x || SM.mode !== 2) return; const p = at(ev);   /* double-click: a cut added there, or the one there taken out */
    const k = SM.cuts.findIndex(c => Math.abs(p.pxOf(c) - p.x) <= 8);
    if (k >= 0) SM.cuts.splice(k, 1); else if (SM.cuts.length < 15) { SM.cuts.push(p.i); normCuts(); } else log(L('max16'), 'bad');
    redraw(); });
}
/* the name for cell k, numbered when another cell has it: SNARE, SNARE2 */
function kitFree(t, k) { const nm = kitNm(t) || String(k + 1), has = x => SM.kit.some((c, i) => c && i !== k && c.name === x); if (!has(nm)) return nm; for (let n = 2; ; n++) { const x = nm.slice(0, 6 - String(n).length).trim() + n; if (!has(x)) return x; } }
/* a cell's name as the FM-1 shows it: 6 capitals, letters and digits */
function kitNm(t) { return String(t || '').normalize('NFD').replace(/[̀-ͯ]/g, '').toUpperCase().replace(/[^A-Z0-9 -]/g, ' ').replace(/\s+/g, ' ').trim().slice(0, 6).trim(); }
function hearCell(c) {                                    /* a cell as the FM-1 plays it: its PITCH, its VOLUME, its DECAY */
  const s = playBuf(c.x), g = SM.ctx.createGain(), t = SM.ctx.currentTime; s.disconnect(); s.connect(g); g.connect(SM.ctx.destination);
  s.playbackRate.value = Math.pow(2, c.pit / 12); g.gain.setValueAtTime(c.vol / 100, t);
  if (c.dec < 127) g.gain.setTargetAtTime(0, t, 0.004 * Math.pow(1.05, c.dec));
}
const PLY = ['ONE', 'GATE', 'LOOP', 'TOGGLE'];
function drawPads() {
  const E = SM.padsEl; if (!E) return; E.innerHTML = ''; if (SM.mode === 1) { drawCells(E); return; } if (SM.mode !== 2 || !SM.x) return;
  const bd = bounds(); for (let k = 0; k + 1 < bd.length; k++) { const b = button(String(k + 1), () => playSlice(k), 'sm' + (k === SM.playing ? ' on' : '')); b.title = ((bd[k + 1] - bd[k]) / 22050 * 1000).toFixed(0) + ' ms'; E.appendChild(b); }
}
function playBuf(part, loop, ls) {
  stopSample(); if (!SM.ctx) SM.ctx = new AudioContext(); const ac = SM.ctx, b = ac.createBuffer(1, Math.max(1, part.length), 22050); b.copyToChannel(part, 0);
  const s = ac.createBufferSource(); s.buffer = b; if (loop) { s.loop = true; s.loopStart = ls / 22050; s.loopEnd = part.length / 22050; }
  s.connect(ac.destination); s.start(); SM.src = s; return s;
}
function stopSample() { if (SM.src) try { SM.src.stop(); } catch (e) {} SM.src = null; }
function playSlice(k) { const bd = bounds(); if (k < 0 || k + 1 >= bd.length) return; SM.playing = k; const s = playBuf(SM.x.slice(bd[k], bd[k + 1])); s.onended = () => { if (SM.playing === k) { SM.playing = -1; drawWave(); drawPads(); } }; drawWave(); drawPads(); }
function hearPart(on) {                                  /* the part kept; on: and what follows it (an echo) */
  if (!SM.x) return; const b = on ? SM.x.length : SM.b, lp = !SM.mode && SM.loop && !on;
  wsHead(playBuf(SM.x.slice(SM.a, b), lp, SM.ls - SM.a), SM.a, b - SM.a);
}
function saveWav() {
  if (!SM.x) return; const p = SM.x.slice(SM.a, SM.b), n = p.length, f = new Uint8Array(44 + 2 * n), dv = new DataView(f.buffer);
  const s = (o, t) => { for (let i = 0; i < t.length; i++) f[o + i] = t.charCodeAt(i); };
  s(0, 'RIFF'); dv.setUint32(4, 36 + 2 * n, true); s(8, 'WAVEfmt '); dv.setUint32(16, 16, true); dv.setUint16(20, 1, true); dv.setUint16(22, 1, true);
  dv.setUint32(24, 22050, true); dv.setUint32(28, 44100, true); dv.setUint16(32, 2, true); dv.setUint16(34, 16, true); s(36, 'data'); dv.setUint32(40, 2 * n, true);
  for (let i = 0; i < n; i++) dv.setInt16(44 + 2 * i, clamp(Math.round(p[i] * 32767), -32768, 32767), true);
  save(f, (SM.name || 'SAMPLE').toLowerCase().replace(/\s+/g, '-') + '.wav', 'audio/wav');
}
async function recSample(btn) {                           /* the computer's audio input (a microphone, a line in), then as a file */
  if (SM.rec) { SM.rec.stop(); return; }
  try {
    const st = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: false } });
    const mr = new MediaRecorder(st), parts = [];
    mr.ondataavailable = e => { if (e.data && e.data.size) parts.push(e.data); };
    mr.onstop = () => { st.getTracks().forEach(t => t.stop()); SM.rec = null; SM.name = 'SAMPLE'; loadFiles([new File(parts, 'REC.webm', { type: mr.mimeType || 'audio/webm' })]); };
    mr.start(); SM.rec = mr; btn.textContent = L('smpRecStop'); btn.classList.add('on');
  } catch (e) { SM.rec = null; log(L('noMic') + (e.message || e), 'bad'); }
}
async function resample(x, r) {
  if (r === 22050 || !x.length) return x;
  const n = Math.max(1, Math.ceil(x.length * r / 22050)), oc = new OfflineAudioContext(1, n, r), b = oc.createBuffer(1, x.length, 22050); b.copyToChannel(x, 0);
  const s = oc.createBufferSource(); s.buffer = b; s.connect(oc.destination); s.start(); return (await oc.startRendering()).getChannelData(0);
}
/* a slot's header (engine/sample.h): "FSMP", 2, its zones, its name, its data's length and CRC; kit: the data ends by the cells' sheet, "KCEL" */
const SMP_VER = 2;
function slotHead(zones, data, name, kit) {
  const h = new Uint8Array(480), dv = new DataView(h.buffer), nm = name.toUpperCase().slice(0, 8);
  h.set([0x46, 0x53, 0x4D, 0x50, SMP_VER, 0, zones.length]); for (let i = 0; i < nm.length; i++) h[8 + i] = nm.charCodeAt(i) & 127;
  dv.setUint32(16, data.length, true); dv.setUint32(20, crc32(data), true); if (kit) h.set([0x4B, 0x43, 0x45, 0x4C], 24);
  zones.forEach((z, i) => { const b = 32 + 28 * i; [z.off, z.n, z.ls, z.le, z.rate].forEach((v, j) => dv.setUint32(b + 4 * j, v, true)); dv.setInt16(b + 20, z.root16, true); h.set([z.lo, z.hi, z.looped], b + 25); });
  return h;
}
async function uploadSamples() {
  const k = SM.slot, mode = SM.mode, lp = SM.loop, root = SM.root;
  if (mode === 1 ? !SM.kit.some(c => c) : !SM.x) { log(L('smpNone'), 'bad'); return; }
  if (k !== SM.open && POOL.slots[k] && POOL.slots[k].nz && !confirm(L('smpSure').replace('{k}', k + 1))) return;   /* (the one open here: it is the same one, changed) */
  if (mode === 2 && SM.doPat && !confirm(L('surePat').replace('{t}', trkName(0)))) return;
  const MAX = smpRoom(), R = rateFor(), zones = [], blob = []; let used = 0, kept = 0; liveBusy++;
  try {
    /* what goes: each sound at 22.05 kHz first, then all at the rate that fits */
    const parts = outParts();
    for (let i = 0; i < parts.length; i++) {
      const p = parts[i], enc = p.enc && p.enc.rate <= R ? p.enc : null, r = enc ? enc.rate : R, rate16 = Math.round(r / 44100 * 65536);   /* (a sound already made ready goes as it is) */
      let x = enc ? { length: enc.n } : await resample(p.x(), r);
      const room = curveMost(MAX - used); if (room < 64) { log(L('tooLong') + (kept / R).toFixed(1) + L('sec'), 'bad'); break; }
      if (x.length > room) { x = enc ? ofCurves(enc.data, enc.n).slice(0, room) : x.slice(0, room); log(L('tooLong') + ((kept + room) / R).toFixed(1) + L('sec'), 'bad'); }
      const n = x.length, looped = !mode && lp ? 1 : 0, ls = looped ? clamp(Math.round((SM.ls - SM.a) * r / 22050), 0, n - 2) : n - 1, le = n - 1;
      const nt = mode ? GM_IN[i] : root;
      zones.push({ off: used, n, ls, le, rate: rate16, root16: Math.round(nt * 16), lo: mode ? nt : 0, hi: mode ? nt : 127, looped });
      blob.push(enc && x.length === enc.n ? enc.data : toCurves(x)); used += curveBytes(n); kept += n;
    }
    if (mode === 1) {                                     /* the cells' sheet, the data's last 160 bytes: NAME, VOLUME, PITCH, DECAY, PLAY */
      const sh = new Uint8Array(160);
      for (let i = 0; i < 16; i++) { const c = SM.kit[i] || { name: '', vol: 100, pit: 0, dec: 127, ply: 1 }, nm = kitNm(c.name), q = 10 * i;
        for (let j = 0; j < nm.length; j++) sh[q + j] = nm.charCodeAt(j); sh[q + 6] = clamp(c.vol, 0, 100); sh[q + 7] = clamp(c.pit, -24, 24) & 255; sh[q + 8] = clamp(c.dec, 1, 127); sh[q + 9] = clamp(c.ply, 1, 4); }
      blob.push(sh); used += 160;
    }
    const data = new Uint8Array(used); let o = 0; for (const b of blob) { data.set(b, o); o += b.length; }
    if (DEF_NM.test(SM.name)) SM.name = defName(mode, k);
    await sendSlot(k, slotHead(zones, data, SM.name, mode === 1), data, f => { SM.prog.textContent = Math.floor(f * 100) + ' %'; });
    SM.prog.textContent = ''; log(L('smpDone') + (k + 1) + ' (' + zones.length + L('zones') + ', ' + Math.ceil(data.length / 1024) + ' KB, ' + (R / 1000).toFixed(R % 1000 ? 2 : 0) + ' kHz)', 'ok'); SM.open = SM.seen = k; SM.clean = smSig(); if (SM.nmEl) SM.nmEl.value = SM.name; await readSlots();
    if (mode === 2) await breakOnTrack(k, zones.length);
    if (mode === 1 && SM.doKit) { await slotOnDust(k); log(L('kitPlayed').replace(/\{n\}/g, SM.name), 'ok'); }
  } catch (e) { SM.prog.textContent = ''; fail(e); } finally { liveBusy--; }
}
/* the break sent: DUST in SLICE on it (the only track that plays samples). Its tempo, its pattern (slice k where it
 * was: key k) */
async function breakOnTrack(k, nz) {
  const t = 0, bpm = bpmOf();
  if (SM.doTrack) await slotOnDust(k);
  if (SM.doTempo) { const bp = Math.round(bpm * 10); if (bp >= 300 && bp <= 3000) await retryBusy(() => live(13, bp & 255, bp >> 8, 255), 80); }
  if (SM.doPat) {
    const bd = bounds().slice(0, nz + 1), steps = Math.min(128, SM.bars * 16), tps = steps * 96 / (SM.b - SM.a), notes = [];
    for (let j = 0; j < nz; j++) { const at = Math.round((bd[j] - SM.a) * tps), nx = j + 1 < nz ? Math.round((bd[j + 1] - SM.a) * tps) : steps * 96;
      if (at < steps * 96) notes.push({ at, len: Math.max(6, nx - at - 2), note: 60 + j, vel: 100, cond: 0, rat: 1 }); }
    const P = await retryBusy(() => patRead(t, 255), 80); await retryBusy(() => patWrite(t, P.pt, steps, notes), 80); await retryBusy(() => locksWrite(t, P.pt, []), 80);
  }
  if (SM.doTrack || SM.doPat) log(L('brkDone').replace('{t}', trkName(t)).replace('{how}', 'SLICE').replace('{k}', k + 1), 'ok');
}
async function eraseSlot() { const k = SM.slot; if (!confirm(L('onSureDel').replace('{n}', slotLabel(k)))) return; try { await ask(ED.SAMPLE, [4, k]); readSlots(); } catch (e) { fail(e); } }
/* ---------------------------------------------------------------- projects */
async function refreshInfo() {
  const b = await ask(ED.INFO);
  info = { proto: b[0], used: b[1], ver: b[0] === PROTO ? str(b, 2, 32) : '?' };
  $('s_ver').textContent = info.ver;
  if ($('tab_projects').classList.contains('on')) drawProjects();
  return info;
}
async function dlFile(kind, slot, name) { try { log(name + '…'); const d = await fileRead(kind, slot); save(d, name); log(L('got') + name + ' (' + d.length + ' B)', 'ok'); } catch (e) { fail(e); } }
