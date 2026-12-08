/*
 * ZephCore - backlight window presets
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * C and C++: NodePrefs.h steps the prefs with them, the button UI names the
 * next one in its press hint.
 */

#pragma once

#include <stdint.h>

/* The lit window's presets, s: 3, 5, 10, 15, 20, 30, 60. Returns the first
 * one above cur_s, 0 past the last. */
static inline uint16_t bl_window_next_s(uint32_t cur_s)
{
	static const uint16_t steps_s[] = { 3, 5, 10, 15, 20, 30, 60 };

	for (unsigned int i = 0; i < sizeof(steps_s) / sizeof(steps_s[0]); i++) {
		if (steps_s[i] > cur_s) {
			return steps_s[i];
		}
	}
	return 0;
}
