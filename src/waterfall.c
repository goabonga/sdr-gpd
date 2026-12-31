/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "waterfall.h"

#include <math.h>
#include <string.h>

void sdr_gpd_waterfall_reset(struct sdr_gpd_waterfall *waterfall)
{
	waterfall->next = 0;
	waterfall->kept = 0;
}

void sdr_gpd_waterfall_push(struct sdr_gpd_waterfall *waterfall,
			    const double *levels, size_t count)
{
	if (!count)
		return;
	if (count > SDR_GPD_FFT_SIZE)
		count = SDR_GPD_FFT_SIZE;
	memcpy(waterfall->levels[waterfall->next], levels,
	       count * sizeof(*levels));
	waterfall->counts[waterfall->next] = count;
	waterfall->next = (waterfall->next + 1) % SDR_GPD_WATERFALL_ROWS;
	if (waterfall->kept < SDR_GPD_WATERFALL_ROWS)
		waterfall->kept++;
}

/* The highest of the levels of a spectrum that column col of cols stands
 * for. */
static double column(const double *levels, size_t count, size_t col,
		     size_t cols)
{
	size_t from = col * count / cols, to = (col + 1) * count / cols;
	double highest = levels[from];

	for (size_t i = from + 1; i < to; i++)
		if (levels[i] > highest)
			highest = levels[i];
	return highest;
}

void sdr_gpd_waterfall_render(const struct sdr_gpd_waterfall *waterfall,
			      size_t rows, size_t cols, double *out)
{
	for (size_t row = 0; row < rows; row++) {
		/* The spectrum pushed row pushes ago. */
		size_t at = (waterfall->next + SDR_GPD_WATERFALL_ROWS - 1 -
			     row % SDR_GPD_WATERFALL_ROWS) %
			    SDR_GPD_WATERFALL_ROWS;

		for (size_t col = 0; col < cols; col++)
			out[row * cols + col] =
			    row < waterfall->kept
				? column(waterfall->levels[at],
					 waterfall->counts[at], col, cols)
				: (double)NAN;
	}
}
