/*
 * SPDX-License-Identifier: MIT
 * Local serial CLI help.  These strings are deliberately emitted only by
 * local UART/USB entry points. LoRa replies use their own bounded catalogue.
 */
#pragma once

#include <string.h>
#include <zephyr/devicetree.h>
#include <zephyr/sys/util.h>
#include <helpers/CompanionCLIHelp.h>
#include <helpers/buzzer_gate.h>
#include <helpers/pm_sleep_guard.h>
#include <helpers/ChargeWaitPolicy.h>

/* GPS lines follow the commands' own gate: a GNSS receiver in the
 * devicetree and GPS not switched off for the build. */
#define LOCAL_HELP_HAS_GPS COMPANION_HAS_GPS
/* `start dfu` as CommonCLI has it; CONFIG_ZEPHCORE_CLI_DFU is the companion's only. */
#if defined(CONFIG_SOC_SERIES_NRF52) || defined(CONFIG_SOC_SERIES_ESP32S3)
#define LOCAL_HELP_HAS_DFU 1
#else
#define LOCAL_HELP_HAS_DFU 0
#endif
/* The external receive amplifier's bypass pin. */
#define LOCAL_HELP_HAS_FEM DT_NODE_HAS_PROP(DT_ALIAS(lora0), lna_bypass_gpios)
/* A joystick, a keyboard or an encoder wheel: what input.rotate turns. */
#define LOCAL_HELP_HAS_INPUT_ROTATE (IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && \
	(IS_ENABLED(CONFIG_ZEPHCORE_UI_JOYSTICK) || IS_ENABLED(CONFIG_ZEPHCORE_UI_KEYBOARD) || \
	 DT_HAS_COMPAT_STATUS_OKAY(gpio_qdec)))

enum class LocalCLIHelpRole {
	Companion,
	Repeater,
	RoomServer,
};

/* Keep the complete local catalogue bounded. */
static constexpr size_t REPEATER_CLI_TX_BUF_SIZE = 4096;

#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && MC_DISPLAY_HAS_BACKLIGHT_PWM
#define CLI_BL_BRIGHTNESS_HELP "get/set bl.brightness (1-100 %)\r\n"
#else
#define CLI_BL_BRIGHTNESS_HELP ""
#endif
#if ZEPHCORE_HAS_NIGHT && IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && MC_DISPLAY_HAS_BACKLIGHT_PWM
#define CLI_BL_NIGHT_HELP "get/set bl.night (1-100 %)\r\n"
#else
#define CLI_BL_NIGHT_HELP ""
#endif
#ifdef CONFIG_ZEPHCORE_UI_CHARGE_BREATH
#define CLI_BL_CHARGE_HELP "get/set bl.charge [fade|on|off]\r\n"
#else
#define CLI_BL_CHARGE_HELP ""
#endif
#if UI_TAP_WAKE
#define CLI_BL_TAP_HELP "bl.tap [on|off]\r\n"
#else
#define CLI_BL_TAP_HELP ""
#endif
#if UI_WRIST_WAKE
#define CLI_BL_WRIST_HELP "bl.wrist [on|off]\r\n"
#else
#define CLI_BL_WRIST_HELP ""
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && MC_DISPLAY_HAS_BACKLIGHT
#define CLI_BACKLIGHT_HELP CLI_BL_BRIGHTNESS_HELP CLI_BL_CHARGE_HELP \
	CLI_BL_NIGHT_HELP "get/set bl.timeout (s)\r\n"
#define CLI_BL_SWITCH_HELP "bl [on|off]\r\n" CLI_BL_TAP_HELP CLI_BL_WRIST_HELP
#else
#define CLI_BACKLIGHT_HELP ""
#define CLI_BL_SWITCH_HELP ""
#endif
#if ZEPHCORE_HAS_NIGHT
#define CLI_NIGHT_SWITCH_HELP "nightmode [on|off]\r\n"
#define CLI_NIGHT_WINDOW_HELP "get/set night.end (H:MM)\r\nget/set night.start (H:MM)\r\n"
#else
#define CLI_NIGHT_SWITCH_HELP ""
#define CLI_NIGHT_WINDOW_HELP ""
#endif

