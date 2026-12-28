/*
 * ZephCore - UI Task
 * Copyright (c) 2025 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Wires together buttons, buzzer, and display.
 * Handles input events, page navigation, and notifications from mesh.
 *
 * All event-driven - no polling loops.
 */

#ifndef ZEPHCORE_UI_TASK_H
#define ZEPHCORE_UI_TASK_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The server roles (repeater, room server) show the status pages only: no
 * message feed, groups or companion screens. */
#if defined(ZEPHCORE_REPEATER) || defined(ZEPHCORE_ROOM_SERVER)
#define ZEPHCORE_UI_SERVER 1
#endif

/* A watch: a companion with the clock face. It has the face in place of the
 * MESSAGES page, the CLOCK settings page in place of BACKLIGHT and BUZZER,
 * and the "clock" CLI settings. */
#if defined(CONFIG_ZEPHCORE_UI_CLOCK_FACE) && !defined(ZEPHCORE_UI_SERVER)
#define UI_WATCH 1
#else
#define UI_WATCH 0
#endif

/* A watch with an accelerometer lights on a wrist raise ("bl.wrist"); one
 * whose chip detects taps (SC7A20) also on a double tap ("bl.tap"). */
#if defined(__ZEPHYR__)
#include <zephyr/devicetree.h>
#define UI_WRIST_WAKE (UI_WATCH && (DT_NODE_EXISTS(DT_ALIAS(accel_power)) || \
				    DT_HAS_COMPAT_STATUS_OKAY(silan_sc7a20)))
#define UI_TAP_WAKE (UI_WATCH && DT_HAS_COMPAT_STATUS_OKAY(silan_sc7a20))
#else
#define UI_WRIST_WAKE 0
#define UI_TAP_WAKE 0
#endif
/* The step counter itself ("steps", helpers/ui/steps.c): a companion with an
 * accelerometer, set from the CLI and reported at midnight; a watch also
 * shows it on the face and the STEPS page (UI_STEPS). */
#if defined(__ZEPHYR__) && defined(CONFIG_ZEPHCORE_ROLE_COMPANION) && \
    (DT_NODE_EXISTS(DT_ALIAS(accel_power)) || DT_HAS_COMPAT_STATUS_OKAY(silan_sc7a20))
#define UI_STEP_COUNTER 1
#else
#define UI_STEP_COUNTER 0
#endif
#define UI_STEPS (UI_WATCH && UI_STEP_COUNTER)

/* A watch with a buzzer has the alarm clocks ("alarm", helpers/ui/alarm.c)
 * on its screens: the alarm list, the ringing screen, the TIMER page. */
#if UI_WATCH && defined(CONFIG_ZEPHCORE_UI_BUZZER)
#define UI_ALARMS 1
#else
#define UI_ALARMS 0
#endif

/* The alarm clocks and the hourly chime themselves ("alarm", "hourbeep"): a
 * watch's, or a companion without a display that has a buzzer and keeps
 * time in a battery-backed RTC chip; set from the CLI, the key snoozes or
 * stops a ringing one. */
#if defined(__ZEPHYR__) && !defined(ZEPHCORE_UI_SERVER) && \
    defined(CONFIG_ZEPHCORE_UI_BUZZER) && !defined(CONFIG_ZEPHCORE_UI_DISPLAY) && \
    DT_HAS_COMPAT_STATUS_OKAY(zephcore_rtc_i2c)
#define UI_ALARM_CLOCK 1
#else
#define UI_ALARM_CLOCK UI_ALARMS
#endif

/* The hourly chime ("hourbeep"): with the alarm clocks, or alone. */
#if defined(__ZEPHYR__) && !defined(ZEPHCORE_UI_SERVER) && \
    defined(CONFIG_ZEPHCORE_UI_BUZZER) && defined(CONFIG_ZEPHCORE_UI_HOUR_CHIME)
#define UI_HOUR_CHIME 1
#else
#define UI_HOUR_CHIME UI_ALARM_CLOCK
#endif

/* Update entry: nRF bootloader DFU, or the ESP32 BLE OTA window. Repeaters and
 * room servers with a display get the DFU page on the chips where "start dfu" exists (nRF52, ESP32-S3). */
#if defined(CONFIG_ZEPHCORE_ROLE_COMPANION) && defined(CONFIG_ZEPHCORE_UI_DISPLAY) && \
    defined(CONFIG_SOC_FAMILY_NORDIC_NRF) && defined(CONFIG_ZEPHCORE_CLI_DFU)
