/*
 * SPDX-License-Identifier: MIT
 * Categorized help for the repeater's remote CLI.
 */
#pragma once

#include <string.h>
#if defined(__ZEPHYR__)
#include <zephyr/devicetree.h>
#include <helpers/pm_sleep_guard.h>
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY)
#include <helpers/ui/display.h>
#define REPEATER_HELP_HAS_DISPLAY_ROTATE MC_DISPLAY_ROTATE_SUPPORTED
#else
#define REPEATER_HELP_HAS_DISPLAY_ROTATE 0
#endif
#ifdef CONFIG_ZEPHCORE_NO_GPS
#define REPEATER_HELP_HAS_GNSS 0
#else
#define REPEATER_HELP_HAS_GNSS (DT_HAS_COMPAT_STATUS_OKAY(gnss_nmea_generic) || \
	DT_HAS_COMPAT_STATUS_OKAY(quectel_lc76g) || \
	DT_HAS_COMPAT_STATUS_OKAY(luatos_air530z))
#endif
#define REPEATER_HELP_HAS_ADC (DT_NODE_EXISTS(DT_PATH(zephyr_user)) && \
	DT_NODE_HAS_PROP(DT_PATH(zephyr_user), io_channels))
#define REPEATER_HELP_HAS_FEM DT_NODE_HAS_PROP(DT_ALIAS(lora0), lna_bypass_gpios)
#define REPEATER_HELP_HAS_PM ZC_PM_LIGHT_SLEEP
#define REPEATER_HELP_HAS_RADIO_LED (DT_NODE_EXISTS(DT_ALIAS(lora_tx_led)) || \
	DT_NODE_EXISTS(DT_ALIAS(lora_tx_pwm_led)))
#define REPEATER_HELP_HAS_HB_LED (DT_NODE_HAS_PROP(DT_ALIAS(led0), gpios) || \
	DT_NODE_HAS_PROP(DT_ALIAS(led1), gpios))
#include <helpers/ChargeWaitPolicy.h>
#define REPEATER_HELP_HAS_CHARGE_WAIT ZC_HAS_CHARGE_WAIT
#if defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS > 0
#define REPEATER_HELP_HAS_AUTO_SHUTDOWN 1
#else
#define REPEATER_HELP_HAS_AUTO_SHUTDOWN 0
#endif
#else
#define REPEATER_HELP_HAS_GNSS 1
#define REPEATER_HELP_HAS_ADC 1
#define REPEATER_HELP_HAS_FEM 1
#define REPEATER_HELP_HAS_PM 1
#define REPEATER_HELP_HAS_RADIO_LED 1
#define REPEATER_HELP_HAS_HB_LED 1
#define REPEATER_HELP_HAS_DISPLAY_ROTATE 1
#define REPEATER_HELP_HAS_CHARGE_WAIT 1
#define REPEATER_HELP_HAS_AUTO_SHUTDOWN 1
#endif
/* `start ota`: the bootloader's BLE DFU on nRF52, the WiFi OTA server where built. */
#if !defined(__ZEPHYR__) || defined(CONFIG_SOC_SERIES_NRF52) || defined(CONFIG_ZEPHCORE_WIFI_OTA)
#define REPEATER_HELP_HAS_OTA 1
#else
#define REPEATER_HELP_HAS_OTA 0
#endif
#define REPEATER_HELP_HAS_LEDS (REPEATER_HELP_HAS_RADIO_LED || REPEATER_HELP_HAS_HB_LED)
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY)
#define REPEATER_HELP_HAS_DISPLAY 1
#else
#define REPEATER_HELP_HAS_DISPLAY 0
#endif
#define REPEATER_HELP_HAS_UI (REPEATER_HELP_HAS_LEDS || REPEATER_HELP_HAS_DISPLAY)
#if defined(CONFIG_ZEPHCORE_RADIO_SX127X)
#define REPEATER_HELP_HAS_CAD 0
#else
#define REPEATER_HELP_HAS_CAD 1
#endif

/* A tagged remote reply has 158 bytes including its terminator. */
#define REPEATER_REMOTE_HELP_CAP 158

#define REMOTE_HELP_STRING(name, value) \
	static const char name[] = value; \
	static_assert(sizeof(name) <= REPEATER_REMOTE_HELP_CAP)

