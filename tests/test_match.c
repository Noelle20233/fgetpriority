// SPDX-License-Identifier: GPL-2.0-only
#include <stdio.h>

#include "fgp_match.h"

static int failures;

#define CHECK(cond)                                                          \
	do {                                                                 \
		if (!(cond)) {                                               \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__,         \
				__LINE__, #cond);                             \
			failures++;                                          \
		}                                                            \
	} while (0)

static void test_identity(void)
{
	struct fgp_identity id;

	CHECK(fgp_identity_from_uid(10123, &id) && id.app == 10123 && id.user == 0);
	CHECK(fgp_identity_from_uid(110123, &id) && id.app == 10123 && id.user == 1);
	CHECK(fgp_identity_from_uid(10000, &id) && id.app == 10000);
	CHECK(fgp_identity_from_uid(19999, &id) && id.app == 19999);
	CHECK(!fgp_identity_from_uid(9999, &id));
	CHECK(!fgp_identity_from_uid(20000, &id));
	CHECK(!fgp_identity_from_uid(90000, &id));
	CHECK(!fgp_identity_from_uid(0, &id));
}

static void test_validate(void)
{
	struct fgp_pair pairs[] = {
		{ 10123, FGP_TARGET_WILDCARD },
		{ 10123, 10124 },
		{ 10123, 10124 },
		{ 10124, 10125 },
		{ 10123, 10124 },
	};
	unsigned int count = 0, wildcards = 0;
	struct fgp_pair bad[] = {
		{ 10123, 10123 },
		{ 9999, 10124 },
		{ 10123, 20000 },
	};

	CHECK(fgp_rules_validate(pairs, 5, &count, &wildcards) == FGP_MATCH_OK);
	CHECK(count == 3);
	CHECK(wildcards == 1);
	CHECK(fgp_rules_match(pairs, count, 10123, 10124));
	CHECK(fgp_rules_match(pairs, count, 10123, 19999));
	CHECK(!fgp_rules_match(pairs, count, 10124, 10123));
	CHECK(!fgp_rules_match(pairs, count, 10125, 10123));
	CHECK(!fgp_rules_match(pairs, count, 10123, 10123));

	CHECK(fgp_rules_validate(bad, 1, &count, &wildcards) ==
	      FGP_MATCH_E_INVALID);
	CHECK(fgp_rules_validate(bad + 1, 1, &count, &wildcards) ==
	      FGP_MATCH_E_INVALID);
	CHECK(fgp_rules_validate(bad + 2, 1, &count, &wildcards) ==
	      FGP_MATCH_E_INVALID);
}

static void test_empty_and_limit(void)
{
	static struct fgp_pair many[FGP_MAX_PAIRS + 1];
	unsigned int count = 99, wildcards = 99;
	unsigned int i;

	CHECK(fgp_rules_validate(many, 0, &count, &wildcards) == FGP_MATCH_OK);
	CHECK(count == 0 && wildcards == 0);
	CHECK(!fgp_rules_match(many, count, 10123, 10124));

	for (i = 0; i < FGP_MAX_PAIRS + 1; i++)
		many[i] = (struct fgp_pair){ 10000, 10001 };
	CHECK(fgp_rules_validate(many, FGP_MAX_PAIRS + 1, &count, &wildcards) ==
	      FGP_MATCH_E_TOO_MANY);
}

int main(void)
{
	test_identity();
	test_validate();
	test_empty_and_limit();
	if (failures) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_match: ok\n");
	return 0;
}