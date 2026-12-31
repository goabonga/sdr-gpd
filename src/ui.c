/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "client.h"
#include "config.h"
#include "help.h"
#include "sdr-gpd.h"
#include "tunedlg.h"
#include "units.h"
#include "waterfall.h"

#include <ctui/frame.h>
#include <ctui/heatmap.h>
#include <ctui/linechart.h>
#include <ctui/list.h>
#include <ctui/statusbar.h>
#include <ctui/tabbar.h>
#include <ctui/text.h>
#include <ctui/theme.h>
#include <curses.h>
#include <errno.h>
#include <locale.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define BRAND_UNICODE "\xf3\xb0\x90\xbb" /* a radio tower (Nerd Fonts) */
#define BRAND_ASCII "(~)"
/* How often the daemon is asked for its state. */
#define TICK_MS 100
/* The receivers shown at once; the list scrolls past them. */
#define DEVICE_ROWS 4
/* The levels the spectrum is drawn between, in dBFS. */
#define LEVEL_MIN (-120.0)
#define LEVEL_MAX 0.0
/* The widest the band over time is drawn, in columns. */
#define WATERFALL_COLS 512
/* The least rows the spectrum keeps when the band over time is shown. */
#define SPECTRUM_ROWS 6

typedef struct app {
	const sdr_gpd_config *config;
	const char *socket;
	sdr_gpd_help help;
	sdr_gpd_tunedlg tune;
	/* What the daemon last said, and the errno value of the last
	 * request when it did not answer. */
	struct sdr_gpd_state state;
	bool have_state;
	int error;
	ctui_list devices;
	ctui_list_item items[SDR_GPD_DEVICES_MAX];
	char labels[SDR_GPD_DEVICES_MAX][256];
	/* The id of the receiver the cursor is on. */
	char cursor[SDR_GPD_ID_MAX];
	/* Why the daemon did not do what was last asked, "" when it did. */
	char notice[160];
	/* The band over time: whether it is shown, its spectra, and what
	 * they are spectra of. */
	bool waterfall;
	struct sdr_gpd_waterfall history;
	char history_id[SDR_GPD_ID_MAX];
	uint64_t history_frequency, history_samples;
	uint32_t history_rate;
} app;

/* The brand on green and its divider into the bar. */
static void draw_brand(const char *icon)
{
	const ctui_palette *palette = ctui_theme_palette();
	char text[32];

	snprintf(text, sizeof(text), " %s ", icon);
	int x = ctui_put(0, 0, COLS, text,
			 ctui_attr_color(palette->dark, palette->green));
	ctui_put(0, x, COLS - x, ctui_theme_glyphs()->hard_right,
		 ctui_attr_color(palette->green,
				 ctui_tone_background(CTUI_TONE_BAR)));
}

/* Whether a receiver is in use, to tune. */
static bool receiving(const app *a)
{
	return a->have_state && a->state.receiver.id[0];
}

/* The rows between the two bars. */
static int body_rows(void)
{
	return LINES > 2 ? LINES - 2 : 0;
}

/* Lists the receivers of the state, the cursor staying on the one it was
 * on. */
static void list_devices(app *a)
{
	const struct sdr_gpd_state *state = &a->state;
	size_t at = 0;

	for (size_t i = 0; i < state->device_count; i++) {
		char label[256];

		snprintf(label, sizeof(label), "%s  %s%s", state->devices[i].id,
			 state->devices[i].name,
			 strcmp(state->devices[i].id, state->receiver.id) == 0
			     ? "  (in use)"
			     : "");
		ctui_sanitize(a->labels[i], sizeof(a->labels[i]), label,
			      ctui_theme_unicode());
		a->items[i] = (ctui_list_item){.text = a->labels[i]};
		if (strcmp(state->devices[i].id, a->cursor) == 0)
			at = i;
	}
	a->devices.items = a->items;
	a->devices.count = state->device_count;
	a->devices.selected = at;
	a->cursor[0] = '\0';
	if (state->device_count)
		snprintf(a->cursor, sizeof(a->cursor), "%s",
			 state->devices[at].id);
}

/* Keeps the spectrum of the state for the band over time, which starts
 * again when the band is another one. */
