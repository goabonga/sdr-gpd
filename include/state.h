/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_STATE_H
#define SDR_GPD_STATE_H

#include "spectrum.h"
#include "wire.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SDR_GPD_DEVICES_MAX 16
#define SDR_GPD_ID_MAX 96
#define SDR_GPD_PATH_MAX 512

/* A receiver the daemon detected. */
struct sdr_gpd_device {
	/* What a client names it by: the kind and the serial number, as in
	 * "rtlsdr:00000001", and "#2" for a second one with that serial. */
	char id[SDR_GPD_ID_MAX];
	char kind[16]; /* "rtlsdr", "bladerf" */
	char name[96];
	char serial[64];
};

/* What a receiver is asked to listen to. */
struct sdr_gpd_tuning {
	uint64_t frequency; /* of the centre of the band, in hertz */
	uint32_t rate;	    /* samples per second: the width of the band */
	double gain;	    /* decibels */
	bool automatic;	    /* the device sets its gain itself */
};

/* What a device accepts. */
struct sdr_gpd_limits {
	uint64_t frequency_min, frequency_max;
	uint32_t rate_min, rate_max;
	double gain_min, gain_max;
};

/* The device the daemon receives from. */
struct sdr_gpd_receiver_state {
	/* The id of the device in use, empty when there is none. */
	char id[SDR_GPD_ID_MAX];
	/* 0, or the errno value that made the daemon give the last device
	 * up, and what the device said. */
	int error;
	char message[160];
	struct sdr_gpd_tuning tuning;
	struct sdr_gpd_limits limits;
	int format;	  /* enum sdr_gpd_format */
	uint64_t samples; /* received since the device is in use */
};

/* Why a capture ended. */
enum sdr_gpd_capture_end {
	SDR_GPD_CAPTURE_NONE = 0,    /* none ended yet, or one is running */
	SDR_GPD_CAPTURE_STOPPED = 1, /* a client asked */
	SDR_GPD_CAPTURE_LIMIT = 2,   /* it reached the size allowed */
	SDR_GPD_CAPTURE_DISK = 3,    /* the disk has no room to spare */
	SDR_GPD_CAPTURE_ERROR = 4,   /* the file could not be written */
	SDR_GPD_CAPTURE_LOST = 5,    /* the device was released or lost */
};

struct sdr_gpd_capture_state {
	bool active;
	/* The data file of the running capture, or of the last one. */
	char path[SDR_GPD_PATH_MAX];
	uint64_t bytes; /* written to it */
	uint64_t limit; /* the size at which a capture stops */
	double started; /* seconds since the epoch */
	int end;	/* enum sdr_gpd_capture_end */
};

/* The tags of the sections of a state. */
enum sdr_gpd_section {
	SDR_GPD_SECTION_TIME = 1,
	SDR_GPD_SECTION_DEVICES = 2,
	SDR_GPD_SECTION_RECEIVER = 3,
	SDR_GPD_SECTION_SPECTRUM = 4,
	SDR_GPD_SECTION_CAPTURE = 5,
	SDR_GPD_SECTION_RESULT = 6,
};

/* What sdr-daemon knew at one moment, and how the request went. */
struct sdr_gpd_state {
	/* Seconds since the epoch. */
	double time;
	struct sdr_gpd_device devices[SDR_GPD_DEVICES_MAX];
	size_t device_count;
	struct sdr_gpd_receiver_state receiver;
	struct sdr_gpd_capture_state capture;
	/* The power of the band in dBFS, lowest frequency first; none
	 * before the device gave samples. */
	double levels[SDR_GPD_FFT_SIZE];
	size_t level_count;
	/* 0, or the errno value of why the request this state answers was
	 * not obeyed, and a sentence saying it. */
	int result;
	char result_message[160];
};

/* Appends the sections of state to w. */
void sdr_gpd_state_encode(struct sdr_gpd_wire *w,
			  const struct sdr_gpd_state *state);

/* Reads the sections of a payload, skipping the tags it does not know.
 * Returns false, with an empty state, for a damaged payload. */
bool sdr_gpd_state_decode(struct sdr_gpd_state *state, const void *data,
			  size_t size);

/* The payload of SDR_GPD_FRAME_TUNE. */
void sdr_gpd_tuning_encode(struct sdr_gpd_wire *w,
			   const struct sdr_gpd_tuning *tuning);
bool sdr_gpd_tuning_decode(struct sdr_gpd_reader *r,
			   struct sdr_gpd_tuning *tuning);

/* The words for why a capture ended ("stopped"), "" for none. */
const char *sdr_gpd_capture_end_name(int end);

#endif /* SDR_GPD_STATE_H */
