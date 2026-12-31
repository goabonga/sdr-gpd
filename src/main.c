/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "sdr-gpd.h"

#include <stdio.h>

int main(int argc, char **argv)
{
	int status = sdr_gpd_cli(argc, argv, stdout, stderr);

	return status < 0 ? sdr_gpd_run() : status;
}
