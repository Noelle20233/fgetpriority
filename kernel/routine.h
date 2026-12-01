// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 \xx
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 */

#pragma once

#include "../include/fgp_match.h"

#define MIN_APP_PROCESS_UID      10000
#define MIN_ISOLATED_PROCESS_UID 90000

static const int AID_USER_OFFSET = 100000;

/* (uid_t)-1 is unmappable; unlike an isolated UID, it cannot own tasks. */
#define HIDDEN_PRIORITY_UID (-1)

#ifdef MODULE
static uintptr_t init_ns_ksym_p __read_mostly = 0x0;
static __always_inline struct user_namespace *init_ns_p(void)
{
	return (struct user_namespace *)init_ns_ksym_p;
}
static int resolve_init_user_ns(void)
{ 
	init_ns_ksym_p = (uintptr_t)kallsyms_lookup_name("init_user_ns");
	if (!init_ns_ksym_p)
		return -ENOENT;
	return 0;
}
#else
#define init_ns_p() ({ &init_user_ns; })
static int resolve_init_user_ns(void) { return 0; }
#endif

/*
 * app_zygote children run under a user namespace whose uid 0 maps to the
 * owning app. Keep the original fgp mapping, but only for isolated ids: a
 * work-profile uid already carries its user offset and must keep it.
 */
static __always_inline unsigned int fgp_normalize_isolated(unsigned int uid)
{
	if (unlikely(uid >= MIN_ISOLATED_PROCESS_UID && uid < AID_USER_OFFSET)) {
		struct user_namespace *ns = current_cred()->user_ns;

		if (ns && ns != init_ns_p()) {
			kuid_t host_kuid = make_kuid(ns, 0);

			if (uid_valid(host_kuid)) {
				uid_t mapped = from_kuid(init_ns_p(), host_kuid);

				if (mapped != (uid_t)-1)
					uid = (unsigned int)mapped;
			}
		}
	}
	return uid;
}

/*
 * Called from find_user() (raw branch) and its kprobe (fallback). The caller
 * is the current task; who is the uid the syscall asked about. Only an exact
 * (caller app, target app) or a caller wildcard hides. An empty table hides
 * nothing, and a target in another Android user is never matched.
 */
static __always_inline bool fgp_should_hide(int who)
{
	struct fgp_identity caller, target;
	unsigned int cuid = current_uid().val;
	unsigned int tuid = (unsigned int)who;

	if (unlikely(cuid < MIN_APP_PROCESS_UID))
		return false;

	cuid = fgp_normalize_isolated(cuid);
	tuid = fgp_normalize_isolated(tuid);

	if (!fgp_identity_from_uid(cuid, &caller) ||
	    !fgp_identity_from_uid(tuid, &target))
		return false;

	if (caller.user != target.user || caller.app == target.app)
		return false;

	return fgp_rules_lookup(caller.app, target.app);
}