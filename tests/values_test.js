/* SPDX-License-Identifier: GPL-3.0-only
 * The web editor writes every value as the FM-1's screen does: each one of each engine, at every place of its range, its locks, and PULSE's
 * knobs for each MODEL, held against the firmware's own words (the twin's `values`).   node tests/values_test.js web/editor.html LOG */
const fs = require('fs');
const h = fs.readFileSync(process.argv[2], 'utf8'), log = fs.readFileSync(process.argv[3], 'utf8').split('\n');
const js = h.slice(h.indexOf('<script>') + 8, h.lastIndexOf('</script>'));
const X = new Function('document', 'navigator', 'window', js + '\n;return { ED, getSound, valText, lockText, dkText, set ask(f) { ask = f; } };')({ body: {}, getElementById: () => ({}) }, { language: 'en' }, { addEventListener() {} });   /* (nothing drawn) */
const FMT = ['NUM', 'PCT', 'BI', 'TIME', 'HZ', 'CUT', 'SEMI', 'DB', 'LVL', 'LIST8', 'LIST', 'ALG', 'VOICE', 'SLOT'];
let n = 0, fails = 0; const seen = new Set();
const same = (what, page, fm1) => { n++; if (page === fm1) return; if (fails++ < 12) console.log(`FAIL ${what}: the page says "${page}", the FM-1 "${fm1}"`); };
(async () => {
  let desc = null, s = null;
  for (const line of log) {
    const [head, ...text] = line.split('|'), a = head.trim().split(/\s+/), num = a.slice(1).map(Number);
    if (a[0] === '@D') desc = Uint8Array.from(num);
    else if (a[0] === '@S') { const b = Uint8Array.from(num); X.ask = async cmd => cmd === X.ED.DESC ? desc : b; s = await X.getSound(b[0]); }
    else if (a[0] === '@V') {                               /* value k, the INSERT's TYPE, the LFO's SYNC, the envelope's: from its lowest to its highest */
      const [k, type, lsync, esync] = num, d = s.d.p[k]; s.v[36] = type; s.v[24] = lsync; s.v[27] = esync; seen.add(FMT[d.fmt]);
      if (text.length !== d.max - d.min + 1) same(`${s.d.name} ${d.name}, its range`, String(d.max - d.min + 1), String(text.length));
      text.forEach((t, i) => same(`${s.d.name} ${d.name} (${k}) at ${d.min + i}`, X.valText(s, k, d.min + i), t)); s.v[36] = 1; s.v[24] = s.v[27] = 0;
    } else if (a[0] === '@L') text.forEach((t, i) => same(`${s.d.name}, a lock on ${num[0]} at ${i}`, X.lockText(s, num[0], i), t));
    else if (a[0] === '@K') { const [model, f, max] = num, min = f === 16 || f === 18 ? -64 : 0; text.forEach((t, i) => same(`PULSE's MODEL ${model}, knob ${f} at ${min + i}`, X.dkText(model, f, min + i, max), t)); }
  }
  if (n < 20000 || seen.size < 12) { console.log(`FAIL only ${n} values compared, ${seen.size} ways to read them`); fails++; }
  console.log(`values: ${n} compared with the FM-1's own words, ${fails} differ`); process.exit(fails ? 1 : 0);
})();
