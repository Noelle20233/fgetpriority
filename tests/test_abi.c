// SPDX-License-Identifier: GPL-2.0-only
#include <stdio.h>
#include <sys/ioctl.h>

#include "fgp_ioctl.h"

#define CHECK(cond)                                                          \
	do {                                                                 \
		if (!(cond)) {                                               \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__,         \
				__LINE__, #cond);                             \
			return 1;                                            \
		}                                                            \
	} while (0)

int main(void)
{
	CHECK(sizeof(struct fgp_pair) == 4);
	CHECK(sizeof(struct fgp_set_rules) == 8);
	CHECK(_IOC_SIZE(FGP_IOC_SET_RULES) == sizeof(struct fgp_set_rules));
	CHECK(_IOC_SIZE(FGP_IOC_GET_STATUS) == sizeof(struct fgp_status));
	CHECK(FGP_APP_MIN == 10000u && FGP_APP_MAX == 19999u);
	CHECK(FGP_TARGET_WILDCARD == 0xFFFFu);
	printf("test_abi: ok\n");
	return 0;
}