/*
 * ZephCore - the 2027 New Year tune, for one release
 * SPDX-License-Identifier: MIT
 */

#include "new_year.h"
#include "alarm.h"
#include "buzzer.h"
#include "ui_task.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

/* Traditional: We Wish You a Merry Christmas, verse and chorus */
#define MELODY_NEW_YEAR "xmas:d=4,o=5,b=180:" \
	"d,g,8g,8a,8g,8f#,e,e,e,a,8a,8b,8a,8g,f#,d,d," \
	"b,8b,8c6,8b,8a,g,e,8d,8d,e,a,f#,2g," \
	"d,g,g,g,2f#,f#,g,f#,e,2d," \
	"a,b,a,g,d6,d,8d,8d,e,a,f#,2g,p"

#define CHECK_MS 500

static void play_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(play_work, play_handler);
static atomic_t playing;
static int64_t until;	/* play_handler() alone */

/* On the system workqueue: starts the tune, then again after its end or after
 * another sound that cut it; the last one plays out. */
static void play_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	const int64_t now = k_uptime_get();

	if (atomic_set(&playing, 1) == 0) {
		until = now + NEW_YEAR_PLAY_S * 1000LL;
	}
#if UI_ALARM_CLOCK
	if (alarm_ringing() >= 0) {
		atomic_set(&playing, 0);
		return;
	}
#endif
	if (!buzzer_is_playing()) {
		if (now >= until) {
			atomic_set(&playing, 0);
			return;
		}
		buzzer_play_tune(MELODY_NEW_YEAR, true, true);
	}
	if (new_year_playing()) {
		k_work_reschedule(&play_work, K_MSEC(CHECK_MS));
	}
}

void new_year_tick(uint32_t utc, int16_t tz_minutes)
{
	const uint32_t lead = new_year_lead_s((uint32_t)((int64_t)utc + tz_minutes * 60));

	if (lead > 0 && !new_year_playing()) {
		k_work_reschedule(&play_work, K_SECONDS(lead));
	}
}

void new_year_start(void)
{
	k_work_reschedule(&play_work, K_NO_WAIT);
}

bool new_year_playing(void)
{
	return atomic_get(&playing) != 0;
}

void new_year_stop(void)
{
	if (new_year_playing()) {
		k_work_cancel_delayable(&play_work);
		atomic_set(&playing, 0);
		buzzer_stop();
	}
}
