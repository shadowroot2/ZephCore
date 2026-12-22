/*
 * SPDX-License-Identifier: MIT
 * ZephCore ChargeWaitPolicy - repeater "wait for charge" (`chargewait on`)
 *
 * Below the threshold a repeater stops forwarding, turns the GPS, LEDs and
 * buzzer off and turns mesh time sync on; once the cell is
 * CHARGE_WAIT_RESUME_PCT points above the threshold everything goes back to
 * what it was. Pure prefs transitions, no I/O: the caller drives the
 * hardware from the result and saves the prefs.
 */

#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "NodePrefs.h"

/* Repeaters that read their cell for auto-shutdown (Kconfig above 0). */
#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BASE) && \
	defined(CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS) && \
	CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS > 0
#define ZC_HAS_CHARGE_WAIT 1
#else
#define ZC_HAS_CHARGE_WAIT 0
#endif

namespace mesh {

/* Percentage points above the threshold's charge at which the wait ends. */
#define CHARGE_WAIT_RESUME_PCT 5

/* chargewait_saved: what was on when the wait began. */
enum : uint8_t {
	CHARGE_WAIT_SAVED_REPEAT = 1 << 0,
	CHARGE_WAIT_SAVED_GPS    = 1 << 1,
	CHARGE_WAIT_SAVED_LEDS   = 1 << 2,
	CHARGE_WAIT_SAVED_MTS    = 1 << 3,
};

/* Start the wait at RTC time `now`: remember the settings and park them.
 * No-op while waiting. */
inline void chargeWaitEnter(NodePrefs &p, uint8_t buzzer_mode, uint32_t now)
{
	if (p.chargewait_active) return;
	p.chargewait_since = now;
	uint8_t saved = 0;
	if (!p.disable_fwd) saved |= CHARGE_WAIT_SAVED_REPEAT;
	if (p.gps_enabled) saved |= CHARGE_WAIT_SAVED_GPS;
	if (!p.leds_disabled) saved |= CHARGE_WAIT_SAVED_LEDS;
	if (p.meshtimesync) saved |= CHARGE_WAIT_SAVED_MTS;
	p.chargewait_saved = saved;
	p.chargewait_buzzer = buzzer_mode;
	p.chargewait_active = 1;
	p.disable_fwd = 1;
	p.gps_enabled = 0;
	p.leds_disabled = 1;
	p.meshtimesync = 1;
}

/* End the wait: put the remembered settings back. Returns the buzzer mode to
 * restore. No-op (returns buzzer_mode) when not waiting. */
inline uint8_t chargeWaitExit(NodePrefs &p, uint8_t buzzer_mode)
{
	if (!p.chargewait_active) return buzzer_mode;
	const uint8_t saved = p.chargewait_saved;
	p.disable_fwd = (saved & CHARGE_WAIT_SAVED_REPEAT) ? 0 : 1;
	p.gps_enabled = (saved & CHARGE_WAIT_SAVED_GPS) ? 1 : 0;
	p.leds_disabled = (saved & CHARGE_WAIT_SAVED_LEDS) ? 0 : 1;
	p.meshtimesync = (saved & CHARGE_WAIT_SAVED_MTS) ? 1 : 0;
	p.chargewait_active = 0;
	p.chargewait_saved = 0;
	p.chargewait_since = 0;
	return p.chargewait_buzzer;
}

/* True for a CLI line that changes a setting the wait parks: refused until
 * the wait ends. Trailing whitespace is ignored, as by the CLI. */
inline bool chargeWaitParksCommand(const char *line)
{
	/* A prefix followed by a value; a bare word as itself. */
	static const char *const prefixes[] = {
		"set repeat ", "leds ", "meshtimesync ", "gps period ",
	};
	static const char *const words[] = {
		"gps on", "gps off", "gps once",
	};

	for (const char *p : prefixes) {
		const size_t n = strlen(p);
		if (strncmp(line, p, n) != 0) continue;
		const char *rest = line + n;
		while (*rest == ' ' || *rest == '\r' || *rest == '\n' || *rest == '\t') rest++;
		if (*rest != '\0') return true;
	}
	for (const char *w : words) {
		const size_t n = strlen(w);
		if (strncmp(line, w, n) != 0) continue;
		const char *rest = line + n;
		while (*rest == ' ' || *rest == '\r' || *rest == '\n' || *rest == '\t') rest++;
		if (*rest == '\0') return true;
	}
	return false;
}

/* Seconds the wait lasted, 0 when unknown: no start time, or a clock that
 * reads before it (it was not set when the wait began). */
inline uint32_t chargeWaitIdleSecs(uint32_t since, uint32_t now)
{
	return (since != 0 && now >= since) ? now - since : 0;
}

/* The state for `chargewait` and `bat`: "off (3400 mV)", "on, 3400 mV" or
 * "on, 3400 mV, waiting until 25%"; `resume_pct` from chargeWaitResumePct(). */
inline void chargeWaitStatus(char *out, size_t len, const NodePrefs &p, uint8_t resume_pct)
{
	if (!p.chargewait_on) {
		snprintf(out, len, "off (%u mV)", (unsigned)p.chargewait_mv);
	} else if (p.chargewait_active) {
		snprintf(out, len, "on, %u mV, waiting until %u%%", (unsigned)p.chargewait_mv,
			 (unsigned)resume_pct);
	} else {
		snprintf(out, len, "on, %u mV", (unsigned)p.chargewait_mv);
	}
}

/* The charge (%) at which the wait ends, given the threshold's charge. */
inline uint8_t chargeWaitResumePct(uint8_t threshold_pct)
{
	const unsigned pct = (unsigned)threshold_pct + CHARGE_WAIT_RESUME_PCT;
	return pct > 100 ? 100 : (uint8_t)pct;
}

}  // namespace mesh
