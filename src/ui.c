/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "sdr-gpd.h"

#include <ctui/statusbar.h>
#include <ctui/tabbar.h>
#include <ctui/theme.h>
#include <curses.h>
#include <locale.h>
#include <stdbool.h>
#include <unistd.h>

#define CTRL_Q 17

static void draw(void)
{
	ctui_tab tab = {.label = "sdr-gpd", .enabled = true};
	ctui_tabbar bar = {.tabs = &tab, .count = 1};
	const ctui_segment left[] = {{"sdr-gpd", CTUI_TONE_DARK, true}};
	const ctui_segment right[] = {{SDR_GPD_VERSION, CTUI_TONE_DARK, false}};

	erase();
	if (LINES > 0)
		ctui_tabbar_draw(0, &bar);
	if (LINES > 1)
		ctui_statusbar_draw(LINES - 1, left, 1, right, 1);
	refresh();
}

static int loop(void)
{
	for (;;) {
		draw();
		int key = getch();
		if (key == ERR)
			return 1;
		if (key == 'q' || key == CTRL_Q)
			return 0;
		if (key == KEY_RESIZE)
			clearok(stdscr, true);
	}
}

int sdr_gpd_run(void)
{
	if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
		fputs("sdr: an interactive terminal is required\n", stderr);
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
		ctui_theme_init();
		status = loop();
	}
	endwin();
	delscreen(screen);
	if (!ready)
		fputs("sdr: cannot configure the terminal\n", stderr);
	return status;
}
