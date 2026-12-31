/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_SPECTRUM_H
#define SDR_GPD_SPECTRUM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The points of a transform, a power of two, and so the most bins of a
 * spectrum. */
#define SDR_GPD_FFT_SIZE 1024
/* The level of a bin without any power, in dBFS. */
#define SDR_GPD_FLOOR_DB (-150.0)

/*
 * How a receiver hands over its samples, each an in-phase then a quadrature
 * value. The numbers are those of the protocol.
 */
enum sdr_gpd_format {
	/* Unsigned 8-bit values around 127.5 (RTL-SDR). */
	SDR_GPD_FORMAT_CU8 = 1,
	/* Signed 16-bit little-endian values in [-2048, 2047] (bladeRF,
	 * SC16 Q11). */
	SDR_GPD_FORMAT_CS16_Q11 = 2,
};

/* The bytes of one sample (both values) in a format, 0 for an unknown one. */
size_t sdr_gpd_format_bytes(int format);

/* The name of a format ("cu8", "cs16"), "?" for an unknown one. */
const char *sdr_gpd_format_name(int format);

/*
 * The discrete Fourier transform of n complex values, in place; n is a power
 * of two. Value k of the result is the component at k cycles per n values.
 */
void sdr_gpd_fft(float *re, float *im, size_t n);

/* The power of a band around a frequency, smoothed from one transform to
 * the next. */
struct sdr_gpd_spectrum {
	/* The power of each bin, 1 being a tone of full scale; bin 0 is the
	 * lowest frequency, bin SDR_GPD_FFT_SIZE / 2 the centre. */
	double power[SDR_GPD_FFT_SIZE];
	/* The transforms taken since the last reset. */
	uint64_t frames;
};

void sdr_gpd_spectrum_reset(struct sdr_gpd_spectrum *spectrum);

/*
 * Transforms the first SDR_GPD_FFT_SIZE of count samples in a format and
 * blends their power into the spectrum. Returns false, leaving it alone,
 * for fewer samples or an unknown format.
 */
bool sdr_gpd_spectrum_update(struct sdr_gpd_spectrum *spectrum, int format,
			     const void *samples, size_t count);

/* The level in dBFS of a power, never under SDR_GPD_FLOOR_DB. */
double sdr_gpd_power_db(double power);

/*
 * Reduces count values to at most bins, each the highest of the values it
 * stands for, so that a narrow signal stays visible. Returns the number of
 * values written: bins, or count when it is smaller.
 */
size_t sdr_gpd_levels_reduce(const double *values, size_t count, double *out,
			     size_t bins);

/*
 * The spectrum as at most bins levels in dBFS, lowest frequency first.
 * Returns the number of levels written, 0 before the first transform.
 */
size_t sdr_gpd_spectrum_levels(const struct sdr_gpd_spectrum *spectrum,
			       double *out, size_t bins);

#endif /* SDR_GPD_SPECTRUM_H */
