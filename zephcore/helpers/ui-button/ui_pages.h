/*
 * ZephCore - UI Page System
 * Copyright (c) 2025 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Defines the multi-page UI matching Arduino's ui-new implementation.
 * Each page has a render function that draws to the display.
 */

#ifndef ZEPHCORE_UI_PAGES_H
#define ZEPHCORE_UI_PAGES_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include <helpers/ui/ui_task.h>
#include <helpers/led_gate.h>
#include <helpers/ui/display.h>
#include <helpers/ui/ui_mesh_actions.h>
#include <helpers/alarm_rules.h>

#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
/* The conversation list, its feed and the emoji map are display-only: a
 * headless board has no screen to draw them and no RAM to carry them. */
#include <helpers/ui/UiFeed.h>
#endif
#include <zephyr/devicetree.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ZEPHCORE: one action button — KEY_ENTER is the zephyr,input-longpress
 * long-code, so a short ENTER is already a hold and no double press exists. */
#define ENTER_IS_A_HOLD(node) || (DT_PROP_BY_IDX(node, long_codes, 0) == INPUT_KEY_ENTER)
#define ENTER_FROM_HOLD (0 DT_FOREACH_STATUS_OKAY(zephyr_input_longpress, ENTER_IS_A_HOLD))

/* A rotary encoder: it turns through the pages, and a short ENTER on the
 * feed page enters its list (feed_focus) for the encoder to walk; the light
 * key backs out level by level. */
#define UI_HAS_WHEEL DT_HAS_COMPAT_STATUS_OKAY(gpio_qdec)

/* The feed's list is entered before it is walked (feed_focus): with the
 * encoder, and on one action button, where a hold enters it, a tap steps
 * its rows and a double tap backs out, as on the CLOCK menu. */
#define UI_FEED_FOCUS (UI_HAS_WHEEL || ENTER_FROM_HOLD)

/* ========== Page Definitions ========== */
enum ui_page {
	UI_PAGE_MESSAGES = 0,   /* MSG count + connection status */
	UI_PAGE_PUBLIC,         /* ZEPHCORE: incoming message feed, newest first */
	UI_PAGE_RECENT,         /* Recently heard contacts */
	UI_PAGE_RADIO,          /* LoRa params (freq, SF, BW, CR, power, noise) */
	UI_PAGE_TRAFFIC,        /* TX/RX packet activity graph */
	UI_PAGE_BLUETOOTH,      /* BLE toggle */
	UI_PAGE_WIFI,           /* WiFi companion state and IP (WiFi builds) */
	UI_PAGE_ADVERT,         /* Send broadcast advert */
	UI_PAGE_GPS,            /* GPS status / position */
	UI_PAGE_BUZZER,         /* Buzzer mute toggle */
	UI_PAGE_BACKLIGHT,      /* Backlight window toggle (e-paper frontlight) */
	UI_PAGE_LEDS,           /* LED enable/disable toggle */
	UI_PAGE_SENSORS,        /* Environment sensor data */
	UI_PAGE_OFFGRID,        /* Offgrid mode (client repeat) toggle */
	UI_PAGE_DFU,            /* BLE DFU bootloader entry */
	UI_PAGE_OTA,            /* nRF52 bootloader BLE OTA, as `start ota` */
	UI_PAGE_TRACKING,       /* Periodic #tracks location reporting */
	UI_PAGE_SOS,            /* Send SOS group message */
	UI_PAGE_GPS_HOME,       /* ZEPHCORE: saved point + navigation */
	UI_PAGE_GEO,            /* ZEPHCORE: geofence state and toggle */
	UI_PAGE_BRIDGE,         /* Repeater bridge backhaul toggle */
	UI_PAGE_BRIDGE_INFO,    /* Repeater bridge priority and forwarding stats */
	UI_PAGE_SHUTDOWN,       /* Hibernate / power off */
	UI_PAGE_STATUS,         /* Repeater status (uptime, time, packets) */
	UI_PAGE_CLOCK,          /* ZEPHCORE: watch settings, in place of BACKLIGHT */
	UI_PAGE_STOPWATCH,      /* ZEPHCORE: a watch's stopwatch */
	UI_PAGE_TIMER,          /* ZEPHCORE: a watch's countdown timer */
	UI_PAGE_STEPS,          /* ZEPHCORE: a watch's step counter */
	UI_PAGE_COUNT
};

