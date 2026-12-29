/* SPDX-License-Identifier: GPL-3.0-only
 * The engines as the player sees them (engdesc.h). */
#include "engdesc.h"

static const char *const OFF_ON[] = { "OFF", "ON" }, *const CUT_IN[] = { "4", "8", "16", "32", "AUTO" }, *const TRIG[] = { "ONE", "GATE", "LOOP" },
                  *const WAVE[] = { "SAW", "REESE", "808", "SQR" };
#define AS(name, how) { name, how, 0, 0 }
#define NUM(name) AS(name, PF_NUM)
#define LIST(name, of) { name, PF_LIST, sizeof of / sizeof *of, of }
#define NONE NUM("")
const edesc gb_edesc[ENG_N] = {
    [ENG_FM6] = { "FM6", { "PAD", "" }, { AS("ALG", PF_ALG), NUM("GRIT"), AS("BRIGHT", PF_BI), NUM("RATIO"), AS("MOTION", PF_BI), NUM("VELO"), AS("WIDTH", PF_PCT), AS("SOUND", PF_VOICE) }, -1, -1 },
    [ENG_DRUM] = { "DRUMS", { "", "" }, { NUM("KIT"), AS("TUNE", PF_SEMI), NUM("DECAY"), NONE, NONE, NONE, NONE, NONE }, -1, -1 },
    [ENG_SAMPLE] = { "SAMPLE", { "SAMPLE", "TONE" }, { AS("SAMPLE", PF_SLOT), AS("TUNE", PF_SEMI), NUM("BITS"), LIST("LOOP", OFF_ON), NUM("CUT"), NONE, AS("DRIVE", PF_PCT), NONE }, 4, -1 },
    [ENG_SLICE] = { "SLICE", { "KIT", "PLAY" }, { AS("SOURCE", PF_SLOT), LIST("SLICES", CUT_IN), NUM("START"), AS("PITCH", PF_SEMI), LIST("TRIG", TRIG), LIST("BACK", OFF_ON), NUM("DECAY"), NUM("TONE") }, 7, -1 },
    [ENG_ACID] = { "ACID", { "303", "MORE" }, { NUM("CUT"), NUM("RES"), NUM("ENV"), NUM("DEC"), NUM("ACCENT"), LIST("WAVE", WAVE), NUM("DRIVE"), NUM("SLIDE") }, 0, 1 },
};
