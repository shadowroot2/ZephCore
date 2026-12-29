/* SPDX-License-Identifier: MIT */
#pragma once

#include <stdlib.h>
#include <string.h>
#include <zephyr/sys/util.h>
#if defined(__ZEPHYR__)
#include <helpers/ui/display.h>
#include <helpers/ui/ui_task.h>
#endif
#include <helpers/buzzer_gate.h>
#include <helpers/led_gate.h>
/* Host tests build no watch: no clock settings to list. */
#ifndef UI_WATCH
#define UI_WATCH 0
#endif
#ifndef UI_WRIST_WAKE
#define UI_WRIST_WAKE 0
#define UI_TAP_WAKE 0
#endif
#ifndef UI_STEP_COUNTER
#define UI_STEP_COUNTER 0
#endif
#ifndef UI_ALARMS
#define UI_ALARMS 0
#endif
#ifndef UI_ALARM_CLOCK
#define UI_ALARM_CLOCK UI_ALARMS
#endif
#ifndef UI_HOUR_CHIME
#define UI_HOUR_CHIME UI_ALARM_CLOCK
#endif
/* Host tests build no devicetree: no backlight window to name. */
#ifndef MC_DISPLAY_HAS_BACKLIGHT
#define MC_DISPLAY_HAS_BACKLIGHT 0
#endif
#include "NodePrefs.h"

/* The nav/wp group exists only on boards whose DT has a GNSS receiver and
 * the build did not switch GPS off (NO_GPS / CONFIG_ZEPHCORE_NO_GPS). */
#ifdef CONFIG_ZEPHCORE_NO_GPS
#define COMPANION_HAS_GPS 0
#else
#define COMPANION_HAS_GPS (DT_HAS_COMPAT_STATUS_OKAY(gnss_nmea_generic) || \
	DT_HAS_COMPAT_STATUS_OKAY(quectel_lc76g) || \
	DT_HAS_COMPAT_STATUS_OKAY(luatos_air530z))
#endif

/* `start ota`: the bootloader's BLE DFU on nRF52, the WiFi OTA server or the
 * BLE OTA window where built. */
#if !defined(__ZEPHYR__) || defined(CONFIG_SOC_SERIES_NRF52) || \
	defined(CONFIG_ZEPHCORE_WIFI_OTA) || defined(CONFIG_ZEPHCORE_BLE_OTA)
#define COMPANION_HELP_HAS_OTA 1
#else
#define COMPANION_HELP_HAS_OTA 0
#endif

/* Fall detection exists where the board wires an accelerometer supply
 * (alias accel-power) or declares an SC7A20; LED commands where it has a
 * heartbeat LED. Host tests
 * build no devicetree and set these themselves. */
#if defined(__ZEPHYR__)
#if (DT_NODE_EXISTS(DT_ALIAS(accel_power)) || DT_HAS_COMPAT_STATUS_OKAY(silan_sc7a20)) && \
    !defined(ZEPHCORE_FALL_DETECTOR)
#define ZEPHCORE_FALL_DETECTOR 1
#endif
#define COMPANION_HAS_LEDS (DT_NODE_HAS_PROP(DT_ALIAS(led0), gpios) || \
	DT_NODE_HAS_PROP(DT_ALIAS(led1), gpios) || \
	DT_NODE_EXISTS(DT_ALIAS(lora_tx_led)) || \
	DT_NODE_EXISTS(DT_ALIAS(lora_tx_pwm_led)))
#elif !defined(COMPANION_HAS_LEDS)
#define COMPANION_HAS_LEDS 1
#endif

/* Lines that show only where the part is: the external receive amplifier's
 * bypass pin, the LR2021's side detectors, and a joystick, a keyboard or an
 * encoder wheel for input.rotate. */
#if defined(__ZEPHYR__)
#define COMPANION_HELP_HAS_FEM DT_NODE_HAS_PROP(DT_ALIAS(lora0), lna_bypass_gpios)
#define COMPANION_HELP_HAS_EXTRA_SF IS_ENABLED(CONFIG_ZEPHCORE_RADIO_LR2021)
#define COMPANION_HELP_HAS_INPUT_ROTATE (IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && \
	(IS_ENABLED(CONFIG_ZEPHCORE_UI_JOYSTICK) || IS_ENABLED(CONFIG_ZEPHCORE_UI_KEYBOARD) || \
	 DT_HAS_COMPAT_STATUS_OKAY(gpio_qdec)))
