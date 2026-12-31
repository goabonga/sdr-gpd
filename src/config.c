/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "config.h"
#include "toml_bridge.h"

#include <ctui/terminal.h>
#include <curses.h>
#include <errno.h>
#include <fcntl.h>
#include <json-c/json.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct action_spec {
	const char *name, *defaults[SDR_GPD_BINDING_KEYS];
} action_spec;

static const action_spec actions[SDR_GPD_ACT_COUNT] = {
    [SDR_GPD_ACT_HELP] = {"help", {"F1", "?"}},
    [SDR_GPD_ACT_QUIT] = {"quit", {"q", "Ctrl+Q"}},
    [SDR_GPD_ACT_UP] = {"up", {"Up", "k"}},
    [SDR_GPD_ACT_DOWN] = {"down", {"Down", "j"}},
    [SDR_GPD_ACT_SELECT] = {"select", {"Enter"}},
    [SDR_GPD_ACT_RELEASE] = {"release", {"u"}},
    [SDR_GPD_ACT_FREQUENCY] = {"frequency", {"f"}},
    [SDR_GPD_ACT_FREQUENCY_DOWN] = {"frequency_down", {"Left"}},
    [SDR_GPD_ACT_FREQUENCY_UP] = {"frequency_up", {"Right"}},
    [SDR_GPD_ACT_RATE] = {"rate", {"r"}},
    [SDR_GPD_ACT_GAIN] = {"gain", {"g"}},
    [SDR_GPD_ACT_GAIN_DOWN] = {"gain_down", {"-"}},
    [SDR_GPD_ACT_GAIN_UP] = {"gain_up", {"+", "="}},
    [SDR_GPD_ACT_AUTO_GAIN] = {"auto_gain", {"a"}},
    [SDR_GPD_ACT_CAPTURE] = {"capture", {"c"}},
    [SDR_GPD_ACT_WATERFALL] = {"waterfall", {"w"}},
};

static int normalize(int key)
{
	if (key == 127)
		return KEY_BACKSPACE;
	if (key == KEY_ENTER || key == '\r')
		return '\n';
	return key;
}

int sdr_gpd_config_key(const char *name)
{
	size_t n = strlen(name);

	if (n == 6 && !strncasecmp(name, "Ctrl+", 5)) {
		unsigned char c = (unsigned char)name[5];
		if (c >= 'a' && c <= 'z')
			c = (unsigned char)(c - 'a' + 'A');
		if (c >= 'A' && c <= 'Z')
			return c - 'A' + 1;
	}
	if ((name[0] == 'F' || name[0] == 'f') && n >= 2) {
		char *end;
		long f = strtol(name + 1, &end, 10);
		if (!*end && f >= 1 && f <= 24)
			return KEY_F((int)f);
	}
	static const struct {
		const char *name;
		int code;
	} special[] = {
	    {"Backspace", KEY_BACKSPACE},
	    {"Delete", KEY_DC},
	    {"Enter", '\n'},
	    {"Tab", '\t'},
	    {"Space", ' '},
	    {"Left", KEY_LEFT},
	    {"Right", KEY_RIGHT},
	    {"Up", KEY_UP},
	    {"Down", KEY_DOWN},
	    {"Home", KEY_HOME},
	    {"End", KEY_END},
	    {"PageUp", KEY_PPAGE},
	    {"PageDown", KEY_NPAGE},
	};
	for (size_t i = 0; i < sizeof(special) / sizeof(special[0]); i++)
		if (!strcasecmp(name, special[i].name))
			return special[i].code;
	if (n == 1 && name[0] > 32 && name[0] <= 126)
		return (unsigned char)name[0];
	return -1;
}

static bool add_key(sdr_gpd_binding *b, const char *name)
{
	int key = sdr_gpd_config_key(name);
	size_t n = strlen(name), used = strlen(b->label);

	if (key < 0 || b->count == SDR_GPD_BINDING_KEYS ||
	    used + n + 4 >= sizeof(b->label))
		return false;
	key = normalize(key);
	for (size_t i = 0; i < b->count; i++)
		if (b->keys[i] == key)
			return false;
	if (used) {
		memcpy(b->label + used, " / ", 3);
		used += 3;
	}
	memcpy(b->label + used, name, n + 1);
	b->keys[b->count++] = key;
	return true;
}

