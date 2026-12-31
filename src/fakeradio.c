/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fakeradio.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PI 3.14159265358979323846

static const struct sdr_gpd_limits limits = {
    .frequency_min = 24000000ULL,
    .frequency_max = 1766000000ULL,
    .rate_min = 225001,
    .rate_max = 3200000,
    .gain_min = 0,
    .gain_max = 49.6,
};

struct fake {
	char serial[sizeof(((struct sdr_gpd_device *)0)->serial)];
	size_t nth;
	struct sdr_gpd_tuning tuning;
	/* The carrier now, as a point of the unit circle. */
	double re, im;
	uint32_t noise;
	/* When the samples read so far were all received. */
	struct timespec due;
	bool started;
};

static size_t fake_list(struct sdr_gpd_device *out, size_t cap)
{
	const char *path = getenv(SDR_GPD_FAKE_ENV);
	FILE *file = path && *path ? fopen(path, "r") : NULL;
	char line[256];
	size_t count = 0;

	if (!file)
		return 0;
	while (count < cap && fgets(line, sizeof(line), file)) {
		struct sdr_gpd_device *d = &out[count];

		memset(d, 0, sizeof(*d));
		if (line[0] == '#' ||
		    sscanf(line, "%63s %95[^\n]", d->serial, d->name) < 1)
			continue;
		if (!d->name[0])
			snprintf(d->name, sizeof(d->name), "Fake receiver");
		count++;
	}
	fclose(file);
	return count;
}

/* Whether the nth device with a serial number is still listed. */
static bool plugged(const char *serial, size_t nth)
{
	struct sdr_gpd_device devices[SDR_GPD_DEVICES_MAX];
	size_t count = fake_list(devices, SDR_GPD_DEVICES_MAX);

	for (size_t i = 0; i < count; i++)
		if (strcmp(devices[i].serial, serial) == 0 && nth-- == 0)
			return true;
	return false;
}

static int fake_open(const char *serial, size_t nth, void **radio,
		     char *message, size_t cap)
{
	struct fake *fake;

	if (!plugged(serial, nth)) {
		snprintf(message, cap, "no fake receiver %s", serial);
		return ENODEV;
	}
	fake = calloc(1, sizeof(*fake));
	if (!fake) {
		snprintf(message, cap, "out of memory");
		return ENOMEM;
	}
	snprintf(fake->serial, sizeof(fake->serial), "%s", serial);
	fake->nth = nth;
	fake->tuning = (struct sdr_gpd_tuning){
	    .frequency = 100000000ULL, .rate = 2000000, .automatic = true};
	fake->re = 1;
	fake->noise = 1;
	*radio = fake;
	return 0;
}

static void fake_describe(void *radio, struct sdr_gpd_limits *out, int *format)
{
	(void)radio;
	*out = limits;
	*format = SDR_GPD_FORMAT_CU8;
}

static int fake_tune(void *radio, struct sdr_gpd_tuning *tuning, char *message,
		     size_t cap)
{
	struct fake *fake = radio;

	if (tuning->frequency < limits.frequency_min ||
	    tuning->frequency > limits.frequency_max) {
		snprintf(message, cap, "frequency out of range");
		return ERANGE;
	}
	if (tuning->rate < limits.rate_min || tuning->rate > limits.rate_max) {
		snprintf(message, cap, "sample rate out of range");
		return ERANGE;
	}
	if (tuning->gain < limits.gain_min)
		tuning->gain = limits.gain_min;
	if (tuning->gain > limits.gain_max)
		tuning->gain = limits.gain_max;
	fake->tuning = *tuning;
	return 0;
}

/* Sleeps until count more samples would have been received. */
static void pace(struct fake *fake, size_t count)
{
	struct timespec now;
	double late;
	long long nanoseconds =
	    (long long)((double)count * 1e9 / (double)fake->tuning.rate);

	clock_gettime(CLOCK_MONOTONIC, &now);
	late = (double)(now.tv_sec - fake->due.tv_sec) +
	       (double)(now.tv_nsec - fake->due.tv_nsec) / 1e9;
	/* A reader that fell behind does not get the samples in a burst. */
	if (!fake->started || late > 0.5)
		fake->due = now;
	fake->started = true;
	nanoseconds += fake->due.tv_nsec;
	fake->due.tv_sec += (time_t)(nanoseconds / 1000000000LL);
	fake->due.tv_nsec = (long)(nanoseconds % 1000000000LL);
	while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &fake->due,
			       NULL) == EINTR)
		;
}

static uint8_t quantize(double value)
{
	double scaled = 127.5 + 127.5 * value;

	if (scaled < 0)
		return 0;
	return scaled > 255 ? 255 : (uint8_t)scaled;
}

static long fake_read(void *radio, void *samples, size_t count)
{
	struct fake *fake = radio;
	const struct sdr_gpd_tuning *t = &fake->tuning;
	double offset = (double)SDR_GPD_FAKE_TONE_HZ - (double)t->frequency;
	double turn = 2 * PI * offset / (double)t->rate;
	double step_re = cos(turn), step_im = sin(turn);
	double amplitude = t->automatic ? 0.5 : 0.05 * pow(10, t->gain / 20);
	uint8_t *out = samples;

	if (!plugged(fake->serial, fake->nth))
		return -ENODEV;
	if (amplitude > 1)
		amplitude = 1;
	if (fabs(offset) >= (double)t->rate / 2)
		amplitude = 0;
	pace(fake, count);
	for (size_t i = 0; i < count; i++) {
		double re = fake->re * step_re - fake->im * step_im;
		double noise_i, noise_q;

		fake->im = fake->re * step_im + fake->im * step_re;
		fake->re = re;
		fake->noise = fake->noise * 1664525U + 1013904223U;
		noise_i = (double)(fake->noise >> 24U) / 255.0 - 0.5;
		noise_q = (double)((fake->noise >> 16U) & 0xffU) / 255.0 - 0.5;
		out[2 * i] = quantize(amplitude * fake->re + noise_i / 127.5 +
				      0.5 / 127.5);
		out[2 * i + 1] = quantize(amplitude * fake->im +
					  noise_q / 127.5 + 0.5 / 127.5);
	}
	/* Rounding must not let the carrier drift off the unit circle. */
	{
		double length = hypot(fake->re, fake->im);

		fake->re /= length;
		fake->im /= length;
	}
	return (long)count;
}

static void fake_close(void *radio)
{
	free(radio);
}

const struct sdr_gpd_backend sdr_gpd_backend_fake = {
    .kind = "fake",
    .list = fake_list,
    .open = fake_open,
    .describe = fake_describe,
    .tune = fake_tune,
    .read = fake_read,
    .close = fake_close,
};