#if UI_ALARM_CLOCK
#define CLI_SNOOZE_HELP "get/set clock.snooze [5-60 min]\r\n"
#else
#define CLI_SNOOZE_HELP ""
#endif
#if UI_WATCH
#define CLI_CLOCK_FACE_HELP \
	"get/set clock.format [12|24]\r\n" CLI_SNOOZE_HELP "get/set clock.timeout [off|5-300 s]\r\n" \
	"get/set date.format [dd.mm.yyyy|yyyy-mm-dd]\r\n"
#else
#define CLI_CLOCK_FACE_HELP CLI_SNOOZE_HELP
#endif
#if UI_HOUR_CHIME
#define CLI_CHIME_HELP "hourbeep [on|off]\r\n"
#else
#define CLI_CHIME_HELP ""
#endif
#if UI_ALARM_CLOCK
#define CLI_ALARM_HELP "alarm [1-5] [on|off]\r\nalarm stop\r\n"
#define CLI_ALARM_GETSET_HELP \
	"get/set alarm.<n> (H:MM)\r\n" \
	"get/set alarm.<n>.days [once|daily|weekdays|weekends|mo,tu,...]\r\n" \
	"get/set alarm.<n>.melody (1-6)\r\n" \
	"get/set alarm.<n>.name [text]\r\n"
#else
#define CLI_ALARM_HELP ""
#define CLI_ALARM_GETSET_HELP ""
#endif

static inline const char *local_cli_help(LocalCLIHelpRole role, const char *line)
{
#if IS_ENABLED(CONFIG_ZEPHCORE_COMPANION_WIFI)
	if (role == LocalCLIHelpRole::Companion && strcmp(line, "help wifi") == 0) {
		return COMPANION_WIFI_HELP;
	}
#endif
	if (strcmp(line, "help") != 0 && strcmp(line, "?") != 0) {
		return nullptr;
	}

	static const char companion[] =
		"CLI companion:\r\n"
		"ver\r\nboard\r\nbat\r\nuptime\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_TUNE)
		"findme\r\n"
#endif
		"sos\r\n"
		"advert\r\nadvert.zerohop\r\n"
		CLI_ALARM_HELP
		"alerts join [<token>|y]\r\n"
#if defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && \
	CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS > 0
		"autoshutdown [on|off]\r\n"
		"autoshutdown.alert [on|off]\r\n"
#endif
		CLI_BL_SWITCH_HELP
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_BUZZER)
		ZEPHCORE_BUZZ_USAGE "\r\n"
#endif
		"clock sync\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
		"display.rotate [on|off]\r\n"
#endif
#if defined(ZEPHCORE_FALL_DETECTOR)
		"fall [on|off]\r\n"
#endif
#if !defined(CONFIG_ZEPHCORE_NO_GPS) && \
	(DT_HAS_COMPAT_STATUS_OKAY(gnss_nmea_generic) || \
	DT_HAS_COMPAT_STATUS_OKAY(quectel_lc76g) || \
	DT_HAS_COMPAT_STATUS_OKAY(luatos_air530z))
		"geo [on|off|save|log]\r\n"
#endif
#if LOCAL_HELP_HAS_GPS
		"gps [on|off|once|sync|fix|setloc|advert]\r\n"
#ifdef CONFIG_ZEPHCORE_GPS_GUARD
		"gps fence [<m>]\r\n"
#endif
		"gps firstfix [<time>]\r\n"
#ifdef CONFIG_ZEPHCORE_GPS_GUARD
		"gps guard [on|off|accept]\r\n"
#endif
		"gps period [<time>]\r\n"
#ifdef CONFIG_ZEPHCORE_GPS_GUARD
		"gps ref\r\n"
#endif
#else
		"gps setloc|advert\r\n"
#endif
		CLI_CHIME_HELP
