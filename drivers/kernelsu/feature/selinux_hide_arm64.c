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

// selinux hide, arm64 only, mostly handlers. thas has random callbacks around

// callbacks
static void ksu_init_hook_transaction_ops_write(void);
static void ksu_init_hook_sel_handle_status_ops_open(void);

static void ksu_decide_inode_setxattr(bool sh_hooked);
static bool ksu_selinux_hide_enabled __read_mostly;
static struct page *ksu_fake_status_page __read_mostly;
static __always_inline bool should_hide_selinux(void);

#if defined(CONFIG_ARM64) && defined(CONFIG_KALLSYMS)

// flag to check
#define KSU_HAS_ARM64_SELINUX_HIDE

#define __ksym_size(callsite)	get_ksym_size(callsite, (256 * sizeof(uint32_t)))
#define patch_arm64_branches_trampolined(callsite, symbol_addr, hook)	\
	arm64_branch_patch_trampolined(callsite, __ksym_size(callsite), symbol_addr, (uintptr_t)hook, true)

#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 4, 0) && defined(KSU_COMPAT_HAS_SELINUX_STATE)
asmlinkage struct page *sh_selinux_kernel_status_page(struct selinux_state *state)
{
	struct page *status = selinux_kernel_status_page(state);
	if (!status)
		return status;

	if (!should_hide_selinux())
		return status;

	assume(!!ksu_fake_status_page);
	if (unlikely(!ksu_fake_status_page))
		return status;

	pr_info_ratelimited("selinux_hide: selinux_kernel_status_page: served fake_page\n");
	return ksu_fake_status_page;
}
#else
asmlinkage struct page *sh_selinux_kernel_status_page(void)
{
	struct page *status = selinux_kernel_status_page();
	if (!status)
		return status;

	if (!should_hide_selinux())
		return status;

	assume(!!ksu_fake_status_page);
	if (unlikely(!ksu_fake_status_page))
		return status;

	pr_info_ratelimited("selinux_hide: selinux_kernel_status_page: served fake_page\n");
	return ksu_fake_status_page;
}
#endif

static void patch_branch_sel_open_handle_status(void)
{
	uintptr_t target_callsite = kallsyms_lookup_retry("sel_open_handle_status");
	uintptr_t symbol_addr = kallsyms_lookup_retry("selinux_kernel_status_page");
	if (!symbol_addr || !target_callsite)
		goto hook_classic;

	int ret = patch_arm64_branches_trampolined(target_callsite, symbol_addr, (uintptr_t)&sh_selinux_kernel_status_page);
	pr_info("selinux_hide: hook_site: sel_open_handle_status->selinux_kernel_status_page ret: %d \n", ret);
	if (!ret)
		return;
hook_classic:
	pr_info("selinux_hide: fallback to function pointer hook!\n");
	ksu_init_hook_sel_handle_status_ops_open();
}

asmlinkage char *sh_simple_transaction_get(struct file *file, const char __user *buf, size_t size)
{
	char *data = simple_transaction_get(file, buf, size);
	if (IS_ERR(data))
		return data;

	if (!should_hide_selinux())
		return data;

#define SEL_CONTEXT 5
#define SEL_ACCESS 6
	ino_t ino = file_inode(file)->i_ino;

	if (ino == SEL_CONTEXT && ksu_should_destroy_context(data, size, true)) {
		pr_info_ratelimited("selinux_hide: simple_transaction_get: context: destroy: %s \n", data);
		replace_after_second_colon(data, size);
	}

	if (ino == SEL_ACCESS && ksu_should_destroy_context(data, size, false)) {
		pr_info_ratelimited("selinux_hide: simple_transaction_get: access: destroy: %s \n", data);
		replace_after_second_colon(data, size);
	}
	return data;
#undef SEL_CONTEXT
#undef SEL_ACCESS
}

#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 4, 0) && defined(KSU_COMPAT_HAS_SELINUX_STATE)
asmlinkage void sh_security_compute_av_user(struct selinux_state *state, u32 ssid, u32 tsid, u16 tclass, struct av_decision *avd)
{
	security_compute_av_user(state, ssid, tsid, tclass, avd);
	if (!should_hide_selinux() || !avd)
		return;
	avd->seqno = 1;
}
#else
asmlinkage void sh_security_compute_av_user(u32 ssid, u32 tsid, u16 tclass, struct av_decision *avd)
{
	security_compute_av_user(ssid, tsid, tclass, avd);
	if (!should_hide_selinux() || !avd)
		return;
	avd->seqno = 1;
}
#endif

