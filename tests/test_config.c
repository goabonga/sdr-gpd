/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "config.h"

#include <curses.h>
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

static char home[] = "/tmp/sdr-gpd-config-XXXXXX";
static char folder[256], path[320];

static bool load(const char *text, sdr_gpd_config *c, char *error, size_t cap)
{
	FILE *f = fopen(path, "w");

	sdr_gpd_config_default(c);
	if (!f)
		return false;
	fputs(text, f);
	fclose(f);
	return sdr_gpd_config_load(c, error, cap);
}

static void test_key_names(void)
{
	CHECK(sdr_gpd_config_key("Ctrl+Q") == 17);
	CHECK(sdr_gpd_config_key("ctrl+q") == 17);
	CHECK(sdr_gpd_config_key("F1") == KEY_F(1));
	CHECK(sdr_gpd_config_key("F24") == KEY_F(24));
	CHECK(sdr_gpd_config_key("PageDown") == KEY_NPAGE);
	CHECK(sdr_gpd_config_key("Enter") == '\n');
	CHECK(sdr_gpd_config_key("?") == '?');
	CHECK(sdr_gpd_config_key("F25") == -1);
	CHECK(sdr_gpd_config_key("Hyper+X") == -1);
	CHECK(sdr_gpd_config_key("") == -1);
}

static void test_defaults(void)
{
	sdr_gpd_config c;

	sdr_gpd_config_default(&c);
	CHECK(sdr_gpd_config_action(&c, 'q') == SDR_GPD_ACT_QUIT);
	CHECK(sdr_gpd_config_action(&c, 17) == SDR_GPD_ACT_QUIT);
	CHECK(sdr_gpd_config_action(&c, KEY_F(1)) == SDR_GPD_ACT_HELP);
	CHECK(sdr_gpd_config_action(&c, '?') == SDR_GPD_ACT_HELP);
	CHECK(sdr_gpd_config_action(&c, KEY_UP) == SDR_GPD_ACT_UP);
	CHECK(sdr_gpd_config_action(&c, 'k') == SDR_GPD_ACT_UP);
	CHECK(sdr_gpd_config_action(&c, KEY_DOWN) == SDR_GPD_ACT_DOWN);
	CHECK(sdr_gpd_config_action(&c, 'j') == SDR_GPD_ACT_DOWN);
	CHECK(sdr_gpd_config_action(&c, '\n') == SDR_GPD_ACT_SELECT);
	CHECK(sdr_gpd_config_action(&c, KEY_ENTER) == SDR_GPD_ACT_SELECT);
	CHECK(sdr_gpd_config_action(&c, 'u') == SDR_GPD_ACT_RELEASE);
	CHECK(sdr_gpd_config_action(&c, 'f') == SDR_GPD_ACT_FREQUENCY);
	CHECK(sdr_gpd_config_action(&c, KEY_LEFT) ==
	      SDR_GPD_ACT_FREQUENCY_DOWN);
	CHECK(sdr_gpd_config_action(&c, KEY_RIGHT) == SDR_GPD_ACT_FREQUENCY_UP);
	CHECK(sdr_gpd_config_action(&c, 'r') == SDR_GPD_ACT_RATE);
	CHECK(sdr_gpd_config_action(&c, 'g') == SDR_GPD_ACT_GAIN);
	CHECK(sdr_gpd_config_action(&c, '-') == SDR_GPD_ACT_GAIN_DOWN);
	CHECK(sdr_gpd_config_action(&c, '+') == SDR_GPD_ACT_GAIN_UP);
	CHECK(sdr_gpd_config_action(&c, '=') == SDR_GPD_ACT_GAIN_UP);
	CHECK(sdr_gpd_config_action(&c, 'a') == SDR_GPD_ACT_AUTO_GAIN);
	CHECK(sdr_gpd_config_action(&c, 'c') == SDR_GPD_ACT_CAPTURE);
	CHECK(sdr_gpd_config_action(&c, 'w') == SDR_GPD_ACT_WATERFALL);
	CHECK(sdr_gpd_config_action(&c, 'Z') == SDR_GPD_ACT_COUNT);
	CHECK(strcmp(c.bindings[SDR_GPD_ACT_HELP].label, "F1 / ?") == 0);
	CHECK(strcmp(c.bindings[SDR_GPD_ACT_QUIT].label, "q / Ctrl+Q") == 0);
	CHECK(c.foreground == -1 && c.background == -1);
}

