/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "radios.h"

#include <errno.h>
#include <libbladeRF.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * The first receive channel only. This file never names a transmit
 * channel: sdr-daemon does not transmit.
 */
#define RX BLADERF_CHANNEL_RX(0)
/* The buffers of the stream, as the examples of libbladeRF size them. */
#define STREAM_BUFFERS 16
#define STREAM_BUFFER_SAMPLES 8192
#define STREAM_TRANSFERS 8
#define STREAM_TIMEOUT_MS 3500

struct board {
	struct bladerf *device;
	struct sdr_gpd_limits limits;
	bool streaming;
};

static int error_of(int status)
{
	switch (status) {
	case 0:
		return 0;
	case BLADERF_ERR_NODEV:
		return ENODEV;
	case BLADERF_ERR_PERMISSION:
		return EACCES;
	case BLADERF_ERR_TIMEOUT:
		return ETIMEDOUT;
	case BLADERF_ERR_RANGE:
		return ERANGE;
	case BLADERF_ERR_MEM:
		return ENOMEM;
	case BLADERF_ERR_UNSUPPORTED:
		return ENOTSUP;
	default:
		return EIO;
	}
}

static void identify(const struct bladerf_devinfo *info,
		     struct sdr_gpd_device *out)
{
	memset(out, 0, sizeof(*out));
	if (info->manufacturer[0] || info->product[0])
		snprintf(out->name, sizeof(out->name), "%.40s%s%.40s",
			 info->manufacturer,
			 info->manufacturer[0] && info->product[0] ? " " : "",
			 info->product);
	else
		snprintf(out->name, sizeof(out->name), "bladeRF");
	snprintf(out->serial, sizeof(out->serial), "%.60s", info->serial);
}

static size_t board_list(struct sdr_gpd_device *out, size_t cap)
{
	struct bladerf_devinfo *found = NULL;
	int total = bladerf_get_device_list(&found);
	size_t count = 0;

	if (total <= 0 || !found)
		return 0;
	for (int i = 0; i < total && count < cap; i++)
		identify(&found[i], &out[count++]);
	bladerf_free_device_list(found);
	return count;
}

/* A limit of the board, in the unit of its values. */
static double scaled(const struct bladerf_range *range, int64_t value)
{
	return (double)value * (double)range->scale;
}

static void read_limits(struct board *board)
{
	const struct bladerf_range *range = NULL;
	struct sdr_gpd_limits *limits = &board->limits;

	if (bladerf_get_frequency_range(board->device, RX, &range) == 0 &&
	    range) {
		limits->frequency_min = (uint64_t)scaled(range, range->min);
		limits->frequency_max = (uint64_t)scaled(range, range->max);
	}
	range = NULL;
	if (bladerf_get_sample_rate_range(board->device, RX, &range) == 0 &&
	    range) {
		limits->rate_min = (uint32_t)scaled(range, range->min);
		limits->rate_max = (uint32_t)scaled(range, range->max);
	}
	range = NULL;
	if (bladerf_get_gain_range(board->device, RX, &range) == 0 && range) {
		limits->gain_min = scaled(range, range->min);
		limits->gain_max = scaled(range, range->max);
	}
}

static int board_open(const char *serial, size_t nth, void **radio,
		      char *message, size_t cap)
{
	struct bladerf_devinfo *found = NULL;
	int total = bladerf_get_device_list(&found);
	int status = BLADERF_ERR_NODEV;
	struct board *board = calloc(1, sizeof(*board));

	if (!board) {
		if (total > 0 && found)
			bladerf_free_device_list(found);
		snprintf(message, cap, "out of memory");
		return ENOMEM;
	}
	for (int i = 0; i < total && found; i++) {
		if (strcmp(found[i].serial, serial) != 0 || nth-- != 0)
			continue;
		status = bladerf_open_with_devinfo(&board->device, &found[i]);
		break;
	}
	if (total > 0 && found)
		bladerf_free_device_list(found);
	if (status == 0 && bladerf_is_fpga_configured(board->device) != 1) {
		/* Without its FPGA a board receives nothing. */
		bladerf_close(board->device);
		free(board);
		snprintf(message, cap,
			 "the FPGA of the board is not loaded: libbladeRF "
			 "found no image for it (BLADERF_SEARCH_DIR)");
		return ENOENT;
	}
	if (status != 0) {
		free(board);
		if (status == BLADERF_ERR_NODEV)
			snprintf(message, cap, "the board is not plugged in");
		else
			snprintf(message, cap, "%s", bladerf_strerror(status));
		return error_of(status);
	}
	read_limits(board);
	*radio = board;
	return 0;
}

