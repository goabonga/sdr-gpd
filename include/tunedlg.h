/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_TUNEDLG_H
#define SDR_GPD_TUNEDLG_H

#include "state.h"

#include <ctui/dialog.h>
#include <ctui/numinput.h>
#include <curses.h>
#include <stdbool.h>

/* What of a tuning the dialog asks for. */
typedef enum sdr_gpd_tune_field {
	SDR_GPD_TUNE_FREQUENCY, /* megahertz */
	SDR_GPD_TUNE_RATE,	/* samples per second */
	SDR_GPD_TUNE_GAIN,	/* decibels */
} sdr_gpd_tune_field;

/* The dialog that asks for the frequency, the sample rate or the gain of
 * the receiver in use: a number within what the receiver accepts. */
typedef struct sdr_gpd_tunedlg {
	bool open;
	sdr_gpd_tune_field field;
	ctui_numinput input;
	char range[96];
	/* Why the daemon refused the number, "" before it was asked. */
	char error[160];
} sdr_gpd_tunedlg;

/* Opens the dialog on the value the receiver is tuned to. */
void sdr_gpd_tunedlg_open(sdr_gpd_tunedlg *d, sdr_gpd_tune_field field,
			  const struct sdr_gpd_receiver_state *receiver);

/* Feeds a key: digits type a number, the arrows step it, Enter accepts it
 * and Esc cancels. */
ctui_dialog_result sdr_gpd_tunedlg_key(sdr_gpd_tunedlg *d, int key);

/* Feeds a mouse event at screen cell (y, x): a left press on the close
 * button cancels, one on the ends of the field and the wheel step the
 * number. */
ctui_dialog_result sdr_gpd_tunedlg_mouse(sdr_gpd_tunedlg *d, int y, int x,
					 mmask_t bstate, int lines, int cols);

/* Writes the number of the dialog into the tuning; a gain makes it
 * manual. */
void sdr_gpd_tunedlg_apply(const sdr_gpd_tunedlg *d,
			   struct sdr_gpd_tuning *tuning);

/* Keeps the dialog open on a number the daemon refused, saying why. */
void sdr_gpd_tunedlg_refuse(sdr_gpd_tunedlg *d, const char *message);

/* Where the dialog goes on a lines x cols screen; false when too small. */
bool sdr_gpd_tunedlg_geometry(int lines, int cols, ctui_rect *box);

/* A cell of its close button, for the tests. */
bool sdr_gpd_tunedlg_close_cell(int lines, int cols, int *y, int *x);

void sdr_gpd_tunedlg_draw(const sdr_gpd_tunedlg *d, int lines, int cols);

#endif /* SDR_GPD_TUNEDLG_H */