#else
#define COMPANION_HELP_HAS_FEM 1
#define COMPANION_HELP_HAS_EXTRA_SF 1
#define COMPANION_HELP_HAS_INPUT_ROTATE IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
#endif

/* ZEPHCORE: arguments of "wp save [n] [name]" and "wp name [n] <name>" — an
 * optional slot 1..10 and a name of at most WP_SAVE_NAME_MAX chars (spaces
 * count; slot 1 is always GPS HOME). A name without a slot names the
 * selected point. Returns the error reply, or NULL and fills the 0-based
 * slot and the name ("" keeps the default FREE -> SAVED naming rule). */
#define WP_SAVE_NAME_MAX 10

static inline const char *companion_wp_save_parse(const char *args, int selected,
						  int *slot_out, char *name_out,
						  size_t name_cap)
{
	const char *p = args;
	int slot = selected;

	*name_out = '\0';
	while (*p == ' ') {
		p++;
	}
	if (*p >= '0' && *p <= '9') {
		char *end;
		long v = strtol(p, &end, 10);

		if ((*end != '\0' && *end != ' ') || v < 1 || v > 10) {
			return "Error: wp 1..10";
		}
		slot = (int)v - 1;
		p = end;
	}
	while (*p == ' ') {
		p++;
	}
	if (*p != '\0') {
		const char *e = p + strlen(p);
		size_t n;

		while (e > p && (e[-1] == ' ' || e[-1] == '\t' ||
				 e[-1] == '\r' || e[-1] == '\n')) {
			e--;
		}
		n = (size_t)(e - p);
		if (slot == 0) {
			return "Error: point 1 stays GPS HOME";
		}
		if (n > WP_SAVE_NAME_MAX || n >= name_cap) {
			return "Error: name max 10 chars";
		}
		memcpy(name_out, p, n);
		name_out[n] = '\0';
	}
	*slot_out = slot;
	return NULL;
}

/* ZEPHCORE: whether a slot save may invent the default name. Only an
 * unnamed slot (FREE) becomes SAVED; a name the user set (e.g. 2-HOME)
 * survives every save, re-saves included; point 1 stays GPS HOME. */
static inline bool companion_wp_save_autonames(int slot, const char *name)
{
	return slot != 0 && strcmp(name, "FREE") == 0;
}

/* ZEPHCORE: arguments of "reply get <n>" and "reply set <n> <text>" — a
 * slot 1..QUICK_REPLY_SLOTS and a text of at most QUICK_REPLY_MAX_CHARS
 * characters (spaces count; the text is the rest of the line and may be
 * empty to clear the slot).  The cap counts UTF-8 characters, not bytes,
 * so 30 Cyrillic letters pass and 31 do not.  Returns the error reply, or
 * NULL and fills the 0-based slot and the text. */
static inline const char *companion_reply_parse(const char *args, int *slot_out,
						char *text_out, size_t text_cap)
{
	const char *p = args;
	size_t n, chars = 0;

	*text_out = '\0';
	while (*p == ' ') {
		p++;
	}
	if (*p < '0' || *p > '9') {
		return "Error: reply 1..7";
	}
	{
		char *end;
		long v = strtol(p, &end, 10);

		if ((*end != '\0' && *end != ' ') || v < 1 || v > QUICK_REPLY_SLOTS) {
			return "Error: reply 1..7";
		}
		*slot_out = (int)v - 1;
		p = end;
	}
	while (*p == ' ') {
		p++;
	}
	{
		const char *e = p + strlen(p);

		while (e > p && (e[-1] == ' ' || e[-1] == '\t' ||
				 e[-1] == '\r' || e[-1] == '\n')) {
			e--;
		}
		n = (size_t)(e - p);
	}
	for (size_t i = 0; i < n; i++) {
		/* One UTF-8 character per non-continuation byte. */
		if (((unsigned char)p[i] & 0xC0) != 0x80) {
			chars++;
		}
	}
	if (chars > QUICK_REPLY_MAX_CHARS || n + 1 > text_cap) {
		return "Error: reply max 30 chars";
	}
	memcpy(text_out, p, n);
	text_out[n] = '\0';
	return NULL;
}

#define COMPANION_WIFI_HELP \
	"get wifi.ip\nget wifi.status\nset wifi.clear\n" \
	"get/set wifi.enabled 0|1\nget/set wifi.pwd <password>\n" \
	"get/set wifi.ssid <name>"

#define COMPANION_REMOTE_WIFI_HELP \
	"get wifi.enabled\nget wifi.ip\nget wifi.status"

