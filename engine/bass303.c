/* SPDX-License-Identifier: GPL-3.0-only */
/* X0X TB-303 bass engine - see bass303.h for what is ported and what is not.
 *
 * Reference: schwung-303 src/dsp/open303/rosic_Open303.{h,cpp} (getSample, triggerNote,
 * slideToNote, calculateEnvModScalerAndOffset), rosic_TeeBeeFilter.h (TB_303 mode),
 * rosic_AnalogEnvelope / DecayEnvelope / LeakyIntegrator / OnePoleFilter / BiquadFilter,
 * rosic_MipMappedWaveTable.cpp (fillWithSaw303 / fillWithSquare303), src/dsp/plugin.cpp
 * (pot ranges) and src/dsp/drive.h (Soft / RAT). */
#include "bass303.h"
#include "fastmath.h"
#if defined(__clang__)
#define B303_SMALL __attribute__((minsize))   /* (a knob moved: once a block at most; small rather than fast, LoVE's flash) */
#else
#define B303_SMALL
#endif

#if defined(__clang__)
#define B303_UNROLL _Pragma("clang loop unroll_count(4)")
#define B303_ROLLED _Pragma("clang loop unroll(disable)")   /* (seldom gone through: small) */
#else
#define B303_UNROLL
#define B303_ROLLED
#endif
#define B303_APART __attribute__((noinline))
#define BN 32                                   /* the samples a stage goes through at a time (the stack: 1.5 KB) */
#define FSO (BASS303_SR * (float)BASS303_OS)    /* oversampled rate */
/* tanh as fm_tanhf's, to the bit: its middle here, where the loops spend most samples, the rest a call away */
B303_APART static float tanh_far(float x) { return fm_tanhf(x); }
static inline float tanh_near(float x)
{
    float z = x * x;
    return x * (1.0f + z * (-0.333333333f + z * (0.133333333f + z * (-0.0539682540f + z * (0.0218694885f +
                z * (-0.00886323552f + z * 0.00359212803f))))));
}
static inline float tanh_q(float x) { float a = fm_fabsf(x); return a < 0.5f && a >= 0.0004f ? tanh_near(x) : tanh_far(x); }

/* DRIVE's four pedals (DIST), after what makes each of Boss's what it is: OD the SD-1 (soft, lopsided, its middle forward), DS
 * the DS-1 (a hard clipper, the middle hollowed after), TURBO the DS-2 on II (harder, a peak near 1 kHz before and
 * after), METAL the MT-2 (its 1 kHz pushed into two clippers, then scooped deep). */
typedef struct { float db, ref, trim, bias, lp, pre_f, pre_db, post_f, post_db, post_a; uint8_t hard; } drv_pedal;
static const drv_pedal DRV[4] = {   /* the gain at the top (dB); the level kept as loud, its trim (dB); the bias; the pole that takes the fizz; the EQ before, after (its width) */
    { 38, 0.11f, -0.5f, 0.35f, 0.45f,  720, 3,   750,   4, 0.8f, 0 },
    { 48, 0.11f, -1.5f, 0.15f, 0.70f, 1500, 3,   500,  -9, 0.9f, 1 },
    { 50, 0.11f, -4, 0.05f, 0.45f,  900, 8,  1000,   7, 0.6f, 1 },
    { 52, 0.11f, -0.5f, 0.0f,  0.50f, 1000, 12,  650, -15, 0.9f, 2 },
};
#define DRV_LOW 0.028f                                          /* (the split: one pole, ~200 Hz) */
static inline float shape(int hard, float x)
{
    if (!hard) return tanh_q(x);
    x = hard > 1 ? 2.0f * tanh_q(x * 0.333333f) : x * 0.666667f;
    x = fm_clampf(x, -1.0f, 1.0f); return x * (1.5f - 0.5f * x * x);   /* (flat past 1.5, a round knee; 1:1 when small, all three) */
}
static inline float bq_run(bass303_bq_t *q, float x)
{
    float y = q->b0 * x + q->z1;
    q->z1 = q->a1 * (x - y) + q->z2;                              /* (a peak: b1 = a1) */
    q->z2 = q->b2 * x - q->a2 * y;
    return y;
}
/* a peak (or a hollow) of db at f, a: its width (sin w / 2Q over sin w) */
B303_SMALL static void bq_peak(bass303_bq_t *q, float f, float db, float a)
{
    float w = FM_TWO_PI * f / BASS303_SR, A = fm_db2lin(0.5f * db), al = fm_sinf(w) * a, k = 1.0f / (1.0f + al / A);
    q->b0 = (1.0f + al * A) * k; q->a1 = -2.0f * fm_cosf(w) * k; q->b2 = (1.0f - al * A) * k; q->a2 = (1.0f - al / A) * k;
}

/* ---- parameters ------------------------------------------------------------------------ */

static const char *const wave_names[] = { "Saw", "Square", "Sine", "Reese" };

/* defaults are schwung-303's (every knob at 0.5, Devilfish values stock), except Volume,
 * lowered from 0.8 so the nominal peak is ~0.5 */
static const x0x_param_t params[BASS303_NPARAMS] = {
    { "Cutoff", 127, 64, 0 },        /* (LoVE) 150 .. 5000 Hz, exponential (Open303: 314 .. 2394; same middle) */
    { "Reso", 127, 64, 0 },          /* (LoVE) 0 .. 130 %: past ~80 the 303 squeals, at the top it sings */
    { "EnvMod", 127, 64, 0 },        /* 0 .. 100 % */
    { "Decay", 127, 64, 0 },         /* 200 .. 2000 ms, exponential (stock 303 range) */
    { "Accent", 127, 64, 0 },        /* 0 .. 100 % */
    { "Wave", 3, 0, wave_names },
    { "Tune", 127, 64, 0 },          /* A4 = 440 + (pot - 64) * 0.625 Hz: 400 .. 479.4 */
    { "Volume", 127, 96, 0 },        /* -60 .. 0 dB; 96 = -14.6 dB: peaks ~0.5 (schwung-303: 102) */
    { "Drive", 127, 0, 0 },          /* 0 = bypass */
    { "Slide", 127, 21, 0 },         /* 2 .. 360 ms (Devilfish); 21 = 61 ms, stock is 60 */
    { "AccDec", 127, 7, 0 },         /* 30 .. 3000 ms (Devilfish); 7 = 194 ms, stock is 200 */
    { "DecWid", 1, 0, 0 },           /* (LoVE) DECAY's range: 0 the 303's (200 .. 2000 ms), 1 Devilfish's (30 .. 3000 ms) */
    { "SoftAt", 127, 0, 0 },         /* (LoVE) the notes not accented: an attack of 0.3 .. 30 ms (Devilfish); 0 = the 303's */
    { "Sub", 127, 0, 0 },            /* (LoVE) a square an octave down, into the filter */
    { "Track", 127, 0, 0 },          /* (LoVE) the cutoff follows the note, 0 .. 100 % (around C3) */
    { "PW", 127, 64, 0 },            /* (LoVE) the square's width; 64 = the 303's */
    { "Muffle", 127, 0, 0 },         /* (LoVE) the VCA's soft clip (Devilfish MUFFLER) */
    { "FM", 127, 0, 0 },             /* (LoVE) the oscillator into the cutoff (Devilfish filter FM) */
};

/* exp(-1/(tau_ms * fs / 1000)): one-pole / RC coefficient */
static float rc_coeff(float tau_ms, float fs)
{
    return tau_ms > 0.0f ? fm_expf(-1000.0f / (tau_ms * fs)) : 0.0f;
}

/* pw[m] = c^m, m = 0..BASS303_CTRL */
static void powers(float *pw, float c)
{
    int m;
    pw[0] = 1.0f;
    for (m = 1; m <= BASS303_CTRL; m++)
        pw[m] = pw[m - 1] * c;
}

/* the main envelope's multiplier changed: its powers, and the closed-form gains of the two RC
 * followers it drives, g[m] = (1-a) sum_{n=1..m} a^(m-n) c^n (so r_m = a^m r_0 + g[m] e_0) */
static void env_tables(bass303_t *b)
{
    int m;
    powers(b->env_pw, b->env_c);
    powers(b->a8_pw, b->a8_c);
    b->g1[0] = 0.0f;
    for (m = 1; m <= BASS303_CTRL; m++) {
        b->g1[m] = b->rc1_c * b->g1[m - 1] + (1.0f - b->rc1_c) * b->env_pw[m];
    }
}

