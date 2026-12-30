/* SPDX-License-Identifier: GPL-3.0-only (the web build: core/libc.c has them) */
#pragma once
#include <stddef.h>
void *memset(void *d, int c, size_t n); void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n); int memcmp(const void *x, const void *y, size_t n);
