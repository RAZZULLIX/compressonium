/* Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
 * SPDX-License-Identifier: MIT
 * Licensed under the MIT License; see LICENSE in this directory. */
#ifndef SUPER_FAST_SORT_H_
#define SUPER_FAST_SORT_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* In-place hybrid uint32 sort (RAZZULLIX super_fast_sort). */
void super_fast_sort_uint32(uint32_t* arr, size_t n);
void cleanup_sort_buffers(void);

#ifdef __cplusplus
}
#endif

#endif
