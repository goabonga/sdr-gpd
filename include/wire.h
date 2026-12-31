/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_WIRE_H
#define SDR_GPD_WIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * What sdr and sdr-daemon say to one another. A message is a frame: a
 * header of four big-endian words (magic, protocol version, type, payload
 * length) and the payload. Integers are big-endian, floating point numbers
 * their IEEE 754 bits as a 64-bit integer, strings a length and their bytes,
 * so that machines of any kind can talk. Payloads are made of sections (tag,
 * length, contents): a reader skips the tags it does not know.
 */
#define SDR_GPD_PROTOCOL_VERSION 1
#define SDR_GPD_FRAME_MAGIC 0x53474431UL /* "SGD1" */
#define SDR_GPD_FRAME_HEADER 16
#define SDR_GPD_FRAME_MAX 1048576UL

/*
 * The client asks, the daemon answers every request it understands with its
 * state (SDR_GPD_FRAME_STATE), after doing what was asked.
 */
enum sdr_gpd_frame_type {
	/* The state alone. Payload: nothing, or a 32-bit number of spectrum
	 * bins wanted. */
	SDR_GPD_FRAME_STATE_REQUEST = 1,
	/* The answer: the sections of the state. */
	SDR_GPD_FRAME_STATE = 2,
	/* Receive from a device. Payload: its id as a string; an empty one
	 * releases the device in use. */
	SDR_GPD_FRAME_SELECT = 3,
	/* Tune the device in use. Payload: the frequency in hertz (64 bits),
	 * the sample rate in samples per second (32 bits), the gain in
	 * decibels (a floating point number) and whether the gain is left to
	 * the device (32 bits, 0 or 1). */
	SDR_GPD_FRAME_TUNE = 4,
	/* Start (1) or stop (0) a capture. Payload: 32 bits. */
	SDR_GPD_FRAME_CAPTURE = 5,
};

/* A buffer being written. Once an allocation failed, failed stays set. */
struct sdr_gpd_wire {
	uint8_t *data;
	size_t size, capacity;
	bool failed;
};

void sdr_gpd_wire_init(struct sdr_gpd_wire *w);
void sdr_gpd_wire_free(struct sdr_gpd_wire *w);
void sdr_gpd_wire_clear(struct sdr_gpd_wire *w);

void sdr_gpd_put_u32(struct sdr_gpd_wire *w, uint32_t value);
void sdr_gpd_put_u64(struct sdr_gpd_wire *w, uint64_t value);
void sdr_gpd_put_f64(struct sdr_gpd_wire *w, double value);
void sdr_gpd_put_str(struct sdr_gpd_wire *w, const char *text);
/* Appends bytes as they are. */
void sdr_gpd_put_bytes(struct sdr_gpd_wire *w, const void *data, size_t size);

/*
 * Starts a section and returns its mark; sdr_gpd_wire_end() with that mark
 * writes the length of what was put in between.
 */
size_t sdr_gpd_wire_begin(struct sdr_gpd_wire *w, uint32_t tag);
void sdr_gpd_wire_end(struct sdr_gpd_wire *w, size_t mark);

/* A buffer being read. Reading past its end sets failed and returns zero. */
struct sdr_gpd_reader {
	const uint8_t *p;
	size_t left;
	bool failed;
};

void sdr_gpd_reader_init(struct sdr_gpd_reader *r, const void *data,
			 size_t size);

uint32_t sdr_gpd_get_u32(struct sdr_gpd_reader *r);
uint64_t sdr_gpd_get_u64(struct sdr_gpd_reader *r);
double sdr_gpd_get_f64(struct sdr_gpd_reader *r);
/* Copies at most size - 1 bytes; the rest of a longer string is skipped. */
void sdr_gpd_get_str(struct sdr_gpd_reader *r, char *out, size_t size);

/*
 * Reads the next section: its tag, and a reader over its contents. Returns
 * false at the end of r, or, with r.failed set, when the section is longer
 * than what remains.
 */
bool sdr_gpd_get_section(struct sdr_gpd_reader *r, uint32_t *tag,
			 struct sdr_gpd_reader *sub);

void sdr_gpd_frame_header_pack(uint8_t out[SDR_GPD_FRAME_HEADER], int type,
			       uint32_t length);

/*
 * Checks a header: 0, EPROTO for a bad magic, EPROTONOSUPPORT for another
 * protocol version (given back in version), EMSGSIZE for a payload over
 * SDR_GPD_FRAME_MAX.
 */
int sdr_gpd_frame_header_unpack(const uint8_t in[SDR_GPD_FRAME_HEADER],
				int *type, uint32_t *length, uint32_t *version);

/* Writes a frame to fd. Returns 0 or an errno value. */
int sdr_gpd_frame_send(int fd, int type, const void *payload, size_t length);

/*
 * Reads a frame from fd into payload (which must be initialised). Returns 0
 * or an errno value, as sdr_gpd_frame_header_unpack() does, or ECONNRESET
 * when the peer closed before the end of the frame.
 */
int sdr_gpd_frame_recv(int fd, int *type, struct sdr_gpd_wire *payload);

#endif /* SDR_GPD_WIRE_H */
