/*
 * ZephCore - UI timezone offset helper
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int16_t ui_get_timezone_offset_minutes(void);
void ui_set_timezone_offset_minutes(int16_t offset_minutes);
uint32_t ui_local_epoch(uint32_t utc_epoch);
uint32_t ui_local_day_seconds(uint32_t utc_epoch);
void ui_timezone_format_label(char *out, size_t out_size);
/* Local time as "HH:MM" (6 bytes) and date as "DD.MM.YYYY" (11 bytes). */
void ui_format_local_clock(uint32_t utc_epoch, char *hhmm, size_t hhmm_size,
			   char *date, size_t date_size);
/* The local date as "DD.MM.YYYY", or "YYYY-MM-DD" when iso (11 bytes). */
void ui_format_local_date(uint32_t utc_epoch, bool iso, char *out, size_t out_size);
/* A local time of day (seconds since midnight) on a 12-hour clock: "H:MM"
 * (12:00 for noon and midnight, 6 bytes) and whether it is PM. */
void ui_format_12h(uint32_t day_seconds, char *out, size_t out_size, bool *pm);
/* Minutes since midnight from "H:MM" or "HH:MM" (0:00..23:59); -1 if malformed. */
int ui_parse_hhmm(const char *s);
/* Local minute in [start, end), wrapping midnight when end < start; start == end
 * is the whole day. */
bool ui_minute_in_window(uint16_t minute, uint16_t start, uint16_t end);
/* Night mode's rule: enabled, a window (start != end) and a set clock (past
 * 2025-01-01), with the local minute of utc_epoch inside [start, end). */
bool ui_night_now(bool enabled, uint16_t start, uint16_t end, uint32_t utc_epoch);

#ifdef __cplusplus
}
#endif
