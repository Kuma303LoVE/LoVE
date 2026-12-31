/* SPDX-License-Identifier: GPL-3.0-only
 * The web editor (web/editor.html) in Chromium, talking to the PC twin (build/twin serve: LoVE's firmware on a
 * simulated FM-1) through a Web MIDI stand-in: every page opened, its main actions done, the FM-1's state checked
 * after them, no error in the page. Screenshots in OUT.   node tests/editor_e2e.js web/editor.html OUT */
const { chromium } = require('playwright');
const { spawn } = require('child_process');
const path = require('path'), fs = require('fs');
const page_ = path.resolve(process.argv[2] || 'web/editor.html'), OUT = path.resolve(process.argv[3] || 'build/e2e');
fs.mkdirSync(OUT, { recursive: true });
let fails = 0; const check = (c, w) => { console.log((c ? 'ok   ' : 'FAIL ') + w); if (!c) fails++; };
(async () => {
  const tw = spawn('./build/twin', ['serve', OUT + '/twin', '-', '1'], { env: { ...process.env, ASAN_OPTIONS: 'detect_leaks=0:handle_segv=0:allow_user_segv_handler=1' } });
  fs.mkdirSync(OUT + '/twin', { recursive: true });
  let buf = '', ready, readyP = new Promise(r => ready = r), deliver = null, said = [];
  tw.stdout.on('data', d => { buf += d; let i; while ((i = buf.indexOf('\n')) >= 0) { const l = buf.slice(0, i); buf = buf.slice(i + 1);
    if (l === 'READY') ready(); else if (l.startsWith('M ')) { if (deliver) deliver(l.slice(2).split(' ').map(h => parseInt(h, 16))); } else if (/^\[ *[0-9.]+\]/.test(l)) said.push(l.replace(/^\[ *[0-9.]+\] */, '')); } });
  tw.stderr.on('data', d => process.stderr.write(d));
  await readyP;
  const br = await chromium.launch(); const pg = await br.newPage({ viewport: { width: 1400, height: 950 }, deviceScaleFactor: 1 });
  const errors = []; pg.on('pageerror', e => errors.push(String(e))); pg.on('console', m => { if (m.type() === 'error') errors.push(m.text()); });
  await pg.exposeFunction('twinSend', a => tw.stdin.write('M ' + a.map(x => x.toString(16)).join(' ') + '\n'));
  /* the twin's packets, joined into messages for the page */
  let sx = null;
  deliver = bytes => { for (const b of bytes) { if (b === 0xF0) sx = []; if (sx) { sx.push(b); if (b === 0xF7) { const m = sx; sx = null; pg.evaluate(m => window.__twinIn(m), m).catch(() => {}); } } } };
  await pg.addInitScript(() => {
    const inp = { name: 'Felucca', onmidimessage: null }, out = { name: 'Felucca', send: d => window.twinSend(Array.from(d)) };   /* (the worst case: a name a Mac kept from the firmware before LoVE) */
    window.__twinIn = m => { if (inp.onmidimessage) inp.onmidimessage({ data: Uint8Array.from(m) }); };
    navigator.requestMIDIAccess = async () => ({ inputs: new Map([['i', inp]]), outputs: new Map([['o', out]]), onstatechange: null });
    try { localStorage.clear(); } catch (e) {}
  });
  await pg.goto('file://' + page_);
  const shot = n => pg.screenshot({ path: OUT + '/' + n + '.png' });
  const tab = async t => { await pg.click('#tabs button[data-t="' + t + '"]'); await pg.waitForTimeout(700); };
  const LVs = () => pg.evaluate(() => LV && { playing: LV.playing, bpm: LV.bpm, trk: LV.trk, cur: LV.t.map(t => t.cur), level: LV.t.map(t => t.level), mute: LV.t.map(t => t.mute), punch: LV.punch, pads: LV.pads });
  await pg.click('#con'); await pg.waitForTimeout(1500);
  check(await pg.evaluate(() => !!info && info.proto === PROTO), 'connected, the page and the FM-1 of the same beta');
  check(await pg.evaluate(() => NAMES.user.length === 32 && NAMES.kinds.length >= 9), 'your places and the kinds read (NAMES)');
  /* each track's sounds as its SOUNDS page lists them: HALO's 160 DX7 voices by bank, ACID's, PULSE's kits */
  { const r = await pg.evaluate(async () => { for (const t of SHOWN) await sndsRead(t); return [1, 2, 3].map(t => [sndCats(t).join('+'), SNDS[t].length, SNDS[t].filter(x => !x.name.trim()).length]); });
    check(/PADS CLASSIC\+PADS FREE\+PADS TRIBUTE\+KEYS DX7/.test(r[0][0]) && r[0][1] > 160 && /FACTORY/.test(r[1][0]) && r[2][1] === 10 && r.every(x => !x[2]), 'each track\'s sounds, as on its SOUNDS page (' + JSON.stringify(r) + ')'); }
  /* LIVE */
  await tab('live'); await shot('live-0');
  await pg.click('#tab_live .btn.big.grn'); await pg.waitForTimeout(900);
  let s = await LVs(); check(s && s.playing, 'LIVE: PLAY plays');
  await pg.evaluate(() => act(13, 1333 & 255, 1333 >> 8, 255)); await pg.waitForTimeout(400); s = await LVs(); check(Math.abs(s.bpm - 133.3) < 0.05, 'LIVE: the tempo set (' + s.bpm + ')');
  await (await pg.$('#tab_live .pgrid .pad[data-tp="0.2"]')).click(); await pg.waitForTimeout(300);   /* track 1, pattern 3 queued */
  s = await LVs(); check(s.cur[0] === 2 || (await pg.evaluate(() => LV.t[0].next)) === 2, 'LIVE: a pattern queued');
  await pg.evaluate(() => act(6, 0, 0)); await pg.waitForTimeout(200);
  { await pg.click('#tab_live .scn >> nth=1', { button: 'right' }); await pg.waitForTimeout(200);   /* a scene's name and colour */
    await pg.fill('#clipmenu input', 'drop!x'); await pg.click('#clipmenu .row > div >> nth=3'); await pg.click('#clipmenu .btn'); await pg.waitForTimeout(500);
    await pg.evaluate(async () => { SCN.length = 0; await scnRead(); scnPaint(); }); await pg.waitForTimeout(100);
    const t = await pg.evaluate(() => document.querySelectorAll('#tab_live .scn')[1].textContent), c = await pg.evaluate(() => SCN[1] && SCN[1].col);
    check(t.includes('DROP!X') && c === 3, 'LIVE: a scene named and coloured on the FM-1 (' + t + ', ' + c + ')'); }
  { await pg.evaluate(() => clipSel(2, 0)); await pg.click('#tab_live .pad[data-tp="2.0"]', { button: 'right' }); await pg.waitForTimeout(200);   /* a clip's name */
    await pg.click('#clipmenu .mi >> nth=6'); await pg.waitForTimeout(200); await pg.fill('#clipmenu input', 'bass a'); await pg.click('#clipmenu .btn'); await pg.waitForTimeout(500);
    await pg.evaluate(async () => { CLN.length = 0; await clnRead(); clnPaint(); }); await pg.waitForTimeout(100);
    const t = await pg.evaluate(() => document.querySelector('#tab_live .pad[data-tp="2.0"] .cn').textContent);
    check(t === 'BASS A', 'LIVE: a clip named on the FM-1 (' + t + ')'); }
  { /* a double click on a clip: the sequencer on it, what plays goes on; an empty one too; a single click still launches */
    const st = () => pg.evaluate(() => live(0).then(() => ({ cur: LV.t[1].cur, next: LV.t[1].next, tab, t: R.t, pt: R.pt, mute: LV.t[1].mute, p: R.P && R.P.pt, n: R.P && R.P.notes.length })));
    const pad = p => '#tab_live .pad[data-tp="1.' + p + '"]', a = await st();
    await pg.dblclick(pad(9)); await pg.waitForTimeout(900); const b = await st();
    check(b.tab === 'seq' && b.t === 1 && b.pt === 9 && b.p === 9 && b.n === 0 && b.cur === a.cur && b.next === a.next, 'LIVE: a double click opens the clip (empty) in the sequencer, the one playing goes on (' + JSON.stringify([a, b]) + ')');
    await tab('live'); await pg.evaluate(() => act(4, 1, 6, 1)); await pg.waitForTimeout(200); await pg.dblclick(pad(8)); await pg.waitForTimeout(900); const c = await st();
    check(c.pt === 8 && c.mute && c.cur === a.cur && c.next === a.next, 'LIVE: a double click on a track cut: still cut (' + JSON.stringify(c) + ')');
    await pg.evaluate(() => act(4, 1, 6, 0)); await tab('live'); await pg.click(pad(9)); await pg.waitForTimeout(300); const d = await st();
    check(d.next === 9 || d.cur === 9, 'LIVE: a single click launches (' + JSON.stringify(d) + ')');
    await pg.evaluate(k => act(6, 1, k), a.cur); await pg.waitForTimeout(200); await pg.evaluate(() => { R.t = 0; R.pt = 255; }); }
  { let asked = 0; const no = d => { asked++; d.dismiss(); }; pg.on('dialog', no);     /* (Delete on a clip with notes asks first) */
    const k = await pg.evaluate(async () => { const had = (await patRead(0, 6)).notes.length; if (!had) await patWrite(0, 6, 16, [{ at: 0, len: 48, note: 60, vel: 100, cond: 0, rat: 1 }]); await act(0); clipSel(0, 6); return had; });
    await pg.waitForTimeout(700); await pg.keyboard.press('Delete'); await pg.waitForTimeout(500); pg.off('dialog', no);
    const n = await pg.evaluate(async had => { const n = (await patRead(0, 6)).notes.length; if (!had) await patWrite(0, 6, 16, []); return n; }, k);
    check(asked === 1 && n > 0, 'LIVE: Delete on a clip with notes asks first (' + asked + ', ' + n + ' notes)'); }
  { const r = await pg.evaluate(async () => {        /* the clips: copy, paste, duplicate, delete */
      await patWrite(0, 6, 16, [{ at: 0, len: 96, note: 60, vel: 100, cond: 0, rat: 1 }, { at: 384, len: 96, note: 64, vel: 90, cond: 0, rat: 1 }]);
      clipSel(0, 6); await clipCopy(); clipSel(0, 5); await clipPaste();
      const a = (await patRead(0, 5)).notes.length; await clipDel(); const b = (await patRead(0, 5)).notes.length;
      clipSel(0, 6); await clipDel();
      const x = SNDS[1].find(x => x.cat === 'PADS FREE' && x.v !== LV.t[1].preset);
      await act(18, 1 << 4 | 6, x.v & 255, x.v >> 8); await clipSounds(); const c6 = CS[1][6];
      await act(17, 1 << 4 | 6, 1 << 4 | 5); await clipSounds(); return [a, b, c6.k === x.v && c6.name === x.name ? 1 : 0, CS[1][5].k === x.v ? 1 : 0]; });
    check(r[0] === 2 && r[1] === 0, 'LIVE: a clip copied, pasted, deleted (' + r + ')'); check(r[2] === 1 && r[3] === 1, 'LIVE: a clip\'s sound set, copied to another (' + r + ')'); }
  { const r = await pg.evaluate(async () => { clipSel(1, 6); clipSndPick(40, 40); await sleep(900); const m = $('clipmenu'), r = [m.querySelectorAll('.mi').length, (m.querySelector('.on') || {}).textContent, CS[1][6].name]; m.remove(); return r; });
    check(r[0] > 160 && r[1] === r[2], 'LIVE: a clip\'s sound chosen from its track\'s list, the one it has marked (' + r + ')'); }
  const fx = await pg.$$('#tab_live .fxpads .pad'); await fx[4].scrollIntoViewIfNeeded(); const b = await fx[4].boundingBox(); await pg.mouse.move(b.x + 10, b.y + 10); await pg.mouse.down(); await pg.waitForTimeout(400);
  s = await LVs(); check(s.punch !== 255, 'LIVE: a punch-in held (STUT)'); await pg.mouse.up(); await pg.waitForTimeout(400); s = await LVs(); check(s.punch === 255, 'LIVE: the punch-in let go');
  /* a strip's fader dragged */
  const fd = await pg.$('#tab_live .strip .fader'); await fd.scrollIntoViewIfNeeded(); const fb = await fd.boundingBox(); await pg.mouse.move(fb.x + 17, fb.y + 40); await pg.mouse.down(); await pg.mouse.move(fb.x + 17, fb.y + 120, { steps: 6 }); await pg.mouse.up(); await pg.waitForTimeout(500);
  s = await LVs(); check(s.level[0] < 70, 'LIVE: track 1\'s fader down (' + s.level[0] + ')');
  await pg.click('#tab_live .strip .btn.red'); await pg.waitForTimeout(400); s = await LVs(); check(s.mute[0] === 1, 'LIVE: M mutes'); await pg.click('#tab_live .strip .btn.red'); await pg.waitForTimeout(400);
  /* scenes: stored, changed, recalled */
  await pg.click('#tab_live .scene >> nth=0', { modifiers: ['Shift'] }); await pg.evaluate(() => act(4, 1, 0, 20)); await pg.waitForTimeout(300);
  await pg.click('#tab_live .scene >> nth=0'); await pg.waitForTimeout(800); s = await LVs(); check(s.level[1] !== 20, 'LIVE: a scene recalled (' + s.level[1] + ')');
  /* keys: the computer's keyboard on the FM-1's keys, the track chosen */
  await pg.evaluate(() => act(9, 0)); await pg.keyboard.down('KeyQ'); await pg.waitForTimeout(200); await pg.keyboard.up('KeyQ'); await pg.waitForTimeout(200);
  await pg.keyboard.press('ArrowRight'); await pg.waitForTimeout(400); s = await LVs(); check(s.trk === 1, 'LIVE: → chooses the next track (' + s.trk + ')');
  await pg.evaluate(() => { learnMode = true; learnSel = 'master.djf'; ctlIn({ data: [0xB0, 21, 127] }); learnMode = false; learnSel = null; ctlIn({ data: [0xB0, 21, 0] }); }); await pg.waitForTimeout(600);
  check(await pg.evaluate(() => LV.mfilt === 0 && learnMap['cc0:21'] === 'master.djf'), 'LIVE: MIDI learn (a CC on the DJ filter)');
  await pg.evaluate(() => ctlIn({ data: [0xB0, 21, 64] })); await pg.waitForTimeout(300);
  await shot('live-1');
  /* SOUND */
  await tab('sound'); await pg.waitForTimeout(800); await shot('sound');
  check(await pg.evaluate(() => SND.s && SND.knobs.filter(Boolean).length > 10), 'SOUND: the values as knobs');
  const before = await pg.evaluate(() => SND.s.v.slice());
  await pg.evaluate(() => randomize()); await pg.waitForTimeout(1200);
  const after = await pg.evaluate(async () => (await getSound(SND.t)).v);
  check(after.some((v, i) => v !== before[i]), 'SOUND: RANDOM heard on the FM-1');
  await pg.evaluate(() => { SND.t = 1; drawSound(); return soundLoad(); }); await pg.waitForTimeout(500);
  { const r = await pg.evaluate(() => [[...document.querySelectorAll('#tab_sound .list .hd')].map(e => e.textContent).join(), document.querySelectorAll('#tab_sound .list div:not(.hd)').length]);
    check(/^(FAVS,)?FACTORY,.*PADS CLASSIC,PADS FREE,PADS TRIBUTE,KEYS DX7$/.test(r[0]) && r[1] > 160, 'SOUND: the browser lists HALO\'s sounds, by category (' + r + ')'); }
  await pg.click('#tab_sound .list div:not(.hd) >> nth=3'); await pg.waitForTimeout(900);
  check(await pg.evaluate(() => { const on = document.querySelectorAll('#tab_sound .list .on'); return on.length >= 1 && [...on].every(e => e.textContent === SND.s.name); }), 'SOUND: the one chosen is the one marked');
  /* HALO's ATK DEC SUS REL: under Envelope, in ms and % from the sound's own places; back on them, the sound's own again */
  { const r = await pg.evaluate(async () => {
      const wait = ms => new Promise(f => setTimeout(f, ms)), K = [45, 46, 47, 11], s = SND.s, g = [...document.querySelectorAll('#tab_sound .pgroup')][1];
      const names = [...g.querySelectorAll('.l')].slice(0, 4).map(e => e.textContent).join(' '), txt = () => K.map(k => SND.knobs[k].querySelector('.v').textContent);
      const turn = (k, up) => SND.knobs[k].dispatchEvent(new WheelEvent('wheel', { deltaY: up ? -1 : 1 })), own = txt(), out = [];
      for (let i = 0; i < 4; i++) { const k = K[i], up = s.own[i].x < 100; turn(k, up); await wait(150); const far = (await getSound(1)).v[k], t = txt()[i]; turn(k, !up); await wait(150); out.push([far === SND.s.own[i].x + (up ? 2 : -2), t !== own[i], (await getSound(1)).v[k] === (i === 3 ? 60 : 0), txt()[i] === own[i]]); }
      return { names, own, out, marks: K.every(k => SND.knobs[k].querySelectorAll('line').length === 2) }; });
    check(r.names === 'ATK DEC SUS REL' && r.marks && r.own.every((t, i) => i === 2 ? /^\d+$/.test(t) : /^\d+ms$|^\d+\.\ds$/.test(t)), 'SOUND: HALO\'s ADSR from the sound\'s own (' + r.own + ')');
    check(r.out.every(o => o.every(Boolean)), 'SOUND: HALO\'s ADSR turned, then back to the sound\'s own (' + JSON.stringify(r.out) + ')'); await shot('sound-halo'); }
  { const r = await pg.evaluate(async () => {   /* its switch: ON OFF, kept values, a value turned puts it back on */
      const wait = ms => new Promise(f => setTimeout(f, ms)), turn = (k, up) => SND.knobs[k].dispatchEvent(new WheelEvent('wheel', { deltaY: up ? -1 : 1 })), v = () => SND.knobs[32].querySelector('.v').textContent, out = [v()];
      turn(32, true); await wait(150); out.push(v(), (await getSound(1)).v[32]); turn(47, SND.s.own[2].x < 100); await wait(200); out.push(v(), (await getSound(1)).v[32]); return out.join(' '); });
    check(r === 'ON OFF 1 ON 0', 'SOUND: HALO\'s ADSR switched off, on again by a value turned (' + r + ')'); }
  /* ACID: WAVE by its names, PW named DETUNE on REESE; the TRANCE GATE's patterns, one chosen by a click */
  await pg.evaluate(() => { SND.t = 2; drawSound(); return soundLoad(); }); await pg.waitForTimeout(900);
  const aw = await pg.evaluate(() => { const k = SND.knobs[5]; return SND.s.d.name === 'ACID' && k ? k.querySelector('.l').textContent + '=' + k.querySelector('.v').textContent : ''; });
  check(/^WAVE=(SAW|REESE|808|SQR)$/.test(aw), 'SOUND: ACID WAVE by its name (' + aw + ')');
  await pg.evaluate(() => { SND.s.v[5] = 1; setParam(5, 1); drawSoundParams(); }); await pg.waitForTimeout(500);
  check(await pg.evaluate(() => SND.knobs[10].querySelector('.l').textContent === 'DETUNE'), 'SOUND: REESE: PW shown as DETUNE');
  const gc = await pg.$('#tab_sound canvas'); await gc.scrollIntoViewIfNeeded(); const gb = await gc.boundingBox(); await pg.mouse.click(gb.x + 20, gb.y + 5 * 6 + 2); await pg.waitForTimeout(700);
  check((await pg.evaluate(async () => (await getSound(2)).v[42])) === 7, 'SOUND: TRANCE GATE pattern 7 chosen on its picture');
  await shot('sound-acid'); await pg.evaluate(() => { document.scrollingElement.scrollTop = 0; for (const e of document.querySelectorAll('*')) if (e.scrollTop) e.scrollTop = 0; });
  /* keep among yours, then the lists know it */
  await pg.evaluate(() => keepSound(5, 'E2E SOUND', 3)); await pg.waitForTimeout(3500);
  check(await pg.evaluate(() => NAMES.user[5] && NAMES.user[5].used && NAMES.user[5].name === 'E2E SOUND'), 'SOUND: kept among your sounds (place 6)');
  /* SEQUENCER */
  await pg.evaluate(() => act(9, 0)); await tab('seq'); await pg.waitForTimeout(800);
  check(await pg.evaluate(() => !!R.P), 'SEQ: the pattern read');
  await pg.evaluate(async () => { R.pt = 5; await rollLoad(); });
  const cv = await pg.$('#tab_seq canvas.roll'); const cb = await cv.boundingBox();
  await pg.click('#tab_seq .seg .btn >> nth=1'); check(await pg.evaluate(() => R.mode === 'draw'), 'SEQ: the DRAW mode by its button');
  await pg.mouse.click(cb.x + 58 + 30, cb.y + 100); await pg.waitForTimeout(200); await pg.mouse.click(cb.x + 58 + 200, cb.y + 60); await pg.waitForTimeout(800);
  let P = await pg.evaluate(async () => (await patRead(R.t, 5)).notes.length); check(P === 2, 'SEQ: two notes drawn, on the FM-1 (' + P + ')');
  await pg.evaluate(() => { R.sel = new Set([R.P.notes[0]]); drawInspector(); });
  /* while it plays the roll is drawn again at each
   * news from the FM-1: the inspector's lists stay the same elements (an open one stays open) */
  { const same = await pg.evaluate(async () => { const s0 = R.insp.querySelector('select'); await live(5, 2); await new Promise(r => setTimeout(r, 1500));
      const s1 = R.insp.querySelector('select'), playing = LV && LV.playing; await live(5, 2); return !!s0 && s0 === s1 && s0.isConnected; });
    check(same, 'SEQ: the inspector\'s lists stay while it plays'); }
  await pg.evaluate(() => { const n = R.P.notes[0]; snapshot(); n.cond = 0x45; n.rat = 3 | SEQ_ACCENT; R.P.locks = [{ step: 1, param: 48, value: 99 }, { step: 0, param: 49, value: 30, mo: 1 }]; rollSend(true); }); await pg.waitForTimeout(900);
  P = await pg.evaluate(async () => await patRead(R.t, 5)); check(P.notes.some(n => n.cond === 0x45 && n.rat === (3 | 0x20)) && P.locks.length === 2 && P.locks[0].value === 99 && !P.locks[0].mo && P.locks[1].param === 49 && P.locks[1].mo === 1, 'SEQ: condition, ratchet, accent and a lock on the FM-1');
  await pg.evaluate(() => { R.lockP = 50; rollLoad(); }); await pg.waitForTimeout(700);
  check(await pg.evaluate(() => R.lockP === 48 && [...document.querySelectorAll('#tab_seq select option')].some(o => o.textContent === '● LEVEL · 1')), 'SEQ: the locked value shown and marked in the list (MOTION REC)');
  /* the inspector's own lists, as a hand uses them,
   * while it plays: 30 %, then x2, on the FM-1; the list shows what was chosen */
  { await pg.evaluate(async () => { await live(5, 2); R.sel = new Set([R.P.notes[0]]); R.inspKey = null; drawInspector(); });
    const sels = await pg.$$('#tab_seq select.sel'); let cs = null, rs = null;
    for (const h of sels) { const o = await h.evaluate(e => [...e.options].map(x => x.textContent).join('|')); if (/30%/.test(o)) cs = h; if (/\u00d72/.test(o)) rs = h; }
    if (cs) await cs.selectOption(String(0x43)); await pg.waitForTimeout(600);
    for (const h of await pg.$$('#tab_seq select.sel')) { const o = await h.evaluate(e => [...e.options].map(x => x.textContent).join('|')); if (/×2/.test(o)) rs = h; }   /* (drawn again: the list found again) */
    if (rs) await rs.selectOption('2'); await pg.waitForTimeout(900);
    const got = await pg.evaluate(async () => { const P = await patRead(R.t, 5); const sel = [...R.insp.querySelectorAll('select')].map(s => s.options[s.selectedIndex] && s.options[s.selectedIndex].textContent); await live(5, 2); return { n: P.notes.map(n => [n.cond, n.rat]), sel, playing: LV && LV.playing }; });
    console.log('  probability by hand:', JSON.stringify(got));
    check(!!cs && !!rs && got.n.some(([c, r]) => c === 0x43 && (r & 7) === 2) && got.sel[0] === '30%' && got.sel[1] === '\u00d72', 'SEQ: the probability and ratchet lists by hand, on the FM-1 (' + JSON.stringify(got.n) + ', ' + got.sel + ')'); }
  await pg.evaluate(() => { snapshot(); R.P.notes = []; R.P.locks = []; rollSend(true); }); await pg.waitForTimeout(700);
  await pg.evaluate(() => { const o = JSON.parse(R.hist.pop()); R.P.notes = o.n; R.P.locks = o.l; rollSend(true); }); await pg.waitForTimeout(700);
  P = await pg.evaluate(async () => (await patRead(R.t, 5)).notes.length); check(P === 2, 'SEQ: undo sends the notes back');
  /* on pattern 4 */
  { await pg.evaluate(async () => { R.pt = 3; await rollLoad(); snapshot(); R.P.notes = []; R.P.steps = 16; R.grid = 96; R.len = 96; R.lo = 48; drawRoll(); rollSend(true); });
    await pg.waitForTimeout(400);
    const at = (tick, note) => pg.evaluate(([t, n]) => { const G = rollGeom(), rc = R.cv.getBoundingClientRect(); return [rc.left + X0 + (t + 48) / 96 * G.sw, rc.top + (R.lo + R.rows - 1 - n) * G.rh + G.rh / 2]; }, [tick, note]);
    const notes = () => pg.evaluate(() => R.P.notes.map(n => [n.at, n.note, n.len]).sort((a, b) => a[0] - b[0] || a[1] - b[1]));
    const fm1 = async () => { await pg.waitForTimeout(600); return pg.evaluate(async () => (await patRead(R.t, 3)).notes.map(n => [n.at, n.note, n.len]).sort((a, b) => a[0] - b[0] || a[1] - b[1])); };
    const drag = async (a, b, mods = []) => { for (const m of mods) await pg.keyboard.down(m); await pg.mouse.move(...a); await pg.mouse.down(); await pg.mouse.move(...b, { steps: 8 }); await pg.mouse.up(); for (const m of mods) await pg.keyboard.up(m); await pg.waitForTimeout(100); };
    await pg.evaluate(() => setMode('draw'));
    /* DRAW: a drag paints four notes along the grid */
    await drag(await at(0, 60), await at(3 * 96, 60));
    let N = await fm1(); check(JSON.stringify(N) === JSON.stringify([[0, 60, 96], [96, 60, 96], [192, 60, 96], [288, 60, 96]]), 'SEQ DRAW: a drag paints 4 notes on the grid, on the FM-1 (' + JSON.stringify(N) + ')');
    /* DRAW: a click on a note takes it away */
    { const p = await at(96, 60); await pg.mouse.click(...p); }
    N = await notes(); check(N.length === 3 && !N.some(n => n[0] === 96), 'SEQ DRAW: a click on a note takes it away');
    /* B: back to SELECT */
    await pg.mouse.move(5, 5); await pg.keyboard.press('b'); check(await pg.evaluate(() => R.mode === 'sel' && localStorage.getItem('love.rollMode') === 'sel'), 'SEQ: B switches to SELECT (remembered)');
    /* SELECT: a click on empty ground draws nothing; a box selects two notes */
    { const p = await at(8 * 96, 70); await pg.mouse.click(...p); }
    check((await notes()).length === 3 && await pg.evaluate(() => R.ins === 768), 'SEQ SELECT: a click on empty ground: no note, the insert marker there');
    { const a = await at(-40, 62), b = await at(2 * 96, 58); await drag(a, b); }
    check(await pg.evaluate(() => R.sel.size === 2 && [...R.sel].every(n => n.at === 0 || n.at === 192)), 'SEQ SELECT: a box selects the notes it touches');
    /* arrows: up a semitone, then Shift+→ a step longer */
    await pg.keyboard.press('ArrowUp'); await pg.keyboard.press('Shift+ArrowRight');
    N = await fm1(); check(N.filter(n => n[1] === 61 && n[2] === 192).length === 2 && N.some(n => n[0] === 288 && n[1] === 60), 'SEQ SELECT: ↑ and Shift+→ on the selection, on the FM-1 (' + JSON.stringify(N) + ')');
    /* Ctrl+D: the selection again after itself */
    await pg.keyboard.press('Control+d');
    N = await notes(); check(N.length === 5 && N.filter(n => n[1] === 61).map(n => n[0]).join() === '0,192,384,576', 'SEQ SELECT: Ctrl+D duplicates after the selection (' + JSON.stringify(N) + ')');
    /* the selection dragged by one of its notes: the whole group moves, on the grid */
    { const p = await at(384, 61), q = await at(480, 63); await drag(p, q); }
    N = await notes(); check(N.filter(n => n[1] === 63).map(n => n[0]).join() === '480,672' && !N.some(n => n[1] === 61 && n[0] >= 384), 'SEQ SELECT: the selection dragged together (' + JSON.stringify(N) + ')');
    /* drag a note's right edge: the selection's lengths */
    await pg.keyboard.press('Escape'); check(await pg.evaluate(() => R.sel.size === 0), 'SEQ SELECT: Esc: nothing selected');
    { const p = await pg.evaluate(() => { const G = rollGeom(), rc = R.cv.getBoundingClientRect(), n = R.P.notes.find(n => n.at === 288); const B = noteBox(n, G); return [rc.left + B.x + B.w - 2, rc.top + B.y + B.h / 2, rc.left + B.x + B.w - 2 + G.sw * 2]; });
      await drag([p[0], p[1]], [p[2], p[1]]); }
    N = await notes(); check(N.some(n => n[0] === 288 && n[1] === 60 && n[2] === 288), 'SEQ SELECT: its right edge dragged: 2 steps longer (' + JSON.stringify(N) + ')');
    /* Alt-drag: a copy moved, the note left */
    { const a = await at(288, 60), b = await at(10 * 96, 64); await drag(a, b, ['Alt']); }
    N = await fm1(); check(N.length === 6 && N.some(n => n[0] === 288 && n[1] === 60) && N.some(n => n[0] === 960 && n[1] === 64 && n[2] === 288), 'SEQ SELECT: Alt-drag copies, on the FM-1 (' + JSON.stringify(N) + ')');
    /* a plain drag moves; Ctrl+X then Ctrl+V at the marker */
    { const a = await at(960, 64), b = await at(12 * 96, 64); await drag(a, b); }
    N = await notes(); check(N.some(n => n[0] === 1152 && n[1] === 64) && !N.some(n => n[0] === 960), 'SEQ SELECT: a drag moves the note');
    { const a = await at(1152, 64), q = await at(1152 + 40, 64); await drag(a, q, ['Control']); }
    N = await notes(); check(N.some(n => n[1] === 64 && n[0] > 1152 && n[0] % 96 !== 0), 'SEQ SELECT: Ctrl held: moved off the grid (' + JSON.stringify(N) + ')');
    await pg.keyboard.press('Control+x'); check((await notes()).length === 5, 'SEQ SELECT: Ctrl+X cuts');
    { const p = await at(4 * 96, 50); await pg.mouse.click(...p); } await pg.keyboard.press('Control+v');
    N = await fm1(); check(N.length === 6 && N.some(n => n[0] === 384 && n[1] === 64), 'SEQ SELECT: Ctrl+V pastes at the insert marker, on the FM-1 (' + JSON.stringify(N) + ')');
    /* double-click on empty ground: a note; on it again: away */
    { const p = await at(14 * 96, 55); await pg.mouse.dblclick(...p); }
    check((await notes()).some(n => n[0] === 1344 && n[1] === 55), 'SEQ SELECT: double-click on empty ground: a note');
    { const p = await at(14 * 96, 55); await pg.mouse.dblclick(...p); }
    check(!(await notes()).some(n => n[0] === 1344), 'SEQ SELECT: double-click on a note: away');
    /* undo all the way back, redo once */
    await pg.keyboard.press('Control+z'); check((await notes()).some(n => n[0] === 1344), 'SEQ: Ctrl+Z');
    await pg.keyboard.press('Control+y'); check(!(await notes()).some(n => n[0] === 1344), 'SEQ: Ctrl+Y');
    await shot('seq-modes');
    await pg.evaluate(async () => { R.pt = 5; await rollLoad(); }); }
  await shot('seq');
  /* what is changed goes to the clip it was changed in and nothing is lost on the way: another track chosen
   * at once; a lock, then a note within 0.2 s; ↶ once another clip is shown; what the FM-1 wrote since, read as the
   * pointer comes over the roll */
  { const r = await pg.evaluate(async () => {
      const N = (at, note) => ({ at, len: 96, note, vel: 100, cond: 0, rat: 1 }), see = async (t, p) => { R.t = t; R.pt = p; drawSeq(); await rollLoad(); }, o = {};
      const trk = t => [...document.querySelectorAll('#tab_seq button')].find(b => b.textContent === trkName(t)).click(), got = async (t, p) => (await patRead(t, p)).notes.map(n => n.note).join();
      await patWrite(1, 6, 16, []); await patWrite(1, 7, 16, [N(0, 70)]); await patWrite(2, 6, 16, [N(0, 40)]);
      await see(1, 6); snapshot(); R.P.notes = [N(0, 60), N(96, 62)]; rollSend(); await sleep(60); trk(2); await sleep(900); o.track = [await got(1, 6), await got(2, 6)];
      await see(1, 6); snapshot(); R.P.locks = [{ step: 0, param: 48, value: 77 }]; rollSend(true); await sleep(50); R.P.notes.push(N(192, 64)); rollSend(); await sleep(700);
      const P = await patRead(1, 6); o.both = [P.notes.length, P.locks.length];
      R.pt = 7; await rollLoad(); window.dispatchEvent(new KeyboardEvent('keydown', { key: 'z', ctrlKey: true })); await sleep(600); o.undo = await got(1, 7);
      await patWrite(1, 7, 16, [N(0, 70), N(480, 72)]); await sleep(1600); return o; });
    check(r.track.join('/') === '60,62/40', 'SEQ: notes drawn, another track chosen at once: each clip keeps its own (' + r.track.join('/') + ')');
    check(r.both.join() === '3,1', 'SEQ: a lock and a note within 0.2 s: both on the FM-1 (' + r.both + ')');
    check(r.undo === '70', 'SEQ: ↶ once another clip is shown leaves it alone (' + r.undo + ')');
    const c1 = await (await pg.$('#tab_seq canvas.roll')).boundingBox(); await pg.mouse.move(c1.x + 300, c1.y + 40); await pg.mouse.move(c1.x + 320, c1.y + 60, { steps: 4 }); await pg.waitForTimeout(500);
    check(await pg.evaluate(() => R.P.notes.map(n => n.note).join() === '70,72'), 'SEQ: what the FM-1 wrote since is read as the pointer comes over the roll');
    await pg.evaluate(async () => { R.t = 0; R.pt = 5; drawSeq(); await rollLoad(); }); }
  /* the drums grid */
  await pg.evaluate(async () => { R.t = DRUM_T; R.pt = 6; drawSeq(); await rollLoad(); }); await pg.waitForTimeout(400);
  await pg.evaluate(() => setMode('draw')); const cv2 = await pg.$('#tab_seq canvas.roll'); const c2 = await cv2.boundingBox(); await pg.mouse.click(c2.x + 70, c2.y + 10); await pg.waitForTimeout(700);
  P = await pg.evaluate(async () => (await patRead(DRUM_T, 6)).notes); check(P.length === 1 && P[0].note === 15, 'SEQ: a drum hit on the grid (' + JSON.stringify(P) + ')'); await shot('seq-drums');
  /* a MIDI file out, then in */
  const mid = await pg.evaluate(() => { let got = null; const keep = save; save = (b, n) => { got = Array.from(b); }; return midiFile(5).then(() => { save = keep; return got; }); });
  check(mid && mid[0] === 0x4D && mid.length > 60, 'SEQ: a MIDI file made');
  await pg.evaluate(async m => { R.t = 1; R.pt = 4; await rollLoad(); await midiImport(Uint8Array.from(m), 'e2e.mid'); }, mid);   /* (its first track: tempo only; then track 1's) */
  await pg.waitForTimeout(800);
  P = await pg.evaluate(async () => (await patRead(1, 4)).notes.length); check(P >= 1, 'SEQ: a MIDI file read into a pattern (' + P + ')');
  /* a file at velocity 64 and 48: the loudest brought to NORM (100), the other with it */
  await pg.evaluate(async () => { const tk = [0, 0x90, 60, 64, 0x81, 0x40, 0x80, 60, 0, 0, 0x90, 64, 48, 0x81, 0x40, 0x80, 64, 0, 0, 0xFF, 0x2F, 0];
    const f = [0x4D, 0x54, 0x68, 0x64, 0, 0, 0, 6, 0, 0, 0, 1, 0, 96, 0x4D, 0x54, 0x72, 0x6B, 0, 0, 0, tk.length, ...tk];
    R.t = 1; R.pt = 5; await rollLoad(); await midiImport(Uint8Array.from(f), 'soft.mid'); });
  await pg.waitForTimeout(800);
  P = await pg.evaluate(async () => (await patRead(1, 5)).notes.map(n => n.vel)); check(P.length === 2 && P[0] === 100 && P[1] === 75, 'SEQ: a soft MIDI file brought to NORM (' + JSON.stringify(P) + ')');
  check(await pg.evaluate(() => { const t = performance.now(), r = midiParse(Uint8Array.from([0x4D, 0x54, 0x68, 0x64, 0, 0, 0, 6, 0, 0, 0, 1, 0, 96, 0x4D, 0x54, 0x72, 0x6B, 255, 0, 0, 0, 0, 0x90, 60, 100, 96, 0x80, 60, 0]));
    return r.trs[0].length === 1 && performance.now() - t < 1000; }), 'SEQ: a damaged MIDI file read to its end, no further');
  /* SONG */
  await tab('song'); await pg.evaluate(async () => { SONG.e = [{ bar: 0, mute: 0, pat: [0, 1, 0, 0, 0] }, { bar: 4, mute: 2, pat: [1, 1, 0, 0, 0] }]; SONG.len = 8; await songSend(); }); await pg.waitForTimeout(800);
  check(await pg.evaluate(() => SONG.e.length === 2 && SONG.len === 8 && SONG.e[1].mute === 2), 'SONG: sent and read back'); await shot('song');
  /* MIXER, SETTINGS */
  await tab('mixer'); await shot('mixer');
  await pg.evaluate(() => homeSet(43, 77)); await pg.waitForTimeout(400); check(await pg.evaluate(() => HOME.r[43] === 77), 'MIXER: the delay\'s MIX set');
  await pg.evaluate(async () => { await homeSet(50, 2); await homeSet(53 + 3 * 3, 3); }); await pg.waitForTimeout(300);
  check(await pg.evaluate(() => MIX.k.get(50).get() === 2 && MIX.k.get(62).get() === 3), 'MIXER: CHORUS STRING, PULSE DIST FUZZ set and read back');
  { const r = await pg.evaluate(async () => { for (const [id, v] of [[69, 60], [70, 1], [71, 50], [41, 5]]) await homeSet(id, v); await homeRead(); drawHomeVals(); return [69, 70, 71, 41].map(id => MIX.k.get(id).querySelector('.v').textContent).join(); });
    check(r === '60,ON,50,4T', 'MIXER: the delay\'s FDBK, PING, TIME, the reverb\'s SIZE set and read back (' + r + ')'); await pg.evaluate(() => homeSet(70, 0)); }
  await tab('settings'); await shot('settings');
  /* REC when the track changes: STOP by default, KEEP from the editor, read back */
  const rk = await pg.evaluate(async () => { await homeRead(); const s = SET.ctl.find(x => x[0] === 47)[1]; const v0 = s.value; await homeSet(47, 1); const v1 = s.value; await homeSet(47, 0); return [v0, v1, s.value].join(','); });
  check(rk === '0,1,0', 'SETTINGS: REC when the track changes: STOP, then KEEP, then STOP (' + rk + ')');
  { const r = await pg.evaluate(() => [[...document.querySelectorAll('#tab_settings h3')].map(h => h.textContent).join(), document.querySelectorAll('#tab_settings select').length, SET.ctl.filter(([, s]) => s.selectedIndex < 0).length, [...document.querySelectorAll('#tab_settings .pgroup')].filter(g => !g.lastChild.textContent).length]);
    check(r.join('|') === 'PANEL,AUDIO,REC,MIDI,REMOTE,SYNC,SYSTEM,LOAD|23|0|0', 'SETTINGS: the MENU\'s sections, each setting at a choice it has, each explained (' + r.join('|') + ')'); }
  await pg.evaluate(() => homeSet(4, 1)); await pg.waitForTimeout(300); check(await pg.evaluate(() => HOME.r[4] === 1), 'SETTINGS: SPEAKER LOWCUT on'); await pg.evaluate(() => homeSet(4, 0));
  /* LIBRARY, KITS */
  await tab('library'); await pg.waitForTimeout(1500); await shot('library');
  check(await pg.evaluate(() => LIB.f && recName(LIB.recs[5]) === 'E2E SOUND'), 'LIBRARY: your sounds read');
  await pg.evaluate(async () => { LIB.fav = [3, 1005]; const r = LIB.recs[5]; r.set([0x52, 0x45, 0x4E, 0x41, 0x4D, 0x45, 0x44], 4); for (let i = 11; i < 16; i++) r[i] = 0; await fileWrite(1, 0, usBytes()); await retryBusy(() => readNames()); }); await pg.waitForTimeout(500);
  check(await pg.evaluate(() => NAMES.user[5].name === 'RENAMED'), 'LIBRARY: a sound renamed on the FM-1');
  await tab('kits'); await shot('kits');
  await pg.evaluate(() => act(11, 4, 5, (-3) & 255)); await pg.waitForTimeout(400); s = await LVs(); check(s.pads[4].tune === 5 && s.pads[4].dec === -3, 'KITS: a pad\'s TUNE and DECAY');
  /* SAMPLES, PROJECTS, banks */
  await pg.evaluate(() => { SM.follow = false; });   /* (what DUST plays not opened by itself, till the workshop's own check) */
  await tab('samples'); await pg.waitForTimeout(500); check(await pg.evaluate(() => SM.slots && SM.slots.length === 24 && POOL.total === 420), 'SAMPLES: the pool\'s 24 slots read'); await shot('samples');
  check(await pg.evaluate(() => /KB free of 420 KB \(about \d+ s at 22 kHz\).*KB \(\d+ s\)/.test(document.querySelector('.poolmap').textContent)), 'SAMPLES: the room left told in seconds too');
  await tab('projects'); await shot('projects');
  const pj = await pg.evaluate(() => fileRead(2, 0).then(d => d.length)); check(pj > 100, 'PROJECTS: the project now read (' + pj + ' B)');
  /* the one project: the project now written to the FM-1 (through its flash as it comes), read back the same */
  const rt = await pg.evaluate(async () => { const d = await fileRead(2, 0); await fileWrite(0, 0, d); await retryBusy(() => refreshInfo(), 80);
    const b = await retryBusy(() => fileRead(0, 0), 80); return d.length === b.length && d.every((x, i) => x === b[i]) ? d.length : -1; });
  check(rt > 100, 'PROJECTS: written to the FM-1 and read back the same (' + rt + ' B)');
  /* a BREAK: 2 bars at 100 BPM, a hit on each 8th (kick, hat, snare...) as a WAV; AUTO finds the 16 hits; sent to
   * U2: 16 zones; SLICE on track 2 (SRC U2), the tempo 100, the pattern: slice k on its 8th */
  await tab('samples'); await pg.waitForTimeout(300);
  const bk = await pg.evaluate(async () => {
    const R = 22050, dur = 2 * 4 * 60 / 100, n = Math.round(dur * R), x = new Float32Array(n), hits = [];
    let seed = 7; const rnd = () => (seed = (seed * 16807) % 2147483647) / 2147483647 - 0.5;
    for (let h = 0; h < 16; h++) { const at = Math.round(h * n / 16); hits.push(at); const kind = h % 4;
      for (let i = 0; i < 4000 && at + i < n; i++) { const e = Math.exp(-i / (kind === 0 ? 1500 : 500)); x[at + i] += e * (kind === 0 ? Math.sin(i * 2 * Math.PI * 60 / R) * 0.9 : rnd() * (kind === 2 ? 0.8 : 0.4)); } }
    const f = new Uint8Array(44 + 2 * n), dv = new DataView(f.buffer), w = (o, t) => { for (let i = 0; i < 4; i++) f[o + i] = t.charCodeAt(i); };
    w(0, 'RIFF'); dv.setUint32(4, 36 + 2 * n, true); w(8, 'WAVE'); w(12, 'fmt '); dv.setUint32(16, 16, true); dv.setUint16(20, 1, true); dv.setUint16(22, 1, true);
    dv.setUint32(24, R, true); dv.setUint32(28, 2 * R, true); dv.setUint16(32, 2, true); dv.setUint16(34, 16, true); w(36, 'data'); dv.setUint32(40, 2 * n, true);
    for (let i = 0; i < n; i++) dv.setInt16(44 + 2 * i, Math.max(-32768, Math.min(32767, Math.round(x[i] * 32767))), true);
    SM.mode = 2; SM.slot = 1;
    SM.auto = 16; SM.name = 'SAMPLE';
    await loadFiles([new File([f], 'AMEN TEST.wav', { type: 'audio/wav' })]);
    const cuts = SM.cuts.slice(), near = cuts.filter((c, k) => Math.abs(c - hits[k + 1]) < 300).length;
    window.confirm = () => true;
    await uploadSamples(); await sleep(1500); await readSlots();
    const s = await getSound(0), P = await patRead(0, 255); await live(0);
    return { cuts: cuts.length, near, bars: SM.bars, bpm: +bpmOf().toFixed(1), nz: SM.slots[1].nz, name: SM.slots[1].name, eng: ENGINES[s.e], src: s.v[0],
      notes: P.notes.length, steps: P.steps, at5: P.notes[5] && P.notes[5].at, n5: P.notes[5] && P.notes[5].note, tempo: LV && LV.bpm };
  });
  console.log('  break:', JSON.stringify(bk));
  check(bk.cuts === 15 && bk.near === 15, 'BREAK: AUTO finds the 16 hits (' + bk.near + ' of ' + bk.cuts + ' cuts on them)');
  check(bk.bars === 2 && Math.abs(bk.bpm - 100) < 0.2, 'BREAK: 2 bars, 100 BPM (' + bk.bars + ', ' + bk.bpm + ')');
  check(bk.nz === 16 && bk.name === 'AMEN TES', 'BREAK: sent as 16 zones (' + bk.nz + ', ' + bk.name + ')');
  check(bk.eng === 'SLICE' && bk.src === 2, 'BREAK: SLICE on track 1, SRC U2 (' + bk.eng + ', ' + bk.src + ')');
  check(bk.notes === 16 && bk.steps === 32 && Math.abs(bk.at5 - 5 * 2 * 96) <= 6 && bk.n5 === 65, 'BREAK: its pattern, slice k on its 8th (' + bk.notes + ' notes, ' + bk.steps + ' steps, ' + bk.at5 + ', ' + bk.n5 + ')');
  await shot('samples-break');
  /* a KIT: 3 cells, each named and set (PLAY VOLUME PITCH DECAY), sent to U6 with its sheet; DUST plays it */
  const kt = await pg.evaluate(async () => {
    const wav = (hz, nm) => { const R = 22050, n = 4000, f = new Uint8Array(44 + 2 * n), dv = new DataView(f.buffer), w = (o, t) => { for (let i = 0; i < 4; i++) f[o + i] = t.charCodeAt(i); };
      w(0, 'RIFF'); dv.setUint32(4, 36 + 2 * n, true); w(8, 'WAVE'); w(12, 'fmt '); dv.setUint32(16, 16, true); dv.setUint16(20, 1, true); dv.setUint16(22, 1, true);
      dv.setUint32(24, R, true); dv.setUint32(28, 2 * R, true); dv.setUint16(32, 2, true); dv.setUint16(34, 16, true); w(36, 'data'); dv.setUint32(40, 2 * n, true);
      for (let i = 0; i < n; i++) dv.setInt16(44 + 2 * i, Math.round(Math.sin(i * 2 * Math.PI * hz / R) * Math.exp(-i / 1500) * 20000), true);
      return new File([f], nm, { type: 'audio/wav' }); };
    window.__was = { mode: SM.mode, slot: SM.slot, name: SM.name, files: SM.files, x: SM.x };
    SM.mode = 1; SM.slot = 5; SM.kit = Array(16).fill(null); SM.name = 'MYKIT'; SM.doKit = true; drawSamples();
    await loadFiles([wav(60, 'kick gabber.wav'), wav(200, 'Snare-01.wav'), wav(900, 'hä hat!.wav')]);
    const names = SM.kit.slice(0, 3).map(c => c && c.name), rows = SM.padsEl.querySelectorAll('input[type=range]').length;
    Object.assign(SM.kit[1], { name: 'CLAP', vol: 70, pit: -5, dec: 40, ply: 2 }); Object.assign(SM.kit[2], { ply: 4 });
    window.confirm = () => true; await uploadSamples(); await sleep(1500); await readSlots();
    drawSamples();
    const b = await smpRead(5), len = u32(b, 16), sh = b.slice(512 + len - 160, 512 + len), s = await getSound(0);
    return { names, rows, nz: SM.slots[5].nz, magic: String.fromCharCode(...b.slice(24, 28)), c1: String.fromCharCode(...sh.slice(10, 14)), c1s: Array.from(sh.slice(16, 20)), c2p: sh[29], eng: ENGINES[s.e], src: s.v[0], back: await retryBusy(() => ask(ED.SET, [0, 0, ...w16(2)]), 80) };   /* (DUST back on the break, U2, for what follows) */
  });
  console.log('  kit:', JSON.stringify(kt));
  check(kt.names.join() === 'KICK G,SNARE-,HA HAT' && kt.rows === 3, 'KIT: the cells named by their files, 6 capitals; the chosen one with its settings (' + kt.names + ', ' + kt.rows + ')');
  check(kt.nz === 3 && kt.magic === 'KCEL' && kt.c1 === 'CLAP' && kt.c1s.join() === '70,251,40,2' && kt.c2p === 4, 'KIT: sent with its sheet: names, VOLUME PITCH DECAY PLAY (' + JSON.stringify(kt) + ')');
  check(kt.eng === 'SLICE' && kt.src === 6, 'KIT: DUST plays it (' + kt.eng + ', SRC ' + kt.src + ')');
  await shot('samples-kit'); await pg.evaluate(() => { Object.assign(SM, window.__was); drawSamples(); });
  /* the WORKSHOP: a word sung, an effect, its dose, undone, sent to U10, DUST plays it at its root; in KIT, a cell of its own, changed in the box */
  const ws = await pg.evaluate(async () => {
    const was = { mode: SM.mode, slot: SM.slot, name: SM.name, files: SM.files, x: SM.x, a: SM.a, b: SM.b, cuts: SM.cuts, cell: null, kit: SM.kit, root: SM.root }, o = {};
    SM.mode = 0; SM.slot = 9; SM.name = 'SAMPLE'; SM.x = null; wsFresh(); drawSamples(); o.drop = !!document.querySelector('.wave .drop');
    await voSing(); o.sung = SM.x.length; o.name = SM.name; o.root = SM.root; VO.voice = 1; await voSing(true); o.again = SM.hist.length;
    const x = SM.x; await wsFx(17); o.hall = SM.x !== x && SM.last.i === 17; await wsFx(17, 1); o.undo = SM.hist.length; o.dosed = SM.x.length; [...document.querySelectorAll('.shopbox .btn')].find(b => b.textContent === L('wsUndo')).click(); o.back = SM.x === x;
    window.confirm = () => true; await uploadSamples(); await sleep(800); await readSlots(); o.nz = SM.slots[9].nz; o.on = SM.slots[9].name;
    SM.mode = 1; SM.kit = Array(16).fill(null); drawSamples(); await voSing(); await voSing(); VO.tab = 1; await obMake(); OB.set[2] = 0.9; await obMake(true); OB.seed = 2; await obMake(true); o.obj = SM.kit[2].name + SM.kit.filter(c => c).length; VO.tab = 0; wsCell(1); wsTool(TOOLS[0]); o.cells = SM.kit.filter(c => c).length; o.cell = SM.cell; o.kept = SM.kit[1].x === SM.x && SM.kit[0].x !== SM.x;
    /* BOUNCE: a low sound at a low rate, its silence out, sent byte for byte, read back the same; a kit's too */
    const lowS = Float32Array.from({ length: 22050 }, (_, i) => i < 11025 ? 0.5 * Math.sin(2 * Math.PI * 60 * i / 22050) * Math.exp(-i / 2500) : 0), hiss = (r => Float32Array.from({ length: 9000 }, (_, i) => 0.4 * r() * Math.exp(-i / 2000)))(rng(3));
    SM.mode = 1; smNew(); SM.name = 'BOUNCE'; SM.kit[0] = { x: lowS, name: 'LOW', vol: 100, pit: 0, dec: 127, ply: 1 }; SM.kit[2] = { x: hiss, name: 'HISS', vol: 100, pit: 0, dec: 127, ply: 1 }; wsCell(0); o.dirty = smDirty(); await wsBounce(); o.low = SM.kit[0].enc.rate; o.lowN = SM.x.length; o.undone = SM.hist.length; await wsBounceAll(); o.hiss = SM.kit[2].enc.rate;
    SM.slot = 9; await uploadSamples(); o.clean = !smDirty(); const e0 = SM.kit[0].enc.data, e2 = SM.kit[2].enc.data; SM.kit = Array(16).fill(null); SM.x = null; SM.clean = null; SM.open = SM.seen = SM.on = -1; await readSlots(); SM.follow = true; await followDust(true); SM.follow = false;
    const eq = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]); o.follow = SM.open === 9 && SM.name === 'BOUNCE'; o.same = !!SM.kit[0] && !!SM.kit[2] && eq(SM.kit[0].enc.data, e0) && eq(SM.kit[2].enc.data, e2) && !SM.kit[1] && !smDirty();
    SM.kit[0].name = 'SUB'; o.dirty2 = smDirty(); await uploadSamples(); const b2 = await smpRead(9); o.resent = eq(b2.slice(512, 512 + e0.length), e0);
    await kitFiles([new File([kWav(hiss)], 'a.wav'), new File([kWav(hiss)], 'a.wav')], 4); o.files = [4, 5].map(k => SM.kit[k] && SM.kit[k].name).join(); SM.clean = smSig(); SM.follow = true; await sndLoad(0, SLOT_SND + 1); { const t0 = performance.now(); do { await sleep(200); await followDust(true); } while ((SM.busy || SM.mode !== 2) && performance.now() - t0 < 6000); o.settled = Math.round(performance.now() - t0); } o.mode = [SM.mode, SM.dm, SM.open].join(); SM.follow = false;
    await retryBusy(() => ask(ED.SAMPLE, [4, 9]), 80); stopSample(); Object.assign(SM, was); wsFresh(); drawSamples(); await readSlots(); return o; });
  console.log('  workshop:', JSON.stringify(ws));
  check(ws.drop && ws.sung > 20000 && ws.name === 'LOVE' && ws.root === 60 && ws.again === 1, 'WORKSHOP: a word sung in the box, another voice in its place');
  check(ws.hall && ws.undo === 2 && ws.dosed > ws.sung && ws.back, 'WORKSHOP: an effect, its dose, undone in one go');
  check(ws.nz === 1 && ws.on === 'LOVE', 'WORKSHOP: sent to the FM-1');
  check(ws.low === 11025 && ws.hiss === 22050 && ws.lowN < 21000 && ws.undone === 1, 'BOUNCE: a low sound at 11 kHz, a hiss at 22, the silence out, undone in one go (' + [ws.low, ws.hiss, ws.lowN] + ')');
  check(ws.dirty && ws.clean && ws.follow && ws.same && ws.dirty2 && ws.resent, 'KIT: what DUST plays opened by itself, byte for byte, sent again the same');
  check(ws.mode === '2,2,1', 'SAMPLES: DUST put on SLICE on the FM-1, the page goes there too (' + ws.mode + ', ' + ws.settled + ' ms)');
  check(ws.files === 'A,A2', 'KIT: files dropped on a cell, the next in the next (' + ws.files + ')');
  check(ws.cells === 3 && ws.obj === 'RISER3' && ws.cell === 1 && ws.kept, 'WORKSHOP: in KIT, a cell each (two words, a RISER), the one in the box changed');
  /* DUST alone plays samples: a break has no other track to go to */
  const bd2 = await pg.evaluate(async () => { SM.mode = 2; drawSamples();
    const o = [...document.querySelectorAll('#tab_samples select')].some(x => [...x.options].some(o => /HALO|ACID|PULSE/.test(o.textContent))); Object.assign(SM, window.__was); drawSamples(); return o; });
  check(!bd2, 'BREAK: DUST only, no other track offered');
  /* how a sound is kept (curves.js): the bytes tools/curves.py and tests/sound_test.c make of the same sound (CURVES_SAME); what fits in so many bytes */
  const kept = await pg.evaluate(() => {
    const x = new Float32Array(5000); let r = 1, h = 2166136261;
    for (let i = 0; i < 5000; i++) { const a = 28000 - 5 * i, t = Math.floor(i * i / 7) & 1023; r = (Math.imul(r, 1664525) + 1013904223) >>> 0; x[i] = ((((t < 512 ? t : 1023 - t) * 2 - 511) * a >> 9) + (((r >>> 16) - 32768) * a >> 18)) / 32768; }
    const b = toCurves(x), y = ofCurves(b, 5000); for (const v of b) h = Math.imul(h ^ v, 16777619) >>> 0;
    let e = 0, s = 0, most = true; for (let i = 0; i < 5000; i++) { e += (x[i] - y[i]) ** 2; s += x[i] ** 2; }
    for (let n = 1; n < 2000; n++) { const c = curveBytes(n); if (curveMost(c) < n || curveMost(c - 1) >= n) most = false; }
    return { h: h.toString(16).padStart(8, '0'), db: +(10 * Math.log10(s / e)).toFixed(1), len: b.length, most, sec: poolSec(396) }; });
  check(kept.h === '0098e36e' && kept.len === 2740 && kept.db > 25 && kept.most && kept.sec === 33, 'SAMPLES: a sound written as the tools and the tests do, read back, what fits (' + JSON.stringify(kept) + ')');
  /* a sound of the FM-1 opened by EDIT has no file: cut in half, SEND puts it back; one taken by a file's name */
  const es = await pg.evaluate(async () => {
    const R = 22050, n = R, f = new Uint8Array(44 + 2 * n), dv = new DataView(f.buffer), w = (o, t) => { for (let i = 0; i < 4; i++) f[o + i] = t.charCodeAt(i); };
    w(0, 'RIFF'); dv.setUint32(4, 36 + 2 * n, true); w(8, 'WAVE'); w(12, 'fmt '); dv.setUint32(16, 16, true); dv.setUint16(20, 1, true); dv.setUint16(22, 1, true);
    dv.setUint32(24, R, true); dv.setUint32(28, 2 * R, true); dv.setUint16(32, 2, true); dv.setUint16(34, 16, true); w(36, 'data'); dv.setUint32(40, 2 * n, true);
    for (let i = 0; i < n; i++) dv.setInt16(44 + 2 * i, Math.round(Math.sin(i * 0.08) * 20000), true);
    SM.mode = 0; SM.slot = 8; SM.name = 'SAMPLE'; drawSamples(); await loadFiles([new File([f], 'long tone.wav', { type: 'audio/wav' })]); const name = SM.name; SM.pk = Math.max(...SM.x);
    await uploadSamples(); await sleep(700); const a = u32(await smpRead(8), 16);
    await readSlots(); await openSlot(8); let far = 0; for (let i = 0; i < SM.x.length; i++) far = Math.max(far, Math.abs(SM.x[i] - Math.sin(i * 0.08) * SM.pk)); SM.b = Math.floor(SM.x.length / 2); await uploadSamples(); await sleep(700); const b = u32(await smpRead(8), 16);
    await ask(ED.SAMPLE, [4, 8]); await sleep(500); await readSlots(); Object.assign(SM, window.__was); drawSamples(); return { name, a, b, far }; });
  check(es.name === 'LONG TON' && es.b > 1000 && es.b < es.a * 0.6 && es.far < 0.02, 'SAMPLES: a slot opened by EDIT, cut in half, sent back (' + JSON.stringify(es) + ')');
  /* SOUND on DUST lists what the FM-1's SOUNDS does, your slots: a kit chosen there, then the break again */
  { await tab('sound'); await pg.evaluate(() => { SND.t = 0; drawSound(); return soundLoad(); }); await pg.waitForTimeout(400);
    const pickS = async n => { await pg.click('#tab_sound .list div:not(.hd) >> text=' + n); await pg.waitForTimeout(1500); return pg.evaluate(async () => { const s = await getSound(0); return ENGINES[s.e] + ' U' + s.v[0]; }); };
    const k1 = await pickS('MYKIT'), k2 = await pickS('AMEN TES');
    check(k1 === 'SLICE U6' && k2 === 'SLICE U2', 'SOUND: DUST\'s list is your slots: a kit, then a break (' + k1 + ', ' + k2 + ')'); await shot('sound-dust'); }
  /* DRUM KIT: PULSE's own kits only, DUST's are in SAMPLES */
  await pg.evaluate(() => ask(ED.LIVE, [23, 0, 2, 73, 78, 84, 82, 79, 0]));   /* scene 1 named INTRO: still there once cell 1 was read (below) */
  await tab('kits'); await pg.waitForTimeout(800);
  check(await pg.evaluate(() => !document.querySelector('#tab_kits').textContent.includes('AMEN TES') && [...document.querySelectorAll('#tab_kits button')].some(b => b.textContent === 'INIT')), 'DRUM KIT: PULSE\'s INIT, KIT 1..4 and the factory\'s, none of DUST\'s');
  await shot('kits-yours');
  /* a PULSE cell in depth: MODEL and every knob of its engine, set on the FM-1 (op 19), read back (op 23) */
  { await pg.evaluate(() => live(20, 0, 0).then(drawKits)); await pg.waitForTimeout(900);
    const a = await pg.evaluate(() => ({ g: [...document.querySelectorAll('#tab_kits .cellpages .pgroup h4')].map(h => h.textContent).join(),
      lab: [...document.querySelectorAll('#tab_kits .cellpages .knob .l')].map(l => l.textContent), want: LV.cell && DK_PAGES.flatMap(([, fs]) => fs).map(f => LV.cell.k[f].name).filter(Boolean),
      model: KIT.model.value, btn: KIT.cellBtns[0].textContent, n: KIT.cellBtns.length }));
    check(a.g === 'SOUND,SOURCE,FILTER,HIT,AMP,MIX' && a.n === 16 && a.model === '0' && a.btn === 'KICK' && a.want && a.lab.join() === a.want.join(), 'CELL: KICK, its pages and knobs as the FM-1 names them (' + JSON.stringify(a) + ')');
    let r = await pg.evaluate(() => live(19, 0, 4, 90).then(s => ({ v: s.cell.k[4].v, kit: s.pkit })));
    check(r.v === 90 && r.kit === 1, 'CELL: TONE set on INIT, the first KIT its copy (' + JSON.stringify(r) + ')');
    r = await pg.evaluate(async () => { const k = [...document.querySelectorAll('#tab_kits .knob')].find(k => k.dataset.f === '5'); k.scrollIntoView({ block: 'center' }); const b = k.getBoundingClientRect(); return { x: b.x + b.width / 2, y: b.y + 15, v: LV.cell.k[5].v }; });
    await pg.mouse.move(r.x, r.y); await pg.mouse.down(); await pg.mouse.move(r.x, r.y - 40, { steps: 5 }); await pg.mouse.up(); await pg.waitForTimeout(700);
    const r2 = await pg.evaluate(() => LV.cell.k[5].v); check(r2 > r.v, 'CELL: RESO dragged up, the FM-1 follows (' + r.v + ' -> ' + r2 + ')');
    r = await pg.evaluate(() => Promise.all([live(19, 0, 16, -20 & 255), live(19, 0, 17, 2), live(19, 0, 18, -10 & 255), live(19, 0, 6, 1)]).then(() => LV.cell.k));
    check(r[16].v === -20 && r[17].v === 2 && r[18].v === -10 && r[6].v === 1, 'CELL: PAN L20, CHOKE B, VELO -10, TYPE HP (' + [16, 17, 18, 6].map(f => r[f].v) + ')');
    await pg.waitForTimeout(500);
    const t = await pg.evaluate(() => [...document.querySelectorAll('#tab_kits .knob')].filter(k => ['16', '17', '6'].includes(k.dataset.f)).map(k => k.querySelector('.v').textContent).join());
    check(t === 'HP,L20,B', 'CELL: values in words as on the FM-1 (' + t + ')');
    r = await pg.evaluate(() => live(19, 0, 21, -6 & 255).then(() => new Promise(f => setTimeout(() => f([LV.cell.k[21].v, [...document.querySelectorAll('#tab_kits .knob')].find(k => k.dataset.f === '21').querySelector('.v').textContent].join()), 300))));
    check(r === '-6,-6dB', 'CELL: LEVEL set and read back (' + r + ')'); await pg.evaluate(() => live(19, 0, 21, 0));
    await pg.selectOption('#tab_kits .tools select', '1'); await pg.waitForTimeout(1200);
    r = await pg.evaluate(() => ({ m: LV.cell.models[0], grit: LV.cell.k[14].name, btn: KIT.cellBtns[0].textContent, lab: [...document.querySelectorAll('#tab_kits .cellpages .knob .l')].map(l => l.textContent).join() }));
    check(r.m === 1 && r.grit === 'NOISE' && r.btn === 'SNARE' && r.lab.includes('NOISE'), 'CELL: MODEL SNARE, its own knobs (' + JSON.stringify(r) + ')');
    r = await pg.evaluate(() => [LIVE.dpads[0].textContent, KIT.pads[0].textContent].join()); check(r === 'SNARE,▶ SNARE', 'CELL: that pad named SNARE everywhere, as on the FM-1 (' + r + ')');
    await pg.evaluate(() => KIT.cellBtns[3].click()); await pg.waitForTimeout(800);
    r = await pg.evaluate(() => ({ sel: KIT.sel, m: KIT.model.value, lab: [...document.querySelectorAll('#tab_kits .cellpages .knob .l')].map(l => l.textContent).join(), pages: [...document.querySelectorAll('#tab_kits .cellpages h4')].map(h => h.textContent).join() }));
    check(r.sel === 3 && r.m === '2' && r.lab.includes('CLAPS') && r.lab.includes('SPREAD') && !r.lab.includes('PITCH') && r.pages === 'SOUND,FILTER,HIT,AMP,MIX', 'CELL: CLAP chosen, its knobs only (no SOURCE) (' + JSON.stringify(r) + ')');
    await shot('kits-cell');
    r = await pg.evaluate(async () => { SCN.length = 0; await scnRead(); return SCN[0].name + ' ' + SCN[0].col + ' ' + SCN[1].name; });
    check(r === 'INTRO 2 DROP!X', 'CELL: the scenes keep their names and colours (' + r + ')');
    await pg.evaluate(() => live(20, 1, 1).then(() => live(20, 0, 0)).then(drawKits)); await pg.waitForTimeout(500); }
  /* THE KIT AS A WHOLE (Samples, KIT): the cells' menu and keys, undone; SORT BY NAMES, MATCH LEVELS, SHORTEN TO FIT, a ZIP out and back; the 24 slots' menu */
  await tab('samples'); await pg.waitForTimeout(600);
  await pg.evaluate(async () => {
    window.confirm = () => true; const R = 22050, snd = (sec, f, amp, noise) => { let sd = 3; return Float32Array.from({ length: Math.round(sec * R) }, (_, i) => amp * Math.exp(-i / (R * Math.min(sec, 0.3) / 3)) * (noise ? ((sd = (sd * 16807) % 2147483647) / 2147483647 - 0.5) * 2 : Math.sin(2 * Math.PI * f * i / R))); };
    window.kf = [['BD 808.wav', 0.6, 55, 1, 0], ['Snare_01.wav', 0.3, 200, 0.5, 1], ['hh closed.wav', 0.1, 0, 0.3, 1], ['OH open.wav', 0.5, 0, 0.3, 1], ['clap.wav', 0.3, 0, 0.8, 1], ['pad one.wav', 5, 220, 0.6, 0], ['pad two.wav', 5, 330, 0.6, 0]].map(([n, s, f, a, z]) => new File([kWav(snd(s, f, a, z))], n));
    SM.follow = false; SM.norm = false; if (SM.mode !== 1) SM.mode = 1; smNew(); drawSamples(); await kitFiles(kf, 0); });
  /* a setting turned makes the sound again in its place, silently; HEAR AS I TURN on: heard */
  { const r = await pg.evaluate(async () => { const o = {}, turn = (id, v) => { const f = $(id); f.value = v; f.onchange(); }, k0 = SM.kit, full = () => SM.kit.filter(Boolean).length, until = async f => { for (let i = 0; i < 60 && !f(); i++) await sleep(100); return f(); }; SM.live = false; VO.tab = 0; VO.from = 0; VO.each = false; VO.text = 'love'; SM.kit = Array(16).fill(null); wsCell(0);
    await voGo(); const x = SM.x; stopSample(); turn('vograin', 40); turn('vopace', 60); document.querySelector('.cellk input').onchange(); o.made = await until(() => SM.x !== x) && full() === 1; await sleep(100); o.still = !SM.src;
    await wsFx(17); const w = SM.x; stopSample(); turn('vograin', 60); o.under = await until(() => SM.x !== w) && SM.last.i === 17 && !wsStale() && !SM.src; await voGo(); o.sing = full() === 1 && !!SM.src; wsBack(SM.hist, SM.redo); wsBack(SM.hist, SM.redo); wsBack(SM.hist, SM.redo); o.undo = SM.x === x;
    stopSample(); $('wslive').click(); turn('vograin', 0); o.live = await until(() => SM.x !== x && !!SM.src); $('wslive').click(); o.off = !SM.live; VO.pace = 50; stopSample(); SM.kit = k0; wsFresh(); wsCell(0); return o; });
    check(Object.values(r).every(Boolean) && Object.keys(r).length === 7, 'SETTINGS: made again silently, under the effect tried too; HEAR AS I TURN as an option (' + JSON.stringify(r) + ')'); }
  /* an effect is tried: another starts from the sound itself, the same one takes it off, EQ and DOSE with it; left and come back to; BOUNCE keeps it */
  { const r = await pg.evaluate(async () => { const o = {}, eq = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]), x = SM.kit[0].x; wsCell(0); await wsFx(17); await wsFx(3); const only = fxOn(x, 0, x.length, FXS[3], FXS[3].d, TB.bpm).x; o.instead = eq(SM.x, only) && central() === x; await wsFx(3, 0.9); await wsEq([[90, 6], [350, 0], [1800, 0], [6000, 0]]); await wsFx(5); o.eqStays = SM.last.eq[0][1] === 6 && SM.last.i === 5 && central() === x;
      const y = SM.x; wsCell(1); wsCell(0); o.back = SM.x === y && SM.last.i === 5; await wsEq(EQ0.map(b => b.slice())); await wsFx(5); o.off = SM.x === x && !SM.last; await wsFx(8); wsBack(SM.hist, SM.redo); o.undo = SM.x === x && !SM.last; await wsFx(8); await wsBounce(); const k = SM.x; o.kept = !SM.last && !!SM.kit[0].enc; await wsFx(2); o.over = central() === k && SM.x !== k; await wsFx(2); o.again = SM.x === k && !!wsReady();
      wsBack(SM.hist, SM.redo); while (SM.hist.length) wsBack(SM.hist, SM.redo); o.first = SM.x === y && central() === x; stopSample(); SM.kit[0].x = x; SM.kit[0].lay = null; wsCell(0); return o; });
    check(Object.values(r).every(Boolean) && Object.keys(r).length === 9, 'EFFECTS: tried on the sound, one in the place of the other, kept by BOUNCE alone (' + JSON.stringify(r) + ')'); }
  /* a cell's VOLUME: heard while it plays, seen on its wave, fixed by BOUNCE (back to 100), undone; BOUNCE ALL too */
  { const r = await pg.evaluate(async () => { const o = {}, x = SM.kit[0].x, k0 = SM.kit.map(c => c && { ...c }), pk = () => { const g = SM.cv.getContext('2d'), w = SM.cv.width, h = SM.cv.height, d = g.getImageData(0, 0, Math.floor(w * 0.9), h).data, c = document.createElement('canvas').getContext('2d'); c.fillStyle = tints(THEX[0]).acc; c.fillRect(0, 0, 1, 1); const q = c.getImageData(0, 0, 1, 1).data; let n = 0; for (let i = 0; i < d.length; i += 4) if (Math.abs(d[i] - q[0]) + Math.abs(d[i + 1] - q[1]) + Math.abs(d[i + 2] - q[2]) < 12) n++; return n; }, turn = v => { const f = document.querySelector('.cellk input'); f.value = v; f.oninput(); };
      SM.kit[0].vol = 100; wsCell(0); hearPart(); const full = pk(); turn(25); o.heard = Math.abs(SM.vg.gain.value - 0.25) < 1e-3; o.seen = pk() < full * 0.5; o.offered = !wsReady(); await wsBounce(); o.fixed = SM.kit[0].vol === 100 && Math.abs(peakOf(SM.x) / peakOf(x) - 0.25) < 0.03 && !!wsReady(); wsBack(SM.hist, SM.redo); o.undo = SM.kit[0].vol === 25 && SM.x === x; wsBack(SM.redo, SM.hist); o.redo = SM.kit[0].vol === 100 && SM.x !== x;
      SM.kit[1].vol = 50; const p1 = peakOf(SM.kit[1].x); await wsBounceAll(); o.all = SM.kit[1].vol === 100 && Math.abs(peakOf(SM.kit[1].x) / p1 - 0.5) < 0.05; kBack(SM.kHist, SM.kRedo); o.allBack = SM.kit[1].vol === 50; stopSample(); SM.kit = k0; kFresh(); wsCell(0); return o; });
    check(Object.values(r).every(Boolean) && Object.keys(r).length === 8, 'VOLUME: heard, seen, fixed by BOUNCE (' + JSON.stringify(r) + ')'); }
  /* the EQ by the mouse: a point dragged, then another: one step of UNDO; a double click back to 0; BOUNCE fixes it */
  { await pg.evaluate(() => { wsCell(0); window.x0 = SM.x; $('wseq').scrollIntoView({ block: 'center' }); }); await pg.waitForTimeout(100); const bx = await pg.locator('#wseq').boundingBox(), px = f => bx.x + Math.log(f / 30) / Math.log(10000 / 30) * bx.width, mid = bx.y + 60;
    const drag = async (f, dy) => { await pg.mouse.move(px(f), mid); await pg.mouse.down(); await pg.mouse.move(px(f), mid + dy, { steps: 3 }); await pg.mouse.up(); await pg.waitForTimeout(150); };
    await drag(90, -32); await drag(6000, 24); const o = await pg.evaluate(() => ({ eq: SM.last.eq.map(b => b[1]).join(), hist: SM.hist.length, ch: SM.x !== x0 && SM.kit[0].x === SM.x })); await shot('eq'); await pg.mouse.dblclick(px(6000), mid); await pg.waitForTimeout(200);
    Object.assign(o, await pg.evaluate(async () => { const o = { back: SM.last.eq.map(b => b[1]).join() }; await wsBounce(); o.fixed = !!SM.kit[0].enc && !SM.last; stopSample(); while (SM.hist.length) wsBack(SM.hist, SM.redo); SM.kit[0].x = x0; wsCell(0); return o; }));
    check(o.eq === '12,0,0,-9' && o.hist === 1 && o.ch && o.back === '12,0,0,0' && o.fixed, 'EQ: two points dragged, one back to 0, fixed by BOUNCE (' + JSON.stringify(o) + ')'); }
  const cells = () => pg.evaluate(() => SM.kit.map(c => c ? c.name : '').join('|').replace(/\|+$/, '')), cellAt = k => pg.locator('.kcell').nth(k), menu = w => pg.locator('#clipmenu .mi', { hasText: new RegExp('^' + w) }).first().click();
  const kc = { start: await cells() };
  await cellAt(0).click({ button: 'right' }); kc.menu = await pg.evaluate(() => [...document.querySelectorAll('#clipmenu .mi span:first-child')].map(x => x.textContent).join()); await shot('cell-menu'); await menu('COPY');
  await cellAt(9).click({ button: 'right' }); kc.menuE = await pg.evaluate(() => [...document.querySelectorAll('#clipmenu .mi span:first-child')].map(x => x.textContent).join()); await menu('PASTE'); kc.pasted = await cells();
  await pg.keyboard.press('Delete'); kc.del = await cells(); await pg.keyboard.press('Control+z'); kc.undo = await cells(); await pg.keyboard.press('Control+y'); kc.redo = await cells();
  await cellAt(4).click(); await pg.keyboard.press('Control+x'); kc.cut = await cells(); await cellAt(11).click(); await pg.keyboard.press('Control+v'); kc.keyV = await cells(); await pg.keyboard.press('Control+z'); await pg.keyboard.press('Control+z'); kc.back = await cells();
  await cellAt(2).click({ button: 'right' }); await menu('REVERSE'); kc.rev = await pg.evaluate(() => SM.hist.length === 1 && SM.kit[2].x[SM.kit[2].x.length - 1] === SM.hist[0].x[0]);
  await cellAt(2).click({ button: 'right' }); await menu('RENAME'); await pg.keyboard.type('hat'); await pg.keyboard.press('Delete'); await pg.keyboard.press('Enter'); kc.named = await pg.evaluate(() => SM.kit[2] && SM.kit[2].name);
  const kp = await pg.evaluate(async () => { const o = {};
    SM.kit[2].name = 'HHCLOS'; SM.kit[2].src = 'hh closed'; kSort(); o.sorted = SM.kit.map(c => c ? c.src : '').join('|'); kMatch(); o.vol = SM.kit.filter(Boolean).map(c => c.vol); const q = SM.kit.filter(Boolean).map(c => kLoud(c.x.map(v => v * c.vol / 100))); o.even = Math.max(...q) - Math.min(...q);
    SM.name = 'E2E KIT'; SM.kit[0].pit = -3; SM.kit[0].dec = 90; SM.kit[0].ply = 2; let z; const keep = save; save = d => { z = d; }; kZip(); save = keep; const a = SM.kit; SM.clean = smSig(); await kOpenZip(z, 'e2e-kit-kit.zip'); const b = SM.kit;
    o.zip = SM.name + ' ' + (a !== b) + ' ' + a.every((c, i) => !c === !b[i] && (!c || (c.name === b[i].name && c.vol === b[i].vol && c.pit === b[i].pit && c.dec === b[i].dec && c.ply === b[i].ply && c.x.length === b[i].x.length && c.x.every((v, j) => Math.abs(v - b[i].x[j]) < 1e-3))));
    await kOpenZip(zipOut([{ name: 'x/snare.wav', data: kWav(a[2].x) }, { name: 'x/kick.wav', data: kWav(a[0].x) }, { name: '__MACOSX/x/._kick.wav', data: new Uint8Array(9) }]), 'my pack.zip'); o.other = SM.kit.map(c => c ? c.name : '').join('|').replace(/\|+$/, '') + ' ' + SM.name;
    /* too long for the slot: shortened, some of it already made ready; then sent, and on DUST */
    SM.kit = b; SM.name = 'E2E KIT'; SM.slot = 3; SM.open = -1; wsCell(0); const s3 = POOL.slots[3], m3 = s3.most; s3.most = 60; const long = b.findIndex(c => c && c.x.length > 90000); { const r = await bounceOf(b[long].x); b[long].x = r.x; b[long].enc = r.enc; } o.over = smpNeed(22050) > smpRoom(); const short = b[0].x.length;
    await kFit(); o.fits = smpNeed(22050) <= smpRoom() && smpNeed(22050) > smpRoom() * 0.9; o.short = b[0].x.length === short; o.cut = Math.max(...b.filter(Boolean).map(c => c.x.length)) / 22050; await uploadSamples(); s3.most = m3; await sleep(800); await readSlots(); await live(0); const s = await getSound(0); o.sent = [SM.slots[3].name, SM.slots[3].nz, b.reduce((m, c, i) => c ? i + 1 : m, 0), ENGINES[s.e], s.v[0]].join();
    SM.map = true; drawSamples(); return o; });
  await pg.locator('.slots .slot').nth(3).click({ button: 'right' }); await menu('DUPLICATE'); await pg.waitForFunction(() => !liveBusy && POOL.slots.some(s => s.name === 'E2E KIT2' || s.name === 'E2E KI2'), null, { timeout: 20000 });
  const sl = await pg.evaluate(async () => { const k = POOL.slots.findIndex(s => /^E2E KI.?2$/.test(s.name)), a = await smpRead(3), b = await smpRead(k); return { k, same: a.length === b.length && a.slice(512).every((v, i) => v === b[512 + i]) }; });
  await pg.locator('.slots .slot').nth(sl.k).click({ button: 'right' }); await shot('slot-menu'); await menu('DELETE'); await pg.waitForFunction(k => !POOL.slots[k].nz, sl.k, { timeout: 10000 });
  await pg.evaluate(() => { SM.map = false; SM.norm = true; SM.follow = true; SM.clean = smSig(); drawSamples(); });
  console.log('  kit:', JSON.stringify(kc), JSON.stringify(kp), JSON.stringify(sl));
  check(kc.menu.startsWith('COPY,CUT,DUPLICATE,RENAME') && kc.menuE === 'PASTE,CHOOSE FILES…', 'CELLS: a right click, what a full cell and an empty one offer (' + kc.menu + ')');
  check(kc.pasted === kc.start + '|||' + kc.pasted.split('|').pop() && kc.del === kc.start && kc.undo === kc.pasted && kc.redo === kc.start, 'CELLS: copied, pasted, deleted by the key, undone, done again (' + kc.pasted + ')');
  check(kc.cut.split('|')[4] === '' && kc.keyV.split('|')[11] === kc.start.split('|')[4] && kc.back === kc.start, 'CELLS: Ctrl+X, Ctrl+V, Ctrl+Z twice (' + kc.keyV + ')');
  check(kc.rev && kc.named === 'HAT', 'CELLS: REVERSE, undone in the box; RENAME, Del in the name leaves the sound');
  check(kp.sorted === 'BD 808|pad one|Snare_01|clap|hh closed|OH open|pad two|||||||||', 'KIT: SORT BY NAMES (' + kp.sorted + ')');
  check(kp.vol.some(v => v === 100) && kp.vol.some(v => v < 100) && kp.even < 0.5, 'KIT: MATCH LEVELS, as loud to the ear (' + kp.vol + ', ' + kp.even.toFixed(2) + ' dB apart)');
  check(kp.zip === 'E2E KIT true true' && kp.other === 'KICK||SNARE MY PACK', 'KIT: a ZIP out and back with its settings; any other ZIP by its names (' + kp.zip + ', ' + kp.other + ')');
  check(kp.over && kp.fits && kp.short && kp.cut < 5, 'KIT: SHORTEN TO FIT, the long ones only (' + kp.cut.toFixed(2) + ' s)');
  check(kp.sent === 'E2E KIT,7,7,SLICE,4', 'KIT: sent to U4, DUST plays it as its KIT (' + kp.sent + ')');
  check(sl.k >= 0 && sl.same, 'SLOTS: a right click, doubled byte for byte, deleted (U' + (sl.k + 1) + ')');
  await shot('kit');
  /* PROJECTS: the library in the browser: the FM-1's project kept twice (two tempos), the first sent back (its
   * tempo on the FM-1 again), what each holds read from its bytes; a backup holds the samples, a sample erased comes back */
  await tab('projects'); await pg.waitForTimeout(1500);
  const lib = await pg.evaluate(async () => {
    window.confirm = () => true;
    for (const p of await pjAll()) await pjDelete(p.id);
    await live(13, 1200 & 255, 1200 >> 8, 255); await sleep(300); await pjKeep('E2E ONE');
    await live(13, 1400 & 255, 1400 >> 8, 255); await sleep(300); await pjKeep('E2E TWO');
    const l = await pjAll(), one = l.find(p => p.name === 'E2E ONE'), two = l.find(p => p.name === 'E2E TWO');
    await pjSend(one); await sleep(500); await live(0);
    const rows = document.querySelectorAll('#tab_projects .pgroup').length;
    let got = null; const keep = window.save; window.save = x => { got = x; }; await backupAll(); window.save = keep;
    const kinds = []; let o = 8; for (let i = 0; got && i < got[5]; i++) { kinds.push(got[o] + ':' + got[o + 1]); o += 6 + u32(got, o + 2); }
    await ask(ED.SAMPLE, [4, 3]); await readPool(); const gone = !POOL.slots[3].nz;
    await restoreAll(got); await readPool(); const back = POOL.slots[3].nz, name = POOL.slots[3].name;
    /* the same backup, its sample in U4 as a version before 6.0 kept it: not sent, said; the others are */
    await ask(ED.SAMPLE, [4, 3]); o = 8; for (let i = 0; i < got[5]; i++) { if (got[o] === 2 && got[o + 1] === 3) got[o + 6 + 4] = 1; o += 6 + u32(got, o + 2); }
    await restoreAll(got); await readPool();
    const old = { nz: POOL.slots[3].nz, u2: POOL.slots[1].nz, said: [...$('log').children].map(e => e.textContent).filter(t => t.includes('E2E KIT') && /6\.0/.test(t)).length };
    return { old, n: l.length, b1: one && one.info.bpm, b2: two && two.info.bpm, trk: one && one.info.trk.length, held: one && one.info.trk.map(t => t.eng + ':' + t.pats).join(' '), plays: LV && LV.t.map(t => t.eng + ':' + [...Array(16).keys()].filter(i => t.used >> i & 1).length).join(' '), notes: one && one.info.notes, bpm: LV && LV.bpm, rows, kinds, gone, back, name, after: (await pjAll()).length };
  });
  console.log('  projects:', JSON.stringify(lib));
  check(lib.n === 2 && lib.b1 === 120 && lib.b2 === 140 && lib.trk === 4, 'PROJECTS: two kept in the library, their tempo read from their bytes (' + lib.b1 + ', ' + lib.b2 + ')');
  check(lib.held === lib.plays && lib.notes > 0, 'PROJECTS: each track\'s engine and patterns read from the bytes as the FM-1 has them (' + lib.held + ', ' + lib.plays + ', ' + lib.notes + ' notes)');
  check(Math.abs(lib.bpm - 120) < 0.2, 'PROJECTS: → FM-1 puts the first back (' + lib.bpm + ' BPM)');
  check(lib.rows >= 3, 'PROJECTS: the FM-1 and the library drawn (' + lib.rows + ' rows)');
  check(lib.kinds.filter(k => k[0] === '0').join() === '0:0' && lib.kinds.includes('1:0') && lib.kinds.filter(k => k[0] === '2').length >= 3 && lib.kinds.includes('2:3'), 'PROJECTS: the backup holds the one project, your sounds, the samples (' + lib.kinds.join(' ') + ')');
  check(lib.gone && lib.back === 7 && lib.name === 'E2E KIT', 'PROJECTS: a sample erased, back from the backup (' + lib.back + ', ' + lib.name + ')');
  check(lib.old.nz === 0 && lib.old.u2 === 16 && lib.old.said === 1, 'PROJECTS: a sample of before 6.0 in a backup: said, the others put back (' + JSON.stringify(lib.old) + ')');
  await shot('projects-lib');
  /* GENERATORS: NEON by hand (its card, SEND): the 4 patterns on the
   * FM-1 are the ones the genre writes for that take, its tempo set; ↶ puts the patterns back; VELVET on the drums
   * alone: the 2-step kick (the 1, then the 3 skipped), the other tracks kept; the 8 genres drawn */
  await tab('gen'); await pg.waitForTimeout(500);
  const gnBefore = await pg.evaluate(async () => { const o = {}; for (const t of SHOWN) o[t] = (await patRead(t, 255)).notes.length; return o; });
  await pg.evaluate(() => { GEN.which = [0, 1, 2, 3]; GEN.seed = 4242; GEN.tseed = [0, 0, 0, 0]; GEN.dens = 50; GEN.pt = 255; GEN.tempo = true; drawGen(); });
  await pg.evaluate(async () => { const P = await patRead(1, 255); await locksWrite(1, P.pt, [{ step: 1, param: 48, value: 99 }]); });   /* (an automation in HALO's clip: gone with it, ↶ gives it back) */
  const gLk = () => pg.evaluate(async () => (await patRead(1, 255)).locks.length);
  await pg.click('#tab_gen .genre[data-g="neon"]'); await pg.click('#b_gen'); await pg.waitForTimeout(2500);
  check(await gLk() === 0, 'GENERATORS: SEND: the old clip\'s automation is gone');
  const gn = await pg.evaluate(async () => {
    const want = genRender(GENRES[3], { steps: GEN.steps, dens: 50, root: GEN.root, scale: GEN.scale, seed: 4242, tseed: [0, 0, 0, 0], which: [0, 1, 2, 3] });
    const same = []; for (const t of SHOWN) { const P = await patRead(t, 255); same.push(P.steps === GEN.steps && JSON.stringify(P.notes.map(n => [n.at, n.note, n.vel, n.cond, n.rat])) === JSON.stringify(want[t].map(n => [n.at, n.note, n.vel, n.cond, n.rat]))); }
    await live(0); const bpm = LV && LV.bpm;
    const cards = document.querySelectorAll('#tab_gen .genre').length, names = [...document.querySelectorAll('#tab_gen .genre > div:first-child')].map(e => e.textContent);
    return { same, bpm, want: genBpm(GENRES[3], 4242), cards, names, g: GEN.g };
  });
  console.log('  generators:', JSON.stringify(gn));
  check(gn.g === 3 && gn.same.every(x => x) && Math.abs(gn.bpm - gn.want) < 0.2, 'GENERATORS: NEON on the 4 tracks as written, its tempo (' + gn.same + ', ' + gn.bpm + ')');
  check(gn.cards === 23 && gn.names.slice(0, 8).join() === 'SHARDS,VELVET,ABYSS,NEON,SQUELCH,JUNGLE,MIST,HAMMER', 'GENERATORS: the 23 genres (' + gn.names + ')');
  check(await pg.evaluate(() => { const o = genRender(GENRES[4], { steps: 32, dens: 50, root: 9, scale: 0, seed: 7, tseed: [0, 0, 0, 0], which: [0, 1, 2, 3], dmode: 1 }); return [0, 1, 2, 3].every(t => o[t].length > 0 && o[t].length <= 128) && o[2].some(n => n.rat & SEQ_SLIDE) && !!document.querySelector('#tab_gen canvas.genroll') && !!$('b_genplay'); }), 'GENERATORS: SQUELCH writes its 4 tracks (a 303 line with slides), the take drawn, ▶ there');
  check(await pg.evaluate(() => { let ok = true; for (let seed = 1; seed <= 20; seed++) {   /* (what makes the genre) */
    const ab = genRender(GENRES[2], { steps: 32, dens: 50, root: 7, scale: 2, seed, tseed: [0, 0, 0, 0], which: [2, 3] }), k = new Set(ab[3].filter(n => n.note === 0).map(n => n.at));
    const ve = genRender(GENRES[1], { steps: 32, dens: 50, root: 5, scale: 0, seed, tseed: [0, 0, 0, 0], which: [3] })[3];
    const ns = ab[2]; ok = ok && !ns.some(n => k.has(n.at)) && !ve.some(n => n.note === 0 && n.at === 16 * 96) && ns.every((n, i) => !ns[i + 1] || n.at + n.len <= ns[i + 1].at + 10); }
    return ok; }), 'GENERATORS: identity: ABYSS bass never on the kick and one voice, VELVET 2-step without the kick on the 1 of bar 2');
  const gh = await pg.evaluate(() => { const bad = []; for (const g of GENRES) for (const steps of [16, 32, 64, 128]) for (let seed = 1; seed <= 5; seed++) {   /* (hygiene on every genre) */
    const o = genRender(g, { steps, dens: 50, root: seed, scale: 0, seed, tseed: [0, 0, 0, 0], which: [0, 1, 2, 3], dmode: seed % 2 }), b = o[2];
    if ([0, 1, 2, 3].some(t => o[t].length > 128 || o[t].some(n => n.at >= steps * 96 || n.vel < 1 || n.vel > 127))) bad.push(g.name + ' notes');
    if ([0, 1, 2, 3].some(t => new Set(o[t].map(n => [n.at, n.note, n.cond].join())).size !== o[t].length)) bad.push(g.name + ' twice');
    if (b.some((n, i) => n.note < 28 || n.note > 62 || (b[i + 1] && n.at + n.len > b[i + 1].at + 10))) bad.push(g.name + ' bass');
    if (o[1].some(n => n.note < 48 || n.note > 84)) bad.push(g.name + ' pad'); } return [...new Set(bad)]; });
  const gk = await pg.evaluate(() => { const bad = [];   /* (what makes the genre stays from take to take: the kick on the beats, the backbeat) */
    for (const id of ['neon', 'aurora', 'silk', 'hammer']) for (let seed = 1; seed <= 10; seed++) { const g = GENRES.find(x => x.id === id), d = genRender(g, { steps: 64, dens: 50, root: 0, scale: 0, seed, tseed: [0, 0, 0, 0], which: [3] })[3];
      for (let b = 0; b < 4; b++) for (const q of [0, 4, 8, 12]) if (!d.some(n => n.note === 0 && n.at === (b * 16 + q) * 96)) bad.push(id + ' kick ' + (b * 16 + q));
      for (let b = 0; b < 3; b++) for (const q of [4, 12]) if (!d.some(n => (n.note === 2 || n.note === 3) && Math.abs(n.at - (b * 16 + q) * 96) <= 8)) bad.push(id + ' backbeat ' + (b * 16 + q)); }
    return [...new Set(bad)]; });
  check(!gk.length, 'GENERATORS: 10 takes of NEON, AURORA, SILK, HAMMER keep the four on the floor and the backbeat (' + gk + ')');
  check(!gh.length, 'GENERATORS: every genre, 16/32/64/128 steps: at most 128 notes, the bass in 28..62 and one voice, the chords in 48..84 (' + gh + ')');
  check(await pg.evaluate(() => {   /* : the same take shaped as a part */
    const o = sec => genRender(GENRES[3], { steps: 64, dens: 50, root: 9, scale: 0, sec, seed: 42, tseed: [0, 0, 0, 0], which: [0, 1, 2, 3] }), T = 64 * 96;
    const M = o('main'), I = o('intro'), U = o('build'), B = o('break'), Dr = o('drop'), O = o('outro');
    return JSON.stringify(M) === JSON.stringify(genRender(GENRES[3], { steps: 64, dens: 50, root: 9, scale: 0, seed: 42, tseed: [0, 0, 0, 0], which: [0, 1, 2, 3] }))
      && I[2].every(n => n.at >= T / 2) && !I[3].some(n => n.note === 2 && n.at < T * 0.75)
      && !U[3].some(n => n.note <= 1 && n.at >= T - 1536) && U[3].filter(n => n.note === 2 || n.note === 3 || n.note === 8).length > 30
      && !B[3].some(n => n.note <= 1) && JSON.stringify(B[1]) !== '[]' && B[1].map(n => n.note).join() === M[1].map(n => n.note).join()
      && Dr[3].some(n => n.note === 11 && n.at === 0 && !n.cond) && O[2].every(n => n.at < T / 2)
      && document.querySelectorAll('#tab_gen [data-sec]').length === 6;
  }), 'GENERATORS: sections: MAIN = the take, INTRO bass from halfway, BUILD roll and no kick at the end, BREAK no kick and the same chords, DROP crash on the 1, OUTRO bass leaves halfway');
  check(await pg.evaluate(() => {   /* ABYSS's bass over 4 bars, the drums kept and 1 bar long: off that kick in every bar */
    const have = { 3: { steps: 16, notes: [0, 4, 8, 12].map(s => ({ at: s * 96, len: 72, note: 0, vel: 110, cond: 0, rat: 1 })) } };
    return [1, 2, 3, 4, 5].every(seed => { const b = genRender(GENRES[2], { steps: 64, dens: 50, root: 7, scale: 2, seed, tseed: [0, 0, 0, 0], which: [2], have })[2]; return b.length > 4 && !b.some(n => n.at % 384 === 0); }); }), 'GENERATORS: a bass written over drums that are kept follows their kick to the end');
  await shot('generators');
  await pg.click('#tab_gen .tools .btn >> text=↶'); await pg.waitForTimeout(1500);
  const gu = await pg.evaluate(async () => { const o = {}; for (const t of SHOWN) o[t] = (await patRead(t, 255)).notes.length; return o; });
  check(await gLk() === 1, 'GENERATORS: ↶ gives the automation back');
  check(JSON.stringify(gu) === JSON.stringify(gnBefore), 'GENERATORS: ↶ puts the 4 patterns back (' + JSON.stringify(gu) + ')');
  const gv = await pg.evaluate(async () => {
    const keep = (await patRead(2, 255)).notes.length;
    GEN.g = 1; GEN.root = 5; GEN.scale = 0; GEN.steps = 32; GEN.which = [3]; GEN.tempo = false; drawGen(); await genGo();
    const d = await patRead(3, 255), k = d.notes.filter(n => n.note === 0).map(n => n.at / 96 % 16);
    const r = { kick: [...new Set(k)].sort((a, b) => a - b), bass: (await patRead(2, 255)).notes.length === keep, claps: d.notes.filter(n => n.note === 3).length };
    await genUndo(); GEN.which = [0, 1, 2, 3]; GEN.tempo = true; return r;
  });
  /* each button named after what it does: ⚂ GENERATE draws, the
   * FM-1 untouched; SEND writes what is drawn, the drums not ticked kept and leading the bass */
  await pg.evaluate(async () => { await patWrite(3, 255, 16, [0, 4, 8, 12].map(s => ({ at: s * 96, len: 72, note: 0, vel: 110, cond: 0, rat: 1 }))); GEN.g = 2; GEN.steps = 64; GEN.which = [0, 1, 2]; GEN.tempo = false; GEN.have = null; drawGen(); }); await pg.waitForTimeout(900);
  const gs = () => pg.evaluate(async () => { const f = {}, d = genTake(); for (const t of SHOWN) f[t] = (await patRead(t, 255)).notes; const k = a => JSON.stringify(a.map(n => [n.at, n.note, n.vel, n.cond, n.rat])); return { there: k(f[0]) + k(f[1]) + k(f[2]), drawn: k(d[0]) + k(d[1]) + k(d[2]), kick: k(f[3]), have: !!GEN.have, seed: GEN.seed }; });
  const s0 = await gs(); await pg.click('#b_gennew'); await pg.waitForTimeout(600); const s1 = await gs(); await pg.click('#b_gen'); await pg.waitForTimeout(2500); const s2 = await gs();
  check(s0.have && s1.seed !== s0.seed && s1.drawn !== s0.drawn && s1.there === s0.there, 'GENERATORS: ⚂ GENERATE draws a new take, nothing written on the FM-1');
  check(s2.there === s1.drawn && s2.drawn === s1.drawn && s2.kick === s0.kick, 'GENERATORS: SEND writes the take as drawn, the track not ticked kept');
  await pg.evaluate(async () => { await genUndo(); GEN.which = []; drawGen(); }); check(await pg.evaluate(() => $('b_gen').disabled), 'GENERATORS: no track ticked, nothing to send');
  await pg.evaluate(() => { GEN.which = [0, 1, 2, 3]; GEN.steps = 32; GEN.tempo = true; drawGen(); });
  console.log('  velvet:', JSON.stringify(gv));
  check(gv.kick.includes(0) && !gv.kick.includes(8) && (gv.kick.includes(10) || gv.kick.includes(11)) && gv.bass && gv.claps === 4, 'GENERATORS: VELVET on the drums alone: 2-step, the bass kept (' + JSON.stringify(gv) + ')');
  await tab('fm6'); await pg.click('#tab_fm6 .tools .btn >> nth=0'); await pg.waitForTimeout(1500); check(await pg.evaluate(() => !!F.img), 'FM6: the bank read'); await shot('fm6');
  /* a .syx loaded with the bank not read yet: read first, the file's voices put in B1.. at once; saved; then on
   * the FM-1 a voice is a sound (2000 + k) that a track takes, and the editor names it */
  {
    const syx = Buffer.alloc(4104); syx.set([0xF0, 0x43, 0, 9, 0x20, 0]);
    for (let k = 0; k < 32; k++) { const b = 6 + 128 * k;
      for (let o = 0; o < 6; o++) syx.set([99, 60, 40, 60, 99, 90, 80, 0, 0, 0, 0, 0, 56, 0, o < 2 ? 99 : 70, (1 + o) << 1, 0], b + 17 * o);
      syx.set([99, 99, 99, 99, 50, 50, 50, 50, 31, 8, 0, 0, 0, 0, 0, 24], b + 102); syx.write(('E2E VC ' + (k + 1)).padEnd(10), b + 118, 'latin1'); }
    let cs = 0; for (let i = 6; i < 4102; i++) cs += syx[i]; syx[4102] = (128 - (cs & 127)) & 127; syx[4103] = 0xF7;
    require('fs').writeFileSync(OUT + '/e2e.syx', syx);
    await pg.evaluate(() => { F.img = null; F.used = 0; F.file = []; drawFm6(); });
    await pg.click('#tab_fm6 .tools .btn >> nth=1'); await pg.setInputFiles('#file', OUT + '/e2e.syx'); await pg.waitForTimeout(2500);
    check(await pg.evaluate(() => !!F.img && F.used === 0xFFFFFFFF && F.dirty && fName(4) === 'E2E VC 5'), 'FM6: a .syx placed in the empty bank at once'); await shot('fm6-syx');
    await pg.click('#tab_fm6 .tools .btn >> nth=2'); await pg.waitForTimeout(3000);
    check(await pg.evaluate(() => !F.dirty && fBank().on === 1), 'FM6: the bank saved');
    /* the backup holds your DX7 banks: that part alone given back after the bank was changed */
    const bb = await pg.evaluate(async () => { let got = null; const keep = window.save; window.save = x => { got = x; }; await backupAll(); window.save = keep; window.confirm = () => true;
      let o = 8, part = null; for (let i = 0; got && i < got[5]; i++) { const n = 6 + u32(got, o + 2); if (got[o] === 3 && got[o + 1] === 0) part = got.slice(o, o + n); o += n; } if (!part) return 'no bank in it';
      const was = await retryBusy(() => bankRead(0), 80), other = was.slice(); other.set([88, 88, 88], 16 + 128 * 4 + 118); await retryBusy(() => bankWrite(0, other), 80); const changed = (await retryBusy(() => bankRead(0), 80))[16 + 128 * 4 + 118] === 88;
      await restoreAll(Uint8Array.from([0x53, 0x33, 0x42, 0x4B, 1, 1, 0, 0, ...part])); const now = await retryBusy(() => bankRead(0), 80); return JSON.stringify([part.length - 6, was.length, changed && now.every((x, i) => x === was[i])]); });
    check(/^\[(\d+),\1,true\]$/.test(bb), 'PROJECTS: the backup holds the DX7 bank, given back the same (' + bb + ')');
    await tab('live'); await pg.evaluate(() => sndLoad(1, 2004)); await pg.waitForTimeout(1500);
    { const r = await pg.evaluate(() => [LV.t[1].preset & 0x7FFF, soundName(1, LV.t[1]), document.querySelectorAll('#tab_live .strip .nm')[1].textContent, sndCats(1).join()]);
      check(r[0] === 2004 && r[1] === 'E2E VC 5' && r[2].endsWith('E2E VC 5'), 'FM6: voice 5 on HALO, named on its strip (' + r + ')'); }
    await tab('fm6');
    pg.once('dialog', d => d.accept()); await pg.click('#tab_fm6 .tools .btn >> nth=4'); await pg.waitForTimeout(500);   /* HALO's factory bank, 32 voices */
    check(await pg.evaluate(() => F.used === 0xFFFFFFFF && F.dirty && fBankName() === 'HALO' && fName(0) === 'BASS    1'.trimEnd() && fName(31) === 'ACCORDEON'), 'FM6: HALO\'s factory bank in the bank (' + await pg.evaluate(() => fName(0) + '/' + fName(31)) + ')');
  }
  /* a controller's knob learnt moves one control: no name given to two of them on a tab (three of a sound's values are called RATE) */
  { const r = await pg.evaluate(async () => {
      const was = learnReg, twice = []; let reg = []; learnReg = (id, e, f) => { reg.push([id, e]); was(id, e, f); };
      const look = (t, what) => { const n = {}; for (const [id, e] of reg) if ($('tab_' + t).contains(e)) n[id] = (n[id] || 0) + 1; for (const id in n) if (n[id] > 1) twice.push(what + ' ' + id); };
      for (const [t] of TABS) { reg = []; showTab(t); draw(t); await sleep(300); look(t, t); }
      showTab('sound'); for (let t = 0; t < 4; t++) { reg = []; SND.t = t; drawSound(); await soundLoad(); look('sound', 'sound of track ' + (t + 1)); }
      learnReg = was; SND.t = 0; return [Object.keys(learnable).length, twice.join()]; });
    check(r[0] > 200 && !r[1], 'MIDI LEARN: ' + r[0] + ' controls, each with a name of its own (' + r[1] + ')'); }
  /* the views */
  check(await pg.$eval('#b_lang', e => e.hidden), 'one language: no button for it');
  await pg.click('#b_view'); await tab('live'); await shot('live-simple');
  await pg.evaluate(() => act(5, 0));
  check(!errors.length, 'no error in the page' + (errors.length ? ': ' + errors.slice(0, 5).join(' | ') : ''));
  tw.stdin.write('S lcd-end\nQ\n'); await new Promise(r => setTimeout(r, 500));
  await br.close(); tw.kill();
  console.log('editor e2e: ' + fails + ' failed'); process.exit(fails ? 1 : 0);
})().catch(e => { console.error(e); process.exit(2); });
