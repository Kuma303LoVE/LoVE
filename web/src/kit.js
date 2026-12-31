/* THE KIT of the Samples page, as a whole and cell by cell (its grid: workshop.js):
 *   a right click on a cell: copied, cut, pasted (from one kit to another too), doubled, named, turned round, replaced, emptied;
 *   the same by the keys (Ctrl+C X V D Z, Del, F2); files copied in the computer's folders are pasted in the cells
 *   MATCH LEVELS (as the ear hears: K-weighted, the loud ones' VOLUME down to the quietest), SORT BY NAMES (kick, bd, snare,
 *   hh, open, crash... in the order of PULSE's cells), SHORTEN TO FIT, the kit as a ZIP of WAVs, and back
 *   every change of the kit undone (each cell's own sound: the box's UNDO)
 * and a right click on one of the pool's 24 slots (pool.js): opened, played, copied, pasted, named, deleted. */
words({
  mkKits: 'PULSE plays', mkKitN: 'KIT {n}', mkKitHelp: 'INIT and the factory kits never change. A cell changed on one of them (here or on the FM-1) makes the first KIT still empty a copy of it. Kept with the project.', mkKitClr: 'Back to INIT', mkKitSure: 'Put {x} back to INIT? Its cells are lost.',
  ktCopy: 'COPY', ktCut: 'CUT', ktPaste: 'PASTE', ktPasteSet: 'PASTE ITS SETTINGS ONLY', ktDup: 'DUPLICATE', ktName: 'RENAME', ktRev: 'REVERSE', ktLoud: 'LOUDER', ktWav: 'SAVE AS WAV', ktRepl: 'REPLACE BY A FILE…', ktFiles: 'CHOOSE FILES…', ktDel: 'DELETE', kDel: 'Del', ktOpen: 'OPEN',
  ktUndo: '↶ KIT', ktUndoTip: 'Undo the last change of the kit: a cell pasted, deleted, moved, the levels, the order…', ktHint: 'Right click on a cell: copy, paste, delete…',
  ktMatch: 'MATCH LEVELS', ktMatchTip: 'Each VOLUME set so that every sound is heard as loud, the quietest at 100. Then adjust by ear.', ktSort: 'SORT BY NAMES', ktSortTip: 'The sounds put in the order of the drums by their names (kick, snare, clap, hh, open, tom, crash…), the others after.',
  ktFit: 'SHORTEN TO FIT', ktFitTip: 'The longest sounds shortened, all to the same length, until the whole kit goes into the slot.', ktZip: '⇩ ZIP', ktZipTip: 'The kit on the computer: a WAV a cell and its settings.', ktOpenZip: '⇧ OPEN A ZIP', ktOpenZipTip: 'A kit saved here, or any ZIP of up to 16 sounds.',
  ktMatched: 'Levels matched: adjust by ear.', ktSorted: 'Sorted: ', ktFitted: 'The longest sounds are now {s} s.', ktFits: 'The kit already goes into the slot.', ktNoZip: 'No sound in this ZIP.', ktZipMore: 'Only the first 16 sounds were taken.', ktCopied: '{n} copied.', ktNoRoom: 'No empty slot left.', ktPasted: '{n} is in U{k}.'
});
const KR = 22050, KGMIN = -24;
/* a sound's loudness as the ear hears it (dB): K-weighted, its loudest 100 ms */
function kLoud(y0) {
  const bq = (G, Q, fc, shelf) => { const A = Math.pow(10, G / 40), w = 2 * Math.PI * fc / KR, c = Math.cos(w), al = Math.sin(w) / (2 * Q), r = 2 * Math.sqrt(A) * al;
    const k = shelf ? [A * ((A + 1) + (A - 1) * c + r), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - r), (A + 1) - (A - 1) * c + r, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - r]
      : [(1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al];
    return k.map(v => v / k[3]); };
  const y = Float64Array.from(y0);
  for (const [b0, b1, b2, , a1, a2] of [bq(4, 0.7072, 1682, true), bq(0, 0.5003, 38.1, false)]) {
    let x1 = 0, x2 = 0, y1 = 0, y2 = 0; for (let i = 0; i < y.length; i++) { const x = y[i], v = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = v; y[i] = v; }
  }
  const W = Math.round(KR * 0.1), hop = W >> 2; let best = 1e-12;
  for (let a = 0; a < Math.max(1, y.length - W + hop); a += hop) { let e = 0; for (let i = a; i < Math.min(y.length, a + W); i++) e += y[i] * y[i]; best = Math.max(best, e / W); }
  return 10 * Math.log10(best);
}
/* a file's name -> its pad (-1: none) */
const KWORDS = [[5, /open|\boh\b|ophat|o ?hat/], [6, /pedal|\bph\b|foot/], [4, /clos|\bch\b|\bhh\b|hi ?hat|hihat|\bhat/], [7, /\brim|\brs\b|side ?stick|stick/],
  [3, /clap|\bcp\b|\bclp\b|snap/], [1, /kick ?2|\bbd ?2|sub ?kick/], [0, /kick|\bbd\b|bass ?drum|\bkik\b|\bkck\b/], [8, /snare ?2|\bsd ?2|snr ?2/], [2, /snare|\bsd\b|\bsnr\b/],
  [10, /hi(gh)? ?tom|\bht\b|tom ?h|mid ?tom|\bmt\b|tom ?[23]\b/], [9, /lo(w)? ?tom|\blt\b|floor|tom ?l|tom ?1\b|\btom/], [11, /crash|\bcr\b|\bcy\b|cymbal|splash|china/],
  [12, /ride|\brd\b/], [13, /shak|\bsh\b|maraca|cabasa|tamb|\bshk\b/], [14, /conga|bongo|\bcg\b|\bperc|timbal|djembe/], [15, /cow ?bell|\bcb\b|bell|block|clave|agogo/]];
