// SPDX-License-Identifier: GPL-2.0-only
#include "parse.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_error(struct fgp_parse_result *out, unsigned int line,
		      const char *message)
{
	if (line)
		snprintf(out->error, sizeof(out->error), "line %u: %s", line,
			 message);
	else
		snprintf(out->error, sizeof(out->error), "%s", message);
}

static int parse_app(const char *text, unsigned int *app)
{
	char *end = NULL;
	unsigned long value;

	if (!text[0])
		return -1;
	errno = 0;
	value = strtoul(text, &end, 10);
	if (errno || !end || *end || !fgp_app_valid((unsigned int)value))
		return -1;
	*app = (unsigned int)value;
	return 0;
}

int fgp_parse_text(const char *text, size_t length,
		   struct fgp_parse_result *out)
{
	const char *cursor = text;
	const char *end = text + length;
	unsigned int line_no = 0;
	unsigned int count = 0;

	memset(out, 0, sizeof(*out));

	while (cursor < end) {
		const char *line_end = memchr(cursor, '\n', (size_t)(end - cursor));
		const char *line = cursor;
		size_t line_len;
		char buffer[160];
		char caller_text[32], target_text[32], extra;
		unsigned int caller, target;

		if (!line_end)
			line_end = end;
		cursor = line_end < end ? line_end + 1 : end;
		line_len = (size_t)(line_end - line);
		while (line_len && (line[line_len - 1] == '\r' ||
				    isspace((unsigned char)line[line_len - 1])))
			line_len--;
		while (line_len && isspace((unsigned char)*line)) {
			line++;
			line_len--;
		}
		line_no++;

		if (!line_len || *line == '#')
			continue;
		if (line_len >= sizeof(buffer)) {
			set_error(out, line_no, "line too long");
			return -1;
		}
		memcpy(buffer, line, line_len);
		buffer[line_len] = 0;

		extra = 0;
		if (sscanf(buffer, "%31s %31s %c", caller_text, target_text,
			   &extra) != 2) {
			set_error(out, line_no, "expected: caller target");
			return -1;
		}
		if (parse_app(caller_text, &caller)) {
			set_error(out, line_no, "caller must be 10000..19999");
			return -1;
		}
		if (!strcmp(target_text, "*")) {
			target = FGP_TARGET_WILDCARD;
		} else if (parse_app(target_text, &target)) {
			set_error(out, line_no, "target must be 10000..19999 or *");
			return -1;
		}
		if (target != FGP_TARGET_WILDCARD && caller == target) {
			set_error(out, line_no, "caller and target are equal");
			return -1;
		}
		if (count == FGP_MAX_PAIRS) {
			set_error(out, line_no, "too many rules (max 4096)");
			return -1;
		}
		out->pairs[count].caller = (unsigned short)caller;
		out->pairs[count].target = (unsigned short)target;
		count++;
	}

	{
		unsigned int live, wildcards;
		int err = fgp_rules_validate(out->pairs, count, &live,
					     &wildcards);

		if (err == FGP_MATCH_E_TOO_MANY) {
			set_error(out, 0, "too many rules (max 4096)");
			return -1;
		}
		if (err) {
			set_error(out, 0, "invalid rule set");
			return -1;
		}
		out->count = live;
	}
	return 0;
}

int fgp_parse_file(const char *path, struct fgp_parse_result *out)
{
	FILE *file;
	char *buffer = NULL;
	long size;
	size_t read_size;
	int ret;

	file = fopen(path, "rb");
	if (!file) {
		snprintf(out->error, sizeof(out->error), "cannot open %s: %s",
			 path, strerror(errno));
		return -1;
	}
	if (fseek(file, 0, SEEK_END) || (size = ftell(file)) < 0 ||
	    fseek(file, 0, SEEK_SET)) {
		snprintf(out->error, sizeof(out->error), "cannot size %s", path);
		fclose(file);
		return -1;
	}
	if ((unsigned long)size > 1024u * 1024u) {
		snprintf(out->error, sizeof(out->error), "%s is larger than 1 MiB",
			 path);
		fclose(file);
		return -1;
	}

	buffer = malloc((size_t)size + 1);
	if (!buffer) {
		snprintf(out->error, sizeof(out->error), "out of memory");
		fclose(file);
		return -1;
	}
	read_size = fread(buffer, 1, (size_t)size, file);
	fclose(file);
	if (read_size != (size_t)size) {
		snprintf(out->error, sizeof(out->error), "cannot read %s", path);
		free(buffer);
		return -1;
	}
	buffer[size] = 0;

	ret = fgp_parse_text(buffer, (size_t)size, out);
	free(buffer);
	return ret;
}