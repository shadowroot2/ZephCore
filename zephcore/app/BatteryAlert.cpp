/*
 * SPDX-License-Identifier: MIT
 */

#include "BatteryAlert.h"

#include <helpers/CommonCLI.h>
#include <helpers/TrackingMessage.h>
#include <helpers/UTF8Helpers.h>
#include <helpers/battery_curve.h>
#include <mesh/Utils.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

LOG_MODULE_REGISTER(zephcore_battery_alert, CONFIG_ZEPHCORE_MAIN_LOG_LEVEL);

static constexpr uint32_t BATTERY_CHECK_MS = 30000;
static constexpr uint32_t STAT_SAMPLE_MS = 300000;
static constexpr uint32_t STAT_CLOCK_RETRY_MS = 60000;
static constexpr uint32_t STAT_RETRY_MS = 10000;
/* The daily report leaves at a random point this long after local midnight,
 * so nodes with synchronised clocks do not all transmit in the same second. */
static constexpr uint32_t STAT_SEND_SPREAD_MS = 300000;
static constexpr uint32_t CLOCK_VALID_FROM = 1577836800U;

void BatteryAlert::formatUptime(uint64_t uptime_ms, char* out, size_t out_len)
{
	uint64_t seconds = uptime_ms / 1000U;
	snprintf(out, out_len, "%llud %02lluh %02llum %02llus",
		 (unsigned long long)(seconds / 86400U),
		 (unsigned long long)((seconds / 3600U) % 24U),
		 (unsigned long long)((seconds / 60U) % 60U),
		 (unsigned long long)(seconds % 60U));
}

void BatteryAlert::begin(RepeaterDataStore* store, mesh::RTCClock& rtc)
{
	store_ = store;
	store_->loadBatteryPrefs(prefs_);
	uint32_t last_alert;
	if (store_->loadBatteryAlertTime(last_alert)) {
		const uint32_t epoch = rtc.getCurrentTime();
		alert_sent_ = true;
		last_alert_at_ = k_uptime_get();
		if (last_alert >= 1577836800U && epoch >= last_alert) {
			last_alert_at_ -= (int64_t)(epoch - last_alert) * 1000;
		}
	}
}

uint32_t BatteryAlert::msUntilCheck() const
{
	uint64_t at = UINT64_MAX;
	if (alertArmed()) at = check_at_;
	if (prefs_.stat_enabled) {
		const uint64_t stat = stat_.reportPending() && stat_send_at_ < stat_at_ ? stat_send_at_ : stat_at_;
		if (stat < at) at = stat;
	}
	const uint64_t uptime_now = k_uptime_get();
	return at > uptime_now ? (uint32_t)(at - uptime_now) : 0;
}

/* Values are validated to 5000 and 168; the moduli bound the text length. */
static void formatSettings(char* reply, const RepeaterBatteryPrefs& p)
{
	snprintf(reply, CLI_REMOTE_REPLY_SIZE - 3,
		 "OK: bat.alert %s; bat.alert.threshold %u mV; bat.alert.interval %u hours; alerts.group %s",
		 p.enabled ? "on" : "off", p.threshold_mv % 10000U, p.interval_hours % 1000U,
		 p.group_name);
}