const KALT = { 0: 1, 1: 0, 2: 8, 8: 2, 3: 8, 4: 6, 6: 4, 5: 4, 7: 3, 9: 10, 10: 9, 11: 12, 12: 11, 13: 14, 14: 13, 15: 14 };
function kLaneOf(name) { const n = String(name).toLowerCase().replace(/\.[a-z0-9]{2,4}$/, '').replace(/[_\-.()[\]]+/g, ' '); for (const [l, re] of KWORDS) if (re.test(n)) return l; return -1; }
/* ZIP: stored files out; stored or deflated in */
function zipOut(files) {
  const enc = new TextEncoder(), loc = [], cen = []; let off = 0;
  for (const f of files) {
    const nm = enc.encode(f.name), c = crc32(f.data), h = new Uint8Array(30 + nm.length), dv = new DataView(h.buffer);
    dv.setUint32(0, 0x04034B50, true); dv.setUint16(4, 20, true); dv.setUint32(14, c, true); dv.setUint32(18, f.data.length, true); dv.setUint32(22, f.data.length, true); dv.setUint16(26, nm.length, true); h.set(nm, 30);
    const e = new Uint8Array(46 + nm.length), de = new DataView(e.buffer);
    de.setUint32(0, 0x02014B50, true); de.setUint16(4, 20, true); de.setUint16(6, 20, true); de.setUint32(16, c, true); de.setUint32(20, f.data.length, true); de.setUint32(24, f.data.length, true);
    de.setUint16(28, nm.length, true); de.setUint32(42, off, true); e.set(nm, 46);
    loc.push(h, f.data); cen.push(e); off += h.length + f.data.length;
  }
  const cl = cen.reduce((a, e) => a + e.length, 0), end = new Uint8Array(22), dz = new DataView(end.buffer);
  dz.setUint32(0, 0x06054B50, true); dz.setUint16(8, files.length, true); dz.setUint16(10, files.length, true); dz.setUint32(12, cl, true); dz.setUint32(16, off, true);
  const all = [...loc, ...cen, end], o = new Uint8Array(all.reduce((a, b) => a + b.length, 0)); let p = 0; for (const b of all) { o.set(b, p); p += b.length; } return o;
}
async function zipIn(b) {
  const v = new DataView(b.buffer, b.byteOffset, b.byteLength); let e = b.length - 22;
  while (e >= 0 && v.getUint32(e, true) !== 0x06054B50) e--;
  if (e < 0) throw new Error('not a ZIP');
  const n = v.getUint16(e + 10, true), out = []; let c = v.getUint32(e + 16, true);
  for (let k = 0; k < n; k++) {
    if (v.getUint32(c, true) !== 0x02014B50) throw new Error('bad ZIP');
    const m = v.getUint16(c + 10, true), size = v.getUint32(c + 20, true), nl = v.getUint16(c + 28, true), xl = v.getUint16(c + 30, true), cl = v.getUint16(c + 32, true), off = v.getUint32(c + 42, true);
    const name = new TextDecoder().decode(b.subarray(c + 46, c + 46 + nl)), lo = off + 30 + v.getUint16(off + 26, true) + v.getUint16(off + 28, true), raw = b.subarray(lo, lo + size);
    if (!name.endsWith('/')) {
      if (m === 0) out.push({ name, data: raw.slice() });
      else if (m === 8 && typeof DecompressionStream !== 'undefined') out.push({ name, data: new Uint8Array(await new Response(new Blob([raw]).stream().pipeThrough(new DecompressionStream('deflate-raw'))).arrayBuffer()) });
    }
    c += 46 + nl + xl + cl;
  }
  return out;
}
function kWav(x) {
  const n = x.length, f = new Uint8Array(44 + 2 * n), dv = new DataView(f.buffer), s = (o, t) => { for (let i = 0; i < t.length; i++) f[o + i] = t.charCodeAt(i); };
  s(0, 'RIFF'); dv.setUint32(4, 36 + 2 * n, true); s(8, 'WAVEfmt '); dv.setUint32(16, 16, true); dv.setUint16(20, 1, true); dv.setUint16(22, 1, true);
  dv.setUint32(24, KR, true); dv.setUint32(28, KR * 2, true); dv.setUint16(32, 2, true); dv.setUint16(34, 16, true); s(36, 'data'); dv.setUint32(40, 2 * n, true);
  for (let i = 0; i < n; i++) dv.setInt16(44 + 2 * i, clamp(Math.round(x[i] * 32767), -32768, 32767), true);
  return f;
}
/* ---------------------------------------------------------------- the kit's own undo: which sound is in which cell, and of the
 * sounds an action changes, what they were (what was done to the others since stays) */
