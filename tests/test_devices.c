/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "backend.h"
#include "fixture.h"

static size_t list_dongles(struct sdr_gpd_device *out, size_t cap)
{
	static const char *const serials[] = {"00000001", "77", "00000001"};
	size_t count = 0;

	for (; count < 3 && count < cap; count++) {
		snprintf(out[count].name, sizeof(out[count].name), "Dongle %zu",
			 count);
		snprintf(out[count].serial, sizeof(out[count].serial), "%s",
			 serials[count]);
		/* A kind the scan must not trust. */
		snprintf(out[count].kind, sizeof(out[count].kind), "bogus");
	}
	return count;
}

static size_t list_boards(struct sdr_gpd_device *out, size_t cap)
{
	if (cap < 1)
		return 0;
	snprintf(out[0].name, sizeof(out[0].name), "Board");
	snprintf(out[0].serial, sizeof(out[0].serial), "00000001");
	return 1;
}

static size_t list_none(struct sdr_gpd_device *out, size_t cap)
{
	(void)out;
	(void)cap;
	return 0;
}

/* A backend that says it found more than there is room for. */
static size_t list_too_many(struct sdr_gpd_device *out, size_t cap)
{
	for (size_t i = 0; i < cap; i++)
		snprintf(out[i].serial, sizeof(out[i].serial), "s%zu", i);
	return cap + 5;
}

static const struct sdr_gpd_backend dongles = {.kind = "dongle",
					       .list = list_dongles};
static const struct sdr_gpd_backend boards = {.kind = "board",
					      .list = list_boards};
static const struct sdr_gpd_backend none = {.kind = "none", .list = list_none};
static const struct sdr_gpd_backend too_many = {.kind = "many",
						.list = list_too_many};

static void test_scan(void)
{
	const struct sdr_gpd_backend *const backends[] = {&dongles, &none,
							  &boards};
	struct sdr_gpd_device devices[8];
	const struct sdr_gpd_backend *backend = NULL;
	const struct sdr_gpd_device *found;
	size_t nth = 99;

	CHECK(sdr_gpd_devices_scan(backends, 3, devices, 8) == 4);
	CHECK(strcmp(devices[0].id, "dongle:00000001") == 0);
	CHECK(strcmp(devices[0].kind, "dongle") == 0);
	CHECK(strcmp(devices[0].name, "Dongle 0") == 0);
	CHECK(strcmp(devices[1].id, "dongle:77") == 0);
	/* The second device with a serial number is told apart. */
	CHECK(strcmp(devices[2].id, "dongle:00000001#2") == 0);
	/* The same serial number in another kind is another device. */
	CHECK(strcmp(devices[3].id, "board:00000001") == 0);
	CHECK(strcmp(devices[3].kind, "board") == 0);

	found = sdr_gpd_devices_find(backends, 3, devices, 4,
				     "dongle:00000001#2", &backend, &nth);
	CHECK(found == &devices[2] && backend == &dongles && nth == 1);
	found = sdr_gpd_devices_find(backends, 3, devices, 4, "board:00000001",
				     &backend, &nth);
	CHECK(found == &devices[3] && backend == &boards && nth == 0);
	found = sdr_gpd_devices_find(backends, 3, devices, 4, "dongle:77",
				     &backend, &nth);
	CHECK(found == &devices[1] && backend == &dongles && nth == 0);
	CHECK(sdr_gpd_devices_find(backends, 3, devices, 4, "dongle:78",
				   &backend, &nth) == NULL);
	CHECK(sdr_gpd_devices_find(backends, 3, devices, 4, "", &backend,
				   &nth) == NULL);
	/* A device whose backend is gone cannot be opened. */
	CHECK(sdr_gpd_devices_find(backends, 2, devices, 4, "board:00000001",
				   &backend, &nth) == NULL);
}

static void test_room(void)
{
	const struct sdr_gpd_backend *const backends[] = {&dongles, &boards};
	const struct sdr_gpd_backend *const greedy[] = {&too_many, &boards};
	struct sdr_gpd_device devices[4];

	/* No more devices than there is room for. */
	CHECK(sdr_gpd_devices_scan(backends, 2, devices, 2) == 2);
	CHECK(strcmp(devices[1].id, "dongle:77") == 0);
	CHECK(sdr_gpd_devices_scan(backends, 2, devices, 0) == 0);
	CHECK(sdr_gpd_devices_scan(backends, 0, devices, 4) == 0);
	CHECK(sdr_gpd_devices_scan(greedy, 2, devices, 4) == 4);
	CHECK(strcmp(devices[3].id, "many:s3") == 0);
}

int main(void)
{
	test_scan();
	test_room();
	if (failures)
		return 1;
	puts("devices tests passed");
	return 0;
}