void sdr_gpd_config_default(sdr_gpd_config *c)
{
	memset(c, 0, sizeof(*c));
	c->palette = ctui_palette_default();
	c->foreground = c->background = -1;
	for (size_t i = 0; i < SDR_GPD_ACT_COUNT; i++)
		for (size_t j = 0;
		     j < SDR_GPD_BINDING_KEYS && actions[i].defaults[j]; j++)
			add_key(&c->bindings[i], actions[i].defaults[j]);
}

sdr_gpd_action sdr_gpd_config_action(const sdr_gpd_config *c, int key)
{
	key = normalize(key);
	for (size_t a = 0; a < SDR_GPD_ACT_COUNT; a++)
		for (size_t i = 0; i < c->bindings[a].count; i++)
			if (c->bindings[a].keys[i] == key)
				return (sdr_gpd_action)a;
	return SDR_GPD_ACT_COUNT;
}

static bool failure(char *error, size_t cap, const char *key,
		    const char *message)
{
	snprintf(error, cap, "%s: %s", key, message);
	return false;
}

static struct json_object *field(struct json_object *table, const char *name)
{
	struct json_object *value = NULL;

	if (table && json_object_is_type(table, json_type_object))
		json_object_object_get_ex(table, name, &value);
	return value;
}

static bool valid_string(struct json_object *value)
{
	return value && json_object_is_type(value, json_type_string) &&
	       strlen(json_object_get_string(value)) ==
		   (size_t)json_object_get_string_len(value);
}

static bool bindings(sdr_gpd_config *c, struct json_object *table, char *error,
		     size_t cap)
{
	if (!table)
		return true;
	if (!json_object_is_type(table, json_type_object))
		return failure(error, cap, "keybindings", "expected a table");
	json_object_object_foreach(table, key, value)
	{
		int action = -1;
		for (int j = 0; j < SDR_GPD_ACT_COUNT; j++)
			if (!strcmp(key, actions[j].name)) {
				action = j;
				break;
			}
		if (action < 0)
			return failure(error, cap, key, "unknown action");
		sdr_gpd_binding *b = &c->bindings[action];
		memset(b, 0, sizeof(*b));
		if (valid_string(value)) {
			if (!add_key(b, json_object_get_string(value)))
				return failure(error, cap, key,
					       "invalid shortcut");
		} else if (value &&
			   json_object_is_type(value, json_type_array)) {
			for (size_t j = 0; j < json_object_array_length(value);
			     j++) {
				struct json_object *entry =
				    json_object_array_get_idx(value, j);
				if (!valid_string(entry) ||
				    !add_key(b, json_object_get_string(entry)))
					return failure(
					    error, cap, key,
					    "expected up to four distinct "
					    "shortcut strings");
			}
		} else
			return failure(error, cap, key,
				       "expected a shortcut string or array");
		if (!b->count)
			snprintf(b->label, sizeof(b->label), "Disabled");
	}
	return true;
}

static bool validate_bindings(const sdr_gpd_config *c, char *error, size_t cap)
{
	if (!c->bindings[SDR_GPD_ACT_QUIT].count)
		return failure(error, cap, "quit", "must have a shortcut");
	for (int a = 0; a < SDR_GPD_ACT_COUNT; a++)
		for (int b = a + 1; b < SDR_GPD_ACT_COUNT; b++)
			for (size_t i = 0; i < c->bindings[a].count; i++)
				for (size_t j = 0; j < c->bindings[b].count;
				     j++)
					if (c->bindings[a].keys[i] ==
					    c->bindings[b].keys[j]) {
						snprintf(error, cap,
							 "keybindings: "
							 "conflict between %s "
							 "and %s",
							 actions[a].name,
							 actions[b].name);
						return false;
					}
	return true;
}

typedef struct color_spec {
	const char *name;
	size_t offset;
} color_spec;

#define PALETTE_FIELD(name)                                                    \
	{#name,                                                                \
	 offsetof(sdr_gpd_config, palette) + offsetof(ctui_palette, name)}

