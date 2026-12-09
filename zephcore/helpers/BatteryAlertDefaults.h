/* SPDX-License-Identifier: MIT */
#pragma once

#include <stdint.h>

#include "battery_curve.h"

#define BATTERY_ALERT_MAX_MV 4200

/* The lowest `bat.alert.threshold` of the server roles: the battery's empty
 * voltage, the 0% point of the board's discharge curve. */
static inline uint16_t battery_alert_min_mv(const battery_curve_t *curve)
{
	return (uint16_t)((uint32_t)curve->ocv_mv[curve->num_points - 1] * curve->num_cells);
}

/* The default: the empty voltage plus 10%. */
static inline uint16_t battery_alert_default_mv(const battery_curve_t *curve)
{
	return (uint16_t)(((uint32_t)battery_alert_min_mv(curve) * 110U + 50U) / 100U);
}
