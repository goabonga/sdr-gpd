/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_H
#define SDR_GPD_H

#include <stdio.h>

#define SDR_GPD_VERSION "0.1.0"

/* What the command line asks of the interface. */
typedef struct sdr_gpd_options {
	const char *socket; /* where sdr-daemon listens */
} sdr_gpd_options;

/*
 * Handles the command line and fills options. Returns the exit status of an
 * option that ran, or -1 when the interface must start.
 */
int sdr_gpd_cli(int argc, char **argv, FILE *out, FILE *err,
		sdr_gpd_options *options);

/* Runs the interface; returns the exit status. */
int sdr_gpd_run(const sdr_gpd_options *options);

#endif /* SDR_GPD_H */
