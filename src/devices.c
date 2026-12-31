/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "backend.h"

#include <stdio.h>
#include <string.h>

/* Which of the devices before it have the kind and the serial of device. */
static size_t rank(const struct sdr_gpd_device *devices,
		   const struct sdr_gpd_device *device)
{
	size_t nth = 0;

	for (const struct sdr_gpd_device *d = devices; d < device; d++)
		if (strcmp(d->kind, device->kind) == 0 &&
		    strcmp(d->serial, device->serial) == 0)
			nth++;
	return nth;
}

size_t sdr_gpd_devices_scan(const struct sdr_gpd_backend *const *backends,
			    size_t count, struct sdr_gpd_device *out,
			    size_t cap)
{
	size_t total = 0;

	for (size_t b = 0; b < count && total < cap; b++) {
		size_t found;

		memset(out + total, 0, (cap - total) * sizeof(*out));
		found = backends[b]->list(out + total, cap - total);
		if (found > cap - total)
			found = cap - total;
		for (size_t i = total; i < total + found; i++) {
			struct sdr_gpd_device *d = &out[i];
			size_t nth;

			/* Whatever the backend wrote, the kind is its own. */
			snprintf(d->kind, sizeof(d->kind), "%s",
				 backends[b]->kind);
			d->name[sizeof(d->name) - 1] = '\0';
			d->serial[sizeof(d->serial) - 1] = '\0';
			nth = rank(out, d);
			if (nth)
				snprintf(d->id, sizeof(d->id), "%s:%s#%zu",
					 d->kind, d->serial, nth + 1);
			else
				snprintf(d->id, sizeof(d->id), "%s:%s", d->kind,
					 d->serial);
		}
		total += found;
	}
	return total;
}

const struct sdr_gpd_device *
sdr_gpd_devices_find(const struct sdr_gpd_backend *const *backends,
		     size_t count, const struct sdr_gpd_device *devices,
		     size_t device_count, const char *id,
		     const struct sdr_gpd_backend **backend, size_t *nth)
{
	for (size_t i = 0; i < device_count; i++) {
		if (strcmp(devices[i].id, id) != 0)
			continue;
		for (size_t b = 0; b < count; b++) {
			if (strcmp(backends[b]->kind, devices[i].kind) != 0)
				continue;
			*backend = backends[b];
			*nth = rank(devices, &devices[i]);
			return &devices[i];
		}
	}
	return NULL;
}
