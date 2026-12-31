/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "state.h"

#include <math.h>
#include <string.h>

static void put_tuning(struct sdr_gpd_wire *w, const struct sdr_gpd_tuning *t)
{
	sdr_gpd_put_u64(w, t->frequency);
	sdr_gpd_put_u32(w, t->rate);
	sdr_gpd_put_f64(w, t->gain);
	sdr_gpd_put_u32(w, t->automatic ? 1 : 0);
}

static void get_tuning(struct sdr_gpd_reader *r, struct sdr_gpd_tuning *t)
{
	t->frequency = sdr_gpd_get_u64(r);
	t->rate = sdr_gpd_get_u32(r);
	t->gain = sdr_gpd_get_f64(r);
	t->automatic = sdr_gpd_get_u32(r) != 0;
}

void sdr_gpd_tuning_encode(struct sdr_gpd_wire *w,
			   const struct sdr_gpd_tuning *tuning)
{
	put_tuning(w, tuning);
}

bool sdr_gpd_tuning_decode(struct sdr_gpd_reader *r,
			   struct sdr_gpd_tuning *tuning)
{
	get_tuning(r, tuning);
	if (r->failed || !isfinite(tuning->gain)) {
		memset(tuning, 0, sizeof(*tuning));
		return false;
	}
	return true;
}

static void put_devices(struct sdr_gpd_wire *w, const struct sdr_gpd_state *s)
{
	size_t mark = sdr_gpd_wire_begin(w, SDR_GPD_SECTION_DEVICES);

	sdr_gpd_put_u32(w, (uint32_t)s->device_count);
	for (size_t i = 0; i < s->device_count; i++) {
		const struct sdr_gpd_device *d = &s->devices[i];

		sdr_gpd_put_str(w, d->id);
		sdr_gpd_put_str(w, d->kind);
		sdr_gpd_put_str(w, d->name);
		sdr_gpd_put_str(w, d->serial);
	}
	sdr_gpd_wire_end(w, mark);
}

static void put_receiver(struct sdr_gpd_wire *w,
			 const struct sdr_gpd_receiver_state *r)
{
	size_t mark = sdr_gpd_wire_begin(w, SDR_GPD_SECTION_RECEIVER);

	sdr_gpd_put_str(w, r->id);
	sdr_gpd_put_u32(w, (uint32_t)r->error);
	sdr_gpd_put_str(w, r->message);
	put_tuning(w, &r->tuning);
	sdr_gpd_put_u64(w, r->limits.frequency_min);
	sdr_gpd_put_u64(w, r->limits.frequency_max);
	sdr_gpd_put_u32(w, r->limits.rate_min);
	sdr_gpd_put_u32(w, r->limits.rate_max);
	sdr_gpd_put_f64(w, r->limits.gain_min);
	sdr_gpd_put_f64(w, r->limits.gain_max);
	sdr_gpd_put_u32(w, (uint32_t)r->format);
	sdr_gpd_put_u64(w, r->samples);
	sdr_gpd_wire_end(w, mark);
}

void sdr_gpd_state_encode(struct sdr_gpd_wire *w,
			  const struct sdr_gpd_state *state)
{
	size_t mark = sdr_gpd_wire_begin(w, SDR_GPD_SECTION_TIME);

	sdr_gpd_put_f64(w, state->time);
	sdr_gpd_wire_end(w, mark);
	put_devices(w, state);
	put_receiver(w, &state->receiver);

	mark = sdr_gpd_wire_begin(w, SDR_GPD_SECTION_SPECTRUM);
	sdr_gpd_put_u32(w, (uint32_t)state->level_count);
	for (size_t i = 0; i < state->level_count; i++)
		sdr_gpd_put_f64(w, state->levels[i]);
	sdr_gpd_wire_end(w, mark);

	mark = sdr_gpd_wire_begin(w, SDR_GPD_SECTION_CAPTURE);
	sdr_gpd_put_u32(w, state->capture.active ? 1 : 0);
	sdr_gpd_put_str(w, state->capture.path);
	sdr_gpd_put_u64(w, state->capture.bytes);
	sdr_gpd_put_u64(w, state->capture.limit);
	sdr_gpd_put_f64(w, state->capture.started);
	sdr_gpd_put_u32(w, (uint32_t)state->capture.end);
	sdr_gpd_wire_end(w, mark);

	mark = sdr_gpd_wire_begin(w, SDR_GPD_SECTION_RESULT);
	sdr_gpd_put_u32(w, (uint32_t)state->result);
	sdr_gpd_put_str(w, state->result_message);
	sdr_gpd_wire_end(w, mark);
}

