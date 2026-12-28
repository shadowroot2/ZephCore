/*
 * SPDX-License-Identifier: MIT
 * NodePrefs - persisted node configuration (unified for all roles)
 *
 * Serialized field-by-field, not raw memcpy; struct layout does
 * not affect on-disk compatibility.
 */

#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "LoRaConfig.h"

/* LEDS_RADIO_* / LEDS_HB_* mode values for the leds_radio_mode and leds_hb_mode
 * fields below.  They live in led_gate.h because the heartbeat consumers are C
 * and this header is C++; see the note there. */
#include "led_gate.h"

/* TZ_OFFSET_MIN / TZ_OFFSET_MAX and the quarter-hour helpers for tz_offset. */
#include "tz_offset.h"

/* GEO_RADIUS_M_* bounds and the geofence defaults (ADR 0011). */
#include "GeoFence.h"

/* bl_window_next_s(): the lit window's presets. */
#include "backlight_steps.h"
#include "alarm_rules.h"

/* Mesh time sync is on by default where no GPS sets the clock: GPS switched
 * off for the build, or no GNSS receiver in the devicetree (the capability
 * ZEPHCORE_HAS_GPS tests). Host tests build no devicetree: off. */
#if defined(CONFIG_ZEPHCORE_NO_GPS)
#define MESHTIMESYNC_DEFAULT 1
#elif defined(__ZEPHYR__)
#include <zephyr/devicetree.h>
#if DT_HAS_COMPAT_STATUS_OKAY(gnss_nmea_generic) || \
	DT_HAS_COMPAT_STATUS_OKAY(quectel_lc76g) || \
	DT_HAS_COMPAT_STATUS_OKAY(luatos_air530z)
#define MESHTIMESYNC_DEFAULT 0
#else
#define MESHTIMESYNC_DEFAULT 1
#endif
#else
#define MESHTIMESYNC_DEFAULT 0
#endif

/* ── Accepted radio parameter ranges ──
 * One definition for everything that accepts or validates a radio preset
 * (CLIs, the companion protocol, the load-time checks): a setter must never
 * accept what the loader throws away. FREQ spans both LR2021 RF paths;
 * BW_MAX is per build (only the LR2021 has the wide bandwidths). */
#define ZC_RADIO_FREQ_MIN_MHZ   150.0f
#define ZC_RADIO_FREQ_MAX_MHZ   2500.0f
#define ZC_RADIO_BW_MIN_KHZ     7.0f
#ifdef CONFIG_ZEPHCORE_RADIO_LR2021
	#define ZC_RADIO_BW_MAX_KHZ   1000.0f
	#define ZC_RADIO_BW_RANGE_STR "7-1000"
#else
	#define ZC_RADIO_BW_MAX_KHZ   500.0f
	#define ZC_RADIO_BW_RANGE_STR "7-500"
#endif

/* The narrowest bandwidth each radio family has, as its whole-kHz name. */
#if defined(CONFIG_ZEPHCORE_RADIO_SX127X)
	#define ZC_RADIO_BW_FLOOR_KHZ 62U   /* loramac-node backend: 62.5, 125, 250, 500 */
#elif defined(CONFIG_ZEPHCORE_RADIO_LR2021)
	#define ZC_RADIO_BW_FLOOR_KHZ 31U   /* LR20xx: 31.25 kHz and up */
#elif defined(CONFIG_ZEPHCORE_RADIO_LR1110)
	#define ZC_RADIO_BW_FLOOR_KHZ 10U   /* LR11xx: 10.42 kHz and up */
#else
	#define ZC_RADIO_BW_FLOOR_KHZ 7U    /* SX126x: 7.81 kHz and up */
#endif

/* Is `khz` a bandwidth this build's radio has? LoRa bandwidths are a fixed
 * set and the adapter names them by their whole-kHz part (bw_khz_to_enum()):
 * 7.8 and 7.81 are 7, 62.5 is 62. A value in range but outside the set (42,
 * 100), or one the radio lacks, is refused by every setter and loader,
 * never run as 125 kHz. */
static inline bool zcRadioBwValid(float khz)
{
	if (!(khz >= ZC_RADIO_BW_MIN_KHZ && khz <= ZC_RADIO_BW_MAX_KHZ)) {
		return false;
	}
	if ((unsigned)khz < ZC_RADIO_BW_FLOOR_KHZ) {
		return false;
	}
	switch ((unsigned)khz) {
	case 7: case 10: case 15: case 20: case 31: case 41: case 62:
	case 125: case 250: case 500:
		return true;
#ifdef CONFIG_ZEPHCORE_RADIO_LR2021
	case 200: case 203: case 400: case 406: case 800: case 812: case 1000:
		return true;
#endif
	default:
		return false;
	}
}

#define TELEM_MODE_DENY            0
#define TELEM_MODE_ALLOW_FLAGS     1
#define TELEM_MODE_ALLOW_ALL       2

#define ADVERT_LOC_NONE       0
#define ADVERT_LOC_SHARE      1
#define ADVERT_LOC_PREFS      2

#define LOOP_DETECT_OFF       0
#define LOOP_DETECT_MINIMAL   1
#define LOOP_DETECT_MODERATE  2
#define LOOP_DETECT_STRICT    3

/* Adaptive-CAD detPeak offset range (levels from the family base): how far
 * the staircase or a manual offset may roam. Must match CAD_LEVEL_MIN/MAX in
 * adapters/radio/radio_common.h. */
#define CAD_OFFSET_MIN  (-8)
#define CAD_OFFSET_MAX  12

/* cad.ceiling, seconds (LLD 02 §27). */
#define CAD_CEILING_MIN_S      5
#define CAD_CEILING_MAX_S      59
#define CAD_CEILING_DEFAULT_S  15

/* leds_disabled in the server prefs layout sits in the byte that held
 * agc_reset_interval (offset 120), so it is magic-encoded: any other value is
 * a legacy AGC interval and decodes to LEDs on. */
#define LEDS_PREF_ON    0xA0
#define LEDS_PREF_OFF   0xA1

/* Number of LR2021 side-detector slots stored in prefs.  Matches the chip's
 * ConfigureSideDetectors limit of 3. */
#define EXTRA_SF_MAX    3

/* A quick-reply slot holds QUICK_REPLY_MAX_CHARS characters; Cyrillic is two
 * bytes in UTF-8, so QUICK_REPLY_LEN is 2*30+1. */
#define QUICK_REPLY_MAX_CHARS 30
#define QUICK_REPLY_LEN 61
#define QUICK_REPLY_SLOTS 7

