/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_H
#define SDR_GPD_H

#include <stdio.h>

#define SDR_GPD_VERSION "0.1.0"

/*
 * Handles the command line. Returns the exit status of an option that ran,
 * or -1 when the interface must start.
 */
int sdr_gpd_cli(int argc, char **argv, FILE *out, FILE *err);

/* Runs the interface; returns the exit status. */
int sdr_gpd_run(void);

#endif /* SDR_GPD_H */
