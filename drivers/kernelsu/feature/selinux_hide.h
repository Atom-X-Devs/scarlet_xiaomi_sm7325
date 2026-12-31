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

// selinux_hide's list, hand-rolled hazard pointers via C11 atomics
// ref: https://gcc.gnu.org/onlinedocs/gcc/_005f_005fatomic-Builtins.html

#ifndef __KSU_H_SELINUX_HIDE
#define __KSU_H_SELINUX_HIDE

void ksu_selinux_hide_init();
void ksu_selinux_hide_exit();

static int sepol_expected_argc(u32 cmd);

// flex array
struct ksu_hide_buf {
	size_t len;
	char data[];
} __attribute__((aligned(sizeof(size_t))));

// types
// :type1:\0:type2:\0:type3:\0
static struct ksu_hide_buf *ksu_hide_type_list __read_mostly = nullptr;

// rules
// :src1:\0:tgt1:\0:src2:\0:tgt2:\0:src3:\0:tgt3:\0
static struct ksu_hide_buf *ksu_hide_rule_list __read_mostly = nullptr;

static DEFINE_MUTEX(selinux_hide_list_mutex);

static struct ksu_hide_buf *__percpu *ksu_selinux_hide_hazptr_slot __read_mostly = nullptr;

static void ksu_selinux_hide_alloc_hazptr_slot(void)
{
	ksu_selinux_hide_hazptr_slot = alloc_percpu(struct ksu_hide_buf *);

	// asshole assert nofail.
	if (!ksu_selinux_hide_hazptr_slot) {
		__builtin_trap();
		__builtin_unreachable();
	}

	unsigned int cpu;
	for_each_possible_cpu(cpu) {
		struct ksu_hide_buf **slot = per_cpu_ptr(ksu_selinux_hide_hazptr_slot, cpu);
		pr_info("selinux_hide: hazptr_slot: 0x%lx cpu: %u \n", (uintptr_t)slot, cpu );
	}
}

// NOTE: can ret null on uninitialized state
static struct ksu_hide_buf *sh_get_buf(struct ksu_hide_buf **buf_p)
{
	// reader has to pin its own slot
	preempt_disable();
	struct ksu_hide_buf **slot = this_cpu_ptr(ksu_selinux_hide_hazptr_slot);
	struct ksu_hide_buf *buf;

check_buf:
	buf = __atomic_load_n(buf_p, __ATOMIC_ACQUIRE);
	__atomic_store_n(slot, buf, __ATOMIC_RELEASE);

	/**
	 * yeah it has to be acquire here
	 * 1. check contents of buf_p (acq)
	 * 2. publish hazard on slot (rel)
	 * 3. full memory barrier as per hazptr_acquire.
	 * 4. check if buf_p still contains buf (acq)
	 * ref: https://lore.kernel.org/lkml/f63560c3-e1bc-4c66-a72d-307ff386fe77@paulmck-laptop/
	 */
	smp_mb(); // __atomic_thread_fence(__ATOMIC_SEQ_CST);
	if (buf != __atomic_load_n(buf_p, __ATOMIC_ACQUIRE))
		goto check_buf;

	return buf;
}

static void sh_put_buf(struct ksu_hide_buf **unused)
{
	struct ksu_hide_buf **slot = this_cpu_ptr(ksu_selinux_hide_hazptr_slot);
	__atomic_store_n(slot, nullptr, __ATOMIC_RELEASE);
	
	preempt_enable();
}

static void sh_hazptr_free(struct ksu_hide_buf *old_ptr)
{
	if (!old_ptr)
		return;

	smp_mb();

	// acquire it on ALL cpus!
	// only free it once ALL slots say that their slot no longer contains old ptr
	// if a reader sleeps while owning a hazard slot, your phone is now a hand warmer.
	unsigned int cpu;
	for_each_possible_cpu(cpu) {
		struct ksu_hide_buf **slot = per_cpu_ptr(ksu_selinux_hide_hazptr_slot, cpu);
		while (__atomic_load_n(slot, __ATOMIC_ACQUIRE) == old_ptr)
			cpu_relax();
	}

	kfree(old_ptr);
}