Object.assign(SM, { kHist: [], kRedo: [], clip: null, clipSlot: null });
const kSnap = (cells = []) => ({ kit: SM.kit.slice(), cell: SM.cell, was: cells.filter(Boolean).map(c => [c, { ...c }]) });
function kDo(cells) { SM.kHist.push(kSnap(cells)); if (SM.kHist.length > 40) SM.kHist.shift(); SM.kRedo = []; }
function kFresh() { SM.kHist = []; SM.kRedo = []; }
function kBack(from, to) {
  if (SM.busyB) return; const s = from.pop(); if (!s) return; to.push(kSnap(s.was.map(w => w[0])));
  SM.kit = s.kit.slice(); for (const [c, w] of s.was) Object.assign(c, w); wsCell(s.cell ?? 0);
}
/* ---------------------------------------------------------------- a cell */
const kName = c => c.src || c.name;                          /* (its file's name, longer, while it has not been typed) */
function kCopy(k = SM.cell) { const c = SM.kit[k]; if (!c) return false; SM.clip = { ...c }; log(L('ktCopied').replace('{n}', c.name), 'ok'); return true; }
function kDelete(k = SM.cell) { if (!SM.kit[k]) return; kDo(); SM.kit[k] = null; wsCell(k); }
function kPaste(k = SM.cell, c = SM.clip) { if (!c) return; kDo(); SM.kit[k] = { ...c }; SM.kit[k].name = kitFree(c.name, k); wsCell(k); hearCell(SM.kit[k]); }
function kPasteSet(k = SM.cell) { const c = SM.kit[k], s = SM.clip; if (!c || !s) return; kDo([c]); for (const p of ['vol', 'pit', 'dec', 'ply']) c[p] = s[p]; wsCell(k); hearCell(c); }
function kDouble(k = SM.cell) {                             /* in the next empty cell */
  const c = SM.kit[k]; if (!c) return; let to = -1; for (let i = 1; i < 16 && to < 0; i++) if (!SM.kit[(k + i) % 16]) to = (k + i) % 16;
  if (to < 0) log(L('wsKitFull'), 'bad'); else kPaste(to, c);
}
function kRename() { const n = $('cellname'); if (n) { n.focus(); n.select(); } }
const kTool = t => { wholeSound(); wsTool(TOOLS.find(x => x[0] === t)); };
function kPick(k, many) { const f = $('files'); f.value = ''; f.multiple = !!many; f.onchange = () => { f.multiple = true; kitFiles([...f.files], k); }; f.click(); }
function cellMenu(k, x, y) {
  if (k !== SM.cell) wsCell(k); const c = SM.kit[k], p = SM.clip;
  ctxMenu(x, y, (k + 1) + (c ? ' · ' + c.name : ''), c ? [
    ['ktCopy', () => kCopy(k), 'Ctrl+C'], ['ktCut', () => { kCopy(k); kDelete(k); }, 'Ctrl+X'], p && ['ktPaste', () => kPaste(k), 'Ctrl+V'], p && ['ktPasteSet', () => kPasteSet(k)], ['ktDup', () => kDouble(k), 'Ctrl+D'], '-',
    ['ktName', kRename, 'F2'], ['ktRev', () => kTool('REVERSE')], ['ktLoud', () => kTool('LOUDER')], !encOf(c.enc, c.x) && ['wsBounce', () => { wholeSound(); wsBounce(); }], ['ktRepl', () => kPick(k)], ['ktWav', () => save(kWav(c.x), c.name.toLowerCase().replace(/\s+/g, '-') + '.wav', 'audio/wav')], '-',
    ['ktDel', () => kDelete(k), 'Del', 'red']]
    : [p && ['ktPaste', () => kPaste(k), 'Ctrl+V'], ['ktFiles', () => kPick(k, true)]]);
}
/* the keys, on the KIT and out of a text being typed; copy, cut and paste by the browser's own events: what was copied last,
 * here or in the computer's folders, is what is pasted */
