// SPDX-License-Identifier: GPL-2.0-only
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "fgp_ioctl.h"
#include "parse.h"

#define DEFAULT_DEVICE "/dev/fgetpriority"

static void usage(const char *argv0)
{
	fprintf(stderr,
		"usage:\n"
		"  %s --load <file> [--device PATH]\n"
		"  %s --clear [--device PATH]\n"
		"  %s --status [--device PATH]\n"
		"  %s --check <file>\n",
		argv0, argv0, argv0, argv0);
}

static const char *hook_name(unsigned int hook)
{
	switch (hook) {
	case FGP_HOOK_RAW:
		return "raw";
	case FGP_HOOK_KPROBE:
		return "kprobe";
	default:
		return "none";
	}
}

static int device_status(int fd, struct fgp_status *status)
{
	memset(status, 0, sizeof(*status));
	if (ioctl(fd, FGP_IOC_GET_STATUS, status) < 0) {
		fprintf(stderr, "FGP_IOC_GET_STATUS: %s\n", strerror(errno));
		return -1;
	}
	printf("{\"ok\":true,\"abi\":%u,\"hook\":\"%s\",\"rules\":%u,"
	       "\"wildcards\":%u,\"generation\":%u,\"last_error\":%d,"
	       "\"vermagic\":\"%s\"}\n",
	       status->abi, hook_name(status->hook), status->rules,
	       status->wildcards, status->generation, status->last_error,
	       status->vermagic);
	return 0;
}

static int open_device(const char *device)
{
	int fd = open(device, O_RDWR | O_CLOEXEC);

	if (fd < 0)
		fprintf(stderr, "open %s: %s\n", device, strerror(errno));
	return fd;
}

static int cmd_load(const char *device, const char *path)
{
	struct fgp_parse_result *parsed;
	struct fgp_set_rules *blob;
	size_t bytes;
	int fd, ret = 1;

	parsed = calloc(1, sizeof(*parsed));
	if (!parsed) {
		fprintf(stderr, "out of memory\n");
		return 1;
	}
	if (fgp_parse_file(path, parsed)) {
		fprintf(stderr, "%s\n", parsed->error);
		free(parsed);
		return 2;
	}

	fd = open_device(device);
	if (fd < 0) {
		free(parsed);
		return 3;
	}

	if (!parsed->count) {
		if (ioctl(fd, FGP_IOC_CLEAR_RULES) < 0) {
			fprintf(stderr, "FGP_IOC_CLEAR_RULES: %s\n",
				strerror(errno));
			close(fd);
			free(parsed);
			return 4;
		}
	} else {
		bytes = sizeof(*blob) +
			(size_t)parsed->count * sizeof(struct fgp_pair);
		blob = calloc(1, bytes);
		if (!blob) {
			fprintf(stderr, "out of memory\n");
			close(fd);
			free(parsed);
			return 1;
		}
		blob->version = FGP_ABI_VERSION;
		blob->count = parsed->count;
		memcpy(blob->pairs, parsed->pairs,
		       (size_t)parsed->count * sizeof(struct fgp_pair));
		if (ioctl(fd, FGP_IOC_SET_RULES, blob) < 0) {
			fprintf(stderr, "FGP_IOC_SET_RULES: %s\n",
				strerror(errno));
			free(blob);
			close(fd);
			free(parsed);
			return 4;
		}
		free(blob);
	}

	{
		struct fgp_status status;

		if (device_status(fd, &status))
			ret = 5;
		else
			ret = 0;
	}
	close(fd);
	free(parsed);
	return ret;
}

static int cmd_clear(const char *device)
{
	int fd = open_device(device);
	int ret;

	if (fd < 0)
		return 3;
	if (ioctl(fd, FGP_IOC_CLEAR_RULES) < 0) {
		fprintf(stderr, "FGP_IOC_CLEAR_RULES: %s\n", strerror(errno));
		close(fd);
		return 4;
	}
	{
		struct fgp_status status;

		ret = device_status(fd, &status) ? 5 : 0;
	}
	close(fd);
	return ret;
}

static int cmd_status(const char *device)
{
	struct fgp_status status;
	int fd = open_device(device);
	int ret;

	if (fd < 0)
		return 3;
	ret = device_status(fd, &status) ? 5 : 0;
	close(fd);
	return ret;
}

static int cmd_check(const char *path)
{
	struct fgp_parse_result *parsed = calloc(1, sizeof(*parsed));
	unsigned int wildcards = 0, i;
	int ret = 0;

	if (!parsed) {
		fprintf(stderr, "out of memory\n");
		return 1;
	}
	if (fgp_parse_file(path, parsed)) {
		fprintf(stderr, "%s\n", parsed->error);
		free(parsed);
		return 2;
	}
	for (i = 0; i < parsed->count; i++)
		if (parsed->pairs[i].target == FGP_TARGET_WILDCARD)
			wildcards++;
	printf("{\"ok\":true,\"rules\":%u,\"wildcards\":%u}\n",
	       parsed->count, wildcards);
	free(parsed);
	return ret;
}

int main(int argc, char **argv)
{
	const char *device = DEFAULT_DEVICE;
	const char *load_path = NULL;
	const char *check_path = NULL;
	int do_clear = 0, do_status = 0, i;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--load") && i + 1 < argc) {
			load_path = argv[++i];
		} else if (!strcmp(argv[i], "--check") && i + 1 < argc) {
			check_path = argv[++i];
		} else if (!strcmp(argv[i], "--device") && i + 1 < argc) {
			device = argv[++i];
		} else if (!strcmp(argv[i], "--clear")) {
			do_clear = 1;
		} else if (!strcmp(argv[i], "--status")) {
			do_status = 1;
		} else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
			usage(argv[0]);
			return 0;
		} else {
			usage(argv[0]);
			return 2;
		}
	}

	if (check_path)
		return cmd_check(check_path);
	if (load_path)
		return cmd_load(device, load_path);
	if (do_clear)
		return cmd_clear(device);
	if (do_status)
		return cmd_status(device);
	usage(argv[0]);
	return 2;
}