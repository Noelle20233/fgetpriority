// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 \xx
 *
 * Per-(caller, target) rule table, control device and status.
 *
 * Readers only take rcu_read_lock(); writers build a fresh immutable snapshot
 * and publish it with one pointer swap. A failed update never touches the
 * snapshot currently in use.
 */
#pragma once

#include <linux/atomic.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/mutex.h>
#include <linux/overflow.h>
#include <linux/proc_fs.h>
#include <linux/rcupdate.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <generated/utsrelease.h>

#include "../include/fgp_ioctl.h"

struct fgp_rules {
	unsigned int count;
	unsigned int wildcards;
	unsigned int generation;
	struct rcu_head rcu;
	struct fgp_pair pairs[];
};

static struct fgp_rules fgp_empty_rules = {
	.count = 0,
	.wildcards = 0,
	.generation = 0,
};

static struct fgp_rules __rcu *fgp_active_rules = &fgp_empty_rules;
static DEFINE_MUTEX(fgp_rules_lock);
static atomic_t fgp_last_error = ATOMIC_INIT(0);
static unsigned int fgp_generation;
static int fgp_hook_mode = FGP_HOOK_NONE;
static struct proc_dir_entry *fgp_proc_dir;

static inline void fgp_set_hook_mode(int mode)
{
	WRITE_ONCE(fgp_hook_mode, mode);
}

static inline const char *fgp_hook_name(int mode)
{
	switch (mode) {
	case FGP_HOOK_RAW:
		return "raw";
	case FGP_HOOK_KPROBE:
		return "kprobe";
	default:
		return "none";
	}
}

static void fgp_free_rules_rcu(struct rcu_head *head)
{
	struct fgp_rules *rules =
		container_of(head, struct fgp_rules, rcu);

	kfree(rules);
}

/* Called with fgp_rules_lock held; returns the snapshot to free later. */
static struct fgp_rules *fgp_publish_locked(struct fgp_rules *rules)
{
	struct fgp_rules *old;

	rules->generation = ++fgp_generation;
	old = rcu_dereference_protected(fgp_active_rules, 1);
	rcu_assign_pointer(fgp_active_rules, rules);
	return old;
}

static void fgp_publish(struct fgp_rules *rules)
{
	struct fgp_rules *old;

	mutex_lock(&fgp_rules_lock);
	old = fgp_publish_locked(rules);
	mutex_unlock(&fgp_rules_lock);

	if (old != &fgp_empty_rules)
		call_rcu(&old->rcu, fgp_free_rules_rcu);
}

static int fgp_clear_rules(void)
{
	fgp_publish(&fgp_empty_rules);
	atomic_set(&fgp_last_error, 0);
	return 0;
}

/*
 * Replace the live table. pairs[] is sorted in place; on any failure the old
 * snapshot stays live. count == 0 means "hide nothing", not "hide everything".
 */
static int fgp_set_rules(struct fgp_pair *pairs, unsigned int count)
{
	struct fgp_rules *rules;
	unsigned int live_count, wildcards;
	int err;

	if (!count) {
		fgp_clear_rules();
		return 0;
	}

	err = fgp_rules_validate(pairs, count, &live_count, &wildcards);
	if (err == FGP_MATCH_E_TOO_MANY) {
		atomic_set(&fgp_last_error, -E2BIG);
		return -E2BIG;
	}
	if (err) {
		atomic_set(&fgp_last_error, -EINVAL);
		return -EINVAL;
	}

	rules = kzalloc(struct_size(rules, pairs, live_count), GFP_KERNEL);
	if (!rules) {
		atomic_set(&fgp_last_error, -ENOMEM);
		return -ENOMEM;
	}
	rules->count = live_count;
	rules->wildcards = wildcards;
	memcpy(rules->pairs, pairs, live_count * sizeof(rules->pairs[0]));

	fgp_publish(rules);
	atomic_set(&fgp_last_error, 0);
	return 0;
}

static __always_inline int fgp_rules_lookup(unsigned short caller,
					    unsigned short target)
{
	struct fgp_rules *rules;
	int hit = 0;

	rcu_read_lock();
	rules = rcu_dereference(fgp_active_rules);
	if (rules->count)
		hit = fgp_rules_match(rules->pairs, rules->count, caller,
				      target);
	rcu_read_unlock();
	return hit;
}