/* (LoVE) SLIDE as the 303's: its RC on the pitch's CV (volts per octave), so the glide is even in semitones, not
 * in Hz (Open303 slews the frequency: up, it lingered low and rushed at the end) */
__attribute__((noinline)) static float slew_log(float y, float to, float c)
{
    y = to * fm_exp2f(c * fm_log2f(y / to));
    return fm_fabsf(y - to) < 1e-4f * to ? to : y;
}
#ifndef BASS_KEEP
#define BASS_KEEP 0.35f   /* (LoVE) the lows given back as RESO goes up: about half what the feedback takes (a 303 thins, not melts) */
#endif
#ifndef ACC_WOW
#define ACC_WOW 2.0f   /* (LoVE) the accent sweep's depth: one accent alone as Open303's, a run of them climbs higher */
#endif
/* Open303::calculateEnvModScalerAndOffset, the measured mapping */
B303_SMALL static void calc_envmod(bass303_t *b)
{
    float e = b->envmod_n;
    float c = fm_log2f(b->cutoff * (1.0f / 313.8152786f)) * (1.0f / 2.931683907f); /* log2(c1/c0) */
    c = fm_clampf(c, 0.0f, 1.0f);                  /* (LoVE: the wider CUTOFF, the measured curve kept at its ends) */
    float slo = 3.773996325f * e + 0.736965594f;
    float shi = 4.194548788f * e + 0.864344901f;
    b->env_scaler = (1.0f - c) * slo + c * shi;
    b->env_offset = 0.048292931f * c + 0.294391201f;
}

/* 303 square = -tanh(F * (2p - 1) + O), F = dB2amp(36.9), O = 4.37 (fillWithSquare303,
 * after its 180 degree circular shift; LoVE: O moved by PW). Mean over a cycle, for the DC the mip-map drops:
 * -(ln cosh(F + O) - ln cosh(F - O)) / 2F; ln cosh(y) = y - ln 2 + ln(1 + e^-2y), y > 0, where e^-2y is below a
 * float's step (F - O >= 11 over PW's range): -((F + O) - (F - O)) / 2F, as Open303's own to the last bit. The hard
 * edge's height tanh(F + O) + tanh(F - O): 2. */
B303_SMALL static void sq_shape(bass303_t *b)
{
    const float F = 69.98419960f, O = b->sq_o;
    b->sq_dc = O == 4.37f ? b->sq_dc0 : -((F + O) - (F - O)) / (2.0f * F);   /* (the 303's: bass303_init's, exactly) */
    b->sq_h = O == 4.37f ? b->sq_h0 : 2.0f;
}
void bass303_set(bass303_t *b, int i, int v) { bass303_setf(b, i, (float)v); }
B303_SMALL static void drv_set(bass303_t *b)
{
    const drv_pedal *d = &DRV[b->d_type];
    float n = b->drv_amt, e = fm_minf(1.0f, 3.0f * n);         /* (its EQ all there from a third of the knob) */
    b->d_gain = fm_db2lin(d->db * n * (1.5f - 0.5f * n)); b->d_keep = 1.0f - 0.7f * n;
    b->d_out = fm_tanhf(d->ref) / fm_tanhf(d->ref * b->d_gain) * fm_db2lin(d->trim * n * n);   /* as loud all along; 1 at 0 */
    b->d_lp = 1.0f - (1.0f - d->lp) * n; b->d_bias = d->bias * n;
    bq_peak(&b->d_pre, d->pre_f, d->pre_db * e, 0.7f); bq_peak(&b->d_post, d->post_f, d->post_db * e, d->post_a);
}
void bass303_set_filter(bass303_t *b, int f)                   /* the 303's own, or another's: its states from nothing */
{
    if (b->flt == f) return;
    b->flt = f; b->f_y1 = b->f_y2 = b->f_y3 = b->f_y4 = b->fb_x1 = b->fb_y1 = 0.0f; b->snap = 1;
}
/* BODY: what is around the filter as in a synth with an ADSR, not as in a 303: a held note stays (the amp and the cutoff fall to a
 * level, not to nothing), let go it dies in a few tens of ms, its lows go into the filter whole, and its oscillators drift by a cent
 * or two, no two notes quite alike; the square's width moves by itself (PW its middle) */
#define BODY_AMP 0.62f                                          /* the amp held; the filter's envelope held */
#define BODY_ENV 0.22f
void bass303_set_body(bass303_t *b, int on)
{
    if (b->body == on) return;
    b->body = on; b->dr_hz = b->dr_det = b->nt_hz = b->nt_cut = 1.0f; if (!b->rnd) b->rnd = 0x2545F491u;
    sq_shape(b);
}
B303_SMALL B303_APART static void body_drift(bass303_t *b, int n)
{
    const float t = (float)n * (1.0f / BASS303_SR);
    b->dr_a += 0.23f * t; if (b->dr_a >= 1.0f) b->dr_a -= 1.0f;
    b->dr_b += 0.37f * t; if (b->dr_b >= 1.0f) b->dr_b -= 1.0f;
    float x = fm_sin_pi(FM_TWO_PI * b->dr_a - FM_PI), y = fm_sin_pi(FM_TWO_PI * b->dr_b - FM_PI);
    b->dr_hz = 1.0f + 0.0006f * (x + 0.6f * y); b->dr_det = 1.0f + 0.3f * y;
    if (b->wave == BASS303_WAVE_SQUARE) {
        b->pwm += 0.6f * t; if (b->pwm >= 1.0f) b->pwm -= 1.0f;
        float o = b->sq_o; b->sq_o = fm_clampf(o + 20.0f * fm_sin_pi(FM_TWO_PI * b->pwm - FM_PI), -50.0f, 58.0f);
        sq_shape(b); b->sq_w = b->sq_o; b->sq_o = o;
    }
}
void bass303_set_dist(bass303_t *b, int t) { if (b->d_type != t) { b->d_type = t; drv_set(b); } }   /* 0 OD, 1 DS, 2 TURBO, 3 METAL */
B303_SMALL void bass303_setf(bass303_t *b, int i, float x)
{
    float n;
    int v;
    if (i < 0 || i >= BASS303_NPARAMS)
        return;
    if (x < 0.0f)
        x = 0.0f;
    if (x > (float)params[i].max)
        x = (float)params[i].max;
    v = (int)(x + 0.5f);
    b->pot[i] = (uint8_t)v;
    if (i != BASS303_CUTOFF && i != BASS303_ENVMOD && i != BASS303_RESO && i != BASS303_ACCENT && i != BASS303_DRIVE)
        x = (float)v;                                          /* (the others: steps) */
    n = x * (1.0f / 127.0f);
    switch (i) {
    case BASS303_CUTOFF:
        b->cutoff = 150.0f * fm_exp2f(n * 5.058893689f);       /* (LoVE, closes darker, opens brighter) log2(5000/150) */
        calc_envmod(b);
        break;
    case BASS303_ENVMOD:
        b->envmod_n = n;
        calc_envmod(b);
        break;
    case BASS303_RESO:                                         /* TeeBeeFilter::setResonance */
        b->reso = (1.0f - fm_expf(-3.0f * n)) * (1.0f / 0.950212932f) * (1.0f + 0.3f * n * n);   /* (LoVE) up to 1.3 */
        break;
    case BASS303_DECAY:                                        /* applied at the next note */
    {
        float ms = b->dec_wide ? 30.0f * fm_exp2f(n * 6.643856190f)   /* (LoVE, WIDE: 30 .. 3000 ms) */
                               : 200.0f * fm_exp2f(n * 3.321928095f);
        b->decay_c = rc_coeff(ms, BASS303_SR);
        powers(b->ampr_pw, rc_coeff(8.0f + 0.03f * ms, BASS303_SR));   /* (BODY's release) */
        b->a8_c = rc_coeff(0.2f * ms, BASS303_SR);             /* (LoVE) 808's amp: -60 dB in ~1.4 x DECAY (2 s: 2.8 s) */
    }
        break;
    case BASS303_DECWIDE:
        if (v != b->dec_wide) { b->dec_wide = v; bass303_setf(b, BASS303_DECAY, (float)b->pot[BASS303_DECAY]); }
        break;
    case BASS303_SOFTATK:                                      /* 0.3 * 100^n ms: 0.3 .. 30 */
        b->atk_on = v > 0;
        powers(b->atk_pw, rc_coeff(0.3f * fm_exp2f(n * 6.643856190f), BASS303_SR));
        break;
    case BASS303_SUB:
        b->sub_g = n;
        break;
    case BASS303_TRACK:
        b->trk = n;
        break;
    case BASS303_PW:
        b->sq_o = 4.37f + (float)(v - 64) * (55.0f / 64.0f);   /* (the falling edge from 8 % to 86 % of the cycle) */
        sq_shape(b);
        b->rdet = 0.0116f * n;                                 /* (REESE: +-20 cents at 127; 64 = +-10) */
        break;
    case BASS303_MUFFLE:                                       /* tanh(g x) / g^0.8, g 1 .. 8 (18 dB): the peaks squashed, the rest a little up */
        b->muf_g = v ? fm_db2lin(18.0f * n) : 0.0f;
        b->muf_i = v ? fm_db2lin(-14.4f * n) : 0.0f;          /* (g^-0.8) */
        break;
    case BASS303_FM:
        b->fm = 0.9f * n;
        break;
    case BASS303_ACCDEC:
        b->accdec_c = rc_coeff(30.0f + 2970.0f * n, BASS303_SR);
        break;
    case BASS303_ACCENT:
        b->accent = n;
        break;
    case BASS303_WAVE:
        b->wave = v;
        break;
    case BASS303_TUNE:
        b->tuning = 440.0f + (float)(v - 64) * 0.625f;
        break;
    case BASS303_VOLUME:
        b->amp_scaler = fm_db2lin(-60.0f + 60.0f * n);
        break;
    case BASS303_SLIDE:                                        /* slew tau = 0.2 * slide time */
        b->slew_c = rc_coeff(0.2f * (2.0f + 358.0f * n), BASS303_SR);
        powers(b->slew_pw, b->slew_c);
        break;
    case BASS303_DRIVE:                                        /* (LoVE) */
        b->drv_amt = n; drv_set(b);
        break;
    }
}