static void get_devices(struct sdr_gpd_reader *r, struct sdr_gpd_state *s)
{
	size_t count = sdr_gpd_get_u32(r);

	for (size_t i = 0; i < count && !r->failed; i++) {
		struct sdr_gpd_device device;

		sdr_gpd_get_str(r, device.id, sizeof(device.id));
		sdr_gpd_get_str(r, device.kind, sizeof(device.kind));
		sdr_gpd_get_str(r, device.name, sizeof(device.name));
		sdr_gpd_get_str(r, device.serial, sizeof(device.serial));
		/* The devices past what a state holds are read and dropped. */
		if (!r->failed && s->device_count < SDR_GPD_DEVICES_MAX)
			s->devices[s->device_count++] = device;
	}
}

static void get_receiver(struct sdr_gpd_reader *r,
			 struct sdr_gpd_receiver_state *out)
{
	sdr_gpd_get_str(r, out->id, sizeof(out->id));
	out->error = (int)sdr_gpd_get_u32(r);
	sdr_gpd_get_str(r, out->message, sizeof(out->message));
	get_tuning(r, &out->tuning);
	out->limits.frequency_min = sdr_gpd_get_u64(r);
	out->limits.frequency_max = sdr_gpd_get_u64(r);
	out->limits.rate_min = sdr_gpd_get_u32(r);
	out->limits.rate_max = sdr_gpd_get_u32(r);
	out->limits.gain_min = sdr_gpd_get_f64(r);
	out->limits.gain_max = sdr_gpd_get_f64(r);
	out->format = (int)sdr_gpd_get_u32(r);
	out->samples = sdr_gpd_get_u64(r);
}

static void get_spectrum(struct sdr_gpd_reader *r, struct sdr_gpd_state *s)
{
	size_t count = sdr_gpd_get_u32(r);

	if (count > SDR_GPD_FFT_SIZE) {
		r->failed = true;
		return;
	}
	for (size_t i = 0; i < count; i++)
		s->levels[i] = sdr_gpd_get_f64(r);
	s->level_count = r->failed ? 0 : count;
}

static void get_capture(struct sdr_gpd_reader *r,
			struct sdr_gpd_capture_state *out)
{
	out->active = sdr_gpd_get_u32(r) != 0;
	sdr_gpd_get_str(r, out->path, sizeof(out->path));
	out->bytes = sdr_gpd_get_u64(r);
	out->limit = sdr_gpd_get_u64(r);
	out->started = sdr_gpd_get_f64(r);
	out->end = (int)sdr_gpd_get_u32(r);
}

bool sdr_gpd_state_decode(struct sdr_gpd_state *state, const void *data,
			  size_t size)
{
	struct sdr_gpd_reader r, sub;
	uint32_t tag;

	memset(state, 0, sizeof(*state));
	sdr_gpd_reader_init(&r, data, size);
	while (sdr_gpd_get_section(&r, &tag, &sub)) {
		switch (tag) {
		case SDR_GPD_SECTION_TIME:
			state->time = sdr_gpd_get_f64(&sub);
			break;
		case SDR_GPD_SECTION_DEVICES:
			get_devices(&sub, state);
			break;
		case SDR_GPD_SECTION_RECEIVER:
			get_receiver(&sub, &state->receiver);
			break;
		case SDR_GPD_SECTION_SPECTRUM:
			get_spectrum(&sub, state);
			break;
		case SDR_GPD_SECTION_CAPTURE:
			get_capture(&sub, &state->capture);
			break;
		case SDR_GPD_SECTION_RESULT:
			state->result = (int)sdr_gpd_get_u32(&sub);
			sdr_gpd_get_str(&sub, state->result_message,
					sizeof(state->result_message));
			break;
		default:
			break;
		}
		if (sub.failed)
			r.failed = true;
	}
	if (r.failed)
		memset(state, 0, sizeof(*state));
	return !r.failed;
}

const char *sdr_gpd_capture_end_name(int end)
{
	switch (end) {
	case SDR_GPD_CAPTURE_STOPPED:
		return "stopped";
	case SDR_GPD_CAPTURE_LIMIT:
		return "size limit reached";
	case SDR_GPD_CAPTURE_DISK:
		return "disk nearly full";
	case SDR_GPD_CAPTURE_ERROR:
		return "write error";
	case SDR_GPD_CAPTURE_LOST:
		return "device released";
	default:
		return "";
	}
}
