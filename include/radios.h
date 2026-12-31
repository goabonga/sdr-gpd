/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef SDR_GPD_RADIOS_H
#define SDR_GPD_RADIOS_H

#include "backend.h"

/* The RTL-SDR dongles, through librtlsdr. */
extern const struct sdr_gpd_backend sdr_gpd_backend_rtlsdr;

/* The receive side of the Nuand bladeRF boards, through libbladeRF. */
extern const struct sdr_gpd_backend sdr_gpd_backend_bladerf;

#endif /* SDR_GPD_RADIOS_H */
