/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "daemon.h"
#include "fakeradio.h"
#include "fixture.h"

#include <errno.h>
#include <time.h>

#define MIB 1048576U

static const struct sdr_gpd_backend *const backends[] = {&sdr_gpd_backend_fake};
static struct sdr_gpd_state state;

static uint64_t free_plenty(const char *directory)
{
	(void)directory;
	return 1ULL << 40U;
}

static double monotonic(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void nap(void)
{
	struct timespec ts = {.tv_nsec = 10000000};

	nanosleep(&ts, NULL);
}

static void start(struct sdr_gpd_daemon *daemon, double idle)
{
	struct sdr_gpd_capture_options capture = {.directory = fixture_root,
						  .limit = 64ULL * MIB,
						  .free_bytes = free_plenty};

	sdr_gpd_daemon_init(daemon, backends, 1, &capture, idle);
}

/* Sends a frame to the daemon and reads its state; false without an
 * answer. */
static bool ask(struct sdr_gpd_daemon *daemon, int type,
		const struct sdr_gpd_wire *payload)
{
	struct sdr_gpd_wire answer;
	struct sdr_gpd_reader request;
	bool answered;

	sdr_gpd_wire_init(&answer);
	sdr_gpd_reader_init(&request, payload ? payload->data : NULL,
			    payload ? payload->size : 0);
	answered = sdr_gpd_daemon_handle(daemon, type, &request, &answer) ==
		   SDR_GPD_FRAME_STATE;
	if (answered)
		CHECK(sdr_gpd_state_decode(&state, answer.data, answer.size));
	else
		CHECK(answer.size == 0);
	sdr_gpd_wire_free(&answer);
	return answered;
}

static bool ask_state(struct sdr_gpd_daemon *daemon)
{
	return ask(daemon, SDR_GPD_FRAME_STATE_REQUEST, NULL);
}

static bool ask_number(struct sdr_gpd_daemon *daemon, int type, uint32_t value)
{
	struct sdr_gpd_wire w;
	bool answered;

	sdr_gpd_wire_init(&w);
	sdr_gpd_put_u32(&w, value);
	answered = ask(daemon, type, &w);
	sdr_gpd_wire_free(&w);
	return answered;
}

static bool ask_select(struct sdr_gpd_daemon *daemon, const char *id)
{
	struct sdr_gpd_wire w;
	bool answered;

	sdr_gpd_wire_init(&w);
	sdr_gpd_put_str(&w, id);
	answered = ask(daemon, SDR_GPD_FRAME_SELECT, &w);
	sdr_gpd_wire_free(&w);
	return answered;
}

static bool ask_tune(struct sdr_gpd_daemon *daemon, uint64_t frequency,
		     uint32_t rate, double gain)
{
	struct sdr_gpd_tuning tuning = {frequency, rate, gain, false};
	struct sdr_gpd_wire w;
	bool answered;

	sdr_gpd_wire_init(&w);
	sdr_gpd_tuning_encode(&w, &tuning);
	answered = ask(daemon, SDR_GPD_FRAME_TUNE, &w);
	sdr_gpd_wire_free(&w);
	return answered;
}

/* Asks for the state until the device gave a spectrum. */
static bool wait_for_levels(struct sdr_gpd_daemon *daemon)
{
	for (int i = 0; i < 500; i++) {
		CHECK(ask_state(daemon));
		if (state.level_count)
			return true;
		nap();
	}
	return false;
}

static void test_devices(void)
{
	struct sdr_gpd_daemon daemon;

	fixture_put("devices", "");
	start(&daemon, 0);
	CHECK(!sdr_gpd_daemon_scan(&daemon));
	CHECK(ask_state(&daemon));
	CHECK(state.device_count == 0 && state.receiver.id[0] == '\0');
	CHECK(state.level_count == 0 && state.result == 0);
	CHECK(state.time > 1700000000.0);

	fixture_put("devices", "0001 Fake dongle\n0002 Other dongle\n");
	CHECK(sdr_gpd_daemon_scan(&daemon));
	CHECK(!sdr_gpd_daemon_scan(&daemon));
	CHECK(ask_state(&daemon));
	CHECK(state.device_count == 2);
	CHECK(strcmp(state.devices[0].id, "fake:0001") == 0);
	CHECK(strcmp(state.devices[0].name, "Fake dongle") == 0);
	CHECK(strcmp(state.devices[1].id, "fake:0002") == 0);

	fixture_put("devices", "0002 Other dongle\n");
	CHECK(sdr_gpd_daemon_scan(&daemon));
	CHECK(ask_state(&daemon));
	CHECK(state.device_count == 1);
	CHECK(strcmp(state.devices[0].id, "fake:0002") == 0);
	/* A frame of an unknown type gets no answer. */
	CHECK(!ask(&daemon, 99, NULL));
	sdr_gpd_daemon_free(&daemon);
}

static void test_select_and_tune(void)
{
	struct sdr_gpd_daemon daemon;
	struct sdr_gpd_wire bad;

	fixture_put("devices", "0001 Fake dongle\n0002 Other dongle\n");
	start(&daemon, 0);
	sdr_gpd_daemon_scan(&daemon);

	/* Nothing is received before a client asks. */
	CHECK(ask_tune(&daemon, 100000000ULL, 1024000, 20));
	CHECK(state.result == ENODEV);
	CHECK(strcmp(state.result_message, "no device is in use") == 0);
	CHECK(ask_select(&daemon, "fake:0009"));
	CHECK(state.result == ENODEV);
	CHECK(strcmp(state.result_message, "no such device: fake:0009") == 0);
	CHECK(state.receiver.id[0] == '\0');

	CHECK(ask_select(&daemon, "fake:0001"));
	CHECK(state.result == 0 && state.result_message[0] == '\0');
	CHECK(strcmp(state.receiver.id, "fake:0001") == 0);
	CHECK(state.receiver.tuning.frequency == SDR_GPD_DEFAULT_FREQUENCY);
	/* Selecting it again changes nothing. */
	CHECK(ask_select(&daemon, "fake:0001"));
	CHECK(state.result == 0);
	CHECK(wait_for_levels(&daemon));
	CHECK(state.level_count == SDR_GPD_DEFAULT_BINS);

	/* As many levels as the client shows, from then on. */
	CHECK(ask_number(&daemon, SDR_GPD_FRAME_STATE_REQUEST, 64));
	CHECK(state.level_count == 64);
	CHECK(ask_tune(&daemon, 100000000ULL, 1024000, 20));
	CHECK(state.result == 0);
	CHECK(state.receiver.tuning.rate == 1024000);
	CHECK(state.receiver.tuning.gain == 20);
	CHECK(wait_for_levels(&daemon));
	CHECK(state.level_count == 64);
	CHECK(ask_number(&daemon, SDR_GPD_FRAME_STATE_REQUEST, 100000));
	CHECK(state.level_count == SDR_GPD_FFT_SIZE);
	CHECK(ask_number(&daemon, SDR_GPD_FRAME_STATE_REQUEST, 0));
	CHECK(state.result == EINVAL);

	/* What the device refuses is said. */
	CHECK(ask_tune(&daemon, 1000, 1024000, 20));
	CHECK(state.result == ERANGE);
	CHECK(strcmp(state.result_message, "frequency out of range") == 0);
	CHECK(state.receiver.tuning.frequency == 100000000ULL);
	/* Requests cut short. */
	sdr_gpd_wire_init(&bad);
	sdr_gpd_put_u32(&bad, 7);
	CHECK(ask(&daemon, SDR_GPD_FRAME_TUNE, &bad));
	CHECK(state.result == EINVAL);
	CHECK(strcmp(state.result_message, "bad request") == 0);
	CHECK(ask(&daemon, SDR_GPD_FRAME_SELECT, &bad));
	CHECK(state.result == EINVAL);
	CHECK(ask(&daemon, SDR_GPD_FRAME_CAPTURE, NULL));
	CHECK(state.result == EINVAL);
	CHECK(ask_number(&daemon, SDR_GPD_FRAME_CAPTURE, 2));
	CHECK(state.result == EINVAL);
	sdr_gpd_wire_free(&bad);

	/* Another device takes the place of the first, and none of both. */
	CHECK(ask_select(&daemon, "fake:0002"));
	CHECK(state.result == 0);
	CHECK(strcmp(state.receiver.id, "fake:0002") == 0);
	CHECK(state.receiver.tuning.rate == SDR_GPD_DEFAULT_RATE);
	CHECK(ask_select(&daemon, ""));
	CHECK(state.result == 0 && state.receiver.id[0] == '\0');
	CHECK(state.level_count == 0);
	CHECK(ask_select(&daemon, ""));
	CHECK(state.result == 0);
	sdr_gpd_daemon_free(&daemon);
}

static char *slurp(FILE *f)
{
	static char text[8192];
	size_t n = 0;

	if (fseek(f, 0, SEEK_SET) == 0)
		n = fread(text, 1, sizeof(text) - 1, f);
	text[n] = '\0';
	return text;
}

static void test_capture(void)
{
	struct sdr_gpd_daemon daemon;
	char path[SDR_GPD_PATH_MAX];
	FILE *log = tmpfile();
	const char *told;

	CHECK(log != NULL);
	if (!log)
		return;
	fixture_put("devices", "0001 Fake dongle\n0002 Other dongle\n");
	start(&daemon, 0);
	daemon.log = log;
	sdr_gpd_daemon_scan(&daemon);

	CHECK(ask_number(&daemon, SDR_GPD_FRAME_CAPTURE, 1));
	CHECK(state.result == ENODEV);
	CHECK(strcmp(state.result_message, "no device is in use") == 0);
	/* Stopping a capture that does not run is no error. */
	CHECK(ask_number(&daemon, SDR_GPD_FRAME_CAPTURE, 0));
	CHECK(state.result == 0);

	CHECK(ask_select(&daemon, "fake:0001"));
	CHECK(ask_number(&daemon, SDR_GPD_FRAME_CAPTURE, 1));
	CHECK(state.result == 0);
	CHECK(state.capture.active && state.capture.limit == 64ULL * MIB);
	CHECK(strncmp(state.capture.path, fixture_root, strlen(fixture_root)) ==
	      0);
	snprintf(path, sizeof(path), "%s", state.capture.path);
	CHECK(ask_number(&daemon, SDR_GPD_FRAME_CAPTURE, 1));
	CHECK(state.result == EBUSY);
	CHECK(strcmp(state.result_message, "a capture is already running") ==
	      0);

	/* The device stays while it captures. */
	CHECK(ask_select(&daemon, "fake:0002"));
	CHECK(state.result == EBUSY);
	CHECK(strstr(state.result_message, "a capture is running") != NULL);
	CHECK(ask_select(&daemon, ""));
	CHECK(state.result == EBUSY);
	CHECK(strcmp(state.receiver.id, "fake:0001") == 0);
	CHECK(ask_tune(&daemon, 101000000ULL, SDR_GPD_DEFAULT_RATE, 0));
	CHECK(state.result == EBUSY);
	/* Nor is it released for want of clients. */
	sdr_gpd_daemon_tick(&daemon, monotonic() + 1e6);
	CHECK(ask_state(&daemon));
	CHECK(strcmp(state.receiver.id, "fake:0001") == 0);
	CHECK(state.capture.active);

	for (int i = 0; i < 500 && state.capture.bytes == 0; i++) {
		nap();
		CHECK(ask_state(&daemon));
	}
	CHECK(ask_number(&daemon, SDR_GPD_FRAME_CAPTURE, 0));
	CHECK(state.result == 0 && !state.capture.active);
	CHECK(state.capture.end == SDR_GPD_CAPTURE_STOPPED);
	CHECK(state.capture.bytes > 0);
	CHECK(strcmp(state.capture.path, path) == 0);
	CHECK(ask_select(&daemon, "fake:0002"));
	CHECK(state.result == 0);
	/* The last capture is still told about. */
	CHECK(strcmp(state.capture.path, path) == 0);

	/* A directory that cannot be made. */
	daemon.capture.directory = "/nonexistent/sdr-gpd/captures";
	CHECK(ask_number(&daemon, SDR_GPD_FRAME_CAPTURE, 1));
	CHECK(state.result == ENOENT);
	CHECK(strstr(state.result_message,
		     "cannot capture in /nonexistent/sdr-gpd/captures: ") !=
	      NULL);
	daemon.capture.directory = fixture_root;
	daemon.capture.reserve = 1ULL << 50U;
	CHECK(ask_number(&daemon, SDR_GPD_FRAME_CAPTURE, 1));
	CHECK(state.result == ENOSPC);
	CHECK(strcmp(state.result_message,
		     "the disk of the captures has no room to spare") == 0);
	CHECK(!state.capture.active);
	sdr_gpd_daemon_free(&daemon);

	told = slurp(log);
	CHECK(strstr(told, "sdr-daemon: fake:0001 plugged in: Fake dongle\n") !=
	      NULL);
	CHECK(strstr(told, "sdr-daemon: fake:0001 in use\n") != NULL);
	CHECK(strstr(told, "sdr-daemon: capture started: ") != NULL);
	CHECK(strstr(told, "sdr-daemon: capture ended (stopped): ") != NULL);
	CHECK(strstr(told, "fake:0001: released for another device\n") != NULL);
	CHECK(strstr(told, "fake:0002: released, the daemon stops\n") != NULL);
	fclose(log);
}

static void test_unplugged(void)
{
	struct sdr_gpd_daemon daemon;

	fixture_put("devices", "0001 Fake dongle\n0002 Other dongle\n");
	start(&daemon, 0);
	sdr_gpd_daemon_scan(&daemon);
	CHECK(ask_select(&daemon, "fake:0001"));
	CHECK(ask_number(&daemon, SDR_GPD_FRAME_CAPTURE, 1));
	CHECK(wait_for_levels(&daemon));

	/* The device in use stays listed until it stops giving samples. */
	fixture_put("devices", "0002 Other dongle\n");
	sdr_gpd_daemon_scan(&daemon);
	CHECK(ask_state(&daemon));
	CHECK(state.device_count == 2);
	for (int i = 0; i < 500 && state.receiver.id[0]; i++) {
		nap();
		sdr_gpd_daemon_tick(&daemon, monotonic());
		CHECK(ask_state(&daemon));
	}
	CHECK(state.receiver.id[0] == '\0');
	CHECK(state.receiver.error == ENODEV);
	CHECK(strstr(state.receiver.message, "stopped giving samples") != NULL);
	CHECK(!state.capture.active);
	CHECK(state.capture.end == SDR_GPD_CAPTURE_LOST);
	CHECK(state.device_count == 1);
	CHECK(strcmp(state.devices[0].id, "fake:0002") == 0);
	CHECK(ask_select(&daemon, "fake:0001"));
	CHECK(state.result == ENODEV);
	/* Using another device forgets the lost one. */
	CHECK(ask_select(&daemon, "fake:0002"));
	CHECK(state.result == 0 && state.receiver.error == 0);
	sdr_gpd_daemon_free(&daemon);
}

static void test_idle(void)
{
	struct sdr_gpd_daemon daemon;

	fixture_put("devices", "0001 Fake dongle\n");
	start(&daemon, 30);
	sdr_gpd_daemon_scan(&daemon);
	sdr_gpd_daemon_tick(&daemon, monotonic() + 1000);
	CHECK(ask_select(&daemon, "fake:0001"));
	/* A client asked a moment ago. */
	sdr_gpd_daemon_tick(&daemon, monotonic() + 29);
	CHECK(daemon.receiver.radio != NULL);
	/* Nobody asked for longer than the idle time. */
	sdr_gpd_daemon_tick(&daemon, monotonic() + 31);
	CHECK(daemon.receiver.radio == NULL);
	CHECK(ask_state(&daemon));
	CHECK(state.receiver.id[0] == '\0' && state.receiver.error == 0);
	CHECK(state.device_count == 1);
	sdr_gpd_daemon_free(&daemon);

	/* Without an idle time the device is kept. */
	start(&daemon, 0);
	sdr_gpd_daemon_scan(&daemon);
	CHECK(ask_select(&daemon, "fake:0001"));
	sdr_gpd_daemon_tick(&daemon, monotonic() + 1e9);
	CHECK(daemon.receiver.radio != NULL);
	sdr_gpd_daemon_free(&daemon);
	CHECK(daemon.receiver.radio == NULL);
}

int main(void)
{
	fixture_init();
	setenv(SDR_GPD_FAKE_ENV, fixture_path("devices"), 1);
	test_devices();
	test_select_and_tune();
	test_capture();
	test_unplugged();
	test_idle();
	unsetenv(SDR_GPD_FAKE_ENV);
	fixture_free();
	if (failures)
		return 1;
	puts("daemon tests passed");
	return 0;
}
