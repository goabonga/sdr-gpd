/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "daemon.h"

#include <errno.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>

static double clock_seconds(clockid_t clock)
{
	struct timespec ts;

	clock_gettime(clock, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

__attribute__((format(printf, 2, 3))) static void
tell(const struct sdr_gpd_daemon *daemon, const char *format, ...)
{
	va_list args;

	if (!daemon->log)
		return;
	fputs("sdr-daemon: ", daemon->log);
	va_start(args, format);
	vfprintf(daemon->log, format, args);
	va_end(args);
	fputc('\n', daemon->log);
	fflush(daemon->log);
}

void sdr_gpd_daemon_init(struct sdr_gpd_daemon *daemon,
			 const struct sdr_gpd_backend *const *backends,
			 size_t backend_count,
			 const struct sdr_gpd_capture_options *capture,
			 double idle)
{
	memset(daemon, 0, sizeof(*daemon));
	daemon->backends = backends;
	daemon->backend_count = backend_count;
	daemon->capture = *capture;
	daemon->idle = idle;
	daemon->bins = SDR_GPD_DEFAULT_BINS;
	sdr_gpd_receiver_init(&daemon->receiver);
}

/* Tells how the capture that ran ended, once. */
static void capture_ended(struct sdr_gpd_daemon *daemon,
			  const struct sdr_gpd_capture_state *capture)
{
	if (!daemon->capturing || capture->active)
		return;
	daemon->capturing = false;
	tell(daemon, "capture ended (%s): %llu bytes in %s",
	     sdr_gpd_capture_end_name(capture->end),
	     (unsigned long long)capture->bytes, capture->path);
}

static void release(struct sdr_gpd_daemon *daemon, const char *why)
{
	static struct sdr_gpd_state state;

	if (!daemon->receiver.radio)
		return;
	sdr_gpd_receiver_report(&daemon->receiver, &state, 0);
	tell(daemon, "%s: %s", state.receiver.id, why);
	sdr_gpd_receiver_close(&daemon->receiver);
	sdr_gpd_receiver_report(&daemon->receiver, &state, 0);
	capture_ended(daemon, &state.capture);
}

void sdr_gpd_daemon_free(struct sdr_gpd_daemon *daemon)
{
	release(daemon, "released, the daemon stops");
}

static const struct sdr_gpd_device *listed(const struct sdr_gpd_device *devices,
					   size_t count, const char *id)
{
	for (size_t i = 0; i < count; i++)
		if (strcmp(devices[i].id, id) == 0)
			return &devices[i];
	return NULL;
}

bool sdr_gpd_daemon_scan(struct sdr_gpd_daemon *daemon)
{
	static struct sdr_gpd_state state;
	struct sdr_gpd_device found[SDR_GPD_DEVICES_MAX];
	size_t count =
	    sdr_gpd_devices_scan(daemon->backends, daemon->backend_count, found,
				 SDR_GPD_DEVICES_MAX);
	const struct sdr_gpd_device *used;
	bool changed = false;

	/* A library may not list a device while it is open: the one in use
	 * is gone when it stops giving samples, not before. */
	sdr_gpd_receiver_report(&daemon->receiver, &state, 0);
	used = listed(daemon->devices, daemon->device_count, state.receiver.id);
	if (used && !listed(found, count, used->id)) {
		if (count == SDR_GPD_DEVICES_MAX)
			count--;
		found[count++] = *used;
	}
	for (size_t i = 0; i < count; i++)
		if (!listed(daemon->devices, daemon->device_count,
			    found[i].id)) {
			tell(daemon, "%s plugged in: %s", found[i].id,
			     found[i].name);
			changed = true;
		}
	for (size_t i = 0; i < daemon->device_count; i++)
		if (!listed(found, count, daemon->devices[i].id)) {
			tell(daemon, "%s unplugged", daemon->devices[i].id);
			changed = true;
		}
	memcpy(daemon->devices, found, count * sizeof(found[0]));
	daemon->device_count = count;
	return changed;
}

void sdr_gpd_daemon_tick(struct sdr_gpd_daemon *daemon, double now)
{
	static struct sdr_gpd_state state;

	if (!daemon->receiver.radio)
		return;
	sdr_gpd_receiver_report(&daemon->receiver, &state, 0);
	capture_ended(daemon, &state.capture);
	if (sdr_gpd_receiver_lost(&daemon->receiver)) {
		release(daemon, state.receiver.message);
		/* Its entry was kept for as long as it gave samples. */
		sdr_gpd_daemon_scan(daemon);
	} else if (daemon->idle > 0 && !state.capture.active &&
		   now - daemon->asked > daemon->idle) {
		release(daemon, "released, no client asks for it");
	}
}

void sdr_gpd_daemon_state(struct sdr_gpd_daemon *daemon,
			  struct sdr_gpd_state *state, size_t bins)
{
	memset(state, 0, sizeof(*state));
	state->time = clock_seconds(CLOCK_REALTIME);
	memcpy(state->devices, daemon->devices,
	       daemon->device_count * sizeof(daemon->devices[0]));
	state->device_count = daemon->device_count;
	sdr_gpd_receiver_report(&daemon->receiver, state, bins);
}

/* Records why a request was not obeyed. */
__attribute__((format(printf, 3, 4))) static void
refuse(struct sdr_gpd_state *result, int error, const char *format, ...)
{
	va_list args;

	result->result = error;
	va_start(args, format);
	vsnprintf(result->result_message, sizeof(result->result_message),
		  format, args);
	va_end(args);
}

static void select_device(struct sdr_gpd_daemon *daemon, const char *id,
			  struct sdr_gpd_state *result)
{
	static struct sdr_gpd_state state;
	const struct sdr_gpd_backend *backend = NULL;
	const struct sdr_gpd_device *device;
	char message[sizeof(result->result_message) - 32];
	size_t nth = 0;
	int error;

	sdr_gpd_receiver_report(&daemon->receiver, &state, 0);
	if (daemon->receiver.radio && strcmp(state.receiver.id, id) == 0)
		return;
	if (state.capture.active) {
		refuse(result, EBUSY,
		       "a capture is running: stop it to change the device");
		return;
	}
	if (!id[0]) {
		release(daemon, "released by a client");
		return;
	}
	device = sdr_gpd_devices_find(daemon->backends, daemon->backend_count,
				      daemon->devices, daemon->device_count, id,
				      &backend, &nth);
	if (!device) {
		refuse(result, ENODEV, "no such device: %.64s", id);
		return;
	}
	release(daemon, "released for another device");
	error = sdr_gpd_receiver_open(&daemon->receiver, backend, device, nth,
				      message, sizeof(message));
	if (error) {
		refuse(result, error, "cannot open %.32s: %s", id,
		       message[0] ? message : strerror(error));
		tell(daemon, "%s", result->result_message);
		return;
	}
	tell(daemon, "%s in use", id);
}

static void capture(struct sdr_gpd_daemon *daemon, bool start,
		    struct sdr_gpd_state *result)
{
	static struct sdr_gpd_state state;
	int error;

	if (!start) {
		sdr_gpd_receiver_capture_stop(&daemon->receiver,
					      SDR_GPD_CAPTURE_STOPPED);
		sdr_gpd_receiver_report(&daemon->receiver, &state, 0);
		capture_ended(daemon, &state.capture);
		return;
	}
	error = sdr_gpd_receiver_capture(&daemon->receiver, &daemon->capture,
					 clock_seconds(CLOCK_REALTIME));
	switch (error) {
	case 0:
		daemon->capturing = true;
		sdr_gpd_receiver_report(&daemon->receiver, &state, 0);
		tell(daemon, "capture started: %s", state.capture.path);
		break;
	case ENODEV:
		refuse(result, error, "no device is in use");
		break;
	case EBUSY:
		refuse(result, error, "a capture is already running");
		break;
	case ENOSPC:
		refuse(result, error,
		       "the disk of the captures has no room to spare");
		break;
	default:
		refuse(result, error, "cannot capture in %.64s: %s",
		       daemon->capture.directory, strerror(error));
		break;
	}
}

int sdr_gpd_daemon_handle(void *context, int type,
			  struct sdr_gpd_reader *request,
			  struct sdr_gpd_wire *answer)
{
	static struct sdr_gpd_state state;
	struct sdr_gpd_daemon *daemon = context;
	/* Only what goes wrong is kept of this one. */
	struct sdr_gpd_state result = {0};
	struct sdr_gpd_tuning tuning;
	char text[SDR_GPD_ID_MAX];

	switch (type) {
	case SDR_GPD_FRAME_STATE_REQUEST:
		if (request->left) {
			size_t bins = sdr_gpd_get_u32(request);

			if (request->failed || bins < 1)
				refuse(&result, EINVAL, "bad request");
			else
				daemon->bins = bins > SDR_GPD_FFT_SIZE
						   ? SDR_GPD_FFT_SIZE
						   : bins;
		}
		break;
	case SDR_GPD_FRAME_SELECT:
		sdr_gpd_get_str(request, text, sizeof(text));
		if (request->failed)
			refuse(&result, EINVAL, "bad request");
		else
			select_device(daemon, text, &result);
		break;
	case SDR_GPD_FRAME_TUNE:
		if (!sdr_gpd_tuning_decode(request, &tuning)) {
			refuse(&result, EINVAL, "bad request");
		} else {
			char message[sizeof(result.result_message)];
			int error =
			    sdr_gpd_receiver_tune(&daemon->receiver, &tuning,
						  message, sizeof(message));

			if (error)
				refuse(&result, error, "%s",
				       message[0] ? message : strerror(error));
		}
		break;
	case SDR_GPD_FRAME_CAPTURE: {
		uint32_t start = sdr_gpd_get_u32(request);

		if (request->failed || start > 1)
			refuse(&result, EINVAL, "bad request");
		else
			capture(daemon, start == 1, &result);
		break;
	}
	default:
		return 0;
	}
	daemon->asked = clock_seconds(CLOCK_MONOTONIC);
	sdr_gpd_daemon_state(daemon, &state, daemon->bins);
	state.result = result.result;
	memcpy(state.result_message, result.result_message,
	       sizeof(state.result_message));
	sdr_gpd_state_encode(answer, &state);
	return SDR_GPD_FRAME_STATE;
}
