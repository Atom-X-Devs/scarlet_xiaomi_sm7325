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
static __always_inline void path_put_deferred(const void *arg) { path_put((void *)arg); }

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

	scope_exit(path_put_deferred, &kpath);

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

	scope_exit(path_put_deferred, &kpath);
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

#endif // __KSU_H_KERNEL_HELPERS
