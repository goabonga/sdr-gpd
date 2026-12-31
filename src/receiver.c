/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "receiver.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* The samples read at once: whole USB transfers, and never less than a
 * transform. */
#define BLOCK_STEP 4096U
#define BLOCK_MAX 1048576U
/* How long a tuning waits for the thread. */
#define TUNE_TIMEOUT_S 5

void sdr_gpd_receiver_init(struct sdr_gpd_receiver *receiver)
{
	memset(receiver, 0, sizeof(*receiver));
	pthread_mutex_init(&receiver->lock, NULL);
	pthread_cond_init(&receiver->tuned, NULL);
	sdr_gpd_capture_init(&receiver->capture);
}

size_t sdr_gpd_receiver_block(uint32_t rate)
{
	size_t block = ((size_t)rate / 20 + BLOCK_STEP - 1) / BLOCK_STEP;

	block *= BLOCK_STEP;
	if (block < BLOCK_STEP)
		return BLOCK_STEP;
	return block > BLOCK_MAX ? BLOCK_MAX : block;
}

/* Applies the tuning that waits; called by the thread, with the lock. */
static void retune(struct sdr_gpd_receiver *r)
{
	struct sdr_gpd_tuning tuning = r->wanted;

	r->tune_message[0] = '\0';
	r->tune_error = r->backend->tune(r->radio, &tuning, r->tune_message,
					 sizeof(r->tune_message));
	if (!r->tune_error) {
		bool moved = tuning.frequency != r->state.tuning.frequency ||
			     tuning.rate != r->state.tuning.rate;

		r->state.tuning = tuning;
		/* The power of another band means nothing here. */
		if (moved)
			sdr_gpd_spectrum_reset(&r->spectrum);
	}
	r->retune = false;
	pthread_cond_broadcast(&r->tuned);
}

static void *receive(void *context)
{
	struct sdr_gpd_receiver *r = context;

	pthread_mutex_lock(&r->lock);
	while (!r->stop) {
		size_t count, bytes;
		long got;

		if (r->retune)
			retune(r);
		count = sdr_gpd_receiver_block(r->state.tuning.rate);
		bytes = sdr_gpd_format_bytes(r->state.format);
		pthread_mutex_unlock(&r->lock);
		got = r->backend->read(r->radio, r->buffer, count);
		pthread_mutex_lock(&r->lock);
		if (got < 0) {
			r->state.error = (int)-got;
			snprintf(r->state.message, sizeof(r->state.message),
				 "%s stopped giving samples: %s", r->name,
				 strerror((int)-got));
			sdr_gpd_capture_stop(&r->capture, SDR_GPD_CAPTURE_LOST);
			r->lost = true;
			break;
		}
		r->state.samples += (uint64_t)got;
		if (r->capture.fd >= 0)
			sdr_gpd_capture_write(&r->capture, r->buffer,
					      (size_t)got * bytes);
		sdr_gpd_spectrum_update(&r->spectrum, r->state.format,
					r->buffer, (size_t)got);
	}
	/* Nobody waits for a thread that is gone. */
	if (r->retune) {
		r->tune_error = ENODEV;
		snprintf(r->tune_message, sizeof(r->tune_message),
			 "the device is gone");
		r->retune = false;
		pthread_cond_broadcast(&r->tuned);
	}
	pthread_mutex_unlock(&r->lock);
	return NULL;
}

/* What a device is first tuned to: the defaults, within its limits. */
static struct sdr_gpd_tuning first_tuning(const struct sdr_gpd_limits *limits)
{
	struct sdr_gpd_tuning t = {.frequency = SDR_GPD_DEFAULT_FREQUENCY,
				   .rate = SDR_GPD_DEFAULT_RATE,
				   .gain = limits->gain_min,
				   .automatic = true};

	if (t.frequency < limits->frequency_min)
		t.frequency = limits->frequency_min;
	if (t.frequency > limits->frequency_max)
		t.frequency = limits->frequency_max;
	if (t.rate < limits->rate_min)
		t.rate = limits->rate_min;
	if (t.rate > limits->rate_max)
		t.rate = limits->rate_max;
	return t;
}

