/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_RECEIVER_H
#define SDR_GPD_RECEIVER_H

#include "backend.h"
#include "capture.h"
#include "spectrum.h"
#include "state.h"

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>

/* What a device is tuned to when it is opened, within what it accepts. */
#define SDR_GPD_DEFAULT_FREQUENCY 100000000ULL
#define SDR_GPD_DEFAULT_RATE 2000000U

/*
 * The device in use. A thread of its own reads the samples, so that none is
 * lost while a client is answered; it writes them to the capture and keeps
 * the spectrum. Everything else is called from one other thread.
 */
struct sdr_gpd_receiver {
	const struct sdr_gpd_backend *backend;
	void *radio; /* NULL when no device is in use */
	char name[96];
	uint8_t *buffer;
	pthread_t thread;
	pthread_mutex_t lock;
	pthread_cond_t tuned;
	/* What follows is shared with the thread, under the lock. */
	struct sdr_gpd_receiver_state state;
	struct sdr_gpd_spectrum spectrum;
	struct sdr_gpd_capture capture;
	bool stop, lost;
	/* A tuning the thread has to apply, and how that went. */
	bool retune;
	struct sdr_gpd_tuning wanted;
	int tune_error;
	char tune_message[160];
};

void sdr_gpd_receiver_init(struct sdr_gpd_receiver *receiver);

/* The samples read at once at a sample rate: about a twentieth of a second. */
size_t sdr_gpd_receiver_block(uint32_t rate);

/*
 * Opens a device, the nth with its serial number, tunes it to the defaults
 * and starts receiving. Returns 0, or an errno value and what went wrong in
 * message: EBUSY when a device is already in use.
 */
int sdr_gpd_receiver_open(struct sdr_gpd_receiver *receiver,
			  const struct sdr_gpd_backend *backend,
			  const struct sdr_gpd_device *device, size_t nth,
			  char *message, size_t cap);

/*
 * Tunes the device in use. Returns 0, or an errno value and what went wrong
 * in message: ENODEV without a device, EBUSY for another frequency or
 * sample rate while a capture runs, or what the device answered.
 */
int sdr_gpd_receiver_tune(struct sdr_gpd_receiver *receiver,
			  const struct sdr_gpd_tuning *tuning, char *message,
			  size_t cap);

/* Starts a capture of the device in use; see sdr_gpd_capture_start().
 * ENODEV without a device. */
int sdr_gpd_receiver_capture(struct sdr_gpd_receiver *receiver,
			     const struct sdr_gpd_capture_options *options,
			     double now);

/* Ends the running capture for a reason (enum sdr_gpd_capture_end). */
void sdr_gpd_receiver_capture_stop(struct sdr_gpd_receiver *receiver, int end);

/* Whether the device in use stopped giving samples: close it. */
bool sdr_gpd_receiver_lost(struct sdr_gpd_receiver *receiver);

/*
 * Fills in the receiver, the capture and at most bins levels of the
 * spectrum of a state. After a device was closed, the state keeps why it was
 * lost and the last capture.
 */
void sdr_gpd_receiver_report(struct sdr_gpd_receiver *receiver,
			     struct sdr_gpd_state *out, size_t bins);

/* Stops receiving, ends the capture and closes the device in use. */
void sdr_gpd_receiver_close(struct sdr_gpd_receiver *receiver);

#endif /* SDR_GPD_RECEIVER_H */
