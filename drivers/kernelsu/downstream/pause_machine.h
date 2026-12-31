// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2025, 2026, 2027 \x
/*
 * This file is a downstream extension and NOT affiliated, endorsed by,
 * or maintained by the official KernelSU developers.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#ifndef __H_PAUSE_MACHINE
#define __H_PAUSE_MACHINE

#include <linux/hardirq.h>
#include <linux/kernel.h>
#include <linux/mm.h>
#include <linux/mutex.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/smp.h>
#include <linux/stop_machine.h>
#include <linux/version.h>
#include <linux/vmalloc.h>

/**
 * pause_machine - run master_fn on master CPU then run slave_fn on slave CPUs
 *			after an atomic synchronization barrier
 *
 * @master_fn:	int (*)(void *), executed on master
 * @master_arg:	(void *) argument to master_fn.
 * @slave_fn:	void (*)(void *), optional, executed on slave after master releases barrier
 * @slave_arg:	(void *) argument to slave_fn.
 *
 * Disables CPU hotplug to keep the number of CPUs stable, executes a callback to other
 * online CPUs, and waits for entry confirmation before executing @master_fn.
 *
 * Slave CPUs spin waits at the barrier until master finishes master_fn. at release, it can
 * optionally execute @slave_fn before ret. Whole function waits for all slave CPUs to finish
 * before ret.
 *
 * Usage:
 *	int ret = pause_machine(patch_fn, &patch_args);
 *	int ret = pause_machine(patch_fn, &patch_args, sync_fn, &sync_args);
 *
 * NOTES:
 * 	- brittle code.
 *	- do not mistake this for stop_machine, this has way weaker guarantees.
 *	- master is preemptible and irqs are still enabled. caller's responsibility on what to do.
 *	- slave is not preemptible, inside callback (stop_one_cpu_nowait), slave_fn should NOT sleep.
 * 	- If only one CPU is online, @master_fn is executed directly without dispatching slave callbacks.
 *
 * Usecase:
 *	- exclusive execution but sleepable+interruptible (alloc, pagefaults, whatever, j-j-just be fast :p)
 *	- implicit single cpu-pinning (no other cpu to migrate to, slaves are spinning and !preemptible)
 *
 * Changelog:
 *	- move out synchronization stuff dedicatedly (261214)
 *	- IPI (smp_call_function) -> migration (stop_one_cpu_nowait) (261228)
 *	- ^ fixes deadlocks with spinlocks (spinlock held by interruptible slave issue)
 *
 * stop_machine at home:
 */
static DEFINE_MUTEX(pause_machine_mutex);
static constexpr int sync_spin = 0;
static constexpr int sync_free = 1;

struct pause_machine_ctx { 
	void (*slave_fn)(void *);
	void *slave_arg;
	int entered;
	int release;
	int remaining;
};

static int smp_hold_slaves(void *data)
{
	// No scheduling. Just spin.
	// No thoughts. Head empty.
	struct pause_machine_ctx *ctx = data;

	__atomic_fetch_add(&ctx->entered, 1, __ATOMIC_RELEASE);
	while (__atomic_load_n(&ctx->release, __ATOMIC_ACQUIRE) == sync_spin)
		cpu_relax();

	// pr_info("%s: comm: %s pid: %d \n", __func__, current->comm, current->pid);
	if (ctx->slave_fn)
		ctx->slave_fn(ctx->slave_arg);

	__atomic_fetch_sub(&ctx->remaining, 1, __ATOMIC_RELEASE);
	return 0;
}

static int pause_machine(int (*master_fn)(void *), void *master_arg, void (*slave_fn)(void *), void *slave_arg)
{
	might_sleep();
	lock_guard(mutex, &pause_machine_mutex);

	cpu_hotplug_disable();
	barrier();
	int other_cpus = num_online_cpus() - 1;
	if (other_cpus <= 0)
		other_cpus = 0;

	// single core?
	if (!other_cpus) {
		cpu_hotplug_enable();
		return master_fn(master_arg);
	}

	struct pause_machine_ctx ctx;
	ctx.slave_fn = slave_fn;
	ctx.slave_arg = slave_arg;
	ctx.entered = 0;
	ctx.release = sync_spin;
	ctx.remaining = other_cpus;

	// nr_cpu_ids is to handle the state where cpus are disabled before us
	struct cpu_stop_work *work = kcalloc(nr_cpu_ids, sizeof(*work), GFP_KERNEL);
	if (!work) {
		cpu_hotplug_enable();
		return -ENOMEM;
	}

	// we'd be implicitly pinned.
	preempt_disable();
	unsigned int master_cpu = smp_processor_id();
	unsigned int cpu;
	for_each_online_cpu(cpu) {
		if (cpu == master_cpu)
			continue;
		stop_one_cpu_nowait(cpu, smp_hold_slaves, &ctx, &work[cpu]);
	}

	while (__atomic_load_n(&ctx.entered, __ATOMIC_ACQUIRE) != other_cpus)
		cpu_relax();

	preempt_enable();
	int result = master_fn(master_arg);

	__atomic_store_n(&ctx.release, sync_free, __ATOMIC_RELEASE);
	while (__atomic_load_n(&ctx.remaining, __ATOMIC_ACQUIRE) > 0)
		cpu_relax();

	kfree(work);
	cpu_hotplug_enable();
	return result;
}
#define pause_machine_va(fn1, arg1, fn2, arg2, ...)	pause_machine(fn1, arg1, fn2, arg2)
#define pause_machine(fn1, arg1, ...)	pause_machine_va(fn1, arg1, ##__VA_ARGS__, nullptr, nullptr)

#endif // __H_PAUSE_MACHINE
