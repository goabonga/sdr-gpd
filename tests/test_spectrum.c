/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "spectrum.h"

#define N SDR_GPD_FFT_SIZE
#define PI 3.14159265358979323846

static void test_formats(void)
{
	CHECK(sdr_gpd_format_bytes(SDR_GPD_FORMAT_CU8) == 2);
	CHECK(sdr_gpd_format_bytes(SDR_GPD_FORMAT_CS16_Q11) == 4);
	CHECK(sdr_gpd_format_bytes(0) == 0);
	CHECK(strcmp(sdr_gpd_format_name(SDR_GPD_FORMAT_CU8), "cu8") == 0);
	CHECK(strcmp(sdr_gpd_format_name(SDR_GPD_FORMAT_CS16_Q11), "cs16") ==
	      0);
	CHECK(strcmp(sdr_gpd_format_name(99), "?") == 0);
}

/* The transform against its definition, term by term. */
static void test_fft_matches_the_definition(void)
{
	enum { SIZE = 16 };
	float re[SIZE], im[SIZE], in_re[SIZE], in_im[SIZE];

	for (int i = 0; i < SIZE; i++) {
		in_re[i] = re[i] = (float)((i * 7 + 3) % 11) - 5;
		in_im[i] = im[i] = (float)((i * 5 + 1) % 13) - 6;
	}
	sdr_gpd_fft(re, im, SIZE);
	for (int k = 0; k < SIZE; k++) {
		double sum_re = 0, sum_im = 0;

		for (int i = 0; i < SIZE; i++) {
			double angle = -2 * PI * k * i / SIZE;

			sum_re += in_re[i] * cos(angle) - in_im[i] * sin(angle);
			sum_im += in_re[i] * sin(angle) + in_im[i] * cos(angle);
		}
		CHECK(fabs(re[k] - sum_re) < 1e-3);
		CHECK(fabs(im[k] - sum_im) < 1e-3);
	}
}

static void test_fft_of_simple_signals(void)
{
	float re[8] = {1, 0, 0, 0, 0, 0, 0, 0}, im[8] = {0};
	float one_re = 3, one_im = -2;

	/* An impulse holds every frequency alike. */
	sdr_gpd_fft(re, im, 8);
	for (int k = 0; k < 8; k++)
		CHECK(fabsf(re[k] - 1) < 1e-6F && fabsf(im[k]) < 1e-6F);
	/* A constant is all in the first value. */
	for (int i = 0; i < 8; i++) {
		re[i] = 2;
		im[i] = 0;
	}
	sdr_gpd_fft(re, im, 8);
	CHECK(fabsf(re[0] - 16) < 1e-5F);
	for (int k = 1; k < 8; k++)
		CHECK(fabsf(re[k]) < 1e-5F && fabsf(im[k]) < 1e-5F);
	/* One value is its own transform. */
	sdr_gpd_fft(&one_re, &one_im, 1);
	CHECK(one_re == 3 && one_im == -2);
}

/* A tone of an amplitude, cycles times in a transform, as cu8 samples. */
static void tone_cu8(uint8_t *out, int cycles, double amplitude)
{
	for (size_t i = 0; i < N; i++) {
		double angle = 2 * PI * cycles * (double)i / N;

		out[2 * i] =
		    (uint8_t)lround(127.5 + 127.5 * amplitude * cos(angle));
		out[2 * i + 1] =
		    (uint8_t)lround(127.5 + 127.5 * amplitude * sin(angle));
	}
}

static void tone_cs16(uint8_t *out, int cycles, double amplitude)
{
	for (size_t i = 0; i < N; i++) {
		double angle = 2 * PI * cycles * (double)i / N;
		int16_t re = (int16_t)lround(2047 * amplitude * cos(angle));
		int16_t im = (int16_t)lround(2047 * amplitude * sin(angle));

		out[4 * i] = (uint8_t)((uint16_t)re & 0xffU);
		out[4 * i + 1] = (uint8_t)((uint16_t)re >> 8U);
		out[4 * i + 2] = (uint8_t)((uint16_t)im & 0xffU);
		out[4 * i + 3] = (uint8_t)((uint16_t)im >> 8U);
	}
}

static size_t strongest(const double *levels, size_t count)
{
	size_t best = 0;

	for (size_t i = 1; i < count; i++)
		if (levels[i] > levels[best])
			best = i;
	return best;
}

