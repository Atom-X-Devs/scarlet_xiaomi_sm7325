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
#ifndef __H_ARM64_BRANCH_PATCH
#define __H_ARM64_BRANCH_PATCH

#include <linux/version.h>
#include <linux/uaccess.h>

#if !defined(__aarch64__)
static_assert(1 == 0, "ARM64 only!");
#endif

#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
static_assert(1 == 0, "LE only!");
#endif

/**
 *  arm64_branch_patch - redirect control flow and shit
 *
 *  Fuck notes. I forgot to create 'em.
 *  
 *  tested to work on:
 *	- 3.10 ~ mainline (as of 7.4~)
 *
 *  Changelog:
 *	- Fuck Changelogs. I forgot to create 'em. (2605XX)
 *	- wire up our own b/bl encoder/decoder, might as well use bitfields (261206)
 *	- move insn stuff to a dedicated header (261211)
 */

/**
 * arm64_branch_patch(): hunt and patch all b or bl insn found within target
 *
 * @target_callsite: callsite on where to start scanning for (ptr / fn_ptr)
 * @target_width: how far to scan for (bytes / ptrdiff)
 * @symbol_addr: symbol being called to look for at the site (fn_ptr)
 * @hook_addr: symbol to redirect "b symbol_addr" to (fn_ptr)
 * @type: branch type to look for. 1: b, 2: bl, 3: b or bl
 *
 * CONTEXT:
 * - do NOT call inside atomic context! (aarch64_insn_patch_text calls stop_machine)
 * - safe to run early or within kernel threads.
 *
 * NOTES:
 * - both symbol_addr and hook_addr must be inside +/-128MB ptrdiff to callsite! else ret -ERANGE
 * - if target bl not found within target_width, ret -ENOENT
 * - returns 0 on success.
 * - preserves instruction type (e.g., 'BL' becomes a 'BL' to the hook, and 'B' becomes a 'B' to the hook).
 * 
 */
#define BRANCH_TYPE_B		1
#define BRANCH_TYPE_BL		2
#define BRANCH_TYPE_B_OR_BL	3
nodiscard static int arm64_branch_patch(uintptr_t target_callsite, ptrdiff_t target_width, uintptr_t symbol_addr, uintptr_t hook_addr, uint8_t type)
{
	if (!target_callsite || !symbol_addr) {
		pr_info("%s: no callsite or symbol addr specified!\n", __func__);
		return -EINVAL;
	}

	might_sleep();

	uintptr_t start_addr = (uintptr_t)target_callsite;
	uintptr_t end_addr = start_addr + target_width;

	ptrdiff_t hook_to_start = (ptrdiff_t)hook_addr - (ptrdiff_t)start_addr;
	ptrdiff_t hook_to_end = (ptrdiff_t)hook_addr - (ptrdiff_t)end_addr;
	if (__builtin_labs(hook_to_start) >= ARM64_BRANCH_MAX_DELTA || __builtin_labs(hook_to_end) >= ARM64_BRANCH_MAX_DELTA) {
		pr_info("%s: callsite: 0x%lx ~ 0x%lx hook: 0x%lx out of range!\n", __func__, start_addr, end_addr, hook_addr);
		return -ERANGE;
	}
//	pr_info("%s: scan window start: 0x%lx end: 0x%lx in range to hook: 0x%lx deltas: %ld / %ld \n", __func__, start_addr, end_addr, hook_addr, hook_to_start, hook_to_end);

	uintptr_t curr_addr = start_addr;
	uint32_t raw_instruction; // arm64 wordsize
	unsigned int patched = 0;

start_scan:
	if (curr_addr >= end_addr)
		goto bail;

	if (!!copy_from_kernel_nofault(&raw_instruction, (void *)curr_addr, sizeof(uint32_t)))
		goto step_up;

	// aarch64_insn_is_##abbr, arch/arm64/include/asm/insn.h
	switch (type) {
	case BRANCH_TYPE_BL:
		if (!arm64_insn_is_bl(raw_instruction))
			goto step_up;
		break;
	case BRANCH_TYPE_B:
		if (!arm64_insn_is_b(raw_instruction))
			goto step_up;
		break;
	case BRANCH_TYPE_B_OR_BL:
		if (!arm64_insn_is_bl(raw_instruction) && !arm64_insn_is_b(raw_instruction))
			goto step_up;
		break;
	default:
		return -EINVAL;
	}

	// signed
	long offset = arm64_get_branch_offset(raw_instruction);
	uintptr_t calculated_destination = curr_addr + offset;

	if (calculated_destination != symbol_addr)
		goto step_up;

	pr_info("%s: found call site at 0x%lx w/ .inst 0x%x \n", __func__, curr_addr, raw_instruction);

	ptrdiff_t delta = (ptrdiff_t)hook_addr - (ptrdiff_t)curr_addr;
	if (__builtin_labs(delta) >= ARM64_BRANCH_MAX_DELTA) {
		__builtin_unreachable(); // see range check above
		pr_info("%s: callsite 0x%lx to hook 0x%lx out of range! (delta: %ld bytes)\n",  __func__, curr_addr, hook_addr, delta);
		return -ERANGE;
	}

	pr_info("%s: callsite: 0x%lx hook: 0x%lx (delta: %ld bytes)\n",  __func__, curr_addr, hook_addr, delta);

	uint32_t insn;
	if (arm64_insn_is_bl(raw_instruction))
		insn = arm64_insn_gen_branch_imm(curr_addr, hook_addr, AARCH64_INSN_BRANCH_LINK);
	else
		insn = arm64_insn_gen_branch_imm(curr_addr, hook_addr, AARCH64_INSN_BRANCH_NOLINK);

	void *arr_addr[] = { (void*)curr_addr };
	uint32_t arr_insn[] = { insn };

	int res = arm64_insn_patch_text(arr_addr, arr_insn, 1);
	pr_info("%s: callsite: 0x%lx patch result: %d\n", __func__, curr_addr, res);
	if (!res)
		patched++;

step_up:
	curr_addr = curr_addr + sizeof(uint32_t);
	goto start_scan;

bail:
	if (!patched) {
		pr_info("%s: callsite instruction not found!\n", __func__);
		return -ENOENT;
	}

	if (patched > 1)
		pr_info("%s: patch count: %d\n", __func__, patched);
	return 0;
}

#define arm64_b_patch(tgt, width, symaddr, hookaddr)		arm64_branch_patch(tgt, width, symaddr, hookaddr, BRANCH_TYPE_B)
#define arm64_bl_patch(tgt, width, symaddr, hookaddr)		arm64_branch_patch(tgt, width, symaddr, hookaddr, BRANCH_TYPE_BL)
#define arm64_b_or_bl_patch(tgt, width, symaddr, hookaddr)	arm64_branch_patch(tgt, width, symaddr, hookaddr, BRANCH_TYPE_B_OR_BL)

#endif // __H_ARM64_BRANCH_PATCH