int sdr_gpd_receiver_open(struct sdr_gpd_receiver *r,
			  const struct sdr_gpd_backend *backend,
			  const struct sdr_gpd_device *device, size_t nth,
			  char *message, size_t cap)
{
	struct sdr_gpd_receiver_state state = {0};
	void *radio = NULL;
	int error;

	message[0] = '\0';
	if (r->radio) {
		snprintf(message, cap, "a device is already in use");
		return EBUSY;
	}
	error = backend->open(device->serial, nth, &radio, message, cap);
	if (error)
		return error;
	backend->describe(radio, &state.limits, &state.format);
	state.tuning = first_tuning(&state.limits);
	error = backend->tune(radio, &state.tuning, message, cap);
	if (!error && !sdr_gpd_format_bytes(state.format)) {
		snprintf(message, cap, "unknown sample format");
		error = EINVAL;
	}
	if (!error) {
		r->buffer = malloc((size_t)BLOCK_MAX *
				   sdr_gpd_format_bytes(state.format));
		if (!r->buffer) {
			snprintf(message, cap, "out of memory");
			error = ENOMEM;
		}
	}
	if (error) {
		backend->close(radio);
		return error;
	}
	snprintf(state.id, sizeof(state.id), "%s", device->id);
	snprintf(r->name, sizeof(r->name), "%s", device->name);
	r->backend = backend;
	r->radio = radio;
	r->state = state;
	r->stop = r->lost = r->retune = false;
	sdr_gpd_spectrum_reset(&r->spectrum);
	error = pthread_create(&r->thread, NULL, receive, r);
	if (error) {
		snprintf(message, cap, "cannot start receiving: %s",
			 strerror(error));
		backend->close(radio);
		free(r->buffer);
		r->buffer = NULL;
		r->radio = NULL;
		r->state.id[0] = '\0';
	}
	return error;
}

int sdr_gpd_receiver_tune(struct sdr_gpd_receiver *r,
			  const struct sdr_gpd_tuning *tuning, char *message,
			  size_t cap)
{
	struct timespec deadline;
	int error = 0;

	message[0] = '\0';
	if (!r->radio) {
		snprintf(message, cap, "no device is in use");
		return ENODEV;
	}
	clock_gettime(CLOCK_REALTIME, &deadline);
	deadline.tv_sec += TUNE_TIMEOUT_S;
	pthread_mutex_lock(&r->lock);
	if (r->lost) {
		error = ENODEV;
		snprintf(message, cap, "the device is gone");
	} else if (r->capture.fd >= 0 &&
		   (tuning->frequency != r->state.tuning.frequency ||
		    tuning->rate != r->state.tuning.rate)) {
		error = EBUSY;
		snprintf(message, cap,
			 "a capture is running: stop it to change the "
			 "frequency or the sample rate");
	} else {
		r->wanted = *tuning;
		r->retune = true;
		while (r->retune && !error)
			error = pthread_cond_timedwait(&r->tuned, &r->lock,
						       &deadline);
		if (error) {
			r->retune = false;
			snprintf(message, cap, "the device does not answer");
		} else {
			error = r->tune_error;
			snprintf(message, cap, "%s", r->tune_message);
		}
	}
	pthread_mutex_unlock(&r->lock);
	return error;
}

int sdr_gpd_receiver_capture(struct sdr_gpd_receiver *r,
			     const struct sdr_gpd_capture_options *options,
			     double now)
{
	struct sdr_gpd_capture_info info;
	int error;

	if (!r->radio)
		return ENODEV;
	pthread_mutex_lock(&r->lock);
	info = (struct sdr_gpd_capture_info){
	    .frequency = r->state.tuning.frequency,
	    .rate = r->state.tuning.rate,
	    .format = r->state.format,
	    .device = r->name,
	};
	error = r->lost
		    ? ENODEV
		    : sdr_gpd_capture_start(&r->capture, options, &info, now);
	pthread_mutex_unlock(&r->lock);
	return error;
}

void sdr_gpd_receiver_capture_stop(struct sdr_gpd_receiver *r, int end)
{
	pthread_mutex_lock(&r->lock);
	sdr_gpd_capture_stop(&r->capture, end);
	pthread_mutex_unlock(&r->lock);
}

bool sdr_gpd_receiver_lost(struct sdr_gpd_receiver *r)
{
	bool lost;

	pthread_mutex_lock(&r->lock);
	lost = r->radio && r->lost;
	pthread_mutex_unlock(&r->lock);
	return lost;
}

void sdr_gpd_receiver_report(struct sdr_gpd_receiver *r,
			     struct sdr_gpd_state *out, size_t bins)
{
	pthread_mutex_lock(&r->lock);
	out->receiver = r->state;
	out->capture = r->capture.state;
	out->level_count = 0;
	if (r->radio) {
		if (bins > SDR_GPD_FFT_SIZE)
			bins = SDR_GPD_FFT_SIZE;
		out->level_count =
		    sdr_gpd_spectrum_levels(&r->spectrum, out->levels, bins);
	}
	pthread_mutex_unlock(&r->lock);
}

void sdr_gpd_receiver_close(struct sdr_gpd_receiver *r)
{
	if (!r->radio)
		return;
	pthread_mutex_lock(&r->lock);
	r->stop = true;
	pthread_mutex_unlock(&r->lock);
	pthread_join(r->thread, NULL);
	sdr_gpd_capture_stop(&r->capture, SDR_GPD_CAPTURE_LOST);
	r->backend->close(r->radio);
	r->radio = NULL;
	free(r->buffer);
	r->buffer = NULL;
	/* Why the device was lost stays, the rest goes. */
	r->state.id[0] = '\0';
	memset(&r->state.tuning, 0, sizeof(r->state.tuning));
	memset(&r->state.limits, 0, sizeof(r->state.limits));
	r->state.format = 0;
	r->state.samples = 0;
}