static_assert(sizeof(COMPANION_WIFI_HELP) - 1 <= 172,
	      "WiFi help must fit app CLI frame");
static_assert(sizeof(COMPANION_REMOTE_WIFI_HELP) <= 158,
	      "remote WiFi help must fit prefixed remote CLI");

#if UI_ALARM_CLOCK
#define CLOCK_SNOOZE_HELP "get/set clock.snooze\n"
#else
#define CLOCK_SNOOZE_HELP ""
#endif
#if UI_HOUR_CHIME
#define CLOCK_CHIME_HELP "hourbeep [on|off]\n"
#else
#define CLOCK_CHIME_HELP ""
#endif

/* The remote clock group: the sun notices, the hourly chime and, on a watch,
 * the CLOCK page's values and the face. */
#if UI_WATCH
#define COMPANION_CLOCK_HELP \
	CLOCK_CHIME_HELP "sunset [on|off]\nget tz.offset\nget/set clock.format [12|24]\n" \
	CLOCK_SNOOZE_HELP "get/set clock.timeout\nget/set date.format"
#elif UI_ALARM_CLOCK
#define COMPANION_CLOCK_HELP CLOCK_CHIME_HELP "sunset [on|off]\nget tz.offset\nget/set clock.snooze"
#elif UI_HOUR_CHIME
#define COMPANION_CLOCK_HELP "hourbeep [on|off]\nsunset [on|off]\nget tz.offset"
#else
#define COMPANION_CLOCK_HELP "sunset [on|off]\nget tz.offset"
#endif
/* The ranges are in the USB help: with them the group fits neither frame. */
static_assert(sizeof(COMPANION_CLOCK_HELP) <= 158,
	      "clock help must fit the prefixed remote CLI reply");

/* The app's clock group: the wall clock's commands and, on a watch, the
 * CLOCK page's values and the face; the date formats do not fit. */
#if UI_WATCH
#define COMPANION_APP_CLOCK_HELP \
	"clock sync\n" CLOCK_CHIME_HELP "sunset [on|off]\ntime <epoch>\nget/set clock.format [12|24]\n" \
	CLOCK_SNOOZE_HELP "get/set clock.timeout\nget/set date.format\nget/set tz.offset"
#else
#define COMPANION_APP_CLOCK_HELP \
	"clock sync\n" CLOCK_CHIME_HELP "sunset [on|off]\ntime <epoch>\n" CLOCK_SNOOZE_HELP \
	"get/set tz.offset"
#endif
static_assert(sizeof(COMPANION_APP_CLOCK_HELP) - 1 <= 172, "clock help must fit one app frame");
#if IS_ENABLED(CONFIG_ZEPHCORE_REMOTE_FULL_CLI)
static_assert(sizeof(COMPANION_APP_CLOCK_HELP) <= 158,
	      "clock help must fit the prefixed remote CLI reply");
#endif

