/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "waterfall.h"

static struct sdr_gpd_waterfall waterfall;
static double out[SDR_GPD_WATERFALL_ROWS * SDR_GPD_FFT_SIZE];

static void test_newest_first(void)
{
	const double first[] = {1, 2, 3, 4}, second[] = {5, 6, 7, 8};

	sdr_gpd_waterfall_reset(&waterfall);
	sdr_gpd_waterfall_render(&waterfall, 2, 4, out);
	for (size_t i = 0; i < 8; i++)
		CHECK(isnan(out[i]));
	sdr_gpd_waterfall_push(&waterfall, first, 4);
	sdr_gpd_waterfall_push(&waterfall, second, 4);
	/* An empty spectrum is no row. */
	sdr_gpd_waterfall_push(&waterfall, second, 0);
	CHECK(waterfall.kept == 2);
	sdr_gpd_waterfall_render(&waterfall, 3, 4, out);
	CHECK(out[0] == 5 && out[1] == 6 && out[2] == 7 && out[3] == 8);
	CHECK(out[4] == 1 && out[5] == 2 && out[6] == 3 && out[7] == 4);
	/* Nothing older. */
	for (size_t i = 8; i < 12; i++)
		CHECK(isnan(out[i]));
	sdr_gpd_waterfall_reset(&waterfall);
	sdr_gpd_waterfall_render(&waterfall, 1, 4, out);
	CHECK(isnan(out[0]) && waterfall.kept == 0);
}

static void test_widths(void)
{
	const double levels[] = {-80, -10, -80, -80, -70, -80, -80, -20};

	sdr_gpd_waterfall_reset(&waterfall);
	sdr_gpd_waterfall_push(&waterfall, levels, 8);
	/* Narrower: the highest of what a column stands for, so that a
	 * narrow signal stays. */
	sdr_gpd_waterfall_render(&waterfall, 1, 4, out);
	CHECK(out[0] == -10 && out[1] == -80 && out[2] == -70 && out[3] == -20);
	sdr_gpd_waterfall_render(&waterfall, 1, 3, out);
	CHECK(out[0] == -10 && out[1] == -70 && out[2] == -20);
	sdr_gpd_waterfall_render(&waterfall, 1, 1, out);
	CHECK(out[0] == -10);
	/* Wider: a level fills the columns it spans. */
	sdr_gpd_waterfall_render(&waterfall, 1, 16, out);
	CHECK(out[0] == -80 && out[1] == -80 && out[2] == -10 && out[3] == -10);
	CHECK(out[14] == -20 && out[15] == -20);
	/* Spectra of several widths, as after the terminal was resized. */
	sdr_gpd_waterfall_push(&waterfall, levels, 2);
	sdr_gpd_waterfall_render(&waterfall, 2, 4, out);
	CHECK(out[0] == -80 && out[1] == -80 && out[2] == -10 && out[3] == -10);
	CHECK(out[4] == -10 && out[7] == -20);
}

static void test_the_oldest_is_replaced(void)
{
	double level[SDR_GPD_FFT_SIZE + 8];

	sdr_gpd_waterfall_reset(&waterfall);
	for (int i = 0; i < SDR_GPD_WATERFALL_ROWS + 3; i++) {
		level[0] = i;
		sdr_gpd_waterfall_push(&waterfall, level, 1);
	}
	CHECK(waterfall.kept == SDR_GPD_WATERFALL_ROWS);
	sdr_gpd_waterfall_render(&waterfall, SDR_GPD_WATERFALL_ROWS, 1, out);
	CHECK(out[0] == SDR_GPD_WATERFALL_ROWS + 2);
	CHECK(out[1] == SDR_GPD_WATERFALL_ROWS + 1);
	CHECK(out[SDR_GPD_WATERFALL_ROWS - 1] == 3);
	/* A spectrum too wide is cut, not written past its row. */
	for (size_t i = 0; i < SDR_GPD_FFT_SIZE + 8; i++)
		level[i] = (double)i;
	sdr_gpd_waterfall_push(&waterfall, level, SDR_GPD_FFT_SIZE + 8);
	sdr_gpd_waterfall_render(&waterfall, 1, SDR_GPD_FFT_SIZE, out);
	CHECK(out[SDR_GPD_FFT_SIZE - 1] == SDR_GPD_FFT_SIZE - 1);
}

int main(void)
{
	test_newest_first();
	test_widths();
	test_the_oldest_is_replaced();
	if (failures)
		return 1;
	puts("waterfall tests passed");
	return 0;
}
