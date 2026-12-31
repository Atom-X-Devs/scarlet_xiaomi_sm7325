// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2024-2027 \x
/*
 * This file is a downstream extension and NOT affiliated, endorsed by,
 * or maintained by the official KernelSU developers.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#ifndef __KSU_H_KERNEL_INCLUDES
#define __KSU_H_KERNEL_INCLUDES

// gcc -std=gnu23 -dM -E -x c /dev/null
// NOTE: gcc14 uses 202000L on -std=gnu23
#if (defined(__clang__) && defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L) || \
	(!defined(__clang__) && (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202000L))
#define COMPILER_HAS_C23
#endif

#ifdef COMPILER_HAS_C23
#define bool  __pre_C23_bool
#define false __pre_C23_false
#define true  __pre_C23_true
#include <linux/types.h>
#include <linux/stddef.h>
#undef false
#undef true
#undef bool
#endif // COMPILER_HAS_C23

// common
#include <asm/current.h>
#include <asm/syscall.h>
#include <crypto/hash.h>
#include <generated/compile.h>
#include <generated/utsrelease.h>
#include <linux/aio.h>
#include <linux/anon_inodes.h>
#include <linux/atomic.h>
#include <linux/binfmts.h>
#include <linux/bitmap.h>
#include <linux/cache.h>
#include <linux/capability.h>
#include <linux/compat.h>
#include <linux/compiler.h>
#include <linux/cpu.h>
#include <linux/cpumask.h>
#include <linux/cred.h>
#include <linux/dcache.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/errno.h>
#include <linux/export.h>
#include <linux/fdtable.h>
#include <linux/file.h>
#include <linux/filter.h>
#include <linux/fs.h>
#include <linux/fs_struct.h>
#include <linux/gfp.h>
#include <linux/hardirq.h>
#include <linux/init.h>
#include <linux/init_task.h>
#include <linux/input.h>
#include <linux/ioctl.h>
#include <linux/jump_label.h>
#include <linux/kallsyms.h>
#include <linux/kernel.h>
#include <linux/key.h>
#include <linux/kobject.h>
#include <linux/kref.h>
#include <linux/kthread.h>
#include <linux/limits.h>
#include <linux/linkage.h>
#include <linux/list.h>
#include <linux/lockdep.h>
#include <linux/lsm_audit.h>
#include <linux/memory.h>
#include <linux/mm.h>
#include <linux/mman.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/mount.h>
#include <linux/mutex.h>
#include <linux/namei.h>
#include <linux/nsproxy.h>
#include <linux/path.h>
#include <linux/percpu.h>
#include <linux/pid.h>
#include <linux/poll.h>
#include <linux/prctl.h>
#include <linux/printk.h>
#include <linux/ptrace.h>
#include <linux/ratelimit.h>
#include <linux/rculist.h>
#include <linux/rcupdate.h>
#include <linux/rwsem.h>
#include <linux/sched.h>
#include <linux/seccomp.h>
#include <linux/security.h>
#include <linux/seq_file.h>
#include <linux/shmem_fs.h>
#include <linux/slab.h>
#include <linux/stddef.h>
#include <linux/stop_machine.h>
#include <linux/string.h>
#include <linux/stringify.h>
#include <linux/syscalls.h>
#include <linux/thread_info.h>
#include <linux/types.h>
#include <linux/uaccess.h>
#include <linux/uidgid.h>
#include <linux/uio.h>
#include <linux/utsname.h>
#include <linux/version.h>
#include <linux/vmalloc.h>

// versioned / conditional

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
#include <linux/hex.h>
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 10, 0)
#include <linux/proc_ns.h>
#else
#include <linux/proc_fs.h>
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 7, 0)
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 0, 0)
#include <uapi/linux/mount.h>
#else
#include <uapi/linux/fs.h>
#endif
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 4, 0)
#include <linux/input-event-codes.h>
#elif LINUX_VERSION_CODE >= KERNEL_VERSION(3, 7, 0)
#include <uapi/linux/input.h>
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 11, 0)
#include <crypto/sha2.h>
#else
#include <crypto/sha.h>
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 18, 0)
#include <linux/overflow.h>
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 14, 0)
#include <linux/compiler_types.h>
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 12, 0)
#include <linux/eventpoll.h>
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 11, 0)
#include <linux/sched/task_stack.h>
#include <uapi/linux/sched/types.h>
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 10, 0)
#include <linux/sched/signal.h>
#include <linux/sched/task.h>
#include <linux/sched/user.h>
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0)
#include <linux/hashtable.h>
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0)
#include <linux/task_work.h>
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 2, 0)
#include <linux/lsm_hooks.h>
#endif

#ifdef CONFIG_KPROBES
#include <linux/kprobes.h>
#endif

#ifndef __ro_after_init
#define __ro_after_init
#endif

#ifndef __nocfi
#define __nocfi
#endif

#ifndef __has_builtin
#define __has_builtin(x) (0)
#endif

#ifndef __has_feature
#define __has_feature(x) (0)
#endif

#ifndef __has_c_attribute
#define __has_c_attribute(x) (0)
#endif

#ifndef __has_include
#define __has_include(x) (0)
#endif

#ifndef __has_extension
#define __has_extension(x) (0)
#endif

#ifndef __has_attribute
#define __has_attribute(x) (0)
#endif

/**
 * Linux kernel restricts C99 restrict
 * however we can use builtin's restrict
 */
