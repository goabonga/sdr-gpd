/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "spectrum.h"

#include <math.h>
#include <string.h>

/* The share of a new transform in the smoothed spectrum. */
#define BLEND 0.35
#define PI 3.14159265358979323846

size_t sdr_gpd_format_bytes(int format)
{
	switch (format) {
	case SDR_GPD_FORMAT_CU8:
		return 2;
	case SDR_GPD_FORMAT_CS16_Q11:
		return 4;
	default:
		return 0;
	}
}

const char *sdr_gpd_format_name(int format)
{
	switch (format) {
	case SDR_GPD_FORMAT_CU8:
		return "cu8";
	case SDR_GPD_FORMAT_CS16_Q11:
		return "cs16";
	default:
		return "?";
	}
}

void sdr_gpd_fft(float *re, float *im, size_t n)
{
	/* The values go to the place their index has with its bits reversed. */
	for (size_t i = 1, j = 0; i < n; i++) {
		size_t bit = n >> 1U;

		for (; j & bit; bit >>= 1U)
			j ^= bit;
		j ^= bit;
		if (i < j) {
			float t = re[i];

			re[i] = re[j];
			re[j] = t;
			t = im[i];
			im[i] = im[j];
			im[j] = t;
		}
	}
	for (size_t length = 2; length <= n; length <<= 1U) {
		double angle = -2 * PI / (double)length;
		double step_re = cos(angle), step_im = sin(angle);

		for (size_t start = 0; start < n; start += length) {
			double w_re = 1, w_im = 0;

			for (size_t k = 0; k < length / 2; k++) {
				size_t a = start + k, b = a + length / 2;
				double x_re = re[b] * w_re - im[b] * w_im;
				double x_im = re[b] * w_im + im[b] * w_re;
				double next = w_re * step_re - w_im * step_im;

				re[b] = (float)(re[a] - x_re);
				im[b] = (float)(im[a] - x_im);
				re[a] = (float)(re[a] + x_re);
				im[a] = (float)(im[a] + x_im);
				w_im = w_re * step_im + w_im * step_re;
				w_re = next;
			}
		}
	}
}

void sdr_gpd_spectrum_reset(struct sdr_gpd_spectrum *spectrum)
{
	memset(spectrum, 0, sizeof(*spectrum));
}

/* Sample i of a buffer as two values in [-1, 1]. */
static void sample(int format, const uint8_t *data, size_t i, float *re,
		   float *im)
{
	if (format == SDR_GPD_FORMAT_CU8) {
		*re = ((float)data[2 * i] - 127.5F) / 127.5F;
		*im = ((float)data[2 * i + 1] - 127.5F) / 127.5F;
	} else {
		const uint8_t *p = data + 4 * i;
		int16_t i_value =
		    (int16_t)(uint16_t)(p[0] | (unsigned)p[1] << 8U);
		int16_t q_value =
		    (int16_t)(uint16_t)(p[2] | (unsigned)p[3] << 8U);

		*re = (float)i_value / 2048.0F;
		*im = (float)q_value / 2048.0F;
	}
}

bool sdr_gpd_spectrum_update(struct sdr_gpd_spectrum *spectrum, int format,
			     const void *samples, size_t count)
{
	static const size_t n = SDR_GPD_FFT_SIZE;
	float re[SDR_GPD_FFT_SIZE], im[SDR_GPD_FFT_SIZE];
	double blend = spectrum->frames ? BLEND : 1;

	if (count < n || !sdr_gpd_format_bytes(format))
		return false;
	for (size_t i = 0; i < n; i++) {
		/* A Hann window keeps a tone between two bins from leaking
		 * over the whole band. */
		float window =
		    (float)(0.5 - 0.5 * cos(2 * PI * (double)i / (double)n));

		sample(format, samples, i, &re[i], &im[i]);
		re[i] *= window;
		im[i] *= window;
	}
	sdr_gpd_fft(re, im, n);
	for (size_t i = 0; i < n; i++) {
		/* The transform starts at the centre frequency: the upper
		 * half of the band comes first. */
		size_t k = (i + n / 2) % n;
		/* The window halves the amplitude of a tone. */
		double scale = 2.0 / (double)n;
		double x_re = re[k] * scale, x_im = im[k] * scale;
		double power = x_re * x_re + x_im * x_im;

		spectrum->power[i] += blend * (power - spectrum->power[i]);
	}
	spectrum->frames++;
	return true;
}

double sdr_gpd_power_db(double power)
{
	double level = power > 0 ? 10 * log10(power) : SDR_GPD_FLOOR_DB;

	return level < SDR_GPD_FLOOR_DB ? SDR_GPD_FLOOR_DB : level;
}

size_t sdr_gpd_levels_reduce(const double *values, size_t count, double *out,
			     size_t bins)
{
	if (bins > count)
		bins = count;
	for (size_t j = 0; j < bins; j++) {
		size_t from = j * count / bins, to = (j + 1) * count / bins;
		double highest = values[from];

		for (size_t i = from + 1; i < to; i++)
			if (values[i] > highest)
				highest = values[i];
		out[j] = highest;
	}
	return bins;
}

size_t sdr_gpd_spectrum_levels(const struct sdr_gpd_spectrum *spectrum,
			       double *out, size_t bins)
{
	double levels[SDR_GPD_FFT_SIZE];

	if (!spectrum->frames)
		return 0;
	for (size_t i = 0; i < SDR_GPD_FFT_SIZE; i++)
		levels[i] = sdr_gpd_power_db(spectrum->power[i]);
	return sdr_gpd_levels_reduce(levels, SDR_GPD_FFT_SIZE, out, bins);
}
