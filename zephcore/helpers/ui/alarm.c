/*
 * ZephCore - alarm clocks
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 */

#include "alarm.h"
#include "buzzer.h"
#include "display.h"
#include "ui_task.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/spinlock.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/logging/log.h>

#if UI_ALARMS
LOG_MODULE_REGISTER(zephcore_alarm, CONFIG_ZEPHCORE_BOARD_LOG_LEVEL);

#define RING_CHECK_MS 1000

/* Classics in the public domain, and the findme tune. */
static const char *const tunes[ALARM_TUNES] = {
	/* Grieg, Peer Gynt: Morning Mood */
	"morning:d=8,o=6,b=100:g,e,d,c,d,e,g,e,d,c,d,e,d,e,g,e,g,a,e,a,g,e,d,4c,4p",
	/* Beethoven: Für Elise */
	"elise:d=8,o=5,b=125:e6,d#6,e6,d#6,e6,b,d6,c6,4a,p,c,e,a,4b,p,e,g#,b,4c6,p,e,"
	"e6,d#6,e6,d#6,e6,b,d6,c6,4a,p,c,e,a,4b,p,d,c6,b,2a,4p",
	/* Beethoven, Symphony No. 9: Ode to Joy */
	"joy:d=4,o=5,b=160:e,e,f,g,g,f,e,d,c,c,d,e,e.,8d,2d,e,e,f,g,g,f,e,d,c,c,d,e,d.,8c,2c,p",
	/* Mozart: Eine kleine Nachtmusik */
	"nacht:d=8,o=5,b=140:4g,16p,d,4g,16p,d,g,d,g,b,4d6,4p,4c6,16p,a,4c6,16p,a,c6,a,f#,a,4d,4p",
	MELODY_FINDME,
};

const char *const alarm_tune_names[ALARM_TUNES] = {
	"Утро", "К Элизе", "Ода радости", "Серенада", "Марио",
};

/* Written by the mesh thread, read by the UI and the ring work. */
static struct {
	bool on;
	uint16_t minute;
	uint8_t days;
	uint8_t tune;
	char name[ALARM_NAME_SIZE];
} alarms[ALARM_COUNT];
static struct k_spinlock name_lock;	/* a name is copied whole */

static uint32_t last_local;
static atomic_t ring;		/* index + 1, 0 = silent */
static uint8_t snoozed;		/* index + 1 of the snoozed one */
static int64_t ring_until;

static void ring_handler(struct k_work *work);
static void snooze_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(ring_work, ring_handler);
static K_WORK_DELAYABLE_DEFINE(snooze_work, snooze_handler);

void alarm_set(uint8_t idx, bool on, uint16_t minute, uint8_t days, uint8_t tune)
{
	if (idx >= ALARM_COUNT) {
		return;
	}
	alarms[idx].on = on;
	alarms[idx].minute = minute;
	alarms[idx].days = days;
	alarms[idx].tune = tune < ALARM_TUNES ? tune : 0;
	if (!on && snoozed == idx + 1U) {
		k_work_cancel_delayable(&snooze_work);
		snoozed = 0;
	}
}

void alarm_get(uint8_t idx, bool *on, uint16_t *minute, uint8_t *days, uint8_t *tune)
{
	idx = idx < ALARM_COUNT ? idx : 0;
	*on = alarms[idx].on;
	*minute = alarms[idx].minute;
	*days = alarms[idx].days;
	*tune = alarms[idx].tune;
}

void alarm_set_name(uint8_t idx, const char *name)
{
	if (idx >= ALARM_COUNT) {
		return;
	}
	K_SPINLOCK(&name_lock) {
		strncpy(alarms[idx].name, name, ALARM_NAME_SIZE - 1);
		alarms[idx].name[ALARM_NAME_SIZE - 1] = '\0';
	}
}

void alarm_name(uint8_t idx, char *buf, size_t len)
{
	idx = idx < ALARM_COUNT ? idx : 0;
	K_SPINLOCK(&name_lock) {
		if (alarms[idx].name[0] != '\0') {
			snprintf(buf, len, "%s", alarms[idx].name);
		} else {
			snprintf(buf, len, "Будильник %u", idx + 1U);
		}
	}
}

static void ring_start(uint8_t idx)
{
	k_work_cancel_delayable(&snooze_work);
	snoozed = 0;
	atomic_set(&ring, idx + 1);
	ring_until = k_uptime_get() + ALARM_RING_S * 1000LL;
	LOG_INF("alarm %u rings", idx + 1U);
	buzzer_play_force(tunes[alarms[idx].tune]);
	k_work_reschedule(&ring_work, K_NO_WAIT);
}

/* On the system workqueue, with the rendering: keeps the tune going and
 * the display lit until a press or ALARM_RING_S. */
static void ring_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	int idx = (int)atomic_get(&ring) - 1;

	if (idx < 0) {
		return;
	}
	if (k_uptime_get() >= ring_until) {
		alarm_stop();
		return;
	}
	if (!buzzer_is_playing()) {
		buzzer_play_force(tunes[alarms[idx].tune]);
	}
	if (!mc_display_is_on()) {
		mc_display_on();
	}
	mc_display_reset_auto_off();
	ui_request_render();
	k_work_reschedule(&ring_work, K_MSEC(RING_CHECK_MS));
}

static void snooze_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	if (snoozed > 0) {
		ring_start(snoozed - 1U);
	}
}

int alarm_tick(uint32_t utc, int16_t tz_minutes)
{
	uint32_t local = (uint32_t)((int64_t)utc + tz_minutes * 60);
	uint32_t prev = last_local;
	int fired = -1;

	last_local = local;
	if (prev == 0 || utc < 1735689600U) {
		return -1;
	}
	for (int i = 0; i < ALARM_COUNT && fired < 0; i++) {
		if (alarms[i].on && alarm_due(alarms[i].minute, alarms[i].days, prev, local)) {
			fired = i;
		}
	}
	if (fired >= 0) {
		ring_start((uint8_t)fired);
	}
	return fired;
}

int alarm_ringing(void)
{
	return (int)atomic_get(&ring) - 1;
}

void alarm_snooze(void)
{
	int idx = alarm_ringing();

	if (idx < 0) {
		return;
	}
	atomic_set(&ring, 0);
	k_work_cancel_delayable(&ring_work);
	buzzer_stop();
	snoozed = (uint8_t)(idx + 1);
	k_work_reschedule(&snooze_work, K_SECONDS(ALARM_SNOOZE_S));
	LOG_INF("alarm %d snoozed", idx + 1);
	ui_request_render();
}

void alarm_stop(void)
{
	bool was = atomic_set(&ring, 0) != 0;

	k_work_cancel_delayable(&ring_work);
	k_work_cancel_delayable(&snooze_work);
	snoozed = 0;
	if (was) {
		buzzer_stop();
		LOG_INF("alarm stopped");
	}
	ui_request_render();
}

void alarm_preview(uint8_t tune)
{
	if (tune < ALARM_TUNES && alarm_ringing() < 0) {
		buzzer_play_force(tunes[tune]);
	}
}

#endif /* UI_ALARMS */
