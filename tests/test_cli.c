/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "sdr-gpd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;

#define CHECK(cond)                                                            \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, \
				__LINE__, #cond);                              \
			failures++;                                            \
		}                                                              \
	} while (0)

typedef struct run {
	int status;
	char out[4096], err[4096];
} run;

/* What the last command line asked of the interface. */
static sdr_gpd_options options;

static void slurp(FILE *f, char *buf, size_t cap)
{
	size_t n = 0;

	if (fseek(f, 0, SEEK_SET) == 0)
		n = fread(buf, 1, cap - 1, f);
	buf[n] = '\0';
	fclose(f);
}

static run cli(int argc, const char *const *args)
{
	run r;
	char *argv[8];
	FILE *out = tmpfile(), *err = tmpfile();

	if (!out || !err) {
		perror("tmpfile");
		exit(1);
	}
	for (int i = 0; i < argc; i++)
		argv[i] = (char *)args[i];
	argv[argc] = NULL;
	r.status = sdr_gpd_cli(argc, argv, out, err, &options);
	slurp(out, r.out, sizeof(r.out));
	slurp(err, r.err, sizeof(r.err));
	return r;
}

static void test_version(void)
{
	const char *args[] = {"sdr", "--version"};
	run r = cli(2, args);

	CHECK(r.status == 0);
	CHECK(strcmp(r.out, SDR_GPD_VERSION "\n") == 0);
	CHECK(r.err[0] == '\0');
}

static void test_interface(void)
{
	const char *args[] = {"sdr"};
	run r = cli(1, args);

	CHECK(r.status == -1);
	CHECK(r.out[0] == '\0');
	CHECK(r.err[0] == '\0');
}

static void test_display_options(void)
{
	const char *args[] = {"sdr", "--ascii", "--no-color"};
	const char *version[] = {"sdr", "--no-color", "--version"};
	const char *late[] = {"sdr", "--version", "--ascii"};
	run r;

	unsetenv("CTUI_ASCII");
	unsetenv("NO_COLOR");
	r = cli(3, args);
	CHECK(r.status == -1);
	CHECK(r.out[0] == '\0' && r.err[0] == '\0');
	CHECK(getenv("CTUI_ASCII") != NULL);
	CHECK(getenv("NO_COLOR") != NULL);
	r = cli(3, version);
	CHECK(r.status == 0);
	CHECK(strcmp(r.out, SDR_GPD_VERSION "\n") == 0);
	r = cli(3, late);
	CHECK(r.status == 2);
	unsetenv("CTUI_ASCII");
	unsetenv("NO_COLOR");
}

static void test_socket(void)
{
	const char *plain[] = {"sdr"};
	const char *given[] = {"sdr", "--socket", "/tmp/elsewhere.sock",
			       "--ascii"};
	const char *version[] = {"sdr", "--socket", "/tmp/x", "--version"};
	const char *missing[] = {"sdr", "--socket"};
	run r;

	unsetenv("SDR_GPD_SOCKET");
	r = cli(1, plain);
	CHECK(r.status == -1);
	CHECK(strcmp(options.socket, "/run/sdr-gpd/sdr-daemon.sock") == 0);
	setenv("SDR_GPD_SOCKET", "/tmp/environment.sock", 1);
	r = cli(1, plain);
	CHECK(r.status == -1);
	CHECK(strcmp(options.socket, "/tmp/environment.sock") == 0);
	/* The option wins over the environment. */
	r = cli(4, given);
	CHECK(r.status == -1);
	CHECK(r.out[0] == '\0' && r.err[0] == '\0');
	CHECK(strcmp(options.socket, "/tmp/elsewhere.sock") == 0);
	unsetenv("SDR_GPD_SOCKET");
	unsetenv("CTUI_ASCII");
	r = cli(4, version);
	CHECK(r.status == 0);
	r = cli(2, missing);
	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: sdr", 10) == 0);
}

static void test_help(void)
{
	const char *args[] = {"sdr", "--help"};
	run r = cli(2, args);

	CHECK(r.status == 0);
	CHECK(strncmp(r.out, "Usage: sdr", 10) == 0);
	CHECK(strstr(r.out, "--ascii") && strstr(r.out, "--no-color"));
	CHECK(strstr(r.out, "--socket PATH") != NULL);
	CHECK(r.err[0] == '\0');
}

static void test_dump_config(void)
{
	const char *args[] = {"sdr", "--dump-config"};
	run r = cli(2, args);

	CHECK(r.status == 0);
	CHECK(strncmp(r.out, "# sdr-gpd configuration", 23) == 0);
	CHECK(strstr(r.out, "[keybindings]\nhelp = [\"F1\", \"?\"]\n") != NULL);
	CHECK(strstr(r.out, "[theme]\n") != NULL);
	CHECK(r.err[0] == '\0');
}

static void test_check_config(void)
{
	char home[] = "/tmp/sdr-gpd-cli-XXXXXX", folder[256], path[320];
	const char *args[] = {"sdr", "--check-config"};

	if (!mkdtemp(home)) {
		CHECK(!"mkdtemp");
		return;
	}
	snprintf(folder, sizeof(folder), "%s/sdr-gpd", home);
	snprintf(path, sizeof(path), "%s/config.toml", folder);
	setenv("XDG_CONFIG_HOME", home, 1);
	run r = cli(2, args);
	CHECK(r.status == 0);
	CHECK(strcmp(r.out, "Configuration valid: defaults\n") == 0);

	mkdir(folder, 0700);
	FILE *f = fopen(path, "w");
	if (f) {
		fputs("[keybindings]\nquit = \"x\"\n", f);
		fclose(f);
	}
	r = cli(2, args);
	CHECK(r.status == 0);
	CHECK(strstr(r.out, path) != NULL);

	f = fopen(path, "w");
	if (f) {
		fputs("[colours]\n", f);
		fclose(f);
	}
	r = cli(2, args);
	CHECK(r.status == 1);
	CHECK(strncmp(r.err, "sdr: ", 5) == 0);
	CHECK(strstr(r.err, "unknown configuration table") != NULL);
	unlink(path);
	rmdir(folder);
	rmdir(home);
	unsetenv("XDG_CONFIG_HOME");
}

static void test_invalid_arguments(void)
{
	const char *unknown[] = {"sdr", "--unknown"};
	const char *extra[] = {"sdr", "--version", "extra"};
	run r = cli(2, unknown);

	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: sdr", 10) == 0);
	CHECK(r.out[0] == '\0');
	r = cli(3, extra);
	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: sdr", 10) == 0);
}

int main(void)
{
	test_version();
	test_interface();
	test_display_options();
	test_socket();
	test_help();
	test_dump_config();
	test_check_config();
	test_invalid_arguments();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