static inline const char *companion_app_cli_help(const char *line)
{
	if (strcmp(line, "help") == 0 || strcmp(line, "?") == 0) {
		return "Groups: id | rf | cad | mesh"
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
		       " | quick-reply"
#endif
		       " | ui"
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && MC_DISPLAY_HAS_BACKLIGHT
		       " | light"
#endif
		       " | gps"
#if COMPANION_HAS_GPS
		       " | tracking | nav | geo"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_COMPANION_WIFI)
		       " | wifi"
#endif
		       " | sos | alerts"
		       " | clock"
#if UI_ALARM_CLOCK
		       " | alarm"
#endif
		       " | extra | power | stat | sys\n"
		       "Use: help <group>";
	}
	if (strcmp(line, "help id") == 0) {
		return "get public.key\nget/set ble.name\nget/set name\nget/set owner.info\n"
		       "get/set prv.key"
#if IS_ENABLED(CONFIG_BT)
		       "\nget/set pin"
#endif
		       ;
	}
	if (strcmp(line, "help stat") == 0) {
		return "stats-packets\nstats-radio\nstats-core\nclear stats\nsend.heard <ts>";
	}
	if (strcmp(line, "help sys") == 0) {
		return "ver\nboard\nuptime\nget bootloader.ver\nget dc.restarts\nget role\n"
#if COMPANION_HELP_HAS_OTA
		       "start ota\n"
#endif
#if !defined(__ZEPHYR__) || defined(CONFIG_ZEPHCORE_CLI_DFU)
		       "start dfu\n"
#endif
#if defined(CONFIG_ZEPHCORE_WIFI_OTA) || defined(CONFIG_ZEPHCORE_BLE_OTA)
		       "stop ota\n"
#endif
		       "reboot\nshutdown\nerase";
	}
	if (strcmp(line, "help rf") == 0) {
		return "get/set af\nget/set dutycycle\n"
#if COMPANION_HELP_HAS_EXTRA_SF
		       "get/set extra.sf\n"
#endif
		       "get/set freq\nget/set path.hash.mode\nget/set radio\n"
#if COMPANION_HELP_HAS_FEM
		       "get/set radio.fem.rxgain\n"
#endif
		       "get/set radio.rxgain\nget/set tx";
	}
	if (strcmp(line, "help cad") == 0) {
		return "get cad\nget cad.stats\nget lbt.stats\nset cad.reset\nget/set cad.auto\n"
		       "get/set cad.busycap\nget/set cad.ceiling (5-59 s)\nget/set cad.offset\n"
		       "get/set probe.interval";
	}
	if (strcmp(line, "help mesh") == 0) {
		return "advert\nadvert.zerohop\nmeshtimesync [on|off]\nget/set advert.interval\n"
		       "get/set flood.advert.interval\nget/set flood.max\n"
		       "get/set flood.max.advert\nget/set flood.max.unscoped";
	}
	if (strcmp(line, "help gps") == 0) {
#if COMPANION_HAS_GPS
		return "gps [on|off|once|sync|fix|setloc|advert]\n"
		       "gps firstfix [<time>]\ngps period [<time>]\n"
#ifdef CONFIG_ZEPHCORE_GPS_GUARD
		       "gps [guard|fence|ref]\n"
#endif
		       "get/set advert.loc\nget/set gps duty\nget/set lat\nget/set lon";
#else
		return "gps setloc|advert\nget/set lat\nget/set lon";
#endif
	}
#if COMPANION_HAS_GPS
	if (strcmp(line, "help nav") == 0) {
		return "nav [start|stop]\nnav.telemetry [on|off]\nwp [list|n|clear]\n"
		       "wp name [n] <name>\nwp save [n [name]]\n"
		       "get/set nav.interval\nget/set nav.telemetry.interval";
	}
	if (strcmp(line, "help tracking") == 0) {
		return "tracking [on|off]\ntracking join [<token>|y]\n"
		       "get/set tracking.group\n"
		       "get/set tracking.group.key\nget/set tracking.interval\n"
		       "get/set tracking.private";
	}
	if (strcmp(line, "help geo") == 0) {
		return "geo [on|off|save|log]\nget geo.center\nset geo.center [<lat>,<lon>]\n"
		       "e.g. set geo.center 43.241117,76.927301\nget/set geo.radius (meters 50..50000)";
	}
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_COMPANION_WIFI)
	if (strcmp(line, "help wifi") == 0) {
		return COMPANION_WIFI_HELP;
	}
#endif
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (strcmp(line, "help quick-reply") == 0) {
		return "reply get <n> (1..7)\nreply set <n> <text> (max 30 chars)";
	}
#endif
	if (strcmp(line, "help sos") == 0) {
		return "sos\nsos join [<token>|y]\nget/set sos.group\nget/set sos.group.key\n"
		       "get/set sos.private";
	}
	if (strcmp(line, "help alerts") == 0) {
		return "alerts join [<token>|y]\nautoshutdown.alert [on|off]\n"
		       "get/set alerts.group\nget/set alerts.group.key\nget/set alerts.private";
	}
	if (strcmp(line, "help extra") == 0) {
		return ""
#if defined(ZEPHCORE_FALL_DETECTOR)
		       "fall [on|off]\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_TUNE)
		       "findme\n"
#endif
		       "offgrid [on|off]\n"
#if UI_STEP_COUNTER
		       "steps [on|off]\n"
#endif
#if defined(ZEPHCORE_FALL_DETECTOR)
		       "get/set fall.sens (1-5)\n"
#endif
		       "get/set v.contact";
	}
	if (strcmp(line, "help ui") == 0) {
		/* Each line after a newline: the first is dropped. */
		static const char ui[] = ""
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_BUZZER)
			"\n" ZEPHCORE_BUZZ_USAGE
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
			"\ndisplay.rotate [on|off]"
#endif
#if COMPANION_HELP_HAS_INPUT_ROTATE
			"\ninput.rotate [on|off]"
#endif
#if COMPANION_HAS_LEDS
			"\nleds [on|off]"
