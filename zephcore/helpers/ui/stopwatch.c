/*
 * ZephCore - the watch's stopwatch
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 */

#include "stopwatch.h"
#include "display.h"
#include "ui_task.h"
#if UI_ALARMS
#include "alarm.h"
#include "buzzer.h"
#endif

#include <zephyr/kernel.h>
#include <zephyr/spinlock.h>

/* In uptime ms: running, it counts from sw_start; paused, it keeps sw_kept. */
static struct k_spinlock sw_lock;
static int64_t sw_start;
static int64_t sw_kept;
static bool sw_running;

static void sw_minute_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(sw_minute_work, sw_minute_handler);

/* Each full minute it runs, on the system workqueue: a flash of the
 * backlight and a beep (not past the mute or night mode), not over a
 * ringing alarm. */
static void sw_minute_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	bool running;
	int64_t ms = 0;

	K_SPINLOCK(&sw_lock) {
		running = sw_running;
		if (running) {
			ms = sw_kept + k_uptime_get() - sw_start;
			k_work_reschedule(&sw_minute_work, K_MSEC(60000 - ms % 60000));
		}
	}
	if (!running) {
		return;
	}
#if UI_ALARMS
	if (alarm_ringing() >= 0) {
		return;
	}
	buzzer_play(MELODY_PIK);
#endif
	mc_display_backlight_blink(1, false);
}

void stopwatch_toggle(void)
{
	K_SPINLOCK(&sw_lock) {
		int64_t now = k_uptime_get();

		if (sw_running) {
			sw_kept += now - sw_start;
			k_work_cancel_delayable(&sw_minute_work);
		} else {
			sw_start = now;
			k_work_reschedule(&sw_minute_work, K_MSEC(60000 - sw_kept % 60000));
		}
		sw_running = !sw_running;
	}
#if UI_ALARMS
	buzzer_play(MELODY_PIK);
#endif
}

void stopwatch_reset(void)
{
	K_SPINLOCK(&sw_lock) {
		k_work_cancel_delayable(&sw_minute_work);
		sw_running = false;
		sw_kept = 0;
	}
}

uint32_t stopwatch_s(void)
{
	int64_t ms;

	K_SPINLOCK(&sw_lock) {
		ms = sw_kept + (sw_running ? k_uptime_get() - sw_start : 0);
	}
	return (uint32_t)(ms / 1000);
}

bool stopwatch_running(void)
{
	return sw_running;
}
