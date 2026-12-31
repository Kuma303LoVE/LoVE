/* SPDX-License-Identifier: GPL-3.0-only
 * The sample pool (app/pool.h): 24 slots in the FM-1's flash, each as long as its sample, in two rooms (396 KB
 * and 24 KB). SAMPLE 0 tells the pool and each slot: its zones, name, data, place, the most it may take, where it is.
 * A slot is sent as BEGIN (its whole size: the FM-1 finds it a place), DATA, END (the header). Shared by the samples,
 * the kit maker and the library. */
words({
  poolTitle: 'Sample memory', poolFree: '{f} KB free of {t} KB (about {s} s at 22 kHz) · the longest place: {l} KB ({ls} s)',
  poolFull: 'Not enough room in one place: {n} KB wanted, {l} KB at most for this slot. Empty a slot, or shorten the sound.',
  poolHint: 'Each bar is a slot, as long as its sample. Click one to choose it.', poolMost: 'up to {m} KB here ({ms} s)',
  poolBanks: 'Your DX7 banks take {b} KB of it.', poolTidy: 'MOVE THE BANKS UP', poolTidyTip: 'Writes your DX7 banks 2-8 again: each goes to the very end of the memory, the big room stays whole for your samples.', poolTidied: 'DX7 banks moved to the end of the memory.'
});
/* KB of the pool as seconds of sound at 22.05 kHz */
const poolSec = kb => Math.floor(curveMost(kb * 1024) / 22050);
const POOL_N = 24, POOL_ROOMS = [[0, 396], [484, 508]], POOL_COL = 'var(--t1)';   /* (KB from the pool's start: app/pool.c) */
const POOL = { ok: false, total: 0, free: 0, largest: 0, slots: [] };
const slotLabel = k => { const s = POOL.slots[k]; return s && s.nz && s.name ? s.name : 'U' + (k + 1); };
async function readPool() {
  try {
    const b = await ask(ED.SAMPLE, [0]), n = b[1];
    POOL.slots = []; POOL.total = u16(b, 3); POOL.free = u16(b, 5); POOL.largest = u16(b, 7);
    for (let i = 0; i < n; i++) { const o = 9 + 17 * i; POOL.slots.push({ nz: b[o], name: str(b, o + 1, 8), kb: u16(b, o + 9), place: u16(b, o + 11), most: u16(b, o + 13), at: u16(b, o + 15) * 4 }); }
    await sndsRead(0);                                     /* (what each is: slotKind) */
    POOL.ok = true;
  } catch (e) { POOL.ok = false; }
  return POOL;
}
/* the most a sample may take in slot k, its header included (bytes) */
const slotRoom = k => (POOL.slots[k] ? POOL.slots[k].most * 1024 : 0);
/* the first empty slot (else the current one) */
const firstEmpty = cur => { const i = POOL.slots.findIndex(s => !s.nz); return i >= 0 ? i : cur; };
/* a slot to the FM-1: its header (480 bytes) and its data; prog(fraction) while it goes */
async function sendSlot(k, h, data, prog) {
  const total = 512 + data.length;
  if (POOL.ok && total > slotRoom(k)) throw new Error(L('poolFull').replace('{n}', Math.ceil(total / 1024)).replace('{l}', POOL.slots[k].most));
  await retryBusy(() => ask(ED.SAMPLE, [1, k, ...w32(total)]), 80);
  for (let off = 0; off < data.length; off += 384) { await ask(ED.SAMPLE, [2, k, ...w32(off), ...data.slice(off, off + 384)]); if (prog) prog(off / data.length); }
  await ask(ED.SAMPLE, [3, k, ...h]);
}
/* your DX7 banks 2..8 written again: the FM-1 puts each as high as it goes (app/pool.c), so they leave the
 * samples' big room whole */
