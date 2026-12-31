/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "wire.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void sdr_gpd_wire_init(struct sdr_gpd_wire *w)
{
	memset(w, 0, sizeof(*w));
}

void sdr_gpd_wire_free(struct sdr_gpd_wire *w)
{
	free(w->data);
	sdr_gpd_wire_init(w);
}

void sdr_gpd_wire_clear(struct sdr_gpd_wire *w)
{
	w->size = 0;
	w->failed = false;
}

static uint8_t *room(struct sdr_gpd_wire *w, size_t n)
{
	if (w->failed)
		return NULL;
	if (w->size + n > w->capacity) {
		size_t capacity = w->capacity ? w->capacity : 256;
		uint8_t *grown;

		while (capacity < w->size + n)
			capacity *= 2;
		grown = realloc(w->data, capacity);
		if (!grown) {
			w->failed = true;
			return NULL;
		}
		w->data = grown;
		w->capacity = capacity;
	}
	w->size += n;
	return w->data + w->size - n;
}

static void store(uint8_t *out, uint64_t value, int bytes)
{
	for (int i = bytes - 1; i >= 0; i--) {
		out[i] = (uint8_t)(value & 0xffU);
		value >>= 8U;
	}
}

void sdr_gpd_put_u32(struct sdr_gpd_wire *w, uint32_t value)
{
	uint8_t *out = room(w, 4);

	if (out)
		store(out, value, 4);
}

void sdr_gpd_put_u64(struct sdr_gpd_wire *w, uint64_t value)
{
	uint8_t *out = room(w, 8);

	if (out)
		store(out, value, 8);
}

void sdr_gpd_put_f64(struct sdr_gpd_wire *w, double value)
{
	uint64_t bits;

	memcpy(&bits, &value, sizeof(bits));
	sdr_gpd_put_u64(w, bits);
}

void sdr_gpd_put_str(struct sdr_gpd_wire *w, const char *text)
{
	size_t length = strlen(text);
	uint8_t *out;

	sdr_gpd_put_u32(w, (uint32_t)length);
	out = room(w, length);
	/* The bytes are sent with their length, not NUL-terminated. */
	/* NOLINTBEGIN(bugprone-not-null-terminated-result) */
	if (out)
		memcpy(out, text, length);
	/* NOLINTEND(bugprone-not-null-terminated-result) */
}

void sdr_gpd_put_bytes(struct sdr_gpd_wire *w, const void *data, size_t size)
{
	uint8_t *out = room(w, size);

	if (out && size)
		memcpy(out, data, size);
}

size_t sdr_gpd_wire_begin(struct sdr_gpd_wire *w, uint32_t tag)
{
	sdr_gpd_put_u32(w, tag);
	sdr_gpd_put_u32(w, 0);
	return w->size;
}

void sdr_gpd_wire_end(struct sdr_gpd_wire *w, size_t mark)
{
	if (!w->failed)
		store(w->data + mark - 4, w->size - mark, 4);
}

void sdr_gpd_reader_init(struct sdr_gpd_reader *r, const void *data,
			 size_t size)
{
	r->p = data;
	r->left = size;
	r->failed = false;
}

static const uint8_t *take(struct sdr_gpd_reader *r, size_t n)
{
	const uint8_t *at = r->p;

	if (r->failed || n > r->left) {
		r->failed = true;
		return NULL;
	}
	r->p += n;
	r->left -= n;
	return at;
}

static uint64_t load(const uint8_t *in, int bytes)
{
	uint64_t value = 0;

	for (int i = 0; i < bytes; i++)
		value = value << 8U | (uint64_t)in[i];
	return value;
}

uint32_t sdr_gpd_get_u32(struct sdr_gpd_reader *r)
{
	const uint8_t *in = take(r, 4);

	return in ? (uint32_t)load(in, 4) : 0;
}

uint64_t sdr_gpd_get_u64(struct sdr_gpd_reader *r)
{
	const uint8_t *in = take(r, 8);

	return in ? load(in, 8) : 0;
}

double sdr_gpd_get_f64(struct sdr_gpd_reader *r)
{
	uint64_t bits = sdr_gpd_get_u64(r);
	double value;

	memcpy(&value, &bits, sizeof(value));
	return value;
}

void sdr_gpd_get_str(struct sdr_gpd_reader *r, char *out, size_t size)
{
	size_t length = sdr_gpd_get_u32(r);
	const uint8_t *in = take(r, length);
	size_t kept = length < size - 1 ? length : size - 1;

	out[0] = '\0';
	if (!in)
		return;
	memcpy(out, in, kept);
	out[kept] = '\0';
}

bool sdr_gpd_get_section(struct sdr_gpd_reader *r, uint32_t *tag,
			 struct sdr_gpd_reader *sub)
{
	size_t length;
	const uint8_t *in;

	if (r->failed || !r->left)
		return false;
	*tag = sdr_gpd_get_u32(r);
	length = sdr_gpd_get_u32(r);
	in = take(r, length);
	if (!in)
		return false;
	sdr_gpd_reader_init(sub, in, length);
	return true;
}

void sdr_gpd_frame_header_pack(uint8_t out[SDR_GPD_FRAME_HEADER], int type,
			       uint32_t length)
{
	store(out, SDR_GPD_FRAME_MAGIC, 4);
	store(out + 4, SDR_GPD_PROTOCOL_VERSION, 4);
	store(out + 8, (uint32_t)type, 4);
	store(out + 12, length, 4);
}

int sdr_gpd_frame_header_unpack(const uint8_t in[SDR_GPD_FRAME_HEADER],
				int *type, uint32_t *length, uint32_t *version)
{
	if (load(in, 4) != SDR_GPD_FRAME_MAGIC)
		return EPROTO;
	*version = (uint32_t)load(in + 4, 4);
	if (*version != SDR_GPD_PROTOCOL_VERSION)
		return EPROTONOSUPPORT;
	*type = (int)load(in + 8, 4);
	*length = (uint32_t)load(in + 12, 4);
	return *length > SDR_GPD_FRAME_MAX ? EMSGSIZE : 0;
}

static int write_all(int fd, const uint8_t *data, size_t size)
{
	while (size) {
		ssize_t n = write(fd, data, size);

		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			return errno ? errno : EIO;
		data += n;
		size -= (size_t)n;
	}
	return 0;
}

int sdr_gpd_frame_send(int fd, int type, const void *payload, size_t length)
{
	uint8_t header[SDR_GPD_FRAME_HEADER];
	int error;

	if (length > SDR_GPD_FRAME_MAX)
		return EMSGSIZE;
	sdr_gpd_frame_header_pack(header, type, (uint32_t)length);
	error = write_all(fd, header, sizeof(header));
	return error ? error : write_all(fd, payload, length);
}

static int read_all(int fd, uint8_t *data, size_t size)
{
	while (size) {
		ssize_t n = read(fd, data, size);

		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0)
			return errno;
		if (n == 0)
			return ECONNRESET;
		data += n;
		size -= (size_t)n;
	}
	return 0;
}

int sdr_gpd_frame_recv(int fd, int *type, struct sdr_gpd_wire *payload)
{
	uint8_t header[SDR_GPD_FRAME_HEADER];
	uint32_t length, version;
	int error = read_all(fd, header, sizeof(header));

	if (!error)
		error = sdr_gpd_frame_header_unpack(header, type, &length,
						    &version);
	if (error)
		return error;
	sdr_gpd_wire_clear(payload);
	if (length) {
		uint8_t *out = room(payload, length);

		if (!out)
			return ENOMEM;
		error = read_all(fd, out, length);
	}
	return error;
}
