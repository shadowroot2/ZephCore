/*
 * SPDX-License-Identifier: MIT
 * No-op stubs for the UI API on headless builds.
 *
 * Companion code (CompanionMesh, main_companion, ui_mesh_actions) calls
 * ui_init / ui_notify / ui_set_* / etc. unconditionally -- these are normally
 * provided by helpers/ui-button/ui_task.c or helpers/ui-joystick/.
 * On a Linux SBC build with no display/buttons/buzzer those source files
 * are not compiled, so we provide weak no-op implementations here.
 *
 * Signatures must match ui_task.h. Weak symbols are overridden by the
 * real ui_task.c on any board where a UI variant is enabled, so this
 * file is harmless to include in every build (we only add it when no
 * UI variant is active).
 */

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/kernel.h>
#ifdef CONFIG_POWEROFF
#include <zephyr/sys/poweroff.h>
#endif

#include "ui_task.h"
#include "led_gate.h"

#define WEAK __attribute__((weak))

WEAK int  ui_init(void)                                              { return 0; }
WEAK void ui_play_startup_chime(void)                                { }
WEAK void ui_led_heartbeat_init(void)                                { }

WEAK void ui_notify(enum ui_event event)
{
	ARG_UNUSED(event);
}

WEAK void ui_request_render(void) { }
WEAK void ui_show_dfu_mode(const char *text) { (void)text; }
WEAK void ui_play_update_melody(bool ota) { (void)ota; }
WEAK void ui_radio_flash(bool on) { (void)on; }
WEAK bool ui_shutdown_in_progress(void) { return false; }

WEAK void ui_set_msg_count(uint16_t count)
{
	ARG_UNUSED(count);
}

WEAK void ui_set_radio_params(uint32_t freq_hz, uint8_t sf,
			       uint16_t bw_khz_x10, uint8_t cr,
			       int8_t tx_power, int16_t noise_floor)
{
	ARG_UNUSED(freq_hz); ARG_UNUSED(sf); ARG_UNUSED(bw_khz_x10);
	ARG_UNUSED(cr); ARG_UNUSED(tx_power); ARG_UNUSED(noise_floor);
}

WEAK void ui_set_radio_runtime(uint8_t sync_word,
			       uint16_t preamble_len, bool rx_duty_cycle,
			       bool radio_ready, bool in_rx, bool tx_active)
{
	ARG_UNUSED(sync_word);
	ARG_UNUSED(preamble_len); ARG_UNUSED(rx_duty_cycle);
	ARG_UNUSED(radio_ready); ARG_UNUSED(in_rx); ARG_UNUSED(tx_active);
}

WEAK void ui_set_radio_stats(uint32_t packets_rx, uint32_t packets_tx,
			     uint32_t packets_err)
{
	ARG_UNUSED(packets_rx); ARG_UNUSED(packets_tx); ARG_UNUSED(packets_err);
}

WEAK void ui_set_gps_data(bool has_fix, uint8_t sats,
			   int32_t lat_e7, int32_t lon_e7, int32_t alt_mm)
{
	ARG_UNUSED(has_fix); ARG_UNUSED(sats);
	ARG_UNUSED(lat_e7); ARG_UNUSED(lon_e7); ARG_UNUSED(alt_mm);
}

WEAK void ui_set_battery(uint16_t mv, uint8_t pct)
{
	ARG_UNUSED(mv); ARG_UNUSED(pct);
}

WEAK void ui_set_clock(uint32_t epoch)
{
	ARG_UNUSED(epoch);
}

WEAK void ui_set_tz(int16_t minutes)
{
	ARG_UNUSED(minutes);
}

WEAK void ui_add_recent(const char *name, int16_t rssi, uint32_t age_s)
{
	ARG_UNUSED(name); ARG_UNUSED(rssi); ARG_UNUSED(age_s);
}

WEAK void ui_set_node_name(const char *name)
{
	ARG_UNUSED(name);
}

WEAK void ui_clear_recent(void) { }

WEAK void ui_set_gps_available(bool available)
{
	ARG_UNUSED(available);
}

WEAK void ui_set_gps_switch(bool present, bool enabled)
{
	ARG_UNUSED(present); ARG_UNUSED(enabled);
}

WEAK bool ui_gps_switch_present(void) { return false; }
WEAK bool ui_gps_switch_is_on(void) { return false; }

WEAK void ui_set_gps_enabled(bool enabled)
{
	ARG_UNUSED(enabled);
}

WEAK void ui_set_gps_state(uint8_t state, uint32_t last_fix_age_s,
			    uint32_t next_search_s)
{
	ARG_UNUSED(state);
	ARG_UNUSED(last_fix_age_s); ARG_UNUSED(next_search_s);
}

WEAK void ui_set_ble_enabled(bool enabled)
{
	ARG_UNUSED(enabled);
}

WEAK void ui_set_link_transports(uint8_t mask)
{
	ARG_UNUSED(mask);
}