static void fgp_copy_vermagic(char *dst, unsigned int size)
{
	const char *src = UTS_RELEASE;
	unsigned int i;

	for (i = 0; i + 1 < size && src[i]; i++)
		dst[i] = src[i];
	dst[i] = 0;
}

static void fgp_status_fill(struct fgp_status *status)
{
	struct fgp_rules *rules;

	memset(status, 0, sizeof(*status));
	rcu_read_lock();
	rules = rcu_dereference(fgp_active_rules);
	status->rules = rules->count;
	status->wildcards = rules->wildcards;
	status->generation = rules->generation;
	rcu_read_unlock();

	status->abi = FGP_ABI_VERSION;
	status->hook = READ_ONCE(fgp_hook_mode);
	status->last_error = atomic_read(&fgp_last_error);
	fgp_copy_vermagic(status->vermagic, sizeof(status->vermagic));
}

static int fgp_status_show(struct seq_file *m, void *unused)
{
	struct fgp_status status;

	(void)unused;
	fgp_status_fill(&status);
	seq_printf(m, "abi=%u\n", status.abi);
	seq_printf(m, "hook=%s\n", fgp_hook_name(status.hook));
	seq_printf(m, "rules=%u\n", status.rules);
	seq_printf(m, "wildcards=%u\n", status.wildcards);
	seq_printf(m, "generation=%u\n", status.generation);
	seq_printf(m, "last_error=%d\n", status.last_error);
	seq_printf(m, "vermagic=%s\n", status.vermagic);
	return 0;
}

static long fgp_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	void __user *uarg = (void __user *)arg;

	(void)file;
	switch (cmd) {
	case FGP_IOC_SET_RULES: {
		struct fgp_set_rules header;
		struct fgp_pair *pairs = NULL;
		size_t bytes;
		long ret;

		if (copy_from_user(&header, uarg, sizeof(header)))
			return -EFAULT;
		if (header.version != FGP_ABI_VERSION)
			return -EPROTONOSUPPORT;
		if (header.count > FGP_MAX_PAIRS)
			return -E2BIG;
		if (!header.count)
			return fgp_clear_rules();

		if (check_mul_overflow((size_t)header.count,
				       sizeof(struct fgp_pair), &bytes))
			return -E2BIG;

		pairs = kmalloc(bytes, GFP_KERNEL);
		if (!pairs)
			return -ENOMEM;
		if (copy_from_user(pairs,
				   (const char __user *)uarg + sizeof(header),
				   bytes)) {
			kfree(pairs);
			return -EFAULT;
		}

		ret = fgp_set_rules(pairs, header.count);
		kfree(pairs);
		return ret;
	}
	case FGP_IOC_CLEAR_RULES:
		return fgp_clear_rules();
	case FGP_IOC_GET_STATUS: {
		struct fgp_status status;

		fgp_status_fill(&status);
		if (copy_to_user(uarg, &status, sizeof(status)))
			return -EFAULT;
		return 0;
	}
	default:
		return -ENOTTY;
	}
}

static const struct file_operations fgp_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = fgp_ioctl,
	.compat_ioctl = fgp_ioctl,
};

static struct miscdevice fgp_miscdev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "fgetpriority",
	.fops = &fgp_fops,
	.mode = 0600,
};

static int fgp_rules_init(void)
{
	int ret;

	fgp_proc_dir = proc_mkdir("fgetpriority", NULL);
	if (!fgp_proc_dir)
		return -ENOMEM;
	if (!proc_create_single("status", 0444, fgp_proc_dir,
				fgp_status_show)) {
		proc_remove(fgp_proc_dir);
		fgp_proc_dir = NULL;
		return -ENOMEM;
	}

	ret = misc_register(&fgp_miscdev);
	if (ret) {
		proc_remove(fgp_proc_dir);
		fgp_proc_dir = NULL;
		return ret;
	}
	return 0;
}

static void fgp_rules_exit(void)
{
	misc_deregister(&fgp_miscdev);
	if (fgp_proc_dir) {
		proc_remove(fgp_proc_dir);
		fgp_proc_dir = NULL;
	}
	fgp_clear_rules();
	rcu_barrier();
}