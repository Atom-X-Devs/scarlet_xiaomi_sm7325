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
#ifndef __KSU_H_GETPRIORITY_FILTER
#define __KSU_H_GETPRIORITY_FILTER

// we want 10000 bits
// app uid = 10000, means bit 0
// app uid = 10001, means bit 1
#define gp_bitmap_bits	10000
#define gp_alloc_size	((gp_bitmap_bits + 7) / 8)

// our buffer is here
static char bitmap_buf[gp_alloc_size];

// an array of 8 bits
static uint8_t *gp_package_bitmap __read_mostly = bitmap_buf;
static_assert(sizeof(*gp_package_bitmap) == 1);

static __always_inline bool gp_test_package_bit(int uid)
{
	assume_dereferenceable(gp_package_bitmap, gp_alloc_size);
	if (uid >= 20000 || uid < 10000)
		return false;

	int uid_offset = uid - 10000;

	int byte_idx = uid_offset / 8;
	int bit_idx = uid_offset % 8;
	uint8_t mask = 1UL << bit_idx;

	// see if bit is set, go to index, & mask to teh array
	return !!(gp_package_bitmap[byte_idx] & mask);
}

// for _uid in $(pm list packages -3 -U | awk {'print $2'} | sed 's|uid:||g'); do toolkit --fgetp $_uid 1 > /dev/null 2>&1; done
static void gp_set_package_bit(int uid, bool enable)
{
	assume_dereferenceable(gp_package_bitmap, gp_alloc_size);
	if (uid >= 20000)
		return;

	if (uid < 10000)
		return;

	int uid_offset = uid - 10000;

	int byte_idx = uid_offset / 8;
	int bit_idx  = uid_offset % 8;
	uint8_t mask = 1UL << bit_idx;
	if (enable)
		gp_package_bitmap[byte_idx] |= mask;
	else
		gp_package_bitmap[byte_idx] &= ~mask;
	
	pr_info("fgetpriority: %d is %s!\n", uid, (enable) ? "set" : "cleared" );
}

static void gp_zero_bitmap(void)
{
	assume_dereferenceable(gp_package_bitmap, gp_alloc_size);
	memset(gp_package_bitmap, 0x0, gp_alloc_size);
	pr_info("fgetpriority: %s: bitmap reset!\n", __func__);
}

static void gp_fill_bitmap(void)
{
	assume_dereferenceable(gp_package_bitmap, gp_alloc_size);
	memset(gp_package_bitmap, 0xFF, gp_alloc_size);
	pr_info("fgetpriority: %s: bitmap set!\n", __func__);
}

static int fgetpriority_control(int cmd, void __user *uptr)
{
	// 0/0 reset, 0/1 fill, 12345 1 set, 12345 0 unset
	struct fgetpriority_payload { uint32_t uid; uint32_t flag; };
	struct fgetpriority_payload input;
	if (!!copy_from_user((void *)&input, uptr, sizeof(input)))
		return -EFAULT;

	if (!input.uid) {
	 	if (!input.flag)
			gp_zero_bitmap();
		else
			gp_fill_bitmap();
	}

	if (input.uid)
		gp_set_package_bit(input.uid, !!input.flag);

	return 0;
}

static __always_inline bool getpriority_should_swap(uid_t who)
{
	if (!is_seccomp_enabled())
		return false;

	int cuid = current_uid().val;
	if (unlikely(cuid < 10000))
		return false;

	__builtin_prefetch(gp_package_bitmap);
	if (cuid == who)
		return false;

	if (who < 10000)
		return false;

	if (who >= 20000)
		return false;

	if (!gp_test_package_bit(who))
		return false;

	// pr_info("fgetpriority: uid: %d is set! \n", who);
	return true;
}

static void *find_user_fn __read_mostly = nullptr;
static __nocfi struct user_struct *fgetpriority_find_user(kuid_t uid)
{
	uid_t invalid = -1;
	if (getpriority_should_swap(reinterpret_as(uid_t, uid)))
		uid = reinterpret_as(kuid_t, invalid);

	return reinterpret_fptr(fgetpriority_find_user, find_user_fn)(uid);
}

static int fgetpriority_init(void *data)
{
	gp_zero_bitmap();
	pr_info("fgetpriority: bitmap prepared at: 0x%lx, %u / %u bytes\n", (uintptr_t)gp_package_bitmap, gp_alloc_size, sizeof(bitmap_buf));

	uintptr_t target = kallsyms_lookup_retry("find_user");
	if (!target)
		return 0;

	patch_ptr_slot_kick_cpu((void **)&find_user_fn, (void *)target);

	extern char _stext[], _etext[];
	const uintptr_t start_p = (uintptr_t)_stext;
	const uintptr_t end_p = (uintptr_t)_etext;
	const ptrdiff_t depth = (ptrdiff_t)end_p - (ptrdiff_t)start_p;

	int ret = arm64_b_or_bl_patch(start_p, depth, target, (uintptr_t)&fgetpriority_find_user);
	if (ret == -ERANGE) {
		uintptr_t trampoline = create_landing_pad_kernel((uintptr_t)&fgetpriority_find_user);
		if (!!trampoline) ret = arm64_b_or_bl_patch(start_p, depth, target, trampoline);
	}
	if (!ret)
		pr_info("fgetpriority: init ok!\n");

	return 0;
}

#endif // __KSU_H_GETPRIORITY_FILTER
