/* SPDX-License-Identifier: MIT */
/*
 * Host tests for BatteryStat: the 4-hour buckets of a local day and the one
 * group message built when the day changes.
 */

#include <BatteryStat.h>
#include <BatteryAlertDefaults.h>
#include "test.h"

#include <cstring>
#include <string>

#define DAY0 1767225600U /* 2026-01-01 00:00:00, a local midnight for offset 0 */
#define H(h, m) ((h) * 3600U + (m) * 60U)

static std::string report(const BatteryStat &stat, const char *prefix)
{
	char text[BatteryStat::TEXT_MAX + 1];

	stat.format(prefix, text, sizeof(text));
	return text;
}

TEST(battery_stat_buckets, "UNIT-BATSTAT-001",
     "A bucket keeps its first and last sample and an empty one is skipped") {
	BatteryStat stat;

	stat.sample(DAY0 + H(0, 10), 3200);
	stat.sample(DAY0 + H(1, 30), 3150);
	stat.sample(DAY0 + H(3, 55), 3100);
	stat.sample(DAY0 + H(9, 0), 3800);
	stat.sample(DAY0 + H(23, 55), 3750);
	CHECK(!stat.reportPending());

	stat.sample(DAY0 + 86400U, 3740);
	CHECK(stat.reportPending());
	CHECK(report(stat, "n: ") ==
	      "n: 🔋 Заряд:\n00-04 3.20->3.10V\n08-12 3.80->3.80V\n20-24 3.75->3.75V");
}

TEST(battery_stat_rollover, "UNIT-BATSTAT-002",
     "The next day starts empty and a report is replaced, then cleared once sent") {
	BatteryStat stat;

	stat.sample(DAY0 + H(1, 0), 3300);
	stat.sample(DAY0 + 86400U + H(1, 0), 3290);
	stat.sample(DAY0 + 86400U + H(5, 0), 3280);
	stat.sample(DAY0 + 2 * 86400U, 3270);
	CHECK(report(stat, "") == "🔋 Заряд:\n00-04 3.29->3.29V\n04-08 3.28->3.28V");

	stat.done();
	CHECK(!stat.reportPending());

	BatteryStat idle;
	idle.sample(DAY0 + 86400U, 3000);
	CHECK(!idle.reportPending());
	idle.sample(DAY0 + 2 * 86400U, 3000);
	CHECK(idle.reportPending());
	idle.clear();
	CHECK(!idle.reportPending());
}

TEST(battery_stat_one_message, "UNIT-BATSTAT-003",
     "A full day fits the 160-byte group text with the longest node name") {
	BatteryStat stat;

	for (unsigned b = 0; b < 6; b++) {
		stat.sample(DAY0 + b * 14400U + 60U, 4150 - b * 50);
		stat.sample(DAY0 + b * 14400U + 14000U, 4140 - b * 50);
	}
	stat.sample(DAY0 + 86400U, 3500);

	const std::string text = report(stat, "A-name-of-thirty-one-bytes-long!: ");
	CHECK(text.size() <= BatteryStat::TEXT_MAX);
	CHECK(text.find("20-24 3.90->3.89V") != std::string::npos);
	size_t lines = 0;
	for (size_t at = 0; (at = text.find('\n', at)) != std::string::npos; at++) {
		lines++;
	}
	CHECK(lines == 6);
}

TEST(battery_stat_today, "UNIT-BATSTAT-004",
     "The day so far is listed without the prefix and header") {
	BatteryStat stat;
	char text[BatteryStat::TEXT_MAX + 1];

	CHECK(!stat.today(text, sizeof(text)));
	stat.sample(DAY0 + H(1, 0), 3300);
	stat.sample(DAY0 + H(6, 0), 3290);
	stat.sample(DAY0 + H(6, 30), 3280);
	CHECK(stat.today(text, sizeof(text)));
	CHECK(std::string(text) == "[00-04] 3.30V -> 3.30V\n[04-08] 3.29V -> 3.28V");
	CHECK(!stat.reportPending());
}

TEST(battery_alert_default, "UNIT-BATSTAT-005",
     "The alert threshold spans the curve's empty voltage to 4200 mV and defaults to empty plus 10%") {
	static const uint16_t sensecap[2] = {4200, 2786};
	static const uint16_t two_cells[2] = {4200, 3100};
	const battery_curve_t sensecap_curve = {sensecap, 2, 1};
	const battery_curve_t two_cell_curve = {two_cells, 2, 2};

	CHECK(battery_alert_min_mv(&battery_curve_default) == 3100);
	CHECK(battery_alert_min_mv(&sensecap_curve) == 2786);
	CHECK(battery_alert_default_mv(&battery_curve_default) == 3410);
	CHECK(battery_alert_default_mv(&sensecap_curve) == 3065);
	CHECK(battery_alert_default_mv(&two_cell_curve) == 6820);
}
