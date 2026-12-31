/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_DAEMON_H
#define SDR_GPD_DAEMON_H

#include "backend.h"
#include "capture.h"
#include "receiver.h"
#include "state.h"
#include "wire.h"

#include <stdbool.h>
#include <stdio.h>

/* The levels of a state when the client did not say how many it shows. */
#define SDR_GPD_DEFAULT_BINS 256

/* What sdr-daemon knows and does for its clients. */
struct sdr_gpd_daemon {
	const struct sdr_gpd_backend *const *backends;
	size_t backend_count;
	struct sdr_gpd_device devices[SDR_GPD_DEVICES_MAX];
	size_t device_count;
	/* The device in use, one at a time, shared by the clients. */
	struct sdr_gpd_receiver receiver;
	struct sdr_gpd_capture_options capture;
	/* The seconds without a request after which a device that captures
	 * nothing is released; 0 keeps it. */
	double idle;
	/* When the last request came, on the clock of sdr_gpd_daemon_tick(). */
	double asked;
	/* The levels the last client that said so shows. */
	size_t bins;
	bool capturing;
	/* Where what happens is told, NULL for nowhere. */
	FILE *log;
};

void sdr_gpd_daemon_init(struct sdr_gpd_daemon *daemon,
			 const struct sdr_gpd_backend *const *backends,
			 size_t backend_count,
			 const struct sdr_gpd_capture_options *capture,
			 double idle);

/* Releases the device in use, ending its capture. */
void sdr_gpd_daemon_free(struct sdr_gpd_daemon *daemon);

/*
 * Lists the devices again: call it at the start and when a device may have
 * been plugged in or unplugged. The device in use stays listed as long as it
 * gives samples. Returns whether the list changed.
 */
bool sdr_gpd_daemon_scan(struct sdr_gpd_daemon *daemon);

/*
 * Looks after the device in use at the time now, in seconds on any steady
 * clock: closes it once it is lost, or when no client asked anything for
 * the idle time and it captures nothing.
 */
void sdr_gpd_daemon_tick(struct sdr_gpd_daemon *daemon, double now);

/* What the daemon knows, as it answers a request for it. */
void sdr_gpd_daemon_state(struct sdr_gpd_daemon *daemon,
			  struct sdr_gpd_state *state, size_t bins);

/*
 * The sdr_gpd_handler of sdr_gpd_server_serve() for a struct
 * sdr_gpd_daemon: does what a frame asks and answers with the state, which
 * says how it went. A frame of an unknown type gets no answer.
 */
int sdr_gpd_daemon_handle(void *context, int type,
			  struct sdr_gpd_reader *request,
			  struct sdr_gpd_wire *answer);

#endif /* SDR_GPD_DAEMON_H */
