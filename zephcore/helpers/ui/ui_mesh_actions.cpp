/*
 * SPDX-License-Identifier: MIT
 * ZephCore UI ↔ Mesh Action Helpers
 *
 * Deferred UI button actions and periodic housekeeping display refresh.
 * Extracted from main_companion.cpp.
 *
 * This is a .cpp file because it accesses C++ mesh objects (CompanionMesh,
 * ZephyrDataStore, LoRaRadio, ZephyrBoard, ZephyrRTCClock).
 * The extern "C" wrappers are called from ui_task.c (C code).
 */

#include <zephyr/kernel.h>

#include <helpers/battery_curve.h>
#include <helpers/buzzer_gate.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/sys/reboot.h>
#include <errno.h>
#include <string.h>
#if IS_ENABLED(CONFIG_ZEPHCORE_BLE_OTA)
#include "ble_ota.h"
#endif

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(zephcore_ui_actions, CONFIG_ZEPHCORE_UI_ACTIONS_LOG_LEVEL);

#include <app/CompanionMesh.h>
#include <ZephyrDataStore.h>
#include <adapters/radio/LoRaRadio.h>
#include <adapters/board/ZephyrBoard.h>
#include <adapters/board/zephyr_poweroff.h>
#include <adapters/clock/ZephyrRTCClock.h>
#include <ZephyrBLE.h>
#include <ZephyrSensorManager.h>
#include "ui_task.h"
#include "display.h"
#include "buzzer.h"
#include <joystick_ui_hooks.h>
#include "ui_mesh_actions.h"
#include <helpers/led_gate.h>
#include <helpers/tz_offset.h>
#include "ui_radio_state.h"
#include "ui_timezone.h"
#include "alarm.h"
#include "new_year.h"

/* UI action bit flags — set from input thread, consumed by mesh event loop */
#define UI_ACTION_FLOOD_ADVERT      BIT(0)
#define UI_ACTION_GPS_TOGGLE        BIT(1)
#define UI_ACTION_BUZZER_TOGGLE     BIT(2)
#define UI_ACTION_ZEROHOP_ADVERT    BIT(3)
#define UI_ACTION_OFFGRID_TOGGLE    BIT(4)
#define UI_ACTION_LEDS_TOGGLE       BIT(5)
#define UI_ACTION_BLE_TOGGLE        BIT(6)
#define UI_ACTION_BRIGHTNESS_SAVE   BIT(7)
#define UI_ACTION_SAVE_RESTART      BIT(8)
#define UI_ACTION_WAKE_ON_MSG_SAVE  BIT(9)
#define UI_ACTION_SCREEN_OFF_SAVE   BIT(10)
#define UI_ACTION_PATH_HASH_MODE_SAVE BIT(11)
#define UI_ACTION_GPS_DUTY_SAVE     BIT(12)
#define UI_ACTION_DISPLAY_ROTATE_SAVE BIT(13)
#define UI_ACTION_INPUT_ROTATE_SAVE BIT(14)
#define UI_ACTION_SOS               BIT(15) /* ZEPHCORE: safety actions */
#define UI_ACTION_TRACKING_TOGGLE   BIT(16)
#define UI_ACTION_FALL_ACK          BIT(17)
#define UI_ACTION_WIFI_RESTART      BIT(18)
#define UI_ACTION_SOS_CANCEL        BIT(19)
#define UI_ACTION_HOME_SAVE         BIT(20) /* ZEPHCORE: GPS HOME */
#define UI_ACTION_NAV_TOGGLE        BIT(21)
#define UI_ACTION_WP_CYCLE           BIT(22)
#define UI_ACTION_QUICK_REPLY       BIT(23) /* ZEPHCORE: quick replies */
#define UI_ACTION_BL_TIMEOUT_TOGGLE BIT(24) /* ZEPHCORE: backlight window */

extern "C" void companion_sos_request_from_ui(void);
extern "C" bool companion_sos_cancel_take(void);
extern "C" void companion_sos_cancel_from_ui(void);
extern "C" void companion_fall_alarm_acknowledge_from_ui(void);
extern "C" void companion_tracking_toggle_from_ui(void);
extern "C" void companion_geo_toggle_from_ui(void);
extern "C" void companion_geo_save_from_ui(void);
extern "C" bool companion_tracking_gps_control_allowed(void);
extern "C" void companion_home_save_from_ui(void);
extern "C" void companion_nav_toggle_from_ui(void);
extern "C" void companion_wp_cycle_from_ui(int steps);
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
extern "C" void companion_quick_reply_send_from_ui(int slot, const char *chat_name,
						   bool is_group);
#endif
#define UI_ACTION_BLE_OTA_OPEN      BIT(25)
#define UI_ACTION_BL_WINDOW_STEP    BIT(26) /* ZEPHCORE: clock settings */
#define UI_ACTION_CHARGE_STEP       BIT(27)
#define UI_ACTION_CLOCK_FORMAT      BIT(28)
#define UI_ACTION_DATE_FORMAT       BIT(29)
#define UI_ACTION_FACE_TIMEOUT_STEP BIT(30)
#define UI_ACTION_GEO_TOGGLE        BIT(31) /* ZEPHCORE: the GEO page */

/* Module-local pointers, set by init */
static CompanionMesh *s_mesh;
static ZephyrDataStore *s_data_store;
static mesh::LoRaRadio *s_lora_radio;
static mesh::ZephyrBoard *s_board;
static mesh::ZephyrRTCClock *s_rtc_clock;
static struct k_event *s_mesh_events;
static uint32_t s_mesh_event_ui_action;

