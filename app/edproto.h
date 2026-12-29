/* SPDX-License-Identifier: GPL-3.0-only
 * The editor's protocol (edproto.c): SysEx between LoVE and its web editor (web/editor.html), written for this
 * project. A frame: F0 7D 53 33 (7D: non-commercial), the command, its bytes packed 8 to 7 (LSB first), F7. Every
 * request gets an answer with the same command (0 with one byte: refused, its reason, ED_ERR_*). A firmware and its
 * editor go together: ED_PROTO goes up when a message changes, the editor takes its own only.
 *   1 INFO        -> ED_PROTO, a project saved (1, 0), the version
 *   2 SOUND t     -> t, engine, sound (i16: -1 its own, k, -k-2 k edited), name (16), each value in its units (i16 x 48);
 *                 HALO: then its voice's own ATK DEC SUS REL (a place, u32 ms or % x 1000, each)
 *   3 SET t k v   -> the same three: the track's own value k (in its units) set
 *   4 DESC e      -> e, its name (12), then each value: min (i16), max (i16), name (7), how it reads (app/engdesc.h PF_*)
 *   5 READ kind 0 off(u32) n(u16 <= 384) -> kind 0 off total(u32) crc(u32) bytes: kind 0 the project saved, 1 your
 *                 sounds, 2 the project as it is now
 *   6 WBEGIN kind 0 total(u32) / 7 WDATA off(u32) bytes / 8 WEND crc32 -> a file written: kind 0 the project (then
 *                 opened), 1 your sounds
 *   9 LOAD 0      -> 0: the project saved, opened
 *  10 PATTERN t pat(255: the one playing) first(u16) -> t pat steps(u16) bpm(u16) total(u16) first(u16) count, the notes
 *                 (tick(u16, 96 a step) len(u16) note vel cond ratchet; 60 at most), after the last its locks: count,
 *                 step param value each
 *  13 SAMPLE sub ...  your sample slots (app/pool.h): 0 the list, 1 BEGIN 2 DATA 3 END one written, 4 erased, 5 read, 6 renamed
 *  14 BANK sub ...    your 8 DX7 banks, as images (app/xbank.h): 0 the list, 1 one read, 2 begin 3 bytes 4 end one written,
 *                 6 a voice heard at once on the tracks that play it, not kept
 *  15 LIVE op a b c -> op, then all the LIVE page shows: one action first (a button, a key, a knob, the mix, a clip, a
 *                 sound..; 0: none); op 19: a PULSE sound's knobs after it
 *  16 NOTES t pat first(u16) steps(u16) n, the notes as PATTERN's -> t pat total(u16): the pattern rewritten (first 0: it is
 *                 emptied first and takes that length; its locks stay); one undo
 *  17 LOCKS t pat n, step param value each -> t pat n: the pattern's locks, all of them
 *  18 SONG first [total len(u16) entries] -> the song from `first`, written before if there are entries
 *  19 HOME [id value] -> 72 bytes, each value at its id, that one set before: 0.. the MENU's (fw/main.c HS_*), 32.. MIDI, REC, 41.. the delay's,
 *                 the reverb's, the chorus's, 53.. each track's DIST (web/src/mixer.js: which is which)
 *  20 NAMES kind first(u16) -> kind first(u16) total(u16) count, each: a number (u16), a name (13): kind 2 your sounds, 3 the kinds,
 *                 4 the clips' sounds, 5 the scenes, 6 the clips, 7 PULSE's 16 sounds, 8 + t track t's sounds, by category
 * A sound's values cross as whole numbers in their own range; the page writes each as the screen does (tests/values_test.js). */
#pragma once
#include <stdint.h>
#define ED_H0 0x7D
#define ED_H1 0x53
#define ED_H2 0x33
enum { ED_NONE, ED_INFO, ED_SOUND, ED_SET, ED_DESC, ED_READ, ED_WBEGIN, ED_WDATA, ED_WEND, ED_LOAD, ED_PATTERN, ED_SAMPLE = 13, ED_BANK, ED_LIVE,
       ED_NOTES, ED_LOCKS, ED_SONG, ED_HOME, ED_NAMES };
enum { ED_ERR_BAD = 1, ED_ERR_BUSY, ED_ERR_NONE, ED_ERR_CRC, ED_ERR_FILE, ED_ERR_FLASH, ED_ERR_FULL };   /* FULL: no room that long in the sample pool */
#define ED_PROTO 3
/* a received SysEx (F0 .. F7, n bytes): its command and its bytes unpacked into out (cap); -1 not ours */
int ed_parse(const uint8_t *sx, uint32_t n, uint8_t *out, uint32_t cap, uint32_t *len);
/* a frame of cmd and its bytes, into out (cap): its length, 0 if it does not fit */
uint32_t ed_frame(int cmd, const uint8_t *raw, uint32_t n, uint8_t *out, uint32_t cap);
/* a SysEx's bytes as USB-MIDI packets: the packet starting at byte i of sx (n bytes); the bytes it took */
int ed_usb_packet(const uint8_t *sx, uint32_t n, uint32_t i, uint8_t pk[4]);
