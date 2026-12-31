/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "capture.h"
#include "fixture.h"

#include <errno.h>
#include <fcntl.h>

/* 2026-12-31 12:00:00 UTC. */
#define NOW 1798718400.0
#define MIB 1048576U
#define GIB 1073741824U

static uint64_t free_now;

static uint64_t fake_free(const char *directory)
{
	(void)directory;
	return free_now;
}

static struct sdr_gpd_capture_options options(const char *directory,
					      uint64_t limit)
{
	return (struct sdr_gpd_capture_options){.directory = directory,
						.limit = limit,
						.reserve = 1000,
						.free_bytes = fake_free};
}

static const struct sdr_gpd_capture_info fm = {
    100000000ULL, 2400000, SDR_GPD_FORMAT_CU8, "Generic \"RTL\" \\ OEM"};

static long size_of(const char *path)
{
	struct stat st;

	return stat(path, &st) == 0 ? (long)st.st_size : -1;
}

static char *slurp(const char *path)
{
	static char text[4096];
	FILE *f = fopen(path, "r");
	size_t n = 0;

	if (f) {
		n = fread(text, 1, sizeof(text) - 1, f);
		fclose(f);
	}
	text[n] = '\0';
	return text;
}

static void test_names_and_description(void)
{
	struct sdr_gpd_capture capture;
	struct sdr_gpd_capture_options o =
	    options(fixture_path("captures"), MIB);
	char expected[SDR_GPD_PATH_MAX], meta[SDR_GPD_PATH_MAX];
	const char *text;
	struct stat st;

	free_now = GIB;
	sdr_gpd_capture_init(&capture);
	CHECK(capture.fd == -1 && !capture.state.active);
	/* The directory is created under a parent that exists. */
	CHECK(sdr_gpd_capture_start(&capture, &o, &fm, NOW) == 0);
	snprintf(
	    expected, sizeof(expected),
	    "%s/sdr-gpd_20261231T120000Z_100000000Hz_2400000sps.sigmf-data",
	    o.directory);
	CHECK(strcmp(capture.state.path, expected) == 0);
	CHECK(capture.state.active && capture.state.bytes == 0);
	CHECK(capture.state.limit == MIB);
	CHECK(capture.state.started == NOW);
	CHECK(capture.state.end == SDR_GPD_CAPTURE_NONE);
	CHECK(stat(expected, &st) == 0 && (st.st_mode & 0777U) == 0640);
	/* One capture at a time. */
	CHECK(sdr_gpd_capture_start(&capture, &o, &fm, NOW) == EBUSY);

	CHECK(sdr_gpd_capture_write(&capture, "abcdef", 6));
	/* Half a sample is not written. */
	CHECK(sdr_gpd_capture_write(&capture, "ghi", 3));
	CHECK(capture.state.bytes == 8);
	sdr_gpd_capture_stop(&capture, SDR_GPD_CAPTURE_STOPPED);
	CHECK(!capture.state.active && capture.fd == -1);
	CHECK(capture.state.end == SDR_GPD_CAPTURE_STOPPED);
	CHECK(size_of(expected) == 8);
	CHECK(strcmp(slurp(expected), "abcdefgh") == 0);
	/* Stopped, it takes nothing more and keeps its reason. */
	CHECK(!sdr_gpd_capture_write(&capture, "ab", 2));
	sdr_gpd_capture_stop(&capture, SDR_GPD_CAPTURE_LOST);
	CHECK(capture.state.end == SDR_GPD_CAPTURE_STOPPED);

	snprintf(
	    meta, sizeof(meta),
	    "%s/sdr-gpd_20261231T120000Z_100000000Hz_2400000sps.sigmf-meta",
	    o.directory);
	text = slurp(meta);
	CHECK(strstr(text, "\"core:datatype\": \"cu8\"") != NULL);
	CHECK(strstr(text, "\"core:sample_rate\": 2400000,") != NULL);
	CHECK(strstr(text, "\"core:version\": \"1.0.0\"") != NULL);
	CHECK(strstr(text, "\"core:hw\": \"Generic \\\"RTL\\\" \\\\ OEM\"") !=
	      NULL);
	CHECK(strstr(text, "\"core:recorder\": \"sdr-gpd ") != NULL);
	CHECK(strstr(text, "\"core:sample_start\": 0,") != NULL);
	CHECK(strstr(text, "\"core:frequency\": 100000000,") != NULL);
	CHECK(strstr(text, "\"core:datetime\": \"2026-12-31T12:00:00Z\"") !=
	      NULL);
	CHECK(strstr(text, "\"annotations\": []") != NULL);

	/* A second capture in the same second gets a name of its own. */
	CHECK(sdr_gpd_capture_start(&capture, &o, &fm, NOW + 0.5) == 0);
	CHECK(strstr(capture.state.path, "_2400000sps-2.sigmf-data") != NULL);
	CHECK(capture.state.bytes == 0);
	sdr_gpd_capture_stop(&capture, SDR_GPD_CAPTURE_STOPPED);
	CHECK(size_of(expected) == 8);
}

