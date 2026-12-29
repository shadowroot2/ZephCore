/*
 * ZephCore - the 2027 New Year tune, for one release
 * SPDX-License-Identifier: MIT
 *
 * A companion with a buzzer, a motor or a backlight plays a carol over and over
 * from 2027-01-01 00:00:00 local time for five minutes, with the motor, the LED
 * and the backlight on the beat, past the mute and night mode. A key press, which does nothing
 * else, a ringing alarm or a fall alarm ends it.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NEW_YEAR_LOCAL  1798761600U /* 2027-01-01 00:00:00 */
#define NEW_YEAR_LEAD_S 60U
#define NEW_YEAR_PLAY_S 300

/* Seconds from @p local, a local epoch, to the New Year in its last minute, else 0. */
static inline uint32_t new_year_lead_s(uint32_t local)
{
	return local < NEW_YEAR_LOCAL && NEW_YEAR_LOCAL - local <= NEW_YEAR_LEAD_S ?
		NEW_YEAR_LOCAL - local : 0;
}

#if defined(CONFIG_ZEPHCORE_UI_TUNE) && defined(CONFIG_ZEPHCORE_ROLE_COMPANION)
/* The mesh thread's clock push; arms the start to the second. */
void new_year_tick(uint32_t utc, int16_t tz_minutes);
/* The same five minutes now, whatever the date ("happy"). */
void new_year_start(void);
bool new_year_playing(void);
void new_year_stop(void);
#else
static inline void new_year_tick(uint32_t utc, int16_t tz_minutes)
{
	(void)utc;
	(void)tz_minutes;
}
static inline bool new_year_playing(void) { return false; }
static inline void new_year_stop(void) { }
#endif

#ifdef __cplusplus
}
#endif