static void ksu_add_shit_to_list(u32 cmd, const char *args[])
{
	if (!args || !args[0])
		return;

	lock_guard(mutex, &selinux_hide_list_mutex);

	int argc = sepol_expected_argc(cmd);

	if (cmd == KSU_SEPOLICY_CMD_TYPE || cmd == KSU_SEPOLICY_CMD_TYPE_ATTR || cmd == KSU_SEPOLICY_CMD_TYPE_STATE || cmd == KSU_SEPOLICY_CMD_ATTR) {
		
		const char *name = args[0];
		size_t needed_len = strlen(name) + 3; // :type:\0

		if (!ksu_hide_type_list)
			goto skip_type_dup_check;

		// anti duplicate
		size_t offset = 0;
		while (ksu_hide_type_list->len > offset) {
			const char *current_type = ksu_hide_type_list->data + offset;

			char tmp_buf[64];
			snprintf(tmp_buf, sizeof(tmp_buf), ":%s:", name);

			if (!strcmp(current_type, tmp_buf))
				return;

			offset = offset + strlen(current_type) + 1;
		}

	skip_type_dup_check:;
		size_t old_len = (ksu_hide_type_list) ? ksu_hide_type_list->len : 0;
		size_t new_total_len = old_len + needed_len;

		struct ksu_hide_buf *new_ptr = kmalloc(sizeof(*new_ptr) + new_total_len, GFP_KERNEL | __GFP_NOFAIL);
		new_ptr->len = new_total_len;

		if (ksu_hide_type_list && old_len > 0)
			memcpy(new_ptr->data, ksu_hide_type_list->data, old_len);

		char *w_ptr = new_ptr->data + old_len;
		sprintf(w_ptr, ":%s:", name);

		struct ksu_hide_buf *old_ptr = __atomic_exchange_n(&ksu_hide_type_list, new_ptr, __ATOMIC_ACQ_REL);
		sh_hazptr_free(old_ptr);

		pr_info("selinux_hide: tracking type: %s\n", w_ptr);


	} else if (argc >= 2) {

		if (!args[1])
			return;

		const char *src = args[0];
		const char *tgt = args[1];

		size_t src_needed = strlen(src) + 3; // :src:\0
		size_t tgt_needed = strlen(tgt) + 3; // :tgt:\0
		size_t needed_len = src_needed + tgt_needed;

		if (!ksu_hide_rule_list)
			goto skip_rule_dup_check;

		// anti duplicate
		size_t offset = 0;
		while (ksu_hide_rule_list->len > offset) {
			const char *src_chk = ksu_hide_rule_list->data + offset;
			size_t src_sz = strlen(src_chk) + 1; // for \0

			const char *tgt_chk = src_chk + src_sz;
			size_t tgt_sz = strlen(tgt_chk) + 1; // for \0

			char src_buf[64], tgt_buf[64];
			snprintf(src_buf, sizeof(src_buf), ":%s:", src);
			snprintf(tgt_buf, sizeof(tgt_buf), ":%s:", tgt);

			if (!strcmp(src_chk, src_buf) && !strcmp(tgt_chk, tgt_buf))
				return;

			offset = offset + src_sz + tgt_sz;
		}

	skip_rule_dup_check:;
		size_t old_len = (ksu_hide_rule_list) ? ksu_hide_rule_list->len : 0;
		size_t new_total_len = old_len + needed_len;

		struct ksu_hide_buf *new_ptr = kmalloc(sizeof(*new_ptr) + new_total_len, GFP_KERNEL | __GFP_NOFAIL);
		new_ptr->len = new_total_len;

		if (ksu_hide_rule_list && old_len > 0)
			memcpy(new_ptr->data, ksu_hide_rule_list->data, old_len);

		char *w_ptr_src = new_ptr->data + old_len;
		sprintf(w_ptr_src, ":%s:", src);

		char *w_ptr_tgt = w_ptr_src + strlen(w_ptr_src) + 1;
		sprintf(w_ptr_tgt, ":%s:", tgt);

		struct ksu_hide_buf *old_ptr = __atomic_exchange_n(&ksu_hide_rule_list, new_ptr, __ATOMIC_ACQ_REL);
		sh_hazptr_free(old_ptr);

		pr_info("selinux_hide: tracking rule: %s %s\n", w_ptr_src, w_ptr_tgt);

	}

	return;
}

