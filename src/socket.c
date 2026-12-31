/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "socket.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

const char *sdr_gpd_socket_default(void)
{
	const char *given = getenv("SDR_GPD_SOCKET");

	return given && *given ? given : SDR_GPD_SOCKET_DEFAULT;
}

int sdr_gpd_unix_address(struct sockaddr_un *address, const char *path)
{
	size_t length = strlen(path);

	if (length >= sizeof(address->sun_path))
		return ENAMETOOLONG;
	memset(address, 0, sizeof(*address));
	address->sun_family = AF_UNIX;
	memcpy(address->sun_path, path, length);
	return 0;
}
