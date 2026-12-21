/* SPDX-License-Identifier: MIT */
#pragma once

/*
 * Steps from an accelerometer at 50 Hz, on the wrist or in a pocket. The
 * magnitude of the reading through two one-pole low-passes (about 2.5 Hz
 * together), and an envelope of it: its highs and lows, each drawn back to
 * the signal over about 1.3 s. The threshold floats in the envelope's middle
 * (as Analog Devices' pedometer, (max + min) / 2): a step is the signal rising
 * an eighth of the envelope above the middle and falling as far below it,
 * while the envelope spans at least STEP_MIN_PP_MG (below that it is not a
 * walk). Steps STEP_MIN_MS or less apart are one step; a gap over
 * STEP_MAX_MS ends the walk. A walk counts once STEP_RUN steps came in a row,
 * each interval within a third of the one before (arm movements are not that
 * regular), then every step.
 */

#include <stdbool.h>
#include <stdint.h>

#define STEP_MIN_PP_MG 100
#define STEP_MIN_MS  250U	/* 4 steps a second */
#define STEP_MAX_MS  2000U
#define STEP_RUN     8U

/* Signal values in mg x 16. */
struct step_counter {
	int32_t lp1, lp2;	/* the magnitude, low-passed twice */
	int32_t hi, lo;		/* its envelope */
	uint32_t last_ms;	/* the last step */
	uint32_t interval_ms;	/* the one before it */
	uint8_t run;		/* steps in a row, up to STEP_RUN */
	bool peak;		/* above the middle since the last step */
	bool have;
};

static inline void step_counter_reset(struct step_counter *c)
{
	c->have = false;
}

static inline uint32_t step_isqrt(uint32_t v)
{
	uint32_t r = 0;

	for (uint32_t bit = 1UL << 30; bit != 0; bit >>= 2) {
		if (v >= r + bit) {
			v -= r + bit;
			r = (r >> 1) + bit;
		} else {
			r >>= 1;
		}
	}
	return r;
}

/* A step at t_ms: the steps it adds, STEP_RUN when it completes a walk's
 * first run. */
static inline uint32_t step_counter_step(struct step_counter *c, uint32_t t_ms)
{
	uint32_t dt = t_ms - c->last_ms;

	if (c->run == 0 || dt > STEP_MAX_MS) {
		c->run = 1;
		c->last_ms = t_ms;
		return 0;
	}
	if (dt <= STEP_MIN_MS) {
		/* The same step, or a shake: the next is timed from here. */
		c->last_ms = t_ms;
		return 0;
	}
	c->last_ms = t_ms;
	if (c->run >= STEP_RUN) {
		c->interval_ms = dt;
		return 1;
	}
	if (c->run >= 2 && (dt > c->interval_ms ? dt - c->interval_ms : c->interval_ms - dt) * 3 >
			   c->interval_ms) {
		c->run = 2;
		c->interval_ms = dt;
		return 0;
	}
	c->interval_ms = dt;
	return ++c->run == STEP_RUN ? STEP_RUN : 0;
}

/* One sample in mg at uptime t_ms: the steps it adds. */
static inline uint32_t step_counter_feed(struct step_counter *c, int32_t x, int32_t y,
					 int32_t z, uint32_t t_ms)
{
	int32_t m = (int32_t)step_isqrt((uint32_t)(x * x + y * y + z * z)) * 16;

	if (!c->have) {
		c->lp1 = c->lp2 = c->hi = c->lo = m;
		c->run = 0;
		c->peak = false;
		c->have = true;
		return 0;
	}
	c->lp1 += (m - c->lp1) / 3;
	c->lp2 += (c->lp1 - c->lp2) / 3;

	int32_t v = c->lp2;

	c->hi = v > c->hi ? v : c->hi - (c->hi - v) / 64;
	c->lo = v < c->lo ? v : c->lo + (v - c->lo) / 64;

	int32_t pp = c->hi - c->lo;
	int32_t mid = c->lo + pp / 2;

	if (pp < STEP_MIN_PP_MG * 16) {
		c->peak = false;
		return 0;
	}
	if (v >= mid + pp / 8) {
		c->peak = true;
	} else if (c->peak && v < mid - pp / 8) {
		c->peak = false;
		return step_counter_step(c, t_ms);
	}
	return 0;
}
