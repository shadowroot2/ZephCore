/*
 * SPDX-License-Identifier: MIT
 * ZephCore UI ↔ Mesh Action Helpers
 *
 * Deferred UI button actions and periodic housekeeping display refresh.
 * Called from the mesh event loop thread (safe for LoRa TX, flash writes).
 *
 * The extern "C" functions (mesh_send_flood_advert, etc.) are called from
 * ui_task.c button handlers in the input thread context.
 */
#ifndef ZEPHCORE_UI_MESH_ACTIONS_H
#define ZEPHCORE_UI_MESH_ACTIONS_H

#include <stdbool.h>
#include <stdint.h>

struct k_event;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Initialize the UI mesh actions module.
 * Must be called after companion_mesh is constructed and before the event loop.
 *
 * @param mesh_events  Pointer to the mesh k_event
 * @param mesh_event_ui_action  Bitmask for MESH_EVENT_UI_ACTION
 * @param companion_mesh  Opaque pointer to CompanionMesh (cast internally)
 * @param data_store      Opaque pointer to ZephyrDataStore
 * @param lora_radio      Opaque pointer to LoRa radio adapter
 * @param zephyr_board    Opaque pointer to ZephyrBoard
 * @param rtc_clock       Opaque pointer to ZephyrRTCClock
 */
void ui_mesh_actions_init(struct k_event *mesh_events, uint32_t mesh_event_ui_action,
			  void *companion_mesh, void *data_store,
			  void *lora_radio, void *zephyr_board, void *rtc_clock);

/**
 * Process deferred UI actions — called from mesh event loop on MESH_EVENT_UI_ACTION.
 * Safe to access LoRa radio, flash, and CompanionMesh from here.
 */
void mesh_handle_ui_actions(void);

/**
 * Periodic UI display refresh — called from mesh event loop on MESH_EVENT_HOUSEKEEPING.
 * Updates battery, noise floor, GPS, recently heard, and sensors.
 */
void mesh_housekeeping_ui_refresh(void);

/*
 * Button action wrappers — called from ui_task.c (C code).
 * These run in the input thread. Heavy work is deferred to mesh thread
 * via atomic flags + MESH_EVENT_UI_ACTION.
 */
void mesh_send_flood_advert(void);
void mesh_send_zerohop_advert(void);
void mesh_send_sos(void); /* ZEPHCORE: safety actions */
void mesh_say_time(void); /* CONFIG_ZEPHCORE_UI_VOICE_CLOCK */
/* An enum buzzer_toggle in words, once the action's settings are saved. */
void mesh_say_toggle(int what, bool on);
/* The charger was plugged in or out: the charge in words. */
void mesh_charger_changed(void);
bool mesh_sos_cancel_if_active(void);
bool companion_sos_cancel_available(void);
void mesh_fall_alarm_acknowledge(void);
void mesh_tracking_toggle(void);
/* The GEO page: geo on <-> off, as the CLI does it. */
void mesh_geo_toggle(void);
/* The GEO page's hold: the current position as the zone's centre, once a
 * fix comes (set geo.center). */
void mesh_geo_save_request(void);
void mesh_home_save_request(void); /* ZEPHCORE: GPS HOME */
void mesh_nav_toggle(void);
void mesh_wp_cycle(void);
/* Waypoint steps, negative back; the encoder's detents add up. */
void mesh_wp_step(int dir);
void mesh_set_bridge_enabled(bool enabled);
void mesh_gps_set_enabled(bool enable);
void mesh_ble_set_enabled(bool enable);
#if defined(CONFIG_ZEPHCORE_COMPANION_WIFI)
void mesh_wifi_set_enabled_and_restart(bool enable);
#endif
void mesh_set_buzzer_mode(uint8_t mode);
void mesh_set_offgrid_mode(bool enable);
/* False when the current band has no off-grid frequency (2.4 GHz). */
bool mesh_offgrid_available(void);
void mesh_set_leds_disabled(bool disabled);
/* A repeater is waiting for charge (`chargewait on`): the LED and GPS
 * toggles are refused until it ends. Weak false in ui_common.c. */
bool mesh_charge_wait_active(void);
void mesh_reboot_to_ota_dfu(void);
void mesh_reboot_to_dfu(void);
/* BLE OTA window (CONFIG_ZEPHCORE_BLE_OTA, ESP32 companions). Opening is
 * deferred to the mesh thread like every other button action that touches
 * the Bluetooth host, so this posts the request and returns immediately --
 * poll mesh_ble_ota_remaining_s() (0 in builds without BLE OTA) to know
 * whether/when it actually opened. */
