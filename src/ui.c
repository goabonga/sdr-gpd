/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "config.h"
#include "help.h"
#include "sdr-gpd.h"

#include <ctui/statusbar.h>
#include <ctui/tabbar.h>
#include <ctui/theme.h>
#include <curses.h>
#include <locale.h>
#include <stdbool.h>
#include <unistd.h>

static void draw(const sdr_gpd_config *config, const sdr_gpd_help *help)
{
	ctui_tab tab = {.label = "sdr-gpd", .enabled = true};
	ctui_tabbar bar = {.tabs = &tab, .count = 1};
	const ctui_segment left[] = {{"sdr-gpd", CTUI_TONE_DARK, true}};
	const ctui_segment right[] = {{SDR_GPD_VERSION, CTUI_TONE_DARK, false}};

	ctui_style_begin(&config->style);
	erase();
	if (LINES > 0)
		ctui_tabbar_draw(0, &bar);
	if (LINES > 1)
		ctui_statusbar_draw(LINES - 1, left, 1, right, 1);
	sdr_gpd_help_draw(help);
	ctui_style_end();
	refresh();
}

static void mouse(sdr_gpd_help *help)
{
	MEVENT event;

	/* One KEY_MOUSE can stand for several queued events. */
	while (getmouse(&event) == OK)
		sdr_gpd_help_mouse(help, event.y, event.x, event.bstate, LINES,
				   COLS);
}

static int loop(const sdr_gpd_config *config)
{
	sdr_gpd_help help = {0};

	for (;;) {
		draw(config, &help);
		int key = getch();
		if (key == ERR)
			return 1;
		if (key == KEY_RESIZE)
			clearok(stdscr, true);
		else if (key == KEY_MOUSE)
			mouse(&help);
		else if (help.open)
			sdr_gpd_help_key(&help, key, LINES, COLS);
		else if (sdr_gpd_config_action(config, key) == SDR_GPD_ACT_HELP)
			sdr_gpd_help_open(&help);
		else if (sdr_gpd_config_action(config, key) == SDR_GPD_ACT_QUIT)
			return 0;
	}
}

int sdr_gpd_run(void)
{
	static sdr_gpd_config config;
	char error[512];

	if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
		fputs("sdr: an interactive terminal is required\n", stderr);
		return 1;
	}
	if (!sdr_gpd_config_load(&config, error, sizeof(error))) {
		fprintf(stderr, "sdr: %s\n", error);
		return 1;
	}
	setlocale(LC_ALL, "");
	SCREEN *screen = newterm(NULL, stdout, stdin);
	if (!screen) {
		fputs("sdr: cannot initialise the terminal\n", stderr);
		return 1;
	}
	bool ready =
	    raw() != ERR && noecho() != ERR && keypad(stdscr, true) != ERR;
	int status = 1;
	if (ready) {
		curs_set(0);
		set_escdelay(25);
		mouseinterval(0);
		mousemask(ALL_MOUSE_EVENTS, NULL);
		sdr_gpd_config_apply(&config);
		sdr_gpd_help_bind(&config);
		status = loop(&config);
		sdr_gpd_help_bind(NULL);
	}
	endwin();
	delscreen(screen);
	if (!ready)
		fputs("sdr: cannot configure the terminal\n", stderr);
	return status;
}
