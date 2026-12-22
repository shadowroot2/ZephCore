/*
 * ZephCore - the sunrise and sunset notices
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Called on a periodic tick with the local time: says whether sunrise or
 * sunset fell between the previous tick and this one. A first tick, a clock
 * moved back or forward by more than SUN_NOTICE_MAX_GAP_S only remembers the
 * time, so a boot or a clock sync never reports an event already past.
 */

#ifndef ZEPHCORE_SUN_NOTICE_H
#define ZEPHCORE_SUN_NOTICE_H

#include <stdint.h>
#include <helpers/sun_times.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SUN_NOTICE_MAX_GAP_S 600U

enum sun_event {
	SUN_EVENT_NONE,
	SUN_EVENT_RISE,
	SUN_EVENT_SET,
};

struct sun_notice {
	uint32_t prev;		/* local epoch of the last tick; 0: none */
};

/* local: UTC plus tz_minutes. On an event, *rise_min and *set_min are that
 * day's sunrise and sunset in local minutes of the day. */
static inline enum sun_event sun_notice_tick(struct sun_notice *n, uint32_t local,
					     int16_t tz_minutes, double lat, double lon,
					     uint16_t *rise_min, uint16_t *set_min)
{
	uint32_t prev = n->prev;

	n->prev = local;
	if (prev == 0 || local <= prev || local - prev > SUN_NOTICE_MAX_GAP_S) {
		return SUN_EVENT_NONE;
	}
	for (uint32_t day = prev / 86400U; day <= local / 86400U; day++) {
		uint32_t start = day * 86400U;

		if (sun_times(start, tz_minutes, lat, lon, rise_min, set_min) != SUN_RISES_SETS) {
			continue;
		}
		uint32_t rise = start + *rise_min * 60U;
		uint32_t set = start + *set_min * 60U;

		if (prev < rise && rise <= local) {
			return SUN_EVENT_RISE;
		}
		if (prev < set && set <= local) {
			return SUN_EVENT_SET;
		}
	}
	return SUN_EVENT_NONE;
}

#ifdef __cplusplus
}
#endif

#endif /* ZEPHCORE_SUN_NOTICE_H */
