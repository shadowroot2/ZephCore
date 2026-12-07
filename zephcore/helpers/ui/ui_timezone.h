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
/* Minutes since midnight from "H:MM" or "HH:MM" (0:00..23:59); -1 if malformed. */
int ui_parse_hhmm(const char *s);
/* Local minute in [start, end), wrapping midnight when end < start; start == end
 * is the whole day. */
bool ui_minute_in_window(uint16_t minute, uint16_t start, uint16_t end);

#ifdef __cplusplus
}
#endif