#define restrict __restrict

/**
 * partially emulate-able C23 features, should be fine on GNU11 compilers
 *
 * Limitations:
 *	- do NOT use nullptr_t on _Generic overloading, it will fuck up on C11
 *	- do NOT use constexpr as array size on C11, it will likely become a VLA
 */
#if !defined(COMPILER_HAS_C23)
#define nullptr ((void *)0)
typedef typeof(nullptr) nullptr_t;
#define constexpr const
#define auto __auto_type
#define alignas _Alignas
#define alignof _Alignof
#endif // COMPILER_HAS_C23

// NOTE: clang < 19 has issues on constexpr even with -std=gnu23
#if defined (COMPILER_HAS_C23) && defined(__clang__) && (__clang_major__ < 19)
#define constexpr const
#endif

/**
 * typeof_unqual requires C23, we import kernel's typeof_unqual for !C23
 * https://elixir.bootlin.com/linux/v7.3-rc4/source/include/linux/compiler_types.h#L616
 */
#if !defined(COMPILER_HAS_C23)
#define __scalar_type_to_expr_cases(type)	\
	unsigned type:	(unsigned type)0,	\
	signed type:	(signed type)0

#define typeof_unqual(x) typeof(				\
	_Generic((x),						\
		char:	(char)0,				\
		__scalar_type_to_expr_cases(char),		\
		__scalar_type_to_expr_cases(short),		\
		__scalar_type_to_expr_cases(int),		\
		__scalar_type_to_expr_cases(long),		\
		__scalar_type_to_expr_cases(long long),		\
		default: (x)))
#endif

/**
 * static_assert is C23
 * this has an alternative available on C11 capable compilers.
 * ref: https://elixir.bootlin.com/linux/v5.1/source/include/linux/build_bug.h
 *
 * static_assert(condition); - condition becomes the comment
 * static_assert(condition, "comment");
 */
#if !defined(COMPILER_HAS_C23) && !defined(static_assert)
#define __static_assert(expr, msg, ...) _Static_assert(expr, msg)
#define static_assert(expr, ...) __static_assert(expr, ##__VA_ARGS__, #expr)
#endif
#if defined(COMPILER_HAS_C23) && defined(static_assert) // undef kernel's static_assert
#undef static_assert
#endif

/**
 * nodiscard is C23, we can fallback to __must_check
 */
#if __has_c_attribute(nodiscard)
#define nodiscard [[nodiscard]]
#else
#define nodiscard __attribute__((__warn_unused_result__))
#endif

