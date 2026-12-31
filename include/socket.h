/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_SOCKET_H
#define SDR_GPD_SOCKET_H

#include <sys/socket.h>
#include <sys/un.h>

/* The socket of sdr-daemon when nothing else is given. */
#define SDR_GPD_SOCKET_DEFAULT "/run/sdr-gpd/sdr-daemon.sock"

/* SDR_GPD_SOCKET if set, else SDR_GPD_SOCKET_DEFAULT. */
const char *sdr_gpd_socket_default(void);

/* Fills in the address of the Unix socket at path: 0 or ENAMETOOLONG. */
int sdr_gpd_unix_address(struct sockaddr_un *address, const char *path);

#endif /* SDR_GPD_SOCKET_H */
