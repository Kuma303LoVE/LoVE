/* Sound: a track's sound, its 48 values as knobs (heard at once), the FM-1's sounds to choose from, A/B, copy / paste,
 * random, and the sound kept among yours (32 places). ED_SOUND, ED_SET, ED_DESC, ED_NAMES, ED_LIVE ops 10 and 25. */
words({
  snd: 'Sound', sndHelp: 'Each value is heard at once on the FM-1 (drag a knob; Shift: finer; double-click: back to where it was when read).\nA / B: two versions to compare (the one shown is the one heard). COPY / PASTE: between tracks of the same engine. RANDOM: each value moved at random by the amount, in the groups ticked.',
  browse: 'Sounds of the FM-1', browseHelp: 'The track\'s sounds, as its SOUNDS page on the FM-1 lists them. Click: that sound on the track.', search: 'search…', allKinds: 'every category',
  reload: '↻', copy: 'COPY', paste: 'PASTE', random: 'RANDOM', amount: 'amount', A: 'A', B: 'B',
  keep: 'Keep among your sounds', keepHelp: 'The sound as it is now, as heard (its values, its level, its arpeggio) into one of your 32 places, with a name and a kind. On the FM-1 it is then in SOUNDS (turn PRESETS), category YOURS. The other places stay as they are.',
  place: 'place ', name: 'name', kind: 'kind', keepBtn: 'Keep it', keepSure: 'Place {p} holds "{n}": replace it?', kept: 'Kept in your sounds: ', otherEng: 'Not the same engine: choose a sound of that engine first.', drumNo: 'The PULSE track\'s sound is its kit: see Drum kit.',
  g: ['Engine', 'Envelope', 'LFO', 'Voice', 'Dist, insert', 'Trance gate'], hear: 'Hear', tgTip: 'The 16 gate patterns (PAT): click one to play it. A lit cell lets the sound through on that step (RATE: how long a step is).'
});
/* a sound's values by group, each in the order of the FM-1's pages (fw/main.c P_*); HALO's ALG and RATIO, on no page there, last. The 303 has
 * its own values in places the others use; what a value is called and how it reads: core.js, pName and valText */
const G_LFO = [16, 17, 18, 19, 24, 25, 26, 20, 21, 22, 23], G_FX = [35, 36, 37, 38, 39, 40], G_GATE = [41, 42, 43, 44], G_ENV = [8, 9, 10, 11, 12, 13, 27], G_VOICE = [28, 29, 30, 31, 15, 33], GROUPS = {
  SAMPLE: [[0, 1, 3, 4, 2, 6], G_ENV, G_LFO, G_VOICE, G_FX, G_GATE],
  SLICE: [[0, 3, 1, 4, 5, 6, 7], G_ENV, G_LFO, [...G_VOICE, 2], G_FX, G_GATE],
  DRUMS: [[1, 2, 15], [], [], [], G_FX, G_GATE],       /* (the whole kit's; its 16 sounds have their own envelopes: Drum kit) */
  FM6: [[7, 2, 1, 6, 4, 5, 0, 3], [45, 46, 47, 11, 32, 13], G_LFO, G_VOICE, G_FX, G_GATE],
  ACID: [[0, 1, 2, 4, 5, 6, 30, 7, 34, 11, 46, 47], [3, 9, 8, 27], G_LFO.slice(0, 10), [45, 10, 23, 28, 15, 31], G_FX, G_GATE] };