static inline const char *repeater_remote_cli_help(const char *line, bool bridge_ble = true)
{
	REMOTE_HELP_STRING(groups,
		"id | access | alerts | rf | region | cad | mesh | flood | find | gps"
#if REPEATER_HELP_HAS_UI
		" | ui"
#endif
		" | "
		"power | bat"
#if REPEATER_HELP_HAS_GNSS
		" | sensor"
#endif
#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
		" | bridge | bridge.cfg"
#endif
#if defined(CONFIG_ZEPHCORE_REPEATER_UPLINK) && defined(CONFIG_MQTT_LIB)
		" | uplink"
#endif
		" | stat"
#if defined(CONFIG_LOG)
		" | log"
#endif
		" | sys\nhelp <grp>");  /* <grp>, not <group>: the full list is 158 bytes */
	REMOTE_HELP_STRING(id,
		"get public.key\nget role\nget/set name\nget/set owner.info\nset prv.key");
	/* As the companion's rf / rf.adv; rf.adv is reached from the last line
	 * of rf, the group list has no room for it. */
	REMOTE_HELP_STRING(rf,
		"get freq\n"
#if defined(CONFIG_ZEPHCORE_RADIO_LR2021)
		"get freqerr\n"
#endif
		"get/set af\nget/set dutycycle\nget/set path.hash.mode\nget/set radio\n"
		"get/set tx\ntempradio f bw sf cr min\nhelp rf.adv");
	REMOTE_HELP_STRING(rf_adv,
#if defined(CONFIG_ZEPHCORE_RADIO_LR2021)
		"get/set extra.sf\n"
#endif
		"get/set int.thresh"
#if REPEATER_HELP_HAS_FEM
		"\nget/set radio.fem.rxgain"
#endif
#if !defined(CONFIG_ZEPHCORE_RADIO_SX127X)
		"\nget/set radio.rxgain"
#endif
#if REPEATER_HELP_HAS_CAD
		"\nget/set rxduty"
#endif
		);
	/* cad.ceiling is the LBT limit on every radio; the rest needs CAD. */
	REMOTE_HELP_STRING(cad,
#if REPEATER_HELP_HAS_CAD
		"get cad\nget cad.stats\nget txdelay\nset cad.reset\n"
		"get/set cad.auto\nget/set cad.busycap\n"
#endif
		"get/set cad.ceiling"
#if REPEATER_HELP_HAS_CAD
		"\nget/set cad.offset\nget/set probe.interval"
#endif
		);
	REMOTE_HELP_STRING(mesh,
		"advert[.zerohop]\nmeshtimesync [on|off]\nget/set advert.interval\n"
		"get/set loop.detect\nget/set multi.acks\nget/set repeat\n"
		"get/set twin.guard");
	REMOTE_HELP_STRING(flood,
		"get/set flood.advert.interval\nget/set flood.max\n"
		"get/set flood.max.advert\nget/set flood.max.unscoped");
	REMOTE_HELP_STRING(find,
		"discover.neighbors\nneighbors\nneighbor.remove <pubkey>");
	REMOTE_HELP_STRING(region,
		"region\nregion [def|get|put|remove|list|load|save]\n"
		"region [allowf|denyf|home|default]");
	REMOTE_HELP_STRING(access,
		"alerts join [<token>|y]\npassword <value>\nsetperm <permissions> <pubkey>\n"
		"get/set alerts.group.key\nget/set alerts.private\nget/set guest.password");
#if REPEATER_HELP_HAS_GNSS
	REMOTE_HELP_STRING(gps,
		"gps [on|off|once|sync|fix|fix_stats|period|firstfix|setloc|advert]\n"
		"get/set gps duty\nget/set gps standby\nget/set lat\nget/set lon\nhelp gps.diag");
	/* Reached from the last line of gps: the group list has no room for it. */
	REMOTE_HELP_STRING(gps_diag, "gps diag [on|off]\nget gps diag");
#else
	REMOTE_HELP_STRING(gps, "gps advert\nget/set lat\nget/set lon");
#endif
#if REPEATER_HELP_HAS_UI
	REMOTE_HELP_STRING(ui,
#if REPEATER_HELP_HAS_DISPLAY
#if REPEATER_HELP_HAS_DISPLAY_ROTATE
		"\ndisplay.rotate [on|off]"
#endif
		"\ninput.rotate [on|off]"
#endif
#if REPEATER_HELP_HAS_LEDS
		"\nleds [on|off]\nget/set leds.brightness"
#endif
#if REPEATER_HELP_HAS_HB_LED
		"\nget/set leds.hb"
#endif
#if REPEATER_HELP_HAS_RADIO_LED
		"\nget/set leds.radio"
#endif
#if REPEATER_HELP_HAS_DISPLAY
		"\nget/set tz.offset"
#if MC_DISPLAY_HAS_BACKLIGHT
		"\nhelp light"
#endif
#endif
		);
#endif
#if REPEATER_HELP_HAS_DISPLAY
#if MC_DISPLAY_HAS_BACKLIGHT
	/* Backlight settings, reached from the last line of ui: the group list
	 * has no room for it. */
	REMOTE_HELP_STRING(ui_bl,
		"nightmode [on|off]\n"
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
		"get/set bl.brightness\n"
#endif
#ifdef CONFIG_ZEPHCORE_UI_CHARGE_BREATH
		"get/set bl.charge [fade|on|off]\n"
#endif
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
		"get/set bl.night\n"
#endif
		"get/set bl.night_end\nget/set bl.night_start\nget/set bl.timeout");
#endif
#endif
	REMOTE_HELP_STRING(power,
		"power\n"
#if ZC_PM_LIGHT_SLEEP
		"powersaving [on|off]\n"
#endif
		"get pwrmgt.support\n"
#if defined(CONFIG_ZEPHCORE_CLI_PWRMGT)
		"get pwrmgt.source\n"
#endif
		"get pwrmgt.bootreason"
#if defined(CONFIG_ZEPHCORE_CLI_PWRMGT)
		"\nget pwrmgt.bootmv"
#endif
		);
	REMOTE_HELP_STRING(bat,
		"bat"
#if REPEATER_HELP_HAS_CHARGE_WAIT
		"\nchargewait [on|off]"
#endif
#if REPEATER_HELP_HAS_AUTO_SHUTDOWN
		"\nautoshutdown [on|off]"
#endif
#if REPEATER_HELP_HAS_ADC
		"\nget/set adc.multiplier"
#endif
#if REPEATER_HELP_HAS_AUTO_SHUTDOWN
		"\nget/set autoshutdown.threshold"
#endif
#if REPEATER_HELP_HAS_CHARGE_WAIT
		"\nget/set chargewait.threshold"
#endif
		);
	REMOTE_HELP_STRING(alerts,
		"bat.alert [on|off]\nbat.stats [on|off]\n"
#if REPEATER_HELP_HAS_AUTO_SHUTDOWN
		"shutdown.alert [on|off]\n"
#endif
		"get/set alerts.group\nget/set bat.alert.interval\nget/set bat.alert.threshold");
#if REPEATER_HELP_HAS_GNSS
	REMOTE_HELP_STRING(sensor,
		"sensor get <key>\nsensor set <key> <value>\nsensor list <start>");
#endif
	REMOTE_HELP_STRING(stat,
		"stats-packets\nstats-radio\nstats-core\nstats-charge\nclear stats\nget lbt.stats"
#if REPEATER_HELP_HAS_PM
		"\nget pm"
#endif
#if defined(CONFIG_ZEPHCORE_MEM_STATS)
		"\nget mem [<n>]"
#endif
#if defined(CONFIG_ZEPHCORE_POWER_DIAG)
		"\nget pwr [<n>]"
#endif
#if defined(CONFIG_ZEPHCORE_LOOP_WAKE_STATS)
		"\nget loop.wakes"
#endif
		);
#if defined(CONFIG_LOG)
	REMOTE_HELP_STRING(log,
		"log start\nlog stop");
#endif
	REMOTE_HELP_STRING(sys,
		"ver\nboard\nuptime\nclock\nclock sync\ntime <epoch>\n"
#if REPEATER_HELP_HAS_CAD
		"get dc.restarts\n"
#endif
		"get bootloader.ver\n"
#if defined(CONFIG_ZEPHCORE_CLI_DFU)
		"start dfu\n"
#endif
#if REPEATER_HELP_HAS_OTA
		"start ota\n"
#endif
#if defined(CONFIG_ZEPHCORE_WIFI_OTA)
		"stop ota\n"
#endif
		"reboot"
#if defined(CONFIG_POWEROFF)
		"\nshutdown"
#endif
		);
#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
	REMOTE_HELP_STRING(bridge_ble_help,
		"bridge [on|off|ping|unpair|bonds]\nbridge logs [N|clear]\n"
		"get bridge.delay\nget bridge.mac");
	REMOTE_HELP_STRING(bridge_espnow_help,
		"bridge [on|off|ping]\nget bridge.delay\nget bridge.mac");
	REMOTE_HELP_STRING(bridge_cfg_help,
		"set bridge.key <32-hex>\nget/set bridge.peer\n"
		"get/set bridge.priority\nget/set bridge.type");
#endif
#if defined(CONFIG_ZEPHCORE_REPEATER_UPLINK) && defined(CONFIG_MQTT_LIB)
	REMOTE_HELP_STRING(uplink,
		"get uplink.status\nget/set uplink.enable\nset uplink.wifi.psk\n"
		"get/set uplink.mqtt.host|port|tls|user|iata\n"
		"set uplink.mqtt.password\nget/set uplink.wifi.ssid");
#endif

	if (strcmp(line, "help") == 0 || strcmp(line, "?") == 0) return groups;
	if (strcmp(line, "help id") == 0) return id;
	if (strcmp(line, "help access") == 0) return access;
	if (strcmp(line, "help rf") == 0) return rf;
	if (strcmp(line, "help rf.adv") == 0) return rf_adv;
	if (strcmp(line, "help region") == 0) return region;
	if (strcmp(line, "help cad") == 0) return cad;
	if (strcmp(line, "help mesh") == 0) return mesh;
	if (strcmp(line, "help flood") == 0) return flood;
	if (strcmp(line, "help find") == 0) return find;
	if (strcmp(line, "help gps") == 0) return gps;
#if REPEATER_HELP_HAS_GNSS
	if (strcmp(line, "help gps.diag") == 0) return gps_diag;
#endif
#if REPEATER_HELP_HAS_UI
	if (strcmp(line, "help ui") == 0) return ui + 1;  /* lines start with \n */
#endif
#if REPEATER_HELP_HAS_DISPLAY
#if MC_DISPLAY_HAS_BACKLIGHT
	if (strcmp(line, "help light") == 0) return ui_bl;
#endif
#endif
	if (strcmp(line, "help power") == 0) return power;
	if (strcmp(line, "help bat") == 0) return bat;
	if (strcmp(line, "help alerts") == 0) return alerts;
#if REPEATER_HELP_HAS_GNSS
	if (strcmp(line, "help sensor") == 0) return sensor;
#endif
	if (strcmp(line, "help stat") == 0) return stat;
#if defined(CONFIG_LOG)
	if (strcmp(line, "help log") == 0) return log;
#endif
	if (strcmp(line, "help sys") == 0) return sys;
#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
	if (strcmp(line, "help bridge") == 0) return bridge_ble ? bridge_ble_help : bridge_espnow_help;
	if (strcmp(line, "help bridge.cfg") == 0) return bridge_cfg_help;
#else
	(void)bridge_ble;
#endif
#if defined(CONFIG_ZEPHCORE_REPEATER_UPLINK) && defined(CONFIG_MQTT_LIB)
	if (strcmp(line, "help uplink") == 0) return uplink;
#endif
	return nullptr;
}

#undef REMOTE_HELP_STRING
#undef REPEATER_REMOTE_HELP_CAP
#undef REPEATER_HELP_HAS_GNSS
#undef REPEATER_HELP_HAS_ADC
#undef REPEATER_HELP_HAS_FEM
#undef REPEATER_HELP_HAS_PM
#undef REPEATER_HELP_HAS_RADIO_LED
#undef REPEATER_HELP_HAS_HB_LED
#undef REPEATER_HELP_HAS_LEDS
#undef REPEATER_HELP_HAS_DISPLAY
#undef REPEATER_HELP_HAS_UI
#undef REPEATER_HELP_HAS_DISPLAY_ROTATE
#undef REPEATER_HELP_HAS_CAD
