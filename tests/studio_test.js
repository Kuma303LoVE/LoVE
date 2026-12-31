/* SPDX-License-Identifier: GPL-3.0-only
 * The Samples page's workshop (web/src/studio.js, voice.js, objects.js, in web/editor.html) in node: each tool and effect on a sound, a part of
 * it, a very short one and silence (numbers, never past full scale, the part's end inside the sound); the small voice says
 * both languages, sings on the chord's notes, a new chord on each word, its hits on the chord's root.
 *   node tests/studio_test.js web/editor.html */
const fs = require('fs'), h = fs.readFileSync(process.argv[2], 'utf8'), js = h.slice(h.indexOf('<script>') + 8, h.lastIndexOf('</script>'));
const part = (a, b) => js.slice(js.indexOf(a), js.indexOf(b)), wasm = js.slice(js.lastIndexOf('const VOICE_WASM'));
const S = new Function(part('/* The Samples page\'s workshop: what', '/* Samples: audio files into the pool') + '\n' + wasm +
  '\nreturn { SR, FXS, TOOLS, fxOn, sayText, voiceMake, OMNI, VOICES, HITS, chordName, chordNotes, peakOf, hzOf, sing, filt, speed, stretch, convolve, OBJECTS, objectMake, fft, saws, rough, EQ0, EQFX, eq4, eqGain };')();
