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

/* The alarm tunes, by prefs.alarm_tune. */
static const char *const tunes[ALARM_TUNES] = {
	MELODY_FINDME,
	/* Tárrega, Gran Vals: the Nokia tune */
	"nokia:d=4,o=5,b=225:8e6,8d6,f#,g#,8c#6,8b,d,e,8b,8a,c#,e,2a,2p",
	/* Beethoven, Sonata No. 14: Moonlight, the first four bars, twice */
	"moon:d=8,o=5,b=110:"
	"g#,c#6,e6,g#,c#6,e6,g#,c#6,e6,g#,c#6,e6,"
	"a,c#6,e6,a,c#6,e6,a,d6,f#6,a,d6,f#6,g#,c6,f#6,g#,c#6,e6,g#,c#6,d#6,f#,c6,d#6,"
	"e,g#,c#6,g#,c#6,e6,g#,c#6,e6,g#,c#6,e6,"
	"g#,c#6,e6,g#,c#6,e6,g#,c#6,e6,g#,c#6,e6,"
	"a,c#6,e6,a,c#6,e6,a,d6,f#6,a,d6,f#6,g#,c6,f#6,g#,c#6,e6,g#,c#6,d#6,f#,c6,d#6,"
	"e,g#,c#6,g#,c#6,e6,g#,c#6,e6,g#,c#6,e6,"
	"2c#6,4p",
	/* Beethoven: Für Elise */
	"elise:d=8,o=5,b=125:e6,d#6,e6,d#6,e6,b,d6,c6,4a,p,c,e,a,4b,p,e,g#,b,4c6,p,e,"
	"e6,d#6,e6,d#6,e6,b,d6,c6,4a,p,c,e,a,4b,p,d,c6,b,2a,4p",
	/* Michael Kiwanuka: Love and Hate, four bars */
	"love:d=16,o=4,b=84:"
	"16f,8g,16f,8g.,16c5,16p,16c5,16p,16c5,8a#,8g,"
	"16f,8g,16f,8g.,16c5,16p,16c5,16p,16c5,8a#,8g,"
	"16f,8g,16f,8g.,16c5,16p,16c5,16p,16c5,8a#,8g,"
	"16f,8g,16f,8g.,16c5,16p,16c5,16p,16c5,8a#,8g",
	/* Mnogotochie: Shchemit v dushe toska, the chorus piano riff */
	"mnogo:d=16,o=5,b=90:"
	"8c6,8b5,8a5,8f5,8a4,8f5,8c5,8a5,"
	"8f6,8c6,8d6,c6,a5,g5,d5,g5,p,8f6,8e6,"
	"8c6,8b5,8a5,8f5,8a4,8f5,8c5,8a5,"
	"8f6,8c6,8d6,c6,a5,g5,d5,g5,p,8f6,8e6",
};

const char *const alarm_tune_names[ALARM_TUNES] = {
	"Super Mario", "Nokia Tune", "Sonate", "Fur Elise", "Love&Hate", "Mnogotochie",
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
 * the display lit, its backlight blinking twice a second, until a press or
 * ALARM_RING_S. */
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
	mc_display_backlight_blink(2, true);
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
