/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * What can be checked without plugging anything: watching starts or says
 * why not, and tells of no change when nothing happened.
 */

#include "fixture.h"
#include "hotplug.h"

#include <fcntl.h>
#include <poll.h>

int main(void)
{
	struct sdr_gpd_hotplug hotplug;
	int error = sdr_gpd_hotplug_open(&hotplug);

	if (error) {
		/* A machine without udev: nothing is watched. */
		CHECK(hotplug.fd == -1);
		CHECK(hotplug.monitor == NULL && hotplug.udev == NULL);
	} else {
		struct pollfd waiting = {.fd = hotplug.fd, .events = POLLIN};

		CHECK(hotplug.fd >= 0);
		/* The daemon polls it and reading it never waits. */
		CHECK((unsigned)fcntl(hotplug.fd, F_GETFL) &
		      (unsigned)O_NONBLOCK);
		if (poll(&waiting, 1, 0) == 0)
			CHECK(!sdr_gpd_hotplug_changed(&hotplug));
	}
	sdr_gpd_hotplug_close(&hotplug);
	CHECK(hotplug.fd == -1);
	CHECK(!sdr_gpd_hotplug_changed(&hotplug));
	sdr_gpd_hotplug_close(&hotplug);
	if (failures)
		return 1;
	puts("hotplug tests passed");
	return 0;
}
