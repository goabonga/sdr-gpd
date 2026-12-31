/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "hotplug.h"

#include <errno.h>
#include <libudev.h>
#include <string.h>

int sdr_gpd_hotplug_open(struct sdr_gpd_hotplug *hotplug)
{
	int error = ENOMEM;

	memset(hotplug, 0, sizeof(*hotplug));
	hotplug->fd = -1;
	hotplug->udev = udev_new();
	if (hotplug->udev)
		/* "udev": the events once the rules gave the device its
		 * permissions, not the ones of the kernel before them. */
		hotplug->monitor =
		    udev_monitor_new_from_netlink(hotplug->udev, "udev");
	if (hotplug->monitor) {
		int status = udev_monitor_filter_add_match_subsystem_devtype(
		    hotplug->monitor, "usb", "usb_device");

		if (status >= 0)
			status =
			    udev_monitor_enable_receiving(hotplug->monitor);
		if (status >= 0)
			hotplug->fd = udev_monitor_get_fd(hotplug->monitor);
		error = status < 0 ? -status : EIO;
	}
	if (hotplug->fd < 0) {
		sdr_gpd_hotplug_close(hotplug);
		return error;
	}
	return 0;
}

bool sdr_gpd_hotplug_changed(struct sdr_gpd_hotplug *hotplug)
{
	struct udev_device *device;
	bool changed = false;

	if (!hotplug->monitor)
		return false;
	while ((device = udev_monitor_receive_device(hotplug->monitor))) {
		const char *action = udev_device_get_action(device);

		if (action && (strcmp(action, "add") == 0 ||
			       strcmp(action, "remove") == 0))
			changed = true;
		udev_device_unref(device);
	}
	return changed;
}

void sdr_gpd_hotplug_close(struct sdr_gpd_hotplug *hotplug)
{
	if (hotplug->monitor)
		udev_monitor_unref(hotplug->monitor);
	if (hotplug->udev)
		udev_unref(hotplug->udev);
	hotplug->monitor = NULL;
	hotplug->udev = NULL;
	hotplug->fd = -1;
}
