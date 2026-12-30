/* SPDX-License-Identifier: GPL-3.0-only (the web build: see stdlib.h) */
#pragma once
static inline int backtrace(void **f, int n) { (void)f; (void)n; return 0; }
#define backtrace_symbols_fd(f, n, o) ((void)0)
