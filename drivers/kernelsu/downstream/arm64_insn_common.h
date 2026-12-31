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
#ifndef __H_ARM64_INSN_COMMON
#define __H_ARM64_INSN_COMMON

#include <linux/mm.h>
#include <linux/uaccess.h>
#include <linux/smp.h>
#include <linux/version.h>
#include <linux/vmalloc.h>

#if !defined(__aarch64__)
static_assert(1 == 0, "ARM64 only!");
#endif

#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
static_assert(1 == 0, "LE only!");
#endif

/**
 *  arm64_insn_common - common infrastructure for aarch64 insn patching
 *
 *  currently has:
 *	- aarch64_insn_patch_text-like abstractions
 * 	- b, bl and adrp encode/decode/resolve
 *
 *  tested to work on:
 *	- 3.10 ~ mainline (as of 7.4~)
 *
 *  Changelog:
 *	- init, move shit here (261211)
 *	- bring in text patching via vmap (wip) (261211)
 *	- import llvm's __clear_cache, see external/ (261211)
 *	- use hand-rolled IPI+atomics synchronization (261212)
 *	- add dedicated 4-insn-aligned method (261212), removed (261213)
 *	- revert IPI+atomics, vmapping inside deadlocks with vmap_area_lock (261213)
 *	- hold text_mutex + vmap before IPI+atomics for multi-insn patching (261213)
 *	- loosen atomic sematnics for smp_run_master_exclusive+smp_hold_slave (261214)
 *	- remove single-insn fast path (261214)
 *	- move out synchronization stuff and vmap primitives (261214)
 *	- add fast path for single insn patching, vmap_area_lock deadlock issue finally fixed. (261229)
 *
 * NOTE: brittle code.
 */
extern struct mutex text_mutex;
static struct mutex *text_mutex_p = &text_mutex;

static int vmap_patch_u32_nosync(void *addr_in, uint32_t insn)
{
	uintptr_t writable_page;
	int ret = rwpage_get(addr_in, &writable_page);
	if (ret)
		return ret;

	scope_exit(rwpage_put, (void *)writable_page);

	uintptr_t addr = (uintptr_t)addr_in;
	uintptr_t offset = addr & ~PAGE_MASK;
	void *target = (void *)(writable_page + offset);

	ret = copy_to_kernel_nofault(target, &insn, sizeof(insn));
	if (ret)
		return ret;
	__clear_cache_range(addr_in, sizeof(insn));
	return ret;
}

// NOTE: caller must hold text_mutex
static int arm64_insn_patch_text_nosync(void *addrs[], u32 insns[], int cnt)
{
	lockdep_assert_held(text_mutex_p);
	if (!mutex_is_locked(text_mutex_p)) {
		pr_info("%s: text_mutex not held! bail out!\n", __func__);
		return -EPERM;
	}

	might_sleep();

	int res = 0;
	for (int i = 0; i < cnt; i++) {
		res = vmap_patch_u32_nosync(addrs[i], insns[i]);
		if (res)
			break;
	}
	return res;
}

static int write_insns_in_same_page(void *data)
{
	struct insn_write_multi {
		uintptr_t writable_p;
		void **addrs;
		u32 *insns;
		int cnt;
	};

	struct insn_write_multi *args = data;
	uintptr_t writable_page = args->writable_p;
	void **addrs = args->addrs;
	u32 *insns = args->insns;
	int cnt = args->cnt;

	int ret = -EFAULT;
	preempt_disable();
	local_irq_disable();
	for (int i = 0; i < cnt; i++) {
		ret = -EFAULT;
		uintptr_t offset = (uintptr_t)addrs[i] & ~PAGE_MASK;
		uint32_t *target = (uint32_t *)(writable_page + offset);	
		if (copy_to_kernel_nofault((void *)target, &insns[i], sizeof(uint32_t)))
			break;

		ret = 0;
	}
	local_irq_enable();
	preempt_enable();
	if (ret)
		return -EFAULT;

	for (int i = 0; i < cnt; i++)
		__clear_cache_range(addrs[i], 4);

	return 0;
}

static int write_single_insn(void *data)
{
	struct insn_write_single {
		void *addr;
		uint32_t insn;
	};
	struct insn_write_single *arg = data;
	return vmap_patch_u32_nosync(arg->addr, arg->insn);
}

static void flush_caches(void *p)
{
	uintptr_t page = (uintptr_t)p & PAGE_MASK;
	__clear_cache_range((void *)page, PAGE_SIZE);
}

static void flush_caches_byref(void *pptr)
{
	flush_caches(*(volatile void **)pptr);
}