bool BatteryAlert::handleCommand(const char* command, char* reply, mesh::MainBoard& board)
{
	if (strcmp(command, "bat") == 0) {
		const uint16_t mv = board.getBattMilliVolts();
		char charge[24];
		if (mv != 0) {
			snprintf(charge, sizeof(charge), "%u.%02u V (%u%%)", mv / 1000U,
				 (mv % 1000U) / 10U,
				 (unsigned)battery_curve_lookup(&battery_curve_default, mv));
		} else {
			strcpy(charge, "unavailable");
		}
		char uptime[32];
		formatUptime((uint64_t)k_uptime_get(), uptime, sizeof(uptime));
		snprintf(reply, CLI_REMOTE_REPLY_SIZE - 3,
			 "battery: %s; uptime: %s; alert: %s; interval: %uh; threshold: %u mV; stat: %s",
			 charge, uptime, prefs_.enabled ? "on" : "off",
			 (unsigned)prefs_.interval_hours, (unsigned)prefs_.threshold_mv,
			 prefs_.stat_enabled ? "on" : "off");
		return true;
	}
	if (strcmp(command, "stats-charge") == 0) {
		if (!prefs_.stat_enabled) {
			strcpy(reply, "stats-charge: off (bat.stats on)");
		} else if (!stat_.today(reply, CLI_REMOTE_REPLY_SIZE - 3)) {
			strcpy(reply, "stats-charge: no data yet");
		}
		return true;
	}
	if (strcmp(command, "bat.stats") == 0) {
		sprintf(reply, "bat.stats: %s (daily at 00:00, %s)",
			prefs_.stat_enabled ? "on" : "off", prefs_.group_name);
		return true;
	}
	if (strncmp(command, "bat.stats ", 10) == 0) {
		RepeaterBatteryPrefs updated = prefs_;
		if (strcmp(command, "bat.stats on") == 0) {
			updated.stat_enabled = true;
		} else if (strcmp(command, "bat.stats off") == 0) {
			updated.stat_enabled = false;
		} else {
			strcpy(reply, "ERR: bat.stats [on|off]");
			return true;
		}
		if (updated.stat_enabled != prefs_.stat_enabled) {
			if (!store_ || !store_->saveBatteryPrefs(updated)) {
				strcpy(reply, "ERR: battery settings save failed");
				return true;
			}
			prefs_ = updated;
			stat_.clear();
			stat_in_flight_ = false;
			stat_at_ = 0;
		}
		snprintf(reply, CLI_REMOTE_REPLY_SIZE - 3, "OK: bat.stats %s; alerts.group %s",
			 prefs_.stat_enabled ? "on" : "off", prefs_.group_name);
		return true;
	}
	if (strcmp(command, "bat.alert") == 0) {
		sprintf(reply, "bat.alert: %s (below %u mV, %s)",
			prefs_.enabled ? "on" : "off", prefs_.threshold_mv, prefs_.group_name);
		return true;
	}
	if (strcmp(command, "get bat.alert.threshold") == 0) {
		sprintf(reply, "bat.alert.threshold: %u mV", prefs_.threshold_mv);
		return true;
	}
	if (strcmp(command, "get bat.alert.interval") == 0) {
		sprintf(reply, "bat.alert.interval: %u hours", prefs_.interval_hours);
		return true;
	}
	if (strcmp(command, "get alerts.group") == 0) {
		sprintf(reply, "alerts.group: %s", prefs_.group_name);
		return true;
	}
	RepeaterBatteryPrefs updated = prefs_;
	bool enabling = false;
	if (strncmp(command, "bat.alert ", 10) == 0) {
		if (strcmp(command, "bat.alert on") == 0) {
			updated.enabled = true;
		} else if (strcmp(command, "bat.alert off") == 0) {
			updated.enabled = false;
		} else {
			strcpy(reply, "ERR: bat.alert [on|off]");
			return true;
		}
		enabling = updated.enabled && !prefs_.enabled;
	} else if (strncmp(command, "set bat.alert.threshold", 23) == 0 &&
		   (command[23] == ' ' || command[23] == '\0')) {
		const char* value = command + 23;
		while (*value == ' ' || *value == '\t') ++value;
		unsigned mv = 0;
		bool valid = *value >= '0' && *value <= '9';
		while (*value >= '0' && *value <= '9') {
			mv = mv * 10 + (unsigned)(*value++ - '0');
			if (mv > 5000) { valid = false; break; }
		}
		while (*value == ' ' || *value == '\t') ++value;
		if (!valid || *value) {
			strcpy(reply, "ERR: set bat.alert.threshold <mV>: 0..5000");
			return true;
		}
		updated.threshold_mv = mv;
	} else if (strncmp(command, "set bat.alert.interval", 22) == 0 &&
		   (command[22] == ' ' || command[22] == '\0')) {
		const char* value = command + 22;
		while (*value == ' ') ++value;
		unsigned hours = 0;
		bool valid = *value != '\0';
		for (; *value; ++value) {
			if (*value < '0' || *value > '9') { valid = false; break; }
			hours = hours * 10 + (unsigned)(*value - '0');
			if (hours > 168) { valid = false; break; }
		}
		if (!valid || hours < 1) {
			strcpy(reply, "ERR: set bat.alert.interval <hours>, 1..168");
			return true;
		}
		updated.interval_hours = hours;
	} else if (strncmp(command, "set alerts.group", 16) == 0 &&
		   (command[16] == ' ' || command[16] == '\0')) {
		const char* arg = command + 16;
		while (*arg == ' ' || *arg == '\t') ++arg;
		size_t len = strlen(arg);
		while (len > 0 && (arg[len - 1] == ' ' || arg[len - 1] == '\t')) --len;
		const bool add_hash = len > 0 && arg[0] != '#';
		if (len == 0 || len + (add_hash ? 1U : 0U) >= sizeof(updated.group_name)) {
			strcpy(reply, "ERR: group name must be 1-31 bytes including #");
			return true;
		}
		for (size_t i = 0; i < len; ++i) {
			if (arg[i] == '\r' || arg[i] == '\n') {
				strcpy(reply, "ERR: invalid group name");
				return true;
			}
		}
		memset(updated.group_name, 0, sizeof(updated.group_name));
		if (add_hash) updated.group_name[0] = '#';
		memcpy(updated.group_name + (add_hash ? 1 : 0), arg, len);
	} else {
		return false;
	}
	const bool threshold_changed = updated.threshold_mv != prefs_.threshold_mv;
	const bool changed = threshold_changed || updated.enabled != prefs_.enabled ||
			     updated.interval_hours != prefs_.interval_hours ||
			     strcmp(updated.group_name, prefs_.group_name) != 0;
	if (changed && (!store_ || !store_->saveBatteryPrefs(updated))) {
		strcpy(reply, "ERR: battery settings save failed");
		return true;
	}
	prefs_ = updated;
	if (!updated.enabled || enabling || threshold_changed) low_samples_ = 0;
	if (enabling || threshold_changed) check_at_ = 0;
	formatSettings(reply, updated);
	return true;
}

