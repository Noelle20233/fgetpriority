/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef FGPCTL_PARSE_H
#define FGPCTL_PARSE_H

#include <stddef.h>

#include "fgp_match.h"

struct fgp_parse_result {
	unsigned int count;
	struct fgp_pair pairs[FGP_MAX_PAIRS];
	char error[192];
};

/* Both return 0 on success. count == 0 is a valid, explicit empty rule set. */
int fgp_parse_text(const char *text, size_t length,
		   struct fgp_parse_result *out);
int fgp_parse_file(const char *path, struct fgp_parse_result *out);

#endif /* FGPCTL_PARSE_H */