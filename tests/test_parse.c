// SPDX-License-Identifier: GPL-2.0-only
#include <stdio.h>
#include <string.h>

#include "parse.h"

static int failures;

#define CHECK(cond)                                                          \
	do {                                                                 \
		if (!(cond)) {                                               \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__,         \
				__LINE__, #cond);                             \
			failures++;                                          \
		}                                                            \
	} while (0)

static int parse(const char *text, struct fgp_parse_result *out)
{
	return fgp_parse_text(text, strlen(text), out);
}

static void test_empty(void)
{
	static struct fgp_parse_result out;

	CHECK(parse("", &out) == 0 && out.count == 0);
	CHECK(parse("\n\n# comment\n  \n", &out) == 0 && out.count == 0);
}

static void test_pairs(void)
{
	static struct fgp_parse_result out;

	CHECK(parse("10123 10124\n10123 10124\n10125 *\n", &out) == 0);
	CHECK(out.count == 2);
	CHECK(out.pairs[0].caller == 10123 && out.pairs[0].target == 10124);
	CHECK(out.pairs[1].caller == 10125 &&
	      out.pairs[1].target == FGP_TARGET_WILDCARD);
}

static void test_invalid(void)
{
	static struct fgp_parse_result out;

	CHECK(parse("9999 10124\n", &out) != 0);
	CHECK(parse("10123 9999\n", &out) != 0);
	CHECK(parse("10123 10123\n", &out) != 0);
	CHECK(parse("10123\n", &out) != 0);
	CHECK(parse("10123 10124 extra\n", &out) != 0);
	CHECK(parse("abc 10124\n", &out) != 0);
	CHECK(parse("10123 ?\n", &out) != 0);
}

int main(void)
{
	test_empty();
	test_pairs();
	test_invalid();
	if (failures) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_parse: ok\n");
	return 0;
}