/* Same public-channel PSK/hash and plaintext envelope as BaseChatMesh.
 * 160 text bytes includes the sender prefix; no channel table is needed. */
char* BatteryAlert::envelope(mesh::RTCClock& rtc, mesh::GroupChannel& channel, uint8_t* data) const
{
	channel = {};
	const char* name = prefs_.group_name;
	mesh::Utils::sha256(channel.secret, 16, (const uint8_t*)name, strlen(name));
	mesh::Utils::sha256(channel.hash, sizeof(channel.hash), channel.secret, 16);
	memset(data, 0, DATA_SIZE);
	uint32_t timestamp = rtc.getCurrentTimeUnique();
	memcpy(data, &timestamp, sizeof(timestamp));
	return (char*)&data[5];
}

void BatteryAlert::sampleStat(uint64_t now, mesh::MainBoard& board, mesh::RTCClock& rtc,
			      mesh::RNG& rng, int16_t tz_minutes)
{
	const uint32_t utc = rtc.getCurrentTime();
	const uint16_t mv = board.getBattMilliVolts();
	if (utc < CLOCK_VALID_FROM || mv == 0) {
		stat_at_ = now + STAT_CLOCK_RETRY_MS;
		return;
	}
	const uint32_t local = (uint32_t)((int64_t)utc + (int64_t)tz_minutes * 60);
	const bool pending = stat_.reportPending();
	stat_.sample(local, mv);
	if (!pending && stat_.reportPending()) {
		stat_send_at_ = now + rng.nextInt(0, STAT_SEND_SPREAD_MS);
	}
	const uint32_t to_midnight_ms = (BatteryStat::DAY_SECONDS - local % BatteryStat::DAY_SECONDS) * 1000U;
	stat_at_ = now + (to_midnight_ms < STAT_SAMPLE_MS ? to_midnight_ms : STAT_SAMPLE_MS);
}

bool BatteryAlert::poll(mesh::MainBoard& board, mesh::RTCClock& rtc, mesh::RNG& rng, const char* node_name,
			int16_t tz_minutes, mesh::GroupChannel& channel, uint8_t* data, size_t& len)
{
	stat_in_flight_ = false;
	if (prefs_.stat_enabled) {
		const uint64_t now = k_uptime_get();
		if (now >= stat_at_) sampleStat(now, board, rtc, rng, tz_minutes);
		if (stat_.reportPending() && now >= stat_send_at_) {
			char prefix[40];
			snprintf(prefix, sizeof(prefix), "%.31s: ", node_name);
			char* text = envelope(rtc, channel, data);
			stat_.format(prefix, text, BatteryStat::TEXT_MAX + 1);
			len = 5 + strlen(text);
			stat_in_flight_ = true;
			stat_send_at_ = now + STAT_RETRY_MS;
			LOG_INF("Battery stat due in %s", prefs_.group_name);
			return true;
		}
	}
	return pollAlert(board, rtc, node_name, channel, data, len);
}

