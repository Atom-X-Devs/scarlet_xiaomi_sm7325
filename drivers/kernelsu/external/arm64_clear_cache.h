//===-- clear_cache.c - Implement __clear_cache ---------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
// Imported from LLVM compiler-rt:
// https://github.com/llvm/llvm-project/blob/main/compiler-rt/lib/builtins/clear_cache.c
#pragma once
#if !defined(__aarch64__)
static_assert(1 == 0, "ARM64 only!");
#endif

static void __clear_cache(void *start, void *end)
{
	uint64_t xstart = (uint64_t)(uintptr_t)start;
	uint64_t xend = (uint64_t)(uintptr_t)end;

	// Get Cache Type Info.
	/* edit, skips caching */
	uint64_t ctr_el0;
	__asm __volatile("mrs %0, ctr_el0" : "=r"(ctr_el0));

	// The DC and IC instructions must use 64-bit registers so we don't use
	// uintptr_t in case this runs in an IPL32 environment.
	uint64_t addr;

	// If CTR_EL0.IDC is set, data cache cleaning to the point of unification
	// is not required for instruction to data coherence.
	if (((ctr_el0 >> 28) & 0x1) == 0x0) {
		const size_t dcache_line_size = 4 << ((ctr_el0 >> 16) & 15);
		for (addr = xstart & ~(dcache_line_size - 1); addr < xend; addr += dcache_line_size)
			__asm __volatile("dc cvau, %0" ::"r"(addr));
	}
	__asm __volatile("dsb ish");

	// If CTR_EL0.DIC is set, instruction cache invalidation to the point of
	// unification is not required for instruction to data coherence.
	if (((ctr_el0 >> 29) & 0x1) == 0x0) {
		const size_t icache_line_size = 4 << ((ctr_el0 >> 0) & 15);
		for (addr = xstart & ~(icache_line_size - 1); addr < xend; addr += icache_line_size)
			__asm __volatile("ic ivau, %0" ::"r"(addr));
		__asm __volatile("dsb ish");
	}
	__asm __volatile("isb sy");
}

// another option:
// https://github.com/gcc-mirror/gcc/blob/master/libgcc/config/aarch64/sync-cache.c
static void __clear_cache_range(void *start, size_t range)
{
	// start + range should be smaller than address space
	if (!range || range > (uintptr_t)(~0) - (uintptr_t)start)
		return;

	uintptr_t end = (uintptr_t)start + range;
	__clear_cache(start, (void *)end);
}

