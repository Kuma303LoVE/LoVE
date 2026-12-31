/* The Samples page's workshop: what changes the sound in the box (files.js: SM.x, the part kept SM.a .. SM.b), at
 * 22.05 kHz, all in the page: the FM-1 only plays the result. Tools (REVERSE, KEEP, CUT...), then 24 effects, a pad each,
 * with one DOSE, one over the other, undone one by one. Sounds in, sounds out: tests/studio_test.js runs them without a page. */
const SR = 22050;
/* ---------------------------------------------------------------- the bricks */
function rng(seed = 7) { let s = seed; return () => (s = s * 16807 % 2147483647) / 1073741823.5 - 1; }   /* -1..1, the same each time */
const peakOf = x => { let p = 0; for (const v of x) { const a = v < 0 ? -v : v; if (a > p) p = a; } return p; };
function toPeak(x, p) { const k = peakOf(x); if (k > 1e-6) for (let i = 0, g = p / k; i < x.length; i++) x[i] *= g; return x; }
function longer(x, n) { const y = new Float32Array(Math.max(0, Math.round(n))); y.set(x.length > y.length ? x.subarray(0, y.length) : x); return y; }
function fadeEnds(x, a, b) { a = Math.min(a, x.length >> 1); b = Math.min(b, x.length >> 1); for (let i = 0; i < a; i++) x[i] *= i / a; for (let i = 0; i < b; i++) x[x.length - 1 - i] *= i / b; return x; }
/* a two-pole filter, its cutoff a number or a function of the sample: kind 'lp' 'hp' 'bp' (state variable: safe while it moves) */
function filt(x, kind, hz, q = 0.707) {
  const y = new Float32Array(x.length), move = typeof hz === 'function'; let s1 = 0, s2 = 0, g = 0, k = 1 / q, d = 0;
  for (let i = 0; i < x.length; i++) {
    if (!i || (move && !(i & 15))) { g = Math.tan(Math.PI * Math.min(move ? hz(i) : hz, SR * 0.49) / SR); d = 1 / (1 + g * (g + k)); }
    const hp = (x[i] - (g + k) * s1 - s2) * d, bp = g * hp + s1, lp = g * bp + s2; s1 = g * hp + bp; s2 = g * bp + lp;
    y[i] = kind === 'lp' ? lp : kind === 'hp' ? hp : bp * k;
  }
  return y;
}
const at = (x, p) => { const i = Math.floor(p), f = p - i; return i < 0 || i >= x.length ? 0 : x[i] * (1 - f) + (i + 1 < x.length ? x[i + 1] : 0) * f; };
/* read at another speed (above 1: higher and shorter), what would fold back taken out first */
function speed(x, r) { if (r > 1.01) x = filt(filt(x, 'lp', SR * 0.45 / r), 'lp', SR * 0.45 / r); const y = new Float32Array(Math.max(1, Math.floor(x.length / r))); for (let i = 0; i < y.length; i++) y[i] = at(x, i * r); return y; }
function fft(re, im, inv) {
  const n = re.length;
  for (let i = 1, j = 0; i < n; i++) { let b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) { let t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; } }
  for (let l = 2; l <= n; l <<= 1) {
    const h = l >> 1, c = new Float64Array(h), s = new Float64Array(h), w = (inv ? 2 : -2) * Math.PI / l; for (let k = 0; k < h; k++) { c[k] = Math.cos(w * k); s[k] = Math.sin(w * k); }
    for (let i = 0; i < n; i += l) for (let k = 0; k < h; k++) { const a = i + k, b = a + h, tr = re[b] * c[k] - im[b] * s[k], ti = re[b] * s[k] + im[b] * c[k]; re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti; }
  }
}
function convolve(x, h) {
  const len = x.length + h.length - 1; let n = 1; while (n < len) n <<= 1;
  const a = new Float64Array(n), b = new Float64Array(n); a.set(x); b.set(h); fft(a, b, false);   /* (two real sounds in one transform) */
  const re = new Float64Array(n), im = new Float64Array(n);
  for (let k = 0; k < n; k++) { const j = (n - k) & (n - 1), xr = (a[k] + a[j]) / 2, xi = (b[k] - b[j]) / 2, hr = (b[k] + b[j]) / 2, hi = (a[j] - a[k]) / 2; re[k] = xr * hr - xi * hi; im[k] = xr * hi + xi * hr; }
  fft(re, im, true); const y = new Float32Array(len); for (let i = 0; i < len; i++) y[i] = re[i] / n; return y;
}
/* a room as its echo: noise dying in `sec`, between lo and hi Hz, of energy 1 */
function roomOf(sec, lo, hi, pre = 0) {
  const n = Math.round(sec * SR), r = rng(11); let h = new Float32Array(n); for (let i = 0; i < n; i++) h[i] = r() * Math.exp(-6.9 * i / n) * Math.min(1, i / 60);
  h = filt(filt(h, 'hp', lo), 'lp', hi); let e = 0; for (const v of h) e += v * v; e = 1 / Math.sqrt(e); const y = new Float32Array(n + pre); for (let i = 0; i < n; i++) y[pre + i] = h[i] * e; return y;
}
/* the dry sound and its echo, `wet` 0..1: the echo's end left to ring */
function inRoom(x, h, wet) { const w = convolve(x, h), y = new Float32Array(w.length); const k = peakOf(x) / (peakOf(w) || 1); for (let i = 0; i < y.length; i++) y[i] = (i < x.length ? x[i] * (1 - wet * 0.5) : 0) + w[i] * k * wet; return cutTail(y, x.length); }
function cutTail(y, least) { const p = peakOf(y) * 0.004; let n = y.length; while (n > least && Math.abs(y[n - 1]) < p) n--; const z = y.slice(0, n); return n > least ? fadeEnds(z, 0, Math.min(2000, n - least)) : z; }
/* longer, the same pitch: grains laid over one another where they agree best */
function stretch(x, k) {
  const W = 1024, H = 256, S = 200, n = Math.round(x.length * k), y = new Float32Array(n + W), g = new Float32Array(n + W); let last = 0;
  for (let o = 0; o < n; o += H) {
    let p = Math.round(o / k), best = p, bv = -Infinity;
    if (o) for (let d = -S; d <= S; d += 4) { const q = p + d; if (q < 0) continue; let c = 0; for (let i = 0; i < W - H; i += 8) c += (x[q + i] || 0) * (x[last + H + i] || 0); if (c > bv) { bv = c; best = q; } }
    last = best; for (let i = 0; i < W; i++) { const w = 0.5 - 0.5 * Math.cos(2 * Math.PI * (i + 0.5) / W); y[o + i] += (x[best + i] || 0) * w; g[o + i] += w; }
  }
  for (let i = 0; i < y.length; i++) y[i] /= Math.max(g[i], 0.05);
  return y.slice(0, n);
}
const shape = (x, f) => { const y = new Float32Array(x.length); for (let i = 0; i < y.length; i++) y[i] = f(x[i], i); return y; };
const mixOf = (x, y, w) => { const z = new Float32Array(Math.max(x.length, y.length)); for (let i = 0; i < z.length; i++) z[i] = (x[i] || 0) * (1 - w) + (y[i] || 0) * w; return z; };
const crush = (x, bits, hz) => { const q = 2 ** (bits - 1), st = hz / SR; let ph = 1, v = 0; return shape(x, s => { ph += st; if (ph >= 1) { ph -= 1; v = Math.round(s * q) / q; } return v; }); };
const wow = (x, depth, hz) => shape(x, (v, i) => at(x, i - depth * (1.02 + Math.sin(2 * Math.PI * hz * i / SR) * 0.8 + Math.sin(2 * Math.PI * hz * 7.3 * i / SR) * 0.12)));
const unit = x => { const p = peakOf(x) || 1; return shape(x, v => v / p); };
/* the note values that fit the tempo, in samples */
const beatN = (bpm, b) => Math.max(64, Math.round(b * 60 / bpm * SR));
/* ---------------------------------------------------------------- the 24 effects: f(the part, the dose 0..1, the tempo) -> the part changed.
 * tail: it rings over what follows (else what follows moves). Each is given back at the part's own peak */