static void test_missing_file(void)
{
	sdr_gpd_config c;
	char error[256] = "";

	unlink(path);
	CHECK(sdr_gpd_config_load(&c, error, sizeof(error)));
	CHECK(c.path[0] == '\0');
	CHECK(sdr_gpd_config_action(&c, 'q') == SDR_GPD_ACT_QUIT);
}

static void test_overrides(void)
{
	sdr_gpd_config c;
	char error[256] = "";

	CHECK(load("[keybindings]\nquit = \"x\"\nhelp = []\n"
		   "[theme]\nbar = 17\naccent = \"#ff0000\"\n"
		   "background = \"bright_blue\"\nforeground = \"default\"\n",
		   &c, error, sizeof(error)));
	CHECK(strcmp(c.path, path) == 0);
	CHECK(sdr_gpd_config_action(&c, 'x') == SDR_GPD_ACT_QUIT);
	CHECK(sdr_gpd_config_action(&c, 'q') == SDR_GPD_ACT_COUNT);
	CHECK(sdr_gpd_config_action(&c, KEY_F(1)) == SDR_GPD_ACT_COUNT);
	CHECK(strcmp(c.bindings[SDR_GPD_ACT_HELP].label, "Disabled") == 0);
	CHECK(c.palette.bar == 17);
	CHECK(c.palette.accent == 196);
	CHECK(c.background == 12);
	CHECK(c.foreground == -1);
}

static void test_errors(void)
{
	static const struct {
		const char *text, *message;
	} cases[] = {
	    {"[keybindings]\nfly = \"f\"\n", "fly: unknown action"},
	    {"[keybindings]\nquit = []\n", "quit: must have a shortcut"},
	    {"[keybindings]\nquit = \"Hyper+X\"\n", "quit: invalid shortcut"},
	    {"[keybindings]\nhelp = \"q\"\n",
	     "keybindings: conflict between help and quit"},
	    {"[keybindings]\nhelp = 1\n",
	     "expected a shortcut string or array"},
	    {"[keybindings]\nhelp = [\"a\", \"b\", \"c\", \"d\", \"e\"]\n",
	     "expected up to four distinct shortcut strings"},
	    {"[theme]\nbar = 256\n", "bar: expected -1..255"},
	    {"[theme]\nbar = \"#12345\"\n", "bar: expected -1..255"},
	    {"[theme]\nglow = 1\n", "glow: unknown theme color"},
	    {"[colours]\n", "colours: unknown configuration table"},
	    {"[keybindings\n", path},
	};

	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		sdr_gpd_config c;
		char error[512] = "";
		bool ok = load(cases[i].text, &c, error, sizeof(error));
		CHECK(!ok);
		CHECK(strstr(error, cases[i].message) != NULL);
		if (ok || !strstr(error, cases[i].message))
			fprintf(stderr, "  case %zu: %s\n", i, error);
	}
}

static void test_dump_is_valid(void)
{
	sdr_gpd_config c, defaults;
	char error[512] = "";
	FILE *f = fopen(path, "w");

	CHECK(f != NULL);
	if (!f)
		return;
	sdr_gpd_config_dump(f);
	fclose(f);
	CHECK(sdr_gpd_config_load(&c, error, sizeof(error)));
	sdr_gpd_config_default(&defaults);
	CHECK(memcmp(c.bindings, defaults.bindings, sizeof(c.bindings)) == 0);
	CHECK(memcmp(&c.palette, &defaults.palette, sizeof(c.palette)) == 0);
}

int main(void)
{
	if (!mkdtemp(home))
		return 1;
	snprintf(folder, sizeof(folder), "%s/sdr-gpd", home);
	snprintf(path, sizeof(path), "%s/config.toml", folder);
	mkdir(folder, 0700);
	setenv("XDG_CONFIG_HOME", home, 1);
	test_key_names();
	test_defaults();
	test_missing_file();
	test_overrides();
	test_errors();
	test_dump_is_valid();
	unlink(path);
	rmdir(folder);
	rmdir(home);
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
