/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "wire.h"

#include <errno.h>
#include <sys/socket.h>

static void test_values(void)
{
	struct sdr_gpd_wire w;
	struct sdr_gpd_reader r;
	char text[8];

	sdr_gpd_wire_init(&w);
	sdr_gpd_put_u32(&w, 0x01020304);
	sdr_gpd_put_u64(&w, 0x1122334455667788ULL);
	sdr_gpd_put_f64(&w, 2.5);
	sdr_gpd_put_f64(&w, NAN);
	sdr_gpd_put_str(&w, "hello");
	sdr_gpd_put_bytes(&w, "xyz", 3);
	CHECK(!w.failed);
	/* Integers are big-endian whatever the machine. */
	CHECK(w.data[0] == 1 && w.data[3] == 4 && w.data[4] == 0x11);

	sdr_gpd_reader_init(&r, w.data, w.size);
	CHECK(sdr_gpd_get_u32(&r) == 0x01020304);
	CHECK(sdr_gpd_get_u64(&r) == 0x1122334455667788ULL);
	CHECK(sdr_gpd_get_f64(&r) == 2.5);
	CHECK(isnan(sdr_gpd_get_f64(&r)));
	/* A string longer than the room given is cut, not overflowed. */
	sdr_gpd_get_str(&r, text, 4);
	CHECK(strcmp(text, "hel") == 0);
	CHECK(!r.failed && r.left == 3);
	CHECK(memcmp(r.p, "xyz", 3) == 0);
	sdr_gpd_wire_free(&w);
}

static void test_underflow(void)
{
	static const uint8_t data[] = {0, 0, 0, 9, 'a'};
	struct sdr_gpd_reader r;
	char text[8];

	sdr_gpd_reader_init(&r, data, sizeof(data));
	sdr_gpd_get_str(&r, text, sizeof(text));
	/* The length announces more than there is. */
	CHECK(r.failed);
	CHECK(text[0] == '\0');
	/* Once failed, everything reads as zero. */
	CHECK(sdr_gpd_get_u32(&r) == 0);

	sdr_gpd_reader_init(&r, data, 3);
	CHECK(sdr_gpd_get_u32(&r) == 0 && r.failed);
}

static void test_sections(void)
{
	struct sdr_gpd_wire w;
	struct sdr_gpd_reader r, sub;
	uint32_t tag;
	size_t mark;

	sdr_gpd_wire_init(&w);
	mark = sdr_gpd_wire_begin(&w, 7);
	sdr_gpd_put_u32(&w, 42);
	sdr_gpd_wire_end(&w, mark);
	mark = sdr_gpd_wire_begin(&w, 8);
	sdr_gpd_wire_end(&w, mark);

	sdr_gpd_reader_init(&r, w.data, w.size);
	CHECK(sdr_gpd_get_section(&r, &tag, &sub));
	CHECK(tag == 7 && sub.left == 4 && sdr_gpd_get_u32(&sub) == 42);
	CHECK(sdr_gpd_get_section(&r, &tag, &sub));
	CHECK(tag == 8 && sub.left == 0);
	CHECK(!sdr_gpd_get_section(&r, &tag, &sub));

	/* A section longer than what remains is damaged. */
	w.data[7] = 99;
	sdr_gpd_reader_init(&r, w.data, w.size);
	CHECK(!sdr_gpd_get_section(&r, &tag, &sub) && r.failed);
	sdr_gpd_wire_free(&w);
}

static void test_header(void)
{
	uint8_t h[SDR_GPD_FRAME_HEADER];
	uint32_t length, version;
	int type;

	sdr_gpd_frame_header_pack(h, SDR_GPD_FRAME_STATE, 1234);
	CHECK(sdr_gpd_frame_header_unpack(h, &type, &length, &version) == 0);
	CHECK(type == SDR_GPD_FRAME_STATE && length == 1234);
	CHECK(version == SDR_GPD_PROTOCOL_VERSION);

	h[0] ^= 0xffU;
	CHECK(sdr_gpd_frame_header_unpack(h, &type, &length, &version) ==
	      EPROTO);
	h[0] ^= 0xffU;

	/* A newer protocol is reported with its version. */
	h[7] = SDR_GPD_PROTOCOL_VERSION + 1U;
	CHECK(sdr_gpd_frame_header_unpack(h, &type, &length, &version) ==
	      EPROTONOSUPPORT);
	CHECK(version == SDR_GPD_PROTOCOL_VERSION + 1);
	h[7] = SDR_GPD_PROTOCOL_VERSION;

	sdr_gpd_frame_header_pack(h, SDR_GPD_FRAME_STATE,
				  SDR_GPD_FRAME_MAX + 1);
	CHECK(sdr_gpd_frame_header_unpack(h, &type, &length, &version) ==
	      EMSGSIZE);
}

static void test_frames(void)
{
	int fds[2];
	struct sdr_gpd_wire payload;
	uint8_t header[SDR_GPD_FRAME_HEADER];
	int type;

	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
	CHECK(sdr_gpd_frame_send(fds[0], SDR_GPD_FRAME_STATE, "abc", 3) == 0);
	CHECK(sdr_gpd_frame_send(fds[0], SDR_GPD_FRAME_STATE_REQUEST, NULL,
				 0) == 0);
	sdr_gpd_wire_init(&payload);
	CHECK(sdr_gpd_frame_recv(fds[1], &type, &payload) == 0);
	CHECK(type == SDR_GPD_FRAME_STATE && payload.size == 3);
	CHECK(memcmp(payload.data, "abc", 3) == 0);
	sdr_gpd_wire_free(&payload);
	sdr_gpd_wire_init(&payload);
	CHECK(sdr_gpd_frame_recv(fds[1], &type, &payload) == 0);
	CHECK(type == SDR_GPD_FRAME_STATE_REQUEST && payload.size == 0);
	sdr_gpd_wire_free(&payload);

	/* The peer went away in the middle of a frame: a header announcing
	 * ten bytes, three of them, then nothing. */
	sdr_gpd_frame_header_pack(header, SDR_GPD_FRAME_STATE, 10);
	CHECK(write(fds[0], header, sizeof(header)) == sizeof(header));
	CHECK(write(fds[0], "abc", 3) == 3);
	CHECK(shutdown(fds[0], SHUT_WR) == 0);
	sdr_gpd_wire_init(&payload);
	CHECK(sdr_gpd_frame_recv(fds[1], &type, &payload) == ECONNRESET);
	sdr_gpd_wire_free(&payload);
	close(fds[0]);
	close(fds[1]);
}

int main(void)
{
	test_values();
	test_underflow();
	test_sections();
	test_header();
	test_frames();
	if (failures)
		return 1;
	puts("wire tests passed");
	return 0;
}