let fails = 0, n = 0; const check = (c, w) => { n++; if (!c) { console.log('FAIL ' + w); fails++; } };
/* how loud a frequency is in x (Goertzel, windowed) */
const level = (x, hz) => { let a = 0, b = 0; for (let i = 0; i < x.length; i++) { const w = 0.5 - 0.5 * Math.cos(2 * Math.PI * i / x.length), p = 2 * Math.PI * hz * i / S.SR; a += x[i] * w * Math.cos(p); b += x[i] * w * Math.sin(p); } return Math.hypot(a, b) / x.length; };
const sane = x => x.length > 0 && x.every(v => Math.abs(v) <= 1);
(async () => {
  const sin = (sec, hz) => Float32Array.from({ length: Math.round(sec * S.SR) }, (_, i) => 0.8 * Math.sin(2 * Math.PI * hz * i / S.SR) * Math.exp(-i / 9000));
  for (const [nm, x, a, b] of [['whole', sin(1, 220), 0, S.SR], ['part', sin(1, 220), 6000, 12000], ['short', sin(0.004, 900), 0, 88], ['silence', new Float32Array(3000), 0, 3000]]) {
    for (const f of S.FXS) for (const d of [0, f.d, 1]) { const r = S.fxOn(x, a, b, f, d, 120); check(sane(r.x) && r.b > a && r.b <= r.x.length, f.n + ' ' + d + ' on ' + nm);
      if (a) { check(x.subarray(0, a - 64).every((v, i) => Math.abs(v - r.x[i]) < 0.02), f.n + ': what is before the part stays'); } }
    for (const [t, f] of S.TOOLS) { const r = f(x, a, b); check(!r || (sane(r.x) && r.a >= 0 && r.b <= r.x.length && r.b > r.a), t + ' on ' + nm); }
  }
  const x = sin(1, 220), rev = S.TOOLS[0][1], back = rev(rev(x, 100, 9000).x, 100, 9000).x; check(back.every((v, i) => v === x[i]), 'REVERSE twice: the same');
  const up = S.speed(x, 2), st = S.stretch(x, 2); check(up.length === x.length / 2 && level(up, 440) > 10 * level(up, 220), 'speed 2: an octave up'); check(Math.abs(st.length - 2 * x.length) < 2 && level(st, 220) > 10 * level(st, 110), 'stretch 2: twice as long, the same note');
  check(S.OMNI.banks.length === 65 && S.OMNI.tones.length === 21, 'OMNI: its 65 banks');
  const tr = S.OMNI.banks.find(b => b[0] === 'TRANCE')[1]; check(tr.slice(0, 4).map(c => S.chordName(c, 0)).join() === 'Cm,Ab,Eb,Bb' && S.chordNotes(tr[0], 0).join() === '60,72,75,67' && S.chordName(tr[0], 9) === 'Am', 'OMNI: TRANCE');
  const en = await S.sayText('love is all we need', 0), fr = await S.sayText('mon amour, je danse', 1); check(en && en.words.length === 5 && en.x.length > S.SR, 'said in English, 5 words'); check(fr && fr.words.length === 4, 'said in French, 4 words'); check(!(await S.sayText('...', 0)), 'nothing to say');
  { const L = []; for (const p of [0.4, 0.7, 1, 1.7, 3]) { const s = await S.sayText('love is all we need', 0, p); L.push(S.voiceMake({ ...s, chords: [tr[0]], key: 0, oct: 0, voice: 0, len: 0, hit: -1, hitLevel: 0, space: 0 }).x.length / S.SR); }
    check(L.every((v, i) => !i || v < 0.8 * L[i - 1]) && L[0] > 2 * L[2] && L[4] < 0.5 * L[2], 'SPEED: from x0.4 to x3 (' + L.map(v => v.toFixed(2)) + ' s)'); }
  for (const v of S.VOICES.keys()) for (const len of [0, 3000, 2 * S.SR]) { const r = S.voiceMake({ x: en.x, words: en.words, chords: tr.slice(0, 3), key: 2, oct: 1, voice: v, len, hit: v, hitLevel: 0.8, space: v / 4 }); check(sane(r.x) && S.peakOf(r.x) > 0.5 && r.x.length >= len, S.VOICES[v].n + ' ' + len); }
  const one = S.voiceMake({ x: (await S.sayText('love', 0)).x, words: [0], chords: [tr[0]], key: 0, oct: 0, voice: 1, len: S.SR, hit: -1, hitLevel: 0, space: 0 }), on = [60, 67, 72, 75].map(m => level(one.x, S.hzOf(m))), off = [62, 65, 69, 73.5].map(m => level(one.x, S.hzOf(m)));
  check(one.root === 60 && Math.min(...on) > 4 * Math.max(...off), 'sung on the chord: C G C Eb, nothing between (' + on.concat(off).map(v => v.toFixed(4)) + ')');
  const two = S.voiceMake({ x: en.x, words: en.words, chords: [tr[0], tr[3]], key: 0, oct: 0, voice: 1, len: 5 * S.SR, hit: -1, hitLevel: 0, space: 0 }), w0 = two.x.slice(0, 0.6 * S.SR); check(level(w0, S.hzOf(75)) > 3 * level(w0, S.hzOf(70)) && level(two.x, S.hzOf(70)) > level(w0, S.hzOf(70)), 'a chord a word');
  /* clean as made: next to nothing between the notes' harmonics; DIRT fills it, and nothing goes past full scale */
  { const mk = (dirt, grain = 0) => S.voiceMake({ x: en.x, words: [0], chords: [tr[0]], key: 0, oct: 0, voice: 1, len: 3 * S.SR, hit: -1, hitLevel: 0, space: 0, dirt, grain }).x, ns = S.chordNotes(tr[0], 0).map(S.hzOf), gap = x => { const L = 16384, re = new Float64Array(L), im = new Float64Array(L); let a = 0, t = 0; for (let i = 0; i < L; i++) re[i] = x[S.SR + i] * (0.42 - 0.5 * Math.cos(2 * Math.PI * i / L) + 0.08 * Math.cos(4 * Math.PI * i / L)); S.fft(re, im, false);
      for (let k = 30; k < L / 2; k++) { const hz = k * S.SR / L, p = re[k] ** 2 + im[k] ** 2; t += p; if (!ns.some(f => Math.abs(hz - f * Math.max(1, Math.round(hz / f))) < 12)) a += p; } return 10 * Math.log10(a / t); };
    const g = [0, 1].map(d => gap(mk(d))); check(g[0] < -30 && g[1] > g[0] + 3 && sane(mk(1)), 'clean as made, dirty with DIRT (' + g.map(v => v.toFixed(1)) + ' dB between the notes)');
    const kl = x => { const w = S.filt(x, 'hp', 60), h = S.filt(w, 'hp', 1500); return 10 * Math.log10(w.reduce((s, v, i) => s + (v + 0.6 * h[i]) ** 2, 0)); }, c = mk(0);
    for (const d of [0.1, 0.5, 1]) check(kl(mk(d)) < kl(c) + 0.1 && kl(mk(d)) > kl(c) - 4, 'DIRT ' + d + ': no louder (' + (kl(mk(d)) - kl(c)).toFixed(1) + ' dB)');
    for (const g of [0.5, 1]) { const y = mk(0, g); check(sane(y) && gap(y) > -22 && kl(y) < kl(c) + 0.1 && kl(y) > kl(c) - 4, 'GRAIN ' + g + ': rough, no louder (' + gap(y).toFixed(1) + ' dB between the notes, ' + (kl(y) - kl(c)).toFixed(1) + ' dB)'); }
    for (const f of S.FXS.slice(0, 8)) for (const d of [0.5, 1]) { const y = S.fxOn(c, 0, c.length, f, d, 120).x; check(kl(y) < kl(c) + 0.1, f.n + ' ' + d + ': no louder'); }
    const saw = S.saws([84], 1, [0]); check(level(saw, S.hzOf(84) * 21 - S.SR) < 1e-3 * level(saw, S.hzOf(84)), 'a high saw: nothing folds back'); }
  /* GRAIN's far end is a sound chosen by ear: its level, tenth by tenth, stays what it was */
  { const y = S.rough(en.x, 40000, [{ at: 0, notes: S.chordNotes(tr[0], 0) }], S.VOICES[2]), k = Math.floor(y.length / 10), l = Array.from({ length: 10 }, (_, i) => +Math.sqrt(y.subarray(i * k, i * k + k).reduce((a, v) => a + v * v, 0) / k).toFixed(3)), was = [0.386,0.271,0.212,0.337,0.444,0.225,0.178,0.22,0.206,0.097];
    check(l.every((v, i) => Math.abs(v - was[i]) < 0.003), 'GRAIN: the rough voice as it was (' + l + ')'); }
  for (const H of S.HITS) { const y = S.HITS && H.f(43, [67, 71, 74]), z = y.slice(Math.min(y.length >> 1, 8000)); check(y.every(Number.isFinite) && Math.max(...[43, 55, 67, 79].map(m => level(z, S.hzOf(m)))) > 2 * Math.max(...[44.5, 57, 68.5, 80.5].map(m => level(z, S.hzOf(m)))), H.n + ': tuned to the root'); }
  /* the EQ: flat changes nothing; each band lifts and cuts where its curve says, a part alone, never past full scale */
  { const N = S.SR, one = Float32Array.from({ length: N }, (_, i) => 0.05 * [50, 350, 1800, 8000].reduce((t, f) => t + Math.sin(2 * Math.PI * f * i / S.SR), 0)); check(S.eq4(one, S.EQ0).every((v, i) => v === one[i]), 'EQ: flat, the same sound');
    for (let b = 0; b < 4; b++) for (const g of [-18, 12]) { const bands = S.EQ0.map((q, i) => [q[0], i === b ? g : 0]), y = S.eq4(one, bands); for (const f of [50, 350, 1800, 8000]) { const d = 20 * Math.log10(level(y, f) / level(one, f)); check(Math.abs(d - S.eqGain(bands, f)) < 0.3, 'EQ: band ' + b + ' ' + g + ' dB at ' + f + ' Hz: ' + d.toFixed(1)); } check(Math.abs(S.eqGain(bands, [20, 350, 1800, 10800][b]) - g) < 1, 'EQ: band ' + b + ' where it is'); }
    const r = S.fxOn(one, 5000, 9000, S.EQFX, S.EQ0.map(q => [q[0], 18])); check(sane(r.x) && r.x.length === N && r.b === 9000, 'EQ: on a part, never past full scale'); const q = S.fxOn(one, 5000, 9000, S.EQFX, S.EQ0.map(q => [q[0], -6])); check(q.x[4000] === one[4000] && q.x[12000] === one[12000] && q.x[7000] !== one[7000], 'EQ: only the part chosen'); }
  const own = {}; for (const [i, T] of S.OBJECTS.entries()) for (const v of [null, 0, 1]) for (const len of [0, 2000]) { const q = T.set.map(k => v ?? k), r = S.objectMake({ type: i, chord: tr[0], key: 0, oct: 0, len, bpm: 120, matter: q[0], bright: q[1], move: q[2], pulse: q[3], space: q[4], seed: 1 }); check(sane(r.x) && S.peakOf(r.x) > 0.5 && r.x.length >= (len || T.beats * S.SR / 2 - 1), T.n + ' ' + v + ' ' + len); if (v === null && !len) own[T.n] = r.x; }
  const loud = (x, a, b) => { const y = x.subarray(Math.floor(a * x.length), Math.floor(b * x.length)); return Math.sqrt(y.reduce((s, v) => s + v * v, 0) / y.length); }, obj = (n, o) => { const i = S.OBJECTS.findIndex(T => T.n === n), q = S.OBJECTS[i].set; return S.objectMake({ type: i, chord: tr[0], key: 0, oct: 0, len: S.SR * 2, bpm: 120, matter: q[0], bright: q[1], move: q[2], pulse: 0, space: 0, seed: 1, ...o }).x; };
  check(loud(obj('RISER'), 0.8, 1) > 4 * loud(obj('RISER'), 0, 0.3) && loud(obj('SUCK'), 0.8, 1) > 4 * loud(obj('SUCK'), 0, 0.3), 'RISER and SUCK grow'); for (const k of ['DOWNER', 'DROP', 'IMPACT', 'HIT', 'ZAP', 'CLANG']) check(loud(obj(k), 0, 0.3) > 2 * loud(obj(k), 0.7, 1), k + ' dies');
  const re = obj('RISER', { matter: 1 }).slice(-5000), dp = obj('DROP', { matter: 1 }).slice(-S.SR / 2); check(level(re, S.hzOf(60)) + level(re, S.hzOf(72)) > 2 * (level(re, S.hzOf(62)) + level(re, S.hzOf(74))), 'RISER ends on the chord'); check(level(dp, S.hzOf(36)) > 5 * level(dp, S.hzOf(39)), 'DROP falls to the root');
  check(['BUBBLES', 'MACHINE', 'CLANG', 'WHOOSH'].every(k => { const a = obj(k), b = obj(k, { seed: 2 }); return a.some((v, i) => Math.abs(v - b[i]) > 0.01); }), 'ANOTHER: not the same');
  console.log(fails ? fails + ' of ' + n + ' FAILED' : 'workshop: ' + n + ' checks ok'); process.exit(fails ? 1 : 0);
})();
