/*
 * ZephCore - alarm clocks (UI_ALARM_CLOCK: a watch with a buzzer, or a
 * companion without a display with a buzzer and an RTC chip)
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Five alarms on local time. A due alarm rings its tune over and over, past
 * the buzzer mute and night mode, with the display lit and its backlight
 * blinking (on a watch), a vibration motor buzzing, for ALARM_RING_S; the UI's keys
 * snooze it (alarm_set_snooze()) or stop it (ui_task.c alarm_input()). The
 * settings live in NodePrefs ("alarm", "hourbeep"); the mesh thread hands them
 * over with alarm_set() and alarm_set_chime() and ticks the clock with
 * alarm_tick(), which also sounds the hourly chime. With UI_HOUR_CHIME alone
 * only the chime is built.
 *
 * The TIMER page's countdown timer lives here too, in RAM; a timer that
 * runs out rings as ALARM_TIMER, three short beeps over and over, and a
 * snooze stops it.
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

/* The ringing index of the countdown timer. */
#define ALARM_TIMER ALARM_COUNT

/* The tunes' names on the watch, by prefs.alarm_tune. */
extern const char *const alarm_tune_names[ALARM_TUNES];

void alarm_set(uint8_t idx, bool on, uint16_t minute, uint8_t days, uint8_t tune);
void alarm_get(uint8_t idx, bool *on, uint16_t *minute, uint8_t *days, uint8_t *tune);
/* The name (UTF-8, at most ALARM_NAME_SIZE with the NUL; "" for the
 * default); alarm_name() gives it or "Будильник N", "Таймер" for
 * ALARM_TIMER. */
void alarm_set_name(uint8_t idx, const char *name);
void alarm_name(uint8_t idx, char *buf, size_t len);

/* The mesh thread's clock push (UTC, display offset): rings a due alarm and
 * returns its index, else -1, or sounds the hourly chime (not past the mute
 * or night mode). The first tick only takes the time. */
int alarm_tick(uint32_t utc, int16_t tz_minutes);

/* The hourly chime ("hourbeep"). */
void alarm_set_chime(bool on);
bool alarm_chime(void);

/* The countdown timer, which beeps at a start or a pause: start/pause, back to its length, the next length
 * (timer_minutes_next(), stops and resets it), what is left in seconds. */
void timer_toggle(void);
void timer_reset(void);
void timer_step_minutes(void);
uint8_t timer_minutes(void);
uint32_t timer_left_s(void);
bool timer_running(void);

/* The snooze in minutes ("clock.snooze"), from the next snooze on. */
void alarm_set_snooze(uint8_t minutes);
uint8_t alarm_snooze_minutes(void);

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