/* The CLOCK page (UI_WATCH, ui_task.h): sections, each a list of settings,
 * entered and left as the feed's list is (ENTER down, the light key up; the
 * encoder walks the rows). */
/* The fall detector's accelerometer: the test CMake and the CLI use. */
#define UI_HAS_FALL (DT_NODE_EXISTS(DT_ALIAS(accel_power)) || \
	DT_HAS_COMPAT_STATUS_OKAY(silan_sc7a20))
/* Оповещения -> Вспышка (leds.radio) where the radio activity light is the
 * PWM backlight (lora-tx-pwm-led on disp_backlight_pwm, the M8); a board
 * with an LED of its own shows the activity there. */
#if DT_NODE_EXISTS(DT_ALIAS(lora_tx_pwm_led)) && DT_NODE_EXISTS(DT_NODELABEL(disp_backlight_pwm))
#define UI_CLK_HAS_FLASH DT_SAME_NODE(DT_ALIAS(lora_tx_pwm_led), DT_NODELABEL(disp_backlight_pwm))
#else
#define UI_CLK_HAS_FLASH 0
#endif
/* Экран holds display.rotate and input.rotate; without both it is left out. */
#define UI_CLK_HAS_SCREEN (MC_DISPLAY_ROTATE_SUPPORTED || UI_HAS_WHEEL)
enum ui_clk_section {
	UI_CLK_SEC_WATCHFACE,	/* "Часы": the face delay, zone and formats */
#if UI_ALARMS
	UI_CLK_SEC_ALARMS,	/* "Будильники": the alarms, each a level of its own */
#endif
	UI_CLK_SEC_BACKLIGHT,
	UI_CLK_SEC_ALERTS,	/* Оповещения: each row where the board has its part */
#if UI_CLK_HAS_SCREEN
	UI_CLK_SEC_SCREEN,	/* "Спец. возможности": display.rotate, input.rotate */
#endif
	UI_CLK_SECTIONS
};
/* An alarm's rows: its name (set with the CLI), then mesh_alarm_step()'s
 * fields, field = row - 1. */
#define UI_CLK_ALARM_ITEMS (1 + MESH_ALARM_FIELDS)
enum ui_clk_face_item {
	UI_CLK_FACE_DELAY,	/* the clock face delay (stepClockFaceTimeout) */
	UI_CLK_FACE_TZ,		/* tz.offset, whole hours */
	UI_CLK_TIME_FORMAT,	/* the clock face: 24h, 12h */
	UI_CLK_DATE_FORMAT,	/* the clock face: dd.mm.YYYY, YYYY-mm-dd */
#if UI_ALARMS
	UI_CLK_SNOOZE,		/* clock.snooze, steps of 5 min */
#endif
	UI_CLK_FACE_ITEMS
};
enum ui_clk_bl_item {
	UI_CLK_TIMEOUT,		/* the lit window (stepBacklightWindow) */
	UI_CLK_BRIGHTNESS,	/* off -> 10 ... 100 % -> off (stepBacklightLevel) */
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	UI_CLK_NIGHT_LEVEL,	/* bl.night: the backlight at night */
#endif
#if UI_WRIST_WAKE
	UI_CLK_WRIST,		/* bl.wrist: light on a wrist raise */
#endif
#if UI_TAP_WAKE
	UI_CLK_TAP,		/* bl.tap: light on a double tap */
#endif
#ifdef CONFIG_ZEPHCORE_UI_CHARGE_BREATH
	UI_CLK_CHARGE,		/* the charge light: fade, on, off */
#endif
	UI_CLK_BL_ITEMS
};
enum ui_clk_alert_item {
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
	UI_CLK_ALERT_MODE,	/* Buzzer: on <-> off */
#endif
#if UI_CLK_HAS_FLASH
	UI_CLK_ALERT_FLASH,	/* the activity flash (leds.radio), the LEDS page */
#endif
#if UI_HAS_FALL
	UI_CLK_ALERT_FALL,	/* fall on|off */
	UI_CLK_ALERT_FALL_SENS,	/* fall.sens 1..5 */
#endif
#if ZEPHCORE_HAS_NIGHT
	UI_CLK_NIGHT,		/* nightmode on|off */
	UI_CLK_NIGHT_FROM,	/* night.start */
	UI_CLK_NIGHT_TO,	/* night.end */
#endif
#if UI_ALARMS
	UI_CLK_ALERT_CHIME,	/* chime: the hourly chime */
#ifdef CONFIG_ZEPHCORE_UI_VOICE
	UI_CLK_ALERT_VOICE,	/* voice on|off: the chime says the hour */
#endif
#endif
#ifndef ZEPHCORE_UI_SERVER
	UI_CLK_ALERT_SUN,	/* sunset on|off: sunrise and sunset notices */
#endif
	UI_CLK_ALERT_ITEMS
};
/* The TIMER page's rows (UI_ALARMS). */
enum ui_tmr_item {
	UI_TMR_MINUTES,		/* the timer's length, timer_minutes_next() */
	UI_TMR_TIMER,		/* the timer: start <-> pause */
	UI_TMR_TIMER_RESET,	/* the timer back to its length */
	UI_TMR_ITEMS
};
enum ui_clk_screen_item {
#if MC_DISPLAY_ROTATE_SUPPORTED
	UI_CLK_SCREEN_ROTATE,	/* display.rotate */
#endif
#if UI_HAS_WHEEL
	UI_CLK_SCREEN_INPUT,	/* input.rotate: the encoder's direction */
#endif
	UI_CLK_SCREEN_ITEMS
};

