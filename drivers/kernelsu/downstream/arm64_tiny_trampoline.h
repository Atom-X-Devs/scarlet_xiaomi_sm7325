// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026, 2027 \x
/*
 * This file is a downstream extension and NOT affiliated, endorsed by,
 * or maintained by the official KernelSU developers.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#ifndef __H_ARM64_TINY_TRAMPOLINE
#define __H_ARM64_TINY_TRAMPOLINE

#include <linux/uaccess.h>
#include <linux/version.h>

#if !defined(__aarch64__)
static_assert(1 == 0, "ARM64 only!");
#endif

#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
static_assert(1 == 0, "LE only!");
#endif

/**
 * small 4-word aarch64 trampoline
 *
 * in reality, its more of a landing pad. no register-stack-register spill
 * all this does is extend the branching range to full 64 bit address space.
 *
 *  Changelog:
 *	- init, 261115
 *	- small build fixups, 261116
 *	- add local nop bank, 261118
 *
 * printf '%s\n' '.text' '.global tp' 'tp:' 'ldr x16, #8' 'br x16' '.quad 0x12345678FFFFFFFF' | aarch64-linux-gnu-as -o test.o
 *
 * 0:	58000050 	ldr	x16, #8 
 * 4:	d61f0200 	br	x16
 * 8:	ffffffff 	.word	0xffffffff
 * c:	12345678 	.word	0x12345678
 *
 * alternative:
 * printf '%s\n' '.text' '.global tp' 'tp:' 'adrp x16, 0x0' 'br x16'| aarch64-linux-gnu-as -o test.o
 * 	- needs pc-relative encoding/decoding + __attribute__((aligned(4096))) functions to jump to
 *
 * - nbd for now. will explore once code caves are small.
 *
 *  tested to work on:
 *	- 3.10 ~ mainline (as of 7.4~)
 *
 *  Changelog:
 *	- something something, init (2611XX)
 *	- blah blah, forgot to create logs (2612XX)
 *	- run code_cave scan inside smp_run_cpus_parked, minimizes critical window atleast (261213)
 *
 * It's free real estate!
 */
static void generate_trampoline(uint32_t buf[], uint64_t target)
{
	buf[0] = 0x58000050u;
	buf[1] = 0xd61f0200u;

	// now cut it up
	buf[2] = (uint32_t)(target & 0xFFFFFFFFULL);
	buf[3] = (uint32_t)(target >> 32);

	return;
}

// looks for code cave inside __entry_text_start[], __entry_text_end[];
nodiscard static int hunt_entry_text_code_cave(void *cave_end)
{
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 9, 0)
	extern char __entry_text_start[], __entry_text_end[];
	uintptr_t entry_text_start_p = (uintptr_t)__entry_text_start;
	uintptr_t entry_text_end_p = (uintptr_t)__entry_text_end;
#elif LINUX_VERSION_CODE < KERNEL_VERSION(4, 0, 0)
	uintptr_t entry_text_start_p = kallsyms_lookup_name("compat_sys_sigreturn_wrapper");
	uintptr_t entry_text_end_p = kallsyms_lookup_name("compat_sys_call_table");
	if (!entry_text_start_p || !entry_text_end_p)
		return -ENOENT;
#else
	uintptr_t entry_text_start_p = kallsyms_lookup_name("__entry_text_start");
	uintptr_t entry_text_end_p = kallsyms_lookup_name("__entry_text_end");
	if (!entry_text_start_p || !entry_text_end_p)
		return -ENOENT;
#endif

	uintptr_t start = entry_text_start_p;
	uintptr_t end = entry_text_end_p;
	uintptr_t curr = start;

	uint32_t raw_insn;
	uint32_t cnt = 0; 

	uintptr_t best_addr_end = 0;
	uintptr_t addr_end = 0;
	uint32_t highest = 0;

start_scan:
	if (curr >= end)
		goto bail;

	if (!!copy_from_kernel_nofault(&raw_insn, (void *)curr, sizeof(uint32_t)))
		goto reset_cnt;

	if (raw_insn != 0xd503201fU) // aarch64 nop
		goto reset_cnt;

	cnt++;
	addr_end = curr;
	goto increment;

reset_cnt:
	if (cnt > highest) {
		highest = cnt;
		best_addr_end = addr_end;
	}

	cnt = 0;
increment:
	curr = curr + 4;
	goto start_scan;
bail:;
	char cbuf[KSYM_SYMBOL_LEN];
	sprint_symbol(cbuf, best_addr_end);
	pr_info("%s: highest: %u end_addr: 0x%lx owned by: %s\n", __func__, highest, best_addr_end, cbuf);
	if (highest < 16)
		return -ENOSPC;

	*(uintptr_t *)cave_end = best_addr_end;
	return 0;
}