#if LOCAL_HELP_HAS_INPUT_ROTATE
		"input.rotate [on|off]\r\n"
#endif
#if COMPANION_HAS_LEDS
		"leds [on|off]\r\n"
#endif
		"meshtimesync [on|off]\r\n"
#if !defined(CONFIG_ZEPHCORE_NO_GPS) && \
	(DT_HAS_COMPAT_STATUS_OKAY(gnss_nmea_generic) || \
	DT_HAS_COMPAT_STATUS_OKAY(quectel_lc76g) || \
	DT_HAS_COMPAT_STATUS_OKAY(luatos_air530z))
		"nav [start|stop]\r\nnav.telemetry [on|off]\r\n"
#endif
		CLI_NIGHT_SWITCH_HELP
		"offgrid [on|off]\r\n"
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
		"reply get <n>\r\nreply set <n> <text>\r\n"
#endif
		"send.heard <ts>\r\nsos join [<token>|y]\r\n"
#if UI_STEP_COUNTER
		"steps [on|off]\r\n"
#endif
		"sunset [on|off]\r\ntime <epoch>\r\n"
#if LOCAL_HELP_HAS_GPS
		"tracking [on|off]\r\ntracking join [<token>|y]\r\n"
#endif
#if COMPANION_HAS_VIBRO
		"vibro [1-3]\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_VOICE)
		"voice [on|off]\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_COMPANION_WIFI)
		"wifi (help wifi)\r\n"
#endif
#if !defined(CONFIG_ZEPHCORE_NO_GPS) && \
	(DT_HAS_COMPAT_STATUS_OKAY(gnss_nmea_generic) || \
	DT_HAS_COMPAT_STATUS_OKAY(quectel_lc76g) || \
	DT_HAS_COMPAT_STATUS_OKAY(luatos_air530z))
		"wp [list|n|clear]\r\nwp name [n] <name>\r\nwp save [n [name]]\r\n"
#endif
		"get bootloader.ver\r\nget cad\r\nget cad.stats\r\nget dc.restarts\r\nget lbt.stats\r\n"
		"get public.key\r\nget pwrmgt.bootreason\r\nget role\r\n"
		"set cad.reset\r\n"
		"get/set adc.multiplier\r\nget/set advert.interval\r\nget/set advert.loc\r\n"
		"get/set af\r\n"
		CLI_ALARM_GETSET_HELP
		"get/set alerts.group\r\nget/set alerts.group.key\r\nget/set alerts.private\r\n"
#if defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && \
	CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS > 0
		"get/set autoshutdown.threshold <mV> (" STRINGIFY(AUTO_SHUTDOWN_FLOOR_MV) "..4200)\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
		CLI_BACKLIGHT_HELP
#endif
		"get/set ble.name\r\n"
		"get/set cad.auto\r\nget/set cad.busycap\r\n"
		"get/set cad.ceiling (5-59 s)\r\nget/set cad.offset\r\n"
		CLI_CLOCK_FACE_HELP
		"get/set dutycycle\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_RADIO_LR2021)
		"get/set extra.sf\r\n"
#endif
#if defined(ZEPHCORE_FALL_DETECTOR)
		"get/set fall.sens (1-5)\r\n"
#endif
		"get/set flood.advert.interval\r\nget/set flood.max\r\n"
		"get/set flood.max.advert\r\nget/set flood.max.unscoped\r\n"
		"get/set freq\r\n"
#if !defined(CONFIG_ZEPHCORE_NO_GPS) && \
	(DT_HAS_COMPAT_STATUS_OKAY(gnss_nmea_generic) || \
	DT_HAS_COMPAT_STATUS_OKAY(quectel_lc76g) || \
	DT_HAS_COMPAT_STATUS_OKAY(luatos_air530z))
		"get/set geo.center (set geo.center [43.241117,76.927301])\r\n"
		"get/set geo.radius (meters 50..50000)\r\n"
#endif
#if LOCAL_HELP_HAS_GPS
		"get/set gps duty\r\n"