// NOTE: https://godbolt.org/z/v1oxq4jWv
// ct code too much of a meme, we skip it
static __always_inline bool ksu_should_destroy_context(char *str, size_t limit_in, const bool types_only)
{
	if (!str || !limit_in)
		return false;

	// kick_all_cpus_sync();

	// normalize input up to \0
	size_t limit = strnlen(str, limit_in);
	if (!limit) // null first char?!
		return false;

	const char *space = strnchr(str, limit, ' ');

	scope_once() {
		struct ksu_hide_buf *type_buf __cleanup(sh_put_buf) = sh_get_buf(&ksu_hide_type_list);
		if (unlikely(!type_buf))
			break;

		size_t test_limit = limit;
		if (space) {
			test_limit = space - str;
			const char *space2 = strnchr(space + 1, limit - (space - str) - 1, ' ');
			if (space2)
				test_limit = space2 - str;
		}

		size_t offset = 0;
		while (type_buf->len > offset) {
			const char *current_entry = type_buf->data + offset;

			if (strnstr(str, current_entry, test_limit))
				return true;

			offset = offset + strlen(current_entry) + 1;
		}
	}

check_rule:
	if (types_only)
		return false;

	// double strstr
	const char *str2 = space;
	if (!str2)
		return false;

	scope_once() {
		struct ksu_hide_buf *rule_buf __cleanup(sh_put_buf) = sh_get_buf(&ksu_hide_rule_list);
		if (unlikely(!rule_buf))
			break;
		
		size_t offset = 0;
		while (rule_buf->len > offset) {
			const char *src_rule = rule_buf->data + offset;
			size_t src_sz = strlen(src_rule) + 1;

			const char *tgt_rule = src_rule + src_sz;
			size_t tgt_sz = strlen(tgt_rule) + 1;

			if (strnstr(str, src_rule, str2 - str) && strnstr(str2 + 1, tgt_rule, limit - (str2 - str) - 1))
				return true;

			offset = offset + src_sz + tgt_sz;
		}
	}
	return false;
}

static __always_inline void replace_after_second_colon(char *str, size_t bound)
{
	if (!str)
		return;

	const char *first = __builtin_memchr(str, ':', bound);
	if (!first)
		return;

	char *second = __builtin_memchr(first + 1, ':', bound - (first + 1 - str));
	if (!second || !second[1] || !second[2])
		return;

	second[1] = (second[1] == 'z') ? 'y' : 'z';
	second[2] = second[1];
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpragmas"
#pragma GCC diagnostic ignored "-Walloca"
static noinline void do_useless_alloc(size_t sz)
{
	char random[4];
	get_random_bytes((void *)&random, 4);

	uint8_t *s = (uint8_t *)&random;
	int n = ((s[0] ?: 64) + (s[1] ?: 32) + (s[2] ?: 16) + (s[3] ?: 8)) / 2;
	char *stack = __builtin_alloca(n);

	if (sz > 256)
		sz = 256;

	char *heap = kmalloc(sz * 4 + n, GFP_KERNEL);
	memset_explicit(stack, s[1], n);
	if (!heap)
		return;
	memset_explicit(heap, s[0], sz * 4 + n);
	kfree(heap);
}
#pragma GCC diagnostic pop

#endif
