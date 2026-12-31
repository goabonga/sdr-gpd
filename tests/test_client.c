/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * The requests of sdr, against a daemon that is a thread of the test: it
 * keeps what it was asked and answers a state it made up.
 */

#include "client.h"
#include "fixture.h"
#include "server.h"

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>

/* What the next answer is: a state, a frame of another type, or none. */
enum answering { ANSWER_STATE, ANSWER_OTHER, ANSWER_DAMAGED, ANSWER_NONE };

static struct sdr_gpd_server server;
static atomic_bool stopping;
static atomic_int answering;
/* The last request. */
static int asked_type;
static uint8_t asked[256];
static size_t asked_size;
static struct sdr_gpd_state told, state;

static int handle(void *context, int type, struct sdr_gpd_reader *request,
		  struct sdr_gpd_wire *answer)
{
	(void)context;
	asked_type = type;
	asked_size = request->left < sizeof(asked) ? request->left : 0;
	memcpy(asked, request->p, asked_size);
	switch (atomic_load(&answering)) {
	case ANSWER_NONE:
		return 0;
	case ANSWER_OTHER:
		return SDR_GPD_FRAME_SELECT;
	case ANSWER_DAMAGED:
		/* A section longer than the payload. */
		sdr_gpd_put_u32(answer, SDR_GPD_SECTION_TIME);
		sdr_gpd_put_u32(answer, 64);
		return SDR_GPD_FRAME_STATE;
	default:
		sdr_gpd_state_encode(answer, &told);
		return SDR_GPD_FRAME_STATE;
	}
}

static void *serve(void *unused)
{
	(void)unused;
	while (!atomic_load(&stopping))
		sdr_gpd_server_serve(&server, 20, handle, NULL);
	return NULL;
}

static void test_requests(const char *path)
{
	struct sdr_gpd_tuning tuning = {.frequency = 433920000ULL,
					.rate = 1024000,
					.gain = 12.5,
					.automatic = true};
	struct sdr_gpd_tuning got;
	struct sdr_gpd_reader r;
	char id[SDR_GPD_ID_MAX];

	snprintf(told.devices[0].id, sizeof(told.devices[0].id), "fake:1");
	told.device_count = 1;
	told.result = EBUSY;
	snprintf(told.result_message, sizeof(told.result_message), "busy");

	CHECK(sdr_gpd_client_fetch(path, 300, &state) == 0);
	CHECK(asked_type == SDR_GPD_FRAME_STATE_REQUEST);
	sdr_gpd_reader_init(&r, asked, asked_size);
	CHECK(sdr_gpd_get_u32(&r) == 300 && !r.failed && r.left == 0);
	/* What the daemon said is what the caller reads. */
	CHECK(state.device_count == 1);
	CHECK(strcmp(state.devices[0].id, "fake:1") == 0);
	CHECK(state.result == EBUSY);
	CHECK(strcmp(state.result_message, "busy") == 0);

	CHECK(sdr_gpd_client_select(path, "fake:1", &state) == 0);
	CHECK(asked_type == SDR_GPD_FRAME_SELECT);
	sdr_gpd_reader_init(&r, asked, asked_size);
	sdr_gpd_get_str(&r, id, sizeof(id));
	CHECK(strcmp(id, "fake:1") == 0 && !r.failed && r.left == 0);

	CHECK(sdr_gpd_client_select(path, "", &state) == 0);
	sdr_gpd_reader_init(&r, asked, asked_size);
	sdr_gpd_get_str(&r, id, sizeof(id));
	CHECK(id[0] == '\0' && !r.failed);

	CHECK(sdr_gpd_client_tune(path, &tuning, &state) == 0);
	CHECK(asked_type == SDR_GPD_FRAME_TUNE);
	sdr_gpd_reader_init(&r, asked, asked_size);
	CHECK(sdr_gpd_tuning_decode(&r, &got) && r.left == 0);
	CHECK(got.frequency == 433920000ULL && got.rate == 1024000);
	CHECK(got.gain == 12.5 && got.automatic);

	CHECK(sdr_gpd_client_capture(path, true, &state) == 0);
	CHECK(asked_type == SDR_GPD_FRAME_CAPTURE);
	sdr_gpd_reader_init(&r, asked, asked_size);
	CHECK(sdr_gpd_get_u32(&r) == 1 && !r.failed && r.left == 0);
	CHECK(sdr_gpd_client_capture(path, false, &state) == 0);
	sdr_gpd_reader_init(&r, asked, asked_size);
	CHECK(sdr_gpd_get_u32(&r) == 0 && !r.failed);
}

static void test_bad_answers(const char *path)
{
	state.device_count = 7;
	atomic_store(&answering, ANSWER_OTHER);
	CHECK(sdr_gpd_client_fetch(path, 16, &state) == EPROTO);
	/* A request that failed leaves nothing of an older state. */
	CHECK(state.device_count == 0);
	atomic_store(&answering, ANSWER_DAMAGED);
	CHECK(sdr_gpd_client_fetch(path, 16, &state) == EPROTO);
	CHECK(state.device_count == 0);
	atomic_store(&answering, ANSWER_NONE);
	CHECK(sdr_gpd_client_capture(path, true, &state) == ECONNRESET);
	atomic_store(&answering, ANSWER_STATE);
	CHECK(sdr_gpd_client_fetch(path, 16, &state) == 0);
}

static void test_no_daemon(void)
{
	char longer[200];

	CHECK(sdr_gpd_client_fetch(fixture_path("nothing.sock"), 16, &state) ==
	      ENOENT);
	memset(longer, 'a', sizeof(longer) - 1);
	longer[sizeof(longer) - 1] = '\0';
	CHECK(sdr_gpd_client_select(longer, "fake:1", &state) == ENAMETOOLONG);
	/* A socket file nobody listens on. */
	fixture_put("file", "");
	CHECK(sdr_gpd_client_fetch(fixture_path("file"), 16, &state) ==
	      ECONNREFUSED);
}

int main(void)
{
	char path[4096];
	pthread_t thread;

	fixture_init();
	snprintf(path, sizeof(path), "%s", fixture_path("daemon.sock"));
	CHECK(sdr_gpd_server_open(&server, path, 0600) == 0);
	CHECK(pthread_create(&thread, NULL, serve, NULL) == 0);
	test_requests(path);
	test_bad_answers(path);
	atomic_store(&stopping, true);
	pthread_join(thread, NULL);
	sdr_gpd_server_close(&server);
	CHECK(sdr_gpd_client_fetch(path, 16, &state) == ENOENT);
	test_no_daemon();
	fixture_free();
	if (failures)
		return 1;
	puts("client tests passed");
	return 0;
}