void mesh_ble_ota_open(void);
uint32_t mesh_ble_ota_remaining_s(void);
void mesh_save_brightness(uint8_t brightness);
void mesh_save_and_restart(void);
void mesh_set_wake_on_msg(bool enabled);
void mesh_save_screen_off_secs(uint16_t secs);
void mesh_bl_timeout_toggle(void);
/* The clock settings: the backlight window's next step (stepBacklightWindow)
 * and the charge light's next mode (CHARGE_LIGHT_*), both saved. */
void mesh_bl_window_step(void);
void mesh_charge_light_step(void);
/* The clock face's 24h <-> 12h, saved. */
void mesh_clock_format_toggle(void);
/* The clock face's DD.MM.YYYY <-> YYYY-MM-DD, saved. */
void mesh_date_format_toggle(void);
/* The clock face delay's next step (stepClockFaceTimeout), saved. */
void mesh_clock_face_timeout_step(void);
/* A watch SETTINGS row: the setting's next value, applied and saved on the
 * mesh thread through the CLI command that sets it. */
enum mesh_setting {
	MESH_SETTING_TZ,		/* tz.offset: the next whole hour, -12..+14 */
	MESH_SETTING_NIGHT,		/* nightmode on <-> off (23:00..8:00 if no window) */
	MESH_SETTING_NIGHT_LEVEL,	/* bl.night: 5 -> 10 -> 20 -> 30 -> 50 % */
	MESH_SETTING_NIGHT_FROM,	/* night.start + 30 min */
	MESH_SETTING_NIGHT_TO,		/* night.end + 30 min */
	MESH_SETTING_FALL,		/* fall on <-> off */
	MESH_SETTING_FALL_SENS,		/* fall.sens 1..5 */
	MESH_SETTING_FLASH,		/* leds.radio: off -> tx -> rx -> all -> off */
	MESH_SETTING_ROTATE,		/* display.rotate on <-> off */
	MESH_SETTING_INPUT,		/* input.rotate on <-> off */
	MESH_SETTING_WRIST,		/* bl.wrist on <-> off */
	MESH_SETTING_TAP,		/* bl.tap on <-> off */
	MESH_SETTING_CHIME,		/* chime on <-> off */
	MESH_SETTING_STEPS,		/* steps on <-> off */
	MESH_SETTING_SUN,		/* sun on <-> off */
	MESH_SETTING_VOICE,		/* voice on <-> off */
	MESH_SETTING_SNOOZE,		/* clock.snooze: the next 5 min, 5..60 */
	MESH_SETTING_BACKLIGHT,		/* bl on <-> off (a backlight without PWM) */
};
void mesh_setting_step(enum mesh_setting setting);
/* The sunrise and sunset notices are on ("sunset"). */
bool mesh_sun_notice_enabled(void);
/* A watch's alarm row (UI_ALARMS): its next value, as mesh_setting_step. */
enum mesh_alarm_field {
	MESH_ALARM_ON,		/* alarm <n> on <-> off */
	MESH_ALARM_HOUR,	/* the hour + 1 */
	MESH_ALARM_MINUTE,	/* the minute + 5 */
	MESH_ALARM_DAYS,	/* alarm_days_next() */
	MESH_ALARM_TUNE,	/* the next tune, previewed */
	MESH_ALARM_FIELDS
};
void mesh_alarm_step(uint8_t idx, enum mesh_alarm_field field);
/* Mounting orientation. Both are applied live by the caller (panel remap /
 * axis swap are immediate and cheap); these only persist the choice. */
void mesh_save_display_rotate(bool rotated);
void mesh_save_input_rotate(bool rotated);
/* path_hash_mode: 0/1/2 → 1/2/3 bytes per hop appended to outbound flood path */
void mesh_save_path_hash_mode(uint8_t mode);
/* GPS duty-cycle interval in seconds (0 = always on). Applied live immediately
 * (lightweight); the flash write is deferred to the mesh thread. */
void mesh_save_gps_duty_sec(uint32_t sec);

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
/* ZEPHCORE: quick replies for the message feed — canned phrases the thumb
 * sends instead of typing.  The text is read where it is sent (prefs), the
 * picker shows what was there when it opened. */
const char *mesh_quick_reply_text(int slot);
void mesh_quick_reply_send(int slot, const char *chat_name, bool is_group);
#endif

#ifdef __cplusplus
}
#endif

#endif /* ZEPHCORE_UI_MESH_ACTIONS_H */
