/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "units.h"

static void test_frequency(void)
{
	char text[32];

	sdr_gpd_format_frequency(100200000ULL, text, sizeof(text));
	CHECK(strcmp(text, "100.200000 MHz") == 0);
	sdr_gpd_format_frequency(433920001ULL, text, sizeof(text));
	CHECK(strcmp(text, "433.920001 MHz") == 0);
	sdr_gpd_format_frequency(0, text, sizeof(text));
	CHECK(strcmp(text, "0.000000 MHz") == 0);
	sdr_gpd_format_frequency(999999ULL, text, sizeof(text));
	CHECK(strcmp(text, "0.999999 MHz") == 0);
	/* A bladeRF 2.0 goes to 6 GHz. */
	sdr_gpd_format_frequency(6000000000ULL, text, sizeof(text));
	CHECK(strcmp(text, "6000.000000 MHz") == 0);
	/* A buffer too short is cut, not overrun. */
	sdr_gpd_format_frequency(100200000ULL, text, 8);
	CHECK(strcmp(text, "100.200") == 0);
}

static void test_gain(void)
{
	struct sdr_gpd_tuning tuning = {.gain = 19.7, .automatic = false};
	char text[32];

	sdr_gpd_format_gain(&tuning, text, sizeof(text));
	CHECK(strcmp(text, "19.7 dB") == 0);
	tuning.gain = -4;
	sdr_gpd_format_gain(&tuning, text, sizeof(text));
	CHECK(strcmp(text, "-4.0 dB") == 0);
	tuning.automatic = true;
	sdr_gpd_format_gain(&tuning, text, sizeof(text));
	CHECK(strcmp(text, "automatic") == 0);
}

static void test_edges(void)
{
	struct sdr_gpd_tuning tuning = {.frequency = 100000000ULL,
					.rate = 2000000};
	uint64_t low, high;

	sdr_gpd_band_edges(&tuning, &low, &high);
	CHECK(low == 99000000ULL && high == 101000000ULL);
	/* A band wider than its centre is high starts at zero. */
	tuning.frequency = 500000;
	sdr_gpd_band_edges(&tuning, &low, &high);
	CHECK(low == 0 && high == 1500000ULL);
}

int main(void)
{
	test_frequency();
	test_gain();
	test_edges();
	if (failures)
		return 1;
	puts("units tests passed");
	return 0;
}