struct NodePrefs {
	/* ---- Common fields (both roles) ---- */
	float airtime_factor;
	char node_name[32];
	/* ADR 0011 geofence fields sit in existing struct padding on purpose:
	 * NodePrefs rides in the static mesh object and companion DRAM is full,
	 * so it must not grow. Keep them in the holes if you touch this layout. */
	int32_t geo_lon_e7;
	double node_lat, node_lon;
	char password[16];
	float freq;
	int8_t tx_power_dbm;
	uint8_t disable_fwd;            // repeater: disable forwarding
	uint8_t advert_interval;        // stored as minutes / 2
	uint8_t flood_advert_interval;  // hours
	float rx_delay_base;
	float tx_delay_factor;
	char guest_password[16];
	float direct_tx_delay_factor;
	float backoff_multiplier;       // retired 2026-11-10 (ADR 0007); kept so the stored layout holds
	uint32_t guard;
	uint8_t sf;
	uint8_t cr;
	uint8_t allow_read_only;
	uint8_t multi_acks;
	float bw;
	uint8_t flood_max;
	uint8_t flood_max_unscoped;     // hop limit for un-scoped (ROUTE_TYPE_FLOOD) floods
	uint8_t flood_max_advert;       // hop limit for ADVERT floods (curbs advert churn)
	uint8_t interference_threshold;
	uint8_t leds_disabled;          // 1 = all LEDs off (heartbeat, unread, LoRa TX)
	uint8_t leds_radio_mode;        // LEDS_RADIO_* — activity LED source (0 = TX, as before)
	uint8_t leds_hb_mode;           // LEDS_HB_* — heartbeat LED behaviour (0 = all, as before)
	uint8_t led_brightness;         // 0-100, PWM-capable boards only; ZEPHCORE_LED_DEFAULT_BRIGHTNESS_PCT on a new node
	// Power saving
	uint8_t powersaving_enabled;
	/* 1 = powersaving_enabled is a real choice.  The field was stored but
	 * did nothing before ESP32 light sleep honoured it (2026-09-26), so a
	 * stored 0 without this marker takes the build's default once
	 * (powersaving_upgrade). */
	uint8_t powersaving_set;
	// GPS settings
	uint8_t gps_enabled;
	/* Servers only: 1 = gps_enabled is a real choice. Servers before
	 * slice 10 ran the GPS whatever gps_enabled said, so a prefs file
	 * without this marker is upgraded to gps_enabled = 1 once. */
	uint8_t gps_enabled_set;
	uint32_t gps_interval;          // in seconds
	/* Every board: duty intervals up to this (seconds) keep the GPS module's
	 * state between fixes, longer ones power it off fully. 0 = always off. */
	uint32_t gps_standby_max;
	uint8_t advert_loc_policy;
	/* `gps firstfix` (upstream's gps.ffix): seconds, 0 = no limit, -1 = Kconfig default */
	int32_t gps_first_fix;
	/* GPS guard (CONFIG_ZEPHCORE_GPS_GUARD), upstream's gps.fence / gps.guard */
	int32_t gps_fence;              // metres, 0 = off, -1 = Kconfig default
	uint8_t gps_guard;              // 1 = on
	uint32_t discovery_mod_timestamp;
	float adc_multiplier;
	char owner_info[120];
	uint8_t rx_boost;               // 1 = boosted RX gain (+3dB), 0 = power save
	uint8_t fem_rxgain;             // 1 = external FEM LNA active during RX, 0 = off (power save)
	uint8_t rx_duty_cycle;          // 1 = RX duty cycle, 0 = continuous RX
	/* RESERVED: formerly apc_enabled / apc_margin. Still read and written at
	 * their offsets in both legacy layouts; do not reuse. */
	uint8_t _reserved_apc_enabled;
	uint8_t _reserved_apc_margin;
	uint8_t meshtimesync;           // 1 = mesh time-sync clock correction on (MESHTIMESYNC_DEFAULT)
	uint8_t cad_auto;               // 1 = adaptive-CAD staircase acts on probe stats (default ON)
	int8_t cad_offset;              // operating detPeak offset from family base (CAD_OFFSET_MIN..MAX, -8..+12)
	uint8_t probe_interval;         // seconds between periodic radio measurements:
	                                // one noise-floor sample, and the CAD probe that
	                                // consumes it (0 = CAD probing off, default 15)
	uint8_t cad_busycap;            // faint-tolerance / airtime cap: raise detPeak once more than this %
	                                // of QUIET-MOMENT PROBES trip on a faint signal (0 = off, default 15).
	                                // Not "% of TX attempts deferred" -- probes are prefiltered to quiet
	                                // moments, so strong traffic never enters the statistic at all.
	/* LR2021 side detectors: extra spreading factors received concurrently
	 * with `sf`, on the same bandwidth.  Zero-terminated list — the first 0
	 * ends it, so an all-zero array means the feature is off (which is what
	 * every node upgrading from a build without this field has).  Every
	 * entry must be greater than `sf`, all distinct, spread <= 4; the
	 * driver rejects anything else.  Ignored on non-LR2021 radios. */
	uint8_t extra_sf[EXTRA_SF_MAX];

	/* Physical mounting orientation, both roles. display_rotate turns the panel
	 * 180 degrees where the panel supports it; input_rotate swaps the
	 * joystick/D-pad axes and is separate on purpose. */
	uint8_t display_rotate;         // 1 = panel rotated 180 degrees
	uint8_t input_rotate;           // 1 = joystick up/down and left/right swapped

	/* Display auto-off timeout in ms ("bl.timeout"): 0 keeps the
	 * backlight dark forever.  bl_window_ms remembers the window the
	 * user chose, so the BACKLIGHT toggle can bring it back after a 0. */
	uint32_t bl_timeout_ms;
	uint32_t bl_window_ms;

	/* Seconds without a press before the clock face covers the page
	 * ("clock.timeout", CONFIG_ZEPHCORE_UI_CLOCK_FACE); 0 = never. */
	uint16_t clock_timeout_s;

	/* PWM backlight brightness while lit, 1..100 % ("bl.brightness"). */
	uint8_t bl_brightness;

	/* Local minutes since midnight the night of night mode runs from / until
	 * ("night.start", "night.end"); equal = no night. */
	uint16_t night_start_min;
	uint16_t night_end_min;

	/* Night mode outside that window ("nightmode") and the PWM backlight's
	 * brightness then, 1..100 % ("bl.night"). */
	uint8_t night_mode;
	uint8_t bl_night;

	/* Alarm clocks ("alarm", CONFIG_ZEPHCORE_UI_ALARMS): a bit per alarm
	 * that is on; each one's local minute, repeat (ALARM_DAYS_*), tune and
	 * name (UTF-8, "" for "Будильник N"). */
	uint8_t alarm_on;
	/* A short chime at the top of every hour ("hourbeep"; prefs.json "chime"), not past the
	 * buzzer mute or night mode. */
	uint8_t chime;
	/* A snoozed alarm rings again after this many minutes ("clock.snooze"). */
	uint8_t snooze_min;
	uint16_t alarm_min[ALARM_COUNT];
	uint8_t alarm_days[ALARM_COUNT];
	uint8_t alarm_tune[ALARM_COUNT];
	char alarm_name[ALARM_COUNT][ALARM_NAME_SIZE];

	/* Charge light on a PWM backlight ("bl.charge",
	 * CONFIG_ZEPHCORE_UI_CHARGE_BREATH): CHARGE_LIGHT_*. */
	uint8_t charge_light;

	/* The clock face's time on a 12-hour clock with AM/PM, else 24-hour
	 * ("clock.format", CONFIG_ZEPHCORE_UI_CLOCK_FACE). */
	uint8_t clock_12h;

	/* The clock face's date as YYYY-MM-DD, else DD.MM.YYYY ("date.format"). */
	uint8_t date_iso;

	/* A watch lights its display on a wrist raise ("bl.wrist") and on a
	 * double tap ("bl.tap"). */
	uint8_t bl_wrist;
	uint8_t bl_tap;

	/* A watch counts the day's steps on its face ("steps"). */
	uint8_t steps;

	/* The v-contact notes sunrise and sunset at node_lat/lon ("sunset"). */
	uint8_t sun_notice;

	/* The time and the button actions in words, where built ("voice"). */
	uint8_t voice;
	/* The vibration motor's strength, 1..3 ("vibro"). */
	uint8_t vibro;

	/* Hours from UTC, -12..+14 in quarter hours (float, as upstream), applied
	 * only when formatting a clock for the local display. It must never reach
	 * RTCClock or any timestamp that leaves this node. See tz_offset.h. */
	float tz_offset;

	/* The family base detPeak that cad_offset was learned against (0 = never
	 * stored). Lets the firmware re-anchor the offset at boot when the driver's
	 * base table changes (LoRaRadio::setCadParams). */
	uint8_t cad_base;

	/* `cad.ceiling`: seconds a packet may be held back by LBT (from its first
	 * refusal) before it is sent without CAD, 5-59, default 15. */
	uint8_t cad_ceiling;

