/*
 * SPDX-License-Identifier: MIT
 * ZephCore LoRa default parameters
 *
 * The one source of radio defaults. They only seed NodePrefs (initNodePrefs(),
 * RepeaterDataStore's invalid-prefs fallback); the radio itself always reads
 * prefs. Units match NodePrefs.
 */

#pragma once

#include <stdint.h>

namespace mesh {

struct LoRaConfig {
#ifdef CONFIG_ZEPHCORE_DEFAULT_LORA_433
	static constexpr float FREQ_MHZ = 434.030f;       /* ShadoW 433 profile */
#else
	static constexpr float FREQ_MHZ = 867.935f;       /* ShadoW 868 profile */
#endif
	static constexpr float BANDWIDTH_KHZ = 62.5f;
	static constexpr uint8_t SPREADING_FACTOR = 8;
	static constexpr uint8_t CODING_RATE = 8;         /* CR 4/8 */
#ifdef CONFIG_ZEPHCORE_DEFAULT_TX_POWER_DBM
	static constexpr int8_t TX_POWER_DBM = CONFIG_ZEPHCORE_DEFAULT_TX_POWER_DBM; /* per board (external PAs) */
#else
	static constexpr int8_t TX_POWER_DBM = 22;        /* SX1262 max */
#endif
};

} /* namespace mesh */