/**
 * old compilers does NOT know fallthrough, this is GNU/C23
 * however we can use a comment and it silences it (implicit fallthrough)
 * ref: https://elixir.bootlin.com/linux/v7.2.2/source/include/linux/compiler_attributes.h#L216
 */
#ifndef fallthrough
#if __has_c_attribute(fallthrough)
#define fallthrough [[fallthrough]]
#elif __has_attribute(__fallthrough__) || defined(__clang__)
#define fallthrough __attribute__((__fallthrough__))
#else
#define fallthrough do { } while (0) /* fallthrough */
#endif
#endif

/**
 * C2y's countof
 * - this is literally like kernel's ARRAY_SIZE
 */
#if __has_feature(c_countof) || __has_extension(c_countof)
#define countof(a) _Countof(a)
#else
#define countof(a) ARRAY_SIZE(a)
#endif

/**
 * we do NOT have memset_explicit on the linux kernel
 *
 * from: OPENSSL_cleanse, volatile function pointer prevents memset optimization
 * https://github.com/openssl/openssl/blob/master/crypto/mem_clr.c
 */
static __nocfi __always_inline void *memset_explicit(void *s, int c, size_t count)
{
	static typeof(memset) *volatile memset_fnptr = memset;
	return memset_fnptr(s, c, count);
}

/**
 * expr assumptions for micro-optimizations
 */
#if defined(__clang__)
#define assume(expr) __builtin_assume(expr)
#else
#define assume(expr) do {			\
	if (unlikely(!(expr)))			\
		__builtin_unreachable();	\
} while (0)
#endif

/**
 * *ptr + sizeof(*ptr) assumptions for micro-optimizations
 */
#if defined(__clang__) && __has_builtin(__builtin_assume_dereferenceable)
#define assume_dereferenceable(ptr, size) __builtin_assume_dereferenceable(ptr, size)
#else
#define assume_dereferenceable(ptr, size) do { } while (0)
#endif

/**
 * restriction assumptions for micro-optimizations
 */
#if defined(__clang__) && __has_builtin(__builtin_assume_separate_storage)
#define assume_restricted(ptr1, ptr2) __builtin_assume_separate_storage(ptr1, ptr2)
#else
#define assume_restricted(ptr1, ptr2) do { } while (0)
#endif

/**
 * __overloaded
 * - not a thing, just communicates intent, for annotation purposes
 */
#define __overloaded

/**
 * __overloadable
 * now this is an actual thing, however, Clang only.
 * this enables Cpp-like fn overloading (same fn names, compiler resolved)
 * so you also get Cpp symbol mangling, c++filt is your friend.
 * no gcc equivalent.
 */
#if defined(__clang__)
#define __overloadable	__attribute__((overloadable))
#else
#define __overloadable
#endif

/**
 * __notail
 * disable compiler optimizations folding function calls to tail calls.
 * mostly useful for recursive functions and such where we want to preserve
 * the call (which opens a new stack frame) rather than a goto loop.
 */
#if defined(__clang__)
#define __notail	__attribute__((disable_tail_calls))
#else
#define __notail	__attribute__((optimize("no-optimize-sibling-calls")))
#endif

/**
 * uint128_t / int128_t
 *
 * - nonstandard, this exists as an extension on gcc and clang
 * - can be used with atomics on arm64 via ldxp+stxp or LSE / LSE2, no neon entry required.
 */
#if defined(CONFIG_64BIT) && defined(__SIZEOF_INT128__) && (__SIZEOF_INT128__ == 16)
#define COMPILER_HAS_INT128
typedef __int128 int128_t;
typedef unsigned __int128 uint128_t;
#define make128const(hi,lo) ((((int128_t)hi << 64) | lo))
#endif

/**
 * string_array("str1", ...)
 * - returns a terminated string array
 */
#define string_array(...) ((const char *[]){ __VA_ARGS__, nullptr })

/**
 * __may_alias to workaround "optimizations" even on -fno-strict-aliasing
 */
#define __may_alias __attribute__((__may_alias__))

