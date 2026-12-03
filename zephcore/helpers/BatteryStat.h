/* SPDX-License-Identifier: MIT */
#pragma once

/*
 * BatteryStat: battery voltage over one local day in six 4-hour buckets.
 * A bucket keeps its first and last sample. When a sample falls on a new day
 * the finished day is turned into report lines ("00-04 3.98->3.94V", empty
 * buckets skipped) and the buckets start over; the report waits to be sent
 * and is replaced by the next one. It always fits one group message.
 * No clock, no heap: the caller passes the local time in seconds.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

class BatteryStat {
public:
	static constexpr unsigned BUCKETS = 6;
	static constexpr uint32_t BUCKET_SECONDS = 4U * 3600U;
	static constexpr uint32_t DAY_SECONDS = 86400U;
	/* Group text limit, sender prefix included. */
	static constexpr size_t TEXT_MAX = 160;

	void clear()
	{
		active_ = false;
		memset(seen_, 0, sizeof(seen_));
		count_ = 0;
	}

	/* local_sec: seconds since 1970 shifted by the local UTC offset. */
	void sample(uint32_t local_sec, uint16_t mv)
	{
		const uint32_t day = local_sec / DAY_SECONDS;
		if (!active_) {
			active_ = true;
			day_ = day;
		} else if (day != day_) {
			roll();
			day_ = day;
		}
		const unsigned b = (local_sec % DAY_SECONDS) / BUCKET_SECONDS;
		if (!seen_[b]) {
			first_[b] = mv;
			seen_[b] = true;
		}
		last_[b] = mv;
	}

	bool reportPending() const { return count_ != 0; }

	/* The report as one message: `prefix`, the header, one line per bucket. */
	void format(const char *prefix, char *out, size_t cap) const
	{
		static const char header[] = "🔋 Заряд:";
		size_t n = 0;

		out[0] = '\0';
		if (cap == 0) {
			return;
		}
		n = append(out, cap, n, prefix);
		n = append(out, cap, n, header);
		for (unsigned i = 0; i < count_; i++) {
			n = append(out, cap, n, "\n");
			n = append(out, cap, n, lines_[i]);
		}
	}

	void done() { count_ = 0; }

	/* The day so far, one line per bucket with samples, joined by '\n'.
	 * False when nothing was sampled yet. */
	bool today(char *out, size_t cap) const
	{
		size_t n = 0;
		bool any = false;

		out[0] = '\0';
		for (unsigned b = 0; b < BUCKETS && active_; b++) {
			if (!seen_[b]) {
				continue;
			}
			char line[LINE_MAX];

			format_line(line, sizeof(line), b, true);
			n = append(out, cap, n, any ? "\n" : "");
			n = append(out, cap, n, line);
			any = true;
		}
		return any;
	}

private:
	static constexpr size_t LINE_MAX = 40;

	static size_t append(char *out, size_t limit, size_t n, const char *text)
	{
		const size_t len = strlen(text);

		if (n + len >= limit) {
			return n;
		}
		memcpy(out + n, text, len + 1);
		return n + len;
	}

	static void volts(char *out, size_t cap, uint16_t mv)
	{
		snprintf(out, cap, "%u.%02u", (unsigned)(mv / 1000U), (unsigned)((mv % 1000U) / 10U));
	}

	/* The report line is short to fit one group message; `today` is a CLI reply. */
	void format_line(char *out, size_t cap, unsigned b, bool wide) const
	{
		char from[10], to[10];

		volts(from, sizeof(from), first_[b]);
		volts(to, sizeof(to), last_[b]);
		if (wide) {
			snprintf(out, cap, "[%02u-%02u] %sV -> %sV", b * 4U, (b + 1U) * 4U, from, to);
		} else {
			snprintf(out, cap, "%02u-%02u %s->%sV", b * 4U, (b + 1U) * 4U, from, to);
		}
	}

	void roll()
	{
		count_ = 0;
		for (unsigned b = 0; b < BUCKETS; b++) {
			if (!seen_[b]) {
				continue;
			}
			format_line(lines_[count_++], LINE_MAX, b, false);
		}
		memset(seen_, 0, sizeof(seen_));
	}

	uint32_t day_ = 0;
	bool active_ = false;
	bool seen_[BUCKETS] = {};
	uint16_t first_[BUCKETS] = {};
	uint16_t last_[BUCKETS] = {};
	char lines_[BUCKETS][LINE_MAX] = {};
	uint8_t count_ = 0;
};
