/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "radios.h"

#include <errno.h>
#include <math.h>
#include <rtl-sdr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The sample rates the RTL2832U takes: two ranges with a gap between. */
#define RATE_MIN 225001U
#define RATE_GAP_FROM 300000U
#define RATE_GAP_TO 900001U
#define RATE_MAX 3200000U
#define GAINS_MAX 64
/* The error codes of libusb that librtlsdr hands over. */
#define USB_ACCESS (-3)
#define USB_NO_DEVICE (-4)
#define USB_BUSY (-6)

struct dongle {
	rtlsdr_dev_t *device;
	struct sdr_gpd_limits limits;
	/* The gains of the tuner, in tenths of a decibel. */
	int gains[GAINS_MAX];
	int gain_count;
};

/* The name and the serial number of the dongle at an index. A dongle that
 * cannot be asked has no serial number and the name of its model. */
static void identify(uint32_t index, struct sdr_gpd_device *out)
{
	char maker[256] = "", product[256] = "", serial[256] = "";

	memset(out, 0, sizeof(*out));
	if (rtlsdr_get_device_usb_strings(index, maker, product, serial) == 0 &&
	    (maker[0] || product[0])) {
		snprintf(out->name, sizeof(out->name), "%.40s%s%.40s", maker,
			 maker[0] && product[0] ? " " : "", product);
		snprintf(out->serial, sizeof(out->serial), "%.60s", serial);
	} else {
		snprintf(out->name, sizeof(out->name), "%.90s",
			 rtlsdr_get_device_name(index));
	}
}

static size_t dongle_list(struct sdr_gpd_device *out, size_t cap)
{
	uint32_t found = rtlsdr_get_device_count();
	size_t count = 0;

	for (uint32_t i = 0; i < found && count < cap; i++)
		identify(i, &out[count++]);
	return count;
}

/* The frequencies a tuner receives, in hertz. */
static void tuner_range(enum rtlsdr_tuner tuner, struct sdr_gpd_limits *limits)
{
	switch (tuner) {
	case RTLSDR_TUNER_E4000:
		limits->frequency_min = 52000000ULL;
		limits->frequency_max = 2200000000ULL;
		break;
	case RTLSDR_TUNER_FC0012:
		limits->frequency_min = 22000000ULL;
		limits->frequency_max = 948600000ULL;
		break;
	case RTLSDR_TUNER_FC0013:
		limits->frequency_min = 22000000ULL;
		limits->frequency_max = 1100000000ULL;
		break;
	case RTLSDR_TUNER_FC2580:
		limits->frequency_min = 146000000ULL;
		limits->frequency_max = 924000000ULL;
		break;
	default: /* R820T, R828D and what is not known */
		limits->frequency_min = 24000000ULL;
		limits->frequency_max = 1766000000ULL;
		break;
	}
}

static int dongle_open(const char *serial, size_t nth, void **radio,
		       char *message, size_t cap)
{
	uint32_t found = rtlsdr_get_device_count();
	struct dongle *dongle;
	int status = USB_NO_DEVICE;

	dongle = calloc(1, sizeof(*dongle));
	if (!dongle) {
		snprintf(message, cap, "out of memory");
		return ENOMEM;
	}
	for (uint32_t i = 0; i < found; i++) {
		struct sdr_gpd_device device;

		identify(i, &device);
		if (strcmp(device.serial, serial) != 0 || nth-- != 0)
			continue;
		status = rtlsdr_open(&dongle->device, i);
		break;
	}
	if (status != 0 || !dongle->device) {
		free(dongle);
		switch (status) {
		case USB_NO_DEVICE:
			snprintf(message, cap, "the dongle is not plugged in");
			return ENODEV;
		case USB_ACCESS:
			snprintf(message, cap,
				 "permission denied (the group rtlsdr may use "
				 "the dongles)");
			return EACCES;
		case USB_BUSY:
			snprintf(message, cap,
				 "in use by another program or by a driver of "
				 "the kernel");
			return EBUSY;
		default:
			snprintf(message, cap, "librtlsdr error %d", status);
			return EIO;
		}
	}
	tuner_range(rtlsdr_get_tuner_type(dongle->device), &dongle->limits);
	dongle->limits.rate_min = RATE_MIN;
	dongle->limits.rate_max = RATE_MAX;
	dongle->gain_count = rtlsdr_get_tuner_gains(dongle->device, NULL);
	if (dongle->gain_count > GAINS_MAX || dongle->gain_count < 0)
		dongle->gain_count = 0;
	if (dongle->gain_count) {
		rtlsdr_get_tuner_gains(dongle->device, dongle->gains);
		dongle->limits.gain_min = dongle->gains[0] / 10.0;
		dongle->limits.gain_max = dongle->gains[0] / 10.0;
	}
	for (int i = 1; i < dongle->gain_count; i++) {
		double gain = dongle->gains[i] / 10.0;

		if (gain < dongle->limits.gain_min)
			dongle->limits.gain_min = gain;
		if (gain > dongle->limits.gain_max)
			dongle->limits.gain_max = gain;
	}
	*radio = dongle;
	return 0;
}