/* clear everything that only matters while sound is running (Open303::triggerNote after idle) */
static void clear_audio_state(bass303_t *b)
{
    int i;
    b->dc.x1 = b->dc.x2 = b->dc.y1 = b->dc.y2 = 0.0f;
    b->hp1_x1 = b->hp1_y1 = 0.0f;
    b->f_y1 = b->f_y2 = b->f_y3 = b->f_y4 = b->fb_x1 = b->fb_y1 = b->lpb = b->lpb2 = b->lpb3 = 0.0f;
    static const bass303_hb_t Z;
    for (i = 0; i < 2; i++) b->hb1[i] = b->d_up[i] = b->d_dn[i] = Z;
    b->ap_x1 = b->ap_y1 = b->hp2_y1 = 0.0f;
    b->nt.x1 = b->nt.x2 = b->nt.y1 = b->nt.y2 = 0.0f;
    b->d_lo = b->d_y = b->d_pre.z1 = b->d_pre.z2 = b->d_post.z1 = b->d_post.z2 = 0.0f;
    b->dcb_x1 = b->dcb_y1 = 0.0f;
    b->amp_y = 0.0f;
}

void bass303_init(bass303_t *b)
{
    uint8_t *p = (uint8_t *)b;
    unsigned k;
    int i;
    float w, sn, cs, alpha, scale, x, F, O, ln_cosh_p, ln_cosh_m;

    for (k = 0; k < sizeof(*b); k++)
        p[k] = 0;

    /* fixed (Open303 constructor + setSampleRate) */
    b->rc1_c = rc_coeff(3.0f, BASS303_SR);           /* normalAttack */
    b->sat = 1.0f;                                   /* (LoVE) SAT: the filter's squeeze, full */
    /* (LoVE) the accent sweep (C13 on the 303): charged from the envelope slowly, emptied slower, so that accents
     * close together climb on what the last one left (the "wow"); Open303 follows the envelope in 15 ms instead */
    b->rc2_c = rc_coeff(300.0f, BASS303_SR);
    powers(b->rc2u_pw, rc_coeff(45.0f, BASS303_SR));
    powers(b->rc1_pw, b->rc1_c);
    powers(b->rc2_pw, b->rc2_c);
    powers(b->ampd_pw, rc_coeff(1230.0f, BASS303_SR));         /* amp: y += (1 - c)(0 - y) */
    powers(b->ampn_pw, rc_coeff(3.0f, BASS303_SR));            /* release, normal: 3 ms (Open303 1 ms: a click on a ringing RESO) */
    powers(b->ampa_pw, rc_coeff(50.0f, BASS303_SR));           /* release, accented: 50 ms */
    powers(b->sm_pw, rc_coeff(6.0f, BASS303_SR));              /* (LoVE) the knobs' glide: 6 ms */

    w = FM_TWO_PI * 200.0f / BASS303_SR;             /* de-clicker: LOWPASS12, q = sqrt(.5) */
    sn = fm_sinf(w);
    cs = fm_cosf(w);
    alpha = sn * 0.707106781f;
    scale = 1.0f / (1.0f + alpha);
    b->dc_a1 = 2.0f * cs * scale;
    b->dc_a2 = (alpha - 1.0f) * scale;
    b->dc_b1 = (1.0f - cs) * scale;
    b->dc_b0 = 0.5f * b->dc_b1;

    x = fm_expf(-FM_TWO_PI * 44.486f / FSO);         /* OnePoleFilter HIGHPASS (dspguide) */
    b->hp1_b0 = 0.5f * (1.0f + x);
    b->hp1_a1 = x;
    x = fm_expf(-FM_TWO_PI * 100.0f / FSO);          /* feedback highpass (stock 150 Hz; LoVE 100: RESO bites lower) */
    b->fbhp_b0 = 0.5f * (1.0f + x);
    b->fbhp_a1 = x;
    x = fm_expf(-FM_TWO_PI * 24.167f / BASS303_SR);
    b->hp2_b0 = 0.5f * (1.0f + x);
    b->hp2_a1 = x;
    x = fm_tanf(FM_PI * 14.008f / BASS303_SR);       /* OnePoleFilter ALLPASS (DAFX) */
    b->ap_b0 = (x - 1.0f) / (x + 1.0f);
    b->ap_a1 = -b->ap_b0;

    w = FM_TWO_PI * 7.5164f / BASS303_SR;            /* BANDREJECT, 4.7 octaves */
    sn = fm_sinf(w);
    x = fm_sinf(0.5f * w);
    cs = 1.0f - 2.0f * x * x;                        /* cos w without the cancellation */
    x = 0.5f * FM_LN2 * 4.7f * w / sn;               /* alpha = sn * sinh(x) */
    alpha = sn * 0.5f * (fm_expf(x) - fm_expf(-x));
    scale = 1.0f / (1.0f + alpha);
    b->nt_a1 = 2.0f * cs * scale;
    b->nt_a2 = (alpha - 1.0f) * scale;
    b->nt_b0 = scale;
    b->nt_b1 = -2.0f * cs * scale;

    /* 303 square = -tanh(F * (2p - 1) + O), F = dB2amp(36.9), O = 4.37 (fillWithSquare303,
     * after its 180 degree circular shift). Mean over a cycle, for the DC the mip-map drops:
     * -(ln cosh(F + O) - ln cosh(F - O)) / 2F; ln cosh(y) = y - ln 2 + ln(1 + e^-2y), y > 0. (LoVE: PW at 64; sq_shape) */
    F = fm_db2lin(36.9f);
    O = 4.37f;
    ln_cosh_p = (F + O) + fm_logf(1.0f + fm_expf(-2.0f * (F + O)));
    ln_cosh_m = (F - O) + fm_logf(1.0f + fm_expf(-2.0f * (F - O)));
    b->sq_dc0 = -(ln_cosh_p - ln_cosh_m) / (2.0f * F);
    b->sq_h0 = fm_tanhf(F + O) + fm_tanhf(F - O);  /* height of the hard edge at p = 0 */
    b->sub_s = 1.0f;
    b->atk_y = 1.0f;

    for (i = 0; i < BASS303_NPARAMS; i++)
        bass303_set(b, i, params[i].def);

    b->osc_freq = b->slew_y = 440.0f;
    b->env_c = b->decay_c;
    env_tables(b);
    b->env_y = 0.0f;
    b->idle = 1;
    b->snap = 1;
}

