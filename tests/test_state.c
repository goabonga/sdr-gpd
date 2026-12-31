/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "state.h"

static void fill(struct sdr_gpd_state *s)
{
	memset(s, 0, sizeof(*s));
	s->time = 1700000000.5;
	s->device_count = 2;
	snprintf(s->devices[0].id, sizeof(s->devices[0].id), "rtlsdr:00000001");
	snprintf(s->devices[0].kind, sizeof(s->devices[0].kind), "rtlsdr");
	snprintf(s->devices[0].name, sizeof(s->devices[0].name),
		 "Generic RTL2832U OEM");
	snprintf(s->devices[0].serial, sizeof(s->devices[0].serial),
		 "00000001");
	snprintf(s->devices[1].id, sizeof(s->devices[1].id), "bladerf:abc#2");
	snprintf(s->devices[1].kind, sizeof(s->devices[1].kind), "bladerf");
	snprintf(s->receiver.id, sizeof(s->receiver.id), "rtlsdr:00000001");
	s->receiver.error = 5;
	snprintf(s->receiver.message, sizeof(s->receiver.message), "lost");
	s->receiver.tuning =
	    (struct sdr_gpd_tuning){100000000ULL, 2400000, 28.5, true};
	s->receiver.limits = (struct sdr_gpd_limits){
	    24000000ULL, 6000000000ULL, 225001, 3200000, -1.5, 49.6};
	s->receiver.format = SDR_GPD_FORMAT_CU8;
	s->receiver.samples = 123456789012ULL;
	s->capture.active = true;
	snprintf(s->capture.path, sizeof(s->capture.path),
		 "/var/lib/sdr-gpd/a.sigmf-data");
	s->capture.bytes = 4096;
	s->capture.limit = 1ULL << 30U;
	s->capture.started = 1700000000.25;
	s->capture.end = SDR_GPD_CAPTURE_LIMIT;
	s->level_count = 3;
	s->levels[0] = -80;
	s->levels[1] = -3.25;
	s->levels[2] = SDR_GPD_FLOOR_DB;
	s->result = 16;
	snprintf(s->result_message, sizeof(s->result_message), "busy");
}

static void test_round_trip(void)
{
	static struct sdr_gpd_state in, out;
	struct sdr_gpd_wire w;

	fill(&in);
	sdr_gpd_wire_init(&w);
	sdr_gpd_state_encode(&w, &in);
	CHECK(!w.failed);
	CHECK(sdr_gpd_state_decode(&out, w.data, w.size));
	CHECK(out.time == in.time);
	CHECK(out.device_count == 2);
	CHECK(strcmp(out.devices[0].id, "rtlsdr:00000001") == 0);
	CHECK(strcmp(out.devices[0].kind, "rtlsdr") == 0);
	CHECK(strcmp(out.devices[0].name, "Generic RTL2832U OEM") == 0);
	CHECK(strcmp(out.devices[0].serial, "00000001") == 0);
	CHECK(strcmp(out.devices[1].id, "bladerf:abc#2") == 0);
	CHECK(strcmp(out.receiver.id, "rtlsdr:00000001") == 0);
	CHECK(out.receiver.error == 5);
	CHECK(strcmp(out.receiver.message, "lost") == 0);
	CHECK(out.receiver.tuning.frequency == 100000000ULL);
	CHECK(out.receiver.tuning.rate == 2400000);
	CHECK(out.receiver.tuning.gain == 28.5);
	CHECK(out.receiver.tuning.automatic);
	CHECK(out.receiver.limits.frequency_min == 24000000ULL);
	CHECK(out.receiver.limits.frequency_max == 6000000000ULL);
	CHECK(out.receiver.limits.rate_min == 225001);
	CHECK(out.receiver.limits.rate_max == 3200000);
	CHECK(out.receiver.limits.gain_min == -1.5);
	CHECK(out.receiver.limits.gain_max == 49.6);
	CHECK(out.receiver.format == SDR_GPD_FORMAT_CU8);
	CHECK(out.receiver.samples == 123456789012ULL);
	CHECK(out.capture.active);
	CHECK(strcmp(out.capture.path, in.capture.path) == 0);
	CHECK(out.capture.bytes == 4096);
	CHECK(out.capture.limit == 1ULL << 30U);
	CHECK(out.capture.started == 1700000000.25);
	CHECK(out.capture.end == SDR_GPD_CAPTURE_LIMIT);
	CHECK(out.level_count == 3);
	CHECK(out.levels[0] == -80 && out.levels[1] == -3.25);
	CHECK(out.levels[2] == SDR_GPD_FLOOR_DB);
	CHECK(out.result == 16);
	CHECK(strcmp(out.result_message, "busy") == 0);
	sdr_gpd_wire_free(&w);
}