#endif
		"get/set lat\r\n"
#if ZEPHCORE_HAS_HB_LED
		"get/set leds.hb\r\n"
#endif
#if ZEPHCORE_HAS_LEDS
		"get/set leds.radio\r\n"
#endif
		"get/set lon\r\n"
		"get/set name\r\n"
#if !defined(CONFIG_ZEPHCORE_NO_GPS) && \
	(DT_HAS_COMPAT_STATUS_OKAY(gnss_nmea_generic) || \
	DT_HAS_COMPAT_STATUS_OKAY(quectel_lc76g) || \
	DT_HAS_COMPAT_STATUS_OKAY(luatos_air530z))
		"get/set nav.interval\r\nget/set nav.telemetry.interval\r\n"
#endif
		CLI_NIGHT_WINDOW_HELP
#if defined(CONFIG_BOARD_HELTEC_WIFI_LORA32_V43)
		"get/set output.power [22|28|default] (nominal dBm)\r\n"
#endif
		"get/set owner.info\r\n"
		"get/set path.hash.mode\r\n"
#if IS_ENABLED(CONFIG_BT)
		"get/set pin\r\n"
#endif
		"get/set probe.interval\r\nget/set prv.key\r\nget/set radio\r\n"
#if LOCAL_HELP_HAS_FEM
		"get/set radio.fem.rxgain\r\n"
#endif
		"get/set radio.rxgain\r\n"
		"get/set sos.group\r\nget/set sos.group.key\r\nget/set sos.private\r\n"
#if LOCAL_HELP_HAS_GPS
		"get/set tracking.group\r\nget/set tracking.group.key\r\n"
		"get/set tracking.interval\r\nget/set tracking.private\r\n"
#endif
		"get/set tx\r\nget/set tz.offset (hours)\r\n"
		"get/set v.batteryalert\r\nget/set v.contact\r\n"
		"stats-packets\r\nstats-radio\r\nstats-core\r\nclear stats\r\n"
#if COMPANION_HELP_HAS_OTA
		"start ota\r\n"
#endif
#if defined(CONFIG_ZEPHCORE_CLI_DFU)
		"start dfu\r\n"
#endif
#if defined(CONFIG_ZEPHCORE_WIFI_OTA) || defined(CONFIG_ZEPHCORE_BLE_OTA)
		"stop ota\r\n"
#endif
		"reboot\r\n"
#if IS_ENABLED(CONFIG_POWEROFF)
		"shutdown\r\n"
#endif
		"erase\r\nhelp";
	static const char repeater[] =
#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
		"CLI repeater-bridge:\r\n"
#else
		"CLI repeater:\r\n"
#endif
		"ver\r\nboard\r\nbat (V, %, uptime, alert settings)\r\nuptime\r\n"
		"advert\r\nadvert.zerohop\r\nalerts join [<token>|y]\r\n"
#if defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && \
	CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS > 0
		"autoshutdown [on|off]\r\n"
#endif
		"bat.alert [on|off] (default on)\r\nbat.stats [on|off] (default off)\r\n"
		CLI_BL_SWITCH_HELP
#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
		"bridge [on|off|ping|logs|keygen] (keygen: local)\r\n"
		"bridge bonds\r\n"
		"bridge logs [N|clear]\r\n"
		"bridge unpair (bond reset after disconnect)\r\n"
#endif
#if ZC_HAS_CHARGE_WAIT
		"chargewait [on|off]\r\n"
#endif
		"clock\r\nclock sync\r\ndiscover.neighbors\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
		"display.rotate [on|off]\r\n"
#endif
#if !defined(CONFIG_ZEPHCORE_NO_GPS) && \
	(DT_HAS_COMPAT_STATUS_OKAY(gnss_nmea_generic) || \
    DT_HAS_COMPAT_STATUS_OKAY(u_blox_m8) || \
    DT_HAS_COMPAT_STATUS_OKAY(u_blox_f9p) || \
    DT_HAS_COMPAT_STATUS_OKAY(quectel_lcx6g) || \
    DT_HAS_COMPAT_STATUS_OKAY(quectel_lc76g) || \
    DT_HAS_COMPAT_STATUS_OKAY(luatos_air530z))
		"gps [on|off|once|sync|fix|setloc|advert]\r\n"
		"gps diag [on|off]\r\n"
