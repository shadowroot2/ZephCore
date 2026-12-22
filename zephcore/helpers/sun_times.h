/*
 * ZephCore - sunrise and sunset
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * The sunrise equation (NOAA's approximation, about a minute off at mid
 * latitudes): the sun's upper limb on the horizon with refraction, -0.833
 * degrees. No hardware: host tests pin it.
 */

#ifndef ZEPHCORE_SUN_TIMES_H
#define ZEPHCORE_SUN_TIMES_H

#include <math.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum sun_day {
	SUN_RISES_SETS,
	SUN_POLAR_DAY,		/* above the horizon all day */
	SUN_POLAR_NIGHT,	/* below it all day */
};

/* Sunrise and sunset on the local day that holds the local epoch `local`
 * (UTC plus tz_minutes), at lat/lon in degrees (north, east positive), as
 * local minutes of the day 0..1439. */
static inline enum sun_day sun_times(uint32_t local, int16_t tz_minutes, double lat, double lon,
				     uint16_t *rise_min, uint16_t *set_min)
{
	const double rad = 3.14159265358979323846 / 180.0;
	/* The local day's number since 2000-01-01 (Unix day 10957), its mean
	 * solar noon at lon in days since 2000-01-01 12:00 UTC. */
	double n = (double)(local / 86400U) - 10957.0 + 0.0008;
	double j_star = n - lon / 360.0;
	double m = fmod(357.5291 + 0.98560028 * j_star, 360.0);
	double c = 1.9148 * sin(m * rad) + 0.02 * sin(2.0 * m * rad) + 0.0003 * sin(3.0 * m * rad);
	double lambda = fmod(m + c + 180.0 + 102.9372, 360.0);
	double transit = j_star + 0.0053 * sin(m * rad) - 0.0069 * sin(2.0 * lambda * rad);
	double sin_d = sin(lambda * rad) * sin(23.4397 * rad);
	double cos_d = sqrt(1.0 - sin_d * sin_d);
	double cos_w = (sin(-0.833 * rad) - sin(lat * rad) * sin_d) / (cos(lat * rad) * cos_d);

	if (cos_w > 1.0) {
		return SUN_POLAR_NIGHT;
	}
	if (cos_w < -1.0) {
		return SUN_POLAR_DAY;
	}
	double w = acos(cos_w) / rad / 360.0;
	/* Days since J2000 to local minutes of the day. */
	double rise = (transit - w + 0.5) * 1440.0 + tz_minutes;
	double set = (transit + w + 0.5) * 1440.0 + tz_minutes;

	*rise_min = (uint16_t)((int32_t)floor(fmod(fmod(rise, 1440.0) + 1440.0, 1440.0) + 0.5) % 1440);
	*set_min = (uint16_t)((int32_t)floor(fmod(fmod(set, 1440.0) + 1440.0, 1440.0) + 0.5) % 1440);
	return SUN_RISES_SETS;
}

#ifdef __cplusplus
}
#endif

#endif /* ZEPHCORE_SUN_TIMES_H */