static void test_empty_and_unknown_sections(void)
{
	static struct sdr_gpd_state out;
	struct sdr_gpd_wire w;
	size_t mark;

	/* Nothing at all is an empty state. */
	CHECK(sdr_gpd_state_decode(&out, "", 0));
	CHECK(out.device_count == 0 && out.level_count == 0);
	CHECK(out.receiver.id[0] == '\0');

	/* A section of a newer daemon is skipped. */
	sdr_gpd_wire_init(&w);
	mark = sdr_gpd_wire_begin(&w, 999);
	sdr_gpd_put_str(&w, "from the future");
	sdr_gpd_wire_end(&w, mark);
	mark = sdr_gpd_wire_begin(&w, SDR_GPD_SECTION_TIME);
	sdr_gpd_put_f64(&w, 42);
	sdr_gpd_wire_end(&w, mark);
	CHECK(sdr_gpd_state_decode(&out, w.data, w.size));
	CHECK(out.time == 42);
	sdr_gpd_wire_free(&w);
}

static void test_damage(void)
{
	static struct sdr_gpd_state in, out;
	struct sdr_gpd_wire w;
	size_t mark;

	fill(&in);
	sdr_gpd_wire_init(&w);
	sdr_gpd_state_encode(&w, &in);
	/* Cut anywhere, the payload is refused and the state left empty. */
	for (size_t size = 1; size < w.size; size += 7) {
		bool whole = sdr_gpd_state_decode(&out, w.data, size);

		if (!whole)
			CHECK(out.time == 0 && out.device_count == 0);
	}
	CHECK(!sdr_gpd_state_decode(&out, w.data, w.size - 1));
	CHECK(out.time == 0 && out.device_count == 0);

	/* More levels than a transform has. */
	sdr_gpd_wire_clear(&w);
	mark = sdr_gpd_wire_begin(&w, SDR_GPD_SECTION_SPECTRUM);
	sdr_gpd_put_u32(&w, SDR_GPD_FFT_SIZE + 1);
	sdr_gpd_wire_end(&w, mark);
	CHECK(!sdr_gpd_state_decode(&out, w.data, w.size));

	/* More devices than a state holds: the first ones are kept. */
	sdr_gpd_wire_clear(&w);
	mark = sdr_gpd_wire_begin(&w, SDR_GPD_SECTION_DEVICES);
	sdr_gpd_put_u32(&w, SDR_GPD_DEVICES_MAX + 2);
	for (int i = 0; i < SDR_GPD_DEVICES_MAX + 2; i++) {
		char id[16];

		snprintf(id, sizeof(id), "fake:%d", i);
		sdr_gpd_put_str(&w, id);
		sdr_gpd_put_str(&w, "fake");
		sdr_gpd_put_str(&w, "");
		sdr_gpd_put_str(&w, "");
	}
	sdr_gpd_wire_end(&w, mark);
	CHECK(sdr_gpd_state_decode(&out, w.data, w.size));
	CHECK(out.device_count == SDR_GPD_DEVICES_MAX);
	CHECK(strcmp(out.devices[SDR_GPD_DEVICES_MAX - 1].id, "fake:15") == 0);
	sdr_gpd_wire_free(&w);
}

static void test_tuning(void)
{
	struct sdr_gpd_tuning in = {433920000ULL, 1000000, -3.5, false}, out;
	struct sdr_gpd_wire w;
	struct sdr_gpd_reader r;

	sdr_gpd_wire_init(&w);
	sdr_gpd_tuning_encode(&w, &in);
	sdr_gpd_reader_init(&r, w.data, w.size);
	CHECK(sdr_gpd_tuning_decode(&r, &out));
	CHECK(out.frequency == in.frequency && out.rate == in.rate);
	CHECK(out.gain == -3.5 && !out.automatic);
	/* A payload cut short, and a gain that is no number. */
	sdr_gpd_reader_init(&r, w.data, w.size - 1);
	CHECK(!sdr_gpd_tuning_decode(&r, &out));
	CHECK(out.frequency == 0);
	in.gain = NAN;
	sdr_gpd_wire_clear(&w);
	sdr_gpd_tuning_encode(&w, &in);
	sdr_gpd_reader_init(&r, w.data, w.size);
	CHECK(!sdr_gpd_tuning_decode(&r, &out));
	sdr_gpd_wire_free(&w);
}

static void test_names(void)
{
	CHECK(strcmp(sdr_gpd_capture_end_name(SDR_GPD_CAPTURE_NONE), "") == 0);
	CHECK(strcmp(sdr_gpd_capture_end_name(SDR_GPD_CAPTURE_STOPPED),
		     "stopped") == 0);
	CHECK(strcmp(sdr_gpd_capture_end_name(SDR_GPD_CAPTURE_LIMIT),
		     "size limit reached") == 0);
	CHECK(strcmp(sdr_gpd_capture_end_name(SDR_GPD_CAPTURE_DISK),
		     "disk nearly full") == 0);
	CHECK(strcmp(sdr_gpd_capture_end_name(SDR_GPD_CAPTURE_ERROR),
		     "write error") == 0);
	CHECK(strcmp(sdr_gpd_capture_end_name(SDR_GPD_CAPTURE_LOST),
		     "device released") == 0);
	CHECK(strcmp(sdr_gpd_capture_end_name(99), "") == 0);
}

int main(void)
{
	test_round_trip();
	test_empty_and_unknown_sections();
	test_damage();
	test_tuning();
	test_names();
	if (failures)
		return 1;
	puts("state tests passed");
	return 0;
}