/* Atomic UI action flags — set from input thread, consumed in mesh event loop */
static atomic_t pending_ui_actions;
#ifdef CONFIG_ZEPHCORE_UI_VOICE_CLOCK
/* pending_ui_actions has no bit left. */
static atomic_t pending_say_time;
/* 0: none, else 1 + enum buzzer_toggle * 2 + on. */
static atomic_t pending_say_toggle;
#endif
/* BIT(enum mesh_setting): pending_ui_actions has no bit left. */
static atomic_t pending_settings;
/* BIT(alarm * MESH_ALARM_FIELDS + field). */
static atomic_t pending_alarm;
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
/* The GEO page's centre save: pending_ui_actions has no bit left. */
static atomic_t pending_geo_save;
/* Waypoint steps since the mesh thread last took them (encoder detents add up). */
static atomic_t pending_wp_steps;
#endif

/* Pending state for toggle actions (pass the value to mesh thread).
 * Written before atomic_or on pending_ui_actions, read after atomic_clear,
 * so the atomic provides ordering. Using atomic_t for portability. */
static atomic_t pending_gps_enabled;
static atomic_t pending_buzzer_mode;
static atomic_t pending_leds_disabled;
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
static atomic_t pending_offgrid_enabled;
static atomic_t pending_ble_disabled;
#endif
#if defined(CONFIG_ZEPHCORE_COMPANION_WIFI)
static atomic_t pending_wifi_enabled;
#endif
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
/* Settings only a screen changes (the joystick UI's menus). */
static atomic_t pending_brightness;
static atomic_t pending_wake_on_msg;
static atomic_t pending_screen_off_secs;
static atomic_t pending_path_hash_mode;
static atomic_t pending_gps_duty_sec;
static atomic_t pending_display_rotate;
static atomic_t pending_input_rotate;
static atomic_t pending_qr_slot;
static atomic_t pending_qr_group;
/* Written before atomic_or on pending_ui_actions like the rest. */
static char pending_qr_chat[32];
#endif

extern "C" void ui_mesh_actions_init(struct k_event *mesh_events,
				     uint32_t mesh_event_ui_action,
				     void *companion_mesh, void *data_store,
				     void *lora_radio, void *zephyr_board,
				     void *rtc_clock)
{
	s_mesh_events = mesh_events;
	s_mesh_event_ui_action = mesh_event_ui_action;
	s_mesh = static_cast<CompanionMesh *>(companion_mesh);
	s_data_store = static_cast<ZephyrDataStore *>(data_store);
	s_lora_radio = static_cast<mesh::LoRaRadio *>(lora_radio);
	s_board = static_cast<mesh::ZephyrBoard *>(zephyr_board);
	s_rtc_clock = static_cast<mesh::ZephyrRTCClock *>(rtc_clock);
}

/* ========== Button action wrappers (called from input thread) ========== */

extern "C" void mesh_send_flood_advert(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_FLOOD_ADVERT);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_send_zerohop_advert(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_ZEROHOP_ADVERT);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_send_sos(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_SOS);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