bool BatteryAlert::pollAlert(mesh::MainBoard& board, mesh::RTCClock& rtc, const char* node_name,
			     mesh::GroupChannel& channel, uint8_t* data, size_t& len)
{
	if (!alertArmed()) return false;
	const uint64_t now = k_uptime_get();
	if (now < check_at_) return false;
	check_at_ = now + BATTERY_CHECK_MS;

	if (board.isExternalPowered()) {
		low_samples_ = 0;
		return false;
	}
	const uint16_t mv = board.getBattMilliVolts();
	if (mv == 0 || mv >= prefs_.threshold_mv) {
		low_samples_ = 0;
		return false;
	}
	if (low_samples_ < 3) ++low_samples_;
	const int64_t interval_ms = (int64_t)prefs_.interval_hours * 3600000;
	if (low_samples_ < 3 ||
	    (alert_sent_ && (int64_t)now - last_alert_at_ < interval_ms)) return false;

	const uint8_t percent = battery_curve_lookup(&battery_curve_default, mv);

	char* text = envelope(rtc, channel, data);
	char temperature[10] = "n/a";
	float t = board.getMCUTemperature();
	if (isfinite(t)) {
		snprintf(temperature, sizeof(temperature), "%.1f°C", (double)t);
	}
	char uptime[16];
	tracking_duration_str(uptime, sizeof(uptime), (uint64_t)now);
	snprintf(text, 161, "%.31s: Низкий заряд!\n🪫 %u%% %u.%02uV\n🌡️ %s\n⏱️ %s",
		 node_name, percent, mv / 1000U, (mv % 1000U) / 10U,
		 temperature, uptime);
	len = 5 + strlen(text);
	LOG_INF("Battery alert due in %s: %u%%, %u mV", prefs_.group_name, percent, mv);
	return true;
}

void BatteryAlert::noticeMessage(mesh::MainBoard& board, mesh::RTCClock& rtc,
				 const char* node_name, uint16_t mv, const char* headline,
				 const char* extra, mesh::GroupChannel& channel, uint8_t* data,
				 size_t& len)
{
	char* text = envelope(rtc, channel, data);
	char temperature[10] = "n/a";
	float t = board.getMCUTemperature();
	if (isfinite(t)) {
		snprintf(temperature, sizeof(temperature), "%.1f°C", (double)t);
	}
	char uptime[16];
	tracking_duration_str(uptime, sizeof(uptime), (uint64_t)k_uptime_get());
	char body[161];
	snprintf(body, sizeof(body), "%s\n🪫 %u%% %u.%02uV\n🌡️ %s\n⏱️ %s%s%s",
		 headline, battery_curve_lookup(&battery_curve_default, mv),
		 mv / 1000U, (mv % 1000U) / 10U, temperature, uptime,
		 extra ? "\n" : "", extra ? extra : "");
	/* One message holds 160 bytes: the node name gives way, whole UTF-8
	 * characters only, so the readings are never cut. */
	size_t body_len = strlen(body);
	const size_t room = body_len + 2 < 160 ? 160 - 2 - body_len : 0;
	const size_t name_len = mesh::validUtf8PrefixLength(node_name, room < 31 ? room : 31);
	body_len = mesh::validUtf8PrefixLength(body, 160 - 2 - name_len);
	memcpy(text, node_name, name_len);
	memcpy(text + name_len, ": ", 2);
	memcpy(text + name_len + 2, body, body_len);
	text[name_len + 2 + body_len] = '\0';
	len = 5 + name_len + 2 + body_len;
}

void BatteryAlert::sent(mesh::RTCClock& rtc)
{
	if (stat_in_flight_) {
		stat_in_flight_ = false;
		stat_.done();
		return;
	}
	last_alert_at_ = k_uptime_get();
	alert_sent_ = true;
	if (!store_->saveBatteryAlertTime(rtc.getCurrentTime())) {
		LOG_WRN("Battery alert: cooldown not persisted; retained until reboot");
	}
}