static void test_tone_is_at_its_frequency_and_level(void)
{
	static uint8_t samples[4 * N];
	static double levels[N];
	struct sdr_gpd_spectrum spectrum;

	/* Above the centre, at full scale. */
	sdr_gpd_spectrum_reset(&spectrum);
	CHECK(sdr_gpd_spectrum_levels(&spectrum, levels, N) == 0);
	tone_cu8(samples, 100, 1);
	CHECK(
	    sdr_gpd_spectrum_update(&spectrum, SDR_GPD_FORMAT_CU8, samples, N));
	CHECK(spectrum.frames == 1);
	CHECK(sdr_gpd_spectrum_levels(&spectrum, levels, N) == N);
	CHECK(strongest(levels, N) == N / 2 + 100);
	CHECK(fabs(levels[N / 2 + 100]) < 0.2);
	/* Far from the tone there is the noise of 8 bits only. */
	CHECK(levels[N / 2 - 200] < -60);

	/* Under the centre, at half the scale: 6 dB less. */
	sdr_gpd_spectrum_reset(&spectrum);
	tone_cs16(samples, -37, 0.5);
	CHECK(sdr_gpd_spectrum_update(&spectrum, SDR_GPD_FORMAT_CS16_Q11,
				      samples, N + 5));
	CHECK(sdr_gpd_spectrum_levels(&spectrum, levels, N) == N);
	CHECK(strongest(levels, N) == N / 2 - 37);
	CHECK(fabs(levels[N / 2 - 37] + 6.02) < 0.2);
	CHECK(levels[N / 2 + 200] < -90);
}

static void test_update_needs_a_whole_transform(void)
{
	static uint8_t samples[2 * N];
	struct sdr_gpd_spectrum spectrum;

	sdr_gpd_spectrum_reset(&spectrum);
	CHECK(!sdr_gpd_spectrum_update(&spectrum, SDR_GPD_FORMAT_CU8, samples,
				       N - 1));
	CHECK(!sdr_gpd_spectrum_update(&spectrum, 0, samples, N));
	CHECK(spectrum.frames == 0);
}

static void test_spectrum_is_smoothed(void)
{
	static uint8_t loud[2 * N], quiet[2 * N];
	static double levels[N];
	struct sdr_gpd_spectrum spectrum;
	double first, second;

	tone_cu8(loud, 10, 1);
	tone_cu8(quiet, 10, 0.1);
	sdr_gpd_spectrum_reset(&spectrum);
	sdr_gpd_spectrum_update(&spectrum, SDR_GPD_FORMAT_CU8, loud, N);
	sdr_gpd_spectrum_levels(&spectrum, levels, N);
	first = levels[N / 2 + 10];
	/* A weaker transform pulls the level down, not all the way. */
	sdr_gpd_spectrum_update(&spectrum, SDR_GPD_FORMAT_CU8, quiet, N);
	sdr_gpd_spectrum_levels(&spectrum, levels, N);
	second = levels[N / 2 + 10];
	CHECK(second < first - 1 && second > -20 + 1);
	for (int i = 0; i < 40; i++)
		sdr_gpd_spectrum_update(&spectrum, SDR_GPD_FORMAT_CU8, quiet,
					N);
	sdr_gpd_spectrum_levels(&spectrum, levels, N);
	CHECK(fabs(levels[N / 2 + 10] + 20) < 0.5);
	CHECK(spectrum.frames == 42);
}

static void test_reduce_keeps_the_peaks(void)
{
	static const double values[] = {1, 2, 9, 3, 4, 5, 8, 0, 7};
	double out[9];

	CHECK(sdr_gpd_levels_reduce(values, 9, out, 3) == 3);
	CHECK(out[0] == 9 && out[1] == 5 && out[2] == 8);
	/* Never more values than there are. */
	CHECK(sdr_gpd_levels_reduce(values, 9, out, 20) == 9);
	for (int i = 0; i < 9; i++)
		CHECK(out[i] == values[i]);
	/* Groups of unequal sizes cover every value once. */
	CHECK(sdr_gpd_levels_reduce(values, 9, out, 2) == 2);
	CHECK(out[0] == 9 && out[1] == 8);
	CHECK(sdr_gpd_levels_reduce(values, 9, out, 0) == 0);
}

static void test_levels(void)
{
	static uint8_t samples[2 * N];
	static double levels[N];
	struct sdr_gpd_spectrum spectrum;

	CHECK(sdr_gpd_power_db(1) == 0);
	CHECK(fabs(sdr_gpd_power_db(0.01) + 20) < 1e-9);
	CHECK(sdr_gpd_power_db(0) == SDR_GPD_FLOOR_DB);
	CHECK(sdr_gpd_power_db(1e-30) == SDR_GPD_FLOOR_DB);
	/* A narrow signal survives a display of 64 columns. */
	sdr_gpd_spectrum_reset(&spectrum);
	tone_cu8(samples, 300, 1);
	sdr_gpd_spectrum_update(&spectrum, SDR_GPD_FORMAT_CU8, samples, N);
	CHECK(sdr_gpd_spectrum_levels(&spectrum, levels, 64) == 64);
	CHECK(strongest(levels, 64) == (N / 2 + 300) / 16);
	CHECK(fabs(levels[(N / 2 + 300) / 16]) < 0.2);
}

int main(void)
{
	test_formats();
	test_fft_matches_the_definition();
	test_fft_of_simple_signals();
	test_tone_is_at_its_frequency_and_level();
	test_update_needs_a_whole_transform();
	test_spectrum_is_smoothed();
	test_reduce_keeps_the_peaks();
	test_levels();
	if (failures)
		return 1;
	puts("spectrum tests passed");
	return 0;
}