#define UI_UPDATE_DFU 1
#define UI_DFU_ACTION_LABEL "DFU MODE"
#define UI_UPDATE_AVAILABLE 1
#elif defined(ZEPHCORE_UI_SERVER) && defined(CONFIG_ZEPHCORE_UI_DISPLAY) && \
    (defined(CONFIG_SOC_SERIES_NRF52) || defined(CONFIG_SOC_SERIES_ESP32S3))
#define UI_UPDATE_DFU 1
#define UI_DFU_ACTION_LABEL "DFU MODE"
#define UI_UPDATE_AVAILABLE 1
#elif defined(CONFIG_ZEPHCORE_ROLE_COMPANION) && defined(CONFIG_ZEPHCORE_UI_DISPLAY) && \
    defined(CONFIG_ZEPHCORE_BLE_OTA)
#define UI_UPDATE_DFU 0
#define UI_DFU_ACTION_LABEL "BLE OTA"
#define UI_UPDATE_AVAILABLE 1
#else
#define UI_UPDATE_DFU 0
#define UI_DFU_ACTION_LABEL ""
#define UI_UPDATE_AVAILABLE 0
#endif

/* BLE OTA page: the nRF52 bootloader's BLE DFU, what `start ota` does there. */
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && defined(CONFIG_SOC_SERIES_NRF52) && \
    (defined(CONFIG_ZEPHCORE_ROLE_COMPANION) || defined(ZEPHCORE_UI_SERVER))
#define UI_UPDATE_OTA 1
#else
#define UI_UPDATE_OTA 0
#endif

/* UI notification events (from mesh/BLE layer) */
enum ui_event {
	UI_EVENT_NONE = 0,
	UI_EVENT_CONTACT_MSG,    /* New contact message received */
	UI_EVENT_CHANNEL_MSG,    /* New channel message received */
	UI_EVENT_ROOM_MSG,       /* New room message received */
	UI_EVENT_ACK,            /* ACK received */
	UI_EVENT_APP_CONNECTED,  /* an app connected, on any transport */
	UI_EVENT_APP_DISCONNECTED, /* the last app session ended */
};

/* Companion transports with a client connected (ui_set_link_transports). */
#define UI_LINK_BLE  (1u << 0)
#define UI_LINK_USB  (1u << 1)  /* wired serial: a binary app or a text-CLI session */
#define UI_LINK_TCP  (1u << 2)  /* the WiFi companion's app socket */

/* WiFi companion station state (ui_set_wifi). */
enum ui_wifi_state {
	UI_WIFI_OFF = 0,  /* wifi.enabled 0, or no network set */
	UI_WIFI_JOINING,  /* joining, or waiting for a DHCP lease */
	UI_WIFI_UP,       /* associated with an IPv4 address */
};

/**
 * Initialize the UI subsystem.
 * Sets up display, buzzer, and input event callbacks.
 * Safe to call even if no display/buzzer hardware is present.
 *
 * @return 0 on success
 */
int ui_init(void);

/**
 * Play the startup chime if buzzer is not muted.
 * Call from main() AFTER loadPrefs() so the persisted buzzer_quiet
 * setting is respected. No chime if user has muted the buzzer.
 */
void ui_play_startup_chime(void);

/**
 * Initialize the LED heartbeat hardware.
 * Detects led0/led1 GPIO aliases, configures pins, and starts the
 * self-rescheduling work chain. Safe to call when no LED is present.
 * Must be called from ui_init() in every UI variant.
 */
void ui_led_heartbeat_init(void);

/**
 * Post a notification event to the UI.
 * Triggers buzzer melody and/or display wake depending on event type.
 * Safe to call from any thread context.
 *
 * @param event  The UI event type
 */
void ui_notify(enum ui_event event);

void ui_request_render(void); /* ZEPHCORE: explicit event-driven repaint */
void ui_request_render_now(void); /* ZEPHCORE: skip the repaint debounce */
void ui_home_refresh_set(bool on); /* ZEPHCORE: 5 s repaint while navigating */
void ui_show_dfu_mode(const char *text);
/** The bootloader entry tune (OTA or DFU), blocking until it ends. */
void ui_play_update_melody(bool ota);

/* The radio activity light on the display frontlight, for a board whose
 * lora-tx-pwm-led alias is disp_backlight_pwm (ThinkNode M8). */
void ui_radio_flash(bool on);

/**
 * Update the message count shown on the messages page.
 *
 * @param count  Current unread message count
 */
void ui_set_msg_count(uint16_t count);

/**
 * Update radio parameters for display.
 */
void ui_set_radio_params(uint32_t freq_hz, uint8_t sf, uint16_t bw_khz_x10,
			 uint8_t cr, int8_t tx_power, int16_t noise_floor);