/* ========== Page State (set by main app) ========== */
struct ui_state {
	/* Read by the button handling of a board without a display too. */
	uint16_t msg_count;
	bool     app_connected;    /* an app is connected, on any transport */
	bool     gps_switch_present;
	bool     gps_switch_on;
	uint8_t  buzzer_mode;      /* ZEPHCORE_BUZZER_{OFF,ON,VIBRATE} */
	bool     leds_disabled;    /* true = LEDs off */

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	/* What only the pages show. */
	/* Global / top bar */
	char     node_name[24];    /* device node name for top bar */
	uint16_t battery_mv;
	uint8_t  battery_pct;
	uint32_t rtc_epoch;        /* Unix epoch from RTC, ALWAYS UTC (0 = not set) */
	int16_t  tz_offset_min;    /* minutes from UTC, applied at format time
				    * only -- rtc_epoch itself is never shifted */

	/* Messages page */
	uint8_t  link_transports;  /* UI_LINK_* bits: which transports have one */

	/* Recently heard */
	struct {
		char     name[16];
		int16_t  rssi;
		uint32_t age_s;       /* seconds since heard (recomputed each refresh) */
	} recent[4];
	uint8_t  recent_count;

#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
	/* PUBLIC feed: last incoming messages, newest first. Written from the
	 * mesh thread, read by the UI task; see ui_chat_push() for the
	 * publication order that makes that safe. A headless board has no
	 * screen to show it and no RAM to spare for it. */
	struct ui_chat_list chats;	/* channels first, then direct chats */
	uint8_t  chat_sel;		/* list index in display order */
	bool     feed_focus;		/* UI_FEED_FOCUS: the list is entered */
	bool     chat_open;		/* inside the selected conversation */
	struct ui_feed_cursor chat_view; /* row at the top of its feed */
	/* The quick-reply picker over an open conversation: the non-empty
	 * presets in slot order, then "Отмена" as the last row. */
	bool     qr_open;
	uint8_t  qr_sel;		/* picker row, wraps over all rows */
	uint8_t  qr_count;		/* preset rows shown */
	int8_t   qr_slot[7];		/* picker row -> quick_reply slot */
	/* One preset's text.  7 is QUICK_REPLY_SLOTS and 61 is
	 * QUICK_REPLY_LEN in NodePrefs.h (30 Cyrillic characters + NUL),
	 * spelled out — that header is C++-only and this one is included
	 * from C. */
	char     qr_text[7][61];
#endif

	/* Radio page */
	uint32_t lora_freq_hz;
	uint8_t  lora_sf;
	uint16_t lora_bw_khz_x10;  /* bandwidth in 0.1 kHz (e.g. 625 = 62.5 kHz) */
	uint8_t  lora_cr;
	int8_t   lora_tx_power;
	int16_t  lora_noise_floor;
	uint8_t  lora_sync_word;
	uint16_t lora_preamble_len;
	bool     lora_rx_duty_cycle;
	bool     lora_radio_ready;
	bool     lora_in_rx;
	bool     lora_tx_active;
	uint32_t lora_packets_rx;
	uint32_t lora_packets_tx;
	uint32_t lora_packets_err;

