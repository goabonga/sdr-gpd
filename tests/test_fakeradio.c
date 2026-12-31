/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fakeradio.h"
#include "fixture.h"

#include <errno.h>
#include <time.h>

#define N SDR_GPD_FFT_SIZE

static const struct sdr_gpd_backend *fake = &sdr_gpd_backend_fake;

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void test_list(void)
{
	struct sdr_gpd_device devices[4];

	CHECK(strcmp(fake->kind, "fake") == 0);
	/* Without the variable, or with a file that is not there. */
	unsetenv(SDR_GPD_FAKE_ENV);
	CHECK(fake->list(devices, 4) == 0);
	setenv(SDR_GPD_FAKE_ENV, "", 1);
	CHECK(fake->list(devices, 4) == 0);
	setenv(SDR_GPD_FAKE_ENV, fixture_path("devices"), 1);
	CHECK(fake->list(devices, 4) == 0);

	fixture_put("devices", "# two receivers\n"
			       "0001 Fake dongle one\n"
			       "\n"
			       "0002\n");
	CHECK(fake->list(devices, 4) == 2);
	CHECK(strcmp(devices[0].serial, "0001") == 0);
	CHECK(strcmp(devices[0].name, "Fake dongle one") == 0);
	CHECK(strcmp(devices[1].serial, "0002") == 0);
	CHECK(strcmp(devices[1].name, "Fake receiver") == 0);
	CHECK(fake->list(devices, 1) == 1);
}

static size_t strongest(const double *levels, size_t count)
{
	size_t best = 0;

	for (size_t i = 1; i < count; i++)
		if (levels[i] > levels[best])
			best = i;
	return best;
}

/* The bin and the level of the strongest signal the radio gives. */
static size_t receive(void *radio, double *level)
{
	static uint8_t samples[2 * N];
	static double levels[N];
	struct sdr_gpd_spectrum spectrum;
	size_t bin;

	sdr_gpd_spectrum_reset(&spectrum);
	CHECK(fake->read(radio, samples, N) == N);
	CHECK(
	    sdr_gpd_spectrum_update(&spectrum, SDR_GPD_FORMAT_CU8, samples, N));
	sdr_gpd_spectrum_levels(&spectrum, levels, N);
	bin = strongest(levels, N);
	*level = levels[bin];
	return bin;
}

static void test_signal(void)
{
	struct sdr_gpd_tuning tuning = {100000000ULL, 1024000, 20, false};
	struct sdr_gpd_limits limits;
	char message[64] = "";
	void *radio = NULL;
	int format = 0;
	double level;

	fixture_put("devices", "0001 Fake dongle one\n");
	CHECK(fake->open("0009", 0, &radio, message, sizeof(message)) ==
	      ENODEV);
	CHECK(strcmp(message, "no fake receiver 0009") == 0);
	CHECK(fake->open("0001", 1, &radio, message, sizeof(message)) ==
	      ENODEV);
	CHECK(fake->open("0001", 0, &radio, message, sizeof(message)) == 0);
	if (!radio)
		return;
	fake->describe(radio, &limits, &format);
	CHECK(format == SDR_GPD_FORMAT_CU8);
	CHECK(limits.frequency_min == 24000000ULL);
	CHECK(limits.frequency_max == 1766000000ULL);
	CHECK(limits.rate_min == 225001 && limits.rate_max == 3200000);
	CHECK(limits.gain_min == 0 && limits.gain_max == 49.6);

	/* As opened: 100 MHz, 2 Msps, the gain left to the device. The
	 * carrier is 200 kHz above the centre, at half the scale. */
	CHECK(receive(radio, &level) == N / 2 + 102);
	CHECK(fabs(level + 6.02) < 1.5);

	/* 1000 Hz a bin: the carrier is 200 bins above the centre, and at
	 * 20 dB at half the scale too. */
	CHECK(fake->tune(radio, &tuning, message, sizeof(message)) == 0);
	CHECK(receive(radio, &level) == N / 2 + 200);
	CHECK(fabs(level + 6.02) < 0.5);
	/* 20 dB less gain is 20 dB less signal. */
	tuning.gain = 0;
	CHECK(fake->tune(radio, &tuning, message, sizeof(message)) == 0);
	CHECK(receive(radio, &level) == N / 2 + 200);
	CHECK(fabs(level + 26.02) < 0.5);
	/* Tuned above the carrier, it is under the centre. */
	tuning.frequency = 100400000ULL;
	CHECK(fake->tune(radio, &tuning, message, sizeof(message)) == 0);
	CHECK(receive(radio, &level) == N / 2 - 200);
	/* Out of the band, there is noise only. */
	tuning.frequency = 433000000ULL;
	CHECK(fake->tune(radio, &tuning, message, sizeof(message)) == 0);
	receive(radio, &level);
	CHECK(level < -50);
	fake->close(radio);
}

static void test_tuning_limits(void)
{
	struct sdr_gpd_tuning tuning = {100000000ULL, 1024000, 99, false};
	char message[64] = "";
	void *radio = NULL;

	fixture_put("devices", "0001 Fake dongle one\n");
	CHECK(fake->open("0001", 0, &radio, message, sizeof(message)) == 0);
	if (!radio)
		return;
	/* A gain out of range is brought back, and said. */
	CHECK(fake->tune(radio, &tuning, message, sizeof(message)) == 0);
	CHECK(tuning.gain == 49.6);
	tuning.gain = -5;
	CHECK(fake->tune(radio, &tuning, message, sizeof(message)) == 0);
	CHECK(tuning.gain == 0);
	tuning.frequency = 1000;
	CHECK(fake->tune(radio, &tuning, message, sizeof(message)) == ERANGE);
	CHECK(strcmp(message, "frequency out of range") == 0);
	tuning.frequency = 2000000000ULL;
	CHECK(fake->tune(radio, &tuning, message, sizeof(message)) == ERANGE);
	tuning.frequency = 100000000ULL;
	tuning.rate = 100;
	CHECK(fake->tune(radio, &tuning, message, sizeof(message)) == ERANGE);
	CHECK(strcmp(message, "sample rate out of range") == 0);
	tuning.rate = 4000000;
	CHECK(fake->tune(radio, &tuning, message, sizeof(message)) == ERANGE);
	fake->close(radio);
}

static void test_pace_and_unplugging(void)
{
	static uint8_t samples[2 * 25600];
	struct sdr_gpd_tuning tuning = {100000000ULL, 256000, 20, false};
	char message[64] = "";
	void *radio = NULL;
	double started;

	fixture_put("devices", "0001 Fake dongle one\n0001 Its twin\n");
	CHECK(fake->open("0001", 1, &radio, message, sizeof(message)) == 0);
	if (!radio)
		return;
	CHECK(fake->tune(radio, &tuning, message, sizeof(message)) == 0);
	/* Two tenths of a second of samples take that long to come. */
	started = now();
	CHECK(fake->read(radio, samples, 25600) == 25600);
	CHECK(fake->read(radio, samples, 25600) == 25600);
	CHECK(now() - started > 0.15);
	CHECK(now() - started < 2);
	/* The twin is unplugged: the first one alone is not it. */
	fixture_put("devices", "0001 Fake dongle one\n");
	CHECK(fake->read(radio, samples, 256) == -ENODEV);
	fake->close(radio);
}

int main(void)
{
	fixture_init();
	test_list();
	test_signal();
	test_tuning_limits();
	test_pace_and_unplugging();
	unsetenv(SDR_GPD_FAKE_ENV);
	fixture_free();
	if (failures)
		return 1;
	puts("fake radio tests passed");
	return 0;
}
