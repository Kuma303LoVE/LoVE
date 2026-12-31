/* SPDX-License-Identifier: GPL-3.0-only
 * The factory sounds put on a track (presets.h). Written for this project. */
#include "presets.h"

int preset_patch(gb_sound *s, int trk, int i)
{
    if (i < 0 || i >= gb_npresets || trk < 0 || trk >= GB_NTRACK) return 0;
    const gb_preset *x = &gb_presets[i];
    gb_track *k = &s->trk[trk];
    if ((k->patch.engine == ENG_DRUM) != (x->engine == ENG_DRUM)) return 0;   /* the drum track stays drums */
    gb_patch *p = &k->patch;
    gb_patch_default(p, x->engine);
    for (int e = 0; e < 8; e++) gb_patch_set(p, SP_E0 + e, x->e[e]);
    if (x->engine != ENG_DRUM) {
        gb_patch_set(p, SP_ATK, x->env[0]); gb_patch_set(p, SP_DEC, x->env[1]); gb_patch_set(p, SP_SUS, x->env[2]); gb_patch_set(p, SP_REL, x->env[3]);
        gb_patch_set(p, SP_EFLT, x->fenv); gb_patch_set(p, SP_VOICE, x->mono ? VM_MONO : VM_POLY);
        if (x->engine == ENG_ACID) for (int k = 0; k < SP_N; k++) if (gb_acid_def(k) >= 0) gb_patch_set(p, k, gb_acid_def(k));   /* (its ATK DEC SUS are the 303's extras) */
        gb_patch_set(p, SP_DIST, x->fx[0]);
        for (int j = 0; j + 1 < (int)sizeof x->x && x->x[j] >= 0; j += 2) gb_patch_set(p, x->x[j], x->x[j + 1]);
        p->protect = (uint8_t)(x->kind == K_BASS);
    } else p->protect = 1;
    p->gain = x->gain ? (float)x->gain * 0.001f : 1.0f;
    k->mono_n = 0; k->mono_cur = -1;                      /* (notes sounding go on with their own engine) */
    return 1;
}
void preset_apply(gb_sound *s, int trk, int i)
{
    if (!preset_patch(s, trk, i) || gb_presets[i].engine == ENG_DRUM) return;   /* (a kit: the track's sends stay) */
    const gb_preset *x = &gb_presets[i]; gb_track *k = &s->trk[trk];
    sm_set(&k->send_cho, (float)x->fx[1] * (1.0f / 127.0f)); sm_set(&k->send_dly, (float)x->fx[2] * (1.0f / 127.0f));
    sm_set(&k->send_rev, (float)x->fx[3] * (1.0f / 127.0f));
}
float preset_gain(int i) { return i >= 0 && i < gb_npresets && gb_presets[i].gain ? (float)gb_presets[i].gain * 0.001f : 1.0f; }