/**
 * Update extended live radio details for display.
 */
void ui_set_radio_runtime(uint8_t sync_word,
			  uint16_t preamble_len, bool rx_duty_cycle,
			  bool radio_ready, bool in_rx, bool tx_active);

/**
 * Update radio packet counters for display.
 */
void ui_set_radio_stats(uint32_t packets_rx, uint32_t packets_tx,
			uint32_t packets_err);

/**
 * The geofence for the GEO screen (and the clock face icon): the toggle, the
 * zone, and where the last fresh fix puts the node — UI_GEO_ZONE_*, the
 * distance to the centre valid with a fix. Pushed by the companion on every
 * fix and change on a board with a display (both UIs implement it); a
 * displayless build does not compile the calls.
 */
#define UI_GEO_ZONE_NOFIX   (-1)
#define UI_GEO_ZONE_INSIDE  0
#define UI_GEO_ZONE_OUTSIDE 1
void ui_set_geofence(bool enabled, uint16_t radius_m, int32_t lat_e7, int32_t lon_e7,
		     int8_t zone, int32_t dist_m);

/** The centre save's progress on the GEO screen (UI_GEO_SAVE_*). */
#define UI_GEO_SAVE_IDLE    0
#define UI_GEO_SAVE_WAITING 1	/* for a fix */
#define UI_GEO_SAVE_SAVED   2
#define UI_GEO_SAVE_NOFIX   3	/* none in time */
#define UI_GEO_SAVE_BUSY    4	/* refused: navigation, tracking or a save */
void ui_set_geo_save(int8_t status);

/**
 * Update GPS data for display.
 */
void ui_set_gps_data(bool has_fix, uint8_t sats,
		     int32_t lat_e7, int32_t lon_e7, int32_t alt_mm);

/**
 * Update battery data for display.
 */
void ui_set_battery(uint16_t mv, uint8_t pct);

/**
 * Update RTC clock for top bar display.
 * @param epoch  Unix timestamp (0 = time not set, hides clock)
 */
void ui_set_clock(uint32_t epoch);

#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
/**
 * Seconds without a button press before the clock face covers the page
 * ("clock.timeout"); 0 = never. Takes a face that is up down.
 */
void ui_set_clock_face_timeout_s(uint16_t seconds);
/** The clock face on a 12-hour clock with AM/PM ("clock.format 12"). */
void ui_set_clock_12h(bool on);
/** The clock face's date as YYYY-MM-DD, else DD.MM.YYYY ("date.format"). */
void ui_set_date_iso(bool on);
/** The node's position for the face's sunrise and sunset; !valid: none. */
void ui_set_face_position(bool valid, double lat, double lon);
#endif

/**
 * Set the offset from UTC used when formatting the on-device clock.  Display
 * only: the epoch handed to ui_set_clock() stays UTC, and nothing here may
 * ever reach RTCClock or a packet timestamp.
 *
 * @param minutes  Offset from UTC in minutes, a multiple of 15 within
 *                 TZ_OFFSET_MIN..TZ_OFFSET_MAX hours (0 = UTC)
 */
void ui_set_tz(int16_t minutes);

/**
 * Record a recently heard contact for the "recent" page.
 *
 * @param name   Contact name (truncated to 15 chars)
 * @param rssi   Signal strength in dBm
 * @param age_s  Seconds since contact was heard (computed from RTC)
 */
void ui_add_recent(const char *name, int16_t rssi, uint32_t age_s);

/**
 * Set the node name for the display top bar.
 */
void ui_set_node_name(const char *name);

/**
 * Clear and rebuild the recently heard contact list.
 * Call ui_clear_recent() then ui_add_recent() for each entry.
 */
void ui_clear_recent(void);

/**
 * Update sensor data for display.
 */

/**
 * Set whether GPS hardware was detected at boot.
 * If false, GPS page shows "GPS: not detected".
 */
void ui_set_gps_available(bool available);

/** Physical GPS switch state, when the board exposes gps-switch in DT. */
void ui_set_gps_switch(bool present, bool enabled);
bool ui_gps_switch_present(void);
bool ui_gps_switch_is_on(void);

/**
 * Set GPS enabled state (for display page).
 */
void ui_set_gps_enabled(bool enabled);

/**
 * Update GPS state machine info for display.
 * @param state        0=OFF, 1=STANDBY (sleeping), 2=ACQUIRING (searching)
 * @param last_fix_age_s  Seconds since last fix (UINT32_MAX = never)
 * @param next_search_s   Seconds until next search (0 = now or off)
 */
void ui_set_gps_state(uint8_t state, uint32_t last_fix_age_s, uint32_t next_search_s);

