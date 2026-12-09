/*
 * SPDX-License-Identifier: MIT
 * See PowerPolicy.h.
 */

#include "PowerPolicy.h"

#include <adapters/board/zephyr_poweroff.h>
#include <helpers/ChargeWaitPolicy.h>
#include <helpers/battery_curve.h>
#include <helpers/ui/ui_task.h>
#if IS_ENABLED(CONFIG_ZEPHCORE_BLE_OTA)
#include "ble_ota.h"
#endif

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

LOG_MODULE_REGISTER(zephcore_power_policy, CONFIG_ZEPHCORE_MAIN_LOG_LEVEL);

#if defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && \
	CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS > 0
#define HAS_AUTO_SHUTDOWN 1
#else
#define HAS_AUTO_SHUTDOWN 0
#endif

#define CHECK_INTERVAL_MS  30000   /* one battery reading per 30 s */
#define CONFIRM_COUNT      3       /* 3 x 30 s: a TX sag cannot trigger either */
#define ALERT_REARM_MV     150     /* the alert re-arms this far above its threshold */

/* The power-off waits for the notices to go out, at most this long. */
#define SHUTDOWN_GRACE_MS  8000
#define SHUTDOWN_POLL_MS   100

#if HAS_AUTO_SHUTDOWN
static bool (*s_shutdown_busy)(void);
static int64_t s_shutdown_deadline_ms;

static void shutdown_work_fn(struct k_work *work)
{
	if (s_shutdown_busy && s_shutdown_busy() && k_uptime_get() < s_shutdown_deadline_ms) {
		k_work_reschedule(k_work_delayable_from_work(work), K_MSEC(SHUTDOWN_POLL_MS));
		return;
	}
	zephcore_power_off();
}
static K_WORK_DELAYABLE_DEFINE(s_shutdown_work, shutdown_work_fn);
#endif

void PowerPolicy::tick()
{
	if (_shutting_down) {
		return;  /* committed; the grace work powers off */
	}
	uint32_t now = k_uptime_get_32();

	if (_checked && (now - _next_check_ms) < CHECK_INTERVAL_MS) {
		return;
	}
	_checked = true;
	_next_check_ms = now;

	uint16_t mv = _board->getBattMilliVolts();

	if (mv < NO_CELL_MV) {
		/* No battery (or no battery ADC): nothing to protect, nothing to say. */
		_alert_low = 0;
		_shutdown_low = 0;
		_charge_wait_count = 0;
		return;
	}
	bool on_battery = !_board->isExternalPowered();

	checkAlert(mv, on_battery);
	checkShutdown(mv, on_battery);
	if (!_shutting_down) {
		checkChargeWait(mv, on_battery);
	}
}

uint16_t PowerPolicy::alertThresholdMv() const
{
	uint16_t pref = _prefs->v_battery_alert_mv;

	if (pref != 0xFFFF) {
		return pref;
	}
	uint16_t cutoff = HAS_AUTO_SHUTDOWN ? _prefs->auto_shutdown_mv : 0;

	return cutoff ? (uint16_t)(cutoff + 200) : 3500;
}

void PowerPolicy::checkAlert(uint16_t mv, bool on_battery)
{
	uint16_t thresh = alertThresholdMv();

	if (thresh == 0 || !_hooks.alert_enabled || !_hooks.alert_enabled()) {
		return;
	}
	if (!on_battery || mv >= thresh + ALERT_REARM_MV) {
		rearmAlert();  /* charging or recovered: ready for the next discharge */
		return;
	}
	if (mv >= thresh) {
		_alert_low = 0;
		return;
	}
	if (_alert_latched || ++_alert_low < CONFIRM_COUNT) {
		return;
	}
	_alert_latched = true;
	if (_hooks.battery_alert) {
		_hooks.battery_alert(mv, thresh);
	}
}

