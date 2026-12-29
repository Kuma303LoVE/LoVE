/* SPDX-License-Identifier: GPL-3.0-only
 * A sound as DUST keeps it on the FM-1 (engine/sample.h): each sample goes on by itself from the two before it, along one of 16 curves, and 4 bits say how far
 * from there it is; 256 samples in 140 bytes, the two before them first. toCurves(x): its bytes (x: -1..1); ofCurves(d, n): the samples back, as the FM-1 reads
 * them. The search is tools/curves.py's: for each 32 samples the four curves that leave the least, each with the steps round the right one, the least error kept. */
const CURVE = [[0, 0], [-85, -21], [-73, -39], [-33, -20], [-9, -26], [0, 63], [33, 29], [37, 9], [41, -36], [72, -41], [81, -17], [100, -54], [114, -64], [119, -59], [127, -64], [128, -64]];
const curveBytes = n => (n >> 8) * 140 + (n & 255 ? 12 + ((n & 255) + 7 >> 3) * 4 : 0);                  /* what n samples take */
const curveMost = b => b < 0 ? 0 : Math.floor(b / 140) * 256 + (Math.max(0, b % 140 - 12) >> 2) * 8;     /* how many fit in b bytes */
function toCurves(x) {
  const N = x.length, o = new Uint8Array(curveBytes(N)), dv = new DataView(o.buffer), v = new Int32Array(N), code = new Int8Array(32), best = new Int8Array(32);
  for (let i = 0; i < N; i++) v[i] = clamp(Math.round(x[i] * 32768), -32768, 32767);
  let s1 = 0, s2 = 0;
  for (let at = 0; at < N; at += 32) {
    const g = (at >> 8) * 140, m = Math.min(32, N - at); let least = Infinity, how = 0, b1 = 0, b2 = 0;
    if (!(at & 255)) { dv.setInt16(g, s1, true); dv.setInt16(g + 2, s2, true); }
    const go = (f, k) => {                                 /* the 32 samples along curve f with the step 2^k */
      const a = CURVE[f][0], b = CURVE[f][1], r = 6 + k; let y1 = s1, y2 = s2, e = 0;
      for (let i = 0; i < m; i++) {
        const p = y1 * a + y2 * b, t = v[at + i]; let c = clamp((64 * t + 32 - p + (32 << k)) >> r, -8, 7), y = (p + (c << r)) >> 6;
        if (y > 32767 || y < -32768) { c += y > 0 ? -1 : 1; y = (p + (c << r)) >> 6; if (c < -8 || c > 7 || y > 32767 || y < -32768) return; }   /* (never past 16 bits: the FM-1 does not check) */
        e += (y - t) * (y - t); if (e >= least) return;
        y2 = y1; y1 = y; code[i] = c;
      }
      least = e; how = f << 4 | k; b1 = y1; b2 = y2; best.set(code);
    };
    const rank = CURVE.map(([a, b], f) => { let u1 = s1, u2 = s2, pk = 0; for (let i = at; i < at + m; i++) { pk = Math.max(pk, Math.abs(v[i] - (u1 * a + u2 * b >> 6))); u2 = u1; u1 = v[i]; } return [pk, f]; });
    for (const [pk, f] of rank.sort((p, q) => p[0] - q[0] || p[1] - q[1]).slice(0, 4)) {
      let k0 = 0; while (k0 < 12 && 2 * pk > 15 << k0) k0++;
      for (let k = Math.max(0, k0 - 2); k <= Math.min(12, k0 + 1); k++) go(f, k);
    }
    if (least === Infinity) go(0, 12);                     /* (no curve, the largest step: it can always follow) */
    o[g + 4 + (at >> 5 & 7)] = how; s1 = b1; s2 = b2;
    for (let i = 0; i < m; i++) o[g + 12 + ((at & 255) + i >> 1)] |= (best[i] & 15) << 4 * (i & 1);
  }
  return o;
}
function ofCurves(d, n) {
  const x = new Float32Array(n); let y1 = i16(d, 0), y2 = i16(d, 2);
  for (let i = 0; i < n; i++) {
    const g = (i >> 8) * 140, h = d[g + 4 + (i >> 5 & 7)], c = d[g + 12 + ((i & 255) >> 1)] >> 4 * (i & 1) & 15, f = CURVE[h >> 4];
    const y = (y1 * f[0] + y2 * f[1] + ((c ^ 8) - 8 << 6 + (h & 15))) >> 6; y2 = y1; y1 = y; x[i] = y / 32768;
  }
  return x;
}
