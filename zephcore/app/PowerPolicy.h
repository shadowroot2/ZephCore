/*
 * SPDX-License-Identifier: MIT
 *
 * The companion's low-battery policy, on every build that reads a battery,
 * with or without a UI: auto-shutdown (prefs.auto_shutdown_mv,
 * `autoshutdown [on|off]`, `get|set autoshutdown.threshold`) and the v-contact low-battery alert (prefs.v_battery_alert_mv);
 * on the repeaters also the wait for charge (`chargewait [on|off]`,
 * helpers/ChargeWaitPolicy.h). Driven by the housekeeping tick, main thread
 * only.
 *
 * All sample the battery every 30 s and need three readings in a row, so a TX
 * sag cannot trigger them; none starts while the board reports external
 * power. A reading under PowerPolicy::NO_CELL_MV is "no battery" (a board
 * without a cell reads 0, or a floating divider), never a reason to act.
 */

#pragma once

#include <mesh/MeshCore.h>
#include <helpers/NodePrefs.h>
#include <stddef.h>
#include <stdint.h>

class PowerPolicy {
public:
	/* Below this no Li-ion cell is running the node: no battery, not a low one. */
	static constexpr uint16_t NO_CELL_MV = 2000;

	struct Hooks {
		/* An app should hear about a low-battery shutdown now: send the notice
		 * live and return true (the power-off then waits for the packets to go out),
		 * or return false (none connected). */
		bool (*notify_shutdown)(uint16_t battery_mv);
		/* The alert threshold was crossed (once per discharge). */
		void (*battery_alert)(uint16_t mv, uint16_t threshold_mv);
		/* The alert is wanted at all (the v-contact is on). */
		bool (*alert_enabled)(void);
		/* prefs changed off the save path: coalesced write. */
		void (*prefs_dirty)(void);
		/* The shutdown packets are still going out; the power-off waits for
		 * false, bounded. Optional. */
		bool (*shutdown_busy)(void);
		/* Start (true) or end (false) the wait for charge: apply the prefs
		 * transition to the hardware and save. Optional. */
		void (*charge_wait)(bool enter);
	};

	/* Default-constructed so a server root can own one at file scope and
	 * bind it when the role (and its prefs) is known; a function-local
	 * static would need the thread-safe-init guards the embedded link has
	 * no runtime for. */
	PowerPolicy() = default;
	PowerPolicy(mesh::MainBoard &board, NodePrefs &prefs, const Hooks &hooks)
		: _board(&board), _prefs(&prefs), _hooks(hooks) {}

	void begin(mesh::MainBoard &board, NodePrefs &prefs, const Hooks &hooks)
	{
		_board = &board;
		_prefs = &prefs;
		_hooks = hooks;
	}

	/* Every housekeeping tick; self-throttled to one reading per 30 s. */
	void tick();
	bool isShuttingDown() const { return _shutting_down; }

	/* `autoshutdown [on|off]`, `get|set autoshutdown.threshold`, `chargewait [on|off]`, `get|set chargewait.threshold`;
	 * true if the line was one. */
	bool handleCommand(const char *line, char *reply, size_t cap);

	/* The alert threshold in mV, 0 = off. The 0xFFFF default is 200 mV above
	 * the auto-shutdown cutoff, so the alert comes before the shutdown; 3500 mV
	 * without a cutoff. */
	uint16_t alertThresholdMv() const;
	/* The alert threshold changed: arm it again. */
	void rearmAlert()
	{
		_alert_latched = false;
		_alert_low = 0;
	}

private:
	void checkAlert(uint16_t mv, bool on_battery);
	void checkShutdown(uint16_t mv, bool on_battery);
	void checkChargeWait(uint16_t mv, bool on_battery);
	bool handleChargeWaitCommand(const char *line, char *reply, size_t cap);

	mesh::MainBoard *_board = nullptr;
	NodePrefs *_prefs = nullptr;
	Hooks _hooks = {};
	uint32_t _next_check_ms = 0;
	bool _checked = false;
	uint8_t _alert_low = 0;
	bool _alert_latched = false;
	uint8_t _shutdown_low = 0;
	bool _shutting_down = false;
	uint8_t _charge_wait_count = 0;
};

/* `autoshutdown [on|off]`, `get|set autoshutdown.threshold`, `chargewait [on|off]` and `get|set chargewait.threshold` for the remote CLI of the server roles; false if the
 * line was not one or the node has no policy. */
bool server_power_command(const char *line, char *reply, size_t cap);

