/* SPDX-License-Identifier: GPL-3.0-only (the web build: see stdlib.h) */
#pragma once
#include <stddef.h>
typedef int FILE;
#define printf(...) ((void)0)
#define fopen(p, m) ((FILE *)0)
#define fread(b, s, n, f) ((size_t)0)
#define fclose(f) ((void)0)