static void test_other_format(void)
{
	struct sdr_gpd_capture capture;
	struct sdr_gpd_capture_options o = options(fixture_root, 1001);
	struct sdr_gpd_capture_info info = {2400000000ULL, 10000000,
					    SDR_GPD_FORMAT_CS16_Q11, NULL};
	char meta[SDR_GPD_PATH_MAX];

	free_now = GIB;
	sdr_gpd_capture_init(&capture);
	CHECK(sdr_gpd_capture_start(&capture, &o, &info, NOW + 60) == 0);
	/* The limit is a whole number of samples of four bytes. */
	CHECK(capture.state.limit == 1000);
	CHECK(strstr(capture.state.path,
		     "sdr-gpd_20261231T120100Z_2400000000Hz_10000000sps."
		     "sigmf-data") != NULL);
	sdr_gpd_capture_stop(&capture, SDR_GPD_CAPTURE_STOPPED);
	snprintf(meta, sizeof(meta), "%.*s.sigmf-meta",
		 (int)(strlen(capture.state.path) - strlen(".sigmf-data")),
		 capture.state.path);
	CHECK(strstr(slurp(meta), "\"core:datatype\": \"ci16_le\"") != NULL);
	CHECK(strstr(slurp(meta), "\"core:hw\": \"\"") != NULL);
}

static void test_size_limit(void)
{
	static uint8_t block[4096];
	struct sdr_gpd_capture capture;
	struct sdr_gpd_capture_options o = options(fixture_root, 10000);

	free_now = GIB;
	memset(block, 0x7f, sizeof(block));
	sdr_gpd_capture_init(&capture);
	CHECK(sdr_gpd_capture_start(&capture, &o, &fm, NOW + 120) == 0);
	CHECK(sdr_gpd_capture_write(&capture, block, sizeof(block)));
	CHECK(sdr_gpd_capture_write(&capture, block, sizeof(block)));
	/* The third block does not fit: what fits is written, and the
	 * capture is over. */
	CHECK(!sdr_gpd_capture_write(&capture, block, sizeof(block)));
	CHECK(capture.state.bytes == 10000);
	CHECK(!capture.state.active);
	CHECK(capture.state.end == SDR_GPD_CAPTURE_LIMIT);
	CHECK(size_of(capture.state.path) == 10000);
	CHECK(!sdr_gpd_capture_write(&capture, block, sizeof(block)));
	CHECK(size_of(capture.state.path) == 10000);
}

static void test_disk_reserve(void)
{
	static uint8_t block[MIB];
	struct sdr_gpd_capture capture;
	struct sdr_gpd_capture_options o = options(fixture_root, 1ULL << 40U);
	int blocks = 0;

	/* No room to spare: the capture does not start, and leaves no file. */
	free_now = 999;
	sdr_gpd_capture_init(&capture);
	CHECK(sdr_gpd_capture_start(&capture, &o, &fm, NOW + 180) == ENOSPC);
	CHECK(!capture.state.active && capture.fd == -1);

	/* Room that runs out while capturing: noticed within 16 MiB. */
	free_now = 1000;
	CHECK(sdr_gpd_capture_start(&capture, &o, &fm, NOW + 180) == 0);
	free_now = 999;
	while (blocks < 64 &&
	       sdr_gpd_capture_write(&capture, block, sizeof(block)))
		blocks++;
	CHECK(blocks == 15);
	CHECK(capture.state.end == SDR_GPD_CAPTURE_DISK);
	CHECK(capture.state.bytes == 16ULL << 20U);
	unlink(capture.state.path);
}

static void test_errors(void)
{
	struct sdr_gpd_capture capture;
	struct sdr_gpd_capture_options o =
	    options("/nonexistent/sdr-gpd/captures", 1000);
	struct sdr_gpd_capture_info unknown = fm;
	char path[SDR_GPD_PATH_MAX];
	int fd;

	free_now = GIB;
	sdr_gpd_capture_init(&capture);
	CHECK(sdr_gpd_capture_start(&capture, &o, &fm, NOW) == ENOENT);
	o.directory = fixture_root;
	unknown.format = 0;
	CHECK(sdr_gpd_capture_start(&capture, &o, &unknown, NOW) == EINVAL);
	unknown = fm;
	unknown.rate = 0;
	CHECK(sdr_gpd_capture_start(&capture, &o, &unknown, NOW) == EINVAL);
	CHECK(!capture.state.active);

	/* A file that stops taking the samples ends the capture. */
	CHECK(sdr_gpd_capture_start(&capture, &o, &fm, NOW + 240) == 0);
	snprintf(path, sizeof(path), "%s", capture.state.path);
	close(capture.fd);
	fd = open(path, O_RDONLY);
	CHECK(fd >= 0);
	if (fd >= 0 && fd != capture.fd)
		CHECK(dup2(fd, capture.fd) == capture.fd);
	CHECK(!sdr_gpd_capture_write(&capture, "ab", 2));
	CHECK(capture.state.end == SDR_GPD_CAPTURE_ERROR);
	CHECK(capture.state.bytes == 0);
	if (fd >= 0 && fd != capture.fd)
		close(fd);

	/* The free bytes of a real directory, and of none. */
	CHECK(sdr_gpd_capture_free_bytes(fixture_root) > 0);
	CHECK(sdr_gpd_capture_free_bytes("/nonexistent/sdr-gpd") == 0);
}

int main(void)
{
	fixture_init();
	test_names_and_description();
	test_other_format();
	test_size_limit();
	test_disk_reserve();
	test_errors();
	fixture_free();
	if (failures)
		return 1;
	puts("capture tests passed");
	return 0;
}
