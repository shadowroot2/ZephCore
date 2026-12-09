/*
 * SPDX-License-Identifier: MIT
 *
 * The radio's live state into the UI: parameters, runtime flags, counters.
 * One place for both boots, the companion's housekeeping refresh and the
 * server loop, so the roles cannot drift apart.
 */

#pragma once

#include <adapters/radio/LoRaRadio.h>
#include "ui_task.h"

/* Only the RADIO and TRAFFIC pages read it: nothing without a display. */
static inline void ui_push_radio_state(mesh::LoRaRadio &radio)
{
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
	ui_set_radio_params(radio.getActiveFrequencyHz(), radio.getActiveSpreadingFactor(),
			    radio.getActiveBandwidthKHzX10(), radio.getActiveCodingRate(),
			    radio.getConfiguredTxPower(), radio.getNoiseFloor());
	ui_set_radio_runtime(radio.getActiveSyncWord(), radio.getActivePreambleLength(),
			     radio.isRxDutyCycleEnabled(), radio.isRadioReady(),
			     radio.isInRecvMode(), radio.isTxActive());
	ui_set_radio_stats(radio.getPacketsRecv(), radio.getPacketsSent(),
			   radio.getPacketsRecvErrors());
#else
	ARG_UNUSED(radio);
#endif
}
