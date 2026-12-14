/* SPDX-License-Identifier: MIT */
#pragma once

/*
 * Wrist raise: the display's face turns from vertical (the arm hanging or
 * swinging) to within 45 degrees of horizontal, inside WRIST_RAISE_WINDOW_MS,
 * and stays there WRIST_RAISE_HOLD_MS. The face is the accelerometer's -Z axis
 * (the chip lies flat on the board, parallel to the panel, and reads -1 g with
 * the face up); a face turned down does not count. It fires once per raise:
 * another needs the face to go vertical again.
 */

#include <stdbool.h>
#include <stdint.h>

#define WRIST_RAISE_WINDOW_MS 800U
#define WRIST_RAISE_HOLD_MS   200U
/* Below this the reading is not gravity (a fall, a throw): ignore it. */
#define WRIST_RAISE_MIN_G_MG  500

struct wrist_raise {
	int32_t gx, gy, gz;	/* low-passed acceleration, mg */
	uint32_t vertical_ms;	/* the face was last vertical */
	uint32_t up_ms;		/* the face came up; valid while up */
	bool up;
	bool armed;		/* vertical since the last raise */
	bool have;
};

static inline void wrist_raise_reset(struct wrist_raise *w)
{
	w->have = false;
}

/* One sample in mg at uptime t_ms; true on the sample that completes a raise. */
static inline bool wrist_raise_feed(struct wrist_raise *w, int32_t x, int32_t y,
				    int32_t z, uint32_t t_ms)
{
	if (!w->have) {
		w->gx = x;
		w->gy = y;
		w->gz = z;
		w->up = false;
		w->armed = false;
		w->have = true;
	} else {
		w->gx += (x - w->gx) / 4;
		w->gy += (y - w->gy) / 4;
		w->gz += (z - w->gz) / 4;
	}

	int64_t g2 = (int64_t)w->gx * w->gx + (int64_t)w->gy * w->gy +
		     (int64_t)w->gz * w->gz;
	int64_t z2 = (int64_t)w->gz * w->gz;

	if (g2 < (int64_t)WRIST_RAISE_MIN_G_MG * WRIST_RAISE_MIN_G_MG) {
		w->up = false;
		return false;
	}
	/* More than 60 degrees from horizontal: cos^2 <= 1/4. */
	if (z2 * 4 <= g2) {
		w->vertical_ms = t_ms;
		w->armed = true;
		w->up = false;
		return false;
	}
	/* Face up within 45 degrees of horizontal: cos^2 >= 1/2. */
	if (w->gz > 0 || z2 * 2 < g2) {
		w->up = false;
		return false;
	}
	if (!w->up) {
		if (!w->armed || t_ms - w->vertical_ms > WRIST_RAISE_WINDOW_MS) {
			return false;
		}
		w->up = true;
		w->up_ms = t_ms;
	}
	if (t_ms - w->up_ms < WRIST_RAISE_HOLD_MS) {
		return false;
	}
	w->up = false;
	w->armed = false;
	return true;
}