/* ---- notes ----------------------------------------------------------------------------- */

static void set_accent_state(bass303_t *b, int accent)
{
    if (accent) {
        b->accent_gain = b->accent;
        b->env_c = b->wave == BASS303_WAVE_SINE ? b->decay_c : b->accdec_c;   /* setMainEnvDecay(accentDecay); (808: DECAY, accented too) */
    } else {
        b->accent_gain = 0.0f;
        b->env_c = b->decay_c;
    }
    b->amp_acc = accent != 0;            /* release: accentAmpRelease 50 ms, normal 1 ms */
    env_tables(b);
}

void bass303_note_on(bass303_t *b, int note, int accent, int slide)
{
    float f;
    if (note < 0)
        note = 0;
    if (note > 127)
        note = 127;
    f = b->tuning * fm_exp2f((float)(note - 69) * (1.0f / 12.0f));
    set_accent_state(b, accent);
    b->boost = (b->body ? 0.25f : 0.45f) + 4.0f * b->accent_gain;   /* (LoVE) the main envelope's push on the amp (faded at note off: run) */
    b->osc_freq = f;
    if (!(slide && b->gate)) {           /* triggerNote; else slideToNote (no retrigger) */
        b->slew_y = f;                   /* pitchSlewLimiter.setState */
        b->env_y = 1.0f / b->env_c;      /* mainEnv.trigger: the next sample is 1 */
        b->amp_trig = 1;                 /* ampEnv.noteOn: attack time 0 */
        b->trig = 1;
        if (b->body) {                   /* (each note its own, a little) */
            b->rnd = b->rnd * 1664525u + 1013904223u; b->nt_hz = 1.0f + 0.0008f * ((float)(b->rnd >> 16) * (1.0f / 32768.0f) - 1.0f);
            b->rnd = b->rnd * 1664525u + 1013904223u; b->nt_cut = 1.0f + 0.035f * ((float)(b->rnd >> 16) * (1.0f / 32768.0f) - 1.0f);
        }
    }
    if (b->idle)
        b->snap = 1;                     /* no interpolation from the stale control values */
    b->gate = 1;
    b->idle = 0;
    b->quiet = 0;
    b->started = 1;
}

void bass303_note_off(bass303_t *b) { b->gate = 0; }
void bass303_set_analog(bass303_t *b, float amount) { b->analog = amount < 0.0f ? -1.0f : fm_clampf(amount, 0.0f, 1.0f); }   /* (-1: DIODE) */

/* ---- render ---------------------------------------------------------------------------- */

/* Halfband filters, 2x -> 1x and back: two branches of three allpasses (de Soras' hiir structure; six coefficients from its
 * closed-form elliptic design, response checked numerically): transition 0.04 (passband flat to 18.5 kHz, -74.5 dB from
 * 25.6 kHz at the 2x rate). Down: the branch of HB[0] takes the newer sample, HB[1]'s the older. y = c (x - y') + x', an
 * allpass's input before being the one before it's last output: four values kept for three */
static const float HB[2][3] = { { 0.068204076f, 0.448676236f, 0.799997564f }, { 0.240270358f, 0.641122367f, 0.934482236f } };
B303_APART static void branch(bass303_hb_t *s, const float *c, const float *in, float *out, int n)
{
    const float c0 = c[0], c1 = c[1], c2 = c[2];
    float x1 = s->x1, y1 = s->y1, y2 = s->y2, y3 = s->y3;
    B303_UNROLL
    for (int i = 0; i < n; i++) {
        float x = in[i], a = c0 * (x - y1) + x1, d = c1 * (a - y2) + y1;
        x1 = x; y1 = a;
        out[i] = y3 = c2 * (d - y3) + y2; y2 = d;
    }
    s->x1 = x1; s->y1 = y1; s->y2 = y2; s->y3 = y3;
}

/* While idle, advance what Open303 keeps running so the next note starts where the
 * reference would: oscillator phase, slew, the main envelope and its RC followers
 * (closed forms of N steps of each recursion). */
static void idle_advance(bass303_t *b, int n)
{
    float N = (float)n, cn, an, ph;
    if (!b->started)
        return;                                       /* Open303 does not run before note 1 */
    ph = b->phase + N * b->slew_y * (1.0f / BASS303_SR);    /* N base samples */
    b->phase = ph - fm_floorf(ph);
    if (b->slew_y != b->osc_freq) b->slew_y = slew_log(b->slew_y, b->osc_freq, fm_powf(b->slew_c, N));
    cn = fm_powf(b->env_c, N);
    an = fm_powf(b->rc1_c, N);
    /* r[n] = a r[n-1] + (1-a) u[n], u[n] = E c^n:  r_N = a^N r0 + (1-a) E c (c^N - a^N)/(c - a) */
    b->rc1_y = an * b->rc1_y + (1.0f - b->rc1_c) * b->env_y * b->env_c * (cn - an) / (b->env_c - b->rc1_c);
    b->rc2_y *= fm_powf(b->rc2_c, N);                 /* (LoVE: idle, the envelope below it: the accent's cap empties) */
    b->env_y = fm_flush(b->env_y * cn);
    b->rc1_y = fm_flush(b->rc1_y);
    b->rc2_y = fm_flush(b->rc2_y);
}

/* (LoVE) DRIVE, a pedal made for a bass: the lows (under ~200 Hz) go round it, clean, less and less of them as
 * it goes up (d_keep: 30 % at the top, so the bass keeps its foot). The rest,
 * into one of four pedals (DRV) at twice the rate (the decimator's own halfbands, there and back), then a pole that takes
 * the fizz. Its level holds (d_out): DRIVE dirties, it is no volume */
static void drive_block(bass303_t *b, float *out, int n)
{
    const int t = DRV[b->d_type].hard;
    float q[BN], u[2][BN];
    {
        const float g = b->d_gain, w = b->d_keep, bias = b->d_bias; bass303_bq_t f = b->d_pre; float lo = b->d_lo;
        for (int i = 0; i < n; i++) { lo += (out[i] - lo) * DRV_LOW; q[i] = lo * w; u[0][i] = bq_run(&f, out[i] - q[i]) * g + bias; }
        b->d_lo = lo; b->d_pre.z1 = f.z1; b->d_pre.z2 = f.z2;
    }
    branch(&b->d_up[1], HB[1], u[0], u[1], n); branch(&b->d_up[0], HB[0], u[0], u[0], n);
    for (int k = 0; k < 2; k++) for (int i = 0; i < n; i++) u[k][i] = shape(t, u[k][i]);
    branch(&b->d_dn[0], HB[0], u[1], u[1], n); branch(&b->d_dn[1], HB[1], u[0], u[0], n);
    {
        const float o = b->d_out, k = b->d_lp; bass303_bq_t f = b->d_post; float y1 = b->d_y, x1 = b->dcb_x1, h = b->dcb_y1;
        for (int i = 0; i < n; i++) {
            float y = 0.5f * (u[1][i] + u[0][i]) * o;
            y1 += (y - y1) * k;
            h = y1 - x1 + 0.998f * h; x1 = y1;                 /* (its DC, from the bias) */
            out[i] = q[i] + bq_run(&f, h);
        }
        b->d_y = y1; b->dcb_x1 = x1; b->dcb_y1 = h; b->d_post.z1 = f.z1; b->d_post.z2 = f.z2;
    }
}

