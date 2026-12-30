/* SPDX-License-Identifier: GPL-3.0-only
 * The .fwsc (tools/mkfwsc.js) read back by a reader of its own, as the hosts and the fm1-emu emulator read one: the application is
 * the one given, to the byte; the boot area holds the chip key's record and app_dir_head, and nothing that could pass for a
 * bootloader (a unit given it would not start: every host must go on refusing to write it).
 *   node tests/fwsc_test.js [fw.area]      (none: a made-up one) */
const fs = require('fs'), os = require('os'), path = require('path'), { execFileSync } = require('child_process');
const KEY = 0x980F, tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'fwsc-'));
let fails = 0;
const check = (ok, what) => { if (!ok) { fails++; console.log('FAILED: ' + what); } };
const crc = b => { let c = 0; for (const x of b) { c ^= x << 8; for (let i = 0; i < 8; i++) c = (c & 0x8000 ? c << 1 ^ 0x1021 : c << 1) & 0xFFFF; } return c; };
const dec = (b, key = 0xFFFF) => { let k = key; return Buffer.from(b.map(x => { const y = x ^ k & 255; k = (k & 0x8000 ? k << 1 ^ 0x1021 : k << 1) & 0xFFFF; return y; })); };
const lines = (b, key) => Buffer.concat(Array.from({ length: Math.ceil(b.length / 32) }, (_, i) => dec(b.subarray(i * 32, i * 32 + 32), key ^ i * 8 & 0xFFFF)));
const rec = r => ({ ok: crc(r.subarray(2)) === r.readUInt16LE(0), crc: r.readUInt16LE(2), at: r.readUInt32LE(4), len: r.readUInt32LE(8), attr: r[12],
  last: r.readUInt16LE(14) !== 0, name: r.toString('latin1', 16).split('\0')[0] });
const keyOf = c => { let s = 0, k = 0; for (let i = 0; i < 16; i++) s += c[i]; s &= 255; s = s >= 0xE0 ? 0xAA : s <= 0x10 ? 0x55 : s;
  for (let i = 0; i < 16; i++) if ((c[16 + i] ^ c[15 - i]) < s) k |= 1 << i; return k; };

let areaFile = process.argv[2];
if (!areaFile) {          /* an area as tools/mkfw.py makes one, as far as the package looks: its first record valid */
  const a = Buffer.from(Array.from({ length: 0x5123 }, (_, i) => i * 7 + (i >> 8) & 255));
  a.writeUInt16LE(crc(a.subarray(2, 32)), 0);
  fs.writeFileSync(areaFile = path.join(tmp, 'fw.area'), a);
}
const area = fs.readFileSync(areaFile), out = path.join(tmp, 'out.fwsc');
execFileSync(process.execPath, [path.join(__dirname, '../tools/mkfwsc.js'), areaFile, out]);
const f = fs.readFileSync(out);
let n = 0; while (n < 20 || f[n * 48 + 47] === 0x7D) n++;
check(n === 20, '20 marked blocks');
const img = Buffer.concat([...Array.from({ length: n }, (_, i) => f.subarray(i * 48, i * 48 + 47)), f.subarray(n * 48)]);
const h = dec(img.subarray(0, 64)), list = img.subarray(64, 144), e = dec(list);
check(crc(h.subarray(2)) === h.readUInt16LE(0), 'the header\'s CRC');
check(h.readUInt32LE(4) === img.length && f.length === img.length + 20, 'the sizes');
check(h.readUInt16LE(8) === 1 && crc(list) === h.readUInt16LE(2), 'one entry, its CRC');
const at = e.readUInt32LE(8), size = e.readUInt32LE(12), flash = img.subarray(at, at + size);
check(e.readUInt16LE(0) === 0 && at + size === img.length && crc(flash) === e.readUInt16LE(4), 'flash.bin and its CRC');

/* the application */
const app = flash.subarray(0x4000);
check(Buffer.compare(lines(app.subarray(0, area.length + 31 & ~31), KEY).subarray(0, area.length), area) === 0, 'the application is the one given');
check(app.subarray(area.length).every(b => b === 0xFF), 'blank after it');

/* the boot area */
check(flash.subarray(0, 32).every(b => b === 0xFF), 'NO flash header (else a host could take this for a boot area to write)');
const recs = []; for (let o = 32; o < 0x4000; o += 32) { const r = rec(dec(flash.subarray(o, o + 32))); recs.push(r); if (r.last || !r.ok) break; }
check(recs.every(r => r.ok) && recs.map(r => r.name).join() === 'isd_config.ini,app_dir_head', 'its two records, no uboot.boot: ' + recs.map(r => r.name));
const [cfg, dir] = recs, config = flash.subarray(cfg.at, cfg.at + cfg.len);
check(cfg.at >= 32 + 32 * recs.length && cfg.at + cfg.len <= 0x4000 && cfg.len === 34, 'the configuration, the key\'s record alone, after the records');
check(crc(config) === cfg.crc && crc(config.subarray(0, 32)) === config.readUInt16LE(32) && keyOf(config) === KEY, 'the chip key in it');
check(dir && dir.at === 0x4000 && dir.attr === 0x81, 'where the application begins');
check(flash.subarray(cfg.at + cfg.len, 0x4000).every(b => b === 0xFF), 'the rest of the boot area is blank');

fs.rmSync(tmp, { recursive: true });
console.log(fails ? fails + ' FAILED' : `fwsc_test: OK (${size} bytes of flash.bin, application ${area.length})`);
process.exit(fails ? 1 : 0);