#ifdef CONFIG_ZEPHCORE_GPS_GUARD
		"gps fence [<m>]\r\n"
#endif
		"gps firstfix [<time>]\r\n"
#ifdef CONFIG_ZEPHCORE_GPS_GUARD
		"gps guard [on|off|accept]\r\n"
#endif
		"gps period [<time>]\r\n"
#ifdef CONFIG_ZEPHCORE_GPS_GUARD
		"gps ref\r\n"
#endif
#endif
#if LOCAL_HELP_HAS_INPUT_ROTATE
		"input.rotate [on|off]\r\n"
#endif
#if ZEPHCORE_HAS_LEDS
		"leds [on|off]\r\n"
#endif
		"meshtimesync [on|off]\r\n"
		"neighbor.remove <pubkey>\r\nneighbors\r\n"
		CLI_NIGHT_SWITCH_HELP
		"password <value>\r\npower\r\n"
#if ZC_PM_LIGHT_SLEEP
		"powersaving [on|off]\r\n"
#endif
		"region [def|get|put|remove|list|load|save]\r\n"
		"region [allowf|denyf|home|default]\r\n"
		"sensor get <key>\r\nsensor list <start>\r\nsensor set <key> <value>\r\n"
		"setperm <permissions> <pubkey>\r\n"
#if defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && \
	CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS > 0
		"shutdown.alert [on|off]\r\n"
#endif
		"tempradio <freq> <bw> <sf> <cr> <minutes>\r\n"
		"time <epoch>\r\n"
		"get acl\r\n"
		"get bootloader.ver\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
		"get bridge.delay\r\n"
		"get bridge.mac\r\n"
#endif
		"get cad\r\n"
		"get cad.stats\r\n"
		"get dc.restarts\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_RADIO_LR2021)
		"get freqerr\r\n"
#endif
#if !defined(CONFIG_ZEPHCORE_NO_GPS) && \
	(DT_HAS_COMPAT_STATUS_OKAY(gnss_nmea_generic) || \
    DT_HAS_COMPAT_STATUS_OKAY(u_blox_m8) || \
    DT_HAS_COMPAT_STATUS_OKAY(u_blox_f9p) || \
    DT_HAS_COMPAT_STATUS_OKAY(quectel_lcx6g) || \
    DT_HAS_COMPAT_STATUS_OKAY(quectel_lc76g) || \
    DT_HAS_COMPAT_STATUS_OKAY(luatos_air530z))
		"get gps\r\n"
		"get gps diag\r\n"
#endif
		"get lbt.stats\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_LOOP_WAKE_STATS)
		"get loop.wakes\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_MEM_STATS)
		"get mem [<n>]\r\n"
#endif
#if ZC_PM_LIGHT_SLEEP
		"get pm\r\n"
#endif
		"get public.key\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_POWER_DIAG)
		"get pwr [<n>]\r\n"
#endif
#if defined(CONFIG_ZEPHCORE_CLI_PWRMGT)
		"get pwrmgt.bootmv\r\n"
#endif
		"get pwrmgt.bootreason\r\n"
#if defined(CONFIG_ZEPHCORE_CLI_PWRMGT)
		"get pwrmgt.source\r\n"
#endif
		"get pwrmgt.support\r\n"
		"get role\r\n"
		"get txdelay\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_UPLINK) && IS_ENABLED(CONFIG_MQTT_LIB)
		"get uplink.status\r\n"
#endif
		"set adc.multiplier full\r\n"
		"set adc.multiplier target <mV>\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
		"set bridge.key <32-hex>\r\n"