static void patch_branches_selinux_transaction_write(void)
{
	uintptr_t target_callsite = kallsyms_lookup_retry("selinux_transaction_write");
	uintptr_t symbol_addr = kallsyms_lookup_retry("simple_transaction_get");
	if (!symbol_addr || !target_callsite)
		goto hook_classic;

	uintptr_t trampoline = 0x0;
	int ret = arm64_branch_patch_trampolined_reusable(&trampoline, target_callsite, symbol_addr, (uintptr_t)&sh_simple_transaction_get);
	pr_info("selinux_hide: hook_site: selinux_transaction_write->simple_transaction_get ret: %d \n", ret);
	if (ret)
		goto hook_classic;

	target_callsite = kallsyms_lookup_retry("sel_write_access");
	symbol_addr = kallsyms_lookup_retry("security_compute_av_user");
	if (!symbol_addr || !target_callsite)
		goto hook_classic;

	ret = patch_arm64_branches_trampolined(target_callsite, symbol_addr, (uintptr_t)&sh_security_compute_av_user);
	pr_info("selinux_hide: hook_site: sel_write_access->security_compute_av_user ret: %d \n", ret);
	if (!ret)
		return;

	symbol_addr = kallsyms_lookup_retry("simple_transaction_get");
	assume(!!symbol_addr);
	if (!!trampoline)
		ret = arm64_b_or_bl_patch(target_callsite, get_ksym_size(target_callsite, 32 * 4), trampoline, symbol_addr);
	else
		ret = arm64_b_or_bl_patch(target_callsite, get_ksym_size(target_callsite, 32 * 4), (uintptr_t)&sh_simple_transaction_get, symbol_addr);
	pr_info("selinux_hide: unhook_site: selinux_transaction_write->transaction_get ret: %d \n", ret);
	if (ret) // uh oh, indeterminate state, just warn and limp on
		pr_info("selinux_hide: unhook_site: selinux_transaction_write->transaction_get unhook failed! indeterminate state!\n");

hook_classic:
	pr_info("selinux_hide: fallback to function pointer hook!\n");
	ksu_init_hook_transaction_ops_write();
}

#define SCONTEXT_MAX_LEN 128
static __always_inline int replace_scontext(char *scontext_copy, const char **scontext, u32 scontext_len)
{
	if (!should_hide_selinux())
		return 0;

	// everyone will copy
	// strscpy feels nice on here, but compat version is per-byte.
	const size_t max_copy = SCONTEXT_MAX_LEN - 1;
	const size_t sz = (scontext_len < max_copy) ? scontext_len : max_copy;
	memcpy(scontext_copy, *scontext, sz);
	scontext_copy[sz] = 0;
	barrier();

	if (!ksu_should_destroy_context(*scontext, scontext_len, true))
		return 0;

	pr_info_ratelimited("selinux_hide: security_context_to_sid: destroy: %.*s\n", scontext_len, *scontext);
	if (scontext_len > max_copy) {
		// we dont care on really huge stuff
		do_useless_alloc(scontext_len);
		return -EINVAL;
	}

	replace_after_second_colon(scontext_copy, scontext_len);
	*scontext = scontext_copy;
	return 0;
}

static void *security_context_to_sid_core_fn __read_mostly = nullptr;
#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 4, 0) && defined(KSU_COMPAT_HAS_SELINUX_STATE)
__nocfi asmlinkage int sh_security_context_to_sid_core(struct selinux_state *state, const char *scontext, u32 scontext_len, u32 *sid, u32 def_sid, gfp_t gfp_flags, int force)
{
	char scontext_copy[SCONTEXT_MAX_LEN];
	if (!!replace_scontext(scontext_copy, &scontext, scontext_len))
		return -EINVAL;

	return reinterpret_fptr(sh_security_context_to_sid_core, security_context_to_sid_core_fn)(state, scontext, scontext_len, sid, def_sid, gfp_flags, force);
}
#else
__nocfi asmlinkage int sh_security_context_to_sid_core(const char *scontext, u32 scontext_len, u32 *sid, u32 def_sid, gfp_t gfp_flags, int force)
{
	char scontext_copy[SCONTEXT_MAX_LEN];
	if (!!replace_scontext(scontext_copy, &scontext, scontext_len))
		return -EINVAL;

	return reinterpret_fptr(sh_security_context_to_sid_core, security_context_to_sid_core_fn)(scontext, scontext_len, sid, def_sid, gfp_flags, force);
}
#endif

