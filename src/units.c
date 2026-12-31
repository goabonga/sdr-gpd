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

void sdr_gpd_format_size(uint64_t bytes, char *out, size_t cap)
{
	double size = (double)bytes;

	if (bytes < 1024)
		snprintf(out, cap, "%llu B", (unsigned long long)bytes);
	else if (bytes < 1048576)
		snprintf(out, cap, "%.1f KiB", size / 1024);
	else if (bytes < 1073741824)
		snprintf(out, cap, "%.1f MiB", size / 1048576);
	else
		snprintf(out, cap, "%.2f GiB", size / 1073741824);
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

void sdr_gpd_tuning_step_frequency(struct sdr_gpd_tuning *tuning,
				   const struct sdr_gpd_limits *limits,
				   int steps)
{
	uint64_t step = tuning->rate / 10 ? tuning->rate / 10 : 1;
	uint64_t by = step * (uint64_t)(steps < 0 ? -(long long)steps : steps);

	if (steps < 0)
		tuning->frequency =
		    tuning->frequency > by ? tuning->frequency - by : 0;
	else
		tuning->frequency += by;
	if (tuning->frequency < limits->frequency_min)
		tuning->frequency = limits->frequency_min;
	if (limits->frequency_max && tuning->frequency > limits->frequency_max)
		tuning->frequency = limits->frequency_max;
}

void sdr_gpd_tuning_step_gain(struct sdr_gpd_tuning *tuning,
			      const struct sdr_gpd_limits *limits, int steps)
{
	tuning->gain += steps;
	if (tuning->gain > limits->gain_max)
		tuning->gain = limits->gain_max;
	if (tuning->gain < limits->gain_min)
		tuning->gain = limits->gain_min;
	tuning->automatic = false;
}
