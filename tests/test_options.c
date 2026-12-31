/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "options.h"

int main(void)
{
	double value = -1;

	CHECK(sdr_gpd_parse_number("60", 0, 86400, &value) && value == 60);
	CHECK(sdr_gpd_parse_number("0", 0, 86400, &value) && value == 0);
	CHECK(sdr_gpd_parse_number("0.5", 0, 86400, &value) && value == 0.5);
	CHECK(sdr_gpd_parse_number("86400", 0, 86400, &value));
	value = 7;
	/* Out of range, or no plain number: the value is left alone. */
	CHECK(!sdr_gpd_parse_number("86401", 0, 86400, &value));
	CHECK(!sdr_gpd_parse_number("0.5", 1, 10, &value));
	CHECK(!sdr_gpd_parse_number("", 0, 10, &value));
	CHECK(!sdr_gpd_parse_number("-1", -5, 10, &value));
	CHECK(!sdr_gpd_parse_number("+1", 0, 10, &value));
	CHECK(!sdr_gpd_parse_number("1e1", 0, 100, &value));
	CHECK(!sdr_gpd_parse_number("nan", 0, 10, &value));
	CHECK(!sdr_gpd_parse_number("inf", 0, 10, &value));
	CHECK(!sdr_gpd_parse_number("1.2.3", 0, 10, &value));
	CHECK(!sdr_gpd_parse_number(".", 0, 10, &value));
	CHECK(!sdr_gpd_parse_number("5 ", 0, 10, &value));
	CHECK(!sdr_gpd_parse_number("0x5", 0, 10, &value));
	CHECK(value == 7);
	if (failures)
		return 1;
	puts("options tests passed");
	return 0;
}
