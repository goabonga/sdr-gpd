/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_UNITS_H
#define SDR_GPD_UNITS_H

#include "state.h"

#include <stddef.h>
#include <stdint.h>

/* A frequency in megahertz, to the hertz: "100.200000 MHz". */
void sdr_gpd_format_frequency(uint64_t hertz, char *out, size_t cap);

/* A size in bytes, in the binary unit that reads best: "512 B",
 * "12.3 MiB", "1.50 GiB". */
void sdr_gpd_format_size(uint64_t bytes, char *out, size_t cap);

/* The gain of a tuning: "automatic", or "20.0 dB". */
void sdr_gpd_format_gain(const struct sdr_gpd_tuning *tuning, char *out,
			 size_t cap);

/* The frequencies of the two edges of the band a tuning receives; the
 * lowest stops at zero. */
void sdr_gpd_band_edges(const struct sdr_gpd_tuning *tuning, uint64_t *low,
			uint64_t *high);

/* Moves the frequency of a tuning by steps tenths of the band it receives,
 * within what the receiver accepts. */
void sdr_gpd_tuning_step_frequency(struct sdr_gpd_tuning *tuning,
				   const struct sdr_gpd_limits *limits,
				   int steps);

/* Moves the gain of a tuning by steps decibels, within what the receiver
 * accepts; the gain is no more left to the receiver. */
void sdr_gpd_tuning_step_gain(struct sdr_gpd_tuning *tuning,
			      const struct sdr_gpd_limits *limits, int steps);

#endif /* SDR_GPD_UNITS_H */
