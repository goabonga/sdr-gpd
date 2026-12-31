/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_HOTPLUG_H
#define SDR_GPD_HOTPLUG_H

#include <stdbool.h>

struct udev;
struct udev_monitor;

/* The USB devices coming and going, as udev tells them. */
struct sdr_gpd_hotplug {
	struct udev *udev;
	struct udev_monitor *monitor;
	/* Readable when something happened; -1 when nothing is watched. */
	int fd;
};

/* Starts watching. Returns 0 or an errno value. */
int sdr_gpd_hotplug_open(struct sdr_gpd_hotplug *hotplug);

/* Reads what happened since the last call: whether a USB device was plugged
 * in or unplugged. Never waits. */
bool sdr_gpd_hotplug_changed(struct sdr_gpd_hotplug *hotplug);

void sdr_gpd_hotplug_close(struct sdr_gpd_hotplug *hotplug);

#endif /* SDR_GPD_HOTPLUG_H */
