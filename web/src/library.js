/* Library: your 32 sounds (renamed, moved, erased, their kind, saved to a file and back), your 16 favourites (first in
 * PRESETS), the FM-1's sounds listed. Drum kit: PULSE's kit, each pad's TUNE and DECAY, each cell in depth. */
words({
  libTitle: 'Your sounds', libHelp: 'Your 32 places (on the FM-1: SAVE, then SELECT to USER; to play them: SOUNDS, category YOURS). Rename, choose the kind, move (↑), erase, put on the track chosen (▶). Nothing changes on the FM-1 until SEND.\nTO A FILE / FROM A FILE: all 32 (with your favourites), as the FM-1 keeps them.',
  read: 'READ', send: 'SEND TO THE FM-1', toFile: 'TO A FILE', fromFile: 'FROM A FILE', uErase: 'erase', onTrack: '▶ track', empty: '(empty)',
  sent: 'Your sounds sent: the FM-1 saves them.', notUs: 'Not a file of your sounds (.s3u).', usMoved: 'Your sounds changed on the FM-1 since this page read them. Replace them all with this list? (Cancel, then READ, to start from what is there.)',
  favs: 'Your favourites', favHelp: 'The 16 sounds PRESETS shows first (on the FM-1: SOUNDS, category FAVS; KNOB 4 adds one or takes it out, KNOB 3 moves it). Add one from the lists; ↑ moves it, × takes it out. Sent with your sounds (SEND).', favFull: '16 favourites already.',
  lists: 'The FM-1\'s lists', listsHelp: 'Each track\'s sounds, as its SOUNDS page lists them. ▶: on that track. ★: into your favourites.',
  kitsTitle: 'Drum kit', kitsHelp: 'PULSE is all synthesis (a kit of samples goes to DUST, as a KIT: Samples tab). PULSE PLAYS: INIT, the factory kits 606 707 808 909 BREAK, or one of your 4 kits. The pads: TUNE (−8..+7) and DECAY (−4..+3) of each sound, heard at once; ▶ plays it. They are kept with the project (and the pattern) as on the FM-1.',
  tune: 'TUNE', dec: 'DECAY', resetPads: 'all to 0',
  cellTitle: 'Kit sounds, in depth', cellHelp: 'Each cell of PULSE with all of its engine, as the FM-1\'s pages (EDIT: SOUND SOURCE HIT MIX; LFO: FILTER; ENV: AMP). Choose a cell, then its MODEL (DRUM SNARE CLAP HAT OPEN HAT CYMBAL BELL: a new model starts from its own values) and every knob it has (only the model\'s own are shown). Heard after each change. On INIT or a factory kit, the first change makes the first empty KIT a copy of it, as on the FM-1. LEVEL PAN VELO CHOKE belong to the sound\'s place, not to the kit.', cellPlay: '▶ PLAY'
});
const US_N = 32, US_REC = 80, US_LEN = 8 + US_N * US_REC, US_FILE = US_LEN + 2 + 32;
/* your sounds' bank as the FM-1 keeps it; none yet ("nothing there"): an empty one, all places free */
async function usFile() {
  try { return await fileRead(1, 0); }
  catch (e) {
    if (e.message !== L('err')[3]) throw e;
    const f = new Uint8Array(US_FILE); f.set([0x53, 0x33, 0x55, 0x53, 1, US_N, 0, 0]); f[US_LEN] = 0x46; f[US_LEN + 1] = 0x56; f.fill(0xFF, US_LEN + 2); return f;
  }
}
const LIB = { f: null, crc: 0, recs: [], fav: [] };     /* crc: the bank as last read from the FM-1 */
function usParse(f) {
  if (!f || f.length < US_LEN || f[0] !== 0x53 || f[1] !== 0x33 || f[2] !== 0x55 || f[3] !== 0x53) return false;
  const full = new Uint8Array(US_FILE); full.set(f.slice(0, Math.min(f.length, US_FILE)));
  if (f.length < US_FILE || f[US_LEN] !== 0x46 || f[US_LEN + 1] !== 0x56) { full[US_LEN] = 0x46; full[US_LEN + 1] = 0x56; for (let i = 0; i < 16; i++) { full[US_LEN + 2 + 2 * i] = 0xFF; full[US_LEN + 3 + 2 * i] = 0xFF; } }
  LIB.f = full; LIB.recs = []; for (let k = 0; k < US_N; k++) LIB.recs.push(full.slice(8 + k * US_REC, 8 + (k + 1) * US_REC));
  LIB.fav = []; for (let i = 0; i < 16; i++) { const v = u16(full, US_LEN + 2 + 2 * i); if (v !== 0xFFFF) LIB.fav.push(v); }
  return true;
}
function usBytes() {
  const f = LIB.f.slice(); f.set([0x53, 0x33, 0x55, 0x53, 1, US_N, 0, 0]);
  LIB.recs.forEach((r, k) => f.set(r, 8 + k * US_REC));
  f[US_LEN] = 0x46; f[US_LEN + 1] = 0x56; for (let i = 0; i < 16; i++) { const v = i < LIB.fav.length ? LIB.fav[i] : 0xFFFF; f[US_LEN + 2 + 2 * i] = v & 255; f[US_LEN + 3 + 2 * i] = v >> 8; }
  return f;
}
const recName = r => r[0] === 0xA5 ? str(r, 4, 12) : '';
const favTrk = v => v >= 1000 && v < 1000 + US_N ? trkOfEng(LIB.recs[v - 1000][1]) : SHOWN.findIndex(t => SNDS[t].some(x => x.v === v));   /* the track whose sound it is; -1: not known yet */
const favName = v => (v >= 1000 && v < 1000 + US_N && recName(LIB.recs[v - 1000])) || sndName(v);
async function libRead() {
  try { const f = await usFile(); if (!usParse(f)) throw new Error(L('notUs')); LIB.crc = crc32(f); await libLists(); drawLibrary(); } catch (e) { fail(e); }
}
async function libLists() { for (const t of SHOWN) await sndsRead(t); if (LIB.draw) LIB.draw(); }   /* the FM-1's sounds as they are now */
/* all of them written; what the FM-1 kept since this page read them is not lost without asking */
async function libSend() {
  if (!LIB.f) return;
  try {
    if (LIB.crc && crc32(await usFile()) !== LIB.crc && !confirm(L('usMoved'))) return;
    const f = usBytes(); await fileWrite(1, 0, f); LIB.crc = crc32(f); log(L('sent'), 'ok'); await retryBusy(() => readNames());
  } catch (e) { fail(e); }
}
function drawLibrary() {
  const P = $('tab_library'); P.innerHTML = '';
  const cards = el('div', 'cards'); cards.style.gridTemplateColumns = 'minmax(0,3fr) minmax(280px,2fr)'; P.appendChild(cards);
  const left = el('div'), right = el('div'); left.style.cssText = right.style.cssText = 'display:flex;flex-direction:column;gap:12px;min-width:0'; cards.append(left, right);
  const c = card(left, L('libTitle'), '', L('libHelp'));
  const r = el('div', 'tools');
  r.append(button(L('read'), libRead), button(L('send'), libSend, 'pri'),
    button(L('toFile'), () => { if (LIB.f) save(usBytes(), 'love-your-sounds.s3u'); }),
    button(L('fromFile'), () => pick(d => { if (!usParse(d)) { log(L('notUs'), 'bad'); return; } drawLibrary(); }, '.s3u')));
  c.appendChild(r);
  if (LIB.f) {
    const tb = el('table', 'tb');
    LIB.recs.forEach((rec, k) => {
      const tr = el('tr'), used = rec[0] === 0xA5; if (used) wearTrk(tr, trkOfEng(rec[1])); tr.appendChild(el('td', 'dim', String(k + 1)));
      const nm = el('input', 'txt'); nm.maxLength = 12; nm.value = recName(rec); nm.placeholder = L('empty'); nm.disabled = !used; nm.style.width = '130px';
      nm.oninput = () => { const s = nm.value.toUpperCase().slice(0, 12); for (let i = 0; i < 12; i++) rec[4 + i] = i < s.length ? s.charCodeAt(i) & 127 : 0; };
      const kd = select(NAMES.kinds.filter(x => x.name !== 'KIT').map(x => [x.i, x.name]), rec[2], v => rec[2] = +v); kd.disabled = !used;
      const tds = [nm, kd, el('span', 'dim', used ? ENGINES[rec[1]] || '?' : ''),
        button('↑', () => { if (k) { [LIB.recs[k - 1], LIB.recs[k]] = [LIB.recs[k], LIB.recs[k - 1]]; LIB.fav = LIB.fav.map(v => v === 1000 + k ? 999 + k : v === 999 + k ? 1000 + k : v); drawLibrary(); } }, 'sm'),
        button(L('uErase'), () => { rec.fill(0); LIB.fav = LIB.fav.filter(v => v !== 1000 + k); drawLibrary(); }, 'sm red'),
        button(L('onTrack'), () => sndLoad(trkOfEng(rec[1]), 1000 + k).catch(fail), 'sm'),
        button('★', () => addFav(1000 + k), 'sm')];
      if (!used) kd.style.visibility = 'hidden';
      for (const x of tds) { const td = el('td'); td.appendChild(x); tr.appendChild(td); }
      if (!used) for (const b of tr.querySelectorAll('button')) b.disabled = true;
      tb.appendChild(tr);
    });
    c.appendChild(tb);
  }
  /* the favourites */
  const fc = card(right, L('favs'), '', L('favHelp'));
  const fl = el('div', 'list'); fc.appendChild(fl);
  LIB.fav.forEach((v, i) => { const d = el('div'), ft = favTrk(v); if (ft >= 0) wearTrk(d, ft); const n = el('span', '', (i + 1) + '. ' + favName(v)); n.style.flex = '1';
    d.append(n, button('↑', () => { if (i) { [LIB.fav[i - 1], LIB.fav[i]] = [LIB.fav[i], LIB.fav[i - 1]]; drawLibrary(); } }, 'sm'), button('×', () => { LIB.fav.splice(i, 1); drawLibrary(); }, 'sm')); fl.appendChild(d); });
  if (!LIB.f) fl.appendChild(el('div', 'dim', L('read') + '…'));
  /* the FM-1's lists */
  const lc = card(right, L('lists'), '', L('listsHelp'));
  const q = el('input', 'txt'); q.placeholder = L('search'); q.style.width = '100%'; const ll = el('div', 'list'); ll.style.marginTop = '6px'; lc.append(q, ll);
  const draw = () => {
    ll.innerHTML = ''; const f = q.value.trim().toUpperCase();
    for (const t of SHOWN) for (const c of sndCats(t)) {
      if (c === 'FAVS' || c === 'YOURS') continue;       /* (the two lists above) */
      const l = SNDS[t].filter(x => x.cat === c && (!f || x.name.includes(f) || c.includes(f)));
      if (l.length) { const h = el('div', 'hd', trkName(t) + ' · ' + c); h.style.color = tints(THEX[t]).soft; ll.appendChild(h); }
      for (const x of l) {
        const d = wearTrk(el('div'), t); const n = el('span', '', x.name); n.style.flex = '1'; d.append(n, button('▶', () => sndLoad(t, x.v).catch(fail), 'sm'));
        if (t !== DRUM_T) d.append(button('★', () => addFav(x.v), 'sm')); ll.appendChild(d);
      }
    }
  };
  q.oninput = LIB.draw = draw; draw();
}
function addFav(v) { if (!LIB.f) { log(L('read') + '…', 'bad'); return; } if (LIB.fav.length >= 16) { log(L('favFull'), 'bad'); return; } if (!LIB.fav.includes(v)) LIB.fav.push(v); drawLibrary(); }
/* the drum kit */
const KIT_SND = 3000, KIT = { knobs: [], now: -1 };     /* a kit's number as a sound: 3000 INIT, 3001.. yours, 3005.. the factory's; now: the kit shown */
function drawKits() {
  const P = $('tab_kits'); P.innerHTML = '';
  const cards = el('div', 'cards'); P.appendChild(cards);
  const c = card(cards, L('kitsTitle'), '', L('kitsHelp'), 'wide');
  if (LV) {                                             /* PULSE's kit: INIT, one of your 4, the factory's; the one it plays lit */
    const rk = el('div', 'tools'); KIT.now = LV.pkit;
    KIT.row = () => {
      const now = KIT.now; rk.innerHTML = ''; rk.appendChild(el('span', 'dim', L('mkKits')));
      for (const x of SNDS[DRUM_T]) rk.appendChild(button(x.name, () => sndLoad(DRUM_T, x.v).catch(fail), 'sm' + (x.v === KIT_SND + now ? ' on' : '')));
      if (now > 0 && now <= 4) rk.appendChild(button(L('mkKitClr'), () => { if (confirm(L('mkKitSure').replace('{x}', sndName(KIT_SND + now)))) live(20, now, 1).then(drawKits).catch(fail); }, 'sm red'));
    };
    KIT.row(); if (!SNDS[DRUM_T].length) sndsRead(DRUM_T).then(KIT.row).catch(fail);
    c.append(rk, el('div', 'dim', L('mkKitHelp')));
  }
  const g = el('div', 'drumpads'); g.style.marginTop = '12px'; c.appendChild(g); KIT.knobs = [];
  KIT.pads = PADS.map((n, p) => {
    const w = el('div', 'pgroup'); w.style.textAlign = 'center';
    const pl = button('▶ ' + PADN[p], () => { noteOut(DRUM_T, p, 110, 1); setTimeout(() => noteOut(DRUM_T, p, 0, 0), 200); }, 'sm'); pl.style.width = '100%';
    const send = () => soon('pad' + p, () => act(11, p, KIT.knobs[p][0].get() & 255, KIT.knobs[p][1].get() & 255).then(() => { noteOut(DRUM_T, p, 110, 1); setTimeout(() => noteOut(DRUM_T, p, 0, 0), 150); }));
    const t = knob({ label: L('tune'), min: -8, max: 7, value: 0, def: 0, bip: true, color: TCOL[DRUM_T], id: 'kit.' + n + '.tune', onChange: send });
    const d = knob({ label: L('dec'), min: -4, max: 3, value: 0, def: 0, bip: true, color: TCOL[DRUM_T], id: 'kit.' + n + '.dec', onChange: send });
    KIT.knobs.push([t, d]); const ks = el('div', 'knobs'); ks.style.justifyContent = 'center'; ks.append(t, d); w.append(pl, ks); g.appendChild(w); return pl;
  });
  c.appendChild(button(L('resetPads'), async () => { for (let p = 0; p < 16; p++) await live(11, p, 0, 0); }, 'sm'));
  if (LV) drawCell(cards);
  if (LV) KIT.upd(LV);
}
/* a PULSE cell in depth: its MODEL and every knob of its engine (ED_LIVE op 19 sets one, and reads; fw/main.c ed_cell), laid
 * out as the FM-1's pages (fw/main.c DKP; DECAY with AMP) */