async function poolTidy() {
  const l = await bankList();
  for (let b = 1; b < l.length; b++) if (l[b].on) { const img = await retryBusy(() => bankRead(b), 80); await retryBusy(() => bankWrite(b, img), 80); }
}
/* a menu at the pointer: items = [its word, what it does, its key, its class], '-' a line, null left out */
function ctxMenu(x, y, title, items) {
  let m = $('clipmenu'); if (m) m.remove(); const off = e => { if (e.type === 'keydown' ? e.key === 'Escape' : !m.contains(e.target)) shut(); }, shut = () => { m.remove(); for (const t of ['pointerdown', 'keydown']) document.removeEventListener(t, off, true); };
  m = el('div', 'menu'); m.id = 'clipmenu'; wear(m, THEX[0]); m.style.cssText += ';position:fixed;left:0;top:0;z-index:50'; m.appendChild(el('div', 'dim mt', title));
  for (const it of items) { if (it === '-') { m.appendChild(el('hr')); continue; } if (!it) continue;
    const b = el('div', 'mi' + (it[3] ? ' ' + it[3] : '')); b.append(el('span', '', L(it[0])), el('span', 'dim', it[2] === 'Del' ? L('kDel') : it[2] || '')); b.onclick = () => { shut(); it[1](); }; m.appendChild(b); }
  m.oncontextmenu = e => e.preventDefault(); document.body.appendChild(m); const r = m.getBoundingClientRect(); m.style.left = Math.max(4, Math.min(x, innerWidth - r.width - 4)) + 'px'; m.style.top = Math.max(4, Math.min(y, innerHeight - r.height - 4)) + 'px';
  for (const t of ['pointerdown', 'keydown']) document.addEventListener(t, off, true); return m;
}
const onCtx = (d, f) => { d.oncontextmenu = e => { e.preventDefault(); if (!learnMode) f(e.clientX, e.clientY); }; return d; };
/* the pool drawn: the two rooms, each slot a bar where it is (its data dark in its place), the free room; onPick(k) */
function poolMap(sel, onPick) {
  const w = el('div', 'poolmap');
  const head = el('div', 'row'); head.append(el('b', '', L('poolTitle')));
  if (POOL.ok) head.append(el('span', 'dim', L('poolFree').replace('{f}', POOL.free).replace('{t}', POOL.total).replace('{l}', POOL.largest).replace('{s}', poolSec(POOL.free)).replace('{ls}', poolSec(POOL.largest))));
  const bkb = POOL.ok ? POOL.total - POOL.free - POOL.slots.reduce((a, s) => a + s.place, 0) : 0;   /* what no sample slot holds: the DX7 banks */
  if (bkb > 0) head.append(el('span', 'dim', ' ' + L('poolBanks').replace('{b}', bkb)), button(L('poolTidy'), async () => { try { await poolTidy(); log(L('poolTidied'), 'ok'); } catch (e) { fail(e); } await readPool(); if (onPick) onPick(sel); }, 'sm', L('poolTidyTip')));
  w.appendChild(head);
  if (!POOL.ok) return w;
  const bar = el('div', ''); bar.style.cssText = 'display:flex;gap:6px;margin:6px 0 2px;height:34px';
  for (const [a, b] of POOL_ROOMS) {
    const room = el('div', ''); room.style.cssText = 'position:relative;flex:' + (b - a) + ' 1 0;border:1px solid var(--line);overflow:hidden';
    POOL.slots.forEach((s, k) => {
      if (!s.place || s.at < a || s.at >= b) return;
      const d = el('div', ''); d.title = slotLabel(k) + ' · U' + (k + 1) + ' · ' + s.kb + ' / ' + s.place + ' KB';
      d.style.cssText = 'position:absolute;top:2px;bottom:2px;cursor:pointer;overflow:hidden;font-size:15px;line-height:30px;padding-left:3px;white-space:nowrap;color:#0A0A0C;' +
        'left:' + ((s.at - a) / (b - a) * 100) + '%;width:calc(' + (s.place / (b - a) * 100) + '% - 2px);background:' + (k === sel ? 'var(--ink)' : POOL_COL);
      d.textContent = s.place >= 12 ? slotLabel(k) : '';
      d.onclick = () => onPick && onPick(k); onCtx(d, (x, y) => slotMenu(k, x, y));
      room.appendChild(d);
    });
    bar.appendChild(room);
  }
  w.appendChild(bar);
  w.appendChild(el('div', 'dim', L('poolHint'))); w.lastChild.style.fontSize = '15px';
  return w;
}
/* the 24 slots to choose from: name, size, the most it may take */
function slotGrid(sel, onPick) {
  const g = el('div', 'slots'); g.style.cssText = 'display:grid;grid-template-columns:repeat(auto-fill,minmax(128px,1fr));gap:6px;margin-top:6px';
  for (let k = 0; k < (POOL.slots.length || POOL_N); k++) {
    const s = POOL.slots[k], d = el('div', 'slot' + (k === sel ? ' on' : '')); d.style.cursor = 'pointer';
    d.append(el('b', '', 'U' + (k + 1) + ' '), el('span', s && s.nz ? '' : 'dim', s && s.nz ? s.name : L('emptySlot')), el('br'),
      el('span', 'dim', s && s.nz ? s.kb + ' KB · ' + s.nz + L('zones') : s && k === sel ? L('poolMost').replace('{m}', s.most).replace('{ms}', poolSec(s.most)) : ''));   /* (an empty slot: its room only when chosen, the same for all) */
    d.lastChild.style.fontSize = '15px';
    d.onclick = () => onPick(k); onCtx(d, (x, y) => slotMenu(k, x, y)); if (s && s.nz) { d.ondblclick = () => renameSlot(k); d.title = L('onRen'); } g.appendChild(d);   /* (double-click: rename) */
  }
  return g;
}
