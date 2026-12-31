/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_CONFIG_H
#define SDR_GPD_CONFIG_H

#include <ctui/theme.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#define SDR_GPD_BINDING_KEYS 4

typedef enum sdr_gpd_action {
	SDR_GPD_ACT_HELP,
	SDR_GPD_ACT_QUIT,
	SDR_GPD_ACT_UP,
	SDR_GPD_ACT_DOWN,
	SDR_GPD_ACT_SELECT,
	SDR_GPD_ACT_RELEASE,
	SDR_GPD_ACT_FREQUENCY,
	SDR_GPD_ACT_FREQUENCY_DOWN,
	SDR_GPD_ACT_FREQUENCY_UP,
	SDR_GPD_ACT_RATE,
	SDR_GPD_ACT_GAIN,
	SDR_GPD_ACT_GAIN_DOWN,
	SDR_GPD_ACT_GAIN_UP,
	SDR_GPD_ACT_AUTO_GAIN,
	SDR_GPD_ACT_CAPTURE,
	SDR_GPD_ACT_WATERFALL,
	SDR_GPD_ACT_COUNT
} sdr_gpd_action;

typedef struct sdr_gpd_binding {
	int keys[SDR_GPD_BINDING_KEYS];
	size_t count;
	char label[128]; /* "F1 / ?", or "Disabled" */
} sdr_gpd_binding;

typedef struct sdr_gpd_config {
	sdr_gpd_binding bindings[SDR_GPD_ACT_COUNT];
	ctui_palette palette;
	ctui_style style;
	int foreground, background;
	char path[4096]; /* the file that was read, empty for the defaults */
} sdr_gpd_config;

void sdr_gpd_config_default(sdr_gpd_config *config);

/*
 * The defaults, overridden by $XDG_CONFIG_HOME/sdr-gpd/config.toml (or
 * ~/.config/sdr-gpd/config.toml) when it exists. False with a message in
 * error when the file cannot be read or is invalid.
 */
bool sdr_gpd_config_load(sdr_gpd_config *config, char *error, size_t cap);

/* The action bound to key, or SDR_GPD_ACT_COUNT. */
sdr_gpd_action sdr_gpd_config_action(const sdr_gpd_config *config, int key);

/* The key code of a shortcut name ("Ctrl+Q", "F1", "PageUp", "q"), or -1. */
int sdr_gpd_config_key(const char *name);

/* Installs the palette and the colours; call after newterm(). */
void sdr_gpd_config_apply(sdr_gpd_config *config);

/* Writes the default configuration as TOML. */
void sdr_gpd_config_dump(FILE *out);

#endif /* SDR_GPD_CONFIG_H */
