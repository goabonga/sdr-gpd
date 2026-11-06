/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "sdr-gpd.h"

#include <stdio.h>

int main(int argc, char **argv)
{
	return sdr_gpd_cli(argc, argv, stdout, stderr);
}
