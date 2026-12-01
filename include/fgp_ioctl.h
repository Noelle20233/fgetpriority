/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Kernel <-> fgpctl ABI. Keep this file free of libc and kernel-private types:
 * both sides include it directly.
 */
#ifndef FGP_IOCTL_H
#define FGP_IOCTL_H

#include "fgp_match.h"

#ifdef __KERNEL__
#include <linux/ioctl.h>
#else
#include <sys/ioctl.h>
#endif

#define FGP_ABI_VERSION 1u
#define FGP_IOC_MAGIC 0xF7

#define FGP_HOOK_NONE 0u
#define FGP_HOOK_RAW 1u
#define FGP_HOOK_KPROBE 2u

#define FGP_STATUS_VERMAGIC_LEN 64u

/*
 * ioctl argument for FGP_IOC_SET_RULES. The userspace buffer is:
 *
 *   struct fgp_set_rules header;
 *   struct fgp_pair pairs[header.count];
 *
 * Keeping only the header in the ioctl command keeps _IOW's size field small,
 * while the pair array follows at the same user pointer.
 */
struct fgp_set_rules {
	unsigned int version;
	unsigned int count;
	struct fgp_pair pairs[];
};

struct fgp_status {
	unsigned int abi;
	unsigned int hook;
	unsigned int rules;
	unsigned int wildcards;
	unsigned int generation;
	int last_error;
	unsigned int flags;
	char vermagic[FGP_STATUS_VERMAGIC_LEN];
};

#define FGP_IOC_SET_RULES _IOW(FGP_IOC_MAGIC, 1, struct fgp_set_rules)
#define FGP_IOC_CLEAR_RULES _IO(FGP_IOC_MAGIC, 2)
#define FGP_IOC_GET_STATUS _IOR(FGP_IOC_MAGIC, 3, struct fgp_status)

#endif /* FGP_IOCTL_H */