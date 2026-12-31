/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_WATERFALL_H
#define SDR_GPD_WATERFALL_H

#include "spectrum.h"

#include <stddef.h>

/* The spectra kept: the newest replaces the oldest. */
#define SDR_GPD_WATERFALL_ROWS 64

/* The last spectra of a band, to show how it changes over time. */
struct sdr_gpd_waterfall {
	double levels[SDR_GPD_WATERFALL_ROWS][SDR_GPD_FFT_SIZE];
	/* The levels of each spectrum. */
	size_t counts[SDR_GPD_WATERFALL_ROWS];
	/* Where the next spectrum goes, and how many are kept. */
	size_t next, kept;
};

void sdr_gpd_waterfall_reset(struct sdr_gpd_waterfall *waterfall);

/* Keeps a spectrum of count levels; those past SDR_GPD_FFT_SIZE are left
 * out, and an empty one is not kept. */
void sdr_gpd_waterfall_push(struct sdr_gpd_waterfall *waterfall,
			    const double *levels, size_t count);

/*
 * Writes rows x cols values, row-major: the newest spectrum first, each
 * reduced or stretched to cols values, a value being the highest of the
 * levels it stands for. The rows without a spectrum yet are NaN.
 */
void sdr_gpd_waterfall_render(const struct sdr_gpd_waterfall *waterfall,
			      size_t rows, size_t cols, double *out);

#endif /* SDR_GPD_WATERFALL_H */