static void remember(app *a)
{
	const struct sdr_gpd_receiver_state *receiver = &a->state.receiver;

	if (strcmp(receiver->id, a->history_id) != 0 ||
	    receiver->tuning.frequency != a->history_frequency ||
	    receiver->tuning.rate != a->history_rate) {
		sdr_gpd_waterfall_reset(&a->history);
		snprintf(a->history_id, sizeof(a->history_id), "%s",
			 receiver->id);
		a->history_frequency = receiver->tuning.frequency;
		a->history_rate = receiver->tuning.rate;
		a->history_samples = 0;
	}
	/* The same samples make the same spectrum: one row for both. */
	if (!receiver->id[0] || receiver->samples == a->history_samples)
		return;
	a->history_samples = receiver->samples;
	sdr_gpd_waterfall_push(&a->history, a->state.levels,
			       a->state.level_count);
}

/* Takes the answer of the daemon to a request, or the reason it gave
 * none. */
static void took(app *a, int error, const struct sdr_gpd_state *state)
{
	a->error = error;
	if (error)
		return;
	a->state = *state;
	a->have_state = true;
	list_devices(a);
	remember(a);
}

/* As many levels as the spectrum has dots across the terminal. */
static uint32_t spectrum_bins(void)
{
	int dots = 2 * (COLS - 10);

	if (dots < 16)
		dots = 16;
	return dots > SDR_GPD_FFT_SIZE ? SDR_GPD_FFT_SIZE : (uint32_t)dots;
}

static void fetch(app *a)
{
	static struct sdr_gpd_state state;

	took(a, sdr_gpd_client_fetch(a->socket, spectrum_bins(), &state),
	     &state);
}

/* Takes the answer to something a user asked: what the daemon refused is
 * kept to be shown. */
static void asked(app *a, int error, const struct sdr_gpd_state *state)
{
	took(a, error, state);
	a->notice[0] = '\0';
	if (!error && state->result)
		snprintf(a->notice, sizeof(a->notice), "%s",
			 state->result_message);
}

/* Receives from the receiver under the cursor. */
static void select_device(app *a)
{
	static struct sdr_gpd_state state;

	if (!a->have_state || !a->cursor[0] ||
	    strcmp(a->cursor, a->state.receiver.id) == 0)
		return;
	asked(a, sdr_gpd_client_select(a->socket, a->cursor, &state), &state);
}

static void release_device(app *a)
{
	static struct sdr_gpd_state state;

	if (!a->have_state || !a->state.receiver.id[0])
		return;
	asked(a, sdr_gpd_client_select(a->socket, "", &state), &state);
}

/* Moves the cursor of the receivers by one, up or down. */
static void step(app *a, int key)
{
	if (!a->devices.count)
		return;
	ctui_list_key(&a->devices, key, 1);
	snprintf(a->cursor, sizeof(a->cursor), "%s",
		 a->state.devices[a->devices.selected].id);
}

/* Asks the daemon for a tuning; false when it refused, with why in the
 * notice. */
static bool tune(app *a, const struct sdr_gpd_tuning *tuning)
{
	static struct sdr_gpd_state state;

	asked(a, sdr_gpd_client_tune(a->socket, tuning, &state), &state);
	return !a->error && !a->notice[0];
}

/* Steps the frequency or the gain of the receiver in use, or flips who
 * sets its gain. */
static void retune(app *a, sdr_gpd_action action)
{
	struct sdr_gpd_tuning tuning = a->state.receiver.tuning;
	const struct sdr_gpd_limits *limits = &a->state.receiver.limits;

	if (!receiving(a))
		return;
	switch (action) {
	case SDR_GPD_ACT_FREQUENCY_DOWN:
		sdr_gpd_tuning_step_frequency(&tuning, limits, -1);
		break;
	case SDR_GPD_ACT_FREQUENCY_UP:
		sdr_gpd_tuning_step_frequency(&tuning, limits, 1);
		break;
	case SDR_GPD_ACT_GAIN_DOWN:
		sdr_gpd_tuning_step_gain(&tuning, limits, -1);
		break;
	case SDR_GPD_ACT_GAIN_UP:
		sdr_gpd_tuning_step_gain(&tuning, limits, 1);
		break;
	default:
		tuning.automatic = !tuning.automatic;
		break;
	}
	tune(a, &tuning);
}

/* Starts a capture of what the receiver in use gives, or stops the one
 * that runs. */
static void toggle_capture(app *a)
{
	static struct sdr_gpd_state state;

	if (!receiving(a))
		return;
	asked(
	    a,
	    sdr_gpd_client_capture(a->socket, !a->state.capture.active, &state),
	    &state);
}

/* Opens the dialog that asks for a number of the tuning. */
static void ask_tuning(app *a, sdr_gpd_tune_field field)
{
	if (receiving(a))
		sdr_gpd_tunedlg_open(&a->tune, field, &a->state.receiver);
}