static void board_describe(void *radio, struct sdr_gpd_limits *limits,
			   int *format)
{
	const struct board *board = radio;

	*limits = board->limits;
	*format = SDR_GPD_FORMAT_CS16_Q11;
}

/* Sets the filter of the board to the width of the band, as near as it can. */
static void set_bandwidth(struct board *board, uint32_t rate)
{
	const struct bladerf_range *range = NULL;
	bladerf_bandwidth width = rate;

	if (bladerf_get_bandwidth_range(board->device, RX, &range) == 0 &&
	    range) {
		double least = scaled(range, range->min);
		double most = scaled(range, range->max);

		if (width < least)
			width = (bladerf_bandwidth)least;
		if (width > most)
			width = (bladerf_bandwidth)most;
	}
	bladerf_set_bandwidth(board->device, RX, width, NULL);
}

static int board_tune(void *radio, struct sdr_gpd_tuning *tuning, char *message,
		      size_t cap)
{
	struct board *board = radio;
	const struct sdr_gpd_limits *limits = &board->limits;
	bladerf_sample_rate rate = tuning->rate;
	bladerf_frequency frequency = tuning->frequency;
	bladerf_gain gain = 0;
	int status;

	/* Everything is checked before anything is changed. */
	if (limits->frequency_max &&
	    (tuning->frequency < limits->frequency_min ||
	     tuning->frequency > limits->frequency_max)) {
		snprintf(message, cap,
			 "frequency out of range: the board receives %.0f to "
			 "%.0f MHz",
			 (double)limits->frequency_min / 1e6,
			 (double)limits->frequency_max / 1e6);
		return ERANGE;
	}
	if (limits->rate_max && (tuning->rate < limits->rate_min ||
				 tuning->rate > limits->rate_max)) {
		snprintf(message, cap,
			 "sample rate out of range: %lu to %lu samples per "
			 "second",
			 (unsigned long)limits->rate_min,
			 (unsigned long)limits->rate_max);
		return ERANGE;
	}
	status =
	    bladerf_set_sample_rate(board->device, RX, tuning->rate, &rate);
	if (status == 0) {
		set_bandwidth(board, rate);
		status =
		    bladerf_set_frequency(board->device, RX, tuning->frequency);
	}
	if (status != 0) {
		snprintf(message, cap, "the board refused the tuning: %s",
			 bladerf_strerror(status));
		return error_of(status);
	}
	/* A board without an automatic gain keeps the manual one. */
	if (tuning->automatic &&
	    bladerf_set_gain_mode(board->device, RX, BLADERF_GAIN_DEFAULT) != 0)
		tuning->automatic = false;
	if (!tuning->automatic) {
		double wanted = tuning->gain;

		if (wanted < limits->gain_min)
			wanted = limits->gain_min;
		if (wanted > limits->gain_max)
			wanted = limits->gain_max;
		bladerf_set_gain_mode(board->device, RX, BLADERF_GAIN_MGC);
		bladerf_set_gain(board->device, RX,
				 (bladerf_gain)lround(wanted));
	}
	if (bladerf_get_gain(board->device, RX, &gain) == 0)
		tuning->gain = gain;
	if (bladerf_get_frequency(board->device, RX, &frequency) == 0)
		tuning->frequency = frequency;
	tuning->rate = rate;
	return 0;
}

static long board_read(void *radio, void *samples, size_t count)
{
	struct board *board = radio;
	int status = 0;

	if (!board->streaming) {
		status = bladerf_sync_config(
		    board->device, BLADERF_RX_X1, BLADERF_FORMAT_SC16_Q11,
		    STREAM_BUFFERS, STREAM_BUFFER_SAMPLES, STREAM_TRANSFERS,
		    STREAM_TIMEOUT_MS);
		if (status == 0)
			status = bladerf_enable_module(board->device, RX, true);
		board->streaming = status == 0;
	}
	if (status == 0)
		status =
		    bladerf_sync_rx(board->device, samples, (unsigned int)count,
				    NULL, STREAM_TIMEOUT_MS);
	return status == 0 ? (long)count : -(long)error_of(status);
}

static void board_close(void *radio)
{
	struct board *board = radio;

	if (board->streaming)
		bladerf_enable_module(board->device, RX, false);
	bladerf_close(board->device);
	free(board);
}

const struct sdr_gpd_backend sdr_gpd_backend_bladerf = {
    .kind = "bladerf",
    .list = board_list,
    .open = board_open,
    .describe = board_describe,
    .tune = board_tune,
    .read = board_read,
    .close = board_close,
};