#endif
		"set cad.reset\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_UPLINK) && IS_ENABLED(CONFIG_MQTT_LIB)
		"set uplink.mqtt.password <password>\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_UPLINK) && IS_ENABLED(CONFIG_MQTT_LIB)
		"set uplink.wifi.psk <password>\r\n"
#endif
		"get/set adc.multiplier\r\n"
		"get/set advert.interval\r\n"
		"get/set advert.loc\r\n"
		"get/set af\r\n"
		"get/set alerts.group <name> (default #repeaters)\r\n"
		"get/set alerts.group.key <32-hex>\r\nget/set alerts.private 0|1\r\n"
#if defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && \
	CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS > 0
		"get/set autoshutdown.threshold <mV> (" STRINGIFY(AUTO_SHUTDOWN_FLOOR_MV) "..4200)\r\n"
#endif
		"get/set bat.alert.interval <hours> (1..168, default 12)\r\n"
		"get/set bat.alert.threshold <mV> (2800..4200, default battery empty +10%)\r\n"
		CLI_BACKLIGHT_HELP
#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
		"get/set bridge.peer <MAC> [public|random]\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
		"get/set bridge.priority (0..7)\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE) && defined(CONFIG_SOC_FAMILY_ESPRESSIF_ESP32)
		"get/set bridge.type [ble|esp-now]\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE) && !defined(CONFIG_SOC_FAMILY_ESPRESSIF_ESP32)
		"get/set bridge.type ble\r\n"
#endif
		"get/set cad.auto\r\nget/set cad.busycap\r\n"
		"get/set cad.ceiling (5-59 s)\r\nget/set cad.offset\r\n"
#if ZC_HAS_CHARGE_WAIT
		"get/set chargewait.threshold <mV>\r\n"
#endif
		CLI_CLOCK_FACE_HELP
		"get/set dutycycle\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_RADIO_LR2021)
		"get/set extra.sf\r\n"
#endif
		"get/set flood.advert.interval\r\n"
		"get/set flood.max\r\n"
		"get/set flood.max.advert\r\n"
		"get/set flood.max.unscoped\r\n"
		"get/set freq\r\n"
#if LOCAL_HELP_HAS_GPS
		"get/set gps duty\r\n"
		"get/set gps standby\r\n"
#endif
		"get/set guest.password\r\n"
		"get/set int.thresh\r\nget/set lat\r\n"
#if ZEPHCORE_HAS_LEDS
		"get/set leds.brightness\r\n"
#if ZEPHCORE_HAS_HB_LED
		"get/set leds.hb\r\n"
#endif
		"get/set leds.radio\r\n"
#endif
		"get/set lon\r\n"
		"get/set loop.detect\r\n"
		"get/set multi.acks\r\n"
		"get/set name\r\n"
		CLI_NIGHT_WINDOW_HELP
#if defined(CONFIG_BOARD_HELTEC_WIFI_LORA32_V43)
		"get/set output.power [22|28|default] (nominal dBm)\r\n"
#endif
		"get/set owner.info\r\n"
		"get/set path.hash.mode\r\n"
		"get/set probe.interval\r\n"
		"get/set prv.key\r\n"
		"get/set radio\r\n"
#if LOCAL_HELP_HAS_FEM
		"get/set radio.fem.rxgain\r\n"
#endif
		"get/set radio.rxgain\r\n"
		"get/set repeat\r\n"
		"get/set rxduty\r\n"
		"get/set twin.guard\r\n"
		"get/set tx\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
		"get/set tz.offset (hours)\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_UPLINK) && IS_ENABLED(CONFIG_MQTT_LIB)
		"get/set uplink.enable\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_UPLINK) && IS_ENABLED(CONFIG_MQTT_LIB)
		"get/set uplink.mqtt.host\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_UPLINK) && IS_ENABLED(CONFIG_MQTT_LIB)
		"get/set uplink.mqtt.iata\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_UPLINK) && IS_ENABLED(CONFIG_MQTT_LIB)
		"get/set uplink.mqtt.port\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_UPLINK) && IS_ENABLED(CONFIG_MQTT_LIB)
		"get/set uplink.mqtt.tls\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_UPLINK) && IS_ENABLED(CONFIG_MQTT_LIB)
		"get/set uplink.mqtt.user\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_REPEATER_UPLINK) && IS_ENABLED(CONFIG_MQTT_LIB)
		"get/set uplink.wifi.ssid\r\n"
