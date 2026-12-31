/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "client.h"
#include "config.h"
#include "help.h"
#include "sdr-gpd.h"
#include "socket.h"

#include <ctui/frame.h>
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

typedef struct app {
	const sdr_gpd_config *config;
	const char *socket;
	sdr_gpd_help help;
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

		snprintf(label, sizeof(label), "%s  %s", state->devices[i].id,
			 state->devices[i].name);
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
}

static void fetch(app *a)
{
	static struct sdr_gpd_state state;

	took(a, sdr_gpd_client_fetch(a->socket, 1, &state), &state);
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

static void draw_body(app *a)
{
	if (body_rows() < 2)
		return;
	if (!a->have_state) {
		if (a->error)
			draw_no_daemon(a);
		return;
	}
	draw_devices(a, 1);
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
	sdr_gpd_help_draw(&a->help);
	ctui_style_end();
	refresh();
}

static void mouse(app *a)
{
	MEVENT event;

	/* One KEY_MOUSE can stand for several queued events. */
	while (getmouse(&event) == OK)
		sdr_gpd_help_mouse(&a->help, event.y, event.x, event.bstate,
				   LINES, COLS);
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
		else if (!act(a, key))
			return 0;
	}
}

int sdr_gpd_run(void)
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
		a.socket = sdr_gpd_socket_default();
		status = loop(&a);
		sdr_gpd_help_bind(NULL);
	}
	endwin();
	delscreen(screen);
	if (!ready)
		fputs("sdr: cannot configure the terminal\n", stderr);
	return status;
}