static int create_landing_pad_kernel_core(void *input)
{
	uintptr_t *target_p = input;
	const uintptr_t target = *target_p;

	uint32_t ibuf; // test that target is reachable
	if (!!copy_from_kernel_nofault(&ibuf, (void *)target, sizeof(uint32_t))) {
		pr_info("%s: target unreachable!\n", __func__);
		return -ENOENT;
	}

	uintptr_t cave_end;
	int ret = hunt_entry_text_code_cave((void *)&cave_end);
	if (ret) {
		pr_info("%s: no sizeable code cave found! ret: %d\n", __func__, ret);
		return ret;
	}

	// we get the address of last nop
	uintptr_t last_nop_addr = cave_end;
	uintptr_t trampoline_start = last_nop_addr - 3 * sizeof(uint32_t);

	uint32_t arr_insn[4];
	void *arr_addr[] = { 
		(void*)(trampoline_start + 0 * sizeof(uint32_t)),
		(void*)(trampoline_start + 1 * sizeof(uint32_t)),
		(void*)(trampoline_start + 2 * sizeof(uint32_t)),
		(void*)(trampoline_start + 3 * sizeof(uint32_t))
	};

	generate_trampoline(arr_insn, target);
	ret = arm64_insn_patch_text_nosync(arr_addr, arr_insn, 4);
	if (ret) {
		pr_info("%s: err: %d\n", __func__, ret);
		return ret;
	}

	ptrdiff_t delta = (ptrdiff_t)trampoline_start - (ptrdiff_t)target;
	pr_info("%s: trampoline: 0x%lx target: 0x%lx delta: %ld bytes\n", __func__, trampoline_start, target, __builtin_labs(delta));
	pr_info("%s: trampoline written to: 0x%lx\n", __func__, trampoline_start);
	*target_p = trampoline_start;
	return 0;
}

static DEFINE_MUTEX(trampoline_routine_mutex);

nodiscard static uintptr_t create_landing_pad_kernel(uintptr_t target)
{
	volatile uintptr_t buf = target;
	if (!target)
		return 0x0;

	lock_guard(mutex, text_mutex_p);
	lock_guard(mutex, &trampoline_routine_mutex);

	// whole code cave scan and patching routine will be done on a single cpu.
	// buf contains trampoline_start on success, slave callback will flush caches
	int res = pause_machine(create_landing_pad_kernel_core, (void *)&buf, flush_caches_byref, (void *)&buf);
	if (res)
		return 0x0;

	kick_all_cpus_sync();
	return buf;
}

#define NOP_COUNT 32
asm(
".text						\n"
".p2align 4					\n" // aligned to 2^4, trampoline is 16 bytes
".global arm64_nop_bank				\n"
"arm64_nop_bank:				\n"
	".rept "__stringify(NOP_COUNT)"		\n"
	"nop					\n"
	".endr					\n"
);
extern uint128_t arm64_nop_bank[];
constexpr unsigned int arm64_nop_bank_max = NOP_COUNT / 4; // 4 nops per trampoline
static unsigned int arm64_nop_bank_curr = 0;
#undef NOP_COUNT

// tiny bump allocator, locally owned nops
nodiscard static uintptr_t create_landing_pad_local(uintptr_t target)
{
	if (!target)
		return 0x0;

	lock_guard(mutex, &trampoline_routine_mutex);
	might_sleep();

	if (arm64_nop_bank_curr >= arm64_nop_bank_max) {
		pr_info("%s: nop bank full! \n", __func__);	
		return 0x0;
	}

	uint32_t ibuf; // test that target is reachable
	if (!!copy_from_kernel_nofault(&ibuf, (void *)target, sizeof(uint32_t))) {
		pr_info("%s: target unreachable!\n", __func__);
		return 0x0;
	}

	uintptr_t trampoline_start = (uintptr_t)(void *)&arm64_nop_bank[arm64_nop_bank_curr];

	uint32_t arr_insn[4];
	void *arr_addr[] = { 
		(void*)(trampoline_start + 0 * sizeof(uint32_t)),
		(void*)(trampoline_start + 1 * sizeof(uint32_t)),
		(void*)(trampoline_start + 2 * sizeof(uint32_t)),
		(void*)(trampoline_start + 3 * sizeof(uint32_t))
	};

	generate_trampoline(arr_insn, target);
	int res = arm64_insn_patch_text(arr_addr, arr_insn, 4);
	if (res) {
		pr_info("%s: err: %d\n", __func__, res);
		return 0x0;
	}

	arm64_nop_bank_curr++; // bump
	ptrdiff_t delta = (ptrdiff_t)trampoline_start - (ptrdiff_t)target;
	pr_info("%s: trampoline: 0x%lx target: 0x%lx delta: %ld bytes\n", __func__, trampoline_start, target, __builtin_labs(delta));
	pr_info("%s: trampolines: %u of %u used\n", __func__, arm64_nop_bank_curr, arm64_nop_bank_max);
	return trampoline_start;
}

#ifdef __H_ARM64_BRANCH_PATCH
nodiscard static int arm64_branch_patch_trampolined(uintptr_t callsite, ptrdiff_t size, uintptr_t symbol_addr, uintptr_t target, bool is_kernel)
{
	int ret = arm64_b_or_bl_patch(callsite, size, symbol_addr, target);
	if (ret != -ERANGE)
		return ret;

	uintptr_t trampoline = 0x0;

	if (is_kernel)
		trampoline = create_landing_pad_kernel(target);
	else
		trampoline = create_landing_pad_local(target);

	if (!trampoline)
		return ret;

	return arm64_b_or_bl_patch(callsite, size, symbol_addr, trampoline);
}

// caller is resposnible for zero initing trampoline
nodiscard static int arm64_branch_patch_trampolined_reusable(uintptr_t *trampoline, uintptr_t callsite, uintptr_t symbol_addr, uintptr_t target_hook)
{
	ptrdiff_t depth = get_ksym_size(callsite, 256 * sizeof(uint32_t));
	int ret = arm64_b_or_bl_patch(callsite, depth, symbol_addr, target_hook);
	if (ret != -ERANGE)
		return ret;
	if (!*trampoline)
		*trampoline = create_landing_pad_kernel(target_hook);
	if (!!*trampoline)
		ret = arm64_b_or_bl_patch(callsite, depth, symbol_addr, *trampoline);
	return ret;
}
#endif

#endif // __H_ARM64_TINY_TRAMPOLINE