WEAK void ui_set_wifi(uint8_t state, const char *ssid, const char *ip,
		      uint16_t port)
{
	ARG_UNUSED(state); ARG_UNUSED(ssid); ARG_UNUSED(ip); ARG_UNUSED(port);
}

WEAK void ui_set_wifi_enabled(bool enabled)
{
	ARG_UNUSED(enabled);
}

WEAK void ui_set_buzzer_mode(uint8_t mode)
{
	ARG_UNUSED(mode);
}

WEAK void ui_set_bridge_metrics(uint8_t priority, uint32_t forwarded, uint32_t skipped)
{
	ARG_UNUSED(priority); ARG_UNUSED(forwarded); ARG_UNUSED(skipped);
}

/* Not a no-op: a headless build still has the LoRa TX LED, and the gate that
 * governs it lives outside the UI layer precisely so this case works. */
WEAK void ui_set_motion_wake(bool wrist, bool tap) { ARG_UNUSED(wrist); ARG_UNUSED(tap); }
WEAK void ui_set_leds_disabled(bool disabled)
{
	zephcore_leds_set_disabled(disabled);
}

WEAK bool ui_leds_disabled(void)
{
	return true;
}

WEAK void ui_set_heartbeat_led(bool enabled)
{
	ARG_UNUSED(enabled);
}

WEAK void ui_led_force_tx(void) { }
WEAK void ui_led_confirm_state(bool enabled) { ARG_UNUSED(enabled); }
WEAK void ui_led_set_ble_connected(bool connected) { ARG_UNUSED(connected); }
WEAK void ui_led_set_ble_enabled(bool enabled) { ARG_UNUSED(enabled); }

WEAK void ui_shutdown(void)
{
#ifdef CONFIG_POWEROFF
	ui_prepare_for_system_off();
	sys_poweroff();
#endif
}

WEAK void ui_set_offgrid_mode(bool enabled)
{
	ARG_UNUSED(enabled);
}

WEAK void ui_set_battery_provider(uint16_t (*mv)(void), uint8_t (*pct)(void))
{
	ARG_UNUSED(mv);
	ARG_UNUSED(pct);
}

/* No UI, no charge-detect pin: USB presence comes from the board alone. */
static bool (*s_power_source_provider)(void);

WEAK void ui_set_power_source_provider(bool (*provider)(void))
{
	s_power_source_provider = provider;
}

WEAK bool ui_external_power_present(void)
{
	return s_power_source_provider && s_power_source_provider();
}

WEAK void ui_show_low_battery(bool hold) { ARG_UNUSED(hold); }
WEAK void ui_show_cli_shutdown(void) { }
WEAK bool ui_power_off_screen_shown(void) { return false; }

WEAK void ui_refresh_battery(void) { }
WEAK void ui_invalidate_battery_cache(void) { }

WEAK void ui_seed_chat(const char *name, uint8_t kind)
{
	ARG_UNUSED(name); ARG_UNUSED(kind);
}

WEAK void ui_forget_chat(const char *name)
{
	ARG_UNUSED(name);
}

WEAK void ui_notify_contact_msg(uint8_t path_len, const char *from_name,
				 const char *text, uint32_t ts,
				 uint16_t msg_count, uint8_t kind)
{
	ARG_UNUSED(path_len); ARG_UNUSED(from_name);
	ARG_UNUSED(text); ARG_UNUSED(ts); ARG_UNUSED(msg_count);
	ARG_UNUSED(kind);
}

WEAK void ui_notify_channel_msg(const char *channel_name, const char *text,
				 uint32_t ts, uint8_t path_len,
				 uint16_t msg_count, uint8_t kind)
{
	ARG_UNUSED(channel_name); ARG_UNUSED(text); ARG_UNUSED(ts);
	ARG_UNUSED(path_len); ARG_UNUSED(msg_count); ARG_UNUSED(kind);
}

WEAK void ui_push_own_msg(const char *chat_name, bool is_group,
			  const char *text, uint32_t ts)
{
	ARG_UNUSED(chat_name); ARG_UNUSED(is_group);
	ARG_UNUSED(text); ARG_UNUSED(ts);
}

WEAK void ui_own_msg_mark(const char *chat_name, uint32_t ts, uint8_t mark,
			  uint8_t heard)
{
	ARG_UNUSED(chat_name); ARG_UNUSED(ts);
	ARG_UNUSED(mark); ARG_UNUSED(heard);
}

WEAK bool ui_send_try_match_ack(uint32_t ack, uint8_t out_pubkey[6])
{
	ARG_UNUSED(ack); ARG_UNUSED(out_pubkey);
	return false;
}

WEAK void ui_notify_packet_sent(void) { }

/* Input axis flip. The real state lives in ui_common.c, which is compiled
 * whenever any UI hardware is present; a headless build has no input to flip,
 * so the setter is a no-op and the mapper is the identity. The CLI calls
 * these unconditionally. */
WEAK void zephcore_input_set_flipped(bool flipped) { ARG_UNUSED(flipped); }
WEAK bool zephcore_input_is_flipped(void) { return false; }
WEAK uint16_t zephcore_input_map_code(uint16_t code) { return code; }