/* (LoVE) the extras' sums, apart (noinline): each costs a call only while its knob is up */
B303_APART static float track(float trk, float hz) { return fm_exp2f(trk * fm_log2f(hz * (1.0f / 130.8128f))); }   /* (around C3) */
/* the TB_303 coefficients for x = fc / fso * sqrt(.5), *k times RESO */
static inline float coeffs(float x, float reso, float *k)
{
    *k = (x * (x * (x * (x * (x * (x + 7198.6997f) - 5837.7917f) - 476.47308f) + 614.95611f) + 213.87126f) + 16.998792f) * reso;
    return (0.00045522346f + 6.1922189f * x) / (1.0f + 12.358354f * x + 4.4156345f * (x * x));
}
/* the other synths' filters (bass303_set_filter), each after what makes it known, not a circuit simulated: the MINIMOOG's ladder (four poles,
 * driven, thinner as RESO goes up), the MS-20's (two poles, its resonance clipped by diodes: it screams, and lets go when loud), the SEM's
 * (two poles, soft, never quite on its own), the JUNO's (four poles, clean, its lows kept), the WASP's (two poles through logic chips: dirty).
 * All zero-delay, tuned as they sing. k at RESO 1; the squeeze's gain at SAT 0 and RESO 1 (a fifth of it at RESO 0: clean), what SAT adds; its bias at SAT 1; the level; the lows given back (BASS_KEEP);
 * how much of the ladder's thinning is made up */
typedef struct { uint8_t poles; float k, g0, g1, bias, lev, keep, comp; } flt_kind;
static const flt_kind FLT[BASS303_NFILT - 1] = {
    { 4, 4.1f, 0.60f, 1.00f, 0.10f, 1.6f, 0.12f, 0.0f },       /* MINI */
    { 2, 2.05f, 0.90f, 1.30f, 0.12f, 0.6f, 0.0f, 0.0f },      /* MS20 */
    { 2, 1.55f, 0.50f, 0.50f, 0.0f, 0.5f, 0.0f, 0.0f },       /* SEM */
    { 4, 4.0f, 0.60f, 0.40f, 0.0f, 0.75f, 0.0f, 0.3f },       /* JUNO */
    { 2, 1.80f, 0.70f, 2.60f, 0.35f, 0.65f, 0.0f, 0.0f },      /* WASP */
};
/* their coefficients for x as above: the four a sample goes by (b0: a pole's; k: RESO's; d: the loop solved; g2: the level after) */
typedef struct { float b0, k, d, g2; } flt_co;
B303_SMALL B303_APART static flt_co flt_coeffs(const flt_kind *f, float x, float reso)
{
    float w = 4.44288294f * x, q = w * w, g = w * (1.0f + q * (0.333333333f + q * (0.133333333f + q * 0.0539682540f))), k = f->k * reso;   /* tan(pi fc / fso) */
    flt_co c = { g, k, 0.0f, f->lev };
    if (f->poles == 4) { c.b0 = g / (1.0f + g); q = c.b0 * c.b0; c.d = 1.0f / (1.0f + k * q * q); }
    else c.d = 1.0f / (1.0f + g * (2.0f - k + g));
    return c;
}
/* ---- a run of BN samples, stage by stage (LoVE, 2026-12-27) -------------------------------
 * Each stage goes through the whole run alone, its few states in registers: sample by sample through all of them, half of
 * the time went in fetching the states and putting them back. Nothing comes back from a stage to one before it (the
 * ladder's feedback is inside its own), so the samples are the same to the bit. */
typedef struct {
    float inc[BN], b0[BN], k[BN], g2[BN], a[BN], d[BN];   /* at each sample: the pitch, the ladder's three, the amp (ramps); d: the other filters' fourth */
    float fx[BN / BASS303_CTRL], rs[BN / BASS303_CTRL];   /* at each step: the cutoff, RESO */
    float inc_max;
} b303_ctl;

/* the control steps: Open303's per-sample recursions advanced BASS303_CTRL samples in closed form (exact), then the cutoff
 * and the amp they produce at the step's last sample, linear in between */
B303_APART static void control(bass303_t *b, b303_ctl *w, int n)
{
    enum { M = BASS303_CTRL };
    float inc = b->c_inc, f_b0 = b->c_b0, k = b->c_k, g2 = b->c_g2, a = b->c_a, top = inc > 1e-6f ? inc : 1e-6f;
    const float osc_freq = b->osc_freq, acc = b->accent_gain;
    const float scaler = b->env_scaler, offset = b->env_offset, cutoff = b->cutoff, r = b->reso;
    /* (LoVE) 808: the amp decays on DECAY (a8_pw), held or released: a long tail, no cut at note off */
    const int s808 = b->wave == BASS303_WAVE_SINE, soft = b->atk_on && acc <= 0.0f;
    const float *amp_pw = s808 ? b->a8_pw : b->gate ? b->ampd_pw : b->body ? b->ampr_pw : b->amp_acc ? b->ampa_pw : b->ampn_pw;
    const float hold = b->body && b->gate && !s808 ? BODY_AMP : 0.0f;
    if (b->body) body_drift(b, n);
    for (int i = 0; i < n; i += M) {
        float e0 = b->env_y, fc, fx, n_b0, n_k, n_g2, n_inc, n_a, d_inc, d_b0, d_k, d_g2, d_a;
        b->env_y = e0 * b->env_pw[M];                          /* main envelope: y *= c */
        b->rc1_y = b->rc1_pw[M] * b->rc1_y + b->g1[M] * e0;    /* RC followers of it */
        {   /* (LoVE) the accent's cap: towards the envelope, charging slowly (accented notes only), emptying slower */
            float e1 = acc > 0.0f ? b->env_y : 0.0f;
            b->rc2_y = e1 + (e1 > b->rc2_y ? b->rc2u_pw[M] : b->rc2_pw[M]) * (b->rc2_y - e1);
        }
        if (b->slew_y != osc_freq) b->slew_y = slew_log(b->slew_y, osc_freq, b->slew_pw[M]);
        if (b->amp_trig) {                                     /* attack 0: 1, then decay */
            b->amp_y = hold + (1.0f - hold) * amp_pw[M - 1];
            b->amp_trig = 0;
        } else {
            b->amp_y = hold > 0.0f ? hold + (b->amp_y - hold) * amp_pw[M] : b->amp_y * amp_pw[M];
        }
        n_inc = b->slew_y * (1.0f / FSO); if (b->body) n_inc *= b->dr_hz * b->nt_hz;
        /* (LoVE) the main envelope's push on the amp
         * (0.45 + 4 x accent) went off with the gate at once: an accented note fell -10 dB in 2 ms (a crackle on the
         * bass, as a clip) before its 50 ms release. Now faded out in 6 ms (sm_pw): the fall is smooth, the tail as long */
        if (!b->gate && !s808) b->boost = fm_flush(b->boost * b->sm_pw[M]);
        n_a = b->amp_y + b->boost * b->env_y;
        if (soft) {                                            /* (LoVE) SOFT ATK: y -> 1, from 0 at a trigger */
            if (b->trig) b->atk_y = 0.0f;
            b->atk_y = 1.0f - (1.0f - b->atk_y) * b->atk_pw[M];
            n_a *= b->atk_y;
        } else b->atk_y = 1.0f;
        if (b->snap) { b->cut_s = cutoff; b->sc_s = scaler; b->off_s = offset; b->reso_s = r; }
        else {                                                 /* (LoVE) the knobs glide (the cutoff in octaves) */
            float c = b->sm_pw[M];
            if (b->cut_s != cutoff) {
                b->cut_s = cutoff * fm_exp2f(c * fm_log2f(b->cut_s / cutoff));
                if (fm_fabsf(b->cut_s - cutoff) < 1e-3f) b->cut_s = cutoff;   /* (there: exactly, so a glide towards 0 does not run on into the denormals) */
            }
            b->sc_s = scaler + c * (b->sc_s - scaler);
            b->off_s = offset + c * (b->off_s - offset);
            b->reso_s = r + c * (b->reso_s - r);
            if (fm_fabsf(b->reso_s - r) < 1e-6f) b->reso_s = r;
            if (fm_fabsf(b->sc_s - scaler) < 1e-6f) b->sc_s = scaler;
            if (fm_fabsf(b->off_s - offset) < 1e-6f) b->off_s = offset;
        }
        fc = (b->body ? b->cut_s * b->nt_cut : b->cut_s) * fm_exp2f(b->sc_s * ((b->body ? BODY_ENV + (1.0f - BODY_ENV) * b->rc1_y : b->rc1_y) - b->off_s) + acc * ACC_WOW * b->rc2_y);   /* n1 = n2 = 1 */
        if (b->trk > 0.0f) fc *= track(b->trk, b->slew_y);     /* (LoVE) TRACK */
        fc = fm_clampf(fc, 40.0f, 20000.0f);
        /* TeeBeeFilter::calculateCoefficientsApprox4, TB_303 branch only (the a1 polynomial
         * it computes first is overwritten there, so it is skipped) */
        fx = fc * (0.707106781f / FSO);
        if (b->flt) {
            const flt_co c = flt_coeffs(&FLT[b->flt - 1], fx, b->reso_s);
            n_b0 = c.b0; n_k = c.k; n_g2 = c.g2;
            if (b->snap) b->c_d = c.d;
            for (int j = i; j < i + M; j++) w->d[j] = b->c_d + (c.d - b->c_d) * (float)(j - i + 1) * (1.0f / (float)M);
            b->c_d = c.d;
        } else {
        n_b0 = coeffs(fx, 1.0f, &n_k);
        {   /* (LoVE) the level's make-up stops at RESO 1 (Open303's top): past it the peak itself grows */
            float rg = b->reso_s < 1.0f ? b->reso_s : 1.0f;
            n_g2 = 2.0f * ((n_k * (1.0f / 17.0f) - 1.0f) * rg + 1.0f) * (1.0f + rg);
        }
        n_k *= b->reso_s;
        }
        if (b->snap) {                                         /* first step after init / idle */
            inc = n_inc; f_b0 = n_b0; k = n_k; g2 = n_g2; a = n_a;
            d_inc = d_b0 = d_k = d_g2 = d_a = 0.0f;
            b->snap = 0;
        } else {                                               /* per-sample linear interpolation */
            const float rm = 1.0f / (float)M;
            d_inc = (n_inc - inc) * rm;
            d_b0 = (n_b0 - f_b0) * rm;
            d_k = (n_k - k) * rm;
            d_g2 = (n_g2 - g2) * rm;
            d_a = (n_a - a) * rm;
            if (b->trig) {               /* a trigger jumps pitch and amp in Open303: no ramp */
                inc = n_inc;
                a = n_a;
                d_inc = d_a = 0.0f;
                if (soft) { a = 0.0f; d_a = n_a * rm; }        /* (LoVE) SOFT ATK: from silence */
            }
        }
        b->trig = 0;
        w->fx[i / M] = fx; w->rs[i / M] = b->reso_s;
        for (int j = i; j < i + M; j++) w->inc[j] = inc += d_inc;
        if (inc > top) top = inc;
        for (int j = i; j < i + M; j++) w->b0[j] = f_b0 += d_b0;
        for (int j = i; j < i + M; j++) w->k[j] = k += d_k;
        for (int j = i; j < i + M; j++) w->g2[j] = g2 += d_g2;
        for (int j = i; j < i + M; j++) w->a[j] = a += d_a;
    }
    b->c_inc = inc; b->c_b0 = f_b0; b->c_k = k; b->c_g2 = g2; b->c_a = a; w->inc_max = top;
}

