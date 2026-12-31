/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_FAKERADIO_H
#define SDR_GPD_FAKERADIO_H

#include "backend.h"

/*
 * Receivers that are no hardware, for the tests: when the environment
 * variable SDR_GPD_FAKE names a file, sdr-daemon lists the devices written
 * in it, one "SERIAL NAME" a line, instead of looking for hardware. A line
 * added to the file is a device plugged in, a line removed a device
 * unplugged.
 *
 * Such a device gives unsigned 8-bit samples at the pace of its sample
 * rate: a carrier at SDR_GPD_FAKE_TONE_HZ when the band holds it, and one
 * bit of noise. The carrier is at half the scale with the gain left to the
 * device, and at 0.05 of the scale times the gain otherwise, 20 dB giving
 * half the scale.
 */
#define SDR_GPD_FAKE_ENV "SDR_GPD_FAKE"
#define SDR_GPD_FAKE_TONE_HZ 100200000ULL

extern const struct sdr_gpd_backend sdr_gpd_backend_fake;

#endif /* SDR_GPD_FAKERADIO_H */