	/* Bluetooth page */
	bool     ble_enabled;      /* true = BLE active, false = serial mode */

#ifdef CONFIG_ZEPHCORE_COMPANION_WIFI
	/* WiFi page */
	bool     wifi_enabled;     /* persisted wifi.enabled preference */
	uint8_t  wifi_state;       /* enum ui_wifi_state */
	uint16_t wifi_port;        /* TCP port of the app socket */
	char     wifi_ssid[33];
	char     wifi_ip[16];      /* dotted IPv4, "" without a lease */
#endif

	/* GPS page */
	bool     gps_available;    /* true = GNSS hardware detected at boot */
	bool     gps_enabled;      /* GPS hardware on/off */
	bool     gps_has_fix;
	uint8_t  gps_satellites;
	int32_t  gps_lat_e7;      /* latitude, 1e-7 degrees */
	int32_t  gps_lon_e7;      /* longitude, 1e-7 degrees */
	int32_t  gps_alt_mm;      /* altitude in millimeters */
	uint8_t  gps_state;       /* 0=OFF, 1=STANDBY, 2=ACQUIRING */
	uint32_t gps_last_fix_age_s;  /* seconds since last fix (UINT32_MAX=never) */
	uint32_t gps_next_search_s;   /* seconds until next search (0=now/off) */

	/* Tracking page */
	bool     tracking_enabled;
	uint16_t tracking_interval_minutes;
	char     tracking_group[32];	/* UTF-8, as prefs.tracking_group_name */
	bool     tracking_private;
	bool     geo_enabled;	/* geofence armed (geo on) */
	/* The GEO page: the zone and where the node stands in it. */
	uint16_t geo_radius_m;
	int32_t  geo_lat_e7;
	int32_t  geo_lon_e7;
	int8_t   geo_zone;	/* UI_GEO_ZONE_* */
	int32_t  geo_dist_m;	/* to the centre, valid with a fix */
	int8_t   geo_save;	/* UI_GEO_SAVE_*: the centre save's progress */
	uint32_t geo_save_at;	/* uptime ms it changed */

	/* Buzzer page */

	/* LEDs page */
	bool     bridge_enabled;   /* true = repeater bridge backhaul active */
	bool     bridge_connected; /* true = bridge transport link is ready */
	char     bridge_local_mac[24];	/* a MAC, or "недоступен" (UTF-8) */
	char     bridge_peer_mac[24];
	char     bridge_status[10];
	uint8_t  bridge_priority;
	uint32_t bridge_forwarded;
	uint32_t bridge_skipped;

	/* Sensors page */

	/* Current page */
	enum ui_page current_page;

	/* The clock face covers the page (CONFIG_ZEPHCORE_UI_CLOCK_FACE),
	 * on a 12-hour clock when clock_12h. */
	bool     clock_face;
	bool     clock_12h;
	uint16_t clock_face_timeout_s;	/* "clock.timeout", for the CLOCK page */
	bool     date_iso;		/* the face's date as YYYY-MM-DD */
	bool     pos_valid;		/* the node's position, for the sun */
	int32_t  pos_lat_e6;
	int32_t  pos_lon_e6;
	bool     wrist_wake;		/* bl.wrist is running */
	bool     tap_wake;		/* bl.tap is running */
	/* The CLOCK page: 0 the page, 1 its sections, 2 the settings of
	 * section clk_sec (Будильники: its alarms), 3 the settings of alarm
	 * clk_alarm; clk_sel the highlighted row on that level. */
	uint8_t  clk_level;
	bool     sw_focus;		/* ENTER_FROM_HOLD: the STOPWATCH page is entered */
	uint8_t  clk_sec;
	uint8_t  clk_sel;
	uint8_t  clk_alarm;
	/* The TIMER page: 0 the page, 1 its rows; tmr_sel the highlighted one. */
	uint8_t  tmr_level;
	uint8_t  tmr_sel;

	/* Offgrid mode (client repeat) */
	bool     offgrid_enabled;    /* true = forwarding packets */