/* ACID's waves, worked out twice a sample, by stretches (LoVE, 2026-12-27): between two of a wave's jumps there is only a line to follow, no wrap and no
 * step to look for; the few samples round a jump go one by one. The phase `q` is doubled: a cycle = 2; `dm`: the run's highest pitch. pairs(): how many
 * pairs of samples are sure to be done before the phase `to`, `r` of them a unit */
static inline int pairs(float q, float to, float r, int left) { int k = (int)((to - q) * r); return k < left ? k : left; }
/* the polyBLEP of a unit step the phase is `u` past, `d` a sample */
B303_APART static float step(float u, float d) { float a = 1.0f - fm_fabsf(u) / d; return u < 0.0f ? a * a : -(a * a); }
#define WRAP(q, sg) do { if (q >= 2.0f) { q -= 2.0f; sg = -sg; } } while (0)

/* a saw, 1 down to -1, its jump in the middle of the cycle; `add`: x = .7 (x + it), REESE's second */
B303_APART static float saw(float *x, const float *inc, float m, float ph, float dm, float *sub, int add, int n)
{
    const float r = 0.25f / dm, past = 1.0002f + dm + dm;
    float q = ph + ph, sg = *sub;
    m += m;
    while (n > 0) {
        const float a = q < 1.0f ? 0.0f : 2.0f;
        int k = pairs(q, q < 1.0f ? 0.9998f : q > past ? 1.9998f : 0.0f, r, n);
        float d;
        if (k > 0) {
            n -= k;
            if (add) do {
                float y = a - q, z;
                d = *inc++ * m; q += d; z = a - q; q += d;
                x[0] = 0.7f * (x[0] + y); x[1] = 0.7f * (x[1] + z); x += 2;
            } while (--k);
            else do { d = *inc++ * m; x[0] = a - q; q += d; x[1] = a - q; q += d; x += 2; } while (--k);
            continue;
        }
        n--; d = *inc++ * m;
        B303_ROLLED
        for (k = 2; k; k--) {
            float u = q - 1.0f, y = (u < 0.0f ? 0.0f : 2.0f) - q;
            if (fm_fabsf(u) < d) y += step(u, d);
            *x = add ? 0.7f * (*x + y) : y;
            x++; q += d; WRAP(q, sg);
        }
    }
    *sub = sg;
    return 0.5f * q;
}
/* the square (Square303: a shaped saw less its mean, polyBLEP on its hard edge, where the phase wraps); or SUB's (`g`), laid over x: it steps there too */
B303_APART static void square(bass303_t *b, float *x, const float *inc, float m, float dm, float g, int n)
{
    const float r = 0.25f / dm, o = b->body && !(g > 0.0f) ? b->sq_w : b->sq_o, dc = b->sq_dc, h2 = 0.5f * b->sq_h, past = dm + dm;
    const float lo = g > 0.0f ? 0.0f : 0.9998f - (9.0f + o) / 69.98419960f, hi = g > 0.0f ? 0.0f : 1.0002f + (9.0f - o) / 69.98419960f;
    float q = b->phase + b->phase, sg = b->sub_s;
    m += m;
    while (n > 0) {
        int k = pairs(q, q < past ? 0.0f : q < lo ? lo : q > hi ? 1.9998f : 0.0f, r, n);
        float d, y = g > 0.0f ? g * sg : 0.5f * ((q < lo ? -1.0f : 1.0f) + dc);
        if (k > 0) {
            n -= k;
            if (g > 0.0f) do { d = *inc++ * m; q += d; q += d; x[0] += y; x[1] += y; x += 2; } while (--k);
            else do { d = *inc++ * m; q += d; q += d; x[0] = y; x[1] = y; x += 2; } while (--k);
            continue;
        }
        n--; d = *inc++ * m;
        B303_ROLLED
        for (k = 2; k; k--) {
            float u = q < 1.0f ? q : q - 2.0f, e = fm_fabsf(u) < d ? step(u, d) : 0.0f;
            if (g > 0.0f) y = *x + g * sg * (1.0f - fm_fabsf(e));
            else {
                float t = 69.98419960f * (q - 1.0f) + o;
                y = 0.5f * ((t > 9.0f ? 1.0f : t < -9.0f ? -1.0f : tanh_far(t)) + dc - h2 * e);
            }
            *x++ = y; q += d; WRAP(q, sg);
        }
    }
    b->phase = 0.5f * q; b->sub_s = sg;
}
/* the oscillator (ACID's four waves), then SUB */
B303_APART static void osc(bass303_t *b, const float *inc, float dm, float *x, int n)
{
    const float ph0 = b->phase, sg0 = b->sub_s;
    float m = 1.0f;
    switch (b->wave) {
    case BASS303_WAVE_SAW: b->phase = saw(x, inc, 1.0f, ph0, dm, &b->sub_s, 0, n); break;
    case BASS303_WAVE_SQUARE: square(b, x, inc, 1.0f, dm, 0.0f, n); break;
    case BASS303_WAVE_SINE: {                                  /* (LoVE) 808: a sine, one sample in two; the one between two of them, a step h */
        float ph = ph0, sg = sg0, y = 0.0f, c = 0.0f;           /* from each, is (y + z) / (2 cos h), exactly */
        for (int i = 0;; i++) {
            float z = fm_sin_pi(FM_TWO_PI * ph - FM_PI), h;
            if (c > 0.0f) { x[0] = y; x[1] = (y + z) * c; x += 2; }
            if (i == n) break;
            if (i % BASS303_CTRL == 0) { h = FM_TWO_PI * inc[i]; h *= h; c = 0.5f + h * (0.25f + h * (0.104166667f + h * (0.0423611111f + h * 0.0171751f))); }
            y = z; ph += inc[i]; ph += inc[i];
            if (ph >= 1.0f) { ph -= 1.0f; sg = -sg; }
        }
        x -= 2 * n; b->phase = ph; b->sub_s = sg;
        break; }
    default: {                                                 /* (LoVE) REESE: two saws, one a little flat, one sharp */
        const float det = b->body ? b->rdet * b->dr_det : b->rdet;
        float none = 1.0f, up = 1.0f + det;
        m = 1.0f - det;
        b->phase = saw(x, inc, m, ph0, dm, &b->sub_s, 0, n);
        b->phase2 = saw(x, inc, up, b->phase2, dm * up, &none, 1, n); }
    }
    if (b->sub_g > 0.0f) {                                     /* (LoVE) SUB: from the phase the wave had */
        b->phase = ph0; b->sub_s = sg0;
        square(b, x, inc, m, dm, b->sub_g, n);
    }
}

