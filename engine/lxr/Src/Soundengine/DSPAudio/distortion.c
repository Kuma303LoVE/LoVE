/*
 * distortion.c
 *
 *  Created on: 14.04.2012
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */

#include "Soundengine/DSPAudio/distortion.h"
#include "Soundengine/config.h"
#include "math.h"
//--------------------------------------------------
IN_ITCM_RAM __inline void setDistortionShape(Distortion *dist, float shape)
{
	shape -= 0.0078125; //to prevent division by 0
	dist->shape = 2*(shape)/(1-(shape));
}
//--------------------------------------------------
/* (LoVE, modified 2026-12-27) DRIVE at 0 gives back what it takes (n / 32767 * 32767, cut to an int16: checked on all 65536): nothing to do */
static void dist_shape(int16_t* buf, const uint8_t size, const float shape)
{
	const float s1 = 1+shape;
	uint8_t i;
	if(shape == 0.f) return;
	for(i=0;i<size;i++)
	{
			const float x = int16_to_unit(buf[i]);
			buf[i] = (s1*x/(1+shape*fabsf(x)))*32767;
	}
}
IN_ITCM_RAM void calcDistBlock(const Distortion *dist, int16_t* buf, const uint8_t size) { dist_shape(buf, size, dist->shape); }
//--------------------------------------------------
void calcDistBlockFiltered(Distortion *dist, int16_t* buf, const uint8_t size)
{
	uint8_t i;
	if(onePole_settled(&dist->DriveParamFilter, dist->shape)) { dist_shape(buf, size, dist->DriveParamFilter.b); return; }
	for(i=0;i<size;i++)
	{
			const float shape = calcOnePole(&dist->DriveParamFilter, dist->shape), x = int16_to_unit(buf[i]);
			buf[i] = ((1+shape)*x/(1+shape*fabsf(x)))*32767;
	}
}
//--------------------------------------------------

float distortion_calcSampleFloat(const Distortion *dist, float x)
{
	return (1+dist->shape)*x/(1+dist->shape*fabsf(x));
}