/* What the dialog of the tuning became: accepted, its number is asked of
 * the daemon, and it stays open on one the daemon refuses. */
static void tune_result(app *a, ctui_dialog_result result)
{
	struct sdr_gpd_tuning tuning = a->state.receiver.tuning;

	if (result != CTUI_DIALOG_ACCEPTED)
		return;
	if (!receiving(a)) {
		a->tune.open = false;
		return;
	}
	sdr_gpd_tunedlg_apply(&a->tune, &tuning);
	if (tune(a, &tuning) || a->error) {
		a->tune.open = false;
	} else {
		sdr_gpd_tunedlg_refuse(&a->tune, a->notice);
		a->notice[0] = '\0';
	}
}

static void draw_no_daemon(const app *a)
{
	char line[4200];

	snprintf(line, sizeof(line), "sdr-daemon does not answer on %s: %s.",
		 a->socket, strerror(a->error));
	ctui_put(2, 2, COLS - 4, line, ctui_attr(CTUI_PAIR_ERROR, false));
	if (body_rows() < 3)
		return;
	if (a->error == EACCES)
		ctui_put(3, 2, COLS - 4,
			 "The socket is for the members of the group sdr-gpd.",
			 ctui_attr(CTUI_PAIR_MUTED, false));
	else if (a->error == ENOENT || a->error == ECONNREFUSED)
		ctui_put(3, 2, COLS - 4,
			 "Is it running? Start it with: systemctl start "
			 "sdr-daemon.service",
			 ctui_attr(CTUI_PAIR_MUTED, false));
}

/* The receivers in a frame from row y; returns the row under it. */
static int draw_devices(app *a, int y)
{
	int rows = (int)a->devices.count;

	if (rows < 1)
		rows = 1;
	if (rows > DEVICE_ROWS)
		rows = DEVICE_ROWS;
	if (rows > body_rows() - 2)
		rows = body_rows() - 2;
	if (rows < 1 || COLS < 8)
		return y;
	ctui_frame_draw(y, 0, rows + 2, COLS, false, false, "Receivers");
	if (!a->devices.count) {
		ctui_put(y + 1, 2, COLS - 4, "No receiver is plugged in.",
			 ctui_attr(CTUI_PAIR_MUTED, false));
	} else {
		ctui_list_scroll(&a->devices, rows);
		ctui_list_draw(&a->devices, y + 1, 2, COLS - 4, rows);
	}
	return y + rows + 2;
}

/* The band over time under its spectrum: the newest first, each column
 * under the frequency it is the power of. */
static void draw_waterfall(const app *a, const ctui_linechart *chart, int y,
			   int rows, int chart_rows)
{
	static double values[SDR_GPD_WATERFALL_ROWS * WATERFALL_COLS];
	ctui_linechart_layout layout;
	ctui_heatmap map;
	size_t lines = (size_t)rows - 1, cols;

	if (!ctui_linechart_layout_for(chart, COLS - 2, chart_rows, &layout) ||
	    layout.plot.width < 1)
		return;
	cols = (size_t)layout.plot.width;
	if (cols > WATERFALL_COLS)
		cols = WATERFALL_COLS;
	if (lines > SDR_GPD_WATERFALL_ROWS)
		lines = SDR_GPD_WATERFALL_ROWS;
	sdr_gpd_waterfall_render(&a->history, lines, cols, values);
	ctui_heatmap_init(&map, values, lines, cols);
	map.show_cursor = false;
	ctui_heatmap_draw(&map, y, 1 + layout.plot.x, (int)cols,
			  (int)lines + 1);
}

/* The power of the band in rows rows from row y, and the band over time
 * under it when it is shown and there is room. */
static void draw_spectrum(const app *a, int y, int rows)
{
	const struct sdr_gpd_state *state = &a->state;
	const ctui_series series = {.name = "dBFS",
				    .values = state->levels,
				    .count = state->level_count,
				    .color = CTUI_ICON_CYAN};
	char low[32], high[32];
	const char *const edges[] = {low, high};
	uint64_t from, to;
	ctui_linechart chart;

	if (rows < 3 || COLS < 12 || !state->level_count)
		return;
	sdr_gpd_band_edges(&state->receiver.tuning, &from, &to);
	sdr_gpd_format_frequency(from, low, sizeof(low));
	sdr_gpd_format_frequency(to, high, sizeof(high));
	ctui_linechart_init(&chart, &series, 1);
	chart.legend = false;
	chart.fixed = true;
	chart.min = LEVEL_MIN;
	chart.max = LEVEL_MAX;
	chart.y_title = "dBFS";
	chart.x_labels = edges;
	chart.x_label_count = 2;
	if (a->waterfall && rows >= SPECTRUM_ROWS + 3) {
		int under = rows - SPECTRUM_ROWS > rows / 2
				? rows / 2
				: rows - SPECTRUM_ROWS;

		if (under > SDR_GPD_WATERFALL_ROWS + 1)
			under = SDR_GPD_WATERFALL_ROWS + 1;
		rows -= under;
		draw_waterfall(a, &chart, y + rows, under, rows);
	}
	ctui_linechart_draw(&chart, y, 1, COLS - 2, rows);
}

