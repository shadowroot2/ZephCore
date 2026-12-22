/* SPDX-License-Identifier: MIT */
#pragma once

/*
 * Double tap from raw accelerometer samples (a few hundred Hz): a knock is a
 * jump between two samples of at least TAP_KNOCK_MG (|dx|+|dy|+|dz|); the
 * ringing for TAP_RING_MS after it is part of the same knock. A double tap is
 * a knock after TAP_QUIET_BEFORE_MS without a jump of half the threshold
 * (the wrist moving; the knock's own rise, TAP_RING_MS before it, is not
 * one), a second knock (half the
 * threshold is enough: the second is the weaker)
 * TAP_GAP_MIN_MS..TAP_GAP_MAX_MS later, then TAP_QUIET_AFTER_MS without a
 * third; it is reported at the end of that quiet. Walking, shaking and a
 * series of knocks have no quiet around a pair. The first knock counts only
 * with the face up (the accelerometer's -Z, low-passed, within 60 degrees of
 * vertical): nobody lights a display they are not looking at.
 */

#include <stdbool.h>
#include <stdint.h>

#define TAP_KNOCK_MG         1500U
#define TAP_RING_MS          60U
#define TAP_GAP_MIN_MS       80U
#define TAP_GAP_MAX_MS       450U
#define TAP_QUIET_BEFORE_MS  400U
#define TAP_QUIET_AFTER_MS   350U
#define TAP_FACE_UP_MG       500

enum tap_event {
	TAP_NONE,
	TAP_KNOCK,	/* the first or second knock of a pair */
	TAP_DOUBLE,
	TAP_SOFT,	/* a jump of half the threshold or more, below it */
	TAP_BUSY,	/* a knock without the quiet before a first one */
	TAP_THIRD,	/* a knock in the quiet after a pair: the pair is dropped */
	TAP_LATE,	/* no second knock in time */
	TAP_AWAY,	/* a first knock with the face not up */
};

struct tap_detect {
	int32_t px, py, pz;	/* the previous sample, mg */
	int32_t gz;		/* Z low-passed, mg */
	uint32_t knock_ms;	/* the last knock (ringing included) */
	uint32_t soft_ms;	/* the last soft jump (ringing included) */
	uint32_t soft_prev_ms;	/* soft_ms before the current run of soft jumps */
	uint32_t first_ms;	/* the pair's first knock, while pending */
	uint32_t second_ms;	/* the pair's second knock, while confirming */
	bool have;
	bool pending;
	bool confirming;
};

static inline void tap_detect_reset(struct tap_detect *d)
{
	d->have = false;
}

static inline uint32_t tap_abs(int32_t v)
{
	return v < 0 ? (uint32_t)-v : (uint32_t)v;
}

/* One sample in mg at uptime t_ms. */
static inline enum tap_event tap_detect_feed(struct tap_detect *d, int32_t x, int32_t y,
					     int32_t z, uint32_t t_ms)
{
	if (!d->have) {
		d->px = x;
		d->py = y;
		d->pz = z;
		d->gz = z;
		d->knock_ms = t_ms - TAP_QUIET_BEFORE_MS;
		d->soft_ms = d->knock_ms;
		d->soft_prev_ms = d->knock_ms;
		d->pending = false;
		d->confirming = false;
		d->have = true;
		return TAP_NONE;
	}
	uint32_t step = tap_abs(x - d->px) + tap_abs(y - d->py) + tap_abs(z - d->pz);
	uint32_t before = t_ms - d->knock_ms;
	uint32_t calm = t_ms - (t_ms - d->soft_ms < TAP_RING_MS ? d->soft_prev_ms : d->soft_ms);
	bool knock = false;

	d->px = x;
	d->py = y;
	d->pz = z;
	d->gz += (z - d->gz) / 32;
	bool soft = false;

	if (step >= (d->pending ? TAP_KNOCK_MG / 2 : TAP_KNOCK_MG)) {
		knock = before >= TAP_RING_MS;
		d->knock_ms = t_ms;
	} else if (step >= TAP_KNOCK_MG / 2) {
		soft = t_ms - d->soft_ms >= TAP_RING_MS && before >= TAP_RING_MS;
		if (t_ms - d->soft_ms >= TAP_RING_MS) {
			d->soft_prev_ms = d->soft_ms;
		}
		d->soft_ms = t_ms;
	}
	if (d->confirming) {
		if (knock) {
			d->confirming = false;
			return TAP_THIRD;
		}
		if (t_ms - d->second_ms >= TAP_QUIET_AFTER_MS) {
			d->confirming = false;
			return TAP_DOUBLE;
		}
		return TAP_NONE;
	}
	if (d->pending && t_ms - d->first_ms > TAP_GAP_MAX_MS) {
		d->pending = false;
		if (!knock) {
			return TAP_LATE;
		}
	}
	if (!knock) {
		return soft ? TAP_SOFT : TAP_NONE;
	}
	if (d->pending) {
		if (t_ms - d->first_ms >= TAP_GAP_MIN_MS) {
			d->pending = false;
			d->confirming = true;
			d->second_ms = t_ms;
		}
		return TAP_KNOCK;
	}
	if (before < TAP_QUIET_BEFORE_MS || calm < TAP_QUIET_BEFORE_MS) {
		return TAP_BUSY;
	}
	if (d->gz > -TAP_FACE_UP_MG) {
		return TAP_AWAY;
	}
	d->pending = true;
	d->first_ms = t_ms;
	return TAP_KNOCK;
}
