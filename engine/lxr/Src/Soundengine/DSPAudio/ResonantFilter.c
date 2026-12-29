/*
 * ResonantFilter.c
 *
 *  Created on: 05.04.2012
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */

#include "Soundengine/DSPAudio/ResonantFilter.h"


// to make the linker happy. __errno seems not defined
// so libm.a won't link without this int.
//int __errno;
//------------------------------------------------------------------------------------

//------------------------------------------------------------------------------------
IN_ITCM_RAM void SVF_setReso(ResonantFilter* filter, float feedback)
{
	filter->q = 1-feedback;
	if(filter->q<0.1f)filter->q = 0.02f;
}
//------------------------------------------------------------------------------------
void SVF_init(ResonantFilter* filter)
{
		filter->s1 = 0;
		filter->s2 = 0;

		filter->a =filter->b = 0;

		filter->f = 0.20f;
		filter->q = 0.9f;

		filter->drive = 0.315f;

		SVF_directSetFilterValue(filter,0.25f);

#if USE_SHAPER_NONLINEARITY
		setDistortionShape(&filter->shaper, 0);
#endif
}
//------------------------------------------------------------------------------------
void SVF_reset(ResonantFilter* filter)
{
	filter->s1 = 0;
	filter->s2 = 0;

#if ENABLE_NONLINEAR_INTEGRATORS
	filter->zi = 0;	//input z^(-1)
#endif

	filter->a = filter->b = 0;
}
//------------------------------------------------------------------------------------
IN_ITCM_RAM static float fastTanh(float var)
{
   if(var < -1.95f)     return -1.0f;
   else if(var > 1.95f) return  1.0f;
   else					return  4.15f*var/(4.29f+var*var);
}
//------------------------------------------------------------------------------------
IN_ITCM_RAM float fastTan(float x)
{
#if 1
	const float x2 = x*x;
	const float A = -15*x+x*x2;
	const float B = 3*(-5+2*x2);
	return A/B;
#else
	const float A = 5*(-21*x+2*x*x*x);
	const float B = 105-45*x*x+x*x*x*x;
	return A/B;
#endif
}
//------------------------------------------------------------------------------------
IN_ITCM_RAM void SVF_recalcFreq(ResonantFilter* filter)
{
	filter->g  = fastTan(M_PI * filter->f );
#if USE_SHAPER_NONLINEARITY
	setDistortionShape(&filter->shaper, filter->drive);
#endif
}
//------------------------------------------------------------------------------------
IN_ITCM_RAM void SVF_setDrive(ResonantFilter* filter,float drive)
{
#if USE_SHAPER_NONLINEARITY
	filter->drive = drive;
	setDistortionShape(&filter->shaper, filter->drive);
#else
	filter->drive =  0.4f + (drive)*(drive)*6;
#endif

}
//------------------------------------------------------------------------------------
IN_ITCM_RAM void SVF_directSetFilterValue(ResonantFilter* filter, float val)
{
	filter->f = val*(0.5f*0.90f);
	filter->g  = fastTan(M_PI * filter->f );

}
//------------------------------------------------------------------------------------
IN_ITCM_RAM static inline float tanhXdX(float x)
{
	const float a = x*x;
    // IIRC I got this as Pade-approx for tanh(sqrt(x))/sqrt(x)
	return ((a + 105)*a + 945) / ((15*a + 420)*a + 945);
}
//------------------------------------------------------------------------------------
IN_ITCM_RAM static inline float softClipTwo(float in)
{
	return in * tanhXdX(0.5*in);
}
//------------------------------------------------------------------------------------
/* (LoVE, modified 2026-12-27) the block in three passes, not each sample through everything: in (to a float, DRIVE, its soft
 * clip), the filter alone with its two states at hand, out (what the type keeps). What does not change over a block is
 * worked out once before it. The same samples to the bit. The "cheap" version (the same sums, for LXR's own reverb,
 * which LoVE has not) and the parts that were switched off are gone */
#define SVF_OUT(E) for(i=0;i<size;i++) { const int32_t t = (E) * FILTER_GAIN; buf[i] = __SSAT(t,16); } break
IN_ITCM_RAM void SVF_calcBlockZDF(ResonantFilter* filter, const uint8_t type, int16_t* buf, const uint8_t size)
{
	uint8_t i;
	float x[size], y1[size], y0[size];
	if(type == 0 || type >= FILTER_OFF) return;
	/* the states flushed once a block: with no input (an int16 0) they decay for ever, into the denormals (the twin's
	 * monkey with TWIN_DENORM=1) */
	if (filter->a > -1e-20f && filter->a < 1e-20f) filter->a = 0;
	if (filter->b > -1e-20f && filter->b < 1e-20f) filter->b = 0;
	if (filter->s1 > -1e-20f && filter->s1 < 1e-20f) filter->s1 = 0;
	if (filter->s2 > -1e-20f && filter->s2 < 1e-20f) filter->s2 = 0;
	{
		const float drive = filter->drive;
		for(i=0;i<size;i++) x[i] = softClipTwo(int16_to_unit(buf[i]) * drive);
	}
	if(type == FILTER_NAIVE_2_POLE)
	{
		/* alternative 2Pole LP filter to fix the kick transient problems with the nonlinear ZDF LP */
		const float f = filter->f * 2.21f, r = 1-filter->q, q = r*1.4f + r / (1.0f - f);
		float a = filter->a, b = filter->b;
		for(i=0;i<size;i++)
		{
			a += f * ((x[i] - a) + q * (a - b));
			if(a > 1) a = 1;
			else if(a < -1) a = -1;
			b += f * (a - b);
			if(b > 1) b = 1;
			else if(b < -1) b = -1;
			const int32_t t = b * FILTER_GAIN;
			buf[i] = __SSAT(t,16);
		}
		filter->a = a; filter->b = b;
		return;
	}
	const float f = filter->g;
	const float R = filter->f >= 0.4499f ? 1 : filter->q;	//fix unstable filter for high f and r settings
	const float g0 = 1.f / (1.f + f*2*R), f1 = f*f*g0, d1 = f1+1, fg = f*g0, f2 = 2*f, r2 = 2*R;
	float s1 = filter->s1, s2 = filter->s2;
	if(s1 != s1) s1 = 0;	//a NaN
	if(s2 != s2) s2 = 0;
	for(i=0;i<size;i++)
	{
		const float in = x[i], c = softClipTwo(s1);
		const float lp = (f1*in + s2 + fg*s1) / d1;	//solve feedback
		const float xx = in - lp, bp = (c + f*xx) * g0;	//the remaining stages, nonlinear gain
		s1 = c + f2 * (xx - r2*bp);
		s2 = s2 + f2 * bp;
		y1[i] = lp; y0[i] = bp;
	}
	filter->s1 = s1; filter->s2 = s2;
	switch(type)
	{
	case FILTER_LP:       SVF_OUT(fastTanh(y1[i]));
	case FILTER_HP:       SVF_OUT(x[i] - r2*y0[i] - y1[i]);
	case FILTER_BP:       SVF_OUT(y0[i]);
	case FILTER_UNITY_BP: SVF_OUT(r2*y0[i]);
	case FILTER_NOTCH:    SVF_OUT(x[i] - r2*y0[i]);
	case FILTER_PEAK:     SVF_OUT(y1[i] - (x[i] - r2*y0[i] - y1[i]));
	}
}
