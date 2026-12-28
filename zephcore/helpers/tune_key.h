/*
 * SPDX-License-Identifier: MIT
 * ZephCore tune_key - the key press that ends findme
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define TUNE_KEY_QUIET_MS 700 /* past the tap filters' longest window */

/* The press that ended the tune. */
struct tune_key {
	bool taken;
	bool held;
	uint16_t code;
	uint32_t last_ms;
};

/* Whether a key event belongs to the press that ends the tune: that press, and
 * all until its release and TUNE_KEY_QUIET_MS without an event after it, the
 * codes the hold and tap filters make of it included. */
static inline bool tune_key_take(struct tune_key *k, bool playing, uint16_t code,
				 bool down, uint32_t now_ms)
{
	if (playing && down) {
		k->taken = true;
		k->held = true;
		k->code = code;
	} else if (!k->taken) {
		return false;
	} else if (!k->held && now_ms - k->last_ms > TUNE_KEY_QUIET_MS) {
		k->taken = false;
		return false;
	} else if (code == k->code) {
		k->held = down;
	}
	k->last_ms = now_ms;
	return true;
}
