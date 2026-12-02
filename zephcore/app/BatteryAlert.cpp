/*
 * SPDX-License-Identifier: MIT
 */

#include "BatteryAlert.h"

#include <helpers/CommonCLI.h>
#include <helpers/TrackingMessage.h>
#include <helpers/battery_curve.h>
#include <mesh/Utils.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

LOG_MODULE_REGISTER(zephcore_battery_alert, CONFIG_ZEPHCORE_MAIN_LOG_LEVEL);

static constexpr uint32_t BATTERY_CHECK_MS = 30000;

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
	const uint64_t uptime_now = k_uptime_get();
	return check_at_ > uptime_now ? (uint32_t)(check_at_ - uptime_now) : 0;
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
			 "battery: %s; uptime: %s; alert: %s; interval: %uh; threshold: %u mV",
			 charge, uptime, prefs_.enabled ? "on" : "off",
			 (unsigned)prefs_.interval_hours, (unsigned)prefs_.threshold_mv);
		return true;
	}
	if (strcmp(command, "get battery.alert") == 0) {
		sprintf(reply, "battery.alert: %s (below %u mV, %s)",
			prefs_.enabled ? "on" : "off", prefs_.threshold_mv, prefs_.group_name);
		return true;
	}
	if (strcmp(command, "get battery.threshold") == 0) {
		sprintf(reply, "battery.threshold: %u mV", prefs_.threshold_mv);
		return true;
	}
	if (strcmp(command, "get battery.interval") == 0) {
		sprintf(reply, "battery.interval: %u hours", prefs_.interval_hours);
		return true;
	}
	if (strcmp(command, "get battery.group") == 0) {
		sprintf(reply, "battery.group: %s", prefs_.group_name);
		return true;
	}
	RepeaterBatteryPrefs updated = prefs_;
	bool enabling = false;
	if (strncmp(command, "set battery.alert", 17) == 0 &&
	    (command[17] == ' ' || command[17] == '\0')) {
		if (strcmp(command, "set battery.alert on") == 0) {
			updated.enabled = true;
		} else if (strcmp(command, "set battery.alert off") == 0) {
			updated.enabled = false;
		} else {
			strcpy(reply, "ERR: set battery.alert on|off");
			return true;
		}
		enabling = updated.enabled && !prefs_.enabled;
	} else if (strncmp(command, "set battery.threshold", 21) == 0 &&
		   (command[21] == ' ' || command[21] == '\0')) {
		const char* value = command + 21;
		while (*value == ' ' || *value == '\t') ++value;
		unsigned mv = 0;
		bool valid = *value >= '0' && *value <= '9';
		while (*value >= '0' && *value <= '9') {
			mv = mv * 10 + (unsigned)(*value++ - '0');
			if (mv > 5000) { valid = false; break; }
		}
		while (*value == ' ' || *value == '\t') ++value;
		if (!valid || *value) {
			strcpy(reply, "ERR: set battery.threshold <mV>: 0..5000");
			return true;
		}
		updated.threshold_mv = mv;
	} else if (strncmp(command, "set battery.interval", 20) == 0 &&
		   (command[20] == ' ' || command[20] == '\0')) {
		const char* value = command + 20;
		while (*value == ' ') ++value;
		unsigned hours = 0;
		bool valid = *value != '\0';
		for (; *value; ++value) {
			if (*value < '0' || *value > '9') { valid = false; break; }
			hours = hours * 10 + (unsigned)(*value - '0');
			if (hours > 168) { valid = false; break; }
		}
		if (!valid || hours < 1) {
			strcpy(reply, "ERR: set battery.interval <hours>, 1..168");
			return true;
		}
		updated.interval_hours = hours;
	} else if (strncmp(command, "set battery.group", 17) == 0 &&
		   (command[17] == ' ' || command[17] == '\0')) {
		const char* arg = command + 17;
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
	sprintf(reply, "OK: battery.alert %s; battery.threshold %u mV; battery.interval %u hours; battery.group %s",
		updated.enabled ? "on" : "off", updated.threshold_mv, updated.interval_hours, updated.group_name);
	return true;
}

bool BatteryAlert::poll(mesh::MainBoard& board, mesh::RTCClock& rtc, const char* node_name,
			mesh::GroupChannel& channel, uint8_t* data, size_t& len)
{
	if (!armed()) return false;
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

	/* Same public-channel PSK/hash and plaintext envelope as BaseChatMesh.
	 * 160 text bytes includes the sender prefix; no channel table is needed. */
	channel = {};
	const char* name = prefs_.group_name;
	mesh::Utils::sha256(channel.secret, 16, (const uint8_t*)name, strlen(name));
	mesh::Utils::sha256(channel.hash, sizeof(channel.hash), channel.secret, 16);
	memset(data, 0, DATA_SIZE);
	uint32_t timestamp = rtc.getCurrentTimeUnique();
	memcpy(data, &timestamp, sizeof(timestamp));
	char* text = (char*)&data[5];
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
	LOG_INF("Battery alert due in %s: %u%%, %u mV", name, percent, mv);
	return true;
}

void BatteryAlert::sent(mesh::RTCClock& rtc)
{
	last_alert_at_ = k_uptime_get();
	alert_sent_ = true;
	if (!store_->saveBatteryAlertTime(rtc.getCurrentTime())) {
		LOG_WRN("Battery alert: cooldown not persisted; retained until reboot");
	}
}