#ifdef CONFIG_ZEPHCORE_UI_VOICE_CLOCK
extern "C" void mesh_say_time(void)
{
	atomic_set(&pending_say_time, 1);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_say_toggle(int what, bool on)
{
	atomic_set(&pending_say_toggle, 1 + what * 2 + (on ? 1 : 0));
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_charger_changed(void)
{
	if (s_mesh_events) { /* else still booting */
		k_event_post(s_mesh_events, s_mesh_event_ui_action);
	}
}

/* The cell's voltage drops for a moment after a charge. */
#define CHARGE_SETTLE_MS 3000

static atomic_t pending_say_charge;

static void charge_settled(struct k_work *work)
{
	ARG_UNUSED(work);
	atomic_set(&pending_say_charge, 1);
	mesh_charger_changed();
}
static K_WORK_DELAYABLE_DEFINE(charge_settle_work, charge_settled);

static void say_charge(void)
{
	s_board->dropBattReading();
	const uint16_t mv = s_board->getBattMilliVolts();

	if (mv != 0) {
		buzzer_say_charge(battery_curve_lookup(&battery_curve_default, mv));
	}
}

/* External power appeared: the charge at once; it went: once settled. The
 * state at boot is no change. */
static void say_charge_on_power_change(void)
{
	static int last = -1;
	const int now = ui_external_power_present();
	const bool changed = last >= 0 && now != last;

	last = now;
	if (changed && now) {
		k_work_cancel_delayable(&charge_settle_work);
		say_charge();
	} else if (changed) {
		k_work_reschedule(&charge_settle_work, K_MSEC(CHARGE_SETTLE_MS));
	}
	if (atomic_clear(&pending_say_charge) && !now) {
		say_charge();
	}
}

static void say_time(void)
{
	uint32_t utc = s_rtc_clock->getCurrentTime();

	/* 2025-01-01: the clock is not set, as on the watch face. */
	if (utc < 1735689600U) {
		buzzer_say_time(-1);
		return;
	}
	int64_t local = (int64_t)utc + tz_offset_minutes(s_mesh->prefs.tz_offset) * 60;

	buzzer_say_time((int)(local / 60 % (24 * 60)));
}
#endif

extern "C" bool mesh_sos_cancel_if_active(void)
{
	/* Take the pending flag with the cancel: the next press must arm the
	 * launch pair again instead of reading as another cancel. */
	if (!companion_sos_cancel_take()) {
		return false;
	}
	atomic_or(&pending_ui_actions, UI_ACTION_SOS_CANCEL);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
	return true;
}

extern "C" void mesh_fall_alarm_acknowledge(void)
{
	if (!s_mesh_events) {
		return;
	}
	atomic_or(&pending_ui_actions, UI_ACTION_FALL_ACK);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_tracking_toggle(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_TRACKING_TOGGLE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
/* The GEO page and the NAV waypoints: screen-only actions. */
extern "C" void mesh_geo_toggle(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_GEO_TOGGLE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_geo_save_request(void)
{
	atomic_set(&pending_geo_save, 1);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
/* The NAV page's save and GO!. */
extern "C" void mesh_home_save_request(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_HOME_SAVE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_nav_toggle(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_NAV_TOGGLE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
extern "C" void mesh_wp_step(int dir)
{
	atomic_add(&pending_wp_steps, dir);
	atomic_or(&pending_ui_actions, UI_ACTION_WP_CYCLE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_wp_cycle(void)
{
	mesh_wp_step(1);
}
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
extern "C" const char *mesh_quick_reply_text(int slot)
{
	if (s_mesh == NULL || slot < 0 || slot >= QUICK_REPLY_SLOTS) {
		return "";
	}
	return s_mesh->prefs.quick_reply[slot];
}

extern "C" void mesh_quick_reply_send(int slot, const char *chat_name,
				      bool is_group)
{
	if (s_mesh == NULL || slot < 0 || slot >= QUICK_REPLY_SLOTS ||
	    chat_name == NULL || chat_name[0] == '\0') {
		return;
	}
	size_t n = strlen(chat_name);

	if (n >= sizeof(pending_qr_chat)) {
		n = sizeof(pending_qr_chat) - 1;
	}
	memcpy(pending_qr_chat, chat_name, n);
	pending_qr_chat[n] = '\0';
	atomic_set(&pending_qr_slot, slot);
	atomic_set(&pending_qr_group, is_group ? 1 : 0);
	atomic_or(&pending_ui_actions, UI_ACTION_QUICK_REPLY);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}
#endif /* CONFIG_ZEPHCORE_UI_DISPLAY */

extern "C" void mesh_gps_set_enabled(bool enable)
{
	if (!s_mesh_events || !companion_tracking_gps_control_allowed()) {
		return;
	}
	/* Applied on the mesh thread with the prefs write: the GPS state
	 * machine runs on the main thread only (ZephyrGPSManager.h). */
	atomic_set(&pending_gps_enabled, enable ? 1 : 0);
	atomic_or(&pending_ui_actions, UI_ACTION_GPS_TOGGLE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
/* The BLE page's toggle. */
extern "C" void mesh_ble_set_enabled(bool enable)
{
	/* Bluetooth host calls run on the mesh thread (LLD 11 §21). */
	atomic_set(&pending_ble_disabled, enable ? 0 : 1);
	atomic_or(&pending_ui_actions, UI_ACTION_BLE_TOGGLE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}
#endif

#if defined(CONFIG_ZEPHCORE_COMPANION_WIFI)
extern "C" void mesh_wifi_set_enabled_and_restart(bool enable)
{
	atomic_set(&pending_wifi_enabled, enable ? 1 : 0);
	atomic_or(&pending_ui_actions, UI_ACTION_WIFI_RESTART);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
extern "C" void mesh_save_brightness(uint8_t brightness)
{
	atomic_set(&pending_brightness, (atomic_val_t)brightness);
	atomic_or(&pending_ui_actions, UI_ACTION_BRIGHTNESS_SAVE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_save_and_restart(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_SAVE_RESTART);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_set_wake_on_msg(bool enabled)
{
	atomic_set(&pending_wake_on_msg, enabled ? 1 : 0);
	atomic_or(&pending_ui_actions, UI_ACTION_WAKE_ON_MSG_SAVE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_save_screen_off_secs(uint16_t secs)
{
	atomic_set(&pending_screen_off_secs, (atomic_val_t)secs);
	atomic_or(&pending_ui_actions, UI_ACTION_SCREEN_OFF_SAVE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}
#endif

#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
extern "C" void mesh_bl_timeout_toggle(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_BL_TIMEOUT_TOGGLE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_bl_window_step(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_BL_WINDOW_STEP);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_charge_light_step(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_CHARGE_STEP);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_clock_format_toggle(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_CLOCK_FORMAT);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_date_format_toggle(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_DATE_FORMAT);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_clock_face_timeout_step(void)
{
	atomic_or(&pending_ui_actions, UI_ACTION_FACE_TIMEOUT_STEP);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_setting_step(enum mesh_setting setting)
{
	atomic_or(&pending_settings, BIT(setting));
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_alarm_step(uint8_t idx, enum mesh_alarm_field field)
{
	if (idx < ALARM_COUNT && field < MESH_ALARM_FIELDS) {
		atomic_or(&pending_alarm, BIT(idx * MESH_ALARM_FIELDS + field));
		k_event_post(s_mesh_events, s_mesh_event_ui_action);
	}
}
#else
extern "C" void mesh_setting_step(enum mesh_setting setting) { ARG_UNUSED(setting); }
extern "C" void mesh_alarm_step(uint8_t idx, enum mesh_alarm_field field)
{
	ARG_UNUSED(idx);
	ARG_UNUSED(field);
}
extern "C" void mesh_bl_timeout_toggle(void) {}
extern "C" void mesh_bl_window_step(void) {}
extern "C" void mesh_charge_light_step(void) {}
extern "C" void mesh_clock_format_toggle(void) {}
extern "C" void mesh_date_format_toggle(void) {}
extern "C" void mesh_clock_face_timeout_step(void) {}
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
extern "C" void mesh_save_display_rotate(bool rotated)
{
	atomic_set(&pending_display_rotate, rotated ? 1 : 0);
	atomic_or(&pending_ui_actions, UI_ACTION_DISPLAY_ROTATE_SAVE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_save_input_rotate(bool rotated)
{
	atomic_set(&pending_input_rotate, rotated ? 1 : 0);
	atomic_or(&pending_ui_actions, UI_ACTION_INPUT_ROTATE_SAVE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_save_path_hash_mode(uint8_t mode)
{
	atomic_set(&pending_path_hash_mode, (atomic_val_t)mode);
	atomic_or(&pending_ui_actions, UI_ACTION_PATH_HASH_MODE_SAVE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_save_gps_duty_sec(uint32_t sec)
{
	if (!companion_tracking_gps_control_allowed()) {
		return;
	}
	/* Applied on the mesh thread, as mesh_gps_set_enabled. */
	atomic_set(&pending_gps_duty_sec, (atomic_val_t)sec);
	atomic_or(&pending_ui_actions, UI_ACTION_GPS_DUTY_SAVE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}
#endif

extern "C" void mesh_set_buzzer_mode(uint8_t mode)
{
	/* Defer the flash write (savePrefs) to mesh thread */
	atomic_set(&pending_buzzer_mode, (atomic_val_t)mode);
	atomic_or(&pending_ui_actions, UI_ACTION_BUZZER_TOGGLE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" bool mesh_offgrid_available(void)
{
	return s_mesh && mesh::nearestOffgridFreqKhz(s_mesh->prefs.freq) != 0;
}

extern "C" bool mesh_sun_notice_enabled(void)
{
	return s_mesh && s_mesh->prefs.sun_notice;
}

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
/* The OFFGRID page's toggle. */
extern "C" void mesh_set_offgrid_mode(bool enable)
{
	/* Defer the retune and the flash write to mesh thread */
	atomic_set(&pending_offgrid_enabled, enable ? 1 : 0);
	atomic_or(&pending_ui_actions, UI_ACTION_OFFGRID_TOGGLE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}
#endif

extern "C" void mesh_set_leds_disabled(bool disabled)
{
	/* Defer the flash write (savePrefs) to mesh thread */
	atomic_set(&pending_leds_disabled, disabled ? 1 : 0);
	atomic_or(&pending_ui_actions, UI_ACTION_LEDS_TOGGLE);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}

extern "C" void mesh_reboot_to_dfu(void)
{
#if UI_UPDATE_DFU
	s_board->rebootToBootloader();
#endif
}

extern "C" void mesh_reboot_to_ota_dfu(void)
{
	char reply[64];
	if (!s_board->startOTAUpdate(nullptr, reply)) {
		LOG_WRN("%s", reply);
	}
}

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
extern "C" void mesh_ble_ota_open(void)
{
	/* Opened on the mesh thread (LLD 11 §21); the UIs poll
	 * mesh_ble_ota_remaining_s() for the result. */
	atomic_or(&pending_ui_actions, UI_ACTION_BLE_OTA_OPEN);
	k_event_post(s_mesh_events, s_mesh_event_ui_action);
}
#endif

extern "C" uint32_t mesh_ble_ota_remaining_s(void)
{
#if IS_ENABLED(CONFIG_ZEPHCORE_BLE_OTA)
	return ble_ota_remaining_s();
#else
	return 0;
#endif
}

/* ========== Deferred action processing (runs on mesh thread) ========== */

#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
/* One CLI line on the mesh thread: the command's own checks, apply and save. */
static void settings_cli(const char *line)
{
	char reply[COMPANION_CLI_PREFIX_ROOM + COMPANION_CLI_REPLY_SIZE];

	s_mesh->handleCommand(line, 0, reply);
	LOG_INF("%s -> %s (button)", line, reply);
}

static void settings_hhmm(char *buf, size_t n, const char *key, uint16_t minutes)
{
	snprintf(buf, n, "set %s %u:%02u", key, (unsigned)(minutes / 60U), (unsigned)(minutes % 60U));
}

#if UI_ALARMS
/* The alarm rows' steps, through the CLI like the settings above. */
static void alarms_apply(uint32_t steps)
{
	const NodePrefs &p = s_mesh->prefs;
	char line[64];

	for (int i = 0; i < ALARM_COUNT; i++) {
		uint32_t f = steps >> (i * MESH_ALARM_FIELDS);
		unsigned h = p.alarm_min[i] / 60U, m = p.alarm_min[i] % 60U;

		if (f & BIT(MESH_ALARM_ON)) {
			bool on = !(p.alarm_on & (1U << i));

			snprintf(line, sizeof(line), "alarm %d %s", i + 1, on ? "on" : "off");
			settings_cli(line);
			buzzer_play(on ? MELODY_TOGGLE_ON : MELODY_TOGGLE_OFF);
		}
		if (f & BIT(MESH_ALARM_HOUR)) {
			snprintf(line, sizeof(line), "set alarm.%d %u:%02u", i + 1, (h + 1U) % 24U, m);
			settings_cli(line);
		}
		if (f & BIT(MESH_ALARM_MINUTE)) {
			h = p.alarm_min[i] / 60U;
			snprintf(line, sizeof(line), "set alarm.%d %u:%02u", i + 1, h, (m - m % 5U + 5U) % 60U);
			settings_cli(line);
		}
		if (f & BIT(MESH_ALARM_DAYS)) {
			char days[24];

			alarm_days_format(alarm_days_next(p.alarm_days[i]), days, sizeof(days));
			snprintf(line, sizeof(line), "set alarm.%d.days %s", i + 1, days);
			settings_cli(line);
		}
		if (f & BIT(MESH_ALARM_TUNE)) {
			unsigned t = (p.alarm_tune[i] + 1U) % ALARM_TUNES;

			snprintf(line, sizeof(line), "set alarm.%d.melody %u", i + 1, t + 1U);
			settings_cli(line);
			alarm_preview((uint8_t)t);
		}
	}
	ui_request_render();
}
#endif

/* A menu toggle's confirm: the on or off ending, without a count. */
static void settings_toggle_sound(bool on)
{
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
	buzzer_play(on ? MELODY_TOGGLE_ON : MELODY_TOGGLE_OFF);
#else
	ARG_UNUSED(on);
#endif
}

static void settings_apply(uint32_t settings)
{
	NodePrefs &p = s_mesh->prefs;
	char line[48];

	if (settings & BIT(MESH_SETTING_TZ)) {
		int m = tz_offset_minutes(p.tz_offset);
		int h = (m >= 0 ? m / 60 : -((-m + 59) / 60)) + 1;

		snprintf(line, sizeof(line), "set tz.offset %d", h > TZ_OFFSET_MAX ? TZ_OFFSET_MIN : h);
		settings_cli(line);
	}
	if (settings & BIT(MESH_SETTING_NIGHT)) {
		bool on = p.night_mode == 0;

#ifdef CONFIG_ZEPHCORE_UI_BUZZER
		/* The confirm, before the night silences it. */
		buzzer_play(on ? MELODY_TOGGLE_ON : MELODY_TOGGLE_OFF);
#endif
		if (on && p.night_start_min == p.night_end_min) {
			settings_cli("set night.start 23:00");
			settings_cli("set night.end 8:00");
		}
		settings_cli(on ? "nightmode on" : "nightmode off");
	}
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	if (settings & BIT(MESH_SETTING_NIGHT_LEVEL)) {
		NodePrefs next = p;

		snprintf(line, sizeof(line), "set bl.night %u", (unsigned)stepNightLevel(next));
		settings_cli(line);
	}
#endif
	if (settings & (BIT(MESH_SETTING_NIGHT_FROM) | BIT(MESH_SETTING_NIGHT_TO))) {
		if (p.night_start_min == p.night_end_min) {
			/* No night yet: 23:00 to 8:00 to start from. */
			settings_cli("set night.start 23:00");
			settings_cli("set night.end 8:00");
		} else if (settings & BIT(MESH_SETTING_NIGHT_FROM)) {
			settings_hhmm(line, sizeof(line), "night.start", (uint16_t)((p.night_start_min + 30U) % 1440U));
			settings_cli(line);
		} else {
			settings_hhmm(line, sizeof(line), "night.end", (uint16_t)((p.night_end_min + 30U) % 1440U));
			settings_cli(line);
		}
	}
	if (settings & BIT(MESH_SETTING_FALL)) {
		settings_cli(p.fall_enabled ? "fall off" : "fall on");
		settings_toggle_sound(s_mesh->prefs.fall_enabled != 0);
	}
	if (settings & BIT(MESH_SETTING_FALL_SENS)) {
		snprintf(line, sizeof(line), "set fall.sens %u", (unsigned)(p.fall_sensitivity % 5U + 1U));
		settings_cli(line);
	}
	if (settings & BIT(MESH_SETTING_FLASH)) {
		if (p.leds_disabled || p.leds_radio_mode == LEDS_RADIO_OFF) {
			settings_cli("leds on");
			settings_cli("set leds.radio tx");
		} else {
			settings_cli(p.leds_radio_mode == LEDS_RADIO_TX ? "set leds.radio rx" :
				     p.leds_radio_mode == LEDS_RADIO_RX ? "set leds.radio all" :
				     "set leds.radio off");
		}
		ui_set_leds_disabled(p.leds_disabled != 0);
	}
	if (settings & BIT(MESH_SETTING_ROTATE)) {
		settings_cli(p.display_rotate ? "display.rotate off" : "display.rotate on");
		settings_toggle_sound(s_mesh->prefs.display_rotate != 0);
	}
	if (settings & BIT(MESH_SETTING_INPUT)) {
		settings_cli(p.input_rotate ? "input.rotate off" : "input.rotate on");
		settings_toggle_sound(s_mesh->prefs.input_rotate != 0);
	}
#if !MC_DISPLAY_HAS_BACKLIGHT_PWM
	if (settings & BIT(MESH_SETTING_BACKLIGHT)) {
		settings_cli(p.bl_timeout_ms != 0 ? "bl off" : "bl on");
		settings_toggle_sound(s_mesh->prefs.bl_timeout_ms != 0);
	}
#endif
	if (settings & BIT(MESH_SETTING_WRIST)) {
		settings_cli(p.bl_wrist ? "bl.wrist off" : "bl.wrist on");
		settings_toggle_sound(s_mesh->prefs.bl_wrist != 0);
	}
	if (settings & BIT(MESH_SETTING_TAP)) {
		settings_cli(p.bl_tap ? "bl.tap off" : "bl.tap on");
		settings_toggle_sound(s_mesh->prefs.bl_tap != 0);
	}
	if (settings & BIT(MESH_SETTING_STEPS)) {
		settings_cli(p.steps ? "steps off" : "steps on");
		settings_toggle_sound(s_mesh->prefs.steps != 0);
	}
	if (settings & BIT(MESH_SETTING_SUN)) {
		settings_cli(p.sun_notice ? "sunset off" : "sunset on");
		settings_toggle_sound(s_mesh->prefs.sun_notice != 0);
	}
	if (settings & BIT(MESH_SETTING_VOICE)) {
		settings_cli(p.voice ? "voice off" : "voice on");
		settings_toggle_sound(s_mesh->prefs.voice != 0);
	}
	if (settings & BIT(MESH_SETTING_SNOOZE)) {
		snprintf(line, sizeof(line), "set clock.snooze %u", alarm_snooze_next(p.snooze_min));
		settings_cli(line);
	}
#if UI_ALARMS
	if (settings & BIT(MESH_SETTING_CHIME)) {
		settings_cli(p.chime ? "hourbeep off" : "hourbeep on");
		settings_toggle_sound(s_mesh->prefs.chime != 0);
	}
#endif
	ui_request_render();
}
#endif

extern "C" void mesh_handle_ui_actions(void)
{
	uint32_t actions = atomic_clear(&pending_ui_actions);
#ifdef CONFIG_ZEPHCORE_UI_VOICE_CLOCK
	if (atomic_clear(&pending_say_time) && s_mesh) {
		say_time();
	}
	say_charge_on_power_change();
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
	uint32_t settings = atomic_clear(&pending_settings);

	if (s_mesh && settings != 0) {
		settings_apply(settings);
	}
#if UI_ALARMS
	uint32_t alarm_steps = atomic_clear(&pending_alarm);

	if (s_mesh && alarm_steps != 0) {
		alarms_apply(alarm_steps);
	}
#endif
#endif

	if (!s_mesh || actions == 0) {
		return;
	}

	if (actions & (UI_ACTION_FLOOD_ADVERT | UI_ACTION_ZEROHOP_ADVERT)) {
		bool flood = !!(actions & UI_ACTION_FLOOD_ADVERT);
		/* Route through the shared canonical path so flood adverts honor
		 * prefs.path_hash_mode and the default transport scope, matching
		 * the mobile-app CMD_SEND_SELF_ADVERT behavior. */
		if (s_mesh->sendSelfAdvert(flood)) {
			LOG_INF("%s advert sent (button)",
				flood ? "flood" : "zero-hop");
		}
	}

	/* CANCEL runs before SOS: the cancel belongs to the emergency behind
	 * it, while a request queued after it is a new launch that must not
	 * meet the old one still pending. */
	if (actions & UI_ACTION_SOS_CANCEL) {
		companion_sos_cancel_from_ui();
	}
	if (actions & UI_ACTION_SOS) {
		companion_sos_request_from_ui();
	}
	if (actions & UI_ACTION_FALL_ACK) {
		companion_fall_alarm_acknowledge_from_ui();
	}
	if (actions & UI_ACTION_TRACKING_TOGGLE) {
		companion_tracking_toggle_from_ui();
	}
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (actions & UI_ACTION_GEO_TOGGLE) {
		companion_geo_toggle_from_ui();
	}
	if (atomic_clear(&pending_geo_save)) {
		companion_geo_save_from_ui();
	}
#endif
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (actions & UI_ACTION_HOME_SAVE) {
		companion_home_save_from_ui();
	}
	if (actions & UI_ACTION_NAV_TOGGLE) {
		companion_nav_toggle_from_ui();
	}
	if (actions & UI_ACTION_WP_CYCLE) {
		companion_wp_cycle_from_ui((int)atomic_set(&pending_wp_steps, 0));
	}
#endif
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (actions & UI_ACTION_QUICK_REPLY) {
		companion_quick_reply_send_from_ui((int)atomic_get(&pending_qr_slot),
						  pending_qr_chat,
						  atomic_get(&pending_qr_group) != 0);
	}
#endif

	/* Save prefs if any toggle action changed them */
	bool need_save = false;

	if (actions & UI_ACTION_GPS_TOGGLE) {
		bool gps_en = atomic_get(&pending_gps_enabled) != 0;
		gps_enable(gps_en);
		s_mesh->prefs.gps_enabled = gps_en ? 1 : 0;
		s_mesh->vcontactNotify(gps_en ? "🛰️ GPS: вкл" : "🛰️ GPS: выкл");
		LOG_INF("GPS %s (button)", gps_en ? "on" : "off");
		need_save = true;
	}

	if (actions & UI_ACTION_BUZZER_TOGGLE) {
		uint8_t mode = (uint8_t)atomic_get(&pending_buzzer_mode);
		s_mesh->prefs.buzzer_quiet = zephcore_buzzer_prefs_from_mode(mode);
		const char *notice = mode == ZEPHCORE_BUZZER_OFF ? "🔕 Буззер: выкл" :
			mode == ZEPHCORE_BUZZER_VIBRATE ? "📳 Буззер: вибро" :
			mode == ZEPHCORE_BUZZER_SOUND ? "🔊 Буззер: звук" : "🔔 Буззер: вкл";
		s_mesh->vcontactNotify(notice);
		LOG_INF("buzzer mode=%u (button)", mode);
		need_save = true;
	}

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (actions & UI_ACTION_OFFGRID_TOGGLE) {
		bool og = atomic_get(&pending_offgrid_enabled) != 0;
		/* Saves and retunes by itself; the page shows what it ended up as. */
		s_mesh->setOffgridMode(og);
		og = s_mesh->isOffgridActive();
		ui_set_offgrid_mode(og);
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
		buzzer_play(og ? MELODY_OFFGRID_ON : MELODY_OFFGRID_OFF);
#endif
		ui_push_radio_state(*s_lora_radio);
	}
#endif

	if (actions & UI_ACTION_LEDS_TOGGLE) {
		bool ld = atomic_get(&pending_leds_disabled) != 0;
		s_mesh->prefs.leds_disabled = ld ? 1 : 0;
		s_mesh->vcontactNotify(ld ? "💡 LEDs: выкл" : "💡 LEDs: вкл");
		LOG_INF("leds_disabled=%d (button)", ld);
		need_save = true;
	}

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (actions & UI_ACTION_BLE_TOGGLE) {
		bool bd = atomic_get(&pending_ble_disabled) != 0;
#if IS_ENABLED(CONFIG_BT)
		zephcore_ble_set_enabled(!bd);
#endif
		s_mesh->prefs.ble_disabled = bd ? 1 : 0;
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
		buzzer_play(bd ? MELODY_TOGGLE_OFF : MELODY_TOGGLE_ON);
#endif
		LOG_INF("ble_disabled=%d (button)", bd);
		need_save = true;
	}

	if (actions & UI_ACTION_BLE_OTA_OPEN) {
#if IS_ENABLED(CONFIG_ZEPHCORE_BLE_OTA)
		int err = ble_ota_start();

		LOG_INF("BLE OTA window: %s (button)",
			(err == 0 || err == -EALREADY) ? "open" : "failed");
#endif
	}
#endif
#if defined(CONFIG_ZEPHCORE_COMPANION_WIFI)
	if (actions & UI_ACTION_WIFI_RESTART) {
		bool enabled = atomic_get(&pending_wifi_enabled) != 0;
		s_mesh->prefs.wifi_enabled = enabled ? 1 : 0;
		ui_set_wifi_enabled(enabled);
		LOG_INF("wifi_enabled=%d (button, rebooting)", enabled);
		need_save = true;
	}
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (actions & UI_ACTION_BRIGHTNESS_SAVE) {
		uint8_t br = (uint8_t)atomic_get(&pending_brightness);
		s_mesh->prefs.display_brightness = br;
		LOG_INF("display_brightness=%d (button)", br);
		need_save = true;
	}

	if (actions & UI_ACTION_WAKE_ON_MSG_SAVE) {
		s_mesh->prefs.wake_on_msg = atomic_get(&pending_wake_on_msg) ? 1 : 0;
		LOG_INF("wake_on_msg=%d (button)", s_mesh->prefs.wake_on_msg);
		need_save = true;
	}

	if (actions & UI_ACTION_SCREEN_OFF_SAVE) {
		s_mesh->prefs.screen_off_secs = (uint16_t)atomic_get(&pending_screen_off_secs);
		LOG_INF("screen_off_secs=%d (button)", s_mesh->prefs.screen_off_secs);
		need_save = true;
	}

	if (actions & UI_ACTION_DISPLAY_ROTATE_SAVE) {
		s_mesh->prefs.display_rotate = atomic_get(&pending_display_rotate) ? 1 : 0;
		LOG_INF("display_rotate=%d (button)", s_mesh->prefs.display_rotate);
		need_save = true;
	}

	if (actions & UI_ACTION_BL_TIMEOUT_TOGGLE) {
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
		uint32_t ms = stepBacklightLevel(s_mesh->prefs);

		mc_display_set_backlight_pct(s_mesh->prefs.bl_brightness);
#else
		uint32_t ms = stepBacklightTimeout(s_mesh->prefs);
#endif
		mc_display_set_auto_off_ms(ms);
		if (ms > 0) {
			mc_display_on();
		}
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
		buzzer_play(ms > 0 ? MELODY_TOGGLE_ON : MELODY_TOGGLE_OFF);
#endif
		ui_request_render();
		LOG_INF("bl_timeout=%u ms, bl_brightness=%u%% (button)", (unsigned)ms,
			(unsigned)s_mesh->prefs.bl_brightness);
		need_save = true;
	}

	if (actions & UI_ACTION_BL_WINDOW_STEP) {
		uint32_t ms = stepBacklightWindow(s_mesh->prefs);

		if (s_mesh->prefs.bl_timeout_ms != 0) {
			mc_display_set_auto_off_ms(ms);
		} else {
			mc_display_set_auto_off_window_ms(ms);
		}
		ui_request_render();
		LOG_INF("bl_window=%u ms (button)", (unsigned)ms);
		need_save = true;
	}

	if (actions & UI_ACTION_CHARGE_STEP) {
		s_mesh->prefs.charge_light =
			(uint8_t)((s_mesh->prefs.charge_light + 1U) % (CHARGE_LIGHT_MAX + 1U));
		mc_display_set_charge_light(s_mesh->prefs.charge_light);
		ui_request_render();
		LOG_INF("charge_light=%u (button)", (unsigned)s_mesh->prefs.charge_light);
		need_save = true;
	}

#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
	if (actions & UI_ACTION_CLOCK_FORMAT) {
		s_mesh->prefs.clock_12h = s_mesh->prefs.clock_12h ? 0 : 1;
		ui_set_clock_12h(s_mesh->prefs.clock_12h != 0);
		ui_request_render();
		LOG_INF("clock_12h=%u (button)", (unsigned)s_mesh->prefs.clock_12h);
		need_save = true;
	}

	if (actions & UI_ACTION_DATE_FORMAT) {
		s_mesh->prefs.date_iso = s_mesh->prefs.date_iso ? 0 : 1;
		ui_set_date_iso(s_mesh->prefs.date_iso != 0);
		ui_request_render();
		LOG_INF("date_iso=%u (button)", (unsigned)s_mesh->prefs.date_iso);
		need_save = true;
	}

	if (actions & UI_ACTION_FACE_TIMEOUT_STEP) {
		ui_set_clock_face_timeout_s(stepClockFaceTimeout(s_mesh->prefs));
		ui_request_render();
		LOG_INF("clock_timeout=%u s (button)", (unsigned)s_mesh->prefs.clock_timeout_s);
		need_save = true;
	}
#endif

	if (actions & UI_ACTION_INPUT_ROTATE_SAVE) {
		s_mesh->prefs.input_rotate = atomic_get(&pending_input_rotate) ? 1 : 0;
		LOG_INF("input_rotate=%d (button)", s_mesh->prefs.input_rotate);
		need_save = true;
	}

	if (actions & UI_ACTION_PATH_HASH_MODE_SAVE) {
		uint8_t mode = (uint8_t)atomic_get(&pending_path_hash_mode);
		if (mode > 2) mode = 2;  /* clamp to valid range (0-2 → 1-3 bytes) */
		s_mesh->prefs.path_hash_mode = mode;
		LOG_INF("path_hash_mode=%d (%d bytes per hop)", mode, mode + 1);
		need_save = true;
	}

	if (actions & UI_ACTION_GPS_DUTY_SAVE) {
		s_mesh->prefs.gps_interval = (uint32_t)atomic_get(&pending_gps_duty_sec);
		gps_set_poll_interval_sec(s_mesh->prefs.gps_interval);
		LOG_INF("gps_interval=%u (button)", s_mesh->prefs.gps_interval);
		need_save = true;
	}
#endif /* CONFIG_ZEPHCORE_UI_DISPLAY */

	if (need_save || (actions & UI_ACTION_SAVE_RESTART)) {
		s_data_store->savePrefs(s_mesh->prefs);
		LOG_INF("prefs saved (button action)");
	}
#ifdef CONFIG_ZEPHCORE_UI_VOICE_CLOCK
	/* After the save: a flash write stalls the CPU and breaks up speech. */
	int toggle = (int)atomic_clear(&pending_say_toggle);

	if (toggle != 0) {
		buzzer_say_toggle((enum buzzer_toggle)((toggle - 1) / 2), (toggle - 1) % 2 != 0);
	}
#endif

	if (actions & (UI_ACTION_SAVE_RESTART | UI_ACTION_WIFI_RESTART)) {
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
		if (actions & UI_ACTION_WIFI_RESTART) {
			/* The toggle's confirm, played to the end before the reset. */
			buzzer_play(s_mesh->prefs.wifi_enabled ? MELODY_TOGGLE_ON : MELODY_TOGGLE_OFF);
			while (buzzer_is_playing()) {
				k_sleep(K_MSEC(50));
			}
			buzzer_stop();
		}
#endif
		LOG_INF("rebooting (save+restart action)");
		zephcore_persist_before_off();
		sys_reboot(SYS_REBOOT_COLD);
	}
}

/* ========== Periodic housekeeping UI refresh ========== */

extern "C" void mesh_housekeeping_ui_refresh(void)
{
	if (!s_mesh) {
		return;
	}

	/* Battery is now refreshed lazily from ui_pages_render() with a 30 s
	 * freshness guard — no periodic ADC fire here. */

	/* Update top bar clock from RTC.  The epoch pushed here is UTC; the
	 * display offset is a separate push so nothing downstream is tempted to
	 * bake a timezone into a timestamp (see NodePrefs::tz_offset). */
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
	ui_set_clock(s_rtc_clock->getCurrentTime());
#endif
	ui_set_timezone_offset_minutes(tz_offset_minutes(s_mesh->prefs.tz_offset));
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
	ui_set_tz(tz_offset_minutes(s_mesh->prefs.tz_offset));
#endif
#if ZEPHCORE_HAS_NIGHT
	zephcore_night_clock(s_rtc_clock->getCurrentTime());
#endif
#ifdef CONFIG_ZEPHCORE_UI_VOICE_CLOCK
	say_charge_on_power_change();
#endif
	new_year_tick(s_rtc_clock->getCurrentTime(), tz_offset_minutes(s_mesh->prefs.tz_offset));
#if UI_HOUR_CHIME
	[[maybe_unused]] int fired = alarm_tick(s_rtc_clock->getCurrentTime(),
						tz_offset_minutes(s_mesh->prefs.tz_offset));
#endif
#if UI_ALARM_CLOCK
	/* A one-off alarm is done once it rings. */
	if (fired >= 0 && s_mesh->prefs.alarm_days[fired] == ALARM_DAYS_ONCE) {
		NodePrefs &p = s_mesh->prefs;

		p.alarm_on &= (uint8_t)~(1U << fired);
		alarm_set((uint8_t)fired, false, p.alarm_min[fired], p.alarm_days[fired], p.alarm_tune[fired]);
		s_data_store->savePrefs(p);
	}
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_CHARGE_BREATH)
	mc_display_backlight_breathe(ui_external_power_present());
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
	ui_set_external_power(ui_external_power_present());

	/* What the pages show: radio, offgrid, GPS and the heard list. */
	ui_push_radio_state(*s_lora_radio);
	/* The app and the CLI change it too. */
	ui_set_offgrid_mode(s_mesh->isOffgridActive());

	/* Update GPS satellite count even without fix. When GPS is disabled, push
	 * a zeroed count — gps_enable(false) already zeros the internal count, but
	 * this refresh is otherwise gated on gps_is_enabled() and would leave the
	 * UI showing a stale value from before the toggle-off. */
	if (gps_is_enabled()) {
		struct gps_position gpos;

		gps_get_position(&gpos);
		if (!gpos.valid) {
			ui_set_gps_data(false, (uint8_t)gpos.satellites,
					0, 0, 0);
		}
	} else {
		ui_set_gps_data(false, 0, 0, 0, 0);
	}

	/* Update GPS state machine info (state, last fix age, next search) */
	{
		struct gps_state_info gsi;

		gps_get_state_info(&gsi);
		ui_set_gps_state(gsi.state, gsi.last_fix_age_s, gsi.next_search_s);
	}

	/* Update recently heard contacts from mesh advert path table.
	 * getRecentlyHeard() returns the N most recent entries sorted
	 * descending by recv_timestamp (newest first).
	 * We compute age_s from RTC timestamps and pass to UI. */
	{
		AdvertPath recent_adverts[4];
		int num = s_mesh->getRecentlyHeard(recent_adverts, 4);
		uint32_t now_rtc = s_rtc_clock->getCurrentTime();

		ui_clear_recent();
		for (int i = num - 1; i >= 0; i--) {
			if (recent_adverts[i].name[0]) {
				/* Guard: if recv_timestamp > now_rtc (clock went
				 * backwards after time sync change), clamp to 0. */
				uint32_t age_s = 0;
				if (now_rtc >= recent_adverts[i].recv_timestamp) {
					age_s = now_rtc - recent_adverts[i].recv_timestamp;
				}
				ui_add_recent(recent_adverts[i].name, 0, age_s);
			}
		}
	}
#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
	/* The face: the sun at this node. */
	{
		const NodePrefs &p = s_mesh->prefs;

		ui_set_face_position(p.node_lat != 0.0 || p.node_lon != 0.0, p.node_lat, p.node_lon);
	}
#endif
#endif

	/* Update offline queue message count */
	ui_set_msg_count(s_mesh->getOfflineQueueCount());
}