const DK_MODELS = ['DRUM', 'SNARE', 'CLAP', 'HAT', 'OPEN HAT', 'CYMBAL', 'BELL'];
const DK_PAGES = [['SOUND', [15, 21]], ['SOURCE', [1, 2, 3]], ['FILTER', [4, 5, 6, 7]], ['HIT', [8, 9, 10, 11]], ['AMP', [12, 20, 13, 19]], ['MIX', [16, 18, 17, 14]]];
/* knob f's value v as the FM-1 writes it (fw/main.c dk_text; every one of each MODEL held against it: tests/values_test.js); max: how far it goes for that MODEL */
function dkText(model, f, v, max) {
  if (f === 2) return ['SINE', 'TRI', 'SAW', 'SQUARE', 'NOISE', 'PWM', 'METAL', max > 7 ? 'CRASH' : 'BRONZE', 'RIDE'][v];   /* (from METAL on: the hats and the cymbals; a CYMBAL has CRASH and RIDE) */
  if (f === 6) return ['LP', 'HP', 'BP', 'BP2', 'NOTCH', 'PEAK', 'LP2'][v];
  if (f === 8 && model === 2) return String(1 + Math.floor((v * 5 + 63) / 127));   /* (the CLAP's hands) */
  if (f === 11) return v < 2 ? ['SNAP', 'OFFSET'][v] : 'T' + (v - 1);
  if (f === 16) return v ? (v < 0 ? 'L' : 'R') + Math.abs(v) : 'C';
  if (f === 17) return ['KIT', 'A', 'B', 'C'][v];
  return f === 18 ? plus(v) : f === 21 ? plus(v) + 'dB' : String(v);
}
KIT.sel = 0; KIT.sig = '';
/* a cell read: op 19 with a knob there is not (255) */
const cellRead = i => live(19, i, 255);
KIT.cellPoll = () => $('tab_kits') && $('tab_kits').classList.contains('on') && KIT.cellBox ? KIT.sel : -1;
function drawCell(cards) {
  const c = card(cards, L('cellTitle'), '', L('cellHelp'), 'wide'); KIT.sig = '';
  const row = el('div', 'drumpads'); c.appendChild(row); KIT.cellBtns = [];
  for (let i = 0; i < 16; i++) { const b = button(PADN[i], () => { KIT.sel = i; KIT.sig = ''; cellRead(i).then(() => hit(i)).catch(fail); }, 'sm'); row.appendChild(b); KIT.cellBtns.push(b); }
  const top = el('div', 'tools'); top.style.marginTop = '10px'; c.appendChild(top);
  KIT.model = select(DK_MODELS.map((n, i) => [i, n]), 0, v => live(19, KIT.sel, 0, +v).then(() => hit(KIT.sel)).catch(fail));
  top.append(el('span', 'dim', 'MODEL'), KIT.model, button(L('cellPlay'), () => hit(KIT.sel), 'sm'));
  KIT.cellBox = el('div', 'cells'); c.appendChild(KIT.cellBox);
  cellRead(KIT.sel).catch(fail);
}
const hit = p => { noteOut(DRUM_T, p, 110, 1); setTimeout(() => noteOut(DRUM_T, p, 0, 0), 200); };
KIT.cell = st => {
  const x = st.cell; if (!x || !KIT.cellBox || !document.body.contains(KIT.cellBox) || x.lane !== KIT.sel) return;
  KIT.cellBtns.forEach((b, i) => b.classList.toggle('cellon', i === KIT.sel));
  if (document.activeElement !== KIT.model) KIT.model.value = x.models[KIT.sel];
  const model = x.models[KIT.sel], sig = KIT.sel + ':' + model + ':' + x.k.map(k => k.name + k.max).join();
  if (sig !== KIT.sig) {                                 /* (another cell or model: its knobs, their names and ranges) */
    KIT.sig = sig; KIT.cellBox.innerHTML = ''; KIT.cellKnobs = [];
    const w = el('div', 'cellpages'); KIT.cellBox.appendChild(w);
    for (const [title, fs] of DK_PAGES) {
      if (!fs.some(f => x.k[f].name)) continue;          /* (a page this model has nothing on: not shown) */
      const g = el('div', 'pgroup'), h = el('h4', '', title), ks = el('div', 'knobs'); g.append(h, ks); w.appendChild(g);
      for (const f of fs) {
        const k = x.k[f], bip = k.min < 0;
        if (!k.name) continue;                           /* (a knob the model has not: left out) */
        const kn = knob({ label: k.name, min: k.min, max: k.max, value: k.v, def: bip ? 0 : undefined, bip, color: TCOL[DRUM_T], id: 'cell.' + f,
          fmt: v => dkText(model, f, v, k.max), onChange: v => { const cell = KIT.sel; soon('cell' + f, () => live(19, cell, f, v & 255).then(() => soon('cellhit', () => hit(KIT.sel), 220)).catch(fail)); } });
        kn.dataset.f = f; ks.appendChild(kn); KIT.cellKnobs.push([f, kn]);
      }
    }
  }
  for (const [f, kn] of KIT.cellKnobs) kn.set(x.k[f].v);
};
liveHooks.push(st => KIT.cell(st));
KIT.upd = st => {
  if (!$('tab_kits').classList.contains('on') || !KIT.knobs.length) return;
  if (st.pkit !== KIT.now) { KIT.now = st.pkit; KIT.row(); }   /* (another kit: chosen on the FM-1, or made by a cell changed on INIT; the knob in hand stays) */
  st.pads.forEach((x, p) => { KIT.knobs[p][0].set(x.tune); KIT.knobs[p][1].set(x.dec); });
};
liveHooks.push(st => KIT.upd(st));
padHooks.push(() => { (KIT.pads || []).forEach((b, p) => { b.textContent = '▶ ' + PADN[p]; }); (KIT.cellBtns || []).forEach((b, p) => { b.textContent = PADN[p]; }); });
