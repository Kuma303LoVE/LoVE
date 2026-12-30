/* SPDX-License-Identifier: GPL-3.0-only
 * The web build (host/web.c) has no C library: what the twin's hooks in the firmware ask of one, answered with nothing. */
#pragma once
#include <stddef.h>
static inline char *getenv(const char *n) { (void)n; return 0; }
static inline int atoi(const char *s) { (void)s; return 0; }
