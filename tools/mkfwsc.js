/* SPDX-License-Identifier: GPL-3.0-only
 * LoVE as a .fwsc package, for M-Flasher's "Install firmware (.fwsc)" in USB download mode (it keeps the unit's boot
 * area, m-bootloader, and erases nothing outside the package). The package the installer page serves to
 * m-bootloader's MIDI MODE (web/fwpkg.js buildPackage: header, one entry, flash.bin with LoVE's area at 0x4000,
 * encrypted with the chip key), with the identity marks M-VAVE's packages carry (m-bootloader docs/SPEC.md 5.6):
 * byte 47 of each of the first 20 blocks of 48 bytes is inserted, (identity char + i + 1) & 255, then 0x7D.
 * The key: 0x980F, every known FM-1's (SPEC 3.5); a unit with another one: M-Flasher's key check refuses it.
 * The boot area (flash.bin's first 0x4000 bytes) is never ours to write: it holds the unit's own bootloader. It stays blank, but
 * for the two records a reader of packages looks for (the fm1-emu emulator refuses one without them): isd_config.ini, the chip
 * key's record alone, and app_dir_head, where the application begins. The flash header at 0 is left blank ON PURPOSE: with none,
 * M-Flasher sees no boot area here and refuses to put it on a unit ("stock bootloader from .fwsc"), and M-VAVE's own firmware
 * refuses the package (SPEC 11.7). Never add it, nor an uboot.boot: a unit given this boot area would not start.
 *   node tools/mkfwsc.js build/fw/fw.area OUT.fwsc [IDENTITY] */
const fs = require('fs');
const { crc16, enc, buildPackage, checkPackage } = require('../web/fwpkg.js');
const [areaFile, out, ident = 'FM-1_015'] = process.argv.slice(2);
const KEY = 0x980F, BLOCKS = 20;
const area = fs.readFileSync(areaFile);
const p = buildPackage(area, KEY, null);
bootRecords(p, KEY);
const bad = checkPackage(p, KEY); if (bad) { console.error('package check: ' + bad); process.exit(1); }
const img = p.pkg;
/* the two records, in a package made by buildPackage, and its three CRCs again (flash.bin's, the list's, the header's) */
function bootRecords(p, key) {
  const put16 = (a, i, v) => { a[i] = v & 255; a[i + 1] = v >> 8 & 255; };
  const put32 = (a, i, v) => { put16(a, i, v & 0xFFFF); put16(a, i + 2, v >>> 16); };
  const flash = p.pkg.subarray(p.flashAt, p.flashAt + p.size), APP = 0x4000, CONFIG = 0x60;
  /* the key's record (SPEC 5.3): 16 bytes whose sum (0) counts as 0x55, then bit i of the key = (byte 16+i ^ byte 15-i) < 0x55 */
  const config = new Uint8Array(34);
  config.fill(0x20, 0, 16);
  for (let i = 0; i < 16; i++) config[16 + i] = config[15 - i] ^ (key >> i & 1 ? 0 : 0xFF);
  put16(config, 32, crc16(config.subarray(0, 32)));
  flash.set(config, CONFIG);
  /* a record (SPEC 5.2): its CRC, its file's, address, length, attribute, last of the list, name; each ENC FFFF */
  const record = (at, dataCrc, addr, len, attr, last, name) => {
    const r = new Uint8Array(32).fill(0xFF);
    put16(r, 2, dataCrc); put32(r, 4, addr); put32(r, 8, len); r[12] = attr; put16(r, 14, last ? 0xFFFF : 0);
    for (let i = 0; i < name.length; i++) r[16 + i] = name.charCodeAt(i);
    if (name.length < 16) r[16 + name.length] = 0;
    put16(r, 0, crc16(r.subarray(2)));
    enc(r, 0, 32, 0xFFFF);
    flash.set(r, at);
  };
  record(0x20, crc16(config), CONFIG, config.length, 0x02, false, 'isd_config.ini');
  record(0x40, 0xFFFF, APP, 0xFFFFFFFF, 0x81, true, 'app_dir_head');
  const e = p.pkg.slice(0x40, 0x90); enc(e, 0, 80, 0xFFFF); put16(e, 4, crc16(flash)); enc(e, 0, 80, 0xFFFF); p.pkg.set(e, 0x40);
  const h = p.pkg.slice(0, 64); enc(h, 0, 64, 0xFFFF); put16(h, 2, crc16(e)); put16(h, 0, crc16(h.subarray(2))); enc(h, 0, 64, 0xFFFF); p.pkg.set(h, 0);
}
/* the marks: 47 bytes of the image, then the mark, 20 times; then the rest as it is */
const parts = [];
for (let i = 0; i < BLOCKS; i++) {
  parts.push(img.subarray(i * 47, (i + 1) * 47));
  parts.push(Uint8Array.of(i < ident.length ? (ident.charCodeAt(i) + i + 1) & 255 : 0x7D));
}
parts.push(img.subarray(BLOCKS * 47));
const fwsc = Buffer.concat(parts.map(x => Buffer.from(x)));
/* read back as SPEC 5.6 says a host does: the marks off (at least 20 blocks, on while the next mark is 7D), the
 * identity from them, then the header, the list, flash.bin and its CRC, LoVE's first record under the key */
function unwrap(f) {
  const kept = [], marks = []; let i = 0;
  for (; ; i++) { if (i >= BLOCKS && f[i * 48 + 47] !== 0x7D) break; kept.push(f.subarray(i * 48, i * 48 + 47)); marks.push(f[i * 48 + 47]); }
  let id = ''; for (let j = 0; j < marks.length && marks[j] !== 0x7D; j++) id += String.fromCharCode((marks[j] - j - 1) & 255);
  return { id, img: Buffer.concat([...kept.map(x => Buffer.from(x)), Buffer.from(f.subarray(i * 48))]) };
}
const u = unwrap(fwsc);
const ok = u.id === ident && Buffer.compare(u.img, Buffer.from(img)) === 0 && !checkPackage({ pkg: Uint8Array.from(u.img) }, KEY);   /* (a copy: a Buffer's slice is a view, and the check decrypts in place) */
const h = Uint8Array.from(u.img.subarray(0, 64)); enc(h, 0, 64, 0xFFFF);
const e = Uint8Array.from(u.img.subarray(64, 144)); enc(e, 0, 80, 0xFFFF);
const size = (e[12] | e[13] << 8 | e[14] << 16 | e[15] << 24) >>> 0;
if (!ok || size > 0x70000) { console.error('the .fwsc does not read back'); process.exit(1); }
fs.writeFileSync(out, fwsc);
console.log(`${out}: ${fwsc.length} bytes, identity ${u.id}, flash.bin ${size} bytes (flash 0x0..0x${size.toString(16)}, LoVE at 0x4000, `
  + `boot area left to the unit: no bootloader, no flash header), list CRC ${(h[2] | h[3] << 8).toString(16).toUpperCase()}, key 0x${KEY.toString(16).toUpperCase()}`);
