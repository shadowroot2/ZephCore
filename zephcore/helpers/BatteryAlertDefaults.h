/* SPDX-License-Identifier: MIT */
#pragma once

#include <stdint.h>

#include "battery_curve.h"

/* The range of the server roles' `bat.alert.threshold`. */
#define BATTERY_ALERT_MIN_MV 2800
#define BATTERY_ALERT_MAX_MV 4200

/* The default: the battery's empty voltage (the 0% point of the board's
 * discharge curve) plus 10%. */
static inline uint16_t battery_alert_default_mv(const battery_curve_t *curve)
{
	const uint32_t empty_mv = (uint32_t)curve->ocv_mv[curve->num_points - 1] * curve->num_cells;

	return (uint16_t)((empty_mv * 110U + 50U) / 100U);
}