	/* `twin.guard` (repeater): 1 = do not forward a damaged copy of a flood
	 * already forwarded (helpers/TwinGuard.h). Default 1. */
	uint8_t twin_guard;

	/* ---- Companion-only fields ---- */
	uint8_t manual_add_contacts;
	uint8_t telemetry_mode_base;
	uint8_t telemetry_mode_loc;
	uint8_t telemetry_mode_env;
	uint32_t ble_pin;
	/* `set ble.name` (upstream's ble_name): the advertised BLE name, "" =
	 * "MeshCore-" + node name. Read at boot. */
	char ble_name[32];
	uint8_t buzzer_quiet;
	uint8_t autoadd_config;
	uint8_t client_repeat;          // 1 = offgrid mode (forward packets)
	/* MHz the device toggle left when it turned off-grid mode on, 0 = none.
	 * Only meaningful while off-grid mode is on (helpers/OffgridPolicy.h). */
	float offgrid_home_freq;
	uint8_t path_hash_mode;         // path mode 0-2
	uint8_t autoadd_max_hops;       // 0 = no limit, N = up to N-1 hops
	uint8_t loop_detect;            // LOOP_DETECT_{OFF,MINIMAL,MODERATE,STRICT}
	char default_scope_name[31];    // companion: default flood scope region name ("" = null)
	uint8_t default_scope_key[16];  // companion: default flood scope TransportKey
	uint8_t ble_disabled;           // 1 = BLE advertising off
	uint8_t display_brightness;     // 0 = default (100%), else 10–100
	uint8_t wake_on_msg;            // 0 = don't wake display on message, 1 = wake (default)
	uint16_t screen_off_secs;       // 0 = default (Kconfig), else 5–300
	uint16_t auto_shutdown_mv;      // low-batt auto-shutdown threshold; 0 = off, else AUTO_SHUTDOWN_FLOOR_MV–4200
	/* 1 = auto_shutdown_mv is a choice made after the default moved from
	 * 3300 to 3200 mV; a stored 3300 without it is the old default and
	 * becomes 3200 once (PrefsJson, the legacy loader). */
	uint8_t auto_shutdown_set;
	uint8_t v_contact_enabled;      // v-contact (loopback admin chat via BLE/USB); 1 = on (default)
	uint16_t v_battery_alert_mv;    // 0 = alert off; 0xFFFF = board default (auto_shutdown+200); else mV
	/* App-owned ContactInfo.flags byte for the v-contact.  The v-contact never
	 * enters the contacts table, so it has no record to hold the flags the app
	 * sets via CMD_ADD_UPDATE_CONTACT -- bit 0 is the 'favourite' star, the
	 * upper bits are telemetry permissions.  Kept here so a toggle survives
	 * reconnects and reboots instead of being echoed back as 0. */
	uint8_t v_contact_flags;
	/* The WiFi companion's network (upstream's wifi_ssid / wifi_pwd /
	 * wifi_enabled). Stored by every companion build, WiFi or not, so moving
	 * between firmware never drops a saved network. */
	char wifi_ssid[33];
	char wifi_pwd[64];
	uint8_t wifi_enabled;           // 1 = join wifi_ssid when set (upstream default)

	/* ShadoW companion settings. Stored only under prefs.json/zc. */
	int16_t ui_timezone_offset_minutes;
	uint8_t auto_shutdown_emergency;
	uint16_t tracking_interval_minutes;
	char tracking_group_name[32];
	uint8_t tracking_private;          /* ZEPHCORE: the group carries a custom key */
	char tracking_group_key_hex[33];   /* ZEPHCORE: the key, so the channel can be rebuilt */
	/* ZEPHCORE: the SOS group (default #sos) and the alerts group, which
	 * takes the auto-shutdown message (default #zephcore); each like the
	 * tracking group: "#name" public, a bare name private with its key. */
	char sos_group_name[32];
	uint8_t sos_private;
	char sos_group_key_hex[33];
	char alerts_group_name[32];
	uint8_t alerts_private;
	char alerts_group_key_hex[33];
	/* ZEPHCORE: groups joined (`<group> join y`) whose join slip is still
	 * to be posted to them after the restart: GROUP_ANNOUNCE_* bits. */
	uint8_t group_announce;
	uint16_t nav_report_interval_min;  /* ZEPHCORE: NAV vContact report cadence */
	uint8_t nav_telemetry_enabled;     /* ZEPHCORE: NAV LoRa reports to the tracking group */
	uint16_t nav_telemetry_interval_min;
	uint8_t fall_sensitivity;
	uint8_t fall_enabled;
	int32_t geo_lat_e7; /* ADR 0011, padding hole — see geo_lon_e7 */
	/* GPS HOME waypoint list: slot 0 is always named GPS HOME and is the
	 * default selection; names of slots 1..9 are theirs to keep or change. */
	double home_lat[10];
	double home_lon[10];
	uint8_t home_saved[10];
	char home_name[10][12];
	/* ADR 0011, tail padding — see geo_lon_e7. geo_radius_m is meters,
	 * 0 on flash means "unset" (defaulted); geo_on persists the toggle. The
	 * last-in/out stamps (unix seconds, 0 = none) live after the tail pad —
	 * the struct grew by 8 B once the offline-queue cut freed the DRAM. */
	uint16_t geo_radius_m;
	uint8_t geo_saved;
	uint8_t geo_on;
	uint32_t geo_last_in_utc;
	uint32_t geo_last_out_utc;
	/* geo log day stats: UTC day number (epoch/86400), seconds outside the
	 * zone that day, and the in/out event counters. */
	uint32_t geo_stat_day;
	uint32_t geo_out_sec;
	uint16_t geo_stat_in;
	uint16_t geo_stat_out;
	/* `chargewait on` on the repeaters (helpers/ChargeWaitPolicy.h): below
	 * chargewait_mv the node parks forwarding, GPS, LEDs and the buzzer
	 * until the cell recovers. chargewait_saved / chargewait_buzzer hold what
	 * was on before, so a reboot in the middle still restores it. */
	uint16_t chargewait_mv;
	uint8_t chargewait_on;
	uint8_t chargewait_active;
	uint8_t chargewait_saved;
	uint8_t chargewait_buzzer;
	uint32_t chargewait_since;      // RTC seconds when the wait began, 0 = unknown
	/* `autoshutdown.threshold`: the cutoff `autoshutdown on` applies; equals
	 * auto_shutdown_mv while it is on (AUTO_SHUTDOWN_FLOOR_MV–4200). */
	uint16_t auto_shutdown_threshold_mv;
	uint8_t room_posts;             // room server `room.posts`: posts kept, 0 = the default (32)

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	/* Quick replies for the message feed: short canned phrases sent
	 * without typing.  The presets are a starting point only - every
	 * slot is the user's to overwrite.  A slot holds 30 Cyrillic
	 * characters ("Буду позже" is 10 of them): two bytes each in UTF-8,
	 * hence QUICK_REPLY_LEN with the NUL.  A screenless build has no
	 * feed to send them from and no RAM to spare for them. */
	char quick_reply[QUICK_REPLY_SLOTS][QUICK_REPLY_LEN];
#endif
};

/* The lit window: the live one while the backlight is on, else the one
 * "bl on" brings back (the board default when none was kept). */
static inline uint32_t backlightWindowMs(const NodePrefs& prefs)
{
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY_AUTO_OFF_MS) && CONFIG_ZEPHCORE_UI_DISPLAY_AUTO_OFF_MS > 0
	constexpr uint32_t default_ms = CONFIG_ZEPHCORE_UI_DISPLAY_AUTO_OFF_MS;
#else
	constexpr uint32_t default_ms = 10000;
#endif
	if (prefs.bl_timeout_ms != 0) {
		return prefs.bl_timeout_ms;
	}
	return prefs.bl_window_ms != 0 ? prefs.bl_window_ms : default_ms;
}

