/*
 * SPDX-License-Identifier: MIT
 *
 * MeshTracker X1 high-voltage LiPo (4.4 V) discharge curve, 21 points at 5%
 * steps: index 0 = 100% (4315 mV), index 20 = 0% (3200 mV, the default
 * auto-shutdown). Share of the time left in one X1's run at about 35 mA
 * (skyblip, docs/bench/2026-12-02-power-run-D582.md).
 */

#include "battery_curve.h"

static const uint16_t ocv_meshtracker_x1[21] = {
	4315, 4245, 4190, 4140, 4085, /* 100 .. 80% */
	4035, 3985, 3940, 3890, 3850, /*  75 .. 55% */
	3820, 3795, 3780, 3760, 3745, /*  50 .. 30% */
	3735, 3715, 3690, 3660, 3625, /*  25 ..  5% */
	3200,                          /*   0%       */
};

const battery_curve_t battery_curve_default = {
	.ocv_mv     = ocv_meshtracker_x1,
	.num_points = 21,
	.num_cells  = 1,
};