#endif
#if ZEPHCORE_HAS_NIGHT
			"\nnightmode [on|off]"
#endif
#if COMPANION_HAS_VIBRO
			"\nvibro [1-3]"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_VOICE)
			"\nvoice [on|off]"
#endif
#if ZEPHCORE_HAS_HB_LED
			"\nget/set leds.hb"
#endif
#if ZEPHCORE_HAS_LEDS
			"\nget/set leds.radio"
#endif
#if ZEPHCORE_HAS_NIGHT
			"\nget/set night.end (H:MM)\nget/set night.start"
#endif
			;
		static_assert(sizeof(ui) <= 172 + 2, "help ui must fit one app frame");
		return ui[0] ? ui + 1 : ui;
	}
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && MC_DISPLAY_HAS_BACKLIGHT
	if (strcmp(line, "help light") == 0) {
		return "bl [on|off]\n"
#if UI_TAP_WAKE
		       "bl.tap [on|off]\n"
#endif
#if UI_WRIST_WAKE
		       "bl.wrist [on|off]\n"
#endif
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
		       "get/set bl.brightness (1-100 %)\n"
#endif
#ifdef CONFIG_ZEPHCORE_UI_CHARGE_BREATH
		       "get/set bl.charge [fade|on|off]\n"
#endif
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
		       "get/set bl.night (1-100 %)\n"
#endif
		       "get/set bl.timeout (s)";
	}
#endif
	if (strcmp(line, "help clock") == 0) {
		return COMPANION_APP_CLOCK_HELP;
	}
#if UI_ALARM_CLOCK
	if (strcmp(line, "help alarm") == 0) {
		return "alarm [1-5] [on|off]\nalarm stop\nget/set alarm.<n> (H:MM)\n"
		       "get/set alarm.<n>.days\nget/set alarm.<n>.melody (1-6)\n"
		       "get/set alarm.<n>.name [text]";
	}
#endif
	if (strcmp(line, "help power") == 0) {
		return "bat\nautoshutdown [on|off]\nget pwrmgt.bootreason\nget/set adc.multiplier\n"
		       "get/set autoshutdown.threshold\nget/set v.batteryalert";
	}
	return nullptr;
}

static inline const char *companion_remote_cli_help(const char *line)
{
#if IS_ENABLED(CONFIG_ZEPHCORE_REMOTE_FULL_CLI)
	/* The app's groups, less what companion_remote_cli_command_allowed() refuses. */
	if (strcmp(line, "help id") == 0) {
		return "get public.key\nget ble.name\nget/set name\n"
		       "get/set owner.info"
#if IS_ENABLED(CONFIG_BT)
		       "\nget/set pin"
#endif
		       ;
	}
	if (strcmp(line, "help sys") == 0) {
		return "ver\nboard\nuptime\nmeshtimesync [on|off]\nget bootloader.ver\nget role\n"
#if COMPANION_HELP_HAS_OTA
		       "start ota\n"
#endif
		       "reboot\nshutdown";
	}
	if (strcmp(line, "help stat") == 0) {
		return "stats-packets\nstats-radio\nstats-core\nclear stats\nsend.heard <ts>\n"
		       "get dc.restarts";
	}
	if (strcmp(line, "help rf") == 0) {
		return "get freq\nget radio\nget/set af\nget/set dutycycle\n"
		       "get/set path.hash.mode\nget/set tx";
	}
	if (strcmp(line, "help extra") == 0) {
		return ""
#if defined(ZEPHCORE_FALL_DETECTOR)
		       "fall [on|off]\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_TUNE)
		       "findme\n"
#endif
		       "offgrid\n"
#if UI_STEP_COUNTER
		       "steps [on|off]\n"
#endif
#if defined(ZEPHCORE_FALL_DETECTOR)
		       "get/set fall.sens (1-5)\n"
#endif
		       "get/set v.contact";
	}
	static const char *const app_groups[] = {
		"help cad", "help gps", "help nav", "help tracking", "help geo", "help sos",
		"help alerts", "help clock", "help power",
	};

	for (const char *group : app_groups) {
		if (strcmp(line, group) == 0) {
			return companion_app_cli_help(line);
		}
	}
#endif
	if (strcmp(line, "help") == 0 || strcmp(line, "?") == 0) {
		return "Groups: id | rf | rf.adv | cad | advert | flood | ui"
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && MC_DISPLAY_HAS_BACKLIGHT
		       " | light"
#endif
		       " | gps"
#if COMPANION_HAS_GPS
		       " | nav | tracking | geo"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_COMPANION_WIFI)
		       " | wifi"
#endif
		       " | sos | alerts"
		       " | clock"
		       " | extra | power | stat | sys";
	}
	if (strcmp(line, "help id") == 0) {
		return "get public.key\nget ble.name\nget/set name\nget/set owner.info";
	}
	if (strcmp(line, "help rf") == 0) {
		return "get freq\nget radio\nget tx\nget/set af\nget/set dutycycle\n"
		       "get/set path.hash.mode";
	}
	if (strcmp(line, "help rf.adv") == 0) {
		return ""
#if COMPANION_HELP_HAS_EXTRA_SF
		       "get/set extra.sf\n"
#endif
#if COMPANION_HELP_HAS_FEM
		       "get/set radio.fem.rxgain\n"
#endif
		       "get/set radio.rxgain";
	}
	if (strcmp(line, "help cad") == 0) {
		return "get cad\nset cad.auto\nset cad.busycap\nset cad.offset\n"
		       "set cad.reset\nset probe.interval";
	}
	if (strcmp(line, "help advert") == 0) {
		return "advert\nadvert.zerohop\nget/set advert.interval";
	}
	if (strcmp(line, "help flood") == 0) {
		return "get/set flood.advert.interval\nget/set flood.max\n"
		       "get/set flood.max.advert\nget/set flood.max.unscoped";
	}
	if (strcmp(line, "help gps") == 0) {
#if COMPANION_HAS_GPS
		return "gps [on|off|once|sync|fix|setloc|advert]\n"
		       "gps firstfix\ngps period\nget advert.loc\nget/set gps duty\n"
		       "get/set lat\nget/set lon";
#else
		return "gps setloc|advert\nget/set lat\nget/set lon";
#endif
	}