static inline uint32_t setBacklightEnabled(NodePrefs& prefs, bool enabled)
{
	if (!enabled) {
		if (prefs.bl_timeout_ms != 0) {
			prefs.bl_window_ms = prefs.bl_timeout_ms;
			prefs.bl_timeout_ms = 0;
		}
	} else if (prefs.bl_timeout_ms == 0) {
		prefs.bl_timeout_ms = backlightWindowMs(prefs);
	}
	return prefs.bl_timeout_ms;
}

#ifdef CONFIG_ZEPHCORE_UI_BACKLIGHT_DEFAULT_PCT
#define BL_BRIGHTNESS_DEFAULT CONFIG_ZEPHCORE_UI_BACKLIGHT_DEFAULT_PCT
#else
#define BL_BRIGHTNESS_DEFAULT 100
#endif
/* The night backlight: dim enough for a dark room. */
#define BL_NIGHT_DEFAULT 10

/* The CLOCK page's night brightness: 5 -> 10 -> 20 -> 30 -> 50 -> 5 %. From
 * a level set by "bl.night" it goes to the next step above it. */
static inline uint8_t stepNightLevel(NodePrefs& prefs)
{
	static const uint8_t steps[] = { 5, 10, 20, 30, 50 };

	for (uint8_t step : steps) {
		if (step > prefs.bl_night) {
			prefs.bl_night = step;
			return step;
		}
	}
	prefs.bl_night = steps[0];
	return steps[0];
}

#define CHARGE_LIGHT_FADE 0	/* breathing */
#define CHARGE_LIGHT_ON   1	/* lit all the time */
#define CHARGE_LIGHT_OFF  2	/* dark */
#define CHARGE_LIGHT_MAX  CHARGE_LIGHT_OFF

/* The clock settings' Backlight -> Timeout: the lit window steps 3, 5, 10,
 * 15, 20, 30, 60 s and round, from the next step above the current one.
 * Kept in bl_window_ms while the backlight is off. Returns the new window,
 * ms. */
static inline uint32_t stepBacklightWindow(NodePrefs& prefs)
{
	uint32_t next_s = bl_window_next_s(backlightWindowMs(prefs) / 1000U);

	if (next_s == 0) {
		next_s = bl_window_next_s(0);
	}
	prefs.bl_window_ms = next_s * 1000U;
	if (prefs.bl_timeout_ms != 0) {
		prefs.bl_timeout_ms = prefs.bl_window_ms;
	}
	return prefs.bl_window_ms;
}

/* The BACKLIGHT page without PWM: off -> 3, 5, 10, 15, 20, 30, 60 s -> off,
 * the presets of stepBacklightWindow(). From a window set by "bl.timeout" it
 * goes to the next preset above it. Returns the lit window, 0 when it
 * switched the backlight off. */
static inline uint32_t stepBacklightTimeout(NodePrefs& prefs)
{
	if (prefs.bl_timeout_ms == 0) {
		prefs.bl_timeout_ms = bl_window_next_s(0) * 1000U;
		prefs.bl_window_ms = prefs.bl_timeout_ms;
		return prefs.bl_timeout_ms;
	}
	if (bl_window_next_s(prefs.bl_timeout_ms / 1000U) == 0) {
		return setBacklightEnabled(prefs, false);
	}
	return stepBacklightWindow(prefs);
}

/* The CLOCK page's Watchface -> Timeout: the clock face delay steps off (0),
 * 5, 10, 15, 20, 30, 45, 60, 120, 300 s and round, from the next step above
 * the current one. Returns the new delay, s. */
static inline uint16_t stepClockFaceTimeout(NodePrefs& prefs)
{
	static const uint16_t steps_s[] = { 5, 10, 15, 20, 30, 45, 60, 120, 300 };
	uint16_t next_s = 0;

	for (uint16_t s : steps_s) {
		if (s > prefs.clock_timeout_s) {
			next_s = s;
			break;
		}
	}
	prefs.clock_timeout_s = next_s;
	return next_s;
}

/* The BACKLIGHT page on a PWM backlight: off -> 10 -> 20 ... 100 % -> off.
 * From a level set by "bl.brightness" it goes to the next step above it.
 * Returns the lit window, 0 when it switched the backlight off. */
static inline uint32_t stepBacklightLevel(NodePrefs& prefs)
{
	if (prefs.bl_timeout_ms == 0) {
		prefs.bl_brightness = 10;
		return setBacklightEnabled(prefs, true);
	}
	if (prefs.bl_brightness >= 100) {
		return setBacklightEnabled(prefs, false);
	}
	prefs.bl_brightness = (uint8_t)((prefs.bl_brightness / 10 + 1) * 10);
	return prefs.bl_timeout_ms;
}

/* Range guards for prefs that came off flash: a blob can be intact and
 * semantically wrong, and several fields make a node look bricked then.
 * Called by both prefs decoders. Fields whose whole range is legal are left
 * alone. */
