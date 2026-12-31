/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "server.h"

#include "socket.h"
#include "wire.h"

#include <errno.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

/* A client that stays silent longer than this is dropped. */
#define CLIENT_TIMEOUT_S 1

int sdr_gpd_server_open(struct sdr_gpd_server *server, const char *path,
			mode_t mode)
{
	struct sockaddr_un address;
	struct stat st;
	int fd;

	if (strlen(path) >= sizeof(server->path) ||
	    sdr_gpd_unix_address(&address, path))
		return ENAMETOOLONG;
	/* Only a socket is replaced, never another kind of file. */
	if (lstat(path, &st) == 0 && S_ISSOCK(st.st_mode))
		unlink(path);
	fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return errno;
	if (bind(fd, (const struct sockaddr *)&address, sizeof(address)) < 0 ||
	    chmod(path, mode) < 0 || listen(fd, 16) < 0) {
		int error = errno;

		close(fd);
		return error;
	}
	server->fd = fd;
	memcpy(server->path, path, strlen(path) + 1);
	return 0;
}

static void answer(int fd, sdr_gpd_handler handler, void *context)
{
	struct timeval timeout = {.tv_sec = CLIENT_TIMEOUT_S};
	struct sdr_gpd_wire request, reply;
	int type, reply_type;

	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
	sdr_gpd_wire_init(&request);
	sdr_gpd_wire_init(&reply);
	if (sdr_gpd_frame_recv(fd, &type, &request) == 0) {
		struct sdr_gpd_reader reader;

		sdr_gpd_reader_init(&reader, request.data, request.size);
		reply_type = handler(context, type, &reader, &reply);
		if (reply_type > 0 && !reply.failed)
			sdr_gpd_frame_send(fd, reply_type, reply.data,
					   reply.size);
	}
	sdr_gpd_wire_free(&request);
	sdr_gpd_wire_free(&reply);
}

int sdr_gpd_server_serve(struct sdr_gpd_server *server, int timeout_ms,
			 sdr_gpd_handler handler, void *context)
{
	struct pollfd waiting = {.fd = server->fd, .events = POLLIN};
	int ready = poll(&waiting, 1, timeout_ms);
	int fd;

	if (ready < 0)
		return errno == EINTR ? 0 : -errno;
	if (ready == 0)
		return 0;
	fd = accept4(server->fd, NULL, NULL, SOCK_CLOEXEC);
	if (fd < 0)
		return errno == EINTR || errno == ECONNABORTED ? 0 : -errno;
	answer(fd, handler, context);
	close(fd);
	return 1;
}

void sdr_gpd_server_close(struct sdr_gpd_server *server)
{
	if (server->fd >= 0) {
		close(server->fd);
		unlink(server->path);
	}
	server->fd = -1;
}
