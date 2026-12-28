/*
 * SPDX-License-Identifier: MIT
 * ZephCore tap_window - how the multi-tap filter counts taps
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

enum tap_step {
	TAP_IDLE,    /* nothing to do */
	TAP_RESTART, /* the window starts again */
	TAP_EMIT,    /* the last tap the board knows: no wait */
};

/* A key press. tap: a counted code; press: the button going down, before its
 * tap is known, so a tap begun inside the window is not cut off by it. */
static inline enum tap_step tap_window_press(uint8_t *count, uint8_t max, bool tap, bool press)
{
	if (tap) {
		(*count)++;
		return *count >= max ? TAP_EMIT : TAP_RESTART;
	}
	return press && *count > 0 ? TAP_RESTART : TAP_IDLE;
}