#endif
#if IS_ENABLED(CONFIG_LOG)
		"log start\r\nlog stop\r\n"
#endif
		"stats-packets\r\n"
		"stats-radio\r\n"
		"stats-core\r\n"
		"stats-charge\r\n"
		"clear stats\r\n"
#if LOCAL_HELP_HAS_DFU
		"start dfu\r\n"
#endif
#if defined(CONFIG_SOC_SERIES_NRF52) || IS_ENABLED(CONFIG_ZEPHCORE_WIFI_OTA)
		"start ota\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_WIFI_OTA)
		"stop ota\r\n"
#endif
		"reboot\r\n"
		"shutdown\r\n"
		"erase\r\n"
		"help";
	static_assert(sizeof(repeater) <= REPEATER_CLI_TX_BUF_SIZE);
	static const char room_server[] =
		"CLI room server:\r\n"
		"ver\r\nboard\r\nbat (V, %, uptime, alert settings)\r\nuptime\r\n"
		"advert\r\nadvert.zerohop\r\nalerts join [<token>|y]\r\n"
#if defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && \
	CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS > 0
		"autoshutdown [on|off]\r\n"
#endif
		"bat.alert [on|off] (default on)\r\nbat.stats [on|off] (default off)\r\n"
		CLI_BL_SWITCH_HELP
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_BUZZER)
		ZEPHCORE_BUZZ_USAGE "\r\n"
#endif
		"clock\r\nclock sync\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
		"display.rotate [on|off]\r\n"
#endif
#if !defined(CONFIG_BOARD_RPI_PICO)
#if LOCAL_HELP_HAS_GPS
		"gps [on|off|once|sync|fix|setloc|advert]\r\n"
		"gps diag [on|off]\r\n"
#ifdef CONFIG_ZEPHCORE_GPS_GUARD
		"gps fence [<m>]\r\n"
#endif
		"gps firstfix [<time>]\r\n"
#ifdef CONFIG_ZEPHCORE_GPS_GUARD
		"gps guard [on|off|accept]\r\n"
#endif
		"gps period [<time>]\r\n"
#ifdef CONFIG_ZEPHCORE_GPS_GUARD
		"gps ref\r\n"
#endif
#else
		"gps setloc|advert\r\n"
#endif
#endif
#if LOCAL_HELP_HAS_INPUT_ROTATE
		"input.rotate [on|off]\r\n"
#endif
#if ZEPHCORE_HAS_LEDS
		"leds [on|off]\r\n"
#endif
		"meshtimesync [on|off]\r\n"
		CLI_NIGHT_SWITCH_HELP
		"password <value>\r\npower\r\n"
#if ZC_PM_LIGHT_SLEEP
		"powersaving [on|off]\r\n"
#endif
		"region [def|get|put|remove|list|load|save]\r\n"
		"region [allowf|denyf|home|default]\r\n"
#if !defined(CONFIG_BOARD_RPI_PICO)
		"sensor get <key>\r\nsensor list <start>\r\nsensor set <key> <value>\r\n"
#endif
		"setperm <permissions> <pubkey>\r\n"
#if defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && \
	CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS > 0
		"shutdown.alert [on|off]\r\n"
#endif
		"tempradio <freq> <bw> <sf> <cr> <minutes>\r\n"
		"time <epoch>\r\n"
		"get acl\r\n"
		"get bootloader.ver\r\n"
		"get cad\r\n"
		"get cad.stats\r\n"
		"get dc.restarts\r\n"
#if !defined(CONFIG_BOARD_RPI_PICO)
#if LOCAL_HELP_HAS_GPS
		"get gps\r\nget gps diag\r\n"
