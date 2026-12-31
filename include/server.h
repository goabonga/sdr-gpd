/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_SERVER_H
#define SDR_GPD_SERVER_H

#include <stddef.h>
#include <sys/stat.h>

struct sdr_gpd_server {
	int fd;
	char path[108];
};

/*
 * Listens on the Unix socket at path, replacing a socket file left by a
 * daemon that is gone, with the permissions mode. Returns 0 or an errno
 * value.
 */
int sdr_gpd_server_open(struct sdr_gpd_server *server, const char *path,
			mode_t mode);

/*
 * Answers one request: the type of the frame received, a reader over its
 * payload and the payload of the answer to fill. Returns the type of the
 * answer, or 0 to send none.
 */
struct sdr_gpd_wire;
struct sdr_gpd_reader;
typedef int (*sdr_gpd_handler)(void *context, int type,
			       struct sdr_gpd_reader *request,
			       struct sdr_gpd_wire *answer);

/*
 * Waits up to timeout_ms for a client and answers its request with the
 * handler. Returns 1 when a client was served (or dropped for a damaged
 * request), 0 on timeout, or a negative errno value.
 */
int sdr_gpd_server_serve(struct sdr_gpd_server *server, int timeout_ms,
			 sdr_gpd_handler handler, void *context);

/* Stops listening and removes the socket file. */
void sdr_gpd_server_close(struct sdr_gpd_server *server);

#endif /* SDR_GPD_SERVER_H */
