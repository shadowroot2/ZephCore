/*
 * SPDX-License-Identifier: MIT
 *
 * Low-battery alert of the server roles (repeater, room server): the `bat`
 * command, `get|set battery.*`, the periodic check that builds the alert and
 * the daily battery statistics (BatteryStat), both as group messages. The
 * mesh sends them. Main thread only.
 */

#pragma once

#include <mesh/Mesh.h>
#include <mesh/MeshCore.h>
#include "RepeaterDataStore.h"
#include <helpers/BatteryStat.h>

class BatteryAlert {
public:
	void begin(RepeaterDataStore* store, mesh::RTCClock& rtc);

	/* `bat`, `get|set battery.*` and the alerts group (`alerts join`,
	 * `alerts.group`, `alerts.private`, `alerts.group.key`); false when the
	 * command is not ours. `remote`: it came over the mesh, where the group
	 * key commands are refused. */
	bool handleCommand(const char* command, char* reply, mesh::MainBoard& board,
			   mesh::RNG& rng, bool remote);

	/* True while the alert check or the statistics run, or the join notice
	 * waits; msUntilCheck() is then the nearest deadline. */
	bool armed() const { return alertArmed() || prefs_.stat_enabled || join_notice_; }
	uint32_t msUntilCheck() const;

	/* Takes one sample when due. True: a message must go out now (the join
	 * notice after a group change, an alert or the daily statistics), `data` holds the plaintext (timestamp, flags, text)
	 * of `len` bytes for `channel`. tz_minutes is the local UTC offset. */
	bool poll(mesh::MainBoard& board, mesh::RTCClock& rtc, mesh::RNG& rng, const char* node_name,
		  int16_t tz_minutes, mesh::GroupChannel& channel, uint8_t* data, size_t& len);

	/* The message from poll() was queued. */
	void sent(mesh::RTCClock& rtc);

	/* A power notice for the alerts group: "<name>: <headline>" with charge,
	 * voltage, temperature, uptime and an optional last line (nullptr = none).
	 * The auto-shutdown one ("Отключение!") is the companion's text without a
	 * position. Always built: it does not depend on bat.alert. */
	void noticeMessage(mesh::MainBoard& board, mesh::RTCClock& rtc, const char* node_name,
			   uint16_t mv, const char* headline, const char* extra,
			   mesh::GroupChannel& channel, uint8_t* data, size_t& len);

	static void formatUptime(uint64_t uptime_ms, char* out, size_t out_len);

	static constexpr size_t DATA_SIZE = 5 + 160 + 1;

private:
	bool alertArmed() const { return prefs_.enabled; }
	bool groupCommand(const char* command, char* reply, mesh::RNG& rng, bool remote);
	bool saveGroup(const char* name, bool is_private, const uint8_t* key);
	bool pollAlert(mesh::MainBoard& board, mesh::RTCClock& rtc, const char* node_name,
		       mesh::GroupChannel& channel, uint8_t* data, size_t& len);
	void sampleStat(uint64_t now, mesh::MainBoard& board, mesh::RTCClock& rtc, mesh::RNG& rng,
			int16_t tz_minutes);
	char* envelope(mesh::RTCClock& rtc, mesh::GroupChannel& channel, uint8_t* data) const;

	RepeaterDataStore* store_ = nullptr;
	RepeaterBatteryPrefs prefs_;
	uint64_t check_at_ = 0;
	int64_t last_alert_at_ = 0;
	bool alert_sent_ = false;
	uint8_t low_samples_ = 0;
	BatteryStat stat_;
	uint64_t stat_at_ = 0;
	uint64_t stat_send_at_ = 0;
	bool stat_in_flight_ = false;
	/* After a group change: `alerts join <slip>` to the new group, so the other
	 * nodes can be pointed at it. */
	bool join_notice_ = false;
	uint64_t join_notice_at_ = 0;
	bool join_in_flight_ = false;
	/* The group an `alerts join <token>` offered, until `alerts join y`. */
	struct {
		bool pending;
		bool is_private;
		char name[32];
		uint8_t key[16];
	} join_ = {};
};
