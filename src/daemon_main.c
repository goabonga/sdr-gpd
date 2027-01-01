/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "daemon.h"
#include "fakeradio.h"
#include "hotplug.h"
#include "options.h"
#include "radios.h"
#include "sdr-gpd.h"
#include "server.h"
#include "socket.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define USAGE                                                                  \
	"Usage: sdr-daemon [--socket PATH] [--captures DIRECTORY] "            \
	"[--capture-limit MEBIBYTES]\n"                                        \
	"                  [--capture-reserve MEBIBYTES] [--idle SECONDS]\n"   \
	"       sdr-daemon --help | --version\n"

#define CAPTURES_DEFAULT "/var/lib/sdr-gpd/captures"
#define MEBIBYTE 1048576.0
/* How long the daemon waits for a client before it looks after its device. */
#define TICK_MS 200
/* A device just plugged in is asked once it had time to settle. */
#define SETTLE_S 0.5

static volatile sig_atomic_t stop;

static void on_signal(int number)
{
	(void)number;
	stop = 1;
}

static double monotonic(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

struct settings {
	const char *socket;
	struct sdr_gpd_capture_options capture;
	double idle;
};

/* Serves the clients and looks after the devices until a signal. */
static int run(const struct settings *settings)
{
	static const struct sdr_gpd_backend *const hardware[] = {
	    &sdr_gpd_backend_rtlsdr, &sdr_gpd_backend_bladerf};
	static const struct sdr_gpd_backend *const fakes[] = {
	    &sdr_gpd_backend_fake};
	static struct sdr_gpd_daemon daemon;
	const char *fake = getenv(SDR_GPD_FAKE_ENV);
	bool faked = fake && *fake;
	struct sdr_gpd_hotplug hotplug = {.fd = -1};
	struct sdr_gpd_server server;
	/* When to list the devices again, 0 for not yet. */
	double rescan = 0;
	int error = sdr_gpd_server_open(&server, settings->socket, 0660);

	if (error) {
		fprintf(stderr, "sdr-daemon: cannot listen on %s: %s\n",
			settings->socket, strerror(error));
		return 1;
	}
	if (faked)
		sdr_gpd_daemon_init(&daemon, fakes, 1, &settings->capture,
				    settings->idle);
	else
		sdr_gpd_daemon_init(&daemon, hardware, 2, &settings->capture,
				    settings->idle);
	daemon.log = stderr;
	/* Without udev the daemon still serves the devices plugged in when
	 * it started. */
	error = faked ? 0 : sdr_gpd_hotplug_open(&hotplug);
	if (error)
		fprintf(stderr,
			"sdr-daemon: cannot watch the USB devices, those "
			"plugged in from now on will not be seen: %s\n",
			strerror(error));
	sdr_gpd_daemon_scan(&daemon);
	while (!stop) {
		struct pollfd waiting[2] = {
		    {.fd = server.fd, .events = POLLIN},
		    {.fd = hotplug.fd, .events = POLLIN},
		};
		int ready = poll(waiting, 2, TICK_MS);
		bool failed = ready < 0 && errno != EINTR;
		double now = monotonic();

		if (failed)
			break;
		if (ready > 0 && waiting[0].revents &&
		    sdr_gpd_server_serve(&server, 0, sdr_gpd_daemon_handle,
					 &daemon) < 0)
			break;
		if (ready > 0 && waiting[1].revents &&
		    sdr_gpd_hotplug_changed(&hotplug))
			rescan = now + SETTLE_S;
		/* The file of the fake devices is read at every turn. */
		if (faked || (rescan > 0 && now >= rescan)) {
			sdr_gpd_daemon_scan(&daemon);
			rescan = 0;
		}
		sdr_gpd_daemon_tick(&daemon, now);
	}
	sdr_gpd_daemon_free(&daemon);
	sdr_gpd_hotplug_close(&hotplug);
	sdr_gpd_server_close(&server);
	return 0;
}

int main(int argc, char **argv)
{
	struct settings settings = {
	    .socket = sdr_gpd_socket_default(),
	    .capture = {.directory = CAPTURES_DEFAULT,
			.limit = 1024ULL * 1048576ULL,
			.reserve = 1024ULL * 1048576ULL},
	    .idle = 60,
	};
	double number;

	/* Every option but the first two, which end here, takes a value. */
	for (int i = 1; i < argc; i += 2) {
		const char *value = i + 1 < argc ? argv[i + 1] : NULL;

		if (strcmp(argv[i], "--version") == 0) {
			puts(SDR_GPD_VERSION);
			return 0;
		} else if (strcmp(argv[i], "--help") == 0 ||
			   strcmp(argv[i], "-h") == 0) {
			fputs(USAGE
			      "\nDetects the RTL-SDR dongles and the bladeRF "
			      "boards, receives from the one a client selects "
			      "and serves its spectrum and its captures to sdr "
			      "on a Unix socket. It never transmits.\n",
			      stdout);
			return 0;
		} else if (strcmp(argv[i], "--socket") == 0 && value) {
			settings.socket = value;
		} else if (strcmp(argv[i], "--captures") == 0 && value &&
			   *value) {
			settings.capture.directory = value;
		} else if (strcmp(argv[i], "--capture-limit") == 0 && value &&
			   sdr_gpd_parse_number(value, 1, 1048576, &number)) {
			settings.capture.limit = (uint64_t)(number * MEBIBYTE);
		} else if (strcmp(argv[i], "--capture-reserve") == 0 && value &&
			   sdr_gpd_parse_number(value, 0, 1048576, &number)) {
			settings.capture.reserve =
			    (uint64_t)(number * MEBIBYTE);
		} else if (strcmp(argv[i], "--idle") == 0 && value &&
			   sdr_gpd_parse_number(value, 0, 86400, &number)) {
			settings.idle = number;
		} else {
			fprintf(stderr,
				"sdr-daemon: unknown or incomplete argument: "
				"%s\n%s",
				argv[i], USAGE);
			return 2;
		}
	}
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);
	signal(SIGPIPE, SIG_IGN);
	return run(&settings);
}
