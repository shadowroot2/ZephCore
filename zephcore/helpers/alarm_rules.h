/*
 * ZephCore - alarm clock rules
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * When an alarm or the hourly chime rings and how an alarm's repeat reads,
 * on local time (UTC plus the display offset); the countdown timer's lengths
 * and the stopwatch's reading. No hardware: host tests pin it.
 */

#ifndef ZEPHCORE_ALARM_RULES_H
#define ZEPHCORE_ALARM_RULES_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ALARM_COUNT 5
#define ALARM_TUNES 6
/* An alarm's name in bytes with the NUL: 16 Cyrillic letters. */
#define ALARM_NAME_SIZE 33

/* Repeat: a bit per weekday, bit 0 Monday .. bit 6 Sunday; none = once. */
#define ALARM_DAYS_ONCE     0x00
#define ALARM_DAYS_DAILY    0x7F
#define ALARM_DAYS_WEEKDAYS 0x1F
#define ALARM_DAYS_WEEKENDS 0x60

/* A tick further than this from the last one rings nothing in between: the
 * clock was set or jumped, not a missed check. */
#define ALARM_CATCH_UP_S 600

/* The snooze ("clock.snooze"), minutes; the watch steps it by 5. */
#define ALARM_SNOOZE_MIN     5
#define ALARM_SNOOZE_MAX     60
#define ALARM_SNOOZE_DEFAULT 5
#define ALARM_RING_S         120

static inline uint8_t alarm_snooze_next(uint8_t minutes)
{
	uint8_t next = (uint8_t)(minutes / 5U * 5U + 5U);

	return next > ALARM_SNOOZE_MAX ? ALARM_SNOOZE_MIN : next;
}

/* Weekday of a local epoch, 0 Monday .. 6 Sunday (1970-01-01 a Thursday). */
static inline uint8_t alarm_weekday(uint32_t local)
{
	return (uint8_t)((local / 86400U + 3U) % 7U);
}

/* Rings when its minute on a day it repeats on (any day, once) falls in
 * (prev, now], both local epochs. */
static inline bool alarm_due(uint16_t minute, uint8_t days, uint32_t prev, uint32_t now)
{
	if (now <= prev || now - prev > ALARM_CATCH_UP_S) {
		return false;
	}
	uint32_t day = now - now % 86400U;

	/* Today's, or yesterday's when (prev, now] crosses midnight. */
	for (int back = 0; back < 2; back++) {
		uint32_t start = day - (uint32_t)back * 86400U;
		uint32_t at = start + (uint32_t)minute * 60U;

		if (at > prev && at <= now &&
		    (days == ALARM_DAYS_ONCE || (days & (1U << alarm_weekday(start))))) {
			return true;
		}
	}
	return false;
}

/* The watch's Повтор: once -> daily -> weekdays -> weekends -> once; a
 * custom set of days goes to once. */
static inline uint8_t alarm_days_next(uint8_t days)
{
	switch (days) {
	case ALARM_DAYS_ONCE:     return ALARM_DAYS_DAILY;
	case ALARM_DAYS_DAILY:    return ALARM_DAYS_WEEKDAYS;
	case ALARM_DAYS_WEEKDAYS: return ALARM_DAYS_WEEKENDS;
	default:                  return ALARM_DAYS_ONCE;
	}
}

static const char *const ALARM_DAY_NAMES[7] = { "mo", "tu", "we", "th", "fr", "sa", "su" };

/* The CLI's repeat: once, daily, weekdays, weekends or the days, "mo,we,fr". */
static inline void alarm_days_format(uint8_t days, char *buf, size_t len)
{
	const char *preset = days == ALARM_DAYS_ONCE ? "once" :
			     days == ALARM_DAYS_DAILY ? "daily" :
			     days == ALARM_DAYS_WEEKDAYS ? "weekdays" :
			     days == ALARM_DAYS_WEEKENDS ? "weekends" : NULL;
	size_t at = 0;

	if (len == 0) {
		return;
	}
	buf[0] = '\0';
	if (preset) {
		strncpy(buf, preset, len - 1);
		buf[len - 1] = '\0';
		return;
	}
	for (int d = 0; d < 7; d++) {
		if (!(days & (1U << d)) || at + 4 > len) {
			continue;
		}
		if (at > 0) {
			buf[at++] = ',';
		}
		buf[at++] = ALARM_DAY_NAMES[d][0];
		buf[at++] = ALARM_DAY_NAMES[d][1];
		buf[at] = '\0';
	}
}

/* Parses alarm_days_format()'s forms; -1 if malformed. */
static inline int alarm_days_parse(const char *s)
{
	if (strcmp(s, "once") == 0) return ALARM_DAYS_ONCE;
	if (strcmp(s, "daily") == 0) return ALARM_DAYS_DAILY;
	if (strcmp(s, "weekdays") == 0) return ALARM_DAYS_WEEKDAYS;
	if (strcmp(s, "weekends") == 0) return ALARM_DAYS_WEEKENDS;

	int days = 0;

	while (*s) {
		int d = 0;

		while (d < 7 && strncmp(s, ALARM_DAY_NAMES[d], 2) != 0) {
			d++;
		}
		if (d == 7 || (s[2] != ',' && s[2] != '\0')) {
			return -1;
		}
		days |= 1 << d;
		s += s[2] == ',' ? 3 : 2;
	}
	return days == 0 ? -1 : days;
}

/* The hourly chime: a tick that passes the top of an hour, (prev, now],
 * both local epochs; a clock jump chimes nothing. */
static inline bool chime_due(uint32_t prev, uint32_t now)
{
	return now > prev && now - prev <= ALARM_CATCH_UP_S && now / 3600U != prev / 3600U;
}

/* The countdown timer's lengths in minutes, stepped round by the TIMER
 * page; a length off the list goes to the first. */
static const uint8_t TIMER_MINUTES[] = { 1, 2, 3, 5, 10, 15, 20, 30, 45, 60, 90, 120 };
#define TIMER_MINUTES_DEFAULT 1

static inline uint8_t timer_minutes_next(uint8_t minutes)
{
	size_t n = sizeof(TIMER_MINUTES) / sizeof(TIMER_MINUTES[0]);

	for (size_t i = 0; i + 1 < n; i++) {
		if (TIMER_MINUTES[i] == minutes) {
			return TIMER_MINUTES[i + 1];
		}
	}
	return TIMER_MINUTES[0];
}

/* A stopwatch or timer reading: M:SS under an hour, else H:MM:SS. */
static inline void timer_format(uint32_t seconds, char *buf, size_t len)
{
	if (len == 0) {
		return;
	}
	if (seconds >= 3600U) {
		snprintf(buf, len, "%u:%02u:%02u", (unsigned)(seconds / 3600U),
			 (unsigned)(seconds / 60U % 60U), (unsigned)(seconds % 60U));
	} else {
		snprintf(buf, len, "%u:%02u", (unsigned)(seconds / 60U), (unsigned)(seconds % 60U));
	}
}

#ifdef __cplusplus
}
#endif

#endif /* ZEPHCORE_ALARM_RULES_H */