template <typename T>
static inline T clampPref(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* Floats need the NaN test spelled out: every comparison against NaN is false,
 * so a plain clamp passes it straight through. */
template <typename T>
static inline T sanePrefFloat(T v, T lo, T hi, T fallback) {
	if (v != v || v < lo || v > hi) return fallback;
	return v;
}

/* Largest airtime factor a setter or the loader accepts (10 % duty cycle). */
#define ZC_AIRTIME_FACTOR_MAX 9.0f
/* Default airtime factor: 50 % duty cycle. */
#define ZC_AIRTIME_FACTOR_DEFAULT 1.0f

/* Duty cycle in whole percent for an airtime factor: 100 / (af + 1), rounded
 * to nearest and never under 1, since 0 means "no limit" to the Dispatcher. */
static inline uint8_t zcDutyCyclePercent(float af) {
	float pct = 100.0f / (af + 1.0f) + 0.5f;
	if (!(pct >= 1.0f)) return 1;
	return pct >= 100.0f ? (uint8_t)100 : (uint8_t)pct;
}

/* A byte that is neither 0 nor 1 carries no user intent — take the default
 * rather than clamping, which would round every garbage value up to "on". */
template <typename T>
static inline T saneBool(T v, T fallback) { return (v == 0 || v == 1) ? v : fallback; }

/* Same idea as saneBool for a small enum: anything outside 0..max carries no
 * user intent, so fall back to 0 — which every LEDS_* enum defines as the
 * behaviour the firmware had before the setting existed. */
static inline uint8_t saneEnum(uint8_t v, uint8_t max) { return (v <= max) ? v : 0; }

/* The GPS duty interval, in the one range every setter and the GPS manager
 * share: 0 = always on, else 10 s to 1 week (safely below the ms overflow). */
/* The auto-shutdown default before 2026-09-25 (now 3200 mV): a stored
 * 3300 without auto_shutdown_set is migrated (auto_shutdown_upgrade). */
#define AUTO_SHUTDOWN_OLD_DEFAULT_MV 3300
/* On for the companion; the server roles (repeater, room server) start with
 * the board's server default, 0 (off) unless its board.conf sets one, and the
 * owner changes it with `autoshutdown on|off` and `autoshutdown.threshold`. */
#if defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && defined(CONFIG_ZEPHCORE_ROLE_COMPANION)
#define AUTO_SHUTDOWN_DEFAULT_MV CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS
#elif defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && \
	defined(CONFIG_ZEPHCORE_SERVER_AUTO_SHUTDOWN_MILLIVOLTS)
#define AUTO_SHUTDOWN_DEFAULT_MV CONFIG_ZEPHCORE_SERVER_AUTO_SHUTDOWN_MILLIVOLTS
#else
#define AUTO_SHUTDOWN_DEFAULT_MV 0
#endif
/* The lowest cutoff the CLI accepts (the board's, Kconfig). */
#ifdef CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MIN_MILLIVOLTS
#define AUTO_SHUTDOWN_MIN_MV CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MIN_MILLIVOLTS
#else
#define AUTO_SHUTDOWN_MIN_MV 2800
#endif
/* The lowest `autoshutdown.threshold`: the board's floor on the companion,
 * 2500 mV on the server roles whatever the cell profile. */
#ifdef CONFIG_ZEPHCORE_ROLE_COMPANION
#define AUTO_SHUTDOWN_FLOOR_MV AUTO_SHUTDOWN_MIN_MV
#else
#define AUTO_SHUTDOWN_FLOOR_MV 2500
#endif
/* The default `autoshutdown.threshold`; the floor on the server roles. */
#define AUTO_SHUTDOWN_ON_MV (AUTO_SHUTDOWN_DEFAULT_MV > 0 ? AUTO_SHUTDOWN_DEFAULT_MV : AUTO_SHUTDOWN_MIN_MV)
/* `chargewait.threshold` until one is set (the board's, Kconfig); same
 * range as autoshutdown. */
#ifdef CONFIG_ZEPHCORE_CHARGE_WAIT_DEFAULT_MILLIVOLTS
#define CHARGE_WAIT_DEFAULT_MV CONFIG_ZEPHCORE_CHARGE_WAIT_DEFAULT_MILLIVOLTS
#else
#define CHARGE_WAIT_DEFAULT_MV 3400
#endif
/* The threshold follows the cutoff while auto-shutdown is on, and is kept
 * in range while it is off (a file from before the threshold existed). */
static inline void auto_shutdown_sync_threshold(NodePrefs *p) {
	if (p->auto_shutdown_mv != 0) {
		p->auto_shutdown_threshold_mv = p->auto_shutdown_mv;
	} else if (p->auto_shutdown_threshold_mv < AUTO_SHUTDOWN_FLOOR_MV) {
		p->auto_shutdown_threshold_mv = AUTO_SHUTDOWN_FLOOR_MV;
	} else if (p->auto_shutdown_threshold_mv > 4200) {
		p->auto_shutdown_threshold_mv = AUTO_SHUTDOWN_ON_MV;
	}
}

static inline void auto_shutdown_upgrade(NodePrefs *p) {
#if defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS > 0
	if (!p->auto_shutdown_set && p->auto_shutdown_mv == AUTO_SHUTDOWN_OLD_DEFAULT_MV) {
		p->auto_shutdown_mv = AUTO_SHUTDOWN_DEFAULT_MV;
	}
#endif
	p->auto_shutdown_set = 1;
	auto_shutdown_sync_threshold(p);
}

/* `powersaving` gates ESP32 light sleep (helpers/pm_esp32_wake.c).  On a
 * light-sleep repeater or room server the default is on: those builds slept
 * unconditionally before the switch existed, and the stored 0 carried no
 * intent.  Elsewhere, light-sleep companions included, it is upstream's
 * default, off. */
#if defined(CONFIG_PM) && defined(CONFIG_SOC_FAMILY_ESPRESSIF_ESP32) && \
	!defined(CONFIG_ZEPHCORE_ROLE_COMPANION)
#define POWERSAVING_DEFAULT 1
#else
#define POWERSAVING_DEFAULT 0
#endif
static inline void powersaving_upgrade(NodePrefs *p) {
	if (!p->powersaving_set && p->powersaving_enabled == 0) {
		p->powersaving_enabled = POWERSAVING_DEFAULT;
	}
	p->powersaving_set = 1;
}

#define GPS_INTERVAL_MIN_SEC 10u
#define GPS_INTERVAL_MAX_SEC 604800u
#define GPS_STANDBY_MAX_DEFAULT_SEC 3600u
static inline uint32_t clampGpsInterval(uint32_t sec) {
	if (sec == 0) return 0;
	if (sec < GPS_INTERVAL_MIN_SEC) return GPS_INTERVAL_MIN_SEC;
	return (sec > GPS_INTERVAL_MAX_SEC) ? GPS_INTERVAL_MAX_SEC : sec;
}

/* GROUP_ANNOUNCE_*: the groups owed a join slip after a restart. */
#define GROUP_ANNOUNCE_TRACKING 0x01
#define GROUP_ANNOUNCE_SOS      0x02
#define GROUP_ANNOUNCE_ALERTS   0x04
#define GROUP_ANNOUNCE_ALL      0x07

/* A "#name" group derives its key from the name (public); any other name
 * carries a custom key (private group). Both need a usable name (32 bytes
 * with the NUL); a bad one falls back to the public default. */
static inline void sanitizeGroupPref(char *name, uint8_t *is_private, const char *def)
{
	name[31] = '\0';
	if (name[0] == '\0' || (name[0] == '#' && name[1] == '\0') ||
	    strchr(name, '\r') != nullptr || strchr(name, '\n') != nullptr) {
		strcpy(name, def);
		*is_private = 0;
	}
	if (*is_private > 1) {
		*is_private = 1;
	}
}

static inline void sanitizeNodePrefs(NodePrefs* p) {
	p->node_name[sizeof(p->node_name) - 1] = '\0';
	p->password[sizeof(p->password) - 1] = '\0';
	p->guest_password[sizeof(p->guest_password) - 1] = '\0';
	p->owner_info[sizeof(p->owner_info) - 1] = '\0';
	p->default_scope_name[sizeof(p->default_scope_name) - 1] = '\0';
	p->wifi_ssid[sizeof(p->wifi_ssid) - 1] = '\0';
	p->wifi_pwd[sizeof(p->wifi_pwd) - 1] = '\0';
	p->tracking_group_name[sizeof(p->tracking_group_name) - 1] = '\0';
	p->sos_group_name[sizeof(p->sos_group_name) - 1] = '\0';
	p->alerts_group_name[sizeof(p->alerts_group_name) - 1] = '\0';
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	for (size_t i = 0; i < sizeof(p->quick_reply) / sizeof(p->quick_reply[0]); i++) {
		p->quick_reply[i][sizeof(p->quick_reply[i]) - 1] = '\0';
	}
#endif
	p->wifi_enabled = saneBool(p->wifi_enabled, (uint8_t)1);

	p->airtime_factor = sanePrefFloat(p->airtime_factor, 0.0f, ZC_AIRTIME_FACTOR_MAX, ZC_AIRTIME_FACTOR_DEFAULT);
	p->rx_delay_base  = sanePrefFloat(p->rx_delay_base, 0.0f, 3600.0f, 0.0f);
	p->adc_multiplier = sanePrefFloat(p->adc_multiplier, 0.0f, 30000.0f, 0.0f);
	p->offgrid_home_freq = sanePrefFloat(p->offgrid_home_freq, ZC_RADIO_FREQ_MIN_MHZ,
					      ZC_RADIO_FREQ_MAX_MHZ, 0.0f);
	/* Unused since the reactive backoff was retired; still sanitised and
	 * stored so older firmware reads a valid value after a downgrade. */
	p->backoff_multiplier = sanePrefFloat(p->backoff_multiplier, 0.0f, 2.0f, 0.2f);
	p->node_lat = sanePrefFloat(p->node_lat, -90.0, 90.0, 0.0);
	p->node_lon = sanePrefFloat(p->node_lon, -180.0, 180.0, 0.0);
	for (int i = 0; i < 10; i++) {
		p->home_lat[i] = sanePrefFloat(p->home_lat[i], -90.0, 90.0, 0.0);
		p->home_lon[i] = sanePrefFloat(p->home_lon[i], -180.0, 180.0, 0.0);
		p->home_saved[i] = p->home_saved[i] ? 1 : 0;
		p->home_name[i][sizeof(p->home_name[i]) - 1] = '\0';
	}
	strcpy(p->home_name[0], "GPS HOME");
	p->geo_lat_e7 = clampPref<int32_t>(p->geo_lat_e7, -900000000, 900000000);
	p->geo_lon_e7 = clampPref<int32_t>(p->geo_lon_e7, -1800000000, 1800000000);
	p->geo_saved = p->geo_saved ? 1 : 0;
	p->geo_on = p->geo_on ? 1 : 0;
	/* 0 means "unset", so it falls back to the default zone rather than to
	 * the clamp floor. */
	if (p->geo_radius_m == 0) {
		p->geo_radius_m = GEO_RADIUS_M_DEFAULT;
	} else {
		p->geo_radius_m = clampPref<uint16_t>(p->geo_radius_m,
						     GEO_RADIUS_M_MIN,
						     GEO_RADIUS_M_MAX);
	}

	p->chargewait_on     = saneBool<uint8_t>(p->chargewait_on, 0);
	p->chargewait_active = saneBool<uint8_t>(p->chargewait_active, 0);
	if (p->chargewait_mv < AUTO_SHUTDOWN_MIN_MV || p->chargewait_mv > 4200) {
		p->chargewait_mv = CHARGE_WAIT_DEFAULT_MV;
	}

	p->cr           = clampPref<uint8_t>(p->cr, 5, 8);
	p->tx_power_dbm = clampPref<int8_t>(p->tx_power_dbm, -9, 30);
#ifdef CONFIG_ZEPHCORE_MAX_TX_POWER_DBM
	if (p->tx_power_dbm > CONFIG_ZEPHCORE_MAX_TX_POWER_DBM) {
		p->tx_power_dbm = (int8_t)CONFIG_ZEPHCORE_MAX_TX_POWER_DBM;
	}
#endif

	/* Booleans and enums fall back to a safe value rather than being clamped
	 * to their maximum: clamping is the wrong direction for anything that
	 * grants a permission, hides the node, or turns a radio mode on.  A byte
	 * that is neither 0 nor 1 carries no user intent, so the fallback is
	 * simply the field's own default. */
	p->client_repeat       = saneBool<uint8_t>(p->client_repeat, 0);
	p->manual_add_contacts = saneBool<uint8_t>(p->manual_add_contacts, 0);
	p->multi_acks          = saneBool<uint8_t>(p->multi_acks, 1);
	p->buzzer_quiet        = saneEnum(p->buzzer_quiet, 3);
	p->gps_enabled         = saneBool<uint8_t>(p->gps_enabled, 0);
	p->gps_enabled_set     = saneBool<uint8_t>(p->gps_enabled_set, 0);
	p->gps_guard           = saneBool<uint8_t>(p->gps_guard, 1);
	if (p->gps_fence < -1 || p->gps_fence > 20000000) p->gps_fence = -1;
	if (p->gps_first_fix < -1 || p->gps_first_fix > 86400) p->gps_first_fix = -1;
	p->auto_shutdown_set   = saneBool<uint8_t>(p->auto_shutdown_set, 0);
	p->rx_duty_cycle       = saneBool<uint8_t>(p->rx_duty_cycle, 0);
	p->leds_disabled       = saneBool<uint8_t>(p->leds_disabled, 0);
	p->leds_radio_mode     = saneEnum(p->leds_radio_mode, LEDS_RADIO_MAX);
	p->leds_hb_mode        = saneEnum(p->leds_hb_mode, LEDS_HB_MAX);
	p->led_brightness      = clampPref<uint8_t>(p->led_brightness, 0, 100);
	p->meshtimesync        = saneBool<uint8_t>(p->meshtimesync, MESHTIMESYNC_DEFAULT);
	/* Fallback must be the initNodePrefs() default (ON).  It was 0, so a byte
	 * that was neither 0 nor 1 silently switched adaptive CAD off instead of
	 * restoring the default — left over from when the default was dry-run. */
	p->cad_auto            = saneBool<uint8_t>(p->cad_auto, 1);
	p->allow_read_only     = saneBool<uint8_t>(p->allow_read_only, 0);
	p->powersaving_enabled = saneBool<uint8_t>(p->powersaving_enabled, POWERSAVING_DEFAULT);
	p->powersaving_set     = saneBool<uint8_t>(p->powersaving_set, 0);
	p->display_rotate      = saneBool<uint8_t>(p->display_rotate, 0);
	p->input_rotate        = saneBool<uint8_t>(p->input_rotate, 0);
	p->fall_enabled        = saneBool<uint8_t>(p->fall_enabled, 0);
	p->bl_timeout_ms       = clampPref<uint32_t>(p->bl_timeout_ms, 0, 3600000);
	p->bl_window_ms        = clampPref<uint32_t>(p->bl_window_ms, 0, 3600000);
	p->clock_timeout_s     = clampPref<uint16_t>(p->clock_timeout_s, 0, 3600);
	if (p->bl_brightness == 0 || p->bl_brightness > 100) p->bl_brightness = BL_BRIGHTNESS_DEFAULT;
	p->night_start_min     = clampPref<uint16_t>(p->night_start_min, 0, 1439);
	p->night_end_min       = clampPref<uint16_t>(p->night_end_min, 0, 1439);
	p->night_mode          = saneBool<uint8_t>(p->night_mode, 0);
	if (p->snooze_min < ALARM_SNOOZE_MIN || p->snooze_min > ALARM_SNOOZE_MAX) {
		p->snooze_min = ALARM_SNOOZE_DEFAULT;
	}
	p->alarm_on           &= (uint8_t)((1U << ALARM_COUNT) - 1U);
	for (int i = 0; i < ALARM_COUNT; i++) {
		p->alarm_min[i]  = clampPref<uint16_t>(p->alarm_min[i], 0, 1439);
		p->alarm_days[i] &= ALARM_DAYS_DAILY;
		if (p->alarm_tune[i] >= ALARM_TUNES) p->alarm_tune[i] = 0;
		p->alarm_name[i][ALARM_NAME_SIZE - 1] = '\0';
	}
	if (p->bl_night == 0 || p->bl_night > 100) p->bl_night = BL_NIGHT_DEFAULT;
	if (p->charge_light > CHARGE_LIGHT_MAX) p->charge_light = CHARGE_LIGHT_FADE;
	p->clock_12h           = saneBool<uint8_t>(p->clock_12h, 0);
	p->date_iso            = saneBool<uint8_t>(p->date_iso, 0);
	p->bl_wrist            = saneBool<uint8_t>(p->bl_wrist, 0);
	p->bl_tap              = saneBool<uint8_t>(p->bl_tap, 0);
	p->steps               = saneBool<uint8_t>(p->steps, 0);
	p->sun_notice          = saneBool<uint8_t>(p->sun_notice, 1);
	p->voice               = saneBool<uint8_t>(p->voice, 1);
	p->vibro               = (p->vibro >= 1 && p->vibro <= 3) ? p->vibro : 1;
	p->chime               = saneBool<uint8_t>(p->chime, 0);
	/* Defaults that are on, not off. */
	p->rx_boost            = saneBool<uint8_t>(p->rx_boost, 1);
	p->fem_rxgain          = saneBool<uint8_t>(p->fem_rxgain, 1);
	p->wake_on_msg         = saneBool<uint8_t>(p->wake_on_msg, 1);
	p->v_contact_enabled   = saneBool<uint8_t>(p->v_contact_enabled, 1);
	p->auto_shutdown_emergency = saneBool<uint8_t>(p->auto_shutdown_emergency, 1);
	/* Never let a corrupt byte take the radio off the air or hide BLE — both
	 * remove the only ways left to fix the node. */
	p->ble_disabled        = saneBool<uint8_t>(p->ble_disabled, 0);
	p->twin_guard          = saneBool<uint8_t>(p->twin_guard, 1);

	/* Permission and privacy enums: out of range means deny/withhold. */
	if (p->telemetry_mode_base > TELEM_MODE_ALLOW_ALL) p->telemetry_mode_base = TELEM_MODE_DENY;
	if (p->telemetry_mode_loc  > TELEM_MODE_ALLOW_ALL) p->telemetry_mode_loc  = TELEM_MODE_DENY;
	if (p->telemetry_mode_env  > TELEM_MODE_ALLOW_ALL) p->telemetry_mode_env  = TELEM_MODE_DENY;
	if (p->advert_loc_policy   > ADVERT_LOC_PREFS)     p->advert_loc_policy   = ADVERT_LOC_NONE;

	if (p->loop_detect    > LOOP_DETECT_STRICT) p->loop_detect    = LOOP_DETECT_MINIMAL;
	/* Fallback must be the initNodePrefs() default (1 = 2-byte hashes). It was
	 * 0, so a corrupt byte silently dropped the node to 1-byte path hashes --
	 * a value no role defaults to, and one the CLI would not report as the
	 * default either. */
	if (p->path_hash_mode > 2)                  p->path_hash_mode = 1;
	p->autoadd_max_hops    = clampPref<uint8_t>(p->autoadd_max_hops, 0, 64);
	p->flood_max           = clampPref<uint8_t>(p->flood_max, 0, 64);
	p->flood_max_unscoped  = clampPref<uint8_t>(p->flood_max_unscoped, 0, 64);
	p->flood_max_advert    = clampPref<uint8_t>(p->flood_max_advert, 0, 64);
	p->cad_busycap         = clampPref<uint8_t>(p->cad_busycap, 0, 90);
	/* The default, not the boundary: there is no "off" to mistake it for. */
	if (p->cad_ceiling < CAD_CEILING_MIN_S || p->cad_ceiling > CAD_CEILING_MAX_S) {
		p->cad_ceiling = CAD_CEILING_DEFAULT_S;
	}
	/* Neutral, not the boundary — a garbage offset is not a request to run
	 * the CAD staircase at one end of its range. */
	if (p->cad_offset < CAD_OFFSET_MIN || p->cad_offset > CAD_OFFSET_MAX) p->cad_offset = 0;
	/* UTC, not a boundary zone, for a value that carries no user intent;
	 * an in-range value snaps to the nearest quarter hour. */
	p->tz_offset = tz_offset_sanitize(p->tz_offset);
	if (p->ui_timezone_offset_minutes < -1439 || p->ui_timezone_offset_minutes > 1439) {
#ifdef CONFIG_ZEPHCORE_UI_TIMEZONE_OFFSET_MINUTES
		p->ui_timezone_offset_minutes = CONFIG_ZEPHCORE_UI_TIMEZONE_OFFSET_MINUTES;
#else
		p->ui_timezone_offset_minutes = 300;
#endif
	}
	if (p->tracking_interval_minutes < 5) p->tracking_interval_minutes = 5;
	/* 0 = off: no vContact nav notices at all. */
	if (p->nav_report_interval_min > 1440) {
		p->nav_report_interval_min = 1;
	}
	if (p->nav_telemetry_interval_min < 5) p->nav_telemetry_interval_min = 5;
	if (p->fall_sensitivity < 1 || p->fall_sensitivity > 5) p->fall_sensitivity = 3;
	sanitizeGroupPref(p->tracking_group_name, &p->tracking_private, "#tracks");
	sanitizeGroupPref(p->sos_group_name, &p->sos_private, "#sos");
	sanitizeGroupPref(p->alerts_group_name, &p->alerts_private, "#zephcore");
	p->group_announce &= GROUP_ANNOUNCE_ALL;
	if (p->probe_interval != 0 && p->probe_interval < 10) p->probe_interval = 10;

	/* 6-digit BLE passkey — anything else is rejected at pairing time and
	 * leaves no way back in over BLE. */
	if (p->ble_pin > 999999) p->ble_pin = 0;
	/* 0 is always-on, so a corrupt value clamps to the week, not to 0. */
	p->gps_interval = clampGpsInterval(p->gps_interval);
	if (p->gps_standby_max > GPS_INTERVAL_MAX_SEC) p->gps_standby_max = GPS_INTERVAL_MAX_SEC;
	/* 0 = board/Kconfig default on both, else the range the UI offers. */
	if (p->display_brightness != 0) p->display_brightness = clampPref<uint8_t>(p->display_brightness, 10, 100);
	if (p->screen_off_secs != 0) p->screen_off_secs = clampPref<uint16_t>(p->screen_off_secs, 5, 300);
	/* 0 = off.  Above the cell range it powers the node off the moment it
	 * boots, the one that looks like a dead device; a cutoff saved under the
	 * floor rises to it and stays on. */
	if (p->auto_shutdown_mv != 0 && p->auto_shutdown_mv < AUTO_SHUTDOWN_FLOOR_MV) {
		p->auto_shutdown_mv = AUTO_SHUTDOWN_FLOOR_MV;
	} else if (p->auto_shutdown_mv > 4200) {
		p->auto_shutdown_mv = AUTO_SHUTDOWN_DEFAULT_MV;
	}
	auto_shutdown_sync_threshold(p);
}

static inline void initNodePrefs(NodePrefs* prefs) {
	memset(prefs, 0, sizeof(NodePrefs));
	prefs->airtime_factor = ZC_AIRTIME_FACTOR_DEFAULT;  /* duty% = 100 / (af + 1) → 50% */
	prefs->node_lat = 0.0;
	prefs->node_lon = 0.0;
#ifdef CONFIG_ZEPHCORE_ADMIN_PASSWORD
	strncpy(prefs->password, CONFIG_ZEPHCORE_ADMIN_PASSWORD, sizeof(prefs->password) - 1);
#else
	strcpy(prefs->password, "password");
#endif
#ifdef CONFIG_ZEPHCORE_GUEST_PASSWORD
	strncpy(prefs->guest_password, CONFIG_ZEPHCORE_GUEST_PASSWORD, sizeof(prefs->guest_password) - 1);
#endif
	/* Radio params */
	prefs->freq = mesh::LoRaConfig::FREQ_MHZ;
	prefs->bw = mesh::LoRaConfig::BANDWIDTH_KHZ;
	prefs->sf = mesh::LoRaConfig::SPREADING_FACTOR;
	prefs->cr = mesh::LoRaConfig::CODING_RATE;   /* 5-8 = CR 4/5 through 4/8 */
	prefs->tx_power_dbm = mesh::LoRaConfig::TX_POWER_DBM;
	prefs->disable_fwd = 0;
#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BASE)
	prefs->advert_interval = 90;      // 180 minutes (stored as minutes / 2)
	prefs->flood_advert_interval = 24;  // hours
#else
	prefs->advert_interval = 0;       // 0 = periodic local advert off; else minutes = value * 2
	prefs->flood_advert_interval = 47;  // hours
#endif
	prefs->rx_delay_base = 0.0f;
	/* Unused (reactive backoff retired); 0.2 is the old default, so firmware
	 * from before the retirement gets its default after a downgrade. */
	prefs->backoff_multiplier = 0.2f;
	prefs->tx_delay_factor = 0.5f;
	prefs->direct_tx_delay_factor = 0.3f;
	prefs->allow_read_only = 0;
	prefs->multi_acks = 1;            // extra ACK transmit on
	prefs->meshtimesync = MESHTIMESYNC_DEFAULT;
#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BASE)
	prefs->flood_max = 32;            // max hops for flood packets (0 = blocking all!)
#else
	prefs->flood_max = 64;            // max hops for flood packets (0 = blocking all!)
#endif
	prefs->flood_max_unscoped = 64;  // un-scoped flood hop limit (defaults to flood_max)
	prefs->flood_max_advert = 8;     // ADVERT flood hop limit (upstream default)
	/* 2-byte path hashes (mode + 1 = hash size) for everything this node
	 * originates. ZephCore's default for every role; upstream ships 0. Only
	 * affects a factory-fresh node. */
	prefs->path_hash_mode = 1;       // 2-byte path hashes
	prefs->interference_threshold = 0;
	prefs->leds_disabled = 0;         // LEDs on
	prefs->leds_radio_mode = LEDS_RADIO_TX;  // activity LED on transmit, as before
	prefs->leds_hb_mode = LEDS_HB_ALL;       // heartbeat + unread, as before
	prefs->led_brightness = ZEPHCORE_LED_DEFAULT_BRIGHTNESS_PCT;  // 100%, new node
	prefs->powersaving_enabled = POWERSAVING_DEFAULT;
	prefs->powersaving_set = 1;
	prefs->gps_enabled = 0;
	prefs->gps_interval = 300;        // 5 minutes
	prefs->gps_standby_max = GPS_STANDBY_MAX_DEFAULT_SEC;
	prefs->advert_loc_policy = ADVERT_LOC_NONE;
	prefs->gps_fence = -1;
	prefs->gps_first_fix = -1;
	prefs->gps_guard = 1;
	prefs->adc_multiplier = 0.0f;
	prefs->rx_boost = 1;              // Default to boosted RX for better sensitivity
	/* Default ON: the FEM's chip-enable has always been asserted for RX on the
	 * boards that have one, so 1 is the historical behaviour and the only safe
	 * default -- 0 costs the FEM's RX gain (~16 dB on SKY66122). */
	prefs->fem_rxgain = 1;
	prefs->rx_duty_cycle = 0;         // Default OFF — continuous RX for best reliability
	prefs->_reserved_apc_enabled = 0; // reserved (was APC), see NodePrefs
	prefs->_reserved_apc_margin = 0;  // reserved (was APC), see NodePrefs
	prefs->cad_auto = 1;              // Default ON — adaptive staircase acts on probe stats
	prefs->cad_offset = 0;            // Start at family base detPeak (SF+13 on SX126x)
	prefs->probe_interval = 15;       // floor sample + CAD probe; staircase responds in ~1-2 h
	prefs->cad_busycap = 15;          // back off detPeak once >15% of quiet-moment probes trip on faint signals
	prefs->cad_ceiling = CAD_CEILING_DEFAULT_S;  // send without CAD after 15 s of LBT refusals
	prefs->twin_guard = 1;            // Default ON — damaged copies of forwarded floods are not re-flooded
	prefs->wake_on_msg = 1;           // Default ON — wake display when message arrives
	prefs->display_rotate = 0;        // Default OFF — panel in the stock case orientation
	prefs->input_rotate = 0;          // Default OFF — joystick axes as the board wires them
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY_AUTO_OFF_MS
	prefs->bl_timeout_ms = CONFIG_ZEPHCORE_UI_DISPLAY_AUTO_OFF_MS;
	prefs->bl_window_ms = CONFIG_ZEPHCORE_UI_DISPLAY_AUTO_OFF_MS;
#else
	prefs->bl_timeout_ms = 10000;     // 10 s, the board's usual window
	prefs->bl_window_ms = 10000;
#endif
	prefs->clock_timeout_s = 0;       // no clock face until set
	prefs->bl_brightness = BL_BRIGHTNESS_DEFAULT; // PWM backlight, 50 % on a watch
	prefs->night_start_min = 23 * 60; // the night of nightmode: 23:00..8:00
	prefs->night_end_min = 8 * 60;
	prefs->night_mode = 0;            // no night mode
	prefs->snooze_min = ALARM_SNOOZE_DEFAULT;
	prefs->alarm_on = 0;              // alarms off, 7:00 once
	for (int i = 0; i < ALARM_COUNT; i++) {
		prefs->alarm_min[i] = 7 * 60;
		prefs->alarm_days[i] = ALARM_DAYS_ONCE;
		prefs->alarm_tune[i] = 0;
		prefs->alarm_name[i][0] = '\0';
	}
	prefs->bl_night = BL_NIGHT_DEFAULT;
	prefs->charge_light = CHARGE_LIGHT_FADE; // breathe while charging
	prefs->clock_12h = 0;             // 24-hour clock face
	prefs->date_iso = 0;              // DD.MM.YYYY on the clock face
	prefs->bl_wrist = 0;              // no wrist raise
	prefs->bl_tap = 0;                // no double tap
	prefs->steps = 0;                 // no step counter
	prefs->sun_notice = 1;            // sunrise and sunset notices
	prefs->voice = 1;                 // speech, where built
	prefs->vibro = 1;                 // weak
	prefs->chime = 0;                 // no hourly chime
	prefs->v_contact_enabled = 1;     // Default ON — v-contact loopback admin chat (companion)
	prefs->v_battery_alert_mv = 0xFFFF; // Sentinel: derive from board auto-shutdown threshold
	prefs->wifi_enabled = 1;          // as upstream: WiFi still stays off until an SSID is set
#ifdef CONFIG_ZEPHCORE_UI_TIMEZONE_OFFSET_MINUTES
	prefs->ui_timezone_offset_minutes = CONFIG_ZEPHCORE_UI_TIMEZONE_OFFSET_MINUTES;
#else
	prefs->ui_timezone_offset_minutes = 300;
#endif
	prefs->tz_offset = tz_offset_sanitize(prefs->ui_timezone_offset_minutes / 60.0f);
	prefs->auto_shutdown_emergency = 1;
	prefs->tracking_interval_minutes = 10;
	prefs->nav_report_interval_min = 1;
	prefs->nav_telemetry_enabled = 0;
	prefs->nav_telemetry_interval_min = 10;
	strcpy(prefs->tracking_group_name, "#tracks");
	prefs->tracking_private = 0;
	prefs->tracking_group_key_hex[0] = '\0';
	strcpy(prefs->sos_group_name, "#sos");
	prefs->sos_private = 0;
	prefs->sos_group_key_hex[0] = '\0';
	strcpy(prefs->alerts_group_name, "#zephcore");
	prefs->alerts_private = 0;
	prefs->alerts_group_key_hex[0] = '\0';
	prefs->group_announce = 0;
	prefs->fall_sensitivity = 3;
	prefs->fall_enabled = 0;
	/* Every slot starts at the Abay × Baitursynov intersection, Almaty. */
	for (int i = 0; i < 10; i++) {
		prefs->home_lat[i] = ZC_POINT_DEFAULT_LAT_E7 / 1e7;
		prefs->home_lon[i] = ZC_POINT_DEFAULT_LON_E7 / 1e7;
		prefs->home_saved[i] = 0;
		strcpy(prefs->home_name[i], (i == 0) ? "GPS HOME" : "FREE");
	}
	prefs->geo_lat_e7 = GEO_LAT7_DEFAULT;
	prefs->geo_lon_e7 = GEO_LON7_DEFAULT;
	prefs->geo_saved = 0;
	prefs->geo_on = 0;
	prefs->geo_radius_m = GEO_RADIUS_M_DEFAULT;
	prefs->chargewait_mv = CHARGE_WAIT_DEFAULT_MV;  // chargewait itself off
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	/* Quick-reply presets: short answers a thumb can send from the feed.
	 * Russian-first, the node's own alphabet; an empty slot is legal and
	 * just shows nothing to send. */
	static const char *const quick_reply_presets[QUICK_REPLY_SLOTS] = {
		"✅ Да", "❌ Нет", "👍 Хорошо", "📥 Принял", "🚶 В пути",
		"📍 На месте", "👋 Привет",
	};
	for (int i = 0; i < QUICK_REPLY_SLOTS; i++) {
		strncpy(prefs->quick_reply[i], quick_reply_presets[i],
			sizeof(prefs->quick_reply[i]) - 1);
	}
#endif
	/* 0 means disabled and is a legal stored value. */
	prefs->auto_shutdown_mv = AUTO_SHUTDOWN_DEFAULT_MV;
	prefs->auto_shutdown_threshold_mv = AUTO_SHUTDOWN_ON_MV;
#if AUTO_SHUTDOWN_DEFAULT_MV > 0
	prefs->auto_shutdown_set = 1;
#endif
}
