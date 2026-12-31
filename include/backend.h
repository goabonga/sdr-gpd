/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_BACKEND_H
#define SDR_GPD_BACKEND_H

#include "state.h"

#include <stddef.h>

/*
 * A kind of receiver: how its devices are found, opened, tuned and read.
 * sdr-daemon only receives: a backend has no way to transmit.
 */
struct sdr_gpd_backend {
	/* The kind, as the ids of the devices start with. */
	const char *kind;
	/* Fills in the kind, the name and the serial number of the devices
	 * plugged in, at most cap of them, and returns their number. */
	size_t (*list)(struct sdr_gpd_device *out, size_t cap);
	/*
	 * Opens the device with a serial number, the nth of them from 0 when
	 * several have it. Returns 0 and the device in radio, or an errno
	 * value and what went wrong in message.
	 */
	int (*open)(const char *serial, size_t nth, void **radio, char *message,
		    size_t cap);
	/* What the device accepts and the format of its samples. */
	void (*describe)(void *radio, struct sdr_gpd_limits *limits,
			 int *format);
	/*
	 * Tunes the device and writes back what it took, which may differ a
	 * little from what was asked. Returns 0, or an errno value and what
	 * went wrong in message; the device then keeps receiving as it can.
	 */
	int (*tune)(void *radio, struct sdr_gpd_tuning *tuning, char *message,
		    size_t cap);
	/*
	 * Waits for count samples and stores them. Returns the number of
	 * samples stored, or a negative errno value once the device is lost.
	 */
	long (*read)(void *radio, void *samples, size_t count);
	void (*close)(void *radio);
};

/*
 * Lists the devices of the backends, each with its id: the kind and the
 * serial number ("rtlsdr:00000001"), then "#2", "#3"... for the next ones
 * of that kind with the same serial number. Returns their number, at most
 * cap.
 */
size_t sdr_gpd_devices_scan(const struct sdr_gpd_backend *const *backends,
			    size_t count, struct sdr_gpd_device *out,
			    size_t cap);

/*
 * Finds the device with an id among those listed: its backend and which of
 * the devices with its serial number it is. Returns NULL for an id that is
 * not listed.
 */
const struct sdr_gpd_device *
sdr_gpd_devices_find(const struct sdr_gpd_backend *const *backends,
		     size_t count, const struct sdr_gpd_device *devices,
		     size_t device_count, const char *id,
		     const struct sdr_gpd_backend **backend, size_t *nth);

#endif /* SDR_GPD_BACKEND_H */
