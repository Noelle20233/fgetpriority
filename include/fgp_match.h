/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Pure rule helpers shared by the kernel module, fgpctl and host tests.
 * No kernel or libc headers here so every side uses the same validation and
 * ordering code.
 */
#ifndef FGP_MATCH_H
#define FGP_MATCH_H

#define FGP_APP_MIN 10000u
#define FGP_APP_MAX 19999u
#define FGP_TARGET_WILDCARD 0xFFFFu
#define FGP_MAX_PAIRS 4096u

struct fgp_pair {
	unsigned short caller;
	unsigned short target;
};

struct fgp_identity {
	unsigned short app;
	unsigned int user;
};

static inline int fgp_app_valid(unsigned int app)
{
	return app >= FGP_APP_MIN && app <= FGP_APP_MAX;
}

/* Android app uids: user * 100000 + app id. Isolated uids do not pass this
 * check and must be mapped to the owning app before they are classified. */
static inline int fgp_identity_from_uid(unsigned int uid,
					struct fgp_identity *out)
{
	unsigned int app = uid % 100000u;

	if (!fgp_app_valid(app))
		return 0;

	out->app = (unsigned short)app;
	out->user = uid / 100000u;
	return 1;
}

static inline int fgp_pair_cmp(const struct fgp_pair *a, unsigned short caller,
			       unsigned short target)
{
	if (a->caller != caller)
		return a->caller < caller ? -1 : 1;
	if (a->target != target)
		return a->target < target ? -1 : 1;
	return 0;
}

static inline int fgp_pair_equal(const struct fgp_pair *a,
				 const struct fgp_pair *b)
{
	return a->caller == b->caller && a->target == b->target;
}

/* Sorted by caller, then target; the wildcard target sorts last. */
static inline unsigned int fgp_rules_sort_unique(struct fgp_pair *pairs,
						 unsigned int count)
{
	unsigned int i, out;

	for (i = 1; i < count; i++) {
		struct fgp_pair key = pairs[i];
		unsigned int j = i;

		while (j > 0 &&
		       fgp_pair_cmp(&pairs[j - 1], key.caller, key.target) > 0) {
			pairs[j] = pairs[j - 1];
			j--;
		}
		pairs[j] = key;
	}

	out = 0;
	for (i = 0; i < count; i++) {
		if (out && fgp_pair_equal(&pairs[i], &pairs[out - 1]))
			continue;
		pairs[out++] = pairs[i];
	}
	return out;
}

/*
 * Validate, sort and deduplicate in place.
 *
 * Returns 0 and sets out_count/out_wildcards, FGP_MATCH_E_TOO_MANY, or
 * FGP_MATCH_E_INVALID. The caller keeps its previous table on any error.
 */
#define FGP_MATCH_OK 0
#define FGP_MATCH_E_TOO_MANY (-1)
#define FGP_MATCH_E_INVALID (-2)

static inline int fgp_rules_validate(struct fgp_pair *pairs,
				     unsigned int count,
				     unsigned int *out_count,
				     unsigned int *out_wildcards)
{
	unsigned int i, wildcards = 0;

	if (count > FGP_MAX_PAIRS)
		return FGP_MATCH_E_TOO_MANY;

	for (i = 0; i < count; i++) {
		if (!fgp_app_valid(pairs[i].caller))
			return FGP_MATCH_E_INVALID;
		if (pairs[i].target == FGP_TARGET_WILDCARD)
			continue;
		if (!fgp_app_valid(pairs[i].target))
			return FGP_MATCH_E_INVALID;
		if (pairs[i].caller == pairs[i].target)
			return FGP_MATCH_E_INVALID;
	}

	count = fgp_rules_sort_unique(pairs, count);
	for (i = 0; i < count; i++)
		if (pairs[i].target == FGP_TARGET_WILDCARD)
			wildcards++;

	*out_count = count;
	*out_wildcards = wildcards;
	return FGP_MATCH_OK;
}

static inline int fgp_rules_find(const struct fgp_pair *pairs,
				 unsigned int count, unsigned short caller,
				 unsigned short target)
{
	unsigned int lo = 0, hi = count;

	while (lo < hi) {
		unsigned int mid = lo + (hi - lo) / 2;
		int cmp = fgp_pair_cmp(&pairs[mid], caller, target);

		if (!cmp)
			return 1;
		if (cmp < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	return 0;
}

static inline int fgp_rules_match(const struct fgp_pair *pairs,
				  unsigned int count, unsigned short caller,
				  unsigned short target)
{
	if (caller == target)
		return 0;
	return fgp_rules_find(pairs, count, caller, target) ||
	       fgp_rules_find(pairs, count, caller, FGP_TARGET_WILDCARD);
}

#endif /* FGP_MATCH_H */