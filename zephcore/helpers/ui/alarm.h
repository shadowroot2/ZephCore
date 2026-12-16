/*
 * ZephCore - alarm clocks (UI_ALARMS: a watch with a buzzer)
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Five alarms on local time. A due alarm rings its tune over and over, past
 * the buzzer mute and night mode, with the display lit, for ALARM_RING_S; the
 * UI's keys snooze it ALARM_SNOOZE_S or stop it (ui_task.c alarm_input()). The settings
 * live in NodePrefs ("alarm"); the mesh thread hands them over with
 * alarm_set() and ticks the clock with alarm_tick().
 */

#ifndef ZEPHCORE_ALARM_H
#define ZEPHCORE_ALARM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <helpers/alarm_rules.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The tunes' names on the watch, by prefs.alarm_tune. */
extern const char *const alarm_tune_names[ALARM_TUNES];

void alarm_set(uint8_t idx, bool on, uint16_t minute, uint8_t days, uint8_t tune);
void alarm_get(uint8_t idx, bool *on, uint16_t *minute, uint8_t *days, uint8_t *tune);
/* The name (UTF-8, at most ALARM_NAME_SIZE with the NUL; "" for the
 * default); alarm_name() gives it or "Будильник N". */
void alarm_set_name(uint8_t idx, const char *name);
void alarm_name(uint8_t idx, char *buf, size_t len);

/* The mesh thread's clock push (UTC, display offset): rings a due alarm and
 * returns its index, else -1. The first tick only takes the time. */
int alarm_tick(uint32_t utc, int16_t tz_minutes);

/* The alarm ringing, or -1. */
int alarm_ringing(void);
void alarm_snooze(void);
void alarm_stop(void);
/* One tune, once, as a preview. */
void alarm_preview(uint8_t tune);

#ifdef __cplusplus
}
#endif

#endif /* ZEPHCORE_ALARM_H */