const kHere = e => tab === 'samples' && SM.mode === 1 && SM.cell !== null && !(e.target && (/SELECT|TEXTAREA/.test(e.target.tagName) || (e.target.tagName === 'INPUT' && !/range|checkbox/.test(e.target.type))));
if (typeof window !== 'undefined') {
  window.addEventListener('keydown', e => {
    if (!kHere(e) || e.repeat) return; const mod = e.ctrlKey || e.metaKey, k = e.key.toLowerCase(), m = $('clipmenu');
    if (mod && k === 'z' && !e.shiftKey) { if (SM.hist.length) wsBack(SM.hist, SM.redo); else kBack(SM.kHist, SM.kRedo); }
    else if (mod && (k === 'y' || k === 'z')) { if (SM.redo.length) wsBack(SM.redo, SM.hist); else kBack(SM.kRedo, SM.kHist); }
    else if (mod && k === 'd') kDouble(); else if (mod) return;
    else if (k === 'delete' || k === 'backspace') kDelete(); else if (k === 'f2') kRename(); else return;
    e.preventDefault(); if (m) m.remove();
  });
  for (const ev of ['copy', 'cut']) window.addEventListener(ev, e => {
    if (!kHere(e) || String(getSelection()) || !kCopy()) return; e.preventDefault(); e.clipboardData.setData('text/plain', 'LoVE ' + SM.clip.name); if (ev === 'cut') kDelete(); });
  window.addEventListener('paste', e => { if (!kHere(e)) return; const f = [...e.clipboardData.files]; if (!f.length && !SM.clip) return; e.preventDefault(); if (f.length) kitFiles(f, SM.cell); else kPaste(); });
}
/* ---------------------------------------------------------------- the whole kit */
function kMatch() {
  const cs = SM.kit.filter(Boolean); if (cs.length < 2) return; const ls = cs.map(c => kLoud(c.pit ? speed(c.x, 2 ** (c.pit / 12)) : c.x)), tg = Math.max(Math.min(...ls), Math.max(...ls) + KGMIN);
  kDo(cs); cs.forEach((c, i) => { c.vol = clamp(Math.round(100 * 10 ** ((tg - ls[i]) / 20)), 1, 100); }); log(L('ktMatched'), 'ok'); wsCell(SM.cell);
}
function kSort() {
  const cs = SM.kit.filter(Boolean), o = Array(16).fill(null), rest = [], cur = SM.kit[SM.cell]; if (!cs.length) return;
  for (const c of cs) { const l = kLaneOf(kName(c)); if (l >= 0 && !o[l]) o[l] = c; else if (l >= 0 && !o[KALT[l]]) o[KALT[l]] = c; else rest.push(c); }
  for (const c of rest) o[o.indexOf(null)] = c;
  kDo(); SM.kit = o; log(L('ktSorted') + o.map((c, i) => c && (i + 1) + ' ' + c.name).filter(Boolean).join(', '), 'ok'); wsCell(cur ? o.indexOf(cur) : o.findIndex(Boolean));
}
/* what a cell cut to m samples takes at the rate r (a sound already made ready keeps its own, lower) */
const kRateOf = (c, r) => Math.min(r, (encOf(c.enc, c.x) || { rate: r }).rate);
const kCutBytes = (c, m, r) => m >= c.x.length ? partBytes({ len: c.x.length, enc: encOf(c.enc, c.x) }, r) : curveBytes(Math.ceil(m * kRateOf(c, r) / SR));
const kFitRate = () => SM.quality ? RATES[SM.quality - 1] : SR;
async function kFit() {                                     /* at the QUALITY chosen (AUTO: the best one) */
  if (SM.busyB) return; const r = kFitRate(), room = smpRoom(), parts = outParts(), cs = SM.kit.filter(Boolean); if (!cs.length) return;
  if (smpNeed(r) <= room) { log(L('ktFits')); return; }
  const holes = SM.kit.slice(0, parts.length).filter(c => !c).length * curveBytes(Math.ceil(512 * r / SR)), sum = m => holes + cs.reduce((a, c) => a + kCutBytes(c, m, r), 0);
  let lo = 64, hi = Math.max(...cs.map(c => c.x.length)); while (lo < hi) { const m = (lo + hi + 1) >> 1; if (sum(m) <= room) lo = m; else hi = m - 1; }
  const long = cs.filter(c => c.x.length > lo); SM.busyB = true; kDo(long);
  try { for (const c of long) { const rr = kRateOf(c, r), x = c.x.slice(0, lo); fadeEnds(x, 0, 88); if (encOf(c.enc, c.x)) { const b = await bounceOf(x, { whole: true, rate: rr }); c.x = b.x; c.enc = b.enc; } else c.x = x; } }
  catch (e) { fail(e); } finally { SM.busyB = false; }
  log(L('ktFitted').replace('{s}', (lo / SR).toFixed(2)), 'ok'); wsCell(SM.cell);
}
/* the ZIP: "NAME/01 KICK.wav", the number its cell, and the settings (kit.json); any other ZIP: by its files' numbers, else by their names */
function kZip() {
  if (!SM.kit.some(Boolean)) return; const nm = SM.name || 'KIT', set = {}, files = [];
  SM.kit.forEach((c, k) => { if (!c) return; set[k + 1] = { name: c.name, vol: c.vol, pit: c.pit, dec: c.dec, ply: c.ply }; files.push({ name: nm + '/' + String(k + 1).padStart(2, '0') + ' ' + c.name + '.wav', data: kWav(c.x) }); });
  files.push({ name: nm + '/kit.json', data: new TextEncoder().encode(JSON.stringify(set)) }); save(zipOut(files), nm.toLowerCase().replace(/\s+/g, '-') + '-kit.zip', 'application/zip');
}
async function kOpenZip(b, name) {
  try {
    const all = (await zipIn(b)).filter(x => !/(^|\/)(__MACOSX\/|\._)/.test(x.name)), fs = all.filter(x => /\.(wav|aif|aiff|mp3|flac|ogg|m4a)$/i.test(x.name)), base = x => x.name.split('/').pop();   /* (a Mac's ZIP: its "._" twins are no sounds) */
    if (!fs.length) { log(L('ktNoZip'), 'bad'); return; } if (smDirty() && !confirm(L('wsLeave'))) return;
    let set = {}; try { const j = all.find(x => base(x) === 'kit.json'); if (j) set = JSON.parse(new TextDecoder().decode(j.data)) || {}; } catch (e) { set = {}; }
    fs.sort((p, q) => p.name < q.name ? -1 : 1); if (fs.length > 16) log(L('ktZipMore'), 'bad');
    const l = fs.slice(0, 16), num = l.map(x => +(/^(\d{1,2})[ _.-]/.exec(base(x)) || [])[1] || 0), own = num.every((n, i) => n >= 1 && n <= 16 && num.indexOf(n) === i), kept = Object.keys(set).length > 0, kit = Array(16).fill(null);
    for (let i = 0; i < l.length; i++) {
      const f = new File([l[i].data], base(l[i])), s = (own && set[num[i]]) || {}, n = (v, lo, hi, d) => Number.isFinite(v) ? clamp(Math.round(v), lo, hi) : d; let x; try { x = await decodeTo(f, SR, kept ? false : SM.norm); } catch (e) { log(L('noAudio') + f.name, 'bad'); continue; }
      const src = f.name.replace(/\.[^.]*$/, '').replace(/^\d{1,2}[ _.-]+/, '') || f.name;
      kit[own ? num[i] - 1 : i] = { x, src, name: kitNm(s.name || src), vol: n(s.vol, 0, 100, 100), pit: n(s.pit, -24, 24, 0), dec: n(s.dec, 1, 127, 127), ply: n(s.ply, 1, 4, 1) };
    }
    if (!kit.some(Boolean)) return; SM.mode = 1; smNew(); SM.kit = kit; kit.forEach((c, k) => { if (c) c.name = kitFree(c.name, k); });
    const t = String(name || '').replace(/\.zip$/i, '').replace(/-(drum)?kit$/i, '').toUpperCase().replace(/[^A-Z0-9 ]/g, ' ').trim().slice(0, 8).trim(); if (t) SM.name = t;
    if (!own) { kSort(); kFresh(); } wsCell(SM.kit.findIndex(Boolean));
  } catch (e) { fail(e); }
}
function kitTools() {
  const r = el('div', 'tools'), n = SM.kit.filter(Boolean).length, b = (k, f, off, cls = 'sm') => { const x = button(L(k), f, cls, L(k + 'Tip')); x.disabled = off; return x; };
  r.append(b('ktUndo', () => kBack(SM.kHist, SM.kRedo), !SM.kHist.length), b('ktMatch', kMatch, n < 2), b('ktSort', kSort, !n), b('ktFit', kFit, !n || smpNeed(kFitRate()) <= smpRoom()), b('ktZip', kZip, !n), b('ktOpenZip', () => pick((d, nm) => kOpenZip(d, nm), '.zip'), false), el('span', 'dim', L('ktHint')));
  return r;
}
/* ---------------------------------------------------------------- the pool's 24 slots */
const slotFull = k => !!(POOL.slots[k] && POOL.slots[k].nz);
async function slotGo(k) { if (k === SM.open && !smDirty()) return; if (smDirty() && !confirm(L('wsLeave'))) return; await openSlot(k); }
async function slotPlay(k) { try { await slotOnDust(k); SM.on = SM.seen = k; drawSlots(); log(L(slotKind(k) === 1 ? 'kitPlayed' : 'onPlayed').replace(/\{n\}/g, slotLabel(k)), 'ok'); } catch (e) { fail(e); } }
async function slotDel(k) { if (!confirm(L('onSureDel').replace('{n}', slotLabel(k)))) return; try { await retryBusy(() => ask(ED.SAMPLE, [4, k]), 80); const here = k === SM.open; if (here) smNew(); await readSlots(); if (here) drawSamples(); } catch (e) { fail(e); } }
async function slotCopy(k) { try { SM.clipSlot = { d: await smpRead(k), nm: slotLabel(k) }; log(L('ktCopied').replace('{n}', SM.clipSlot.nm), 'ok'); return true; } catch (e) { fail(e); return false; } }
async function slotPaste(k) {                               /* as it is on the FM-1, its name numbered if another slot has it */
  const c = SM.clipSlot; if (!c || (slotFull(k) && !confirm(L('smpSure').replace('{k}', k + 1)))) return;
  const has = n => POOL.slots.some((s, i) => i !== k && s.nz && slotLabel(i) === n); let nm = c.nm.slice(0, 8); for (let i = 2; has(nm); i++) nm = c.nm.slice(0, 8 - String(i).length).trim() + i;
  const h = c.d.slice(0, 480); for (let i = 0; i < 8; i++) h[8 + i] = i < nm.length ? nm.charCodeAt(i) & 127 : 0;
  liveBusy++; try { await sendSlot(k, h, c.d.slice(512), f => { SM.prog.textContent = Math.floor(f * 100) + ' %'; }); log(L('ktPasted').replace('{n}', nm).replace('{k}', k + 1), 'ok'); } catch (e) { fail(e); } finally { liveBusy--; SM.prog.textContent = ''; }
  await readSlots(); if (k === SM.open && !smDirty()) await openSlot(k);
}
async function slotDouble(k) { const to = POOL.slots.findIndex(s => !s.nz); if (to < 0) { log(L('ktNoRoom'), 'bad'); return; } const was = SM.clipSlot; if (await slotCopy(k)) await slotPaste(to); SM.clipSlot = was; }
function slotMenu(k, x, y) {
  const p = SM.clipSlot, paste = p && ['ktPaste', () => slotPaste(k)]; if (!slotFull(k) && !p) return;
  ctxMenu(x, y, 'U' + (k + 1) + (slotFull(k) ? ' · ' + slotLabel(k) : ''), slotFull(k) ? [['ktOpen', () => slotGo(k)], ['onPlay', () => slotPlay(k)], '-', ['ktCopy', () => slotCopy(k)], paste, ['ktDup', () => slotDouble(k)], ['ktName', () => renameSlot(k)], '-', ['ktDel', () => slotDel(k), '', 'red']] : [paste]);
}
