/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "config.h"
#include "sdr-gpd.h"
#include "socket.h"

#include <stdlib.h>
#include <string.h>

static const char usage[] =
    "Usage: sdr [--socket PATH] [--ascii] [--no-color]\n"
    "       sdr --help | --version | --dump-config | --check-config\n";

static int check_config(FILE *out, FILE *err)
{
	sdr_gpd_config config;
	char error[512];

	if (!sdr_gpd_config_load(&config, error, sizeof(error))) {
		fprintf(err, "sdr: %s\n", error);
		return 1;
	}
	fprintf(out, "Configuration valid: %s\n",
		config.path[0] ? config.path : "defaults");
	return 0;
}

int sdr_gpd_cli(int argc, char **argv, FILE *out, FILE *err,
		sdr_gpd_options *options)
{
	int i = 1;

	options->socket = sdr_gpd_socket_default();
	/* ctui reads these two variables when the interface starts. */
	for (; i < argc; i++) {
		if (strcmp(argv[i], "--ascii") == 0)
			setenv("CTUI_ASCII", "1", 1);
		else if (strcmp(argv[i], "--no-color") == 0)
			setenv("NO_COLOR", "1", 1);
		else if (strcmp(argv[i], "--socket") == 0 && i + 1 < argc)
			options->socket = argv[++i];
		else
			break;
	}
	if (i == argc)
		return -1;
	if (i == argc - 1 && strcmp(argv[i], "--version") == 0) {
		fputs(SDR_GPD_VERSION "\n", out);
		return 0;
	}
	if (i == argc - 1 &&
	    (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0)) {
		fputs(usage, out);
		fputs("\nA terminal application for software-defined "
		      "radio: shows the receivers sdr-daemon detected, tunes "
		      "the one\nit is told to receive from, shows the power of "
		      "its band and captures it.\n\n"
		      "  --socket PATH  ask the daemon listening on PATH\n"
		      "  --ascii        use ASCII characters only\n"
		      "  --no-color     do not use colours (as NO_COLOR "
		      "does)\n\n"
		      "Defaults: F1 or ? shows the shortcuts; q or Ctrl+Q "
		      "quits.\n",
		      out);
		return 0;
	}
	if (i == argc - 1 && strcmp(argv[i], "--dump-config") == 0) {
		sdr_gpd_config_dump(out);
		return 0;
	}
	if (i == argc - 1 && strcmp(argv[i], "--check-config") == 0)
		return check_config(out, err);
	fputs(usage, err);
	return 2;
}
