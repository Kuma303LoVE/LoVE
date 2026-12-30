/* SPDX-License-Identifier: GPL-3.0-only */
/* Force-included before every engine source in the FM-1 build. The AC79's FPU is single precision and the image
 * links no soft-double routines, so the engine's doubles are floats on this target (literals too:
 * -Xclang -cl-single-precision-constant in fm1.toml). */
#pragma once
/* before the macro: clang's own headers spell long double */
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#define double float
#define LXR_HOST_BUILD 1
#define LXR_FM1_BUILD 1
/* (LoVE) the engine's modulations (six LFOs, six velocity modulators, the table of every value they may aim at) and its effects' bus:
 * LoVE's one kit aims them at nothing and none of its knobs sets them. 1: as they were */
#define LXR_MOD 0

/* the simulator builds with this machine's compiler, where the half float is spelled _Float16. WebAssembly has none, so the
 * browser's FX buffer holds floats: the same samples, kept more finely */
#ifdef PLAT_WEB
#define __fp16 float
#elif defined(PLAT_HOST)
#define __fp16 _Float16
#endif