#endif
#endif
		"get lbt.stats\r\n"
		"get public.key\r\n"
		"get pwrmgt.bootreason\r\n"
		"get role\r\n"
		"set cad.reset\r\n"
		"get/set adc.multiplier\r\nget/set advert.interval\r\nget/set advert.loc\r\n"
		"get/set af\r\nget/set alerts.group <name> (default #repeaters)\r\n"
		"get/set alerts.group.key <32-hex>\r\nget/set alerts.private 0|1\r\n"
		"get/set allow.read.only\r\n"
#if defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && \
	CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS > 0
		"get/set autoshutdown.threshold <mV> (" STRINGIFY(AUTO_SHUTDOWN_FLOOR_MV) "..4200)\r\n"
#endif
		"get/set bat.alert.interval <hours> (1..168, default 12)\r\n"
		"get/set bat.alert.threshold <mV> (2800..4200, default battery empty +10%)\r\n"
		CLI_BACKLIGHT_HELP
		"get/set cad.auto\r\nget/set cad.busycap\r\n"
		"get/set cad.ceiling (5-59 s)\r\nget/set cad.offset\r\n"
		CLI_CLOCK_FACE_HELP
		"get/set dutycycle\r\n"
#if IS_ENABLED(CONFIG_ZEPHCORE_RADIO_LR2021)
		"get/set extra.sf\r\n"
#endif
		"get/set flood.advert.interval\r\nget/set flood.max\r\n"
		"get/set flood.max.advert\r\nget/set flood.max.unscoped\r\n"
		"get/set freq\r\n"
#if !defined(CONFIG_BOARD_RPI_PICO)
#if LOCAL_HELP_HAS_GPS
		"get/set gps duty\r\nget/set gps standby\r\n"
#endif
#endif
		"get/set guest.password\r\nget/set int.thresh\r\n"
		"get/set lat\r\n"
#if ZEPHCORE_HAS_LEDS
		"get/set leds.brightness\r\n"
#endif
#if ZEPHCORE_HAS_HB_LED
		"get/set leds.hb\r\n"
#endif
#if ZEPHCORE_HAS_LEDS
		"get/set leds.radio\r\n"
#endif
		"get/set lon\r\n"
		"get/set loop.detect\r\nget/set multi.acks\r\n"
		"get/set name\r\n"
		CLI_NIGHT_WINDOW_HELP
		"get/set owner.info\r\nget/set path.hash.mode\r\n"
		"get/set probe.interval\r\nget/set prv.key\r\nget/set radio\r\n"
#if LOCAL_HELP_HAS_FEM
		"get/set radio.fem.rxgain\r\n"
#endif
		"get/set radio.rxgain\r\nget/set repeat\r\n"
#ifdef CONFIG_ZEPHCORE_MAX_UNSYNCED_POSTS
		"get/set room.posts (1.." STRINGIFY(CONFIG_ZEPHCORE_MAX_UNSYNCED_POSTS) ")\r\n"
#endif
		"get/set rxduty\r\n"
		"get/set tx\r\nget/set tz.offset (hours)\r\n"
		"stats-packets\r\nstats-radio\r\nstats-core\r\nstats-charge\r\nclear stats\r\n"
#if LOCAL_HELP_HAS_DFU
		"start dfu\r\n"
#endif
#if defined(CONFIG_SOC_SERIES_NRF52) || IS_ENABLED(CONFIG_ZEPHCORE_WIFI_OTA)
		"start ota\r\n"
#endif
#if IS_ENABLED(CONFIG_ZEPHCORE_WIFI_OTA)
		"stop ota\r\n"
#endif
		"reboot\r\n"
#if IS_ENABLED(CONFIG_POWEROFF)
		"shutdown\r\n"
#endif
		"erase\r\nhelp";

	switch (role) {
	case LocalCLIHelpRole::Companion: return companion;
	case LocalCLIHelpRole::Repeater: return repeater;
	case LocalCLIHelpRole::RoomServer: return room_server;
	}
	return nullptr;
}