/* TeeBeeFilter's ladder: its feedback through a highpass, its input squeezed (DIODE, ANALOG; PURE past RESO 1: a soft
 * ceiling; below 1e-4 the curve is the line) */
typedef struct { float y1, y2, y3, y4, fbx, fby; } b303_lad;
static inline float ladder(b303_lad *z, float in, float b0, float k, float hb, float ha, float g, float gi)
{
    float t = k * z->y4;
    z->fby = hb * (t - z->fbx) + ha * z->fby; z->fbx = t;
    t = in - z->fby;
    if (g > 0.0f && (t > 1e-4f || t < -1e-4f)) t = tanh_q(t * g) * gi;
    z->y1 += 2.0f * b0 * (t - z->y1 + z->y2);
    z->y2 += b0 * (z->y1 - 2.0f * z->y2 + z->y3);
    z->y3 += b0 * (z->y2 - 2.0f * z->y3 + z->y4);
    z->y4 += b0 * (z->y3 - 2.0f * z->y4);
    return z->y4;
}
#define LAD_GET(b) { (b)->f_y1, (b)->f_y2, (b)->f_y3, (b)->f_y4, (b)->fb_x1, (b)->fb_y1 }
static inline void lad_put(bass303_t *b, const b303_lad *z) { b->f_y1 = z->y1; b->f_y2 = z->y2; b->f_y3 = z->y3; b->f_y4 = z->y4; b->fb_x1 = z->fbx; b->fb_y1 = z->fby; }
B303_APART static void ladder_run(bass303_t *b, const b303_ctl *w, float *x, int n, float g, float gi)
{
    const float hb = b->fbhp_b0, ha = b->fbhp_a1;
    b303_lad z = LAD_GET(b);
    for (int i = 0; i < n; i++) {
        float b0 = w->b0[i], k = w->k[i];
        x[0] = ladder(&z, x[0], b0, k, hb, ha, g, gi);
        x[1] = ladder(&z, x[1], b0, k, hb, ha, g, gi);
        x += 2;
    }
    lad_put(b, &z);
}
/* (LoVE) FM: the cutoff moved by the oscillator (osc: before the highpass), the coefficients computed for it (as the control
 * step does: a mismatched feedback would ring up at a high RESO) */
B303_APART static void ladder_fm(bass303_t *b, const b303_ctl *w, const float *osc, float *x, int n, float g, float gi)
{
    const float hb = b->fbhp_b0, ha = b->fbhp_a1, fmd = b->fm;
    const float lo = 200.0f * (0.707106781f / FSO), hi = 20000.0f * (0.707106781f / FSO);   /* (the cutoff's range) */
    b303_lad z = LAD_GET(b);
    for (int i = 0; i < 2 * n; i++) {
        float m = 1.0f + fmd * osc[i], k;                      /* (with SUB: -2 .. 2) */
        float b0 = coeffs(fm_clampf(w->fx[i / (2 * BASS303_CTRL)] * (m > 0.05f ? m : 0.05f), lo, hi), w->rs[i / (2 * BASS303_CTRL)], &k);
        x[i] = ladder(&z, x[i], b0, k, hb, ha, g, gi);
    }
    lad_put(b, &z);
}

/* the other filters' run: the loop's answer worked out as if nothing squeezed (d), then what is squeezed put in its place */
static inline float squeeze(float x) { x = fm_clampf(x * 0.666667f, -1.0f, 1.0f); return x * (1.5f - 0.5f * x * x); }
B303_APART static void flt_run(bass303_t *b, const b303_ctl *w, const float *osc, float *x, int n)
{
    const flt_kind *f = &FLT[b->flt - 1];
    float r4 = fm_clampf(w->rs[0] * w->rs[0], 0.0f, 1.0f); r4 *= r4;  /* (SAT 0: straight, until RESO needs holding back) */
    const float g = f->g0 * (1.0f - 0.8f * (1.0f - r4) * (1.0f - b->sat)) + f->g1 * b->sat, gi = 1.0f / g, bias = f->bias * b->sat, dc = squeeze(bias), fmd = b->fm;
    float s1 = b->f_y1, s2 = b->f_y2, s3 = b->f_y3, s4 = b->f_y4;
    for (int i = 0; i < 2 * n; i++) {
        flt_co c = { w->b0[i >> 1], w->k[i >> 1], w->d[i >> 1], 0.0f };
        float in = x[i], u, v;
        if (fmd > 0.0f) {                                      /* FM: the cutoff moved by the oscillator */
            float m = 1.0f + fmd * osc[i];
            c = flt_coeffs(f, fm_clampf(w->fx[i / (2 * BASS303_CTRL)] * (m > 0.05f ? m : 0.05f), 200.0f * (0.707106781f / FSO), 20000.0f * (0.707106781f / FSO)), w->rs[i / (2 * BASS303_CTRL)]);
        }
        if (f->poles == 4) {
            float p = c.b0, r = 1.0f - p;
            u = (in * (1.0f + f->comp * c.k) - c.k * r * (((s1 * p + s2) * p + s3) * p + s4)) * c.d;
            u = (squeeze(u * g + bias) - dc) * gi;
            v = p * (u - s1); u = v + s1; s1 = u + v;
            v = p * (u - s2); u = v + s2; s2 = u + v;
            v = p * (u - s3); u = v + s3; s3 = u + v;
            v = p * (u - s4); u = v + s4; s4 = u + v;
        } else {
            float p = c.b0, e;
            v = (p * (in - s2) + s1) * c.d;                    /* the band */
            e = (squeeze(v * g + bias) - dc) * gi - v;         /* what the clipping takes from it: from RESO's way back; WASP: from all of it */
            v += f->bias > 0.3f ? e : p * c.k * c.d * e;
            s1 = v + v - s1;
            u = p * v; v = u + s2; s2 = v + u; u = v;
        }
        x[i] = u;
    }
    b->f_y1 = s1; b->f_y2 = s2; b->f_y3 = s3; b->f_y4 = s4;
}

