/* Mixer: the four strips in full, each with its track's DIST, the effects the tracks share (chorus, delay, reverb), the master.
 * Settings: the FM-1's MENU. All of it ED_HOME's: a value has an id there, (id, value) sets one, the answer has each at its id. */
words({
  fxShared: 'Shared effects', fxHelp: 'The chorus, the delay and the reverb the tracks send to: the same names as on the FM-1 (FX, then CHORUS, DELAY, REVERB). The delay\'s TIME follows the tempo; PING: its echoes left, then right.',
  setTitle: 'Settings of the FM-1', setHelp: 'The FM-1\'s menu (HOME held, then SELECT and PRESETS), its sections and its names. Each change is made at once and kept with the FM-1\'s settings.', reread: '↻',
  calOk: 'calibration: ', learnt: 'MIDI LEARN: ', ccs: ' CC(s) learnt',
  setHelps: { LIGHTS: 'How strong the backlight is.', KEYS: 'Which keys are lit.', NOTES: 'The keys light up when the sequencer plays them.', 'KNOB ACCEL': 'A knob turned fast goes further.',
    'SPEAKER LOWCUT': 'The lows under 55 Hz cut, for the FM-1\'s own speaker. Never on USB.', 'USB AUDIO': 'MASTER: as heard. FULL: at full level, whatever the MASTER knob.', 'USB RATE': 'AUTO: the computer\'s.', 'FILTER RESO': 'The resonance of the tracks\' filters (LO CUT, HI CUT, FILTER).',
    TRACK: 'Another track chosen while recording: STOP ends the take, KEEP goes on there.', WRITE: 'What a take writes. NOTES: no knobs. CHORDS: of OMNI, the black keys\' chords alone, without the HARP. MOTION: the knobs alone.', PASS: 'OVER: a take adds to the clip. REPLACE: it takes the place of what was there (on PULSE, sound by sound). ONCE: it ends by itself after one loop.', START: 'NOTE: your first note starts the take. COUNT: a bar of clicks first.', 'DRUM PREVIEW': 'A PULSE sound is heard when it is chosen or turned.', MODE: 'On the REC screen, while the project is empty. FREE: your first take gives the tempo. TEMPO: at the tempo set.',
    IN: 'TRACKS: a channel per track. SEL: all to the track chosen.', OUT: 'KEYS: the FM-1\'s keys. SEQ: the sequencer too.', BEND: 'The pitch bend\'s range, in semitones.',
    'FX CH': 'The channel of the punch-ins.', 'DR MAP': 'The drums\' notes: GM, or PADS (in order from 36).', REMOTE: 'The channel that presses the FM-1\'s buttons.', SYNC: 'INT: the FM-1\'s tempo. EXT: the MIDI clock received.', 'CLOCK OUT': 'The MIDI clock sent by USB, when SYNC is INT.',
    '2ND CORE': 'The second core plays its share of the sound. OFF: for a test.' }
});
const HOME = { r: null };
const CHO_TYPES = ['WARM', 'WIDE', 'STRING', 'DETUNE'], DST_TYPES = ['TAPE', 'TUBE', 'AMP', 'FUZZ'];   /* (fw/main.c N_CHO, N_DST) */
async function homeRead() { const b = await ask(ED.HOME, []); HOME.r = b; return b; }
async function homeSet(id, v) { try { HOME.r = await ask(ED.HOME, [id, v]); drawHomeVals(); } catch (e) { fail(e); } }
const DLY_DIV = ['1/32', '1/16', '8T', '1/16.', '1/8', '4T', '1/8.', '1/4', '1/4.'];
/* past the delay's memory (0.74 s) the FM-1 plays half that time, or a quarter: the time played is shown (fw/main.c dly_real) */
const dlyReal = v => { const B = [3, 6, 8, 9, 12, 16, 18, 24, 36], bpm = LV && LV.bpm ? LV.bpm : 120; let x = B[v]; while (44100 * 60 / bpm * x / 24 > 32766) { if (x & 1) return '1/32.'; x >>= 1; } return DLY_DIV[B.indexOf(x)]; };
const toneText = v => plus(pct7(v) - 50);               /* DIST's TONE */
/* the shared effects, a page each: its values in its order, their ids */
const MIX_FX = [['CHORUS', [['TYPE', 50, { max: 3, fmt: v => CHO_TYPES[v] }], ['RATE', 45, { fmt: v => HOME.r && HOME.r[50] === 3 ? '--' : hzText(0.6 * 2 ** ((v - 40) / 24)) }], ['DEPTH', 52, { max: 100 }], ['TONE', 51, { fmt: pct7 }]]],   /* (DETUNE stands still) */
  ['DELAY', [['TIME', 41, { max: 8, fmt: dlyReal }], ['PING', 70, { max: 1, fmt: v => OFF_ON[v] }], ['FDBK', 69, { max: 95 }], ['TONE', 42, { fmt: pct7 }], ['MIX', 43, { fmt: pct7 }]]],
  ['REVERB', [['SIZE', 71, { min: 30, max: 97 }], ['DAMP', 44, { fmt: pct7 }]]]];
