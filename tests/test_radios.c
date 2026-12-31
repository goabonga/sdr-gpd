/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * What can be checked of the backends of real hardware on a machine that may
 * have none: they list without failing, and say why a device that does not
 * exist cannot be opened. Nothing is opened, tuned nor read.
 */

#include "fixture.h"
#include "radios.h"

#include <errno.h>

static void check(const struct sdr_gpd_backend *backend, const char *kind)
{
	static struct sdr_gpd_device devices[SDR_GPD_DEVICES_MAX];
	char message[160] = "";
	void *radio = NULL;
	size_t count;

	CHECK(strcmp(backend->kind, kind) == 0);
	count = backend->list(devices, SDR_GPD_DEVICES_MAX);
	CHECK(count <= SDR_GPD_DEVICES_MAX);
	for (size_t i = 0; i < count; i++) {
		CHECK(memchr(devices[i].name, 0, sizeof(devices[i].name)));
		CHECK(memchr(devices[i].serial, 0, sizeof(devices[i].serial)));
		CHECK(devices[i].name[0] != '\0');
	}
	CHECK(backend->list(devices, 0) == 0);
	CHECK(backend->open("sdr-gpd-test-no-such-serial", 0, &radio, message,
			    sizeof(message)) == ENODEV);
	CHECK(radio == NULL);
	CHECK(message[0] != '\0');
}

int main(void)
{
	check(&sdr_gpd_backend_rtlsdr, "rtlsdr");
	check(&sdr_gpd_backend_bladerf, "bladerf");
	if (failures)
		return 1;
	puts("radios tests passed");
	return 0;
}
