/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_OPTIONS_H
#define SDR_GPD_OPTIONS_H

#include <stdbool.h>

/*
 * Reads a plain decimal number from min to max, as the options of sdr and
 * sdr-daemon take them. Returns false, leaving value alone, for anything
 * else.
 */
bool sdr_gpd_parse_number(const char *text, double min, double max,
			  double *value);

#endif /* SDR_GPD_OPTIONS_H */
