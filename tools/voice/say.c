/* SPDX-License-Identifier: GPL-3.0-only
 * The web editor's small voice: eSpeak NG (GPL-3.0-or-later, github.com/espeak-ng/espeak-ng) behind one call, its few
 * files inside the program (tools/voice/build.sh writes data.h): no disk, no network. Written for this project. */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <espeak-ng/espeak_ng.h>
#include <espeak-ng/speak_lib.h>
#include "data.h"                                         /* FILES[]: name, bytes, length */
#define HOME "/v/espeak-ng-data"
#define OUT __attribute__((visibility("default")))

static const struct file *find(const char *p)
{
    size_t h = strlen(HOME);
    if (strncmp(p, HOME, h) || p[h] != '/') return 0;
    for (unsigned i = 0; i < sizeof FILES / sizeof FILES[0]; i++) if (!strcmp(FILES[i].name, p + h + 1)) return &FILES[i];
    return 0;
}
FILE *__wrap_fopen(const char *p, const char *mode) { const struct file *f = find(p); (void)mode; return f ? fmemopen((void *)f->d, f->n, "r") : 0; }
int __wrap_GetFileLength(const char *p)
{
    const struct file *f = find(p);
    return f ? (int)f->n : !strcmp(p, HOME) || !strcmp(p, HOME "/voices") || !strcmp(p, HOME "/lang") ? -EISDIR : -ENOENT;
}

enum { MOST = 22050 * 60, WORDS = 256 };                  /* a minute at most */
static int16_t *pcm; static int n, up, nw; static int32_t word[WORDS][2];
static int take(short *w, int k, espeak_EVENT *e)
{
    for (; e->type != espeakEVENT_LIST_TERMINATED; e++)
        if (e->type == espeakEVENT_WORD && nw < WORDS) { word[nw][0] = (int32_t)((int64_t)e->audio_position * 22050 / 1000); word[nw++][1] = e->text_position; }
    if (w && k > 0) { if (n + k > MOST) k = MOST - n; memcpy(pcm + n, w, 2 * (size_t)k); n += k; }
    return n >= MOST;
}
/* text (UTF-8) said on one note: its samples' number at 22050 Hz, -1 = no voice. speed: words a minute; pitch 0..100 */
OUT int say(const char *text, int french, int speed, int pitch)
{
    if (!up) {
        espeak_ng_InitializePath("/v");
        if (espeak_ng_Initialize(0) != ENS_OK || espeak_ng_InitializeOutput(ENOUTPUT_MODE_SYNCHRONOUS, 0, 0) != ENS_OK) return -1;
        espeak_SetSynthCallback(take); up = 1;
        if (!(pcm = malloc(2 * MOST))) return -1;
    }
    n = nw = 0;
    if (espeak_ng_SetVoiceByName(french ? "fr" : "en-us") != ENS_OK) return -1;
    espeak_ng_SetParameter(espeakRATE, speed, 0); espeak_ng_SetParameter(espeakPITCH, pitch, 0); espeak_ng_SetParameter(espeakRANGE, 0, 0);
    if (espeak_ng_Synthesize(text, strlen(text) + 1, 0, POS_CHARACTER, 0, espeakCHARS_UTF8, 0, 0) != ENS_OK) return -1;
    espeak_ng_Synchronize();
    return n;
}
OUT int16_t *say_pcm(void) { return pcm; }
OUT int32_t *say_words(void) { return word[0]; }          /* each: where it starts in the sound, its place in the text (from 1) */
OUT int say_nwords(void) { return nw; }
OUT void *say_buf(int bytes) { static void *b; return b = realloc(b, (size_t)bytes); }
