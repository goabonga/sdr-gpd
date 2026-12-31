/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "sdr-gpd.h"

#include <string.h>

static const char usage[] = "Usage: sdr [--help | --version]\n";

int sdr_gpd_cli(int argc, char **argv, FILE *out, FILE *err)
{
	if (argc == 1)
		return -1;
	if (argc == 2 && strcmp(argv[1], "--version") == 0) {
		fputs(SDR_GPD_VERSION "\n", out);
		return 0;
	}
	if (argc == 2 &&
	    (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
		fputs(usage, out);
		fputs(
		    "\nA terminal application for software-defined radio.\nF1 "
		    "or ? shows the shortcuts; q or Ctrl+Q quits.\n",
		    out);
		return 0;
	}
	fputs(usage, err);
	return 2;
}