const SND_G = ['eng', 'env', 'lfo', 'voice', 'fx', 'gate'];   /* (MIDI learn's names: three groups have a RATE) */
const groupKeys = (s, gi) => (GROUPS[s.d.name] || GROUPS.SAMPLE)[gi], groupOf = (s, k) => (GROUPS[s.d.name] || GROUPS.SAMPLE).findIndex(g => g.includes(k));
const desc = {};
async function getDesc(e) {
  if (!desc[e]) { const b = await ask(ED.DESC, [e]); const ps = []; for (let k = 0; k < 48; k++) { const o = 13 + 12 * k; ps.push({ min: i16(b, o), max: i16(b, o + 2), name: str(b, o + 4, 7), fmt: b[o + 11] }); } desc[e] = { name: str(b, 1, 12), p: ps }; }
  return desc[e];
}
const SND = { rgEl: [], t: 0, s: null, ab: [null, null], abOn: 0, clip: null, rnd: 30, rg: [1, 1, 1, 0, 0, 0], knobs: [], loadedPreset: -2, filter: '', cat: '' };
async function getSound(t = SND.t) {
  const b = await ask(ED.SOUND, [t]);
  const s = { t: b[0], e: b[1], preset: i16(b, 2), name: str(b, 4, 16), v: [] };
  for (let k = 0; k < 48; k++) s.v.push(i16(b, 20 + 2 * k));
  if (b.length >= 136) s.own = HALO_K.map((_, i) => ({ x: b[116 + 5 * i], v: u32(b, 117 + 5 * i) / 1000 }));
  s.d = await getDesc(s.e); s.v0 = s.v.slice(); return s;
}
async function soundLoad() {
  if (!info) return;
  try { SND.s = await getSound(SND.t); SND.loadedPreset = LV ? LV.t[SND.t].preset : -2; SND.ab = [SND.s.v.slice(), null]; SND.abOn = 0; drawSoundParams(); } catch (e) { fail(e); }
}
/* HALO's ATK DEC SUS REL lie over the sound's own (core.js haloText): a place of 1..127 each; at the sound's own place the value kept is 0 (REL: 60) */
function shownV(s, k) { const i = haloI(s, k), v = s.v[k]; return i >= 0 && (!v || (i === 3 && v === 60)) ? s.own[i].x : v; }
function keptV(s, k, x) { const i = haloI(s, k); if (i < 0) return x; x = Math.max(1, x); return x === s.own[i].x ? (i === 3 ? 60 : 0) : i === 3 && x === 60 ? 61 : x; }
/* another PTCH, another BRIGHT..: the sound's own ADSR is read again, the four knobs with it */
const ownAgain = s => soon('own', async () => { try { const o = (await getSound(SND.t)).own; if (SND.s !== s || !o) return; s.own = o; HALO_K.forEach((k, i) => { const kn = SND.knobs[k]; if (kn) { kn.set(shownV(s, k)); kn.mark(o[i].x); } }); } catch (e) {} }, 300);
const setParam = (k, v) => { const t = SND.t; soon('p' + t + '.' + k, () => ask(ED.SET, [t, k, ...w16(v)]).catch(fail)); };
async function sendAll(v) { const s = SND.s; for (let k = 0; k < 48; k++) if (s.v[k] !== v[k]) { s.v[k] = v[k]; await ask(ED.SET, [SND.t, k, ...w16(v[k])]); } drawSoundParams(); }
function drawSound() {
  const P = $('tab_sound'); P.innerHTML = '';
  const tr = el('div', 'row'); tr.style.marginBottom = '10px';
  for (const t of SHOWN) { const b = button(trkName(t), () => { SND.t = t; act(9, t); drawSound(); soundLoad(); }, t === SND.t ? 'on' : ''); b.style.borderColor = TCOL[t]; if (t === SND.t) { b.style.background = TCOL[t]; b.style.color = '#0A0A0C'; } tr.appendChild(b); }
  P.appendChild(tr);
  const cards = el('div', 'cards'); cards.style.gridTemplateColumns = 'minmax(0,2fr) minmax(280px,1fr)'; P.appendChild(cards);
  const left = el('div'), right = el('div'); left.style.cssText = right.style.cssText = 'display:flex;flex-direction:column;gap:12px;min-width:0'; cards.append(left, right);
  /* the values */
  const c = card(left, L('snd'), '', L('sndHelp')); SND.head = el('h2'); c.insertBefore(SND.head, c.children[1]);
  const tools = el('div', 'tools');
  const bA = button('A', () => abSwitch(0), 'sm'), bB = button('B', () => abSwitch(1), 'sm'); SND.abBtns = [bA, bB];
  const rs = el('input'); rs.type = 'range'; rs.min = 5; rs.max = 100; rs.value = SND.rnd; rs.style.width = '90px'; rs.oninput = () => SND.rnd = +rs.value;
  tools.append(button(L('reload'), soundLoad, 'sm'), bA, bB, button(L('copy'), () => { if (SND.s) { SND.clip = { e: SND.s.e, v: SND.s.v.slice() }; log(L('copy') + ' ✓'); } }, 'sm'),
    button(L('paste'), () => { if (!SND.s || !SND.clip) return; if (SND.clip.e !== SND.s.e) { log(L('otherEng'), 'bad'); return; } sendAll(SND.clip.v).catch(fail); }, 'sm'),
    button(L('random'), randomize, 'sm'), el('span', 'dim', L('amount')), rs);
  L('g').forEach((n, i) => { const lb = el('label', 'dim'); lb.style.fontSize = '12px'; const cb = el('input'); cb.type = 'checkbox'; cb.checked = !!SND.rg[i]; cb.onchange = () => SND.rg[i] = cb.checked ? 1 : 0; lb.append(cb, n); tools.appendChild(lb); SND.rgEl[i] = lb; });
  c.appendChild(tools);
  SND.box = el('div'); SND.box.style.cssText = 'display:grid;gap:8px'; c.appendChild(SND.box);
  const kn = k => SND.t !== DRUM_T ? KEYS[k].note : KEYS[k].white ? KEYS[k].wi : KEYS[k - 1].wi;   /* (PULSE: a sound a white key, a black one its neighbour below, as the FM-1's keys) */
  const kc = card(left, L('hear'), ''); kc.appendChild(mkKeys(k => noteOut(SND.t, kn(k), 100, 1), k => noteOut(SND.t, kn(k), 0, 0)));
  /* the browser */
  const bc = card(right, L('browse'), '', L('browseHelp'));
  const br = el('div', 'row'); const q = el('input', 'txt'); q.placeholder = L('search'); q.value = SND.filter; q.style.flex = '1'; q.oninput = () => { SND.filter = q.value; drawBrowser(); };
  SND.cats = select([], '', v => { SND.cat = v; drawBrowser(); }); br.append(q, SND.cats); SND.list = el('div', 'list'); SND.list.style.marginTop = '8px'; bc.append(br, SND.list);
  /* keep among yours: a synth's sound (PULSE's is its kit, kept with the project) */
  if (SND.t === DRUM_T) { SND.keepName = null; card(right, L('keep'), L('drumNo')); }
  else {
    const uc = card(right, L('keep'), '', L('keepHelp'));
    const pl = select(NAMES.user.map(u => [u.i, L('place') + (u.i + 1) + (u.used ? ' · ' + u.name : '')]), (NAMES.user.find(u => !u.used) || { i: 0 }).i);   /* (the first place free) */
    const nm = el('input', 'txt'); nm.maxLength = 12; nm.placeholder = L('name'); nm.style.width = '130px';
    const kd = select(NAMES.kinds.filter(k => k.name !== 'KIT').map(k => [k.i, k.name]), 8);
    const ur = el('div', 'row'); ur.append(pl, nm, kd, button(L('keepBtn'), () => keepSound(+pl.value, nm.value, +kd.value), 'pri')); uc.appendChild(ur);
    SND.keepName = nm;
  }
  drawBrowser(); drawSoundParams(); sndsShow();
}
function drawSoundParams() {
  const s = SND.s; if (!SND.box) return; SND.box.innerHTML = ''; SND.knobs = [];
  if (!s) return;
  SND.head.textContent = trkName(SND.t) + ' · ' + s.name + (s.preset < -1 ? ' *' : '') + ' · ' + s.d.name; SND.head.style.color = TCOL[SND.t];
  if (SND.keepName && (!SND.keepName.value || SND.keepName.value === SND.autoName)) SND.keepName.value = SND.autoName = s.name.slice(0, 12);   /* (the sound's own, until one is typed) */
  SND.abBtns.forEach((b, i) => b.classList.toggle('on', SND.abOn === i));
  SND.tg = null;
  L('g').forEach((title, gi) => {
    const g = el('div', 'pgroup'), ks = el('div', 'knobs'); g.append(el('h4', '', title), ks); let any = false;
    for (const k of groupKeys(s, gi)) {
      const d = s.d.p[k], hi = haloI(s, k), ch = spList(s.d.name, k); if (!d.name || d.max <= d.min) continue; any = true;
      const kn = knob({ label: pName(s, k), min: hi < 0 ? d.min : 1, max: d.max, value: shownV(s, k), def: shownV({ v: s.v0, own: s.own }, k), mark: hi < 0 ? undefined : s.own[hi].x,
        bip: d.min < 0 && d.max > 0, color: TCOL[SND.t], id: 'snd.' + SND_G[gi] + '.' + (insOf(s, k) ? 'ABC'[k - 37] : d.name), fmt: x => valText(s, k, keptV(s, k, x)),
        onChange: x => { const v = keptV(s, k, x); s.v[k] = v; if (SND.ab[SND.abOn]) SND.ab[SND.abOn][k] = v; setParam(k, v); if (s.own && k < 8) ownAgain(s);
          if (hi >= 0 && s.v[HALO_OFF]) { s.v[HALO_OFF] = 0; if (SND.ab[SND.abOn]) SND.ab[SND.abOn][HALO_OFF] = 0; setParam(HALO_OFF, 0); if (SND.knobs[HALO_OFF]) SND.knobs[HALO_OFF].set(0); }   /* (as on the FM-1: its ADSR turned is on again) */
          sndTexts(); if (k >= 41 && k <= 43 && SND.tg) SND.tg(); } });
      if (ch && ch.length > 1 && ch.length < 20) kn.title = ch.join(' · ');
      SND.knobs[k] = kn; ks.appendChild(kn);
    }
    if (any && gi === 5) ks.appendChild(gatePicture(s));
    if (any) SND.box.appendChild(g); SND.rgEl[gi].style.display = any ? '' : 'none';   /* (RANDOM: the groups there are) */
  });
}
/* every name and value written again: a TYPE, a SYNC, the 303's WAVE change what others are called and how they read; a slot has its name once the lists are read */
function sndTexts() { const s = SND.s; if (s) SND.knobs.forEach((kn, k) => { kn.querySelector('.l').textContent = pName(s, k); kn.draw(); }); }
/* the TRANCE GATE shown: its 16 patterns, the one played lit in the track's colour (dim while MODE is OFF), a click chooses it */
function gatePicture(s) {
  const cw = 8, rh = 5, W = 16 * cw, H = 16 * rh, cv = el('canvas'); cv.width = W * 2; cv.height = H * 2;
  cv.style.cssText = `width:${W}px;height:${H}px;cursor:pointer;align-self:center;margin-left:6px`; cv.title = L('tgTip');
  const g = cv.getContext('2d'), col = getComputedStyle(document.documentElement).getPropertyValue(['--t1', '--t2', '--t3', '--t4'][SND.t]).trim() || '#FFA24A';
  const draw = () => {
    g.setTransform(2, 0, 0, 2, 0, 0); g.clearRect(0, 0, W, H);
    const cur = s.v[42] - 1, on = s.v[41] > 0;
    for (let p = 0; p < 16; p++) for (let i = 0; i < 16; i++) {
      const bit = SL_PAT[p] >> i & 1, me = p === cur;
      g.globalAlpha = me ? (on ? 1 : 0.6) : bit ? 0.2 : 0.06; g.fillStyle = bit ? col : '#34343C';
      g.fillRect(i * cw + 0.5, p * rh + 0.5, cw - 1, rh - 1);
    }
    g.globalAlpha = 1;
  };
  cv.onclick = ev => { const r = cv.getBoundingClientRect(), p = clamp(Math.floor((ev.clientY - r.top) / rh), 0, 15) + 1; if (p === s.v[42]) return;
    s.v[42] = p; if (SND.ab[SND.abOn]) SND.ab[SND.abOn][42] = p; setParam(42, p); if (SND.knobs[42]) SND.knobs[42].set(p); draw(); };
  SND.tg = draw; draw(); return cv;
}
function abSwitch(i) {
  if (!SND.s || i === SND.abOn) return;
  SND.ab[SND.abOn] = SND.s.v.slice(); if (!SND.ab[i]) SND.ab[i] = SND.s.v.slice();
  SND.abOn = i; sendAll(SND.ab[i]).catch(fail);
}
function randomize() {
  const s = SND.s; if (!s) return; const v = s.v.slice();
  SND.rg.forEach((on, gi) => { if (!on) return; for (const k of groupKeys(s, gi)) { const d = s.d.p[k]; if (!d.name || d.max <= d.min || (s.own && k === HALO_OFF)) continue; v[k] = keptV(s, k, clamp(Math.round(shownV(s, k) + (Math.random() - 0.5) * 2 * (d.max - d.min) * SND.rnd / 100), d.min, d.max)); } });
  sendAll(v).catch(fail);
}
const sndsShow = () => { if (info) sndsRead(SND.t).then(() => { drawBrowser(); sndTexts(); }).catch(fail); };   /* (the list as it is now) */
function drawBrowser() {
  const L1 = SND.list; if (!L1) return; L1.innerHTML = '';
  const f = SND.filter.trim().toUpperCase(), cats = sndCats(SND.t), cur = LV ? LV.t[SND.t].preset & 0x7FFF : -1;
  if (!cats.includes(SND.cat)) SND.cat = ''; fill(SND.cats, [['', L('allKinds')], ...cats.map(c => [c, c])]); SND.cats.value = SND.cat;
  for (const c of cats) {
    const l = SNDS[SND.t].filter(x => x.cat === c && (!SND.cat || c === SND.cat) && (!f || x.name.includes(f) || c.includes(f)));
    if (l.length) L1.appendChild(el('div', 'hd', c));
    for (const x of l) { const d = el('div', x.v === cur ? 'on' : ''); d.append(el('span', '', x.name)); d.onclick = () => choose(x.v); L1.appendChild(d); }
  }
}
async function choose(v) { try { await sndLoad(SND.t, v); await soundLoad(); drawBrowser(); } catch (e) { fail(e); } }
/* the sound into one of your places: the FM-1 keeps it itself, as SAVE > USER does, under this name and kind */
async function keepSound(place, name, kind) {
  const s = SND.s; if (!s) return;
  const was = NAMES.user[place]; if (was && was.used && !confirm(L('keepSure').replace('{p}', place + 1).replace('{n}', was.name))) return;
  const nm = (name || s.name || 'MINE').toUpperCase().slice(0, 12);
  try {
    await retryBusy(() => ask(ED.LIVE, [25, SND.t, place, kind, ...[...nm].map(c => c.charCodeAt(0) & 127)]), 80);
    LIB.f = null;                                       /* (the library's copy: read again when it is shown) */
    log(L('kept') + (place + 1) + ' · ' + nm, 'ok');
    await retryBusy(() => readNames()); drawSound(); soundLoad();
  } catch (e) { fail(e); }
}
liveHooks.push(st => {                                  /* the sound changed on the FM-1: read again */
  if (!$('tab_sound').classList.contains('on') || !SND.s) return;
  if (st.t[SND.t].preset !== SND.loadedPreset && (st.t[SND.t].preset & 0x7FFF) !== (SND.loadedPreset & 0x7FFF)) { SND.loadedPreset = st.t[SND.t].preset; soon('sndre', () => soundLoad().then(drawBrowser), 300); }
});