/**
 * Set BLE enabled state (for display page).
 */
void ui_set_ble_enabled(bool enabled);

/**
 * Which companion transports have a client connected (UI_LINK_* bits).
 * Pushed on every link edge; the app-connected state itself comes from
 * UI_EVENT_APP_CONNECTED / _DISCONNECTED.
 */
void ui_set_link_transports(uint8_t mask);

/**
 * WiFi companion state for the WiFi page. ssid and ip are copied; either may
 * be NULL or empty. Repaints only when something changed.
 *
 * @param state  enum ui_wifi_state
 * @param port   TCP port the app connects to
 */
void ui_set_wifi(uint8_t state, const char *ssid, const char *ip, uint16_t port);

/** Persisted WiFi enable state shown by the WiFi page. */
void ui_set_wifi_enabled(bool enabled);

/**
 * Set notification mode (for display page).
 */
void ui_set_buzzer_mode(uint8_t mode);

/**
 * Set LEDs disabled state (for display page).
 */
void ui_set_leds_disabled(bool disabled);

/* Light the display on a wrist raise / a double tap (UI_WRIST_WAKE,
 * UI_TAP_WAKE); starts or stops the accelerometer users. */
void ui_set_motion_wake(bool wrist, bool tap);

void ui_set_bridge_enabled(bool enabled);
void ui_set_bridge_connected(bool connected);
void ui_set_bridge_status(const char *status);
void ui_set_bridge_addresses(const char *local, const char *peer);
void ui_set_bridge_metrics(uint8_t priority, uint32_t forwarded, uint32_t skipped);

bool ui_leds_disabled(void);

/**
 * Enable or disable the heartbeat LED.
 */
void ui_set_heartbeat_led(bool enabled);

void ui_led_set_ble_connected(bool connected);
void ui_led_set_ble_enabled(bool enabled);

/**
 * Flash the heartbeat LED immediately on message receipt.
 * Cancels the current cycle, pulses, then resumes normal heartbeat.
 */
void ui_led_flash_msg(void);

/**
 * Light a note of findme or an alarm on the LED (an RGB one in the next colour,
 * two LEDs in turn) and on the backlight: past `leds off`, night mode and the charge
 * and low-battery lights, which come back a second after the last note. @p full
 * blinks the backlight at full brightness. On the system workqueue.
 */
void ui_led_beat(uint32_t note_ms, bool full);

void ui_led_force_tx(void);
void ui_led_confirm_state(bool enabled);

/**
 * Flash the heartbeat LED 3 times as a visual shutdown indicator.
 * Used when the buzzer is muted — gives visual feedback on power-off.
 */
void ui_led_flash_shutdown(void);

void ui_shutdown(void);
bool ui_request_manual_shutdown(void);

/**
 * Set offgrid mode (client repeat) state for display page.
 */
void ui_set_offgrid_mode(bool enabled);

/**
 * Register a battery-voltage provider used by ui_refresh_battery().
 * provider() must return millivolts (0 if no battery hardware).
 */
void ui_set_battery_provider(uint16_t (*mv)(void), uint8_t (*pct)(void));

/**
 * Register the external-power provider used by charging indicators.
 */
void ui_set_power_source_provider(bool (*provider)(void));

/**
 * True while USB/charger power is present: the charge-usb-detect GPIO when
 * the board has one, the registered external-power provider otherwise.
 */
bool ui_external_power_present(void);

/** The board can tell USB/charger power from battery (a detect GPIO or a
 *  registered provider); without it ui_external_power_present() is false. */
bool ui_external_power_known(void);

/** How long a dark display lights when external power appears. */
#define UI_POWER_LIGHT_MS 5000

/** USB/charger power as the main loop last saw it: a change repaints the pages
 *  that depend on it (the DFU page), and power appearing lights a dark display
 *  for UI_POWER_LIGHT_MS. */
void ui_set_external_power(bool present);

/**
 * Lazy battery refresh: re-read the ADC only if cached value is stale.
 * Called from the page render path so the ADC fires at most once per
 * 30 s and only when the display is actually being drawn.
 */
void ui_refresh_battery(void);

/**
 * The low-battery warning screen, just before an auto-shutdown
 * (app/PowerPolicy.cpp). hold: keep it up 3 s on an OLED (it blanks
 * the moment power drops; e-paper keeps it anyway); false while the
 * main loop still has a notice to deliver. Nothing without a display.
 */
void ui_show_low_battery(bool hold);

/** The same screen for a `shutdown y` / `poweroff` from any CLI (USB, app,
 *  remote): "Батарея 3.9В" / "Удалённое выкл." and the uptime. E-paper only. */