static void dongle_describe(void *radio, struct sdr_gpd_limits *limits,
			    int *format)
{
	const struct dongle *dongle = radio;

	*limits = dongle->limits;
	*format = SDR_GPD_FORMAT_CU8;
}

/* The gain of the tuner nearest to one asked, in tenths of a decibel. */
static int nearest_gain(const struct dongle *dongle, double gain)
{
	int wanted = (int)lround(gain * 10), best = wanted;

	for (int i = 0; i < dongle->gain_count; i++)
		if (i == 0 ||
		    abs(dongle->gains[i] - wanted) < abs(best - wanted))
			best = dongle->gains[i];
	return best;
}

static int dongle_tune(void *radio, struct sdr_gpd_tuning *tuning,
		       char *message, size_t cap)
{
	struct dongle *dongle = radio;
	rtlsdr_dev_t *device = dongle->device;

	/* Everything is checked before anything is changed. */
	if (tuning->frequency < dongle->limits.frequency_min ||
	    tuning->frequency > dongle->limits.frequency_max) {
		snprintf(message, cap,
			 "frequency out of range: the tuner receives %.0f to "
			 "%.0f MHz",
			 (double)dongle->limits.frequency_min / 1e6,
			 (double)dongle->limits.frequency_max / 1e6);
		return ERANGE;
	}
	if (tuning->rate < RATE_MIN || tuning->rate > RATE_MAX ||
	    (tuning->rate > RATE_GAP_FROM && tuning->rate < RATE_GAP_TO)) {
		snprintf(message, cap,
			 "sample rate out of range: 225001 to 300000 or "
			 "900001 to 3200000 samples per second");
		return ERANGE;
	}
	if (rtlsdr_set_sample_rate(device, tuning->rate) != 0 ||
	    rtlsdr_set_center_freq(device, (uint32_t)tuning->frequency) != 0) {
		snprintf(message, cap, "the dongle refused the tuning");
		return EIO;
	}
	if (tuning->automatic || !dongle->gain_count) {
		tuning->automatic = true;
		rtlsdr_set_tuner_gain_mode(device, 0);
	} else {
		int gain = nearest_gain(dongle, tuning->gain);

		rtlsdr_set_tuner_gain_mode(device, 1);
		rtlsdr_set_tuner_gain(device, gain);
		tuning->gain = gain / 10.0;
	}
	tuning->rate = rtlsdr_get_sample_rate(device);
	tuning->frequency = rtlsdr_get_center_freq(device);
	/* The samples of the previous tuning are dropped; a dongle must be
	 * told so before its first read too. */
	rtlsdr_reset_buffer(device);
	return 0;
}

static long dongle_read(void *radio, void *samples, size_t count)
{
	struct dongle *dongle = radio;
	int got = 0;
	int status =
	    rtlsdr_read_sync(dongle->device, samples, (int)(count * 2), &got);

	if (status == USB_NO_DEVICE)
		return -ENODEV;
	if (status != 0 || got < 2)
		return -EIO;
	return got / 2;
}

static void dongle_close(void *radio)
{
	struct dongle *dongle = radio;

	rtlsdr_close(dongle->device);
	free(dongle);
}

const struct sdr_gpd_backend sdr_gpd_backend_rtlsdr = {
    .kind = "rtlsdr",
    .list = dongle_list,
    .open = dongle_open,
    .describe = dongle_describe,
    .tune = dongle_tune,
    .read = dongle_read,
    .close = dongle_close,
};
