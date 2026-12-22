/*
 * SPDX-License-Identifier: MIT
 * ZephCore - Repeater
 *
 * The repeater role's entry point: its mesh object, and the ServerRole that
 * hands it to the shared server code (server_main_common.cpp).
 */

#include "server_main_common.h"
#include <app/RepeaterMesh.h>
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(zephcore_repeater_main, CONFIG_ZEPHCORE_MAIN_LOG_LEVEL);
#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
#include <app/RepeaterBridge.h>
#endif

#ifdef ZEPHCORE_LORA
static RepeaterShared repeater_shared;
static StaticPoolPacketManager repeater_packets;
static RepeaterMesh repeater_mesh(zephyr_board, lora_radio, ms_clock, zephyr_rng, rtc_clock, mesh_tables,
				  repeater_shared, repeater_packets);
#endif

static const ServerRole repeater_role = {
	.name = "Repeater",
	.name_prefix = "Repeater",
#ifdef ZEPHCORE_LORA
	.mesh = &repeater_mesh,
	.callbacks = &repeater_mesh,
	.prefs = repeater_mesh.getNodePrefs(),
	.begin = [](RepeaterDataStore *store) {
		repeater_mesh.begin(store);
#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
		if (!repeater_bridge_start(store, &repeater_mesh)) {
			LOG_ERR("Repeater bridge start failed");
		}
#endif
	},
	.loop = [] { repeater_mesh.loop(); },
	.handle_command = [](char *command, char *reply) { repeater_mesh.handleCommand(0, command, reply); },
	.note_gps_time_sync = [] { repeater_mesh.noteGPSTimeSync(); },
	.send_shutdown_notice = [](uint16_t mv) { return repeater_mesh.sendShutdownNotice(mv); },
#if ZC_HAS_CHARGE_WAIT
	.send_charge_wait_notice = [](bool enter, uint16_t mv, const char *states) {
		return repeater_mesh.sendChargeWaitNotice(enter, mv, states);
	},
#endif
	.tx_pending = [] { return repeater_mesh.txPending(); },
#endif
};

int main(void)
{
	return server_main(repeater_role);
}