#define SECURITY_CONTEXT_TO_SID_sstate	struct selinux_state *state, const char *scontext, u32 scontext_len, u32 *sid, gfp_t gfp
__overloaded asmlinkage int sh_security_context_to_sstate(SECURITY_CONTEXT_TO_SID_sstate)
{
	char scontext_copy[SCONTEXT_MAX_LEN];
	if (!!replace_scontext(scontext_copy, &scontext, scontext_len))
		return -EINVAL;

	assume(!!&security_context_to_sid);
	return reinterpret_func(sh_security_context_to_sstate, security_context_to_sid)(state, scontext, scontext_len, sid, gfp);
}

#define SECURITY_CONTEXT_TO_SID_gfp	const char *scontext, u32 scontext_len, u32 *sid, gfp_t gfp
__overloaded asmlinkage int sh_security_context_to_sid_gfp(SECURITY_CONTEXT_TO_SID_gfp)
{
	char scontext_copy[SCONTEXT_MAX_LEN];
	if (!!replace_scontext(scontext_copy, &scontext, scontext_len))
		return -EINVAL;

	assume(!!&security_context_to_sid);
	return reinterpret_func(sh_security_context_to_sid_gfp, security_context_to_sid)(scontext, scontext_len, sid, gfp);
}

#define SECURITY_CONTEXT_TO_SID_legacy	const char *scontext, u32 scontext_len, u32 *sid
__overloaded asmlinkage int sh_security_context_to_sid_legacy(SECURITY_CONTEXT_TO_SID_legacy)
{
	char scontext_copy[SCONTEXT_MAX_LEN];
	if (!!replace_scontext(scontext_copy, &scontext, scontext_len))
		return -EINVAL;

	assume(!!&security_context_to_sid);
	return reinterpret_func(sh_security_context_to_sid_legacy, security_context_to_sid)(scontext, scontext_len, sid);
}
#undef SCONTEXT_MAX_LEN

#define sh_security_context_to_sid_overloaded _Generic(					\
(security_context_to_sid),								\
	int(*)(SECURITY_CONTEXT_TO_SID_sstate): sh_security_context_to_sstate,		\
	int(*)(SECURITY_CONTEXT_TO_SID_gfp): 	sh_security_context_to_sid_gfp,		\
	int(*)(SECURITY_CONTEXT_TO_SID_legacy): sh_security_context_to_sid_legacy	\
)

static int patch_branch_context_to_sid_inode_setxattr(void)
{
	uintptr_t target_callsite = kallsyms_lookup_retry("selinux_inode_setxattr");
	uintptr_t symbol_addr = kallsyms_lookup_retry("security_context_to_sid_core");
	if (!symbol_addr || !target_callsite)
		goto noncore_xattr;

	patch_ptr_slot_kick_cpu(&security_context_to_sid_core_fn, (void *)symbol_addr);

	int ret = patch_arm64_branches_trampolined(target_callsite, symbol_addr, (uintptr_t)&sh_security_context_to_sid_core);
	pr_info("selinux_hide: hook_site: selinux_inode_setxattr->security_context_to_sid_core ret: %d \n", ret);
	if (!ret)
		goto success_xattr;
noncore_xattr:;
	target_callsite = kallsyms_lookup_retry("selinux_inode_setxattr");
	symbol_addr = kallsyms_lookup_retry("security_context_to_sid");
	if (!symbol_addr || !target_callsite)
		goto failure_xattr;

	ret = patch_arm64_branches_trampolined(target_callsite, symbol_addr, (uintptr_t)&sh_security_context_to_sid_overloaded);
	pr_info("selinux_hide: hook_site: selinux_inode_setxattr->security_context_to_sid ret: %d \n", ret);
	if (ret)
		goto failure_xattr;
success_xattr:
	ksu_decide_inode_setxattr(true);
	return ret;

failure_xattr:
	ksu_decide_inode_setxattr(false);
	return ret;
}

static void init_arm64_selinux_hide(void)
{
	// NOTE: we don't touch setprocattr here due to '\n' clause
	// https://elixir.bootlin.com/linux/v4.14.1/source/security/selinux/hooks.c#L5972
	pr_info("selinux_hide: init aarch64 dedicated implementation! \n");
	patch_branch_sel_open_handle_status();
	patch_branches_selinux_transaction_write();
	patch_branch_context_to_sid_inode_setxattr();
}

#undef patch_arm64_branches_trampolined
#undef __ksym_size

#endif // ARM64 && KALLSYMS
