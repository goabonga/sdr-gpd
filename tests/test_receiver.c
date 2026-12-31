/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fakeradio.h"
#include "fixture.h"
#include "receiver.h"

#include <errno.h>
#include <time.h>

#define N SDR_GPD_FFT_SIZE
#define MIB 1048576U

static const struct sdr_gpd_backend *fake = &sdr_gpd_backend_fake;
static const struct sdr_gpd_device device = {
    .id = "fake:0001", .kind = "fake", .name = "Fake dongle", .serial = "0001"};
static struct sdr_gpd_state state;

static void nap(void)
{
	struct timespec ts = {.tv_nsec = 10000000};

	nanosleep(&ts, NULL);
}

static size_t strongest(void)
{
	size_t best = 0;

	for (size_t i = 1; i < state.level_count; i++)
		if (state.levels[i] > state.levels[best])
			best = i;
	return best;
}

/* Reports until the strongest of all the bins is the one expected. */
static bool tone_at(struct sdr_gpd_receiver *r, size_t bin)
{
	for (int i = 0; i < 500; i++) {
		sdr_gpd_receiver_report(r, &state, N);
		if (state.level_count == N && strongest() == bin)
			return true;
		nap();
	}
	return false;
}

static uint64_t free_plenty(const char *directory)
{
	(void)directory;
	return 1ULL << 40U;
}

static long size_of(const char *path)
{
	struct stat st;

	return stat(path, &st) == 0 ? (long)st.st_size : -1;
}

static void test_block(void)
{
	CHECK(sdr_gpd_receiver_block(2000000) == 102400);
	CHECK(sdr_gpd_receiver_block(2400000) == 122880);
	CHECK(sdr_gpd_receiver_block(225001) == 12288);
	/* Never less than a transform, never more than 4 MiB of samples. */
	CHECK(sdr_gpd_receiver_block(1000) == 4096);
	CHECK(sdr_gpd_receiver_block(0) == 4096);
	CHECK(sdr_gpd_receiver_block(61440000) == 1048576);
}

static void test_without_a_device(void)
{
	struct sdr_gpd_receiver r;
	struct sdr_gpd_tuning tuning = {100000000ULL, 1024000, 0, true};
	struct sdr_gpd_capture_options options = {.directory = fixture_root,
						  .limit = MIB};
	char message[160] = "?";

	sdr_gpd_receiver_init(&r);
	CHECK(!sdr_gpd_receiver_lost(&r));
	CHECK(sdr_gpd_receiver_tune(&r, &tuning, message, sizeof(message)) ==
	      ENODEV);
	CHECK(strcmp(message, "no device is in use") == 0);
	CHECK(sdr_gpd_receiver_capture(&r, &options, 0) == ENODEV);
	sdr_gpd_receiver_capture_stop(&r, SDR_GPD_CAPTURE_STOPPED);
	memset(&state, 0xff, sizeof(state));
	sdr_gpd_receiver_report(&r, &state, N);
	CHECK(state.receiver.id[0] == '\0' && state.level_count == 0);
	CHECK(!state.capture.active && state.capture.end == 0);
	sdr_gpd_receiver_close(&r);

	/* A device that is not there. */
	fixture_put("devices", "");
	CHECK(sdr_gpd_receiver_open(&r, fake, &device, 0, message,
				    sizeof(message)) == ENODEV);
	CHECK(strcmp(message, "no fake receiver 0001") == 0);
	CHECK(r.radio == NULL);
}

