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
#ifndef __KSU_H_KERNEL_HELPERS
#define __KSU_H_KERNEL_HELPERS

/**
 * deferred functions, for scope_exit
 */
DEFINE_SCOPE_EXIT(kvfree, void *);
DEFINE_SCOPE_EXIT(path_put, struct path *);

/**
 * small helper to check if path exists
 * true - file exists
 * false - file does NOT exist
 */
static bool is_path_existing(const char *path)
{
	struct path kpath;
	if (!!kern_path(path, 0, &kpath))
		return false;
	
	path_put(&kpath);
	return true;
}

/**
 * small helper to check if file is stable
 * true - file is stable
 * false - file is deleted / being deleted/renamed
 *
 * note: if we can hold d_lock ourselves, file is stable, 
 * 	yes thats the assumption, racey but nbd, toctou.
 */
static bool is_file_stable(const char *path) 
{
	struct path kpath;
	if (kern_path(path, 0, &kpath))
		return false;

	scope_exit(path_put, &kpath);

	// just being defensive
	if (!kpath.dentry)
		return false;

	if (!spin_trylock(&kpath.dentry->d_lock))
		return false;

	spin_unlock(&kpath.dentry->d_lock);
	return true;
}

/**
 * small helper to check if file is unlocked
 * true - file is unlocked
 * false - file is locked or does NOT exist
 */
static bool is_file_unlocked(const char *path)
{
	struct path kpath;
	if (kern_path(path, 0, &kpath))
		return false;

	scope_exit(path_put, &kpath);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 5, 0) 
	if (inode_is_locked(kpath.dentry->d_inode)) return false;
#else
	if (mutex_is_locked(&kpath.dentry->d_inode->i_mutex)) return false;
#endif
	return true;
}

/**
 * is_kernel_text(ptr)
 * - check if ptr points inside kernel text
 */
static bool is_kernel_text_uintptr(uintptr_t addr)
{
	extern char _stext[], _etext[];
	uintptr_t stext_p = (uintptr_t)_stext;
	uintptr_t etext_p = (uintptr_t)_etext;
	return !!(addr >= stext_p && addr < etext_p);
}
#define is_kernel_text(ptr)	is_kernel_text_uintptr((uintptr_t)ptr)

/**
 * kworker_run / kworker_poll / kworker_delayed
 * - escape waiting / polling / blocking work to a kworker
 *
 * Usage:
 *	int ret = kworker_run(offloaded_fn, arg);		// runs once no delay
 *	int ret = kworker_delayed(offloaded_fn, arg, 5000);	// runs once with custom delay
 *	int ret = kworker_poll(offloaded_fn, arg, 5000);	// unlimited tries every 5000ms
 *	int ret = kworker_poll(offloaded_fn, arg, 5000, 3);	// tries thrice every 5000ms
 *
 * callback function is of type int (*)(void *), like kthread_run / stop_machine
 * only a return of '0' is considered success.
 *
 * NOTES:
 * 	- different than kthread where if we mutate current, we have to restore it, else next user retains state.
 * 	- still the same kthread context. a bit less predictable in theory
 *	- lighter as it skips kthread setup/teardown.
 *	- for k7.3+ w/ fs operations, do NOT forget to scoped_with_init_fs, else, it gets nullfs's namespace.
 */
struct kworker_poll_ctx {
	struct delayed_work work;
	int (*fn)(void *);
	void *arg;
	unsigned int interval_ms;
	unsigned int remaining; /* 0 means unlimited */
};

static void do_kworker_poll(struct work_struct *work)
{
	static_assert(offsetof(struct delayed_work, work) == 0);
	static_assert(offsetof(struct kworker_poll_ctx, work) == 0);
	struct kworker_poll_ctx *kw = (void *)work;

	scope_exit(kfree, kw, __kw);
	if (!kw->fn)
		return;

	if (!kw->fn(kw->arg))
		return;

	// 0 means unlimited
	if (!!kw->remaining && --kw->remaining == 0)
		return;

	// queue it again
	if (!!schedule_delayed_work(&kw->work, msecs_to_jiffies(kw->interval_ms)))
		scope_exit_cancel(__kw);
}

static int kworker_poll_impl(int (*fn)(void *), void *arg, const unsigned int interval_ms,
			const unsigned int max_tries)
{
	if (!fn)
		return -EINVAL;

	struct kworker_poll_ctx *kw = kmalloc(sizeof(*kw), (!preemptible()) ? GFP_ATOMIC : GFP_KERNEL);
	if (!kw)
		return -ENOMEM;

	INIT_DELAYED_WORK(&kw->work, do_kworker_poll);
	kw->fn = fn;
	kw->arg = arg;
	kw->interval_ms = interval_ms;
	kw->remaining = max_tries;

	if (!schedule_delayed_work(&kw->work, msecs_to_jiffies(interval_ms))) {
		kfree(kw);
		return -EBUSY;
	}
	return 0;
}
#define kworker_poll_va(fn, arg, ms, tries, ...)	kworker_poll_impl(fn, arg, ms, tries)
#define kworker_poll(fn, arg, ms, ...)	kworker_poll_va(fn, arg, ms, ##__VA_ARGS__, 0)
#define kworker_delayed(fn, arg, ms)	kworker_poll_impl(fn, arg, ms, 1)
#define kworker_run(fn, arg)		kworker_poll_impl(fn, arg, 0, 1)

#endif // __KSU_H_KERNEL_HELPERS