	/* Transient feedback (shown briefly after action) */
	uint32_t advert_sent_time;   /* uptime ms when advert was sent (0=idle) */
	bool     advert_was_flood;   /* true if last advert was flood */
	uint32_t sos_sent_time;      /* uptime ms when SOS was queued (0=idle) */
	bool     sos_waiting_fix;    /* SOS is waiting for a GPS fix */
	bool     sos_send_failed;    /* last SOS queue attempt failed */
	uint32_t offgrid_confirm_time; /* uptime ms when offgrid toggle confirm started (0=idle) */
	uint32_t dfu_confirm_time;   /* uptime ms when DFU confirm started (0=idle) */
	uint32_t ota_confirm_time;   /* uptime ms when OTA confirm started (0=idle) */
	bool     ext_power;          /* last ui_set_external_power() */
	uint32_t shutdown_confirm_time; /* uptime ms when shutdown confirm started (0=idle) */
	int home_status;             /* HOME_STATUS_* */
	uint32_t home_status_until;  /* HOME_STATUS_SAVED expiry (0 = none) */
	uint32_t home_save_confirm;  /* uptime ms when save confirm started (0=idle) */
	bool nav_active;
	bool nav_focus;		/* UI_FEED_FOCUS: the NAV page is entered */
	uint32_t home_wrong_way_until; /* "Wrong WAY!" while uptime < this (0=idle) */
#endif /* CONFIG_ZEPHCORE_UI_DISPLAY */
};

/**
 * Signal that an advert was just sent (shows feedback on advert page).
 * @param flood true if flood advert, false if zero-hop
 */
void ui_pages_advert_sent(bool flood);

/** SOS status feedback for the SOS page. */
void ui_pages_sos_waiting(void);
void ui_pages_sos_sent(bool success);
void ui_pages_sos_clear(void);
void ui_pages_set_tracking(bool enabled, uint16_t interval_minutes);
/* The tracking group as the TRACKING page names it: "#tracks (pub)". */
void ui_pages_set_tracking_group(const char *name, bool is_private);
/* ui_set_geofence() and ui_set_geo_save() (ui_task.h) land in this page
 * state: a changed state repaints, a distance alone only the GEO page. */
/* How many text rows the PUBLIC feed shows per page (the N/M counter takes
 * the last row).  Used to step the feed cursor by one page. */
int ui_pages_feed_page_rows(void);

/* GPS HOME page state (ZEPHCORE). */
#define HOME_STATUS_IDLE    0
#define HOME_STATUS_WAITING 1
#define HOME_STATUS_SAVED   2
#define HOME_STATUS_NOFIX   3
/* GO! refused (shown 3 s in the hint row): the point was never saved, the
 * GPS is unavailable, or a point save is running. */
#define HOME_STATUS_NOT_SAVED 4
#define HOME_STATUS_NO_GPS    5
#define HOME_STATUS_BUSY      6
void ui_pages_set_home_status(int status);
/* The DFU page waits for USB: the bootloader is reached over it, and the
 * board can tell (ui_external_power_known()). */
bool ui_pages_dfu_needs_usb(void);
/* The receiver answered or went missing: repaint, which leaves a page it
 * hid (page_shown) and redraws the page dots. */
void ui_pages_gps_available_changed(void);
void ui_pages_set_nav_active(bool active);
void ui_pages_set_home_wrong_way(bool active);

/**
 * Get the global UI state for updating from main app.
 */
struct ui_state *ui_pages_get_state(void);

/**
 * Render the current page to the display.
 * Draws page indicator dots, then the page-specific content.
 */
void ui_pages_render(void);

/**
 * Milliseconds until the tiny-panel page-title flash expires, or 0 when not
 * flashing (and always 0 on normal-sized panels). The UI task uses this to
 * schedule the single follow-up render that replaces the flashed title with
 * page content.
 */
uint32_t ui_pages_flash_remaining_ms(void);

/**
 * Milliseconds until the page shown needs drawing again by itself: the
 * next second of a running stopwatch or timer on its page; 0 for none.
 */
uint32_t ui_pages_refresh_ms(void);

/**
 * Render a splash screen.
 */
void ui_pages_render_splash(void);

/**
 * Navigate to next page (wrap around).
 */
void ui_pages_next(void);

/**
 * Navigate to previous page (wrap around).
 */
void ui_pages_prev(void);

/**
 * Set the current page directly.
 */
void ui_pages_set(enum ui_page page);

/**
 * Get the current page.
 */
enum ui_page ui_pages_current(void);

/**
 * Set the node name displayed in the top bar.
 */
void ui_pages_set_node_name(const char *name);


#ifdef __cplusplus
}
#endif

#endif /* ZEPHCORE_UI_PAGES_H */
