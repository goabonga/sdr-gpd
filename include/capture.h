/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_CAPTURE_H
#define SDR_GPD_CAPTURE_H

#include "state.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Where the captures go and what keeps them from filling the disk. */
struct sdr_gpd_capture_options {
	const char *directory;
	/* The size in bytes at which a capture stops. */
	uint64_t limit;
	/* A capture does not start, or stops, when the file system of the
	 * directory has fewer free bytes than this. */
	uint64_t reserve;
	/* The free bytes of the file system of a directory; NULL asks the
	 * system. */
	uint64_t (*free_bytes)(const char *directory);
};

/* What is being captured. */
struct sdr_gpd_capture_info {
	uint64_t frequency; /* hertz */
	uint32_t rate;	    /* samples per second */
	int format;	    /* enum sdr_gpd_format */
	const char *device; /* its name, for the description */
};

/*
 * A capture: the samples as the device gives them in
 * NAME.sigmf-data, and their description (format, sample rate, frequency,
 * time) in NAME.sigmf-meta, a SigMF recording. NAME holds the time, the
 * frequency and the sample rate.
 */
struct sdr_gpd_capture {
	int fd; /* -1 when no capture is running */
	struct sdr_gpd_capture_options options;
	size_t sample; /* bytes of one sample */
	/* The bytes written when the free room was last looked at. */
	uint64_t checked;
	struct sdr_gpd_capture_state state;
};

void sdr_gpd_capture_init(struct sdr_gpd_capture *capture);

/* The free bytes of the file system of a directory, 0 when unknown. */
uint64_t sdr_gpd_capture_free_bytes(const char *directory);

/*
 * Starts a capture at the time now (seconds since the epoch), creating the
 * directory when its parent exists. Returns 0 or an errno value: EBUSY when
 * one is running, ENOSPC when the disk has no room to spare, EINVAL for an
 * unknown format.
 */
int sdr_gpd_capture_start(struct sdr_gpd_capture *capture,
			  const struct sdr_gpd_capture_options *options,
			  const struct sdr_gpd_capture_info *info, double now);

/*
 * Appends samples to the running capture, whole ones only. Returns false
 * once the capture ended: it reached its size, the disk has no room to
 * spare or the file cannot be written; capture->state.end says which.
 */
bool sdr_gpd_capture_write(struct sdr_gpd_capture *capture, const void *data,
			   size_t size);

/* Ends the running capture for a reason (enum sdr_gpd_capture_end). */
void sdr_gpd_capture_stop(struct sdr_gpd_capture *capture, int end);

#endif /* SDR_GPD_CAPTURE_H */