/**
 * reinterpret
 * - fancier unqual'd casting with __may_alias
 * - original idea from muffindrake, #c @ libera
 *
 * reinterpret_as(type_t, var)
 * - type-punning for normal stuff, variables
 *
 * reinterpret_fptr(fn_src, fptr)
 * - reinterpret fptr as fn_src, calls fptr, function pointer indirect calls
 *
 * reinterpret_func(fn_src, func)
 * - reinterpret func as fn_src, calls func, functions known at comptime, direct calls
 *
 * This is not undefined behavior. This is a negotiation with the compiler.
 */
#define reinterpret_as(__type_t, _var)	(*(__type_t __may_alias *)(void __may_alias *)&(_var))
#define reinterpret_fptr(fn_src, fptr)	reinterpret_as(typeof(fn_src) *, (fptr))
#define reinterpret_func(fn_src, func)	((typeof(fn_src) __may_alias *)(void __may_alias *)(func))

/**
 * __attribute__((__cleanup__(fn)))
 * RAII at home. Do NOT tell C++ people about this.
 *
 * NOTE: passes address of variable attributed to fn()
 */
#ifndef __cleanup
#define __cleanup(fn) __attribute__((__cleanup__(fn)))
#endif

// dummy variable generator
#define __rnd_concat2(a, b)	a##b
#define __rnd_concat(a, b)	__rnd_concat2(a, b)
#define __rnd_dummy_var		__rnd_concat(__dummy_var_, __COUNTER__)

/**
 * guarded/scoped resources
 *
 * however we are NOT gonna import the whole CLASS family
 * so every guarded resource we plan to use will have to be handled here manually.
 */
// scoped allocations and basic stack offload.
static __always_inline void kfree_byref(void *buf) { kfree(*(void **)buf); }
#define __scoped_kmalloc(size, flags)	__cleanup(kfree_byref) = kmalloc(size, flags)
#define __offstack(size)		__scoped_kmalloc(size, GFP_KERNEL | __GFP_NOFAIL)
#define __zoffstack(size)		__scoped_kmalloc(size, GFP_KERNEL | __GFP_NOFAIL | __GFP_ZERO)

/**
 * scope_exit
 * - akin to https://en.cppreference.com/cpp/experimental/scope_exit
 *
 * scope_exit(destructor, resource);
 * scope_exit(destructor, resource, identifier);
 * - calls destructor(resource); at scope exit
 * - mark resource for destruction on scope end
 *
 * scope_cancel(identifier);
 * - cancel resource destruction
 *
 * Usage:
 * {	...
 *	void *memory = kmalloc(size, GFP_KERNEL | __GFP_NOFAIL);
 *      scope_exit(kfree, memory);
 *	...
 * } // kfree(memory) is called here
 *
 * DEFINE_SCOPE_EXIT(nickname, arg_type, fn_name)
 * DEFINE_SCOPE_EXIT(fn_name, arg_type), fn_name becomes nickname
 * - destructor can be created this way
 * - kfree below is an example done for you.
 *
 * - no classes were harmed in the making of this.
 */
#define DEFINE_SCOPE_EXIT_IMPL(name, type_t, fn)\
typedef type_t __se_type_##name;		\
static __always_inline				\
void __se_run_##name(type_t *ref)		\
{						\
	if (*ref)				\
		fn(*ref);			\
}
#define DEFINE_SCOPE_EXIT_VA(name, type, fn, ...) DEFINE_SCOPE_EXIT_IMPL(name, type, fn)
#define DEFINE_SCOPE_EXIT(name, type, ...)	DEFINE_SCOPE_EXIT_VA(name, type, ##__VA_ARGS__, name)
DEFINE_SCOPE_EXIT(kfree, void *);

#define scope_exit_impl(name, res, __id)	__se_type_##name __id __cleanup(__se_run_##name) = (res)
#define scope_exit_va(name, res, id, ...)	scope_exit_impl(name, res, id)
#define scope_exit(name, res, ...)		scope_exit_va(name, res, ##__VA_ARGS__, __rnd_dummy_var)
#define scope_exit_cancel(id)			((id) = nullptr)

