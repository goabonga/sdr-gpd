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

static void test_size(void)
{
	char text[32];

	sdr_gpd_format_size(0, text, sizeof(text));
	CHECK(strcmp(text, "0 B") == 0);
	sdr_gpd_format_size(1023, text, sizeof(text));
	CHECK(strcmp(text, "1023 B") == 0);
	sdr_gpd_format_size(1536, text, sizeof(text));
	CHECK(strcmp(text, "1.5 KiB") == 0);
	sdr_gpd_format_size(8396800ULL, text, sizeof(text));
	CHECK(strcmp(text, "8.0 MiB") == 0);
	sdr_gpd_format_size(1073741824ULL, text, sizeof(text));
	CHECK(strcmp(text, "1.00 GiB") == 0);
	sdr_gpd_format_size(1610612736ULL, text, sizeof(text));
	CHECK(strcmp(text, "1.50 GiB") == 0);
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

static void test_steps(void)
{
	const struct sdr_gpd_limits limits = {.frequency_min = 24000000ULL,
					      .frequency_max = 1766000000ULL,
					      .gain_min = 0,
					      .gain_max = 49.6};
	struct sdr_gpd_tuning tuning = {.frequency = 100000000ULL,
					.rate = 2000000,
					.gain = 20,
					.automatic = true};

	/* A tenth of the band at a time. */
	sdr_gpd_tuning_step_frequency(&tuning, &limits, 1);
	CHECK(tuning.frequency == 100200000ULL);
	sdr_gpd_tuning_step_frequency(&tuning, &limits, -2);
	CHECK(tuning.frequency == 99800000ULL);
	CHECK(tuning.automatic && tuning.gain == 20);
	/* Never past what the receiver accepts. */
	tuning.frequency = 24100000ULL;
	sdr_gpd_tuning_step_frequency(&tuning, &limits, -1);
	CHECK(tuning.frequency == 24000000ULL);
	tuning.frequency = 100000;
	sdr_gpd_tuning_step_frequency(&tuning, &limits, -1);
	CHECK(tuning.frequency == 24000000ULL);
	tuning.frequency = 1765900000ULL;
	sdr_gpd_tuning_step_frequency(&tuning, &limits, 1);
	CHECK(tuning.frequency == 1766000000ULL);
	/* A rate too low to have a tenth still moves. */
	tuning.frequency = 100000000ULL;
	tuning.rate = 5;
	sdr_gpd_tuning_step_frequency(&tuning, &limits, 1);
	CHECK(tuning.frequency == 100000001ULL);

	/* Stepping the gain takes it back from the receiver. */
	sdr_gpd_tuning_step_gain(&tuning, &limits, 1);
	CHECK(tuning.gain == 21 && !tuning.automatic);
	sdr_gpd_tuning_step_gain(&tuning, &limits, -1);
	CHECK(tuning.gain == 20);
	tuning.gain = 49;
	sdr_gpd_tuning_step_gain(&tuning, &limits, 1);
	CHECK(tuning.gain == 49.6);
	tuning.gain = 0.5;
	sdr_gpd_tuning_step_gain(&tuning, &limits, -1);
	CHECK(tuning.gain == 0);
}

int main(void)
{
	test_frequency();
	test_size();
	test_gain();
	test_edges();
	test_steps();
	if (failures)
		return 1;
	puts("units tests passed");
	return 0;
}
