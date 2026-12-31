/* The Samples page's small voice: a text said (tools/voice: eSpeak NG, in this page) or a sound of yours, sung by a
 * vocoder on OMNI's chords, with a hit tuned to them under it. All at 22.05 kHz, on studio.js' bricks; tests/studio_test.js. */
/* OMNI's banks, groups and chords, from app/harmony.c (tools/mkeditor.py) */
const OMNI = /*OMNI*/{ banks: [], groups: [], tones: [], suffix: [] };
const ROOTS = ['C', 'Db', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'];
const upFrom = (pc, lo) => lo + ((pc - lo) % 12 + 12) % 12;
/* chord c (12 x its type + its root in C) in a key: its name, its notes as OMNI plays them, two octaves up (C minor: C4, G4 C5 Eb5) */
const chordName = (c, key) => ROOTS[(c % 12 + key) % 12] + OMNI.suffix[Math.floor(c / 12)];
const chordNotes = (c, key, oct = 0) => { const r = (c % 12 + key) % 12; return [upFrom(r, 54), ...OMNI.tones[Math.floor(c / 12)].map(t => upFrom(r + t, 66))].map(n => n + 12 * oct); };
const hzOf = m => 440 * 2 ** ((m - 69) / 12);
/* ---------------------------------------------------------------- the text said */
let sayW = null;
async function sayLoad() {
  if (sayW) return sayW;
  const b = Uint8Array.from(atob(VOICE_WASM), c => c.charCodeAt(0));
  const m = await WebAssembly.compile(await new Response(new Blob([b]).stream().pipeThrough(new DecompressionStream('gzip'))).arrayBuffer());
  const imp = {}; for (const i of WebAssembly.Module.imports(m)) (imp[i.module] = imp[i.module] || {})[i.name] = () => 0;   /* (no clock, no disk: it asks for nothing it needs) */
  const w = (await WebAssembly.instantiate(m, imp)).exports; if (w._initialize) w._initialize(); return sayW = w;
}
/* text -> { x, words: where each word starts } ; one flat note, low: the vocoder gives it its notes */
/* pace: 1 = as said (130 words a minute). eSpeak goes no slower than 80: below, .slow tells the vocoder how much longer to hold */
async function sayText(text, french, pace = 1, pitch = 30) {
  const wpm = Math.max(80, Math.round(130 * pace)), slow = Math.max(1, 80 / (130 * pace));
  const w = await sayLoad(), b = new TextEncoder().encode(text + '\0'), p = w.say_buf(b.length); new Uint8Array(w.memory.buffer).set(b, p);
  const n = w.say(p, french ? 1 : 0, wpm, pitch); if (n <= 0) return null;
  const x = Float32Array.from(new Int16Array(w.memory.buffer, w.say_pcm(), n), v => v / 32768), wd = Array.from(new Int32Array(w.memory.buffer, w.say_words(), 2 * w.say_nwords())).filter((v, i) => !(i & 1));
  let i = 0, j = n; while (i < j && Math.abs(x[i]) < 0.004) i++; while (j > i && Math.abs(x[j - 1]) < 0.004) j--;
  return j - i < 512 ? null : { x: x.slice(i, j), words: wd.map((v, k) => k ? Math.max(0, v - i) : 0), slow };
}
/* ---------------------------------------------------------------- the vocoder: the voice's spectrum, smoothed over its own harmonics (a frame each
 * 2.9 ms), laid on the chord's notes; breath where the voice is not on a note. No saturation anywhere: levels only */
const HOP = 64, WIN = 512, FN = 1024, FB = FN / 2 + 1;
function smoothed(P, wide) {                              /* the mean over `wide` bins round each bin, its edges fractional */
  const n = P.length, C = new Float64Array(n + 1), y = new Float64Array(n); for (let i = 0; i < n; i++) C[i + 1] = C[i] + P[i];
  const c = p => { p = Math.max(0, Math.min(n, p)); const i = Math.min(n - 1, Math.floor(p)); return C[i] + (p - i) * P[i]; };
  for (let i = 0; i < n; i++) { const a = Math.max(0, i + 0.5 - wide / 2), b = Math.min(n, i + 0.5 + wide / 2); y[i] = (c(b) - c(a)) / (b - a); } return y;
}
function analyse(x, size = 1) {                           /* E: each frame's spectrum (log of power), V: on a note 0..1, G: its level */
  const nf = Math.max(2, Math.ceil(x.length / HOP)), E = [], G = new Float32Array(nf), V0 = new Float32Array(nf), re = new Float64Array(FN), im = new Float64Array(FN);
  for (let f = 0; f < nf; f++) {
    const s = f * HOP - (WIN >> 1); let raw = 0, hi = 0; re.fill(0); im.fill(0);
    for (let i = 0; i < WIN; i++) { const u = x[s + i] || 0, d = u - 0.95 * (x[s + i - 1] || 0); re[i] = u * (0.5 - 0.5 * Math.cos(2 * Math.PI * (i + 0.5) / WIN)); raw += u * u; hi += d * d; }
    let best = 0, lag = 0; if (raw > 1e-3) for (let l = 55; l <= 315; l++) { let c = 0, m = 0, e = 0; for (let i = 0; i < WIN - 200; i += 2) { const u = x[s + i] || 0, z = x[s + i + l] || 0; c += u * z; m += z * z; e += u * u; } c /= Math.sqrt(e * m + 1e-9); if (c > best + 0.02) { best = c; lag = l; } }
    V0[f] = Math.max(0, Math.min(1, (best - 0.5) / 0.25)) * Math.max(0, Math.min(1, 1.6 - hi / (raw + 1e-9) * 1.6));
    fft(re, im, false); const P = new Float64Array(FB); for (let k = 0; k < FB; k++) P[k] = re[k] * re[k] + im[k] * im[k] + 1e-7;
    const f0 = (best > 0.5 ? SR / lag : 120) * FN / SR, L = smoothed(P, f0 * 1.2).map(v => Math.log(v)), e = new Float32Array(FB);
    for (let k = 0; k < FB; k++) { const q = Math.min(FB - 1, k / size), a = Math.floor(q), b = Math.min(FB - 1, a + 1); e[k] = L[a] * (1 - q + a) + L[b] * (q - a); }   /* (the mouth's size) */
    E.push(e); G[f] = Math.sqrt(raw / WIN);
  }
  /* a gap of a few frames inside a vowel is no consonant; then no step in it */
  const ext = (a, g, w) => a.map((_, i) => { let m = a[i]; for (let d = -w; d <= w; d++) m = g(m, a[Math.max(0, Math.min(nf - 1, i + d))]); return m; }), VC = ext(ext(V0, Math.max, 4), Math.min, 4), V = VC.map((v, i) => (VC[Math.max(0, i - 1)] + 2 * v + VC[Math.min(nf - 1, i + 1)]) / 4);
  /* its soft parts nearer to its loud ones */
  let gm = 0; for (const g of G) gm = Math.max(gm, g); const lift = G.map(g => Math.max(g / (gm || 1), 0.05) ** -0.35);
  for (let f = 0; f < nf; f++) { let g = 0, m = 0; for (let d = -12; d <= 12; d++) if (f + d >= 0 && f + d < nf) { g += lift[f + d]; m++; } g = 2 * Math.log(g / m); for (let k = 0; k < FB; k++) E[f][k] += g; }
  /* each spectrum the mean of five: about one cycle of the small voice, so a held note does not grumble at its pitch */
  const S = E.map((_, f) => { const e = new Float32Array(FB); let m = 0; for (let d = -2; d <= 2; d++) { const z = E[f + d]; if (z) { m++; for (let k = 0; k < FB; k++) e[k] += z[k]; } } for (let k = 0; k < FB; k++) e[k] /= m; return e; });
  return { E: S, G, V, nf };
}
const GH = 110, GW = 512, ORD = 24;
function fitted(x) {
  const e = new Float32Array(x.length); for (let i = 1; i < x.length; i++) e[i] = x[i] - 0.95 * x[i - 1];
  const nf = Math.max(2, Math.ceil(x.length / GH)), K = [], G = new Float32Array(nf), V = new Float32Array(nf), w = new Float64Array(GW), r = new Float64Array(ORD + 1);
  for (let f = 0; f < nf; f++) {
    const s = f * GH - (GW >> 1); let raw = 0, hi = 0;
    for (let i = 0; i < GW; i++) { const v = e[s + i] || 0, u = x[s + i] || 0; w[i] = v * (0.5 - 0.5 * Math.cos(2 * Math.PI * (i + 0.5) / GW)); raw += u * u; hi += v * v; }
    for (let l = 0; l <= ORD; l++) { let c = 0; for (let i = l; i < GW; i++) c += w[i] * w[i - l]; r[l] = c * Math.exp(-0.5 * (2 * Math.PI * 40 * l / SR) ** 2); }
    const k = new Float32Array(ORD), a = new Float64Array(ORD + 1); let err = r[0] * 1.0001 + 1e-9;
    for (let i = 1; i <= ORD; i++) { let q = r[i]; for (let j = 1; j < i; j++) q -= a[j] * r[i - j]; q /= err; k[i - 1] = q; const b = a.slice(); a[i] = q; for (let j = 1; j < i; j++) a[j] = b[j] - q * b[i - j]; err *= 1 - q * q; }
    K.push(k); G[f] = Math.sqrt(err / GW * 2.67);
    /* on a note? the best of its echoes from 70 to 400 Hz, and little in the top */
    let best = 0; if (raw > 1e-4) for (let l = 55; l <= 315; l += 2) { let c = 0, m = 0; for (let i = 0; i < GW; i += 2) { const u = x[s + i] || 0, z = x[s + i + l] || 0; c += u * z; m += z * z; } best = Math.max(best, c / Math.sqrt(raw / 2 * m + 1e-9)); }
    V[f] = Math.max(0, Math.min(1, (best - 0.45) / 0.3)) * Math.max(0, Math.min(1, 1.6 - hi / (raw + 1e-9) * 1.6));
  }
  return { K, G, V, nf };
}
/* where each frame of the result is read in the voice (one place for both ways of singing, so GRAIN goes from one to the other without a
 * double): a longer one holds its vowels, the consonants stay as said */
function holdMap(A, n) {
  const w = new Float32Array(A.nf); let gm = 0; for (const g of A.G) gm = Math.max(gm, g);
  for (let f = 1; f + 1 < A.nf; f++) { let d = 0; for (let i = 0; i < 8; i++) d += Math.abs(A.K[f + 1][i] - A.K[f - 1][i]); w[f] = A.V[f] ** 2 * Math.min(1, A.G[f] / gm * 4) / (1 + d * 3); }
  let t = 0; for (const v of w) t += v; const more = n - A.nf, map = [];
  if (more <= 0 || t < 1) { for (let i = 0; i < n; i++) map.push(i * (A.nf - 1) / Math.max(1, n - 1)); return map; }
  const c = more / t; let acc = 0; for (let f = 0; f < A.nf; f++) { const len = 1 + c * w[f]; for (; map.length < acc + len && map.length < n; ) map.push(Math.min(A.nf - 1, f + (map.length - acc) / len)); acc += len; }
  while (map.length < n) map.push(A.nf - 1); return map;
}
/* the voices: what sings. size: the mouth (above 1: smaller, higher); cents: each note's copies; vib: semitones; breath; low: how loud the
 * chord's root is; tilt: Hz where the top falls; slide: ms from a chord to the next; rough: GRAIN's breath, tilt, cents, vib */
const VOICES = [
  { n: 'LOVE', size: 1.16, cents: [0, 8], vib: 0.12, breath: 0.05, low: 0.4, tilt: 5000, slide: 25, rough: [0.1, 3800, [0, 8], 0.12] },
  { n: 'ROBOT', size: 1, cents: [0], vib: 0, breath: 0, low: 1, tilt: 9000, slide: 0, rough: [0.03, 11000, [0], 0] },
  { n: 'CHOIR', size: 1.08, cents: [-9, 0, 10], vib: 0.18, breath: 0.12, low: 0.8, tilt: 5000, slide: 60, rough: [0.22, 5000, [-11, 0, 12], 0.2] },
  { n: 'GIANT', size: 0.8, cents: [-5, 5], vib: 0, breath: 0.04, low: 1.2, tilt: 6000, slide: 40, oct: -1, rough: [0.06, 7000, [-6, 6], 0] },
  { n: 'WHISPER', size: 1.05, cents: [], vib: 0, breath: 1, low: 0, tilt: 9000, slide: 0, rough: [1, 11000, [], 0] },
];
/* what the notes are made of before the voice shapes them: every harmonic as loud, their phases spread (no spikes) */
const FLAT = bankOf(() => 1, k => 0.9 * Math.sin(k * k * 1.7 + 0.4));
/* the voice x sung: chords = [{ at: the sample where it starts, notes }], n samples */
function sing(x, n, chords, v) {
  const A = analyse(x, v.size), nf = Math.max(2, Math.round(n / HOP)), old = holdMap(fitted(mouth(x, v.size)), Math.max(2, Math.round(n / GH))), map = Array.from({ length: nf }, (_, f) => { const t = Math.min(old.length - 1, f * HOP / GH), a = Math.floor(t), p = old[a] + ((old[a + 1] ?? old[a]) - old[a]) * (t - a); return Math.min(A.nf - 1, p * GH * v.size / HOP); }), N = nf * HOP, ex = new Float32Array(N + FN), no = new Float32Array(N + FN), r = rng(21);
  const most = Math.max(1, ...chords.map(c => c.notes.length));
  for (let k = 0; k < most; k++) for (let c = 0; c < v.cents.length; c++) {
    const o = osc(FLAT, (k * 0.37 + c * 0.61) % 1), g0 = (k ? 1 : v.low) * (c ? 0.75 : 1) / Math.sqrt(most * v.cents.length), vp = k * 1.7 + c * 2.3; let m = 0, ci = 0, st = 0, g = 0;
    for (let i = 0; i < ex.length; i++) {
      while (ci + 1 < chords.length && i >= chords[ci + 1].at) ci++;
      if (!(i & 15)) { const ns = chords[ci].notes, to = ns[Math.min(k, ns.length - 1)]; m = !i || !v.slide ? to : m + (to - m) * (1 - Math.exp(-16 / (v.slide / 1000 * SR)));
        st = hzOf(m + v.cents[c] / 100 + v.vib * Math.min(1, i / SR * 2.5) * Math.sin(2 * Math.PI * 5.3 * i / SR + vp)) / SR; g = g0 * Math.sqrt(st * 4 / 3); }   /* (as much sound a Hz as the breath's) */
      ex[i] += g * o(st);
    }
  }
  for (let i = 0; i < no.length; i++) no[i] = r();
  const y = new Float32Array(N + FN), W = FN >> 2, Q = 3 * FN >> 3, re = new Float64Array(FN), im = new Float64Array(FN);
  for (let f = 0; f <= nf; f++) {                         /* windows of 12 ms over one another; the notes in re, the breath in im: one transform for both */
    const p = map[Math.min(nf - 1, f)], a = Math.floor(p), u = p - a, z = Math.min(A.nf - 1, a + 1), V = v.cents.length ? A.V[a] * (1 - u) + A.V[z] * u : 0, vo = Math.sqrt(V), br = Math.sqrt(1 - V) + V * v.breath, s = f * HOP - Q;
    re.fill(0); im.fill(0); for (let i = 0; i < W; i++) { const w = 0.5 - 0.5 * Math.cos(2 * Math.PI * i / W); if (s + i >= 0) { re[Q + i] = ex[s + i] * w * vo; im[Q + i] = no[s + i] * w * br; } }
    for (let i = 0; i < FN; i++) { re[i] += im[i]; im[i] = 0; }
    fft(re, im, false);
    for (let k = 0; k < FB; k++) {                        /* (brighter from 1.3 kHz up: the words are clearer) */
      const g = Math.exp((A.E[a][k] * (1 - u) + A.E[z][k] * u) / 2) * (1 + (k / 60) ** 2) ** 0.35; re[k] *= g; im[k] *= g; if (k && k < FN / 2) { re[FN - k] *= g; im[FN - k] *= g; } }
    fft(re, im, true); for (let i = 0; i < FN; i++) { const q = s - Q + i; if (q >= 0 && q < y.length) y[q] += re[i]; }
  }
  return fadeEnds(toPeak(filt(filt(filt(y.slice(0, N), 'hp', 90), 'hp', 90), 'lp', v.tilt), 0.9), 40, 400);
}
/* GRAIN's far end: the same voice the rough way. 24 resonances fitted anew every 5 ms on spikes (all their harmonics together) that tremble a
 * little, then a soft wall: it crackles between the notes, that is what it is for. Kept as it is, to the sample: studio_test.js holds its levels */
function mouth(x, r) { if (r > 1.01) x = filt(filt(x, 'lp', SR * 0.45 / r), 'lp', SR * 0.45 / r); return shape(new Float32Array(Math.max(1, Math.floor(x.length / r))), (_, i) => { const p = i * r, k = Math.floor(p), f = p - k; return k >= x.length ? 0 : x[k] * (1 - f) + (k + 1 < x.length ? x[k + 1] : 0) * f; }); }
function rough(x, n, chords, v) {
  const [breath, tilt, cents, vib] = v.rough;
  const sp = mouth(x, v.size), A = fitted(sp), nf = Math.max(2, Math.round(n / GH)), map = holdMap(A, nf), N = nf * GH, ex = new Float32Array(N), r = rng(21);
  const most = Math.max(1, ...chords.map(c => c.notes.length));
  for (let k = 0; k < most; k++) for (let c = 0; c < cents.length; c++) {
    /* a train of pulses: every harmonic up to 10 kHz, equal (the filter shapes them); the copies apart in time and vibrato */
    let ph = (k * 0.37 + c * 0.61) % 1, m = 0, ci = 0, hz = 0; const g0 = (k ? 1 : v.low) * (c ? 0.75 : 1), vp = k * 1.7 + c * 2.3;
    for (let i = 0; i < N; i++) {
      while (ci + 1 < chords.length && i >= chords[ci + 1].at) ci++;
      if (!(i & 31)) { const ns = chords[ci].notes, to = ns[Math.min(k, ns.length - 1)]; m = !i || !v.slide ? to : m + (to - m) * (1 - Math.exp(-32 / (v.slide / 1000 * SR)));
        hz = hzOf(m + (cents[c] + r() * 1.5) / 100 + vib * Math.min(1, i / SR * 2.5) * Math.sin(2 * Math.PI * 5.3 * i / SR + vp)); }
      ph += hz / SR; if (ph >= 1) ph -= 1;
      const M = 2 * Math.floor(10000 / hz) + 1, s = Math.sin(Math.PI * ph); ex[i] += g0 * ((Math.abs(s) < 1e-5 ? M : Math.sin(Math.PI * M * ph) / s) - 1) / Math.sqrt(M);
    }
  }
  const norm = cents.length ? 1 / Math.sqrt(most * cents.length) : 0, y = new Float32Array(N), b = new Float64Array(ORD + 1), k = new Float64Array(ORD); let de = 0;
  for (let f = 0; f < nf; f++) {
    const p = map[f], q = map[Math.min(nf - 1, f + 1)];
    for (let i = 0; i < GH; i++) {
      const t = p + (q - p) * i / GH, a = Math.floor(t), u = t - a, z = Math.min(A.nf - 1, a + 1);
      if (!(i % 22)) for (let j = 0; j < ORD; j++) k[j] = A.K[a][j] * (1 - u) + A.K[z][j] * u;
      const G = A.G[a] * (1 - u) + A.G[z] * u, V = cents.length ? A.V[a] * (1 - u) + A.V[z] * u : 0, no = r() * 1.7;
      let s = G * (ex[f * GH + i] * norm * V + no * (V * breath + (1 - V)));
      for (let j = ORD - 1; j >= 0; j--) { s += k[j] * b[j]; b[j + 1] = b[j] - k[j] * s; }   /* (a lattice: it stays steady while it moves) */
      b[0] = s; y[f * GH + i] = de = s + 0.95 * de;
    }
  }
  const z = filt(filt(y, 'hp', 70), 'lp', tilt); let e = 0, m = 0; for (const s of z) if (Math.abs(s) > 1e-4) { e += s * s; m++; } const g = 0.22 / Math.sqrt(e / (m || 1) || 1);
  return fadeEnds(shape(z, s => Math.tanh(s * g * 1.5)), 40, 400);
}
/* ---------------------------------------------------------------- the hits, tuned to the chord: f(its root, its notes) -> a sound of peak 1. BOOM: the
 * one under LoVE's logo */
const tone = (sec, f) => { const y = new Float32Array(Math.round(sec * SR)); for (let i = 0; i < y.length; i++) y[i] = f(i / SR, i); return fadeEnds(y, 8, 600); };
const saws = (notes, sec, cents) => { const y = new Float32Array(Math.round(sec * SR)); for (const n of notes) for (const c of cents) { const st = hzOf(n + c / 100) / SR, o = osc(SAW, (n * 0.31 + c * 0.07 + 9) % 1); for (let i = 0; i < y.length; i++) y[i] += o(st); } return y; };
const sub = (n, drop, fall, die) => tone(3 / die * 1.6, t => Math.sin(2 * Math.PI * (hzOf(n) * t + drop * (1 - Math.exp(-fall * t)))) * Math.exp(-die * t));
const HITS = [
  { n: 'BOOM', f: r => sub(r, 8, 6, 1.6) },
  { n: '808', f: r => shape(sub(r, 2.2, 35, 2.2), v => v * 1.12 - 0.12 * v ** 3) },
  { n: 'STAB', f: (r, ns) => { const y = filt(saws([...ns, r + 12], 0.9, [-9, 9]), 'lp', i => 300 + 6500 * Math.exp(-i / SR * 7), 1.6); return shape(y, (v, i) => v * Math.exp(-i / SR * 5)); } },
  { n: 'ORCH', f: (r, ns) => { const x = rng(4), y = filt(saws([r, r + 12, ...ns, ...ns.map(n => n + 12)], 1.6, [-12, 4, 13]), 'lp', i => 1200 + 5200 * Math.exp(-i / SR * 5)), t = sub(r, 3, 30, 3.5), k = 1 / peakOf(y); return shape(y, (v, i) => v * k * Math.min(1, i / 130) * Math.exp(-i / SR * 3.2) + (t[i] || 0) * 0.7 + x() * 0.25 * Math.exp(-i / SR * 45)); } },
  { n: 'BELL', f: (r, ns) => tone(2.8, t => ns.reduce((s, n, k) => { const w = 2 * Math.PI * hzOf(n + 12) * t; return s + Math.sin(w + 2.2 * Math.exp(-t * 4) * Math.sin(w * 3.5 + k)) * Math.exp(-t * (2 + 0.4 * k)); }, 0)) },
  { n: 'TAIKO', f: r => { const x = rng(8), d = sub(r, 5, 22, 5), s = filt(tone(0.25, t => x() * Math.exp(-t * 28)), 'lp', 1800); return shape(longer(d, SR * 1.2), (v, i) => v + (s[i] || 0) * 0.9); } },
];
/* ---------------------------------------------------------------- the whole: o = { x: a voice, words, chords: OMNI's, key, oct, voice, len: samples (0: as said, a little held),
 * hit: -1 none, hitLevel, space 0..1, grain 0..1, dirt 0..1 } -> { x, root: the note that plays it back as made }. With several chords, a new one on each word (a voice of yours: evenly) */
let CLEAN = {};
function voiceMake(o) {
  const g = o.grain || 0, clean = () => { const key = JSON.stringify({ ...o, x: [o.x.length, o.x.reduce((s, v) => s + Math.abs(v), 0)], grain: 0, dirt: 0 }); if (CLEAN.key !== key) CLEAN = { key, r: voiceOne(o, false) }; return CLEAN.r; };
  const c = clean(); let y = c.x;
  if (g > 0.005) { const q = sameLoud(voiceOne(o, true).x, y), a = g > 0.995 ? 0 : Math.cos(g * Math.PI / 2), b = g > 0.995 ? 1 : Math.sin(g * Math.PI / 2); y = sameLoud(shape(new Float32Array(Math.max(q.length, y.length)), (_, i) => (c.x[i] || 0) * a + (q[i] || 0) * b), y); if (peakOf(y) > 0.98) toPeak(y, 0.98); }
  return { x: dirty(o.dirt > 0.005 ? y : y.slice(), o.dirt || 0), root: c.root };
}
function voiceOne(o, rug) {
  const v = VOICES[o.voice], pre = o.hit >= 0 ? Math.round(0.07 * SR) : 0, n = Math.max(SR >> 3, o.len || Math.round(o.x.length * (o.words && o.words.length === 1 ? 2 : 1.25) * (o.slow || 1))), list = o.chords.length ? o.chords : [0];
  const notes = list.map(c => chordNotes(c, o.key, o.oct + (v.oct || 0))); let at = [0];
  if (list.length > 1) at = o.words && o.words.length > 1 ? wordsAt(o, v, n) : list.map((_, i) => Math.round(i * n / list.length));
  const ch = at.map((p, i) => ({ at: p, notes: notes[i % notes.length], c: list[i % list.length] })), dry = toPeak((rug ? rough : sing)(o.x, n, ch, v), 0.9);
  let y = longer(dry, pre + dry.length); y.set(dry, pre); y.fill(0, 0, pre);
  if (o.space > 0) { const w = shape(convolve(y, roomOf(0.8 + 2.4 * o.space, 250, 5000)), s => s); toPeak(w, 0.9); y = shape(w, (s, i) => (y[i] || 0) * (1 - 0.5 * o.space) + s * o.space); }
  if (o.hit >= 0 && o.hitLevel > 0) for (const c of ch) {
    const r = upFrom((c.c % 12 + o.key) % 12, 36), h = toPeak(HITS[o.hit].f(r, chordNotes(c.c, o.key, 0)), o.hitLevel * (rug ? 1 : 0.9)), a = c.at, nx = ch[ch.indexOf(c) + 1], m = nx ? Math.min(h.length, nx.at - a) : h.length;
    if (y.length < a + m) y = longer(y, a + m); for (let i = 0; i < m; i++) y[a + i] += h[i] * (nx ? Math.min(1, (m - i) / 300) : 1);   /* (the next one cuts it) */
  }
  y = rug ? toPeak(shape(y, s => Math.tanh(s * 0.9)), 0.98) : limit(shape(toPeak(y, 1), s => s * 1.8), 0.97);   /* (as loud one way as the other, or nearly) */
  return { x: cutTail(y, Math.min(y.length, pre + dry.length)), root: upFrom((list[0] % 12 + o.key) % 12, 54) + 12 * o.oct };
}
/* the words' places once the voice is held to n samples */
function wordsAt(o, v, n) {
  const A = fitted(mouth(o.x, v.size)), nf = Math.max(2, Math.round(n / GH)), map = holdMap(A, nf);
  return o.words.map((w, i) => { if (!i) return 0; const f = w / v.size / GH; let k = map.findIndex(p => p >= f); return Math.max(0, k) * GH; });
}
