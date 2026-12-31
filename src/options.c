/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "options.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

bool sdr_gpd_parse_number(const char *text, double min, double max,
			  double *value)
{
	char *end;
	double number;

	/* Digits and a point only: no sign, no exponent, no "nan". */
	if (!*text || strspn(text, "0123456789.") != strlen(text))
		return false;
	errno = 0;
	number = strtod(text, &end);
	if (errno || end == text || *end || !isfinite(number) || number < min ||
	    number > max)
		return false;
	*value = number;
	return true;
}
