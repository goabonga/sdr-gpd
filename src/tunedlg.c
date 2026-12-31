/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "tunedlg.h"

#include <ctui/frame.h>
#include <ctui/text.h>
#include <ctui/theme.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 64, HEIGHT = 8, PAD = 2 };

#define MEGA 1e6

static const char *const titles[] = {
    [SDR_GPD_TUNE_FREQUENCY] = "Frequency",
    [SDR_GPD_TUNE_RATE] = "Sample rate",
    [SDR_GPD_TUNE_GAIN] = "Gain",
};

void sdr_gpd_tunedlg_open(sdr_gpd_tunedlg *d, sdr_gpd_tune_field field,
			  const struct sdr_gpd_receiver_state *receiver)
{
	const struct sdr_gpd_limits *limits = &receiver->limits;
	const struct sdr_gpd_tuning *tuning = &receiver->tuning;

	memset(d, 0, sizeof(*d));
	d->field = field;
	switch (field) {
	case SDR_GPD_TUNE_FREQUENCY:
		ctui_numinput_init(&d->input,
				   (double)limits->frequency_min / MEGA,
				   (double)limits->frequency_max / MEGA, 0.1,
				   (double)tuning->frequency / MEGA, 6);
		d->input.unit = "MHz";
		snprintf(d->range, sizeof(d->range),
			 "The centre of the band, from %.6f to %.6f MHz.",
			 d->input.min, d->input.max);
		break;
	case SDR_GPD_TUNE_RATE:
		ctui_numinput_init(&d->input, limits->rate_min,
				   limits->rate_max, 100000, tuning->rate, 0);
		d->input.unit = "samples/s";
		snprintf(d->range, sizeof(d->range),
			 "The width of the band, from %.0f to %.0f samples/s.",
			 d->input.min, d->input.max);
		break;
	case SDR_GPD_TUNE_GAIN:
		ctui_numinput_init(&d->input, limits->gain_min,
				   limits->gain_max, 1, tuning->gain, 1);
		d->input.unit = "dB";
		snprintf(d->range, sizeof(d->range),
			 "The gain of the receiver, from %.1f to %.1f dB.",
			 d->input.min, d->input.max);
		break;
	}
	d->open = true;
}

ctui_dialog_result sdr_gpd_tunedlg_key(sdr_gpd_tunedlg *d, int key)
{
	if (!d->open)
		return CTUI_DIALOG_CANCELLED;
	switch (ctui_numinput_key(&d->input, key)) {
	case CTUI_NUMINPUT_SUBMITTED:
		return CTUI_DIALOG_ACCEPTED;
	case CTUI_NUMINPUT_CANCELLED:
		d->open = false;
		return CTUI_DIALOG_CANCELLED;
	case CTUI_NUMINPUT_CHANGED:
		d->error[0] = '\0';
		return CTUI_DIALOG_OPEN;
	default:
		return CTUI_DIALOG_OPEN;
	}
}

bool sdr_gpd_tunedlg_geometry(int lines, int cols, ctui_rect *box)
{
	return ctui_dialog_box(lines, cols, WIDTH, HEIGHT, box);
}

bool sdr_gpd_tunedlg_close_cell(int lines, int cols, int *y, int *x)
{
	ctui_rect box;

	if (!sdr_gpd_tunedlg_geometry(lines, cols, &box))
		return false;
	for (int cx = box.x; cx < box.x + box.width; cx++)
		if (ctui_frame_close_hit(box.y, box.x, box.width, box.y, cx)) {
			*y = box.y;
			*x = cx;
			return true;
		}
	return false;
}

/* The row of the number inside the box. */
static int input_row(const ctui_rect *box)
{
	return box->y + 3;
}

ctui_dialog_result sdr_gpd_tunedlg_mouse(sdr_gpd_tunedlg *d, int y, int x,
					 mmask_t bstate, int lines, int cols)
{
	ctui_rect box;

	if (!d->open)
		return CTUI_DIALOG_CANCELLED;
	if (!sdr_gpd_tunedlg_geometry(lines, cols, &box))
		return CTUI_DIALOG_OPEN;
	if (bstate & BUTTON4_PRESSED) {
		ctui_numinput_wheel(&d->input, 1);
	} else if (bstate & BUTTON5_PRESSED) {
		ctui_numinput_wheel(&d->input, -1);
	} else if (bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED)) {
		if (ctui_frame_close_hit(box.y, box.x, box.width, y, x)) {
			d->open = false;
			return CTUI_DIALOG_CANCELLED;
		}
		if (y == input_row(&box) && x >= box.x + PAD &&
		    x < box.x + box.width - PAD)
			ctui_numinput_click(&d->input, box.width - 2 * PAD, 0,
					    x - box.x - PAD);
	}
	return CTUI_DIALOG_OPEN;
}

void sdr_gpd_tunedlg_apply(const sdr_gpd_tunedlg *d,
			   struct sdr_gpd_tuning *tuning)
{
	switch (d->field) {
	case SDR_GPD_TUNE_FREQUENCY:
		tuning->frequency = (uint64_t)llround(d->input.value * MEGA);
		break;
	case SDR_GPD_TUNE_RATE:
		tuning->rate = (uint32_t)llround(d->input.value);
		break;
	case SDR_GPD_TUNE_GAIN:
		tuning->gain = d->input.value;
		tuning->automatic = false;
		break;
	}
}

void sdr_gpd_tunedlg_refuse(sdr_gpd_tunedlg *d, const char *message)
{
	ctui_sanitize(d->error, sizeof(d->error), message,
		      ctui_theme_unicode());
}

void sdr_gpd_tunedlg_draw(const sdr_gpd_tunedlg *d, int lines, int cols)
{
	ctui_rect box;
	int inner, text = ctui_attr(CTUI_PAIR_DIALOG, false);

	if (!d->open || !sdr_gpd_tunedlg_geometry(lines, cols, &box))
		return;
	inner = box.width - 2 * PAD;
	ctui_frame_draw(box.y, box.x, box.height, box.width, true, true,
			titles[d->field]);
	ctui_frame_close_draw(box.y, box.x, box.width, true);
	ctui_put(box.y + 1, box.x + PAD, inner, d->range, text);
	ctui_numinput_draw(&d->input, input_row(&box), box.x + PAD, inner,
			   true);
	if (d->error[0] && box.height > 6)
		ctui_put(box.y + 5, box.x + PAD, inner, d->error,
			 ctui_attr(CTUI_PAIR_ERROR, true));
	if (box.height > 7)
		ctui_put(box.y + 6, box.x + PAD, inner,
			 "Enter tunes the receiver, Esc cancels", text);
}
