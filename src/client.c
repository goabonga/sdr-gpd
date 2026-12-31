/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "client.h"

#include "socket.h"
#include "wire.h"

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

/* A daemon that does not answer within this is considered stuck: opening
 * and tuning a device may take it a few seconds. */
#define DAEMON_TIMEOUT_S 8

static int connect_to(const char *path)
{
	struct sockaddr_un address;
	struct timeval timeout = {.tv_sec = DAEMON_TIMEOUT_S};
	int fd;

	if (sdr_gpd_unix_address(&address, path))
		return -ENAMETOOLONG;
	fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return -errno;
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
	if (connect(fd, (const struct sockaddr *)&address, sizeof(address)) <
	    0) {
		int error = errno;

		close(fd);
		return -error;
	}
	return fd;
}

/* Sends one request to the daemon at path and reads the state it answers. */
static int exchange(const char *path, int type, struct sdr_gpd_wire *request,
		    struct sdr_gpd_state *out)
{
	struct sdr_gpd_wire answer;
	int fd, got = 0, error = request->failed ? ENOMEM : 0;

	memset(out, 0, sizeof(*out));
	sdr_gpd_wire_init(&answer);
	fd = error ? -error : connect_to(path);
	if (fd < 0) {
		error = -fd;
	} else {
		error =
		    sdr_gpd_frame_send(fd, type, request->data, request->size);
		if (!error)
			error = sdr_gpd_frame_recv(fd, &got, &answer);
		close(fd);
	}
	if (!error && (got != SDR_GPD_FRAME_STATE ||
		       !sdr_gpd_state_decode(out, answer.data, answer.size)))
		error = EPROTO;
	sdr_gpd_wire_free(&answer);
	sdr_gpd_wire_free(request);
	return error;
}

int sdr_gpd_client_fetch(const char *path, uint32_t bins,
			 struct sdr_gpd_state *out)
{
	struct sdr_gpd_wire request;

	sdr_gpd_wire_init(&request);
	sdr_gpd_put_u32(&request, bins);
	return exchange(path, SDR_GPD_FRAME_STATE_REQUEST, &request, out);
}

int sdr_gpd_client_select(const char *path, const char *id,
			  struct sdr_gpd_state *out)
{
	struct sdr_gpd_wire request;

	sdr_gpd_wire_init(&request);
	sdr_gpd_put_str(&request, id);
	return exchange(path, SDR_GPD_FRAME_SELECT, &request, out);
}

int sdr_gpd_client_tune(const char *path, const struct sdr_gpd_tuning *tuning,
			struct sdr_gpd_state *out)
{
	struct sdr_gpd_wire request;

	sdr_gpd_wire_init(&request);
	sdr_gpd_tuning_encode(&request, tuning);
	return exchange(path, SDR_GPD_FRAME_TUNE, &request, out);
}

int sdr_gpd_client_capture(const char *path, bool start,
			   struct sdr_gpd_state *out)
{
	struct sdr_gpd_wire request;

	sdr_gpd_wire_init(&request);
	sdr_gpd_put_u32(&request, start ? 1 : 0);
	return exchange(path, SDR_GPD_FRAME_CAPTURE, &request, out);
}