void PowerPolicy::checkShutdown(uint16_t mv, bool on_battery)
{
#if HAS_AUTO_SHUTDOWN
#if IS_ENABLED(CONFIG_ZEPHCORE_BLE_OTA)
	/* An open OTA window owns the battery decision until it closes: the
	 * upload's current draw is not a reason to cut the node mid-update. */
	if (ble_ota_is_active()) {
		_shutdown_low = 0;
		return;
	}
#endif
	uint16_t cutoff = _prefs->auto_shutdown_mv;

	if (cutoff == 0 || mv >= cutoff) {
		_shutdown_low = 0;
		return;
	}
	/* The reading is the cell, not the supply: never cut a node on a bench
	 * cable or a charger. */
	if (!on_battery) {
		LOG_INF("auto-shutdown: %u mV below %u mV but externally powered", mv, cutoff);
		_shutdown_low = 0;
		return;
	}
	LOG_WRN("auto-shutdown: battery %u mV < %u mV (%u/%u)", mv, cutoff,
		_shutdown_low + 1, CONFIRM_COUNT);
	if (++_shutdown_low < CONFIRM_COUNT) {
		return;
	}

	LOG_WRN("auto-shutdown: confirmed, powering off");
	_shutting_down = true;
	bool grace = _hooks.notify_shutdown && _hooks.notify_shutdown(mv);

	if (!grace) {
		/* Nobody heard it live: the next boot reports it. */
		zephcore_shutdown_reason_save(ZC_SHUTDOWN_LOW_VOLTAGE);
	}
#ifdef CONFIG_POWEROFF
	if (grace) {
		ui_show_low_battery(false);  /* draw only: the main loop must deliver */
		s_shutdown_busy = _hooks.shutdown_busy;
		s_shutdown_deadline_ms = k_uptime_get() + SHUTDOWN_GRACE_MS;
		k_work_schedule(&s_shutdown_work, K_NO_WAIT);
		return;
	}
	ui_show_low_battery(true);
	zephcore_power_off();
#else
	ui_show_low_battery(true);
	LOG_WRN("auto-shutdown: CONFIG_POWEROFF not enabled, cannot power off");
#endif
#else
	ARG_UNUSED(mv);
	ARG_UNUSED(on_battery);
#endif
}

/* Starts on battery after three readings under the threshold; ends after
 * three readings CHARGE_WAIT_RESUME_PCT points above the threshold's charge,
 * on battery or on a charger. */
void PowerPolicy::checkChargeWait(uint16_t mv, bool on_battery)
{
#if ZC_HAS_CHARGE_WAIT
	if (!_prefs->chargewait_on || !_hooks.charge_wait) {
		_charge_wait_count = 0;
		return;
	}
	const uint16_t thresh = _prefs->chargewait_mv;
	bool crossed;

	if (_prefs->chargewait_active) {
		const uint8_t resume = mesh::chargeWaitResumePct(
			battery_curve_lookup(&battery_curve_default, thresh));
		crossed = battery_curve_lookup(&battery_curve_default, mv) >= resume;
	} else {
		crossed = on_battery && mv < thresh;
	}
	if (!crossed) {
		_charge_wait_count = 0;
		return;
	}
	if (++_charge_wait_count < CONFIRM_COUNT) {
		return;
	}
	_charge_wait_count = 0;
	const bool enter = !_prefs->chargewait_active;

	LOG_WRN("chargewait: %s at %u mV (threshold %u mV)", enter ? "start" : "end", mv, thresh);
	_hooks.charge_wait(enter);
#else
	ARG_UNUSED(mv);
	ARG_UNUSED(on_battery);
#endif
}

#if ZC_HAS_CHARGE_WAIT || HAS_AUTO_SHUTDOWN
/* True if only whitespace is left. */
static bool cw_rest_blank(const char *p)
{
	while (*p == ' ' || *p == '\r' || *p == '\n' || *p == '\t') {
		p++;
	}
	return *p == '\0';
}

static bool cw_arg_is(const char *arg, const char *word)
{
	const size_t n = strlen(word);

	return strncmp(arg, word, n) == 0 && cw_rest_blank(arg + n);
}
#endif

/* `chargewait [on|off]`, `get|set chargewait.threshold <mV>`; while the wait is on,
 * refuses the settings it parks. */
bool PowerPolicy::handleChargeWaitCommand(const char *line, char *reply, size_t cap)
{
#if ZC_HAS_CHARGE_WAIT
	if (_prefs->chargewait_active && mesh::chargeWaitParksCommand(line)) {
		snprintf(reply, cap, "Error: chargewait active");
		return true;
	}
	if (cw_arg_is(line, "chargewait")) {
		char state[48];

		mesh::chargeWaitStatus(state, sizeof(state), *_prefs, mesh::chargeWaitResumePct(
			battery_curve_lookup(&battery_curve_default, _prefs->chargewait_mv)));
		snprintf(reply, cap, "chargewait: %s", state);
		return true;
	}
	if (strcmp(line, "get chargewait.threshold") == 0) {
		snprintf(reply, cap, "chargewait.threshold: %u mV", _prefs->chargewait_mv);
		return true;
	}
	if (strncmp(line, "chargewait ", 11) == 0) {
		const char *arg = line + 11;
		bool on;

		if (cw_arg_is(arg, "on")) {
			on = true;
		} else if (cw_arg_is(arg, "off")) {
			on = false;
		} else {
			snprintf(reply, cap, "ERROR: on or off");
			return true;
		}
		_charge_wait_count = 0;
		if (!on && _prefs->chargewait_active && _hooks.charge_wait) {
			_hooks.charge_wait(false);  /* put everything back now */
		}
		_prefs->chargewait_on = on ? 1 : 0;
		if (_hooks.prefs_dirty) {
			_hooks.prefs_dirty();
		}
		snprintf(reply, cap, "OK - chargewait %s", on ? "on" : "off");
		return true;
	}
	if (strncmp(line, "set chargewait.threshold ", 25) == 0) {
		const char *arg = line + 25;
		char *end = NULL;
		long v = strtol(arg, &end, 10);

		if (arg[0] < '0' || arg[0] > '9' || !cw_rest_blank(end) ||
		    v < AUTO_SHUTDOWN_MIN_MV || v > 4200) {
			snprintf(reply, cap, "ERROR: %u-4200 mV", AUTO_SHUTDOWN_MIN_MV);
			return true;
		}
		_prefs->chargewait_mv = (uint16_t)v;
		_charge_wait_count = 0;
		if (_hooks.prefs_dirty) {
			_hooks.prefs_dirty();
		}
		snprintf(reply, cap, "OK - chargewait.threshold %ld mV", v);
		return true;
	}
#else
	ARG_UNUSED(line);
	ARG_UNUSED(reply);
	ARG_UNUSED(cap);
#endif
	return false;
}

