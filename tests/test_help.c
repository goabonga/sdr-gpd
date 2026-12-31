/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * Unit tests of the shortcuts dialog. `test_help --close LINES COLS` prints
 * the cell "y x" of its close button, for the pseudo-terminal tests.
 */

#include "help.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                            \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, \
				__LINE__, #cond);                              \
			failures++;                                            \
		}                                                              \
	} while (0)

enum { LINES_ = 24, COLS_ = 80, ESC = 27 };

/* The cell of the close button of a dialog on a lines x cols screen. */
static bool close_cell(int lines, int cols, int *y, int *x)
{
	sdr_gpd_help help;
	ctui_rect box;
	int rows, columns;

	sdr_gpd_help_open(&help);
	if (!ctui_helpview_geometry(&help.view, lines, cols, &box, &rows,
				    &columns))
		return false;
	for (int cx = box.x; cx < box.x + box.width; cx++)
		if (ctui_helpview_click(&help.view, lines, cols, box.y, cx) !=
		    CTUI_DIALOG_OPEN) {
			*y = box.y;
			*x = cx;
			return true;
		}
	return false;
}

static void test_open(void)
{
	sdr_gpd_help help = {0};

	CHECK(!help.open);
	sdr_gpd_help_open(&help);
	CHECK(help.open);
	CHECK(strcmp(help.view.title, "Keyboard shortcuts") == 0);
	CHECK(ctui_helpview_lines(&help.view) > 0);
	CHECK(help.view.group_count >= 2);
	CHECK(strcmp(help.view.groups[1].title, "Receivers") == 0);
	CHECK(strcmp(help.view.groups[1].entries[0].keys, "Up / k") == 0);
	CHECK(strcmp(help.view.groups[1].entries[1].keys, "Down / j") == 0);
	CHECK(strcmp(help.view.groups[1].entries[2].keys, "Enter") == 0);
	CHECK(strcmp(help.view.groups[1].entries[3].keys, "u") == 0);
	CHECK(strcmp(help.view.groups[1].entries[4].keys, "w") == 0);
	CHECK(help.view.group_count >= 3);
	CHECK(strcmp(help.view.groups[2].title, "Tuning") == 0);
	CHECK(help.view.groups[2].count == 8);
	CHECK(strcmp(help.view.groups[2].entries[0].keys, "f") == 0);
	CHECK(strcmp(help.view.groups[2].entries[6].keys, "+ / =") == 0);
	CHECK(strcmp(help.view.groups[2].entries[7].keys, "a") == 0);
	CHECK(help.view.group_count >= 4);
	CHECK(strcmp(help.view.groups[3].title, "Capture") == 0);
	CHECK(strcmp(help.view.groups[3].entries[0].keys, "c") == 0);
}

static void test_closing_keys(void)
{
	const int keys[] = {ESC, '\n', 'q', '?', KEY_F(1)};

	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		sdr_gpd_help help;

		sdr_gpd_help_open(&help);
		sdr_gpd_help_key(&help, keys[i], LINES_, COLS_);
		CHECK(!help.open);
	}
}

static void test_scrolling_keys_keep_it_open(void)
{
	sdr_gpd_help help;

	sdr_gpd_help_open(&help);
	sdr_gpd_help_key(&help, KEY_DOWN, LINES_, COLS_);
	sdr_gpd_help_key(&help, KEY_NPAGE, LINES_, COLS_);
	CHECK(help.open);
}

static void test_close_button(void)
{
	sdr_gpd_help help;
	int y, x;

	CHECK(close_cell(LINES_, COLS_, &y, &x));
	sdr_gpd_help_open(&help);
	sdr_gpd_help_mouse(&help, y, x, BUTTON1_PRESSED, LINES_, COLS_);
	CHECK(!help.open);
}

static void test_other_clicks_and_wheel_keep_it_open(void)
{
	sdr_gpd_help help;
	int y, x;

	CHECK(close_cell(LINES_, COLS_, &y, &x));
	sdr_gpd_help_open(&help);
	sdr_gpd_help_mouse(&help, y + 2, x - 4, BUTTON1_PRESSED, LINES_, COLS_);
	sdr_gpd_help_mouse(&help, y, x, BUTTON5_PRESSED, LINES_, COLS_);
	sdr_gpd_help_mouse(&help, y, x, BUTTON4_PRESSED, LINES_, COLS_);
	CHECK(help.open);
}

static void test_bound_shortcuts(void)
{
	sdr_gpd_config config;
	sdr_gpd_help help;

	sdr_gpd_config_default(&config);
	config.bindings[SDR_GPD_ACT_HELP] =
	    (sdr_gpd_binding){.keys = {'h'}, .count = 1, .label = "h"};
	sdr_gpd_help_bind(&config);
	sdr_gpd_help_open(&help);
	CHECK(strcmp(help.view.groups[0].entries[0].keys, "h") == 0);
	CHECK(strcmp(help.view.groups[0].entries[2].keys, "q / Ctrl+Q") == 0);
	sdr_gpd_help_key(&help, KEY_F(1), LINES_, COLS_);
	CHECK(help.open);
	sdr_gpd_help_key(&help, 'h', LINES_, COLS_);
	CHECK(!help.open);
	sdr_gpd_help_bind(NULL);
	sdr_gpd_help_open(&help);
	CHECK(strcmp(help.view.groups[0].entries[0].keys, "F1 / ?") == 0);
}

static void test_closed_dialog_ignores_events(void)
{
	sdr_gpd_help help = {0};

	sdr_gpd_help_key(&help, KEY_DOWN, LINES_, COLS_);
	sdr_gpd_help_mouse(&help, 0, 0, BUTTON1_PRESSED, LINES_, COLS_);
	CHECK(!help.open);
}

int main(int argc, char **argv)
{
	if (argc == 4 && strcmp(argv[1], "--close") == 0) {
		int y, x;

		if (!close_cell((int)strtol(argv[2], NULL, 10),
				(int)strtol(argv[3], NULL, 10), &y, &x))
			return 1;
		printf("%d %d\n", y, x);
		return 0;
	}
	test_open();
	test_closing_keys();
	test_scrolling_keys_keep_it_open();
	test_close_button();
	test_other_clicks_and_wheel_keep_it_open();
	test_bound_shortcuts();
	test_closed_dialog_ignores_events();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