/**
 * lock_guard / lock_scope 
 * - for scoping locks.
 * - something like guard(_name) on linux kernel
 * - OR https://en.cppreference.com/cpp/thread/lock_guard
 *
 * Usage:
 * lock_scope(mutex, &my_mutex) {
 * 	critical_stuff;
 * }
 * - scope is locked
 *
 * int func(void *p) {
 * 	lock_guard(mutex, &my_mutex);
 * 	critical_stuff;
 *	return p;
 * }
 * - whole function is locked
 *
 * - mutex added below
 */
#define DEFINE_SCOPED_LOCK(name, lock_t, lock_fn, unlock_fn)	\
typedef lock_t __sl_type_##name;				\
static __always_inline						\
void __sl_unlock_##name(__sl_type_##name *ref)			\
{								\
	if (*ref)						\
		unlock_fn(*ref);				\
}								\
static __always_inline						\
__sl_type_##name __sl_lock_##name(__sl_type_##name lock)	\
{								\
	lock_fn(lock);						\
	return lock;	/* return lock for for __cleanup */	\
}
#define lock_scope_impl(name, ptr, __lock, __cond)	\
	for (__sl_type_##name __lock __cleanup(__sl_unlock_##name) = __sl_lock_##name(ptr),	\
		__cond = (__sl_type_##name)1; __cond; __cond = nullptr)
#define lock_guard_impl(name, ptr, __id)		\
	__sl_type_##name __id __cleanup(__sl_unlock_##name) = __sl_lock_##name(ptr)

// DEFINE_SCOPED_LOCK(spinlock, spinlock_t *, spin_lock, spin_unlock);
DEFINE_SCOPED_LOCK(mutex, struct mutex *, mutex_lock, mutex_unlock);
#define lock_scope(name, ptr)	lock_scope_impl(name, ptr, __rnd_dummy_var, __rnd_dummy_var)
#define lock_guard(name, ptr)	lock_guard_impl(name, ptr, __rnd_dummy_var)

/**
 * scope_once
 * - literally just for scoping
 */
#define scope_once_impl(var)	for (int var = 1; !!var; var = 0)
#define scope_once()		scope_once_impl(__rnd_dummy_var)

/**
 * memcmp_inline / memcpy_inline / memset_inline
 *
 * - guaranteed inline builtin routines
 * - https://github.com/llvm/llvm-project/blob/main/libc/docs/dev/builtin_compatibility.md
 * - fallback to builtin + assert for constexpr sizes
 *
 * NOTE:
 * 	- IR generation tends to fail on older clang, we lock this to 17+
 */
#if __has_builtin(__builtin_memcmp_inline) && defined(__clang__) && (__clang_major__ >= 17)
#define memcmp_inline	__builtin_memcmp_inline
#else
#define memcmp_inline(cs, ct, count) ({			\
	static_assert(__builtin_constant_p(count));	\
	__builtin_memcmp((cs), (ct), (count));		\
})
#endif

#if __has_builtin(__builtin_memcpy_inline) && defined(__clang__) && (__clang_major__ >= 17)
#define memcpy_inline	__builtin_memcpy_inline
#else
#define memcpy_inline(to, from, sz) ({			\
	static_assert(__builtin_constant_p(sz));	\
	__builtin_memcpy((to), (from), (sz));		\
})
#endif

#if __has_builtin(__builtin_memset_inline) && defined(__clang__) && (__clang_major__ >= 17)
#define memset_inline	__builtin_memset_inline
#else
#define memset_inline(dst, val, sz) ({			\
	static_assert(__builtin_constant_p(sz));	\
	__builtin_memset((dst), (val), (sz));		\
})
#endif

/**
 * replace common mem/str functions with builtins
 * so legacy kernels get better inlining and optimized routines (with newer compielrs)
 * a lot of people rice their flags (mcpu/march), this'll be a good reward for them.
 * minimum that people use is gcc 4.9 for 3.x kernels, so these are fineee
 * https://github.com/gcc-mirror/gcc/blob/releases/gcc-4.9/gcc/builtins.def#L562
 */