bool PowerPolicy::handleCommand(const char *line, char *reply, size_t cap)
{
	if (handleChargeWaitCommand(line, reply, cap)) {
		return true;
	}
#if HAS_AUTO_SHUTDOWN
#if !defined(CONFIG_ZEPHCORE_ROLE_COMPANION)
	/* The server roles' `Отключение!` notice in alerts.group (the companion has
	 * its own `autoshutdown.emergency` over the same pref). */
	if (cw_arg_is(line, "shutdown.alert")) {
		snprintf(reply, cap, "shutdown.alert: %s",
			 _prefs->auto_shutdown_emergency ? "on" : "off");
		return true;
	}
	if (strncmp(line, "shutdown.alert ", 15) == 0) {
		const char *arg = line + 15;

		if (cw_arg_is(arg, "on")) {
			_prefs->auto_shutdown_emergency = 1;
		} else if (cw_arg_is(arg, "off")) {
			_prefs->auto_shutdown_emergency = 0;
		} else {
			snprintf(reply, cap, "ERROR: on or off");
			return true;
		}
		if (_hooks.prefs_dirty) {
			_hooks.prefs_dirty();
		}
		snprintf(reply, cap, "OK - shutdown.alert %s",
			 _prefs->auto_shutdown_emergency ? "on" : "off");
		return true;
	}
#endif
	if (cw_arg_is(line, "autoshutdown")) {
		if (_prefs->auto_shutdown_mv == 0) {
			snprintf(reply, cap, "autoshutdown: off (%u mV)", _prefs->auto_shutdown_threshold_mv);
		} else {
			snprintf(reply, cap, "autoshutdown: on, %u mV", _prefs->auto_shutdown_mv);
		}
		return true;
	}
	if (strncmp(line, "autoshutdown ", 13) == 0) {
		const char *arg = line + 13;
		bool on;

		if (cw_arg_is(arg, "on")) {
			on = true;
		} else if (cw_arg_is(arg, "off")) {
			on = false;
		} else {
			snprintf(reply, cap, "ERROR: on or off");
			return true;
		}
		_prefs->auto_shutdown_mv = on ? _prefs->auto_shutdown_threshold_mv : 0;
		_prefs->auto_shutdown_set = 1;
		if (_hooks.prefs_dirty) {
			_hooks.prefs_dirty();
		}
		_shutdown_low = 0;
		if (on) {
			snprintf(reply, cap, "OK - autoshutdown on, %u mV", _prefs->auto_shutdown_mv);
		} else {
			snprintf(reply, cap, "OK - autoshutdown off");
		}
		return true;
	}
	if (strcmp(line, "get autoshutdown.threshold") == 0) {
		snprintf(reply, cap, "autoshutdown.threshold: %u mV", _prefs->auto_shutdown_threshold_mv);
		return true;
	}
	if (strncmp(line, "set autoshutdown.threshold ", 27) == 0) {
		const char *arg = line + 27;
		char *end = NULL;
		long v = strtol(arg, &end, 10);

		if (arg[0] < '0' || arg[0] > '9' || !cw_rest_blank(end) ||
		    v < AUTO_SHUTDOWN_FLOOR_MV || v > 4200) {
			snprintf(reply, cap, "ERROR: %u-4200 mV", AUTO_SHUTDOWN_FLOOR_MV);
			return true;
		}
		_prefs->auto_shutdown_threshold_mv = (uint16_t)v;
		if (_prefs->auto_shutdown_mv != 0) {
			_prefs->auto_shutdown_mv = (uint16_t)v;  /* on: applies now */
		}
		_prefs->auto_shutdown_set = 1;
		if (_hooks.prefs_dirty) {
			_hooks.prefs_dirty();
		}
		_shutdown_low = 0;
		snprintf(reply, cap, "OK - autoshutdown.threshold %ld mV", v);
		return true;
	}
#else
	ARG_UNUSED(line);
	ARG_UNUSED(reply);
	ARG_UNUSED(cap);
#endif
	return false;
}
