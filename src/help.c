/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "help.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static const ctui_help_entry general[] = {
    {"F1 / ?", "Show the keyboard shortcuts"},
    {"Esc", "Close the shortcuts"},
    {"q / Ctrl+Q", "Quit"},
};

static const ctui_help_group groups[] = {
    {"General", general, COUNT(general)},
};

void sdr_gpd_help_open(sdr_gpd_help *help)
{
	ctui_helpview_init(&help->view, groups, COUNT(groups));
	help->view.title = "Keyboard shortcuts";
	help->open = true;
}

void sdr_gpd_help_key(sdr_gpd_help *help, int key, int lines, int cols)
{
	if (!help->open)
		return;
	if (key == KEY_F(1) || ctui_helpview_key(&help->view, key, lines,
						 cols) != CTUI_DIALOG_OPEN)
		help->open = false;
}

void sdr_gpd_help_mouse(sdr_gpd_help *help, int y, int x, mmask_t bstate,
			int lines, int cols)
{
	if (!help->open)
		return;
	if (bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED)) {
		if (ctui_helpview_click(&help->view, lines, cols, y, x) !=
		    CTUI_DIALOG_OPEN)
			help->open = false;
	} else if (bstate & BUTTON4_PRESSED) {
		ctui_helpview_wheel(&help->view, lines, cols, -1);
	} else if (bstate & BUTTON5_PRESSED) {
		ctui_helpview_wheel(&help->view, lines, cols, 1);
	}
}

void sdr_gpd_help_draw(const sdr_gpd_help *help)
{
	if (help->open)
		ctui_helpview_draw(&help->view);
}
