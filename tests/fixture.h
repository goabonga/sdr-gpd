/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_TEST_FIXTURE_H
#define SDR_GPD_TEST_FIXTURE_H

#include <ftw.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Not every test uses every helper. */
#define UNUSED __attribute__((unused))

static int failures;

#define CHECK(cond)                                                            \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, \
				__LINE__, #cond);                              \
			failures++;                                            \
		}                                                              \
	} while (0)

/* A scratch directory, removed by fixture_free(). */
static char fixture_root[] = "/tmp/sdr-gpd-test-XXXXXX";

static UNUSED void fixture_put(const char *name, const char *text)
{
	char path[4096];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", fixture_root, name);
	for (char *p = path + strlen(fixture_root) + 1; *p; p++) {
		if (*p != '/')
			continue;
		*p = '\0';
		(void)mkdir(path, 0700);
		*p = '/';
	}
	f = fopen(path, "w");
	if (!f) {
		perror(path);
		exit(2);
	}
	fputs(text, f);
	fclose(f);
}

static UNUSED const char *fixture_path(const char *name)
{
	static char path[4096];

	snprintf(path, sizeof(path), "%s/%s", fixture_root, name);
	return path;
}

static UNUSED void fixture_init(void)
{
	if (!mkdtemp(fixture_root)) {
		perror("mkdtemp");
		exit(2);
	}
}

static int remove_entry(const char *path, const struct stat *st, int type,
			struct FTW *ftw)
{
	(void)st;
	(void)type;
	(void)ftw;
	return remove(path);
}

static UNUSED void fixture_free(void)
{
	if (nftw(fixture_root, remove_entry, 16, FTW_DEPTH | FTW_PHYS) != 0)
		failures++;
}

#endif /* SDR_GPD_TEST_FIXTURE_H */