static void test_receiving_and_tuning(void)
{
	struct sdr_gpd_receiver r;
	struct sdr_gpd_tuning tuning = {100000000ULL, 1024000, 20, false};
	char message[160] = "?";

	fixture_put("devices", "0001 Fake dongle\n");
	sdr_gpd_receiver_init(&r);
	CHECK(sdr_gpd_receiver_open(&r, fake, &device, 0, message,
				    sizeof(message)) == 0);
	CHECK(message[0] == '\0');
	CHECK(sdr_gpd_receiver_open(&r, fake, &device, 0, message,
				    sizeof(message)) == EBUSY);
	/* The defaults: 100 MHz, 2 Msps, the gain left to the device; the
	 * carrier of the fake is 200 kHz above. */
	CHECK(tone_at(&r, N / 2 + 102));
	CHECK(strcmp(state.receiver.id, "fake:0001") == 0);
	CHECK(state.receiver.error == 0);
	CHECK(state.receiver.tuning.frequency == SDR_GPD_DEFAULT_FREQUENCY);
	CHECK(state.receiver.tuning.rate == SDR_GPD_DEFAULT_RATE);
	CHECK(state.receiver.tuning.automatic);
	CHECK(state.receiver.limits.rate_max == 3200000);
	CHECK(state.receiver.format == SDR_GPD_FORMAT_CU8);
	CHECK(state.receiver.samples >= N);

	CHECK(sdr_gpd_receiver_tune(&r, &tuning, message, sizeof(message)) ==
	      0);
	CHECK(tone_at(&r, N / 2 + 200));
	CHECK(state.receiver.tuning.rate == 1024000);
	CHECK(state.receiver.tuning.gain == 20);
	CHECK(!state.receiver.tuning.automatic);
	/* Fewer levels when the display is narrower. */
	sdr_gpd_receiver_report(&r, &state, 64);
	CHECK(state.level_count == 64 && strongest() == (N / 2 + 200) / 16);
	sdr_gpd_receiver_report(&r, &state, 100000);
	CHECK(state.level_count == N);

	/* What the device refuses is said, and nothing changes. */
	tuning.frequency = 1000;
	CHECK(sdr_gpd_receiver_tune(&r, &tuning, message, sizeof(message)) ==
	      ERANGE);
	CHECK(strcmp(message, "frequency out of range") == 0);
	sdr_gpd_receiver_report(&r, &state, N);
	CHECK(state.receiver.tuning.frequency == 100000000ULL);
	/* What the device changes is reported as it took it. */
	tuning.frequency = 100400000ULL;
	tuning.gain = 80;
	CHECK(sdr_gpd_receiver_tune(&r, &tuning, message, sizeof(message)) ==
	      0);
	CHECK(tone_at(&r, N / 2 - 200));
	CHECK(state.receiver.tuning.gain == 49.6);

	sdr_gpd_receiver_close(&r);
	sdr_gpd_receiver_report(&r, &state, N);
	CHECK(state.receiver.id[0] == '\0' && state.level_count == 0);
	CHECK(state.receiver.error == 0 && state.receiver.samples == 0);
	CHECK(!sdr_gpd_receiver_lost(&r));
	/* Closed twice, and opened again. */
	sdr_gpd_receiver_close(&r);
	CHECK(sdr_gpd_receiver_open(&r, fake, &device, 0, message,
				    sizeof(message)) == 0);
	CHECK(tone_at(&r, N / 2 + 102));
	sdr_gpd_receiver_close(&r);
}

static void test_capture(void)
{
	struct sdr_gpd_receiver r;
	struct sdr_gpd_tuning tuning = {100000000ULL, 1024000, 20, false};
	struct sdr_gpd_capture_options options = {
	    .directory = fixture_root, .limit = MIB, .free_bytes = free_plenty};
	char message[160], path[SDR_GPD_PATH_MAX];
	uint64_t samples;

	fixture_put("devices", "0001 Fake dongle\n");
	sdr_gpd_receiver_init(&r);
	CHECK(sdr_gpd_receiver_open(&r, fake, &device, 0, message,
				    sizeof(message)) == 0);
	CHECK(sdr_gpd_receiver_tune(&r, &tuning, message, sizeof(message)) ==
	      0);
	CHECK(sdr_gpd_receiver_capture(&r, &options, 1798718400.0) == 0);
	CHECK(sdr_gpd_receiver_capture(&r, &options, 1798718400.0) == EBUSY);
	sdr_gpd_receiver_report(&r, &state, N);
	CHECK(state.capture.active && state.capture.limit == MIB);
	CHECK(strstr(state.capture.path,
		     "/sdr-gpd_20261231T120000Z_100000000Hz_1024000sps."
		     "sigmf-data") != NULL);
	snprintf(path, sizeof(path), "%s", state.capture.path);

	/* The band cannot move under a capture; the gain can. */
	tuning.frequency = 101000000ULL;
	CHECK(sdr_gpd_receiver_tune(&r, &tuning, message, sizeof(message)) ==
	      EBUSY);
	CHECK(strstr(message, "a capture is running") != NULL);
	tuning.frequency = 100000000ULL;
	tuning.rate = 2048000;
	CHECK(sdr_gpd_receiver_tune(&r, &tuning, message, sizeof(message)) ==
	      EBUSY);
	tuning.rate = 1024000;
	tuning.gain = 10;
	CHECK(sdr_gpd_receiver_tune(&r, &tuning, message, sizeof(message)) ==
	      0);

	/* 1 MiB is half a second of samples: the capture ends by itself,
	 * and the device goes on receiving. */
	for (int i = 0; i < 500 && state.capture.active; i++) {
		nap();
		sdr_gpd_receiver_report(&r, &state, N);
	}
	CHECK(!state.capture.active);
	CHECK(state.capture.end == SDR_GPD_CAPTURE_LIMIT);
	CHECK(state.capture.bytes == MIB);
	CHECK(size_of(path) == (long)MIB);
	samples = state.receiver.samples;
	for (int i = 0; i < 500 && state.receiver.samples == samples; i++) {
		nap();
		sdr_gpd_receiver_report(&r, &state, N);
	}
	CHECK(state.receiver.samples > samples);
	CHECK(strcmp(state.receiver.id, "fake:0001") == 0);

	/* A capture stopped on demand holds whole samples of the format. */
	CHECK(sdr_gpd_receiver_capture(&r, &options, 1798718460.0) == 0);
	sdr_gpd_receiver_report(&r, &state, N);
	for (int i = 0; i < 500 && state.capture.bytes == 0; i++) {
		nap();
		sdr_gpd_receiver_report(&r, &state, N);
	}
	sdr_gpd_receiver_capture_stop(&r, SDR_GPD_CAPTURE_STOPPED);
	sdr_gpd_receiver_report(&r, &state, N);
	CHECK(!state.capture.active);
	CHECK(state.capture.end == SDR_GPD_CAPTURE_STOPPED);
	CHECK(state.capture.bytes > 0 && state.capture.bytes % 2 == 0);
	CHECK(size_of(state.capture.path) == (long)state.capture.bytes);

	/* Closing the device ends the capture that runs. */
	CHECK(sdr_gpd_receiver_capture(&r, &options, 1798718520.0) == 0);
	sdr_gpd_receiver_close(&r);
	sdr_gpd_receiver_report(&r, &state, N);
	CHECK(!state.capture.active);
	CHECK(state.capture.end == SDR_GPD_CAPTURE_LOST);
}

