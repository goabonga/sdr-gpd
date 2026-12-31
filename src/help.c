/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "help.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static const sdr_gpd_config *bound;
static sdr_gpd_config defaults;
static ctui_help_entry general[3];
static ctui_help_entry receivers[5];
static ctui_help_entry tuning[8];
static ctui_help_entry capture[1];
static const ctui_help_group groups[] = {
    {"General", general, COUNT(general)},
    {"Receivers", receivers, COUNT(receivers)},
    {"Tuning", tuning, COUNT(tuning)},
    {"Capture", capture, COUNT(capture)},
};

static const struct {
	sdr_gpd_action action;
	const char *text;
} tunings[COUNT(tuning)] = {
    {SDR_GPD_ACT_FREQUENCY, "Set the frequency"},
    {SDR_GPD_ACT_FREQUENCY_DOWN, "Go down a tenth of the band"},
    {SDR_GPD_ACT_FREQUENCY_UP, "Go up a tenth of the band"},
    {SDR_GPD_ACT_RATE, "Set the sample rate"},
    {SDR_GPD_ACT_GAIN, "Set the gain"},
    {SDR_GPD_ACT_GAIN_DOWN, "Lower the gain by 1 dB"},
    {SDR_GPD_ACT_GAIN_UP, "Raise the gain by 1 dB"},
    {SDR_GPD_ACT_AUTO_GAIN, "Automatic gain on or off"},
};

/* The bound configuration, or the defaults. */
static const sdr_gpd_config *config(void)
{
	if (bound)
		return bound;
	if (!defaults.bindings[SDR_GPD_ACT_QUIT].count)
		sdr_gpd_config_default(&defaults);
	return &defaults;
}

void sdr_gpd_help_bind(const sdr_gpd_config *c)
{
	bound = c;
}

void sdr_gpd_help_open(sdr_gpd_help *help)
{
	const sdr_gpd_config *c = config();

	general[0] = (ctui_help_entry){c->bindings[SDR_GPD_ACT_HELP].label,
				       "Show the keyboard shortcuts"};
	general[1] = (ctui_help_entry){"Esc", "Close the shortcuts"};
	general[2] =
	    (ctui_help_entry){c->bindings[SDR_GPD_ACT_QUIT].label, "Quit"};
	receivers[0] = (ctui_help_entry){c->bindings[SDR_GPD_ACT_UP].label,
					 "Move to the receiver above"};
	receivers[1] = (ctui_help_entry){c->bindings[SDR_GPD_ACT_DOWN].label,
					 "Move to the receiver below"};
	receivers[2] = (ctui_help_entry){c->bindings[SDR_GPD_ACT_SELECT].label,
					 "Receive from this receiver"};
	receivers[3] = (ctui_help_entry){c->bindings[SDR_GPD_ACT_RELEASE].label,
					 "Release the receiver in use"};
	for (size_t i = 0; i < COUNT(tuning); i++)
		tuning[i] = (ctui_help_entry){
		    c->bindings[tunings[i].action].label, tunings[i].text};
	capture[0] = (ctui_help_entry){c->bindings[SDR_GPD_ACT_CAPTURE].label,
				       "Start a capture, or stop it"};
	receivers[4] =
	    (ctui_help_entry){c->bindings[SDR_GPD_ACT_WATERFALL].label,
			      "Show the band over time, or hide it"};
	ctui_helpview_init(&help->view, groups, COUNT(groups));
	help->view.title = "Keyboard shortcuts";
	help->open = true;
}

void sdr_gpd_help_key(sdr_gpd_help *help, int key, int lines, int cols)
{
	if (!help->open)
		return;
	if (sdr_gpd_config_action(config(), key) == SDR_GPD_ACT_HELP ||
	    ctui_helpview_key(&help->view, key, lines, cols) !=
		CTUI_DIALOG_OPEN)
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
