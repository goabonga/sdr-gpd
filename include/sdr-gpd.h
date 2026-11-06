/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_H
#define SDR_GPD_H

#include <stdio.h>

#define SDR_GPD_VERSION "0.0.0"

/* Handles the command line; returns the exit status. */
int sdr_gpd_cli(int argc, char **argv, FILE *out, FILE *err);

#endif /* SDR_GPD_H */