static void test_unplugged(void)
{
	struct sdr_gpd_receiver r;
	struct sdr_gpd_tuning tuning = {100000000ULL, 1024000, 20, false};
	struct sdr_gpd_capture_options options = {.directory = fixture_root,
						  .limit = 64ULL * MIB,
						  .free_bytes = free_plenty};
	char message[160];

	fixture_put("devices", "0001 Fake dongle\n");
	sdr_gpd_receiver_init(&r);
	CHECK(sdr_gpd_receiver_open(&r, fake, &device, 0, message,
				    sizeof(message)) == 0);
	CHECK(sdr_gpd_receiver_capture(&r, &options, 1798718580.0) == 0);
	CHECK(tone_at(&r, N / 2 + 102));
	CHECK(!sdr_gpd_receiver_lost(&r));

	fixture_put("devices", "");
	for (int i = 0; i < 500 && !sdr_gpd_receiver_lost(&r); i++)
		nap();
	CHECK(sdr_gpd_receiver_lost(&r));
	sdr_gpd_receiver_report(&r, &state, N);
	CHECK(state.receiver.error == ENODEV);
	CHECK(strstr(state.receiver.message,
		     "Fake dongle stopped giving samples") != NULL);
	CHECK(!state.capture.active);
	CHECK(state.capture.end == SDR_GPD_CAPTURE_LOST);
	/* A lost device takes no order. */
	CHECK(sdr_gpd_receiver_tune(&r, &tuning, message, sizeof(message)) ==
	      ENODEV);
	CHECK(sdr_gpd_receiver_capture(&r, &options, 1798718640.0) == ENODEV);

	/* Closed, the daemon still knows why it lost it. */
	sdr_gpd_receiver_close(&r);
	CHECK(!sdr_gpd_receiver_lost(&r));
	sdr_gpd_receiver_report(&r, &state, N);
	CHECK(state.receiver.id[0] == '\0');
	CHECK(state.receiver.error == ENODEV);
	/* Plugged in again, it is opened anew and the error forgotten. */
	fixture_put("devices", "0001 Fake dongle\n");
	CHECK(sdr_gpd_receiver_open(&r, fake, &device, 0, message,
				    sizeof(message)) == 0);
	sdr_gpd_receiver_report(&r, &state, N);
	CHECK(state.receiver.error == 0 && state.receiver.message[0] == '\0');
	sdr_gpd_receiver_close(&r);
}

int main(void)
{
	fixture_init();
	setenv(SDR_GPD_FAKE_ENV, fixture_path("devices"), 1);
	test_block();
	test_without_a_device();
	test_receiving_and_tuning();
	test_capture();
	test_unplugged();
	unsetenv(SDR_GPD_FAKE_ENV);
	fixture_free();
	if (failures)
		return 1;
	puts("receiver tests passed");
	return 0;
}
