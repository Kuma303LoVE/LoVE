/* SPDX-License-Identifier: GPL-3.0-only
 * LoVE, a groovebox for the M-VAVE FM-1 (a fork of SLOOP 3: README, Credits): float sound on two cores, a sequencer of 128
 * steps, undo, a screen drawn in vectors.
 *
 * 4 tracks, one instrument each: 1 DUST (the sampler: SAMPLE, SLICE, KIT), 2 HALO (pads: FM6, DX7), 3 ACID (the
 * 303), 4 PULSE (the drums, one sound per white key). ALGORITHM picks the track, HOME > PRESETS its sound.
 * A button TAPPED opens its pages, in families: PRESETS goes from page to page, SELECT from family to family; HELD it opens its layer: the 16
 * white keys become 16 tiles on the screen (rows of four) and KNOB 1-4 the four dials. A layer held and HOME
 * tapped: the layer stays open (LOCK), both hands free; any other button lets it go.
 * Every button, its pages, what KNOB 1-4 do on each and what it does held: docs/manual/controls.py (the manual's map).
 * REC: tapped, on / off when let go; held 2 s, the track's clip cleared. Stopped, it arms: your first note starts the loop
 * (step 1); on an empty project, a free take: play, then REC on the "1" after your last bar (1, 2 or 4 bars, the tempo found).
 * The project saves itself (stopped, after 2.5 s without a touch, at most every 20 s), in flash, safe from a power
 * cut; HOME held: the project (one, guaranteed to fit at its fullest): OPEN, NEW, SAVE.
 * MIDI (app/midi.h): USB (class compliant, "LoVE FM-1") in and out, the TRS jack in; notes on the track of their
 * channel, the controllers, the clock in and out; USB audio out (the FM-1 as a sound card); the web editor (app/edproto.h).
 * At power-on: OCT- held, RESCUE (PLAY an empty project, REC the chip's download mode); OCT- and OCT+, the calibration;
 * PLAY, m-bootloader's menu (its MIDI MODE: the installer). The firmware never returns. */
#include "../hal/fm1/fm1.h"
#include "../hal/fm1/board.h"
#include "../hal/fm1/audio.h"
#include "../hal/fm1/cpu1.h"
#include "../hal/fm1/sys.h"
#include "../hal/fm1/adc.h"
#include "../hal/fm1/panel.h"
#include "../engine/engine.h"
#include "../engine/sample.h"
#include "../engine/slice.h"
#include "../engine/fm6.h"
#include "../engine/fastmath.h"
#include "../seq/seq.h"
#include "../hal/fm1/flash.h"
#include "../app/store.h"
#include "../app/love_pads.h"
#include "../app/project.h"
#include "../app/ui.h"
#include "../app/gfx.h"
#include "../app/vis.h"
#include "../app/presets.h"
#include "../app/harmony.h"
#include "../app/engdesc.h"
#include "../app/pool.h"
#include "../app/starter.h"
#include "../app/charte.h"
#include "../app/midi.h"
#include "../app/edproto.h"
#include "../app/psound.h"
#include "../app/usersnd.h"
#include "../app/xbank.h"
#include "../hal/fm1/usb.h"
#include "../hal/fm1/uart.h"
#include "../hal/fm1/irq.h"

#define VERSION "0.9 B6.9"                     /* (0.9 then the beta, as shipped; 1.0 after the FM-1 test) */
#ifndef BUILD
#define BUILD "TEST"                           /* (fw/build.sh: four letters worked out from the sources: other sources, another build; the same, the same) */
#endif
/* COLD: a function of the interface, run from the flash window (fw/ram.ld .xtext); never called while the window is
 * off (a save's flash work: fw/main.c's loop runs only the sound, the panel and the flash then) */
#ifdef HOST
#define COLD __attribute__((section("tw_xt")))                   /* (the twin sees a call to one with the window off) */
#else
#define COLD __attribute__((section(".xtext.main"), minsize))   /* (the smallest code: the room before the sample bank) */
#endif
/* RAMCONST: a table the audio block reads (main.o's other constants are in the window: fw/ram.ld) */
#define RAMCONST __attribute__((section(".data.ramconst")))
#define HALF_FRAMES 256u
#define NTRK 4

static int16_t fxmem[GB_FX_MEM - GB_REV_LOW];   /* (the reverb's first lines: in pmem, low RAM) */
static gb_sound S __attribute__((section(".lowbss")));   /* (snd_init clears it) */
/* (.bootbss: buffers written before they are read, each block; see fw/ram.ld) */
static gb_bus busA __attribute__((section(".bootbss"))), busB __attribute__((section(".bootbss")));
static int32_t abuf[2 * HALF_FRAMES * 2] __attribute__((aligned(32), section(".bootbss")));
static seq_t Q __attribute__((section(".lowbss")));
static seq_hist HIST;
static int16_t pmem[GB_PUNCH_MEM] __attribute__((section(".lowbss")));   /* the master bus's lines (master_init clears) */
static float base[NTRK][GB_NPARAM] __attribute__((section(".lowbss")));          /* each sound's own values (a step's locks change the live ones) */
static int sg_cur;                          /* SONG 2/2: the entry the knobs edit */
/* RESCUE: OCT- alone held at power-on, before anything is read from the flash : PLAY starts
 * with an empty project, nothing of the flash read but the settings (a project that would not open stays as it is,
 * and opens again from HOME); REC the chip's USB download mode (M-Flasher). The installer is m-bootloader's MIDI
 * MODE: PLAY held at power-on */
static int rescue, safe_start, safe_hold;           /* safe_hold: a safe start with every place used: no save until one is opened */
static uint8_t sbuf[0x3000u - 256u] __attribute__((aligned(4), section(".bootbss")));   /* the project as bytes */
COLD static int sbuf_held(void);     /* the editor's transfer is in sbuf: nothing else may write it */
COLD static void sbuf_used(void);    /* sbuf rewritten: the editor's read of a file starts again */
COLD static void song_key(int w);
COLD static void quiet_begin(void); COLD static void quiet_end(void);   /* a load: the sound silent meanwhile */
static void audio_yield(void);                     /* the sound's half made now if it is due (below) */
#ifdef HOST
static uint32_t dark_halves;                    /* halves rendered with the flash window off (the samples silent) */
/* the twin's profile of the main loop's jobs (TWIN_PROF): each one's CPU time on the PC, its worst and its
 * mean, and when the worst came; the jobs that would hold the sound's next half back on the FM-1 */
#include <time.h>
#include <stdlib.h>
void tw_loop_top(void);                         /* (host/hal.c: a scenario's erase, started here as the firmware's) */
static uint64_t twp_ns(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
#define TWP_N 40
static struct { const char *l; uint64_t max, sum; uint32_t n, over; uint64_t at; } twp[TWP_N]; static int twp_k;
static uint64_t tw_ns_now(void);
static void twp_add(const char *l, uint64_t d)
{
    int i = 0; while (i < twp_k && twp[i].l != l) i++;
    if (i == twp_k) { if (twp_k == TWP_N) return; twp[twp_k++].l = l; }
    twp[i].n++; twp[i].sum += d; if (d > 40000u) twp[i].over++;
    if (d > twp[i].max) { twp[i].max = d; twp[i].at = tw_ns_now(); }
}
static const char *twp_cur = "loop";
#define TWP(l, x) do { const char *_twc = twp_cur; twp_cur = l; uint64_t _twa = twp_ns(); x; twp_add(l, twp_ns() - _twa); twp_cur = _twc; } while (0)
/* the longest stretch of the main loop's CPU time with no look at the sound's next half (its making not
 * counted), and the job it was in: what holds a half back on the FM-1 */
static uint64_t ay_last, ay_gap_max, ay_gap_at; static const char *ay_gap_job, *ay_last_job; static uint32_t ay_halves;
static void ay_mark(void)
{
    uint64_t now = twp_ns();
    if (ay_last && now > ay_last && now - ay_last > ay_gap_max && tw_ns_now() > 3000000000ull) { ay_gap_max = now - ay_last; ay_gap_at = tw_ns_now(); ay_gap_job = ay_last_job; }   /* (after the start's 3 s; the job it began in) */
    ay_last = now; ay_last_job = twp_cur;
}
#else
#define TWP(l, x) x
#endif
static int flash_ok, saving, saving_shown, save_said, saving_snd, save_soon;   /* save_soon: SAVE + a key asked for one */
static int save_nocommit;                       /* the next save writes the patterns as they are (SAVE + another key) */
static uint8_t save_at_stop;                    /* a save waiting for the stop (1 the autosave's, 2 asked for) */
static int go_arm; static uint32_t t_go;                 /* what go_again asked (negative: done), when */
#define GO_OVER 100                                      /* (a clip over another: + row * 5 + its track + 1, 0 the scene) */
static int ln_top;                               /* LAUNCH: the first of the four scenes on the keys (PRESETS scrolls) */
static int8_t ln_hk, ln_srow, ln_sone; static uint8_t ln_used;   /* LAUNCH: the key held + 1 (0 none: in .bss), its clip; something copied meanwhile */
#define ln_hold (ln_hk - 1)
static int sp_sel;                                       /* SAVE > SCENES: the scene KNOB 1 picked */
static uint32_t t_save_soon;   /* save_said: a save ended (1 kept, -1 failed): said once the window is back */
/* a save asked for, seen: SAVE + a pattern's key held fills that key's tile (pat_*: below); writing, the key
 * blinks; written, a big SAVED in the track's colour for 2 s (saved_kind 1; 2 SAVE FAILED, red), SAVE lit, the key flashing twice */
static int save_key = -1, saved_kind; static uint32_t t_saved;
static const char *boot_msg;                 /* (what the first message says, if not the version) */
/* where the last run was when it stopped (a restart keeps the RAM: .noinit, never cleared; a power-off does
 * not, and its garbage fails the magic). The next start says it: "RESTART IN MIX/FX · ECHO · 3 MIN", the place
 * in the loop, the punch-in running, how long it had played. A few stores a pass: nothing to hear */
enum { W_NONE, W_MIDI, W_SEQ, W_VOICES, W_MIX, W_USB, W_SAVE, W_FLASH, W_SCREEN, W_N };
#define CRUMB_MAGIC 0x43524D42u                                  /* "CRMB" */
/* and the sound's load and voices at the last half, to tell a heavy moment's stop (load near 100 %) from
 * another */
static volatile struct { uint32_t magic, where, fx, blocks, load, voices; } crumb __attribute__((section(".noinit")));
#define crumb_at(w) (crumb.where = (w))
static char crash_msg[96] __attribute__((section(".lowbss")));   /* (.lowbss: not cleared; crumb_report sets it) */
static uint32_t sig_saved; static uint8_t unsaved; COLD static uint32_t state_sig(void);   /* not yet in the flash: below */
static uint32_t proj_used, saved_crc, saved_len;   /* proj_used: 1 when a saved copy of the project is in the flash (one project) */
enum { HK_OPEN = 0, HK_NEW = 2, HK_SAVE = 4 };      /* HOME held: the white keys of OPEN, NEW, SAVE: 1, 3, 5, a key between */
static uint32_t proj_at, saving_len, save_retry;          /* the saved copy's data in the flash; the length being saved; saves begun again */

/* the four tracks, in their order: DUST, HALO, ACID, PULSE */
static const uint16_t TRK_COL[NTRK] = LV_TRACKS;
static const char *const PAD[16] = { "KICK", "KICK2", "SNARE", "CLAP", "HAT", "OPEN", "PEDAL", "RIM",
                                     "SNR 2", "TOM L", "TOM H", "CRASH", "RIDE", "SHAKE", "CONGA", "BELL" };
/* each pad's own MODEL in the init kit (engine/drum.c drum_dv_default; the twin's padname checks they agree): read here,
 * not asked, to keep the RAM slot's code as it is (a call more and the compiler groups the globals otherwise: +148 B) */
static const uint8_t PAD_MODEL[16] = { 0, 0, 1, 2, 3, 4, 3, 0, 1, 0, 0, 5, 5, 3, 0, 5 };
/* the pages, button by button, each with its name (the foot's tab; "": its engine's own, engdesc.c) */
#define PAGES(P) \
    P(TRACKS, "TRACKS") P(SND, "SOUNDS")                        /* HOME; PRESETS */ \
    P(OSC, "") P(FILTER, "") P(AFLT, "FILTER") P(VOICE, "VOICE") P(VOICE2, "TRIM")   /* EDIT: the synths (AFLT: ACID) */ \
    P(DSOUND, "SOUND") P(DSHAPE, "SOURCE") P(DMOTION, "HIT") P(DMIX, "MIX")             /* EDIT: PULSE, the sound chosen */ \
    P(NOTES, "NOTES") P(NOTES2, "DECAY") P(PAT, "PATTERN") P(GRID, "GRID") P(GROOVE, "SWING")              /* SEQ (GRID: PULSE, DUST's KIT; SWING: PULSE) */ \
    P(HADSR, "ADSR") P(ENV, "ENV") P(ENVDEST, "DEST") P(DAMP, "AMP")                /* ENV (ADSR: HALO; AMP: PULSE) */ \
    P(LFO, "LFO") P(LFO2, "SYNC") P(LFODEST, "DEST") P(DFILT, "FILTER")            /* LFO (FILTER: PULSE) */ \
    P(SEL, "SCALE") P(SEL2, "PITCH") P(KIT, "KIT")                                        /* SEL (KIT: PULSE), then HALO's two split keyboards */ \
    P(OMNI, "OMNI") P(OMNI2, "SUS") P(OMNI3, "USER") P(GLISS, "GLISS") P(STRUM, "STRUM") P(STRUM2, "RHYTHM") P(SPLIT, "SPLIT") P(SPLIT2, "BASS") \
    P(HARP, "HARP") P(HARP2, "GATE") P(HARP3, "MOVE") P(HARP4, "SLIDE") P(RIFF, "RIFF") P(RIFF2, "NOTES") P(RIFF3, "ACCENT") P(RIFF4, "PROB") P(ARP, "ARP") P(ARP2, "SWING") P(ROLL, "ROLL")   /* ARP (HARP: OMNI's white keys; RIFF: ACID; ROLL: PULSE) */ \
    P(PUNCH, "PUNCH") P(FX, "SENDS") P(DIST, "DIST") P(CHO, "CHORUS") P(DLY, "DELAY") P(REV, "REVERB") P(SLC, "TRANCE") P(INS, "INSERT") P(INSMIX, "MIX")   /* FX */ \
    P(MIX, "MIX") P(MUTE, "MUTE") P(TEMPO, "TEMPO") P(MASTER, "MASTER") P(DUCK, "DUCK") P(GLUE, "GLUE") P(COLOR, "COLOUR") P(TEX1, "TEXTURE") P(TEX2, "RATE")   /* GLO */ \
    P(CLIPS, "CLIPS") P(SONG, "SONG") P(PROJ, "PROJECT") P(USER, "USER") P(SCENES, "SCENES") P(TOOLS, "TOOLS")   /* SAVE */ \
    P(REC, "REC") P(MIDI, "MIDI") P(MIDI2, "REMOTE") P(SYNC, "SYNC")                    /* the MENU's */
#define P_ENUM(id, name) PG_##id,
#define P_NAME(id, name) name,
enum { PAGES(P_ENUM) PG_NPG };
#define IS_NOTES(pg) ((pg) == PG_NOTES || (pg) == PG_NOTES2)   /* the piano roll, its two pages */
static const char *const PG_NAME[PG_NPG] = { PAGES(P_NAME) };
/* each button's pages, in families: PRESETS goes from one page to the next, SELECT from one family to the next, on its first page (both stop at the
 * ends). A family is called as its first page. One button = one domain, no page reached two ways. A track shows those it has: pg_on */
static const uint8_t GRP_EDIT[4] = { PG_OSC, PG_FILTER,  PG_VOICE, PG_VOICE2 }, GRP_AEDIT[5] = { PG_OSC, PG_AFLT,  PG_FILTER, PG_VOICE,  PG_VOICE2 },
                     GRP_DEDIT[4] = { PG_DSOUND,  PG_DSHAPE, PG_DMOTION,  PG_DMIX },
                     GRP_SEQ[4] = { PG_GRID,  PG_NOTES,  PG_NOTES2,  PG_PAT }, GRP_DGRID[3] = { PG_GRID,  PG_PAT,  PG_GROOVE },
                     GRP_ENV[3] = { PG_HADSR,  PG_ENV,  PG_ENVDEST }, GRP_DENV[1] = { PG_DAMP },
                     GRP_LFO[3] = { PG_LFO,  PG_LFO2,  PG_LFODEST }, GRP_DLFO[1] = { PG_DFILT },
                     GRP_SEL[10] = { PG_SEL,  PG_SEL2,  PG_OMNI, PG_OMNI2, PG_OMNI3,  PG_GLISS,  PG_STRUM, PG_STRUM2,  PG_SPLIT, PG_SPLIT2 }, GRP_DSEL[2] = { PG_KIT,  PG_ENV },
                     GRP_ARP[10] = { PG_HARP, PG_HARP3,  PG_HARP2, PG_HARP4,  PG_RIFF, PG_RIFF2,  PG_RIFF3, PG_RIFF4,  PG_ARP,  PG_ARP2 }, GRP_DARP[1] = { PG_ROLL },
                     GRP_FX[9] = { PG_PUNCH,  PG_FX, PG_DIST, PG_CHO, PG_DLY, PG_REV,  PG_SLC,  PG_INS, PG_INSMIX },   /* (the sends, then each one's effect in their order) */
                     GRP_GLO[9] = { PG_MIX,  PG_MUTE,  PG_TEMPO,  PG_MASTER, PG_DUCK, PG_GLUE, PG_COLOR,  PG_TEX1, PG_TEX2 },
                     GRP_SAVE[6] = { PG_CLIPS,  PG_SONG,  PG_PROJ,  PG_USER, PG_SCENES,  PG_TOOLS };
/* the one table: a button, the tracks (1 DUST HALO, 2 PULSE, 4 ACID), its pages, those that begin a family (bit 0: the first page) */
#define G_(b, m, l, f) { b, m, sizeof l, f, l }
static const struct { uint8_t btn, trks, n; uint16_t fam; const uint8_t *l; } GRPS[] = {
    G_(BTN_EDIT, 1, GRP_EDIT, 0x5), G_(BTN_EDIT, 4, GRP_AEDIT, 0x15), G_(BTN_EDIT, 2, GRP_DEDIT, 0xB), G_(BTN_SEQ, 5, GRP_SEQ, 0xF), G_(BTN_SEQ, 2, GRP_DGRID, 0x7),
    G_(BTN_ENV, 5, GRP_ENV, 0x7), G_(BTN_ENV, 2, GRP_DENV, 1), G_(BTN_LFO, 5, GRP_LFO, 0x7), G_(BTN_LFO, 2, GRP_DLFO, 1), G_(BTN_SEL, 5, GRP_SEL, 0x167),
    G_(BTN_SEL, 2, GRP_DSEL, 0x3), G_(BTN_ARP, 5, GRP_ARP, 0x355), G_(BTN_ARP, 2, GRP_DARP, 1), G_(BTN_FX, 7, GRP_FX, 0xC3), G_(BTN_GLO, 7, GRP_GLO, 0x8F),
    G_(BTN_SAVE, 7, GRP_SAVE, 0x2F) };
/* a PULSE sound's pages: SOURCE FILTER HIT AMP MIX, the knob used most first (engine.h GB_DK_*; DECAY on SOUND) */
static const uint8_t DKP[5][4] = { { GB_DK_MODEL, GB_DK_PITCH, GB_DK_WAVE, GB_DK_RATIO }, { GB_DK_TONE, GB_DK_RESO, GB_DK_TYPE, GB_DK_DRIVE },
    { GB_DK_PUNCH, GB_DK_SWEEP, GB_DK_SNAP, GB_DK_CLICK }, { GB_DK_ATTACK, GB_DK_DECAY, GB_DK_CURVE, GB_DK_BEND }, { GB_DK_PAN, GB_DK_VELO, GB_DK_CHOKE, GB_DK_GRIT } };
static int dk_row(int pg) { return pg == PG_DSHAPE ? 0 : pg == PG_DFILT ? 1 : pg == PG_DMOTION ? 2 : pg == PG_DAMP ? 3 : pg == PG_DMIX ? 4 : -1; }   /* (its line there; -1: another page) */
/* a knob's place in its range, 255: the sound has none */
static int dk_pct(const gb_patch *p, int i, int f)
{
    int lo = drum_knob_min(f), hi = drum_knob_max(p, i, f);
    return !drum_knob_name(p, i, f) ? 255 : hi > lo ? (drum_knob_get(p, i, f) - lo) * 100 / (hi - lo) : 0;
}
static void dk_shape(ui_view *v, const gb_patch *p, int n, int env)   /* the picture of sound n's filter (TONE RESO TYPE) or envelope (ATTACK DECAY CURVE) */
{
    static const uint8_t F[2][3] = { { GB_DK_TONE, GB_DK_RESO, GB_DK_TYPE }, { GB_DK_ATTACK, GB_DK_DECAY, GB_DK_CURVE } };
    int b = dk_pct(p, n, F[env][1]), c = env ? dk_pct(p, n, F[1][2]) : drum_knob_get(p, n, GB_DK_TYPE);
    v->shape_kind = (uint8_t)(env ? 2 : 1); v->shape_a = (uint8_t)dk_pct(p, n, F[env][0]);
    v->shape_b = (uint8_t)(b > 100 ? 0 : b); v->shape_c = (uint8_t)(c == 255 ? 0 : c);
}
/* what KNOB 1..4 turn on the sound's pages: SP_* (engine.h); -1 nothing; -3 DUST's MODE; -4..-7 a KIT cell's own VOLUME PITCH PLAY DECAY */
static const int8_t P_SMP1[4] = { -3, SP_E0, SP_E1, SP_E3 }, P_SMP2[4] = { SP_E4, SP_E2, SP_E6, -1 },                         /* DUST: SAMPLE */
                    P_SLC1[4] = { -3, SP_E0, SP_E3, SP_E1 }, P_SLC2[4] = { SP_E4, SP_E5, SP_E6, SP_E7 },                      /* SLICE */
                    P_KIT1[4] = { -3, SP_E0, -4, -5 }, P_KIT2[4] = { -6, -7, SP_E5, SP_E7 },                                  /* KIT */
                    P_HALO1[4] = { SP_E7, SP_E2, SP_E1, SP_E6 }, P_HADSR[4] = { SP_X0, SP_X1, SP_X2, SP_REL }, P_HENV[4] = { SP_E4, SP_E5, SP_H_OFF, -1 },   /* HALO: SOUND BRIGHT GRIT WIDTH; ENV: ADSR, MOTION */
                    P_A303[4] = { SP_E0, SP_E1, SP_E2, SP_E4 }, P_AMORE[4] = { SP_E5, SP_E6, SP_A_DIST, SP_E7 },              /* ACID: CUT RES ENV ACCENT; MORE: WAVE, DRIVE and its PEDAL, SLIDE; */
                    P_AFL[4] = { SP_FTYPE, SP_A_SAT, SP_A_TRACK, SP_A_MUFFLE }, P_AENV[4] = { SP_E3, SP_A_ACCDEC, SP_A_SOFT, SP_A_WIDE },   /* its FILTER, ENV, */
                    P_AVOI[4] = { SP_A_SUB, SP_A_PW, SP_A_FM, SP_VOICE }, P_AVO2[4] = { SP_TRIM, SP_PRIO, -1, -1 }, P_ALFD[4] = { SP_LPIT, SP_LFLT, SP_LSHP, -1 },   /* SUB, TRIM, LFO DEST */
                    P_VOI[4] = { SP_VOICE, SP_GLIDE, SP_GLMODE, SP_PRIO }, P_VO2[4] = { SP_TRIM, SP_DETUNE, -1, -1 }, P_SVO2[4] = { SP_TRIM, SP_DETUNE, SP_E2, -1 },   /* the others' (SLICE: START) */
                    P_ENV[4] = { SP_ATK, SP_DEC, SP_SUS, SP_REL }, P_EDS[4] = { SP_EFLT, SP_EPIT, SP_ESHP, SP_ESYNC },
                    P_LFO[4] = { SP_LRATE, SP_LWAVE, SP_LPHASE, SP_LFADE }, P_LF2[4] = { SP_LSYNC, SP_LTRIG, SP_LPOL, -1 }, P_LFD[4] = { SP_LPIT, SP_LFLT, SP_LSHP, SP_LAMP },
                    P_INS[4] = { SP_ITYPE, SP_IA, SP_IB, SP_IC }, P_INSMIX[4] = { SP_IMIX, -1, -1, -1 }, P_SLC[4] = { SP_SLCR, SP_SLPAT, SP_SLRATE, SP_SLDEPTH },   /* FX: every track's */
                    P_DKIT2[4] = { SP_E1, SP_E2, -1, -1 };                                                                    /* PULSE: SEL > TUNE, the whole kit's TUNE DECAY */
/* the track's values every engine shares: how each reads (engdesc.h PF_*) and its choices */
static const char *const N_VOICE[4] = { "POLY", "MONO", "LEG", "UNI" }, *const N_PRIO[3] = { "LAST", "LOW", "HIGH" };
static const char *const N_GLMODE[2] = { "RATE", "TIME" }, *const N_ONOFF[2] = { "OFF", "ON" };
static const char *const LFO_WAVE[5] = { "SIN", "TRI", "SAW", "SQR", "S&H" }, *const N_TRIG[2] = { "NOTE", "FREE" }, *const N_POL[2] = { "BI", "UNI" };
static const char *const N_LSYNC[11] = { "OFF", "4BAR", "2BAR", "1BAR", "1/2", "1/4", "1/8", "8T", "1/16", "16T", "1/32" };
static const char *const N_ITYPE[9] = { "OFF", "SOFT", "HARD", "FOLD", "FUZZ", "CRUSH", "PHASR", "FLANG", "CHOR" };
static const char *const N_SLCR[3] = { "OFF", "GATE", "STUT" }, *const N_SLDIV[6] = { "1/8", "1/16", "1/32", "8T", "16T", "32T" };
static const char *const N_IBITS[16] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16" };
static const char *const N_IRATE[16] = { "689Hz", "919Hz", "1.1k", "1.4k", "1.8k", "2.2k", "2.8k", "3.4k", "4.4k", "5.5k", "7.4k", "8.8k",
                                         "11k", "15k", "22k", "44k" };
/* the INSERT's A B C as its type means them: the drives DRIVE TONE LEVEL, CRUSH BITS RATE LPF, the swept RATE DEPTH FDBK */
static const pdesc INS_UI[3][3] = {
    { { "DRIVE", PF_PCT, 0, 0 }, { "TONE", PF_CUT, 0, 0 }, { "LEVEL", PF_LVL, 0, 0 } },
    { { "BITS", PF_LIST8, 16, N_IBITS }, { "RATE", PF_LIST8, 16, N_IRATE }, { "LPF", PF_CUT, 0, 0 } },
    { { "RATE", PF_HZ, 0, 0 }, { "DEPTH", PF_PCT, 0, 0 }, { "FDBK", PF_PCT, 0, 0 } } };
static const pdesc SP_UI[SP_N] = {
    [SP_ATK] = { "ATK", PF_TIME, 0, 0 }, [SP_DEC] = { "DEC", PF_TIME, 0, 0 }, [SP_SUS] = { "SUS", PF_PCT, 0, 0 }, [SP_REL] = { "REL", PF_TIME, 0, 0 },
    [SP_EFLT] = { "FILTER", PF_BI, 0, 0 }, [SP_EPIT] = { "PITCH", PF_BI, 0, 0 }, [SP_TRIM] = { "TRIM", PF_DB, 0, 0 },
    [SP_LRATE] = { "RATE", PF_HZ, 0, 0 }, [SP_LWAVE] = { "WAVE", PF_LIST, 5, LFO_WAVE }, [SP_LPHASE] = { "PHASE", PF_NUM, 0, 0 },
    [SP_LFADE] = { "FADE", PF_TIME, 0, 0 }, [SP_LPIT] = { "PITCH", PF_BI, 0, 0 }, [SP_LFLT] = { "FILTER", PF_BI, 0, 0 },
    [SP_LAMP] = { "AMP", PF_PCT, 0, 0 }, [SP_LSYNC] = { "SYNC", PF_LIST, 11, N_LSYNC },
    [SP_LTRIG] = { "TRIG", PF_LIST, 2, N_TRIG }, [SP_LPOL] = { "POL", PF_LIST, 2, N_POL }, [SP_ESYNC] = { "SYNC", PF_LIST, 2, N_ONOFF },
    [SP_VOICE] = { "VOICES", PF_LIST, 4, N_VOICE }, [SP_GLIDE] = { "GLIDE", PF_TIME, 0, 0 }, [SP_GLMODE] = { "TYPE", PF_LIST, 2, N_GLMODE },
    [SP_PRIO] = { "NOTE", PF_LIST, 3, N_PRIO }, [SP_DETUNE] = { "DETUNE", PF_NUM, 0, 0 },
    [SP_DIST] = { "DIST", PF_PCT, 0, 0 }, [SP_ITYPE] = { "TYPE", PF_LIST, 9, N_ITYPE }, [SP_IMIX] = { "MIX", PF_PCT, 0, 0 },
    [SP_SLCR] = { "MODE", PF_LIST, 3, N_SLCR },
    [SP_SLPAT] = { "PAT", PF_NUM, 0, 0 }, [SP_SLRATE] = { "RATE", PF_LIST, 6, N_SLDIV }, [SP_SLDEPTH] = { "DEPTH", PF_PCT, 0, 0 },
};
/* what an engine has in their place, "" what it has not. The 303: its Devilfish knobs in slots it had unused, DRIVE's pedals (after the
 * SD-1, DS-1, DS-2, MT-2), its own envelopes and pitch. HALO: its ADSR over the DX7 sound's own envelopes, and its switch; GRIT, the
 * only SHAPE the LFO has to move */
static const char *const N_ACIDF[GB_ACID_NFILT] = { "DIODE", "PURE", "ANALOG", "MINI", "MS20", "SEM", "JUNO", "WASP" }, *const N_PEDAL[4] = { "OD", "DS", "TURBO", "METAL" }, *const N_WIDE[2] = { "303", "WIDE" }, *const N_ONOFF_R[2] = { "ON", "OFF" };
#define HASNT { "", PF_NUM, 0, 0 }
static const pdesc ACID_UI[SP_N] = {
    [SP_A_SUB] = { "SUB", PF_PCT, 0, 0 }, [SP_A_TRACK] = { "TRACK", PF_PCT, 0, 0 }, [SP_A_MUFFLE] = { "MUFFLE", PF_PCT, 0, 0 }, [SP_A_SOFT] = { "SOFT", PF_PCT, 0, 0 },
    [SP_A_ACCDEC] = { "ACCDEC", PF_NUM, 0, 0 }, [SP_A_PW] = { "PW", PF_PCT, 0, 0 }, [SP_A_FM] = { "FM", PF_PCT, 0, 0 }, [SP_A_SAT] = { "SAT", PF_PCT, 0, 0 },
    [SP_A_WIDE] = { "RANGE", PF_LIST, 2, N_WIDE }, [SP_A_DIST] = { "PEDAL", PF_LIST, 4, N_PEDAL }, [SP_FTYPE] = { "FILTER", PF_LIST, GB_ACID_NFILT, N_ACIDF },
    [SP_EFLT] = HASNT, [SP_EPIT] = HASNT, [SP_LPIT] = HASNT, [SP_GLIDE] = HASNT, [SP_DETUNE] = HASNT };
static const pdesc FM6_UI[SP_N] = {
    [SP_X0] = { "ATK", PF_TIME, 0, 0 }, [SP_X1] = { "DEC", PF_TIME, 0, 0 }, [SP_X2] = { "SUS", PF_PCT, 0, 0 }, [SP_REL] = { "REL", PF_TIME, 0, 0 },
    [SP_H_OFF] = { "ADSR", PF_LIST, 2, N_ONOFF_R }, [SP_LSHP] = { "GRIT", PF_BI, 0, 0 },
    [SP_ATK] = HASNT, [SP_DEC] = HASNT, [SP_SUS] = HASNT, [SP_EFLT] = HASNT, [SP_ESYNC] = HASNT };
static int trk;                                                        /* (the track chosen: below) */
/* HALO's ADSR (engine/fm6.h): value pi's place on the page, 0..3 (-1: another value); its picture and
 * the sound's own times, kept (worked out again when a value or the sound changes); what is stored for place to (the
 * sound's own place: untouched; REL's 60 is its untouched too, never stored for 60) */
static int halo_k(int engine, int pi) { return engine != ENG_FM6 ? -1 : pi == SP_REL ? 3 : pi >= SP_X0 && pi <= SP_X2 ? pi - SP_X0 : -1; }
static fm6_pic HP;
COLD static const fm6_pic *halo_pic(int t)
{
    uint8_t x[4]; for (int k = 0; k < 4; k++) x[k] = (uint8_t)fm6_adsr_v(base[t], k);
    if (!fm6_adsr_pic(t, x, &HP)) { memset(&HP, 0, sizeof HP); HP.t = 255; for (int k = 0; k < 4; k++) HP.own[k] = HP.at[k] = 64; }
    return &HP;
}
/* the ADSR's switch (SP_H_OFF, 1 = off), shown ON / OFF, right = ON; a value of the ADSR turned puts it back on */
static int halo_sw(int engine, int pi) { return engine == ENG_FM6 && pi == SP_H_OFF; }
COLD static void halo_on(int t) { base[t][SP_H_OFF] = S.trk[t].patch.p[SP_H_OFF] = 0.0f; }
COLD static int halo_put(int t, int k, int to, int up)
{
    if (k == 3 && to == 60) to += up ? 1 : -1;
    to = to < 1 ? 1 : to > 127 ? 127 : to;
    return to == halo_pic(t)->own[k] ? (k == 3 ? 60 : 0) : to;
}
COLD static const pdesc *pdesc_of(int engine, int k)
{
    static const pdesc none = { "", PF_NUM, 0, 0 }, DETUNE = { "DETUNE", PF_PCT, 0, 0 };
    if (k < 0 || k >= SP_N) return &none;
    if (k < 8) return &gb_edesc[engine < ENG_N ? engine : 0].p[k];
    if (k >= SP_IA && k <= SP_IC) {                                    /* (as the track's INSERT names them; OFF too) */
        int ty = gb_pv(S.trk[trk].patch.p, SP_ITYPE);
        return &INS_UI[ty < 5 ? 0 : ty == 5 ? 1 : 2][k - SP_IA];
    }
    if (engine == ENG_ACID && k == SP_A_PW && gb_ev(&S.trk[trk].patch, 5) == 1) return &DETUNE;   /* WAVE REESE: PW is its two saws' detune */
    if (engine == ENG_ACID && ACID_UI[k].name) return &ACID_UI[k];
    if (engine == ENG_FM6 && FM6_UI[k].name) return &FM6_UI[k];
    return SP_UI[k].name ? &SP_UI[k] : &none;
}
/* the values a lock can be on (ALGORITHM, a step held) */
static const int8_t LOCKABLE[] = { SP_E4, SP_E5, SP_EFLT, SP_ATK, SP_DEC, SP_SUS, SP_X0, SP_X1, SP_X2, SP_REL, SP_E0, SP_E1, SP_E2, SP_E3, SP_E6, SP_E7,
                                   SP_EPIT, SP_ESHP, SP_DIST, SP_LRATE, SP_LPIT, SP_LFLT, SP_LSHP, SP_LAMP, SP_GLIDE, SP_DETUNE,
                                   SP_IA, SP_IB, SP_IC, SP_IMIX, SP_SLCR, SP_SLPAT, SP_SLRATE, SP_SLDEPTH,
                                   SEQ_LK_LEVEL, SEQ_LK_PAN, SEQ_LK_CHO, SEQ_LK_DLY, SEQ_LK_REV, SEQ_LK_FILT, SEQ_LK_LCUT };
static const int8_t DLOCKABLE[] = { SP_E1, SP_E2, SP_DIST, SEQ_LK_LEVEL, SEQ_LK_PAN, SEQ_LK_CHO, SEQ_LK_DLY, SEQ_LK_REV, SEQ_LK_FILT, SEQ_LK_LCUT };   /* the drums: the kit's TUNE and DEC, the mix */
static const char *const LK_NAME[SEQ_LK_END - SEQ_LK_LEVEL] = { "LEVEL", "PAN", "CHORUS", "DELAY", "REVERB", "FILTER", "LO CUT", "GLISS", "RATE", "NOTCH", "SPREAD", "MODE" };
COLD static const char *lock_name(int k) { return k >= SEQ_LK_LEVEL && k < SEQ_LK_END ? LK_NAME[k - SEQ_LK_LEVEL] : pdesc_of(S.trk[trk].patch.engine, k)->name; }
/* the punch-ins' names, in the keys' order (engine.h PK_*): the white keys, then the black */
static const char *const PK_NAME[PK_N] = { "1/4", "1/8", "1/16", "1/32", "STUT", "REV", "STOP", "HALF",
    "LP", "HP", "PHONE", "CRUSH", "ALIAS", "GATE", "ECHO", "WOBBL",
    "-LOW", "-MID", "-HIGH", "RWND", "OCT+", "FLANG", "PAN", "FREEZ", "8T", "MONO", "FADE" };
/* the key, scale and chords of each track (SEL), the roll's rate (ARP), the click */
static harm_cfg harm[NTRK];
static int8_t strum[NTRK]; static uint8_t vlead[NTRK];    /* SEL > PITCH: a chord's notes one after the other (0..100: up to 120 ms); the
                                               chords voiced near the one before (0/1) */
/* the arpeggiator (ARP tapped), each track its own: what the keys hold, played one after the other on the grid */
#include "../app/arp.h"
#include "../app/harp.h"
#include "../app/riff.h"
#include "../app/strum.h"
static arp_cfg arpc[NTRK] = { { 0, 3, 1, 50, 0, 100, 0, 0 }, { 0, 3, 1, 50, 0, 100, 0, 0 }, { 0, 3, 1, 50, 0, 100, 0, 0 }, { 0, 3, 1, 50, 0, 100, 0, 0 } };
/* HALO's split keyboards (app/harmony.h): the settings (OMV_*, SPV_*), the root and the chord type now, how far
 * ACID's sequence moves with the root (a step a pitch class: read in the audio block) */
static uint8_t om[OMNI_BYTES], om_root, om_type, om_btn;
static int8_t om_sh[12];
/* the next chord when it is known (AUTO's, the clip's): its tick, ACID over it: a note less than half a step before it is that chord's
 * already (om_over) */
static struct { uint32_t at; int8_t sh[12]; uint8_t on; } nx;
/* ACID's notes sounding, whoever plays them, the last one last: as played, as heard (over OMNI's chord), their force: held over a change, they go to the new chord (om_hold) */
static struct { gb_owner o; uint8_t n, m, v; } ac[8]; static uint8_t ac_n;
static struct { uint8_t on, pos, ahead; uint32_t at, t; } au;   /* OMNI's AUTO: on (2: the transport stopped, 3: started, 4: HALO's clip has the chords), its place (omni_step), the tick of its next chord, when it last changed */
static struct { uint32_t tick; uint16_t up; uint8_t bass, seen, got, on, nq, q[24][2]; } cq;   /* OMNI: the chord HALO's clip strikes on this tick, its bass and the notes over it; read (om_clip); the white keys to follow; the clip leads; q: its notes of this block, on (their velocity) and off (0), kept until the chord is known (GLISS, STRUM) */
/* (called by the audio block, in the flash: only while its window is on, tools/xipcheck.py ALLOWED) */
__attribute__((noinline)) COLD static void om_clip(void); __attribute__((noinline)) COLD static void om_clip_out(int link); __attribute__((noinline)) COLD static void om_gl_pre(uint32_t now); __attribute__((noinline)) COLD static void om_auto(uint32_t now); __attribute__((noinline)) COLD static void om_auto_ahead(void); __attribute__((noinline)) COLD static void om_strum_next(uint32_t now);
static int om_struck(void) { return cq.bass && cq.up && !cq.seen && flash_xip_on(); }
__attribute__((noinline)) COLD static void om_gl_note(gb_owner o, int n);
/* OMNI's GLISS (harmony.h OG_*): the chord heard now, the one before it, whoever plays them (the keys, AUTO, HALO's clip); nx: the
 * next one, AUTO's or the clip's, on the tick at, the way to it from the tick go on (due), begun already (pre) */
static struct { uint8_t was[4], now[4], nx[4], n, due, pre, hold, again, tie; int16_t here, step; uint32_t tick, iv, at, go; } gl;   /* n: 0 none yet, 1 the first, 2 both; iv: the clip's ticks between the last two, 0 not the clip; hold: this chord's notes are the last one's, gone on */
static int om_linked(void) { return om[OMV_MODE] == OM_OMNI && om[OMV_GLISS] && om[OMV_GMODE] != 1; }
static int om_strum(void) { return om[OMV_MODE] == OM_OMNI && om[OMV_SMODE] && arpc[1].mode == AM_OFF; }
static uint8_t gl_has;
static int cq_keep(int n, int v) { if (cq.nq >= 24 || !(om_linked() || om_strum() || gl_has) || !Q.playing || !flash_xip_on()) return 0; cq.q[cq.nq][0] = (uint8_t)n; cq.q[cq.nq++][1] = (uint8_t)v; return 1; }
COLD static int mo_grab(int t, int k); COLD __attribute__((noinline)) static void motion(int t, int k, int was);   /* (a value turned, for the clip's motion) */
COLD static void om_gl_write(uint32_t lat); COLD static void rec_opt(int pass, int d);
static int om_keys(int t); COLD static void om_view(ui_view *v, int pg); COLD static void harp_view(ui_view *v, int pg); COLD static void riff_view(ui_view *v, int pg);
static int roll_rate = 1;                   /* 1/8, 1/16, 1/32, 32T, 1/64 */
RAMCONST static const uint16_t ROLL_TICKS[5] = { 192, 96, 48, 32, 24 };
static const char *const ROLL_NAME[5] = { "1/8", "1/16", "1/32", "32T", "1/64" };
static int click_mode;                      /* 0 OFF, 1 REC (while a track records, or armed), 2 ON */
/* the REC screen (REC armed, stopped): MODE (an empty project: FREE, the tempo follows the take; TEMPO, at the tempo
 * set), LEN (the track's loop), START (NOTE: the first note starts it; COUNT: PLAY, a bar of clicks, then it records),
 * QUANT (the track's grid, or OFF: as played). Kept as the MIDI settings are */
static uint8_t rec_mode, rec_count, rec_keep;    /* rec_keep (MENU > REC's TRACK): a track changed while recording, the take goes on there (else REC stops) */
/* MENU > REC, kept as those: WRITE, what a take writes (CHORDS: of OMNI, the black keys' chords alone, HARP and the white keys only
 * heard; elsewhere NOTES); PASS: seq.h SEQ_OVER.. (Q.rec_pass) */
enum { RW_ALL, RW_NOTES, RW_CHORDS, RW_MOTION, RW_N };
static uint8_t rec_wr;
static const char *const RW_NAME[RW_N] = { "ALL", "NOTES", "CHORDS", "MOTION" }, *const RP_NAME[SEQ_NPASS] = { "OVER", "REPLACE", "ONCE" };
static int rec_notes(int t, int chord) { return rec_wr == RW_ALL || rec_wr == RW_NOTES || (rec_wr == RW_CHORDS && (chord || t != 1 || om[OMV_MODE] != OM_OMNI)); }
static int rec_knobs(void) { return rec_wr == RW_ALL || rec_wr == RW_MOTION; }
static int om_over(int n) { return (nx.on && Q.playing && (int32_t)(Q.tick + SEQ_TPS / 2u - 1u - nx.at) >= 0 ? nx.sh : om_sh)[n % 12]; }
/* a note played on track t, into the take, as played (ACID's: OMNI's chord moves it each time it sounds: play_on). 1: written */
static int rec_key(int t, int n, int vel, int on, uint32_t lat, int chord)
{
    if (!Q.recording || t != Q.rec_trk || !rec_notes(t, chord)) return 0;
    seq_key(&Q, n, vel, on, lat);
    return 1;
}
static int countin, cin_trk; static uint32_t cin_ticks, idle_ticks;   /* the count-in under way, its track, its ticks so far; stopped: this block's ticks */
static int project_empty(void);
COLD static int free_take(void) { return project_empty() && !rec_mode && rec_wr != RW_MOTION; }   /* (no notes to write: nothing to find a tempo from) */
static const char *const CLICK_NAME[3] = { "OFF", "REC", "ON" };
/* the delay's time, in 1/24 of a beat, following the tempo */
static const struct { uint8_t b24; const char *name; } DIV[] = { { 3, "1/32" }, { 6, "1/16" }, { 8, "8T" }, { 9, "1/16." },
    { 12, "1/8" }, { 16, "4T" }, { 18, "1/8." }, { 24, "1/4" }, { 36, "1/4." } };
#define NDIV ((int)(sizeof DIV / sizeof DIV[0]))
static int dly_div = 6;                     /* a dotted eighth */
/* the delay's memory: 0.74 s. A time past it is played half as long (or a quarter), still in time: that is what the screen
 * says, and KNOB 1 passes over the times that do not fit at this tempo */
static float rate_hz;
#define DLY_MAX 32766.0f
static float dly_frames(int b24) { return rate_hz * 60.0f / Q.bpm * (float)b24 * (1.0f / 24.0f); }
COLD static int dly_real(void)              /* the time played, in DIV; -1: 1/32., under 31 BPM */
{
    int x = DIV[dly_div].b24, i = 0;
    while (dly_frames(x) > DLY_MAX) { if (x & 1) return -1; x >>= 1; }
    while (DIV[i].b24 != x) i++;
    return i;
}
COLD static void dly_turn(int d)            /* the times, then the same ones in PING-PONG */
{
    int r = dly_real(), t = (r < 0 ? 0 : r) + NDIV * S.dly_pp, to = t;
    for (int n = d < 0 ? -d : d; n > 0; n--) {
        int u = to;
        do u += d < 0 ? -1 : 1; while (u >= 0 && u < 2 * NDIV && dly_frames(DIV[u % NDIV].b24) > DLY_MAX);
        if (u < 0 || u >= 2 * NDIV) break;
        to = u;
    }
    if (to != t) { S.dly_pp = (uint8_t)(to >= NDIV); dly_div = to % NDIV; }
}
/* the delay's TONE and MIX, the reverb's DAMP, the chorus's RATE TYPE TONE, 0..127 (FX > DELAY, REVERB, CHORUS) */
static const uint8_t FXV0[PRJ_FXV] = { 70, 90, 60, 40, GB_CHO_WARM, 90 };
static uint8_t fxv[PRJ_FXV] = { 70, 90, 60, 40, GB_CHO_WARM, 90 };
static void fxv_apply(void)
{
    S.dly_damp = 0.7f * (1.0f - (float)fxv[0] * (1.0f / 127.0f)); S.dly_mix = (float)fxv[1] * (1.0f / 90.0f);
    S.rev_damp = 0.75f * (float)fxv[2] * (1.0f / 127.0f); S.cho_rate = 0.6f * gb_exp2f(((float)fxv[3] - 40.0f) * (1.0f / 24.0f));
    S.cho_type = fxv[4]; S.cho_tone = (float)fxv[5] * (1.0f / 127.0f);
}
/* each track's sound, by its number (below); -1 its own; -2 - k: the sound k, since edited */
static int preset_of[NTRK];
static int preset_origin(int p) { return p >= 0 ? p : p <= -2 ? -p - 2 : -1; }
static uint32_t lsb = 60;

static char *put_u(char *p, uint32_t v) { char t[12]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *p++ = t[--n]; return p; }
static char *put_s(char *p, const char *s) { while (*s) *p++ = *s++; return p; }
static char *put_i(char *p, int v) { if (v > 0) *p++ = '+'; else if (v < 0) { *p++ = '-'; v = -v; } return put_u(p, (uint32_t)v); }
static float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
COLD static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
COLD static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
COLD static float dly_fdbk(float x) { return clampf(x, 0.0f, 0.95f); }   /* the delay's FDBK, the reverb's SIZE: as far as they go */
COLD static float rev_size(float x) { return clampf(x, 0.3f, 0.97f); }
static int is_drum(int t) { return S.trk[t].patch.engine == ENG_DRUM; }
COLD static int drum_trk(void) { for (int t = 0; t < NTRK; t++) if (is_drum(t)) return t; return -1; }
static uint16_t mute_dm;                    /* MUTE without a drum track: its keys mute nothing */
COLD static uint16_t *dmute_p(void) { int t = drum_trk(); return t < 0 ? &mute_dm : &S.trk[t].patch.dmute; }
/* PULSE's kits: INIT (the firmware's, never changed) and 4 of yours, kept with the project (NEW
 * keeps them). A kit of yours starts as a copy of INIT; a cell edited on INIT goes into the first of yours still INIT */
#define UKIT_N PRJ_NUKIT
#define NKIT (UKIT_N + 1 + DRUM_NFKIT)                     /* PULSE's kits: 0 INIT, 1.. yours, then the factory's, 606 707 808 909 BREAK */
static uint8_t kvol[16] = { 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100 };   /* (a volume a cell) DUST's KIT, each sound's */
/* each KIT cell's PITCH (semitones), DECAY (1..127, 127 none), PLAY (1 ONE 2 GATE
 * 3 LOOP 4 TOGGLE: a tap starts it looping, the next stops it); the cells TOGGLE has playing */
static int8_t kpit[16]; static uint8_t kdec[16], kply[16]; static uint16_t ktog; static gb_owner ktog_o[16]; static uint8_t ktog_n[16];
COLD static void ktog_stop(void);
/* each scene's name (6 characters, from the editor) and colour (0 none, 1..8: app/ui.c SCN_COL), kept with the project */
static uint8_t scn[SEQ_NPAT][PRJ_SCN] __attribute__((section(".lowbss")));   /* (not cleared: new_project does) */
/* a name from the editor: 6 characters at most, upper case, the font's (space to _), leading spaces dropped, 0 after */
COLD static void ed_name(uint8_t *d, int cap, const uint8_t *r, uint32_t n)
{
    uint32_t i = 0; int j = 0;
    while (i < n && r[i] == ' ') i++;
    for (; j < cap && i < n; j++, i++) { int ch = r[i]; if (ch >= 'a' && ch <= 'z') ch -= 32; if (ch < 32 || ch > 95) break; d[j] = (uint8_t)ch; }
    for (; j < cap; j++) d[j] = 0;
}
static uint8_t cln[NTRK][SEQ_NPAT][PRJ_CLN] __attribute__((section(".lowbss")));   /* each clip's name (6 characters, from the editor; new_project clears) */
static void kcell_reset(void) { memset(kvol, 100, sizeof kvol); memset(kpit, 0, sizeof kpit); memset(kdec, 127, sizeof kdec); memset(kply, 1, sizeof kply); }
/* a KIT of yours from the editor: its cells' sheet, the last 160 bytes of its data ("KCEL" at header +24):
 * each cell 10 bytes, its NAME (6, upper case), VOLUME 0..100, PITCH -24..24, DECAY 1..127 (127 none), PLAY 1..4 */
COLD static const uint8_t *kit_sheet(int src)
{
    const uint8_t *h = smp_user_slot(src - 1);
    if (!h || !flash_xip_on() || h[24] != 'K' || h[25] != 'C' || h[26] != 'E' || h[27] != 'L') return 0;
    uint32_t len = h[16] | h[17] << 8 | h[18] << 16 | (uint32_t)h[19] << 24;
    return len >= 160u ? h + 512u + len - 160u : 0;
}
COLD static void kit_sheet_load(int src)              /* its settings into the cells (the sound or SOURCE chosen, the kit sent) */
{
    const uint8_t *s = kit_sheet(src);
    if (!s) return;
    ktog_stop();
    for (int c = 0; c < 16; c++, s += 10) {
        int p = (int8_t)s[7];
        kvol[c] = s[6] > 100 ? 100 : s[6]; kpit[c] = (int8_t)(p < -24 ? -24 : p > 24 ? 24 : p);
        kdec[c] = s[8] < 1 ? 1 : s[8] > 127 ? 127 : s[8]; kply[c] = s[9] < 1 ? 1 : s[9] > 4 ? 4 : s[9];
    }
}
static uint8_t ukit[UKIT_N][16][GB_DV_N] __attribute__((section(".lowbss"))), ukit_ok;   /* (not cleared: ukit_ok says it was filled) */
COLD static void dk_turn(gb_patch *p, int lane, int f, int d);
COLD __attribute__((noinline)) static void ed_cell(int a, int b, int c, uint8_t *q);
COLD static void kit_choose(int k);
/* the KIT knob's order: INIT, the factory kits, yours */
COLD static int kit_pos(int k) { return k > UKIT_N ? k - UKIT_N : k ? k + DRUM_NFKIT : 0; }
COLD static int kit_at(int i) { return i > DRUM_NFKIT ? i - DRUM_NFKIT : i ? i + UKIT_N : 0; }
COLD static char *kit_name(char *q, int k)              /* kit k's name: INIT, KIT 1..4, 606 707 808 909 BREAK */
{ if (k > UKIT_N) return put_s(q, drum_fkit_names[k - UKIT_N - 1]); if (!k) return put_s(q, "INIT"); q = put_s(q, "KIT "); return put_u(q, (uint32_t)k); }
COLD static void kit_clear(int k);
COLD static int kit_blank(int k);
/* the tracks' names: DUST the sampler, HALO the pads and keys, ACID the 303, PULSE the drums */
static const char *const TRK_NAME[4] = { "DUST", "HALO", "ACID", "PULSE" };
static uint8_t glue_sel = 3;                       /* GLO > GLUE: the track KNOB 2 shows (PULSE first: the kick) */
/* what GLUE and the limiter take off the mix now, in tenths of a dB (the meter on GLUE and TRACKS) */
static int gr_db10(void)
{
    float lg = S.lim_gain > 1e-3f ? S.lim_gain : 1e-3f, glue = 0.0f;
    if (S.glue > 0.0f && S.glue_env > 1e-5f) {      /* GLUE's own, as engine/sound.c glue_block reckons it: 2:1 over its
                                                       threshold (its make-up left out) */
        float over = 6.0206f * fm_log2f(S.glue_env) + 24.0f * S.glue;
        glue = over > 0.0f ? 0.5f * over : 0.0f;
    }
    float d = glue + 6.0206f * fm_log2f(1.0f / lg);
    int t = (int)(d * 10.0f + 0.5f);
    return t < 1 ? 0 : t > 600 ? 600 : t;
}
/* each track its instrument, and only that: DUST the sampler and its slices, HALO FM6 (the DX7 voices), ACID the 303, PULSE
 * the drums. SOUNDS, PRESETS, a MIDI program and the web editor offer a track its own sounds only */
static int trk_takes(int t, int eng)
{
    switch (t) { case 0: return eng == ENG_SAMPLE || eng == ENG_SLICE; case 1: return eng == ENG_FM6; case 2: return eng == ENG_ACID; default: return eng == ENG_DRUM; }
}
/* a sound, as a number (a track's preset_of, a clip's, a favourite): a factory one (presets.c), or its family's first + its place there */
#define FB_BASE 2000                     /* your DX7 bank 1 (US_BASE, your 32 places: app/usersnd.h) */
#define LP_BASE 2100                     /* the 128 DX7 voices of the firmware (app/love_pads.c): PADS CLASSIC, FREE, TRIBUTE, KEYS DX7 */
#define SM_BASE 2250                     /* your sample slots, as DUST's sounds */
#define FB2_BASE 2300                    /* your DX7 banks 2..8 */
#define HB_BASE 2600                     /* HALO's factory bank, the next 32 of love_pads.c */
#define KT_BASE 3000                     /* PULSE's kits: INIT, yours, 606 707 808 909 BREAK */
#define FB_NBK 8                         /* your DX7 banks, each named, in the sample pool (its slots POOL_B1, POOL_BK..) */
#define FB_NV ((int)XB_NV)               /* a bank's voices */
enum { SF_NONE, SF_FACT, SF_YOURS, SF_BANK, SF_DX7, SF_SLOT, SF_KIT };
COLD static int snd_fam(int f, int *k)   /* the sound f: its family, *k its place there (a bank's voice: the bank x 32 + its slot) */
{
    static const struct { int16_t at; uint8_t n, k0, fam; } F[] = {
        { US_BASE, US_N, 0, SF_YOURS }, { FB_BASE, FB_NV, 0, SF_BANK }, { FB2_BASE, (FB_NBK - 1) * FB_NV, FB_NV, SF_BANK }, { LP_BASE, LOVE_HALO, 0, SF_DX7 },
        { HB_BASE, LOVE_PADS_N - LOVE_HALO, LOVE_HALO, SF_DX7 }, { SM_BASE, SMP_NUSR, 0, SF_SLOT }, { KT_BASE, NKIT, 0, SF_KIT } };
    *k = f;
    if (f >= 0 && f < gb_npresets) return SF_FACT;
    for (unsigned i = 0; i < sizeof F / sizeof *F; i++) if (f >= F[i].at && f < F[i].at + F[i].n) { *k = f - F[i].at + F[i].k0; return F[i].fam; }
    return SF_NONE;
}
static int bank_id(int k) { return k < FB_NV ? FB_BASE + k : FB2_BASE + k - FB_NV; }
static int dx7_id(int k) { return k < LOVE_HALO ? LP_BASE + k : HB_BASE + k - LOVE_HALO; }
/* the sound track t plays, or comes from; -1: its own */
static int snd_cur(int t) { return preset_origin(preset_of[t]); }
/* the kit PULSE plays: its sound, so each clip its own (one for all until 6.0: a clip on the 808 while KIT 1 was the last chosen wrote
 * the 808's sound into KIT 1 at the first knob) */
COLD static int kit_now(void) { int k; return snd_fam(snd_cur(MIDI_DRUM_TRACK), &k) == SF_KIT ? k : 0; }
/* a DX7 voice's name (its VMEM's last 10 bytes) as shown: read where it is when asked; the last ones asked in a few rotating places */
static char nm_ring[4][11]; static uint8_t nm_at;
COLD static char *vmem_name(const uint8_t *m)            /* (a space at most between its words; no star before it: here that is a sound edited) */
{
    char *n = nm_ring[nm_at++ & 3u]; int e = 0;
    for (int i = 0; i < 10; i++) {
        int c = m[i] & 127; if (c >= 'a' && c <= 'z') c -= 32; if (c < 32 || c > 95) c = ' ';
        if (e ? c != ' ' || n[e - 1] != ' ' : c != ' ' && c != '*') n[e++] = (char)c;
    }
    if (e && n[e - 1] == ' ') e--;
    n[e] = 0; return n;
}
/* the pool's slot k as the player sees it: its sample's name, else U1..U24 */
COLD static const char *usr_label(int k)
{
    static char b[10];
    if (k >= 0 && k < SMP_NUSR && smp_user_name(k, b)[0]) return b;
    if (k < 0 || k >= SMP_NUSR) return "?";
    b[0] = 'U'; *put_u(b + 1, (uint32_t)k + 1u) = 0; return b;
}
#define FB_GAIN 0.75f
static uint32_t fb_at[FB_NBK], fb_used[FB_NBK];       /* each bank: its voices' flash address (0: none), the slots used */
static char fb_bn[FB_NBK][11];                         /* its name (the editor's; none: DX7, DX7 2..) */
COLD static int fb_slot(int b) { return b ? POOL_BK + b - 1 : POOL_B1; }   /* its place in the pool's directory */
static struct { int16_t k; char n[11]; } fb_nc[16];  /* the bank voices' names last read (k: the voice + 1, 0 none) */
/* an FM6 track's PTCH, in the engine's own range (never the 0..127 of the shared values: B1 would be
 * taken for B23) */
static int fm6_ptch(int t) { return (int)gb_ev(&S.trk[t].patch, 7); }
COLD static int fbb_ok(int k) { int b = k / FB_NV, s = k % FB_NV; return fb_at[b] && ((fb_used[b] >> s) & 1u); }   /* your banks' voice k is there */
COLD static const char *fbv_name(int k)
{
    static char b[8]; char *c = fb_nc[k & 15].n;
    if (fb_nc[k & 15].k != k + 1) {                      /* (read from the flash: the window back on after) */
        uint32_t m[3]; c[0] = 0;
        if (fbb_ok(k) && !flash_read(fb_at[k / FB_NV] + (uint32_t)(k % FB_NV) * 128u + 118u, m, 10)) memcpy(c, vmem_name((const uint8_t *)m), 11);
        fb_nc[k & 15].k = (int16_t)(k + 1);
    }
    if (c[0]) return c;
    *put_u(put_s(b, "DX7 "), (uint32_t)(k % FB_NV) + 1u) = 0; return b;
}
/* the engine the sound f plays with (-1: no such sound): trk_takes says whose track it is for. (A bank's voice: whether the bank is there
 * or not, a project may wait for it) */
COLD static int snd_eng(int f)
{
    int k;
    switch (snd_fam(f, &k)) {
    case SF_FACT: return gb_presets[k].engine;
    case SF_YOURS: return us_used(k) ? us_eng[k] : -1;
    case SF_BANK: case SF_DX7: return ENG_FM6;
    case SF_SLOT: return smp_user_nz(k) ? ENG_SLICE : -1;
    case SF_KIT: return ENG_DRUM;
    default: return -1;
    }
}
COLD static const char *dust_src(void); COLD static void dust_from(void);
COLD static const char *snd_name(int f)
{
    static char b[8]; int k;
    switch (snd_fam(f, &k)) {
    case SF_FACT: return trk_takes(0, gb_presets[k].engine) ? dust_src() : gb_presets[k].name;   /* (DUST has no factory sounds: what its modes start from) */
    case SF_YOURS: return us_name(k);
    case SF_BANK: return fbv_name(k);
    case SF_DX7: return vmem_name(&love_pads[k][118]);
    case SF_SLOT: return usr_label(k);
    case SF_KIT: *kit_name(b, k) = 0; return b;
    default: return "";
    }
}
/* your favourites: 16 places, the first category of SOUNDS; kept with your sounds. HALO's and ACID's, and your places: what stays what it
 * is (not DUST's slots, nor PULSE's kits) */
COLD static int fav_ok(int f)
{
    int k, m = snd_fam(f, &k), e = snd_eng(f);
    return m == SF_FACT ? e == ENG_FM6 || e == ENG_ACID : m == SF_YOURS ? e >= 0 : m == SF_BANK ? fbb_ok(k) : m == SF_DX7;
}
COLD static int fav_at(int f) { for (int i = 0; i < US_NFAV; i++) if (us_fav[i] == f) return i; return -1; }
/* SOUNDS (what PRESETS opens): the track's sounds by category, 16 a page; the keys always play. CAT and PRESETS go through them in this order;
 * a track shows those it has something in (sb_cat_ok) */
enum { SB_FAV, SB_FACT, SB_USER, SB_BANK, SB_LP0 = SB_BANK + FB_NBK, SB_SMP = SB_LP0 + LOVE_PADS_NBANK, SB_NCAT = SB_SMP + 3 };   /* (SB_BANK..: your 8 banks; SB_LP0..: the firmware's
                                                          * DX7 voices, 32 each; SB_SMP..: KITS, PULSE's or your slots', then SLICES SAMPLES) */
static uint8_t sb_cat, sb_pg, sb_n, sb_was, fav_dirty;    /* sb_n: the category's places; sb_was: the page was shown last round */
static int8_t sb_trk = -1, sb_back = -1;                           /* the track it shows; the page PRESETS opened it from (-1: EDIT did) */
static int16_t sb_o[16];                                           /* the page's sounds (-1: none there) */
static uint32_t sb_t, fav_t;
/* a slot of yours by kind: 0 a kit (sent as one), 1 a break
 * or sound cut (SLICE), 2 one sound (SAMPLE, an instrument); -1 empty */
COLD static int sm_kind(int k)
{
    int z = smp_user_nz(k); const smp_zone *a = smp_zone_of(SMP_USR | (uint32_t)k << 5);
    return !z ? -1 : kit_sheet(k + 1) ? 0 : z == 1 || a->hi > a->lo ? 2 : 1;   /* (an instrument: one zone, or zones over key ranges; a kit's and a break's: a key each) */
}
COLD static int sb_list(int t, int c, int first, int16_t *o)       /* track t's category c: its 16 sounds from `first`; its places */
{
    int n = 0;
    for (int i = 0; i < 16; i++) o[i] = -1;
#define PUT(f) do { if (n >= first && n < first + 16) o[n - first] = (int16_t)(f); n++; } while (0)
    if (is_drum(t)) { if (c == SB_SMP) for (int i = 0; i < NKIT; i++) PUT(KT_BASE + kit_at(i)); }
    else if (c == SB_FAV) for (int i = 0; i < US_NFAV; i++) PUT(fav_ok(us_fav[i]) && trk_takes(t, snd_eng(us_fav[i])) ? us_fav[i] : -1);
    else if (c == SB_FACT) {                                       /* (by kind; HALO: its bank after. DUST: none, its sounds are your slots) */
        for (int k = 0; t && k < K_N; k++) for (int i = 0; i < gb_npresets; i++) if (gb_presets[i].kind == k && trk_takes(t, gb_presets[i].engine)) PUT(i);
        for (int k = LOVE_HALO; trk_takes(t, ENG_FM6) && k < LOVE_PADS_N; k++) PUT(dx7_id(k));
    } else if (c == SB_USER) for (int k = 0; k < US_N; k++) PUT(trk_takes(t, snd_eng(US_BASE + k)) ? US_BASE + k : -1);
    else if (c >= SB_SMP) { for (int k = 0; !t && k < SMP_NUSR; k++) if (sm_kind(k) == c - SB_SMP) PUT(SM_BASE + k); }
    else if (!trk_takes(t, ENG_FM6)) return 0;
    else if (c >= SB_LP0) for (int k = 0; k < 32; k++) PUT(dx7_id((c - SB_LP0) * 32 + k));
    else { int b = c - SB_BANK; for (int k = 0; fb_at[b] && fb_used[b] && k < FB_NV; k++) PUT(fbb_ok(b * FB_NV + k) ? bank_id(b * FB_NV + k) : -1); }
#undef PUT
    return n;
}
COLD static const char *sb_cat_name(int c)
{
    static const char *const N[3] = { "FAVS", "FACTORY", "YOURS" }, *const DX[LOVE_PADS_NBANK] = { "PADS CLASSIC", "PADS FREE", "PADS TRIBUTE", "KEYS DX7" },
                      *const SL[3] = { "KITS", "SLICES", "SAMPLES" };
    static char d[8]; int b = c - SB_BANK;
    if (c >= SB_SMP) return SL[c - SB_SMP];
    if (c >= SB_LP0) return DX[c - SB_LP0];
    if (b < 0) return N[c];
    if (fb_bn[b][0]) return fb_bn[b];                              /* (your bank's: the editor's, else DX7, DX7 2..) */
    char *q = put_s(d, "DX7"); if (b) q = put_u(put_s(q, " "), (uint32_t)b + 1u);
    *q = 0; return d;
}
/* the sound f in SOUNDS: its place in FAVS while that is shown (*cat) and has it, else in its own category (*cat); -1: in none */
COLD static int sb_where(int f, int *cat)
{
    int k, n; int16_t o[16];
    if (*cat == SB_FAV && fav_at(f) >= 0) return fav_at(f);
    switch (snd_fam(f, &k)) {
    case SF_FACT: *cat = SB_FACT; break;
    case SF_YOURS: *cat = SB_USER; break;
    case SF_BANK: *cat = SB_BANK + k / FB_NV; break;
    case SF_DX7: *cat = k < LOVE_HALO ? SB_LP0 + k / 32 : SB_FACT; break;
    case SF_SLOT: if (sm_kind(k) < 0) return -1; *cat = SB_SMP + sm_kind(k); break;
    case SF_KIT: *cat = SB_SMP; break;
    default: return -1;
    }
    for (int p = 0; ; p += 16) {
        n = sb_list(trk, *cat, p, o);
        for (int i = 0; i < 16; i++) if (o[i] == f) return p + i;
        if (p + 16 >= n) return -1;
    }
}
/* the arpeggiator's run: the notes held (as pressed), what sounds, the grid */
static struct { uint8_t n, note[16], vel[16], keys, latched; int trk; uint32_t grid, at, off_at; uint8_t snd[4], nsnd; uint32_t step, rnd; int walk; } A = { .trk = -1, .rnd = 0x9E3779B9u };
/* OMNI's HARP (app/harp.h): the white keys held, by their string; the note the step at plays, worked out ahead (ready:
 * harp_next, in the flash) so that a save does not stop it; what sounds; seed: this run's chance */
static uint8_t lo_n;                                          /* the low part's entries (below) */
static struct { int8_t key[HARP_KEYS]; uint8_t n, keys, latched, vel, nsnd, snd[4], ready, nx, nxt[4], nvel, twice, go, again, avel, bass, rec, slide, tie, join; uint16_t iv; uint32_t org, grid, at, on_at, off_at, again_at, ch_at, step, seed; int walk, nwalk; } H;
/* ACID's RIFF (app/riff.h; its settings: arpc[2] and rf): the keys held, what sounds (tie: it slides into the next note), the next one
 * worked out ahead as HARP's */
static uint8_t rf[RF_N];
static struct { uint8_t note[16], n, vel, keys, latched, on, snd, tie, ready, nx, nvel, slide, twice, go, first, again, fresh, over; uint16_t iv; uint32_t org, grid, at, off_at, again_at, step; int walk, nwalk; } F;
static int arp_on(int t) { return t >= 0 && t < NTRK && !is_drum(t) && arpc[t].mode != AM_OFF; }

/* ---------------------------------------------------------------- MIDI out (app/midi.c; the wires: hal/fm1/usb.c,
 * hal/fm1/uart.c). Every note the firmware starts goes through play_on / play_off: the keys' are sent with OUT
 * KEYS, the sequencer's, the arpeggiator's and the rolls' with OUT SEQ too; MIDI's own notes are never sent back */
static midi_cfg MC;
static int out_seq;                          /* (set while the rolls play: their notes count as the sequencer's) */
static uint16_t midi_last;                   /* the last note or CC: channel << 8 | number (the screen) */
static void midi_out(uint8_t a, uint8_t b, uint8_t c, int n)
{
    if (!usb_midi_ready()) return;
    uint8_t m[3] = { a, b, c }, pk[4];
    midi_usb_packet(m, n, pk); usb_midi_put(pk);
}
/* the notes just sent (USB), to know them if the computer sends them back (a DAW's track monitored, or thru): an OMNI chord
 * played again by its own echo is another chord, and so on without end. A note that comes back to the track it left, the same force, within
 * 0.25 s, is not played */
static struct { uint8_t n, v, t, on; uint32_t at; } eo[32] __attribute__((section(".lowbss"))); static uint8_t eo_at;
COLD static int echo_back(int t, int n, int v, uint32_t now)
{
    for (int i = 0; i < 32; i++) if (eo[i].on && eo[i].n == n && eo[i].t == t && eo[i].v == v) {
        if ((uint32_t)(now - eo[i].at) >= 250000u * lsb) { eo[i].on = 0; continue; }
        eo[i].on = 0; return 1;
    }
    return 0;
}
static void out_note(gb_owner o, int t, int n, int vel, int on)
{
    int kind = o >> 8, seqlike = kind == OWN_SEQ || kind == OWN_ARP || (kind == OWN_KEY && out_seq);
    if (MC.out == MIDI_OUT_OFF || t < 0 || t >= NTRK || (kind != OWN_KEY && !seqlike)) return;
    if (seqlike && MC.out != MIDI_OUT_SEQ) return;
    if (is_drum(t)) n = midi_drum_out(n, MC.dmap);
    if (n < 0 || n > 127) return;
    vel = vel < 1 ? 1 : vel > 127 ? 127 : vel;
    eo[eo_at & 31].n = (uint8_t)n; eo[eo_at & 31].v = (uint8_t)(on ? vel : 0); eo[eo_at & 31].t = (uint8_t)t; eo[eo_at & 31].at = time_ticks(); eo[eo_at++ & 31].on = 1;
    midi_out((uint8_t)((on ? 0x90 : 0x80) | midi_ch_of_track(t)), (uint8_t)n, (uint8_t)(on ? vel : 64), 3);
}
/* DUST on KIT: the sound note n plays (its cell, 0..15; -1 none): slice (n - 60 + START) mod their count */
static int kit_count(const gb_patch *q)               /* (how many sounds, or slices, before they come round) */
{
    int src = gb_ev(q, 0), div = gb_ev(q, 1);
    if (slice_zone(src) < 0 || !slc_tabs[src].len) src = 0;
    const slc_tab *k = &slc_tabs[src];
    return k->brk ? k->brk : div < 4 ? 4 << div : k->non ? k->non : 1;
}
static int kit_cell(int t, int n)
{
    const gb_patch *q = &S.trk[t].patch;
    if (t || q->engine != ENG_SLICE || n < 60) return -1;
    int j = (n - 60 + gb_ev(q, 2)) % kit_count(q);
    return j < 16 ? j : -1;
}
/* a sound drawn: 112 peaks 0..180 of n samples from zone zi's start, on through the zones after it (a break: one a slice; at most 128 K decoded), kept
 * until it changes; 0 if none */
static uint8_t wv[112]; static uint32_t wv_key = 0xFFFFFFFFu;
COLD static int wave_of(uint32_t zi, uint32_t n)
{
    if (!n) n = smp_zone_of(zi)->n;
    if (!n || !gb_flash_ok || !smp_bank_ok()) return 0;
    uint32_t key = zi ^ (n << 13), m = n < 131072u ? n : 131072u, i = 0; int pk = 1;
    if (key == wv_key) return 1;
    wv_key = key; memset(wv, 0, sizeof wv);
    for (; i < m; zi++) {
        const smp_zone *z = smp_zone_of(zi); const uint8_t *d = smp_zone_data(zi) + z->off; smp_dec c = smp_key(d, 0);
        if (!z->n) break;
        while (i < m && c.pos < z->n) {
            int16_t x[64]; int k = z->n - c.pos < 64u ? (int)(z->n - c.pos) : 64;
            if (!(c.pos & 1023u)) audio_yield();             /* (17 ms in all: the sound served meanwhile) */
            smp_decode(d, &c, k, x, 1);
            for (int j = 0; j < k && i < m; j++, i++) {
                int a = (x[j] < 0 ? -x[j] : x[j]) >> 7, p = (int)((uint64_t)i * 112u / n);
                if (a > wv[p]) wv[p] = (uint8_t)a;
                if (a > pk) pk = a;
            }
        }
    }
    for (int c = 0; c < 112; c++) wv[c] = (uint8_t)(wv[c] * 180 / pk);
    return 1;
}
/* DUST's three modes: SAMPLE (ENG_SAMPLE), SLICE (a sound in one piece cut: the LOOP, a break of yours), KIT (a sound a
 * zone: the factory KIT, a kit of yours; each cell its own VOLUME PITCH DECAY PLAY) */
/* the MODE is the sound's own, kept in its SP_X0 (unused on SLICE):
 * 1..63 SLICE, 64..127 KIT, 0 not said: by the source's zones */
static int dust_kit(const gb_patch *q) { if (q->engine != ENG_SLICE) return 0; int x = gb_iv(q->p[SP_X0], 0, 127); return x ? x >= 64 : slice_nz(gb_ev(q, 0)) >= 2; }
__attribute__((noinline)) COLD static void kit_sheet_sent(int src)   /* a slot just written: DUST on it as KIT takes its sheet, its wave drawn anew */
{
    wv_key = 0xFFFFFFFFu;
    if (dust_kit(&S.trk[0].patch) && gb_ev(&S.trk[0].patch, 0) == src) kit_sheet_load(src);
}
static int kit_on(int t) { return !t && dust_kit(&S.trk[0].patch); }   /* DUST on KIT */
static int has_grid(int t) { return is_drum(t) || kit_on(t); }         /* the tracks with a GRID: a sound a row */
static int dust_slice(const gb_patch *q) { return q->engine == ENG_SLICE && !dust_kit(q); }
/* what ACID plays goes through OMNI's chord here, the clip, the keys, MIDI, RIFF alike (SUS's ACID: om_sh), and out by MIDI so */
static void ac_end(gb_owner o, int m)                       /* (another of the same player's that sounds the same: it goes on) */
{
    for (int i = 0; i < ac_n; i++) if (ac[i].o == o && ac[i].m == m) return;
    snd_note_off(&S, o, 2, m); out_note(o, 2, m, 0, 0);
}
static int ac_drop(gb_owner o, int n)                       /* out of the list: what it sounded as, -1 */
{
    int i = 0, m; while (i < ac_n && (ac[i].o != o || ac[i].n != n)) i++;
    if (i == ac_n) return -1;
    m = ac[i].m; for (ac_n--; i < ac_n; i++) ac[i] = ac[i + 1];
    return m;
}
static int ac_on(gb_owner o, int n, float vel)
{
    int m = n + om_over(n), was = ac_drop(o, n);
    if ((unsigned)m > 127u) m = n;
    if (was >= 0 && was != m) ac_end(o, was);
    if (ac_n == 8) { gb_owner q = ac[0].o; ac_end(q, ac_drop(q, ac[0].n)); }
    ac[ac_n].o = o; ac[ac_n].n = (uint8_t)n; ac[ac_n].m = (uint8_t)m; ac[ac_n++].v = (uint8_t)(vel * 127.0f + 0.5f);
    return m;
}
/* a step's decay (DEC, and SUS where the sound has one: the level held), by engine: once the step is over the note still sounds: the lock
 * stays till the track's next note. dl: 1..127 locked on this step (its value), 255 staying */
RAMCONST static const uint8_t DEC_K[2][ENG_N] = { { [ENG_FM6] = SP_X1, [ENG_DRUM] = SP_E2, [ENG_SAMPLE] = SP_DEC, [ENG_SLICE] = SP_E6, [ENG_ACID] = SP_E3 },
                                              { [ENG_FM6] = SP_X2, [ENG_DRUM] = SP_E2, [ENG_SAMPLE] = SP_SUS, [ENG_SLICE] = SP_E6, [ENG_ACID] = SP_E3 } };
static uint8_t dl[NTRK];
__attribute__((noinline)) static void dec_swap(int t, float *to, const float *from) { int e = S.trk[t].patch.engine, a = DEC_K[0][e], b = DEC_K[1][e]; to[a] = from[a]; to[b] = from[b]; }
static void play_on(gb_owner o, int t, int n, float vel)
{
    if (dl[t] == 255) { dl[t] = 0; dec_swap(t, S.trk[t].patch.p, base[t]); }
    if (t == 2) n = ac_on(o, n, vel);
    int c = kit_cell(t, n);
    if (c >= 0) {
        int kit = dust_kit(&S.trk[t].patch);
        slc_cells[c].pitch = kit ? kpit[c] : 0; slc_cells[c].dec = dl[t] ? dl[t] : kit ? kdec[c] : 0; slc_cells[c].trig = kit ? (kply[c] > 3 ? 3 : kply[c]) : 0;
        if (kit) {
            vel *= (float)kvol[c] * 0.01f;
            if (kply[c] == 4) {                          /* TOGGLE: the second tap stops it */
                if ((ktog >> c) & 1u) { ktog &= (uint16_t)~(1u << c); snd_note_off(&S, ktog_o[c], t, ktog_n[c]); out_note(ktog_o[c], t, ktog_n[c], 0, 0); return; }
                ktog |= (uint16_t)(1u << c); ktog_o[c] = o; ktog_n[c] = (uint8_t)n;
            }
        }
    }
    snd_note_on(&S, o, t, n, vel); out_note(o, t, n, (int)(vel * 127.0f + 0.5f), 1);
}
COLD static void ktog_stop(void)                                  /* the TOGGLE cells on: stopped (another sound, MODE, SOURCE) */
{
    for (int c = 0; c < 16; c++) if ((ktog >> c) & 1u) { snd_note_off(&S, ktog_o[c], 0, ktog_n[c]); out_note(ktog_o[c], 0, ktog_n[c], 0, 0); }
    ktog = 0;
}
static void play_off(gb_owner o, int t, int n)
{
    if (t == 2) { int m = ac_drop(o, n); if (m >= 0) ac_end(o, m); return; }
    int c = kit_cell(t, n);
    if (c >= 0 && kply[c] == 4 && dust_kit(&S.trk[t].patch) && ((ktog >> c) & 1u)) return;   /* (TOGGLE: on until tapped again) */
    snd_note_off(&S, o, t, n); out_note(o, t, n, 0, 0);
}

/* ---------------------------------------------------------------- the sequencer to the sound */
static uint8_t solo[NTRK];
static int solo_any(void) { for (int t = 0; t < NTRK; t++) if (solo[t]) return 1; return 0; }
static void sq_mark(int t, int n, int on);                          /* (the keys lit by what the sequencer plays) */
static uint16_t dm_live;                                              /* the drums' live mutes (EDIT + a black key, then a white key) */
/* the strum's queue (strum_step): the notes to come, by what plays them: a key 0..26, or */
enum { ST_LOW = 99, ST_SM, ST_CLIP };                         /* SPLIT's low part (PITCH's STRUM); OMNI's STRUM: its chord's, the clip's */
static void sm_off(int key, int n);
/* is the event i of HALO's clip one of an OMNI chord's: its bass, or a note over it struck with one (a melody there is none) */
static int om_ev_chord(const seq_pat *p, int i)
{
    int x = p->ev[i].note - harm[1].transpose, at = p->ev[i].tick;
    if (x >= 36 && x < 48) return 1;
    if (x < 54 || x >= 66) return 0;
    for (int j = i; j-- > 0 && at - p->ev[j].tick < 12; ) { int y = p->ev[j].note - harm[1].transpose; if (y >= 36 && y < 48) return 1; }
    for (int j = i + 1; j < p->n && p->ev[j].tick - at < 12; j++) { int y = p->ev[j].note - harm[1].transpose; if (y >= 36 && y < 48) return 1; }
    return 0;
}
static int om_hush(int n)                                             /* the clip's note n, now: a chord's */
{
    if (om[OMV_MODE] != OM_OMNI || !rec_notes(1, 1)) return 0;
    const seq_track *k = &Q.t[1]; const seq_pat *p = &k->pat[k->cur]; int len = p->steps * SEQ_TPS, now = (int)((seq_local(&Q, 1, Q.tick) - k->origin) % (uint32_t)len);
    for (int i = 0; i < p->n; i++) if (p->ev[i].note == n) { int d = (p->ev[i].tick - now + len) % len; if ((d < SEQ_TPS || len - d < SEQ_TPS) && om_ev_chord(p, i)) return 1; }
    return 0;
}
static int halo_slid(int n);
static void sq_on(seq_t *s, int t, int n, int v)
{
    (void)s;
    if (t < NTRK && solo_any() && !solo[t]) return;                    /* a solo: the others are not heard */
    if (S.trk[t].patch.engine == ENG_DRUM && (((S.trk[t].patch.dmute | dm_live) >> (n & 15)) & 1u)) return;   /* a drum sound muted */
    if (t == 1 && lo_n && !au.on && Q.recording && Q.rec_trk == 1 && om_hush(n)) return;   /* (the chord in the hands is being recorded: the clip's under it, that it replaces, is not heard; AUTO leaves the clip its own) */
    sq_mark(t, n, 1);
    if (t == 1 && om[OMV_MODE] == OM_OMNI) {                             /* (OMNI: the chords of HALO's own clip, for the white keys and ACID: om_clip) */
        int x = n - harm[1].transpose;
        if (cq.tick != Q.tick) { if (om_struck()) om_clip(); cq.tick = Q.tick; cq.bass = 0; cq.up = 0; cq.seen = 0; }
        if (x >= 36 && x < 48) { if (!cq.bass || x < cq.bass) cq.bass = (uint8_t)x; } else if (x >= 54 && x < 66) cq.up |= (uint16_t)(1u << (x % 12));
        if (cq_keep(n, (v & SEQ_ON_ACC) ? 159 : v & 127)) return;
    }
    if (t == 2 && om_struck()) om_clip();                                /* (on the chord's own beat already) */
    if (t == 1 && (v & SEQ_ON_SLID) && flash_xip_on() && halo_slid(n)) return;
    float vel = (v & SEQ_ON_ACC) ? 1.25f : (float)(v & 127) * (1.0f / 127.0f);   /* ACCENT: harder than 127 */
    snd_slide(&S, t, (v & SEQ_ON_SLID) != 0);                             /* after a SLIDE: a glide to it */
    play_on(GB_OWNER(OWN_SEQ, t), t, n, vel);
    snd_slide(&S, t, 0);
}
static void sq_off(seq_t *s, int t, int n)
{
    (void)s;
    sq_mark(t, n, 0); if (t == 1) sm_off(ST_CLIP, n); if (t == 1 && cq_keep(n, 0)) return;
    play_off(GB_OWNER(OWN_SEQ, t), t, n);
}
/* the track's mix under a lock (SEQ_LK_*): its own value kept while a lock holds it */
static float mix_own[NTRK][7] __attribute__((section(".lowbss"))); static uint8_t mix_held[NTRK];   /* (mix_own: read only where mix_held says it was written) */
RAMCONST static const uint16_t MIX_AT[7] = { __builtin_offsetof(gb_track, level), __builtin_offsetof(gb_track, pan),
    __builtin_offsetof(gb_track, send_cho), __builtin_offsetof(gb_track, send_dly), __builtin_offsetof(gb_track, send_rev), __builtin_offsetof(gb_track, filt), __builtin_offsetof(gb_track, lcut) };
static gb_smooth *mix_of(int t, int k) { return (gb_smooth *)((uint8_t *)&S.trk[t] + MIX_AT[k]); }
static void mix_back(int t)                                  /* its own values back */
{
    for (int k = 0; k < 7; k++) if ((mix_held[t] >> k) & 1u) sm_set(mix_of(t, k), mix_own[t][k]);
    mix_held[t] = 0;
}
/* the motion a hand has taken over (a bit a param): the clip's points of it wait till PLAY, another clip or REC. OMNI's GLISS in HALO's
 * clip (SEQ_LK_GLISS..): gl_has, the clip has it now; the settings its chords play with stand in om[] (gl_in), yours kept (gl_own) */
static uint8_t mo_off[NTRK][8], mo_said, gl_in, gl_own[5];
static int mo_is_off(int t, int k) { return (mo_off[t][(k >> 3) & 7] >> (k & 7)) & 1; }
static void gl_mine(void) { if (gl_in) { gl_in = 0; memcpy(om + OMV_GLISS, gl_own, sizeof gl_own); } }
static float mix_val(int k, int v) { return k == 5 ? (float)v * (2.0f / 255.0f) - 1.0f : (float)v * (1.0f / 255.0f); }
static void sq_locks(seq_t *s, int t, const seq_lock *lk, int n)
{
    (void)s;
    if (t >= NTRK) return;
    float *p = S.trk[t].patch.p, was[GB_NPARAM]; int dk = DEC_K[0][S.trk[t].patch.engine], had = dl[t];
    dec_swap(t, was, p); dl[t] = 0;
    for (int i = 0; i < GB_NPARAM; i++) p[i] = base[t][i];                /* the sound's own values back */
    mix_back(t);
    if (t == 1) gl_has = 0;
    for (int i = 0; i < n; i++) {
        int pi = lk[i].param & ~SEQ_LK_MOVE;
        if ((lk[i].param & SEQ_LK_MOVE) && mo_is_off(t, pi)) continue;
        if (pi < GB_NPARAM) { p[pi] = (float)lk[i].value * (1.0f / 255.0f); if (lk[i].param == dk && t != MIDI_DRUM_TRACK) dl[t] = (uint8_t)(lk[i].value >> 1 | 1); }
        else if (pi >= SEQ_LK_GLISS) { if (t == 1) gl_has = 1; }
        else if (pi >= SEQ_LK_LEVEL) {
            int k = pi - SEQ_LK_LEVEL;
            gb_smooth *m = mix_of(t, k);
            if (!((mix_held[t] >> k) & 1u)) { mix_own[t][k] = m->tgt; mix_held[t] |= (uint8_t)(1u << k); }
            sm_set(m, mix_val(k, lk[i].value));
        }
    }
    if (had && !dl[t]) { dec_swap(t, p, was); dl[t] = 255; }
}
static void base_from_sound(void) { for (int t = 0; t < NTRK; t++) { mix_held[t] = 0; for (int i = 0; i < GB_NPARAM; i++) base[t][i] = S.trk[t].patch.p[i]; } }   /* (another project: no lock holds its mix yet) */
COLD static int lock_own(int t, int k)                     /* a lock's starting value: the track's own */
{
    int h = halo_k(S.trk[t].patch.engine, k); if (h >= 0) return (halo_pic(t)->at[h] * 255 + 63) / 127;   /* (HALO's ADSR untouched: from the sound's own) */
    if (k < GB_NPARAM) return (int)(base[t][k] * 255.0f + 0.5f);
    int m = k - SEQ_LK_LEVEL; float x = ((mix_held[t] >> m) & 1u) ? mix_own[t][m] : mix_of(t, m)->tgt;
    return (int)((m == 5 ? (x + 1.0f) * 0.5f : x) * 255.0f + 0.5f);
}
static void base_of_track(int t) { mix_back(t); for (int i = 0; i < GB_NPARAM; i++) base[t][i] = S.trk[t].patch.p[i]; Q.t[t].lock_step = -1; }
/* each pattern's own sound (app/psound.h): the live sound is the current pattern's; a pattern change swaps them */
static psounds PS __attribute__((section(".lowbss")));          /* (ps_all fills it before it is read) */
COLD static void ps_all(void) { for (int t = 0; t < NTRK; t++) ps_fill(&PS, t, Q.t[t].cur, &S.trk[t].patch, base[t], preset_of[t]); }
static void ps_keep(int t) { ps_take(&PS, t, PS.cur[t], &S.trk[t].patch, base[t], preset_of[t]); }   /* live -> its pattern */
/* each track's current clip as when launched or last saved (a clip left keeps its changes, as in Live;
 * held + the F# on the right on LAUNCH: back to this) */
static seq_patbuf keep[NTRK] __attribute__((section(".lowbss")));   /* (seq_buf_init at the start) */
static int pat_used(int t, int w) { return Q.t[t].pat[w].n || Q.t[t].pat[w].nlock; }
COLD static int scn_used(int w) { int u = 0; for (int t = 0; t < NTRK; t++) u |= pat_used(t, w); return u; }
static void keep_take(int t) { seq_pat_assign(&Q, &Q.t[t].pat[Q.t[t].cur], &keep[t].h); }   /* (the saved one back in place) */
static void keep_of(int t) { seq_pat_assign(&Q, &keep[t].h, &Q.t[t].pat[Q.t[t].cur]); }
static void keep_all(void) { for (int t = 0; t < NTRK; t++) keep_of(t); }
static void commit_trk(int t) { keep_of(t); ps_keep(t); }   /* (saved: as it is now) */
/* (the Electribe 2's trap: a pattern left comes back as saved, its changes lost without a word) the current
 * pattern changed since saved: shown by a * after its number, and asked again before it is left */
static int pat_mod(int t)
{
    const seq_pat *a = &Q.t[t].pat[Q.t[t].cur], *b = &keep[t].h;
    if (Q.t[t].cur >= SEQ_NPAT) return 0;
    return a->n != b->n || a->steps != b->steps || a->nlock != b->nlock || memcmp(a->ev, b->ev, a->n * sizeof(seq_ev)) || memcmp(a->lk, b->lk, a->nlock * sizeof(seq_lock));
}
static void ps_follow(void)                         /* (in the audio block: the sequencer may have changed pattern) */
{
    for (int t = 0; t < NTRK; t++) {
        int cur = Q.t[t].cur, was = PS.cur[t];
        if (cur == was || cur >= SEQ_NPAT) continue;
        if (was < SEQ_NPAT) ps_take(&PS, t, was, &S.trk[t].patch, base[t], preset_of[t]);   /* (as in Live) the clip left: kept as it played, its sound too */
        keep_of(t);
        ps_give(&PS, t, cur, &S.trk[t].patch, base[t], &preset_of[t]);
        PS.cur[t] = (uint8_t)cur; Q.t[t].lock_step = -1;
    }
}
static void sq_switched(seq_t *q, int t) { (void)q; memset(mo_off[t], 0, sizeof mo_off[t]); ps_follow(); }   /* (before its first notes) */
static void sound_from_base(void)                                        /* (before a save: the own values) */
{
    for (int t = 0; t < NTRK; t++) { mix_back(t); for (int i = 0; i < GB_NPARAM; i++) S.trk[t].patch.p[i] = base[t][i]; Q.t[t].lock_step = -1; }
}

/* ---------------------------------------------------------------- the block, on one core or two */
static void roll_step(void);
static void arp_step(void); static void harp_step(void); static void riff_step(void);
static void strum_step(void);
static int click_on(void);
static float click_amp, click_ph, click_inc;
static uint32_t click_beat = 0xFFFFFFFFu;
static void click_block(int32_t *out)                   /* the metronome: a short tick, higher on the bar's first beat */
{
    if ((Q.playing && click_on()) || countin) {
        uint32_t beat = (Q.playing ? Q.tick : cin_ticks) / (4 * SEQ_TPS);
        if (beat != click_beat) { click_beat = beat; click_amp = 0.25f; click_ph = 0.0f; click_inc = (beat % 4u ? 1100.0f : 1650.0f) * GB_ISR; }
    } else click_beat = 0xFFFFFFFFu;
    if (click_amp < 0.001f) return;
    float g = S.master.cur * 2.0f;
    for (int n = 0; n < GB_BLOCK; n++) {
        float x = gb_sin_turn(click_ph) * click_amp * g * 8388607.0f;
        click_ph += click_inc; click_ph -= click_ph >= 1.0f ? 1.0f : 0.0f;
        click_amp *= 0.9985f;                                 /* (~15 ms) */
        for (int c = 0; c < 2; c++) { int64_t y = (int64_t)out[2 * n + c] + (int32_t)x; out[2 * n + c] = (int32_t)(y > 8388607 ? 8388607 : y < -8388608 ? -8388608 : y); }
    }
}
/* MENU > LOAD: where the time goes, added up over the half second (time_ticks): each track's voices (both cores,
 * the engine's vcost), core 0 waiting for core 2, core 2 at work (written by core 2 only, read while it is idle) */
static uint32_t ld_wait, ld_wall, half_ticks; static volatile uint32_t c1_busy;
static void job_voices(uint32_t arg) { (void)arg; uint32_t t = time_ticks(); snd_render_voices(&S, &busB, 1, 2); c1_busy += time_ticks() - t; }
/* ---------------------------------------------------------------- the device's settings (HOME held, SELECT) */
/* (the menu sorted) PANEL (LIGHTS, KEYS, NOTES, KNOB ACCEL), AUDIO (SPEAKER LOWCUT, USB AUDIO, USB RATE,
 * FILTER RESO), REC (DRUM PREVIEW), LOAD (2ND CORE). Kept with the projects (project_extra.home), taken at power-on only */
enum { HS_ACCEL, HS_LIGHTS, HS_KEYS, HS_NOTES, HS_LOWCUT, HS_USB, HS_RATE, HS_RESO, HS_DPREV, HS_CORE2, HS_N };
static uint8_t hs[HS_N] = { 1, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
static const uint8_t HS_MAX[HS_N] = { 1, 3, 3, 1, 1, 1, 2, 10, 1, 1 };
static uint8_t cal_ok, cal_btn[14], cal_enc[7]; static int8_t cal_dir[7];   /* the calibration (panel_map) */
static int home_sec, home_last = 1, home_key_used;     /* HOME held: the menu, sections 1..5 (the last one: home_last) */
static uint32_t t_home;
static int cal_step = -1;                              /* the calibration under way: its step (-1: none) */
/* MIDI: GLO > MIDI 3's REMOTE and FX channels (0 off, 1..16), the bend's range; MIDI LEARN's map (16 CCs,
 * each one value of one track, whatever channel it comes on): cc | track << 7 | code << 10, code 1..48 a sound value
 * (SP_* + 1), 49 LEVEL, 50 PAN, 51..53 the delay, reverb, chorus sends; 0 empty */
static uint8_t m_rmch, m_fxch, m_bend = 2;
/* REMOTE, FX CH: a channel (1-16, 0 off), never the LoVE programs' 11-15, they would take their CCs and notes */
COLD static int own_ch(int x) { return x >= 0 && x <= 16 && !(x > MIDI_CH_SURF && x <= MIDI_CH_PADS + 1) ? x : 0; }
#define ML_N 16
enum { ML_LEVEL = 49, ML_PAN, ML_DLY, ML_REV, ML_CHO };
static uint16_t ml_tab[ML_N];
static uint8_t ml_on, ml_pick, ml_trk, ml_code;        /* learning; a value picked (its track, its code) */
COLD static int ml_count(void);
COLD static int snd_load(int t, int f); COLD static void snd_say(int t); COLD static const char *trk_snd(int t);
static int us_place;                                   /* SAVE > USER: the place KNOB 1 is on */
COLD static void home_apply(void);
static int two;
static uint32_t c1_fail, c1_lost;   /* c1_lost: core 2 lost, 1 + the restarts tried since */
/* the clock in (SYNC EXT): while its pulses come, they move the sequencer; without them (0.5 s), our own tempo.
 * blk_t: the block's time, the half's start and its place in it (the blocks of a half are made in a burst) */
static midi_clock MK;
static uint32_t blk_t, blk_ticks;
static int ext_on(uint32_t now) { return MC.sync == MIDI_SYNC_EXT && mclk_alive(&MK, now); }
/* the clock out (CLK ON, SYNC INT): 24 pulses a beat at the tempo, stopped too (the other gear knows the tempo
 * before PLAY); START with the downbeat's pulse, STOP */
static uint8_t co_play; static uint32_t co_pulse; static float co_acc;
static void clock_out_block(void)
{
    if (!MC.clk_out || ext_on(blk_t) || !usb_midi_ready()) {
        if (co_play && usb_midi_ready()) midi_out(0xFC, 0, 0, 1);
        co_play = 0; co_acc = 0.0f; return;
    }
    if (Q.playing) {
        uint32_t p = Q.tick / 16u;                                 /* a pulse: 16 ticks (a beat: 384) */
        if (!co_play) { co_play = 1; co_pulse = p; midi_out(0xFA, 0, 0, 1); midi_out(0xF8, 0, 0, 1); return; }
        if (p < co_pulse) co_pulse = p;
        for (int i = 0; co_pulse < p && i < 8; i++) { co_pulse++; midi_out(0xF8, 0, 0, 1); }
        co_pulse = p;
    } else {
        if (co_play) { co_play = 0; midi_out(0xFC, 0, 0, 1); }
        co_acc += Q.bpm * (24.0f / 60.0f) / rate_hz * (float)GB_BLOCK;
        for (int i = 0; co_acc >= 1.0f && i < 8; i++) { co_acc -= 1.0f; midi_out(0xF8, 0, 0, 1); }
        if (co_acc >= 1.0f) co_acc = 0.0f;
    }
}
static void record_now(int t); COLD static void rec_set(int on, int t);
/* the mix's reverb on the second core (engine/sound.c snd_mix), as the voices; a failure as theirs */
static void (*par_fn)(void *); static void *par_arg;
static void job_par(uint32_t arg) { (void)arg; uint32_t t = time_ticks(); par_fn(par_arg); c1_busy += time_ticks() - t; }
static int par_run(void (*fn)(void *), void *arg) { if (!two || !hs[HS_CORE2]) return 0; par_fn = fn; par_arg = arg; return cpu1_run(job_par, 0); }
static int par_wait(void) { uint32_t t = time_ticks(); int r = cpu1_wait(4000u); ld_wait += time_ticks() - t; if (r == 0) return 0; cpu1_stop(); two = 0; c1_fail++; if (!c1_lost) c1_lost = 1; return -1; }
__attribute__((noinline)) static void render_block(int32_t *out)
{
    crumb.fx = (uint32_t)(S.pk.fx + 1); crumb.blocks = gb_blocks; crumb_at(W_SEQ);
    gb_flash_ok = (uint8_t)flash_xip_on();               /* (a save has the window off: the sample bank is not read) */
    if (!Q.playing) {                                    /* stopped: the arp's, the rolls', AUTO's and the count-in's own clock, at the tempo (a block is a tick or so: what is left over is kept) */
        static float left; left += Q.bpm * 4.0f * (float)SEQ_TPS / 60.0f / rate_hz * (float)GB_BLOCK;
        idle_ticks = (uint32_t)left; left -= (float)idle_ticks;
    }
    if (countin) {                                       /* the count-in: a bar of clicks at the tempo, then REC */
        cin_ticks += idle_ticks;
        if (cin_ticks >= SEQ_BAR) { countin = 0; record_now(cin_trk); }
    }
    ps_follow();                                         /* (a song's start, PLAY: the sound before the notes) */
    if (au.on == 1 && !au.ahead && om[OMV_ACID] && Q.playing && (int32_t)(Q.tick + 4u - au.at) >= 0 && flash_xip_on()) om_auto_ahead();
    if (Q.playing && ext_on(blk_t)) {
        /* at most twice the tempo (from the pulses' interval once known): a lag caught up, never a jump */
        uint64_t cap = MK.iv ? (uint64_t)blk_ticks * 2u * 65536u / MK.iv
                             : (uint64_t)(uint32_t)(Q.bpm * (24.0f / 60.0f) / rate_hz * (float)GB_BLOCK * 2.0f * 65536.0f);   /* (32 bits: no soft double here) */
        seq_advance_by(&Q, mclk_advance(&MK, blk_t, cap) * 16u);
    } else seq_advance(&Q, GB_BLOCK);
    clock_out_block();
    roll_step();
    arp_step();
    harp_step();
    riff_step();
    strum_step();
    /* the transport, for the master bus: a beat in frames, where this block starts in its bar (the punch-ins' grid) */
    float tpf = Q.bpm * 4.0f * (float)SEQ_TPS / 60.0f / rate_hz;           /* ticks a frame */
    S.beat = (float)(4 * SEQ_TPS) / tpf; S.playing = (uint8_t)Q.playing;
    if (Q.playing) {
        uint64_t in_bar = Q.pos % ((uint64_t)SEQ_BAR << 16);
        float g = (float)(uint32_t)(in_bar >> 8) * (1.0f / 256.0f) / tpf - (float)GB_BLOCK;
        S.bar = (uint32_t)(Q.pos / ((uint64_t)SEQ_BAR << 16));
        if (g < 0.0f) { g += 4.0f * S.beat; S.bar--; }
        S.grid = g;
    } else S.grid = -1.0f;
    for (int t = 0; t < SEQ_NTRK && t < GB_NTRACK; t++) { int w = Q.swing + Q.t[t].swing; S.trk[t].swing = (uint8_t)(w > 100 ? 100 : w); }
    crumb_at(W_VOICES);
    if (two && hs[HS_CORE2]) snd_split(&S);
    if (two && hs[HS_CORE2] && cpu1_run(job_voices, 0)) {
        snd_render_voices(&S, &busA, 0, 2);
        uint32_t tw = time_ticks(); int r = cpu1_wait(4000u); ld_wait += time_ticks() - tw;
        if (r != 0) { cpu1_stop(); two = 0; c1_fail++; if (!c1_lost) c1_lost = 1; snd_render_voices(&S, &busB, 1, 2); }
        crumb_at(W_MIX); snd_mix(&S, &busA, &busB, out);
    } else {
        snd_render_voices(&S, &busA, 0, 1);
        crumb_at(W_MIX); snd_mix(&S, &busA, 0, out);
    }
    crumb_at(W_USB);
    click_block(out);
    if (S.usb_full) {                                    /* USB AUDIO: the output, or (FULL) the mix before MASTER */
        static int32_t u[GB_BLOCK * 2];
        for (int n = 0; n < GB_BLOCK; n++) { u[2 * n] = (int32_t)(S.usb_l[n] * 8388607.0f); u[2 * n + 1] = (int32_t)(S.usb_r[n] * 8388607.0f); }
        usb_audio_put(u, GB_BLOCK);
    } else usb_audio_put(out, GB_BLOCK);
    /* the DAC 6 dB below the USB audio (at most -6 dBFS): above that the FM-1's analog stage clips the loud
     * lows. The USB copy, taken before, stays whole */
    for (int i = 0; i < 2 * GB_BLOCK; i++) out[i] >>= 1;
    if (S.lowcut) {   /* SPEAKER LOWCUT: the DAC's out only, after the
                       * USB audio has had its copy: a recording keeps its lows. Two one-pole high-passes (~110 Hz) */
        static float lc[4];
        for (int n = 0; n < GB_BLOCK; n++) for (int c = 0; c < 2; c++) {
            float x = (float)out[2 * n + c] * (1.0f / 8388607.0f), *a = lc + 2 * c;
            a[0] += (x - a[0]) * (1.0f / 64.0f); x -= a[0]; a[1] += (x - a[1]) * (1.0f / 64.0f); x -= a[1];
            x = x > 0.999f ? 0.999f : x < -0.999f ? -0.999f : x;
            out[2 * n + c] = (int32_t)(x * 8388607.0f);
        }
        for (int i = 0; i < 4; i++) lc[i] = gb_flush(lc[i]);
    }
}

/* ---------------------------------------------------------------- a new project: each track its instrument's first sound, empty
 * patterns (with_loop: the first loop, to hear something at once) */
static void preload(void);
COLD static void om_stop(void); COLD static void om_fresh(void);
static uint8_t dm_mode;                                    /* EDIT's white keys mute the drum sounds (EDIT + a black key) */
COLD static void new_project(int with_loop)
{
    static const char *const SOUND0[NTRK] = { "SOFT KEYS", "SOFT PAD", "ACID 303", "PULSE" };
    static const uint8_t TX0[7] = { 0, 64, 0, 40, 2, 0, 0 };   /* TEXTURE off */
    quiet_begin();
    dm_live = 0;                                           /* (the live mutes: a performance's, not the project's) */
    seq_init(&Q, rate_hz, 92.0f, &HIST); Q.nsw_trk = NTRK - 1;   /* (PULSE: its sounds' own swing) */
    Q.note_on = sq_on; Q.note_off = sq_off; Q.locks = sq_locks; Q.switched = sq_switched;
    snd_all_off(&S);
    for (int t = 0; t < NTRK; t++) {
        gb_track *k = &S.trk[t]; int np = 0;
        for (int i = 0; i < gb_npresets && !np; i++) { const char *a = gb_presets[i].name, *b = SOUND0[t]; while (*a && *a == *b) { a++; b++; } if (!*a && !*b) np = i; }
        preset_of[t] = t == MIDI_DRUM_TRACK ? KT_BASE : np; k->patch.engine = gb_presets[np].engine;   /* (PULSE: INIT) */
        preset_apply(&S, t, np);
        sm_set(&k->level, 0.45f); sm_set(&k->pan, 0.5f); sm_set(&k->filt, 0.0f); sm_set(&k->lcut, 0.0f);
        k->dst_type = GB_DST_TUBE; k->dst_tone = 64; k->dst_mix = 127;
        arpc[t] = (arp_cfg){ 0, 3, 1, 50, 0, 100, 0, 0 }; strum[t] = 0; vlead[t] = 0; solo[t] = 0;
        harm[t].root = 0; harm[t].scale = 0; harm[t].keys = KEYS_OFF; harm[t].chord = CH_OFF; harm[t].transpose = 0;
        seq_buf_init(&keep[t]); Q.t[t].quant = 100; S.duck_trk[t] = 100;   /* (a take on the steps; DUCK whole, every synth track) */
    }
    riff_default(&arpc[2], rf);
    S.dly_fb = 0.45f; S.rev_fb = 0.82f; S.dly_pp = 0; dly_div = 6; S.cho_depth = 0.5f; memcpy(fxv, FXV0, sizeof fxv); fxv_apply(); memcpy(S.tx, TX0, sizeof TX0);
    S.dust = S.duck = S.glue = S.tilt = S.lowsh = S.odrive = 0.0f; sm_set(&S.mfilt, 0.0f); S.pk_fade = 0; S.duck_len = 1; S.glue_excl = 0;   /* (the master flat, every track in GLUE) */
    if (!ukit_ok) { for (int k = 0; k < UKIT_N; k++) kit_clear(k); ukit_ok = 1; }   /* (your kits: NEW keeps them) */
    kcell_reset(); om_stop(); omni_default(om); om_fresh(); memset(scn, 0, sizeof scn); memset(cln, 0, sizeof cln);
    base_from_sound(); ps_all(); keep_all();
    if (with_loop) preload();
    quiet_end();
}
COLD static void preload(void)
{
    for (int st = 0; st < 16; st += 4) seq_step_toggle(&Q, 3, st, 0, 120);          /* kick */
    seq_step_toggle(&Q, 3, 4, 2, 110); seq_step_toggle(&Q, 3, 12, 2, 110);          /* snare */
    for (int st = 2; st < 16; st += 4) seq_step_toggle(&Q, 3, st, 4, 70);           /* hat */
    static const int BASS[16] = { 33, -1, 33, 45, -1, 33, -1, 43, 33, -1, 45, -1, 31, -1, 43, -1 };
    for (int st = 0; st < 16; st++) if (BASS[st] >= 0) seq_step_toggle(&Q, 2, st, BASS[st], 100);   /* (on the BASS track) */
    static const int CH[4][3] = { { 57, 60, 64 }, { 55, 59, 62 }, { 53, 57, 60 }, { 55, 59, 64 } };
    seq_set_len(&Q, 1, 64);
    for (int b = 0; b < 4; b++) for (int k = 0; k < 3; k++) seq_step_toggle(&Q, 1, b * 16, CH[b][k], 90);
    for (int i = 0; i < Q.t[1].pat[0].n; i++) if (Q.t[1].pat[0].ev[i].tick % (16 * SEQ_TPS) == 0) Q.t[1].pat[0].ev[i].len = 15 * SEQ_TPS;
    HIST.n_undo = HIST.n_redo = 0;                                                   /* not undoable */
}

/* ---------------------------------------------------------------- the keys: white key index, notes */
static int white_of[27];                    /* key 0..26 (F3..G5) -> white index 0..15, or -1 */
static int white_key[16];                   /* white index -> key */
COLD static void keys_map(void)
{
    int w = 0;
    for (int k = 0; k < 27; k++) {
        int n = (53 + k) % 12, white = n == 0 || n == 2 || n == 4 || n == 5 || n == 7 || n == 9 || n == 11;
        white_of[k] = white ? w : -1;
        if (white) white_key[w++] = k;
    }
}
static int oct, page, recording_armed, armed_page = -1;   /* the page REC was armed on: its screen there only */
/* the keys of what the sequencer plays on the track selected: the drums' hits always, a synth's
 * notes with MENU > PANEL > NOTES; each lit while it sounds, a hit for 0.1 s at least (lit_t: in 8 ms) */
static volatile uint32_t lit_on, lit_hit;
static volatile uint8_t lit_t[27];
static void sq_mark(int t, int n, int on)
{
    if (t != trk || (t == 1 && om[OMV_MODE])) return;    /* (HALO split: its keys do not play the notes they are) */
    int k = S.trk[t].patch.engine == ENG_DRUM ? white_key[n & 15] : n - 53 - 12 * oct;
    if (S.trk[t].patch.engine == ENG_SLICE) { int w = n - 60 - 16 * oct; k = w >= 0 && w < 16 ? white_key[w] : -1; }   /* (a slice a white key) */
    if (k < 0 || k > 26) return;
    if (!on) { lit_on &= ~(1u << k); return; }
    lit_on |= 1u << k; lit_hit |= 1u << k; lit_t[k] = (uint8_t)(time_ticks() / lsb >> 13);
}
static int last_notes[NTRK] = { 57, 57, 33, 0 };   /* each track's last note (what a step writes; drums: the pad) */
#define last_note last_notes[trk]
static int drum_note_of_key(int k) { while (k > 0 && white_of[k] < 0) k--; return white_of[k] < 0 ? 0 : white_of[k]; }
static int is_slice(int t) { return S.trk[t].patch.engine == ENG_SLICE; }
/* a key's note: the drums' pads by white key; SLICE: the 16 white
 * keys are 16 pads, slices 1-16 (note 60 up, engine/slice.c), OCT+ the next 16; else F3 up */
static int slice_note_of_key(int k) { int n = 60 + drum_note_of_key(k) + 16 * oct; return n < 0 ? 0 : n > 127 ? 127 : n; }
static int note_of_key(int k) { return is_drum(trk) ? drum_note_of_key(k) : is_slice(trk) ? slice_note_of_key(k) : 53 + k + 12 * oct; }
static ui_view V GB_LOWRAM;                /* (zeroed and filled at the start of each pass) */
/* a PULSE cell's name: its pad's (KICK..) while it
 * keeps its own MODEL, else what it plays now (SNARE, CYMBAL) */
COLD static const char *pad_name(int i)
{
    static const char MOD[DRUM_NMODEL][7] = { "DRUM", "SNARE", "CLAP", "HAT", "OPEN", "CYMBAL", "BELL" };
    int m = S.trk[MIDI_DRUM_TRACK].patch.dv[i &= 15][0];
    return m == PAD_MODEL[i] || m >= DRUM_NMODEL ? PAD[i] : MOD[m];
}
COLD static void note_name(char *p, int t, int n)
{
    if (is_drum(t)) { put_s(p, pad_name(n))[0] = 0; return; }
    int c = kit_on(t) ? kit_cell(t, n) : -1; const uint8_t *s = c < 0 ? 0 : kit_sheet(gb_ev(&S.trk[t].patch, 0));
    if (s && s[10 * c] > ' ') { int i = 0; for (s += 10 * c; i < 6 && s[i] >= ' ' && s[i] < 127; i++) *p++ = (char)s[i]; *p = 0; return; }   /* (KIT: the sound's name, given in the editor) */
    if (is_slice(t) && n >= 60) { p = put_s(p, "PAD "); p = put_u(p, (uint32_t)(n - 59)); *p = 0; return; }   /* (a slice, its pad) */
    p = put_s(p, harm_note_name[n % 12]);
    if (n < 12) *p++ = '-'; else p = put_u(p, (uint32_t)(n / 12 - 1));
    *p = 0;
}
/* the 11 black keys, low to high, the first a key k is (-1: a white one); on the drum track they pick a sound (a pair: the
 * same key again, the other) */
static const int8_t DB_KEY[11] = { 1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25 };
COLD static int black_of(int k) { for (int i = 0; i < 11; i++) if (DB_KEY[i] == k) return i; return -1; }
static const int8_t DB_A[11] = { 0, 2, 7, 3, 4, 5, 9, 11, 12, 13, 15 }, DB_B[11] = { 1, 8, 7, 3, 6, 5, 10, 11, 12, 14, 15 };
COLD static int drum_black(int k, int cur) { int i = black_of(k); return i < 0 ? -1 : cur == DB_A[i] ? DB_B[i] : DB_A[i]; }
COLD static int drum_black_key(int n) { for (int i = 0; i < 11; i++) if (DB_A[i] == n || DB_B[i] == n) return DB_KEY[i]; return DB_KEY[0]; }   /* lit */
COLD static int pattern_has_note(int t, int n)
{
    const seq_pat *p = &Q.t[t].pat[Q.t[t].cur];
    for (int i = 0; i < p->n; i++) if (p->ev[i].note == n) return 1;
    return 0;
}

/* ---------------------------------------------------------------- a step's condition, in the order OCT+ turns them */
static const uint8_t CONDS[] = { SEQ_ALWAYS, SEQ_FILL, SEQ_NOFILL,
    SEQ_CYCLE + 2 * 8 + 0, SEQ_CYCLE + 2 * 8 + 1, SEQ_CYCLE + 3 * 8 + 0, SEQ_CYCLE + 3 * 8 + 1, SEQ_CYCLE + 3 * 8 + 2,
    SEQ_CYCLE + 4 * 8 + 0, SEQ_CYCLE + 4 * 8 + 1, SEQ_CYCLE + 4 * 8 + 2, SEQ_CYCLE + 4 * 8 + 3,
    SEQ_CHANCE + 1, SEQ_CHANCE + 2, SEQ_CHANCE + 3, SEQ_CHANCE + 5, SEQ_CHANCE + 7, SEQ_CHANCE + 9 };
#define NCONDS ((int)sizeof CONDS)
COLD static char *cond_name(char *p, int c)       /* in words: the screen says what it does */
{
    if (c == SEQ_ALWAYS) return put_s(p, "ALWAYS");
    if (c == SEQ_FILL) return put_s(p, "FILL");
    if (c == SEQ_NOFILL) return put_s(p, "NO FILL");
    if ((c & 0xC0) == SEQ_CHANCE) { p = put_u(p, (uint32_t)(c & 15) * 10u); return put_s(p, " %"); }
    p = put_u(p, (uint32_t)(c & 7) + 1u); p = put_s(p, " OF "); return put_u(p, (uint32_t)(c >> 3) & 7u);
}
static int hold_step = -1, hold_erase;      /* the step held in SEQ, and whether its release erases it */
static uint16_t hold_more; static int hold_page;   /* other steps held with it (bits of a page): edited together */
/* (i -1..15) the steps held: the first, then the others; -1 none there */
COLD static int held_step(int i) { return i < 0 ? hold_step : (hold_more >> i) & 1u ? hold_page * 16 + i : -1; }
static int lock_param = 6;                  /* the parameter PRESETS locks on a step held (the last turned) */

/* ---------------------------------------------------------------- messages, pages, layers
 * two kinds. say(): what just changed (a mode, a value, a tip): a line in the page's own title, 1.5 s, nothing
 * covered. say_imp() and say_bad(): what matters (a save done, a confirmation asked, an error): the popup at the top */
static char msg[40], info[40];
static int msg_bad;
static uint32_t msg_at, msg_gen, info_at;   /* msg_gen: a new message with the same text redraws too */
/* shown while msg_live: msg_tick ends it after 1.5 s. (The clock wraps every 72 s: a time is never compared with
 * another farther than that; a message is ended long before) */
static uint8_t msg_live, msg_forever, info_live;
COLD static void say_k(const char *s, int bad)
{
    int i = 0; for (; s[i] && i < (int)sizeof msg - 1; i++) msg[i] = s[i]; msg[i] = 0;
    msg_bad = bad; msg_at = time_ticks(); msg_live = 1; msg_gen++; info_live = 0;
}
COLD static void say_imp(const char *s) { say_k(s, 0); }
COLD static void say(const char *s)
{
    int i = 0; for (; s[i] && i < (int)sizeof info - 1; i++) info[i] = s[i]; info[i] = 0;
    info_at = time_ticks(); info_live = 1; msg_gen++;
}
COLD static void msg_tick(void)
{
    if (msg_live && !msg_forever && (uint32_t)(time_ticks() - msg_at) >= 1500000u * lsb) msg_live = 0;
    if (info_live && (uint32_t)(time_ticks() - info_at) >= 1500000u * lsb) { info_live = 0; msg_gen++; }
}
COLD static void say_bad(const char *s) { say_k(s, 1); }
static uint32_t held_btn, locked;           /* locked: a layer kept open (its button's bit) */
static int sticky = PG_TRACKS;              /* the page a tap opened */
static uint8_t mix_row;                     /* GLO > MIX: the row its knobs turn (0 LEVEL 1 PAN 2 FILTER 3 CHO 4 DLY 5 REV) */
/* the start's logo: drawn in for VIS_SPLASH_MS, or until a button, a key or a knob; the first message after it */
static uint8_t splash_on, splash_bad; static uint32_t splash_t0; static const char *splash_say;
static int layer_used;                      /* the layer held now did something (its release is no tap) */
static uint32_t t_btn_down, t_input, t_midi_play;   /* t_midi_play: the last note or control from MIDI */        /* when the layer's button went down; the last touch */
#define LAYER_BITS ((1u << BTN_SEQ) | (1u << BTN_GLO) | (1u << BTN_SAVE) | (1u << BTN_EDIT) | (1u << BTN_SEL) | (1u << BTN_ARP) | (1u << BTN_FX))
/* HOME is no layer: tapped (let go before 0.7 s), TRACKS; held 0.7 s, the menu,
 * which stays open (HOME, or any page button, closes it); a layer held + HOME tapped: that layer locked open (on HOME's
 * release: the layer's page stays, no other shows). While HOME alone is held, white keys 1, 3, 5 OPEN, NEW, SAVE (the
 * menu's page shows once one is used, or SELECT turned) */
#define HOME_BIT (1u << BTN_HOME)
static int menu_on, home_eat, home_fired;
static uint32_t lay(void)
{
    uint32_t l = (held_btn & LAYER_BITS) | locked;
    if (menu_on || ((held_btn & HOME_BIT) && !home_eat && !l)) l |= HOME_BIT;
    return l;
}
static int lay_on(int b) { return (int)((lay() >> b) & 1u); }
static int punch_on(void) { return lay_on(BTN_FX) || (!lay() && sticky == PG_PUNCH); }   /* FX held, or its PUNCH page */
static int shown_after(void)
{
    if (menu_on) return 1;
    if ((held_btn & HOME_BIT) && !(held_btn & LAYER_BITS) && !locked) return layer_used;   /* (HOME: no flash of its page) */
    return locked || layer_used || (uint32_t)(time_ticks() - t_btn_down) > 350000u * lsb;
}
/* the pages. Track t has page pg, one of its buttons' (GRPS): */
COLD static int pg_on(int pg, int t)
{
    int en = S.trk[t].patch.engine, m = om[OMV_MODE];
    if (pg == PG_OMNI || pg == PG_SPLIT) return t == 1;        /* (HALO's two keyboards: each one's first page always there, its KNOB 1 turns it on in place of the other; the rest while it is on) */
    if (pg == PG_SPLIT2) return t == 1 && m == OM_SPLIT;
    if ((pg > PG_OMNI && pg <= PG_STRUM2) || (pg >= PG_HARP && pg <= PG_HARP4)) return t == 1 && m == OM_OMNI;
    if (pg >= PG_RIFF && pg <= PG_ARP2) return t == 2 ? pg <= PG_RIFF4 : pg > PG_RIFF4;   /* (ACID's arpeggiator is RIFF) */
    if (pg == PG_GRID) return has_grid(t);
    if (pg == PG_USER) return !is_drum(t);                     /* (PULSE's: its KITs) */
    if (pg == PG_HADSR) return en == ENG_FM6;
    if (pg == PG_FILTER) return en != ENG_FM6;                 /* (its values on HALO's first page; ACID's ENV DEST on ENV) */
    if (pg == PG_ENVDEST) return en != ENG_ACID;
    return pg != PG_AFLT || en == ENG_ACID;                    /* (the 303's FILTER) */
}
static int pg_shown(int pg) { return pg_on(pg, trk); }
#define NGRPS ((int)(sizeof GRPS / sizeof GRPS[0]))
static uint8_t grp_last[NGRPS];                  /* the page each group showed last (its place there; 0: its first) */
static int trk_bit(int t) { return is_drum(t) ? 2 : t == 2 ? 4 : 1; }   /* (GRPS trks) */
COLD static int grp_of(int b, int t)             /* button b's pages on track t: a line of GRPS (-1: none) */
{
    for (int g = 0; g < NGRPS; g++) if (GRPS[g].btn == b && (GRPS[g].trks & trk_bit(t))) return g;
    return -1;
}
COLD static int grp_at(int pg, int t, int *at)   /* the group page pg is in on track t, and its place there (-1: none) */
{
    for (int g = 0; g < NGRPS; g++) if (GRPS[g].trks & trk_bit(t)) for (int k = 0; k < GRPS[g].n; k++) if (GRPS[g].l[k] == pg) { *at = k; return g; }
    return -1;
}
COLD static int fam_of(int g, int k) { while (k && !(GRPS[g].fam >> k & 1u)) k--; return k; }   /* where page k's family begins in the line */
COLD static int fam_first(int g, int f)          /* the first page family f shows on the track chosen (its place; -1: none) */
{
    for (int k = f; k < GRPS[g].n && fam_of(g, k) == f; k++) if (pg_shown(GRPS[g].l[k])) return k;
    return -1;
}
COLD static int grp_page(int g)                  /* what group g opens on: the page it showed last, its first when the track chosen has not got that one */
{
    int k = grp_last[g];
    if (!pg_shown(GRPS[g].l[k])) for (k = 0; !pg_shown(GRPS[g].l[k]); ) k++;
    return GRPS[g].l[k];
}
COLD static void go_page(int pg)                 /* page pg open: its button's from now on (the first this track has: 0, the first on any track) */
{
    int k, j = 0, g = grp_at(pg, trk, &k);
    if (g >= 0) {
        while (!pg_shown(GRPS[g].l[j])) j++;
        grp_last[g] = (uint8_t)(j == k ? 0 : k);
    }
    if (pg == armed_page) armed_page = -1;           /* (REC armed there: the page, not REC's screen, that would keep PRESETS and SELECT) */
    sticky = pg;
}
static int pg_under(void) { return sticky == PG_SND && sb_back >= 0 ? sb_back : sticky; }   /* (SOUNDS open for a moment: the page it goes back to) */
/* the page's name (EDIT's first two: the engine's names) */
COLD static const char *pg_word(int pg)
{
    if (pg == PG_OSC || pg == PG_FILTER) return pg == PG_OSC && dust_slice(&S.trk[trk].patch) ? "SLICE" : gb_edesc[S.trk[trk].patch.engine].page[pg == PG_FILTER];   /* (SLICE's first page, KIT's) */
    if (pg == PG_VOICE && S.trk[trk].patch.engine == ENG_ACID) return "SUB";
    if (pg == PG_ENV && S.trk[trk].patch.engine == ENG_FM6) return "MOTION";   /* (its envelopes' reach; the ADSR is ENV's first) */
    if (pg == PG_HADSR && gb_pv(base[trk], SP_H_OFF)) return "ADSR OFF";
    if (pg == PG_GLISS && sticky == pg) { static char b[14]; put_s(put_s(b, "GLISS "), omni_gliss_name[om[OMV_GLISS]])[0] = 0; return b; }   /* (its preset, chosen on OMNI's page) */
    return is_drum(trk) && pg == PG_ENV ? "TUNE" : PG_NAME[pg];   /* (PULSE SEL: KIT, TUNE) */
}
/* the foot's tabs: the button's families, each by its first page's name, how many pages it has under it; the one open by the page shown */
COLD static void pg_tabs(ui_view *v, int pg)
{
    int at, g = grp_at(pg, trk, &at), m = -1, was = -1;
    for (int i = 0; g >= 0 && i < GRPS[g].n; i++) {
        int p = GRPS[g].l[i], f = fam_of(g, i); if (!pg_shown(p)) continue;
        if (f != was) { was = f; v->tab[++m] = pg_word(p); v->tab_n[m] = 0; }
        if (p == pg) { v->tab_at = (uint8_t)m; v->tab_in = v->tab_n[m]; v->tab[m] = pg_word(p); }
        v->tab_n[m]++;
    }
    v->ntab = (uint8_t)(m + 1);
}
/* a page's four values on track t (P_*) */
COLD static const int8_t *params_of(int pg, int t)
{
    const gb_patch *q = &S.trk[t].patch; int en = q->engine, kit = en == ENG_SLICE && dust_kit(q);
    if (pg == PG_INS) return P_INS;
    if (pg == PG_INSMIX) return P_INSMIX;
    if (pg == PG_SLC) return P_SLC;
    if (is_drum(t)) return P_DKIT2;                          /* (its other pages: a sound's own, DKP) */
    switch (pg) {
    case PG_OSC: return en == ENG_FM6 ? P_HALO1 : en == ENG_ACID ? P_A303 : kit ? P_KIT1 : en == ENG_SLICE ? P_SLC1 : P_SMP1;
    case PG_FILTER: return en == ENG_ACID ? P_AMORE : kit ? P_KIT2 : en == ENG_SLICE ? P_SLC2 : P_SMP2;
    case PG_AFLT: return P_AFL;
    case PG_VOICE: return en == ENG_ACID ? P_AVOI : P_VOI;
    case PG_VOICE2: return en == ENG_ACID ? P_AVO2 : en == ENG_SLICE ? P_SVO2 : P_VO2;
    case PG_HADSR: return P_HADSR;
    case PG_ENVDEST: return P_EDS;
    case PG_LFO: return P_LFO;
    case PG_LFO2: return P_LF2;
    case PG_LFODEST: return en == ENG_ACID ? P_ALFD : P_LFD;
    default: return en == ENG_FM6 ? P_HENV : en == ENG_ACID ? P_AENV : P_ENV;   /* (PG_ENV) */
    }
}
/* a value as the screen says it: its time, its frequency, its semitones, its choice, a percent */
static int pc(float x) { return (int)(x * 100.0f + 0.5f); }
static int pc7(int v) { return (v * 100 + 63) / 127; }     /* (of a value kept 0..127) */
COLD static char *time_text(char *b, float ms)
{
    if (ms < 999.5f) return put_s(put_u(b, (uint32_t)(ms + 0.5f)), "ms");
    uint32_t t = (uint32_t)(ms * 0.01f + 0.5f); char *p = put_u(b, t / 10u); *p++ = '.'; p = put_u(p, t % 10u); return put_s(p, "s");
}
COLD static char *hz_text(char *b, float hz)
{
    uint32_t t = (uint32_t)(hz * 100.0f + 0.5f); char *p = put_u(b, t < 1000u ? t / 100u : (t + 50u) / 100u);
    if (t < 1000u) { *p++ = '.'; p = put_u(p, t / 10u % 10u); p = put_u(p, t % 10u); }
    return put_s(p, "Hz");
}
COLD static char *db_text(char *b, int h)              /* h half dB: -4.5dB, 0dB, +3dB */
{
    if (h < 0) { *b++ = '-'; h = -h; } else if (h) *b++ = '+';
    b = put_u(b, (uint32_t)h / 2u); return put_s(b, h & 1 ? ".5dB" : "dB");
}
COLD static int trk_bank(int t, int *s);
COLD static void param_text(char *b, int engine, int pi, float x)
{
    const pdesc *d = pdesc_of(engine, pi);
    const gb_pd *r = gb_pd_of(engine, pi);
    int v = gb_iv(x, r->min, r->max);
    char *p = b;
    if (halo_k(engine, pi) >= 0) {                           /* HALO's ADSR: real times, SUS of the top */
        int k = halo_k(engine, pi); float ms = fm6_adsr_at(halo_pic(1), k, k == 3 && v == 60 ? 0 : v);
        p = k == 2 ? put_u(b, (uint32_t)(ms + 0.5f)) : time_text(b, ms); *p = 0; return;
    }
    if (engine == ENG_SAMPLE && pi == 2) {                   /* BITS as the bits left (the engine drops value/10 of 16) */
        if (v < 10) put_s(b, "16")[0] = 0; else *put_u(b, (uint32_t)(16 - v / 10)) = 0;
        return;
    }
    switch (d->fmt) {
    case PF_ALG: p = v ? put_u(b, (uint32_t)v) : put_s(b, "OWN"); break;
    case PF_VOICE: {
        int s = v - FM6_NFACTORY, n = s - FM6_NBANK; if (n == -1) trk_bank(1, &s);   /* (your bank's last five: their own number) */
        p = put_u(put_s(b, s < 0 ? "F" : n < 0 ? "B" : "P"), (uint32_t)(s < 0 ? v : n < 0 ? s : n) + 1u); break; }
    case PF_SLOT: { int k = v - (engine == ENG_SLICE ? 1 : smp_nsets()); p = put_s(b, k >= 0 && k < SMP_NUSR ? usr_label(k) : "NONE"); break; }
    case PF_LIST:
        if (engine == ENG_SLICE && pi == 1 && S.trk[trk].patch.engine == ENG_SLICE) {   /* a break cut in the editor: its own slices */
            int src = gb_ev(&S.trk[trk].patch, 0);
            if (src > 0 && src < SLC_SRCS && slc_tabs[src].brk) { p = put_s(b, "EDIT"); break; }
        }
        p = put_s(b, d->ch && v - r->min < d->n ? d->ch[v - r->min] : "?"); break;
    case PF_PCT: p = put_u(b, (uint32_t)pc7(v)); break;
    case PF_BI: p = put_i(b, v); break;
    case PF_TIME:
        if ((pi == SP_GLIDE || pi == SP_LFADE) && !v) { p = put_s(b, "OFF"); break; }
        if ((pi == SP_ATK || pi == SP_DEC || pi == SP_REL) && gb_pv(S.trk[trk].patch.p, SP_ESYNC)) {   /* a note value */
            static const char *const NV[25] = { "0", "1/96", "1/64", "1/48", "1/43", "1/32", "1/24", "1/21", "1/16", "1/12", "1/11", "1/8",
                                                "1/6", "3/16", "1/4", "1/3", "3/8", "1/2", "2/3", "3/4", "1", "1.5", "2", "3", "4" };
            p = put_s(b, NV[v * 25 >> 7]); break;
        }
        p = time_text(b, gb_time_ms((float)v)); break;
    case PF_HZ: { int sy = pi == SP_LRATE ? gb_pv(S.trk[trk].patch.p, SP_LSYNC) : 0; p = sy ? put_s(b, N_LSYNC[sy]) : hz_text(b, gb_lfo_hz((float)v)); break; }
    case PF_CUT: { float hz = gb_cut_hz((float)v);
        if (hz < 1000.0f) p = put_s(put_u(b, (uint32_t)(hz + 0.5f)), "Hz");
        else { uint32_t t = (uint32_t)(hz * 0.01f + 0.5f); p = put_u(b, t / 10u); *p++ = '.'; p = put_u(p, t % 10u); *p++ = 'k'; }
        break; }
    case PF_SEMI: p = put_i(b, v); break;
    case PF_DB: p = db_text(b, v); break;
    case PF_LVL: p = v ? db_text(b, v - 112) : put_s(b, "OFF"); break;
    case PF_LIST8: p = put_s(b, d->ch && (v >> 3) < d->n ? d->ch[v >> 3] : "?"); break;
    default: p = r->min >= 0 ? put_u(b, (uint32_t)v) : put_i(b, v); break;   /* (PAT 1, not +1) */
    }
    *p = 0;
}
/* how far a knob's bar goes: the value over its range, 0..100 */
COLD static int param_bar(int engine, int pi, float x)
{
    int k = halo_k(engine, pi), v = (int)(x * 127.0f + 0.5f);
    if (k >= 0) return ((k == 3 && v == 60) || !v ? halo_pic(1)->own[k] : v) * 100 / 127;   /* (HALO's, untouched: where the sound is) */
    if (halo_sw(engine, pi)) x = 1.0f - x;
    return (int)(x * 100.0f + 0.5f);
}

COLD static void bip_text(char *b, float x)               /* a one-knob filter: LP 42, OFF, HP 30 */
{
    int v = (int)(x * 100.0f + (x >= 0.0f ? 0.5f : -0.5f));
    if (!v) { put_s(b, "OFF")[0] = 0; return; }
    *put_u(put_s(b, v < 0 ? "LP " : "HP "), (uint32_t)(v < 0 ? -v : v)) = 0;
}
COLD static void pan_text(char *b, int x) { if (x) *put_u(put_s(b, x < 0 ? "L" : "R"), (uint32_t)(x < 0 ? -x : x)) = 0; else put_s(b, "C")[0] = 0; }   /* -50..50: L12, C, R12 */
/* knob f of PULSE's sound n, as the screen writes it: its word, or its number (a sign only where it goes both ways) */
COLD static char *dk_text(char *b, const gb_patch *p, int n, int f)
{
    char t[8]; const char *w = drum_knob_text(p, n, f, t); int x = drum_knob_get(p, n, f);
    return w ? put_s(b, w) : drum_knob_min(f) < 0 ? put_i(b, x) : put_u(b, (uint32_t)x);
}
/* a lock's value (0..255) as its page writes it */
COLD static char *lock_text(char *p, int k, int v)
{
    char b[24]; float x = (float)v * (1.0f / 255.0f);
    if (k < SEQ_LK_LEVEL) param_text(b, S.trk[trk].patch.engine, k, x);
    else if (k == SEQ_LK_PAN) pan_text(b, pc(x) - 50);
    else if (k == SEQ_LK_FILT) bip_text(b, 2.0f * x - 1.0f);
    else *put_u(b, (uint32_t)pc(x)) = 0;
    return put_s(p, b);
}
/* HALO's ADSR: where the sound itself is on it, + 1 (0: another value) */
COLD static uint8_t param_own(int engine, int pi) { int k = halo_k(engine, pi); return (uint8_t)(k < 0 ? 0 : 1 + halo_pic(1)->own[k] * 100 / 127); }
static uint8_t key_nn[27];                  /* (each key's notes sounding: the panel's part, below) */
/* ---------------------------------------------------------------- the screen: the view */
static uint32_t load_avg, load_peak, load_max;         /* load_max: the worst since power-on */
static uint8_t load_trk[4], load_mix, load_c2;          /* MENU > LOAD: % of a half, each track's voices, the rest, core 2 */
COLD static uint8_t pc8(uint32_t x, uint32_t span) { x /= span; return (uint8_t)(x > 255u ? 255u : x); }
/* MENU > LOAD, twice a second (core 2 idle): each track's voices (both cores, the engine's vcost), both cores'
 * work less those (mix, effects, sequencer), core 2's alone */
COLD __attribute__((noinline)) static void load_stat(uint32_t halves)
{
    uint32_t span = halves * half_ticks / 100u + 1u, all = (ld_wall > ld_wait ? ld_wall - ld_wait : 0u) + c1_busy, v = 0;
    for (int t = 0; t < 4; t++) { uint32_t x = S.vcost[0][t] + S.vcost[1][t]; load_trk[t] = pc8(x, span); v += x; }
    load_mix = pc8(all > v ? all - v : 0u, span); load_c2 = pc8(c1_busy, span);
    for (int t = 0; t <= GB_NTRACK; t++) S.vcost[0][t] = S.vcost[1][t] = 0;
    ld_wall = ld_wait = 0; c1_busy = 0;
}
COLD static void knob(ui_view *v, int i, const char *label, const char *val, int bar, int hot)
{
    ui_knob *k = &v->knob[i];
    k->label = label; k->col = 0; k->hot = (uint8_t)hot; k->own = 0; k->btn = 0; k->bar = (int8_t)(bar < -1 ? -1 : bar > 100 ? 100 : bar);
    int j = 0; for (; val[j] && j < (int)sizeof k->value - 1; j++) k->value[j] = val[j];
    k->value[j] = 0;
}
COLD static void knob_n(ui_view *v, int i, const char *label, int val, int bar) { char b[12]; *put_u(b, (uint32_t)(val < 0 ? 0 : val)) = 0; knob(v, i, label, b, bar, 0); }
COLD static void knob_i(ui_view *v, int i, const char *label, int val, int bar) { char b[12]; *put_i(b, val) = 0; knob(v, i, label, b, bar, 0); }   /* (with its sign) */
COLD static void knob_p(ui_view *v, int i, const char *label, int val) { knob_n(v, i, label, val, val); }                                     /* (0..100) */
COLD static void knob_on(ui_view *v, int i, const char *label, int on) { knob(v, i, label, on ? "ON" : "OFF", on ? 100 : 0, 0); }
COLD static void knobs_dim(ui_view *v, int from) { for (int i = from; i < 4; i++) v->knob[i].col = gfx_mix(0, v->col[v->trk], 14u); }           /* (what they set is off: kept, dim) */
COLD static void knob_note(ui_view *v, int i, int n)     /* a note, or a sound (PULSE; the GRID of DUST's KIT) */
{
    char b[12]; note_name(b, trk, n); if (is_drum(trk)) knob(v, i, "SOUND", b, (n & 15) * 100 / 15, 0);
    else if (sticky == PG_GRID && kit_on(trk) && n >= 60) { int c = kit_count(&S.trk[trk].patch); knob(v, i, "SOUND", b, (n - 60) % c * 100 / (c > 1 ? c - 1 : 1), 0); }
    else knob(v, i, "NOTE", b, n * 100 / 127, 0);
}
COLD static void knob_dj(ui_view *v, int i, float x) { char b[12]; bip_text(b, x); knob(v, i, "FILTER", b, (int)(50.0f + 50.0f * x), 0); }   /* (a one-knob filter) */
COLD static void knob_pan(ui_view *v, int i) { char b[8]; int x = pc(S.trk[trk].pan.tgt); pan_text(b, x - 50); knob(v, i, "PAN", b, x, 0); }
COLD static void knob_rat(ui_view *v, int i, int r) { char b[4]; *put_u(put_s(b, "X"), (uint32_t)r) = 0; knob(v, i, "RATCH", b, (r - 1) * 33, 0); }   /* (a step's strikes) */
COLD static void knob_nudge(ui_view *v, int i, int ticks) { int x = ticks * 64 / SEQ_TPS; knob_i(v, i, "NUDGE", x, 50 + x * 50 / 32); }                /* (in 64ths of a step) */
COLD static void knob_step(ui_view *v, int i, int st, int n) { knob_n(v, i, "STEP", st + 1, st * 100 / (n > 1 ? n - 1 : 1)); }
COLD static void keys_knobs(ui_view *v, const harm_cfg *h)   /* what the keys play, on SEL's page and SEL held alike: KNOB 2 3 4 */
{
    knob(v, 1, "SCALE", harm_scale_name[h->scale], h->scale * 100 / (SCALE_N - 1), 0);
    knob(v, 2, "KEYS", harm_keys_name[h->keys], h->keys * 50, 0); knob(v, 3, "CHORD", harm_chord_name[h->chord], h->chord * 20, 0);
}
/* SEL's picture: what each white key plays when that is a chord or the scale's own notes, else the keyboard, the scale's notes lit */
COLD static void sel_pic(ui_view *v, const harm_cfg *h)
{
    harm_cfg c = *h; uint8_t n[5];
    if (!om_keys(trk) && (h->chord || h->keys == KEYS_WHITE)) {
        v->chop_n = 16;
        for (int i = 0; i < 16; i++) {
            harm_chord_label(h, i, v->tile[i].text);
            if (harm_notes(h, white_key[i], 0, 0, n) && (n[0] - h->transpose + 120) % 12 == h->root) v->chop_lit |= (uint16_t)(1u << i);
        }
        return;
    }
    v->om = 1; v->om_key = h->root; c.chord = CH_OFF; c.keys = KEYS_SNAP; c.transpose = 0;
    for (int k = 0; k < 27; k++) if (harm_notes(&c, k, 0, 0, n) && n[0] == 53 + k) v->om_lit |= 1u << k;
}
COLD static void knob_reduce(ui_view *v, int i)          /* what GLUE and the limiter take off now */
{
    char b[10], *p = b; int x = gr_db10(); if (x) *p++ = '-'; p = put_u(p, (uint32_t)x / 10u); if (x) { *p++ = '.'; p = put_u(p, (uint32_t)x % 10u); } put_s(p, "dB")[0] = 0;
    knob(v, i, "REDUCE", b, x > 120 ? 100 : x * 100 / 120, 0);
}
/* PROB, when a step plays, one knob everywhere (GRID, NOTES): 100 90 70 50 30 10 %, 1 OF 2, 2 OF 2, FILL, NO FILL; another
 * condition (OCT+ on a step held: 1 OF 3..) is shown as it is */
static const uint8_t PROB[10] = { SEQ_ALWAYS, SEQ_CHANCE + 9, SEQ_CHANCE + 7, SEQ_CHANCE + 5, SEQ_CHANCE + 3, SEQ_CHANCE + 1, SEQ_CYCLE + 16, SEQ_CYCLE + 17, SEQ_FILL, SEQ_NOFILL };
#define NPROB ((int)sizeof PROB)
COLD static int prob_at(int c) { int i = 0; while (i < NPROB && PROB[i] != c) i++; return i; }   /* (NPROB: another condition) */
COLD static void knob_prob(ui_view *v, int kn, int c) { char b[12]; int i = prob_at(c); *cond_name(b, c) = 0; knob(v, kn, "PROB", c ? b : "100%", i < NPROB ? i * 100 / (NPROB - 1) : 0, 0); }
COLD static void step_prob(int st, int d)
{
    int c = 0, i; seq_step_info(&Q, trk, st, &c, 0); i = prob_at(c);
    seq_step_cond(&Q, trk, st, PROB[i >= NPROB ? 0 : clampi(i + (d > 0 ? 1 : -1), 0, NPROB - 1)]);
}
/* the sheet of a hit (GRID) or a note (NOTES), OCT+ held: KNOB 1 its line, KNOB 2 the line's value (has: there is one), OCT+ does what it says */
/* (a line is known by its first letter, k: Ratch Nudge Move Copy Delete; row: the names, n of them) */
COLD static void sheet_view(ui_view *v, const char *const *row, int n, int r, int st, int steps, int has)
{
    int nd = 0, rat = 1, k = row[r][0];
    *put_u(put_s(v->title, "STEP "), (uint32_t)st + 1u) = 0;
    seq_step_get(&Q, trk, st, 0, 0, &nd);
    knob(v, 0, "LINE", row[r], r * 100 / (n - 1), 0);
    if (!has) knob(v, 1, row[r], "--", -1, 0);
    else if (k == 'R') { seq_hit_get(&Q, trk, st, last_note & 15, 0, &rat); knob_rat(v, 1, rat); }
    else if (k == 'N') knob_nudge(v, 1, nd);
    else if (k == 'M') knob_step(v, 1, st, steps);
    else { knob(v, 1, row[r], "OCT+", -1, 1); v->knob[1].btn = 1; }
    knob(v, 2, "OCT+", k == 'C' || k == 'D' ? row[r] : "--", -1, 0); knob(v, 3, "OCT-", "CLOSE", -1, 0);
    v->knob[2].btn = v->knob[3].btn = 1;
}
/* FX > DIST: the track's own; FX > CHORUS: the one
 * its four sends share. Their pictures (ui.h shape_kind 3) in ev */
static const char *const N_DST[GB_DST_N] = { "TAPE", "TUBE", "AMP", "FUZZ" }, *const N_CHO[GB_CHO_N] = { "WARM", "WIDE", "STRING", "DETUNE" };
COLD static uint8_t ev_y(float x) { x = 92.0f + 84.0f * x; return (uint8_t)(x < 0.0f ? 0 : x > 184.0f ? 184 : (int)(x + 0.5f)); }
COLD __attribute__((noinline)) static void fx_view(ui_view *v, int pg)
{
    char b[12];
    v->page = UI_GENERIC; v->shape_kind = 3;
    if (pg == PG_DIST) {
        const gb_track *k = &S.trk[trk]; int ty = k->dst_type, to = pc7(k->dst_tone) - 50;
        float dv = base[trk][SP_DIST], mx = (float)k->dst_mix * (1.0f / 127.0f), pk, y = 0.0f, o[112];
        knob(v, 0, "TYPE", N_DST[ty], ty * 100 / (GB_DST_N - 1), 0);
        knob_p(v, 1, "DIST", pc(dv)); knob_i(v, 2, "TONE", to, to + 50); knob_p(v, 3, "MIX", pc7(k->dst_mix));
        float lp = 0.9f * gb_exp2(((float)k->dst_tone - 64.0f) * (1.0f / 24.0f)); lp = lp > 1.0f ? 1.0f : lp;
        for (int i = -56; i < 112; i++) {                  /* two turns of a sine, once round before (TONE settled) */
            y += (dist_curve(ty, dv * 127.0f, 0.12f * gb_sin1((float)(i + 70) * (1.0f / 56.0f))) - y) * lp;
            if (i >= 0) o[i] = y;
        }
        float lo = 9.0f, hi = -9.0f; for (int i = 0; i < 112; i++) { if (o[i] < lo) lo = o[i]; if (o[i] > hi) hi = o[i]; }
        pk = hi - lo > 1e-4f ? 2.0f / (hi - lo) : 0.0f;
        if (dv <= 0.0f) mx = 0.0f;
        for (int i = 0; i < 112; i++) {
            float x = gb_sin1((float)(i + 14) * (1.0f / 56.0f));
            v->ev[1][i] = ev_y(x); v->ev[0][i] = ev_y(x + ((o[i] - lo) * pk - 1.0f - x) * mx);
        }
        return;
    }
    int ty = fxv[4], dt = ty == GB_CHO_DETUNE; float hz = S.cho_rate, a = 0.12f + 0.7f * S.cho_depth;
    knob(v, 0, "TYPE", N_CHO[ty], ty * 100 / (GB_CHO_N - 1), 0);
    *hz_text(b, hz) = 0;
    knob(v, 1, "RATE", dt ? "--" : b, dt ? -1 : fxv[3] * 100 / 127, 0);   /* (DETUNE stands still) */
    knob_p(v, 2, "DEPTH", pc(S.cho_depth)); knob_p(v, 3, "TONE", pc7(fxv[5]));
    for (int i = 0; i < 112; i++) {                        /* two seconds and a half */
        float p = 0.25f + hz * (float)i * (2.5f / 112.0f), x; p -= (float)(int)p;
        x = dt ? 1.0f : ty == GB_CHO_STRING ? 0.8f * gb_sin1(p) + 0.2f * gb_sin1((float)i * 0.127f) : p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
        float w = ty == GB_CHO_STRING ? 0.8f * gb_sin1(p + 0.27f) - 0.2f * gb_sin1((float)i * 0.127f) : -x;
        v->ev[0][i] = ev_y(a * x); v->ev[1][i] = ev_y(a * w);
    }
}
COLD static void set_param(int pi, int d);
COLD __attribute__((noinline)) static void fx_turn(int pg, int kn, int d, int da)
{
    gb_track *k = &S.trk[trk]; uint8_t *p = 0; int hi = 127, by = da;
    if (kn < 0) return;
    if (pg == PG_DIST) {
        if (kn == 1) { set_param(SP_DIST, da); return; }
        p = kn == 0 ? &k->dst_type : kn == 2 ? &k->dst_tone : &k->dst_mix; if (!kn) { hi = GB_DST_N - 1; by = d; }
    } else if (kn == 2) { S.cho_depth = clamp01(S.cho_depth + 0.01f * (float)da); return; }
    else { p = kn == 0 ? &fxv[4] : kn == 1 ? &fxv[3] : &fxv[5]; if (!kn) { hi = GB_CHO_N - 1; by = d; } }
    int x = *p + by; *p = (uint8_t)(x < 0 ? 0 : x > hi ? hi : x);
    fxv_apply();
}
COLD static void tile(ui_view *v, int i, const char *text, int style, int flags, uint16_t col)
{
    ui_tile *t = &v->tile[i];
    int j = 0; for (; text[j] && j < (int)sizeof t->text - 1; j++) t->text[j] = text[j];
    t->text[j] = 0; t->style = (uint8_t)style; t->flags = (uint8_t)flags; t->col = col;
}
static int punch_key = -1;                  /* the key whose punch-in is held (FX + key), -1 none */
static int ft_on;                           /* (a free take under way: below) */
COLD static int punch_of_key(int k) { return white_of[k] >= 0 ? white_of[k] : 16 + black_of(k); }
COLD static int level_of(int t) { float l = S.trk[t].level.tgt; return l <= 0.0f ? 0 : l >= 1.0f ? 100 : (int)(l * 100.0f + 0.5f); }
COLD static void steps_knobs(ui_view *v)                 /* SEQ held, GRID while recording: the note or sound, QUANT GATE LEN (DIV SWING: PATTERN) */
{
    const seq_track *k = &Q.t[trk]; int n = k->pat[k->cur].steps;
    knob_note(v, 0, last_note); knob_p(v, 1, "QUANT", k->quant); knob_n(v, 2, "GATE", k->gate, k->gate / 2); knob_n(v, 3, "LEN", n, n * 100 / SEQ_MAXSTEPS);
}
COLD static void step_tiles(ui_view *v)                  /* the 16 steps of the page, as tiles */
{
    int t = trk, at = Q.playing ? (int)seq_step_of(&Q, t) : -1, steps = Q.t[t].pat[Q.t[t].cur].steps, dr = is_drum(t);
    for (int i = 0; i < 16; i++) {
        int st = page * 16 + i;
        char b[8];
        if (st >= steps) { tile(v, i, "", T_NONE, 0, 0); continue; }
        int c, r, nl = seq_step_info(&Q, t, st, &c, &r), note = 0, vel = 0, nud = 0, has = seq_step_get(&Q, t, st, &note, &vel, &nud);
        int mine = dr ? seq_step_has(&Q, t, st, last_note) : has;
        *put_u(b, (uint32_t)st + 1) = 0;
        if (has && !dr) note_name(b, t, note);
        int style = mine ? T_ON : has ? T_DIM : T_EMPTY, flags = 0;
        if (st == at) flags |= TF_PLAY;
        if (has && (nl || nud)) flags |= TF_DOT;
        if (has && c == SEQ_FILL) flags |= TF_FILL;
        else if (has && c != SEQ_ALWAYS) flags |= TF_NOFILL;
        if (has && r > 1) flags |= TF_BAR;
        if (st == hold_step || (hold_more && page == hold_page && ((hold_more >> i) & 1u))) style = T_WHITE;
        tile(v, i, b, style, flags, TRK_COL[t]);
    }
}
/* ---------------------------------------------------------------- NOTES (SEQ tapped twice, a synth track):
 * the pattern as a piano roll and one step edited. The keys write the step edited (the keys held together: a chord,
 * POLY; one note otherwise), and when they are all let go it moves on to the next step. KNOB 1 goes note by note (a
 * chord's notes, then the next step, the empty ones too), 2 its pitch, 3 its length in steps, 4 its force (FORCE); DECAY:
 * 2 its step's own DECAY (dec_turn), 3 RATCH (below x1: SLIDE), 4 PROB, as on PULSE's GRID. PRESETS the zoom (8 16 32 64
 * steps shown); OCT+ held the note's sheet (NUDGE MOVE COPY DELETE: KNOB 1 the row, KNOB 2 its value, OCT+ tapped does it,
 * OCT- closes); OCT+ tapped, the octave. NE_KN: what each knob of the two pages turns (Step Note Len Force, Decay Ratch Prob) */
static const char NE_KN[2][5] = { "SNLF", "SDRP" };
static int ne_step, ne_sub, ne_n, ne_wrote;
static const uint8_t NE_ZOOM[4] = { 8, 16, 32, 64 };
static int ne_zoom = 1, ne_sheet, ne_row = 1;
static uint32_t t_octup;
static const char *const NE_ROW[4] = { "NUDGE", "MOVE", "COPY", "DELETE" };
static uint8_t ne_buf[4];
static int ev_step(const seq_pat *p, uint32_t tick)          /* (as the sequencer: the nearest step) */
{
    uint32_t st = (tick + SEQ_TPS / 2) / SEQ_TPS;
    if (st < p->steps) return (int)st;
    return st == p->steps && tick < (uint32_t)p->steps * SEQ_TPS ? 0 : -1;
}
COLD static int ne_count(int st) { const seq_pat *p = &Q.t[trk].pat[Q.t[trk].cur]; int n = 0; for (int i = 0; i < p->n; i++) if (ev_step(p, p->ev[i].tick) == st) n++; return n; }
COLD static int ne_sel(void)                                      /* the note edited: its index in the pattern, -1 none */
{
    const seq_pat *p = &Q.t[trk].pat[Q.t[trk].cur]; int n = 0;
    for (int i = 0; i < p->n; i++) if (ev_step(p, p->ev[i].tick) == ne_step && n++ == ne_sub) return i;
    return -1;
}
COLD static void ne_follow(int at)                             /* the note edited: event at, wherever it went */
{
    const seq_pat *p = &Q.t[trk].pat[Q.t[trk].cur];
    if (at < 0 || at >= p->n) return;
    ne_step = ev_step(p, p->ev[at].tick); ne_sub = 0;
    if (ne_step < 0) ne_step = 0;
    for (int i = 0; i < at; i++) if (ev_step(p, p->ev[i].tick) == ne_step) ne_sub++;
}
COLD static void dec_go(int from, int to);
COLD static void ne_sheet_do(void)                              /* OCT+ tapped in the sheet: the row done */
{
    int sel = ne_sel();
    if (sel < 0) { say_bad("NO NOTE HERE"); return; }
    Q.batch = 0;
    if (ne_row == 2) {
        int was = ne_step, at = seq_ev_move(&Q, trk, sel, 0, 1);
        if (at < 0) { say_bad("NO ROOM AFTER IT"); return; }
        ne_follow(at); dec_go(was, ne_step); ne_row = 1; say("COPIED · KNOB 2 MOVES IT");
    } else if (ne_row == 3) { seq_ev_del(&Q, trk, sel); dec_go(ne_step, -1); if (ne_sub > 0) ne_sub--; ne_sheet = 0; say("NOTE DELETED"); }
}
COLD static int notes_on(void) { return IS_NOTES(sticky) && !is_drum(trk) && hold_step < 0 && !Q.recording && !recording_armed && !ft_on && !countin; }
/* GRID: SEQ tapped on the drums, on DUST's KIT: the white keys are the 16 steps of the page for the sound
 * picked (a black key, KNOB 1): set, or cleared, silently; KNOB 2 the step, 3 its hit (right set, left cleared), 4 its
 * level; OCT- / OCT+ tapped the page; OCT+ held the hit's sheet (RATCHET, NUDGE, MOVE, COPY, DELETE). Recording
 * or armed, the keys play (and record) as on the other pages */
static int dg_cur, dg_sheet, dg_row = 0;
static const char *const DG_ROW[5] = { "RATCH", "NUDGE", "MOVE", "COPY", "DELETE" };
COLD static int grid_on(void) { return sticky == PG_GRID && has_grid(trk) && !lay() && hold_step < 0 && !Q.recording && !recording_armed && !ft_on && !countin; }
/* the grid's sounds, a row each: PULSE's 16; DUST's KIT, those of its white keys (note 60 the first), as many as the kit has. A KIT's notes
 * played an octave up come round to the same sounds: gd_note is the one the step has, the row's own when it has none */
COLD static int gd_kit(void) { return kit_on(trk) ? kit_count(&S.trk[trk].patch) : 0; }                    /* (0: PULSE) */
COLD static int gd_rows(void) { int c = gd_kit(); return c && c < 16 ? c : 16; }
COLD static int gd_row(void) { int c = gd_kit(), n = last_note; return !c ? n & 15 : n < 60 ? 0 : (n - 60) % c & 15; }
COLD static int gd_note(int st)
{
    int c = gd_kit(), r = gd_row();
    if (c) for (int n = 60 + r; n < 128; n += c) if (seq_step_has(&Q, trk, st, n)) return n;
    return c ? 60 + r : r;
}
COLD static int gd_has(int st) { return seq_step_has(&Q, trk, st, gd_note(st)); }
/* a black key picks a sound: PULSE's by its map; a KIT's in their order, the first ones' keys again: the 12th and on */
COLD static int gd_black(int k)
{
    int c = gd_kit(), i = black_of(k), r = gd_row();
    if (!c) return drum_black(k, r);
    return i < 0 || i >= gd_rows() ? -1 : 60 + (r == i && i + 11 < gd_rows() ? i + 11 : i);
}
COLD static int gd_black_key(void) { return gd_kit() ? DB_KEY[gd_row() % 11] : drum_black_key(gd_row()); }   /* lit */
COLD static int dg_steps(void) { return Q.t[trk].pat[Q.t[trk].cur].steps; }
COLD static void dg_fix(void) { int n = dg_steps(); if (dg_cur >= n) dg_cur = n - 1; if (dg_cur < 0) dg_cur = 0; page = dg_cur / 16; }
static const uint8_t DG_LV[7] = { 40, 55, 70, 85, 100, 114, 127 };   /* (7 notches) GHOST .. HARD; NORM the 5th */
#define DG_NORM 4
COLD static int vel7(int v) { int i = 0; while (i < 6 && v * 2 > DG_LV[i] + DG_LV[i + 1]) i++; return i; }   /* a velocity's notch */
COLD static int dg_lvl(int v) { return v < 50 ? 0 : v < 85 ? 1 : v < 115 ? 2 : 3; }
COLD static void one_undo(void);
/* a KIT's step whose sound went to another (to -1: erased): its DECAY with it, as on NOTES */
COLD static void gd_dec(int from, int to) { if (gd_kit()) dec_go(from, to); }
COLD static void gd_toggle(int st, int vel) { Q.batch = 0; one_undo(); seq_step_toggle(&Q, trk, st, gd_note(st), vel); gd_dec(st, -1); Q.batch = 0; }
COLD static void dg_sheet_do(void)                              /* OCT+ tapped in the sheet: COPY, DELETE */
{
    int i = seq_hit_find(&Q, trk, dg_cur, gd_note(dg_cur)), was = dg_cur;
    if (i < 0) { say_bad("NO HIT HERE"); return; }
    Q.batch = 0;
    if (dg_row == 3) {
        one_undo();
        if (dg_cur + 1 >= dg_steps() || gd_has(dg_cur + 1) || seq_ev_move(&Q, trk, i, 0, 1) < 0) { say_bad("NO ROOM AFTER IT"); Q.batch = 0; return; }
        gd_dec(was, was + 1); Q.batch = 0; dg_cur++; dg_fix(); dg_row = 2; say("COPIED · KNOB 2 MOVES IT");
    } else if (dg_row == 4) { gd_toggle(dg_cur, 100); dg_sheet = 0; say("HIT DELETED"); }
}
COLD static int force_of(int vel, int acc) { return acc ? 7 : vel7(vel); }
/* how much of a note is filled on the piano roll, in NR_PROB's sevenths: a chance, 1 OF n; 7: a fill's (hollow); 0 always (whole) */
COLD static int nr_chance(int c)
{
    int n = !c ? 0 : c < SEQ_CHANCE ? 7 : (c & 0xC0) == SEQ_CHANCE ? ((c & 15) * 7 + 5) / 10 : (7 + ((c >> 3) & 7) / 2) / clampi((c >> 3) & 7, 1, 7);
    return (c && n < 1 ? 1 : c >= SEQ_CHANCE && n > 6 ? 6 : n) * NR_PROB;
}
/* DECAY, a step's own: its note dies away in that time, whatever the sound holds: DEC_K's first value locked, its second
 * (the level held) at nothing; turned back through the sound's own place, the sound's own again (--) */
COLD static int dec_own(int n) { int e = S.trk[trk].patch.engine, c = kit_cell(trk, n); return c >= 0 && dust_kit(&S.trk[trk].patch) ? kdec[c] * 255 / 127 : lock_own(trk, DEC_K[0][e]); }
COLD static void dec_put(int st, int x)                  /* x 0..255, -1 none */
{
    const uint8_t k[2] = { DEC_K[0][S.trk[trk].patch.engine], DEC_K[1][S.trk[trk].patch.engine] };
    if (k[1] != k[0]) seq_lock_set(&Q, trk, st, k[1], x < 0 ? -1 : 2);
    seq_lock_set(&Q, trk, st, k[0], x);
    if (x >= 0 && seq_lock_get(&Q, trk, st, k[0]) < 0) { if (k[1] != k[0]) seq_lock_set(&Q, trk, st, k[1], -1); say_bad("NO ROOM: 64 LOCKS A CLIP"); }
}
COLD static void dec_turn(int st, int d)
{
    int e = S.trk[trk].patch.engine, was = seq_lock_get(&Q, trk, st, DEC_K[0][e]), sel = ne_sel(), own = dec_own(sel < 0 ? 60 : Q.t[trk].pat[Q.t[trk].cur].ev[sel].note), x = clampi((was < 0 ? own : was) + 5 * d, 2, 255);
    if (e == ENG_FM6 && base[trk][SP_H_OFF] > 0.5f) { say_bad("ADSR IS OFF: ENV > MOTION"); return; }
    if (was >= 0 && (was > own ? x <= own : was < own && x >= own)) { dec_put(st, -1); say("DECAY: THE SOUND'S OWN"); }
    else dec_put(st, x);
}
COLD static void dec_go(int from, int to)                /* a note went from a step to another (to -1: erased): its DECAY with it */
{
    const uint8_t k[2] = { DEC_K[0][S.trk[trk].patch.engine], DEC_K[1][S.trk[trk].patch.engine] }; int x = seq_lock_get(&Q, trk, from, k[0]);
    if (x < 0 || (k[1] != k[0] && seq_lock_get(&Q, trk, from, k[1]) != 2)) return;
    if (to >= 0 && to != from) dec_put(to, x);
    if (!ne_count(from)) dec_put(from, -1);
}
static const char *const FORCE[8] = { "GHOST", "LIGHT", "SOFT", "MEDIUM", "NORM", "STRONG", "HARD", "ACC" };
COLD static void ne_knob(ui_view *v, int i, int k, const seq_ev *e)   /* one of NOTES' knobs (NE_KN) for note e, 0: none there */
{
    char b[24], *p;
    if (!e) knob(v, i, k == 'N' ? "NOTE" : k == 'F' ? "FORCE" : k == 'P' ? "PROB" : k == 'L' ? "LEN" : k == 'R' ? "RATCH" : "DECAY", "--", -1, 0);
    else if (k == 'N') knob_note(v, i, e->note);
    else if (k == 'F') { int f = force_of(e->vel, e->ratchet & SEQ_ACCENT); knob(v, i, "FORCE", FORCE[f], f * 100 / 7, f == 7); }
    else if (k == 'P') knob_prob(v, i, e->cond);
    else if (k == 'L') {
        const seq_track *t = &Q.t[trk]; int l10 = e->len * 10 / SEQ_TPS;
        p = put_u(b, (uint32_t)l10 / 10u); if (l10 % 10) { *p++ = '.'; p = put_u(p, (uint32_t)l10 % 10u); } *p = 0;
        knob(v, i, "LEN", b, e->len * 100 / (t->pat[t->cur].steps * SEQ_TPS), 0);
    } else if (k == 'R') { int r = 1; seq_step_info(&Q, trk, ne_step, 0, &r); if (e->ratchet & SEQ_SLIDE) knob(v, i, "RATCH", "SLIDE", 0, 1); else knob_rat(v, i, r); }
    else {
        int dk = DEC_K[0][S.trk[trk].patch.engine], x = seq_lock_get(&Q, trk, ne_step, dk);
        if (x >= 0) *lock_text(b, dk, x) = 0; else put_s(b, "--")[0] = 0;
        knob(v, i, "DECAY", b, (x >= 0 ? x : dec_own(e->note)) * 100 / 255, 0);
    }
}
/* ---------------------------------------------------------------- HOME: the menu's sections, the calibration */
/* (0: the project, HOME held: its keys OPEN NEW SAVE) sorted: what the panel does, the sound, the
 * takes, the wires, the clock, the load, the machine; the setup pages GLO had: their page's knobs (HOME_PG) */
#define HOME_NSEC 9
#define HOME_SYS 7
#define HOME_LOAD 8
#define HOME_FAM(i) (0x9E >> (i) & 1)                                 /* (those that begin a family: MIDI REMOTE SYNC, SYSTEM LOAD) */
static const char *const HOME_SEC[HOME_NSEC] = { "PROJECT", "PANEL", "AUDIO", "REC", "MIDI", "REMOTE", "SYNC", "SYSTEM", "LOAD" };
static const uint8_t HOME_PG[HOME_NSEC] = { 0, 0, 0, PG_REC, PG_MIDI, PG_MIDI2, PG_SYNC, 0, 0 };
static const int8_t HOME_ROW[HOME_NSEC][4] = { { -1, -1, -1, -1 }, { HS_LIGHTS, HS_KEYS, HS_NOTES, HS_ACCEL },
                                       { HS_LOWCUT, HS_USB, HS_RATE, HS_RESO }, { -1 }, { -1 }, { -1 }, { -1 },
                                       { -5, -3, -1, -1 }, { HS_CORE2, -1, -1, -1 } };   /* (-5: the version, -3: the calibration) */
static const char *const HS_LABEL[HS_N] = { "KNOB ACCEL", "LIGHTS", "KEYS", "NOTES", "SPEAKER LOWCUT", "USB AUDIO", "USB RATE", "FILTER RESO", "DRUM PREVIEW", "2ND CORE" };
COLD static const char *home_value(int i, char *b)
{
    static const char *const LV[4] = { "OFF", "LOW", "MID", "HIGH" }, *const KY[4] = { "OFF", "C KEYS", "WHITE", "ALL" };
    static const char *const RT[3] = { "AUTO", "44.1k", "48k" };
    switch (i) {
    case HS_LIGHTS: return LV[hs[i] & 3];
    case HS_KEYS: return KY[hs[i] & 3];
    case HS_USB: return hs[i] ? "FULL" : "MASTER";
    case HS_RATE: return RT[hs[i] % 3];
    case HS_RESO: if (!hs[i]) return "OFF"; *put_u(b, hs[i]) = 0; return b;
    default: return hs[i] ? "ON" : "OFF";
    }
}
static const char *const CAL_BTN[14] = { "OCT-", "OCT+", "FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC" };
static const char *const CAL_ENC[7] = { "SELECT", "ALGORITHM", "KNOB 1", "KNOB 2", "KNOB 3", "KNOB 4", "PRESETS" };
static uint32_t cal_prev;
COLD static void cal_start(void)
{
    static const uint8_t B[14] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 }, E[7] = { 0, 1, 2, 3, 4, 5, 6 };
    static const int8_t D[7] = { 1, 1, 1, 1, 1, 1, 1 };
    panel_map(B, E, D);                                    /* (the matrix as it is, while it is asked) */
    cal_step = 0; cal_prev = panel_raw_buttons();
    for (int e = 0; e < 7; e++) panel_raw_enc_take(e);
    say_imp("PRESS THE BUTTON SHOWN");
}
/* one round of the calibration: the button asked for, then each encoder turned clockwise */
COLD static void cal_tick(void)
{
    uint32_t r = panel_raw_buttons(), np = r & ~cal_prev;
    cal_prev = r;
    if (cal_step < 14) {
        if (!np) return;
        int m = 0; while (!((np >> m) & 1u)) m++;
        for (int i = 0; i < cal_step; i++) if (cal_btn[i] == m) { say_bad("TAKEN ALREADY: ANOTHER"); return; }
        cal_btn[cal_step++] = (uint8_t)m;
        if (cal_step == 14) for (int e = 0; e < 7; e++) panel_raw_enc_take(e);
        return;
    }
    for (int e = 0; e < 7; e++) {
        int d = panel_raw_enc_take(e);
        if (!d) continue;
        int k = cal_step - 14;
        for (int i = 0; i < k; i++) if (cal_enc[i] == e) { say_bad("TAKEN ALREADY: ANOTHER"); return; }
        cal_enc[k] = (uint8_t)e; cal_dir[k] = (int8_t)(d > 0 ? 1 : -1);
        if (++cal_step == 21) {
            if (!panel_map(cal_btn, cal_enc, cal_dir)) { cal_ok = 1; say_imp("CALIBRATION DONE"); } else say_bad("CALIBRATION FAILED");
            cal_step = -1; t_input = time_ticks();
        }
        return;
    }
}
COLD static void ml_clear(void)                         /* REMOTE > LEARN CLEAR */
{
    int n = ml_count(); for (int j = 0; j < ML_N; j++) ml_tab[j] = 0;
    char b[32], *p = put_s(b, "MIDI LEARN: "); if (n) { p = put_u(p, (uint32_t)n); p = put_s(p, n > 1 ? " CCS FORGOTTEN" : " CC FORGOTTEN"); } else p = put_s(p, "NO CC LEARNT"); *p = 0; say(b);
}
COLD static int go_again(int k, const char *what);
COLD static void home_knob(int sec, int kn, int d)
{
    int i = HOME_ROW[sec][kn];
    if (i == -3) { if (d > 0 && go_again(23, "CALIBRATION")) cal_start(); return; }
    if (i < 0) return;
    int v = hs[i] + d; hs[i] = (uint8_t)(v < 0 ? 0 : v > HS_MAX[i] ? HS_MAX[i] : v);
    home_apply();
    if (i == HS_LOWCUT) say(hs[i] ? "LOWS CUT UNDER 55 HZ, NOT ON USB" : "ALL THE LOWS");
    if (i == HS_RATE) say(hs[i] ? "USB AUDIO: THIS RATE ONLY" : "USB AUDIO: THE COMPUTER'S RATE");
    if (i == HS_CORE2) say(hs[i] ? "2ND CORE ON" : "2ND CORE OFF: ALL ON CORE 1");
}
COLD static int sb_cat_ok(int c);
COLD static void sb_view(ui_view *v)                    /* SOUNDS: the category, 16 of its sounds a page, as a list (as an iPod classic's) */
{
    char b[12], *p = v->sub; int cur = snd_cur(trk), ed = preset_of[trk] < -1, np = (sb_n + 15) / 16, on = 0, at = 0, n = 0;
    v->page = UI_LAYER; v->title_col = TRK_COL[trk]; v->list = 1; v->list_base = (uint16_t)(sb_pg * 16);
    put_s(v->title, sb_cat_name(sb_cat))[0] = 0;
    for (int i = 0; i < 16; i++) {
        int f = sb_o[i], here = f >= 0 && f == cur;
        on |= here;
        if (f < 0) tile(v, i, "", sb_pg * 16 + i < sb_n ? T_EMPTY : T_NONE, 0, 0);
        else tile(v, i, snd_name(f), here ? T_WHITE : T_DIM, (sb_cat != SB_FAV && fav_at(f) >= 0 ? TF_DOT : 0) | (here && ed ? TF_EDIT : 0), TRK_COL[trk]);
    }
    if (!on && cur >= 0) p = put_s(put_s(p, snd_name(cur)), ed ? " * · " : " · ");   /* (the sound playing, when the list does not show it; what to do) */
    put_s(p, sb_back >= 0 ? "KNOB: STAY" : "KEYS PLAY")[0] = 0;
    for (int c = 0; c < SB_NCAT; c++) if (sb_cat_ok(c)) { n++; at += c <= sb_cat; }
    p = put_u(b, (uint32_t)at); *p++ = '/'; *put_u(p, (uint32_t)n) = 0; knob(v, 0, "CAT", b, -1, 0);
    p = put_u(b, (uint32_t)sb_pg + 1u); *p++ = '/'; *put_u(p, (uint32_t)(np ? np : 1)) = 0; knob(v, 1, "PAGE", b, -1, 0);
    if (sb_cat == SB_FAV && fav_at(cur) >= 0) knob(v, 2, "MOVE", "< >", -1, 0);
    if (fav_ok(cur)) knob(v, 3, "FAV", fav_at(cur) >= 0 ? "REMOVE" : "ADD", -1, 0);
}
/* the battery: ADC channel 3 through the FM-1's divider, 147.7 a volt (M-VAVE's own three bars sit at 531 /
 * 561 / 591: 3.6 / 3.8 / 4.0 V), smoothed (x16); then the charge a Li-ion cell holds at that voltage (at rest).
 * (else it jumps while charging) On the cell the level only falls: the lowest smoothed reading (playing, a
 * few % low). Charging (a computer, or a charger: the reading 10 steps over that floor) the level only climbs, from the
 * reading less what the charger lifts it (~0.1 V); the reading 8 steps under its top = the charger gone. */
static int32_t batt_raw, batt_lo, batt_hi; static int8_t batt_pct = -1; static uint8_t batt_chg;
COLD static int batt_of(int32_t raw)
{
    static const uint16_t MV[12] = { 3300, 3400, 3500, 3600, 3650, 3700, 3750, 3800, 3900, 4000, 4100, 4200 };
    static const uint8_t PC[12] = { 0, 2, 5, 12, 20, 30, 40, 50, 65, 80, 90, 100 };
    int32_t mv = raw * 677 / 1600;
    if (mv <= MV[0]) return 0;
    for (int i = 1; i < 12; i++) if (mv < MV[i]) return PC[i - 1] + (PC[i] - PC[i - 1]) * (mv - MV[i - 1]) / (MV[i] - MV[i - 1]);
    return 100;
}
COLD static void batt_poll(void)
{
    int32_t b = adc_read(ADC_CH_BATT) * 16;
    if (b <= 0) return;
    int usb = usb_host_live(), was = batt_chg, init = !batt_raw;
    if (!batt_raw) batt_raw = batt_lo = batt_hi = b; else batt_raw += (b - batt_raw) / 8;
    if (!batt_chg) { if (batt_raw < batt_lo) batt_lo = batt_raw; if (usb || batt_raw > batt_lo + 10 * 16) batt_chg = 1, batt_hi = batt_raw; }
    else { if (batt_raw > batt_hi) batt_hi = batt_raw; if (!usb && batt_raw < batt_hi - 8 * 16) batt_chg = 0, batt_lo = batt_raw; }
    int p = batt_of(batt_chg ? batt_raw - 15 * 16 : batt_lo);
    if (batt_pct < 0 || init || was != batt_chg || (batt_chg ? p > batt_pct : p < batt_pct)) batt_pct = (int8_t)p;
}
static uint32_t ft_us(void);
static uint8_t hot_k = 255; static uint32_t t_hot;          /* the knob turned last, when: its value white a moment */
COLD static void ft_fit(uint32_t d, int *nb, float *bpm);
/* a controller's controls turned (surf_say): name, value 0..127, the sound's value it is (kp), or SV_*: how its page writes it */
enum { SV_PC = -1, SV_PAN = -2, SV_LO = -3, SV_HI = -4, SV_KPIT = -5, SV_KDEC = -6 };
static struct { char nm[12]; uint8_t id, trk, v; int8_t kp; uint32_t at; } sv[4]; static uint32_t sv_at;
static int sv_live(uint32_t now) { return sv_at && (uint32_t)(now - sv_at) < 1500000u * lsb; }
/* (show what the sound does) the picture value kp of track t is in: HALO's ADSR (as it is heard, engine/fm6.h),
 * SAMPLE's, its low-pass, the 303's filter (CUT RES) or envelope (SOFT DEC); what it is, 0 none */
enum { PIC_ADSR = 1, PIC_SHAPE };
COLD static int pic_of(ui_view *v, int t, int kp)
{
    const float *x = base[t]; int e = S.trk[t].patch.engine, f = 0, a = SP_E0, b = SP_E1;
    if (halo_k(e, kp) >= 0 || halo_sw(e, kp)) {
        const fm6_pic *o = halo_pic(t);
        v->page = UI_ENV; v->ev_on = (uint8_t)(1 + !!o->moved);
        int off = o->moved && gb_pv(x, SP_H_OFF);            /* (switched off: the sound's own in front, the ADSR kept behind) */
        const uint8_t *y = off ? o->y0 : o->y, *y0 = off ? o->y : o->y0, *part = off ? o->part0 : o->part;
        for (int k = 0; k < 3; k++) v->ev_part[k] = part[k];
        for (int k = 0; k < FM6_PIC; k++) { v->ev[0][k] = y[k]; v->ev[1][k] = o->moved ? y0[k] : 0; }
        return PIC_ADSR;
    }
    if (e == ENG_SAMPLE && kp >= SP_ATK && kp <= SP_REL) { v->page = UI_ENV; v->ev_on = 0; return PIC_ADSR; }
    if (e == ENG_ACID) { if (kp == SP_E0 || kp == SP_E1) f = 1; else if (kp == SP_A_SOFT || kp == SP_E3) { f = 2; a = SP_A_SOFT; b = SP_E3; } }
    else if (e == ENG_SAMPLE && kp == SP_E4) { f = 1; a = SP_E4; b = -1; }
    if (!f) return 0;
    int ft = e == ENG_ACID ? gb_iv(x[SP_FTYPE], 0, GB_ACID_NFILT - 1) : 0;
    v->shape_kind = (uint8_t)f; v->shape_c = (uint8_t)(f == 2 ? 68 : ft == 3 || ft == 6 ? 6 : 0);   /* (the 303 falls exponentially; the filters of four poles, MINI and JUNO, steeper) */
    v->shape_a = (uint8_t)(x[a] * 100.0f + 0.5f); v->shape_b = (uint8_t)(b < 0 ? 0.0f : x[b] * 100.0f + 0.5f);
    return PIC_SHAPE;
}
/* the controls a controller turns, up to 4 side by side over the page, each in its place (surf_say), over the picture of what
 * they do; an ADSR's alone: its page as ENV has it, the four, the one turned lit */
COLD static void sv_text(char *b, int what, int v)
{
    int x = what == SV_HI ? ((64 - ((v + 1) >> 1)) * 100 + 32) / 64 : pc7(v); char *p;   /* (HI CUT: 127 is open; HOME's figure: how much it cuts) */
    if (what == SV_PAN) { pan_text(b, x - 50); return; }
    if (((what == SV_LO || what == SV_HI) && !x) || (what == SV_KDEC && v > 126)) p = put_s(b, "OFF");
    else if (what == SV_KPIT) p = put_i(b, (v * 48 + 63) / 127 - 24);
    else p = put_u(b, (uint32_t)(what != SV_KDEC ? x : v ? v : 1));
    *p = 0;
}
COLD static void surf_view(ui_view *v, uint32_t now)
{
    int e = S.trk[trk].patch.engine, all = 1, in[4], on[4];
    v->page = UI_GENERIC; v->shape_kind = 0; v->om = 0; v->ntab = 0; v->chop_n = 0; v->wave = 0; v->dim = 0; v->info = 0; v->hot_k = 255;
    for (int i = 0; i < 4; i++) {
        in[i] = sv[i].id && (uint32_t)(now - sv[i].at) < 1500000u * lsb;   /* (1.5 s after its last move: gone) */
        on[i] = in[i] && (uint32_t)(sv_at - sv[i].at) < 300000u * lsb;
        if (in[i] && (sv[i].trk != trk || sv[i].kp < 0 || pic_of(v, trk, sv[i].kp) != PIC_ADSR)) all = 0;
    }
    if (v->page == UI_ENV) { v->tab[0] = e == ENG_FM6 && gb_pv(base[trk], SP_H_OFF) ? "ADSR OFF" : "ADSR"; v->ntab = 1; v->tab_at = 0; }   /* (not the page under it) */
    for (int i = 0; i < 4; i++) {
        char b[16]; int t = sv[i].trk, kp = sv[i].kp, x = sv[i].v * 100 / 127, lit = on[i]; const char *nm = sv[i].nm;
        if (all) {
            t = trk; kp = e != ENG_FM6 ? SP_ATK + i : i == 3 ? SP_REL : SP_X0 + i; nm = pdesc_of(e, kp)->name; lit = 0;
            for (int j = 0; j < 4; j++) if (on[j] && sv[j].kp == kp) lit = 1;
        } else if (!in[i]) { v->knob[i].label = 0; continue; }
        int te = S.trk[t].patch.engine;
        if (kp >= 0) { param_text(b, te, kp, base[t][kp]); x = param_bar(te, kp, base[t][kp]); } else sv_text(b, kp, sv[i].v);
        knob(v, i, nm, b, x, lit); v->knob[i].col = v->col[t]; v->knob[i].own = param_own(te, kp);
    }
}
COLD static void fill_view(ui_view *v)                  /* (v zeroed before: a knob with no label, a picture with nothing: not shown) */
{
    if (splash_on) { v->page = UI_SPLASH; return; }
    uint32_t now = time_ticks();
    char b[40], *p;
    v->trk = trk;
    v->blink = (uint8_t)((now / (250000u * lsb)) & 1u);
    v->batt = batt_pct < 0 ? 255u : (uint8_t)batt_pct;
    /* (a computer: it powers and charges) a host still there (hal/fm1/usb.c: its frame number moving): the
     * cable pulled, the battery's level at once (measured afresh), not at the next start */
    { int usb_live = usb_host_live();
      static int was_live; if (was_live && !usb_live) batt_raw = 0, batt_chg = 0; was_live = usb_live;
      v->batt_usb = (uint8_t)(usb_live || batt_chg); }
    v->bpm = (uint16_t)(Q.bpm + 0.5f);
    { int g = gr_db10(); v->gr10 = (uint16_t)(g < 5 ? 0 : g);   /* (under half a dB: no meter) */ }
    v->octave = (int8_t)(is_drum(trk) ? 0 : oct); v->hot_k = (uint8_t)((uint32_t)(now - t_hot) < 1000000u * lsb ? hot_k : 255u);
    v->pat_badge = Q.t[trk].cur; v->pat_next = (uint8_t)(Q.t[trk].next != SEQ_NONE ? Q.t[trk].next : 255u);
    v->locked = (uint8_t)(locked != 0); v->wv_ls = v->wv_le = v->wv_hit = 255;
    { uint32_t lt = Q.song_play ? 0 : seq_loop_ticks(&Q); v->bar = (uint16_t)((lt ? Q.tick % lt : Q.tick) / SEQ_BAR + 1u); }   /* (the bar loops with the loop) */
    v->beat = (uint8_t)(Q.tick / (4 * SEQ_TPS) % 4u + 1u);
    v->playing = (uint8_t)Q.playing; v->recording = (uint8_t)Q.recording; v->armed = (uint8_t)recording_armed; v->song = (uint8_t)Q.song_play;
    const seq_track *k = &Q.t[trk];
    for (int i = 0; i < 16; i++) v->pad_names[i] = pad_name(i);
    /* each track */
    for (int t = 0; t < NTRK; t++) {
        const seq_track *q = &Q.t[t];
        int steps = q->pat[q->cur].steps, at = Q.playing ? (int)seq_step_of(&Q, t) : -1, first = at >= 0 ? at / 16 * 16 : 0;
        v->col[t] = TRK_COL[t];
        static char snm[UI_NTRK][16]; *put_s(snm[t], trk_snd(t)) = 0; v->sound[t] = snm[t];   /* (kept while the view lives: snd_name's rotate) */
        v->kind[t] = TRK_NAME[t];                         /* (each track its name; its engine on EDIT) */
        v->mute[t] = q->mute; v->solo[t] = solo[t]; v->rec[t] = (uint8_t)(Q.recording && Q.rec_trk == t);
        v->level[t] = (uint8_t)level_of(t);
        seq_cells sc; seq_cells_get(&Q, t, first, -1, 0, &sc);   /* (one pass over the events, not two a step) */
        for (int i = 0; i < 16; i++) {
            int st = first + i; uint8_t f = 0; uint32_t b = 1u << i;
            if (st >= steps) f = UC_OUT;
            else {
                if (sc.any & b) f |= UC_NOTE;
                if (st == at) f |= UC_PLAY;
            }
            v->cells[t][i] = f;
        }
    }
    audio_yield();
    /* the sound */
    const gb_patch *q = &S.trk[trk].patch;
    for (int i = 0; i < GB_NPARAM; i++) v->prm[i] = (uint8_t)pc(base[trk][i]);
    /* a layer (SEQ at once, the others after 0.35 s or once used), else the page */
    uint32_t L = lay();
    int shown = shown_after();
    int layer = (hold_step >= 0 || (L & (1u << BTN_SEQ))) ? BTN_SEQ : !shown ? -1 :
                (L & (1u << BTN_GLO)) ? BTN_GLO : (L & (1u << BTN_SAVE)) ? BTN_SAVE : (L & (1u << BTN_HOME)) ? BTN_HOME :
                (L & (1u << BTN_EDIT)) ? BTN_EDIT : (L & (1u << BTN_SEL)) ? BTN_SEL : (L & (1u << BTN_ARP)) ? BTN_ARP :
                (L & (1u << BTN_FX)) ? BTN_FX : -1;
    int pg = sticky;
    /* REC armed: its screen, on the page it was armed on (SAVE, EDIT... opened then show their own page, and
     * the knobs are theirs: SAVE > PROJECT > KNOB 1 changed the loop's length and saved nothing) */
    int rec_screen = (recording_armed || countin) && !Q.playing && !ft_on && layer < 0 && sticky == armed_page;
    int mpx = layer == BTN_HOME && home_sec ? HOME_PG[home_sec] : 0;   /* a menu section that is a page: drawn as the page, in the menu */
    int tabs_ok = layer < 0;                                          /* a page of its own, no button held: its tabs */
    if (mpx) { pg = mpx; layer = -1; }
    if (layer < 0 && pg == PG_GRID) layer = BTN_SEQ;                 /* (these pages are tiles too) */
    if (layer < 0 && pg == PG_PUNCH) layer = BTN_FX;                  /* (FX's PUNCH page, as FX held) */
    if (layer < 0 && pg == PG_ROLL) layer = BTN_ARP;                  /* (PULSE's ARP > ROLL, as ARP held) */
    if (layer < 0 && pg == PG_MUTE) layer = BTN_GLO;                  /* (GLO > MUTE: the keys tapped, as GLO held) */
    if (layer < 0 && pg == PG_CLIPS) layer = BTN_SAVE;
    if (rescue) {                                           /* RESCUE (OCT- at power-on): what each key does */
        v->page = UI_LAYER; v->title_col = LV_REC;
        put_s(v->title, "RESCUE")[0] = 0; put_s(v->sub, "SAFE START · YOUR PROJECT IS KEPT")[0] = 0;
        for (int i = 0; i < 16; i++) tile(v, i, "", T_NONE, 0, 0);
        tile(v, 0, "PLAY", T_ON, 0, LV_ROSE); tile(v, 1, "START", T_DIM, 0, 0); tile(v, 2, "EMPTY", T_DIM, 0, 0);
        tile(v, 4, "REC", T_RED, 0, 0); tile(v, 5, "USB", T_DIM, 0, 0); tile(v, 6, "DOWNLD", T_DIM, 0, 0); tile(v, 7, "MODE", T_DIM, 0, 0);
        tile(v, 8, "OFF,", T_FRAME, 0, LV_ROSE); tile(v, 9, "PLAY", T_FRAME, 0, LV_ROSE); tile(v, 10, "ON:", T_FRAME, 0, LV_ROSE); tile(v, 11, "MIDI", T_FRAME, 0, LV_ROSE);
        return;
    }
    if (cal_step >= 0) {                                    /* the calibration: what to press or turn */
        v->page = UI_GENERIC;
        p = put_s(v->title, "CALIBRATE "); p = put_u(p, (uint32_t)cal_step + 1u); p = put_s(p, "/21"); *p = 0;
        knob(v, 0, cal_step < 14 ? "PRESS" : "TURN →", cal_step < 14 ? CAL_BTN[cal_step] : CAL_ENC[cal_step - 14], -1, 1);
    } else if (ft_on && layer < 0) {                        /* a free take: its seconds, the loop it would make */
        v->page = UI_REC; v->rec_kind = 4;
        uint32_t d = ft_us(); int nb; float bpm; ft_fit(d > 400000u ? d : 400000u, &nb, &bpm);
        v->take_secs = (uint8_t)(d / 1000000u > 99u ? 99u : d / 1000000u); v->take_bars = (uint8_t)(d > 400000u ? nb : 0); v->take_bpm = (uint16_t)(bpm + 0.5f);
    } else if (rec_screen) {                                /* REC: MODE LEN START QUANT */
        v->page = UI_REC;
     int empty = project_empty() && rec_wr != RW_MOTION, spb = seq_steps_per_bar(&Q, trk), st = k->pat[k->cur].steps;
        v->rec_kind = (uint8_t)(countin ? 3 : empty && !rec_mode ? 0 : rec_count ? 2 : 1);
        v->count_n = (uint8_t)(countin ? 4u - cin_ticks / (4 * SEQ_TPS) : 0u);
        int fr = empty && !rec_mode, qi = k->quant ? 1 + k->qgrid : 0;   /* QUANT: OFF, or the grid the notes go to */
        if (!countin) {
            knob(v, 0, "MODE", fr ? "FREE" : "TEMPO", fr ? 0 : 100, 0);
            if (!fr) {
                p = put_u(b, (uint32_t)(st % spb ? st : st / spb)); *put_s(p, st % spb ? " ST" : st == spb ? " BAR" : " BARS") = 0;
                knob(v, 1, "LEN", b, st * 100 / SEQ_MAXSTEPS, 0); knob(v, 2, "START", rec_count ? "COUNT" : "NOTE", rec_count * 100, 0);
            }
            knob(v, 3, "QUANT", qi ? seq_qgrid_name[k->qgrid] : "OFF", qi * 100 / SEQ_NQGRID, 0);
        }
    } else if (layer < 0 && pg == PG_SONG) {              /* SONG: its entries */
        v->page = UI_SONG; v->title_col = LV_ROSE;
        put_s(v->title, "SONG")[0] = 0;
        put_s(v->sub, Q.song_rec ? "RECORDING · 2: STOP" : Q.song_play ? "PLAYING · 1: LOOP" : "1: PLAY · 2: REC")[0] = 0;   /* (its keys) */
        int n = Q.song_n;
        if (sg_cur >= n) sg_cur = n ? n - 1 : 0;
        int first = sg_cur > 2 ? sg_cur - 2 : 0, at = seq_song_at(&Q);
        if (first + 5 > n) first = n > 5 ? n - 5 : 0;
        v->sg_n = 0;
        for (int i = first; i < n && v->sg_n < 5; i++) {
            ui_songrow *r = &v->sg[v->sg_n++];
            const seq_song_ev *e = &Q.song[i];
            r->num = (uint8_t)(i + 1); r->pat = e->pat[trk]; r->bars = (uint16_t)seq_song_len_of(&Q, i); r->flags = 0;
            if (i == sg_cur) r->flags |= SR_SEL;
            for (int t = 0; t < NTRK; t++) if (e->pat[t] != e->pat[trk]) r->flags |= SR_MIX;
            if (!k->pat[e->pat[trk]].n) r->flags |= SR_EMPTY;
            if ((e->mute >> trk) & 1u) r->flags |= SR_MUTE;
            if (i == at) r->flags |= SR_PLAY;
        }
        if (n) { p = put_u(b, (uint32_t)sg_cur + 1u); *p++ = '/'; p = put_u(p, (uint32_t)n); *p = 0; } else put_s(b, "--")[0] = 0;
        knob(v, 0, "LINE", b, n > 1 ? sg_cur * 100 / (n - 1) : 0, 0);
        if (n) { const seq_song_ev *e = &Q.song[sg_cur]; *put_u(b, (uint32_t)e->pat[trk] + 1u) = 0;
                 knob(v, 1, "PAT", b, e->pat[trk] * 100 / (SEQ_NPAT - 1), 0);
                 int bl = seq_song_len_of(&Q, sg_cur); *put_u(b, (uint32_t)bl) = 0; knob(v, 2, "BARS", b, (bl > 64 ? 64 : bl) * 100 / 64, 0); }
        knob_n(v, 3, "LINES", n, n * 100 / SEQ_SONG);
    } else if (layer < 0 && pg == PG_SND) {               /* SOUNDS: tiles, as a layer */
        sb_view(v);
    } else if (layer >= 0) {
        v->page = UI_LAYER; v->title_col = 0;
        for (int i = 0; i < 16; i++) tile(v, i, "", T_NONE, 0, 0);
        if (layer == BTN_FX) {                                  /* PUNCH: the 27 keys, the master bus */
            v->page = UI_KEYS; v->title_col = LV_ROSE;
            put_s(v->title, "PUNCH")[0] = 0;
            *put_u(put_s(v->head_r, "FADE "), S.pk_fade) = 0;
            { int r = (held_btn >> BTN_OCT_DOWN) & 1u, e = (held_btn >> BTN_OCT_UP) & 1u;
              put_s(v->sub, r && e ? "REV + ECHO THROW" : e ? "ECHO THROW" : r ? "REV THROW" : lay_on(BTN_FX) ? "HOLD + KEY" : "SELECT: THE EFFECTS")[0] = 0; }
            int on = punch_key >= 0 ? punch_of_key(punch_key) : -1;
            for (int i = 0; i < 16; i++) tile(v, i, PK_NAME[i], i == on ? T_WHITE : T_DIM, 0, 0);
            for (int j = 0; j < 11; j++) { ui_tile *t = &v->btile[j]; t->col = 0; const char *nm = PK_NAME[16 + j]; int c = 0; for (; nm[c] && c < 9; c++) t->text[c] = nm[c]; t->text[c] = 0; t->style = (uint8_t)(16 + j == on ? T_WHITE : T_DIM); }
            knob_dj(v, 0, S.trk[trk].filt.tgt);              /* (the track's own; the master's: GLO > MASTER) */
        } else if (layer == BTN_SEQ && hold_step >= 0) {
            int drum = is_drum(trk), note = last_note & 15, vel = 0, nud = 0, c, r, has = 1, fl = 0;
            seq_step_info(&Q, trk, hold_step, &c, &r);
            if (drum) { r = 1; has = seq_hit_get(&Q, trk, hold_step, note, &vel, &r); seq_step_get(&Q, trk, hold_step, 0, 0, &nud); }   /* the drums: the sound picked, its own force and strikes */
            else { seq_step_get(&Q, trk, hold_step, &note, &vel, &nud); fl = seq_step_flags(&Q, trk, hold_step); }
            p = put_s(v->title, "STEP "); p = put_u(p, (uint32_t)hold_step + 1);
            if (hold_more) { int m = 0; for (int i = 0; i < 16; i++) m += (hold_more >> i) & 1; *p++ = '+'; p = put_u(p, (uint32_t)m); }
            *p = 0; v->title_col = TRK_COL[trk];
            int lv = seq_lock_get(&Q, trk, hold_step, lock_param);
            p = put_s(v->sub, "LOCK "); p = put_s(p, lock_name(lock_param)); *p++ = ' ';
            if (lv >= 0) p = lock_text(p, lock_param, lv); else p = put_s(p, "--");
            p = put_s(p, " · "); p = cond_name(p, c); *p = 0;
            step_tiles(v);
            knob_note(v, 0, note);
            if (!has) knob(v, 1, "FORCE", "--", -1, 0);
            else if (fl & SEQ_ACCENT) knob(v, 1, "FORCE", "ACC", 100, 1);
            else if (drum) knob(v, 1, "FORCE", FORCE[vel7(vel)], vel * 100 / 127, 0); else knob_n(v, 1, "FORCE", vel, vel * 100 / 127);
            if (!has) knob(v, 2, "RATCH", "--", -1, 0); else if (fl & SEQ_SLIDE) knob(v, 2, "RATCH", "SLIDE", 0, 1); else knob_rat(v, 2, r);
            knob_nudge(v, 3, nud);
        } else if (layer == BTN_SEQ && !(L & (1u << BTN_SEQ)) && has_grid(trk)) {   /* DRUMS: the kit's grid */
            static char nm[12];
            v->page = UI_DRUMS; v->drum_sel = (uint8_t)gd_row(); v->drum_n = (uint8_t)gd_rows(); note_name(nm, trk, gd_kit() ? 60 + gd_row() : gd_row()); v->cell = nm;
            put_s(v->title, TRK_NAME[trk])[0] = 0;
            int steps = k->pat[k->cur].steps, at = Q.playing ? (int)seq_step_of(&Q, trk) - page * 16 : -1;
            v->drum_at = (int8_t)(at >= 0 && at < 16 ? at : -1);
            /* the 16 sounds' rows and the sound picked's hits in one pass over the events (256 passes before:
             * some milliseconds with a full pattern, the sound's crackle) */
            int vv = 0, has;
            seq_cells sc; seq_cells_get(&Q, trk, page * 16, gd_row(), gd_kit(), &sc);
            for (int r = 0; r < 16; r++) v->drum_row[r] = sc.row[r];
            /* the step picked framed, the sound picked's levels as shades and its ratchets as notches */
            if (grid_on()) dg_fix();
            v->drum_cur = (int8_t)(grid_on() && dg_cur / 16 == page ? dg_cur % 16 : -1);
            v->drum_lvl = 0; v->drum_rat = 0;
            for (int i = 0; i < 16; i++) if (sc.hit & (1u << i)) { v->drum_lvl |= (uint32_t)dg_lvl(sc.vel[i]) << (2 * i); v->drum_rat |= (uint32_t)(sc.ratn[i] - 1) << (2 * i); }
            int n = gd_note(dg_cur); has = seq_hit_get(&Q, trk, dg_cur, n, &vv, 0);
            if (!grid_on()) steps_knobs(v);
            else if (dg_sheet) sheet_view(v, DG_ROW, 5, dg_row, dg_cur, steps, has);
            else {
                knob_note(v, 0, n); knob_step(v, 1, dg_cur, steps);
                knob(v, 2, "FORCE", has ? FORCE[vel7(vv)] : "OFF", has ? 16 + vel7(vv) * 14 : 0, 0);
                int c = 0; seq_step_info(&Q, trk, dg_cur, &c, 0); knob_prob(v, 3, c);
            }
        } else if (layer == BTN_SEQ) {
            p = put_s(v->title, "STEPS"); v->title_col = TRK_COL[trk];   /* the block shown, SELECT walks it */
            if (k->pat[k->cur].steps > 16) { *p++ = ' '; p = put_u(p, (uint32_t)page * 16 + 1); *p++ = '-'; p = put_u(p, (uint32_t)page * 16 + 16); }
            *p = 0;
            put_s(v->sub, TRK_NAME[trk])[0] = 0;             /* (the sound: on KNOB 1) */
            step_tiles(v);
            steps_knobs(v);
        } else if (layer == BTN_GLO) {                       /* MUTE as the keyboard, from anywhere */
            uint16_t dm = *dmute_p();
            v->page = UI_KEYS; put_s(v->title, "MUTE")[0] = 0; put_s(v->sub, (L & (1u << BTN_GLO)) ? "OCT+ MIDI LEARN" : "KEY TAPPED = MUTE")[0] = 0;
            for (int i = 0; i < 16; i++) tile(v, i, v->pad_names[i & 15], (dm >> i) & 1u ? T_EMPTY : T_DIM, 0, TRK_COL[MIDI_DRUM_TRACK]);
            for (int j = 0; j < 11; j++) {
                static const char *const FB[3] = { "FILL", "BAR", "TAP" };
                ui_tile *t = &v->btile[j]; int r = j & 3;
                p = j < 4 ? put_s(t->text, TRK_NAME[r]) : j < 8 ? put_u(put_s(t->text, "SOLO "), (uint32_t)r + 1u) : put_s(t->text, FB[j - 8]); *p = 0;
                t->col = j < 8 ? TRK_COL[r] : LV_ROSE;
                t->style = (uint8_t)(j < 4 ? (Q.t[r].mute ? T_EMPTY : T_DIM) : j < 8 ? (solo[r] ? T_WHITE : T_DIM) : (j == 8 && Q.fill) || (j == 9 && Q.fill_bar) ? T_WHITE : T_DIM);
            }
        } else if (layer == BTN_SAVE) {
            /* LAUNCH, as the editor's session grid (app/ui.c page_launch) */
            uint16_t ac = TRK_COL[trk];
            v->page = UI_LAUNCH; v->ln_top = (uint8_t)ln_top; v->ln_scn = (const uint8_t (*)[7])scn; v->ln_cln = &cln[0][0][0]; v->ln_copy = (uint8_t)(ln_hold >= 0 ? ln_srow * 5 + ln_sone + 1 : 255);
            put_s(v->title, "CLIPS")[0] = 0; v->title_col = ac;
            if (ln_hold >= 0) put_s(v->sub, "ERASE SIZE PITCH SHIFT")[0] = 0;
            else if (Q.song_rec) put_s(v->sub, "SONG REC · PLAY YOUR CLIPS")[0] = 0;
            else if (Q.song_play) { p = put_s(v->sub, "SONG · "); p = put_u(p, Q.song_len); p = put_s(p, " BARS"); *p = 0; }
            else put_s(v->sub, "HOLD + TAP: COPY")[0] = 0;
            for (int t = 0; t < NTRK; t++) {                 /* (each track: the clip waiting, the loop played) */
                const seq_track *q = &Q.t[t]; int st = q->pat[q->cur].steps;
                v->ln_next[t] = (uint8_t)(q->next < SEQ_NPAT && q->next != q->cur ? q->next : q->cue ? q->cur : 255);   /* (stopping or coming back: blinks) */
                v->ln_prog[t] = (uint8_t)(Q.playing && st ? seq_step_of(&Q, t) % (uint32_t)st * 100u / (uint32_t)st : 0u);
            }
            for (int i = 0; i < SEQ_NPAT; i++) {
                int tr = 0;
                for (int t = 0; t < NTRK; t++) { int has = pat_used(t, i) || Q.t[t].pat[i].made; tr |= (has | (Q.t[t].cur == i && !Q.t[t].mute && (Q.playing || has)) << 4) << t; }
                tile(v, i, "", T_DIM, 0, ac); v->tile[i].trks = (uint8_t)tr;
            }
            if (go_arm >= GO_OVER && (uint32_t)(now - t_go) < 3000000u * lsb) tile(v, (go_arm - GO_OVER) / 5, "", T_FRAME, TF_BLINK, ac);
        } else if (layer == BTN_HOME && home_sec) {             /* the menu: a section's four settings */
            v->page = UI_MENU;                               /* (its sections, the one shown: below) */
            if (home_sec == HOME_LOAD) {                     /* LOAD: each track's voices, the rest, the cores (app/ui.c) */
                v->ld_on = 1; for (int t = 0; t < 4; t++) v->ld[t] = load_trk[t];
                v->ld[4] = load_mix; v->ld[5] = (uint8_t)(load_avg > 255u ? 255u : load_avg); v->ld[6] = two && hs[HS_CORE2] ? load_c2 : 255u;
                v->ld[7] = (uint8_t)(load_max > 255u ? 255u : load_max);
            }
            if (home_sec == HOME_SYS) v->note = crash_msg;   /* SYSTEM: the last stop, until a power-off */
            for (int i = 0; i < 4; i++) {
                int r = HOME_ROW[home_sec][i];
                if (r == -3) { knob(v, i, "HARDWARE CALIBRATION", "GO", -1, 0); continue; }
                if (r == -5) { knob(v, i, "VERSION", VERSION, -1, 0); continue; }
                if (r == -1) continue;
                knob(v, i, HS_LABEL[r], home_value(r, b), hs[r] * 100 / HS_MAX[r], 0);
            }
        } else if (layer == BTN_SEL) {                           /* KEY: each key the song's root, the one it has lit; on SPLIT, where the right hand starts */
            int spl = trk == 1 && om[OMV_MODE] == OM_SPLIT, t = is_drum(trk) ? 1 : trk; const harm_cfg *h = &harm[t];
            v->page = UI_KEYS; v->title_col = TRK_COL[trk]; put_s(v->title, "KEY")[0] = 0;
            if (spl) { p = put_s(v->sub, "SPLIT AT "); note_name(p, 1, om[SPV_POINT]); }
            else { p = put_s(v->sub, harm_note_name[h->root]); *p++ = ' '; p = put_s(p, harm_scale_name[h->scale]); if (h->transpose) p = put_i(put_s(p, " · PITCH "), h->transpose); *p = 0; }
            for (int i = 0; i < 27; i++) {
                int key = i < 16 ? white_key[i] : DB_KEY[i - 16], on = spl ? 53 + key == om[SPV_POINT] : (53 + key) % 12 == h->root;
                ui_tile *q = i < 16 ? &v->tile[i] : &v->btile[i - 16];
                put_s(q->text, harm_note_name[(53 + key) % 12])[0] = 0; q->style = on ? T_ON : T_DIM; q->col = TRK_COL[trk];
            }
            if (!is_drum(trk)) { knob_i(v, 0, "PITCH", h->transpose, 50 + h->transpose * 50 / 24); keys_knobs(v, h); }   /* (as SEL's page, whose ROOT is a key here) */
        } else if (layer == BTN_ARP) {                           /* ROLL */
            put_s(v->title, "ROLL")[0] = 0; v->title_col = LV_ROSE;
            put_s(v->sub, (L & (1u << BTN_ARP)) ? "KEY HELD · REPEATS" : "HOLD ARP + KEY · REPEATS")[0] = 0;
            for (int i = 0; i < 16; i++) { int n = is_drum(trk) ? i : note_of_key(white_key[i]); note_name(b, trk, n); tile(v, i, b, key_nn[white_key[i]] ? T_WHITE : T_EMPTY, 0, 0); }
            knob(v, 0, "RATE", ROLL_NAME[roll_rate], roll_rate * 25, 0);
        } else if (is_drum(trk) && dm_mode) {                    /* EDIT, the drums' MUTE: a muted sound red, OFF */
            put_s(v->title, "MUTE")[0] = 0; v->title_col = LV_REC;
            put_s(v->sub, "KEY: ITS SOUND · BLACK KEY: ERASE")[0] = 0;
            for (int i = 0; i < 16; i++) {
                int off = (dm_live >> i) & 1u;
                tile(v, i, off ? "OFF" : v->pad_names[i & 15], off ? T_RED : pattern_has_note(trk, i) ? T_DIM : T_EMPTY, 0, 0);
            }
            knob(v, 0, "SHIFT", "< >", -1, 0); knob_n(v, 1, "LEN", k->pat[k->cur].steps, k->pat[k->cur].steps * 100 / SEQ_MAXSTEPS);
        } else {                                                /* EDIT: erase */
            put_s(v->title, "ERASE")[0] = 0;
            put_s(v->sub, Q.playing ? is_drum(trk) ? "KEY HELD: ERASES · BLACK KEY: MUTE" : "KEY HELD: ERASES AS IT PASSES" : is_drum(trk) ? "KEY: ITS SOUND OUT · BLACK KEY: MUTE" : "KEY: ITS NOTE OUT")[0] = 0;
            for (int i = 0; i < 16; i++) {
                int n = is_drum(trk) ? i : note_of_key(white_key[i]);
                note_name(b, trk, n);
                tile(v, i, b, pattern_has_note(trk, n) ? T_DIM : T_EMPTY, 0, 0);
            }
            knob(v, 0, "SHIFT", "< >", -1, 0); knob_n(v, 1, "LEN", k->pat[k->cur].steps, k->pat[k->cur].steps * 100 / SEQ_MAXSTEPS);
            if (!is_drum(trk)) knob(v, 2, "PITCH", "< >", -1, 0);
        }
    } else {
        v->page = UI_GENERIC;
        if (IS_NOTES(pg) && !is_drum(trk)) {
            v->page = UI_NOTES;
            const seq_pat *pp = &k->pat[k->cur];
            if (ne_step >= pp->steps) { ne_step = 0; ne_sub = 0; }
            int nv = NE_ZOOM[ne_zoom], first = ne_step / nv * nv, last = first + nv < pp->steps ? first + nv : pp->steps, sel = ne_sel();
            p = put_s(v->title, pg == PG_NOTES2 ? "DECAY " : "NOTES "); p = put_u(p, (uint32_t)first + 1u); *p++ = '-'; p = put_u(p, (uint32_t)last); *p = 0;
            int lo = 127, hi = 0, n = 0, sp = sel >= 0 ? pp->ev[sel].note : last_note;
            for (int i = 0; i < pp->n && n < UI_NOTES_MAX; i++) {
                const seq_ev *e = &pp->ev[i]; int es = ev_step(pp, e->tick);
                if (es < first || es >= last) continue;
                /* where it plays: pulled to its step by QUANT (a take is kept as played; at QUANT ON it was
                 * drawn between the steps it plays on) */
                int G = seq_qgrid_ticks[k->qgrid < SEQ_NQGRID ? k->qgrid : 0], et = (int)e->tick, g = (et + G / 2) / G * G; et += (g - et) * (int)k->quant / 100;
                if (et >= (int)pp->steps * SEQ_TPS) et -= (int)pp->steps * SEQ_TPS;
                int x = (et - first * SEQ_TPS) * 64 / (nv * SEQ_TPS), l = e->len * 64 / (nv * SEQ_TPS);
                ui_note *u = &v->nr[n++];
                u->x = (uint8_t)(x < 0 ? 0 : x > 63 ? 63 : x); u->len = (uint8_t)(l < 1 ? 1 : l > 64 ? 64 : l); u->pitch = e->note;
                u->flags = (uint8_t)((i == sel ? NR_SEL : 0) | ((e->ratchet & SEQ_ACCENT) ? NR_ACC : 0) | ((e->ratchet & SEQ_SLIDE) ? NR_SLIDE : 0) |
                                     (e->vel < 50 ? NR_GHOST : e->vel < 85 ? NR_SOFT : 0) | nr_chance(e->cond));
                if (e->note < lo) lo = e->note;
                if (e->note > hi) hi = e->note;
            }
            v->nr_n = (uint8_t)n;
            if (!n) lo = hi = sp;
            if (hi - lo > 17) { lo = sp - 9 < 0 ? 0 : sp - 9; hi = lo + 17; if (hi > 127) { hi = 127; lo = 110; } }   /* (too wide: 18 rows around the note edited) */
            while (hi - lo < 11) { if (lo > 0) lo--; if (hi - lo < 11 && hi < 127) hi++; }   /* (12 rows at least: 10 px each) */
            v->nr_lo = (uint8_t)lo; v->nr_hi = (uint8_t)hi; v->nr_cur = (uint8_t)(ne_step - first); v->nr_cols = (uint8_t)nv; v->nr_bar = (uint8_t)seq_steps_per_bar(&Q, trk);
            int at = Q.playing ? (int)seq_step_of(&Q, trk) : -1;
            v->nr_kit = (uint8_t)kit_on(trk);
            v->nr_play = (uint8_t)(at >= first && at < last ? (at - first) * 64 / nv : 255);
            if (ne_sheet) sheet_view(v, NE_ROW, 4, ne_row, ne_step, pp->steps, sel >= 0);
            else {
                int cnt = ne_count(ne_step); const char *kn = NE_KN[pg == PG_NOTES2];
                knob_step(v, 0, ne_step, pp->steps);
                if (cnt > 1) { p = v->knob[0].value; while (*p) p++; p = put_u(put_s(p, "·"), (uint32_t)ne_sub + 1u); *p++ = '/'; p = put_u(p, (uint32_t)cnt); *p = 0; }   /* (several there: which) */
                for (int i = 1; i < 4; i++) ne_knob(v, i, kn[i], sel >= 0 ? &pp->ev[sel] : 0);
            }
        } else if (pg == PG_TRACKS) {
            v->page = UI_TRACKS; v->mx_row = 0;
            knob_p(v, 0, "LEVEL", level_of(trk)); knob_pan(v, 1);
            /* LO CUT and HI CUT together: LO CUT the track's own high-pass, HI CUT its filter's low-pass side */
            int hp = pc(S.trk[trk].lcut.tgt), lp = pc(-S.trk[trk].filt.tgt);
            if (hp > 0) knob_p(v, 2, "LO CUT", hp); else knob(v, 2, "LO CUT", "OFF", 0, 0);
            if (lp > 0) knob_p(v, 3, "HI CUT", lp); else knob(v, 3, "HI CUT", "OFF", 0, 0);
        } else if (pg == PG_MIX) {                           /* GLO > MIX: KNOB 1..4 the 4 tracks, PRESETS the row (LEVEL PAN FILTER CHO DLY REV) */
            v->page = UI_TRACKS; v->mx_row = (uint8_t)(mix_row + 1); int mr = mix_row;
            for (int t = 0; t < NTRK; t++) {
                gb_track *k = &S.trk[t];
                float f = k->filt.tgt, m = k->meter;
                v->mx_pan[t] = (int8_t)(pc(k->pan.tgt) - 50);
                v->mx_flt[t] = (int8_t)(f * 100.0f + (f >= 0.0f ? 0.5f : -0.5f));
                v->mx_snd[t][0] = (uint8_t)pc(k->send_cho.tgt); v->mx_snd[t][1] = (uint8_t)pc(k->send_dly.tgt); v->mx_snd[t][2] = (uint8_t)pc(k->send_rev.tgt);
                v->mx_vu[t] = (uint8_t)(m <= 0.0f ? 0 : m >= 1.0f ? 100 : (int)(m * 100.0f));
                int x = mr == 0 ? v->level[t] : mr == 1 ? v->mx_pan[t] : mr == 2 ? v->mx_flt[t] : v->mx_snd[t][mr - 3];
                if (mr == 2) bip_text(b, f); else if (mr == 1) pan_text(b, x); else *put_u(b, (uint32_t)x) = 0;
                knob(v, t, TRK_NAME[t], b, mr == 1 ? x + 50 : mr == 2 ? x / 2 + 50 : x, 0);
            }
        } else if (pg == PG_FX) {                              /* the track's DIST and its sends, each named as its page */
            const gb_track *q = &S.trk[trk]; v->page = UI_FX;
            knob_p(v, 0, "DIST", pc(base[trk][SP_DIST])); knob_p(v, 1, "CHORUS", pc(q->send_cho.tgt));   /* and its sends */
            knob_p(v, 2, "DELAY", pc(q->send_dly.tgt)); knob_p(v, 3, "REVERB", pc(q->send_rev.tgt));
        } else if (pg == PG_DIST || pg == PG_CHO) fx_view(v, pg);
        else if (pg == PG_DLY) {
            v->page = UI_FX;
            int dr = dly_real();
            knob(v, 0, S.dly_pp ? "PING" : "TIME", dr < 0 ? "1/32." : DIV[dr].name, ((dr < 0 ? 0 : dr) + NDIV * S.dly_pp) * 100 / (2 * NDIV - 1), 0);   /* past 1/4.: the same times, PING-PONG */
            knob_p(v, 1, "FDBK", pc(S.dly_fb)); knob_p(v, 2, "TONE", pc7(fxv[0])); knob_p(v, 3, "MIX", pc7(fxv[1]));
        } else if (pg == PG_REV) {                                /* the reverb's SIZE and DAMP */
            knob_p(v, 0, "SIZE", pc(S.rev_fb)); knob_p(v, 1, "DAMP", pc7(fxv[2]));
        } else if (pg == PG_ARP || pg == PG_ARP2) {           /* the arpeggiator */
            v->page = UI_ARP;
            const arp_cfg *c = &arpc[trk]; v->dim = (uint8_t)(c->mode == AM_OFF);
            if (pg == PG_ARP) {
                knob(v, 0, "MODE", ARP_MODE[c->mode], c->mode * 100 / (AM_N - 1), 0);
                knob(v, 1, "RATE", ARP_RATE[c->rate], c->rate * 100 / 6, 0);
                knob_n(v, 2, "OCT", c->oct, (c->oct - 1) * 33); knob_p(v, 3, "GATE", c->gate);
            } else {
                knob_p(v, 0, "SWING", c->swing); knob_p(v, 1, "PROB", c->prob);
                knob_on(v, 2, "HOLD", c->hold); knob(v, 3, "ORDER", c->ord ? "PLAY" : "NOTE", c->ord * 100, 0);
            }
            /* the picture: what it plays of the chord held (C E G when nothing is) */
            static const uint8_t DEMO[3] = { 60, 64, 67 };
            const uint8_t *h = A.trk == trk && A.n ? A.note : DEMO; int hn = A.trk == trk && A.n ? A.n : 3;
            arp_cfg cc = *c; if (cc.mode == AM_OFF) cc.mode = AM_UP;
            uint32_t rr = 12345u; int wk = 0, lo = 127, hi = 0; uint8_t seq16[16];
            for (int i = 0; i < 16; i++) { uint8_t o[4]; int m = arp_pick(&cc, h, hn, (uint32_t)i, &rr, &wk, o); seq16[i] = m ? o[0] : 255; if (m) { if (o[0] < lo) lo = o[0]; if (o[0] > hi) hi = o[0]; } }
            v->arp_n = 16;
            for (int i = 0; i < 16; i++) v->arp_seq[i] = seq16[i] == 255 ? 255 : (uint8_t)(hi > lo ? (seq16[i] - lo) * 100 / (hi - lo) : 50);
        } else if (pg == PG_DSOUND || dk_row(pg) >= 0) {     /* PULSE: a sound's SOUND page, then its SOURCE FILTER HIT AMP MIX (DKP); a knob it has not: -- */
            int n = last_note & 15, j = dk_row(pg); const gb_patch *dp = &S.trk[trk].patch;
            v->cell = v->pad_names[n];
            if (j < 0) {
                knob_note(v, 0, n); knob_i(v, 1, "TUNE", dp->dtune[n], (dp->dtune[n] + 8) * 100 / 15);
                int lo = drum_knob_get(dp, n, GB_DK_LOFI), dl = gb_dlev(dp->ddec[n]);   /* LOFI here, DECAY on AMP with its envelope */
                knob_n(v, 2, "LOFI", lo, lo * 100 / drum_knob_max(dp, n, GB_DK_LOFI));
                *put_s(put_i(b, dl), "dB") = 0; knob(v, 3, "LEVEL", b, (dl - GB_DLEV_MIN) * 100 / (GB_DLEV_MAX - GB_DLEV_MIN), 0);   /* its own */
            } else for (int k = 0; k < 4; k++) {
                int f = DKP[j][k]; const char *nm = drum_knob_name(dp, n, f);
                if (!nm) { knob(v, k, "--", "--", 0, 0); continue; }
                *dk_text(b, dp, n, f) = 0; knob(v, k, nm, b, dk_pct(dp, n, f), 0);
            }
            if (j == 1 || j == 3) dk_shape(v, dp, n, j == 3);   /* FILTER, AMP: the sound's picture */
        } else if (pg == PG_SEL) {                              /* SEL: ROOT SCL QNT CHORD of this track */
            const harm_cfg *h = &harm[trk];
            knob(v, 0, "ROOT", harm_note_name[h->root], h->root * 100 / 11, 0); keys_knobs(v, h);
            sel_pic(v, h);
        } else if (pg >= PG_OMNI && pg <= PG_SPLIT2) {         /* HALO's split keyboards: OMNI its chords, SPLIT its two sides */
            om_view(v, pg);
        } else if (pg >= PG_HARP && pg <= PG_HARP4) {
            harp_view(v, pg);
        } else if (pg >= PG_RIFF && pg <= PG_RIFF4) {
            riff_view(v, pg);
        } else if (pg == PG_SEL2) {                             /* SEL > PITCH: PITCH, STRUM, SMOOTH */
            const harm_cfg *h = &harm[trk]; int st = strum[trk];
            knob_i(v, 0, "PITCH", h->transpose, 50 + h->transpose * 50 / 24);
            /* < 0: from the highest note down; the spread in ms, always the same way */
            if (st) *put_s(put_i(b, st * 120 / 100), "ms") = 0; else put_s(b, "OFF")[0] = 0;
            if (trk == 1 && om[OMV_MODE] == OM_OMNI) knob(v, 1, "STRUM", "--", -1, 0); else knob(v, 1, "STRUM", b, 50 + st / 2, 0);   /* (OMNI's: its own pages) */
            knob_on(v, 2, "SMOOTH", vlead[trk]);
        } else if (pg == PG_TEX1 || pg == PG_TEX2) {          /* TEXTURE: the bed under the mix */
            static const char *const SRC[7] = { "OFF", "VINYL", "TAPE", "RAIN", "WIND", "RADIO", "ROOM" };   /* (then the pool's slots) */
            static const char *const RT[5] = { "1BAR", "2BAR", "4BAR", "8BAR", "16BAR" };
            if (pg == PG_TEX1) {
                int tn = (int8_t)S.tx[2];
                knob(v, 0, "SRC", S.tx[0] < 7 ? SRC[S.tx[0]] : usr_label(S.tx[0] - 7), S.tx[0] * 100 / (6 + SMP_NUSR), 0);
                knob_p(v, 1, "LEVEL", pc7(S.tx[1])); knob_p(v, 3, "MOVE", pc7(S.tx[3]));
                bip_text(b, (float)tn / (tn < 0 ? 64.0f : 63.0f)); knob(v, 2, "TONE", b, 50 + tn * 50 / 64, 0);
            } else {
                knob(v, 0, "RATE", RT[S.tx[4] % 5], S.tx[4] * 25, 0);
                knob(v, 1, "WHEN", S.tx[5] ? "ALWAYS" : "PLAY", S.tx[5] * 100, 0); knob_on(v, 2, "DUCK", S.tx[6]);
            }
            if (!S.tx[0]) knobs_dim(v, pg == PG_TEX1);          /* (no SRC: nothing to hear of them) */
        } else if (pg == PG_MIDI || pg == PG_MIDI2 || pg == PG_SYNC) {   /* MIDI, REMOTE, SYNC */
            if (pg == PG_SYNC) {                               /* SYNC: the clock in, the clock out (the load: LOAD) */
                knob(v, 0, "SYNC", midi_sync_name[MC.sync], MC.sync * 100, 0);
                knob(v, 1, "CLOCK OUT", MC.clk_out ? "USB" : "OFF", MC.clk_out * 100, 0);
            } else if (pg == PG_MIDI) {
                knob(v, 0, "IN", midi_in_name[MC.in], MC.in * 50, 0);
                if (midi_last) { p = put_u(b, midi_last >> 8); *p++ = ':'; *put_u(p, midi_last & 127u) = 0; } else put_s(b, "--")[0] = 0;
                knob(v, 1, "GOT", b, -1, 0);                 /* (the last note or CC in, USB and TRS: its channel, its number) */
                knob(v, 2, "OUT", midi_out_name[MC.out], MC.out * 50, 0);
                *put_s(put_u(b, (uint32_t)m_bend), " ST") = 0; knob(v, 3, "BEND", b, m_bend * 100 / 12, 0);
            } else {
                if (m_fxch) knob_n(v, 0, "FX CH", m_fxch, m_fxch * 100 / 16); else knob(v, 0, "FX CH", "OFF", 0, 0);
                knob(v, 1, "DR MAP", midi_dmap_name[MC.dmap], MC.dmap * 100, 0);
                if (m_rmch) knob_n(v, 2, "REMOTE", m_rmch, m_rmch * 100 / 16); else knob(v, 2, "REMOTE", "OFF", 0, 0);
                *put_u(b, (uint32_t)ml_count()) = 0; knob(v, 3, "LEARN CLEAR", ml_count() ? b : "NONE", -1, 0);
            }
        } else if (pg == PG_REC) {                           /* REC: a track changed while recording; how a take starts */
            knob(v, 0, "TRACK", rec_keep ? "KEEP" : "STOP", rec_keep * 100, 0);   /* (a track changed while recording: REC STOP or KEEP) */
            knob(v, 1, "WRITE", RW_NAME[rec_wr], rec_wr * 100 / (RW_N - 1), 0); knob(v, 2, "PASS", RP_NAME[Q.rec_pass], Q.rec_pass * 50, 0);   /* (what a take writes; over what was there) */
            knob_on(v, 3, "DRUM PREVIEW", hs[HS_DPREV]);
        } else if (pg == PG_MASTER) {                            /* GLO > MASTER: VINYL DUCK FILTER */
            knob_p(v, 0, "VINYL", pc(S.dust)); knob_p(v, 1, "DUCK", pc(S.duck)); knob_dj(v, 2, S.mfilt.tgt);
        } else if (pg == PG_GLUE) {                              /* GLO > GLUE: AMOUNT, a track IN or OUT, what it takes off */
            int in = !((S.glue_excl >> glue_sel) & 1u);
            knob_p(v, 0, "GLUE", pc(S.glue)); knob(v, 1, "TRACK", TRK_NAME[glue_sel], glue_sel * 100 / (NTRK - 1), 0);
            knob(v, 2, "GLUED", in ? "IN" : "OUT", in * 100, 0); knob_reduce(v, 3);
        } else if (pg == PG_COLOR) {                             /* GLO > COLOUR: the master's TILT, LOW, DRIVE; what DRIVE pushes the limiter to */
            int t = (int)(S.tilt * 100.0f + (S.tilt >= 0.0f ? 0.5f : -0.5f)), l = (int)(S.lowsh * 100.0f + (S.lowsh >= 0.0f ? 0.5f : -0.5f));
            knob_i(v, 0, "TILT", t, (t + 100) / 2); knob_i(v, 1, "LOW", l, (l + 100) / 2); knob_p(v, 2, "DRIVE", pc(S.odrive)); knob_reduce(v, 3);
        } else if (pg == PG_DUCK) {                              /* GLO > DUCK: each track's depth, LEN */
            static const char *const DK_LEN[3] = { "1/16", "1/8", "1/4" };
            for (int i = 0; i < 3; i++) knob_p(v, i, TRK_NAME[i], S.duck_trk[i]);
            knob(v, 3, "LEN", DK_LEN[S.duck_len < 3 ? S.duck_len : 1], S.duck_len * 50, 0);
        } else if (pg == PG_PAT) {                               /* SEQ > PATTERN: LEN DIV SWG GATE */
            knob_n(v, 0, "LEN", k->pat[k->cur].steps, k->pat[k->cur].steps * 100 / SEQ_MAXSTEPS);
            knob(v, 1, "DIV", seq_div_name[k->div], k->div * 100 / (SEQ_NDIV - 1), 0);
            knob_p(v, 2, "SWING", k->swing); knob_n(v, 3, "GATE", k->gate, k->gate / 2);
        } else if (pg == PG_GROOVE) {                           /* PULSE SEQ > SWING: a sound's own (AUTO: the pattern's) */
            int n = last_note & 15, w = Q.nsw[n];
            v->cell = v->pad_names[n]; knob_note(v, 0, n);
            if (w) knob_p(v, 1, "SWING", w - 1); else knob(v, 1, "SWING", "AUTO", 0, 0);
        } else if (pg == PG_VOICE2 && q->engine != ENG_ACID) {   /* EDIT > TRIM: TRIM DTUNE, SLICE's first slice; PAN, MUTE are HOME's */
            for (int i = 0; i < (q->engine == ENG_SLICE ? 3 : 2); i++) {
                int pi = i < 2 ? P_VO2[i] : SP_E2; const char *nm = i < 2 ? pdesc_of(q->engine, pi)->name : "START";
                param_text(b, q->engine, pi, base[trk][pi]); knob(v, i, nm[0] ? nm : i ? "DETUNE" : "TRIM", b, param_bar(q->engine, pi, base[trk][pi]), 0);
            }
        } else if (pg == PG_KIT && is_drum(trk)) {               /* PULSE's KIT: KIT LEVEL REVERB PAN */
            knob(v, 0, "KIT", trk_snd(trk), kit_pos(kit_now()) * 100 / (NKIT - 1), 0);
            knob_p(v, 1, "LEVEL", level_of(trk)); knob_p(v, 2, "REVERB", pc(S.trk[trk].send_rev.tgt)); knob_pan(v, 3);
        } else if (pg == PG_SCENES) {                           /* SAVE > SCENES: SCENE LOAD ERASE SAVE, in USER's order (pat_page_knob) */
            int used = scn_used(sp_sel);
            *put_s(put_u(b, (uint32_t)sp_sel + 1u), used ? "" : " EMPTY") = 0;
            knob(v, 0, "SCENE", b, sp_sel * 100 / (SEQ_NPAT - 1), 0);
            knob(v, 1, "LOAD", "GO", -1, 0); knob(v, 2, "ERASE", used ? "GO" : "--", -1, 0); knob(v, 3, "SAVE", "GO", -1, 0);
        } else if (pg == PG_PROJ) {                              /* SAVE > PROJECT: SAVE NEW LOAD (GO) */
            knob(v, 0, "SAVE", "GO", -1, 0); knob(v, 1, "NEW", "GO", -1, 0); knob(v, 2, "LOAD", proj_used ? "GO" : "--", -1, 0);
        } else if (pg == PG_TOOLS) {                             /* SAVE > TOOLS (NEW: PROJECT's) */
            knob(v, 0, "CLEAR", "GO", -1, 0); knob(v, 1, "INIT", "GO", -1, 0);
        } else if (pg == PG_TEMPO) {
            p = put_s(b, ext_on(now) ? "EXT " : ""); *put_u(p, v->bpm) = 0; knob(v, 0, "BPM", b, (v->bpm - 30) * 100 / 270, 0);
            knob_p(v, 1, "SWING", Q.swing); knob(v, 2, "CLICK", CLICK_NAME[click_mode], click_mode * 50, 0);
        } else if (pg == PG_USER) {                             /* USER SOUNDS: a place, load, erase, save */
            int used = us_used(us_place);
            *put_s(put_u(b, (uint32_t)us_place + 1u), used ? "" : " EMPTY") = 0;
            knob(v, 0, "SLOT", b, us_place * 100 / (US_N - 1), 0);
            knob(v, 1, "LOAD", used ? us_name(us_place) : "--", -1, 0); knob(v, 2, "ERASE", used ? "GO" : "--", -1, 0); knob(v, 3, "SAVE", "GO", -1, 0);
        } else {                                                 /* the sound's pages: its engine's values, their names (engdesc.c) */
            const int8_t *P = params_of(pg, trk);
            if (pg == PG_LFO || pg == PG_LFODEST || pg == PG_LFO2) v->page = UI_LFO;
            else if (pg == PG_ENV && q->engine != ENG_FM6 && q->engine != ENG_ACID && !is_drum(trk)) v->page = UI_ENV;
            else if (q->engine == ENG_ACID && (pg == PG_OSC || pg == PG_AFLT || pg == PG_ENV)) pic_of(v, trk, pg == PG_ENV ? SP_A_SOFT : SP_E0);   /* the 303 drawn */
            if (pg == PG_HADSR) pic_of(v, trk, SP_X0);
            if (pg == PG_FILTER && q->engine == ENG_SAMPLE) pic_of(v, trk, SP_E4);   /* DUST's TONE */
            if (pg == PG_OSC && q->engine == ENG_SAMPLE) {   /* SAMPLE: its sound drawn, its loop lit */
                int zi = smp_find(gb_ev(q, 0), 60);
                if (zi >= 0 && wave_of((uint32_t)zi, 0)) {
                    const smp_zone *z = smp_zone_of((uint32_t)zi); v->wave = wv;
                    if (z->looped && gb_ev(q, 3) && z->n) { v->wv_ls = (uint8_t)((uint64_t)z->ls * 111u / z->n); v->wv_le = (uint8_t)((uint64_t)z->le * 111u / z->n); }
                }
            }
            if ((pg == PG_OSC || pg == PG_FILTER) && q->engine == ENG_SLICE) {   /* KIT: its cells, a sound a white key, the one last played lit */
                int src = gb_ev(q, 0), div = gb_ev(q, 1);
                if (slice_zone(src) < 0 || !slc_tabs[src].len) src = 0;
                const slc_tab *t = &slc_tabs[src];
                int n = t->brk ? t->brk : div < 4 ? 4 << div : t->non ? t->non : 1;
                v->chop_n = (uint8_t)(t->len ? n : 0); v->chop_s = (uint8_t)(gb_ev(q, 2) % n);
                int hit = last_notes[trk] >= 60 ? (last_notes[trk] - 60) % n : -1;   /* (key k: cell k) */
                v->chop_lit = (uint16_t)(hit >= 0 && hit < 16 ? 1u << hit : 0u);
                v->kit_sheet = kit_sheet(src); v->kit_vol = dust_kit(q) ? kvol : 0;
                if (dust_slice(q) && wave_of((uint32_t)slice_zone(src), t->len)) {   /* a break of yours: drawn, its cuts, the slice played */
                    int m = n < 16 ? n : 16; uint32_t sum = 0; v->wave = wv; v->wcut_n = (uint8_t)m;
                    for (int j = 0; j <= m; j++) { uint32_t at = j == n ? t->len : t->brk ? sum : div < 4 ? (uint32_t)((uint64_t)t->len * (uint32_t)j / (uint32_t)n) : j < t->non ? (uint32_t)t->on[j] * 4u : t->len;
                        v->wcut[j] = (uint8_t)((uint64_t)at * 112u / t->len); if (t->brk) sum += smp_zone_of((uint32_t)(slice_zone(src) + j))->n; }
                    if (hit >= 0) v->wv_hit = (uint8_t)((hit + v->chop_s) % n);
                }
            }
            if (pg == PG_SLC) {                              /* the SLICER's pattern drawn */
                uint32_t sv = tfx_slicer_view(trk, gb_pv(q->p, SP_SLPAT)); v->page = UI_SLICER;
                v->slc_pat = (uint16_t)sv; v->slc_at = (uint8_t)(sv >> 16); v->slc_mode = (uint8_t)gb_pv(q->p, SP_SLCR); v->slc_depth = (uint8_t)(gb_pv(q->p, SP_SLDEPTH) * 100 / 127);
            }
            int kc = kit_cell(trk, last_notes[trk] >= 60 ? last_notes[trk] : 60); if (kc < 0) kc = 0;   /* KIT: the cell last played, its own */
            for (int i = 0; i < 4; i++) {
                static const char *const PLY[4] = { "ONE", "GATE", "LOOP", "TOGGLE" };
                int pi = P[i]; const pdesc *d = pi < 0 ? 0 : pdesc_of(q->engine, pi);
                if (pi == -3) knob(v, i, "MODE", dust_kit(q) ? "KIT" : q->engine == ENG_SLICE ? "SLICE" : "SAMPLE", dust_kit(q) ? 100 : q->engine == ENG_SLICE ? 50 : 0, 0);   /* DUST's MODE */
                if (pi == -4) knob_p(v, i, "VOLUME", kvol[kc]);
                if (pi == -5) knob_i(v, i, "PITCH", kpit[kc], (kpit[kc] + 24) * 100 / 48);
                if (pi == -6) knob(v, i, "PLAY", PLY[(kply[kc] - 1) & 3], (kply[kc] - 1) * 33, 0);
                if (pi == -7) { if (kdec[kc] < 127) knob_n(v, i, "DECAY", kdec[kc], kdec[kc] * 100 / 127); else knob(v, i, "DECAY", "OFF", 100, 0); }
                if (!d || !d->name[0]) continue;
                param_text(b, q->engine, pi, base[trk][pi]); knob(v, i, d->name, b, param_bar(q->engine, pi, base[trk][pi]), 0);
                v->knob[i].own = param_own(q->engine, pi);
            }
            if (pg == PG_HADSR && gb_pv(base[trk], SP_H_OFF)) knobs_dim(v, 0);   /* (switched off: its values kept) */
            if ((pg == PG_INS && !gb_pv(base[trk], SP_ITYPE)) || (pg == PG_SLC && !v->slc_mode)) knobs_dim(v, 1);   /* (INSERT, TRANCE GATE off: the same) */
            if (pg == PG_INSMIX && !gb_pv(base[trk], SP_ITYPE)) knobs_dim(v, 0);
        }
    }
    if (tabs_ok && !rec_screen) pg_tabs(v, pg);
    if (layer < 0 && !mpx && sv_live(now)) surf_view(v, now);
    if (mpx) v->page = UI_MENU;
    if (v->page == UI_MENU) {                                            /* its families, as a page's */
        int m = -1;
        for (int i = 1; i < HOME_NSEC; i++) {
            if (HOME_FAM(i)) { v->tab[++m] = HOME_SEC[i]; v->tab_n[m] = 0; }
            if (i == home_sec) { v->tab_at = (uint8_t)m; v->tab_in = v->tab_n[m]; v->tab[m] = HOME_SEC[i]; }
            v->tab_n[m]++;
        }
        v->ntab = (uint8_t)(m + 1);
    }
    v->toast = msg[0] && msg_live ? msg : 0; v->toast_kind = (uint8_t)msg_bad;
    if (saved_kind && (uint32_t)(now - t_saved) > 2000000u * lsb) { saved_kind = 0; save_key = -1; }
    v->saved = (uint8_t)(saving ? 0 : saved_kind);                  /* the big SAVED */
    v->info = info[0] && info_live && !v->toast ? info : 0;
    v->saving = (uint8_t)(saving && saving_shown);
}

/* the screen drawn only where it changes: a view that changed is gone through once,
 * signed (gfx_sign), then only the cells signed otherwise than what the panel shows are drawn and sent, those side by side together.
 * (Before: the whole page drawn 30 times, a tile each, for a knob a step further) */
#define UI_PASS_US 20000u                                /* 50 passes a second at most */
#define TILE_W 120                                       /* the most drawn at once: 120 x GFX_TH */
static union { uint16_t px[TILE_W * GFX_TH]; uint32_t sig[GFX_NC]; } tb __attribute__((aligned(4), section(".bootbss")));
static uint32_t sig_lcd[GFX_NC] GB_LOWRAM, view_was, gen_was;   /* the panel's cells as they were signed; the view's mark, its texts' (msg_gen) */
static uint16_t cells[GFX_H / GFX_CH];                   /* those to draw: a bit each, a row a word */
static int row_i = -1; static uint8_t pass_n;            /* the row being drawn, -1: no pass under way; the passes, 1..16 round (0: none yet, the first draws all) */
static uint32_t t_pass;
/* one step of drawing: the view filled and signed, then the first cells that changed drawn and sent (the DMA runs on alone).
 * 1 while a pass is under way */
COLD static int ui_step(void)
{
    enum { NR = GFX_H / GFX_CH, WMAX = TILE_W / GFX_CW, HMAX = GFX_TH / GFX_CH };
    if (lcd_tile_busy()) return 1;
    uint32_t now = time_ticks();
    if (row_i < 0) {
        if ((uint32_t)(now - t_pass) < UI_PASS_US * lsb) return 0;
        t_pass = now;
        memset(&V, 0, sizeof V);
        TWP("fill_view", fill_view(&V)); audio_yield();
        if (V.page == UI_SPLASH) vis_splash((now - splash_t0) / lsb / 1000u, VERSION " · BUILD " BUILD);
        uint32_t m = gfx_mark(msg_gen, &V, sizeof V / 4); int all = !pass_n;
        pass_n = (uint8_t)(pass_n % 16u + 1u);
        if (m == view_was && pass_n > 1 && V.page != UI_SPLASH) return 0;   /* (nothing new; one pass in 16 looks anyway: a name changed where it is kept) */
        view_was = m; gen_was = msg_gen;
        gfx_sign(tb.sig); TWP("ui_draw(signed)", ui_draw(&V));
        for (int i = 0; i < GFX_NC; i++) if (all || tb.sig[i] != sig_lcd[i]) { sig_lcd[i] = tb.sig[i]; cells[i / GFX_NX] |= (uint16_t)(1u << i % GFX_NX); }
        audio_yield(); row_i = 0;
    }
    while (row_i < NR && !cells[row_i]) row_i++;
    if (row_i >= NR) {
#ifdef HOST
        tw_screen();
#endif
        row_i = -1; return 0;
    }
    int x = __builtin_ctz(cells[row_i]), w = 1, h = 0; uint32_t m = 1u << x;
    while (w < WMAX && cells[row_i] >> (x + w) & 1u) m |= 1u << (x + w++);
    while (h < HMAX && row_i + h < NR && (cells[row_i + h] & m) == m) cells[row_i + h++] &= (uint16_t)~m;
    gfx_target(tb.px, x * GFX_CW, row_i * GFX_CH, w * GFX_CW, h * GFX_CH);
    TWP("ui_draw(tile)", ui_draw(&V)); audio_yield();
    if (msg_gen != gen_was) for (int i = 0; i < w * h; i++) sig_lcd[(row_i + i / w) * GFX_NX + x + i % w] ^= 1u;   /* (a text changed since they were signed: again at the next pass) */
    gfx_finish(tb.px, w * GFX_CW * h * GFX_CH);
    lcd_tile_start(x * GFX_CW, row_i * GFX_CH, w * GFX_CW, h * GFX_CH, tb.px);
    return 1;
}
/* the screen drawn now, one whole pass (one, not "until nothing is new": the start's logo is new each pass,
 * and a pass sends 77 ms of tiles at 12 MHz, more than the 40 ms between passes: the start never went on) */
COLD static void ui_flush(void)
{
    while (row_i >= 0 && ui_step()) usb_midi_poll();      /* (a pass under way: to its end) */
    t_pass = time_ticks() - UI_PASS_US * lsb;
    while (ui_step()) usb_midi_poll();
    while (lcd_tile_busy()) usb_midi_poll();
}

/* ---------------------------------------------------------------- projects */
/* one project, up to 52 KB, more than any buffer: its bytes are made a part at a time (app/project.c
 * project_part), each time from the project as it is; a save checks that what it wrote is what it began with */
static uint8_t om_own[OMNI_BYTES] __attribute__((section(".lowbss")));
COLD static uint8_t *om_yours(void) { memcpy(om_own, om, sizeof om); if (gl_in) memcpy(om_own + OMV_GLISS, gl_own, sizeof gl_own); return om_own; }   /* (the clip's GLISS left out) */
COLD static void proj_rest(project_extra *x)              /* what a project keeps beside the sounds and the sequencer */
{
    memset(x, 0, sizeof *x);
    x->ps = &PS; x->keep = keep; x->ukit = ukit; x->pkit = (uint8_t)kit_now(); memcpy(x->kvol, kvol, sizeof kvol); x->kpit = kpit; x->kdec = kdec; x->kply = kply; x->scn = scn; x->omni = om_yours(); x->cln = &cln[0][0][0];   /* (PS's current ones and keep: as last saved; the live sound: the header) */
    x->dly_div = (uint8_t)dly_div; x->fade = S.pk_fade;
    for (int t = 0; t < NTRK; t++) {
        const arp_cfg *c = &arpc[t]; const harm_cfg *h = &harm[t]; int po = preset_origin(preset_of[t]), ed = preset_of[t] < -1;
        const uint8_t a[8] = { c->mode, c->rate, c->oct, c->gate, c->swing, c->prob, c->hold, c->ord }, m[5] = { h->root, h->scale, h->keys, h->chord, (uint8_t)(64 + h->transpose) };
        if (t == 2) memcpy(x->riff, rf, sizeof rf);
        memcpy(x->arp[t], a, sizeof a); memcpy(x->harm[t], m, sizeof m); x->strum[t] = strum[t]; x->vlead[t] = vlead[t];
        x->preset16[t] = (uint16_t)(po < 0 ? 0xFFFF : po | ed << 15);
    }
    x->midi[0] = MC.in; x->midi[1] = MC.sync; x->midi[2] = MC.out; x->midi[3] = MC.clk_out; x->midi[4] = MC.dmap;
    x->midi[5] = (uint8_t)(rec_mode | rec_keep << 1 | rec_wr << 2 | Q.rec_pass << 4); x->midi[7] = rec_count;   /* (the REC screen's, kept with them; bit 1 REC KEEP, 2-3 WRITE, 4-5 PASS) */
    memset(x->home, 0xFF, sizeof x->home);
    for (int i = 0; i < HS_N; i++) x->home[i] = hs[i];
    for (int i = 0; i < 7; i++) x->tex[i] = S.tx[i];
    for (int i = 0; i < PRJ_FXV; i++) x->fxv[i] = fxv[i];
    x->tex[7] = 0;
    x->home[40] = m_rmch; x->home[41] = m_fxch; x->home[42] = m_bend;
    for (int i = 0; i < ML_N; i++) { x->home[43 + 2 * i] = (uint8_t)(ml_tab[i] & 0xFF); x->home[44 + 2 * i] = (uint8_t)(ml_tab[i] >> 8); }
    if (cal_ok) { x->home[10] = 1; for (int i = 0; i < 14; i++) x->home[11 + i] = cal_btn[i]; for (int i = 0; i < 7; i++) { x->home[25 + i] = cal_enc[i]; x->home[32 + i] = (uint8_t)(cal_dir[i] > 0); } }
}
COLD static void proj_extra(project_extra *x) { sound_from_base(); proj_rest(x); }
COLD static uint32_t proj_measure(uint32_t *crc)          /* the project's length and CRC, nothing kept */
{
    project_extra x; proj_extra(&x);
    return (uint32_t)project_part(&Q, &S, &x, sbuf, 0, 0, crc);
}
COLD static uint32_t proj_part(uint32_t lo, uint32_t n)   /* its bytes [lo, lo + n) into sbuf (the caller says sbuf_used) */
{
    project_extra x; proj_extra(&x);
    return (uint32_t)project_part(&Q, &S, &x, sbuf, lo, n, 0);
}
static int midi_kept;                                /* (the MIDI settings set: a project loaded later keeps them) */
/* bank b's image at `at` (sbuf free): if whole, it plays from there, with its name */
COLD static void fb_read(int b, uint32_t at)
{
    uint32_t u; int e = 0;
    memset(fb_nc, 0, sizeof fb_nc);                      /* (the names read again: the bank may have moved) */
    if (flash_read(at, sbuf, XB_LEN) || xb_check(sbuf, &u)) return;
    fb_at[b] = at + 16u; fb_used[b] = u;
    for (int i = 0; i < 10; i++) { int c = sbuf[XB_NAME + i] & 127; if (c >= 'a' && c <= 'z') c -= 32; if (c < 32 || c > 95) c = ' '; fb_bn[b][i] = (char)c; if (c != ' ') e = i + 1; }
    fb_bn[b][e] = 0;
}
static int16_t fm6_tried[NTRK];
static int8_t fm6_bk[NTRK]; static uint8_t fm6_sl[NTRK];   /* the bank the track's voice was read from (-1: the firmware's 128), its slot there */
/* where track t's PTCH, on B1..B27 (*s), finds its voice: the bank its sound comes from, bank 1 if none (FB_NBK: HALO's factory one); B27 for
 * a sound from the slots 28..32 is that slot (PTCH has 27 places) */
COLD static int trk_bank(int t, int *s)
{
    int k, m = snd_fam(snd_cur(t), &k), own = m == SF_DX7 && k >= LOVE_HALO;
    if ((m == SF_BANK || own) && *s == FM6_NBANK - 1 && k % 32 > *s) *s = k % 32;
    return m == SF_BANK ? k / FB_NV : own ? FB_NBK : 0;
}
COLD static void fm6_bank_poll(void)                 /* the voices PTCH asks for, read from the flash (the main loop, no save under way) */
{
    if (saving) return;
    for (int t = 0; t < NTRK; t++) {
        if (S.trk[t].patch.engine != ENG_FM6) continue;
        int p = fm6_ptch(t), s = p - FM6_NFACTORY, b = -1;
        if (s < 0) continue;
        if (s < FM6_NBANK) b = trk_bank(t, &s); else s -= FM6_NBANK;
        if ((fm6_user_id[t] == p || fm6_tried[t] == p) && fm6_bk[t] == b && fm6_sl[t] == s) continue;
        fm6_tried[t] = (int16_t)p; fm6_bk[t] = (int8_t)b; fm6_sl[t] = (uint8_t)s;
        if (fm6_user_id[t] == p) fm6_user_id[t] = -1;     /* (another voice behind the same PTCH: not the old one meanwhile) */
        if (b < 0 || b == FB_NBK) {                      /* the firmware's: in the flash window (never during a save) */
            if (gb_flash_ok) fm6_user_set(t, p, love_pads[b < 0 ? s : LOVE_HALO + s]); else fm6_tried[t] = -1;
            continue;
        }
        uint8_t m[128];
        if (fbb_ok(b * FB_NV + s) && !flash_read(fb_at[b] + (uint32_t)s * 128u, m, 128)) fm6_user_set(t, p, m);
        else fm6_user_id[t] = -1;                        /* (a slot the bank has not: the init voice, not another bank's) */
    }
}
/* the settings in effect: the low cut, the filters' resonance, the second core */
COLD static void home_apply(void)
{
    S.lowcut = (uint8_t)(hs[HS_LOWCUT] ? 2 : 0); S.flt_q = 0.75f + 0.45f * (float)hs[HS_RESO];
    S.usb_full = hs[HS_USB]; usb_audio_rate(hs[HS_RATE]);
}
COLD static void home_from(const uint8_t *h)
{
    for (int i = 0; i < HS_N; i++) hs[i] = h[i] <= HS_MAX[i] ? h[i] : hs[i];
    m_rmch = (uint8_t)own_ch(h[40]);
    m_fxch = (uint8_t)own_ch(h[41]);
    if (h[42] >= 1 && h[42] <= 12) m_bend = h[42];
    for (int i = 0; i < ML_N; i++) { uint16_t e = (uint16_t)(h[43 + 2 * i] | h[44 + 2 * i] << 8); ml_tab[i] = e == 0xFFFF || (e >> 10) > ML_CHO || ((e >> 7) & 7) >= NTRK ? 0 : e; }
    if (h[10] == 1) {
        uint8_t b[14], e[7]; int8_t d[7];
        for (int i = 0; i < 14; i++) b[i] = h[11 + i];
        for (int i = 0; i < 7; i++) { e[i] = h[25 + i]; d[i] = h[32 + i] ? 1 : -1; }
        if (!panel_map(b, e, d)) { cal_ok = 1; memcpy(cal_btn, b, 14); memcpy(cal_enc, e, 7); memcpy(cal_dir, d, 7); }
    }
    home_apply();
}
COLD static int us_bank(void);
/* what DUST's MODE to (0 SAMPLE 1 SLICE 2 KIT) starts from, on a slot of yours or on none: a factory sound, among the first of its engine */
COLD static int dust_tpl(int to, int yours)
{
    int i = 0; while (gb_presets[i].engine != (to ? ENG_SLICE : ENG_SAMPLE)) i++;
    return to == 2 ? i : yours && to ? i + 3 : i + 1;      /* (KIT 16; USR SLICE, LOOP 16; SOFT KEYS) */
}
/* the level a sound is played at, by its number, as when it is chosen (to: DUST's MODE): not one for all, or a project opened
 * plays its DX7 pads 2.5 dB down, DUST's kits 3.5 */
COLD static float snd_gain(int f, int to)
{
    us_sound u; int k;
    switch (snd_fam(f, &k)) {
    case SF_FACT: return preset_gain(k);
    case SF_SLOT: return preset_gain(dust_tpl(to, 1));
    case SF_BANK: return FB_GAIN;
    case SF_YOURS: if (us_bank() && us_get(sbuf, k, &u) && u.gain) return (float)u.gain * 0.001f; break;
    default: break;
    }
    return 1.0f;
}
COLD static int proj_fetch(uint32_t off, void *dst, uint32_t n) { return flash_read(proj_at + off, dst, n); }
COLD static void load_after(const project_extra *x);
/* the saved project opened, read from the flash a part at a time; none: a new project */
COLD static void load_project(void)
{
    dm_live = 0;
    if (sbuf_held()) { say_bad("EDITOR BUSY"); return; }
    quiet_begin();
    uint32_t n = 0, crc = 0;
    int have = flash_ok && store_proj_find(&proj_at, &n, &crc) == 0, held = safe_hold;
    safe_hold = 0; proj_used = have ? 1u : 0u; om_stop();
    project_extra x; memset(&x, 0, sizeof x); x.ps = &PS; x.keep = keep; x.ukit = ukit; x.kpit = kpit; x.kdec = kdec; x.kply = kply; x.scn = scn; x.omni = om; x.cln = &cln[0][0][0];
    if (have && project_load_from(&Q, &S, &x, proj_fetch, n, 0) == 0) {
        load_after(&x);
        say("PROJECT OPENED");
    } else {                                                 /* none yet: a new project */
        if (!have || !held) { new_project(0); recording_armed = 0; saved_crc = 0; saved_len = 0; }
        /* one is there but not for this firmware (a newer one wrote it): it stays in the flash until asked twice (safe_hold) */
        if (have) { safe_hold = 1; say_bad(boot_msg = "PROJECT NOT READ: KEPT"); }
        else say("NEW PROJECT");
    }
    midi_kept = 1;
    quiet_end();
}
/* what a project file loaded brings beside the sequencer and the sound */
COLD static void load_after(const project_extra *x)
{
    gl_in = 0; om_fresh(); ukit_ok = 1; memcpy(kvol, x->kvol, sizeof kvol); ktog = 0;
    {
        base_from_sound(); recording_armed = 0;
        for (int t = 0; t < NTRK; t++) solo[t] = 0;
        if (x->dly_div < NDIV) dly_div = x->dly_div;
        S.pk_fade = x->fade;
        if (x->tex[0] != 0xFF) for (int i = 0; i < 7; i++) S.tx[i] = x->tex[i];   /* (TEXTURE: the project's) */
        for (int i = 0; i < PRJ_FXV; i++) fxv[i] = x->fxv[i] <= (i == 4 ? GB_CHO_N - 1 : 127) ? x->fxv[i] : FXV0[i];
        fxv_apply();
        if (!midi_kept && x->midi[0] != 0xFF) {             /* the MIDI settings: the device's, taken at power-on only */
            MC.in = x->midi[0]; MC.sync = x->midi[1]; MC.out = x->midi[2]; MC.clk_out = x->midi[3]; MC.dmap = x->midi[4];
            rec_mode = (uint8_t)(x->midi[5] & 1u); rec_keep = (uint8_t)((x->midi[5] >> 1) & 1u); rec_wr = (uint8_t)((x->midi[5] >> 2) & 3u); Q.rec_pass = (uint8_t)(((x->midi[5] >> 4) & 3u) % SEQ_NPASS); rec_count = x->midi[7] == 1;
            midi_cfg_check(&MC);
        }
        if (!midi_kept && x->home[0] != 0xFF) home_from(x->home);   /* the device's settings, as the MIDI's */
        for (int t = 0; t < NTRK; t++) { strum[t] = x->strum[t]; vlead[t] = x->vlead[t]; }
        for (int t = 0; t < NTRK; t++) {
            const uint8_t *a = x->arp[t]; arp_cfg *c = &arpc[t];
            c->mode = a[0] < AM_N ? a[0] : 0; c->rate = a[1] < 7 ? a[1] : 3; c->oct = a[2] >= 1 && a[2] <= 4 ? a[2] : 1;
            c->gate = a[3] >= 5 && a[3] <= 100 ? a[3] : 50; c->swing = a[4] <= 100 ? a[4] : 0; c->prob = a[5] <= 100 ? a[5] : 100;
            c->hold = a[6] ? 1 : 0; c->ord = a[7] ? 1 : 0;
            if (t == 2) {                                   /* (RIFF: HARP's modes and rates, SIZE) */
                c->mode = a[0] < HM_N && a[0] != AM_CHORD ? a[0] : 0; c->rate = a[1] < HR_N ? a[1] : 5; c->oct = a[2] >= 1 && a[2] <= HARP_KEYS ? a[2] : 5;
                memcpy(rf, x->riff, sizeof rf); F.ready = 0;
            }
        }
        for (int t = 0; t < NTRK; t++) {
            harm[t].root = x->harm[t][0]; harm[t].scale = x->harm[t][1]; harm[t].keys = x->harm[t][2];
            harm[t].chord = x->harm[t][3]; harm[t].transpose = (int8_t)(x->harm[t][4] - 64);
        }
        for (int t = 0; t < NTRK; t++) {                     /* (bit 7: edited since) */
            int k = x->preset16[t] & 0x7FFF, there = x->preset16[t] != 0xFFFF && trk_takes(t, snd_eng(k)); gb_patch *p = &S.trk[t].patch;
            preset_of[t] = !there ? -1 : x->preset16[t] & 0x8000 ? -k - 2 : k;
            p->gain = there ? snd_gain(k, dust_kit(p) ? 2 : p->engine == ENG_SLICE) : x->pscur_got[t] ? (float)PS.s[t][Q.t[t].cur].gain * 0.001f : 1.0f;
            for (int i = 0; i < SEQ_NPAT; i++) { psound *c = &PS.s[t][i]; int f = preset_origin(c->preset); if (f >= FB_BASE) c->gain = (uint16_t)(snd_gain(f, c->engine == ENG_SLICE ? 1 + (c->p[SP_X0] > 127) : 0) * 1000.0f + 0.5f); }   /* (the clips' too) */
        }
        for (int i = -1, k; i < SEQ_NPAT; i++) {             /* (a project of 6.0: one kit for all of PULSE's clips) */
            int f = i < 0 ? preset_of[MIDI_DRUM_TRACK] : PS.s[MIDI_DRUM_TRACK][i].preset;
            if (snd_fam(preset_origin(f), &k) == SF_KIT) continue;
            if (i < 0) preset_of[MIDI_DRUM_TRACK] = KT_BASE + x->pkit; else PS.s[MIDI_DRUM_TRACK][i].preset = (int16_t)(KT_BASE + x->pkit);
        }
        for (int t = 0; t < NTRK; t++) {                     /* each pattern's sound: its own, else the current one's as saved, else the track's */
            int cur = Q.t[t].cur;
            if (!x->pscur_got[t]) ps_take(&PS, t, cur, &S.trk[t].patch, base[t], preset_of[t]);
            for (int i = 0; i < SEQ_NPAT; i++) if (i != cur && !((x->ps_mask[t] >> i) & 1u)) ps_copy(&PS, t, cur, i);
            PS.cur[t] = (uint8_t)cur;
            if (!x->keep_got[t]) keep_of(t);   /* (not changed since its save: as it is) */
        }
        saved_len = proj_measure(&saved_crc); sig_saved = state_sig();   /* what it is now, to know when it changes */
    }
}
/* changes not yet in the flash (switched off now: lost): SAVE flashes, once a second, while the mark of all a project keeps is not
 * the last save's. The values themselves: a change taken back is no change */
COLD static uint32_t sig8(uint32_t h, const void *p, int n) { for (const uint8_t *b = p; n--; ) h = (h ^ *b++) * 16777619u; return h; }
COLD __attribute__((noinline)) static uint32_t state_sig(void)
{
    project_extra x; proj_rest(&x);
    const float f[] = { MC.sync == MIDI_SYNC_EXT ? 0.0f : Q.bpm, S.glue, S.tilt, S.lowsh, S.odrive, S.dust, S.duck, S.mfilt.tgt, S.dly_fb, S.rev_fb, S.cho_depth };   /* (a clock followed moves the tempo by itself) */
    const uint8_t b[] = { (uint8_t)S.glue_excl, S.duck_trk[0], S.duck_trk[1], S.duck_trk[2], S.duck_len, (uint8_t)S.dly_pp, Q.swing };
    uint32_t h = gfx_mark(2166136261u, &x, sizeof x / 4);
    h = sig8(h, f, sizeof f); h = sig8(h, b, sizeof b); h = sig8(h, Q.nsw, sizeof Q.nsw); h = sig8(h, Q.song, Q.song_n * (int)sizeof Q.song[0]);
    h = sig8(h, ukit, sizeof ukit); h = sig8(h, kpit, 16); h = sig8(h, kdec, 16); h = sig8(h, kply, 16); h = sig8(h, scn, sizeof scn); h = sig8(h, cln, sizeof cln); h = sig8(h, om_yours(), sizeof om);
    for (int t = 0; t < NTRK; t++) {
        const gb_track *g = &S.trk[t]; const gb_patch *q = &g->patch; const seq_track *k = &Q.t[t];
        const uint8_t c[] = { k->cur, k->mute, k->quant, k->qgrid, k->swing, k->div, k->gate, g->dst_type, g->dst_tone, g->dst_mix };
        float mx[7]; for (int i = 0; i < 7; i++) mx[i] = (mix_held[t] >> i) & 1u ? mix_own[t][i] : mix_of(t, i)->tgt;   /* (its own, not a lock's: the sound's are base[]) */
        h = sig8(h, q, __builtin_offsetof(gb_patch, p)); h = sig8(h, q->dy, sizeof q->dy); h = sig8(h, q->dv, sizeof q->dv); h = sig8(h, base[t], sizeof base[t]);
        h = sig8(h, mx, sizeof mx); h = sig8(h, c, sizeof c);
        for (int i = 0; i < SEQ_NPAT; i++) {              /* (a clip's values, not where they are: the pool moves them) */
            const seq_pat *pp = &k->pat[i]; const uint32_t n[2] = { pp->n | (uint32_t)pp->steps << 16, pp->nlock | (uint32_t)pp->made << 8 };
            h = gfx_mark(h, n, 2); h = gfx_mark(h, pp->ev, pp->n * (int)sizeof(seq_ev) / 4); h = sig8(h, pp->lk, pp->nlock * (int)sizeof(seq_lock));
        }
    }
    return h;
}
/* the project kept: shown = the player asked for it (the bar on the screen); else the autosave, silent */
COLD static void save_project(int shown)
{
    if (!flash_ok) { if (shown) say_bad("NO FLASH"); return; }
    if (saving) {                                         /* asked for while something else is being written (your
                                                             favourites, a sound, the autosave): done as soon as that ends */
        if (shown) { save_soon = 1; t_save_soon = time_ticks() - 1600001u * lsb; }
        return;
    }
    if (sbuf_held()) { if (shown) say_bad("EDITOR BUSY"); return; }
    if (safe_hold) { if (shown) say_bad("NOT SAVED: HOLD SAVE"); return; }
    if (shown && !save_nocommit) for (int t = 0; t < NTRK; t++) commit_trk(t);   /* asked for: the patterns saved as they are now */
    save_nocommit = 0;
    uint32_t crc, n = proj_measure(&crc);
    if (n > STORE_PMAX) { say_bad("PROJECT TOO BIG"); return; }   /* (cannot be: the largest the sequencer holds fits, tests/store_test.c) */
    if (!shown && crc == saved_crc && n == saved_len) { sig_saved = state_sig(); return; }   /* nothing changed */
    /* while it plays, a save that would have to erase the flash (rare: a dozen saves in a row without a stop,
     * the bank prepared while stopped full) waits for the stop: an erase silences the samples for tens of ms */
    store_no_erase = Q.playing; int rb = store_proj_begin(n, crc, 1); store_no_erase = 0;
    if (rb == -3) { save_at_stop = (uint8_t)(1 + shown); if (shown) say_imp("SAVED WHEN YOU STOP"); return; }
    if (rb) { if (shown) say_bad("SAVE: ERROR"); return; }
    save_at_stop = 0;
    saving = 1; saving_shown = shown; saving_snd = 0; saved_crc = crc; saved_len = n; saving_len = n; sig_saved = state_sig();
}
/* the save asks for the project's next part (store_step 3): made into sbuf from the project as it is now */
COLD static void proj_feed(void)
{
    uint32_t off = store_proj_need(), n = saving_len - off > (uint32_t)sizeof sbuf ? (uint32_t)sizeof sbuf : saving_len - off;
    sbuf_used();
    proj_part(off, n);
    store_proj_give(sbuf, n);
}

/* ---------------------------------------------------------------- the panel */
/* each key's notes sounding (a chord: up to 5), its track; the last chord each track played (what a step writes) */
static uint8_t key_notes[27][5], key_nn[27], key_vel[27];
static int8_t key_trk[27];
static uint32_t key_arp;                                   /* the keys whose notes the arpeggiator took (their end goes to it too, whatever its MODE is then) */
static uint8_t last_chord[NTRK][5] = { { 57 }, { 57 }, { 33 }, { 0 } }, last_chord_n[NTRK] = { 1, 1, 1, 1 };   /* (as last_notes, not note 0) */
/* the sound shown changed by hand (KNOB 1, a drum's black key, a note edited): it is also what a
 * step will be written with (the last chord played was, whatever the screen showed) */
static void shown_note(int n) { last_notes[trk] = n; last_chord[trk][0] = (uint8_t)n; last_chord_n[trk] = 1; }
static struct { uint8_t on; uint32_t next; } roll[27];      /* ARP + a key: it repeats on the grid */
/* the free take (REC on an empty project, then play freely): the notes as played, in microseconds from the first;
 * REC on the "1" after the last bar closes it: 1, 2 or 4 bars at the tempo nearest the one set (kept within 3 %) */
#define FT_MAX 256
static struct { uint32_t on, off; uint8_t note, vel, trk, open; } ft_ev[FT_MAX] __attribute__((section(".lowbss")));   /* (written before read) */
static int ft_on, ft_n;
static uint32_t ft_t0;
static uint32_t ft_us(void) { return (uint32_t)(time_ticks() - ft_t0) / lsb; }   /* since the take began (< 72 s) */
static int project_empty(void) { for (int t = 0; t < NTRK; t++) if (Q.t[t].pat[Q.t[t].cur].n) return 0; return 1; }
COLD static void ft_fit(uint32_t d, int *nb, float *bpm)
{
    static const int NB[3] = { 1, 2, 4 };
    float best = 1e9f;
    *nb = 1; *bpm = Q.bpm;
    for (int i = 0; i < 3; i++) {
        float b = (float)NB[i] * 4.0f * 60.0e6f / (float)d;
        if (b < 40.0f || b > 250.0f) continue;
        float r = b > Q.bpm ? b / Q.bpm : Q.bpm / b;
        if (r < best) { best = r; *nb = NB[i]; *bpm = b; }
    }
    if (best < 1.03f) *bpm = Q.bpm;                              /* near enough: the tempo set */
    else *bpm = (float)(int)(*bpm + 0.5f);
}
/* the loop's length from the hits, not from REC alone: REC is pressed on the "1" a little late (a hand's
 * reaction, 0.1 to 0.2 s), which made the loop that much longer, the take squeezed into its start, the last hits on
 * the step before and a hole at the end. The length near REC (0.25 s before to 0.12 s after) whose grid of steps
 * the hits sit on best; with few hits (more than one grid fits), the one with the fewest hits between the 8ths,
 * then the one nearest REC a little early */
COLD static float ft_cost(float s, float D, float c)
{
    float sum = 0.0f;
    for (int i = 0; i < ft_n; i++) {
        float x = (float)ft_ev[i].on / s; int st = (int)(x + 0.5f); float e = x - (float)st;
        sum += e * e + ((st & 1) ? 0.02f : 0.0f);
    }
    float r = (D - c) / s;
    return sum / (float)ft_n + 0.01f * r * r;
}
COLD static uint32_t ft_length(uint32_t d, int nb)
{
    float steps = (float)(nb * 16), best = 1e30f; uint32_t at = d;
    for (int32_t D = (int32_t)d - 250000; D <= (int32_t)d + 120000; D += 1000) {
        if (D < 400000) continue;
        float s = (float)D / steps, b = 15.0e6f / s;
        if (b < 40.0f || b > 250.0f) continue;
        float x = ft_cost(s, (float)D, (float)d - 50000.0f);
        if (x < best) { best = x; at = (uint32_t)D; }
    }
    return at;
}
COLD static void om_gl_first(int step);
COLD static void ft_close(void)
{
    uint32_t d = ft_us(), d_rec = d;
    ft_on = 0; recording_armed = 0;
    if (!ft_n || d < 400000u) { say_bad("EMPTY TAKE"); return; }
    int nb; float bpm; ft_fit(d, &nb, &bpm);
    d = ft_length(d, nb);
    { float b = (float)nb * 4.0f * 60.0e6f / (float)d, r = b > Q.bpm ? b / Q.bpm : Q.bpm / b;
      bpm = r < 1.03f ? Q.bpm : (float)(int)(b + 0.5f); }
    seq_set_bpm(&Q, bpm);
    for (int t = 0; t < NTRK; t++) seq_set_len(&Q, t, nb * 16);
    float P = (float)(nb * SEQ_BAR), k = P / (float)d;
    for (int i = 0; i < ft_n; i++) {
        uint32_t off = ft_ev[i].open ? d_rec : ft_ev[i].off;
        uint32_t tick = (uint32_t)((float)ft_ev[i].on * k + 0.5f) % (uint32_t)P;
        /* a hit past the end (the "1" played again before REC): the loop's start, once */
        const seq_pat *p = &Q.t[ft_ev[i].trk].pat[Q.t[ft_ev[i].trk].cur]; int dup = 0;
        for (int j = 0; j < p->n && !dup; j++) {
            uint32_t dt = (p->ev[j].tick + (uint32_t)P - tick) % (uint32_t)P; if (dt > (uint32_t)P / 2u) dt = (uint32_t)P - dt;
            dup = p->ev[j].note == ft_ev[i].note && dt < SEQ_TPS / 2u;
        }
        if (dup) continue;
        seq_add(&Q, ft_ev[i].trk, tick, (uint32_t)((float)(off - ft_ev[i].on) * k + 0.5f), ft_ev[i].note, ft_ev[i].vel);
    }
    for (int i = 0; i < ft_n; i++) if (ft_ev[i].trk == 1) { om_gl_first(0); break; }
    seq_play(&Q, 1);
    char b[32], *p = put_s(b, "TAKE: "); p = put_u(p, (uint32_t)nb); p = put_s(p, nb > 1 ? " BARS · " : " BAR · ");
    p = put_u(p, (uint32_t)(Q.bpm + 0.5f)); p = put_s(p, " BPM"); *p = 0; say(b);
}
static uint32_t roll_clock;                                   /* (ticks, while stopped) */
static void arp_release(void)                               /* what it plays now, ended */
{
    for (int i = 0; i < A.nsnd; i++) {
        play_off(GB_OWNER(OWN_ARP, 0), A.trk, A.snd[i]);
        { uint8_t f = Q.rec_free; Q.rec_free = 1; rec_key(A.trk, A.snd[i], 0, 0, 0, om_keys(A.trk)); Q.rec_free = f; }   /* (SEQ_FREE is given at its end) */
    }
    A.nsnd = 0;
}
static void riff_add(int note, int vel); static void riff_remove(int note);
static void arp_add(int t, int note, int vel)
{
    if (t == 2) { riff_add(note, vel); return; }
    if (A.trk != t) { arp_release(); A.n = 0; A.keys = 0; A.latched = 0; A.trk = t; }
    if (A.latched && !A.keys) { A.n = 0; A.latched = 0; }    /* HOLD: a new chord replaces the one kept */
    A.keys++;                                                 /* (counted even for a note already there) */
    for (int i = 0; i < A.n; i++) if (A.note[i] == note) return;
    if (A.n == 16) return;
    if (!A.n) {                                               /* the first note: now if stopped, on the grid if playing */
        uint32_t iv = ARP_TICKS[arpc[t].rate], now = Q.playing ? Q.tick : roll_clock;
        A.grid = Q.playing ? (now + iv - 1u) / iv * iv : now; A.at = A.grid; A.step = 0; A.walk = 0;
    }
    A.note[A.n] = (uint8_t)note; A.vel[A.n] = (uint8_t)vel; A.n++;
}
static void arp_remove(int t, int note)
{
    if (t == 2) { riff_remove(note); return; }
    if (t != A.trk) return;
    if (A.keys) A.keys--;
    if (arpc[t].hold) { if (!A.keys) A.latched = 1; return; }
    for (int i = 0; i < A.n; i++) if (A.note[i] == note) { for (int j = i; j + 1 < A.n; j++) { A.note[j] = A.note[j + 1]; A.vel[j] = A.vel[j + 1]; } A.n--; break; }
}
static void arp_step(void)                                  /* in the audio block, on the sequencer's ticks */
{
    if (A.trk < 0) return;
    if (!arp_on(A.trk)) { arp_release(); A.n = 0; A.trk = -1; return; }
    const arp_cfg *c = &arpc[A.trk];
    uint32_t now = Q.playing ? Q.tick : roll_clock, iv = ARP_TICKS[c->rate < 7 ? c->rate : 3];
    if (A.nsnd && (int32_t)(now - A.off_at) >= 0) arp_release();
    if (!A.n) { arp_release(); return; }
    if ((int32_t)(now - A.at) < 0) return;
    arp_release();
    uint8_t out[4]; int m = arp_pick(c, A.note, A.n, A.step, &A.rnd, &A.walk, out);
    int vel = A.vel[A.n - 1];
    if (m && (c->prob >= 100 || (A.rnd >> 9) % 100u < c->prob)) {
        for (int i = 0; i < m; i++) {
            play_on(GB_OWNER(OWN_ARP, 0), A.trk, out[i], (float)vel * (1.0f / 127.0f));
            Q.rec_free = 1; rec_key(A.trk, out[i], vel, 1, 0, om_keys(A.trk)); Q.rec_free = 0;   /* (on the arp's grid) */
            A.snd[i] = out[i];
        }
        A.nsnd = (uint8_t)m;
        A.off_at = now + iv * (c->gate < 5 ? 5 : c->gate) / 100u;
    }
    A.step++;
    if ((int32_t)(now - A.grid) >= 0) A.grid += ((now - A.grid) / iv + 1u) * iv;   /* (at once, however far behind: a loop here could run for seconds) */
    A.at = A.grid + ((A.step & 1u) ? iv / 2u * c->swing / 100u : 0u);   /* SWG: the odd notes late */
}
/* ---- a slide on HALO: the voice that plays a goes on to b, in so many ticks */
COLD static int halo_slide(gb_owner o, int a, int b, float ticks)
{
    float bl = ticks * 60.0f * GB_SR / ((float)GB_BLOCK * 4.0f * (float)SEQ_TPS * Q.bpm); uint8_t way = (uint8_t)(b | GB_WAY_FULL); gb_slide g = { 0, bl, bl, &way, 1 };
    return snd_tie(&S, o, 1, a, b, &g);
}
/* the clip's note n, that a slide of the clip's goes into (never one of OMNI's chords) */
__attribute__((noinline)) COLD static int halo_slid(int n)
{
    const seq_track *k = &Q.t[1]; const seq_pat *p = &k->pat[k->cur]; int len = p->steps * SEQ_TPS, now = (int)((seq_local(&Q, 1, Q.tick) - k->origin) % (uint32_t)len), at = -1, from = -1, best = len;
    for (int i = 0; i < p->n; i++) { int d = (p->ev[i].tick - now + len) % len; if (p->ev[i].note == n && (d < SEQ_TPS || len - d < SEQ_TPS) && !(om[OMV_MODE] == OM_OMNI && om_ev_chord(p, i))) at = p->ev[i].tick; }
    if (at < 0) return 0;
    for (int j = 0; j < p->n; j++) { int d = (at - p->ev[j].tick + len) % len, e = p->ev[j].note - n; e = e < 0 ? -e : e; if ((p->ev[j].ratchet & SEQ_SLIDE) && d && e && d * 64 + e < best * 64) { best = d + 1; from = p->ev[j].note; } }
    return from >= 0 && halo_slide(GB_OWNER(OWN_SEQ, 1), from, n, SEQ_TPS / 2u);
}
/* ---- HARP: OMNI's white keys, run on the grid (app/harp.h) */
static void harp_quiet(void)                                /* what it plays now, ended */
{
    for (int i = 0; i < H.nsnd; i++) {
        play_off(GB_OWNER(OWN_ARP, 1), 1, H.snd[i]);
        if ((H.rec >> i) & 1u) { Q.rec_free = 1; rec_key(1, H.snd[i], 0, 0, 0, 0); Q.rec_free = 0; }
    }
    H.nsnd = 0; H.rec = 0;
}
__attribute__((noinline)) COLD static int harp_link(const uint8_t *x, int n, int vel);
static void harp_sound(const uint8_t *x, int n, int vel, uint32_t off)
{
    int on = H.tie && flash_xip_on() && harp_link(x, n, vel);   /* (a slide: the last note's own voice goes on) */
    H.tie = 0;
    if (!on) harp_quiet();
    for (int i = on ? n : 0; i < n; i++) {
        H.snd[i] = x[i];
        play_on(GB_OWNER(OWN_ARP, 1), 1, H.snd[i], (float)vel * (1.0f / 127.0f));
        if (!(x[i] == H.bass && (lo_n || Q.tick - H.ch_at < SEQ_TPS / 2u)) && rec_key(1, x[i], vel, 1, 0, 0)) H.rec |= (uint8_t)(1u << i);   /* (not the chord's own bass, held or just struck: the take has it) */
    }
    H.nsnd = (uint8_t)n; H.off_at = off;
}
__attribute__((noinline)) COLD static void harp_next(void);
static void harp_step(void)                                 /* in the audio block, on the sequencer's ticks */
{
    uint32_t now = Q.playing ? Q.tick : roll_clock;
    if (!H.n) { if (H.nsnd) harp_quiet(); H.again = 0; return; }
    if (H.nsnd && (int32_t)(now - H.off_at) >= 0) harp_quiet();
    if (H.again && (int32_t)(now - H.again_at) >= 0) { int n = H.again; H.again = 0; harp_sound(H.snd, n, H.avel, now + H.iv * om[OMV_HGATE] / 200u); }   /* (struck twice: VARY) */
    if (!H.ready && flash_xip_on()) harp_next();
    if (!H.ready || (int32_t)(now - H.at) <= 0) return;       /* (a tick after its place: the chord of that place has struck, AUTO's or the clip's) */
    uint32_t iv = H.iv, len = iv * om[OMV_HGATE] / 100u;
    if (H.nx) {
        if (H.twice) { len /= 2u; H.again = H.nx; H.avel = (uint8_t)((H.nvel * 3 + 3) / 4); }
        harp_sound(H.nxt, H.nx, H.nvel, now + (H.slide ? 4u * iv : len)); H.tie = H.slide;   /* (a slide goes on until the next note, over the rests; none came: ended) */
    }
    H.on_at = now;
    if (H.go) { H.step++; H.walk = H.nwalk; }
    H.grid = H.org + ((now - H.org) / iv + 1u) * iv;
    uint32_t was = H.at;
    H.at = H.grid + (((H.grid - H.org) / iv) & 1u ? iv / 2u * om[OMV_HSWING] / 100u : 0u);
    H.again_at = was + (H.at - was) / 2u;                    /* (VARY's second strike: halfway to the next place, SWING or not) */
    H.ready = 0;
}
/* ---- RIFF: ACID's keys, run on the grid (app/riff.h). A note that slides goes on until the next has started: the 303 glides */
static void riff_off(int slide)
{
    F.on = 0; F.tie = 0;
    play_off(GB_OWNER(OWN_ARP, 2), 2, F.snd);
    Q.rec_free = 1; Q.rec_slide = (uint8_t)slide; rec_key(2, F.snd, 0, 0, 0, 0); Q.rec_slide = 0; Q.rec_free = 0;
}
static void riff_sound(int n, int slide, uint32_t off)
{
    int was = F.on && F.tie && F.snd != n ? F.snd : -1;
    if (F.on && was < 0) riff_off(0);
    play_on(GB_OWNER(OWN_ARP, 2), 2, n, (float)F.nvel * (1.0f / 127.0f));
    if (was >= 0) riff_off(1);
    rec_key(2, n, F.nvel, 1, 0, 0);
    F.snd = (uint8_t)n; F.on = 1; F.tie = (uint8_t)slide; F.off_at = off;
}
__attribute__((noinline)) COLD static void riff_next(void);
static void riff_step(void)                                 /* in the audio block, on the sequencer's ticks */
{
    uint32_t now = Q.playing ? Q.tick : roll_clock;
    if (!F.n || arpc[2].mode == AM_OFF) { if (F.on) riff_off(0); F.n = F.again = 0; return; }
    if (F.on && (int32_t)(now - F.off_at) >= 0) riff_off(0);
    if (F.again && (int32_t)(now - F.again_at) >= 0) { F.again = 0; riff_sound(F.snd, 0, now + F.iv / 4u); }   /* (struck twice: VARY) */
    if (!F.ready && flash_xip_on()) riff_next();
    if (!F.ready || (int32_t)(now - F.at) <= 0) return;       /* (a tick after its place, as HARP: OMNI's chord of that place is there) */
    uint32_t iv = F.iv, len = iv * arpc[2].gate / 100u;
    if (F.nx) {
        F.again = F.twice;
        riff_sound(F.nx, F.slide, now + (F.slide ? 4u * iv : F.twice ? len / 2u : len));   /* (a slide goes on until the next note, over the rests; none came: ended) */
    }
    if (F.first) F.step = 0;
    if (F.go) { F.step++; F.walk = F.nwalk; }
    F.grid = F.org + ((now - F.org) / iv + 1u) * iv;
    uint32_t was = F.at;
    F.at = F.grid + (((F.grid - F.org) / iv) & 1u ? iv / 2u * arpc[2].swing / 100u : 0u);
    F.again_at = was + (F.at - was) / 2u;                    /* (as HARP's) */
    F.ready = 0;
}
static void riff_remove(int note)
{
    if (F.keys) F.keys--;
    if (arpc[2].hold) { if (!F.keys) F.latched = 1; return; }
    for (int i = 0; i < F.n; i++) if (F.note[i] == note) { for (int j = i; j + 1 < F.n; j++) F.note[j] = F.note[j + 1]; F.n--; F.ready = 0; break; }
}
static void riff_add(int note, int vel)
{
    F.over = 0; if (F.latched && !F.keys) { F.over = F.n; F.n = 0; }                        /* HOLD: a new run replaces the one kept */
    F.latched = 0; F.keys++; F.vel = (uint8_t)vel; F.ready = 0;
    for (int i = 0; i < F.n; i++) if (F.note[i] == note) return;
    if (F.n == 16) return;
    if (!F.n) { F.fresh = 1; F.at = Q.playing ? Q.tick : roll_clock; }   /* (where it starts: riff_next) */
    F.note[F.n++] = (uint8_t)note;
}
COLD static void riff_stop(void) { if (F.on) riff_off(0); F.n = F.keys = F.latched = F.again = 0; }
/* STRUM: the notes of a chord, each a little later, started in the audio block (re: struck again, by OMNI's rhythm) */
#define ST_NQ 24
static struct { uint8_t on, key, note, trk, vel, re; uint32_t at; } st_q[ST_NQ] __attribute__((section(".lowbss")));
static uint32_t st_clock;                                     /* frames */
/* OMNI's STRUM (app/strum.h), its pages, for the chords of the black keys whoever plays them, AUTO and HALO's clip too: the strings that
 * sound (n: the chord's four, then those over it), who has them, the rhythm's next place, its grid's origin; clk: its clock has changed.
 * A chord is recorded as its four notes, on its beat: strummed as it is played */
static struct { uint8_t key, nn, n[ST_MAX], vel, first, link, clk, top; uint32_t next, org, turn, seed; } sm;   /* top: the chord's highest note, its strings over it */
static void st_cancel(int key, int n) { for (int q = 0; q < ST_NQ; q++) if (st_q[q].on && st_q[q].key == key && st_q[q].note == n) st_q[q].on = 0; }
static void sm_off(int key, int n)                            /* its string n let go; the clip's: with it those over it, that no note of the clip's ends */
{
    if (sm.key != key) return;
    for (int i = sm.nn - 1; i >= 0; i--) {
        int x = sm.n[i], up = key == ST_CLIP && x > sm.top && (x == n + 12 || x == n + 24);
        if (x != n && !up) continue;
        st_cancel(key, x); if (up) play_off(GB_OWNER(OWN_SEQ, 1), 1, x);
        for (int j = i; j + 1 < sm.nn; j++) sm.n[j] = sm.n[j + 1];
        sm.nn--;
    }
}
static void strum_step(void)
{
    st_clock += GB_BLOCK;
    for (int i = 0; i < ST_NQ; i++) if (st_q[i].on && (int32_t)(st_clock - st_q[i].at) >= 0) {
        int key = st_q[i].key, n = st_q[i].note; gb_owner o = key < 27 ? GB_OWNER(OWN_KEY, 0) : key == ST_CLIP ? GB_OWNER(OWN_SEQ, 1) : GB_OWN_LOW;
        st_q[i].on = 0;
        if (st_q[i].re) out_note(o, 1, n, 0, 0);
        play_on(o, st_q[i].trk, n, (float)st_q[i].vel * (1.0f / 127.0f));
        if (key >= 27 && !st_q[i].re && om[OMV_GLISS] && flash_xip_on()) om_gl_note(o, n);
        if (key < ST_SM) rec_key(st_q[i].trk, n, st_q[i].vel, 1, 0, key == ST_LOW);
    }
}
/* KBD HOLD (ARP: MODE OFF, HOLD ON): the notes let go go on sounding; the next note played with no key down ends
 * them (a new chord), notes played while keys are down join them */
static uint8_t kh_note[16], kh_n; static int8_t kh_trk = -1;
static uint32_t latency_frames(void);
static int om_keys(int t) { return t == 1 && om[OMV_MODE]; }   /* (HALO split: its low part alone goes through the arpeggiator, its own HOLD) */
static int kbd_hold(int t) { return t >= 0 && t < NTRK && !is_drum(t) && arpc[t].mode == AM_OFF && arpc[t].hold && !om_keys(t); }
static void kh_release(void)
{
    for (int i = 0; i < kh_n; i++) {
        play_off(GB_OWNER(OWN_KEY, 0), kh_trk, kh_note[i]);
        rec_key(kh_trk, kh_note[i], 0, 0, latency_frames(), 0);
    }
    kh_n = 0;
}
static uint32_t key_harp;                                      /* the keys HARP took: key_notes[k][1] their string + 64 */
static void harp_remove(int s); COLD static uint32_t om_iv(void);
static uint32_t om_end[27];                                   /* (HALO split) a string let go rings till then (0: not) */
static void key_off(int k, uint32_t lat)
{
    om_end[k] = 0;
    gb_owner o = GB_OWNER(OWN_KEY, 0);
    if ((key_harp >> k) & 1u) { key_harp &= ~(1u << k); key_nn[k] = 0; harp_remove(key_notes[k][1] - 64); return; }
    if ((key_arp >> k) & 1u) { key_arp &= ~(1u << k); for (int i = 0; i < key_nn[k]; i++) arp_remove(key_trk[k], key_notes[k][i]); key_nn[k] = 0; return; }
    if (key_nn[k] && kbd_hold(key_trk[k])) {                  /* KBD HOLD: kept sounding (16 notes; the others end as usual) */
        if (kh_trk != key_trk[k]) { kh_release(); kh_trk = key_trk[k]; }
        for (int i = 0; i < key_nn[k]; i++) if (kh_n < 16) kh_note[kh_n++] = key_notes[k][i]; else play_off(o, kh_trk, key_notes[k][i]);
        key_nn[k] = 0; return;
    }
    for (int j = 0; j < ST_NQ; j++) if (st_q[j].on && st_q[j].key == k) st_q[j].on = 0;   /* (a strum not yet heard) */
    for (int i = 0; i < key_nn[k]; i++) {
        play_off(o, key_trk[k], key_notes[k][i]);
        if (ft_on) for (int j = ft_n - 1; j >= 0; j--) if (ft_ev[j].open && ft_ev[j].trk == key_trk[k] && ft_ev[j].note == key_notes[k][i]) { ft_ev[j].open = 0; ft_ev[j].off = ft_us(); break; }
        rec_key(key_trk[k], key_notes[k][i], 0, 0, lat, 0);
    }
    key_nn[k] = 0;
}
static void key_on(int k, int t, const uint8_t *n, int nn, float vel, uint32_t lat)
{
    gb_owner o = GB_OWNER(OWN_KEY, 0);
    key_trk[k] = (int8_t)t; key_nn[k] = (uint8_t)nn; key_vel[k] = (uint8_t)(vel * 127.0f);
    if (arp_on(t) && !om_keys(t)) { key_arp |= 1u << k; for (int i = 0; i < nn; i++) { key_notes[k][i] = n[i]; arp_add(t, n[i], key_vel[k]); } return; }   /* the arp plays them */
    if (kh_n) {                                               /* KBD HOLD: a note with no key down: the kept ones end */
        int down = 0; for (int j = 0; j < 27; j++) if (j != k && key_nn[j] && key_trk[j] == t) down = 1;
        if (!down || kh_trk != t || !kbd_hold(t)) kh_release();
        else for (int i = 0; i < nn; i++) for (int j = 0; j < kh_n; j++) if (kh_note[j] == n[i]) { kh_note[j] = kh_note[--kh_n]; break; }   /* (played again: its key's now) */
    }
    for (int i = 0; i < nn; i++) {
        key_notes[k][i] = n[i];
        int sr = t < NTRK && strum[t] < 0 ? nn - 1 - i : i;   /* (STRUM < 0, the highest note first) */
        if (sr && t < NTRK && strum[t] && !is_drum(t)) {     /* STRUM: later, in turn */
            uint32_t sa = (uint32_t)(strum[t] < 0 ? -strum[t] : strum[t]);
            for (int j = 0; j < ST_NQ; j++) if (!st_q[j].on) { st_q[j].on = 1; st_q[j].re = 0; st_q[j].key = (uint8_t)k; st_q[j].note = n[i]; st_q[j].trk = (uint8_t)t; st_q[j].vel = key_vel[k];
                st_q[j].at = st_clock + (uint32_t)sr * sa * 53u / (uint32_t)(nn > 1 ? nn - 1 : 1); break; }   /* (120 ms at 100) */
            continue;
        }
        play_on(o, t, n[i], vel);
        if (ft_on && ft_n < FT_MAX && rec_notes(t, 0)) { ft_ev[ft_n].on = ft_us(); ft_ev[ft_n].note = n[i]; ft_ev[ft_n].vel = key_vel[k]; ft_ev[ft_n].trk = (uint8_t)t; ft_ev[ft_n].open = 1; ft_n++; }
        rec_key(t, n[i], key_vel[k], 1, lat, 0);
    }
}
/* the roll: each key held with ARP plays again on the grid (the sequencer's while it plays, a clock of its own
 * while stopped), recorded as it sounds */
static void roll_step(void)
{
    if (!Q.playing) roll_clock += idle_ticks;
    uint32_t now = Q.playing ? Q.tick : roll_clock, iv = ROLL_TICKS[roll_rate];
    /* PLAY or STOP while a roll or the arp runs: their clock changes (the sequencer's, or their own): they go on
     * from now on the new one (they waited, silent, for the old one's time to come round on the new) */
    static uint8_t clk_play;
    if (clk_play != (uint8_t)Q.playing) {
        clk_play = (uint8_t)Q.playing;
        for (int k = 0; k < 27; k++) if (roll[k].on) roll[k].next = now;
        if (A.n || A.nsnd) { A.grid = now; A.at = now; A.off_at = now; }
        H.org = Q.playing && om[OMV_HLOCK] ? 0 : now; H.grid = H.at = H.off_at = now; H.again = 0; H.ready = 0; H.step = 0;
        F.org = Q.playing ? 0 : now; F.grid = F.at = F.off_at = now; F.again = F.fresh = 0; F.ready = 0; F.step = 0;
        if (au.on) au.on = Q.playing ? 3 : 2;
        gl.due = 0; sm.clk = 1; memset(mo_off, 0, sizeof mo_off); gl_mine();
    }
    if (om_struck()) om_clip();                              /* (before HARP's step on it) */
    if (cq.nq && flash_xip_on()) om_clip_out(0);
    if (au.on && (au.on > 1 || (int32_t)(now - au.at) > 0) && flash_xip_on()) om_auto(now);   /* OMNI's AUTO: its next chord, once the clips have played that tick (before the arp's step on it) */
    if (sm.nn && om[OMV_SRHY] && (sm.clk || (int32_t)(now - sm.next) > 0) && flash_xip_on()) om_strum_next(now);   /* STRUM's rhythm (a tick after its place, as HARP: the change of chord there is first) */
    if (gl.due && (int32_t)(now - gl.go) >= 0 && flash_xip_on()) om_gl_pre(now);   /* GLISS: on its way to the next chord, there on its tick */
    for (int k = 0; k < 27; k++) {
        if (!roll[k].on || !key_nn[k]) continue;
        if ((int32_t)(now - roll[k].next) < 0) continue;
        uint8_t n[5]; int nn = key_nn[k]; float vel = (float)key_vel[k] * (1.0f / 127.0f);
        for (int i = 0; i < nn; i++) n[i] = key_notes[k][i];
        int t = key_trk[k];
        out_seq = 1; Q.rec_free = 1; key_off(k, 0); key_on(k, t, n, nn, vel, 0); Q.rec_free = 0; out_seq = 0;   /* (on the roll's grid) */
        if ((int32_t)(now - roll[k].next) >= 0) roll[k].next += ((now - roll[k].next) / iv + 1u) * iv;   /* (at once, as the arp's) */
    }
}
static int click_on(void) { return click_mode == 2 || (click_mode == 1 && (Q.recording || recording_armed)); }

/* ---------------------------------------------------------------- MIDI in: notes, controllers, the clock
 * Played as the keys are: on the track of their channel (midi.h), through its arpeggiator, recorded while REC, a
 * free take or an armed REC started by the first note. Each note held is kept with where it went, so its end
 * reaches it even if the track selected changed; the sustain pedal keeps the ends until it is let go */
COLD static void transport(int on)                       /* PLAY, and the clock in's START / STOP */
{
    if (on) {
        if (Q.playing) return;
        seq_play(&Q, 1);
        if (recording_armed) { rec_set(1, trk); recording_armed = 0; }
        mclk_start(&MK);                             /* (following a clock: from its next pulse, the downbeat) */
    } else {
        if (!Q.playing) return;
        rec_set(0, trk); seq_play(&Q, 0); recording_armed = 0;
    }
}
COLD static void om_rec_close(void); COLD static void rec_say(void);
static void rec_on(int t) { memset(mo_off[t], 0, sizeof mo_off[t]); mo_said = 0; seq_record(&Q, 1, t); }   /* (in RAM: the count-in's end may come while a save has the window off) */
COLD static void rec_set(int on, int t)             /* REC on track t, or off: every way in and out of a take */
{
    if (on) { rec_on(t); rec_say(); return; }
    if (!Q.recording) return;
    if (Q.rec_trk == 1) om_rec_close();
    seq_record(&Q, 0, t);
}
COLD static void step_write(int st, int on);
static void record_now(int t)                       /* REC armed: the loop from step 1, recording track t */
{
    seq_play(&Q, 1); rec_on(t); recording_armed = 0; mclk_start(&MK);
}
#define MH 32
static struct { uint8_t on, ch, note, trk, sus, arp, key, vel; uint32_t end; } mh[MH];   /* (end: a string let go still rings till then) */   /* (key: the note as it came: the drums' map, the track may change under it) */
static uint16_t sus_on;                             /* the channels whose sustain pedal is down */
static uint8_t ext_start;                           /* START came: the sequencer starts on the next pulse */
static midi_parser mp_usb, mp_trs;
/* ---------------------------------------------------------------- the web editor (app/edproto.h) */
static uint8_t ed_rx[600] __attribute__((section(".lowbss")));    /* a SysEx from USB, whole */
static uint8_t ed_raw[700] __attribute__((section(".lowbss")));   /* a request unpacked, then its answer's bytes */
static uint8_t ed_tx[1400] __attribute__((section(".bootbss"))); static uint32_t ed_tx_n, ed_tx_at;   /* the answers going out (a frame at a time) */
static struct { uint8_t on, kind, slot, fill; uint32_t total, got, st_n[2]; } ed_wr;   /* a file coming in (into sbuf; a project
                                                                                          * through sbuf's two halves, to the flash as it comes) */
static struct { uint8_t ok, kind, slot; uint32_t len, crc, lo, wn, at; } ed_rd;   /* the file being read (sbuf holds its bytes [lo, lo + wn);
                                                                                      the saved project read from the flash at at) */
#define ED_HALF 5888u                                       /* (a half of sbuf for an incoming project: 23 pages; the second at 6144) */
/* an incoming project: the half filled given to the store once it has written the one before */
COLD static void ed_proj_pump(void)
{
    if (!(ed_wr.on && ed_wr.kind == 0) || !store_proj_wants()) return;
    int f = ed_wr.fill;
    if (!ed_wr.st_n[f]) return;
    store_proj_give(sbuf + (uint32_t)f * 6144u, ed_wr.st_n[f]);
    ed_wr.st_n[1 - f] = 0; ed_wr.fill = (uint8_t)(1 - f);
}
static int ed_save_slot = -1;                               /* a project written by the editor: opened once saved */
static uint32_t ed_pending;                                 /* a request in ed_rx, its length (the host waits for its answer) */
static void ed_pump(void)                                   /* the answer out, as the queue takes it */
{
    uint8_t pk[4];
    while (ed_tx_at < ed_tx_n) {
        uint32_t at = ed_tx_at;
        int k = ed_usb_packet(ed_tx, ed_tx_n, at, pk);
        if (!usb_midi_put(pk)) return;
        ed_tx_at = at + (uint32_t)k;
    }
    ed_tx_n = ed_tx_at = 0;
}
static void ed_send(int cmd, uint32_t n) { if (ed_tx_n) return; ed_tx_n = ed_frame(cmd, ed_raw, n, ed_tx, sizeof ed_tx); ed_tx_at = 0; ed_pump(); }
static void ed_err(int code) { ed_raw[0] = (uint8_t)code; ed_send(ED_NONE, 1); }
static void ed_w16(uint8_t *b, int v) { b[0] = (uint8_t)v; b[1] = (uint8_t)((unsigned)v >> 8); }
static void ed_w32(uint8_t *b, uint32_t v) { for (int i = 0; i < 4; i++) b[i] = (uint8_t)(v >> (8 * i)); }
static uint32_t ed_r32(const uint8_t *b) { return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24; }
static const gb_pd *ed_pd(int e, int k) { static const gb_pd none = { 0, 0, 0 }; return k < SP_N ? gb_pd_of(e, k) : &none; }
/* the editor's GLUE COLOUR DUCK: one set (a which, b its value), or (q) the 9 bytes of the LIVE state
 * (a function of its own: ed_request's frame is on the main stack's worst path) */
COLD __attribute__((noinline)) static void ed_tone(int a, int b, uint8_t *q)
{
    if (q) {
        q[0] = (uint8_t)(S.glue * 100.0f + 0.5f); q[1] = (uint8_t)S.glue_excl;
        q[2] = (uint8_t)(S.tilt * 100.0f + 100.5f); q[3] = (uint8_t)(S.lowsh * 100.0f + 100.5f); q[4] = (uint8_t)(S.odrive * 100.0f + 0.5f);
        for (int i = 0; i < 3; i++) q[5 + i] = S.duck_trk[i];
        q[8] = S.duck_len; return;
    }
    if (a == 0 && b <= 100) S.glue = (float)b * 0.01f;
    else if (a == 1) S.glue_excl = b & 15u;
    else if (a < 4 && b <= 200) { float x = ((float)b - 100.0f) * 0.01f; if (a == 2) S.tilt = x; else S.lowsh = x; }
    else if (a == 4 && b <= 100) S.odrive = (float)b * 0.01f;
    else if (a < 8 && b <= 100) S.duck_trk[a - 5] = (uint8_t)b; else if (a == 8 && b <= 2) S.duck_len = (uint8_t)b;
}
COLD static void user_save(int k, int t, int kind, const char *as);
/* a slot of the sample pool (app/pool.h) written from the editor, its header last: BEGIN finds it a
 * place and writes the directory first (the slot there, its header not yet: empty if cut), then its first sector
 * erased; DATA, a sector at a time; END the last data, then the header. ERASE: the directory without it */
static struct { uint8_t on, k, cur, phase, buf; uint32_t got, crc, half, at, size; } ed_sm;   /* phase: 1 END's last data, 2 its header, 3 the directory, BEGIN's or ERASE's */
static int ed_job(uint32_t sector, uint32_t off, const uint8_t *d, uint32_t n, int erase);
static pool_dir ed_pool;                 /* the directory being written (pool: once it is) */
#define WIN_AT(a) ((const uint8_t *)(uintptr_t)(FLASH_WIN + (a) - 0x4000u))
COLD static int pool_dir_job(void)       /* ed_pool into the copy not read (sbuf + 8192 + 512: clear of the data's halves and the header) */
{
    ed_pool.gen = pool.gen + 1u; ed_pool.from = pool.from;
    uint8_t *o = sbuf + 8192 + 512;
    uint32_t n = pool_write(&ed_pool, o);
    ed_sm.phase = 3;
    return ed_job(pool_next_at(&pool), 0, o, n, 1);
}
static uint8_t ed_rep[24]; static uint32_t ed_rep_n; static int ed_rep_cmd;   /* the answer sent once the flash is done */
static struct { uint8_t on, which, phase, dir; uint32_t got, at; } ed_bk;   /* a DX7 bank's image being written (phase 1: its first sector; 3: its second; 2: the pool's directory, dir: it must be) */
COLD static int sbuf_held(void) { return ed_wr.on || ed_sm.on || ed_bk.on || ed_bk.phase; }
static uint32_t ed_t_last;           /* the editor's last request: a transfer left 10 s without one is dropped */
COLD static void sbuf_used(void) { ed_rd.ok = 0; }
/* sbuf needed elsewhere: a save, the editor's transfer, its read of a file (2 s since its last request) */
static int ed_job(uint32_t sector, uint32_t off, const uint8_t *d, uint32_t n, int erase)
{
    if (store_raw_begin(sector, off, d, n, erase)) return -1;
    saving = 1; saving_shown = 0; saving_snd = 3;
    return 0;
}
COLD static void mh_end(int i, uint32_t lat)
{
    int t = mh[i].trk, n = mh[i].note;
    mh[i].on = 0;
    if (mh[i].arp == 2) { harp_remove(omni_string_no(mh[i].key, OMNI_MIDI, 0)); return; }
    if (mh[i].arp) { arp_remove(t, n); return; }
    play_off(GB_OWNER(OWN_MIDI, mh[i].ch), t, n);
    if (ft_on) for (int j = ft_n - 1; j >= 0; j--) if (ft_ev[j].open && ft_ev[j].trk == t && ft_ev[j].note == n) { ft_ev[j].open = 0; ft_ev[j].off = ft_us(); break; }
    rec_key(t, n, 0, 0, lat, 0);
}
COLD static void midi_all_off(int ch)                     /* ch < 0: every channel */
{
    for (int i = 0; i < MH; i++) if (mh[i].on && (ch < 0 || mh[i].ch == ch)) mh_end(i, 0);
    for (int c = 0; c < 16; c++) if (ch < 0 || c == ch) snd_owner_off(&S, GB_OWNER(OWN_MIDI, c));
    if (ch < 0) sus_on = 0; else sus_on &= (uint16_t)~(1u << ch);
}
/* ---------------------------------------------------------------- HALO's split keyboards (app/harmony.h)
 * . SPLIT and OMNI share this code and nothing the player sees: each its own
 * settings (SPV_*, OMV_*), its own pages, its own gesture; one on, the other's are away.
 * The low part, SPLIT's left hand or OMNI's chord, sounds here whatever plays it: the FM-1's keys, a MIDI keyboard, a
 * controller's chord pads, AUTO; through the arpeggiator when it is on. The right hand's notes, the white keys, are the
 * keys' and the MIDI notes' own, or, in OMNI, HARP's (its own arpeggiator, not the low part's); one let go rings for SUS */
enum { OM_SRC_PADS = 32, OM_SRC_MIDI = 64, OM_SRC_AUTO = 255 };   /* what holds a low note: a key 0..26, a chord pad, a MIDI note */
#define OM_NLOW 6
#define OM_NRING (GB_FM6_POLY - (om_strum() ? om[OMV_SSTR] : 4))                            /* OMNI: the white notes let go that may ring at once, beside the chord */
static struct { int16_t src; uint8_t down, nn, arp, n[ST_MAX]; } lo[OM_NLOW];
static uint8_t lo_n, om_cur, om_rel, om_vel = 100, om_has, low_last[OM_NLOW * ST_MAX], low_lastn;   /* om_cur: OMNI's chord button last played, om_rel its root from the key's; om_has: a root is known; low_last: the low part last heard */
static uint8_t om_mod;                                        /* the pads MINOR (1) and 7TH (2) held (surf_note) */
static uint8_t om_kept[OMNI_BYTES], om_undo;                   /* OMNI: the settings before USER was copied over; they can come back */
static uint8_t om_key[3];                                     /* HALO's key, scale and pitch as last played */
static const char *const OM_FN[OF_N] = { "OFF", "SNAP", "WHITE" };
static const char *const OM_AN[OA_N] = { "OFF", "1/2", "1BAR", "2BAR", "4BAR" };
static uint32_t om_down;                                      /* OMNI: the chord buttons down (the keys' 0..9, MIDI's, the pads') */
static uint16_t om_marks;                                     /* OMNI: the white keys to land on (om_changed), lit a third */
static const uint8_t OM_BLACK[OMNI_BTN] = { 1, 3, 5, 8, 10, 13, 15, 17, 20, 22 };   /* each button's black key */
COLD static int om_omni(void) { return om[OMV_MODE] == OM_OMNI; }
COLD static int om_page(int pg) { return pg >= PG_OMNI && pg <= PG_SPLIT2; }
COLD static int om_held(void) { return !om_omni() ? om[SPV_HOLD] : om[OMV_AUTO] ? au.on : om[OMV_HOLD]; }   /* the low part goes on, let go (AUTO: while it runs) */
COLD static int om_lvl(int vel) { int v = vel * om[om_omni() ? OMV_LEVEL : SPV_LEVEL] / 100; return v < 1 ? 1 : v; }
COLD static int om_first(int pt) { return pt == SPV_POINT ? OMNI_FM1 : OMNI_MIDI; }   /* (pt: whose keyboard, by its POINT) */
COLD static int om_is_low(int n, int pt) { return om_omni() ? omni_button(n, om_first(pt)) >= 0 : n < om[pt]; }
COLD static int harp_on(void) { return om_omni() && om[OMV_HMODE] != AM_OFF; }
COLD static int om_rings(int t) { return t == 1 && om_omni() && om[OMV_SUS]; }
COLD static uint32_t om_end_at(void) { return (time_ticks() + (300000u + 27000u * om[OMV_SUS]) * lsb) | 1u; }
COLD static int om_tonic(void) { return omni_tonic(omni_base(om), harm[1].scale, harm[1].root); }
COLD static int om_scale(int o) { int s = o ? omni_bank_scale(omni_base(om)) : 0; return s ? s : harm[1].scale; }   /* SEL's, or (o: OMNI) that of the bank's mode */
COLD static int om_minor(int o) { int m = omni_minor(om_scale(o)); return m >= 0 ? m : o && omni_bank_minor(omni_base(om)); }
COLD static int om_out(int pc) { return (pc + harm[1].transpose + 120) % 12; }   /* a pitch class as it is heard */
COLD static int om_spell(int o, int *m) { int k = om_out(harm[1].root); *m = om_minor(o); return o ? omni_spell(omni_base(om), k, m) : k; }   /* the key the names are written in */
/* a chord pad's button: a bank's two progressions, four chords each; CLASSIC its first eight */
COLD static int om_pad_btn(int j) { return omni_base(om) && j > 3 ? j + 1 : j; }
COLD static int om_btn_of(int src) { return src >= OM_SRC_MIDI ? omni_button(src - OM_SRC_MIDI, OMNI_MIDI) : src >= OM_SRC_PADS ? om_pad_btn(src - OM_SRC_PADS) : omni_button(53 + src, OMNI_FM1); }
COLD static uint32_t om_bit(int src)                          /* (its place among those down: a pad's own, whatever the bank by then) */
{
    int b = src >= OM_SRC_PADS && src < OM_SRC_MIDI ? src - OM_SRC_PADS : om_btn_of(src);
    return b < 0 ? 0u : 1u << (b + (src >= OM_SRC_MIDI ? 11 : src >= OM_SRC_PADS ? 22 : 0));
}
COLD static void om_chord(int b, int *rel, int *type)         /* a button's chord; ENV held the minor, LFO the 7th, both the m7 */
{
    int m = (trk == 1 ? (int)((held_btn >> BTN_ENV) & 1u) | (int)((held_btn >> BTN_LFO) & 1u) << 1 : 0) | om_mod;
    *rel = omni_ch(om, b) % 12; *type = m == 1 ? OC_MIN : m == 2 ? OC_7 : m == 3 ? OC_MIN7 : omni_ch(om, b) / 12;
}
COLD static int om_heard_as(const int *x, int m, uint8_t *out)   /* as HALO's PITCH moves them; those out of range left out */
{
    int k = 0;
    for (int i = 0; i < m; i++) { int y = x[i] + harm[1].transpose; if (x[i] >= 0 && y >= 0 && y <= 127) out[k++] = (uint8_t)y; }
    return k;
}
COLD static int om_chord_notes(int root, int type, uint8_t *out)
{
    uint8_t c[4]; int x[4], m = omni_chord(root, type, c);
    for (int i = 0; i < m; i++) x[i] = c[i];
    return om_heard_as(x, m, out);
}
COLD static int om_notes(int n, int ot, int pt, uint8_t *out)   /* what the key n plays (pt: whose POINT; ot: octaves) */
{
    int x[4], m = 0;
    if (om_omni()) {
        int b = omni_button(n, om_first(pt)), r, ty;
        if (b >= 0) { om_chord(b, &r, &ty); return om_chord_notes((om_tonic() + r) % 12, ty, out); }
        x[m++] = omni_string(om_root, om_type, n, om_first(pt), ot);
    } else {
        int low = n < om[pt], f = low ? OF_OFF : om[SPV_FOLLOW], sc = harm[1].scale, q = n + 12 * (low ? ot - om[SPV_DROP] : ot);
        if (q < 0 || q > 127) return 0;
        x[m++] = omni_follow(f, sc, om_root, om[pt] + 12 * ot, q);
        if (om[SPV_EPIC] && x[0] >= 0) { x[1] = omni_fifth(f ? sc : -1, om_root, x[0]); x[2] = x[0] + 12; m = 3; }
    }
    return om_heard_as(x, m, out);
}
/* HARP: a white key more, one less (its string); its next note over the chord now */
COLD static void harp_add(int s, int vel)
{
    int over = H.latched && !H.keys ? H.n : 0; if (over) H.n = 0;                        /* HOLD: a new run replaces the one kept */
    H.latched = 0; H.keys++; H.vel = (uint8_t)vel; H.ready = 0;
    for (int i = 0; i < H.n; i++) if (H.key[i] == s) return;
    if (H.n == HARP_KEYS) return;
    if (!H.n) {                                               /* the first: now if stopped, on the grid if playing */
        uint32_t iv = HARP_TICKS[om[OMV_HRATE]], now = Q.playing ? Q.tick : roll_clock;
        /* LOCK: the sequencer's grid; stopped, AUTO's, or the one it was last on, a bar at most ago; a key a little late: at once,
         * on its place still. Off: the grid starts with the key */
        uint32_t next = H.grid, last = next - iv; over = over && next - now <= iv;
        if (!om[OMV_HLOCK]) H.org = !over ? now : now - last > iv / 3u ? next : last;   /* (HOLD, another key: the run goes on in time) */
        else if (Q.playing) H.org = 0;
        else if (au.on) H.org = au.at - om_iv();
        else if (now - H.on_at > SEQ_BAR) H.org = now;
        if ((int32_t)(H.org - now) > 0) H.grid = H.org; else { H.grid = H.org + (now - H.org) / iv * iv; if (now - H.grid > iv / 3u) H.grid += iv; }
        H.at = H.grid + (((H.grid - H.org) / iv) & 1u ? iv / 2u * om[OMV_HSWING] / 100u : 0u); if (H.at == now) H.at--;
        H.join = over && (int32_t)(now - H.at) > 0 && now - H.on_at < iv && (int32_t)(H.on_at - H.at) >= 0 && (int32_t)(H.off_at - H.on_at) > 0;   /* (its place has struck already: harp_next) */
        H.step = 0; H.walk = 0; H.again = 0; H.seed = H.seed * 1664525u + 1013904223u;
    }
    H.key[H.n] = (int8_t)s; H.n++;
}
static void harp_remove(int s)
{
    if (H.keys) H.keys--;
    if (om[OMV_HHOLD]) { if (!H.keys) H.latched = 1; return; }
    for (int i = 0; i < H.n; i++) if (H.key[i] == s) { for (int j = i; j + 1 < H.n; j++) H.key[j] = H.key[j + 1]; H.n--; H.ready = 0; break; }
}
COLD static void harp_stop(void) { harp_quiet(); H.n = 0; H.keys = 0; H.latched = 0; H.again = 0; }
COLD static int harp_note(int s) { int x = omni_string_note(om_root, om_type, s) + harm[1].transpose; return clampi(x, 0, 127); }
/* the chord has changed: the run starts over on it (RESET CHORD); a
 * note that is not the new one's ends now, struck again on it if its step had only just begun (a chord a little late) */
COLD static void harp_chord(void)
{
    if (om[OMV_HLOCK]) { H.step = 0; H.walk = 0; H.seed += 0x9E3779B9u; }
    H.ready = 0;
    if (!H.n) return;
    uint32_t now = Q.playing ? Q.tick : roll_clock, up = 0, iv = H.iv; int out = 0; uint8_t c[4];
    om_chord_notes(om_root, om_type, c); H.bass = c[0]; H.ch_at = now;
    for (int s = 0; s < 3; s++) up |= 1u << (harp_note(s) % 12);
    for (int i = 0; i < H.nsnd; i++) out |= !((up >> (H.snd[i] % 12)) & 1u);
    if (H.again) for (int i = 0; i < H.again; i++) if (!((up >> (H.snd[i] % 12)) & 1u)) H.again = 0;
    if (!out) return;
    int late = now - H.on_at < iv / 2u;
    if (late && Q.recording && Q.rec_trk == 1) for (int i = 0; i < SEQ_HELD; i++) for (int j = 0; j < H.nsnd; j++) if (Q.held[i].note == H.snd[j]) Q.held[i].on = 0;   /* (not in the take) */
    harp_quiet();
    if (!late) return;
    H.grid = H.org + (H.on_at - H.org) / iv * iv; H.at = now - 1u;
    if (!om[OMV_HLOCK] && H.go && H.step) H.step--;
}
__attribute__((noinline)) COLD static void harp_next(void)    /* (in the audio block, while the window is on) */
{
    harp_hit h; H.nwalk = H.walk; H.iv = HARP_TICKS[om[OMV_HRATE]];
    harp_pick(om, H.key, H.n, (H.grid - H.org) / H.iv, H.step, H.seed, &H.nwalk, &h);
    H.nx = 0; H.twice = h.twice; H.go = h.go; H.slide = h.slide;
    for (int i = 0; i < h.n; i++) { int x = harp_note(h.s[i]), was = 0; for (int j = 0; j < H.nx; j++) was |= H.nxt[j] == x; if (!was) H.nxt[H.nx++] = (uint8_t)x; }
    int v = H.vel * h.vel / 100; H.nvel = (uint8_t)(v < 1 ? 1 : v); H.ready = 1;
    if (H.join) H.nx = H.go = H.join = 0;                     /* (a key a little late: its place has struck already, never twice: the new run starts at the next) */
}
/* a slide (SLIDE, GLIDE): the voices sounding go to the notes x, nothing struck. 0: they cannot (not HALO's DX7 in POLY, another number of notes): struck */
__attribute__((noinline)) COLD static int harp_link(const uint8_t *x, int n, int vel)
{
    gb_owner o = GB_OWNER(OWN_ARP, 1); uint8_t from[4], rec = 0;
    if (n != H.nsnd) return 0;
    for (int i = 0; i < n; i++) if (x[i] == H.snd[i] || !halo_slide(o, H.snd[i], x[i], (float)H.iv * (float)om[OMV_HGLIDE] * 0.01f)) { if (!i) return 0; play_off(o, 1, H.snd[i]); play_on(o, 1, x[i], (float)vel * (1.0f / 127.0f)); }
    memcpy(from, H.snd, 4);
    for (int i = 0; i < n; i++) {
        out_note(o, 1, x[i], vel, 1); out_note(o, 1, from[i], 0, 0); H.snd[i] = x[i];
        Q.rec_free = 1; if ((H.rec >> i) & 1u) { Q.rec_slide = 1; rec_key(1, from[i], 0, 0, 0, 0); Q.rec_slide = 0; }
        if (rec_key(1, x[i], vel, 1, 0, 0)) rec |= (uint8_t)(1u << i);
        Q.rec_free = 0;
    }
    H.rec = rec;
    return 1;
}
COLD static int om_on(void) { return om[OMV_MODE] && om_has ? om[om_omni() ? OMV_ACID : SPV_ACID] : 0; }   /* ACID goes with HALO's chord (AF_*) */
COLD static uint32_t riff_chord(int *bass)                    /* OMNI's chord as it is heard: its pitch classes (0: none), its bass */
{
    if (!om_omni() || !om_has) return 0;
    uint32_t m = 0; for (int s = 0; s < 3; s++) m |= 1u << (harp_note(s) % 12);
    *bass = om_out(om_root); return m;
}
COLD static void riff_at(uint32_t pos, uint32_t step, int *walk, const uint8_t *held, int n, const arp_cfg *c, riff_hit *h) { int b = 0, f = om_on(); uint32_t m = om_omni() && f == AF_ROOT ? 0 : riff_chord(&b); riff_pick(c, rf, held, n, harm[2].scale, harm[2].root, m, b, pos, step, walk, f ? om_sh : 0, h); }   /* (ROOT: NOTES over the key, moved with the chord) */
__attribute__((noinline)) COLD static void riff_next(void)    /* (in the audio block, while the window is on) */
{
    riff_hit h; int late = 0; uint32_t iv = HARP_TICKS[arpc[2].rate]; F.iv = (uint16_t)iv;
    if (F.fresh) {                                            /* the first key: now if stopped, on the grid if playing (a little late: at once) */
        uint32_t now = F.at, next = F.grid, last = next - iv; int over = F.over && next - now <= iv; F.org = Q.playing ? 0 : now;
        if (over && !Q.playing) F.org = now - last > iv / 3u ? next : last;   /* (HOLD, another key: the run goes on in time, whenever the key falls) */
        if ((int32_t)(F.org - now) > 0) F.grid = F.org; else { F.grid = F.org + (now - F.org) / iv * iv; if (now - F.grid > iv / 3u) F.grid += iv; }
        F.at = F.grid + (((F.grid - F.org) / iv) & 1u ? iv / 2u * arpc[2].swing / 100u : 0u); if (F.at == now) F.at--;
        F.step = 0; F.walk = 0; F.again = F.fresh = 0;
        late = over && (int32_t)(now - F.at) > 0 && (int32_t)(F.off_at - last) > 0 && now - last < iv;
    }
    F.nwalk = F.walk;
    riff_at((F.grid - F.org) / F.iv, F.step, &F.nwalk, F.note, F.n, &arpc[2], &h);
    F.nx = h.on ? h.note : 0; F.slide = h.slide; F.twice = h.twice; F.go = h.go; F.first = h.first;
    F.nvel = (uint8_t)(h.acc ? 127 : F.vel > 104 ? 104 : F.vel < 1 ? 1 : F.vel); F.ready = 1;   /* (127: the 303's accent) */
    if (late) F.nx = F.go = 0;                                /* (a key a little late: its place has struck already, never twice: the new run starts at the next) */
}
COLD static void om_map(int8_t *sh, int root, int type)        /* ACID over this chord: how far each pitch class goes */
{
    int o = om_omni(), k = harm[1].root, sc = om_scale(o), up = (om_out(root) - k + 12) % 12;
    for (int i = 0; i < 12; i++) {
        int rel = (i - k + 12) % 12;
        if (!o) sh[i] = (int8_t)omni_shift(sc, k, om_out(root), i);
        else if (om[OMV_ACID] == AF_FOLLOW) sh[i] = (int8_t)omni_bass(type, (i - om_out(root) + 12) % 12);
        else { int t = omni_over(sc, om_minor(1), (root - k + 12) % 12, type, rel); sh[i] = (int8_t)((up > 6 ? up - 12 : up) + t + omni_bass(type, t % 12) - rel); }
    }
}
/* the chord to come, when it is known: AUTO's, or the one HALO's clip has next, its notes d ticks after the one at t0. 1: there is one (ty -1: not one of OMNI's) */
typedef struct { int r, ty, d, t0; uint32_t at, iv, now; } om_nxt;
COLD static int om_next(om_nxt *x)
{
    if (au.on == 1) { om_chord(omni_at(omni_step(au.pos, om[OMV_LOOP])), &x->r, &x->ty); x->r = (om_tonic() + x->r) % 12; x->at = au.at; x->iv = om_iv(); return 1; }
    const seq_track *k = &Q.t[1]; const seq_pat *a = &k->pat[k->cur]; enum { HALF = SEQ_TPS / 2 };
    if (lo_n || !cq.on || !Q.playing) return 0;
    uint32_t up = 0; int len = a->steps * SEQ_TPS, d = len - HALF, r = -1;
    x->now = seq_local(&Q, 1, cq.tick); x->t0 = (int)((x->now - k->origin) % (uint32_t)len);
    for (int i = 0; i < 2 * a->n; i++) {                      /* its bass, the nearest ahead; then the notes over it */
        const seq_ev *e = &a->ev[i < a->n ? i : i - a->n]; int n = e->note - harm[1].transpose, w = (e->tick + len - x->t0) % len;
        if (e->tick >= len) continue;
        if (i < a->n) { if (n >= 36 && n < 48 && w > HALF && w < d) { d = w; r = n % 12; } }
        else if (n >= 54 && n < 66 && w > d - HALF && w < d + HALF) up |= 1u << (n % 12);
    }
    if (r < 0) return 0;
    x->r = r; x->ty = omni_find(r, up); x->d = d; x->iv = (uint32_t)d * SEQ_BAR / seq_local(&Q, 1, SEQ_BAR); x->at = cq.tick + x->iv;
    return 1;
}
COLD static void om_ahead(void)                               /* ACID over the chord to come */
{
    om_nxt x; nx.on = 0;
    if (!om_omni() || !om[OMV_ACID] || !om_has || !Q.playing || !om_next(&x) || x.ty < 0) return;
    om_map(nx.sh, x.r, x.ty); nx.at = x.at; nx.on = 1;
}
COLD static void om_hold(void)                                /* (each pass of the keys) ACID's notes held over a change of chord: on to their place in the new one, not struck again */
{
    uint32_t now = seq_local(&Q, 2, Q.tick); const seq_track *k = &Q.t[2]; const gb_track *e = &S.trk[2]; int go = 0;
    if (nx.on && (int32_t)(Q.tick + SEQ_TPS / 2u - 1u - nx.at) >= 0) { if ((int32_t)(Q.tick - nx.at) > SEQ_TPS) nx.on = 0; return; }   /* (the change is about to come; it has not) */
    for (int i = 0; i < ac_n; i++) {
        int m = ac[i].n + om_sh[ac[i].n % 12], was = ac[i].m; gb_owner o = ac[i].o;
        if ((unsigned)m > 127u) m = ac[i].n;
        if (m != was) {                                       /* (the clip's, RIFF's about to end: left alone) */
            int j = 0, left = SEQ_TPS;
            if (o == GB_OWNER(OWN_SEQ, 2)) { while (j < 16 && !(k->sounding[j].on && k->sounding[j].note == ac[i].n)) j++; left = j < 16 ? (int)(k->sounding[j].end - now) : 0; }
            else if (o == GB_OWNER(OWN_ARP, 2)) left = (int)(F.off_at - (Q.playing ? Q.tick : roll_clock));
            if (left < SEQ_TPS / 4) m = was;
        }
        if (m == was && !go) continue;
        int on = 0; for (int j = 0; j < e->mono_n; j++) on |= e->mono_own[j] == o && e->mono_note[j] == was;
        for (int j = 0; j < GB_NVOICE; j++) on |= S.v[j].state == V_ON && S.v[j].track == 2 && S.v[j].owner == o && S.v[j].note == was;
        if (!on) continue;                                    /* (ended without its key: MIDI's panic, a sound changed) */
        go = 1; ac[i].m = (uint8_t)m;                         /* (those after it again too: the last one stays the one heard) */
        snd_slide(&S, 2, 1); snd_note_on(&S, o, 2, m, (float)ac[i].v * (1.0f / 127.0f)); snd_slide(&S, 2, 0);
        if (m != was) { out_note(o, 2, m, ac[i].v > 127 ? 127 : ac[i].v, 1); ac_end(o, was); }
    }
}
COLD static void om_changed(void)                             /* the root, the settings: how ACID's sequence follows; the white keys to land on */
{
    H.ready = 0; F.ready = 0;
    int on = om_on(), n = 0;
    if (on) om_map(om_sh, om_root, om_type); else memset(om_sh, 0, sizeof om_sh);
    om_ahead();
    om_marks = 0;
    if (!om_omni()) return;
    for (int w = 0; w < 16; w++) if (omni_string(om_root, om_type, 53 + white_key[w], OMNI_FM1, 0) % 12 == om_root) { om_marks |= (uint16_t)(1u << w); n++; }
    if (!n) om_marks = 0x9249;                                /* (the root: or, a chord that leaves it to the bass, each octave's lowest note) */
}
_Static_assert(OG_LEGS == GB_NWAY && OG_FULL == GB_WAY_FULL, "GLISS's legs");
static int in4(const uint8_t *c, int n) { for (int i = 0; i < 4; i++) if (c[i] == n) return 1; return 0; }
/* the GLISS HALO's clip has at its step st (its motion: a value holds up to the next point), in place of yours while its chords play */
static const uint8_t GL_MAX[5] = { OG_N - 1, GR_N - 1, 3, 8, 2 };
COLD static int om_gl_step(uint32_t local) { return (int)((local + SEQ_TPS / 2u) / SEQ_TPS % Q.t[1].pat[Q.t[1].cur].steps); }   /* (a chord a little early: its step's) */
COLD static void om_gl_hold(int st)
{
    const seq_pat *p = &Q.t[1].pat[Q.t[1].cur]; gl_mine();
    if (!gl_has) return;
    memcpy(gl_own, om + OMV_GLISS, sizeof gl_own); gl_in = 1;
    for (int i = 0; i < 5; i++) { int v = mo_is_off(1, SEQ_LK_GLISS + i) ? -1 : seq_move_get(p, st, SEQ_LK_GLISS + i, 0); if (v >= 0) om[OMV_GLISS + i] = v > GL_MAX[i] ? GL_MAX[i] : (uint8_t)v; }
}
/* recorded: a chord takes with it the GLISS it is played with (points only where it differs from what the clip has there; the chords after
 * it keep theirs: om_rec_over) */
static uint8_t gl_was[5]; static int16_t gl_wst = -1;
COLD static int om_gl_put(int st, int i, int was, int v)
{
    uint8_t b = Q.batch, bd = Q.batch_done; Q.batch = 1; Q.batch_done = 0xFF;   /* (the take's own undo) */
    int ok = seq_move_put(&Q, 1, st, SEQ_LK_GLISS + i, was, v, -1); Q.batch = b; Q.batch_done = bd; return ok;
}
COLD static void om_gl_first(int st)
{
    const seq_pat *p = &Q.t[1].pat[Q.t[1].cur]; int any = om[OMV_GLISS] != OG_OFF, full = 0; gl_wst = -1;
    if (!om_omni()) return;
    for (int i = 0; i < 5; i++) any |= seq_move_get(p, st, SEQ_LK_GLISS + i, 0) >= 0;
    if (!any) return;
    gl_wst = (int16_t)st;
    for (int i = 0; i < 5; i++) {
        int n, v = om[OMV_GLISS + i], h = seq_move_get(p, st, SEQ_LK_GLISS + i, &n); gl_was[i] = (uint8_t)(n ? h : v);
        full |= !om_gl_put(n ? st : 0, i, -1, v);
    }
    if (full) say_bad("MOTION: LOCKS FULL");
}
COLD static uint32_t rec_local(uint32_t lat)                  /* where what is heard now is, in HALO's clip */
{
    const seq_track *k = &Q.t[1]; uint32_t len = k->pat[k->cur].steps * SEQ_TPS, l = (uint32_t)((float)lat * Q.bpm * 4.0f * (float)SEQ_TPS / (60.0f * rate_hz) + 0.5f);
    return (seq_local(&Q, 1, Q.tick > l ? Q.tick - l : 0) - k->origin + 64u * len) % len;
}
COLD static void om_gl_write(uint32_t lat) { gl_mine(); om_gl_first(om_gl_step(rec_local(lat))); }
/* the way of the note i from the chord was to now (omni_gliss), as the sound plays it (gb_slide). Its legs RATE long; iv: all of it
 * shorter than that (a chord never reached is not that chord), 3/4 of RATE, 1/2, 3/8..; there in left ticks, or (0) from now on, ending
 * on the grid's lines (playing: the leg's, a beat's at most), the nearest to the key. The ticks it takes */
COLD static uint32_t om_gl_way(int i, const uint8_t *was, const uint8_t *now, int link, int left, uint32_t iv, omni_path *p, gb_slide *g)
{
    omni_gliss(om, i, was, now, om_scale(1), om_out(harm[1].root), link, p);
    uint32_t q0 = GLISS_TICKS[om[OMV_GRATE]], q = q0, h = (uint32_t)omni_gliss_half(om, p); int start = 0;
    if (iv) for (int x = 1; x < 16 && q * h / 2u >= iv; x++) q = (x & 1 ? q0 * 3u / 4u : q0 / 2u) >> (x >> 1);
    if (q < 8u) q = 8u;
    uint32_t all = q * h / 2u;
    if (left) { if ((int)all > left + 8) { q = q * (uint32_t)left / all; all = (uint32_t)left; } start = left - (int)all; }
    else if (Q.playing) { int e = (int)(q < 4u * SEQ_TPS ? q : 4u * SEQ_TPS), at = (int)(gl.tick % (uint32_t)e); start = (at > e / 2 ? e - at : -at) - (int)(Q.tick - gl.tick); }
    float bl = 60.0f * GB_SR / ((float)GB_BLOCK * 4.0f * (float)SEQ_TPS * Q.bpm);   /* (blocks a tick) */
    start += p->lead * (int)q / 2;                            /* (already begun: the first leg shorter) */
    g->wait = start > 0 ? (float)start * bl : 0.0f; g->first = (float)(start < 0 ? (int)q + start : (int)q) * bl; g->leg = (float)q * bl; g->way = p->way; g->n = p->n;
    return all;
}
/* the chord sounding goes into the chord c: from now on, or (left) its way only, to be there in left ticks; pre: that way is made already */
COLD static int om_gl_link(gb_owner o, const uint8_t *c, int pre, int left, uint32_t iv)
{
    omni_path p[4]; gb_slide g[4]; uint8_t from[4];
    for (int i = 0; i < 4; i++) { om_gl_way(i, gl.now, c, 1, left, iv, &p[i], &g[i]); from[i] = p[i].from; }
    return snd_link(&S, o, 1, from, left ? 0 : c, pre ? 0 : g);
}
COLD static int om_gl_chord(const uint8_t *c, int m, int clip)   /* the chord c, about to sound. 1: it is the last one's voices, gone on: nothing to strike */
{
    gb_owner o = clip ? GB_OWNER(OWN_SEQ, 1) : GB_OWN_LOW; int same = gl.n && !memcmp(gl.now, c, 4), pre = gl.pre && !memcmp(gl.nx, c, 4), r = 0;
    gl.iv = clip && gl.n ? Q.tick - gl.tick : 0; gl.tick = Q.tick; gl.due = gl.pre = 0;
    if (m != 4) { gl.n = 0; return 0; }
    gl.again = (uint8_t)same;
    if (same) return 0;                                       /* (the same one again: struck) */
    if (gl.n && om_linked() && (!om[OMV_GMODE] || (clip ? pre : gl.tie)) && (clip || !arp_on(1))) r = om_gl_link(o, c, pre, 0, clip ? gl.iv : om_iv());   /* (LEGATO: the chord before still held; the clip's: its notes go on up to this one, om_gl_next) */
    memcpy(gl.was, gl.now, 4); memcpy(gl.now, c, 4); gl.n = gl.n ? 2 : 1;
    return r;
}
COLD static void om_gl_note(gb_owner o, int n)                /* its note n, just struck (MODE STRIKE) */
{
    int i = 0; omni_path p; gb_slide g;
    if (!om[OMV_GLISS] || !om[OMV_GMODE] || !om_omni() || !gl.n) return;
    while (i < 4 && gl.now[i] != n) i++;
    if (i == 4) return;
    om_gl_way(i, gl.n > 1 && !gl.again ? gl.was : 0, gl.now, 0, 0, o != GB_OWN_LOW ? gl.iv : om_iv(), &p, &g); snd_gliss(&S, o, 1, n, p.from, &g);
}
/* the next chord is known (AUTO's, the clip's): when the way to it begins, to be there on its tick */
COLD static void om_gl_next(void)
{
    om_nxt x; omni_path p; gb_slide g; om_ahead();
    if (gl.pre) return;
    gl.due = 0; gl.step = -1;
    if (!gl.n || arp_on(1)) return;
    if (au.on == 1 && !om_linked()) return;
    if (!om_next(&x)) return;
    if (au.on != 1) {
        const seq_track *k = &Q.t[1];
        gl.step = (int16_t)om_gl_step((uint32_t)(x.t0 + x.d)); om_gl_hold(gl.step);   /* (the way there: the next chord's own GLISS) */
        if (!om_linked()) goto back;
        if (om[OMV_GMODE]) { int j = 15; while (j >= 0 && !(k->sounding[j].on && k->sounding[j].note == gl.now[0] && k->sounding[j].end - x.now + SEQ_TPS / 8u >= (uint32_t)x.d)) j--; if (j < 0) goto back; }   /* (LEGATO: let go before it) */
    }
    if (x.ty >= 0 && om_chord_notes(x.r, x.ty, gl.nx) == 4 && memcmp(gl.nx, gl.now, 4)) { gl.at = x.at; gl.go = x.at - om_gl_way(0, gl.now, gl.nx, 1, 0, x.iv, &p, &g); gl.iv = x.iv; gl.due = 1; }
back:
    if (gl.step >= 0) om_gl_hold(gl.here);
}
COLD static void om_gl_back(void)                             /* on its way to a chord that will not come: back to its own */
{
    gb_slide g[4]; uint8_t w[4]; if (!gl.pre) return;
    gl.pre = 0; for (int i = 0; i < 4; i++) { w[i] = gl.now[i] | OG_FULL; g[i] = (gb_slide){ 0.0f, 80.0f, 80.0f, &w[i], 1 }; }
    snd_link(&S, GB_OWN_LOW, 1, gl.now, 0, g);
}
COLD static void om_gl_pre(uint32_t now)
{
    int left = (int)(gl.at - now); gl.due = 0;
    if (gl.step >= 0) om_gl_hold(gl.step);
    if (left > 0) gl.pre = (uint8_t)om_gl_link(au.on ? GB_OWN_LOW : GB_OWNER(OWN_SEQ, 1), gl.nx, 0, left, gl.iv);
    if (gl.step >= 0) om_gl_hold(gl.here);
}
COLD static uint32_t om_iv(void);
COLD static float sm_room(void)                               /* the ms a strum has: up to the rhythm's next place, AUTO's next chord, the end of the clip's */
{
    uint32_t iv = om[OMV_SRHY] ? STRUM_TICKS[om[OMV_SRATE]] : sm.key == ST_SM ? om_iv() : 0u;
    if (!iv && sm.key == ST_CLIP) {
        const seq_track *k = &Q.t[1]; uint32_t now = seq_local(&Q, 1, Q.tick), one = seq_local(&Q, 1, SEQ_BAR);
        for (int j = 0; j < 16; j++) if (k->sounding[j].on && k->sounding[j].note == sm.n[0] && k->sounding[j].end - now < SEQ_MAXSTEPS * SEQ_TPS) iv = (k->sounding[j].end - now) * SEQ_BAR / (one ? one : 1u);
    }
    return iv ? 0.9f * (float)iv * 60000.0f / (Q.bpm * 4.0f * (float)SEQ_TPS) : 1e6f;
}
/* STRUM: the strings of the chord sounding struck now (re: again; the ones on their way by GLISS go on). how: strum_place's */
COLD static void sm_strike(uint32_t turn, int how, int re)
{
    gb_owner o = sm.key == ST_CLIP ? GB_OWNER(OWN_SEQ, 1) : GB_OWN_LOW; uint8_t n[ST_MAX]; float when[ST_MAX], vel[ST_MAX]; int k = 0;
    for (int i = 0; i < sm.nn; i++) {
        int on = sm.first && sm.link && in4(gl.now, sm.n[i]);
        if (re) for (int j = 0; j < GB_NVOICE; j++) { const gb_voice *v = &S.v[j]; on |= v->state == V_ON && v->track == 1 && v->owner == o && v->note == sm.n[i] && v->pitch != (float)v->note; }
        if (!on) n[k++] = sm.n[i];
    }
    if (!k) return;
    float t = strum_ms(om[OMV_STIME], Q.bpm), room = sm_room();
    if (t > room) t = room;                                   /* (every string heard before the next) */
    strum_pick(om, k, turn, ++sm.seed, when, vel);
    for (int i = 0; i < k; i++) {
        int q = 0; float x = (float)sm.vel * vel[i] * (how > 1 ? 1.0f : 0.72f);
        st_cancel(sm.key, n[i]);
        while (q < ST_NQ && st_q[q].on) q++;
        if (q == ST_NQ) continue;
        st_q[q].on = 1; st_q[q].re = (uint8_t)re; st_q[q].key = sm.key; st_q[q].note = n[i]; st_q[q].trk = 1; st_q[q].vel = (uint8_t)(x < 1.0f ? 1.0f : x);
        st_q[q].at = st_clock + (uint32_t)(when[i] * t * (GB_SR * 0.001f));
    }
    sm.first = 0;
}
COLD static uint32_t sm_after(uint32_t now)                   /* the rhythm's next place, not one a chord a little early is meant for */
{
    uint32_t iv = STRUM_TICKS[om[OMV_SRATE]], x = sm.org + ((now - sm.org) / iv + 1u) * iv;
    return x - now < iv / 3u ? x + iv : x;
}
COLD static void sm_clear(void)
{
    if (sm.key == ST_CLIP) for (int i = 0; i < sm.nn; i++) if (sm.n[i] > sm.top) play_off(GB_OWNER(OWN_SEQ, 1), 1, sm.n[i]);
    for (int i = 0; i < sm.nn; i++) st_cancel(sm.key, sm.n[i]);
    sm.nn = 0;
}
/* the chord's strings n, struck from now on; timed: by AUTO or the clip, on its beat: a rhythm that rests there waits; link: GLISS has its four notes there already */
COLD static void sm_start(int key, const uint8_t *n, int nn, int vel, int timed, int link)
{
    uint32_t now = Q.playing ? Q.tick : roll_clock, iv = STRUM_TICKS[om[OMV_SRATE]];
    sm_clear(); memcpy(sm.n, n, (size_t)nn);
    sm.key = (uint8_t)key; sm.nn = (uint8_t)nn; sm.vel = (uint8_t)vel; sm.link = (uint8_t)link; sm.first = 1; sm.clk = 0; sm.top = n[nn < 4 ? nn - 1 : 3]; sm.org = Q.playing ? 0u : now;
    if (!om[OMV_SRHY]) { sm_strike(sm.turn++, 2, 0); return; }
    sm.next = sm_after(now);
    uint32_t p = (now - sm.org + iv / 2u) / iv;
    if (!timed || strum_place(om, p)) sm_strike(p, 2, 0);
}
COLD static void om_strum_next(uint32_t now)                  /* (in the audio block: roll_step) */
{
    uint32_t iv = STRUM_TICKS[om[OMV_SRATE]], at = sm.next;
    if (sm.clk || now - at > iv / 2u) {                       /* PLAY, STOP; a save under way: from its next place */
        if (sm.clk) sm.org = Q.playing ? 0u : now;
        int start = sm.clk && Q.playing && now % iv < iv / 3u;
        sm.clk = 0; sm.next = sm_after(now);
        if (!start) return;
        at = now / iv * iv;                                   /* (PLAY, a chord held: its downbeat too) */
    }
    int how = strum_place(om, (at - sm.org) / iv), again = !sm.first;
    sm.next = at + iv;
    if (how && om_strum()) sm_strike((at - sm.org) / iv, how, again);
}
COLD static int sm_strings(const uint8_t *c, uint8_t *out)    /* the chord's strings, as many as STRINGS (those out of range left out) */
{
    int k = 0;
    for (int i = 0; i < om[OMV_SSTR]; i++) { int x = strum_string(c, i); if (x < 128) out[k++] = (uint8_t)x; }
    return k;
}
/* STRUM turned on, or STRINGS turned, a chord sounding: it takes the strings it now has, the new ones struck (in a rhythm: at its next place) */
COLD static void sm_fit(void)
{
    uint8_t x[ST_MAX]; uint32_t now = Q.playing ? Q.tick : roll_clock; int o4 = lo_n && om_omni() && !lo[0].arp && lo[0].nn >= 4;
    if (!om_strum()) return;
    if (o4 && (!sm.nn || sm.key != ST_SM)) {
        sm_clear(); memcpy(sm.n, lo[0].n, lo[0].nn); sm.key = ST_SM; sm.nn = lo[0].nn; sm.top = sm.n[3]; sm.vel = (uint8_t)om_lvl(om_vel);
        sm.first = sm.link = sm.clk = 0; sm.org = Q.playing ? 0u : now; sm.next = sm_after(now);
    }
    if (sm.nn < 4 || sm.n[3] != sm.top || (lo_n && !o4)) return;   /* (the clip's: some of it let go already) */
    int n = sm_strings(sm.n, x), had = sm.nn; gb_owner o = sm.key == ST_CLIP ? GB_OWNER(OWN_SEQ, 1) : GB_OWN_LOW;
    for (int i = n; i < had; i++) { st_cancel(sm.key, sm.n[i]); play_off(o, 1, sm.n[i]); }
    memcpy(sm.n, x, (size_t)n); sm.nn = (uint8_t)n;
    if (sm.key == ST_SM) { memcpy(lo[0].n, x, (size_t)n); lo[0].nn = (uint8_t)n; }
    if (!om[OMV_SRHY]) for (int i = had; i < n; i++) play_on(o, 1, x[i], (float)sm.vel * (1.0f / 127.0f));
}
/* the chord i of OMNI's keys let go, recorded: it was alone while it lasted. The clip's chords that began under it go, the one it cut in on ends
 * there: two chords at once would be neither, for the white keys, ACID, GLISS */
COLD static void om_rec_over(int i, uint32_t lat)
{
    seq_track *k = &Q.t[1]; seq_pat *p = &k->pat[k->cur]; int len = p->steps * SEQ_TPS, now = (int)rec_local(lat), h = -1, w = 0; uint32_t mark[SEQ_PATEV / 32] = { 0 };
    for (int j = 0; j < SEQ_HELD; j++) if (Q.held[j].on && Q.held[j].note == lo[i].n[0]) h = j;
    if (h < 0) return;
    int st = (int)((Q.held[h].start - k->origin + 64u * (uint32_t)len) % (uint32_t)len);
    uint32_t dur = seq_local(&Q, 1, Q.tick) - Q.held[h].start; int l = dur >= (uint32_t)len ? len : (now - st + len) % len;
    for (int j = 0; j < p->n; j++) if (om_ev_chord(p, j)) mark[j >> 5] |= 1u << (j & 31);
    for (int j = 0; j < p->n; j++) {
        seq_ev e = p->ev[j]; int d = (e.tick - st + len) % len, back = len - d;   /* (from its start; how long before it) */
        if ((mark[j >> 5] >> (j & 31)) & 1u) {
            int near = d < SEQ_TPS / 2 || back < SEQ_TPS / 2, mine = 0; for (int q = 0; q < 4 && q < lo[i].nn; q++) mine |= lo[i].n[q] == e.note;
            if (near ? !mine : d < l - SEQ_TPS / 4) continue;
            if (!near && e.len > back) e.len = (uint16_t)back;
        }
        p->ev[w++] = e;
    }
    p->n = (uint16_t)w;
    /* its GLISS was another than the clip's: the chords after it have theirs back */
    if (gl_wst >= 0) { int e = om_gl_step((uint32_t)now); if (e != gl_wst) for (int q = 0; q < 5; q++) om_gl_put(e, q, -1, gl_was[q]); }
    gl_wst = -1;
}
COLD static void om_rec_close(void) { for (int i = 0; i < lo_n; i++) if (om_omni() && !lo[i].arp && rec_notes(1, 1)) om_rec_over(i, 0); }   /* (REC off, a chord held) */
COLD static void lo_note(int i, int on, int vel, uint32_t lat)   /* the entry i's notes, on or off */
{
    gb_owner o = GB_OWN_LOW; int nn = lo[i].nn, o4 = om_omni() ? 4 : ST_MAX, sms = on && om_strum() && !lo[i].arp, oc = om_omni() && !lo[i].arp && Q.recording && Q.rec_trk == 1 && rec_notes(1, 1);
    if (oc && on) om_gl_write(lat); else if (oc) om_rec_over(i, lat);
    for (int j = 0; j < nn; j++) {
        int n = lo[i].n[j], other = 0, late = 0;
        if (lo[i].arp) { if (on) arp_add(1, n, vel); else arp_remove(1, n); continue; }
        for (int e = 0; e < lo_n; e++) if (e != i && !lo[e].arp) for (int q = 0; q < lo[e].nn; q++) other |= lo[e].n[q] == n;
        if (other) continue;                                  /* (another key of the low part sounds it) */
        st_cancel(ST_LOW, n);                                 /* (its strum not yet heard) */
        int sr = strum[1] < 0 ? nn - 1 - j : j;
        if (on && sr && strum[1] && !ft_on && !om_omni()) {                 /* STRUM: the chord's notes one after the other, as the keys' (PITCH) */
            for (int q = 0; q < ST_NQ && !late; q++) if (!st_q[q].on) {
                st_q[q].on = 1; st_q[q].re = 0; st_q[q].key = ST_LOW; st_q[q].note = (uint8_t)n; st_q[q].trk = 1; st_q[q].vel = (uint8_t)vel;
                st_q[q].at = st_clock + (uint32_t)sr * (uint32_t)(strum[1] < 0 ? -strum[1] : strum[1]) * 53u / (uint32_t)(nn - 1); late = 1;
            }
            if (late) continue;
        }
        int held = gl.hold && in4(on ? gl.now : gl.was, n);   /* (STRUM's strings over the chord: not GLISS's) */
        if (on) {
            if (held) out_note(o, 1, n, vel, 1); else if (!sms) { play_on(o, 1, n, (float)vel * (1.0f / 127.0f)); om_gl_note(o, n); }
            if (ft_on && j < o4 && ft_n < FT_MAX) { ft_ev[ft_n].on = ft_us(); ft_ev[ft_n].note = (uint8_t)n; ft_ev[ft_n].vel = (uint8_t)vel; ft_ev[ft_n].trk = 1; ft_ev[ft_n].open = 1; ft_n++; }
        } else {
            sm_off(ST_SM, n);
            if (held) out_note(o, 1, n, 0, 0); else play_off(o, 1, n);
            if (ft_on) for (int q = ft_n - 1; q >= 0; q--) if (ft_ev[q].open && ft_ev[q].trk == 1 && ft_ev[q].note == n) { ft_ev[q].open = 0; ft_ev[q].off = ft_us(); break; }
        }
        if (j < o4) rec_key(1, n, on ? vel : 0, on, lat, 1);
    }
    if (sms) sm_start(ST_SM, lo[i].n, nn, vel, lo[i].src == OM_SRC_AUTO, gl.hold);
}
COLD static void lo_end(int i, uint32_t lat) { lo_note(i, 0, 0, lat); lo_n--; for (; i < lo_n; i++) lo[i] = lo[i + 1]; }
COLD static void lo_end_free(int all, uint32_t lat)           /* those no key holds (all: every one) */
{
    for (int i = lo_n - 1; i >= 0; i--) if (all || (om_omni() ? !om_down : !lo[i].down)) lo_end(i, lat);
}
COLD static int lo_new(int src, const uint8_t *nt, int nn, int vel, uint32_t lat)   /* a low note or a chord, sounding from now */
{
    int e = lo_n++;
    lo[e].src = (int16_t)src; lo[e].down = 1; lo[e].nn = (uint8_t)nn; lo[e].arp = (uint8_t)arp_on(1); memcpy(lo[e].n, nt, (size_t)nn);
    lo_note(e, 1, om_lvl(vel), lat);
    int min = 127; low_lastn = 0;
    for (int i = 0; i < lo_n; i++) for (int j = 0; j < lo[i].nn; j++) { low_last[low_lastn++] = lo[i].n[j]; if (lo[i].n[j] < min) min = lo[i].n[j]; }
    if (nn > 4 && om_omni()) nn = 4;                          /* (the chord; STRUM's strings over it left out) */
    for (int j = 0; j < nn; j++) last_chord[1][j] = nt[j];
    last_chord_n[1] = (uint8_t)nn; om_has = 1;
    return min;
}
COLD static void om_strings(void);
COLD static void om_label(char *b)                            /* the low part's chord, named as it sounds */
{
    int m, k = om_spell(om_omni(), &m), r = om_out(om_root);
    if (om_omni()) omni_chord_name(r, om_type, k, m, b); else omni_name(low_last, low_lastn, r, omni_note(r, k, m), b);
}
COLD static void om_say(void) { if (trk == 1 && !lay() && !om_page(sticky)) { char b[16]; om_label(b); say(b); } }
/* OMNI: the button b's chord in place of the one sounding (an arpeggio goes on in time over the change) */
COLD static void om_play(int src, int b, int rel, int type, int vel, uint32_t lat)
{
    gl_mine();                                                /* (yours: the clip's was its own chords') */
    uint8_t c[4], x[ST_MAX]; int go = lo_n && lo[0].arp && A.trk == 1 && A.n; uint32_t g = A.grid, at = A.at, st = A.step; int wk = A.walk;
    om_root = (uint8_t)((om_tonic() + rel) % 12); int m = om_chord_notes(om_root, type, c); gl.hold = (uint8_t)om_gl_chord(c, m, 0);   /* (GLISS: its voices go on, or it is struck) */
    lo_end_free(1, lat);
    om_cur = (uint8_t)b; om_rel = (uint8_t)rel; om_type = (uint8_t)type; om_vel = (uint8_t)vel;
    if (m == 4 && om_strum()) lo_new(src, x, sm_strings(c, x), vel, lat); else lo_new(src, c, m, vel, lat);
    gl.hold = 0;
    if (go && lo[0].arp) { A.grid = g; A.at = at; A.step = st; A.walk = wk; }
    om_changed(); harp_chord(); om_strings();
}
COLD static void om_again(void)                               /* the key, the bank or the button's chord changed: heard at once if it sounds */
{
    if (lo_n) { om_play(lo[0].src, om_cur, om_rel, om_type, om_vel, latency_frames()); return; }
    om_root = (uint8_t)((om_tonic() + om_rel) % 12); om_changed(); harp_chord(); om_strings();
}
/* ---- AUTO: the progression goes on by itself in time, from the chord pressed (app/harmony.h omni_step) */
COLD static uint32_t om_iv(void) { static const uint16_t T[OA_N] = { 0, SEQ_BAR / 2, SEQ_BAR, 2 * SEQ_BAR, 4 * SEQ_BAR }; return T[om[OMV_AUTO]]; }
COLD static uint32_t om_line(uint32_t now, uint32_t iv, int near)   /* the bar line (AUTO 1/2: the half bar) before now, near: nearest it */
{
    uint32_t g = iv < SEQ_BAR ? iv : SEQ_BAR;
    return !Q.playing ? now : (now + (near ? g / 2u : 0u)) / g * g;
}
COLD static uint32_t om_lat(uint32_t at)                      /* what happens now belongs to the tick at: recorded there */
{
    return Q.playing && (int32_t)(Q.tick - at) > 0 ? (uint32_t)((float)(Q.tick - at) * 60.0f * rate_hz / (Q.bpm * 4.0f * (float)SEQ_TPS)) : 0u;
}
/* REC on a clip of HALO's still empty: it takes AUTO's progression whole, from the bar of its first chord (128 steps at most);
 * the chord just pressed near that bar line is recorded on it */
COLD static void om_rec(uint32_t at)
{
    seq_track *k = &Q.t[1]; seq_pat *p = &k->pat[k->cur]; uint32_t a = seq_local(&Q, 1, at), n = seq_local(&Q, 1, om_iv() * (4u << om[OMV_LOOP])) / SEQ_TPS;
    if (!Q.recording || Q.rec_trk != 1) return;
    if (!p->n && p->steps < n) { p->steps = (uint16_t)(n > SEQ_MAXSTEPS ? SEQ_MAXSTEPS : n); k->origin = a; }   /* (the take's own undo brings its length back) */
    for (int i = 0; i < SEQ_HELD; i++) for (int j = 0; j < lo[0].nn; j++)
        if (Q.held[i].on && Q.held[i].note == lo[0].n[j] && Q.held[i].start - a + 2u * SEQ_TPS <= 4u * SEQ_TPS) Q.held[i].start = a;
}
COLD static void om_auto_from(int b)                          /* the chord b lasts its time from the bar line nearest its key */
{
    uint32_t iv = om_iv(), at = om_line(Q.playing ? Q.tick : roll_clock, iv, 1);
    au.pos = (uint8_t)omni_pos(b); au.ahead = 0; au.t = time_ticks() - 1000000u * lsb; au.at = at + iv; au.on = 1;
    om_rec(at); om_gl_next();
}
COLD static void om_auto_ahead(void)                          /* the change is in this block: ACID's note on it already goes over the new root */
{
    int r, ty; om_chord(omni_at(omni_step(au.pos, om[OMV_LOOP])), &r, &ty);
    om_root = (uint8_t)((om_tonic() + r) % 12); om_type = (uint8_t)ty; au.ahead = 1; om_changed();
}
COLD static void om_auto(uint32_t now)                        /* (in the audio block, on the sequencer's ticks: roll_step) */
{
    uint32_t iv = om_iv(), at = au.on == 1 ? au.at : om_line(now, iv, 0); int why = au.on, b = om_cur, r = om_rel, ty = om_type;
    au.on = 1;
    if (why == 2 || !iv || !lo_n) { au.on = 0; om_gl_back(); if (!om_down) lo_end_free(1, 0); return; }   /* STOP: the chord ends with the rest */
    out_seq = 1; Q.rec_free = 1;                              /* (recorded on the grid, as the arp) */
    if (why == 4) { au.on = 0; lo_end_free(1, om_lat(cq.tick)); }   /* the clip strikes its own chords (its loop just recorded, say): it leads from here (om_clip) */
    else {
        if (why == 1) { au.pos = (uint8_t)omni_step(au.pos, om[OMV_LOOP]); b = omni_at(au.pos); om_chord(b, &r, &ty); }   /* (3, PLAY: the same chord again, on the downbeat) */
        gl.tie = 1; om_play(OM_SRC_AUTO, b, r, ty, om_vel, om_lat(at)); om_rec(at);
        au.t = time_ticks(); au.ahead = 0;
        au.at = at + iv; if ((int32_t)(now - au.at) >= 0) au.at = om_line(now, iv, 0) + iv;
        om_gl_next();
    }
    Q.rec_free = 0; out_seq = 0;
}
COLD static void om_low_on(int src, const uint8_t *nt, int nn, int vel, uint32_t lat)
{
    if (nn <= 0) return;
    if (om_omni()) {
        int b = om_btn_of(src), r, ty; om_chord(b, &r, &ty);
        int same = lo_n && !om_down && b == om_cur && r == om_rel && ty == om_type && om_held();
        om_btn = 0; gl.tie = (om_down & ~om_bit(src)) != 0; om_down |= om_bit(src);                   /* (ENV, LFO used: their pages do not open) */
        if (same) {                                           /* HOLD, AUTO: the chord's button again, it stops (not the one AUTO has just come to) */
            if (au.on && (uint32_t)(time_ticks() - au.t) < 350000u * lsb) return;
            au.on = 0; lo_end_free(1, lat); return;
        }
        om_play(src, b, r, ty, vel, lat);
        if (om[OMV_AUTO]) om_auto_from(b);
    } else {
        int down = 0; for (int i = 0; i < lo_n; i++) down |= lo[i].down;
        if (!down) lo_end_free(1, lat);                       /* a low note with none down: a new one */
        for (int i = lo_n - 1; i >= 0; i--) if (lo[i].src == src) lo_end(i, lat);
        if (lo_n == OM_NLOW) lo_end(0, lat);
        om_root = (uint8_t)((lo_new(src, nt, nn, vel, lat) - harm[1].transpose + 120) % 12);
        om_changed();
    }
    om_say();
}
COLD static void om_low_off(int src)
{
    if (om_omni()) { uint32_t b = om_bit(src); if (!(om_down & b)) return; om_down &= ~b; }
    for (int i = 0; i < lo_n; i++) if (lo[i].src == src) lo[i].down = 0;
    if (!om_held()) lo_end_free(0, latency_frames());
}
/* OMNI: the chord HALO's own clip has just struck (sq_on), none played by hand: the white keys play its notes, ACID follows it */
COLD static void om_clip(void)
{
    int r = cq.bass % 12, ty = omni_find(r, cq.up);
    cq.seen = 1;
    if (ty < 0 || !om_omni() || (lo_n && !au.on) || (au.on && Q.recording && Q.rec_trk == 1 && cq.tick - au.at + om_iv() < SEQ_TPS / 2u)) return;   /* (the last: the chord AUTO has just had recorded, heard back from the clip: AUTO goes on) */
    if (au.on) au.on = 4;
    int rel = (r - om_tonic() + 12) % 12, b = 0;
    if (omni_ch(om, om_cur) != OMNI_CH(rel, ty)) { while (b < OMNI_BTN && omni_ch(om, b) != OMNI_CH(rel, ty)) b++; if (b < OMNI_BTN) om_cur = (uint8_t)b; }
    om_root = (uint8_t)r; om_rel = (uint8_t)rel; om_type = (uint8_t)ty; om_has = 1; cq.got = 1; cq.on = 1; om_changed(); harp_chord();
    uint8_t c[4]; int m = om_chord_notes(r, ty, c), all = m;
    for (int i = 0; i < m; i++) for (int j = 0; j < cq.nq; j++) if (cq.q[j][1] && cq.q[j][0] == c[i]) { all--; break; }
    { const seq_track *k = &Q.t[1]; uint32_t len = k->pat[k->cur].steps * SEQ_TPS; gl.here = (int16_t)om_gl_step((seq_local(&Q, 1, cq.tick) - k->origin) % len); om_gl_hold(gl.here); }
    int st = m == 4 && !all && om_strum();                    /* STRUM: its four notes are kept: struck by it */
    if (all && om_linked()) gl.n = 0;                         /* (its notes are not OMNI's own: struck) */
    int v = 1; for (int j = 0; j < cq.nq; j++) if (cq.q[j][1] > v && cq.q[j][0] == c[0]) v = cq.q[j][1];
    int link = om_gl_chord(c, m, 1); if (cq.nq) om_clip_out(link | st << 1);
    if (st) {
        uint8_t x[ST_MAX];
        sm_start(ST_CLIP, x, sm_strings(c, x), v, 1, link);
    } else if (Q.tick - cq.tick <= 4u) for (int i = 0; i < m; i++) om_gl_note(GB_OWNER(OWN_SEQ, 1), c[i]);   /* (GLISS: in the block that strikes it, or not at all) */
    om_gl_next();
}
COLD static void om_clip_out(int link)                        /* the clip's notes kept, to the sound; link: & 1 the chord's are there already, & 2 STRUM strikes them */
{
    gb_owner o = GB_OWNER(OWN_SEQ, 1);
    for (int i = 0; i < cq.nq; i++) {
        int n = cq.q[i][0], v = cq.q[i][1];
        if ((link & 1) && in4(v ? gl.now : gl.was, n)) out_note(o, 1, n, v > 127 ? 127 : v, v != 0); else if ((link & 2) && v && in4(gl.now, n)) continue; else if (v) play_on(o, 1, n, (float)v * (1.0f / 127.0f)); else play_off(o, 1, n);
    }
    cq.nq = 0;
}
COLD static void om_ring_step(void)                           /* (each pass of the keys) the white notes that have rung their time; what moved elsewhere */
{
    uint32_t now = time_ticks();
    for (int k = 0; k < 27; k++) if (om_end[k] && (int32_t)(now - om_end[k]) >= 0) key_off(k, latency_frames());
    for (int i = 0; i < MH; i++) if (mh[i].on && mh[i].end && (int32_t)(now - mh[i].end) >= 0) mh_end(i, latency_frames());
    if (seq_rec_done(&Q)) { rec_set(0, trk); say("REC OFF · ONE LOOP"); }   /* (PASS ONCE) */
    if (!om[OMV_MODE]) { om_hold(); return; }
    if (!Q.playing) { cq.on = nx.on = 0; if (cq.seen) cq.tick = ~0u; }   /* (PLAY: the chord on its first tick is a new one) */
    if (om_struck() && (cq.tick != Q.tick || !Q.playing)) om_clip();
    if (cq.got) { cq.got = 0; om_strings(); }
    int a = arp_on(1);
    if (lo_n && lo[0].arp != a) {                             /* the arpeggiator turned on or off: what is held goes with it */
        for (int i = 0; i < lo_n; i++) lo_note(i, 0, 0, latency_frames());
        if (om_omni() && lo[0].nn >= 4) { uint8_t x[ST_MAX]; int n = om_strum() ? sm_strings(lo[0].n, x) : 4; if (n > 4) memcpy(lo[0].n, x, (size_t)n); lo[0].nn = (uint8_t)n; }   /* (the arp has the chord; STRUM its strings) */
        for (int i = 0; i < lo_n; i++) { lo[i].arp = (uint8_t)a; lo_note(i, 1, om_lvl(om_vel), latency_frames()); }
    }
    if (om_key[0] != harm[1].root || om_key[1] != harm[1].scale || om_key[2] != (uint8_t)harm[1].transpose) {   /* KEY, SCALE, PITCH: the chord moves with them */
        om_key[0] = harm[1].root; om_key[1] = harm[1].scale; om_key[2] = (uint8_t)harm[1].transpose;
        if (om_omni()) om_again(); else om_changed();
    }
    om_hold();
}
COLD static void om_ring_room(void)                           /* one more white note: past OM_NRING ringing, the oldest ends */
{
    int n = 0, at = -1; uint32_t best = 0;
    for (int i = 0; i < 27 + MH; i++) {
        uint32_t e = i < 27 ? om_end[i] : mh[i - 27].on ? mh[i - 27].end : 0u;
        if (!e) continue;
        n++; if (at < 0 || (int32_t)(e - best) < 0) { best = e; at = i; }
    }
    if (n < OM_NRING) return;
    if (at < 27) key_off(at, latency_frames()); else mh_end(at - 27, latency_frames());
}
COLD static void om_stop(void)                                /* everything it holds, ended */
{
    harp_stop(); au.on = 0; lo_end_free(1, latency_frames()); sm_clear(); om_down = 0; om_has = 0; om_mod = 0; om_btn = 0; gl.due = gl.pre = 0; cq.seen = 1; cq.got = 0; cq.on = 0;
    for (int k = 0; k < 27; k++) if (om_end[k]) key_off(k, 0);
    for (int i = 0; i < MH; i++) if (mh[i].on && mh[i].end) mh_end(i, 0);
    om_changed();
}
COLD static void om_fresh(void)                               /* the mode as it starts (chosen, a project opened): OMNI on its first chord, SPLIT on the key's root */
{
    om_cur = 0; om_undo = 0; om_rel = (uint8_t)(omni_ch(om, 0) % 12); om_type = (uint8_t)(omni_ch(om, 0) / 12); low_lastn = 0; om_has = 0; gl.n = 0;
    om_root = (uint8_t)(om_omni() ? (om_tonic() + om_rel) % 12 : harm[1].root);
    om_key[0] = harm[1].root; om_key[1] = harm[1].scale; om_key[2] = (uint8_t)harm[1].transpose;
    if (sticky >= PG_HARP && sticky <= PG_HARP4 && !om_omni()) sticky = PG_ARP;
    int s = om[OMV_MODE] ? om[OMV_MODE] == OM_SPLIT : sticky >= PG_SPLIT;
    if (om_page(sticky) && (!pg_shown(sticky) || s != (sticky >= PG_SPLIT))) go_page(s ? PG_SPLIT : PG_OMNI);   /* (the other's page: this one's) */
    om_changed();
}
COLD static void om_set(int i, int v)
{
    if (om[i] == v) return;
    uint32_t lat = latency_frames();
    if (i == OMV_MODE) {                                      /* every note HALO's keys hold ends: they play something else from now */
        om_stop(); if (kh_trk == 1) kh_release();
        for (int k = 0; k < 27; k++) if (key_nn[k] && key_trk[k] == 1) { roll[k].on = 0; key_off(k, lat); }
        for (int j = 0; j < MH; j++) if (mh[j].on && mh[j].trk == 1) mh_end(j, lat);
        if (A.trk == 1) { arp_release(); A.n = 0; A.keys = 0; A.latched = 0; }
        om[i] = (uint8_t)v; om_fresh(); return;
    }
    uint8_t g0[5]; memcpy(g0, om + OMV_GLISS, sizeof g0);
    if (i == OMV_GLISS) omni_gliss_set(om, v);                 /* (its RATE NOTCH SPREAD MODE with it) */
    om[i] = (uint8_t)v;
    if (i >= OMV_GLISS && i < OMV_GLISS + 5) for (int j = 0; j < 5; j++) if (om[OMV_GLISS + j] != g0[j]) { gl_own[j] = om[OMV_GLISS + j]; motion(1, SEQ_LK_GLISS + j, g0[j]); }
    if (i == OMV_BANK) {                                      /* its chords; AUTO goes on through them from its next change */
        int r, ty;
        if (!au.on) { om_chord(om_cur, &r, &ty); om_rel = (uint8_t)r; om_type = (uint8_t)ty; om_again(); }
    }
    if (i == OMV_AUTO && v) { if (au.on) au.at = om_line(Q.playing ? Q.tick : roll_clock, om_iv(), 0) + om_iv(); else if (lo_n) om_auto_from(om_cur); }
    if (i == OMV_AUTO && !v) au.on = 0;
    if (i == OMV_SMODE && !v) sm_clear();
    if (i == OMV_SMODE || i == OMV_SSTR) sm_fit();
    if (i == OMV_SRHY && !v && sm.nn && sm.first) sm_strike(sm.turn++, 2, 0);   /* (a chord that waited for its place) */
    if (i == OMV_SRHY || i == OMV_SRATE) sm.next = sm_after(Q.playing ? Q.tick : roll_clock);
    om_gl_back(); om_gl_next();
    if (i == OMV_HMODE && !v) harp_stop();
    if (i == OMV_HHOLD && !v && !H.keys) harp_stop();
    if (!om_held()) lo_end_free(0, lat);
    om_changed();
}
COLD static void om_toggle(int m)                             /* the mode m, or off when it is on; said; HALO chosen, its page opened, then the one left */
{
    static int8_t back = -1; int was = om[OMV_MODE], pg = m == OM_OMNI ? PG_OMNI : PG_SPLIT, at, g = grp_at(pg, 1, &at);
    if (!was && trk == 1) back = (int8_t)(om_page(sticky) ? -1 : pg_under());
    om_set(OMV_MODE, was == m ? OM_OFF : m);
    if (om[OMV_MODE]) { grp_last[g] = (uint8_t)at; grp_last[grp_of(BTN_ARP, 1)] = 0; if (trk == 1) sticky = pg; }   /* (SEL opens on it, ARP on HARP) */
    else if (trk == 1 && om_page(sticky) && back >= 0) sticky = back;
    say(!om[OMV_MODE] ? m == OM_OMNI ? "OMNI OFF" : "SPLIT OFF" : m == OM_OMNI ? "OMNI · BLACK CHORDS · WHITE NOTES" : "SPLIT · BASS LEFT · MELODY RIGHT");
}
COLD static void select_track(int t);
COLD static void om_call(int m)                               /* SEL held + OCT+ or OCT-: from another track, HALO and its keyboard (on already: left on), its page open */
{
    int t = trk; if (t != 1) { go_page(grp_page(grp_of(BTN_SEL, t))); select_track(1); }
    if (t == 1 || om[OMV_MODE] != m) om_toggle(m);
    if (t != 1) go_page(m == OM_OMNI ? PG_OMNI : PG_SPLIT);
}
/* a controller's pads, notes 120-127 of the
 * pads' channel: OMNI, SPLIT (again: off), HOLD, then in OMNI the MINOR and the 7TH while held, in SPLIT DROP and EPIC;
 * AUTO or FOLLOW, the ARP, ACID FOLLOW. The screen says what changed */
COLD static void om_pad_fn(int f, int on)
{
    static uint8_t auto_last = OA_1, arp_last = AM_UP, harp_last = AM_UP, both = 1;   /* both: which the pad ARP brings back, OMNI's HARP (1), the chord's (2) */
    int m = om[OMV_MODE], o = m == OM_OMNI; char b[24], *p;
    if (o && (f == 3 || f == 4)) { if (on) { om_mod |= (uint8_t)(f - 2); say(om_mod == 3 ? "MINOR 7TH" : f == 3 ? "MINOR" : "7TH"); } else om_mod &= (uint8_t)~(f - 2); return; }
    if (!on) return;
    if (f < 2) { om_toggle(f ? OM_SPLIT : OM_OMNI); return; }
    if (f == 6 && o) {                                        /* OMNI: off, or back as they were (at first the white keys' HARP) */
        int was = (harp_on() ? 1 : 0) | (arp_on(1) ? 2 : 0);
        if (was) both = (uint8_t)was;
        if (was & 1) harp_last = om[OMV_HMODE];
        if (was & 2) arp_last = arpc[1].mode;
        if (both & 1) om_set(OMV_HMODE, was ? AM_OFF : harp_last);
        if (both & 2) arpc[1].mode = was ? AM_OFF : arp_last;
        p = put_s(b, both & 1 ? "HARP " : "ARP "); p = put_s(p, was ? "OFF" : harp_mode(both & 1 ? harp_last : arp_last)); *p = 0; say(b); return;
    }
    if (f == 6) {                                             /* (its last MODE; what is held goes with it: om_ring_step) */
        if (arp_on(1)) { arp_last = arpc[1].mode; arpc[1].mode = AM_OFF; } else arpc[1].mode = arp_last;
        p = put_s(b, "ARP "); p = put_s(p, ARP_MODE[arpc[1].mode]); *p = 0; say(b); return;
    }
    if (!m) { say("OMNI OR SPLIT FIRST"); return; }
    if (f == 2) { int i = o ? OMV_HOLD : SPV_HOLD; om_set(i, !om[i]); say(om[i] ? "HOLD ON" : "HOLD OFF"); }
    if (f == 3) { om_set(SPV_DROP, (om[SPV_DROP] + 1) & 3); p = put_s(b, "DROP "); p = put_i(p, -om[SPV_DROP]); *p = 0; say(b); }
    if (f == 4) { om_set(SPV_EPIC, !om[SPV_EPIC]); say(om[SPV_EPIC] ? "EPIC ON" : "EPIC OFF"); }
    if (f == 5 && o) { if (om[OMV_AUTO]) auto_last = om[OMV_AUTO]; om_set(OMV_AUTO, om[OMV_AUTO] ? OA_OFF : auto_last); p = put_s(b, "AUTO "); p = put_s(p, OM_AN[om[OMV_AUTO]]); *p = 0; say(b); }
    if (f == 5 && !o) { om_set(SPV_FOLLOW, (om[SPV_FOLLOW] + 1) % OF_N); p = put_s(b, "FOLLOW "); p = put_s(p, OM_FN[om[SPV_FOLLOW]]); *p = 0; say(b); }
    if (f == 7) { int i = o ? OMV_ACID : SPV_ACID; om_set(i, !om[i]); say(om[i] ? "ACID FOLLOW" : "ACID FREE"); }
}
COLD static int om_point_set(int n, int pt)                   /* SEL held + a key, on SPLIT: the right hand starts there */
{
    if (!lay_on(BTN_SEL) || trk != 1 || om[OMV_MODE] != OM_SPLIT) return 0;
    layer_used = 1; om_set(pt, clampi(n, pt == SPV_POINT ? 54 : 24, pt == SPV_POINT ? 78 : 108));
    char b[24], *p = put_s(b, pt == SPV_POINT ? "SPLIT AT " : "MIDI SPLIT AT "); note_name(p, 1, om[pt]); say(b);
    return 1;
}
/* the pages: what each KNOB sets (an OMV_, SPV_ byte; OK_ROOT, OK_TYPE the chord button last played, OK_COPY the bank into USER) */
enum { OK_ROOT = 200, OK_TYPE, OK_COPY };
static const uint8_t OM_KNOB[8][4] = { { OMV_MODE, OMV_BANK, OMV_AUTO, OMV_GLISS }, { OMV_SUS, OMV_RING, OMV_LEVEL, OMV_ACID }, { OK_ROOT, OK_TYPE, OMV_LOOP, OK_COPY }, { OMV_GMODE, OMV_GRATE, OMV_GNOTCH, OMV_GSPRD },
                                       { OMV_SMODE, OMV_STIME, OMV_SCURVE, OMV_SSTR }, { OMV_SRHY, OMV_SRATE, OMV_SVEL, OMV_SHUM },
                                       { OMV_MODE, SPV_HOLD, SPV_POINT, SPV_FOLLOW }, { SPV_DROP, SPV_EPIC, SPV_LEVEL, SPV_ACID } };
COLD static void om_turn(int pg, int kn, int d, int da)
{
    int i = OM_KNOB[pg - PG_OMNI][kn], v = i < OMNI_BYTES ? om[i] : 0;
    switch (i) {
    case OMV_MODE: {
        int m = pg == PG_OMNI ? OM_OMNI : OM_SPLIT;
        if (m == OM_OMNI && v == m) {                         /* OMNI on: GROUP, each on the bank it was left on (off: SEL held + OCT+) */
            static uint8_t last[16]; int at, g = omni_group_of(om[OMV_BANK], &at), to = clampi(g + d, 0, omni_groups() - 1);
            if (to != g) { last[g & 15] = (uint8_t)at; om_set(OMV_BANK, omni_group_bank(to, last[to & 15])); }
        } else if (d > 0) om_set(i, m); else if (v == m) om_set(i, OM_OFF); break; }
    case OMV_BANK: { int at, g = omni_group_of(v, &at); om_set(i, omni_group_bank(g, clampi(at + d, 0, omni_group_size(g) - 1))); break; }   /* (in its group) */
    case OMV_AUTO: v = clampi((v ? v + 1 : om[OMV_HOLD]) + d, 0, OA_N);   /* (how long a chord lasts, let go: OFF, HOLD, then the next one by itself) */
        if (v > 1) om_set(i, v - 1);
        om_set(OMV_HOLD, v == 1);
        if (v < 2) om_set(i, OA_OFF);
        break;
    case OMV_LOOP: case OMV_ACID: om_set(i, clampi(v + d, 0, 2)); break;
    case OMV_GLISS: om_set(i, clampi(v + d, 0, OG_N - 1)); break;
    case OMV_GRATE: case OMV_GNOTCH: case OMV_GSPRD: case OMV_GMODE: { static const uint8_t M[4] = { GR_N - 1, 3, 8, 2 }; if (!om[OMV_GLISS]) om_set(OMV_GLISS, OG_SLIDE); om_set(i, clampi(v + d, 0, M[i - OMV_GRATE])); break; }   /* (OFF: on again, as HALO's ADSR) */
    case OMV_SMODE: om_set(i, clampi(v + d, 0, SM_N - 1)); break;
    case OMV_STIME: case OMV_SCURVE: case OMV_SSTR: case OMV_SRHY: case OMV_SRATE: case OMV_SVEL: case OMV_SHUM: {
        static const uint8_t M[7] = { ST_TN - 1, 200, ST_MAX, ST_YN - 1, ST_RN - 1, 200, 100 };
        if (!om[OMV_SMODE]) om_set(OMV_SMODE, SM_UP);         /* (OFF: on, as GLISS) */
        om_set(i, clampi(v + (M[i - OMV_STIME] >= 100 ? 2 * da : d), i == OMV_SSTR ? 4 : 0, M[i - OMV_STIME])); break; }
    case SPV_FOLLOW: om_set(i, clampi(v + d, 0, OF_N - 1)); break;
    case SPV_DROP: om_set(i, clampi(v + d, 0, 3)); break;
    case OMV_SUS: om_set(i, clampi(v + 2 * da, 0, 100)); break;
    case OMV_LEVEL: case SPV_LEVEL: om_set(i, clampi(v + 2 * da, 1, 100)); break;
    case SPV_POINT: v = clampi(v + d, 54, 78); om_set(i, v); om_set(SPV_XPOINT, v); break;   /* (both keyboards; SEL held + a key: that one's) */
    case OK_ROOT: case OK_TYPE: {                             /* the chord button last played, on USER alone: the other banks are fixed */
        if (om[OMV_BANK] != omni_user()) { say("FIXED BANK · KNOB 4 COPIES IT"); break; }
        uint8_t *q = &om[OMV_PADS + om_cur]; int r = *q % 12, t = *q / 12;
        if (i == OK_ROOT) r = (r + d + 24) % 12; else t = clampi(t + d, 0, OC_N - 1);
        if (*q == OMNI_CH(r, t)) break;
        *q = OMNI_CH(r, t); om_undo = 0;
        om_rel = (uint8_t)r; om_type = (uint8_t)t; om_again(); break; }
    case OK_COPY:                                             /* right: the bank into USER; left, before USER is changed: as it was (the same chords: nothing struck again) */
        if (d > 0 && om[OMV_BANK] != omni_user()) {
            char b[32], *p = put_s(b, omni_bank_name(om[OMV_BANK])); p = put_s(p, " COPIED TO USER"); *p = 0;
            memcpy(om_kept, om, sizeof om_kept); omni_copy(om); om_undo = 1; say(b);
        } else if (d < 0 && om_undo && om[OMV_BANK] == omni_user()) {
            memcpy(om + OMV_PADS, om_kept + OMV_PADS, OMNI_BTN); om[OMV_UBASE] = om_kept[OMV_UBASE]; om[OMV_BANK] = om_kept[OMV_BANK]; om_undo = 0; say("USER AS BEFORE");
        }
        break;
    default: om_set(i, d > 0); break;                         /* (ON, OFF) */
    }
}
COLD static void om_view(ui_view *v, int pg)
{
    static const char *const LB[OMV_PADS] = { 0, "HOLD", "POINT", 0, "FOLLOW", "DROP", "EPIC", "LEVEL", "ACID", "HOLD", "SUS", "STRING", "LEVEL", "ACID", "BANK", "AUTO", "LOOP", [OMV_GLISS] = "GLISS", "RATE", "NOTCH", "SPREAD", "MODE",
                                               "MODE", "TIME", "CURVE", "STRINGS", "RHYTHM", "RATE", "VELO", "HUMAN" };
    static const char *const LP[3] = { "4", "8", "16" };
    int o = pg < PG_SPLIT, on = om[OMV_MODE] == (o ? OM_OMNI : OM_SPLIT), mi, key = om_spell(1, &mi); char b[16];
    for (int k = 0; k < 4; k++) {
        int i = OM_KNOB[pg - PG_OMNI][k], x = i < OMNI_BYTES ? om[i] : 0, q = omni_ch(om, om_cur); const char *nm = i < OMV_PADS ? LB[i] : 0;
        switch (i) {
        case OMV_MODE: if (o && on) { int at, g = omni_group_of(om[OMV_BANK], &at); knob(v, k, "GROUP", omni_group_name(g), g * 100 / (omni_groups() - 1), 0); } else knob(v, k, o ? "OMNI" : "SPLIT", on ? "ON" : "OFF", on * 100, 0); break;
        case OMV_BANK: { int at, n = omni_group_size(omni_group_of(x, &at)); knob(v, k, nm, omni_bank_name(x), n > 1 ? at * 100 / (n - 1) : 100, 0); break; }
        case OMV_AUTO: { int p = x ? x + 1 : om[OMV_HOLD]; knob(v, k, nm, p == 1 ? "HOLD" : OM_AN[x], p * 100 / OA_N, 0); break; }
        case OMV_LOOP: knob(v, k, nm, LP[x], x * 50, 0); break;
        case OMV_SUS: case OMV_LEVEL: case SPV_LEVEL: knob_n(v, k, nm, x, x); break;
        case OMV_RING: knob(v, k, nm, x ? "FOLLOW" : "RING", x * 100, 0); break;
        case OMV_ACID: knob(v, k, nm, x == AF_ROOT ? "ROOT" : x ? "FOLLOW" : "FREE", x * 50, 0); break;
        case SPV_ACID: knob(v, k, nm, x ? "FOLLOW" : "FREE", x * 100, 0); break;
        case SPV_POINT: note_name(b, 1, x); knob(v, k, nm, b, (x - 54) * 100 / 24, 0); break;
        case SPV_FOLLOW: knob(v, k, nm, OM_FN[x], x * 100 / (OF_N - 1), 0); break;
        case SPV_DROP: *put_i(b, -x) = 0; knob(v, k, nm, b, x * 33, 0); break;
        case OK_ROOT: knob(v, k, "ROOT", omni_note(om_out(om_tonic() + q % 12), key, mi), (q % 12) * 100 / 11, 0); break;
        case OK_TYPE: knob(v, k, "TYPE", omni_type_name[q / 12], (q / 12) * 100 / (OC_N - 1), 0); break;
        case OK_COPY: if (om[OMV_BANK] != omni_user()) knob(v, k, "COPY", "USER", 0, 0); else knob(v, k, "COPY", om_undo ? "UNDO" : "--", om_undo ? 100 : -1, 0); break;
        case OMV_GLISS: knob(v, k, nm, omni_gliss_name[x], x * 100 / (OG_N - 1), 0); break;
        case OMV_GRATE: knob(v, k, nm, GLISS_RATE[x], x * 100 / (GR_N - 1), 0); break;
        case OMV_GNOTCH: b[0] = (char)('1' + x); b[1] = 0; knob(v, k, nm, x ? b : "OFF", x * 100 / 3, 0); break;
        case OMV_GSPRD: *put_i(b, x - 4) = 0; knob(v, k, nm, b, x * 100 / 8, 0); break;
        case OMV_GMODE: { static const char *const MN[3] = { "LINK", "STRIKE", "LEGATO" }; knob(v, k, nm, MN[x], x * 50, 0); break; }
        case OMV_SMODE: knob(v, k, nm, STRUM_MODE[x], x * 100 / (SM_N - 1), 0); break;
        case OMV_STIME: knob(v, k, nm, strum_time(x, b), x * 100 / (ST_TN - 1), 0); break;
        case OMV_SCURVE: case OMV_SVEL: knob_i(v, k, nm, x - 100, x / 2); break;
        case OMV_SSTR: knob_n(v, k, nm, x, (x - 4) * 25); break;
        case OMV_SRHY: knob(v, k, nm, STRUM_RHYTHM[x], x * 100 / (ST_YN - 1), 0); break;
        case OMV_SRATE: knob(v, k, nm, STRUM_RATE[x], x * 100 / (ST_RN - 1), 0); break;
        case OMV_SHUM: knob_p(v, k, nm, x); break;
        default: knob(v, k, nm, x ? "ON" : "OFF", x * 100, 0); break;
        }
    }
    v->om = (uint8_t)(o ? 3 : 2); v->dim = (uint8_t)!on; v->om_on = (uint8_t)(on && (lo_n || (o && cq.on)));
    if (!o) {                                                 /* SPLIT: the chord held, the keyboard's two sides, what sounds */
        v->om_pt = (uint8_t)(om[SPV_POINT] - 53);
        if (!on) return;
        if (low_lastn) om_label(v->om_name);
        for (int k = 0; k < 27; k++) if (key_nn[k] && key_trk[k] == 1) v->om_lit |= 1u << k;
        for (int i = 0; i < lo_n; i++) if (lo[i].src < 27) v->om_lit |= 1u << lo[i].src;
        return;
    }
    /* OMNI: the chords as the black keys lie (ENV, LFO held: as they would be), the one sounding, AUTO's next; the white keys that sound */
    int ton = om_tonic(), r, ty;
    if (pg == PG_STRUM || pg == PG_STRUM2) {                  /* STRUM: its strings as they are struck, then the rhythm's places */
        uint8_t q[OMNI_BYTES]; float w[ST_MAX], f[ST_MAX], top = 1.0f; int n = om[OMV_SSTR]; memcpy(q, om, sizeof q);
        if (!q[OMV_SMODE]) { q[OMV_SMODE] = SM_UP; knobs_dim(v, 0); v->dim = 1; }
        strum_pick(q, n, 0, 1, w, f); for (int i = 0; i < n; i++) if (w[i] > top) top = w[i];
        for (int i = 0; i < n; i++) { v->st_x[i] = (uint8_t)(w[i] / top * 200.0f); v->st_v[i] = (uint8_t)(f[i] * 100.0f); }
        v->st_n = (uint8_t)n; v->st_rhy = q[OMV_SRHY] != 0;
        for (int i = 0; i < 16; i++) v->st_pl[i] = (uint8_t)(strum_place(q, (uint32_t)i) | (q[OMV_SMODE] == SM_DOWN || (q[OMV_SMODE] == SM_ALT && (i & 1)) ? 4 : 0));
        if (q[OMV_SRATE] == 2 || q[OMV_SRATE] == 4) for (int i = 12; i < 16; i++) v->st_pl[i] = 8;   /* (a turn of 12) */
        v->om = 5; return;
    }
    if (pg == PG_GLISS && !om[OMV_GLISS]) { knobs_dim(v, 0); v->dim = 1; }   /* (OFF: what it would start from) */
    if (pg == PG_GLISS || (pg == PG_OMNI && on && hot_k == 3 && (uint32_t)(time_ticks() - t_hot) < 2000000u * lsb)) {   /* GLISS (its page, its knob being turned): the four notes' ways, from the chord before to the one now (none yet: the first two buttons') */
        uint8_t a[4], c[4]; const uint8_t *was = gl.was, *now = gl.now; int m = 0; gb_slide g;
        if (gl.n < 2) { was = a; now = c; for (int i = 0; i < 2; i++) { om_chord(i, &r, &ty); m = om_chord_notes((ton + r) % 12, ty, i ? c : a); } if (m != 4) return; }
        for (int i = 0; i < 4; i++) om_gl_way(i, was, now, om[OMV_GMODE] != 1, 0, 0, &v->om_path[i], &g);
        v->om_span = (uint8_t)(om[OMV_GLISS] ? omni_gliss_half(om, &v->om_path[0]) : 2); v->om = 4; return;
    }
    v->om_key = (uint8_t)key; v->om_min = (uint8_t)mi;
    for (int i = 0; i < OMNI_BTN; i++) { om_chord(i, &r, &ty); v->om_ch[i] = OMNI_CH(om_out(ton + r), ty); }
    v->om_cur = v->om_next = 255;
    if (!on) return;
    if (lo_n) v->om_ch[om_cur] = OMNI_CH(om_out(om_root), om_type);
    if (lo_n || v->om_ch[om_cur] == OMNI_CH(om_out(om_root), om_type)) v->om_cur = om_cur;
    if (au.on) v->om_next = (uint8_t)omni_at(omni_step(au.pos, om[OMV_LOOP]));
    for (int w = 0; w < 16; w++) { int k = white_key[w]; if (key_nn[k] && key_trk[k] == 1) v->om_lit |= 1u << w; }
    v->om_lit |= (uint32_t)om_marks << 16;
    for (int i = 0; i < MH; i++) if (mh[i].on && mh[i].trk == 1 && mh[i].ch < 16 && mh[i].key >= OMNI_MIDI && omni_button(mh[i].key, OMNI_MIDI) < 0) {   /* (a MIDI keyboard's: from its C) */
        int w = -1; for (int n = OMNI_MIDI; n <= mh[i].key; n++) w += omni_button(n, OMNI_MIDI) < 0;
        if (w < 16) v->om_lit |= 1u << w;
    }
}
/* HARP's pages: how it runs; how it is struck; what goes on by itself */
COLD static void harp_turn(int pg, int kn, int d, int da)
{
    int i = OMV_HMODE + 4 * (pg - PG_HARP) + kn, v = om[i];
    static const uint8_t TOP[14] = { HM_N - 1, HR_N - 1, HARP_KEYS, HY_N - 1, 100, 100, 100, 100, 1, HV_N - 1, HD_N - 1, 1, 100, 100 };
    if (i > OMV_HGLIDE) return;
    int fine = pg == PG_HARP2 || pg == PG_HARP4;
    om_set(i, clampi(v + (fine ? 2 * da : d), i == OMV_HSIZE ? 2 : i == OMV_HGATE ? 5 : 0, TOP[i - OMV_HMODE]));
}
COLD static void harp_view(ui_view *v, int pg)
{
    static const char *const LB[14] = { "MODE", "RATE", "SIZE", "RHYTHM", "GATE", "SWING", "ACCENT", "VARY", "HOLD", "MOVE", "DOUBLE", "LOCK", "SLIDE", "GLIDE" };
    const uint8_t *x = om + OMV_HMODE + 4 * (pg - PG_HARP); const char *const *nm = LB + 4 * (pg - PG_HARP);
    v->page = UI_ARP; v->dim = !om[OMV_HMODE];
    if (pg == PG_HARP) {
        knob(v, 0, nm[0], harp_mode(x[0]), x[0] * 100 / (HM_N - 1), 0); knob(v, 1, nm[1], HARP_RATE[x[1]], x[1] * 100 / (HR_N - 1), 0);
        knob_n(v, 2, nm[2], x[2], (x[2] - 2) * 100 / (HARP_KEYS - 2)); knob(v, 3, nm[3], HARP_RHYTHM[x[3]], x[3] * 100 / (HY_N - 1), 0);
    } else if (pg != PG_HARP3) for (int k = 0; k < (pg == PG_HARP2 ? 4 : 2); k++) knob_p(v, k, nm[k], x[k]);
    else {
        knob_on(v, 0, nm[0], x[0]); knob(v, 1, nm[1], HARP_MOVE[x[1]], x[1] * 100 / (HV_N - 1), 0);
        knob(v, 2, nm[2], HARP_DOUBLE[x[2]], x[2] * 100 / (HD_N - 1), 0); knob_on(v, 3, nm[3], x[3]);
    }
    /* the picture: 16 places of what it plays over the chord, of the keys held (none: one) */
    uint8_t o[OMNI_BYTES], q[16]; memcpy(o, om, sizeof o); if (!o[OMV_HMODE]) o[OMV_HMODE] = AM_UP;
    static const int8_t DEMO[1] = { 6 }; int wk = 0, lo = 127, hi = 0; uint32_t st = 0;
    for (int i = 0; i < 16; i++) {
        harp_hit h; harp_pick(o, H.n ? H.key : DEMO, H.n ? H.n : 1, (uint32_t)i, st, 1u, &wk, &h); st += h.go;
        q[i] = h.n ? (uint8_t)harp_note(h.s[0]) : 255; v->arp_soft |= (uint16_t)((h.n && !h.acc) << i); v->arp_tie |= (uint16_t)((h.n && h.slide) << i);
        if (h.n) { if (q[i] < lo) lo = q[i]; if (q[i] > hi) hi = q[i]; }
    }
    v->arp_n = 16;
    for (int i = 0; i < 16; i++) v->arp_seq[i] = q[i] == 255 ? 255 : (uint8_t)(hi > lo ? (q[i] - lo) * 100 / (hi - lo) : 50);
}
/* a byte moved by a knob, held in its range */
COLD static void add8(uint8_t *x, int d, int lo, int hi) { *x = (uint8_t)clampi(*x + d, lo, hi); }
/* RIFF's pages: how it runs; on what notes, how long; what a 303's line has; what brings it back */
static const int8_t RIFF_K[4][4] = { { -1, -2, -3, RF_RHYTHM }, { RF_NOTES, -4, -5, -7 }, { RF_ACCENT, RF_SLIDE, RF_OCT, RF_VARY }, { -6, RF_LOOP, RF_MOVE, RF_SEED } };   /* (< 0: arpc[2]'s MODE RATE SIZE GATE SWING PROB HOLD) */
COLD static void riff_turn(int pg, int kn, int d, int da)
{
    arp_cfg *c = &arpc[2]; int k = RIFF_K[pg - PG_RIFF][kn]; F.ready = 0;
    switch (k) {
    case -1: c->mode = (uint8_t)riff_mode(c->mode, d); break;
    case -2: add8(&c->rate, d, 0, HR_N - 1); break;
    case -3: add8(&c->oct, d, 1, HARP_KEYS); break;
    case -4: add8(&c->gate, 2 * da, 5, 100); break;
    case -5: add8(&c->swing, 2 * da, 0, 100); break;
    case -6: add8(&c->prob, 2 * da, 0, 100); break;
    case -7: c->hold = (uint8_t)(d > 0); if (!c->hold) { kh_release(); if (!F.keys) riff_stop(); } else if (c->mode == AM_OFF) say("HOLD: NOTES STAY ON"); break;
    default: add8(&rf[k], RIFF_TOP[k] == 100 ? 2 * da : d, 0, RIFF_TOP[k]);
        if (k == RF_NOTES && rf[k] == RN_OMNI && !om_omni()) say("OMNI IS OFF ON HALO");
    }
}
COLD static void riff_view(ui_view *v, int pg)
{
    static const char *const LB[4][4] = { { "MODE", "RATE", "SIZE", "RHYTHM" }, { "NOTES", "GATE", "SWING", "HOLD" }, { "ACCENT", "SLIDE", "OCT", "VARY" }, { "PROB", "LOOP", "MOVE", "DICE" } };
    const arp_cfg *c = &arpc[2]; v->page = UI_ARP; v->dim = c->mode == AM_OFF;
    for (int i = 0; i < 4; i++) {
        const char *n = LB[pg - PG_RIFF][i]; int k = RIFF_K[pg - PG_RIFF][i], x = k < 0 ? 0 : rf[k];
        switch (k) {
        case -1: knob(v, i, n, harp_mode(c->mode), c->mode * 100 / (HM_N - 1), 0); break;
        case -2: knob(v, i, n, HARP_RATE[c->rate], c->rate * 100 / (HR_N - 1), 0); break;
        case -3: knob_n(v, i, n, c->oct, (c->oct - 1) * 100 / (HARP_KEYS - 1)); break;
        case -4: knob_p(v, i, n, c->gate); break;
        case -5: knob_p(v, i, n, c->swing); break;
        case -6: knob_p(v, i, n, c->prob); break;
        case -7: knob_on(v, i, n, c->hold); break;
        case RF_RHYTHM: knob(v, i, n, HARP_RHYTHM[x], x * 100 / (HY_N - 1), 0); break;
        case RF_NOTES: knob(v, i, n, RIFF_NOTES[x], x * 100 / (RN_N - 1), 0); break;
        case RF_LOOP: knob(v, i, n, RIFF_LOOP[x], x * 100 / (RL_N - 1), 0); break;
        case RF_MOVE: knob(v, i, n, HARP_MOVE[x], x * 100 / (HV_N - 1), 0); break;
        case RF_SEED: knob_n(v, i, n, x + 1, x * 100 / (RIFF_SEEDS - 1)); break;
        default: knob_p(v, i, n, x);
        }
    }
    /* the picture: its first 16 places, from the keys held (none: a C); the accents lit, a slide joined to the next */
    static const uint8_t DEMO[1] = { 36 }; arp_cfg q = *c; if (q.mode == AM_OFF) q.mode = AM_UP;
    int wk = 0, lo = 127, hi = 0; uint32_t st = 0; uint8_t y[16];
    for (int i = 0; i < 16; i++) {
        riff_hit h; riff_at((uint32_t)i, st, &wk, F.n ? F.note : DEMO, F.n ? F.n : 1, &q, &h); if (h.first) st = 0;
        st += h.go; y[i] = h.on ? (uint8_t)(h.note + om_sh[h.note % 12]) : 255; v->arp_soft |= (uint16_t)((h.on && !h.acc) << i); v->arp_tie |= (uint16_t)((h.on && h.slide) << i);
        if (h.on) { if (y[i] < lo) lo = y[i]; if (y[i] > hi) hi = y[i]; }
    }
    v->arp_n = 16;
    for (int i = 0; i < 16; i++) v->arp_seq[i] = y[i] == 255 ? 255 : (uint8_t)(hi > lo ? (y[i] - lo) * 100 / (hi - lo) : 50);
}
COLD static void om_lights(void)                              /* the low side faint, what it holds lit; OMNI: AUTO's next and the notes to land on a third; SPLIT: the melody's roots */
{
    int o = om_omni();
    for (int k = 0; k < 27; k++) {
        uint8_t n[5];
        if (om_is_low(53 + k, SPV_POINT)) panel_glow(14 + k);
        else if (o ? white_of[k] >= 0 && (om_marks >> white_of[k]) & 1u : om[SPV_FOLLOW] && om_notes(53 + k, oct, SPV_POINT, n) && (n[0] - harm[1].transpose + 120) % 12 == om_root) panel_level(14 + k, 2);
    }
    if (o && au.on) panel_level(14 + OM_BLACK[omni_at(omni_step(au.pos, om[OMV_LOOP]))], 2);
    if (o && (lo_n || cq.on)) panel_led(14 + OM_BLACK[om_cur], 1);
    if (!o) for (int i = 0; i < lo_n; i++) if (lo[i].src < 27) panel_led(14 + lo[i].src, 1);
}
COLD static void om_midi_extra(int ch, int key, int n, int vel, uint32_t lat)   /* EPIC's fifth and octave under one MIDI key */
{
    for (int i = 0; i < MH; i++) if (!mh[i].on) {
        mh[i].on = 1; mh[i].ch = (uint8_t)ch; mh[i].key = (uint8_t)key; mh[i].note = (uint8_t)n; mh[i].trk = 1; mh[i].sus = 0; mh[i].arp = 0; mh[i].end = 0; mh[i].vel = (uint8_t)vel;
        play_on(GB_OWNER(OWN_MIDI, ch), 1, n, (float)vel * (1.0f / 127.0f));
        if (ft_on && ft_n < FT_MAX && rec_notes(1, 0)) { ft_ev[ft_n].on = ft_us(); ft_ev[ft_n].note = (uint8_t)n; ft_ev[ft_n].vel = (uint8_t)vel; ft_ev[ft_n].trk = 1; ft_ev[ft_n].open = 1; ft_n++; }
        rec_key(1, n, vel, 1, lat, 0);
        return;
    }
}
COLD static void om_strings(void)                             /* OMNI, STRING FOLLOW: the white notes that sound go to the new chord's */
{
    if (!om_omni() || !om[OMV_RING]) return;
    uint32_t lat = latency_frames(); uint8_t n[5];
    for (int k = 0; k < 27; k++) if (key_nn[k] == 1 && key_trk[k] == 1 && !(((key_arp | key_harp) >> k) & 1u) && white_of[k] >= 0 && om_notes(53 + k, oct, SPV_POINT, n) && n[0] != key_notes[k][0]) {
        uint32_t e = om_end[k]; float vel = (float)key_vel[k] * (1.0f / 127.0f);
        key_off(k, lat); key_on(k, 1, n, 1, vel, lat); om_end[k] = e;
    }
    for (int i = 0; i < MH; i++) if (mh[i].on && mh[i].trk == 1 && mh[i].ch < 16 && !mh[i].arp && omni_button(mh[i].key, OMNI_MIDI) < 0 && om_notes(mh[i].key, 0, SPV_XPOINT, n) && n[0] != mh[i].note) {
        int o = GB_OWNER(OWN_MIDI, mh[i].ch);
        play_off((gb_owner)o, 1, mh[i].note); rec_key(1, mh[i].note, 0, 0, lat, 0);
        mh[i].note = n[0];
        play_on((gb_owner)o, 1, n[0], (float)mh[i].vel * (1.0f / 127.0f)); rec_key(1, n[0], mh[i].vel, 1, lat, 0);
    }
}
static uint8_t om_kc[128];                                   /* the low part's MIDI notes held: their channel + 1 */
COLD static void midi_note(int ch, int t, int n, int vel)
{
    int key = n, omk = om_keys(t) && ch < 16; uint32_t lat = latency_frames();
    if (!vel && om_kc[n] == ch + 1) { om_kc[n] = 0; om_low_off(OM_SRC_MIDI + n); }   /* (whatever track is chosen by now) */
    for (int i = 0; i < MH; i++) if (mh[i].on && mh[i].ch == ch && mh[i].key == key) {
        if (!vel) { if ((sus_on >> ch) & 1u) mh[i].sus = 1; else if (om_rings(t) && omk && mh[i].arp != 2) mh[i].end = om_end_at(); else mh_end(i, lat); continue; }   /* (the pedal down: on) */
        mh_end(i, lat);                                                  /* struck again: the old one ends */
    }
    if (!vel) return;
    if (is_drum(t)) { n = midi_drum_in(n, ch == MIDI_CH_SURF + 3 ? MIDI_DMAP_PADS : MC.dmap); if (n < 0) return; }
    uint8_t on[5]; int nn = 0;
    if (omk) {                                        /* HALO split: this keyboard's own POINT */
        if (om_point_set(n, SPV_XPOINT)) return;
        if (!(nn = om_notes(n, 0, SPV_XPOINT, on))) return;
    }
    if (recording_armed && !Q.playing && !countin) {  /* armed: the first note starts it, as a key does */
        if (free_take()) { if (!ft_on) { ft_on = 1; ft_n = 0; ft_t0 = time_ticks(); } }
        else if (!rec_count) { record_now(t); rec_say(); lat = 0; }
    }
    if (omk) {
        if (om_is_low(n, SPV_XPOINT)) { om_kc[n] = (uint8_t)(ch + 1); om_low_on(OM_SRC_MIDI + n, on, nn, vel, lat); return; }
        for (int i = 1; i < nn; i++) om_midi_extra(ch, key, on[i], vel, lat);   /* (EPIC's fifth, octave) */
        n = on[0]; if (!harp_on()) om_ring_room();
    }
    int slot = -1; for (int i = 0; i < MH; i++) if (!mh[i].on) { slot = i; break; }
    if (slot < 0) return;
    mh[slot].on = 1; mh[slot].ch = (uint8_t)ch; mh[slot].note = (uint8_t)n; mh[slot].key = (uint8_t)key; mh[slot].trk = (uint8_t)t; mh[slot].sus = 0; mh[slot].end = 0; mh[slot].vel = (uint8_t)vel;
    mh[slot].arp = (uint8_t)(omk ? 2 * harp_on() : arp_on(t));
    /* what a step written now takes (STEPS: play a note or a chord, then the step's key), as the keys do */
    int held = 0; for (int i = 0; i < MH; i++) if (i != slot && mh[i].on && !mh[i].sus && mh[i].trk == t) held++;
    if (!held || last_chord_n[t] >= 5) last_chord_n[t] = 0;
    last_chord[t][last_chord_n[t]++] = (uint8_t)n; last_notes[t] = n;
    if (t == trk && hold_step >= 0) {                /* a step held: it takes this note */
        int cur = 0, v = 0, nud = 0;
        if (seq_step_get(&Q, trk, hold_step, &cur, &v, &nud) && !is_drum(t)) seq_step_note(&Q, trk, hold_step, n - cur);
        else step_write(hold_step, 1);
        hold_erase = 0;
    }
    if (mh[slot].arp == 2) { harp_add(omni_string_no(key, OMNI_MIDI, 0), vel); return; }
    if (mh[slot].arp) { arp_add(t, n, vel); return; }
    play_on(GB_OWNER(OWN_MIDI, ch), t, n, (float)vel * (1.0f / 127.0f));
    if (ft_on && ft_n < FT_MAX && rec_notes(t, 0)) { ft_ev[ft_n].on = ft_us(); ft_ev[ft_n].note = (uint8_t)n; ft_ev[ft_n].vel = (uint8_t)vel; ft_ev[ft_n].trk = (uint8_t)t; ft_ev[ft_n].open = 1; ft_n++; }
    rec_key(t, n, vel, 1, lat, 0);
}
/* HALO's SOUND (PTCH), its voice alone: the one at v as a number of SOUNDS (F1..F8: a factory sound's each; B1..B27: of the bank the
 * track's sound is from, else of your first) */
COLD static int voice_at(int t, int v)
{
    int s = v - FM6_NFACTORY, i = 0, b;
    if (s >= FM6_NBANK) return dx7_id(s - FM6_NBANK);
    if (s < 0) { while (gb_presets[i].engine != ENG_FM6 || gb_presets[i].e[7] != v) i++; return i; }
    b = trk_bank(t, &s); return b == FB_NBK ? dx7_id(LOVE_HALO + s) : bank_id(b * FB_NV + s);
}
/* the voice at v (a place your bank has not: the next one there, the way it turns) as loud as SOUNDS plays it: its gain, its TRIM with
 * what you added to it; the sound's other settings stay, its name is the voice's */
COLD static int voice_put(int t, int v)
{
    gb_patch *p = &S.trk[t].patch; int k, at = gb_iv(base[t][SP_E7], 0, FM6_NPTCH - 1), was = voice_at(t, at), f, x = gb_pv(base[t], SP_TRIM);
    if (snd_fam(was, &k) == SF_DX7) x -= love_pads_trim[k];
    while (snd_fam(f = voice_at(t, v), &k) == SF_BANK && !fbb_ok(k)) v += v < at ? -1 : 1;
    if (f == was) return v;
    if (snd_fam(f, &k) == SF_DX7) x += love_pads_trim[k];
    base[t][SP_TRIM] = p->p[SP_TRIM] = gb_nv(x < -64 ? -64 : x > 63 ? 63 : x, -64, 63);
    p->gain = snd_gain(f, 0); preset_of[t] = f; return v;
}
/* a value of track t's sound set (its page, a CC, the editor): the sound is an edited one from now on */
COLD static void sp_put(int t, int pi, float x)
{
    gb_patch *p = &S.trk[t].patch;
    if (pi == SP_E7 && p->engine == ENG_FM6) x = gb_nv(voice_put(t, gb_iv(x, 0, FM6_NPTCH - 1)), 0, FM6_NPTCH - 1);
    base[t][pi] = p->p[pi] = x;
    if (!t && pi == SP_E0) dust_from(); else if (preset_of[t] >= 0) preset_of[t] = -preset_of[t] - 2;
}
/* ---------------------------------------------------------------- MIDI LEARN (GLO held + OCT+), REMOTE, the FX channel */
/* ---- motion: a value turned while its track records (its page, a controller) is written in the clip, a point where it changed; it holds
 * from there up to the next one, round the loop (seq.h SEQ_LK_MOVE), from where it was at the loop's start. Turned without REC: a value the clip
 * has once is changed there; one that moves is the hand's till PLAY (mo_off) */
static struct { uint8_t t, k, step; uint32_t at; } mo_last[4]; static uint8_t mo_n;   /* the knobs turned last, where: a gesture goes on over what was there */
COLD static int mo_able(int t, int k)
{
    if (k >= SEQ_LK_GLISS) return t == 1;
    if (k >= SEQ_LK_LEVEL) return 1;
    if (is_drum(t) || !pdesc_of(S.trk[t].patch.engine, k)->name[0]) return 0;
    for (unsigned i = 0; i < sizeof LOCKABLE; i++) if (LOCKABLE[i] == k) return 1;
    return 0;
}
COLD static int mo_now(int t, int k)                      /* its value, as a lock has it */
{
    if (k >= SEQ_LK_GLISS) return om[OMV_GLISS + k - SEQ_LK_GLISS];
    if (k < GB_NPARAM) return (int)(base[t][k] * 255.0f + 0.5f);
    float x = mix_of(t, k - SEQ_LK_LEVEL)->tgt; return (int)((k == SEQ_LK_FILT ? (x + 1.0f) * 0.5f : x) * 255.0f + 0.5f);
}
COLD static int mo_grab(int t, int k)                     /* about to be turned: from where the motion has it now. Its value */
{
    if (!mo_able(t, k)) return -1;
    if (k < SEQ_LK_LEVEL && Q.playing && !mo_is_off(t, k)) { const seq_pat *p = &Q.t[t].pat[Q.t[t].cur]; int v = seq_move_get(p, (int)seq_step_of(&Q, t), k, 0); if (v >= 0 && halo_k(S.trk[t].patch.engine, k) < 0) base[t][k] = (float)v * (1.0f / 255.0f); }
    return mo_now(t, k);
}
COLD __attribute__((noinline)) static void motion(int t, int k, int was)   /* turned (was: mo_grab's) */
{
    if (was < 0 || !mo_able(t, k)) return;
    int v = mo_now(t, k), st = (int)seq_step_of(&Q, t), n, rec = Q.recording && Q.playing && Q.rec_trk == t && rec_knobs();
    seq_pat *p = &Q.t[t].pat[Q.t[t].cur];
    if (k >= SEQ_LK_LEVEL && k < SEQ_LK_GLISS && ((mix_held[t] >> (k - SEQ_LK_LEVEL)) & 1u)) mix_own[t][k - SEQ_LK_LEVEL] = mix_of(t, k - SEQ_LK_LEVEL)->tgt;
    if (!rec) {
        if (seq_move_get(p, st, k, &n) < 0) return;
        if (k >= SEQ_LK_GLISS && !gl_in) return;             /* (GLISS under the hands, not the clip's) */
        if (n == 1) { for (int i = 0; i < p->nlock; i++) if (p->lk[i].param == (k | SEQ_LK_MOVE)) p->lk[i].value = (uint8_t)v; return; }
        if (Q.playing && !mo_is_off(t, k)) { mo_off[t][k >> 3] |= (uint8_t)(1u << (k & 7)); say("MOTION OFF · PLAY: BACK"); }
        return;
    }
    if (v == was) return;
    if (seq_rec_done(&Q)) return;
    seq_rec_begin(&Q, -1, seq_local(&Q, t, Q.tick));
    int from = -1, j = 0; while (j < 4 && !(mo_last[j].t == t && mo_last[j].k == k)) j++;
    if (j < 4 && Q.tick - mo_last[j].at < 4u * SEQ_TPS) from = mo_last[j].step;
    if (j == 4) j = mo_n++ & 3;
    mo_last[j].t = (uint8_t)t; mo_last[j].k = (uint8_t)k; mo_last[j].step = (uint8_t)st; mo_last[j].at = Q.tick;
    uint8_t b = Q.batch, bd = Q.batch_done; Q.batch = 1; Q.batch_done = 0xFF;   /* (the take's own undo, seq_record: not one a point, which emptied the three kept) */
    int ok = seq_move_put(&Q, t, st, k, was, v, from);
    Q.batch = b; Q.batch_done = bd;
    if (!ok) { if (mo_said != 2) say_bad("MOTION: LOCKS FULL"); mo_said = 2; }
    else if (!mo_said) { say("MOTION REC"); mo_said = 1; }
}
static const char *ml_label(int t, int code, char *b)
{
    *put_s(put_s(put_s(b, TRK_NAME[t]), " "), code == ML_LEVEL ? "LEVEL" : code == ML_PAN ? "PAN" : code == ML_DLY ? "DELAY" : code == ML_REV ? "REVERB" :
           code == ML_CHO ? "CHORUS" : pdesc_of(S.trk[t].patch.engine, code - 1)->name) = 0;
    return b;
}
COLD static void ml_knob(int t, int code)               /* a value turned while learning: the next CC is for it */
{
    if (!ml_on || code <= 0 || code > ML_CHO) return;
    if (!ml_pick || ml_trk != t || ml_code != code) { char b[24], c[32], *p; ml_label(t, code, b); p = put_s(c, b); p = put_s(p, ": SEND A CC"); *p = 0; say(c); }
    ml_pick = 1; ml_trk = (uint8_t)t; ml_code = (uint8_t)code;
}
/* the mod wheel (CC 1, and the keys' pressure with it) and EXPRESSION (CC 11) may be learnt too:
 * to any value of any track, in place of what they do by themselves (CC 1 the vibrato, CC 11 the level) */
static int ml_free_cc(int cc) { return cc && cc < 120 && cc != 6 && cc != 32 && cc != 38 && cc != 64 && (cc < 96 || cc > 101); }
COLD static int ml_count(void) { int n = 0; for (int i = 0; i < ML_N; i++) n += ml_tab[i] != 0; return n; }
COLD static int ml_cc(int cc, int val)                  /* a CC: learned now, or a learned one's job done (1) */
{
    if (!ml_free_cc(cc)) { if (ml_on && ml_pick) say_bad("CC CAN'T BE LEARNT"); return 0; }
    if (ml_on && ml_pick) {
        for (int i = 0; i < ML_N; i++) if (ml_tab[i] && ((ml_tab[i] & 127) == cc || (((ml_tab[i] >> 7) & 7) == ml_trk && (ml_tab[i] >> 10) == ml_code))) ml_tab[i] = 0;
        int i = 0; while (i < ML_N && ml_tab[i]) i++;
        if (i == ML_N) { say_bad("MIDI LEARN FULL"); return 1; }
        ml_tab[i] = (uint16_t)(cc | ml_trk << 7 | ml_code << 10);
        char b[24], c[40], *p = put_s(c, "CC "); p = put_u(p, (uint32_t)cc); p = put_s(p, " = "); p = put_s(p, ml_label(ml_trk, ml_code, b)); *p = 0; say(c);
        ml_pick = 0; t_input = time_ticks();
        return 1;
    }
    int hit = 0;
    float x = (float)val * (1.0f / 127.0f);
    for (int i = 0; i < ML_N; i++) {
        uint16_t e = ml_tab[i];
        if (!e || (e & 127) != cc) continue;
        int t = (e >> 7) & 7, c = e >> 10; gb_track *k = &S.trk[t]; hit = 1;
        if (t >= NTRK) continue;
        int mk = c == ML_LEVEL ? SEQ_LK_LEVEL : c == ML_PAN ? SEQ_LK_PAN : c == ML_DLY ? SEQ_LK_DLY : c == ML_REV ? SEQ_LK_REV : c == ML_CHO ? SEQ_LK_CHO : c - 1, was = mo_grab(t, mk);
        if (c == ML_LEVEL) sm_set(&k->level, x); else if (c == ML_PAN) sm_set(&k->pan, x);
        else if (c == ML_DLY) sm_set(&k->send_dly, x); else if (c == ML_REV) sm_set(&k->send_rev, x); else if (c == ML_CHO) sm_set(&k->send_cho, x);
        else if (c >= 1 && c <= SP_N) sp_put(t, c - 1, x);
        motion(t, mk, was);
    }
    return hit;
}
/* REMOTE: CC 102..115 on its channel are the buttons by their labels (FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC
 * OCT- OCT+), 64 and up held, below let go, as if pressed on the panel */
static uint32_t rm_held, rm_pr, rm_rel;
/* a value set from the
 * web editor: its track chosen, the sound's page that has it shown, its knob turned (the big value a moment) */
COLD static void select_track(int t); COLD static void pat_go(int w, int held, int one); COLD static void clip_back(int one);
COLD __attribute__((noinline)) static void ed_follow(int t, int k)
{
    static const uint8_t L[] = { PG_OSC, PG_FILTER, PG_AFLT, PG_VOICE, PG_VOICE2, PG_ENV, PG_HADSR, PG_ENVDEST, PG_LFO, PG_LFO2, PG_LFODEST,
                                 PG_SLC, PG_INS, PG_INSMIX };
    if (is_drum(t)) return;                              /* (the drums' pages are a sound's, chosen on the grid) */
    for (unsigned i = 0; i < sizeof L; i++) {
        int pg = L[i];
        if (!pg_on(pg, t)) continue;
        const int8_t *pp = params_of(pg, t);
        for (int j = 0; j < 4; j++) if (pp[j] == k && pdesc_of(S.trk[t].patch.engine, k)->name[0]) {
            select_track(t);
            go_page(pg); hot_k = (uint8_t)j; t_hot = time_ticks();
            return;
        }
    }
}
/* the web editor's panel (ED_LIVE): its buttons, keys and knobs, as the FM-1's own */
static uint32_t eb_held, eb_pr, eb_rel, ek_held, ek_pr, ek_rel; static int8_t ee[7]; static uint8_t ed_thr; static int ed_mst = -1, ed_mst_pot;
COLD static void remote_cc(int k, int val)
{
    static const uint8_t ID[14] = { BTN_FX, BTN_SEL, BTN_ENV, BTN_LFO, BTN_EDIT, BTN_GLO, BTN_HOME, BTN_SAVE, BTN_ARP, BTN_SEQ, BTN_PLAY, BTN_REC, BTN_OCT_DOWN, BTN_OCT_UP };
    uint32_t b = 1u << ID[k];
    if (val >= 64) { if (!(rm_held & b)) rm_pr |= b; rm_held |= b; }
    else if (rm_held & b) { rm_held &= ~b; rm_rel |= b; }
}
/* the FX channel: its notes F3 .. G5 are the 27 keys with FX held, a note on holds its punch-in, its note off lets go */
static int mfx_key = -1; static uint32_t mfx_held; static uint8_t mfx_vel[27];
COLD static void mfx_hit(int k) { float a = 0.25f + 0.0075f * (float)mfx_vel[k]; snd_punch_hit(&S, punch_of_key(k), a > 1.0f ? 1.0f : a); }   /* (velocity 100 and up: whole) */
COLD static void midi_fx(int note, int on)
{
    if (note < 53 || note > 79) return;
    int k = note - 53;
    if (on) { mfx_held |= 1u << k; mfx_vel[k] = (uint8_t)on; mfx_key = k; mfx_hit(k); return; }
    mfx_held &= ~(1u << k);
    if (mfx_key != k) return;
    mfx_key = -1; for (int j = 0; j < 27; j++) if ((mfx_held >> j) & 1u) mfx_key = j;   /* (another pad still held: its own again) */
    if (mfx_key >= 0) mfx_hit(mfx_key); else if (punch_key < 0) snd_punch(&S, -1);
}
/* a controller's knob or fader c, now at v, on a value at now: what it makes it. No jump and no dead knob (a knob
 * that waits to meet a value at 0 seems dead): the value moves with the hand at once, over the way left on its
 * side, and the two meet at the end of the travel at the latest. mix_was: the hand's last place + 1, of the program played
 * (another one: seen anew, its first message only tells the place); mix_at: the value, in 1/256 */
static uint8_t mix_was[128], surf_pid, surf_on = 1;       /* surf_on: the TRS jack's channel 1 plays the track chosen (surf_keys) */
static uint16_t mix_at[128];
static uint8_t mix_t[128];                                /* (when, in half seconds) */
COLD static int soft_take(int c, int v, int now)
{
    /* (HALO's filter found shut) after a rest, a value far from the last one is no hand's: the controller changed it
     * itself (its power, another program and back): seen anew, nothing moves */
    uint8_t t = (uint8_t)(time_ticks() >> 25); int rest = (uint8_t)(t - mix_t[c]) >= 2; mix_t[c] = t;
    if (mix_was[c] && rest && (v - mix_was[c] + 1 > 16 || mix_was[c] - 1 - v > 16)) mix_was[c] = 0;
    int w = mix_was[c] ? mix_was[c] - 1 : v, at = mix_at[c], d = now * 256 - at;
    if (d > 768 || d < -768 || !mix_was[c]) at = now * 256;   /* (moved since by another hand; within 3: rounded there) */
    if (v > w) at += (127 * 256 - at) * (v - w) / (127 - w); else if (v < w) at -= at * (w - v) / w;
    mix_was[c] = (uint8_t)(v + 1); mix_at[c] = (uint16_t)at;
    return (at + 128) >> 8;
}
/* the TRS jack's channel 1: a controller's keys, on the track chosen (from the start: nothing to touch first), or, once notes
 * came there on channels 2-4, a sequencer's DUST, till a controller's program is played. What it holds ends first */
COLD static void surf_keys(int on)
{
    if (surf_on == on) return;
    midi_all_off(on ? 0 : 8); surf_on = (uint8_t)on;
}
/* a LoVE program of the controller is played (t: its track, -1 MAIN): the track follows */
COLD static void surf(int src, int t)
{
    if (src == MIDI_FROM_TRS) surf_keys(1);
    if (surf_pid != t + 2) { surf_pid = (uint8_t)(t + 2); memset(mix_was, 0, sizeof mix_was); sv_at = 0; }   /* (another program: the last one's controls leave the screen) */
    if (t < 0 || t == trk) return;
    sv_at = 0;
    uint8_t rk = rec_keep; rec_keep = 1; select_track(t); rec_keep = rk;   /* (REC on: the take goes on, on the program's track) */
}
/* the controls turned, up to 4 side by side over the page, each in its
 * place while it moves; 1.5 s after the last one, the page again. id: the control; pre: a letter before
 * the name (the track's, the group's; 0 none); kp: the sound's value it is (-1: v, 0..127) */
COLD static void surf_say(int id, int t, char pre, const char *nm, int kp, int v)
{
    int at = 0; uint32_t now = time_ticks();
    if (!sv_live(now)) memset(sv, 0, sizeof sv);
    for (int i = 0; i < 4; i++) {
        if (sv[i].id == id) { at = i; break; }
        if (sv[at].id && (!sv[i].id || (int32_t)(sv[i].at - sv[at].at) < 0)) at = i;
    }
    char *p = sv[at].nm; if (pre) { *p++ = pre; *p++ = ' '; }
    *put_s(p, nm) = 0;
    sv[at].id = (uint8_t)id; sv[at].trk = (uint8_t)t; sv[at].kp = (int8_t)kp; sv[at].v = (uint8_t)v; sv[at].at = sv_at = now; msg_gen++;
}
/* PULSE's own CC: 15-18 the 4 groups' level, 33-36 their decay, 116-119 their tone; the full map: a sound's LEVEL DECAY TONE */
COLD static void drum_cc(int t, int cc, int val, int soft)
{
    static const char *const G[4] = { "KICKS", "SNARES", "CYMB", "OTHER" };
    int r = cc >= 116 && cc < 120 ? 2 : cc >= 33 && cc < 37 ? 1 : cc >= 15 && cc < 19 ? 0 : -1, g = cc - (r == 2 ? 116 : r ? 33 : 15);
    if (r >= 0) {
        if (soft) val = soft_take(soft, val, drum_grp[r][g]);
        drum_grp[r][g] = (uint8_t)val;
        if (soft) surf_say(soft, t, r ? G[g][0] : 0, r == 0 ? G[g] : r == 1 ? "DECAY" : "TONE", SV_PC, val);
        return;
    }
    g = midi_cc_place(cc);
    if (g < 0) return;
    gb_patch *p = &S.trk[t].patch; int n = g & 15;
    if (g < 16) { p->ddec[n] = gb_dpack(GB_DDEC(p->ddec[n]), GB_DLEV_MIN + val * (GB_DLEV_MAX - GB_DLEV_MIN) / 127); return; }
    int f = g < 32 ? GB_DK_DECAY : GB_DK_TONE;
    dk_turn(p, n, f, val * drum_knob_max(p, n, f) / 127 - drum_knob_get(p, n, f));
}
static uint8_t mw[NTRK] = { 127, 127, 127, 127 }, bend_t[16];   /* the mod wheel's place; the track + 1 a channel's bend is on (0: none) */
static uint8_t ch_bank[16];                              /* Bank Select (CC 0) latched for the next Program Change */
/* a controller's own ATTACK, DECAY, SUSTAIN: on HALO, its ADSR's */
static int cc_sp(int t, int kp) { return S.trk[t].patch.engine == ENG_FM6 && kp >= SP_ATK && kp <= SP_SUS ? kp + SP_X0 - SP_ATK : kp; }
/* a value of the sound the track has, on some page: the others (another engine's, DUST's KIT mark in SP_X0) are no CC's */
COLD static int cc_param(int t, int kp)
{
    if (kp < 0 || is_drum(t) || (!t && kp == SP_E0)) return 0;   /* (DUST's source: its Program Change) */
    return pdesc_of(S.trk[t].patch.engine, cc_sp(t, kp))->name[0] != 0;
}
/* does a CC move something on that track: no other one changes the track shown, or a value no page has */
COLD static int cc_does(int t, int cc)
{
    midi_cc_dest d = midi_cc(cc);
    if (d.what == CC_PARAM) return cc == 1 ? !is_drum(t) : cc_param(t, d.param);
    if (d.what == CC_RES) return cc_param(t, gb_edesc[S.trk[t].patch.engine].res);
    if (d.what != CC_NONE) return d.what < CC_SUSTAIN;
    if (cc == 14 || cc == 19 || ((!t || is_drum(t)) && cc >= 15 && cc < 19)) return 1;
    if (is_drum(t)) return midi_cc_place(cc) >= 0 || (cc >= 33 && cc < 37) || (cc >= 116 && cc < 120);
    return cc_param(t, midi_cc_place(cc));
}
/* soft: taken softly, the control's own number (soft_take); 0: at once */
COLD static void midi_control(int ch, int t, int cc, int val, int soft)
{
    float x = (float)val * (1.0f / 127.0f);
    gb_track *k = &S.trk[t]; gb_smooth *s = 0; const char *nm = 0; int kp = -1, e = k->patch.engine;
    char pre = soft == cc ? 0 : TRK_NAME[t][0];              /* (MAIN's LO, HI: the track's letter) */
    midi_cc_dest d = midi_cc(cc);
    if (soft && d.what == CC_BRIGHT && (is_drum(t) || gb_edesc[e].cut < 0)) { cc = 19; d.what = CC_NONE; }   /* (no cutoff of its own: HI CUT, as HOME's) */
    switch (d.what) {
    case CC_PARAM:                                   /* a value of the sound, over its range */
        if (cc == 1 && !is_drum(t)) { mw[t] = (uint8_t)val; k->wheel = x; return; }   /* the mod wheel: how much of the LFO (its page's
                                                      * RATE, WAVE, depths to PITCH / AMP...) is heard, none (down) .. all (up) */
        kp = d.param; break;
    case CC_BRIGHT: case CC_RES:                     /* the engine's cutoff (else the track's filter), its resonance */
        if (!is_drum(t)) kp = d.what == CC_BRIGHT ? gb_edesc[e].cut : gb_edesc[e].res;
        if (kp < 0 && d.what == CC_BRIGHT) { int was = mo_grab(t, SEQ_LK_FILT); sm_set(&k->filt, (float)(val - 64) * (1.0f / 64.0f)); motion(t, SEQ_LK_FILT, was); }   /* 64 off (0, the filter skipped), below a low-pass, above a high-pass */
        break;
    case CC_LEVEL: s = &k->level; nm = soft == cc ? "LEVEL" : TRK_NAME[t]; break;
    case CC_PAN: s = &k->pan; nm = "PAN"; break;
    case CC_SEND_DLY: s = &k->send_dly; nm = "DELAY"; break;
    case CC_SEND_REV: s = &k->send_rev; nm = "REVERB"; break;
    case CC_SEND_CHO: s = &k->send_cho; nm = "CHORUS"; break;
    case CC_SUSTAIN:
        if (val >= 64) { sus_on |= (uint16_t)(1u << ch); return; }
        sus_on &= (uint16_t)~(1u << ch);
        for (int i = 0; i < MH; i++) if (mh[i].on && mh[i].sus && mh[i].ch == ch) mh_end(i, latency_frames());
        return;
    case CC_ALL_OFF:                                 /* (the notes HOLD keeps too: the arpeggiator's, KBD HOLD's) */
        midi_all_off(ch);
        if (A.trk == t) { A.n = 0; A.keys = 0; A.latched = 0; }
        if (t == 2) riff_stop();
        if (kh_trk == t) kh_release();
        if (t == 1) om_stop();
        return;
    case CC_RESET:
        k->bend = 0.0f; bend_t[ch] = 0; sus_on &= (uint16_t)~(1u << ch);
        for (int i = 0; i < MH; i++) if (mh[i].on && mh[i].sus && mh[i].ch == ch) mh_end(i, 0);
        return;
    default:
        if (cc == 14) { s = &k->lcut; nm = soft == cc ? "LO CUT" : "LO"; break; }
        if (cc == 19) {                              /* HI CUT: the track's filter, its low-pass side (127 open) */
            float f = k->filt.tgt;
            if (soft) val = soft_take(soft, val, f < 0.0f ? (int)((f + 1.0f) * 127.0f + 0.5f) : 127);
            int was = mo_grab(t, SEQ_LK_FILT); sm_set(&k->filt, (float)(((val + 1) >> 1) - 64) * (1.0f / 64.0f)); motion(t, SEQ_LK_FILT, was);
            if (soft) surf_say(soft, t, pre, pre ? "HI" : "HI CUT", SV_HI, val);
            return;
        }
        if (is_drum(t)) { drum_cc(t, cc, val, soft); return; }
        kp = midi_cc_place(cc);
        if (!t && cc >= 15 && cc < 19) {             /* DUST's four faders, as its MODE: SAMPLE ATK DEC SUS REL; SLICE PITCH DECAY TONE
                                                      * START; KIT the cell played's VOLUME PITCH DECAY, the kit's TONE */
            static const int8_t F[3][4] = { { SP_ATK, SP_DEC, SP_SUS, SP_REL }, { SP_E3, SP_E6, SP_E7, SP_E2 }, { -4, -5, -7, SP_E7 } };
            static const char *const N[3] = { "VOLUME", "PITCH", "DECAY" };
            int j = cc - 15; kp = F[e != ENG_SLICE ? 0 : dust_kit(&k->patch) ? 2 : 1][j];
            if (kp < 0) {
                int c = kit_cell(0, last_notes[0] >= 60 ? last_notes[0] : 60); if (c < 0) return;
                int now = j == 0 ? kvol[c] * 127 / 100 : j == 1 ? (kpit[c] + 24) * 127 / 48 : kdec[c];
                if (soft) val = soft_take(soft, val, now);
                if (!j) kvol[c] = (uint8_t)((val * 100 + 63) / 127); else if (j == 1) kpit[c] = (int8_t)((val * 48 + 63) / 127 - 24); else kdec[c] = (uint8_t)(val ? val : 1);
                if (soft) surf_say(soft, 0, 0, N[j], j == 1 ? SV_KPIT : j == 2 ? SV_KDEC : SV_PC, val);
                return;
            }
        }
    }
    if (s) {
        if (soft) { val = soft_take(soft, val, (int)(s->tgt * 127.0f + 0.5f)); x = (float)val * (1.0f / 127.0f); }
        int m = 0; while (m < 6 && mix_of(t, m) != s) m++;
        int was = mo_grab(t, SEQ_LK_LEVEL + m); sm_set(s, x); motion(t, SEQ_LK_LEVEL + m, was);
        if (soft) surf_say(soft, t, s == &k->lcut ? pre : 0, nm, s == &k->lcut ? SV_LO : s == &k->pan ? SV_PAN : SV_PC, val);
        return;
    }
    kp = cc_sp(t, kp);
    if (!cc_param(t, kp)) return;
    int was = mo_grab(t, kp), adsr = halo_k(e, kp);              /* HALO's ADSR: from the sound's own place */
    if (soft) {
        val = soft_take(soft, val, adsr >= 0 ? halo_pic(t)->at[adsr] : (int)((halo_sw(e, kp) ? 1.0f - base[t][kp] : base[t][kp]) * 127.0f + 0.5f)); x = (float)val * (1.0f / 127.0f);
        if (!t && kp >= SP_IA && kp <= SP_IMIX && !gb_pv(base[0], SP_ITYPE)) base[0][SP_ITYPE] = k->patch.p[SP_ITYPE] = gb_nv(5, 0, 8);   /* (DUST's top knobs: its INSERT, CRUSH when it was off) */
    }
    if (soft && t == 1 && kp == SP_LRATE && !gb_pv(base[1], SP_LAMP) && !gb_pv(base[1], SP_LPIT) && !gb_pv(base[1], SP_LFLT))
        base[1][SP_LAMP] = k->patch.p[SP_LAMP] = gb_nv(64, 0, 127);   /* (HALO's LFO RATE, no depth set: heard at once, as a tremolo) */
    if (halo_sw(e, kp)) x = 1.0f - x;                           /* (a control up = ON) */
    if (adsr >= 0) { x = (float)halo_put(t, adsr, val, val >= halo_pic(t)->at[adsr]) * (1.0f / 127.0f); if (x != base[t][kp]) halo_on(t); }
    sp_put(t, kp, x); motion(t, kp, was);
    if (soft) surf_say(soft, t, pre, pdesc_of(e, kp)->name, kp, val);
}
/* a controller's mixer, any channel (the MAIN program: faders, top knobs, bottom knobs): CC 20-23 the 4 tracks'
 * levels; CC 24-27 their LO CUT (its own high-pass), CC 28-31 their HI CUT (the filter's low-pass side); ACID's: its RES,
 * its CUTOFF. Always taken softly */
COLD static int mix_cc(int c, int v, int src)
{
    int t = (c - 20) & 3;
    if ((unsigned)(c - 20) >= 12) return 0;
    surf(src, -1);
    midi_control(0, t, c < 24 ? 7 : t == 2 ? (c < 28 ? 71 : 74) : c < 28 ? 14 : 19, v, c);
    return 1;
}
/* the pads' channel: notes 53-79 the punch-ins (as FX CH), 0-47 the clips 1-16 of DUST HALO ACID, 80-95 PULSE's,
 * 96-111 the scenes (an empty place: not launched, ; REC on, a clip's pad makes
 * it), 112-119 the 8 chords of HALO's key and scale (SEL; no chord chosen there: triads; OMNI on: its bank's), 120-127 its split
 * keyboards (om_pad_fn) */
COLD static void surf_note(int src, int n, int vel)
{
    static uint8_t chn[8][5];
    if (n >= 53 && n < 80) { if (vel) surf(src, -1); midi_fx(n, vel); return; }
    if (n >= 120) { if (vel) surf(src, 1); om_pad_fn(n - 120, vel); return; }
    if (n >= 112) {
        static const uint8_t K[8] = { 7, 9, 11, 12, 14, 16, 18, 19 };   /* (the white keys from C4) */
        int j = n & 7;
        for (int i = 0; i < 5; i++) if (chn[j][i]) { midi_note(16 + j, 1, chn[j][i], 0); chn[j][i] = 0; }
        om_low_off(OM_SRC_PADS + j);
        if (!vel) return;
        surf(src, 1);
        if (om_omni()) { om_low_on(OM_SRC_PADS + j, chn[j], 4, vel, latency_frames()); return; }   /* (OMNI: its bank's two progressions, om_pad_btn) */
        harm_cfg h = harm[1]; if (h.chord == CH_OFF) h.chord = CH_TRIAD;
        int m = harm_notes(&h, K[j], om[OMV_MODE] ? -1 : 0, 0, chn[j]);
        if (om[OMV_MODE]) { om_low_on(OM_SRC_PADS + j, chn[j], m, vel, latency_frames()); memset(chn[j], 0, 5); return; }   /* (SPLIT: the chord is the left hand's) */
        for (int i = 0; i < m; i++) midi_note(16 + j, 1, chn[j][i], vel);
        return;
    }
    if (!vel || (n >= 48 && n < 80)) return;
    int t = n >= 96 ? -1 : n >= 80 ? 3 : n >> 4;
    surf(src, t);
    int w = n & 15, some = 0;
    for (int i = 0; i < NTRK; i++) if (t < 0 || i == t) some |= pat_used(i, w) || (t >= 0 && (Q.t[i].pat[w].made || Q.t[i].cur == w || Q.recording || recording_armed));
    if (!some) { char b[24], *p = put_u(t < 0 ? put_s(b, "SCENE ") : put_s(put_s(b, TRK_NAME[t]), " "), (uint32_t)w + 1u); *put_s(p, ": EMPTY") = 0; say_bad(b); return; }
    pat_go(w, 0, t);
}
/* the track chosen (ALGORITHM, the editor). Recording, by MENU > REC's TRACK: REC stops (the default), or the take goes on, on the new track */
/* another track: the page you opened stays what it was about, the envelope (HALO's ADSR, PULSE's AMP, the others' ENV), the
 * notes (the GRID of PULSE, of DUST's KIT, the others' NOTES), the same page, or what its button opens there; back on its track, it is back */
COLD static int env_page(int t) { return S.trk[t].patch.engine == ENG_FM6 ? PG_HADSR : is_drum(t) ? PG_DAMP : PG_ENV; }
COLD static int note_page(int t) { return has_grid(t) ? PG_GRID : PG_NOTES; }
COLD static void select_track(int t)
{
    static int8_t mine = -1, on, put = -1;               /* the page you opened, its track; what shows for it since */
    if (t < 0 || t >= NTRK || t == trk) return;
    int pg = pg_under(), armed = armed_page == sticky, at, g;
    if (pg != put) { mine = (int8_t)pg; on = (int8_t)trk; }
    trk = t; page = 0; lock_param = is_drum(trk) ? SP_E1 : SP_E4;
    if ((g = grp_at(mine, on, &at)) >= 0) {
        int btn = GRPS[g].btn;
        pg = t == on ? mine : mine == env_page(on) ? env_page(t) : mine == note_page(on) ? note_page(t) : mine;
        g = grp_at(pg, t, &at); if (g < 0 || GRPS[g].btn != btn || !pg_shown(pg)) pg = grp_page(grp_of(btn, t));
    }
    put = (int8_t)pg;
    if (sticky == PG_SND) { if (sb_back >= 0) sb_back = (int8_t)pg; } else sticky = pg;
    if (armed) armed_page = sticky;
    ne_step = 0; ne_sub = 0; ne_wrote = 0;
    lit_on = 0; lit_hit = 0;                          /* (the track left's notes were left lit) */
    if (!Q.recording) return;
    rec_set(0, trk);
    char b[24];
    if (rec_keep) rec_set(1, trk);
    *put_s(put_s(b, rec_keep ? "REC " : "REC STOPPED · "), TRK_NAME[trk]) = 0; say(b);
}
/* a Program Change on track t: the n-th of its sounds as SOUNDS lists them. PULSE: its kits; DUST: your slots, by their places; HALO, ACID:
 * FACTORY, then yours. Bank Select before it: 1 the sounds 128..255, 8 your places as they are, 9..12 the firmware's DX7 voices, 13 HALO's factory bank */
COLD static void midi_program(int t, int pc, int bank)
{
    int f = -1, n = bank * 128 + pc; int16_t o[16];
    if (is_drum(t)) f = pc < NKIT ? KT_BASE + kit_at(pc) : -1;
    else if (bank == 8) f = US_BASE + pc;
    else if (bank >= 9 && bank <= 9 + LOVE_PADS_NBANK) f = pc < 32 ? dx7_id((bank - 9) * 32 + pc) : -1;
    else {
        int nf = sb_list(t, SB_FACT, n & ~15, o), own = t ? US_BASE : SM_BASE;
        if (n < nf) f = o[n & 15];
        for (int k = 0, j = n - nf; f < 0 && k < (t ? US_N : SMP_NUSR); k++) if (trk_takes(t, snd_eng(own + k)) && !j--) f = own + k;
    }
    if (snd_load(t, f)) snd_say(t);
}
/* a program whose knobs come on the keys' channel all the same:
 * known by its CC, the one played last first (40 41 43 45 are HALO's and ACID's); its sends, HI CUT (19) and 15-18 (DUST's
 * and PULSE's) tell no program: the track chosen, never a guess; -1 none */
COLD static int surf_prog(int cc)
{
    static const uint8_t C[4][9] = { { 87, 89, 90, 102, 103, 0, 0, 0, 0 }, { 41, 43, 45, 55, 110, 50, 0, 0, 0 },
                                     { 39, 40, 41, 43, 45, 42, 48, 46, 0 }, { 33, 34, 35, 36, 0, 0, 0, 0, 0 } };
    if (cc == 91 || cc == 93 || cc == 94 || cc == 19 || (cc >= 15 && cc < 19)) return cc_does(trk, cc) ? trk : -1;
    if (cc >= 116 && cc < 120) return 3;
    for (int i = 0; i < 5; i++) { int t = i ? i - 1 : trk; for (int k = 0; k < 9; k++) if (cc && C[t][k] == cc) return t; }
    return -1;
}
COLD static void tap_tempo(void);
COLD static void midi_in(const midi_msg *m, uint32_t now)
{
    if (m->st < 0xF0) t_midi_play = now;            /* (played from outside: no bank prepared meanwhile) */
    if (m->st >= 0xF8) {                             /* the clock and the transport: with SYNC EXT */
        if (MC.sync != MIDI_SYNC_EXT) return;
        if (m->st == 0xF8) {
            if (ext_start) { ext_start = 0; transport(1); }   /* (then this pulse: the downbeat) */
            mclk_pulse(&MK, now, m->src);
            if (MK.bpm >= 30.0f && (MK.bpm - Q.bpm > 0.05f || Q.bpm - MK.bpm > 0.05f)) seq_set_bpm(&Q, MK.bpm);
        } else if (m->st == 0xFA || m->st == 0xFB) {      /* START: from the top; CONTINUE: on (or from the top) */
            if (m->st == 0xFA && Q.playing) transport(0);
            if (Q.playing) mclk_start(&MK); else ext_start = 1;
        } else if (m->st == 0xFC) { ext_start = 0; transport(0); }
        return;
    }
    if (m->st >= 0xF0) return;
    int ch = m->st & 15, ty = m->st & 0xF0;
    if (ty <= 0xB0) midi_last = (uint16_t)((ch + 1) << 8 | m->d1);
    int note = ty == 0x90 || ty == 0x80, vel = ty == 0x90 ? m->d2 : 0;
    if (m_rmch && ch == m_rmch - 1 && ty == 0xB0 && m->d1 >= 102 && m->d1 < 116) { remote_cc(m->d1 - 102, m->d2); return; }
    if (m_fxch && ch == m_fxch - 1 && (ty == 0x90 || ty == 0x80)) { midi_fx(m->d1, vel); return; }
    if (ty == 0xB0 && m->d1 == 0) { ch_bank[ch] = m->d2; return; }
    if (ch == MIDI_CH_PADS && MC.in != MIDI_IN_OFF && ty >= 0xC0) return;   /* (the pads' pressure...: no track's) */
    if (MC.in != MIDI_IN_OFF && ch >= MIDI_CH_SURF && ch <= MIDI_CH_PADS && (note || ty == 0xB0) && !(ty == 0xB0 && ch == MIDI_CH_PADS)) {   /* a controller's LoVE programs */
        int st = ch - MIDI_CH_SURF;
        if (ch == MIDI_CH_PADS) { surf_note(m->src, m->d1, vel); return; }
        if (!note && ml_on && ml_pick) { say_bad("CC CAN'T BE LEARNT"); return; }   /* (a program's: its own already) */
        if (!note && mix_cc(m->d1, m->d2, m->src)) return;   /* (the mixer's: on these channels too) */
        if (note ? vel : cc_does(st, m->d1)) surf(m->src, st);   /* (a panic, a CC with nothing to turn here: the track stays) */
        if (note) midi_note(ch, st, m->d1, vel); else midi_control(ch, st, m->d1, m->d2, m->d1);
        return;
    }
    int keys = ch == 0;
    if (vel && ch >= 1 && ch < NTRK && m->src == MIDI_FROM_TRS) surf_keys(0);
    if (ch == 0 && surf_on && m->src == MIDI_FROM_TRS && MC.in == MIDI_IN_TRACKS) ch = 8;   /* (its keys, on channel 1 as they come: the track the program chose) */
    if (ty == 0xB0 && MC.in != MIDI_IN_OFF && (ml_cc(m->d1, m->d2) || mix_cc(m->d1, m->d2, m->src))) return;   /* (a learned CC: the player's, any channel; the mixer's) */
    /* the controller's transport, on its keys' channel: CC 106 STOP, 107 PLAY,
     * 108 REC as the buttons tapped, 109 TAP; 105 (LOOP) nothing. On the press; no sound takes them from there */
    if (keys && ty == 0xB0 && m->src == MIDI_FROM_TRS && MC.in != MIDI_IN_OFF && m->d1 >= 105 && m->d1 < 110) {
        /* a button: 127 out of the blue (wherever a fader with that CC rests), then 0. The values between: a fader's sweep, HALO's
         * ATK DEC or ACID's SUB TRACK, their program's channel not set */
        static uint8_t pos[5], dn; static uint32_t moved; int i = m->d1 - 105, bit = 1 << i, run = Q.playing || ft_on || countin;
        int press = m->d2 == 127 && ((dn & bit) || pos[i] == 127 || pos[i] < 64 || (pos[i] < 100 && (uint32_t)(now - moved) > 100000u * lsb));
        if (press) dn |= (uint8_t)bit;
        else {
            int up = !m->d2 && (dn & bit); dn &= (uint8_t)~bit; if (up) return;
            pos[i] = m->d2; moved = now;
            if (m->d1 >= 108 && (trk == 1 || trk == 2)) { surf(m->src, trk); midi_control(0, trk, m->d1, m->d2, m->d1); }
            return;
        }
        if (m->d1 == 109) tap_tempo();
        else if (m->d1 == 108 || (m->d1 == 107 && !run) || (m->d1 == 106 && run)) { uint32_t b = 1u << (m->d1 == 108 ? BTN_REC : BTN_PLAY); rm_pr |= b; rm_rel |= b; }
        return;
    }
    /* the MiniLab's big knob, as its programs leave it: CC 114 turned, 112
     * with Shift, on its keys' channel, relative. It is the FM-1's SELECT, whatever the page (the pages, never OMNI's
     * BANK); with Shift, PRESETS */
    if (keys && ty == 0xB0 && m->src == MIDI_FROM_TRS && MC.in != MIDI_IN_OFF && (m->d1 == 112 || m->d1 == 114)) {
        static uint8_t one; int x = m->d2, d = x < 32 ? x : x < 96 ? x - 64 : x - 128;   /* (65 or 1: one up; 63, 127, or where up is 1, 65: one down) */
        if (x && d == x) one = 1; else if (one && x < 96) d = -d;
        int e = m->d1 == 114 ? ENC_SELECT : ENC_PRESETS; ee[e] = (int8_t)clampi(ee[e] + d, -8, 8);
        return;
    }
    if (ch == MIDI_CH_PADS && ty == 0xB0 && m->d1 < 120 && MC.in != MIDI_IN_OFF) return;   /* (the pads' channel: no track's) */
    int st1 = keys && surf_on && m->src == MIDI_FROM_TRS && MC.in != MIDI_IN_OFF && ty == 0xB0 ? surf_prog(m->d1) : -1;
    if (st1 >= 0) { surf(m->src, st1); midi_control(0, st1, m->d1, m->d2, m->d1); return; }
    /* the pads of a controller (channel 10, notes 36-51: the MiniLab's
     * two banks) play the SAMPLE track's slices, 1-16, while SAMPLE is the track selected and on SLICE; else the drums. By TRS
     * alone: from a computer channel 10 is its drums, whatever the FM-1 shows */
    if (ch == 9 && (ty == 0x90 || ty == 0x80) && m->d1 >= 36 && m->d1 < 52 && m->src == MIDI_FROM_TRS && MC.in == MIDI_IN_TRACKS) {
        int sn = 60 + m->d1 - 36, on = 0;
        for (int i = 0; i < MH; i++) if (mh[i].on && mh[i].ch == 9 && mh[i].key == sn && mh[i].trk == 0) on = 1;
        if (on || (ty == 0x90 && m->d2 && trk == 0 && is_slice(0))) {   /* (a pad let go: where it was struck) */ midi_note(ch, 0, sn, ty == 0x90 ? m->d2 : 0); return; }
    }
    int t = midi_track_of(&MC, ch, trk, NTRK);
    if (t < 0) return;
    if (ch >= MIDI_CH_SURF && ch < MIDI_CH_PADS) t = ch - MIDI_CH_SURF;   /* (a program's bend, pressure, program change: its track's) */
    if (note && m->src == MIDI_FROM_USB && echo_back(t, m->d1, vel, now)) return;
    switch (m->st & 0xF0) {
    case 0x90: midi_note(ch, t, m->d1, m->d2); break;
    case 0x80: midi_note(ch, t, m->d1, 0); break;
    /* (the filter from the keyboard played, a controller's factory program: softly and on screen, never shut unseen) */
    case 0xB0: midi_control(ch, t, m->d1, m->d2, keys && m->src == MIDI_FROM_TRS && (m->d1 == 74 || m->d1 == 14 || m->d1 == 19) ? m->d1 : 0); break;
    case 0xE0:
        if (bend_t[ch] && bend_t[ch] != t + 1) S.trk[bend_t[ch] - 1].bend = 0.0f;   /* (the track changed under the strip) */
        bend_t[ch] = m->d1 || m->d2 != 64 ? (uint8_t)(t + 1) : 0;
        S.trk[t].bend = (float)((int)(m->d2 << 7 | m->d1) - 8192) * ((float)m_bend / 8192.0f); break;
    case 0xC0: midi_program(t, m->d1, ch_bank[m->st & 15]); break;
    case 0xD0: if (!ml_on && !ml_cc(1, m->d1) && !is_drum(t)) S.trk[t].wheel = (float)(m->d1 > mw[t] ? m->d1 : mw[t]) * (1.0f / 127.0f); break;   /* the
                                                      * keys' pressure: over the mod wheel's place, back there once let go */
    default: break;
    }
}
/* the wires, read: often (the main loop, between audio blocks) */
static void midi_poll(void)
{
    usb_midi_poll();
    if (ed_tx_n) ed_pump();
    if (!flash_xip_on()) return;                    /* (a save under way: the messages wait in their queues) */
    uint32_t now = time_ticks();
    uint8_t pk[4]; midi_msg m;
    for (int k = 0; k < 32 && usb_midi_take(pk); k++) {
        int n = midi_usb_bytes(pk);
        for (int i = 0; i < n; i++) {
            int r = midi_byte(&mp_usb, pk[1 + i], &m);
            if (r == MIDI_MSG) { m.src = MIDI_FROM_USB; midi_in(&m, now); }
            else if (r == MIDI_SYSEX && midi_is_soft_key(&mp_usb)) sys_download_mode();   /* (M-Flasher's way in) */
            else if (r == MIDI_SYSEX && !ed_tx_n && mp_usb.sx_len <= sizeof ed_rx) ed_pending = mp_usb.sx_len;   /* the web editor (answered between the halves) */
        }
    }
    for (int k = 0; k < 96; k++) {
        int b = trs_midi_byte(); if (b < 0) break;
        if (midi_byte(&mp_trs, (uint8_t)b, &m) == MIDI_MSG) { m.src = MIDI_FROM_TRS; midi_in(&m, now); }
    }
}
/* ED_NAMES: an entry of a list, a number and a name (13 bytes, 0 after it) */
enum { ED_NAMES_N = 36 };
COLD static void ed_item(uint8_t *o, int f, const char *nm)
{
    ed_w16(o, f);
    for (int j = 2; j < 15; j++) o[j] = *nm ? (uint8_t)*nm++ : 0;
}
/* the sounds of track t as its SOUNDS page lists them, a category's name before its own (its number: 0xFFFF), the empty places left out: the
 * entries from `first` into o; how many there are in all */
COLD static int ed_sounds(int t, int first, uint8_t *o)
{
    int16_t w[16]; int at = -first;
    for (int c = 0; c < SB_NCAT; c++) for (int i = 0, m = 1, said = 0; i < m; i++) {
        if (!(i & 15)) m = sb_list(t, c, i, w);
        if (i >= m || w[i & 15] < 0) continue;
        for (; said < 2; said++, at++) if (at >= 0 && at < ED_NAMES_N) { if (said) ed_item(o + 15 * at, w[i & 15], snd_name(w[i & 15])); else ed_item(o + 15 * at, 0xFFFF, sb_cat_name(c)); }
        said = 1;
    }
    return at + first;
}
COLD static void ed_request(void)
{
    uint32_t n = 0;
    int cmd = ed_parse(ed_rx, ed_pending, ed_raw, sizeof ed_raw, &n);
    ed_pending = 0;
    if (cmd < 0) return;
    ed_t_last = time_ticks();
    uint8_t *r = ed_raw;
    switch (cmd) {
    case ED_INFO: {
        static const char V[] = VERSION;
        r[0] = ED_PROTO; r[1] = (uint8_t)proj_used; memcpy(r + 2, V, sizeof V);
        ed_send(cmd, 2 + sizeof V); return;
    }
    case ED_SOUND: case ED_SET: {
        int t = n ? r[0] : 255;
        if (t >= NTRK) { ed_err(ED_ERR_BAD); return; }
        int e = S.trk[t].patch.engine;
        if (cmd == ED_SET) {
            int k = n >= 4 ? r[1] : 255;
            if (k >= SP_N) { ed_err(ED_ERR_BAD); return; }
            const gb_pd *d = ed_pd(e, k);
            int v = (int16_t)(r[2] | r[3] << 8); v = v < d->min ? d->min : v > d->max ? d->max : v;
            sp_put(t, k, gb_nv(v, d->min, d->max)); Q.t[t].lock_step = -1;
            if (!t && k == SP_E0 && dust_kit(&S.trk[0].patch)) kit_sheet_load(v);   /* (a kit of yours, its cells) */
            ed_follow(t, k);
            r[1] = (uint8_t)k; ed_w16(r + 2, gb_iv(base[t][k], d->min, d->max)); ed_send(cmd, 4); return;
        }
        r[1] = (uint8_t)e; ed_w16(r + 2, preset_of[t]);
        const char *nm = trk_snd(t);
        for (int i = 0; i < 16; i++) r[4 + i] = 0;
        for (int i = 0; i < 16 && nm[i]; i++) r[4 + i] = (uint8_t)nm[i];
        for (int k = 0; k < GB_NPARAM; k++) { const gb_pd *d = ed_pd(e, k); ed_w16(r + 20 + 2 * k, gb_iv(base[t][k], d->min, d->max)); }
        uint32_t end = 20 + 2 * GB_NPARAM;
        if (e == ENG_FM6) for (int k = 0; k < 4; k++, end += 5) {   /* HALO's own ATK DEC SUS REL: their place, then ms or % x100 */
            const fm6_pic *h = halo_pic(t); r[end] = h->own[k]; ed_w32(r + end + 1, (uint32_t)(fm6_adsr_at(h, k, 0) * 1000.0f + 0.5f));
        }
        ed_send(cmd, end); return;
    }
    case ED_DESC: {
        int e = n ? r[0] : 255;
        if (e >= ENG_N) { ed_err(ED_ERR_BAD); return; }
        const char *en = gb_edesc[e].name;
        for (int i = 0; i < 12; i++) r[1 + i] = 0;
        for (int i = 0; i < 12 && en[i]; i++) r[1 + i] = (uint8_t)en[i];
        for (int k = 0; k < GB_NPARAM; k++) {
            uint8_t *o = r + 13 + 12 * k; const gb_pd *d = ed_pd(e, k);
            const pdesc *u = pdesc_of(e, k); int i = 0;
            ed_w16(o, d->min); ed_w16(o + 2, d->max);
            for (; i < 7 && u->name[i]; i++) o[4 + i] = (uint8_t)u->name[i];
            for (; i < 7; i++) o[4 + i] = 0;
            o[11] = u->fmt;
        }
        ed_send(cmd, 13 + 12 * GB_NPARAM); return;
    }
    case ED_READ: {
        if (n < 8) { ed_err(ED_ERR_BAD); return; }
        int kind = r[0], slot = r[1]; uint32_t off = ed_r32(r + 2), len = r[6] | r[7] << 8;
        if (saving || sbuf_held() || !flash_ok) { ed_err(ED_ERR_BUSY); return; }
        if (kind > 2 || (kind == 0 && slot != 0) || len > 384) { ed_err(ED_ERR_BAD); return; }
        if (!off || !ed_rd.ok || ed_rd.kind != kind || ed_rd.slot != slot) {   /* (the file's length and CRC, at its start) */
            if (kind == 0) {                                 /* the saved project: read from the flash as asked */
                if (store_proj_find(&ed_rd.at, &ed_rd.len, &ed_rd.crc)) { ed_rd.ok = 0; ed_err(ED_ERR_NONE); return; }
                ed_rd.wn = 0;
            } else if (kind == 1) {
                sbuf_used(); int m = store_sounds_load(sbuf, sizeof sbuf);
                if (m <= 0) { ed_rd.ok = 0; ed_err(ED_ERR_NONE); return; }
                ed_rd.len = (uint32_t)m; ed_rd.crc = crc32_ieee(0, sbuf, (uint32_t)m); ed_rd.lo = 0; ed_rd.wn = (uint32_t)m;
            } else { ed_rd.len = proj_measure(&ed_rd.crc); ed_rd.wn = 0; }   /* the project now: made a part at a time */
            ed_rd.ok = 1; ed_rd.kind = (uint8_t)kind; ed_rd.slot = (uint8_t)slot;
        }
        if (off > ed_rd.len) { ed_err(ED_ERR_BAD); return; }
        if (len > ed_rd.len - off) len = ed_rd.len - off;
        ed_w32(r + 6, ed_rd.len); ed_w32(r + 10, ed_rd.crc);
        if (kind == 0) {
            uint32_t fb[(384 + 8) / 4];
            uint32_t a = ed_rd.at + off, a0 = a & ~3u, pre = a - a0;
            if (len && flash_read(a0, fb, (pre + len + 3u) & ~3u)) { ed_err(ED_ERR_FLASH); return; }
            memcpy(r + 14, (const uint8_t *)fb + pre, len);
        } else {
            if (kind == 2 && (off < ed_rd.lo || off + len > ed_rd.lo + ed_rd.wn)) {
                ed_rd.lo = off; ed_rd.wn = ed_rd.len - off > (uint32_t)sizeof sbuf ? (uint32_t)sizeof sbuf : ed_rd.len - off;
                proj_part(off, ed_rd.wn);
            }
            memcpy(r + 14, sbuf + (off - ed_rd.lo), len);
        }
        ed_send(cmd, 14 + len); return;
    }
    case ED_WBEGIN: {
        if (ed_bk.on || ed_bk.phase) { ed_err(ED_ERR_BUSY); return; }
        if (n < 6) { ed_err(ED_ERR_BAD); return; }
        int kind = r[0], slot = r[1]; uint32_t total = ed_r32(r + 2);
        if (saving || ed_sm.on || !flash_ok) { ed_err(ED_ERR_BUSY); return; }
        if (kind > 1 || (kind == 0 && (slot != 0 || total < 16 || total > STORE_PMAX)) || (kind == 1 && !US_LEN_OK(total))) { ed_err(ED_ERR_BAD); return; }
        if (kind == 0) {                                     /* a project: to the flash as it comes, its bank erased first */
            if (sbuf_held() || store_proj_begin(total, 0, 0)) { ed_err(ED_ERR_BUSY); return; }
            saving = 1; saving_shown = 1; saving_snd = 0; ed_save_slot = -1;
        }
        ed_wr.on = 1; ed_wr.kind = (uint8_t)kind; ed_wr.slot = (uint8_t)slot; ed_wr.total = total; ed_wr.got = 0; ed_rd.ok = 0;
        ed_wr.fill = 0; ed_wr.st_n[0] = ed_wr.st_n[1] = 0;
        ed_send(cmd, 6); return;
    }
    case ED_WDATA: {
        if (!ed_wr.on || n < 4) { ed_err(ED_ERR_BAD); return; }
        uint32_t off = ed_r32(r), m = n - 4;
        if (off != ed_wr.got || off + m > ed_wr.total) { ed_err(ED_ERR_BAD); return; }
        if (ed_wr.kind == 0) {                               /* into the half being filled; both full: again later */
            ed_proj_pump();
            if (ed_wr.st_n[ed_wr.fill] + m > ED_HALF) { ed_err(ED_ERR_BUSY); return; }
            memcpy(sbuf + (uint32_t)ed_wr.fill * 6144u + ed_wr.st_n[ed_wr.fill], r + 4, m); ed_wr.st_n[ed_wr.fill] += m; ed_wr.got += m;
            ed_proj_pump();
            ed_w32(r + 4, ed_wr.got); ed_send(cmd, 8); return;
        }
        memcpy(sbuf + off, r + 4, m); ed_wr.got += m;
        ed_w32(r + 4, ed_wr.got); ed_send(cmd, 8); return;
    }
    case ED_WEND: {
        if (!ed_wr.on || n < 4) { ed_err(ED_ERR_BAD); return; }
        if (ed_wr.kind == 0) {                               /* all in the flash: checked there, then its header */
            if (ed_wr.got != ed_wr.total) { ed_wr.on = 0; store_proj_abort(); saving = 0; ed_err(ED_ERR_CRC); return; }
            ed_proj_pump();
            if (store_proj_given() != ed_wr.total || !store_proj_written() || flash_busy()) { ed_err(ED_ERR_BUSY); return; }   /* (being written: again) */
            ed_wr.on = 0;
            uint32_t keep = proj_at; proj_at = store_proj_target();
            int bad = project_load_from(0, 0, 0, proj_fetch, ed_wr.total, 1);
            proj_at = keep;
            if (bad || store_proj_end(ed_r32(r))) { store_proj_abort(); saving = 0; ed_err(ED_ERR_FILE); return; }
            ed_save_slot = 0;                                /* (read back; if its CRC is the one sent, the header: then opened) */
            ed_send(cmd, 4); return;
        }
        ed_wr.on = 0;
        if (ed_wr.got != ed_wr.total || crc32_ieee(0, sbuf, ed_wr.total) != ed_r32(r)) { ed_err(ED_ERR_CRC); return; }
        if (saving) { ed_err(ED_ERR_BUSY); return; }
        {
            if (sbuf[0] != 'S' || sbuf[1] != '3' || sbuf[2] != 'U' || sbuf[3] != 'S') { ed_err(ED_ERR_FILE); return; }
            if (store_sounds_begin(sbuf, ed_wr.total)) { ed_err(ED_ERR_FLASH); return; }
            us_from_bytes(sbuf, (int)ed_wr.total);
            saving = 1; saving_shown = 1; saving_snd = 1;
        }
        ed_send(cmd, 4); return;
    }
    case ED_LOAD: {
        int slot = n ? r[0] : 255;
        if (slot != 0) { ed_err(ED_ERR_BAD); return; }
        if (saving || sbuf_held()) { ed_err(ED_ERR_BUSY); return; }
        load_project(); ed_rd.ok = 0;
        ed_send(cmd, 1); return;
    }
    case ED_PATTERN: {                                        /* a pattern: its notes, 8 bytes each, then its locks after the last */
        int t = n >= 4 ? r[0] : 255, pt = r[1], first = r[2] | r[3] << 8;
        if (t >= NTRK) { ed_err(ED_ERR_BAD); return; }
        if (pt == 255) pt = Q.t[t].cur;
        if (pt >= SEQ_NPAT) { ed_err(ED_ERR_BAD); return; }
        const seq_pat *sp = &Q.t[t].pat[pt];
        int cnt = clampi(sp->n - first, 0, 60);
        r[0] = (uint8_t)t; r[1] = (uint8_t)pt; ed_w16(r + 2, sp->steps); ed_w16(r + 4, (int)(Q.bpm + 0.5f)); ed_w16(r + 6, sp->n); ed_w16(r + 8, first); r[10] = (uint8_t)cnt;
        uint8_t *o = r + 11;
        for (int i = 0; i < cnt; i++, o += 8) { const seq_ev *ev = &sp->ev[first + i]; ed_w16(o, ev->tick); ed_w16(o + 2, ev->len); o[4] = ev->note; o[5] = ev->vel; o[6] = ev->cond; o[7] = ev->ratchet; }
        if (first + cnt >= sp->n) { *o++ = sp->nlock; for (int i = 0; i < sp->nlock; i++, o += 3) { o[0] = sp->lk[i].step; o[1] = sp->lk[i].param; o[2] = sp->lk[i].value; } }
        ed_send(cmd, (uint32_t)(o - r)); return;
    }
    case ED_BANK: {                                           /* your DX7 banks (app/xbank.h; which: the bank, 0..7) */
        int sub = n ? r[0] : 255, which = n > 1 ? r[1] : 255;
        if (sub == 0) {                                       /* how many, then each: its voices (u32), there, its name (10), 0 */
            r[1] = FB_NBK;
            for (int b = 0; b < FB_NBK; b++) {
                uint8_t *o = r + 2 + 16 * b; ed_w32(o, fb_at[b] ? fb_used[b] : 0u); o[4] = (uint8_t)!!fb_at[b];
                for (int i = 0; i < 11; i++) o[5 + i] = 0;
                for (int i = 0; i < 10 && fb_bn[b][i]; i++) o[5 + i] = (uint8_t)fb_bn[b][i];
            }
            ed_send(cmd, 2 + 16 * FB_NBK); return;
        }
        if (sub == 6) {                                       /* an FM6 voice heard at once, where that slot of that bank (r[130], else 1) plays */
            if (which >= FB_NV || n < 2 + 128) { ed_err(ED_ERR_BAD); return; }
            int c = 0, bk = n > 2 + 128 ? r[2 + 128] : 0;
            for (int t = 0; t < NTRK; t++) {
                int k = fm6_ptch(t) - FM6_NFACTORY, s = k;
                if (S.trk[t].patch.engine != ENG_FM6 || k < 0 || k >= FM6_NBANK || trk_bank(t, &s) != bk || s != which) continue;
                fm6_user_set(t, FM6_NFACTORY + k, r + 2); fm6_tried[t] = (int16_t)(FM6_NFACTORY + k); c++;
            }
            r[2] = (uint8_t)c; ed_send(cmd, 3); return;
        }
        if (which >= FB_NBK) { ed_err(ED_ERR_BAD); return; }
        const uint32_t len = XB_LEN;
        if (sub == 1) {                                       /* the image as it plays now */
            if (n < 6) { ed_err(ED_ERR_BAD); return; }
            if (saving || sbuf_held()) { ed_err(ED_ERR_BUSY); return; }
            uint32_t off = r[2] | r[3] << 8, m = r[4] | r[5] << 8;
            if (off > len) { ed_err(ED_ERR_BAD); return; }
            if (m > 384) m = 384;
            if (m > len - off) m = len - off;
            uint8_t *img = sbuf;
            for (uint32_t k = 0; k < XB_NV; k++) {
                uint8_t *v = img + 16 + 128 * k;
                if (!fbb_ok(which * FB_NV + (int)k) || flash_read(fb_at[which] + 128u * k, v, 128)) for (int i = 0; i < 128; i++) v[i] = 0;
            }
            for (int i = 0; i < 16; i++) img[XB_NAME + i] = 0;
            for (int i = 0; i < 10 && fb_bn[which][i]; i++) img[XB_NAME + i] = (uint8_t)fb_bn[which][i];
            xb_head(img, fb_at[which] ? fb_used[which] : 0u);
            ed_w16(r + 2, (int)off); ed_w16(r + 4, (int)len);
            for (uint32_t i = 0; i < m; i++) r[6 + i] = img[off + i];
            ed_send(cmd, 6 + m); return;
        }
        if (sub == 2) {
            if (saving || ed_wr.on || ed_sm.on || ed_sm.phase || ed_bk.phase) { ed_err(ED_ERR_BUSY); return; }
            uint32_t m = n < 4 ? 0u : (uint32_t)(r[2] | r[3] << 8);
            if (m != len) { ed_err(ED_ERR_BAD); return; }
            ed_bk.on = 1; ed_bk.which = (uint8_t)which; ed_bk.got = 0;
            ed_send(cmd, 2); return;
        }
        if (sub == 3) {
            if (!ed_bk.on || ed_bk.which != which || n < 4) { ed_err(ED_ERR_BAD); return; }
            uint32_t off = r[2] | r[3] << 8, m = n - 4;
            if (off != ed_bk.got || off + m > len) { ed_err(ED_ERR_BAD); return; }
            memcpy(sbuf + off, r + 4, m); ed_bk.got += m;
            ed_w16(r + 2, (int)ed_bk.got); ed_send(cmd, 4); return;
        }
        if (sub == 4) {
            if (!ed_bk.on || ed_bk.which != which) { ed_err(ED_ERR_BAD); return; }
            ed_bk.on = 0;
            if (ed_bk.got != len || xb_check(sbuf, 0)) { ed_err(ED_ERR_CRC); return; }
            if (saving) { ed_err(ED_ERR_BUSY); return; }
            int k = fb_slot(which);                           /* in the pool, the directory after it if it moved */
            const uint32_t need = 2u * POOL_SECT; uint32_t at = pool_place(&pool, k, need);
            ed_bk.dir = 0;
            if (!at) { ed_err(ED_ERR_FULL); return; }
            if (pool.at[k] != at || pool.size[k] != need) { ed_pool = pool; ed_pool.at[k] = at; ed_pool.size[k] = need; ed_bk.dir = 1; }
            ed_bk.at = at;
            ed_rep[0] = 4; ed_rep[1] = (uint8_t)which; ed_rep_n = 2; ed_rep_cmd = cmd;
            if (ed_job(at, 0, sbuf, POOL_SECT, 1)) { ed_err(ED_ERR_FLASH); return; }
            ed_bk.phase = 1; return;
        }
        ed_err(ED_ERR_BAD); return;
    }
    case ED_SAMPLE: {                                         /* your samples: the pool's 24 slots */
        int sub = n ? r[0] : 255, k = n > 1 ? r[1] : 255;
        if (sub == 0) {                                       /* the pool: its slots, 0, KB in all, free, in one; each slot: zones, name, data KB, place KB, most KB, where */
            r[0] = 0; r[1] = SMP_NUSR; r[2] = 0;
            ed_w16(r + 3, (int)(POOL_TOTAL / 1024u)); ed_w16(r + 5, (int)(pool_free(&pool) / 1024u)); ed_w16(r + 7, (int)(pool_largest(&pool, -1) / 1024u));
            for (int i = 0; i < SMP_NUSR; i++) {
                uint8_t *o = r + 9 + 17 * i; char nm[10]; smp_user_name(i, nm);
                o[0] = (uint8_t)smp_user_nz(i); for (int j = 0; j < 8; j++) o[1 + j] = 0;
                for (int j = 0; j < 8 && nm[j]; j++) o[1 + j] = (uint8_t)nm[j];
                const uint8_t *h = WIN_AT(pool.at[i]);
                uint32_t len = o[0] ? (uint32_t)(h[16] | h[17] << 8 | h[18] << 16 | (uint32_t)h[19] << 24) : 0u;
                ed_w16(o + 9, (int)((len + 1023u) / 1024u));                   /* its data */
                ed_w16(o + 11, (int)(pool.size[i] / 1024u));                   /* its place */
                ed_w16(o + 13, (int)(pool_largest(&pool, i) / 1024u));         /* the most it may take */
                ed_w16(o + 15, pool.size[i] ? (int)((pool.at[i] - pool_room[0][0]) / POOL_SECT) : 0);   /* where (sectors from the pool's start: its map) */
            }
            ed_send(cmd, 9 + 17 * SMP_NUSR); return;
        }
        if (sub == 5) {                                       /* READ k off(u32) n(u16 <= 384) -> k off total(u32: header and data) bytes: a backup */
            if (n < 8 || k >= SMP_NUSR) { ed_err(ED_ERR_BAD); return; }
            if (!smp_user_nz(k) || ed_sm.on || ed_sm.phase) { ed_err(ED_ERR_NONE); return; }
            if (!flash_xip_on()) { ed_err(ED_ERR_BUSY); return; }
            const uint8_t *h = WIN_AT(pool.at[k]);
            uint32_t off = ed_r32(r + 2), m = (uint32_t)(r[6] | r[7] << 8), total = 512u + (uint32_t)(h[16] | h[17] << 8 | h[18] << 16 | (uint32_t)h[19] << 24);
            if (total > pool.size[k] || off > total || m > 384u) { ed_err(ED_ERR_BAD); return; }
            if (m > total - off) m = total - off;
            ed_w32(r + 2, off); ed_w32(r + 6, total);
            for (uint32_t i = 0; i < m; i++) r[10 + i] = h[off + i];
            ed_send(cmd, 10 + m); return;
        }
        if (k >= SMP_NUSR || !flash_ok) { ed_err(ED_ERR_BAD); return; }
        if (saving || ed_bk.on || ed_bk.phase || ed_wr.on || ed_sm.phase) { ed_err(ED_ERR_BUSY); return; }
        ed_rep[0] = (uint8_t)sub; ed_rep[1] = (uint8_t)k; ed_rep_n = 2; ed_rep_cmd = cmd;
        if (sub == 6) {                                       /* RENAME k name(8): the header's first sector rewritten, the sound kept */
            if (n < 10 || !smp_user_nz(k) || !flash_xip_on() || pool.size[k] < 4096u) { ed_err(ED_ERR_BAD); return; }
            const uint8_t *w = WIN_AT(pool.at[k]);
            for (int i = 0; i < 4096; i++) sbuf[i] = w[i];
            for (int i = 0; i < 8; i++) { uint8_t c = r[2 + i]; sbuf[8 + i] = c >= 'a' && c <= 'z' ? (uint8_t)(c - 32) : c & 127; }
            smp_user_drop(k); snd_kill(&S);
            ed_sm.on = 1; ed_sm.k = (uint8_t)k; ed_sm.at = pool.at[k]; ed_sm.size = pool.size[k]; ed_sm.phase = 2;
            if (ed_job(ed_sm.at, 0, sbuf, 4096, 1)) { ed_sm.on = 0; ed_sm.phase = 0; smp_user_scan(k, w, ed_sm.size); ed_err(ED_ERR_FLASH); }
            return;
        }
        if (sub == 1 || sub == 4) {                           /* BEGIN total(u32: header and data), ERASE: the slot out, the directory written */
            uint32_t at = 0, need = 0;
            if (sub == 1) {
                uint32_t total = n >= 6 ? ed_r32(r + 2) : 0u;
                if (total < 512u + 1u) { ed_err(ED_ERR_BAD); return; }
                at = pool_place(&pool, k, total);
                if (!at) { ed_err(ED_ERR_FULL); return; }
                need = (total + POOL_SECT - 1u) / POOL_SECT * POOL_SECT;
            }
            smp_user_drop(k); snd_kill(&S);
            ed_sm.on = sub == 1; ed_sm.k = (uint8_t)k; ed_sm.cur = 0; ed_sm.got = 0; ed_sm.crc = 0; ed_sm.phase = 0; ed_sm.buf = 0; ed_sm.half = 0;
            ed_sm.at = at; ed_sm.size = need;
            for (int i = 0; i < 8192; i++) sbuf[i] = 0xFF;
            ed_pool = pool; ed_pool.at[k] = at; ed_pool.size[k] = need;
            if (pool_dir_job()) { ed_sm.on = 0; ed_sm.phase = 0; ed_err(ED_ERR_FLASH); }
            return;
        }
        if (!ed_sm.on || ed_sm.k != k) { ed_err(ED_ERR_BAD); return; }
        if (sub == 2) {                                       /* DATA: off (from the data's start), bytes */
            if (n < 6) { ed_err(ED_ERR_BAD); return; }
            uint32_t off = ed_r32(r + 2), m = n - 6;
            if (ed_sm.phase || off != ed_sm.got || 512u + off + m > ed_sm.size) { ed_err(ED_ERR_BAD); return; }
            const uint8_t *d = r + 6;
            ed_sm.crc = crc32_ieee(ed_sm.crc, d, m);
            uint32_t abs = 512u + off, flush = 0xFFFFFFFFu, fbuf = 0;
            for (uint32_t i = 0; i < m; i++, abs++) {
                uint32_t sec = abs / 4096u, at = abs % 4096u;
                if (sec != ed_sm.cur) { ed_sm.cur = (uint8_t)sec; ed_sm.buf ^= 1u; for (int j = 0; j < 4096; j++) sbuf[ed_sm.buf * 4096u + (uint32_t)j] = 0xFF; }
                sbuf[ed_sm.buf * 4096u + at] = d[i];
                if (at == 4095u) { flush = sec; fbuf = ed_sm.buf; }
            }
            ed_sm.got += m;
            ed_w32(ed_rep + 2, ed_sm.got); ed_rep_n = 6;
            if (flush != 0xFFFFFFFFu) {                       /* a sector full: written (the next one's bytes in the other half) */
                uint32_t from = flush ? 0u : 512u;
                if (ed_job(ed_sm.at + flush * 4096u, from, sbuf + fbuf * 4096u + from, 4096u - from, flush != 0)) { ed_sm.on = 0; ed_err(ED_ERR_FLASH); }
                return;
            }
            for (uint32_t i = 0; i < ed_rep_n; i++) r[i] = ed_rep[i];
            ed_send(cmd, ed_rep_n); return;
        }
        if (sub == 3) {                                       /* END: the header (480 bytes): checked, then the last data, then it */
            if (n < 2 + 480) { ed_err(ED_ERR_BAD); return; }
            uint8_t *h = sbuf + 8192;
            for (int i = 0; i < 480; i++) h[i] = r[2 + i];
            uint32_t len = h[16] | h[17] << 8 | h[18] << 16 | (uint32_t)h[19] << 24, crc = h[20] | h[21] << 8 | h[22] << 16 | (uint32_t)h[23] << 24;
            if (ed_sm.phase || !smp_user_head_ok(h, ed_sm.size) || len != ed_sm.got || crc != ed_sm.crc) { ed_sm.on = 0; ed_err(ED_ERR_CRC); return; }
            uint32_t abs = 512u + ed_sm.got;
            ed_sm.phase = 1;
            if (abs % 4096u) {                                /* the last sector, part full */
                uint32_t sec = abs / 4096u, from = sec ? 0u : 512u;
                if (ed_job(ed_sm.at + sec * 4096u, from, sbuf + ed_sm.buf * 4096u + from, abs % 4096u - from, sec != 0)) { ed_sm.on = 0; ed_err(ED_ERR_FLASH); }
                return;
            }
            ed_sm.phase = 2;
            if (ed_job(ed_sm.at, 0, h, 480, 0)) { ed_sm.on = 0; ed_err(ED_ERR_FLASH); }
            return;
        }
        ed_err(ED_ERR_BAD); return;
    }
    case ED_NOTES: {                                          /* a pattern rewritten (the piano roll), its notes as ED_PATTERN gives them */
        if (n < 7) { ed_err(ED_ERR_BAD); return; }
        int t = r[0], pt = r[1], first = r[2] | r[3] << 8, steps = r[4] | r[5] << 8, cnt = r[6];
        if (t >= NTRK || (pt != 255 && pt >= SEQ_NPAT) || (uint32_t)(7 + 8 * cnt) > n) { ed_err(ED_ERR_BAD); return; }
        if (pt == 255) pt = Q.t[t].cur;
        int tot = seq_pat_put(&Q, t, pt, first, steps, r + 7, cnt);
        r[1] = (uint8_t)pt; ed_w16(r + 2, tot); ed_send(cmd, 4); return;
    }
    case ED_LOCKS: {                                          /* a pattern's locks, all of them */
        if (n < 3) { ed_err(ED_ERR_BAD); return; }
        int t = r[0], pt = r[1] == 255 && r[0] < NTRK ? Q.t[r[0]].cur : r[1], cnt = r[2];
        if (t >= NTRK || pt >= SEQ_NPAT || (uint32_t)(3 + 3 * cnt) > n) { ed_err(ED_ERR_BAD); return; }
        seq_locks_put(&Q, t, pt, r + 3, cnt);
        r[1] = (uint8_t)pt; r[2] = Q.t[t].pat[pt].nlock; ed_send(cmd, 3); return;
    }
    case ED_SONG: {                                           /* the song: read (first), or written (first, total, entries) */
        if (n < 1) { ed_err(ED_ERR_BAD); return; }
        int first = r[0];
        if (n >= 4) {                                         /* write: first, total, len (bars, u16), then 8 bytes an entry */
            int total = r[1], cnt = (int)(n - 4) / 8;
            if (total > SEQ_SONG || first + cnt > SEQ_SONG) { ed_err(ED_ERR_BAD); return; }
            for (int i = 0; i < cnt; i++) {
                const uint8_t *o = r + 4 + 8 * i; seq_song_ev *e = &Q.song[first + i];
                e->bar = (uint16_t)(o[0] | o[1] << 8); e->mute = o[2];
                for (int k = 0; k < SEQ_NTRK; k++) e->pat[k] = (uint8_t)(o[3 + k] < SEQ_NPAT ? o[3 + k] : 0);
            }
            Q.song_n = (uint16_t)total; Q.song_len = (uint16_t)(r[2] | r[3] << 8);
        }
        int cnt = Q.song_n - first; cnt = cnt < 0 ? 0 : cnt > 60 ? 60 : cnt;
        r[0] = (uint8_t)first; r[1] = (uint8_t)Q.song_n; ed_w16(r + 2, Q.song_len); r[4] = Q.song_play; r[5] = Q.song_rec; r[6] = (uint8_t)cnt;
        for (int i = 0; i < cnt; i++) { const seq_song_ev *e = &Q.song[first + i]; uint8_t *o = r + 7 + 8 * i; ed_w16(o, e->bar); o[2] = e->mute; for (int k = 0; k < SEQ_NTRK; k++) o[3 + k] = e->pat[k]; }
        ed_send(cmd, 7 + 8 * (uint32_t)cnt); return;
    }
    case ED_HOME: {                                           /* the settings, the shared effects, each track's DIST: a value has an id, (id, value) sets one; the answer: each at its id */
        if (n >= 2) {
            int id = r[0], v = r[1];
            if (id < HS_N) { if (v <= HS_MAX[id]) { hs[id] = (uint8_t)v; home_apply(); } }
            else switch (id) {
            case 32: MC.in = (uint8_t)v; break; case 33: MC.sync = (uint8_t)v; break; case 34: MC.out = (uint8_t)v; break;
            case 35: MC.clk_out = (uint8_t)v; break; case 36: MC.dmap = (uint8_t)v; break;
            case 37: m_rmch = (uint8_t)own_ch(v); break; case 38: m_fxch = (uint8_t)own_ch(v); break;
            case 39: if (v >= 1 && v <= 12) { m_bend = (uint8_t)v; } break;
            case 41: if (v < NDIV) dly_div = v; break;
            case 42: case 43: case 44: case 45: if (v <= 127) { fxv[id - 42] = (uint8_t)v; fxv_apply(); } break;
            case 50: if (v < GB_CHO_N) { fxv[4] = (uint8_t)v; fxv_apply(); } break;      /* the chorus's TYPE TONE DEPTH; from 53 each track's DIST: TYPE TONE MIX */
            case 51: if (v <= 127) { fxv[5] = (uint8_t)v; fxv_apply(); } break; case 52: if (v <= 100) S.cho_depth = (float)v * 0.01f; break;
            case 69: S.dly_fb = dly_fdbk((float)v * 0.01f); break; case 70: S.dly_pp = v == 1; break; case 71: S.rev_fb = rev_size((float)v * 0.01f); break;   /* the delay's FDBK, PING; the reverb's SIZE */
            case 46: rec_mode = (uint8_t)(v == 1); break; case 47: rec_keep = (uint8_t)(v == 1); break; case 48: rec_count = (uint8_t)(v == 1); break;
            case 72: if (v < RW_N) rec_wr = (uint8_t)v; break; case 73: if (v < SEQ_NPASS && !Q.recording) Q.rec_pass = (uint8_t)v; break;
            default: if (id >= 53 && id < 53 + 3 * NTRK) { gb_track *k = &S.trk[(id - 53) / 3]; int w = (id - 53) % 3;
                    if (w == 0 && v < GB_DST_N) k->dst_type = (uint8_t)v; else if (w == 1 && v <= 127) k->dst_tone = (uint8_t)v; else if (w == 2 && v <= 127) k->dst_mix = (uint8_t)v; }
                break;
            }
            midi_cfg_check(&MC);
        }
        memset(r, 0, 74); memcpy(r, hs, HS_N); r[72] = rec_wr; r[73] = Q.rec_pass;
        r[32] = MC.in; r[33] = MC.sync; r[34] = MC.out; r[35] = MC.clk_out; r[36] = MC.dmap; r[37] = m_rmch; r[38] = m_fxch; r[39] = m_bend;
        r[40] = (uint8_t)cal_ok; r[49] = (uint8_t)ml_count();       /* (read only, as 65..68) */
        r[41] = (uint8_t)dly_div; memcpy(r + 42, fxv, 4); r[46] = rec_mode; r[47] = rec_keep; r[48] = rec_count; r[50] = fxv[4]; r[51] = fxv[5]; r[52] = (uint8_t)pc(S.cho_depth);
        for (int t = 0; t < NTRK; t++) { const gb_track *k = &S.trk[t]; uint8_t *o = r + 53 + 3 * t; o[0] = k->dst_type; o[1] = k->dst_tone; o[2] = k->dst_mix; r[65 + t] = (uint8_t)gb_pv(base[t], SP_DIST); }
        r[69] = (uint8_t)pc(S.dly_fb); r[70] = S.dly_pp; r[71] = (uint8_t)pc(S.rev_fb);
        ed_send(cmd, 74); return;
    }
    case ED_NAMES: {                                          /* lists, 36 entries at most an answer: 2 your sounds, 3 the kinds, 4 the clips' sounds, 5 the scenes,
                                                               * 6 the clips' names, 7 PULSE's 16 sounds', 8 + t the sounds of track t (ed_sounds) */
        if (n < 3) { ed_err(ED_ERR_BAD); return; }
        int kind = r[0], first = r[1] | r[2] << 8, total = kind == 2 ? US_N : kind == 3 ? K_N : kind == 5 ? SEQ_NPAT : kind == 4 || kind == 6 ? NTRK * SEQ_NPAT : kind == 7 ? 16 : 0;
        if (kind >= 8 && kind < 8 + NTRK) total = ed_sounds(kind - 8, first, r + 6);
        int cnt = clampi(total - first, 0, ED_NAMES_N);
        for (int i = 0; i < cnt && kind < 8; i++) {
            uint8_t *o = r + 6 + 15 * i; int k = first + i, t = k / SEQ_NPAT, pt = k % SEQ_NPAT;
            if (kind == 2) ed_item(o, us_used(k), us_name(k));
            else if (kind == 3) ed_item(o, 0, gb_kind_name[k]);
            else if (kind == 7) ed_item(o, 0, pad_name(k));
            else if (kind == 4) { int ps = pt == PS.cur[t] ? preset_of[t] : PS.s[t][pt].preset, f = preset_origin(ps); ed_item(o, ps < -1 ? f | 0x8000 : f, pt == PS.cur[t] ? trk_snd(t) : f < 0 ? "OWN SOUND" : snd_name(f)); }
            else if (kind == 5) { for (int j = 0; j < 13; j++) o[2 + j] = j < 6 ? scn[k][j] : 0; o[0] = scn[k][6]; o[1] = 0; }   /* (its colour, its name) */
            else { for (int j = 0; j < 13; j++) o[2 + j] = j < PRJ_CLN ? cln[t][pt][j] : 0; o[0] = o[1] = 0; }
        }
        r[0] = (uint8_t)kind; ed_w16(r + 1, first); ed_w16(r + 3, total); r[5] = (uint8_t)cnt;
        ed_send(cmd, 6 + 15 * (uint32_t)cnt); return;
    }
    case ED_LIVE: {                                           /* the LIVE page: an action (op, args), then the state */
        int op = n ? r[0] : 0;
        int a = n > 1 ? r[1] : 0, b = n > 2 ? r[2] : 0, c = n > 3 ? r[3] : 0;
        switch (op) {
        case 1: if (a < 14) { uint32_t m = 1u << a; if (b) { if (!(eb_held & m)) eb_pr |= m; eb_held |= m; } else if (eb_held & m) { eb_held &= ~m; eb_rel |= m; } } break;   /* a button */
        case 2: if (a < 27) { uint32_t m = 1u << a; if (b) { if (!(ek_held & m)) ek_pr |= m; ek_held |= m; } else if (ek_held & m) { ek_held &= ~m; ek_rel |= m; } } break;   /* a key */
        case 3: if (a < 7) ee[a] = (int8_t)(ee[a] + (int8_t)b); break;                                    /* a knob, b clicks */
        case 4: if (a < NTRK) {                                                                           /* the mix */
                gb_track *k = &S.trk[a]; float x = (float)c * (1.0f / 127.0f);
                if (b == 0) sm_set(&k->level, x);
                else if (b == 1) sm_set(&k->pan, x); else if (b == 2) sm_set(&k->send_cho, x); else if (b == 3) sm_set(&k->send_dly, x);
                else if (b == 4) sm_set(&k->send_rev, x); else if (b == 5) sm_set(&k->filt, ((float)c - 64.0f) * (1.0f / 63.0f));
                else if (b == 6) seq_mute(&Q, a, c != 0); else if (b == 7) solo[a] = (uint8_t)(c != 0);
                else if (b == 8) { gb_patch_set(&k->patch, SP_DIST, c); base[a][SP_DIST] = k->patch.p[SP_DIST]; }
            } break;
        case 5: if (a < 2) transport(a); else transport(!Q.playing); break;                              /* PLAY */
        case 6: if (b < SEQ_NPAT) { int one = a < NTRK ? a : -1; seq_queue(&Q, one, b); clip_back(one); } break;   /* a pattern, next */
        case 7: if (a < 27) { mfx_key = a; snd_punch(&S, punch_of_key(a)); } else { mfx_key = -1; if (punch_key < 0) snd_punch(&S, -1); } break;
        case 8: ed_mst = a < 127 ? a : -1; break;                                                         /* the master */
        case 9: if (a < NTRK && a != trk) select_track(a); break;
        case 10: if (a < NTRK && snd_load(a, b | c << 8)) snd_say(a); break;                              /* a track's sound */
        case 17: { int tf = a >> 4, pf = a & 15, tt = b >> 4, pt = b & 15;           /* a clip's sound to another clip */
                 if (tf < NTRK && tt < NTRK && pf < SEQ_NPAT && pt < SEQ_NPAT && is_drum(tf) == is_drum(tt) && (tf == tt || trk_takes(tt, PS.s[tf][pf].engine))) {
                     ps_keep(tf); ps_keep(tt); PS.s[tt][pt] = PS.s[tf][pf]; if (is_drum(tt)) PS.d[pt] = PS.d[pf];
                     if (pt == PS.cur[tt]) ps_give(&PS, tt, pt, &S.trk[tt].patch, base[tt], &preset_of[tt]);
                 } } break;
        case 18: { int t = a >> 4, pt = a & 15;                                       /* a clip's sound; the track's own, if another clip plays, as it was */
                 if (t < NTRK && pt < SEQ_NPAT) {
                     int cur = PS.cur[t]; harm_cfg h = harm[t]; arp_cfg ar = arpc[t];
                     ps_keep(t);
                     if (snd_load(t, b | c << 8) && pt != cur) {
                         ps_take(&PS, t, pt, &S.trk[t].patch, base[t], preset_of[t]); ps_give(&PS, t, cur, &S.trk[t].patch, base[t], &preset_of[t]);
                         harm[t] = h; arpc[t] = ar;
                     }
                 } } break;
        case 11: { int dt = -1; for (int t = 0; t < NTRK; t++) if (is_drum(t)) dt = t;      /* a drum pad's TUNE, DECAY */
                 if (dt >= 0 && a < 16) { gb_patch *p = &S.trk[dt].patch; int tu = (int8_t)b, de = (int8_t)c; p->dtune[a] = (int8_t)(tu < -8 ? -8 : tu > 7 ? 7 : tu); p->ddec[a] = gb_dpack(de, gb_dlev(p->ddec[a])); } } break;   /* (its level kept) */
        case 20: if (b == 1 && a && a <= UKIT_N) { kit_clear(a - 1); if (kit_now() == a) kit_choose(a); } else if (!b) kit_choose(a); break;   /* PULSE's kit a: played; b 1: yours, back to INIT */
        case 24: if ((a >> 4) < NTRK) ed_name(cln[a >> 4][a & 15], PRJ_CLN, r + 2, n > 2 ? n - 2 : 0); break;            /* a clip's name (track << 4 | clip), r[2..7] */
        case 23: if (a < SEQ_NPAT) {                      /* a scene's colour b (0..8), its name r[3..8] (A-Z 0-9 signs) */
                 scn[a][6] = (uint8_t)(b <= 8 ? b : 0); ed_name(scn[a], 6, r + 3, n > 3 ? n - 3 : 0);
             } break;
        case 21: song_key(a); break;                                                                       /* SONG / SONG REC */
        case 22: ed_tone(a, b, 0); break;                                                                 /* GLUE COLOUR DUCK */
        case 25: if (saving || sbuf_held()) { ed_err(ED_ERR_BUSY); return; }                               /* track a's sound kept in your place b, its kind c, its name r[4..] */
                 if (a < NTRK && b < US_N && c < K_N) { char nm[13]; ed_name((uint8_t *)nm, 12, r + 4, n > 4 ? n - 4 : 0); nm[12] = 0; user_save(b, a, c, nm); } break;
        case 12: ed_thr = (uint8_t)(a & 3u); break;                                                        /* the throws */
        case 13: { int bp = a | b << 8; if (bp >= 300 && bp <= 3000) seq_set_bpm(&Q, (float)bp * 0.1f); if (c <= 100) Q.swing = (uint8_t)c; } break;
        case 14: if (a <= 100) S.dust = (float)a * 0.01f; if (b <= 100) S.duck = (float)b * 0.01f; if (c <= 200) sm_set(&S.mfilt, ((float)c - 100.0f) * 0.01f); break;
        case 15: if (a == 0 || a == 1) seq_fill(&Q, a); else if (a == 2) seq_fill_next_bar(&Q); break;
        case 16: if (a < NTRK) { seq_track *st = &Q.t[a];                                                  /* a track's DIV GATE SWING QUANT, its pattern's length */
                 if (b == 0 && c < SEQ_NDIV) st->div = (uint8_t)c; else if (b == 1 && c >= 10 && c <= 200) st->gate = (uint8_t)c;
                 else if (b == 2 && c <= 100) st->swing = (uint8_t)c; else if (b == 3 && c <= 100) st->quant = (uint8_t)c;
                 else if (b == 4 && c >= 1 && c <= SEQ_MAXSTEPS) st->pat[st->cur].steps = (uint16_t)c; } break;
        default: break;
        }
        if (op == 19) ed_cell(a, b, c, r + 1 + 45 + 22 * NTRK + 26);   /* a PULSE cell: set, then read (its kit in the state) */
        /* the state */
        uint8_t *o = r + 1;
        o[0] = (uint8_t)((Q.playing ? 1 : 0) | (Q.recording ? 2 : 0) | (recording_armed ? 4 : 0) | (Q.song_play ? 8 : 0) | (Q.song_rec ? 16 : 0) | (Q.fill ? 32 : 0) | (countin ? 64 : 0) | (Q.song_n ? 128 : 0));
        ed_w16(o + 1, (int)(Q.bpm * 10.0f + 0.5f));
        uint32_t bar = (uint32_t)(Q.pos / ((uint64_t)SEQ_BAR << 16)), beat = (uint32_t)((Q.pos >> 16) % SEQ_BAR) / (4 * SEQ_TPS);
        ed_w16(o + 3, (int)bar); o[5] = (uint8_t)beat; o[6] = (uint8_t)trk; o[8] = (uint8_t)proj_used;
        o[7] = 0; for (int i = 0; i < 16; i++) o[7] = (uint8_t)(o[7] * 7u + S.trk[MIDI_DRUM_TRACK].patch.dv[i][0]);   /* (another one: PULSE's sounds have other names, ED_NAMES 7) */
        o[9] = (uint8_t)load_avg; o[10] = (uint8_t)(load_peak > 255 ? 255 : load_peak); o[11] = (uint8_t)snd_voices(&S);
        o[12] = (uint8_t)(ed_mst < 0 ? 255 : ed_mst); o[13] = (uint8_t)(mfx_key >= 0 ? mfx_key : punch_key >= 0 ? punch_key : 255);
        o[14] = (uint8_t)(S.dust * 100.0f + 0.5f); o[15] = (uint8_t)(S.duck * 100.0f + 0.5f); o[16] = (uint8_t)(S.mfilt.tgt * 100.0f + 100.5f);
        o[17] = Q.swing; o[18] = ed_thr; o[19] = (uint8_t)msg_gen; o[20] = (uint8_t)(msg_live ? 1 + msg_bad : info_live ? 1 : 0);
        { const char *m = msg_live ? msg : info; for (int i = 0; i < 24; i++) o[21 + i] = (uint8_t)m[i]; }   /* (the editor shows both kinds) */
        uint8_t *q = o + 45;
        for (int t = 0; t < NTRK; t++, q += 22) {
            const gb_track *k = &S.trk[t]; const seq_track *st = &Q.t[t];
            q[0] = st->cur; q[1] = st->next; q[2] = st->mute != 0; q[3] = solo[t];
            q[4] = (uint8_t)(k->level.tgt * 127.0f + 0.5f); q[5] = (uint8_t)(k->pan.tgt * 127.0f + 0.5f);
            q[6] = (uint8_t)(k->send_cho.tgt * 127.0f + 0.5f); q[7] = (uint8_t)(k->send_dly.tgt * 127.0f + 0.5f); q[8] = (uint8_t)(k->send_rev.tgt * 127.0f + 0.5f);
            q[9] = (uint8_t)(k->filt.tgt * 63.0f + 64.5f); q[10] = k->patch.engine; ed_w16(q + 11, preset_of[t] < -1 ? 0x8000 | preset_origin(preset_of[t]) : preset_of[t] < 0 ? 0xFFFF : preset_of[t]);
            float mt = k->meter; q[13] = (uint8_t)(mt <= 0.0f ? 0 : mt >= 1.0f ? 127 : (int)(mt * 127.0f));
            uint16_t used = 0; for (int i = 0; i < SEQ_NPAT; i++) if (st->pat[i].n) used |= (uint16_t)(1u << i);
            ed_w16(q + 14, used); q[16] = (uint8_t)(Q.playing ? seq_step_of(&Q, t) : 255); q[17] = (uint8_t)st->pat[st->cur].steps;
            q[18] = st->div; q[19] = st->gate; q[20] = st->swing; q[21] = st->quant;
        }
        {   /* the drum pads' TUNE (+8) and DECAY (+4), a nibble each */
            int dt = -1; for (int t = 0; t < NTRK; t++) if (is_drum(t)) dt = t;
            for (int i = 0; i < 16; i++) q[i] = dt < 0 ? 0x84 : (uint8_t)((S.trk[dt].patch.dtune[i] + 8) << 4 | (GB_DDEC(S.trk[dt].patch.ddec[i]) + 4));
        }
        q[16] = (uint8_t)kit_now(); for (int k = 0; k < UKIT_N; k++) q[16] |= (uint8_t)(!kit_blank(k) << (4 + k));   /* the kit played; those of yours used, a bit each */
        ed_tone(0, 0, q + 17);                                                                            /* GLUE COLOUR DUCK, as op 22 */
        r[0] = (uint8_t)op;
        if (op == 19) { ed_send(cmd, 1 + 45 + 22 * NTRK + 17 + 9 + 1 + 16 + 8 * (GB_DK_N + 1)); return; }
        ed_send(cmd, 1 + 45 + 22 * NTRK + 17 + 9); return;
    }
    default: ed_err(ED_ERR_BAD); return;
    }
}
/* a flash job of the editor done (ok) or failed: the next step, or the answer */
COLD static void ed_bank_apply(void);
COLD static void ed_job_done(int ok)
{
    if (ed_bk.phase) {                                        /* your FM6 bank: in the flash, now it plays */
        if (ok && ed_bk.phase == 1) { ed_bk.phase = 3; if (!ed_job(ed_bk.at + POOL_SECT, 0, sbuf + POOL_SECT, XB_LEN - POOL_SECT, 1)) return; ok = 0; }   /* its second sector */
        if (ok && ed_bk.phase == 3 && ed_bk.dir) { ed_bk.phase = 2; if (!pool_dir_job()) return; ok = 0; }   /* the pool's directory: where it is */
        if (ok && ed_bk.phase == 2) { ed_pool.from = pool_next_at(&pool) == POOL_DIR_A ? 0u : 1u; pool = ed_pool; }
        ed_bk.phase = 0; ed_sm.phase = 0;                     /* (pool_dir_job's mark: else the samples stay "busy" until a restart) */
        if (!ok) { ed_err(ED_ERR_FLASH); return; }
        ed_bank_apply();
        for (uint32_t i = 0; i < ed_rep_n; i++) ed_raw[i] = ed_rep[i];
        ed_send(ed_rep_cmd, ed_rep_n); return;
    }
    if (ed_sm.size) flash_xip_forget(ed_sm.at, ed_sm.size);
    if (!ok) { ed_sm.on = 0; ed_sm.phase = 0; ed_err(ED_ERR_FLASH); return; }
    if (ed_sm.phase == 3) {                                   /* the directory written: it counts */
        ed_sm.phase = 0;
        ed_pool.from = pool_next_at(&pool) == POOL_DIR_A ? 0u : 1u; pool = ed_pool;
        if (ed_sm.on && ed_job(ed_sm.at, 0, sbuf, 0, 1)) { ed_sm.on = 0; ed_err(ED_ERR_FLASH); return; }   /* BEGIN: its first sector erased (its answer then) */
        if (ed_sm.on) return;
        for (uint32_t i = 0; i < ed_rep_n; i++) ed_raw[i] = ed_rep[i];   /* ERASE: done */
        ed_send(ed_rep_cmd, ed_rep_n); return;
    }
    if (ed_sm.phase == 1) {                                   /* END: the last data written, now the header */
        ed_sm.phase = 2;
        if (ed_job(ed_sm.at, 0, sbuf + 8192, 480, 0)) { ed_sm.on = 0; ed_err(ED_ERR_FLASH); }
        return;
    }
    if (ed_sm.phase == 2) {                                   /* the header: the slot is there */
        ed_sm.phase = 0; ed_sm.on = 0;
        flash_xip_forget(ed_sm.at, ed_sm.size);
        smp_user_scan(ed_sm.k, WIN_AT(ed_sm.at), ed_sm.size);
        kit_sheet_sent(ed_sm.k + 1);                         /* DUST plays it: as sent */
        ed_rep[2] = (uint8_t)smp_user_nz(ed_sm.k); ed_rep_n = 3;
        say_imp(!smp_user_nz(ed_sm.k) ? "SAMPLE: BAD SLOT" : ed_rep[0] == 6 ? "SAMPLE RENAMED" : "SAMPLE RECEIVED");
    }
    for (uint32_t i = 0; i < ed_rep_n; i++) ed_raw[i] = ed_rep[i];
    ed_send(ed_rep_cmd, ed_rep_n);
}
/* an image just written (sbuf still holds it): it plays from now */
COLD static void ed_bank_apply(void)
{
    {
        int b = ed_bk.which;
        if (ed_bk.at) flash_xip_forget(ed_bk.at, 2u * POOL_SECT);
        fb_read(b, ed_bk.at);
        for (int t = 0; t < NTRK; t++) { fm6_tried[t] = -1; if (S.trk[t].patch.engine == ENG_FM6 && fm6_ptch(t) >= FM6_NFACTORY) fm6_user_id[t] = -1; }
        char m[40], *q = put_s(m, sb_cat_name(SB_BANK + b)); q = put_s(q, " SAVED"); *q = 0;
        say_imp(m);
    }
}
COLD static int plus_held(void)                                    /* CHORD+: the black keys held */
{
    uint32_t keys = (panel_keys() | ek_held); int pl = 0;
    for (int k = 0; k < 27; k++) if (keys & (1u << k)) pl |= harm_plus_of_key(k);
    return pl;
}
COLD static int notes_for_key(int k, uint8_t *out)                 /* what a key plays on the current track */
{
    if (is_drum(trk)) { out[0] = (uint8_t)drum_note_of_key(k); return 1; }
    if (is_slice(trk)) { if (white_of[k] < 0) return 0; out[0] = (uint8_t)slice_note_of_key(k); return 1; }   /* (a slice a white key, the pads: no scale, no chord; the black keys free) */
    if (om_keys(trk)) return om_notes(53 + k, oct, SPV_POINT, out);
    int nn = harm_notes(&harm[trk], k, oct, harm[trk].chord != CH_OFF ? plus_held() : 0, out);
    if (vlead[trk] && nn > 1 && last_chord_n[trk] > 1) {      /* VLEAD: each note to the octave nearest the last chord */
        int c = 0; for (int i = 0; i < last_chord_n[trk]; i++) c += last_chord[trk][i];
        c /= last_chord_n[trk];
        for (int i = 0; i < nn; i++) { int x = out[i]; while (x - c > 6 && x >= 12) x -= 12; while (c - x > 6 && x <= 115) x += 12; out[i] = (uint8_t)x; }
        for (int i = 1; i < nn; i++) { uint8_t x = out[i]; int j = i; while (j > 0 && out[j - 1] > x) { out[j] = out[j - 1]; j--; } out[j] = x; }
        for (int i = 1; i < nn; i++) if (out[i] == out[i - 1] && out[i] <= 115) out[i] += 12;   /* (no note twice) */
    }
    return nn;
}
/* the step written with the last chord played (on) or taken off (!on) */
COLD static void step_write(int st, int on)
{
    for (int i = 0; i < last_chord_n[trk]; i++)
        if (on != seq_step_has(&Q, trk, st, last_chord[trk][i])) seq_step_toggle(&Q, trk, st, last_chord[trk][i], 100);
}
static uint32_t t_half;                     /* when the last half started (for the recording's delay) */
static uint32_t latency_frames(void)
{
    /* the half we filled last plays after the one playing now: what is heard is behind the sequencer by the
     * rest of the playing half plus a whole half; plus ~2 ms for the key's scan and debounce */
    uint32_t el = (time_ticks() - t_half) / lsb;                              /* us */
    uint32_t el_f = el * 441u / 10000u; if (el_f > HALF_FRAMES) el_f = HALF_FRAMES;
    return 2u * HALF_FRAMES - el_f + 90u;
}
/* a column's lights: the faint ones glow_us of its turn, the full ones all of it (hal/fm1/panel.c, from the interrupt) */
static uint8_t glow_us = 5;
/* the layer the keys belong to: the button held, else the page open when they are its own (CLIPS, SONG, PUNCH, MUTE); 0: they play */
COLD static uint32_t keys_lay(void)
{
    uint32_t l = lay();
    return l ? l : sticky == PG_CLIPS || sticky == PG_SONG ? 1u << BTN_SAVE : sticky == PG_PUNCH ? 1u << BTN_FX : sticky == PG_MUTE ? 1u << BTN_GLO : 0;
}
COLD static void glow4(void) { for (int w = 0; w < 16; w += 4) panel_glow(14 + white_key[w]); }   /* a landmark: one white key in four, faint */
COLD static void leds(void)
{
    uint32_t bl = time_ticks() / (125000u * lsb), L = keys_lay();   /* (what blinks, by the clock: eighths of a second) */
    int slow = (bl >> 1) & 1u ? 4 : 0, dr = is_drum(trk);
    panel_glow_clear();                                  /* (faint: a few microseconds of each column's time: a full light now and then would flash) */
    for (int k = 0; k < 27; k++) panel_led(14 + k, 0);
    if ((L & (1u << BTN_SEQ)) || (!L && sticky == PG_GRID)) {   /* the 16 steps shown, the playhead */
        int at = Q.playing ? (int)seq_step_of(&Q, trk) - page * 16 : -1;
        int gd = dr || (!L && kit_on(trk));             /* (SEQ held on a KIT: its steps, whatever plays there) */
        seq_cells sc; seq_cells_get(&Q, trk, page * 16, gd ? gd_row() : -1, gd ? gd_kit() : 0, &sc);   /* (one pass, not 16) */
        for (int w = 0; w < 16; w++) panel_led(14 + white_key[w], (int)((sc.hit >> w) & 1u) != (w == at));
        glow4();
        if (gd) panel_led(14 + gd_black_key(), 1);   /* the black key of the sound picked */
    } else if (L & (1u << BTN_GLO)) {                    /* MUTE: what plays, lit; the solos, FILL, BAR */
        uint16_t dm = *dmute_p();
        for (int k = 0; k < 27; k++) {
            int w = white_of[k], b = black_of(k);
            panel_led(14 + k, w >= 0 ? !((dm >> w) & 1u) : b < 4 ? !Q.t[b].mute : b < 8 ? solo[b - 4] : b == 8 ? Q.fill : b == 9 && Q.fill_bar);
        }
    } else if (L & (1u << BTN_FX)) {                     /* PUNCH: the effect held */
        if (punch_key >= 0) panel_led(14 + punch_key, 1);
        glow4();
    } else if (L & (1u << BTN_SAVE)) {
        /* CLIPS, the keys as the grid: the clips that play alone lit, those waiting for the bar blinking, the others faint */
        for (int w = 0; w < 16; w++) {
            int r = ln_top + w % 4; const seq_track *q = &Q.t[w / 4];
            panel_level(14 + white_key[w], q->cur == r && q->cue ? slow : q->cur == r && Q.playing && !q->mute ? 4 : q->next == r ? slow : 1);
        }
        for (int b = 0; b < 4; b++) {                    /* a scene's black key as its clips */
            int r = ln_top + b, at = 0, wait = 0;
            for (int t = 0; t < NTRK; t++) { at += Q.t[t].cur == r && !Q.t[t].cue; wait += Q.t[t].next == r || (Q.t[t].cue && Q.t[t].cur == r); }
            panel_level(14 + DB_KEY[b], at == NTRK && Q.playing ? 4 : wait && at + wait >= NTRK ? slow : 1);
        }
    } else if (L & ((1u << BTN_HOME) | (1u << BTN_EDIT))) glow4();
    else {                                               /* the keys down, what the sequencer plays */
        uint32_t down = panel_keys() | ek_held;
        if (om_keys(trk)) om_lights();
        for (int k = 0; k < 27; k++) if ((down >> k) & 1u) panel_led(14 + k, 1);
        if (dr || hs[HS_NOTES]) {
            uint8_t now8 = (uint8_t)(time_ticks() / lsb >> 13);
            for (int k = 0; k < 27; k++) {
                if (!((lit_hit >> k) & 1u)) continue;
                if ((uint8_t)(now8 - lit_t[k]) < 13u || (!dr && ((lit_on >> k) & 1u))) panel_led(14 + k, 1);
                else lit_hit &= ~(1u << k);
            }
        }
        if (dr) glow4();
    }
    panel_led(BTN_PLAY, Q.playing && Q.tick % (4 * SEQ_TPS) < SEQ_TPS);
    panel_led(BTN_REC, Q.recording || (ft_on ? bl & 1u : recording_armed && ((bl >> 2) & 1u)));
    panel_led(BTN_OCT_DOWN, oct < 0); panel_led(BTN_OCT_UP, oct > 0);
    for (int b = 2; b < 12; b++) panel_led(b, slow && ((locked >> b) & 1u));    /* a locked layer blinks */
    if (menu_on) panel_led(BTN_HOME, slow != 0);              /* the menu open: HOME blinks */
    if (saving && saving_shown) panel_led(BTN_SAVE, bl & 1u);   /* writing: SAVE blinks fast, */
    else if (saved_kind == 1) panel_led(BTN_SAVE, 1);         /* written: lit 2 s */
    else if (unsaved && !(bl & 7u)) panel_led(BTN_SAVE, 1);   /* not yet in the flash: a flash a second */
    if (save_key >= 0) {                                 /* CLIPS' key of the clip copied: blinking, then two flashes */
        uint32_t ms = (time_ticks() - t_saved) / lsb / 1000u;
        if (saving) panel_level(14 + white_key[save_key], (bl & 1u) ? 4 : 0);
        else if (saved_kind == 1 && ms < 1000u) panel_level(14 + white_key[save_key], (ms / 250u) & 1u ? 0 : 4);
    }
    if (hs[HS_NOTES] && !dr) for (int k = 0; k < 27; k++) if (key_nn[k]) panel_led(14 + k, 1);   /* (MENU, NOTES: a synth track's sounding notes light their keys) */
    /* MENU, LIGHTS: for playing in the dark, every button glows, the keys too as KEYS says (the Cs, the white ones, all), at the LIGHTS
     * level (the part of a column's 40 us they are lit) */
    static const uint8_t GLOW[4] = { 5, 3, 6, 12 };
    glow_us = GLOW[hs[HS_LIGHTS] & 3]; panel_glow_us(glow_us);
    if (!hs[HS_LIGHTS]) return;
    for (int b = 0; b < 14; b++) panel_glow(b);
    for (int k = 0; k < 27; k++) if (hs[HS_KEYS] == 3 || (hs[HS_KEYS] == 2 && white_of[k] >= 0) || (hs[HS_KEYS] == 1 && (53 + k) % 12 == 0)) panel_glow(14 + k);
}
static uint32_t taps[4]; static int ntaps;
COLD static void tap_tempo(void)
{
    uint32_t now = time_ticks();
    if (ntaps && (uint32_t)(now - taps[(ntaps - 1) & 3]) > 2000000u * lsb) ntaps = 0;    /* a pause: start again */
    taps[ntaps & 3] = now; ntaps++;
    if (ntaps < 2) { say("TAP"); return; }
    int n = ntaps < 4 ? ntaps : 4;
    uint32_t span = taps[(ntaps - 1) & 3] - taps[(ntaps - n) & 3];
    float bpm = 60.0f * (float)(n - 1) * (float)lsb * 1000000.0f / (float)span;
    seq_set_bpm(&Q, (float)(int)(bpm + 0.5f));
    char b[16]; *put_u(put_s(b, "TAP "), (uint32_t)(Q.bpm + 0.5f)) = 0; say(b);
}
COLD static void one_undo(void) { if (!Q.batch) { Q.batch = 1; Q.batch_done = 0; } }   /* (what follows, until Q.batch is let go: one undo) */
/* ERASE (EDIT + a key held) while playing: the note out of each step the playhead passes, as an MPC does: hold the
 * hat's key for a bar and that bar's hats are gone (one undo for the hold) */
static uint8_t er_on[27], er_n[27], er_note[27][5]; static int16_t er_last[27];
COLD static void erase_pass(void)
{
    if (!Q.playing || !lay_on(BTN_EDIT)) { for (int k = 0; k < 27; k++) er_on[k] = 0; return; }
    uint32_t held = (panel_keys() | ek_held); int st = (int)seq_step_of(&Q, trk), any = 0;
    for (int k = 0; k < 27; k++) {
        if (!er_on[k]) continue;
        if (!((held >> k) & 1u)) { er_on[k] = 0; continue; }
        if (er_last[k] == st) continue;
        er_last[k] = (int16_t)st;
        for (int i = 0; i < er_n[k]; i++) if (seq_step_has(&Q, trk, st, er_note[k][i])) {
            one_undo(); seq_step_toggle(&Q, trk, st, er_note[k][i], 0); any = 1;
        }
    }
    if (any) say("ERASED");
}
static const char NO_ROOM[] = "CLIP MEMORY FULL";      /* (a clip: 128 notes; the 64 share 4096, and 1024 locks) */
/* LAUNCH: scene w (0..15), or track one's clip w, at the next bar, as it was left (an empty one: a new pattern, no notes,
 * the sound playing); held (PATTERNS' KNOB 4): what plays copied into it, notes and sound, then the project written */
/* launched: a stopped clip back on the bar. A scene leaves the tracks muted by hand (GLO > MUTE) silent; a
 * clip launched alone brings its track back */
COLD static void clip_back(int one)
{
    for (int t = 0; t < NTRK; t++) {
        seq_track *q = &Q.t[t];
        if ((one >= 0 && t != one) || !q->mute) continue;
        if (one >= 0) q->mute = SEQ_STOPPED;
        if (!Q.playing) q->mute &= (uint8_t)~SEQ_STOPPED; else if (q->mute & SEQ_STOPPED) q->cue = 2;
    }
}
COLD static void pat_go(int w, int held, int one)    /* (one: that track alone, -1 every track: the scene) */
{
    int from = Q.t[one >= 0 ? one : trk].cur, empty = 1, into = 0;
    char b[40], *p = one >= 0 ? put_s(put_s(b, TRK_NAME[one]), " ") : put_s(b, "SCENE "); p = put_u(p, (uint32_t)w + 1u);
    if (held) {                                       /* what plays saved into pattern w */
        for (int t = 0; t < NTRK; t++) {
            if (one >= 0 && t != one) continue;
            if (w == Q.t[t].cur) commit_trk(t);       /* (the one playing: saved as it is) */
            else if (seq_copy(&Q, t, Q.t[t].cur, w)) { ps_take(&PS, t, w, &S.trk[t].patch, base[t], preset_of[t]); into = 1; }
            else { say_bad(NO_ROOM); return; }
        }
        save_nocommit = into;                         /* (into another: the one playing stays as it was saved) */
        save_soon = 1; t_save_soon = time_ticks() - 1600001u * lsb; save_key = -1; saved_kind = 0;
        if (w != from) { p = put_s(p, " FROM "); p = put_u(p, (uint32_t)from + 1u); }
        p = put_s(p, " · SAVING"); *p = 0; say(b); return;
    }
    /* (as in Live) tapped: that clip at the next bar (stopped: at once), as it was left, its changes kept */
    for (int t = 0; t < NTRK; t++) {
        if (one >= 0 && t != one) continue;
        if (w == Q.t[t].cur) continue;
        if (!pat_used(t, w)) { if (!Q.t[t].pat[w].made) ps_take(&PS, t, w, &S.trk[t].patch, base[t], preset_of[t]); if (one >= 0) Q.t[t].pat[w].made = 1; }   /* a new one: the sound playing; a clip tapped: made */
        if (pat_used(t, w)) empty = 0;
    }
    seq_queue(&Q, one, w);
    clip_back(one);
    if (w != from) { if (empty) p = put_s(p, ": NEW"); p = put_s(p, Q.playing ? " ON THE BAR" : ""); }
    *p = 0; say(b);
}
/* the SONG screen's keys, the editor's SONG buttons too: 0 SONG / LOOP, 1 SONG REC (over a song: asked twice), 2 the same, asked by the page */
COLD static void song_key(int w)
{
    if (Q.song_rec) {                                    /* (either key ends it; the first one plays it) */
        seq_song_record(&Q, 0); say(Q.song_n ? "SONG KEPT" : "EMPTY SONG");
        if (w) return;
    }
    if (w) {
        if (w == 2 || go_again(24, Q.song_n ? "OVER THE SONG" : 0)) { seq_song_record(&Q, 1); say(Q.playing ? "SONG REC ON THE BAR" : "SONG REC: PRESS PLAY"); }
        return;
    }
    if (!Q.song_n || !Q.song_len) { say_bad("NO SONG YET"); return; }
    seq_song_play_from(&Q, !Q.song_play, sg_cur);        /* (from the LINE shown, to hear an edit, then round to line 1) */
    char b[28]; *put_u(put_s(b, "SONG FROM LINE "), (uint32_t)sg_cur + 1u) = 0;
    say(!Q.song_play ? "LOOP" : Q.song_from ? b : Q.playing ? "SONG ON THE BAR" : "SONG: PRESS PLAY");
}
/* a clip (or a scene) back as it was when launched or last saved, at once: held + the F# on the right */
COLD static void back_as_saved(int row, int one)
{
    for (int t = 0; t < NTRK; t++) if ((one < 0 || t == one) && Q.t[t].cur == row) {
        keep_take(t); ps_give(&PS, t, row, &S.trk[t].patch, base[t], &preset_of[t]); Q.t[t].lock_step = -1;
    }
    say("AS SAVED");
}
/* LAUNCH's keys: key k -> its scene (row) and its track (one; -1 the whole scene); 0: not one of them */
static int ln_key(int k, int *row, int *one)
{
    /* the white keys four a track (1-4 DUST, 5-8 HALO, 9-12 ACID, 13-16 PULSE), its four scenes from ln_top; the
     * first four black keys those scenes; the black keys on the right left for the editing */
    int w = white_of[k], bw = w < 0 && k > 0 ? white_of[k - 1] : -1;
    if (w < 0 && (bw < 0 || bw > 4 || bw == 3)) return 0;
    *row = ln_top + (w >= 0 ? w % 4 : bw < 3 ? bw : 3); *one = w >= 0 ? w / 4 : -1;
    return *row < SEQ_NPAT;
}
/* LAUNCH, a clip (or a scene) held + a knob: KNOB 1 ERASE (an empty cell again), KNOB 2 LENGTH x2 / half,
 * KNOB 3 PITCH (semitones, not the drums), KNOB 4 SHIFT (a step later / earlier); a clip's hold: one undo (EDIT + OCT-) */
static int8_t ln_acc[2];                             /* (PITCH, SHIFT: the hold's sums, shown) */
/* what the last ERASE took beside the notes: its gesture (seq_hist.g), the clips' names, the tracks it stopped (bits) */
static struct { uint16_t g; uint8_t row, stop; char nm[NTRK][PRJ_CLN]; } er;
/* what would lose something is asked twice: the same again within 3 s does it (what 0: nothing to lose, done at once). A knob's turn that goes on
 * is no answer, asks nothing again, does nothing twice */
COLD static int go_again(int k, const char *what)
{
    uint32_t now = time_ticks(), dt = (now - t_go) / lsb; int was = go_arm; char b[40];
    t_go = now;
    if (was == -k && dt < 300000u) return 0;
    if (!what || (was == k && dt >= 300000u && dt < 3000000u)) { go_arm = -k; return 1; }
    go_arm = k; *put_s(put_s(b, "AGAIN: "), what) = 0; say_imp(b); return 0;
}
COLD static void ln_knob(int kn, int d)
{
    int row = ln_srow, one = ln_sone, any = 0, full = 0;
    if (kn == 2 && one >= 0 && is_drum(one)) return;
    ln_used = 1;
    if (kn == 0 && one < 0) {                         /* (a whole scene: asked again) */
        int has = 0; char b[24];
        for (int t = 0; t < NTRK; t++) { const seq_pat *q = &Q.t[t].pat[row]; has |= q->n | q->nlock | q->made; }
        *put_u(put_s(b, "ERASE SCENE "), (uint32_t)row + 1u) = 0;
        if (!has || !go_again(40 + row, b)) return;
    }
    one_undo();
    for (int t = 0; t < NTRK; t++) {
        if (one >= 0 && t != one) continue;
        if (kn == 0) {
            if (!seq_pat_erase(&Q, t, row)) continue;
            if (!any) er.stop = 0;
            any = 1; er.g = HIST.g; er.row = (uint8_t)row;
            memcpy(er.nm[t], cln[t][row], PRJ_CLN); memset(cln[t][row], 0, PRJ_CLN);   /* (its name too) */
            if (Q.t[t].cur == row && Q.playing && !(Q.t[t].mute & SEQ_STOPPED)) { Q.t[t].mute |= SEQ_STOPPED; er.stop |= (uint8_t)(1u << t); }   /* (the clip playing: stopped, as in Live) */
        }
        if (kn == 1 && !seq_resize_at(&Q, t, row, d)) full = 1;
        if (kn == 2 && !is_drum(t)) seq_transpose_at(&Q, t, row, d);
        if (kn == 3) seq_shift_at(&Q, t, row, d);
    }
    if (kn == 0 && !any) return;
    if (full) { say_bad(NO_ROOM); return; }
    int8_t *ac = &ln_acc[kn & 1];
    if (kn >= 2) *ac = (int8_t)(*ac + d);
    char b[40], *p = one >= 0 ? put_s(put_s(b, TRK_NAME[one]), " ") : put_s(b, "SCENE "); p = put_u(p, (uint32_t)row + 1u);
    if (kn == 0) p = put_s(p, " ERASED");
    else if (kn == 1) { p = put_s(p, " · "); p = put_u(p, Q.t[one >= 0 ? one : trk].pat[row].steps); p = put_s(p, " STEPS"); }
    else { p = put_s(p, kn == 2 ? " · PITCH " : " · SHIFT "); *p++ = *ac < 0 ? '-' : '+'; p = put_u(p, (uint32_t)(*ac < 0 ? -*ac : *ac)); }
    *p = 0; say(b);
}
/* EDIT + OCT- / OCT+: the last gesture undone / redone, whole; what it touched said (HALO 3, SCENE 3); an ERASE's names
 * and stops with it */
COLD static void undo_redo(int redo)
{
    int a = HIST.n_undo;
    if (!(redo ? seq_redo(&Q) : seq_undo(&Q))) { say_bad(redo ? "NOTHING TO REDO" : "NOTHING TO UNDO"); return; }
    int z = HIST.n_undo; if (z < a) { int x = a; a = z; z = x; }
    const seq_snap *h = &HIST.h[a]; int many = 0;
    for (int i = a; i < z; i++) {
        int t = HIST.h[i].trk; many |= t != h->trk;
        if (h->g != er.g || HIST.h[i].pat != er.row) continue;
        for (int c = 0; c < PRJ_CLN; c++) { char x = cln[t][er.row][c]; cln[t][er.row][c] = er.nm[t][c]; er.nm[t][c] = x; }
        if (!((er.stop >> t) & 1u) || Q.t[t].cur != er.row) continue;
        if (redo) Q.t[t].mute |= SEQ_STOPPED; else if (Q.playing) Q.t[t].cue = 2; else Q.t[t].mute &= (uint8_t)~SEQ_STOPPED;
    }
    Q.batch_done = 0;                                 /* (an edit in the same hold: a gesture of its own) */
    char b[40], *p = put_s(b, redo ? "REDONE: " : "UNDONE: ");
    p = put_s(p, many ? "SCENE" : TRK_NAME[h->trk]); *p++ = ' '; p = put_u(p, (uint32_t)h->pat + 1u); *p = 0; say(b);
}
/* the clip (or scene) held copied into this one, notes and sound (over a written one: the key again within 3 s) */
COLD static void ln_copy(int row, int one)
{
    int src = ln_srow;
    if ((one < 0) != (ln_sone < 0) || (one >= 0 && one != ln_sone)) { say_bad(one >= 0 && ln_sone >= 0 ? "SAME TRACK ONLY" : "CLIP TO CLIP, SCENE TO SCENE"); return; }
    if (row == src) return;
    int over = 0, arm = row * 5 + one + 1;
    for (int t = 0; t < NTRK; t++) if ((one < 0 || t == one) && (pat_used(t, row) || row == Q.t[t].cur)) over = 1;
    char b[40]; *put_u(put_s(b, "OVER "), (uint32_t)row + 1u) = 0;
    if (over && !go_again(GO_OVER + arm, b)) return;
    Q.batch = 1; Q.batch_done = 0;                    /* (a scene copied: one undo) */
    for (int t = 0; t < NTRK; t++) {
        if (one >= 0 && t != one) continue;
        int cur = Q.t[t].cur;
        if (!seq_copy(&Q, t, src, row)) { say_bad(NO_ROOM); return; }
        memcpy(cln[t][row], cln[t][src], PRJ_CLN);   /* (its name along) */
        if (src == cur) ps_take(&PS, t, row, &S.trk[t].patch, base[t], preset_of[t]); else ps_copy(&PS, t, src, row);
        if (row == cur) { ps_give(&PS, t, row, &S.trk[t].patch, base[t], &preset_of[t]); commit_trk(t); }   /* (into the one playing: it plays so now) */
    }
    Q.batch_done = 0;
    save_nocommit = 1; save_soon = 1; t_save_soon = time_ticks() - 1600001u * lsb; save_key = one >= 0 ? 4 * one + ((row - ln_top) & 3) : -1; saved_kind = 0;
    char *p = one >= 0 ? put_s(put_s(b, TRK_NAME[one]), " ") : put_s(b, "SCENE "); p = put_u(p, (uint32_t)src + 1u);
    p = put_s(p, " → "); p = put_u(p, (uint32_t)row + 1u); *p = 0; say(b);
}
/* SAVE > SCENES: KNOB 1 the scene, 2 LOAD (the one playing: back as it was saved), 3 ERASE, 4 SAVE (what plays, into it): a turn right */
COLD static void pat_page_knob(int kn, int d)
{
    if (kn == 0) { sp_sel = clampi(sp_sel + d, 0, SEQ_NPAT - 1); go_arm = 0; return; }
    if (d <= 0) return;
    int on = 1, mod = 0, over = 0; char b[24]; *put_u(put_s(b, kn == 2 ? "ERASE SCENE " : "OVER SCENE "), (uint32_t)sp_sel + 1u) = 0;
    for (int t = 0; t < NTRK; t++) if (Q.t[t].cur == sp_sel) mod |= pat_mod(t); else { on = 0; over |= pat_used(t, sp_sel); }
    if (kn == 1 && go_again(1, on && mod ? "CHANGES LOST" : 0)) { if (on) back_as_saved(sp_sel, -1); else pat_go(sp_sel, 0, -1); }
    if (kn == 2 && !scn_used(sp_sel)) say_bad("EMPTY SCENE");
    else if (kn == 2 && go_again(2, b)) {
        for (int t = 0; t < NTRK; t++) {
            seq_pat *pp = sp_sel == Q.t[t].cur ? &keep[t].h : &Q.t[t].pat[sp_sel];   /* (the one playing: its saved one; it plays on) */
            pp->n = 0; pp->nlock = 0;
        }
        *put_s(put_u(put_s(b, "SCENE "), (uint32_t)sp_sel + 1u), " ERASED") = 0;
        save_nocommit = 1; save_project(1); say(b);
    }
    if (kn == 3 && go_again(3, over ? b : 0)) pat_go(sp_sel, 1, -1);
}
/* SAVE > TOOLS: CLEAR (the clip emptied), INIT (the sound as its engine starts); each asked twice */
COLD static void tools_knob(int kn, int d)
{
    if (d <= 0) return;
    if (kn == 0 && go_again(10, "CLEAR THE CLIP")) { Q.batch = 0; seq_clear(&Q, trk); say("CLIP CLEARED"); }
    if (kn == 1 && go_again(11, "INIT THE SOUND")) {
        gb_patch *q = &S.trk[trk].patch; int e = q->engine;
        gb_patch_default(q, e); base_of_track(trk); preset_of[trk] = is_drum(trk) ? KT_BASE : -1; say("SOUND: INIT");
    }
}
/* the one project: OPEN the saved one, NEW, SAVE; HOME + its key (white 1, 3, 5) or SAVE > PROJECT, a knob turned right */
COLD static void home_do(int w)
{
    if (saving) { if (w != HK_SAVE) say_bad("A MOMENT: SAVING"); return; }
    if (w == HK_SAVE) {                              /* SAVE (after a safe start: over the saved one, asked twice) */
        if (safe_hold && proj_used && !go_again(30, "SAVE OVER IT")) return;
        safe_hold = 0; save_project(1);
    } else if (w == HK_OPEN) {                       /* OPEN: the saved one again (what changed since: lost, asked twice) */
        if (!proj_used) { say_bad("NOTHING SAVED YET"); return; }
        uint32_t crc, n = proj_measure(&crc);
        if (safe_hold || (crc == saved_crc && n == saved_len) || go_again(31, "CHANGES LOST")) load_project();
    } else if (go_again(32, "NEW PROJECT")) { new_project(0); recording_armed = 0; say("NEW PROJECT"); }
}
COLD static void step_free(void)                     /* the step held let go; tapped, nothing done with it: its note out */
{
    if (hold_erase) step_write(hold_step, 0);
    hold_step = -1; hold_more = 0; Q.batch = 0;
}
COLD static void key_up(int k, uint32_t L)
{
    int w = white_of[k];
    if (w >= 0 && page == hold_page) hold_more &= (uint16_t)~(1u << w);
    if (w >= 0 && hold_step == page * 16 + w) step_free();
    if ((L & (1u << BTN_GLO)) && black_of(k) == 8) seq_fill(&Q, 0);
    if (k == punch_key) {                                /* the punch-in let go: another still held, or none */
        uint32_t still = (L & (1u << BTN_FX)) ? (panel_keys() | ek_held) & ~(1u << k) : 0u;
        punch_key = -1;
        for (int j = 0; j < 27; j++) if (still & (1u << j)) { punch_key = j; break; }
        snd_punch(&S, punch_key >= 0 ? punch_of_key(punch_key) : -1);
    }
    roll[k].on = 0; om_low_off(k);
    if (key_nn[k] && om_keys(key_trk[k]) && om_rings(1) && !((key_harp >> k) & 1u)) om_end[k] = om_end_at(); else key_off(k, latency_frames());   /* (a string rings on) */
    if (k != ln_hold) return;
    ln_hk = 0;                                           /* CLIPS: let go, nothing done with it: launched */
    if (ln_used || !(L & (1u << BTN_SAVE))) return;
    seq_track *q = ln_sone >= 0 ? &Q.t[ln_sone] : 0;
    if (!q || ln_srow != q->cur || q->next != SEQ_NONE || (!q->mute && !Q.playing)) pat_go(ln_srow, 0, ln_sone);
    else if (q->mute) clip_back(ln_sone);                /* stopped: back, from its start, on the bar */
    else {                                               /* (as in Live) the clip playing: stopped on the bar; again: not */
        char b[32]; q->cue = q->cue == 1 ? 0 : 1;
        *put_s(put_s(b, TRK_NAME[ln_sone]), q->cue ? " STOPS ON THE BAR" : " PLAYS ON") = 0; say(b);
    }
}
/* a key pressed in a layer L: 1 when it was the layer's (ERASE, ROLL: key_down) */
COLD static int key_layer(int k, uint32_t L)
{
    int w = white_of[k], b = black_of(k), dr = is_drum(trk), steps = Q.t[trk].pat[Q.t[trk].cur].steps, row, one;
    if (!(L & ((1u << BTN_FX) | (1u << BTN_SEQ) | (1u << BTN_GLO) | (1u << BTN_HOME) | (1u << BTN_SAVE) | (1u << BTN_SEL)))) return 0;
    layer_used = 1;
    if (L & (1u << BTN_FX)) { punch_key = k; snd_punch(&S, punch_of_key(k)); }   /* PUNCH: this key's effect, while held */
    else if (L & (1u << BTN_SEQ)) {                      /* STEPS: a step placed now, or held to edit */
        int st = page * 16 + w;
        if (w < 0) {                                     /* (the black keys: the sound, or the 16 steps shown) */
            if (dr) { int s = drum_black(k, last_note & 15); if (s >= 0) shown_note(s); }
            else if (b < 8 && b * 16 < steps) page = b;
        } else if (st >= steps || st == hold_step) { }
        else if (hold_step >= 0) {                       /* another step held: it joins (a note put if empty) */
            hold_more |= (uint16_t)(1u << w); hold_page = page; hold_erase = 0;
            if (!seq_step_has(&Q, trk, st, -1)) step_write(st, 1);
        } else {
            hold_more = 0; hold_step = st;
            Q.batch = 1; Q.batch_done = 0;               /* (the step's edits from now: one undo) */
            hold_erase = seq_step_has(&Q, trk, st, last_chord[trk][0]);
            if (!hold_erase) step_write(st, 1);
        }
    } else if (L & (1u << BTN_GLO)) {                    /* (the controls map) MUTE, from anywhere: white, the 16 drum sounds; black 1-4 the tracks, 5-8 their solo, 9 FILL 10 BAR 11 TAP */
        if (w >= 0) *dmute_p() ^= (uint16_t)(1u << w);
        else if (b < 4) seq_mute(&Q, b, !Q.t[b].mute);
        else if (b < 8) solo[b - 4] = (uint8_t)!solo[b - 4];
        else if (b == 8) seq_fill(&Q, 1);
        else if (b == 10) tap_tempo();
        else if (Q.fill_bar) Q.fill_bar = 0; else seq_fill_next_bar(&Q);
    } else if (L & (1u << BTN_HOME)) { }                 /* (the MENU: nothing) */
    else if (L & (1u << BTN_SAVE)) {
        /* CLIPS, the keys as the grid: four white keys a track (DUST HALO ACID PULSE), its four scenes from ln_top; the
         * first four black keys: those scenes. Let go: launched; held, another tapped: copied there */
        if (sticky == PG_SONG && !lay_on(BTN_SAVE)) song_key(w);   /* (the SONG screen: 1 SONG / LOOP, 2 SONG REC) */
        else if (ln_hold >= 0 && k == white_key[14] + 1) {   /* held + the F♯ on the right: back as saved, at once; its changes lost: asked again */
            ln_used = 1; int m = 0;
            for (int t = 0; t < NTRK; t++) m |= (ln_sone < 0 || t == ln_sone) && Q.t[t].cur == ln_srow && pat_mod(t);
            if (!m || go_again(12, "CHANGES LOST")) back_as_saved(ln_srow, ln_sone);
        } else if (!ln_key(k, &row, &one) || k == ln_hold) { }
        else if (ln_hold >= 0) { ln_used = 1; ln_copy(row, one); }
        else { ln_hk = (int8_t)(k + 1); ln_used = 0; go_arm = 0; ln_acc[0] = ln_acc[1] = 0; ln_srow = (int8_t)row; ln_sone = (int8_t)one; }
    } else if (!om_point_set(53 + k, SPV_POINT)) {       /* KEY: any key sets the key of the song (SPLIT: where the right hand starts) */
        int pc = (53 + k) % 12; char s[16];
        for (int t = 0; t < NTRK; t++) if (!is_drum(t)) harm[t].root = (uint8_t)pc;
        *put_s(put_s(s, "KEY "), harm_note_name[pc]) = 0; say(s);
    }
    return 1;
}
COLD static void key_down(int k, uint32_t L)
{
    int w = white_of[k], dr = is_drum(trk), any = 0; uint8_t nts[5] = { 0 };
    key_off(k, latency_frames());                        /* (a press in a layer plays nothing) */
    if (key_layer(k, L)) return;
    int nn = notes_for_key(k, nts);
    if (L & (1u << BTN_EDIT)) {                          /* ERASE */
        layer_used = 1;
        if (dr && w < 0) {                               /* the drums' live mutes: a black key, the white ones mute and unmute their sound in
                                                          * the sequencer (the keys and MIDI still play it), erase no more; again: back to erasing. It stays so when
                                                          * EDIT is let go; not saved, not undone; a project opened or a new one plays every sound */
            dm_mode = (uint8_t)!dm_mode; say(dm_mode ? "MUTE: A KEY, ITS SOUND OFF / ON" : "ERASE: A KEY, ITS SOUND OUT");
        } else if (dr && dm_mode) {
            char b[24]; dm_live ^= (uint16_t)(1u << w);
            *put_s(put_s(b, pad_name(w)), (dm_live >> w) & 1u ? " OFF" : " ON") = 0; say(b);
        } else if (Q.playing) {                          /* playing: where the playhead passes, while held (erase_pass) */
            er_on[k] = 1; er_last[k] = -1; er_n[k] = (uint8_t)nn; memcpy(er_note[k], nts, sizeof nts);
        } else {                                         /* that note (its chord) out of the clip */
            for (int i = 0; i < nn; i++) if (pattern_has_note(trk, nts[i])) { one_undo(); seq_erase_note(&Q, trk, nts[i]); any = 1; }
            if (any) say("ERASED");
        }
        return;
    }
    if (!L && sticky == PG_GRID && w < 0 && has_grid(trk)) { int s = gd_black(k); if (s >= 0) { shown_note(s); return; } }
    if (!L && w >= 0 && grid_on()) {                     /* the grid: the step of the sound picked, set or cleared */
        int st = page * 16 + w;
        if (st < dg_steps()) { dg_cur = st; gd_toggle(st, DG_LV[DG_NORM]); }
        return;
    }
    if (!nn) return;                                     /* (a black key: CHORD+, or silent with KEYS WHITE) */
    if (!L && notes_on()) {                              /* NOTES: the keys write the step edited */
        if (!ne_wrote) { ne_n = 0; Q.batch = 1; Q.batch_done = 0; }
        if (gb_vmode(S.trk[trk].patch.p) != VM_POLY) ne_n = 0;   /* (MONO, LEG: one note) */
        for (int i = 0; i < nn && ne_n < 4; i++) ne_buf[ne_n++] = nts[i];
        seq_step_write(&Q, trk, ne_step, ne_buf, ne_n, 100); ne_sub = 0; ne_wrote = 1;
    }
    for (int i = 0; i < nn; i++) last_chord[trk][i] = nts[i];
    last_chord_n[trk] = (uint8_t)nn; last_note = nts[0];
    float vel = !dr ? 0.8f : held_btn & (1u << BTN_OCT_DOWN) ? 0.35f : held_btn & (1u << BTN_OCT_UP) ? 1.0f : 0.8f;
    uint32_t lat = latency_frames();
    if (recording_armed && !Q.playing && !countin && !(L & ~(1u << BTN_ARP))) {   /* armed: the first note starts it */
        if (free_take()) { if (!ft_on) { ft_on = 1; ft_n = 0; ft_t0 = time_ticks(); } }
        else if (!rec_count) { record_now(trk); rec_say(); lat = 0; }   /* (this note: step 1; COUNT-IN: notes only sound) */
    }
    if (om_keys(trk)) {
        if (om_is_low(53 + k, SPV_POINT)) { om_low_on(k, nts, nn, (int)(vel * 127.0f), lat); return; }
        if (harp_on()) {                                 /* HARP runs from it (the roll too is its own) */
            key_off(k, lat); int s = omni_string_no(53 + k, OMNI_FM1, oct);
            key_trk[k] = 1; key_nn[k] = 1; key_vel[k] = (uint8_t)(vel * 127.0f); key_notes[k][0] = nts[0]; key_notes[k][1] = (uint8_t)(s + 64); key_harp |= 1u << k;
            harp_add(s, key_vel[k]); return;
        }
        om_ring_room();
    }
    key_on(k, trk, nts, nn, vel, lat);
    if (L & (1u << BTN_ARP)) {                           /* ROLL: again on the grid while held */
        layer_used = 1;
        uint32_t now = Q.playing ? Q.tick : roll_clock, iv = ROLL_TICKS[roll_rate];
        roll[k].on = 1; roll[k].next = (now / iv + 1u) * iv;
    }
}
COLD static void keys(void)
{
    uint32_t rel, pr = panel_key_edges(&rel), L = keys_lay();
    pr |= ek_pr; rel |= ek_rel; ek_pr = ek_rel = 0;
    if (pr | rel) t_input = time_ticks();
    for (int k = 0; k < 27; k++) {
        if ((rel >> k) & 1u) key_up(k, L);
        /* CHORD+: a black key pressed or let go changes the chords held, under the fingers */
        if ((((pr | rel) >> k) & 1u) && harm_plus_of_key(k) && !is_drum(trk) && !om_keys(trk) && harm[trk].chord != CH_OFF && !(L & ~(1u << BTN_ARP))) {
            for (int j = 0; j < 27; j++) if (key_nn[j] && key_trk[j] == trk && white_of[j] >= 0) {
                uint8_t n[5]; int nn = notes_for_key(j, n); float vel = (float)key_vel[j] * (1.0f / 127.0f);
                key_off(j, latency_frames()); key_on(j, trk, n, nn, vel, latency_frames());
            }
        }
        if ((pr >> k) & 1u) key_down(k, L);
    }
    om_ring_step();
}
COLD static void notes_advance(void)                              /* NOTES: every key let go: the next step */
{
    if (!ne_wrote || (panel_keys() | ek_held)) return;
    ne_wrote = 0; ne_n = 0; Q.batch = 0;
    int st = Q.t[trk].pat[Q.t[trk].cur].steps; ne_step = (ne_step + 1) % (st > 0 ? st : 1); ne_sub = 0;
}
static uint32_t t_rec_down; static uint8_t rec_hint, rec_opts;   /* rec_opts: REC held for its knobs */
COLD static void open_page(int b)
{
    int at, g = grp_of(b, trk);
    if (b == BTN_HOME) {                                /* HOME */
        sticky = PG_TRACKS; return;                  /* always the tracks' view, as it was; tapped again: stays */
    }
    if (sticky == PG_SND) sb_back = -1;                  /* (EDIT never leads back to the sounds' list) */
    if (b == BTN_SAVE) { go_page(PG_CLIPS); return; }     /* CLIPS, one tap from anywhere; tapped again too: the launcher never lost (SONG, PROJECT, USER: SELECT) */
    if (g < 0) return;
    if (grp_at(sticky, trk, &at) != g) sticky = grp_page(g);   /* (tapped again: stays) */
    else if (armed_page != sticky) return;
    if (armed_page == sticky) armed_page = -1;       /* REC armed on that page: its button shows the page and gives it its knobs back, REC stays armed */
    if (IS_NOTES(sticky) && ne_step / 16 != page) { ne_step = page * 16; ne_sub = 0; }
}
COLD static void buttons(void)
{
    uint32_t rel, pr = panel_button_edges(&rel);
    pr |= rm_pr | eb_pr; rel |= rm_rel | eb_rel; rm_pr = rm_rel = eb_pr = eb_rel = 0;   /* (REMOTE: the buttons over MIDI; the editor's) */
    if (!m_rmch) rm_held = 0;
    if (pr | rel) t_input = time_ticks();
    if (pr) sv_at = 0;                                             /* the hand is on the FM-1: its page, not the controller's controls */
    held_btn = panel_buttons() | rm_held | eb_held;
    if (t_octup) {                                                   /* NOTES: OCT+ held, the sheet; let go soon, an octave */
        int g = grid_on();                                           /* the DRUMS grid: the hit's sheet; let go soon, the next page */
        if (!notes_on() && !g) t_octup = 0;
        else if (rel & (1u << BTN_OCT_UP)) { t_octup = 0; if (g) { if (dg_cur + 16 < dg_steps()) { dg_cur += 16; dg_fix(); } } else if (oct < 3) oct++; }
        else if ((uint32_t)(time_ticks() - t_octup) > 400000u * lsb) { t_octup = 0; if (g) dg_sheet = 1; else ne_sheet = 1; say("KNOB 1: THE LINE · OCT+: DO IT"); }
    }
    if (ne_sheet && !notes_on()) ne_sheet = 0;
    if (sticky == PG_GRID && !has_grid(trk)) { if (armed_page == sticky) armed_page = PG_NOTES; sticky = PG_NOTES; }   /* (DUST left KIT, by its MODE, a clip, a project: NOTES) */
    if (dg_sheet && !grid_on()) dg_sheet = 0;
    if (!lay_on(BTN_SEQ) && hold_step >= 0) step_free();             /* SEQ let go before the step's key */
    if (!lay_on(BTN_EDIT) && hold_step < 0 && ln_hold < 0 && !IS_NOTES(sticky)) Q.batch = 0;   /* (an ERASE hold: one undo; NOTES: a note) */
    if (!lay_on(BTN_GLO) && Q.fill) seq_fill(&Q, 0);
    /* FX let go before the key: the punch-in goes on until the key is let go */
    if (!punch_on() && punch_key >= 0 && !(((panel_keys() | ek_held) >> punch_key) & 1u)) { punch_key = -1; snd_punch(&S, -1); }
    /* the throws: FX + OCT- every reverb send full, FX + OCT+ every delay send (and its repeats), while held */
    sm_set(&S.throw_rev, (punch_on() && (held_btn & (1u << BTN_OCT_DOWN))) || (ed_thr & 1u) ? 1.0f : 0.0f);
    sm_set(&S.throw_dly, (punch_on() && (held_btn & (1u << BTN_OCT_UP))) || (ed_thr & 2u) ? 1.0f : 0.0f);
    /* a layer locked open: HOME tapped while it is held; any other button (not PLAY, REC, OCT) lets it go */
    const uint32_t KEEP = (1u << BTN_PLAY) | (1u << BTN_REC) | (1u << BTN_OCT_DOWN) | (1u << BTN_OCT_UP);
    if ((locked || menu_on) && (pr & ~KEEP)) {           /* (its press only lets it go: eaten) */
        say(menu_on ? "MENU CLOSED" : "LOCK OFF");
        if (pr & HOME_BIT) home_eat = 1;
        locked = 0; menu_on = 0; pr &= ~(LAYER_BITS | HOME_BIT); rel &= ~LAYER_BITS; layer_used = 1;
    }
    if (pr & LAYER_BITS) { layer_used = 0; t_btn_down = time_ticks(); }
    /* HOME (lay() above) */
    {
        uint32_t now = time_ticks();
        if (pr & HOME_BIT) { t_home = now | 1u; home_fired = 0; home_key_used = 0; home_sec = home_last; if (!(held_btn & LAYER_BITS) && !locked) layer_used = 0; }
        if (t_home && (held_btn & HOME_BIT) && !home_fired && !home_key_used && !(held_btn & LAYER_BITS) && (int32_t)(now - (t_home & ~1u)) > (int32_t)(700000u * lsb)) {
            home_fired = 1; menu_on = 1; home_sec = home_last; say("MENU · HOME CLOSES IT");
        }
        if ((rel & HOME_BIT) && t_home) {
            if (!home_fired && !home_eat) {
                if (held_btn & LAYER_BITS) { locked = held_btn & LAYER_BITS; layer_used = 1; say("LOCK · HOME CLOSES IT"); }
                else if (home_key_used) { }                                   /* (OPEN, NEW, SAVE: done) */
                else if (layer_used) { menu_on = 1; say("MENU · HOME CLOSES IT"); }   /* (HOME + SELECT or a knob: the menu stays) */
                else open_page(BTN_HOME);
            }
            t_home = 0;
        }
        if (home_eat && !(held_btn & HOME_BIT)) home_eat = 0;
    }
    for (int b = 0; b < 14; b++) {
        if (!(pr & (1u << b))) continue;
        switch (b) {
        case BTN_OCT_DOWN:
            if (punch_on()) layer_used = 1;                  /* (FX: the reverb throw, above) */
            else if (lay_on(BTN_SEL)) { layer_used = 1; om_call(OM_SPLIT); }   /* SPLIT on, off (SEL + OCT+: OMNI) */
            else if (lay_on(BTN_EDIT)) { layer_used = 1; undo_redo(0); }
            else if (hold_step >= 0) {
                for (int i = -1, st; i < 16; i++) if ((st = held_step(i)) >= 0) { seq_step_reset(&Q, trk, st); seq_step_nudge(&Q, trk, st, 0); }
                hold_erase = 0;
            }
            else if (dg_sheet && grid_on()) { dg_sheet = 0; t_octup = 0; }   /* (the grid's sheet closed) */
            else if (grid_on()) { if (dg_cur >= 16) { dg_cur -= 16; dg_fix(); } }
            else if (lay_on(BTN_SEQ) || (!lay() && sticky == PG_GRID)) { layer_used = 1; if (page > 0) page--; }
            else if (ne_sheet && notes_on()) { ne_sheet = 0; t_octup = 0; }   /* (NOTES: the sheet closed) */
            else if (is_drum(trk)) { }                       /* drums: ghost hits while held */
            else if (held_btn & (1u << BTN_OCT_UP)) oct = 0;
            else if (oct > -3) oct--;
            break;
        case BTN_OCT_UP:
            if (punch_on()) layer_used = 1;                  /* (FX: the echo throw) */
            else if (lay_on(BTN_GLO)) { layer_used = 1; ml_on = (uint8_t)!ml_on; ml_pick = 0; say(ml_on ? "MIDI LEARN: TURN A KNOB" : "MIDI LEARN DONE"); }
            else if (lay_on(BTN_SEL)) { layer_used = 1; om_call(OM_OMNI); }   /* OMNI on, off (SEL + OCT-: SPLIT) */
            else if (lay_on(BTN_EDIT)) { layer_used = 1; undo_redo(1); }
            else if (hold_step >= 0) {                       /* the step's condition, the next one */
                hold_erase = 0;
                int c; seq_step_info(&Q, trk, hold_step, &c, 0);
                int i = 0; while (i < NCONDS && CONDS[i] != c) i++;
                for (int j = -1, st; j < 16; j++) if ((st = held_step(j)) >= 0) seq_step_cond(&Q, trk, st, CONDS[(i + 1) % NCONDS]);
            }
            else if (grid_on() && !(held_btn & (1u << BTN_OCT_DOWN))) { if (dg_sheet) dg_sheet_do(); else t_octup = time_ticks() | 1u; }   /* (held, the sheet; tapped, the page) */
            else if (lay_on(BTN_SEQ) || (!lay() && sticky == PG_GRID)) { layer_used = 1; if ((page + 1) * 16 < Q.t[trk].pat[Q.t[trk].cur].steps) page++; }
            else if (notes_on() && !lay() && !(held_btn & (1u << BTN_OCT_DOWN))) {   /* NOTES: held, the sheet; tapped, as before */
                if (ne_sheet) ne_sheet_do(); else t_octup = time_ticks() | 1u;
            }
            else if (is_drum(trk)) { }                       /* drums: hard hits while held */
            else if (held_btn & (1u << BTN_OCT_DOWN)) oct = 0;
            else if (oct < 3) oct++;
            break;
        case BTN_PLAY:
            if (ft_on) { ft_on = 0; recording_armed = 0; say("TAKE CANCELLED"); break; }
            if (countin) { countin = 0; say("REC READY"); break; }               /* (the count-in let go: armed still) */
            if (recording_armed && rec_count && !Q.playing && !free_take()) {   /* COUNT-IN */
                countin = 1; cin_ticks = 0; cin_trk = trk; say("COUNT-IN: ONE BAR"); break;
            }
            transport(!Q.playing);
            break;
        case BTN_REC:                                    /* (tapped, it acts when let go; held 2 s, it only erases) */
            t_rec_down = time_ticks() | 1u; rec_hint = rec_opts = 0;
            if (ft_on) { ft_close(); t_rec_down = 0; }
            else if (countin) { countin = 0; recording_armed = 0; say("REC OFF"); t_rec_down = 0; }
            break;
        case BTN_ENV: case BTN_LFO: if (trk == 1 && om[OMV_MODE] == OM_OMNI) om_btn |= (uint8_t)(b == BTN_ENV ? 1 : 2); else open_page(b); break;   /* (OMNI: held, the minor, the 7th; let go unused, the page) */
        default: break;
        }
    }
    if ((rel & (1u << BTN_ENV)) && (om_btn & 1)) { om_btn &= 2; open_page(BTN_ENV); }
    if ((rel & (1u << BTN_LFO)) && (om_btn & 2)) { om_btn &= 1; open_page(BTN_LFO); }
    /* a layer's button tapped (let go soon, nothing done with it): its page */
    int tap = !layer_used && (uint32_t)(time_ticks() - t_btn_down) < 1000000u * lsb;   /* (1 s untouched) */
    for (int b = 0; b < 14; b++) if ((rel & (1u << b)) && ((LAYER_BITS >> b) & 1u) && tap) open_page(b);
    if ((rel & (1u << BTN_REC)) && t_rec_down && rec_hint) { t_rec_down = 0; say("ERASE CANCELLED"); }   /* (held, then let go before 2 s: nothing) */
    if ((rel & (1u << BTN_REC)) && t_rec_down) {          /* REC tapped (let go before the erase): REC on or off */
        t_rec_down = 0;
        if (Q.recording) rec_set(0, trk);
        else if (Q.playing) rec_set(1, trk);
        else {
            recording_armed = !recording_armed; armed_page = sticky;
            if (!recording_armed) say("REC OFF");
            else say(free_take() ? "REC READY · PLAY FREELY" : rec_count ? "REC READY · PLAY: COUNT-IN" : "REC READY · YOUR NOTE STARTS IT");
        }
    }
    if (t_rec_down && !rec_hint && (uint32_t)(time_ticks() - t_rec_down) > 500000u * lsb) { rec_hint = 1; say("HOLD REC: ERASE THE CLIP"); }
    if (t_rec_down && (uint32_t)(time_ticks() - t_rec_down) > 2000000u * lsb) {   /* REC held: the track's clip playing cleared (and nothing else) */
        t_rec_down = 0;
        if (Q.recording) rec_set(0, trk);
        seq_clear(&Q, trk); say_imp("CLIP ERASED");
    }
    /* SAVE held 1 s alone, nothing else touched: the project saved (tapped: still LAUNCH) */
    if ((held_btn & (LAYER_BITS | HOME_BIT)) == (1u << BTN_SAVE) && !locked && !menu_on && !layer_used
        && (uint32_t)(time_ticks() - t_btn_down) > 1000000u * lsb) { layer_used = 1; home_do(HK_SAVE); }
}
/* ---------------------------------------------------------------- your sounds (usersnd.h): read from flash when used */
COLD static int us_bank(void)                          /* the bank in sbuf (no save under way): 1 if there */
{
    if (saving || !flash_ok || sbuf_held()) return 0;
    sbuf_used();
    int n = store_sounds_load(sbuf, sizeof sbuf);
    if (!US_LEN_OK(n)) for (int k = 0; k < US_N; k++) us_put(sbuf, k, 0);
    return 1;
}
/* PULSE's kits */
COLD static int kit_blank(int k)                         /* a kit of yours still INIT */
{
    uint8_t d[GB_DV_N];
    for (int l = 0; l < 16; l++) { drum_dv_default(d, l); if (memcmp(d, ukit[k][l], GB_DV_N)) return 0; }
    return 1;
}
COLD static void kit_clear(int k) { for (int l = 0; l < 16; l++) drum_dv_default(ukit[k][l], l); }
COLD static void kit_choose(int k)                       /* the kit PULSE plays: INIT (0), one of yours (1..4), a factory one (5..9, never changed) */
{
    uint8_t (*dv)[GB_DV_N] = S.trk[MIDI_DRUM_TRACK].patch.dv;
    if (k < 0 || k >= NKIT) return;
    if (k > UKIT_N) drum_kit_factory(dv, k - UKIT_N - 1);
    else for (int l = 0; l < 16; l++) if (k) memcpy(dv[l], ukit[k - 1][l], GB_DV_N); else drum_dv_default(dv[l], l);
    preset_of[MIDI_DRUM_TRACK] = KT_BASE + k;
}
/* the first of your kits still INIT that no other clip plays; UKIT_N: none */
COLD static int kit_free(void)
{
    int k = 0;
    for (; k < UKIT_N; k++) {
        int i = 0; while (i < SEQ_NPAT && (i == PS.cur[MIDI_DRUM_TRACK] || PS.s[MIDI_DRUM_TRACK][i].preset != KT_BASE + k + 1)) i++;
        if (kit_blank(k) && i == SEQ_NPAT) break;
    }
    return k;
}
/* a PULSE cell's knob: on a kit of yours, the kit too; on INIT or a factory kit, the kit becomes one of yours (kit_free) */
COLD static void dk_turn(gb_patch *p, int lane, int f, int d)
{
    uint8_t was[GB_DV_N]; int at = kit_now();
    memcpy(was, p->dv[lane & 15], GB_DV_N);
    drum_knob_turn(p, lane, f, d);
    if (p != &S.trk[MIDI_DRUM_TRACK].patch || !memcmp(was, p->dv[lane & 15], GB_DV_N)) return;
    if (at && at <= UKIT_N) { memcpy(ukit[at - 1][lane & 15], p->dv[lane & 15], GB_DV_N); return; }
    int k = kit_free();
    if (k == UKIT_N) { say_bad("EDITED: 4 KITS USED"); return; }
    char b[24], *q = kit_name(b, k + 1); *kit_name(put_s(q, " · FROM "), at) = 0;
    memcpy(ukit[k], p->dv, sizeof ukit[k]); preset_of[MIDI_DRUM_TRACK] = KT_BASE + k + 1; say(b);
}
/* the editor's PULSE cell a: its knob b (past the last: none, only read) to c, as the FM-1's (a kit of yours too); then (q) the cell, the
 * 16 MODELs, and each knob (GB_DK_*, then its LEVEL): its name for that sound (6 bytes, none: 0), value (PAN VELO LEVEL signed), max.
 * PAN VELO CHOKE LEVEL (not the kit's: the sound's place) are set as asked, the rest turned as by the knob */
COLD __attribute__((noinline)) static void ed_cell(int a, int b, int c, uint8_t *q)
{
    int dt = drum_trk(); a &= 15;
    if (dt < 0) { for (int i = 0; i < 1 + 16 + 8 * (GB_DK_N + 1); i++) q[i] = 0; return; }
    gb_patch *p = &S.trk[dt].patch;
    if (b == GB_DK_N) p->ddec[a] = gb_dpack(GB_DDEC(p->ddec[a]), (int8_t)c);
    if (b < GB_DK_N && drum_knob_name(p, a, b)) {
        int y = b == GB_DK_PAN ? GB_DY_PAN : b == GB_DK_VELO ? GB_DY_VELO : b == GB_DK_CHOKE ? GB_DY_CHOKE : -1;
        if (y >= 0) { int v = (int8_t)c, lo = drum_knob_min(b), hi = drum_knob_max(p, a, b); p->dy[a][y] = (int8_t)(v < lo ? lo : v > hi ? hi : v); }
        else dk_turn(p, a, b, c - drum_knob_get(p, a, b));
    }
    q[0] = (uint8_t)a; for (int i = 0; i < 16; i++) q[1 + i] = p->dv[i][0];
    q += 17;
    for (int f = 0; f < GB_DK_N; f++, q += 8) {
        const char *nm = drum_knob_name(p, a, f); int j = 0;
        for (; j < 6 && nm && nm[j]; j++) q[j] = (uint8_t)nm[j];
        for (; j < 6; j++) q[j] = 0;
        q[6] = (uint8_t)drum_knob_get(p, a, f); q[7] = (uint8_t)drum_knob_max(p, a, f);
    }
    put_s((char *)q, "LEVEL")[0] = 0; q[6] = (uint8_t)gb_dlev(p->ddec[a]); q[7] = GB_DLEV_MAX;
}
/* ---------------------------------------------------------------- a sound onto a track, by its number: PRESETS, SAVE > USER, a MIDI
 * program, the editor, DUST's MODE. The sends stay the mixer's */
COLD static void snd_on(int t, int f, const us_sound *u)  /* f, just put in track t's patch: its values, its number; yours (u): its TRANS and arpeggio */
{
    if (!t) ktog_stop();
    S.trk[t].mono_n = 0; S.trk[t].mono_cur = -1;
    preset_of[t] = f; base_of_track(t);
    harm[t].transpose = u ? u->trans : 0;
    if (u) us_arp_get(u, &arpc[t]); else arpc[t].mode = AM_OFF;
    fm6_bank_poll();
}
/* DUST in MODE to (0 SAMPLE 1 SLICE 2 KIT) on your slot (-1: none, silent): its values start from the factory sound made for that */
COLD static void dust_on(int to, int slot)
{
    gb_patch *q = &S.trk[0].patch; int from = dust_tpl(to, slot >= 0);
    preset_patch(&S, 0, from);
    if (slot >= 0) gb_patch_set(q, SP_E0, to ? slot + 1 : smp_nsets() + slot);
    if (to) gb_patch_set(q, SP_X0, to == 2 ? 127 : 1);   /* (the MODE pinned: dust_kit) */
    snd_on(0, slot >= 0 ? SM_BASE + slot : from, 0);
    if (to == 2 && slot >= 0) kit_sheet_load(slot + 1);  /* (a kit of yours: its cells as sent) */
}
COLD static int snd_load(int t, int f)                   /* the sound f onto track t: 1 if it is there now */
{
    us_sound u; int k, m = snd_fam(f, &k); gb_patch *p = &S.trk[t].patch;
    if (!trk_takes(t, snd_eng(f))) return 0;
    switch (m) {
    case SF_KIT: kit_choose(k); return 1;
    case SF_SLOT: dust_on(2 - sm_kind(k), k); return 1;  /* (its MODE by what it holds) */
    case SF_FACT:
        if (!t) return 0;                                /* (what DUST's modes start from: dust_on) */
        preset_patch(&S, t, k);
        if (is_drum(t)) f = KT_BASE;                     /* (PULSE as in a new project: INIT) */
        break;
    case SF_YOURS:
        if (!us_bank() || !us_get(sbuf, k, &u)) { say_bad(saving ? "SAVING" : "SOUND UNREADABLE"); return 0; }
        us_apply(&S, t, &u); break;
    default: {                                           /* a DX7 voice: FM6 at its defaults, PTCH on it */
        int own = m == SF_DX7 && k < LOVE_HALO, s = k % 32;   /* (PTCH has a place for each of the firmware's 128; a bank's 32 are B1..B27, the sound says which past B27: trk_bank) */
        if (m == SF_BANK && !fbb_ok(k)) return 0;
        gb_patch_default(p, ENG_FM6);
        gb_patch_set(p, SP_E7, FM6_NFACTORY + (own ? FM6_NBANK + k : s < FM6_NBANK ? s : FM6_NBANK - 1));
        if (m == SF_BANK) p->gain = FB_GAIN; else gb_patch_set(p, SP_TRIM, love_pads_trim[k]);   /* (its TRIM: all as loud, tests/pad_levels.c) */
        } break;
    }
    snd_on(t, f, m == SF_YOURS ? &u : 0);
    return 1;
}
/* what track t plays; DUST with no sound of the list: its source (NONE: silent) */
COLD static const char *trk_snd(int t) { int f = snd_cur(t); return f >= 0 ? snd_name(f) : t ? "OWN SOUND" : dust_src(); }
COLD static void snd_say(int t) { char b[40]; *put_s(put_s(put_s(b, TRK_NAME[t]), " · "), trk_snd(t)) = 0; say(b); }   /* (chosen from outside: which, on which track) */
/* your favourites: kept with your sounds, a moment after the last change (ui_round) */
COLD static void fav_save(void)
{
    if (!us_bank()) return;
    us_fav_put(sbuf);
    if (store_sounds_begin(sbuf, US_FILE)) { say_bad("SAVE: ERROR"); return; }
    saving = 1; saving_shown = 0; saving_snd = 4;
}
/* your place k: track t's sound put in it (-1: emptied), by its own name and kind, or by those given (the editor's; kind -1: its own) */
COLD static void user_save(int k, int t, int kind, const char *as)
{
    us_sound u, was; int j, f = t < 0 ? -1 : snd_cur(t), m = snd_fam(f, &j), other = 1;
    if (t >= 0 && is_drum(t)) return;
    if (!us_bank()) { say_bad(saving ? "SAVING" : "NO FLASH"); return; }
    if (t < 0) us_put(sbuf, k, 0);
    else {
        char nm[13]; const char *src = as && as[0] ? as : snd_name(f);
        if (!src[0]) { *put_u(put_s(nm, "USER "), (uint32_t)k + 1u) = 0; src = nm; }
        us_take(&S, t, base[t], src, &u);
        if (kind >= 0) u.kind = (uint8_t)kind; else if (m == SF_FACT) u.kind = gb_presets[j].kind; else if (m == SF_YOURS && us_get(sbuf, j, &was)) u.kind = was.kind;
        u.trans = harm[t].transpose; us_arp_put(&u, &arpc[t]);
        other = !us_get(sbuf, k, &was) || memcmp(was.name, u.name, sizeof u.name);
        us_put(sbuf, k, &u);
    }
    us_fav_put(sbuf);
    if (store_sounds_begin(sbuf, US_FILE)) { say_bad("SAVE: ERROR"); return; }
    us_from_bytes(sbuf, US_FILE);
    saving = 1; saving_shown = 1; saving_snd = 1;
    for (int i = 0; other && i < NTRK; i++) {            /* (what came from that place keeps its sound, now its own) */
        if (snd_cur(i) == US_BASE + k) preset_of[i] = -1;
        for (int p = 0; p < SEQ_NPAT; p++) if (preset_origin(PS.s[i][p].preset) == US_BASE + k) PS.s[i][p].preset = -1;
    }
    if (t >= 0) preset_of[t] = US_BASE + k;
}
/*
 * DUST's MODE, knob 1 of EDIT: SAMPLE (one sound played on the keys, at their pitch), SLICE (one sound or loop cut, a
 * part on each key), KIT (a sound on each key, each cell its VOLUME PITCH PLAY DECAY). A slot of yours is kept where it fits */
COLD static int dust_slot(void)                 /* the slot of yours DUST plays, -1: none */
{
    const gb_patch *q = &S.trk[0].patch; int k = gb_ev(q, 0) - (q->engine == ENG_SLICE ? 1 : smp_nsets());
    return smp_user_nz(k) ? k : -1;
}
COLD static const char *dust_src(void) { int k = dust_slot(); return k < 0 ? "NONE" : usr_label(k); }
COLD static void dust_from(void) { int k = dust_slot(); preset_of[0] = k < 0 ? -1 : SM_BASE + k; }   /* (its SOURCE turned: on that slot, as SOUNDS chooses it) */
/* slot k in MODE to: SAMPLE an instrument; SLICE any (strict: a break or a sound cut); KIT several sounds (strict: a kit sent as one) */
COLD static int dust_fits(int to, int k, int strict)
{
    int m = sm_kind(k);
    return m < 0 ? 0 : to == 2 ? smp_user_nz(k) >= 2 && (!strict || !m) : to ? !strict || m == 1 : m == 2;
}
COLD static void dust_mode(int d)              /* SAMPLE <-> SLICE <-> KIT; a slot of yours kept where it fits */
{
    const gb_patch *q = &S.trk[0].patch;
    int m = dust_kit(q) ? 2 : q->engine == ENG_SLICE, to = m + (d > 0 ? 1 : -1), slot = dust_slot();
    if (to < 0 || to > 2 || trk) return;
    if (slot >= 0 && !dust_fits(to, slot, 0)) slot = -1;
    /* the first slot of yours that fits the MODE,
     * the closest kind first */
    for (int pass = 0; slot < 0 && pass < 2; pass++) for (int i = 0; i < SMP_NUSR && slot < 0; i++) if (dust_fits(to, i, !pass)) slot = i;
    dust_on(to, slot);
    char b[32], *p = put_s(b, to == 2 ? "KIT · " : to ? "SLICE · " : "SAMPLE · ");
    put_s(p, dust_src())[0] = 0; say(b);
}
/* ---------------------------------------------------------------- SOUNDS: the categories, the favourites */
/* a category the track shown has: one with something in it; FAVS and YOURS even empty (not PULSE: its kits alone) */
COLD static int sb_cat_ok(int c)
{
    int16_t o[16];
    return sb_list(trk, c, 0, o) > 0;
}
COLD static void sb_sync(void)                           /* the page that shows the track's sound; else the category kept */
{
    int c = sb_cat, i = sb_where(snd_cur(trk), &c);
    if (i >= 0) { sb_cat = (uint8_t)c; sb_pg = (uint8_t)(i / 16); }
    else if (!sb_cat_ok(sb_cat)) { sb_cat = SB_FAV; sb_pg = 0; }
    sb_trk = (int8_t)trk;
}
COLD static void sb_tick(void)                           /* each round: the page's sounds; opened by PRESETS, back after 4 s */
{
    if (sticky != PG_SND) { sb_was = 0; sb_back = -1; return; }
    if (sb_back >= 0 && (uint32_t)(time_ticks() - sb_t) > 4000000u * lsb) { sticky = sb_back; sb_back = -1; sb_was = 0; return; }
    if (!sb_was || sb_trk != trk) { sb_sync(); sb_was = 1; }
    sb_n = (uint8_t)sb_list(trk, sb_cat, sb_pg * 16, sb_o);
}
COLD static int sb_cat_next(int c, int d) { do c = (c + (d > 0 ? 1 : SB_NCAT - 1)) % SB_NCAT; while (!sb_cat_ok(c)); return c; }   /* the category after or before c this track has */
COLD static void sb_cat_step(int d) { sb_cat = (uint8_t)sb_cat_next(sb_cat, d); sb_pg = 0; }
COLD static void sb_page_step(int d, int across)         /* a page on; across: into the next category at the end (SELECT) */
{
    int np = (sb_n + 15) / 16, g = sb_pg + (d > 0 ? 1 : -1);
    if (g >= 0 && g < np) { sb_pg = (uint8_t)g; return; }
    if (!across) return;
    if (d < 0 && sb_cat == sb_cat_next(SB_NCAT - 1, 1)) return;   /* (the first) */
    sb_cat_step(d);
    if (d < 0) { int16_t o[16]; sb_pg = (uint8_t)((sb_list(trk, sb_cat, 0, o) - 1) / 16); }
}
COLD static void fav_changed(void) { fav_dirty = 1; fav_t = time_ticks(); }
COLD static void sb_fav(int d)                           /* KNOB 4: the track's sound into your favourites, or out */
{
    int f = snd_cur(trk), at = fav_at(f), room = -1;
    if (!fav_ok(f)) { if (f < 0) say_bad("SAVE THE SOUND FIRST: SAVE > USER"); return; }
    if (d > 0) {
        for (int i = US_NFAV - 1; i >= 0; i--) if (!fav_ok(us_fav[i])) room = i;
        if (at >= 0) { say("ALREADY A FAVOURITE"); return; }
        if (room < 0) { say_bad("16 FAVOURITES: REMOVE ONE"); return; }
        us_fav[room] = (uint16_t)f;
        char b[40]; *put_s(put_s(put_u(put_s(b, "FAV "), (uint32_t)room + 1u), " · "), snd_name(f)) = 0; say(b);
    } else {
        if (at < 0) return;
        us_fav[at] = 0xFFFF; say("FAVOURITE REMOVED");
    }
    fav_changed();
}
COLD static void sb_move(int d)                          /* KNOB 3 on FAVS: the track's sound a place left or right */
{
    int f = snd_cur(trk), at = fav_at(f), to = at + (d > 0 ? 1 : -1);
    if (sb_cat != SB_FAV || at < 0 || to < 0 || to >= US_NFAV) return;
    us_fav[at] = us_fav[to]; us_fav[to] = (uint16_t)f; fav_changed();
}
/* a sound chosen by PRESETS: SOUNDS shows where it is among the others, 4 s; a button held, a take: it is said (0) */
COLD static int sb_show(int cat, int pg)
{
    uint32_t L = lay(); int plain = !L && hold_step < 0 && !Q.recording && !recording_armed && !countin && !ft_on;
    sb_cat = (uint8_t)cat; sb_pg = (uint8_t)pg; sb_trk = (int8_t)trk; sb_t = time_ticks();
    if (sticky != PG_SND && plain) { sb_back = (int8_t)sticky; sticky = PG_SND; sb_was = 1; }
    if (sticky != PG_SND || L) return 0;
    sb_n = (uint8_t)sb_list(trk, cat, pg * 16, sb_o); return 1;
}
/* PRESETS on HOME and SOUNDS: the next or previous sound, through the track's categories (PULSE: its kits, from INIT to KIT 4) */
COLD static void choose_preset(int d)
{
    char b[48], *p; int16_t o[16]; int c = sb_cat, i = sb_where(snd_cur(trk), &c), n, way = d > 0 ? 1 : -1, first = -1, tries = 400;
    if (sticky == PG_SND && sb_was && sb_trk == trk) {  /* (SOUNDS shows another page than the sound's: from the page shown) */
        if (i < 0 || c != sb_cat || i / 16 != sb_pg) { c = sb_cat; i = d > 0 ? sb_pg * 16 - 1 : sb_pg * 16 + 16; }
    } else if (i < 0) { c = sb_cat_ok(sb_cat) ? sb_cat : SB_FAV; i = d > 0 ? -1 : 16; }
    n = sb_list(trk, c, 0, o);
    if (i > n) i = n;
    do {
        if (!tries--) return;
        i += way;
        if (i < 0 || i >= n) {
            int to = sb_cat_next(c, d); if (to == c) return;
            c = to; n = sb_list(trk, c, 0, o); i = d > 0 ? 0 : n - 1; first = -1;
        }
        if (first != (i & ~15)) { first = i & ~15; sb_list(trk, c, first, o); }
    } while (o[i & 15] < 0);
    if (!snd_load(trk, o[i & 15]) || sb_show(c, i / 16)) return;
    p = put_s(put_s(put_s(b, sb_cat_name(c)), " · "), snd_name(o[i & 15]));
    p = put_u(put_s(p, " · "), (uint32_t)i + 1u); *p++ = '/'; *put_u(p, (uint32_t)n) = 0;
    say(b);
}
COLD static void sb_knob(int kn, int d)                  /* SOUNDS' knobs: CAT, PAGE, MOVE (a favourite), FAV */
{
    sb_t = time_ticks();
    if (kn == 0) sb_cat_step(d);
    if (kn == 1) sb_page_step(d, 0);
    if (kn == 2) sb_move(d);
    if (kn == 3) sb_fav(d);
}
COLD static void tempo(float b)                         /* SELECT / BPM turned: our tempo (not while a clock leads) */
{
    if (ext_on(time_ticks())) { say("TEMPO: THE MIDI CLOCK"); return; }
    seq_set_bpm(&Q, b);
}
COLD static void set_param(int pi, int d)                 /* a sound value turned on its page: a step of its own */
{
    int was = mo_grab(trk, pi);
    gb_patch *q = &S.trk[trk].patch;
    const gb_pd *r = gb_pd_of(q->engine, pi);
    int v = gb_iv(base[trk][pi], r->min, r->max) + d;
    int hk = halo_k(q->engine, pi);
    if (halo_sw(q->engine, pi)) v -= 2 * d;                /* (its switch: right = ON) */
    if (hk >= 0) {                                         /* HALO's ADSR: from the sound's own place, a notch there on the way back */
        int own = halo_pic(trk)->own[hk], at = HP.at[hk], to = at + d;
        v = halo_put(trk, hk, (at < own && to > own) || (at > own && to < own) ? own : to, d > 0); halo_on(trk);
    }
    if (pi == SP_E0 && q->engine == ENG_SLICE) {           /* DUST's SOURCE: only the sounds of its MODE (SLICE: the LOOP, a */
        int k = dust_kit(q), s = v - d, x = s;              /* sound or break of yours; KIT: the KIT, a kit of yours), MODE kept */
        for (int n = d < 0 ? -d : d; n; ) { x += d > 0 ? 1 : -1; if (x < 0 || x > SLC_LOOP) break;
            int z = slice_nz(x); if (z && (x == SLC_LOOP ? !k : x ? (k ? z >= 2 : 1) : k)) { s = x; n--; } }
        if (s != v - d) { ktog_stop(); if (k) kit_sheet_load(s); }   /* (a kit of yours, its cells as sent) */
        gb_patch_set(q, SP_X0, k ? 127 : 1); base[0][SP_X0] = q->p[SP_X0]; v = s;   /* (the MODE pinned) */
    }
    if (pi == SP_E0 && q->engine == ENG_SAMPLE) {          /* SAMPLE's: only your instruments (no factory sound now) */
        int b = smp_nsets(), s = v - d, x = s < b ? b - 1 : s;
        for (int n = d < 0 ? -d : d; n; ) { x += d > 0 ? 1 : -1; if (x < b || x >= b + SMP_NUSR) break; if (sm_kind(x - b) == 2) { s = x; n--; } }
        v = s;
    }
    v = v < r->min ? r->min : v > r->max ? r->max : v;
    sp_put(trk, pi, gb_nv(v, r->min, r->max));
    if (pi == SP_VOICE || pi == SP_PRIO) snd_owner_off(&S, GB_OWNER(OWN_KEY, 0));   /* (the notes held so far: let go) */
    ml_knob(trk, pi + 1);
    lock_param = is_drum(trk) && pi != SP_E2 ? SP_E1 : pi;                   /* (what a step's lock is on, next; PULSE: TUNE or DEC) */
    motion(trk, pi, was);
}

COLD static int pg_walk(int d)                                /* SELECT on a page: the first page of its button's family before or after, the one the foot names */
{
    int at, g = grp_at(sticky, trk, &at), f, k = -1;
    if (g < 0) return 0;
    for (f = fam_of(g, at); k < 0; k = fam_first(g, f)) {
        do f += d > 0 ? 1 : -1; while (f >= 0 && f < GRPS[g].n && !(GRPS[g].fam >> f & 1u));
        if (f < 0 || f >= GRPS[g].n) return 1;
    }
    go_page(GRPS[g].l[k]);
    return 1;
}
COLD static void pg_turn(int d)                               /* PRESETS on a page: its button's page before or after, from one family into the next */
{
    if (sticky == PG_MIX && (d < 0 || mix_row < 5)) { mix_row = (uint8_t)clampi(mix_row + (d > 0 ? 1 : -1), 0, 5); return; }   /* (its rows, then the next page) */
    int at, g = grp_at(sticky, trk, &at); if (g < 0) return;
    do at += d > 0 ? 1 : -1; while (at >= 0 && at < GRPS[g].n && !pg_shown(GRPS[g].l[at]));
    if (at >= 0 && at < GRPS[g].n) go_page(GRPS[g].l[at]);
}
COLD static void menu_walk(int d, int in)                     /* the MENU: SELECT its families, PRESETS (in) its sections one by one */
{
    int s = home_sec, way = d > 0 ? 1 : -1; if (!in) while (!HOME_FAM(s)) s--;
    do s += way; while (!in && s > 0 && s < HOME_NSEC && !HOME_FAM(s));
    if (s < 1 || s >= HOME_NSEC) return;
    home_last = home_sec = s;
}
/* ---------------------------------------------------------------- the knobs
 * a value moved, held in its range: a level or a send (0..1); a one-knob filter (left LP, right HP, a stop at OFF); a byte: add8, higher up */
COLD static void sm_add(gb_smooth *m, int da) { sm_set(m, clamp01(m->tgt + 0.01f * (float)da)); }
COLD static void dj_add(gb_smooth *m, int da)
{
    float was = m->tgt, x = was + 0.02f * (float)da; x = x < -1.0f ? -1.0f : x > 1.0f ? 1.0f : x;
    sm_set(m, (was < 0.0f && x > 0.0f) || (was > 0.0f && x < 0.0f) || gb_absf(x) < 0.01f ? 0.0f : x);
}
COLD static void hear(int n, float vel)
{
    int c = kit_on(trk) ? kit_cell(trk, n) : -1, p = c < 0 ? 0 : kply[c];
    if (c >= 0) kply[c] = 1;                              /* (KIT: once through, whatever its PLAY: a LOOP or a TOGGLE would never end) */
    play_on(GB_OWNER(OWN_PREVIEW, 0), trk, n, vel); play_off(GB_OWNER(OWN_PREVIEW, 0), trk, n);
    if (c >= 0) kply[c] = (uint8_t)p;
}
COLD static void drum_hear(void) { if (hs[HS_DPREV]) hear(is_drum(trk) ? last_note & 15 : last_note, 0.8f); }   /* (MENU > REC > DRUM PREVIEW: PULSE's sound picked or turned) */
COLD static void pick_note(int d)                         /* KNOB 1 where it picks: PULSE's sound (round), a synth's note */
{
    if (is_drum(trk)) { shown_note((last_note + d) & 15); drum_hear(); }
    else if (sticky == PG_GRID && kit_on(trk)) { int c = gd_rows(); shown_note(60 + ((gd_row() + d) % c + c) % c); drum_hear(); }
    else shown_note(clampi(last_note + d, 0, 127));
}
COLD static void step_nudge(int st, int d)                /* step st earlier or later, in 64ths of a step */
{
    int nd = 0; seq_step_get(&Q, trk, st, 0, 0, &nd);
    seq_step_nudge(&Q, trk, st, clampi(nd * 64 / SEQ_TPS + d, -32, 31) * SEQ_TPS / 64);
}
COLD static void step_rat(int st, int d)                  /* RATCH x1..x4; below x1: SLIDE */
{
    int r = 1; seq_step_info(&Q, trk, st, 0, &r);
    if (seq_step_flags(&Q, trk, st) & SEQ_SLIDE) { if (d > 0) seq_step_flag(&Q, trk, st, SEQ_SLIDE, 0); }
    else if (r <= 1 && d < 0) { seq_step_flag(&Q, trk, st, SEQ_SLIDE, 1); say("SLIDE: GLIDES TO THE NEXT NOTE"); }
    else seq_step_ratchet(&Q, trk, st, r + d);
}
COLD static void step_len(int da) { const seq_track *k = &Q.t[trk]; seq_set_len(&Q, trk, k->pat[k->cur].steps + da); page = 0; }
/* a step held: KNOB 1 its note (PULSE: which of its sounds), 2 FORCE, 3 RATCH, 4 NUDGE; PRESETS a lock, ALGORITHM which value; every
 * step held changes alike */
COLD static void step_turn(int e, int kn, int d, int da)
{
    int dr = is_drum(trk), nt = last_note & 15;
    hold_erase = 0;
    if (e == ENC_SELECT) { tempo(Q.bpm + (float)da); return; }
    if (e == ENC_ALGORITHM) {
        const int8_t *ls = dr ? DLOCKABLE : LOCKABLE; int nl = dr ? (int)sizeof DLOCKABLE : (int)sizeof LOCKABLE, i = 0;
        while (i < nl && ls[i] != lock_param) i++;
        for (int n = nl; n--; ) { i = ((i + (d > 0 ? 1 : -1)) % nl + nl) % nl; if (lock_name(ls[i])[0]) break; }   /* (the next this engine has) */
        lock_param = ls[i]; return;
    }
    for (int si = -1; si < 16; si++) {
        int st = held_step(si), n, v, r;
        if (st < 0) continue;
        if (e == ENC_PRESETS) {
            v = seq_lock_get(&Q, trk, st, lock_param);
            v = clampi((v < 0 ? lock_own(trk, lock_param) : v) + 5 * da, 0, 255);
            if (halo_k(S.trk[trk].patch.engine, lock_param) >= 0) {   /* (HALO's ADSR: 0 and REL's 60 are the sound's own, none on the way) */
                if (v < 2) v = 2;
                if (lock_param == SP_REL && (v * 127 + 127) / 255 == 60) v += d > 0 ? 2 : -2;
            }
            seq_lock_set(&Q, trk, st, lock_param, v);
        } else if (kn == 3) step_nudge(st, d);
        else if (dr) {                                       /* the sound picked alone: GHOST .. HARD, x1 .. x4 */
            if (kn == 0 && si < 0) { for (int j = 0; j < 16; j++) { nt = (nt + (d > 0 ? 1 : 15)) & 15; if (seq_step_has(&Q, trk, st, nt)) break; } shown_note(nt); }
            else if (kn > 0 && seq_hit_get(&Q, trk, st, nt, &v, &r)) seq_hit_set(&Q, trk, st, nt, kn == 1 ? DG_LV[clampi(vel7(v) + d, 0, 6)] : -1, kn == 2 ? r + d : -1);
        } else if (kn == 0) { seq_step_note(&Q, trk, st, d); if (seq_step_get(&Q, trk, st, &n, 0, 0)) shown_note(n); }
        else if (kn == 1 && seq_step_get(&Q, trk, st, &n, &v, 0)) {   /* past the top: ACC; back down: off */
            if (seq_step_flags(&Q, trk, st) & SEQ_ACCENT) { if (d < 0) seq_step_flag(&Q, trk, st, SEQ_ACCENT, 0); }
            else if (v >= 127 && d > 0) seq_step_flag(&Q, trk, st, SEQ_ACCENT, 1);
            else seq_step_vel(&Q, trk, st, v + 4 * da);
        } else if (kn == 2) step_rat(st, d);
    }
}
COLD static void rec_count_set(int d) { rec_count = (uint8_t)(d > 0); say(rec_count ? "PLAY: A BAR OF CLICKS, THEN REC" : "YOUR FIRST NOTE STARTS IT"); }
COLD static void rec_opt(int pass, int d)                 /* WRITE, PASS: MENU > REC, or REC held + KNOB 1, 2 */
{
    static const char *const W[RW_N] = { "WRITE: NOTES AND KNOBS", "WRITE: NOTES ONLY", "WRITE: OMNI'S CHORDS ONLY", "WRITE: KNOBS ONLY" };
    static const char *const P[SEQ_NPASS] = { "PASS: ADDS TO THE CLIP", "PASS: REPLACES THE CLIP", "PASS: ONE LOOP, REC OFF" };
    if (pass) Q.rec_got = 0;                                  /* (in a take: from the next note on) */
    if (pass) Q.rec_pass = (uint8_t)clampi(Q.rec_pass + d, 0, SEQ_NPASS - 1); else rec_wr = (uint8_t)clampi(rec_wr + d, 0, RW_N - 1);
    say(pass ? P[Q.rec_pass] : W[rec_wr]);
}
COLD static void rec_say(void)                            /* REC on, not as usual: said */
{
    if (rec_wr == RW_ALL && !Q.rec_pass) return;
    char b[32], *p = put_s(b, "REC"); if (rec_wr) p = put_s(put_s(p, " · "), RW_NAME[rec_wr]);
    if (Q.rec_pass) p = put_s(put_s(p, " · "), RP_NAME[Q.rec_pass]);
    *p = 0; say(b);
}
COLD static void rec_turn(int kn, int d)                  /* the REC screen: MODE, LEN, START, QUANT */
{
    seq_track *k = &Q.t[trk]; int fr = project_empty();
    if (kn == 0 && fr) { rec_mode = (uint8_t)(d > 0); say(rec_mode ? "AT THE TEMPO SET (SELECT)" : "FREE: THE TEMPO FOLLOWS YOU"); }
    if (kn == 0 && !fr && d < 0) say_bad("FREE: ON EMPTY CLIPS ONLY");
    if (kn == 1 && !(fr && !rec_mode)) {                  /* the loop: 1, 2, 4, 8 bars */
        static const int B[4] = { 1, 2, 4, 8 };
        int spb = seq_steps_per_bar(&Q, trk), bars = k->pat[k->cur].steps / spb, i = 0; while (i < 3 && B[i] < bars) i++;   /* (the first >= now) */
        i = clampi(d < 0 ? i - 1 : B[i] > bars ? i : i + 1, 0, 3);
        if (B[i] * spb <= SEQ_MAXSTEPS) { seq_set_len(&Q, trk, B[i] * spb); page = 0; }
    }
    if (kn == 2) rec_count_set(d);
    if (kn == 3) {                                        /* OFF 1/16 1/8 1/4 16T 8T */
        int q = clampi((k->quant ? 1 + k->qgrid : 0) + (d > 0 ? 1 : -1), 0, SEQ_NQGRID); char m[24];
        if (!q) { k->quant = 0; say("QUANT OFF: AS PLAYED"); return; }
        if (!k->quant) k->quant = 100;
        k->qgrid = (uint8_t)(q - 1); *put_s(put_s(m, "QUANT "), seq_qgrid_name[k->qgrid]) = 0; say(m);
    }
}
/* SEL's page: ROOT SCALE KEYS CHORD of this track; SEL held, where a key is the root: PITCH in its place, SCALE every synth's */
COLD static void keys_turn(int kn, int d, int held)
{
    harm_cfg *h = &harm[trk]; int sc = clampi(h->scale + d, 0, SCALE_N - 1);
    if (is_drum(trk)) return;
    if (kn == 0 && held) h->transpose = (int8_t)clampi(h->transpose + d, -24, 24);
    if (kn == 0 && !held) add8(&h->root, d, 0, 11);
    if (kn == 1) for (int t = 0; t < NTRK; t++) if (t == trk || (held && !is_drum(t))) harm[t].scale = (uint8_t)sc;
    if (kn == 2) add8(&h->keys, d, 0, KEYS_N - 1);
    if (kn == 3) add8(&h->chord, d, 0, CH_N - 1);
}
COLD static void grid_turn(int kn, int d)                 /* the grid: SOUND, STEP, FORCE, PROB; its sheet */
{
    int n = gd_note(dg_cur), v = 0, r = 1, has = seq_hit_get(&Q, trk, dg_cur, n, &v, &r);
    if (dg_sheet) {
        if (kn == 1 && !has) { say_bad("NO HIT HERE"); return; }
        if (kn == 0) dg_row = clampi(dg_row + d, 0, 4);
        if (kn != 1) return;
        if (dg_row == 1) step_nudge(dg_cur, d);
        if (dg_row == 0) seq_hit_set(&Q, trk, dg_cur, n, -1, r + d);
        if (dg_row == 2) {                                /* MOVE: a step a detent, not onto the same sound */
            int by = d > 0 ? 1 : -1, to = dg_cur + by;
            Q.batch = 0; one_undo();
            if (to < 0 || to >= dg_steps() || gd_has(to) || seq_ev_move(&Q, trk, seq_hit_find(&Q, trk, dg_cur, n), by, 0) < 0) { Q.batch = 0; say_bad("NO ROOM"); return; }
            gd_dec(dg_cur, to); Q.batch = 0;
            dg_cur = to; dg_fix();
        }
        return;
    }
    if (kn == 0) pick_note(d);
    if (kn == 1) { dg_cur += d; dg_fix(); }
    if (kn == 2) {                                        /* FORCE: OFF (no hit) then GHOST .. HARD (7), one knob */
        int i = clampi((has ? vel7(v) + 1 : 0) + (d > 0 ? 1 : -1), 0, 7);
        Q.batch = 0;
        if (!i) { if (has) gd_toggle(dg_cur, 0); }
        else if (!has) seq_step_toggle(&Q, trk, dg_cur, n, DG_LV[i - 1]);
        else seq_hit_set(&Q, trk, dg_cur, n, DG_LV[i - 1], -1);
    }
    if (kn == 3) step_prob(dg_cur, d);
}
COLD static void notes_turn(int kn, int d)                /* NOTES, DECAY: the knob's letter in NE_KN; the sheet: S its line, page 1's or 2's second its value */
{
    const seq_pat *pp = &Q.t[trk].pat[Q.t[trk].cur]; int steps = pp->steps, sel = ne_sel();
    if (ne_sheet) {
        if (kn == 'S') ne_row = clampi(ne_row + d, 0, 3);
        if (kn != NE_KN[0][1] && kn != NE_KN[1][1]) return;                     /* (KNOB 2) */
        if (sel < 0) { say_bad("NO NOTE HERE"); return; }
        if (ne_row == 0) step_nudge(ne_step, d);
        if (ne_row == 1) { Q.batch = 0; int was = ne_step, at = seq_ev_move(&Q, trk, sel, d > 0 ? 1 : -1, 0); if (at < 0) say_bad("NO ROOM"); else { one_undo(); ne_follow(at); dec_go(was, ne_step); Q.batch = 0; } }
        return;
    }
    if (kn == 'S') {                                      /* note by note, the empty steps too */
        Q.batch = 0;
        if (d > 0) { if (ne_sub + 1 < ne_count(ne_step)) ne_sub++; else { ne_step = (ne_step + 1) % steps; ne_sub = 0; } }
        else if (ne_sub > 0) ne_sub--;
        else { ne_step = (ne_step + steps - 1) % steps; int c = ne_count(ne_step); ne_sub = c > 0 ? c - 1 : 0; }
        return;
    }
    if (sel < 0) { if (kn == 'N') { uint8_t n1 = (uint8_t)last_note; seq_step_write(&Q, trk, ne_step, &n1, 1, 100); ne_sub = 0; } return; }
    one_undo();
    if (kn == 'P') step_prob(ne_step, d);
    if (kn == 'R') step_rat(ne_step, d);
    if (kn == 'D') dec_turn(ne_step, d);
    if (kn == 'N') { int n = clampi(pp->ev[sel].note + d, 0, 127); seq_ev_set(&Q, trk, sel, n, -1, -1, -1); shown_note(n); hear(n, 0.7f); }
    if (kn == 'L') {                                      /* its length, a step a click (below a step: a quarter) */
        int l = pp->ev[sel].len;
        l = d > 0 ? (l < SEQ_TPS ? SEQ_TPS : l + SEQ_TPS) : (l > SEQ_TPS ? l - SEQ_TPS : SEQ_TPS / 4);
        if (d > 0) {                                      /* (POLY: on under later notes, 4 at most; MONO: to the next) */
            int why = 3, mx = seq_ev_len_max(&Q, trk, sel, gb_vmode(S.trk[trk].patch.p) == VM_POLY, &why);
            if (l > mx) { l = mx; say_bad(why == 0 ? "MONO: A NOTE AHEAD" : why == 1 ? "4 NOTES SOUND THERE" : "THE CLIP'S END"); }
        }
        seq_ev_set(&Q, trk, sel, -1, l, -1, -1);
    }
    if (kn == 'F') {                                      /* GHOST .. HARD (7 notches), ACC (the accent: the step's) */
        int f = clampi(force_of(pp->ev[sel].vel, pp->ev[sel].ratchet & SEQ_ACCENT) + d, 0, 7);
        seq_ev_set(&Q, trk, sel, -1, -1, DG_LV[f < 7 ? f : 6], -1);
        seq_step_flag(&Q, trk, ne_step, SEQ_ACCENT, f == 7);
    }
}
COLD static void song_turn(int kn, int d)                 /* SONG: LINE, PAT, BARS, LINES */
{
    int n = Q.song_n;
    if (kn == 0) sg_cur = n ? clampi(sg_cur + d, 0, n - 1) : 0;
    else if (Q.song_rec) say_bad("SONG REC RUNNING");
    else if (kn == 3) {
        seq_song_set_count(&Q, n + d);
        if (Q.song_n > n) sg_cur = Q.song_n - 1;
        if (sg_cur >= Q.song_n) sg_cur = Q.song_n ? Q.song_n - 1 : 0;
        if (!Q.song_n) say("NO SONG NOW");
    } else if (!n) say_bad("KNOB 4: ADD LINES");
    else if (kn == 1) seq_song_set_pat(&Q, sg_cur, -1, clampi(Q.song[sg_cur].pat[trk] + d, 0, SEQ_NPAT - 1));
    else seq_song_set_len(&Q, sg_cur, seq_song_len_of(&Q, sg_cur) + d);
}
COLD static void midi_turn(int pg, int kn, int d)         /* SYNC: SYNC, CLOCK OUT; MIDI: IN, GOT, OUT, BEND; REMOTE: FX CH, DR MAP, REMOTE, LEARN CLEAR */
{
    if (pg == PG_SYNC && kn == 0) {
        if (MC.sync == MIDI_SYNC_EXT && d < 0) ext_start = 0;
        MC.sync = (uint8_t)(d > 0 ? MIDI_SYNC_EXT : MIDI_SYNC_INT); say(MC.sync == MIDI_SYNC_EXT ? "FOLLOWS MIDI CLOCK (USB, TRS)" : "INTERNAL TEMPO");
    }
    if (pg == PG_SYNC && kn == 1) { MC.clk_out = (uint8_t)(d > 0); say(MC.clk_out ? "CLOCK SENT ON USB" : "CLOCK OUT OFF"); }
    if (pg == PG_MIDI && kn == 0) {
        add8(&MC.in, d, 0, MIDI_IN_N - 1);
        say(MC.in == MIDI_IN_TRACKS ? "CHANNEL 1-4: TRACKS · 10: DRUMS" : MC.in == MIDI_IN_SEL ? "ALL CHANNELS: TRACK CHOSEN" : "MIDI IN OFF");
    }
    if (pg == PG_MIDI && kn == 2) { add8(&MC.out, d, 0, MIDI_OUT_N - 1); say(MC.out == MIDI_OUT_KEYS ? "OUT: THE KEYS" : MC.out == MIDI_OUT_SEQ ? "OUT: KEYS, SEQUENCER, ARP" : "MIDI OUT OFF"); }
    if (pg == PG_MIDI && kn == 3) add8(&m_bend, d, 1, 12);
    if (pg == PG_MIDI2 && (kn == 0 || kn == 2)) {         /* (a channel: OFF, 1..10, 16: the others are taken) */
        uint8_t *c = kn ? &m_rmch : &m_fxch; int x = *c + d; *c = (uint8_t)(x < 0 ? 0 : x > 10 ? d > 0 ? 16 : 10 : x);
        say(kn ? *c ? "REMOTE: CC 102-115 = THE BUTTONS" : "REMOTE OFF" : *c ? "FX CH: NOTES 53-79 = PUNCH-INS" : "FX CH OFF");
    }
    if (pg == PG_MIDI2 && kn == 1) { MC.dmap = (uint8_t)(d > 0 ? MIDI_DMAP_PADS : MIDI_DMAP_GM); say(MC.dmap ? "DRUMS: NOTES 36 TO 51" : "GM NOTES: 36 KICK, 38 SNARE"); }
    if (pg == PG_MIDI2 && kn == 3 && d > 0 && go_again(22, ml_count() ? "FORGET THE CCS" : 0)) ml_clear();
    if (MC.in == MIDI_IN_OFF) midi_all_off(-1);
    t_input = time_ticks();
}
COLD static void page_turn(int pg, int kn, int d, int da) /* page pg's KNOB kn + 1, d detents (da: a fast turn counted more) */
{
    gb_track *k = &S.trk[trk]; seq_track *s = &Q.t[trk]; int en = k->patch.engine;
    if (pg >= PG_OMNI && pg <= PG_SPLIT2) { om_turn(pg, kn, d, da); return; }
    if (pg >= PG_HARP && pg <= PG_HARP4) { harp_turn(pg, kn, d, da); return; }
    if (pg >= PG_RIFF && pg <= PG_RIFF4) { riff_turn(pg, kn, d, da); return; }
    if (dk_row(pg) >= 0) {                                /* PULSE: this sound's SOURCE FILTER HIT AMP MIX, 2 a detent (CHOKE 1) */
        int n = last_note & 15, f = DKP[dk_row(pg)][kn];
        if (drum_knob_name(&k->patch, n, f)) { dk_turn(&k->patch, n, f, d); drum_hear(); }
        return;
    }
    switch (pg) {
    case PG_TRACKS: {
        int m = kn == 0 ? 0 : kn == 1 ? 1 : kn == 2 ? 6 : 5, was = mo_grab(trk, SEQ_LK_LEVEL + m);
        if (kn == 0) sm_add(&k->level, da);
        if (kn == 1) sm_add(&k->pan, da);
        if (kn == 2) sm_add(&k->lcut, da);                /* LO CUT: its own high-pass */
        if (kn == 3) {                                    /* HI CUT: the filter's low-pass side (up takes it over from MIX's high-pass, down to OFF) */
            float x = -k->filt.tgt; if (x > 0.0f || da > 0) sm_set(&k->filt, -clamp01((x > 0.0f ? x : 0.0f) + 0.01f * (float)da));
        }
        motion(trk, SEQ_LK_LEVEL + m, was);                 /* (LEVEL PAN, the filter: locks too) */
        return; }
    case PG_MIX: {                                        /* GLO > MIX: a knob, a track; the row PRESETS chose */
        gb_track *m = &S.trk[kn]; gb_smooth *const R[6] = { &m->level, &m->pan, &m->filt, &m->send_cho, &m->send_dly, &m->send_rev };
        static const uint8_t M[6] = { 0, 1, 5, 2, 3, 4 }; int was = mo_grab(kn, SEQ_LK_LEVEL + M[mix_row]);
        if (mix_row == 2) dj_add(R[2], da); else sm_add(R[mix_row], da);
        motion(kn, SEQ_LK_LEVEL + M[mix_row], was);
        return; }
    case PG_PUNCH: if (kn == 0) { int was = mo_grab(trk, SEQ_LK_FILT); dj_add(&k->filt, da); motion(trk, SEQ_LK_FILT, was); } return;   /* the track's filter; the master's: GLO > MASTER */
    case PG_SEL: keys_turn(kn, d, 0); return;
    case PG_SEL2:
        if (kn == 0) keys_turn(0, d, 1);
        if (kn == 1 && trk == 1 && om_omni()) say("OMNI: PAGE STRUM"); else if (kn == 1) strum[trk] = (int8_t)clampi(strum[trk] + 2 * da, -100, 100);
        if (kn == 2) vlead[trk] = (uint8_t)(d > 0);
        return;
    case PG_ARP: case PG_ARP2: {
        arp_cfg *c = &arpc[trk]; int j = kn + (pg == PG_ARP2 ? 4 : 0);
        if (j == 0) add8(&c->mode, d, 0, AM_N - 1);
        if (j == 1) add8(&c->rate, d, 0, 6);
        if (j == 2) add8(&c->oct, d, 1, 4);
        if (j == 3) add8(&c->gate, 2 * da, 5, 100);
        if (j == 4) add8(&c->swing, 2 * da, 0, 100);
        if (j == 5) add8(&c->prob, 2 * da, 0, 100);
        if (j == 6) {
            c->hold = (uint8_t)(d > 0);
            if (!c->hold) { kh_release(); if (A.trk == trk && !A.keys) { A.n = 0; A.latched = 0; } }
            if (c->hold && c->mode == AM_OFF) say("HOLD: NOTES STAY ON");
        }
        if (j == 7) c->ord = (uint8_t)(d > 0);
        return; }
    case PG_GRID:                                        /* (recording: the grid's keys play, its knobs as SEQ held) */
        if (grid_on()) { grid_turn(kn, d); return; }
        if (kn == 0) pick_note(d);
        if (kn == 1) add8(&s->quant, 5 * d, 0, 100);      /* (held as tapped; DIV SWING: PATTERN) */
        if (kn == 2) seq_set_gate(&Q, trk, s->gate + 5 * d);
        if (kn == 3) step_len(da);
        return;
    case PG_NOTES: case PG_NOTES2: notes_turn(NE_KN[pg == PG_NOTES2][kn], d); return;
    case PG_PAT:
        if (kn == 0) step_len(da);
        if (kn == 1) seq_set_div(&Q, trk, s->div + d);
        if (kn == 2) seq_set_swing(&Q, trk, s->swing + 2 * da);
        if (kn == 3) seq_set_gate(&Q, trk, s->gate + 5 * d);
        return;
    case PG_GROOVE: {                                     /* a sound's SWING: AUTO, then 0..100 */
        int n = last_note & 15, w = Q.nsw[n];
        if (kn == 0) pick_note(d);
        if (kn == 1) seq_set_nswing(&Q, n, !w ? (d > 0 ? 0 : -1) : w + 2 * da <= 1 ? (w > 1 ? 0 : -1) : w - 1 + 2 * da);
        return; }
    case PG_CLIPS: if (ln_hold >= 0) ln_knob(kn, d); return;   /* a clip held + a knob */
    case PG_SONG: song_turn(kn, d); return;
    case PG_SCENES: pat_page_knob(kn, d); return;
    case PG_TOOLS: tools_knob(kn, d); return;
    case PG_PROJ: if (kn < 3 && d > 0) home_do(kn == 0 ? HK_SAVE : kn == 1 ? HK_NEW : HK_OPEN); return;
    case PG_USER:                                         /* SLOT LOAD ERASE SAVE */
        if (kn == 0) { us_place = clampi(us_place + d, 0, US_N - 1); go_arm = 0; }
        else if (d < 0) return;
        else if (kn == 3) { char b[20]; *put_s(put_s(b, "OVER "), us_name(us_place)) = 0; if (go_again(21, us_used(us_place) ? b : 0)) user_save(us_place, trk, -1, 0); }
        else if (!us_used(us_place)) say_bad("EMPTY SLOT");
        else if (kn == 1) { char b[32]; if (!trk_takes(trk, us_eng[us_place])) say_bad("NOT THIS TRACK'S"); else if (snd_load(trk, US_BASE + us_place)) { *put_s(put_s(b, "LOADED: "), us_name(us_place)) = 0; say(b); } }
        else { char b[20]; *put_s(put_s(b, "ERASE "), us_name(us_place)) = 0; if (go_again(20, b)) user_save(us_place, -1, 0, 0); }
        return;
    case PG_SND: sb_back = -1; sb_knob(kn, d); return;    /* (a knob turned, SOUNDS stays) */
    case PG_DIST: case PG_CHO: fx_turn(pg, kn, d, da); return;
    case PG_FX: if (kn == 0) set_param(SP_DIST, da); else { int was = mo_grab(trk, SEQ_LK_LEVEL + 1 + kn); sm_add(mix_of(trk, 1 + kn), da); motion(trk, SEQ_LK_LEVEL + 1 + kn, was); } return;
    case PG_DLY: case PG_REV:                             /* the delay's TIME FDBK TONE MIX, the reverb's SIZE DAMP */
        if (kn == 0 && pg == PG_DLY) dly_turn(d);
        else if (kn == 0) S.rev_fb = rev_size(S.rev_fb + 0.01f * (float)da);
        else if (kn == 1 && pg == PG_DLY) S.dly_fb = dly_fdbk(S.dly_fb + 0.01f * (float)da);
        else if (pg == PG_DLY || kn == 1) { add8(&fxv[pg == PG_DLY ? kn - 2 : 2], da, 0, 127); fxv_apply(); }
        return;
    case PG_TEX1:
        if (kn == 0) add8(&S.tx[0], d, 0, 6 + SMP_NUSR);
        if (kn == 1 || kn == 3) add8(&S.tx[kn], da, 0, 127);
        if (kn == 2) S.tx[2] = (uint8_t)(int8_t)clampi((int8_t)S.tx[2] + da, -64, 63);
        return;
    case PG_TEX2: if (kn == 0) add8(&S.tx[4], d, 0, 4); else if (kn < 3) S.tx[4 + kn] = (uint8_t)(d > 0); return;
    case PG_MIDI: case PG_MIDI2: case PG_SYNC: midi_turn(pg, kn, d); return;
    case PG_REC:
        if (kn == 0) { rec_keep = (uint8_t)(d > 0); say(rec_keep ? "TRACK CHANGED: REC GOES ON" : "TRACK CHANGED: REC STOPS"); }
        if (kn == 1 || kn == 2) rec_opt(kn - 1, d);
        if (kn == 3) hs[HS_DPREV] = (uint8_t)(d > 0);
        return;
    case PG_TEMPO:
        if (kn == 0) { if (ext_on(time_ticks())) say("TEMPO: THE MIDI CLOCK"); else tempo(Q.bpm + (float)da); }
        if (kn == 1) seq_set_swing(&Q, -1, Q.swing + 2 * da);
        if (kn == 2) click_mode = clampi(click_mode + d, 0, 2);
        return;
    case PG_GLUE:                                         /* GLO > GLUE: AMOUNT, TRACK, IN / OUT */
        if (kn == 0) S.glue = clamp01(S.glue + 0.01f * (float)da);
        if (kn == 1) add8(&glue_sel, d, 0, NTRK - 1);
        if (kn == 2) { if (d > 0) S.glue_excl &= ~(1u << glue_sel); else S.glue_excl |= 1u << glue_sel; }
        return;
    case PG_COLOR: if (kn < 3) { float *c = kn == 0 ? &S.tilt : kn == 1 ? &S.lowsh : &S.odrive; *c = clampf(*c + 0.01f * (float)da, kn == 2 ? 0.0f : -1.0f, 1.0f); } return;   /* TILT LOW -100..+100, DRIVE 0..100 */
    case PG_DUCK: if (kn < 3) add8(&S.duck_trk[kn], da, 0, 100); else add8(&S.duck_len, d, 0, 2); return;
    case PG_MASTER:                                       /* GLO > MASTER: VINYL DUCK FILTER */
        if (kn == 0) S.dust = clamp01(S.dust + 0.01f * (float)da);
        if (kn == 1) S.duck = clamp01(S.duck + 0.01f * (float)da);
        if (kn == 2) dj_add(&S.mfilt, da);
        return;
    case PG_DSOUND: {
        gb_patch *dp = &k->patch; int n = last_note & 15;
        if (kn == 0) { pick_note(d); return; }
        if (kn == 1) dp->dtune[n] = (int8_t)clampi(dp->dtune[n] + d, -8, 7);
        if (kn == 2) dk_turn(dp, n, GB_DK_LOFI, d);       /* PULSE: the sound's LOFI (DECAY: AMP) */
        if (kn == 3) dp->ddec[n] = gb_dpack(GB_DDEC(dp->ddec[n]), gb_dlev(dp->ddec[n]) + d);   /* (this sound alone; the kit's level: MIX) */
        drum_hear(); return; }
    case PG_VOICE2:                                       /* EDIT > TRIM: TRIM DTUNE, SLICE's START; ACID's own: below */
        if (en == ENG_ACID) break;
        if (kn < 2) set_param(P_VO2[kn], da); else if (kn == 2 && en == ENG_SLICE) set_param(SP_E2, d);
        return;
    case PG_KIT:                                          /* PULSE's KIT: KIT LEVEL REVERB PAN */
        if (kn == 0) { int j = kit_pos(kit_now()) + (d > 0 ? 1 : -1); if (j >= 0 && j < NKIT) kit_choose(kit_at(j)); }
        else sm_add(kn == 1 ? &k->level : kn == 2 ? &k->send_rev : &k->pan, da);
        return;
    case PG_ROLL: if (kn == 0) roll_rate = clampi(roll_rate + d, 0, 4); return;   /* ARP held, PULSE's ARP: how fast the keys repeat */
    case PG_MUTE: return;                                 /* (the keys do it) */
    default: break;
    }
    int pi = params_of(pg, trk)[kn];                      /* the sound's pages */
    if (pi == -3) { dust_mode(d); return; }
    if (pi <= -4) {                                       /* the cell played's own */
        int c = kit_cell(trk, last_notes[trk] >= 60 ? last_notes[trk] : 60); if (c < 0) return;
        if (pi == -4) add8(&kvol[c], da, 0, 100);
        if (pi == -5) kpit[c] = (int8_t)clampi(kpit[c] + d, -24, 24);
        if (pi == -6) { add8(&kply[c], d, 1, 4); if (kply[c] != 4 && ((ktog >> c) & 1u)) { ktog &= (uint16_t)~(1u << c); snd_note_off(&S, ktog_o[c], 0, ktog_n[c]); } }
        if (pi == -7) add8(&kdec[c], da, 1, 127);
        return;
    }
    if (pi < 0 || !pdesc_of(en, pi)->name[0]) return;
    const gb_pd *r = gb_pd_of(en, pi);
    int fm = pdesc_of(en, pi)->fmt, ch = fm >= PF_LIST || r->max - r->min < 30;   /* (a short range: a step a click) */
    set_param(pi, fm == PF_LIST8 ? 8 * d : ch ? d : da);
}
/* the seven encoders. SELECT: the button's families of pages (HOME, a button held: the tempo). PRESETS: that button's pages one by one (HOME, SOUNDS: the
 * track's sound; NOTES: the zoom; MIX: its rows; CLIPS: the scenes). ALGORITHM: the track. KNOB 1..4: what the screen names */
COLD static void encoders(void)
{
    for (int e = 0; e < 7; e++) {
        int d = panel_enc_take(e) + ee[e]; ee[e] = 0;
        if (!d) continue;
        sv_at = 0;                                        /* (as buttons: the FM-1's page) */
        /* the acceleration: a fast turn goes further (lists and names stay one a click) */
        static uint32_t t_enc[7];
        uint32_t tn = time_ticks(), us = (tn - t_enc[e]) / lsb; t_enc[e] = tn;
        int da = d * (!hs[HS_ACCEL] ? 1 : us < 25000u ? 4 : us < 60000u ? 2 : 1), way = d > 0 ? 1 : -1;
        t_input = tn;
        int kn = e >= ENC_KNOB1 && e <= ENC_KNOB4 ? e - ENC_KNOB1 : -1;
        if (kn >= 0) { hot_k = (uint8_t)kn; t_hot = tn; } /* (its value white a moment) */
        if ((t_rec_down || rec_opts) && (kn == 0 || kn == 1) && (held_btn & (1u << BTN_REC))) { t_rec_down = 0; rec_opts = 1; rec_opt(kn, d); continue; }   /* REC held: WRITE, PASS (let go, REC stays as it was) */
        if (hold_step >= 0) { step_turn(e, kn, d, da); continue; }
        uint32_t L = lay(); int pg = L ? -1 : sticky;     /* the page the knobs are on (-1: a button held) */
        if ((L & (1u << BTN_HOME)) && (e == ENC_SELECT || e == ENC_PRESETS)) { layer_used = 1; if (home_sec) menu_walk(d, e == ENC_PRESETS); continue; }
        if ((L & (1u << BTN_HOME)) && home_sec) {
            if (kn < 0) continue;
            layer_used = 1; pg = HOME_PG[home_sec];       /* a section that is a page: its own knobs */
            if (pg) page_turn(pg, kn, d, da); else home_knob(home_sec, kn, d);
            continue;
        }
        int rec = (recording_armed || countin) && !Q.playing && !ft_on && !L && sticky == armed_page;   /* the REC screen */
        int clips = (L & (1u << BTN_SAVE)) || (pg == PG_CLIPS && !rec);
        if (e == ENC_ALGORITHM) {
            /* it stops at the first and the last track (going round made track 4 hard to reach live) */
            int np = clampi(trk + d, 0, NTRK - 1);
            if (clips) { if (L) { layer_used = 1; tempo(Q.bpm + (float)da); } else if (ln_hold < 0 && np != trk) select_track(np); }
            else if (np != trk) select_track(np);
            continue;
        }
        if (L) layer_used = 1;
        if (e == ENC_PRESETS) {
            if (IS_NOTES(pg) && !rec) { char b[16]; ne_zoom = clampi(ne_zoom + way, 0, 3); *put_s(put_u(put_s(b, "ZOOM "), NE_ZOOM[ne_zoom]), " STEPS") = 0; say(b); }   /* 8 16 32 64 */
            else if (clips) ln_top = clampi(ln_top + d, 0, SEQ_NPAT - 4);   /* CLIPS: the scenes */
            else if (L || rec || pg == PG_TRACKS || pg == PG_SND) choose_preset(d);
            else pg_turn(d);
        } else if (e == ENC_SELECT) {
            if (clips && L) ln_top = clampi(ln_top + d, 0, SEQ_NPAT - 4);   /* (SAVE held: the scenes too) */
            else if (clips && ln_hold >= 0) continue;     /* (a clip held to be copied: its page stays) */
            else if (L & (1u << BTN_FX)) S.pk_fade = (uint8_t)clampi(S.pk_fade + d, 0, 15);
            else if (L & (1u << BTN_SEQ)) { int np = page + way; if (np >= 0 && np * 16 < Q.t[trk].pat[Q.t[trk].cur].steps) page = np; }   /* the 16 steps' block */
            else if (pg == PG_SND) { sb_t = tn; sb_page_step(d, 1); }   /* SOUNDS: its pages, category after category */
            else if (L || rec || !pg_walk(d)) tempo(Q.bpm + (float)da);
        } else if (rec) rec_turn(kn, d);
        else if (!L) page_turn(pg, kn, d, da);
        else if (L & (1u << BTN_FX)) page_turn(PG_PUNCH, kn, d, da);
        else if (L & (1u << BTN_SEL)) keys_turn(kn, d, 1);
        else if (L & (1u << BTN_SEQ)) page_turn(PG_GRID, kn, d, da);
        else if (L & (1u << BTN_ARP)) page_turn(PG_ROLL, kn, d, da);
        else if (L & (1u << BTN_SAVE)) page_turn(PG_CLIPS, kn, d, da);
        else if (L & (1u << BTN_EDIT)) {                  /* ERASE: shift, length, transpose (one undo a hold) */
            one_undo();
            if (kn == 0) seq_shift(&Q, trk, d);
            if (kn == 1 && !seq_resize(&Q, trk, d)) say_bad(NO_ROOM);
            if (kn == 2 && !is_drum(trk)) seq_transpose(&Q, trk, d);
        }
    }
}
/* the interface's round (the panel read): from the flash window (COLD), never while a save has it off */
/* the timer's interrupt, 4000 times a second: a column of the panel each time, the USB port every other */
static void tick(void) { static uint8_t odd; panel_tick(); if ((odd ^= 1u)) usb_tick(); }
static uint32_t t_ui;                       /* the last pass of the panel and the screen */
static uint32_t t_pot, t_stat, t_autosave, ld_sum, ld_halves, ld_peak;
COLD __attribute__((noinline)) static void ui_round(void)
{
    if (cal_step >= 0) { cal_tick(); leds(); msg_tick(); panel_dark(); ui_step(); return; }
    if (ed_pending && !ed_tx_n) ed_request();
    if (splash_on && ((time_ticks() - splash_t0) / lsb > VIS_SPLASH_MS * 1000u || held_btn || panel_keys() || ek_held || t_input != splash_t0)) {
        splash_on = 0; if (splash_bad) say_bad(splash_say); else if (splash_say) say_imp(splash_say);
    }
    /* the sound served between the round's parts when its half is due (audio_yield) */
    TWP("buttons", buttons()); audio_yield(); TWP("sb_tick", sb_tick()); TWP("keys", keys()); audio_yield();
    TWP("notes_advance", notes_advance()); TWP("erase_pass", erase_pass()); TWP("encoders", encoders()); audio_yield(); TWP("leds", leds());
    TWP("fm6_bank_poll", fm6_bank_poll());
    TWP("msg_tick", msg_tick()); audio_yield();
    {                                               /* the clock in: said when it comes and when it goes */
        static int ext_was;
        int e = ext_on(time_ticks());
        if (e != ext_was) { ext_was = e; if (MC.sync == MIDI_SYNC_EXT) { char b[32], *p = put_s(b, e ? "MIDI CLOCK · " : "MIDI CLOCK LOST"); if (e) { p = put_u(p, (uint32_t)(Q.bpm + 0.5f)); p = put_s(p, " BPM"); } *p = 0; say(b); } }
    }
    uint32_t now = time_ticks();
    if (ft_on && ft_us() > 24000000u) ft_close();  /* the free take: closed after 24 s */
    if (save_soon && !saving && (uint32_t)(now - t_save_soon) > 1600000u * lsb) { save_soon = 0; TWP("save_project(1)", save_project(1)); }
    if (save_at_stop && !Q.playing && !saving && !sbuf_held()) { int sh = save_at_stop == 2; save_at_stop = 0; save_nocommit = 1; save_project(sh); }   /* (stopped: now) */   /* (SAVE + a key) */
    if (fav_dirty && !saving && !Q.playing && flash_ok && !sbuf_held() && (uint32_t)(now - fav_t) > 1200000u * lsb) { fav_dirty = 0; fav_save(); }   /* (your favourites, once they rest; stopped, as the autosave: its erase would cut the sound) */
    /* an editor's transfer left halfway (the page closed, the cable out): dropped, sbuf free again */
    if (saving && ed_wr.on && ed_wr.kind == 0 && (uint32_t)(now - ed_t_last) > 10000000u * lsb) {   /* a project halfway */
        store_proj_abort(); saving = 0; ed_wr.on = 0; say_bad("PROJECT: STOPPED");
    }
    if (!saving && !ed_bk.phase && (ed_wr.on || ed_sm.on || ed_bk.on) && (uint32_t)(now - ed_t_last) > 10000000u * lsb) {
        ed_wr.on = 0; ed_bk.on = 0;
        if (ed_sm.on) { ed_sm.on = 0; ed_sm.phase = 0; say_bad("SAMPLE: STOPPED"); }
    }
    /* the autosave: stopped, untouched for 2.5 s, at most every 20 s. (not while it plays: measured in the twin
     * (pagecost), a save made then is late by up to 1 ms on the audio, a crackle; the changed pattern shows a *) */
    static uint8_t as_wrote;                        /* the last try wrote: 20 s to the next; else a change is kept once at rest */
    if (!Q.playing && !saving && !ed_wr.on && (uint32_t)(now - t_input) > 2500000u * lsb && (uint32_t)(now - t_midi_play) > 2500000u * lsb && (uint32_t)(now - t_autosave) > (!as_wrote && unsaved ? 1000000u : 20000000u) * lsb) {
        static uint32_t held_for;                   /* (the saved project not read: kept, so no autosave: said after each touch, never silent) */
        t_autosave = now; TWP("autosave", save_project(0)); as_wrote = saving;
        if (safe_hold && unsaved && held_for != t_input) { held_for = t_input; say_bad("AUTOSAVE OFF: HOLD SAVE TWICE"); }
    }
    if ((uint32_t)(now - t_pot) > 20000u * lsb) {
        t_pot = now;
        static uint8_t batt_n = 49; if (++batt_n >= 50) { batt_n = 0; batt_poll(); unsaved = flash_ok && !saving && state_sig() != sig_saved; }   /* the battery, once a second */
        int pot = adc_read(ADC_CH_MASTER);
        if (pot >= 0 && ed_mst >= 0 && (pot > ed_mst_pot + 40 || pot < ed_mst_pot - 40)) ed_mst = -1;   /* (the knob turned: back to it) */
        if (pot >= 0 && ed_mst < 0) { float x = (float)pot * (1.0f / 1023.0f); sm_set(&S.master, 0.5f * x * x); ed_mst_pot = pot; }
        else if (ed_mst >= 0) { float x = (float)ed_mst * (1.0f / 126.0f); sm_set(&S.master, 0.5f * x * x); }
    }
    {                                               /* the delay's time follows the tempo */
        static float dly_want;
        float want = dly_frames(DIV[dly_div].b24);
        while (want > DLY_MAX) want *= 0.5f;        /* (dly_real says it) */
        if (S.pk.fx == PK_ECHO) dly_want = 0.0f;    /* (ECHO held: its own time; the tempo's again once let go) */
        else if (want != dly_want) { dly_want = want; sm_set(&S.dly_time, want); }
    }
    if ((uint32_t)(now - t_stat) > 500000u * lsb && ld_halves) {   /* the load, twice a second */
        t_stat = now;
        load_avg = ld_sum / ld_halves; load_peak = ld_peak;
        load_stat(ld_halves);
        static uint32_t windows; if (++windows > 6u && ld_peak > load_max) load_max = ld_peak;   /* (after the first 3 s: the start is not play) */
        ld_sum = 0; ld_halves = 0; ld_peak = 0;
        if (c1_fail) { c1_fail = 0; say_bad("CORE 2: FAILED"); }
        /* core 2 lost once (a job over
         * 4 ms) left every voice on core 0 for good: started again, a few times, half a second later */
        else if (!two && c1_lost && c1_lost < 6u) { c1_lost++; if (cpu1_start() == 0 && cpu1_core_id() == 1u) { two = 1; c1_lost = 1; } }
    }
    panel_dark(); audio_yield();
    TWP("ui_step", ui_step());
}

#ifdef BOOT_DIAG
/* a diagnostic build (fw/build.sh with BOOT_DIAG=1): each step of the start adds a block to a bar across the screen
 * (yellow, white every fifth; green or red for a check) and holds 400 ms, so the blocks seen before a restart say where
 * it stops. In RAM: it must not need the flash window. The panel first, then the second core, then the window's checks:
 * the RAM image's code against the window's copy of it (green: the same), then a call into the window's code */
static void boot_mark(int n, uint16_t c) { lcd_fill(10 + (n - 1) * 11, 104, 8, 32, c); time_wait_us(400000); }
static void boot_step(int n) { boot_mark(n, n % 5 ? LV_ROSE : RGB(255, 255, 255)); }
extern const uint32_t __text_end[];
COLD __attribute__((noinline)) static int boot_xcall(int v) { return v * 3 + 1; }   /* (code in the window) */
static void boot_window(int n)
{
    const uint32_t *ram = (const uint32_t *)(uintptr_t)0x01C30000u, *end = __text_end;
    const uint32_t *win = (const uint32_t *)(uintptr_t)*(const volatile uint32_t *)0x02000124u;   /* (fw/xip.S: "r1 = __payload_start") */
    int same = 1;
    for (; ram < end; ram++, win++) if (*ram != *win) { same = 0; break; }
    boot_mark(n, same ? RGB(40, 230, 90) : RGB(255, 40, 40));
    int (*volatile f)(int) = boot_xcall;                  /* (called through a pointer: not folded away) */
    boot_mark(n + 1, f(5) == 16 ? RGB(40, 230, 90) : RGB(255, 40, 40));
}
#define BOOT_STEP(n) boot_step(n)
#else
#define BOOT_STEP(n) ((void)0)
#endif
/* the start's flash work (out of app_main, which stays in RAM for its loop: this runs once, from the flash
 * window, before any save): the sample bank, your sounds, the project, the pool */
/* the store's flash: kept as a pointer (app/store.c) and read during saves, the window off: in RAM */
static const store_flash SF RAMCONST = { flash_read, flash_erase_start, flash_program_start, flash_busy };
/* (in RAM: an erase or a write keeps the flash window off until it is done; these return with it back on) */
__attribute__((noinline)) static void ram_erase(uint32_t a) { flash_wait_idle(); if (!flash_erase_start(a)) flash_wait_idle(); }
__attribute__((noinline)) static int ram_page(uint32_t a, const void *src) { int r = flash_program_start(a, src, 256); flash_wait_idle(); return r; }
/* the sounds DUST comes with (app/starter.h), put in your free slots at the first start: nothing of yours moved, one there is no room for left out;
 * then the pool's directory, which counts them and says they were given (a start cut before: all again at the next one). The sound is not on
 * yet: worked out in the delay's memory, cleared after */
static uint32_t st_place;                                 /* the slot being filled */
COLD static int starter_page(uint32_t off, const uint8_t *page)
{
    if (off && (!(off & (POOL_SECT - 1u)) || off == 256u)) {     /* a sector's first page (the slot's own is written last): blank, or erased */
        uint32_t a = (st_place + off) & ~(POOL_SECT - 1u), all = ~0u; const uint32_t *w = (const uint32_t *)(const void *)WIN_AT(a);
        for (uint32_t i = 0; i < POOL_SECT / 4u; i++) all &= w[i];
        if (all != ~0u) ram_erase(a);
    }
    return ram_page(st_place + off, page);
}
COLD static void starter_put(void)
{
    _Static_assert(STARTER_MEM <= sizeof fxmem, "the starter's sounds: no room to work in");
    int got = 0;
    ed_pool = pool; ed_pool.given = STARTER_SET;
    for (int i = 0; i < STARTER_N; i++) {
        const uint32_t n = starter_size(i), at = pool_place(&ed_pool, -1, n); int k = 0;
        while (k < SMP_NUSR && ed_pool.size[k]) k++;
        if (!at || k == SMP_NUSR) continue;
        if (!got++) { say_imp("SOUNDS FOR DUST: WAIT"); msg_forever = 1; ui_flush(); }
        st_place = at;
        if (starter_give(i, fxmem, starter_page)) { got = -1; break; }
        ed_pool.at[k] = at; ed_pool.size[k] = (n + POOL_SECT - 1u) / POOL_SECT * POOL_SECT;
        flash_xip_forget(at, ed_pool.size[k]);
        const uint8_t *h = WIN_AT(at);
        if (!smp_user_head_ok(h, ed_pool.size[k]) || crc32_ieee(0, h + 512, n - 512u) != ed_r32(h + 20)) { got = -1; break; }   /* (not what was written: at the next start) */
    }
    if (got >= 0) {
        ed_pool.gen = pool.gen + 1u;
        const uint32_t a = pool_next_at(&pool); uint8_t *o = sbuf;
        for (uint32_t i = 0; i < 512u; i++) o[i] = 0xFF;
        pool_write(&ed_pool, o); ram_erase(a);
        if (!ram_page(a, o) && !ram_page(a + 256u, o + 256u)) { ed_pool.from = a == POOL_DIR_A ? 0u : 1u; pool = ed_pool; }
    }
    if (got) { memset(fxmem, 0, sizeof fxmem); msg_forever = 0; msg_live = 0; msg_gen++; }
}
/* the sample bank's place in the area (tools/mkfw.py reads the first line): empty (256 B), at the end of the
 * firmware's room, app/store.h STORE_APP_MAX (flash 0x70000, why there: said there). The twin keeps its 90 KB test bank,
 * assets/samples.bin, lower, below flash 0x70000 */
#ifndef HOST
#define SMP_BANK_AT 0x6BF00u
_Static_assert(SMP_BANK_AT + 256u == STORE_APP_MAX, "the empty sample bank ends the firmware's room");
#else
#define SMP_BANK_AT 0x55000u
#endif
COLD __attribute__((noinline)) static void boot_flash(void)
{
    /* the projects: SPI0 taken from the flash window (we run from RAM), the last project back */
    smp_bank_set((const uint8_t *)(uintptr_t)(FLASH_WIN + SMP_BANK_AT));   /* the sample bank, checked once */
    BOOT_STEP(8);
    flash_ok = flash_open() == 0;
    if (flash_ok) {
        store_init(&SF);
        BOOT_STEP(9);
        {                                                 /* your sounds; first: a project's tracks on one of them are
                                                           * known as such when it loads */
            int n = store_sounds_load(sbuf, sizeof sbuf); us_from_bytes(sbuf, n);
        }
        {   /* SLOOP 2.8's staging area (flash 0xE0000-0xE4FFF: the update loader that installed us, its request): left
             * over, the boot code could run it again one day. Erased when not blank (no data of ours is there) */
            static uint32_t a[2], r[2];
            if (!flash_read(0xE0000u, a, 8) && !flash_read(0xE4F00u, r, 8) && (a[0] & a[1] & r[0] & r[1]) != 0xFFFFFFFFu)
                for (uint32_t s = 0xE4000u + 0x1000u; s > 0xE0000u; s -= 0x1000u) ram_erase(s - 0x1000u);
        }
        BOOT_STEP(10);
        flash_plain_from(0x74000u);                       /* the pool, in clear through the window (nothing between the firmware's end, 0x70000, and
                                                           * the pool, 0x7D000, is read through it: this is the window's 0x70000, a 64 KB block's start) */
        {                                                 /* the sample pool: its directory's newest good copy */
            uint8_t *a = sbuf, *b = sbuf + 512;
            int ra = !flash_read(POOL_DIR_A, a, POOL_DIR_BYTES), rb = !flash_read(POOL_DIR_B, b, POOL_DIR_BYTES);
            pool_pick(&pool, ra ? a : 0, rb ? b : 0);
            for (int k = 0; k < SMP_NUSR; k++) {
                const uint8_t *h = pool.size[k] ? WIN_AT(pool.at[k]) : 0;
                if (h && !smp_user_head_ok(h, pool.size[k]) && (h[0] == 0xFFu || (h[0] == 'F' && h[1] == 'S'))) pool.at[k] = pool.size[k] = 0;   /* (a transfer cut, a sample of before 6.0: its place is free) */
            }
            if (ra && rb && pool.given < STARTER_SET && !safe_start) starter_put();
            for (int k = 0; k < SMP_NUSR; k++) {
                const uint8_t *h = pool.size[k] ? WIN_AT(pool.at[k]) : 0;
                smp_user_scan(k, h, pool.size[k]);
            }
        }
        slice_scan_all();                                 /* (SLICE's tables: BREAK, the user slots; before the sound) */
        BOOT_STEP(11);
        for (int b = 0; b < FB_NBK; b++) { int k = fb_slot(b); if (pool.size[k]) fb_read(b, pool.at[k]); }   /* your DX7 banks */
        BOOT_STEP(12);
        proj_used = store_proj_find(0, 0, 0) == 0 ? 1u : 0u;   /* the project last: its sounds are known by the slots and the banks there (until 6.0
                                                           * DUST's was not, at each start: no name, its level 1 dB off) */
        BOOT_STEP(13);
        if (!safe_start && proj_used) load_project();
        if (safe_start && proj_used) safe_hold = 1;       /* (the empty project never over yours: saved only when asked twice, HOME) */
        BOOT_STEP(14);
        BOOT_STEP(15);
    }
}

/* the last run's crumb, at the start: what the first message says if it stopped without a power-off */
COLD static void crumb_report(void)
{
    crash_msg[0] = 0;
    if (crumb.magic == CRUMB_MAGIC && crumb.blocks > 0u && crumb.where < W_N && crumb.fx <= (uint32_t)PK_N) {      /* the last run stopped without a power-off */
        static const char *const WN[W_N] = { "?", "MIDI", "SEQ", "VOICES", "MIX/FX", "USB", "SAVE", "FLASH", "SCREEN" };
        char *p = put_s(crash_msg, (sys_reset_bits() & 4u) ? "FROZE IN " : "RESTART IN "); p = put_s(p, WN[crumb.where]);   /* (the watchdog's restart: it had stopped answering) */
        if (crumb.fx >= 1u && crumb.fx <= (uint32_t)PK_N) { p = put_s(p, " · "); p = put_s(p, PK_NAME[crumb.fx - 1u]); }
        uint32_t sec = crumb.blocks / 689u;               /* (689 blocks of 64 a second at 44.1 kHz) */
        p = put_s(p, " · "); p = sec < 120u ? put_s(put_u(p, sec), " S") : put_s(put_u(p, sec / 60u), " MIN");
        /* the load and the voices at the last half, the chip's reset cause (its raw bits: 4 the watchdog) */
        if (crumb.load <= 999u) { p = put_s(p, " · CPU "); p = put_s(put_u(p, crumb.load), "%"); }
        if (crumb.voices <= 99u) { p = put_s(p, " · "); p = put_s(put_u(p, crumb.voices), " V"); }
        { uint32_t r = sys_reset_bits() & 0xFFu; static const char HX[] = "0123456789ABCDEF"; p = put_s(p, " · R"); *p++ = HX[r >> 4]; *p++ = HX[r & 15u]; }
        *p = 0;
    }
}
/* the start, up to the sound on: from the flash window (the slot's room; nothing here runs with it off) */
COLD __attribute__((noinline)) static void start(uint32_t arg)
{
    lsb = arg && arg < 200u ? arg : 60u;
    time_init(lsb);                                       /* (first: the supplies' steps wait on it; on a timer
                                                           * not yet started: a black screen) */
    cpu0_traps_quiet();                                   /* (whatever an earlier firmware armed) */
    (void)sys_reset_bits();                               /* (why the last run ended, read first) */
    sys_supplies_stock();                                 /* (the supplies as M-VAVE's firmware sets them, before the second core
                                                           * starts: at the boot loader's, some FM-1s read the flash and the RAM wrong) */
    crumb_report();                                       /* (the last run, if a restart ended it) */
    crumb.magic = CRUMB_MAGIC; crumb.fx = 0; crumb.blocks = 0; crumb.load = 1000u; crumb.voices = 100u; crumb_at(W_NONE);
#ifdef BOOT_DIAG
    lcd_init();
    BOOT_STEP(1);
    int c1 = cpu1_start();
    BOOT_STEP(2);
    boot_window(3);                                       /* (blocks 3 and 4) */
#else
    int c1 = cpu1_start();                                /* first, before any other work */
    lcd_init();
#endif
    panel_init();
    adc_init();
    keys_map();
    BOOT_STEP(5);
    if (c1 == 0 && cpu1_core_id() == 1u) two = 1;
    gb_par_run = par_run; gb_par_wait = par_wait;
#ifdef HOST
    gb_clock = (const volatile uint32_t *)&tw_ns;            /* (the twin's: ns, low word) */
#else
    gb_clock = &T0_CNT;                                      /* (time_ticks': the LSB clock) */
#endif
    memset(eo, 0, sizeof eo); memset(base, 0, sizeof base); memset(st_q, 0, sizeof st_q);   /* (.lowbss) */
    snd_init(&S, fxmem, pmem); S.mix_gain = 2.83f;  /* (9 dB up before the limiter, measured:
                                                     * a 4-track groove at the tracks' 70 % peaks at -3.9 dBFS, unlimited; all
                                                     * at 100 %, 0.2 dB of limiting at most. The DAC stays 6 dB under the
                                                     * limiter's ceiling (below): the analog stage cannot clip) */
    float rate = (float)AUDIO_RATE_NUM / (float)AUDIO_RATE_DEN;
    rate_hz = rate;
    sm_jump(&S.dly_time, rate * 60.0f / 120.0f * 0.75f); /* (a dotted eighth until the project's tempo) */
    sm_jump(&S.master, 0.0f);
    midi_cfg_default(&MC);
    mclk_init(&MK, lsb);
    BOOT_STEP(6);
    new_project(1);
    BOOT_STEP(7);
    for (int i = 0; i < 20 * 11; i++) { panel_step(); time_wait_us(60); }   /* (a few frames: the buttons held at power-on) */
    if ((panel_raw_buttons() & 3u) == 1u) {               /* OCT- alone: RESCUE */
        rescue = 1; ui_flush();
        for (;;) {
            panel_step(); time_wait_us(60);
            uint32_t rel, pr = panel_button_edges(&rel);
            if (pr & (1u << BTN_REC)) sys_download_mode();
            if (pr & (1u << BTN_PLAY)) break;
        }
        rescue = 0; safe_start = 1; new_project(0);       /* (empty, as said) */
    }
    boot_flash();
    BOOT_STEP(16);
    mp_usb.sxe = ed_rx; mp_usb.sxe_cap = sizeof ed_rx;
    usb_midi_open();                                      /* (25 ms: before the sound) */
    trs_midi_open();
    if (!boot_msg && hs[HS_LOWCUT]) boot_msg = "SPEAKER LOWCUT ON: MENU > AUDIO";   /* (a low cut no one saw) */
    splash_bad = (uint8_t)(!two || crash_msg[0]); splash_say = !two ? "CORE 2: SILENT" : crash_msg[0] ? crash_msg : safe_start ? "SAFE START: AN EMPTY PROJECT" : boot_msg;   /* (no popup with the name and version) */
    if ((panel_raw_buttons() & 3u) == 3u) { cal_start(); if (splash_bad) say_bad(splash_say); }   /* OCT- and OCT+ held: the calibration */
    else { splash_on = 1; splash_t0 = time_ticks(); }
    BOOT_STEP(17);
    ui_flush();                                           /* the first screen, whole, before the sound */
    BOOT_STEP(18);
    int a = audio_start(abuf, HALF_FRAMES * 2u);
    if (a != AUDIO_OK) { say_bad(a == AUDIO_ERR_PLL ? "SOUND: UNKNOWN PLL" : "SOUND: ERROR"); msg_forever = 1; ui_flush(); for (;;) ; }
    BOOT_STEP(19);
    usb_by_tick(); irq_start(tick); panel_ticking();       /* (the panel from the interrupt, the lights steady) */
    sys_wdt_arm();                                        /* (~4 s without the loop: a restart, which then says where) */
    BOOT_STEP(20);                   /* the USB port from the 2 kHz tick (its audio input's packets) */
}
/* ---------------------------------------------------------------- the sound's halves
 * a half of the sound is due every 5.8 ms; the main loop makes it, then
 * serves the interface. A job of the interface longer than what the sound leaves of the 5.8 ms (a save made the
 * project's bytes in one go: 0.3 M instructions, 5.6 M for a large project, tens of ms on the FM-1) let the output play
 * the last half again: the crackle. audio_yield, called from inside the long jobs (app/project.c project_yield, the
 * interface's round between its parts), makes the half when it is due. A load (the sound replaced under it) is
 * served with silence instead (ay_quiet), after a half that fades out */
static uint32_t ay_over, ay_t_over; static int overload_say, ay_busy;
static volatile uint8_t ay_quiet;                          /* 1: the next half fades out, then 2: the halves silent */
static void audio_half(void)
{
    ay_busy = 1;
    panel_dark();
    /* a page of a save being written: waited for (well under a millisecond), so that the samples and the
     * kits, read from the flash, are not silent for this half (a stutter while it played) */
    if (!flash_xip_on() && saving && !store_erasing()) { uint32_t tw = time_ticks(); while (!flash_xip_on() && (uint32_t)(time_ticks() - tw) < 2000u * lsb) flash_busy(); }   /* (2 ms, a slower part's page: 1.2 before) */
#ifdef HOST
    if (!flash_xip_on()) dark_halves++;
    ay_halves++;
#endif
    uint32_t t0 = time_ticks();
    t_half = t0;
#ifdef HOST
    if (ay_quiet == 2) tw_quiet_half = 1;
#endif
    int32_t *h = audio_free_half();
    if (ay_quiet == 2) {                                 /* (a load: the sound being replaced is not played) */
        for (uint32_t i = 0; i < 2u * HALF_FRAMES; i++) h[i] = 0;
        audio_half_done(); ay_busy = 0;
#ifdef HOST
        ay_last = twp_ns(); ay_last_job = twp_cur;
#endif
        return;
    }
#ifdef HOST
    uint64_t twp_h = twp_ns();
#endif
    for (uint32_t b = 0; b < HALF_FRAMES / GB_BLOCK; b++) {
        if (b) midi_poll();                          /* (the wires read between the blocks too) */
        blk_t = t0 + b * blk_ticks;
        render_block(h + b * GB_BLOCK * 2u);
    }
#ifdef HOST
    twp_add("render(half)", twp_ns() - twp_h);
#endif
    if (ay_quiet == 1) {                                 /* (the half before a load: down to nothing) */
        for (uint32_t i = 0; i < HALF_FRAMES; i++) { int32_t g = (int32_t)(HALF_FRAMES - 1u - i); h[2 * i] = (int32_t)((int64_t)h[2 * i] * g / HALF_FRAMES); h[2 * i + 1] = (int32_t)((int64_t)h[2 * i + 1] * g / HALF_FRAMES); }
        ay_quiet = 2;
    }
    audio_half_done();
    uint32_t pct = (time_ticks() - t0) * 100u / half_ticks;
    crumb.load = pct > 999u ? 999u : pct; crumb.voices = (uint32_t)snd_voices(&S);   /* (told after a restart) */
    ld_wall += time_ticks() - t0; ld_sum += pct; ld_halves++; if (pct > ld_peak) ld_peak = pct;
    snd_guard(&S, pct, ay_over >= 8u ? 4 : 8);       /* the load guard (G14; long over: down to 4 voices) */
    /* said with the interface, not here: this runs while a save has the window off, and say_bad is
     * the window's (a heavy sound saved while it played froze the FM-1) */
    if (pct > 100u && ++ay_over == 8u && (uint32_t)(t0 - ay_t_over) > 5000000u * lsb) { ay_t_over = t0; overload_say = 1; }
    if (pct <= 100u) ay_over = 0;
    ay_busy = 0;
#ifdef HOST
    ay_last = twp_ns(); ay_last_job = twp_cur;           /* (the half's own making: not a gap) */
#endif
}
/* the half made now if it is due (from the interface's long jobs; never from inside a half) */
static void audio_yield(void)
{
#ifdef HOST
    static int off = -1; if (off < 0) off = getenv("TWIN_NOYIELD") != 0;   /* (the twin: without it, to compare) */
    if (off) return;
    ay_mark();
#endif
    if (!ay_busy && audio_half_free()) audio_half();
}
/* while a job replaces the sound: the half due given silence, nothing rendered (a shallow stack: called from deep in
 * the project's reader) */
static void audio_quiet(void)
{
#ifdef HOST
    ay_mark();
#endif
    if (ay_busy || !audio_half_free()) return;
    t_half = time_ticks();
#ifdef HOST
    tw_quiet_half = 1;
#endif
    int32_t *h = audio_free_half();
    for (uint32_t i = 0; i < 2u * HALF_FRAMES; i++) h[i] = 0;
    audio_half_done();
#ifdef HOST
    ay_last = twp_ns(); ay_last_job = twp_cur;
#endif
}
/* a job that replaces the sound (a project opened, a new one): the half playing faded out first, the halves
 * silent while it runs (audio_quiet serves them), then the sound back */
static uint8_t quiet_n;
COLD static void quiet_begin(void)
{
    if (quiet_n++ || !half_ticks) return;               /* (one within another: the first; the start: no sound yet) */
    ay_quiet = 1;
    uint32_t t0 = time_ticks();
    while (ay_quiet == 1 && (uint32_t)(time_ticks() - t0) < 20000u * lsb) audio_yield();   /* (its half, faded) */
    ay_quiet = 2; project_yield = audio_quiet;
}
COLD static void quiet_end(void) { if (quiet_n && !--quiet_n) { ay_quiet = 0; project_yield = audio_yield; } }
int app_main(uint32_t arg)
{
    start(arg);
    half_ticks = (uint32_t)((uint64_t)HALF_FRAMES * AUDIO_RATE_DEN * lsb / (AUDIO_RATE_NUM / 1000000u));
    blk_ticks = half_ticks / (HALF_FRAMES / GB_BLOCK);
    t_pot = time_ticks(); t_stat = t_pot; t_autosave = t_pot;
    ay_t_over = time_ticks() - 6000000u * lsb;
    project_yield = audio_yield; store_yield = audio_yield; gfx_between = audio_yield;
    t_input = t_pot; t_midi_play = t_pot; if (splash_on) splash_t0 = t_input;   /* (the logo from here; a knob turned: t_input moves) */
    uint32_t t_wdt = time_ticks();
    for (;;) {
        if ((uint32_t)(time_ticks() - t_wdt) > 100000u * lsb) { t_wdt = time_ticks(); sys_wdt_feed(); }   /* (every 0.1 s) */
        crumb_at(W_MIDI);
        midi_poll();
#ifdef HOST
        ay_mark();
#endif
        if (audio_half_free()) {
            audio_half();
            /* the panel and the screen are served between the halves; a sound that takes all the time never
             * leaves them any (the screen stood still, the buttons did nothing: the FM-1 seemed frozen). Past
             * 60 ms without them, they have their turn anyway: a gap in the sound, but the hands keep control */
            if ((uint32_t)(time_ticks() - t_ui) < 60000u * lsb) continue;
        }
        if (saving && (store_erasing() || (uint32_t)(time_ticks() - t_half) < half_ticks - 1300u * lsb)) {   /* a save: one flash operation at a time, never a wait; a page only with 1.3 ms left before the next half */
            crumb_at(W_SAVE);
            int r; TWP("store_step", r = store_step());
            if (r == 3) { if (ed_wr.on && ed_wr.kind == 0) TWP("ed_proj_pump", ed_proj_pump()); else TWP("proj_feed", proj_feed()); }   /* (the flash idle, the window on: its next part) */
            else if (r == 2 || r < 0) { flash_wait_idle(); saving = 0; save_said = r == 2 ? 1 : r == -2 ? -2 : -1; }
        }
#ifdef HOST
        tw_loop_top();
#endif
        if (!flash_xip_on()) {                              /* the flash at work: the window is off, only RAM code */
            crumb_at(W_FLASH);
            panel_step();
            if (!saving) flash_busy();
            continue;
        }
        if (overload_say) { overload_say = 0; say_bad("CPU OVERLOAD: VOICES CUT"); }   /* (the window on) */
        TWP("slice_scan_poll", slice_scan_poll());                                  /* (SLICE: a user slot just written, scanned a part at a time) */
        if (save_said) {
            /* (taken and cleared first: what follows may start the next flash job, its own kind set: a
             * sample's header would be written as an autosave, the editor never answered) */
            int said = save_said, snd = saving_snd, eslot = ed_save_slot;
            save_said = 0; saving_snd = 0; ed_save_slot = -1;
            if (snd == 3) TWP("ed_job_done", ed_job_done(said > 0));
            else if (said > 0 && snd) say_imp(snd == 4 ? "FAVOURITES KEPT" : "USER SOUNDS SAVED");
            else if (eslot >= 0) {                       /* a project from the editor: opened once written */
                if (said > 0) { TWP("load_project(editor)", load_project()); say_imp("PROJECT RECEIVED"); } else say_bad("PROJECT NOT RECEIVED");
            }
            else if (said > 0) {                         /* (said each time, the autosave's too: the player sees it is kept) */
                proj_used = 1; save_retry = 0;
                if (saving_shown) { say_imp("PROJECT SAVED"); saved_kind = 1; t_saved = time_ticks(); } else say("PROJECT SAVED (AUTO)");
            }
            else if (said == -2 && save_retry < 3) {     /* changed while it was written: written again, from now */
                save_retry++; saved_crc = 0; sig_saved = 0;
                if (saving_shown) { save_soon = 1; t_save_soon = time_ticks() - 1000000u * lsb; say("SAVING AGAIN"); }
            }
            else { saved_crc = 0; sig_saved = 0; save_retry = 0; say_bad("SAVE FAILED"); saved_kind = 2; t_saved = time_ticks(); }
        }
        crumb_at(W_SCREEN);
        if (panel_step()) { panel_dark(); TWP("ui_round", ui_round()); }
        t_ui = time_ticks();
        /* stopped, nobody touching it for 2.5 s, no flash work: the next save's bank erased beforehand, a
         * sector every 0.2 s, after the interface's round (it goes on answering between them); a save while it plays
         * then writes pages only: no stutter */
        { static uint32_t t_prep;
          if (!saving && !Q.playing && !ft_on && !splash_on && cal_step < 0 && !safe_hold && !sbuf_held() && flash_xip_on() &&
              (uint32_t)(time_ticks() - t_input) > 2500000u * lsb && (uint32_t)(time_ticks() - t_midi_play) > 2500000u * lsb &&
              (uint32_t)(time_ticks() - t_prep) > 200000u * lsb) { t_prep = time_ticks(); store_proj_prep(); } }
    }
}