function drawMixer() {
  const P = $('tab_mixer'); P.innerHTML = ''; MIX.k = new Map();
  const at = (id, o) => { const k = knob({ onChange: v => soon('h' + id, () => homeSet(id, v)), ...o }); MIX.k.set(id, k); return k; };   /* a value's knob, by its id */
  const c = card(P, L('mix'), '', L('mixHelp'), 'wide'); const st = el('div', 'strips'); c.appendChild(st);
  MIX.strips = SHOWN.map((t, i) => {                       /* a strip, then its DIST as its page: TYPE DIST TONE MIX */
    const s = mkStrip(t, true), r = el('div', 'knobs'), id = 53 + 3 * t, k = (n, w, o) => at(id + w, { label: n, color: TCOL[t], id: 'mix' + (i + 1) + '.dst' + n.toLowerCase(), ...o }); st.appendChild(s);
    r.append(k('TYPE', 0, { max: 3, fmt: v => DST_TYPES[v] }), s.drv, k('TONE', 1, { def: 64, value: 64, bip: true, fmt: toneText }), k('MIX', 2, { def: 127, value: 127, fmt: pct7 }));
    s.insertBefore(r, s.lastChild); return s;
  });
  const cards = el('div', 'cards'); cards.style.marginTop = '12px'; P.appendChild(cards);
  const fc = card(cards, L('fxShared'), '', L('fxHelp')), fr = el('div', 'row'); fr.style.alignItems = 'stretch'; fc.appendChild(fr);
  for (const [n, l] of MIX_FX) { const g = el('div', 'pgroup'), ks = el('div', 'knobs'); ks.append(...l.map(([name, id, o]) => at(id, { label: name, id: 'fx.' + n.toLowerCase() + '.' + name.toLowerCase(), ...o }))); g.append(el('h4', '', n), ks); fr.appendChild(g); }
  const mc = card(cards, L('master'), '', L('masterHelp')); const mk = el('div', 'knobs'); mc.appendChild(mk);
  MIX.m = [knob({ label: L('volume'), max: 126, value: 100, fmt: volText, onChange: v => soon('mst', () => act(8, v)) }),
    knob({ label: L('djf'), max: 200, value: 100, def: 100, bip: true, fmt: djText, onChange: v => soon('mf', () => act(14, 255, 255, v)) }),
    knob({ label: L('dust'), max: 100, onChange: v => soon('du', () => act(14, v, 255, 255)) }), knob({ label: L('duck'), max: 100, onChange: v => soon('dk', () => act(14, 255, v, 255)) })];
  const kb2 = button(L('knobBtn'), () => act(8, 127), 'sm'); kb2.style.alignSelf = 'center'; mk.append(...MIX.m, kb2);
  if (info) homeRead().then(drawHomeVals).catch(fail);
  if (LV) MIX.upd(LV);
}
const MIX = { strips: [], upd(st) { if (!$('tab_mixer').classList.contains('on')) return; for (const s of MIX.strips) s.upd(st); if (MIX.k && MIX.bpm !== st.bpm) { MIX.bpm = st.bpm; MIX.k.get(41).draw(); } if (MIX.m) { if (st.master !== 255) MIX.m[0].set(st.master); MIX.m[1].set(st.mfilt); MIX.m[2].set(st.dust); MIX.m[3].set(st.duck); } } };
liveHooks.push(st => MIX.upd(st));
/* the settings, by the MENU's sections and names: each its id and its choices ('': none there) */
const CHANS = ['OFF', ...[...Array(16)].map((_, k) => k > 9 && k < 15 ? '' : String(k + 1))];   /* (11-15: the controllers' LoVE programs, never REMOTE's or FX CH's) */
const MENU = [
  ['PANEL', [['LIGHTS', 1, ['OFF', 'LOW', 'MID', 'HIGH']], ['KEYS', 2, ['OFF', 'C KEYS', 'WHITE', 'ALL']], ['NOTES', 3, OFF_ON], ['KNOB ACCEL', 0, OFF_ON]]],
  ['AUDIO', [['SPEAKER LOWCUT', 4, OFF_ON], ['USB AUDIO', 5, ['MASTER', 'FULL']], ['USB RATE', 6, ['AUTO', '44.1k', '48k']], ['FILTER RESO', 7, ['OFF', ...[...Array(10)].map((_, k) => String(k + 1))]]]],
  ['REC', [['TRACK', 47, ['STOP', 'KEEP']], ['WRITE', 72, ['ALL', 'NOTES', 'CHORDS', 'MOTION']], ['PASS', 73, ['OVER', 'REPLACE', 'ONCE']], ['START', 48, ['NOTE', 'COUNT']], ['DRUM PREVIEW', 8, OFF_ON], ['MODE', 46, ['FREE', 'TEMPO']]]],
  ['MIDI', [['IN', 32, ['OFF', 'TRACKS', 'SEL']], ['OUT', 34, ['OFF', 'KEYS', 'SEQ']], ['BEND', 39, ['', ...[...Array(12)].map((_, k) => (k + 1) + ' ST')]]]],
  ['REMOTE', [['FX CH', 38, CHANS], ['DR MAP', 36, ['GM', 'PADS']], ['REMOTE', 37, CHANS]]],
  ['SYNC', [['SYNC', 33, ['INT', 'EXT']], ['CLOCK OUT', 35, ['OFF', 'USB']]]],
  ['SYSTEM', []],
  ['LOAD', [['2ND CORE', 9, OFF_ON]]]];
