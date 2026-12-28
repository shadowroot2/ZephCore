/*
 * ZephCore - UI timezone offset helper
 * SPDX-License-Identifier: MIT
 */

#undef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L /* gmtime_r */

#include "ui_timezone.h"

#include <stdio.h>
#include <time.h>

static int16_t s_timezone_offset_minutes = CONFIG_ZEPHCORE_UI_TIMEZONE_OFFSET_MINUTES;

int16_t ui_get_timezone_offset_minutes(void)
{
	return s_timezone_offset_minutes;
}

void ui_set_timezone_offset_minutes(int16_t offset_minutes)
{
	if (offset_minutes < -1439) {
		offset_minutes = -1439;
	} else if (offset_minutes > 1439) {
		offset_minutes = 1439;
	}
	s_timezone_offset_minutes = offset_minutes;
}

uint32_t ui_local_epoch(uint32_t utc_epoch)
{
	int64_t local = (int64_t)utc_epoch + ((int64_t)s_timezone_offset_minutes * 60);

	if (local < 0) {
		local = 0;
	}
	return (uint32_t)local;
}

uint32_t ui_local_day_seconds(uint32_t utc_epoch)
{
	return ui_local_epoch(utc_epoch) % 86400U;
}

void ui_timezone_format_label(char *out, size_t out_size)
{
	if (out_size == 0) {
		return;
	}

	int offset = s_timezone_offset_minutes;
	if (offset == 0) {
		snprintf(out, out_size, "UTC");
		return;
	}

	char sign = offset < 0 ? '-' : '+';
	int abs_min = offset < 0 ? -offset : offset;
	int hours = abs_min / 60;
	int minutes = abs_min % 60;

	if (minutes == 0) {
		snprintf(out, out_size, "GMT%c%d", sign, hours);
	} else if (hours < 10) {
		snprintf(out, out_size, "GMT%c%d:%02d", sign, hours, minutes);
	} else {
		snprintf(out, out_size, "GMT%c%02d%02d", sign, hours, minutes);
	}
}

void ui_format_local_clock(uint32_t utc_epoch, char *hhmm, size_t hhmm_size,
			   char *date, size_t date_size)
{
	time_t t = (time_t)ui_local_epoch(utc_epoch);
	struct tm tm;

	if (gmtime_r(&t, &tm) == NULL) {
		snprintf(hhmm, hhmm_size, "--:--");
		if (date_size > 0) {
			date[0] = '\0';
		}
		return;
	}
	snprintf(hhmm, hhmm_size, "%02d:%02d", tm.tm_hour, tm.tm_min);
	snprintf(date, date_size, "%02d.%02d.%04d", tm.tm_mday, tm.tm_mon + 1,
		 tm.tm_year + 1900);
}

void ui_format_local_date(uint32_t utc_epoch, bool iso, char *out, size_t out_size)
{
	time_t t = (time_t)ui_local_epoch(utc_epoch);
	struct tm tm;

	if (gmtime_r(&t, &tm) == NULL) {
		if (out_size > 0) {
			out[0] = '\0';
		}
		return;
	}
	if (iso) {
		snprintf(out, out_size, "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1,
			 tm.tm_mday);
	} else {
		snprintf(out, out_size, "%02d.%02d.%04d", tm.tm_mday, tm.tm_mon + 1,
			 tm.tm_year + 1900);
	}
}

void ui_format_12h(uint32_t day_seconds, char *out, size_t out_size, bool *pm)
{
	unsigned int h = (day_seconds % 86400U) / 3600U;
	unsigned int m = (day_seconds % 3600U) / 60U;

	*pm = h >= 12U;
	snprintf(out, out_size, "%u:%02u", h % 12U == 0U ? 12U : h % 12U, m);
}

int ui_parse_hhmm(const char *s)
{
	int h = 0;
	int m = 0;
	int digits = 0;

	for (; *s >= '0' && *s <= '9'; s++) {
		if (++digits > 2) {
			return -1;
		}
		h = h * 10 + (*s - '0');
	}
	if (digits == 0 || *s++ != ':') {
		return -1;
	}
	if (s[0] < '0' || s[0] > '9' || s[1] < '0' || s[1] > '9' || s[2] != '\0') {
		return -1;
	}
	m = (s[0] - '0') * 10 + (s[1] - '0');
	if (h > 23 || m > 59) {
		return -1;
	}
	return h * 60 + m;
}

bool ui_minute_in_window(uint16_t minute, uint16_t start, uint16_t end)
{
	if (start == end) {
		return true;
	}
	if (start < end) {
		return minute >= start && minute < end;
	}
	return minute >= start || minute < end;
}

bool ui_night_now(bool enabled, uint16_t start, uint16_t end, uint32_t utc_epoch)
{
	if (!enabled || start == end || utc_epoch <= 1735689600U) {
		return false;
	}
	return ui_minute_in_window((uint16_t)(ui_local_day_seconds(utc_epoch) / 60U), start, end);
}
