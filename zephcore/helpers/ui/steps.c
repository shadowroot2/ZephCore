/*
 * ZephCore - the step counter
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 */

#include "steps.h"
#include "ui_task.h"

#if UI_STEP_COUNTER
#include <AccelStream.h>
#include <helpers/step_counter.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

static struct step_counter counter;	/* the stream's workqueue */
static atomic_t today;
static uint32_t day;			/* local days since 1970, 0 before the clock is set */
static bool wanted;
static bool counting;

/* The accelerometer stream's workqueue. */
static void steps_sample(const struct accel_sample *s)
{
	if (s == NULL) {
		step_counter_reset(&counter);
		return;
	}
	uint32_t n = step_counter_feed(&counter, s->x, s->y, s->z, s->t_ms);

	if (n != 0) {
		atomic_add(&today, (atomic_val_t)n);
	}
}

void steps_enable(bool on)
{
	wanted = on;
	if (on == counting) {
		return;
	}
	if (on) {
		step_counter_reset(&counter);
		counting = accel_stream_start(ACCEL_USER_STEPS, steps_sample) == 0;
	} else {
		accel_stream_stop(ACCEL_USER_STEPS);
		counting = false;
	}
}

bool steps_enabled(void)
{
	return wanted;
}

uint32_t steps_today(void)
{
	return (uint32_t)atomic_get(&today);
}

bool steps_tick(uint32_t utc, int16_t tz_minutes, uint32_t *steps, uint32_t *ended)
{
	if (utc < 1735689600U) {
		return false;
	}
	uint32_t d = (uint32_t)(((int64_t)utc + tz_minutes * 60) / 86400);
	uint32_t prev = day;

	if (d == prev) {
		return false;
	}
	day = d;
	if (prev == 0) {
		return false;
	}
	*steps = (uint32_t)atomic_set(&today, 0);
	*ended = prev;
	return wanted && d == prev + 1U;
}
#endif