#if COMPANION_HAS_GPS
	if (strcmp(line, "help nav") == 0) {
		return "nav\nwp list";
	}
	if (strcmp(line, "help tracking") == 0) {
		return "tracking [on|off]\ntracking join [<token>|y]\nget tracking.group\n"
		       "get tracking.interval";
	}
	if (strcmp(line, "help geo") == 0) {
		return "geo [on|off|save|log]\nget geo.center\nset geo.center [<lat>,<lon>]\n"
		       "e.g. set geo.center 43.241117,76.927301";
	}
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_COMPANION_WIFI)
	if (strcmp(line, "help wifi") == 0) return COMPANION_REMOTE_WIFI_HELP;
#endif
	if (strcmp(line, "help sos") == 0) {
		return "sos\nsos join [<token>|y]\nget sos.group";
	}
	if (strcmp(line, "help alerts") == 0) {
		return "alerts join [<token>|y]\nautoshutdown.alert\nget alerts.group";
	}
	if (strcmp(line, "help extra") == 0) {
		/* Each line after a newline: the first is dropped. */
		static const char extra[] = ""
#if defined(ZEPHCORE_FALL_DETECTOR)
			"\nfall [on|off]"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_TUNE)
			"\nfindme"
#endif
#if UI_STEP_COUNTER
			"\nsteps [on|off]"
#endif
#if defined(ZEPHCORE_FALL_DETECTOR)
			"\nget/set fall.sens (1-5)"
#endif
			;
		return extra[0] ? extra + 1 : extra;
	}
	if (strcmp(line, "help ui") == 0) {
		return ""
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_BUZZER)
		       ZEPHCORE_BUZZ_USAGE "\n"
#endif
#if COMPANION_HAS_LEDS
		       "leds [on|off]\n"
#endif
#if ZEPHCORE_HAS_NIGHT
		       "nightmode [on|off]\n"
#endif
#if COMPANION_HAS_VIBRO
		       "vibro [1-3]\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_VOICE)
		       "voice [on|off]\n"
#endif
#if ZEPHCORE_HAS_HB_LED
		       "get/set leds.hb\n"
#endif
#if ZEPHCORE_HAS_LEDS
		       "get/set leds.radio"
#if ZEPHCORE_HAS_NIGHT
		       "\n"
#endif
#endif
#if ZEPHCORE_HAS_NIGHT
		       "get/set night.end\nget/set night.start"
#endif
		       ;
	}
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && MC_DISPLAY_HAS_BACKLIGHT
	if (strcmp(line, "help light") == 0) {
		return "bl [on|off]\n"
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
		       "get/set bl.brightness\n"
#endif
#ifdef CONFIG_ZEPHCORE_UI_CHARGE_BREATH
		       "get/set bl.charge [fade|on|off]\n"
#endif
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
		       "get/set bl.night\n"
#endif
		       "get/set bl.timeout";
	}