static int arm64_insn_patch_text(void *addrs[], u32 insns[], int cnt)
{
	int ret = -EINVAL;
	if (cnt <= 0 || !addrs[0])
		return ret;

	lock_guard(mutex, text_mutex_p);
	uintptr_t page = (uintptr_t)addrs[0] & PAGE_MASK;
	if (cnt > 1)
		goto multi_insn;

	// fast path for single insn
	struct insn_write_single {
		void *addr;
		uint32_t insn;
	};

	struct insn_write_single arg = {
		.addr = addrs[0],
		.insn = insns[0]
	};

	ret = pause_machine(write_single_insn, &arg, flush_caches, (void *)page);
	kick_all_cpus_sync();
	return ret;

multi_insn:; // only allows multi-insn patching that are in same page!
	for (int i = 0; i < cnt; i++) {
		uintptr_t addr = (uintptr_t)addrs[i];
		if ((addr & PAGE_MASK) != page) {
			pr_info("%s: addr: 0x%lx not in page: 0x%lx! bail out!\n", __func__, addr, page);
			return -EOPNOTSUPP;
		}
	}

	uintptr_t writable_page;
	ret = rwpage_get(addrs[0], &writable_page);
	if (ret)
		return ret;

	scope_exit(rwpage_put, (void *)writable_page);
	struct insn_write_multi {
		uintptr_t writable_p;
		void **addrs;
		u32 *insns;
		int cnt;
	};

	struct insn_write_multi args = {
		.writable_p = writable_page,
		.addrs = &addrs[0],
		.insns = &insns[0],
		.cnt = cnt
	};

	ret = pause_machine(write_insns_in_same_page, &args, flush_caches, (void *)page);
	kick_all_cpus_sync();
	return ret;
}

// https://support.arm.com/documentation/ddi0602/2022-12/Base-Instructions/B--Branch-
// https://support.arm.com/documentation/ddi0602/2022-12/Base-Instructions/BL--Branch-with-Link-
/**
 * B/BL encoding (uint32_t):
 *   31 | 30 29 28 27 26 | 25 ........... 0
 *    x |  0  0  1  0  1 |	imm26
 *
 * - 31, 1 for bl, 0 for b
 * - so max distance is 2^25 * 4, signed 26bits imm per insn size, then trim last insn
 */
#define ARM64_INSN_SIZE	4
#define ARM64_BRANCH_MAX_DELTA ((1LL << 25) * 4 - 4)

union arm64_branch {
	uint32_t raw;
	struct {
		uint32_t imm	:26;	// imm26		[25:0]
		uint32_t op2	: 5;	// xxxxx		[30:26], 00101
		uint32_t op1	: 1;	// x			[31], 1 = bl, 0 = b
	};
};

/**
 * these work 1:1 to kernel's API
 * arm64_insn_is_b		aarch64_insn_is_b 
 * arm64_insn_is_bl		aarch64_insn_is_bl 
 * arm64_get_branch_offset	aarch64_get_branch_offset 
 * arm64_insn_gen_branch_imm	aarch64_insn_gen_branch_imm
 */
static bool arm64_insn_is_b(uint32_t insn)
{
	union arm64_branch branch = { .raw = insn };
	if (branch.op1 != 0b0) return false;
	if (branch.op2 != 0b00101) return false;
	return true;
}

static bool arm64_insn_is_bl(uint32_t insn)
{
	union arm64_branch branch = { .raw = insn };
	if (branch.op1 != 0b1) return false;
	if (branch.op2 != 0b00101) return false;
	return true;
}

static int32_t arm64_get_branch_offset(uint32_t insn)
{
	union arm64_branch branch = { .raw = insn };
	int32_t imm26 = branch.imm;

	if (imm26 & (1U << 25))
		imm26 = imm26 - (1 << 26);

	return imm26 * ARM64_INSN_SIZE;
}

#define	AARCH64_INSN_BRANCH_NOLINK	0
#define	AARCH64_INSN_BRANCH_LINK	1
static uint32_t	arm64_insn_gen_branch_imm(uintptr_t pc, uintptr_t target, int type)
{
	union arm64_branch new_insn = { .op2 = 0b00101 };
	switch (type) {
	case AARCH64_INSN_BRANCH_LINK:
		new_insn.op1 = 0b1;
		break;
	case AARCH64_INSN_BRANCH_NOLINK:
		new_insn.op1 = 0b0;
		break;
	default: // trap
		return 0xD4200000;
	}

	// now create the imm26, target - pc
	int64_t offset = (int64_t)target - (int64_t)pc;
	if (offset & 0x3)
		return 0xD4200000;

	// this is prechecked by caller, we keep it for future use
	if (offset < -ARM64_BRANCH_MAX_DELTA || offset >= ARM64_BRANCH_MAX_DELTA)
		return 0xD4200000;

	union arm64_branch mask = { .raw = ~0U };

	uint32_t imm26 = (uint32_t)(offset / ARM64_INSN_SIZE);
	imm26 = imm26 & mask.imm;

	new_insn.imm = imm26;
	return new_insn.raw;
}

