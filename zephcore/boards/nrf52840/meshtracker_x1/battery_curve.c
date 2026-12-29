/*
 * SPDX-License-Identifier: MIT
 *
 * MeshTracker X1 high-voltage LiPo (4.4 V) discharge curve, 11 points at 10%
 * steps: index 0 = 100% (4210 mV, a full cell just off the charger), index
 * 10 = 0% (3100 mV). From 90% down: Meshtastic's OCV_ARRAY for this board.
 */

#include "battery_curve.h"

static const uint16_t ocv_meshtracker_x1[11] = {
	4210, 4118, 4002, 3889, 3798, 3728, /* 100 .. 50% */
	3677, 3643, 3594, 3500, 3100,       /*  40 ..  0% */
};

const battery_curve_t battery_curve_default = {
	.ocv_mv     = ocv_meshtracker_x1,
	.num_points = 11,
	.num_cells  = 1,
};