#endif
	if (strcmp(line, "help clock") == 0) {
		return COMPANION_CLOCK_HELP;
	}
	if (strcmp(line, "help power") == 0) {
		return "bat\nautoshutdown\nget adc.multiplier\nget autoshutdown.threshold";
	}
	if (strcmp(line, "help stat") == 0) {
		return "stats-packets\nstats-radio\nstats-core\nget dc.restarts";
	}
	if (strcmp(line, "help sys") == 0) {
		return "ver\nboard\nuptime\nmeshtimesync [on|off]\nget role\nreboot\nshutdown";
	}
	return nullptr;
}

static inline bool companion_remote_cli_command_allowed(const char *cmd)
{
#if IS_ENABLED(CONFIG_ZEPHCORE_REMOTE_FULL_CLI)
	/* The space keeps set radio.rxgain and set radio.fem.rxgain; set repeat is
	 * offgrid under upstream's name. */
	static const char *const denied[] = {
		"start dfu", "erase", "get prv.key", "set prv.key", "set ble.name",
		"set freq ", "set radio ", "offgrid ", "set repeat", "tempradio",
	};

	for (const char *d : denied) {
		if (strncmp(cmd, d, strlen(d)) == 0) return false;
	}
	return true;
#endif
	/* Geofence family: the toggle, geo save and set geo.center <lat>,<lon> over
	 * the air, the radius stays local. Matched in code so the busy allowlist
	 * tables below stay as they are (DRAM on RAM-bound companions). */
#if COMPANION_HAS_GPS
	if (strcmp(cmd, "geo") == 0 || strcmp(cmd, "geo on") == 0 ||
	    strcmp(cmd, "geo off") == 0 || strcmp(cmd, "geo log") == 0 ||
	    strcmp(cmd, "geo save") == 0 || strcmp(cmd, "set geo.center") == 0 ||
	    strcmp(cmd, "get geo.center") == 0 ||
	    strncmp(cmd, "set geo.center ", 15) == 0) {
		return true;
	}
	/* Tracking group join over the air: the slip, `y` to confirm, or the
	 * bare form that re-emits the current group's slip. */
	if (strcmp(cmd, "tracking join") == 0 || strncmp(cmd, "tracking join ", 14) == 0) {
		return true;
	}
#endif
	/* The SOS and alerts groups join over the air the same way; their
	 * names read remotely, the key commands stay local. */
	if (strcmp(cmd, "sos join") == 0 || strncmp(cmd, "sos join ", 9) == 0 ||
	    strcmp(cmd, "alerts join") == 0 || strncmp(cmd, "alerts join ", 12) == 0 ||
	    strcmp(cmd, "get sos.group") == 0 || strcmp(cmd, "get alerts.group") == 0) {
		return true;
	}
#if COMPANION_HAS_GPS
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && MC_DISPLAY_HAS_BACKLIGHT
	if (strcmp(cmd, "bl") == 0 || strcmp(cmd, "bl on") == 0 || strcmp(cmd, "bl off") == 0) {
		return true;
	}
#endif
#if ZEPHCORE_HAS_NIGHT
	if (strcmp(cmd, "nightmode") == 0 || strcmp(cmd, "nightmode on") == 0 ||
	    strcmp(cmd, "nightmode off") == 0) {
		return true;
	}
#endif
#if UI_STEP_COUNTER
	if (strcmp(cmd, "steps") == 0 || strcmp(cmd, "steps on") == 0 ||
	    strcmp(cmd, "steps off") == 0) {
		return true;
	}
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_VOICE)
	if (strcmp(cmd, "voice") == 0 || strcmp(cmd, "voice on") == 0 ||
	    strcmp(cmd, "voice off") == 0) {
		return true;
	}
#endif
	if (strcmp(cmd, "sunset") == 0 || strcmp(cmd, "sunset on") == 0 ||
	    strcmp(cmd, "sunset off") == 0) {
		return true;
	}
#if COMPANION_HAS_VIBRO
	if (strcmp(cmd, "vibro") == 0 || strncmp(cmd, "vibro ", 6) == 0) {
		return true;
	}
#endif
#if UI_HOUR_CHIME
	if (strcmp(cmd, "hourbeep") == 0 || strcmp(cmd, "hourbeep on") == 0 ||
	    strcmp(cmd, "hourbeep off") == 0) {
		return true;
	}
