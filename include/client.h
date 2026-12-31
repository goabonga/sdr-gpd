/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_CLIENT_H
#define SDR_GPD_CLIENT_H

#include "state.h"

/*
 * What sdr asks of the daemon listening on the socket at path. Each request
 * returns 0 with the state of the daemon after it did, or did not do, what
 * was asked: state.result says which. Otherwise it returns an errno value:
 * ENOENT or ECONNREFUSED when no daemon listens there, EACCES when the
 * socket is for others, EPROTONOSUPPORT for a daemon of another protocol
 * version, EPROTO for an answer that cannot be read.
 */

/* The state alone, with at most bins levels of the spectrum. */
int sdr_gpd_client_fetch(const char *path, uint32_t bins,
			 struct sdr_gpd_state *out);

/* Receive from the device of that id; an empty id releases the one in
 * use. */
int sdr_gpd_client_select(const char *path, const char *id,
			  struct sdr_gpd_state *out);

/* Tune the device in use. */
int sdr_gpd_client_tune(const char *path, const struct sdr_gpd_tuning *tuning,
			struct sdr_gpd_state *out);

/* Start or stop a capture. */
int sdr_gpd_client_capture(const char *path, bool start,
			   struct sdr_gpd_state *out);

#endif /* SDR_GPD_CLIENT_H */