/* The capture that runs, or how the last one ended, and its file under
 * it, in at most rows rows from row y; returns the rows it took. */
static int draw_capture(const app *a, int y, int rows)
{
	const struct sdr_gpd_capture_state *capture = &a->state.capture;
	char line[160], path[SDR_GPD_PATH_MAX], size[32], limit[32];

	if (!capture->path[0] || rows < 1)
		return 0;
	sdr_gpd_format_size(capture->bytes, size, sizeof(size));
	sdr_gpd_format_size(capture->limit, limit, sizeof(limit));
	if (capture->active)
		snprintf(line, sizeof(line), "Capturing: %s of at most %s, in",
			 size, limit);
	else
		snprintf(line, sizeof(line), "Captured %s (%s) in", size,
			 sdr_gpd_capture_end_name(capture->end));
	ctui_put(y, 2, COLS - 4, line,
		 capture->active ? ctui_attr(CTUI_PAIR_ERROR, true)
				 : ctui_attr(CTUI_PAIR_MUTED, false));
	if (rows < 2)
		return 1;
	ctui_sanitize(path, sizeof(path), capture->path, ctui_theme_unicode());
	ctui_put(y + 1, 2, COLS - 4, path, ctui_attr(CTUI_PAIR_MUTED, false));
	return 2;
}

/* The receiver in use and what it receives, from row y. */
static void draw_receiver(const app *a, int y)
{
	const struct sdr_gpd_receiver_state *receiver = &a->state.receiver;
	char line[512], frequency[32], gain[32], name[256];
	int bottom = LINES - 1;

	if (y >= bottom)
		return;
	if (!receiver->id[0]) {
		draw_capture(a, y + 1, bottom - y - 1);
		if (receiver->error) {
			ctui_sanitize(name, sizeof(name), receiver->message,
				      ctui_theme_unicode());
			snprintf(line, sizeof(line), "%s.", name);
			ctui_put(y, 2, COLS - 4, line,
				 ctui_attr(CTUI_PAIR_ERROR, false));
		} else if (a->state.device_count) {
			snprintf(
			    line, sizeof(line),
			    "No receiver is in use. %s receives from the one "
			    "under the cursor.",
			    a->config->bindings[SDR_GPD_ACT_SELECT].label);
			ctui_put(y, 2, COLS - 4, line,
				 ctui_attr(CTUI_PAIR_MUTED, false));
		}
		return;
	}
	sdr_gpd_format_frequency(receiver->tuning.frequency, frequency,
				 sizeof(frequency));
	sdr_gpd_format_gain(&receiver->tuning, gain, sizeof(gain));
	ctui_sanitize(name, sizeof(name), receiver->id, ctui_theme_unicode());
	snprintf(line, sizeof(line),
		 "Receiving from %s: %s, %lu samples per second, gain %s", name,
		 frequency, (unsigned long)receiver->tuning.rate, gain);
	ctui_put(y, 2, COLS - 4, line, ctui_attr(CTUI_PAIR_HEADING, true));
	y += draw_capture(a, y + 1, bottom - y - 1);
	draw_spectrum(a, y + 1, bottom - y - 1);
}

static void draw_body(app *a)
{
	if (body_rows() < 2)
		return;
	if (!a->have_state) {
		if (a->error)
			draw_no_daemon(a);
		return;
	}
	draw_receiver(a, draw_devices(a, 1));
}