const FXS = [
  /* GRAIN */
  { n: 'CRUNCH', d: 0.5, f: (x, a) => { const p = unit(x); return filt(crush(shape(p, v => Math.tanh(v * (1 + 5 * a))), 12 - 4 * a, SR * (0.95 - 0.5 * a)), 'lp', 9500 - 3500 * a); } },
  { n: 'CRUSH', d: 0.5, f: (x, a) => crush(unit(x), 8 - 5 * a, 11025 * 2 ** (-3 * a)) },
  { n: 'TAPE', d: 0.5, f: (x, a) => { const r = rng(3), w = wow(unit(x), 10 + 60 * a, 0.9); return filt(shape(w, v => Math.tanh(v * (1.2 + 2 * a)) + r() * 0.004 * a), 'lp', 9000 - 5500 * a); } },
  { n: 'VINYL', d: 0.5, f: (x, a) => { const r = rng(5), w = wow(filt(filt(unit(x), 'hp', 60 + 200 * a), 'lp', 10000 - 5500 * a), 6 + 30 * a, 0.55); let c = 0; return shape(w, v => { const q = r(); if (q > 1 - 0.0012 * (0.3 + a)) c = r() * (0.1 + 0.25 * a); c *= 0.75; return v + c + r() * 0.006 * a; }); } },
  { n: 'RADIO', d: 0.5, f: (x, a) => { const b = unit(filt(filt(filt(x, 'hp', 250 + 450 * a), 'hp', 250 + 350 * a), 'lp', 4500 - 2200 * a)); return filt(shape(b, v => Math.max(-0.6, Math.min(0.6, v * (1.5 + 3 * a)))), 'lp', 5000 - 1500 * a); } },
  { n: 'FAT', d: 0.5, f: (x, a) => { const u = unit(x), lo = filt(u, 'lp', 160), sub = unit(filt(shape(lo, v => Math.tanh(v * 4)), 'lp', 220)), k = Math.min(1, peakOf(lo) * 2); return shape(u, (v, i) => Math.tanh((v + sub[i] * k * a * 0.9) * (1 + 2.2 * a))); } },
  { n: 'BURN', d: 0.5, f: (x, a) => { const u = filt(unit(x), 'hp', 70); return filt(shape(u, v => Math.sin(Math.tanh(v * (3 + 14 * a)) * Math.PI * (0.5 + 0.45 * a))), 'lp', 8000 - 3000 * a); } },
  { n: 'RING', d: 0.35, f: (x, a) => { const w = 2 * Math.PI * 40 * 2 ** (5.5 * a) / SR; return shape(x, (v, i) => v * Math.sin(w * i)); } },
  /* TIME */
  { n: 'STUTTER', d: 0.5, cut: 1, f: (x, a, bpm) => { const s = Math.min(x.length, beatN(bpm, [0.5, 1 / 3, 0.25, 1 / 6, 0.125, 0.0625][Math.min(5, Math.floor(a * 6))])), g = fadeEnds(x.slice(0, s), 30, 60); return shape(x, (v, i) => g[i % s]); } },
  { n: 'GATE', d: 0.7, f: (x, a, bpm) => { const s = beatN(bpm, 0.25), on = s * 0.5; let g = 1; return shape(x, (v, i) => { const t = i % s < on ? 1 : 1 - a; g += (t - g) * 0.02; return v * g; }); } },
  { n: 'CHOP', d: 0.5, cut: 1, f: (x, a, bpm) => { const s = Math.min(beatN(bpm, 0.25), Math.max(256, x.length >> 2)), m = Math.max(1, Math.floor(x.length / s)), r = rng(1 + Math.round(a * 40)), y = x.slice(); for (let k = 0; k < m; k++) { const z = fadeEnds(x.slice(Math.floor((r() + 1) / 2 * m * 0.999) * s).slice(0, s), 40, 60); if (r() > 0.6) z.reverse(); y.set(z, k * s); } return y; } },
  { n: 'STOP', d: 0.5, cut: 1, f: (x, a) => { const s = Math.min(x.length, Math.round(SR * (0.15 + 1.6 * a))), n0 = x.length - s, y = longer(x, n0 + 2 * s); for (let i = 0; i < 2 * s; i++) { const t = i / (2 * s); y[n0 + i] = at(x, n0 + 2 * s * (t - t * t / 2)) * (1 - t ** 4); } return y; } },   /* (its speed falls to nothing: twice the time) */
  { n: 'SLOW', d: 1, cut: 1, step: a => '-' + Math.max(1, Math.round(a * 12)) + ' st', f: (x, a) => speed(x, 2 ** (-Math.max(1, Math.round(a * 12)) / 12)) },
  { n: 'FAST', d: 1, cut: 1, step: a => '+' + Math.max(1, Math.round(a * 12)) + ' st', f: (x, a) => speed(x, 2 ** (Math.max(1, Math.round(a * 12)) / 12)) },
  { n: 'STRETCH', d: 0.33, cut: 1, step: a => '×' + (1 + 3 * a).toFixed(1), f: (x, a) => stretch(x, 1 + 3 * a) },
  { n: 'FREEZE', d: 0.4, cut: 1, step: a => (1 + 5 * a).toFixed(1) + ' s', f: (x, a) => { const n = Math.round(SR * (1 + 5 * a)), W = 4096, y = new Float32Array(n + W), r = rng(9), span = Math.max(1, Math.min(x.length - W, SR * 0.25)), src = x.length < W ? longer(x, W) : x;   /* (the first quarter second of the part, held) */
    for (let o = 0; o < n; o += W >> 3) { const p = Math.floor((r() + 1) / 2 * Math.max(0, span)); for (let i = 0; i < W; i++) y[o + i] += src[p + i] * (0.5 - 0.5 * Math.cos(2 * Math.PI * i / W)); }
    return fadeEnds(y.slice(0, n), 200, SR * 0.3); } },
  /* SPACE */
  { n: 'ROOM', d: 0.4, tail: 1, f: (x, a) => inRoom(x, roomOf(0.25 + 0.7 * a, 180, 6500), 0.2 + 0.6 * a) },
  { n: 'HALL', d: 0.5, tail: 1, f: (x, a) => inRoom(x, roomOf(1.2 + 3 * a, 220, 5000, 300), 0.3 + 0.6 * a) },
  { n: 'SHIMMER', d: 0.5, tail: 1, f: (x, a) => { const w = convolve(x, roomOf(1.5 + 2.5 * a, 300, 6000)), up = stretch(speed(w, 2), 2), s = mixOf(w, longer(up, w.length), 0.6); toPeak(s, peakOf(x)); return cutTail(shape(s, (v, i) => (x[i] || 0) * (1 - a * 0.5) + v * (0.3 + 0.6 * a)), x.length); } },
  { n: 'DUB', d: 0.5, tail: 1, f: (x, a, bpm) => { const s = beatN(bpm, 0.75), fb = 0.3 + 0.5 * a, m = Math.min(12, Math.ceil(Math.log(0.01) / Math.log(fb))); let e = unit(x); const p = peakOf(x), y = longer(x, x.length + s * m); for (let k = 1; k <= m; k++) { e = filt(filt(shape(e, v => Math.tanh(v * 1.1)), 'lp', 3800), 'hp', 180); const g = p * fb ** k; for (let i = 0; i < e.length; i++) y[s * k + i] += e[i] * g; } return cutTail(y, x.length); } },
  { n: 'CHORUS', d: 0.5, f: (x, a) => shape(x, (v, i) => { let s = v; for (let k = 0; k < 3; k++) s += at(x, i - 200 - 90 * k - (15 + 50 * a) * Math.sin(2 * Math.PI * ((0.35 + 0.17 * k) * i / SR + k / 3))) * (0.3 + 0.6 * a); return s; }) },
  { n: 'SWELL', d: 0.5, cut: 1, f: (x, a) => { const s = Math.round(SR * (0.4 + 1.6 * a)), h = x.slice(0, Math.min(x.length, SR >> 1)).reverse(), w = longer(convolve(h, roomOf(s / SR, 200, 5500)), s + h.length).reverse(); toPeak(w, peakOf(x) * 0.7); const y = longer(w, s + x.length); for (let i = 0; i < x.length; i++) y[s + i] = x[i] + (i < h.length ? w[s + i] * (1 - i / h.length) * 0.5 : 0); return fadeEnds(y, 400, 0); } },   /* (its echo, backwards, before it) */
  { n: 'RISE', d: 0.6, f: (x, a) => filt(filt(x, 'lp', i => 9500 * 2 ** ((i / x.length - 1) * (2 + 5 * a)), 1.2), 'hp', 30) },
  { n: 'FALL', d: 0.6, f: (x, a) => filt(filt(x, 'lp', i => 9500 * 2 ** (-i / x.length * (2 + 5 * a)), 1.2), 'hp', 30) },
];
const FXROWS = [['fxGrain', 0], ['fxTime', 8], ['fxSpace', 16]];
/* the part a..b of x through an effect -> { x, b }: the sound whole, where the part ends now. No click at its two ends */
function fxOn(x, a, b, fx, dose, bpm) {
  const part = x.slice(a, b), p = peakOf(part); let y = fx.f(part, dose, bpm); if (!(p > 1e-6)) return { x: fx.cut ? joined(x, a, b, y) : x.slice(), b: fx.cut ? a + y.length : b };
  y = toPeak(filt(y, 'hp', 12), p);
  if (fx.cut) return { x: joined(x, a, b, y), b: a + y.length };
  const z = longer(x, Math.max(x.length, a + y.length)), J = Math.min(64, part.length >> 2);
  for (let i = 0; i < y.length; i++) { const k = a + i, o = i < part.length ? part[i] : 0, inn = a && i < J ? i / J : 1;
    if (i < part.length) { const out = !fx.tail && b < x.length && i >= part.length - J ? (part.length - i) / J : 1, w = Math.min(inn, out); z[k] = o * (1 - w) + y[i] * w; } else z[k] += y[i]; }
  let q = 0; for (const v of z) q = Math.max(q, Math.abs(v)); if (q > 0.99) for (let i = 0; i < z.length; i++) z[i] *= 0.98 / q;
  return { x: z, b: b >= x.length ? z.length : b };
}
function joined(x, a, b, y) { y = y.slice(); fadeEnds(y, a ? 32 : 0, b < x.length ? 32 : 0); const z = new Float32Array(a + y.length + x.length - b); z.set(x.subarray(0, a)); z.set(y, a); z.set(x.subarray(b), a + y.length); return z; }
/* ---------------------------------------------------------------- the tools, on the part too -> the same */
const TOOLS = [
  ['REVERSE', (x, a, b) => { const z = x.slice(); z.subarray(a, b).reverse(); return { x: z, a, b }; }],
  ['KEEP PART', (x, a, b) => ({ x: x.slice(a, b), a: 0, b: b - a })],
  ['CUT PART', (x, a, b) => b - a >= x.length - 64 ? null : { x: joined(x, a, b, new Float32Array(0)), a: 0, b: x.length - (b - a) }],
  ['TRIM', x => { const p = peakOf(x) * 0.01; let i = 0, j = x.length; while (i < j && Math.abs(x[i]) < p) i++; while (j > i && Math.abs(x[j - 1]) < p) j--; i = Math.max(0, i - 40); j = Math.min(x.length, j + 400); return j - i < 64 ? null : { x: x.slice(i, j), a: 0, b: j - i }; }],
  ['FADE IN', (x, a, b) => { const z = x.slice(); fadeRamp(z, a, b, 0); return { x: z, a, b }; }],
  ['FADE OUT', (x, a, b) => { const z = x.slice(); fadeRamp(z, a, b, 1); return { x: z, a, b }; }],
  ['LOUDER', (x, a, b) => { const z = x.slice(), p = peakOf(z.subarray(a, b)) || 1; for (let i = a; i < b; i++) z[i] = Math.tanh(z[i] / p * 1.6) / Math.tanh(1.6) * 0.98; return { x: z, a, b }; }],
];
function fadeRamp(z, a, b, out) { const n = b - a; for (let i = 0; i < n; i++) { const t = out ? 1 - i / n : i / n; z[a + i] *= t * t * (3 - 2 * t); } }