static const color_spec colors[] = {
    {"foreground", offsetof(sdr_gpd_config, foreground)},
    {"background", offsetof(sdr_gpd_config, background)},
    PALETTE_FIELD(bar),
    PALETTE_FIELD(dark),
    PALETTE_FIELD(soft),
    PALETTE_FIELD(inactive),
    PALETTE_FIELD(text),
    PALETTE_FIELD(green),
    PALETTE_FIELD(red),
    PALETTE_FIELD(yellow),
    PALETTE_FIELD(info),
    PALETTE_FIELD(green_bright),
    PALETTE_FIELD(yellow_bright),
    PALETTE_FIELD(red_bright),
    PALETTE_FIELD(accent),
    PALETTE_FIELD(cyan),
    PALETTE_FIELD(black),
};

static int hex_digit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static bool color_value(struct json_object *value, int *out)
{
	if (value && json_object_is_type(value, json_type_int)) {
		int64_t color = json_object_get_int64(value);
		if (color < -1 || color > 255)
			return false;
		*out = (int)color;
		return true;
	}
	if (!valid_string(value))
		return false;
	const char *s = json_object_get_string(value);
	if (!strcasecmp(s, "default")) {
		*out = -1;
		return true;
	}
	static const char *const names[] = {"black",	    "red",
					    "green",	    "yellow",
					    "blue",	    "magenta",
					    "cyan",	    "white",
					    "bright_black", "bright_red",
					    "bright_green", "bright_yellow",
					    "bright_blue",  "bright_magenta",
					    "bright_cyan",  "bright_white"};
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if (!strcasecmp(s, names[i])) {
			*out = (int)i;
			return true;
		}
	if (strlen(s) == 7 && s[0] == '#') {
		unsigned rgb = 0;
		for (size_t i = 1; i < 7; i++) {
			int digit = hex_digit(s[i]);
			if (digit < 0)
				return false;
			rgb = (rgb << 4u) | (unsigned)digit;
		}
		*out = ctui_terminal_quantize_rgb((int)(rgb >> 16u),
						  (int)((rgb >> 8u) & 255u),
						  (int)(rgb & 255u));
		return true;
	}
	return false;
}

static bool theme(sdr_gpd_config *c, struct json_object *table, char *error,
		  size_t cap)
{
	if (!table)
		return true;
	if (!json_object_is_type(table, json_type_object))
		return failure(error, cap, "theme", "expected a table");
	json_object_object_foreach(table, key, value)
	{
		bool found = false;
		for (size_t j = 0; j < sizeof(colors) / sizeof(colors[0]); j++)
			if (!strcmp(key, colors[j].name)) {
				int *out =
				    (int *)((char *)c + colors[j].offset);
				if (!color_value(value, out))
					return failure(error, cap, key,
						       "expected -1..255, a "
						       "color name or #RRGGBB");
				found = true;
				break;
			}
		if (!found)
			return failure(error, cap, key, "unknown theme color");
	}
	return true;
}

static bool config_path(sdr_gpd_config *c, char *error, size_t cap)
{
	const char *xdg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
	int n;

	if (xdg && xdg[0] == '/')
		n = snprintf(c->path, sizeof(c->path), "%s/sdr-gpd/config.toml",
			     xdg);
	else if (home && home[0] == '/')
		n = snprintf(c->path, sizeof(c->path),
			     "%s/.config/sdr-gpd/config.toml", home);
	else
		return true;
	return n >= 0 && (size_t)n < sizeof(c->path)
		   ? true
		   : failure(error, cap, "config", "path is too long");
}