void ui_show_cli_shutdown(void);

/** A power-off screen is up: the UI must not draw over it. */
bool ui_power_off_screen_shown(void);

bool ui_shutdown_in_progress(void);

/**
 * Drop the battery-refresh freshness timestamp. The next
 * ui_refresh_battery() call is guaranteed to sample the ADC.
 * Use when waking the display from sleep so the user sees a current
 * reading immediately instead of a possibly-stale cached value.
 */
void ui_invalidate_battery_cache(void);

/**
 * Notify UI of a received contact message.
 * Rich UIs display the text and sender; simpler ones forward to
 * ui_notify(UI_EVENT_CONTACT_MSG) + ui_set_msg_count().
 *
 * @param path_len   Hop count (OUT_PATH_UNKNOWN = direct/unknown)
 * @param from_name  Sender display name
 * @param text       Message text
 * @param ts         Sender timestamp (unix seconds, 0 = unknown)
 * @param msg_count  Updated offline queue message count
 */
/* Put a conversation the node already knows about into the list without
 * recording a message: the channels and contacts are there at boot, before
 * anything arrives.  `kind` is a UI_CHAT_KIND_* — it sorts the list and
 * picks the marker the row wears. */
void ui_seed_chat(const char *name, uint8_t kind);

/* Take a conversation out of the list: its channel or contact was deleted. */
void ui_forget_chat(const char *name);

void ui_notify_contact_msg(uint8_t path_len, const char *from_name,
			   const char *text, uint32_t ts, uint16_t msg_count,
			   uint8_t kind);

/**
 * Notify UI of a received channel message.
 * Rich UIs use all parameters; simpler ones fire ui_notify(UI_EVENT_CHANNEL_MSG).
 *
 * @param channel_name  Human-readable channel name
 * @param text          Message text
 * @param ts            Sender timestamp (epoch)
 * @param path_len      Hop count (OUT_PATH_UNKNOWN = direct/unknown)
 * @param msg_count     Updated offline queue message count
 * @param kind          UI_CHAT_KIND_* of the conversation
 */
void ui_notify_channel_msg(const char *channel_name, const char *text,
			   uint32_t ts, uint8_t path_len, uint16_t msg_count,
			   uint8_t kind);

/**
 * Notify UI of a message the node itself just sent into a conversation.
 * Same shape as a received one, but it is not news to its reader: no
 * message buzz and no queue-count bump.
 *
 * @param chat_name  Conversation name (channel or contact)
 * @param is_group   True for a channel conversation
 * @param text       Message text ("<sender>: " prefix splits to the head row)
 * @param ts         Send timestamp (unix seconds)
 */
void ui_push_own_msg(const char *chat_name, bool is_group, const char *text,
		     uint32_t ts);

/**
 * Stamp the outcome of an own message sent at `ts` into the feed: mark is
 * UI_MSG_MARK_DELIVERED, UI_MSG_MARK_FAILED or UI_MSG_MARK_HEARD (heard =
 * neighbours that repeated the message).  The message is found in the
 * named conversation and the screen repaints.
 */
void ui_own_msg_mark(const char *chat_name, uint32_t ts, uint8_t mark,
		     uint8_t heard);

/**
 * Match a mesh ACK against the button-UI's own pending sends (quick
 * replies).  On a match the send is stamped delivered and out_pubkey
 * receives the recipient's key prefix for the caller's own lookup.
 */
bool ui_send_try_match_ack(uint32_t ack, uint8_t out_pubkey[6]);

/**
 * Notify UI that an outbound packet was transmitted.
 * Rich UIs use this to start RTT timers; simpler ones ignore it.
 */
void ui_notify_packet_sent(void);

/* ===== Input axis flip =====
 * For an upside-down mount: flips the two joystick/D-pad axes back. Separate
 * from the display rotation on purpose. State in ui_common.c; each variant's
 * input callback maps its raw code through zephcore_input_map_code(). */

/**
 * Enable or disable the joystick/D-pad axis swap.
 *
 * @param flipped true to swap up/down and left/right
 */
void zephcore_input_set_flipped(bool flipped);

/**
 * @return true if the input axes are currently swapped.
 */
bool zephcore_input_is_flipped(void);

/**
 * Map a raw Zephyr INPUT_KEY_* code through the current axis flip.
 * Returns @p code unchanged when the flip is off or the code is not
 * a directional key.
 *
 * @param code Raw input event code
 * @return The code the UI should decode
 */
uint16_t zephcore_input_map_code(uint16_t code);

#ifdef __cplusplus
}
#endif

#endif /* ZEPHCORE_UI_TASK_H */
