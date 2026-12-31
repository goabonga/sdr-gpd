/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "units.h"

#include <stdio.h>

#define MEGA 1000000ULL

void sdr_gpd_format_frequency(uint64_t hertz, char *out, size_t cap)
{
	snprintf(out, cap, "%llu.%06llu MHz",
		 (unsigned long long)(hertz / MEGA),
		 (unsigned long long)(hertz % MEGA));
}

void sdr_gpd_format_gain(const struct sdr_gpd_tuning *tuning, char *out,
			 size_t cap)
{
	if (tuning->automatic)
		snprintf(out, cap, "automatic");
	else
		snprintf(out, cap, "%.1f dB", tuning->gain);
}

void sdr_gpd_band_edges(const struct sdr_gpd_tuning *tuning, uint64_t *low,
			uint64_t *high)
{
	uint64_t half = tuning->rate / 2;

	*low = tuning->frequency > half ? tuning->frequency - half : 0;
	*high = tuning->frequency + half;
}
