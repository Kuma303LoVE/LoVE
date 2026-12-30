/* SPDX-License-Identifier: GPL-3.0-only (the web build: see stdlib.h) */
#pragma once
struct timespec { long tv_sec, tv_nsec; };
#define CLOCK_THREAD_CPUTIME_ID 0
static inline int clock_gettime(int c, struct timespec *t) { (void)c; t->tv_sec = t->tv_nsec = 0; return 0; }