static char *read_file(sdr_gpd_config *c, size_t *size, char *error, size_t cap)
{
	int fd = open(c->path, O_RDONLY | O_NONBLOCK);
	if (fd < 0) {
		if (errno == ENOENT)
			c->path[0] = '\0';
		else
			failure(error, cap, c->path, strerror(errno));
		return NULL;
	}
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
	    st.st_size > 65536) {
		close(fd);
		failure(error, cap, c->path,
			"expected a regular config file up to 64 KiB");
		return NULL;
	}
	size_t used = 0;
	*size = (size_t)st.st_size;
	char *text = malloc(*size + 1);
	if (!text) {
		close(fd);
		failure(error, cap, "config", "out of memory");
		return NULL;
	}
	while (used < *size) {
		ssize_t n = read(fd, text + used, *size - used);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			break;
		used += (size_t)n;
	}
	close(fd);
	text[used] = '\0';
	if (used != *size || memchr(text, 0, *size)) {
		free(text);
		failure(error, cap, c->path, "cannot read the whole TOML file");
		return NULL;
	}
	return text;
}

bool sdr_gpd_config_load(sdr_gpd_config *c, char *error, size_t cap)
{
	sdr_gpd_config_default(c);
	if (!config_path(c, error, cap))
		return false;
	if (!c->path[0])
		return true;
	size_t size = 0;
	error[0] = '\0';
	char *text = read_file(c, &size, error, cap);
	if (!text)
		return !error[0];
	char detail[256] = "";
	struct json_object *root =
	    sdr_gpd_toml_parse(text, size, c->path, detail, sizeof(detail));
	free(text);
	if (!root)
		return failure(error, cap, c->path, detail);
	sdr_gpd_config candidate = *c;
	bool ok = true;
	json_object_object_foreach(root, key, value)
	{
		(void)value;
		if (strcmp(key, "keybindings") != 0 &&
		    strcmp(key, "theme") != 0) {
			ok = failure(detail, sizeof(detail), key,
				     "unknown configuration table");
			break;
		}
	}
	if (ok)
		ok = bindings(&candidate, field(root, "keybindings"), detail,
			      sizeof(detail));
	if (ok)
		ok = theme(&candidate, field(root, "theme"), detail,
			   sizeof(detail));
	if (ok)
		ok = validate_bindings(&candidate, detail, sizeof(detail));
	json_object_put(root);
	if (!ok)
		return failure(error, cap, c->path, detail);
	*c = candidate;
	return true;
}

void sdr_gpd_config_apply(sdr_gpd_config *c)
{
	ctui_theme_set_palette(&c->palette);
	ctui_theme_init();
	c->style.attr[CTUI_PAIR_BODY] =
	    ctui_attr_color(c->foreground, c->background);
	c->style.attr[CTUI_PAIR_HEADING] =
	    ctui_attr_color(c->foreground, c->background);
	c->style.attr[CTUI_PAIR_MUTED] =
	    ctui_attr_color(c->palette.inactive, c->background);
	c->style.attr[CTUI_PAIR_BORDER] =
	    ctui_attr_color(c->palette.soft, c->background);
	c->style.attr[CTUI_PAIR_BORDER_SELECTED] =
	    ctui_attr_color(c->palette.accent, c->background);
	c->style.attr[CTUI_PAIR_ERROR] =
	    ctui_attr_color(c->palette.red, c->background);
	c->style.attr[CTUI_PAIR_CURSOR] =
	    ctui_attr_color(c->palette.cyan, c->background);
	bkgd((chtype)' ' | (chtype)c->style.attr[CTUI_PAIR_BODY]);
}

void sdr_gpd_config_dump(FILE *out)
{
	sdr_gpd_config c;

	sdr_gpd_config_default(&c);
	fputs("# sdr-gpd configuration; unspecified values retain their "
	      "defaults.\n[keybindings]\n",
	      out);
	for (size_t i = 0; i < SDR_GPD_ACT_COUNT; i++) {
		fprintf(out, "%s = [", actions[i].name);
		for (size_t j = 0;
		     j < SDR_GPD_BINDING_KEYS && actions[i].defaults[j]; j++)
			fprintf(out, "%s\"%s\"", j ? ", " : "",
				actions[i].defaults[j]);
		fputs("]\n", out);
	}
	fputs("\n# xterm-256 indexes (-1 = terminal default), names or #RRGGBB "
	      "strings\n[theme]\n",
	      out);
	for (size_t i = 0; i < sizeof(colors) / sizeof(colors[0]); i++)
		fprintf(out, "%s = %d\n", colors[i].name,
			*(const int *)((const char *)&c + colors[i].offset));
}
