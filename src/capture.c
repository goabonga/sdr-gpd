/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "capture.h"

#include "sdr-gpd.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

/* The free room is looked at again every so many bytes written. */
#define CHECK_EVERY (16ULL * 1024 * 1024)
/* The names tried for a capture started in the same second as another. */
#define NAMES 9

void sdr_gpd_capture_init(struct sdr_gpd_capture *capture)
{
	memset(capture, 0, sizeof(*capture));
	capture->fd = -1;
}

uint64_t sdr_gpd_capture_free_bytes(const char *directory)
{
	struct statvfs vfs;

	if (statvfs(directory, &vfs) != 0)
		return 0;
	return (uint64_t)vfs.f_bavail * (uint64_t)vfs.f_frsize;
}

static bool room(const struct sdr_gpd_capture *capture)
{
	const struct sdr_gpd_capture_options *o = &capture->options;
	uint64_t free_bytes = o->free_bytes
				  ? o->free_bytes(o->directory)
				  : sdr_gpd_capture_free_bytes(o->directory);

	return free_bytes >= o->reserve;
}

/* The name SigMF gives a format. */
static const char *datatype(int format)
{
	return format == SDR_GPD_FORMAT_CU8 ? "cu8" : "ci16_le";
}

/* Writes text as a JSON string. */
static void put_json(FILE *out, const char *text)
{
	size_t length = strlen(text);

	fputc('"', out);
	for (size_t i = 0; i < length; i++) {
		unsigned char c = (unsigned char)text[i];

		if (c == '"' || c == '\\')
			fprintf(out, "\\%c", c);
		else if (c < 0x20)
			fprintf(out, "\\u%04x", (unsigned)c);
		else
			fputc(c, out);
	}
	fputc('"', out);
}

/* Writes the description of the capture next to its data. */
static int describe(const char *data_path,
		    const struct sdr_gpd_capture_info *info,
		    const struct tm *tm)
{
	char path[SDR_GPD_PATH_MAX + 8], when[32];
	size_t stem = strlen(data_path) - strlen(".sigmf-data");
	int fd, error = 0;
	FILE *out;

	snprintf(path, sizeof(path), "%.*s.sigmf-meta", (int)stem, data_path);
	fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0640);
	if (fd < 0)
		return errno;
	out = fdopen(fd, "w");
	if (!out) {
		error = errno;
		close(fd);
		return error;
	}
	strftime(when, sizeof(when), "%Y-%m-%dT%H:%M:%SZ", tm);
	fprintf(out,
		"{\n  \"global\": {\n    \"core:datatype\": \"%s\",\n"
		"    \"core:sample_rate\": %lu,\n"
		"    \"core:version\": \"1.0.0\",\n    \"core:hw\": ",
		datatype(info->format), (unsigned long)info->rate);
	put_json(out, info->device ? info->device : "");
	fprintf(out,
		",\n    \"core:recorder\": \"sdr-gpd " SDR_GPD_VERSION "\"\n"
		"  },\n  \"captures\": [\n    {\n"
		"      \"core:sample_start\": 0,\n"
		"      \"core:frequency\": %llu,\n"
		"      \"core:datetime\": \"%s\"\n    }\n  ],\n"
		"  \"annotations\": []\n}\n",
		(unsigned long long)info->frequency, when);
	if (ferror(out))
		error = EIO;
	if (fclose(out) != 0 && !error)
		error = errno;
	return error;
}

int sdr_gpd_capture_start(struct sdr_gpd_capture *capture,
			  const struct sdr_gpd_capture_options *options,
			  const struct sdr_gpd_capture_info *info, double now)
{
	size_t sample = sdr_gpd_format_bytes(info->format);
	time_t seconds = (time_t)now;
	char stamp[32], path[SDR_GPD_PATH_MAX];
	struct tm tm;
	int fd = -1, error;

	if (capture->fd >= 0)
		return EBUSY;
	if (!sample || !info->rate)
		return EINVAL;
	capture->options = *options;
	if (mkdir(options->directory, 0750) != 0 && errno != EEXIST)
		return errno;
	if (!room(capture))
		return ENOSPC;
	gmtime_r(&seconds, &tm);
	strftime(stamp, sizeof(stamp), "%Y%m%dT%H%M%SZ", &tm);
	for (int i = 1; fd < 0 && i <= NAMES; i++) {
		char again[8] = "";
		int n;

		if (i > 1)
			snprintf(again, sizeof(again), "-%d", i);
		n = snprintf(path, sizeof(path),
			     "%s/sdr-gpd_%s_%lluHz_%lusps%s.sigmf-data",
			     options->directory, stamp,
			     (unsigned long long)info->frequency,
			     (unsigned long)info->rate, again);
		if (n < 0 || (size_t)n >= sizeof(path))
			return ENAMETOOLONG;
		fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0640);
		if (fd < 0 && errno != EEXIST)
			return errno;
	}
	if (fd < 0)
		return EEXIST;
	error = describe(path, info, &tm);
	if (error) {
		close(fd);
		unlink(path);
		return error;
	}
	capture->fd = fd;
	capture->sample = sample;
	capture->checked = 0;
	memset(&capture->state, 0, sizeof(capture->state));
	capture->state.active = true;
	memcpy(capture->state.path, path, strlen(path) + 1);
	/* Whole samples only. */
	capture->state.limit = options->limit - options->limit % sample;
	capture->state.started = now;
	return 0;
}

void sdr_gpd_capture_stop(struct sdr_gpd_capture *capture, int end)
{
	if (capture->fd < 0)
		return;
	close(capture->fd);
	capture->fd = -1;
	capture->state.active = false;
	capture->state.end = end;
}

bool sdr_gpd_capture_write(struct sdr_gpd_capture *capture, const void *data,
			   size_t size)
{
	struct sdr_gpd_capture_state *state = &capture->state;
	const uint8_t *p = data;
	uint64_t left;
	int end = SDR_GPD_CAPTURE_NONE;

	if (capture->fd < 0)
		return false;
	size -= size % capture->sample;
	left = state->limit > state->bytes ? state->limit - state->bytes : 0;
	if (size >= left) {
		size = (size_t)left;
		end = SDR_GPD_CAPTURE_LIMIT;
	}
	while (size) {
		ssize_t n = write(capture->fd, p, size);

		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			end = SDR_GPD_CAPTURE_ERROR;
			break;
		}
		p += n;
		size -= (size_t)n;
		state->bytes += (uint64_t)n;
	}
	if (!end && state->bytes - capture->checked >= CHECK_EVERY) {
		capture->checked = state->bytes;
		if (!room(capture))
			end = SDR_GPD_CAPTURE_DISK;
	}
	if (end)
		sdr_gpd_capture_stop(capture, end);
	return !end;
}
