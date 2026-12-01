/*
 * SPDX-License-Identifier: MIT
 *
 * Low-battery alert of the server roles (repeater, room server): the `bat`
 * command, `get|set battery.*`, and the periodic check that builds the group
 * message. The mesh sends it. Main thread only.
 */

#pragma once

#include <mesh/Mesh.h>
#include <mesh/MeshCore.h>
#include "RepeaterDataStore.h"

class BatteryAlert {
public:
	void begin(RepeaterDataStore* store, mesh::RTCClock& rtc);

	/* `bat` and `get|set battery.*`; false when the command is not ours. */
	bool handleCommand(const char* command, char* reply, mesh::MainBoard& board);

	/* True while a periodic check is armed; msUntilCheck() is then its deadline. */
	bool armed() const { return prefs_.enabled && prefs_.threshold_mv != 0; }
	uint32_t msUntilCheck() const;

	/* Takes one sample when due. True: an alert must go out now, `data` holds
	 * the plaintext (timestamp, flags, text) of `len` bytes for `channel`. */
	bool poll(mesh::MainBoard& board, mesh::RTCClock& rtc, const char* node_name,
		  mesh::GroupChannel& channel, uint8_t* data, size_t& len);

	/* The alert from poll() was queued. */
	void sent(mesh::RTCClock& rtc);

	static void formatUptime(uint64_t uptime_ms, char* out, size_t out_len);

	static constexpr size_t DATA_SIZE = 5 + 160 + 1;

private:
	RepeaterDataStore* store_ = nullptr;
	RepeaterBatteryPrefs prefs_;
	uint64_t check_at_ = 0;
	int64_t last_alert_at_ = 0;
	bool alert_sent_ = false;
	uint8_t low_samples_ = 0;
};