/**
 * context:
 *
 * [21:28:03] <\x> holy shit im so shit on bit manipulation
 * [21:28:26] <tatsu> im so shit at tit manipulation
 * [21:30:41] <\x> https://support.arm.com/documentation/ddi0602/2026-09/Base-Instructions/ADRP--Form-PC-relative-address-to-4KB-page-
 * [21:30:51] <\x> there if you faggots really know what youre saying
 * [21:31:36] <\x> the imm is split
 * [21:31:44] <\x> immhi + immlo
 * [21:31:44] <&Vin> mhm
 * [21:31:55] <\x> yep, kinda hard, I had to use bitfields
 * [21:31:58] <&Vin> shouldn't be too hard? just shift it up or down and mask it
 * [21:32:02] <\x> imm26 on b/bl was way easier
 * [21:32:13] <\x> imm21 on adr/adrp is a bit crazy
 * [21:32:47] <suedoeClaus> Wao it’s \x
 * [21:32:52] <suedoeClaus> he’s alive
 * [21:32:55] <&Vin> i'm pretty sure that nothing beats the encoding of my company's inhouse arch though
 * [21:32:57] <&Vin> fucking mess
 * [21:33:42] <&Vin> bitfields can be very devious though, they are dependent on your system's endian
 * [21:33:48] <&Vin> it isn't portable
 * [21:33:51] <\x> yep, this is LE so nbd
 * [21:34:12] <\x> ig gotta get used to it beintg reversed
 * [21:34:30] <tatsu> hate endians
 * [21:34:55] <+Caffeine-Kun> saar
 * [21:35:01] <Raichvent> no one likes dealing with endians
 * [21:35:16] <&Vin> overall you're just better off with having functions that extract and insert bits i think
 * [21:35:43] <&Vin> god i hate little endian
 * [21:35:47] <&Vin> worthless
 * [21:36:27] <\x> *(uint32_t *)uin64_t_addr
 * [21:36:35] <&Vin> that's undefined behavior bitch
 * [21:36:42] <\x> who cares
 * [21:36:46] <&Vin> your compiler
 * [21:36:53] <\x> __attribute__((may_alias))
 * [21:37:30] <&Vin> pointers were a mistake
 * [21:37:42] <+daniiooo> ->
 */
/**
 * ADRP encoding (uint32_t):
 *   31 | 30 29 | 28 27 26 25 24 | 23 ......... 5 | 4 3 2 1 0
 *    1 | immlo |  1  0  0  0  0 |     immhi      |    Rd
 *
 * - so max distance is 2^20 * 4096, signed 21bits imm per 4096, then cut last pages
 * - adrp encoding is split to two sections, immlo, 30:29, immhi, 23:5
 */
#define ARM64_ADRP_MAX_DELTA ((1LL << 20) * 4096LL - 4096LL)
union arm64_adrp {
	uint32_t raw;
	struct {
		uint32_t rd	: 5;	// yyyyy		[4:0]
		uint32_t immhi	:19;	// 1111111111111111111	[23:5]
		uint32_t op2	: 5;	// xxxxx		[28:24]
		uint32_t immlo	: 2;	// 11			[30:29]
		uint32_t op1	: 1;	// x			[31]
	};
};

// 1:1 to aarch64_insn_is_adrp
static bool arm64_insn_is_adrp(uint32_t insn)
{
	union arm64_adrp adrp = { .raw = insn };
	if (adrp.op1 != 0b1) return false;
	if (adrp.op2 != 0b10000) return false;
	return true;
}

/**
 * different to aarch64_insn_adrp_set_offset / aarch64_insn_adrp_get_offset
 * works in full s64, accepts and generates s33 offset instead of s32
 *
 * caller is responsible for range checks before insn gen!
 */
static uint32_t arm64_insn_adrp_set_offset(uint32_t insn, int64_t offset)
{
	// ub but we don't care on rollover
	uint32_t page = (uint32_t)(offset >> 12);
	union arm64_adrp new_insn = { .raw = insn };

	// implicit trick
	// new_insn.immlo = page;
	// new_insn.immhi = (page >> 2);

	union arm64_adrp mask = { .raw = ~0U };
	new_insn.immlo = page & mask.immlo;		// 2 bits [1:0]
	new_insn.immhi = (page >> 2) & mask.immhi;	// 19 bits [20:2]

	// pr_info("%s: insn: 0x%lx offset: 0x%lx new_insn: 0x%lx\n", __func__, insn, offset, new_insn.raw);
	return new_insn.raw;
}

static int64_t arm64_insn_adrp_get_offset(uint32_t insn)
{
	union arm64_adrp adrp = { .raw = insn };

	uint32_t imm21 = (adrp.immhi << 2);
	imm21 = imm21 | adrp.immlo;

	int64_t offset = (int64_t)imm21;

	// now check bit 20 (23 on insn) for direction
	if (offset & (1U << 20))
		offset = offset - (1LL << 21); // two's complement

	return offset * 4096LL;
}

#endif // __H_ARM64_INSN_COMMON