static void draw(app *a)
{
	bool unicode = ctui_theme_unicode();
	/* The trailing space keeps the cell of the divider. */
	ctui_tabbar bar = {.brand =
			       unicode ? BRAND_UNICODE " " : BRAND_ASCII " "};
	char notice[160] = "";
	ctui_segment left[2] = {{"sdr-gpd", CTUI_TONE_DARK, true}};
	size_t count = 1;
	const ctui_segment right[] = {{SDR_GPD_VERSION, CTUI_TONE_DARK, false}};

	if (a->error && a->have_state) {
		/* The interface shows what the daemon last said. */
		snprintf(notice, sizeof(notice), "sdr-daemon: %s",
			 strerror(a->error));
		left[count++] = (ctui_segment){notice, CTUI_TONE_BAD, false};
	} else if (a->notice[0]) {
		ctui_sanitize(notice, sizeof(notice), a->notice, unicode);
		left[count++] = (ctui_segment){notice, CTUI_TONE_BAD, false};
	}
	ctui_style_begin(&a->config->style);
	erase();
	if (LINES > 0) {
		ctui_tabbar_draw(0, &bar);
		draw_brand(unicode ? BRAND_UNICODE : BRAND_ASCII);
	}
	draw_body(a);
	if (LINES > 1)
		ctui_statusbar_draw(LINES - 1, left, count, right, 1);
	sdr_gpd_tunedlg_draw(&a->tune, LINES, COLS);
	sdr_gpd_help_draw(&a->help);
	ctui_style_end();
	refresh();
}

static void mouse(app *a)
{
	MEVENT event;

	/* One KEY_MOUSE can stand for several queued events. */
	while (getmouse(&event) == OK) {
		if (a->help.open)
			sdr_gpd_help_mouse(&a->help, event.y, event.x,
					   event.bstate, LINES, COLS);
		else if (a->tune.open)
			tune_result(a, sdr_gpd_tunedlg_mouse(
					   &a->tune, event.y, event.x,
					   event.bstate, LINES, COLS));
	}
}

/* Does what the key is bound to; false to quit. */
static bool act(app *a, int key)
{
	switch (sdr_gpd_config_action(a->config, key)) {
	case SDR_GPD_ACT_HELP:
		sdr_gpd_help_open(&a->help);
		break;
	case SDR_GPD_ACT_QUIT:
		return false;
	case SDR_GPD_ACT_UP:
		step(a, KEY_UP);
		break;
	case SDR_GPD_ACT_DOWN:
		step(a, KEY_DOWN);
		break;
	case SDR_GPD_ACT_SELECT:
		select_device(a);
		break;
	case SDR_GPD_ACT_RELEASE:
		release_device(a);
		break;
	case SDR_GPD_ACT_CAPTURE:
		toggle_capture(a);
		break;
	case SDR_GPD_ACT_WATERFALL:
		a->waterfall = !a->waterfall;
		break;
	case SDR_GPD_ACT_FREQUENCY:
		ask_tuning(a, SDR_GPD_TUNE_FREQUENCY);
		break;
	case SDR_GPD_ACT_RATE:
		ask_tuning(a, SDR_GPD_TUNE_RATE);
		break;
	case SDR_GPD_ACT_GAIN:
		ask_tuning(a, SDR_GPD_TUNE_GAIN);
		break;
	case SDR_GPD_ACT_FREQUENCY_DOWN:
	case SDR_GPD_ACT_FREQUENCY_UP:
	case SDR_GPD_ACT_GAIN_DOWN:
	case SDR_GPD_ACT_GAIN_UP:
	case SDR_GPD_ACT_AUTO_GAIN:
		retune(a, sdr_gpd_config_action(a->config, key));
		break;
	default:
		break;
	}
	return true;
}

static int loop(app *a)
{
	ctui_list_init(&a->devices, a->items, 0, false);
	timeout(TICK_MS);
	for (;;) {
		fetch(a);
		draw(a);
		int key = getch();
		if (key == ERR) {
			/* Nothing typed, or the terminal is gone. */
			if (!isatty(STDIN_FILENO))
				return 1;
			continue;
		}
		if (key == KEY_RESIZE)
			clearok(stdscr, true);
		else if (key == KEY_MOUSE)
			mouse(a);
		else if (a->help.open)
			sdr_gpd_help_key(&a->help, key, LINES, COLS);
		else if (a->tune.open)
			tune_result(a, sdr_gpd_tunedlg_key(&a->tune, key));
		else if (!act(a, key))
			return 0;
	}
}

int sdr_gpd_run(const sdr_gpd_options *options)
{
	static sdr_gpd_config config;
	static app a;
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
		a.config = &config;
		a.socket = options->socket;
		status = loop(&a);
		sdr_gpd_help_bind(NULL);
	}
	endwin();
	delscreen(screen);
	if (!ready)
		fputs("sdr: cannot configure the terminal\n", stderr);
	return status;
}