const SET = { ctl: [] };
function drawSettings() {
  const P = $('tab_settings'); P.innerHTML = ''; SET.ctl = [];
  const h = el('div', 'row'); h.append(el('h2', '', L('setTitle')), button(L('reread'), () => homeRead().then(drawHomeVals).catch(fail), 'sm')); P.appendChild(h);
  P.appendChild(el('div', 'sub', L('setHelp')));
  const cards = el('div', 'cards'); P.appendChild(cards);
  for (const [sec, l] of MENU) {
    const r = el('div', 'row'); r.style.alignItems = 'flex-start'; card(cards, sec).appendChild(r); if (sec === 'SYSTEM') r.appendChild(SET.info = el('div', 'dim'));
    for (const [name, id, vals] of l) {
      const w = el('div', 'pgroup'), s = select(vals.map((x, i) => [i, x]).filter(([, x]) => x), 0, v => homeSet(id, +v)); w.style.cssText = 'flex:1 1 150px;max-width:260px'; s.dataset.id = id;
      const hp = el('div', 'dim', L('setHelps')[name]); hp.style.cssText = 'font-size:11.5px;margin-top:4px'; w.append(el('h4', '', name), s, hp); r.appendChild(w); SET.ctl.push([id, s]);
    }
  }
  if (info) homeRead().then(drawHomeVals).catch(fail);
}
function drawHomeVals() {
  const b = HOME.r; if (!b) return;
  for (const [id, s] of SET.ctl) s.value = b[id];
  if (SET.info) SET.info.textContent = (info ? 'LoVE ' + info.ver + ' · ' : '') + L('calOk') + (b[40] ? 'OK' : '-') + ' · ' + L('learnt') + b[49] + L('ccs');
  if (MIX.k) { for (const [id, k] of MIX.k) k.set(b[id]); SHOWN.forEach((t, i) => MIX.strips[i].drv.set(b[65 + t])); }
}