static void run(bass303_t *b, float *out, int n, float g, float gi)
{
    b303_ctl w;
    float x[2 * BN], y[2 * BN], lo[2 * BN];
    control(b, &w, n);
    osc(b, w.inc, w.inc_max, x, n);
    {   /* the highpass before the filter (808: none, its sub under 44 Hz kept); (LoVE) the lows the ladder's feedback takes, to give back in part */
        const float b0 = b->hp1_b0, a1 = b->hp1_a1, c = 0.00710f, c2 = 0.03155f;   /* (100 Hz, one pole; then two at 450 Hz: one alone let the wave's highs round the filter, heard with CUT closed) */
        const int hp = b->wave != BASS303_WAVE_SINE && !b->body;
        const float keep = b->flt ? FLT[b->flt - 1].keep : BASS_KEEP;
        float x1 = b->hp1_x1, y1 = b->hp1_y1, lp = b->lpb, l2 = b->lpb2, l3 = b->lpb3;
        for (int i = 0; i < 2 * n; i += 2 * BASS303_CTRL) {
            const float bk = keep * w.rs[i / (2 * BASS303_CTRL)];
            for (int q = i; q < i + 2 * BASS303_CTRL; q++) {
                float s = x[q];
                if (hp) { y1 = b0 * (s - x1) + a1 * y1; x1 = s; s = y1; }
                lp += c * (s - lp); l2 += c2 * (lp - l2); l3 += c2 * (l2 - l3);
                y[q] = s; lo[q] = bk * l3;
            }
        }
        b->hp1_x1 = x1; b->hp1_y1 = y1; b->lpb = lp; b->lpb2 = l2; b->lpb3 = l3;
    }
    if (b->flt) flt_run(b, &w, x, y, n);
    else if (b->fm > 0.0f) ladder_fm(b, &w, x, y, n, g, gi); else ladder_run(b, &w, y, n, g, gi);
    float *old = x, *now = x + BN;                             /* the older and the newer of each two, then a sample */
    B303_UNROLL
    for (int i = 0; i < n; i++) { float k = w.g2[i]; old[i] = k * y[2 * i] + lo[2 * i]; now[i] = k * y[2 * i + 1] + lo[2 * i + 1]; }
    branch(&b->hb1[0], HB[0], now, now, n); branch(&b->hb1[1], HB[1], old, old, n);
    {   /* allpass 14 Hz, highpass 24 Hz */
        const float ap = b->ap_b0, h0 = b->hp2_b0, h1 = b->hp2_a1;
        float x1 = b->ap_x1, t1 = b->ap_y1, y1 = b->hp2_y1;
        B303_UNROLL
        for (int i = 0; i < n; i++) {
            float s = 0.5f * (now[i] + old[i]), t = ap * (s - t1) + x1;
            x1 = s;
            out[i] = y1 = h0 * (t - t1) + h1 * y1; t1 = t;
        }
        b->ap_x1 = x1; b->ap_y1 = t1; b->hp2_y1 = y1;
    }
    {   /* the amp, de-clicked (200 Hz Butterworth) */
        const float b0 = b->dc_b0, b1 = b->dc_b1, a1 = b->dc_a1, a2 = b->dc_a2, v = b->amp_scaler;
        float x1 = b->dc.x1, x2 = b->dc.x2, y1 = b->dc.y1, y2 = b->dc.y2;
        B303_UNROLL
        for (int i = 0; i < n; i++) {
            float a = w.a[i], s = b0 * (a + x2) + b1 * x1 + a1 * y1 + a2 * y2;
            x2 = x1; x1 = a; y2 = y1; y1 = s; w.a[i] = s * v;
        }
        b->dc.x1 = x1; b->dc.x2 = x2; b->dc.y1 = y1; b->dc.y2 = y2;
    }
    {   /* notch 7.5 Hz, the amp */
        const float b0 = b->nt_b0, b1 = b->nt_b1, a1 = b->nt_a1, a2 = b->nt_a2;
        float x1 = b->nt.x1, x2 = b->nt.x2, y1 = b->nt.y1, y2 = b->nt.y2;
        B303_UNROLL
        for (int i = 0; i < n; i++) {
            float s = out[i], t = b0 * (s + x2) + b1 * x1 + a1 * y1 + a2 * y2;
            x2 = x1; x1 = s; y2 = y1; y1 = t; out[i] = t * w.a[i];
        }
        b->nt.x1 = x1; b->nt.x2 = x2; b->nt.y1 = y1; b->nt.y2 = y2;
    }
    if (b->muf_g > 0.0f) for (int i = 0; i < n; i++) out[i] = tanh_q(out[i] * b->muf_g) * b->muf_i;   /* (LoVE) MUFFLER: the VCA's soft clip */
}

static inline void flush4(bass303_hb_t *s) { s->x1 = fm_flush(s->x1); s->y1 = fm_flush(s->y1); s->y2 = fm_flush(s->y2); s->y3 = fm_flush(s->y3); }
void bass303_render(bass303_t *b, float *out, int n)          /* n: whole control steps, BASS303_CTRL */
{
    int i;
    if (b->idle) {
        for (i = 0; i < n; i++)
            out[i] = 0.0f;
        idle_advance(b, n);
        return;
    }
    /* (LoVE) ANALOG: tanh(t d) / d, d = 0.25 .. 3 with the amount times RESO; below ~0.3 the curve is the line (Open303).
     * DIODE, an -1: a fixed squeeze, RESO kept (the loud parts squashed, the peak rings on); ANALOG's grows with RESO: at 0 it is
     * nearly the line. SAT scales the squeeze: 0 = the ladder
     * clean, as PURE; past RESO 1 (~RES 85) a soft ceiling stays (0.1 at SAT 0: the self-oscillation needs one; +6 dB at RES 127) */
    const float an = b->analog;
    float g = an == 0.0f ? 0.0f : (an < 0.0f ? 1.0f : 0.25f + 2.75f * an * b->reso) * b->sat;
    if ((b->reso > 1.0f || b->reso_s > 1.0f) && g < 0.1f + 0.2f * b->sat) g = 0.1f + 0.2f * b->sat;   /* (PURE at SAT 1: 0.3, as it was) */
    const float gi = g > 0.0f ? 1.0f / g : 0.0f;
    for (i = 0; i < n; i += BN) {
        int m = n - i < BN ? n - i : BN;
        run(b, out + i, m, g, gi);
        if (b->drv_amt > 0.0f) drive_block(b, out + i, m);
    }

    /* states that decay toward zero while the engine still runs (the idle hold-off, where the
     * amp is exactly 0): flushed once per block, before they can reach denormals */
    b->env_y = fm_flush(b->env_y); b->rc1_y = fm_flush(b->rc1_y); b->rc2_y = fm_flush(b->rc2_y); b->amp_y = fm_flush(b->amp_y);
    /* (LoVE) the filter's and the highpasses' too: with RESO at 0 the feedback highpass gets no
     * input and decays for ever, into the denormals (tests/denorm_test.c: 3063 blocks, the 303 at RESO 0) */
    b->hp1_x1 = fm_flush(b->hp1_x1); b->hp1_y1 = fm_flush(b->hp1_y1); b->lpb = fm_flush(b->lpb); b->lpb2 = fm_flush(b->lpb2); b->lpb3 = fm_flush(b->lpb3);
    b->f_y1 = fm_flush(b->f_y1); b->f_y2 = fm_flush(b->f_y2); b->f_y3 = fm_flush(b->f_y3); b->f_y4 = fm_flush(b->f_y4);
    b->fb_x1 = fm_flush(b->fb_x1); b->fb_y1 = fm_flush(b->fb_y1);
    b->ap_x1 = fm_flush(b->ap_x1); b->ap_y1 = fm_flush(b->ap_y1); b->hp2_y1 = fm_flush(b->hp2_y1);
    b->nt.x1 = fm_flush(b->nt.x1); b->nt.x2 = fm_flush(b->nt.x2); b->nt.y1 = fm_flush(b->nt.y1); b->nt.y2 = fm_flush(b->nt.y2);
    b->dc.x1 = fm_flush(b->dc.x1); b->dc.x2 = fm_flush(b->dc.x2); b->dc.y1 = fm_flush(b->dc.y1); b->dc.y2 = fm_flush(b->dc.y2);
    for (i = 0; i < 2; i++) { flush4(&b->d_up[i]); flush4(&b->d_dn[i]); }
    b->d_lo = fm_flush(b->d_lo); b->d_y = fm_flush(b->d_y);
    b->d_pre.z1 = fm_flush(b->d_pre.z1); b->d_pre.z2 = fm_flush(b->d_pre.z2); b->d_post.z1 = fm_flush(b->d_post.z1); b->d_post.z2 = fm_flush(b->d_post.z2);
    b->dcb_x1 = fm_flush(b->dcb_x1); b->dcb_y1 = fm_flush(b->dcb_y1);

    /* idle: gate off, amp envelope and de-clicker below -120 dB and the drive's DC blocker
     * settled, for BASS303_IDLE_HOLD samples in a row (see bass303.h) */
    if (!b->gate && b->amp_y < 1e-6f && fm_fabsf(b->dc.y1) < 1e-6f && fm_fabsf(b->dc.y2) < 1e-6f
        && fm_fabsf(b->dcb_y1) < 1e-6f) {
        b->quiet += n;
        if (b->quiet >= BASS303_IDLE_HOLD) {
            clear_audio_state(b);
            b->idle = 1;
        }
    } else {
        b->quiet = 0;
    }
}