#endif
	static const char *const exact[] = {
		"get radio", "get freq", "get af", "get dutycycle", "get int.thresh", "get cad",
		"get radio.rxgain", "get tx", "get rxdelay", "get agc.reset.interval",
		"get path.hash.mode", "get txdelay", "get direct.txdelay", "get extra.sf",
		"get radio.fem.rxgain", "reboot", "shutdown", "shutdown y", "get name",
		"get wifi.enabled", "get wifi.status", "get wifi.ip", "board", "ver",
		"get role", "get public.key", "get tz.offset", "uptime",
		"advert", "advert.zerohop", "findme", "happy", "sos",
#if COMPANION_HAS_GPS
		"tracking", "tracking on",
		"tracking off", "nav", "wp list",
#endif
		"fall on", "fall off", "buzz on", "buzz off", "buzz vibrate", "buzz sound", "buzz",
#if ZEPHCORE_HAS_LEDS
		"leds on", "leds off", "leds",
#endif
		"stats-packets", "stats-radio", "stats-core",
		"gps setloc", "gps advert",
#if COMPANION_HAS_GPS
		"gps", "gps on", "gps off", "gps once", "gps sync", "gps fix", "gps fix_stats",
		"gps period", "gps firstfix",
#endif
		"get advert.loc", "get ble.name",
		"get dc.restarts", "get owner.info", "get advert.interval",
		"meshtimesync", "get flood.advert.interval", "get flood.max",
		"get flood.max.advert", "get flood.max.unscoped",
		"get lat", "get lon",
#if COMPANION_HAS_GPS
		"get gps duty",
		"get tracking.group", "get tracking.interval",
#endif
		"get fall.sens",
#if ZEPHCORE_HAS_LEDS
		"get leds.hb", "get leds.radio",
#endif
		"get adc.multiplier",
		"autoshutdown", "autoshutdown.alert", "get autoshutdown.threshold", "bat",
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && MC_DISPLAY_HAS_BACKLIGHT
		"get bl.timeout",
#endif
#if ZEPHCORE_HAS_NIGHT
		"get night.end", "get night.start",
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && MC_DISPLAY_HAS_BACKLIGHT_PWM
		"get bl.brightness", "get bl.night",
#endif
#ifdef CONFIG_ZEPHCORE_UI_CHARGE_BREATH
		"get bl.charge",
#endif
#if UI_ALARM_CLOCK
		"get clock.snooze",
#endif
#if UI_WATCH
		"get clock.timeout",
		"get clock.format", "get date.format",
#endif
	};
	static const char *const prefix[] = {
		"set af ", "set dutycycle ", "set int.thresh ", "set cad ",
		"set radio.rxgain ", "get tx ", "set rxdelay ", "set agc.reset.interval ",
		"set path.hash.mode ", "set txdelay ", "set direct.txdelay ", "set extra.sf ",
		"set radio.fem.rxgain ", "set name ",
		"set owner.info ", "set advert.interval ", "meshtimesync ",
		"set flood.advert.interval ", "set flood.max ", "set flood.max.advert ",
		"set flood.max.unscoped ", "set cad.auto ", "set cad.offset ",
		"set probe.interval ", "set cad.busycap ", "set cad.reset",
		"gps advert ", "set lat ", "set lon ",
#if COMPANION_HAS_GPS
		"set gps duty ",
#endif
		"set fall.sens ",
#if ZEPHCORE_HAS_LEDS
		"set leds.hb ", "set leds.radio ",
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && MC_DISPLAY_HAS_BACKLIGHT
		"set bl.timeout ",
#endif
#if ZEPHCORE_HAS_NIGHT
		"set night.end ", "set night.start ",
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && MC_DISPLAY_HAS_BACKLIGHT_PWM
		"set bl.brightness ", "set bl.night ",
#endif
#ifdef CONFIG_ZEPHCORE_UI_CHARGE_BREATH
		"set bl.charge ",
#endif
#if UI_ALARM_CLOCK
		"set clock.snooze ",
#endif
#if UI_WATCH
		"set clock.timeout ",
		"set clock.format ", "set date.format ",
#endif
	};
	for (const char *e : exact) {
		if (strcmp(cmd, e) == 0) return true;
	}
	for (const char *p : prefix) {
		if (strncmp(cmd, p, strlen(p)) == 0) return true;
	}
	return false;
}

