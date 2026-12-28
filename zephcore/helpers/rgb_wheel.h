/*
 * SPDX-License-Identifier: MIT
 * ZephCore rgb_wheel - the colours of an RGB LED's message sweep
 */

#pragma once

#include <stdint.h>

/* The colour at @p pos of a hue sweep, 0..255: red, green, blue, red again. */
static inline void rgb_wheel(uint8_t pos, uint8_t rgb[3])
{
	const uint8_t part = pos / 85;
	const uint8_t up = (uint8_t)((pos - part * 85) * 3);

	rgb[part % 3] = 255 - up;
	rgb[(part + 1) % 3] = up;
	rgb[(part + 2) % 3] = 0;
}
