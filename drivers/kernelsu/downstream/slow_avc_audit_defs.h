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
#ifndef __KSU_H_SLOW_AVC_AUDIT_HOOK
#define __KSU_H_SLOW_AVC_AUDIT_HOOK

static bool ksu_selinux_hide_enabled;
static u32 cached_su_sid;
static u32 priv_app_sid __read_mostly = 0;

static int ksu_selinux_get_sids(void)
{
	int err = security_secctx_to_secid("u:r:priv_app:s0:c512,c768", strlen("u:r:priv_app:s0:c512,c768"), &priv_app_sid);
	if (!err)
		pr_info("selinux_hide: priv_app_sid: %u\n", priv_app_sid);

	if (!priv_app_sid)
		return -1;

	return 0;
}

static __always_inline void ksu_slow_avc_audit_inline(u32 *tsid)
{
	if (unlikely(!ksu_selinux_hide_enabled))
		return;

	assume(!!priv_app_sid);
	if (unlikely(!priv_app_sid))
		return;

	if (*tsid != cached_su_sid)
		return;

	pr_info_ratelimited("selinux_hide: slow_avc_audit: replace tsid: %u with priv_app_sid: %u\n", *tsid, priv_app_sid);
	*tsid = priv_app_sid;
}

#if defined(CONFIG_AUDIT) && defined(CONFIG_ARM64) && defined(CONFIG_KALLSYMS)

__maybe_unused void ksu_slow_avc_audit(u32 *tsid) { }
static uintptr_t slow_avc_audit_fn __read_mostly = 0x0;
extern typeof(slow_avc_audit) slow_avc_audit;

#define SLOW_AVC_AUDIT_TYPE_1	u32 ssid, u32 tsid, u16 tclass, u32 requested, u32 audited, u32 denied, int result, struct common_audit_data *a
__overloaded __nocfi static int ksu_slow_avc_audit_handler_1(SLOW_AVC_AUDIT_TYPE_1)
{
	ksu_slow_avc_audit_inline(&tsid);
	return reinterpret_fptr(ksu_slow_avc_audit_handler_1, slow_avc_audit_fn)(ssid, tsid, tclass, requested, audited, denied, result, a);
}

struct selinux_state;
#define SLOW_AVC_AUDIT_TYPE_2	struct selinux_state *state, u32 ssid, u32 tsid, u16 tclass, u32 requested, u32 audited, u32 denied, int result, struct common_audit_data *a
__overloaded __nocfi static int ksu_slow_avc_audit_handler_2(SLOW_AVC_AUDIT_TYPE_2)
{
	ksu_slow_avc_audit_inline(&tsid);
	return reinterpret_fptr(ksu_slow_avc_audit_handler_2, slow_avc_audit_fn)(state, ssid, tsid, tclass, requested, audited, denied, result, a);
}

#define SLOW_AVC_AUDIT_TYPE_3	struct selinux_state *state, u32 ssid, u32 tsid, u16 tclass, u32 requested, u32 audited, u32 denied, int result, struct common_audit_data *a, unsigned int flags
__overloaded __nocfi static int ksu_slow_avc_audit_handler_3(SLOW_AVC_AUDIT_TYPE_3)
{
	ksu_slow_avc_audit_inline(&tsid);
	return reinterpret_fptr(ksu_slow_avc_audit_handler_3, slow_avc_audit_fn)(state, ssid, tsid, tclass, requested, audited, denied, result, a, flags);
}

#define SLOW_AVC_AUDIT_TYPE_4	u32 ssid, u32 tsid, u16 tclass, u32 requested, u32 audited, u32 denied, int result, struct common_audit_data *a, unsigned int flags
__overloaded __nocfi static int ksu_slow_avc_audit_handler_4(SLOW_AVC_AUDIT_TYPE_4)
{
	ksu_slow_avc_audit_inline(&tsid);
	return reinterpret_fptr(ksu_slow_avc_audit_handler_4, slow_avc_audit_fn)(ssid, tsid, tclass, requested, audited, denied, result, a, flags);
}

#define ksu_slow_avc_audit_overloaded _Generic(				\
(slow_avc_audit),							\
	int (*)(SLOW_AVC_AUDIT_TYPE_1): ksu_slow_avc_audit_handler_1, 	\
	int (*)(SLOW_AVC_AUDIT_TYPE_2): ksu_slow_avc_audit_handler_2, 	\
	int (*)(SLOW_AVC_AUDIT_TYPE_3): ksu_slow_avc_audit_handler_3, 	\
	int (*)(SLOW_AVC_AUDIT_TYPE_4): ksu_slow_avc_audit_handler_4	\
)

static void ksu_init_slow_avc_audit_hook(void)
{
	int ret = ksu_selinux_get_sids();
	if (ret) {
		pr_info("selinux_hide: sid grab fail?\n");
		return;
	}

	uintptr_t target = kallsyms_lookup_retry("slow_avc_audit");
	if (!target)
		return;

	pr_info("selinux_hide: init aarch64 slow_avc_audit hook!\n");

	// yes we can call this directly, however, the way we patch this is 
	// that we will scan the whole kernel, so indirect call it is
	// blr nbd for this one anyway
	patch_ptr_slot_kick_cpu((void **)&slow_avc_audit_fn, (void *)target);

	extern char _stext[], _etext[];
	const uintptr_t start_p = (uintptr_t)_stext;
	const uintptr_t end_p = (uintptr_t)_etext;
	const ptrdiff_t depth = (ptrdiff_t)end_p - (ptrdiff_t)start_p;

	ret = arm64_b_or_bl_patch(start_p, depth, target, (uintptr_t)&ksu_slow_avc_audit_overloaded);
	if (ret != -ERANGE)
		return;

	uintptr_t trampoline = create_landing_pad_kernel((uintptr_t)&ksu_slow_avc_audit_overloaded);
	if (!!trampoline)
		ret = arm64_b_or_bl_patch(start_p, depth, target, trampoline);
	return;
}

#undef SLOW_AVC_AUDIT_TYPE_4
#undef SLOW_AVC_AUDIT_TYPE_3
#undef SLOW_AVC_AUDIT_TYPE_2
#undef SLOW_AVC_AUDIT_TYPE_1

#elif defined(CONFIG_KPROBES)
static struct kprobe *slow_avc_audit_kp;
static int slow_avc_audit_pre_handler(struct kprobe *p, struct pt_regs *regs)
{
#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 4, 0) && (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 19, 0) || defined(KSU_COMPAT_HAS_SELINUX_STATE))
	u32 *tsid = (u32 *)&PT_REGS_PARM3(regs);
#else
	u32 *tsid = (u32 *)&PT_REGS_PARM2(regs);
#endif
	ksu_slow_avc_audit_inline(tsid);

	return 0;
}

static void ksu_init_slow_avc_audit_hook(void) 
{
	int ret = ksu_selinux_get_sids();
	if (ret)
		pr_info("selinux_hide: sid grab fail?\n");

	slow_avc_audit_kp = init_kprobe("slow_avc_audit", slow_avc_audit_pre_handler);
}

#else /* ! CONFIG_KPROBES */

void ksu_slow_avc_audit(u32 *tsid)
{
	ksu_slow_avc_audit_inline(tsid);
}

static void ksu_init_slow_avc_audit_hook(void) 
{
	int ret = ksu_selinux_get_sids();
	if (!ret)
		return;

	// doesnt really matter if this fails
	// replacing 0 with soemthing is not a problem
	// this is for the manual hook part so yeah
	pr_info("selinux_hide: sid grab fail?\n");
}
#endif

#endif // __KSU_H_SLOW_AVC_AUDIT_HOOK