#if !defined(CONFIG_KSU_DEBUG)
#define memchr		__builtin_memchr
#define memcmp		__builtin_memcmp
#define memcpy		__builtin_memcpy
#define memmove		__builtin_memmove
//#define memset		__builtin_memset
#define strcasecmp	__builtin_strcasecmp
#define strcat		__builtin_strcat
#define strchr		__builtin_strchr
#define strcmp		__builtin_strcmp
#define strcpy		__builtin_strcpy
#define strcspn		__builtin_strcspn
#define strlen		__builtin_strlen
#define strncasecmp	__builtin_strncasecmp
#define strncat		__builtin_strncat
#define strncmp		__builtin_strncmp
#define strpbrk		__builtin_strpbrk
#define strrchr		__builtin_strrchr
#define strspn		__builtin_strspn
#define strstr		__builtin_strstr
#endif // !CONFIG_KSU_DEBUG

/**
 * no-op all dmesg/printk logging messages
 * option offerred to shut up KernelSU's logging.
 */
#if defined(CONFIG_KSU_NOPRINTK) && !defined(CONFIG_KSU_DEBUG)
#define pr_emerg(...)		do { } while (0)
#define pr_alert(...)		do { } while (0)
#define pr_crit(f...)		do { } while (0)
#define pr_err(...)		do { } while (0)
#define pr_warn(...)		do { } while (0)
#define pr_notice(...)		do { } while (0)
#define pr_info(...)		do { } while (0)
#define pr_debug(...)		do { } while (0)
#define pr_devel(...)		do { } while (0)
#define printk(...)		do { } while (0)
#define printk_ratelimited(...)	do { } while (0)
#endif // CONFIG_KSU_NOPRINTK && !CONFIG_KSU_DEBUG

/**
 * disallow usage of old string functions removed on newer linux kernels
 * - k7.2 deprecated strncpy, torvalds/linux 079a028
 * - k6.8 deprecated strlcpy, torvalds/linux d262700
 */
#define strncpy(...) static_assert(1 == 0, "strncpy has been deprecated, please use strscpy instead")
#define strlcpy(...) static_assert(1 == 0, "strlcpy has been deprecated, please use strscpy instead")

/**
 * workaround for gcc 4.9 with -std=gnu11 enabled
 * - error: initializer element is not constant
 *
 * we just remove (spinlock_t/raw_spinlock_t) cast
 */
#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 10, 0) && !defined(__clang__) && defined(__GNUC__) && (__GNUC__ < 5)

#undef __SPIN_LOCK_UNLOCKED
#define __SPIN_LOCK_UNLOCKED(lockname) __SPIN_LOCK_INITIALIZER(lockname)

#undef __RAW_SPIN_LOCK_UNLOCKED
#define __RAW_SPIN_LOCK_UNLOCKED(lockname) __RAW_SPIN_LOCK_INITIALIZER(lockname)

// re-type so it can expand
#undef raw_spin_lock_init
#define raw_spin_lock_init(lock) do { *(lock) = (typeof(*(lock))) __RAW_SPIN_LOCK_UNLOCKED(lock); } while (0)

#endif

/**
 * enforce minimum compiler version
 * if youre reading this: go and update your compiler
 * gcc 4.9 / 5.1 should have no problems on 3.x kernels 
 * go here: https://developer.arm.com/Downloads/-/Legacy%20Linaro%20GNU%20Toolchains
 *
 * NOTE: no need to actually enforce clang, minimum clang for gnu11 with _Generic is 3.1
 */
#if !defined(__clang__) && defined(__GNUC__) && ((__GNUC__ < 4) || (__GNUC__ == 4 && __GNUC_MINOR__ < 9))
static_assert(1 == 0, "This codebase requires GCC 4.9 or newer.");
#endif

#endif // __KSU_H_KERNEL_INCLUDES
