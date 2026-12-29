/*
 * ZephCore - UI Task
 * Copyright (c) 2025 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Integration layer that wires buttons, buzzer, and display together.
 * All event-driven via Zephyr input subsystem + k_work.
 *
 * Input flow (after longpress + multi-tap filter chain).  This file maps
 * key code → action only; which gesture emits which code is per-board, set by
 * the tap-codes array in that board's devicetree.  Tap counts below are the
 * common case, not a guarantee — e.g. Heltec T096 has no buzzer and gives the
 * 2-tap slot to page-prev, pushing KEY_B out to 3 taps.
 *
 *   KEY_1     → action_page_next()       (1 tap, 400ms delayed)
 *   KEY_LEFT  → action_page_prev()       (2 taps on boards with a screen;
 *                                         one-button boards step the feed
 *                                         list/chat and the NAV waypoints
 *                                         instead)
 *   KEY_B     → action_leds_toggle()     (LED heartbeat; 2 taps stock)
 *   KEY_D     → action_buzzer_toggle()   (notification mode; 3 taps stock)
 *   KEY_C     → action_gps_toggle()      (4 taps)
 *   KEY_E     → action_flood_advert()    (5 taps)
 *   KEY_G     → GPS switch on/off        (hardware toggle, ThinkNode M1)
 *   KEY_POWER / KEY_F → action_deep_sleep() (long press — boards that emit these)
 *   KEY_U     → DFU on external power    (long press of the page key, ThinkNode M1)
 *   KEY_ENTER → action_page_enter()      (long press — Pocket / Heltec; joystick
 *                                         center Wio; on the feed a hold enters
 *                                         or leaves the conversation)
 *   KEY_RIGHT → action_page_next()       (joystick, Wio Tracker)
 *
 * The last entry of a board's tap-codes fires immediately (no tap-delay-ms
 * wait) — the filter knows no further tap can extend it.
 *
 * Notification flow:
 *   LoRa RX → CompanionMesh → ui_notify(UI_EVENT_CONTACT_MSG)
 *     → buzzer_play_msg(MELODY_MSG_CONTACT)
 *     → mc_display_on() + render
 */

#include "ui_task.h"
#include "ui_pages.h"
#include <helpers/buzzer_gate.h>
#include <time_sync.h>

#ifdef CONFIG_ZEPHCORE_UI_TUNE
#include "buzzer.h"
#endif

#include "alarm.h"
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
#include "display.h"
#include "stopwatch.h"
#endif

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#if defined(CONFIG_ZEPHCORE_EASTER_EGG_DOOM) && !defined(ZEPHCORE_UI_SERVER)
#include "doom_game.h"
#endif
#include <zephyr/drivers/gpio.h>
#include <zephyr/input/input.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>
#include <stdio.h>
#include <string.h>

#include <zephyr_poweroff.h>

#include <zephyr/sys/reboot.h>

/* GPS control */
#include <ZephyrGPSManager.h>

/* Mesh action wrappers (deferred to mesh event loop thread) */
#include "ui_mesh_actions.h"

/* LED helpers defined in ui_common.c */
extern void ui_led_flash_msg(void);

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(ui_task, CONFIG_ZEPHCORE_BOARD_LOG_LEVEL);

#if DT_NODE_HAS_STATUS(DT_ALIAS(gps_switch), okay)
static const struct gpio_dt_spec gps_switch = GPIO_DT_SPEC_GET(DT_ALIAS(gps_switch), gpios);
#define HAS_GPS_SWITCH 1
#endif

/* Action feedback melodies (b=200, d=16: ~75 ms chirps). The chirp count
 * identifies the action, not the tap count.
 *   advert sent:                 chirp x2
 *   buzzer / notification mode:  chirp x3 + high (on) or low (off)
 *   GPS toggle:                  chirp x4 + high or low
 *   LED heartbeat toggle:        chirp x5 + high or low */
#define MELODY_BEEP_2     "b2:d=16,o=7,b=200:c,p,c"
#define MELODY_BEEP_1     "b1:d=16,o=7,b=200:c"
#define MELODY_BEEP_5     "adv:d=16,o=7,b=200:c,p,c,p,c,p,c,p,c,p,p,16a,16d,8g"

/* ========== Deep Sleep / System OFF ========== */
/* On nRF52840, sys_poweroff() = System OFF (~1µA).
 * Wake via reset button → full chip reset → boots fresh. */

/* When display is not available, maintain a local ui_state for setters
 * (data can still be used for logging or future features). */
#ifndef CONFIG_ZEPHCORE_UI_DISPLAY
static struct ui_state local_ui_state;
#endif

/* ========== Constants ========== */
#define SPLASH_DURATION_MS  3000
#define RENDER_DEBOUNCE_MS      50
#define RENDER_DEBOUNCE_EPD_MS  200   /* e-paper: coalesce rapid state updates, then refresh */

/* ========== State ========== */
static bool ui_initialized;
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
static bool splash_active;
#endif
#if !IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
#define HEADLESS_GESTURE_ARM_WINDOW_MS 3000
#if IS_ENABLED(CONFIG_ZEPHCORE_HEADLESS_SOS_ADVERT_GESTURE)
#define ZEPHCORE_HEADLESS_ADVERT_GESTURE 1
#elif !defined(ZEPHCORE_UI_SERVER)
static uint32_t headless_sos_armed_until;
#endif
#endif
#ifdef ZEPHCORE_HEADLESS_ADVERT_GESTURE
static atomic_t headless_sos_deadline;
static struct k_work_delayable headless_single_action_work;
#endif

/* ========== Doom Easter Egg Activation ========== */
#if defined(CONFIG_ZEPHCORE_EASTER_EGG_DOOM) && !defined(ZEPHCORE_UI_SERVER)
/*
 * Activation sequence: double-click + single-click INPUT_KEY_ENTER on page 0.
 * That's 3 presses total: press-press (double) then press (single).
 * Deactivation: double-click INPUT_KEY_ENTER while Doom is running.
 *
 * State machine:
 *   IDLE → (1st press) → FIRST_PRESS
 *   FIRST_PRESS → (2nd press within 500ms) → DCLICK_DONE
 *   DCLICK_DONE → (3rd press within 500ms) → activate Doom
 *   Any state → (timeout) → IDLE
 */
enum doom_activate_state {
	DOOM_ACT_IDLE,
	DOOM_ACT_FIRST_PRESS,
	DOOM_ACT_DCLICK_DONE,
};

static enum doom_activate_state doom_act_state;
static uint32_t doom_act_time;
#define DOOM_ACT_TIMEOUT_MS  500
#endif

static inline struct ui_state *get_state(void)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	return ui_pages_get_state();
#else
	return &local_ui_state;
#endif
}

static void gps_switch_read(void)
{
#ifdef HAS_GPS_SWITCH
	int value;

	if (!gpio_is_ready_dt(&gps_switch)) {
		LOG_ERR("GPS switch GPIO not ready");
		return;
	}
	value = gpio_pin_get_dt(&gps_switch);
	if (value < 0) {
		LOG_ERR("GPS switch read failed: %d", value);
		return;
	}
	ui_set_gps_switch(true, value != 0);
#endif
}

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
/* Render work - debounced display update */
static struct k_work_delayable render_work;
/* Splash timeout work */
static struct k_work_delayable splash_work;
/* Deferred zero-hop advert — waits for possible double-press upgrade to flood */
static struct k_work_delayable advert_defer_work;
#ifndef ZEPHCORE_UI_SERVER
/* Deferred feed step — a second press inside the window walks back. */
static struct k_work_delayable feed_defer_work;
#define FEED_DOUBLE_MS 500U
/* Two keys, no encoder: an entered menu takes the feed's short presses
 * (menu_tap()). */
#define UI_MENU_TAPS (!UI_HAS_WHEEL && !ENTER_FROM_HOLD)
#endif /* !ZEPHCORE_UI_SERVER */
#endif /* CONFIG_ZEPHCORE_UI_DISPLAY */
/* ZEPHCORE: GPS HOME press timing and the 5 s navigation repaint. */
#define HOME_HOLD_MS 1000U
/* Save confirm window runs from the hold trigger while the finger is still
 * down, so the double-press window is too tight for hold → release → tap. */
#define HOME_SAVE_CONFIRM_MS 3000U
#define HOME_DOUBLE_MS 500U
#define HOME_NAV_REFRESH_MS 5000U
/* One action button (ENTER_FROM_HOLD in ui_pages.h): its NAV map is hold =
 * enter the page; inside, tap = waypoint, 2 taps = out, hold = GO!, hold of
 * HOME_SAVE_HOLD_MS = save.
 * The ENTER press arrives after long_delay_ms, which the hold work subtracts
 * to keep the physical threshold. */
#define HOME_SAVE_HOLD_MS 5000U
#define LONGPRESS_DELAY_MS \
	DT_PROP_OR(DT_COMPAT_GET_ANY_STATUS_OKAY(zephyr_input_longpress), long_delay_ms, 1000U)
#define HOME_HOLD_DELAY_MS ((ENTER_FROM_HOLD) ? \
	(HOME_SAVE_HOLD_MS - LONGPRESS_DELAY_MS) : HOME_HOLD_MS)
#ifndef ZEPHCORE_UI_SERVER
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
static bool nav_refresh_on;
static struct k_work_delayable nav_refresh_work;
#endif
/* T1000-E style SOS: tap arms a window, hold in the window starts SOS. */
#define SOS_ARM_WINDOW_MS 3000U
static uint32_t sos_arm_until;
static uint32_t sos_confirm_until; /* one-button SOS: second hold inside it sends */
static uint32_t enter_press_at;
static bool enter_captured;
static bool home_press_active;
#if !ENTER_FROM_HOLD
static struct k_work_delayable home_defer_work;
#endif
#endif

static void schedule_render(void);
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
static void schedule_render_auto(void);
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
#ifndef ZEPHCORE_UI_SERVER
static struct k_work_delayable home_hold_work;
#endif
#ifndef ZEPHCORE_UI_SERVER
static void chat_list_next(void);
static void chat_list_prev(void);

/* Enter the highlighted conversation: the feed shows only its messages
 * and the unread count clears on the visit. */
static void chat_open_selected(void)
{
	struct ui_state *s = get_state();
	struct ui_chat *c = ui_chat_nth(&s->chats, s->chat_sel);
	struct ui_feed_cursor zero = { 0, 0 };

	if (c == NULL) {
		return;
	}
	c->unread = 0;
	s->chat_open = true;
	s->chat_view = zero;
	ui_pages_set(UI_PAGE_PUBLIC);
	ui_request_render_now();
}

static void chat_close(void)
{
	struct ui_state *s = get_state();

	s->chat_open = false;
	ui_request_render_now();
}

#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_COMPANION)
/* The quick-reply picker over the open conversation: the non-empty presets
 * snapshotted into the state, "Отмена" always the last row. */
static void qr_picker_open(void)
{
	struct ui_state *s = get_state();

	s->qr_count = 0;
	for (int i = 0; i < 7; i++) {
		const char *t = mesh_quick_reply_text(i);
		size_t n;

		if (t == NULL || t[0] == '\0') {
			continue;
		}
		s->qr_slot[s->qr_count] = (int8_t)i;
		n = strlen(t);
		if (n >= sizeof(s->qr_text[0])) {
			n = sizeof(s->qr_text[0]) - 1;
		}
		memcpy(s->qr_text[s->qr_count], t, n);
		s->qr_text[s->qr_count][n] = '\0';
		s->qr_count++;
	}
	s->qr_sel = (uint8_t)s->qr_count;	/* "Отмена" waits first */
	s->qr_open = true;
	ui_request_render_now();
}

static void qr_picker_close(void)
{
	get_state()->qr_open = false;
	ui_request_render_now();
}
#endif

/* Walk the picker rows with wrap; the last row is "Отмена". */
static void qr_picker_step(int dir)
{
	struct ui_state *s = get_state();
	int rows = (int)s->qr_count + 1;
	int next = (int)s->qr_sel + dir;

	if (next < 0) {
		next = rows - 1;
	} else if (next >= rows) {
		next = 0;
	}
	s->qr_sel = (uint8_t)next;
	ui_request_render_now();
}

#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_COMPANION)
/* The hold takes the row: a preset goes out to the conversation, the
 * "Отмена" row just closes the picker. */
static void qr_picker_select(void)
{
	struct ui_state *s = get_state();
	struct ui_chat *c;

	if (s->qr_sel >= s->qr_count) {
		qr_picker_close();
		return;
	}
	c = ui_chat_nth(&s->chats, s->chat_sel);
	if (c != NULL) {
		mesh_quick_reply_send(s->qr_slot[s->qr_sel], c->name,
				      c->is_group);
	}
	qr_picker_close();
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_BUZZER)
	buzzer_play(MELODY_ACK);
#endif
}
#endif

/* A hold on the feed is the choice of the highlighted conversation; inside
 * one it opens the quick-reply picker, and on the picker it takes the row. */
static void feed_hold(void)
{
	struct ui_state *s = get_state();

#if IS_ENABLED(CONFIG_ZEPHCORE_ROLE_COMPANION)
	if (s->qr_open) {
		qr_picker_select();
	} else if (s->chat_open) {
		qr_picker_open();
	} else {
		chat_open_selected();
	}
#else
	if (!s->chat_open) {
		chat_open_selected();
	}
#endif
}

#if UI_FEED_FOCUS
/* ENTER one level down: into the list (its first row, Public, highlighted),
 * then as a hold — the conversation, its quick replies, the reply. */
static void feed_enter(void)
{
	struct ui_state *s = get_state();

	if (!s->feed_focus) {
		s->feed_focus = true;
		s->chat_sel = 0;
		ui_request_render_now();
		return;
	}
	feed_hold();
}

/* One level up (the light key, a one-button double tap): picker,
 * conversation, list. */
static void feed_back(void)
{
	struct ui_state *s = get_state();

	if (s->qr_open) {
		s->qr_open = false;
	} else if (s->chat_open) {
		s->chat_open = false;
	} else {
		s->feed_focus = false;
	}
	ui_request_render_now();
}
#endif

#if UI_WATCH
static void action_buzzer_set(uint8_t mode);
#if UI_WRIST_WAKE
#include <AccelStream.h>
#include <helpers/wrist_raise.h>

/* A wrist raise or a double tap lights the clock face, as a key press does
 * while it is off; on the system workqueue, with the rendering. */
static void motion_wake_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	if (!ui_initialized || splash_active || mc_display_is_on() ||
	    !get_state()->clock_face) {
		return;
	}
	mc_display_on();
	schedule_render();
}

static K_WORK_DEFINE(motion_wake_work, motion_wake_handler);
static K_MUTEX_DEFINE(motion_lock);
static struct wrist_raise wrist;
static bool wrist_want;
static bool wrist_on;
#if UI_TAP_WAKE
static bool tap_want;
static bool tap_on;
#endif

/* The accelerometer stream's workqueue. */
static void wrist_sample(const struct accel_sample *s)
{
	if (s == NULL) {
		wrist_raise_reset(&wrist);
	} else if (wrist_raise_feed(&wrist, s->x, s->y, s->z, s->t_ms)) {
		k_work_submit(&motion_wake_work);
	}
}

#if UI_TAP_WAKE
static void tap_event(void)
{
	k_work_submit(&motion_wake_work);
}
#endif

/* The users run only while the clock face is up: nothing else for them to
 * light, and the chip sleeps when no other user needs it. */
static void motion_wake_apply(void)
{
	bool face = get_state()->clock_face;

	k_mutex_lock(&motion_lock, K_FOREVER);
	if ((wrist_want && face) != wrist_on) {
		if (!wrist_on) {
			wrist_raise_reset(&wrist);
			wrist_on = accel_stream_start(ACCEL_USER_WRIST, wrist_sample) == 0;
		} else {
			accel_stream_stop(ACCEL_USER_WRIST);
			wrist_on = false;
		}
	}
#if UI_TAP_WAKE
	if ((tap_want && face) != tap_on) {
		if (!tap_on) {
			tap_on = accel_stream_tap_start(tap_event) == 0;
		} else {
			accel_stream_tap_stop();
			tap_on = false;
		}
	}
#endif
	k_mutex_unlock(&motion_lock);
}

void ui_set_motion_wake(bool wrist_wanted, bool tap_wanted)
{
	wrist_want = wrist_wanted;
	get_state()->wrist_wake = wrist_wanted;
#if UI_TAP_WAKE
	tap_want = tap_wanted;
	get_state()->tap_wake = tap_wanted;
#else
	ARG_UNUSED(tap_wanted);
#endif
	motion_wake_apply();
}
#endif


#if ZEPHCORE_HAS_NIGHT
/* Ночной режим, Ночь с, Ночь до: the next value, in whichever section. */
static void clock_night_step(int sel)
{
	mesh_setting_step(sel == UI_CLK_NIGHT ? MESH_SETTING_NIGHT :
			  sel == UI_CLK_NIGHT_FROM ? MESH_SETTING_NIGHT_FROM :
			  MESH_SETTING_NIGHT_TO);
}
#endif

/* The CLOCK page, ENTER one level down: into the sections, into the
 * highlighted one, then the highlighted setting's next value (on the mesh
 * thread, which owns and saves the prefs). */
static void clock_settings_enter(void)
{
	struct ui_state *s = get_state();

	if (s->clk_level == 0) {
		s->clk_level = 1;
		s->clk_sel = 0;
	} else if (s->clk_level == 1) {
		s->clk_level = 2;
		s->clk_sec = s->clk_sel;
		s->clk_sel = 0;
#if UI_ALARMS
	} else if (s->clk_sec == UI_CLK_SEC_ALARMS && s->clk_level == 2) {
		s->clk_level = 3;
		s->clk_alarm = s->clk_sel;
		s->clk_sel = 0;
	} else if (s->clk_sec == UI_CLK_SEC_ALARMS) {
		if (s->clk_sel > 0) {
			mesh_alarm_step(s->clk_alarm, (enum mesh_alarm_field)(s->clk_sel - 1));
		}
#endif
	} else if (s->clk_sec == UI_CLK_SEC_WATCHFACE) {
		if (s->clk_sel == UI_CLK_TIME_FORMAT) {
			mesh_clock_format_toggle();
		} else if (s->clk_sel == UI_CLK_DATE_FORMAT) {
			mesh_date_format_toggle();
		} else if (s->clk_sel == UI_CLK_FACE_DELAY) {
			mesh_clock_face_timeout_step();
#if UI_ALARMS
		} else if (s->clk_sel == UI_CLK_SNOOZE) {
			mesh_setting_step(MESH_SETTING_SNOOZE);
#endif
		} else {
			mesh_setting_step(MESH_SETTING_TZ);
		}
	} else if (s->clk_sec == UI_CLK_SEC_ALERTS) {
		switch (s->clk_sel) {
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
		case UI_CLK_ALERT_MODE:
			/* The watch's Buzzer is On or Off, a motor or not. */
			action_buzzer_set(zephcore_buzzer_mode_audible(s->buzzer_mode) ?
					  ZEPHCORE_BUZZER_OFF : ZEPHCORE_BUZZER_ON);
			break;
#endif
#if ZEPHCORE_HAS_NIGHT
		case UI_CLK_NIGHT:
		case UI_CLK_NIGHT_FROM:
		case UI_CLK_NIGHT_TO:
			clock_night_step(s->clk_sel);
			break;
#endif
#if UI_ALARMS
		case UI_CLK_ALERT_CHIME:
			mesh_setting_step(MESH_SETTING_CHIME);
			break;
#ifdef CONFIG_ZEPHCORE_UI_VOICE
		case UI_CLK_ALERT_VOICE:
			mesh_setting_step(MESH_SETTING_VOICE);
			break;
#endif
#endif
#if UI_CLK_HAS_FLASH
		case UI_CLK_ALERT_FLASH:
			mesh_setting_step(MESH_SETTING_FLASH);
			break;
#endif
#if UI_HAS_FALL
		case UI_CLK_ALERT_FALL:
			mesh_setting_step(MESH_SETTING_FALL);
			break;
		case UI_CLK_ALERT_FALL_SENS:
			mesh_setting_step(MESH_SETTING_FALL_SENS);
			break;
#endif
#ifndef ZEPHCORE_UI_SERVER
		case UI_CLK_ALERT_SUN:
			mesh_setting_step(MESH_SETTING_SUN);
			break;
#endif
		default:
			break;
		}
#if UI_CLK_HAS_SCREEN
	} else if (s->clk_sec == UI_CLK_SEC_SCREEN) {
		switch (s->clk_sel) {
#if MC_DISPLAY_ROTATE_SUPPORTED
		case UI_CLK_SCREEN_ROTATE:
			mesh_setting_step(MESH_SETTING_ROTATE);
			break;
#endif
#if UI_HAS_WHEEL
		case UI_CLK_SCREEN_INPUT:
			mesh_setting_step(MESH_SETTING_INPUT);
			break;
#endif

		default:
			break;
		}
#endif
	} else {
		switch (s->clk_sel) {
		case UI_CLK_BRIGHTNESS:
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
			mesh_bl_timeout_toggle();
#else
			/* Подсветка: on <-> off; Таймаут steps the window. */
			mesh_setting_step(MESH_SETTING_BACKLIGHT);
#endif
			break;
		case UI_CLK_TIMEOUT:
			mesh_bl_window_step();
			break;
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
		case UI_CLK_NIGHT_LEVEL:
			mesh_setting_step(MESH_SETTING_NIGHT_LEVEL);
			break;
#endif
#if UI_WRIST_WAKE
		case UI_CLK_WRIST:
			mesh_setting_step(MESH_SETTING_WRIST);
			break;
#endif
#if UI_TAP_WAKE
		case UI_CLK_TAP:
			mesh_setting_step(MESH_SETTING_TAP);
			break;
#endif
#ifdef CONFIG_ZEPHCORE_UI_CHARGE_BREATH
		case UI_CLK_CHARGE:
			mesh_charge_light_step();
			break;
#endif

		default:
			break;
		}
	}
	ui_request_render_now();
}

#if UI_ALARMS
/* The TIMER page, ENTER: into its rows, then the highlighted row's action
 * (the timer lives in alarm.c, off the mesh). */
static void timer_page_enter(void)
{
	struct ui_state *s = get_state();

	if (s->tmr_level == 0) {
		s->tmr_level = 1;
		s->tmr_sel = 0;
	} else {
		switch (s->tmr_sel) {
		case UI_TMR_TIMER:
			timer_toggle();
			break;
		case UI_TMR_MINUTES:
			timer_step_minutes();
			break;
		default:
			timer_reset();
			break;
		}
	}
	ui_request_render_now();
}
#endif

#if UI_ALARMS
/* The entered TIMER page's rows, round and round. */
static void timer_page_step(int dir)
{
	struct ui_state *s = get_state();

	s->tmr_sel = (uint8_t)((s->tmr_sel + UI_TMR_ITEMS + dir) % UI_TMR_ITEMS);
	ui_request_render_now();
}

static void timer_page_back(void)
{
	get_state()->tmr_level = 0;
	ui_request_render_now();
}
#endif

/* The light key one level up, back onto the section it came from. */
static void clock_settings_back(void)
{
	struct ui_state *s = get_state();

	s->clk_level--;
	s->clk_sel = s->clk_level == 1 ? s->clk_sec : s->clk_level == 2 ? s->clk_alarm : 0;
	ui_request_render_now();
}

/* The encoder on an entered level: the rows, round and round. */
static void clock_settings_step(int dir)
{
	struct ui_state *s = get_state();
	int n = s->clk_level < 2 ? UI_CLK_SECTIONS :
#if UI_ALARMS
		s->clk_sec == UI_CLK_SEC_ALARMS ?
			(s->clk_level == 3 ? UI_CLK_ALARM_ITEMS : ALARM_COUNT) :
#endif
		s->clk_sec == UI_CLK_SEC_WATCHFACE ? UI_CLK_FACE_ITEMS :
		s->clk_sec == UI_CLK_SEC_ALERTS ? UI_CLK_ALERT_ITEMS :
#if UI_CLK_HAS_SCREEN
		s->clk_sec == UI_CLK_SEC_SCREEN ? UI_CLK_SCREEN_ITEMS :
#endif
		UI_CLK_BL_ITEMS;

	s->clk_sel = (uint8_t)((s->clk_sel + n + dir) % n);
	ui_request_render_now();
}
#endif

#endif /* !ZEPHCORE_UI_SERVER */
#ifndef ZEPHCORE_UI_SERVER
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
/* Without an encoder the CLOCK, TIMER and STOPWATCH pages measure the
 * ENTER press as the feed does: short and hold are different acts. */
static bool enter_measured_page(void)
{
#if UI_WATCH && UI_MENU_TAPS
	if (ui_pages_current() == UI_PAGE_CLOCK) {
		return true;
	}
#endif
#if UI_WATCH && UI_MENU_TAPS
	if (ui_pages_current() == UI_PAGE_STOPWATCH) {
		return true;
	}
#endif
#if UI_ALARMS && UI_MENU_TAPS
	if (ui_pages_current() == UI_PAGE_TIMER) {
		return true;
	}
#endif
	return false;
}
#endif

/* The first screen's SOS launch: 1 short + 1 long — the short arms a
 * window, the hold inside it starts the SOS. */
static void sos_arm_launch(void)
{
	sos_arm_until = k_uptime_get_32() + SOS_ARM_WINDOW_MS;
}

static void home_hold_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	/* Still holding at the threshold. A point being walked to cannot be
	 * overwritten. One-button boards save right away — the hold is the
	 * confirmation; boards with a short ENTER arm the Confirm SAVE step. */
	struct ui_state *st = get_state();

	/* The first screen: the hold inside the armed window starts the
	 * SOS; a bare hold arms one, so the pair works either way round. */
	if (ui_pages_current() == UI_PAGE_MESSAGES) {
		if ((int32_t)(sos_arm_until - k_uptime_get_32()) > 0) {
			sos_arm_until = 0;
			LOG_INF("SOS requested");
			mesh_send_sos();
		} else {
			sos_arm_launch();
		}
		return;
	}
#if UI_WATCH && UI_MENU_TAPS
	/* Without an encoder the menus take the feed's press map: the hold
	 * is the choice of the highlighted row (enter_measured_page()). */
	if (ui_pages_current() == UI_PAGE_CLOCK) {
		clock_settings_enter();
		return;
	}
#endif
#if UI_ALARMS && UI_MENU_TAPS
	if (ui_pages_current() == UI_PAGE_TIMER) {
		timer_page_enter();
		return;
	}
#endif
#if UI_WATCH && UI_MENU_TAPS
	if (ui_pages_current() == UI_PAGE_STOPWATCH) {
		stopwatch_reset();
		ui_request_render_now();
		return;
	}
#endif
	/* The list: a hold is the choice of the highlighted conversation.
	 * Inside one it opens the quick-reply picker; on the picker it
	 * takes the row. */
	if (ui_pages_current() == UI_PAGE_PUBLIC) {
#if UI_HAS_WHEEL
		feed_enter();
#else
		feed_hold();
#endif
		return;
	}
	/* GEO: the hold saves the current position as the zone's centre
	 * (set geo.center), through the point save's wait for a fix. */
	if (ui_pages_current() == UI_PAGE_GEO) {
		mesh_geo_save_request();
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_BUZZER)
		buzzer_play(MELODY_ACK);
#endif
		ui_request_render_now();
		return;
	}
#if UI_FEED_FOCUS
	/* Outside the NAV page the hold enters it, as a press does. */
	if (!st->nav_focus) {
		st->nav_focus = true;
		ui_request_render_now();
		return;
	}
#endif
	if (st->nav_active) {
		return;
	}
	if (ENTER_FROM_HOLD) {
		mesh_home_save_request();
	} else {
		st->home_save_confirm = k_uptime_get_32();
	}
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_BUZZER)
	buzzer_play(MELODY_ACK);
#endif
	ui_request_render_now();
}

#if !ENTER_FROM_HOLD
static void home_defer_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	/* Single-press timeout on the GPS HOME page: toggle navigation. */
	mesh_nav_toggle();
	ui_request_render_now();
}
#endif
#endif /* !ZEPHCORE_UI_SERVER */
#endif

#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
static void nav_refresh_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	if (!nav_refresh_on) {
		return;
	}
	/* Repaint only while the NAV page is up — with or without navigation.
	 * Off-screen the data still refreshes on return. */
	if (ui_pages_current() == UI_PAGE_GPS_HOME) {
		ui_request_render();
	}
	k_work_reschedule(&nav_refresh_work, K_MSEC(HOME_NAV_REFRESH_MS));
}

void ui_home_refresh_set(bool on)
{
	nav_refresh_on = on;
	if (on) {
		k_work_reschedule(&nav_refresh_work, K_NO_WAIT);
	} else {
		k_work_cancel_delayable(&nav_refresh_work);
	}
}
#endif

#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
/* Display-less boards (T1000-E, M3) keep their gesture map: none of the
 * GPS HOME press handling below is compiled for them. */
static void action_home_key_short(void)
{
#if UI_HAS_WHEEL
	/* An encoder board: the first press enters the page (the encoder then
	 * walks the points); inside, a press confirms a save or runs GO!/STOP. */
	struct ui_state *ws = get_state();

	if (!ws->nav_focus) {
		ws->nav_focus = true;
		ui_request_render_now();
		return;
	}
	if (ws->home_save_confirm != 0 &&
	    (int32_t)(k_uptime_get_32() - ws->home_save_confirm) <= HOME_SAVE_CONFIRM_MS) {
		ws->home_save_confirm = 0;
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_BUZZER)
		buzzer_play(MELODY_ACK);
#endif
		mesh_home_save_request();
	} else {
		ws->home_save_confirm = 0;
		mesh_nav_toggle();
	}
	ui_request_render_now();
	return;
#endif
#if ENTER_FROM_HOLD
	/* One action button: the first hold enters the page, then a short
	 * hold toggles navigation. */
	if (!get_state()->nav_focus) {
		get_state()->nav_focus = true;
	} else {
		mesh_nav_toggle();
	}
	ui_request_render_now();
#else
	struct ui_state *st = get_state();
	uint32_t now = k_uptime_get_32();

	if (st->home_save_confirm != 0 &&
	    (int32_t)(now - st->home_save_confirm) <= HOME_SAVE_CONFIRM_MS) {
		/* One short press confirms the save started by the hold. */
		st->home_save_confirm = 0;
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_BUZZER)
		buzzer_play(MELODY_ACK);
#endif
		mesh_home_save_request();
		ui_request_render_now();
		return;
	}
	st->home_save_confirm = 0;
	if (k_work_delayable_is_pending(&home_defer_work)) {
		/* Double press: cycle the waypoints instead. */
		k_work_cancel_delayable(&home_defer_work);
		mesh_wp_cycle();
	} else {
		k_work_reschedule(&home_defer_work, K_MSEC(HOME_DOUBLE_MS));
	}
	ui_request_render_now();
#endif
}
#endif /* CONFIG_ZEPHCORE_UI_DISPLAY && !ZEPHCORE_UI_SERVER */

static void action_flood_advert(unsigned int feedback_beeps);

#ifdef ZEPHCORE_HEADLESS_ADVERT_GESTURE
static void headless_single_action_cancel(void)
{
	atomic_set(&headless_sos_deadline, 0);
	k_work_cancel_delayable(&headless_single_action_work);
}

static void headless_single_action_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	atomic_val_t deadline = atomic_get(&headless_sos_deadline);

	if (deadline == 0 ||
	    (int32_t)(k_uptime_get_32() - (uint32_t)deadline) < 0 ||
	    !atomic_cas(&headless_sos_deadline, deadline, 0) ||
	    ui_shutdown_in_progress()) {
		return;
	}
#if !defined(ZEPHCORE_UI_SERVER)
	if (IS_ENABLED(CONFIG_ZEPHCORE_HEADLESS_SINGLE_TAP_TRACKING)) {
		mesh_tracking_toggle();
		return;
	}
#endif
#ifdef CONFIG_ZEPHCORE_UI_VOICE_CLOCK
	/* The tap has said the time already. */
	if (buzzer_voice_on()) {
		return;
	}
#endif
	action_flood_advert(1);
}

#ifndef ZEPHCORE_UI_SERVER
static bool headless_single_action_claim_sos(void)
{
	atomic_val_t deadline = atomic_get(&headless_sos_deadline);
	bool armed = deadline != 0 &&
		(int32_t)((uint32_t)deadline - k_uptime_get_32()) >= 0 &&
		atomic_cas(&headless_sos_deadline, deadline, 0);

	headless_single_action_cancel();
	return armed;
}
#endif
#endif

/* ========== Work Handlers ========== */

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
static void render_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);

	if (!ui_initialized || ui_shutdown_in_progress() || ui_power_off_screen_shown()) {
		return;
	}

	/* EPD: render even when backlight is off — content is always visible.
	 * OLED: only render when display is on (screen is black when off). */
	if ((mc_display_is_on() || mc_display_is_epd()) && !splash_active) {
		ui_pages_render();

		/* Tiny panels flash the page title on a change, then need one
		 * more render to swap it for content once the flash expires. */
		uint32_t flash_ms = ui_pages_flash_remaining_ms();

		if (flash_ms > 0) {
			k_work_reschedule(&render_work, K_MSEC(flash_ms + 20));
		} else if (ui_pages_refresh_ms() > 0) {
			k_work_reschedule(&render_work, K_MSEC(ui_pages_refresh_ms()));
		}
	}
}
#endif

#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
/* Clock face: covers the page after clock_face_timeout_ms without a press
 * (0 = never). Navigation keeps its page. */
static struct k_work_delayable clock_face_work;
static uint32_t clock_face_timeout_ms = 30000U;

static void clock_face_arm(void)
{
	if (clock_face_timeout_ms == 0) {
		k_work_cancel_delayable(&clock_face_work);
		return;
	}
	k_work_reschedule(&clock_face_work, K_MSEC(clock_face_timeout_ms));
}

static void clock_face_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	struct ui_state *s = get_state();

	if (splash_active) {
		return;
	}
#if defined(CONFIG_ZEPHCORE_EASTER_EGG_DOOM) && !defined(ZEPHCORE_UI_SERVER)
	if (doom_game_is_running()) {
		return;
	}
#endif
	/* Not over a navigation, nor over the pages that are watched: NAV,
	 * the stopwatch and the timer. */
	enum ui_page page = ui_pages_current();

	ARG_UNUSED(page);	/* a board with neither */
	if (s->nav_active ||
#if ZEPHCORE_HAS_GPS && !defined(ZEPHCORE_UI_SERVER)
	    page == UI_PAGE_GPS_HOME ||
#endif
#if UI_WATCH
	    page == UI_PAGE_STOPWATCH ||
#endif
#if UI_ALARMS
	    page == UI_PAGE_TIMER ||
#endif
	    false) {
		clock_face_arm();
		return;
	}
	s->clock_face = true;
#if UI_WRIST_WAKE
	motion_wake_apply();
#endif
	k_work_reschedule(&render_work, K_NO_WAIT);
}

/* Takes the face down and restarts the wait. True if it was up. */
static bool clock_face_leave(void)
{
	struct ui_state *s = get_state();
	bool was_up = s->clock_face;

	s->clock_face = false;
#if UI_WRIST_WAKE
	if (was_up) {
		motion_wake_apply();
	}
#endif
	clock_face_arm();
	return was_up;
}

/* On the face: a lit backlight goes out now, the face stays. False if it is
 * dark or switched off (`bl off`). */
static bool clock_face_light_out(void)
{
	if (!mc_display_is_on() || mc_display_get_auto_off_ms() == 0) {
		return false;
	}
	mc_display_auto_off_now();
	return true;
}

void ui_set_clock_12h(bool on)
{
	get_state()->clock_12h = on;
	if (ui_initialized) {
		schedule_render();
	}
}

void ui_set_date_iso(bool on)
{
	get_state()->date_iso = on;
	if (ui_initialized) {
		schedule_render();
	}
}

void ui_set_face_position(bool valid, double lat, double lon)
{
	struct ui_state *s = get_state();
	int32_t lat_e6 = valid ? (int32_t)(lat * 1e6) : 0;
	int32_t lon_e6 = valid ? (int32_t)(lon * 1e6) : 0;

	if (s->pos_valid != valid || s->pos_lat_e6 != lat_e6 || s->pos_lon_e6 != lon_e6) {
		s->pos_valid = valid;
		s->pos_lat_e6 = lat_e6;
		s->pos_lon_e6 = lon_e6;
		if (ui_initialized && s->clock_face) {
			schedule_render();
		}
	}
}

void ui_set_clock_face_timeout_s(uint16_t seconds)
{
	get_state()->clock_face_timeout_s = seconds;
	clock_face_timeout_ms = (uint32_t)seconds * 1000U;
	if (ui_initialized && clock_face_leave()) {
		schedule_render();
	}
}
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
static void splash_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	splash_active = false;

	mc_display_epd_full_reset();

	/* The splash handoff takes the frontlight with it; a backlight of
	 * its own wakes for the first page and holds as long as any button
	 * press would. */
	if (mc_display_has_backlight()) {
		mc_display_on();
	}

	/* Transition from splash to home page (first active page for this role) */
#ifdef ZEPHCORE_UI_SERVER
	ui_pages_set(UI_PAGE_STATUS);
#else
	ui_pages_set(UI_PAGE_MESSAGES);
#endif
#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
	clock_face_arm();
#endif
	k_work_reschedule(&render_work, K_NO_WAIT);
}

/* The ADVERT page's single press, once no second press came. */
static void advert_defer_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	/* Timer expired without second press — send zero-hop */
	LOG_INF("zero-hop advert requested (deferred)");
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
	buzzer_play(MELODY_BEEP_2);
#endif
	mesh_send_zerohop_advert();
	ui_pages_advert_sent(false);
	schedule_render();
}
#endif /* CONFIG_ZEPHCORE_UI_DISPLAY */

static void set_app_connected(bool connected);

static void schedule_render(void)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	uint32_t debounce = mc_display_is_epd() ? RENDER_DEBOUNCE_EPD_MS
						 : RENDER_DEBOUNCE_MS;
	k_work_reschedule(&render_work, K_MSEC(debounce));
#endif
}

void ui_request_render(void)
{
	if (ui_initialized) {
		schedule_render();
	}
}

void ui_request_render_now(void)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	/* No debounce: gesture feedback on E-Paper must not wait behind
	 * the coalescing delay. */
	if (ui_initialized) {
		k_work_reschedule(&render_work, K_NO_WAIT);
	}
#endif
}

/* ========== Button Action Functions ========== */
/* Each action checks capabilities internally — no #ifdef in the switch. */

static void action_page_next(void)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	ui_pages_next();
#endif
	ui_request_render_now();
}

static void action_page_prev(void)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	ui_pages_prev();
#endif
	ui_request_render_now();
}

/* Forward declarations for page-enter dispatch */
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
static void action_sos(void);
#endif
static void action_gps_toggle(void);
#ifndef ZEPHCORE_UI_SERVER
static void action_buzzer_toggle(void);
#endif /* !ZEPHCORE_UI_SERVER */
static void action_leds_toggle(void);
#if MC_DISPLAY_HAS_BACKLIGHT
static void action_backlight_toggle(void);
#endif
#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
static void action_bridge_toggle(void);
#endif
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
#ifndef ZEPHCORE_UI_SERVER
static void action_ble_toggle(void);
#endif /* !ZEPHCORE_UI_SERVER */
static void action_enter_dfu(void);
#if UI_UPDATE_OTA
static void action_enter_ota(void);
#endif
#endif
#ifndef ZEPHCORE_UI_SERVER
#ifdef CONFIG_ZEPHCORE_COMPANION_WIFI
static void action_wifi_toggle(void);
#endif
#endif /* !ZEPHCORE_UI_SERVER */

#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
/* Walk the conversation list, round and round. */
static void chat_list_next(void)
{
	struct ui_state *s = get_state();
	int n = ui_chat_list_len(&s->chats);

	if (n == 0) {
		return;
	}
	s->chat_sel = (uint8_t)((s->chat_sel + 1) % n);
	ui_request_render_now();
}

static void chat_list_prev(void)
{
	struct ui_state *s = get_state();
	int n = ui_chat_list_len(&s->chats);

	if (n == 0) {
		return;
	}
	s->chat_sel = (uint8_t)((s->chat_sel + n - 1) % n);
	ui_request_render_now();
}

/* Chat paging: a conversation reads as one continuous text, so a page is a
 * screenful of wrapped rows and a long message spills onto the next one. */
static void feed_page_next(void)
{
	struct ui_state *s = get_state();
	const struct ui_chat *c = ui_chat_nth(&s->chats, s->chat_sel);
	struct ui_chat_iter it;
	struct ui_feed_cursor zero = { 0, 0 };
	char row[UI_FEED_TEXT_LEN + 32];
	int n = ui_pages_feed_page_rows();

	if (c == NULL || c->count == 0) {
		return;
	}
	ui_chat_iter_init(&it, c, s->chat_view, s->rtc_epoch,
			  s->tz_offset_min, mc_display_font_width());
	for (int i = 0; i < n; i++) {
		if (!ui_chat_iter_next(&it, row, sizeof(row))) {
			/* End of the chat: wrap to the newest page. */
			s->chat_view = zero;
			ui_request_render_now();
			return;
		}
	}
	/* A message's last row leaves the cursor at the next message, past
	 * the chat when it was the final one: wrap instead of showing an
	 * empty page. */
	if (it.cur.entry >= c->count) {
		s->chat_view = zero;
	} else {
		s->chat_view = it.cur;
	}
	ui_request_render_now();
}

/* One screenful back towards the newest message; stops at the newest. */
static void feed_page_prev(void)
{
	struct ui_state *s = get_state();
	const struct ui_chat *c = ui_chat_nth(&s->chats, s->chat_sel);

	if (c == NULL || c->count == 0) {
		return;
	}
	s->chat_view = ui_chat_page_before(c, s->chat_view, s->rtc_epoch,
					   s->tz_offset_min, mc_display_font_width(),
					   ui_pages_feed_page_rows());
	ui_request_render_now();
}
#endif /* CONFIG_ZEPHCORE_UI_DISPLAY && !ZEPHCORE_UI_SERVER */

#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
static void feed_defer_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	/* Single-press timeout: step forward on the list, in the chat or
	 * on the quick-reply picker, or on an entered menu's rows. */
#if UI_WATCH && UI_MENU_TAPS
	if (ui_pages_current() == UI_PAGE_CLOCK && get_state()->clk_level > 0) {
		clock_settings_step(1);
		return;
	}
#endif
#if UI_ALARMS && UI_MENU_TAPS
	if (ui_pages_current() == UI_PAGE_TIMER && get_state()->tmr_level > 0) {
		timer_page_step(1);
		return;
	}
#endif
	if (ui_pages_current() != UI_PAGE_PUBLIC) {
		return;
	}
	if (get_state()->qr_open) {
		qr_picker_step(1);
	} else if (get_state()->chat_open) {
		feed_page_next();
	} else {
		chat_list_next();
	}
}
#endif

#if (UI_WATCH || UI_ALARMS) && UI_MENU_TAPS
/* A short press on an entered menu, as on the feed: one steps the rows
 * after a beat (feed_defer_handler), a second inside it goes a level up. */
static void menu_tap(void (*back)(void))
{
	if (k_work_delayable_is_pending(&feed_defer_work)) {
		k_work_cancel_delayable(&feed_defer_work);
		back();
	} else {
		k_work_reschedule(&feed_defer_work, K_MSEC(FEED_DOUBLE_MS));
	}
}
#endif

static void action_page_enter(void)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	enum ui_page page = ui_pages_current();

	LOG_DBG("ENTER on page %d", page);

	switch (page) {
#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_BLUETOOTH:
		/* Toggle BLE on/off */
		action_ble_toggle();
		break;

#ifdef CONFIG_ZEPHCORE_COMPANION_WIFI
	case UI_PAGE_WIFI:
		action_wifi_toggle();
		break;
#endif
#endif /* !ZEPHCORE_UI_SERVER */

	case UI_PAGE_ADVERT:
		/* Single press: defer 500ms then send zero-hop.
		 * Double press within 500ms: cancel deferred, send flood. */
		if (k_work_delayable_is_pending(&advert_defer_work)) {
			/* Second press — cancel deferred zero-hop, send flood */
			k_work_cancel_delayable(&advert_defer_work);
			action_flood_advert(2);
		} else {
			/* First press — start deferred zero-hop */
			k_work_reschedule(&advert_defer_work, K_MSEC(500));
		}
		break;

#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_TRACKING:
		mesh_tracking_toggle();
		schedule_render();
		break;

	case UI_PAGE_GEO:
		mesh_geo_toggle();
		schedule_render();
		break;

	case UI_PAGE_SOS:
		action_sos();
		break;
#endif

	case UI_PAGE_GPS:
		/* Toggle GPS (same as the KEY_C tap action) */
		action_gps_toggle();
		break;

#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_MESSAGES:
#if defined(CONFIG_ZEPHCORE_EASTER_EGG_DOOM) && !defined(ZEPHCORE_UI_SERVER)
		/* Doom activation: 3 presses — double-click + single-click. */
		{
			uint32_t now_doom = k_uptime_get_32();

			switch (doom_act_state) {
			case DOOM_ACT_IDLE:
				doom_act_time = now_doom;
				doom_act_state = DOOM_ACT_FIRST_PRESS;
				break;
			case DOOM_ACT_FIRST_PRESS:
				if ((now_doom - doom_act_time) <=
				    DOOM_ACT_TIMEOUT_MS) {
					doom_act_time = now_doom;
					doom_act_state = DOOM_ACT_DCLICK_DONE;
				} else {
					doom_act_time = now_doom;
					doom_act_state = DOOM_ACT_FIRST_PRESS;
				}
				break;
			case DOOM_ACT_DCLICK_DONE:
				if ((now_doom - doom_act_time) <=
				    DOOM_ACT_TIMEOUT_MS) {
					doom_act_state = DOOM_ACT_IDLE;
					LOG_DBG("Doom easter egg activated!");
					doom_game_start();
				} else {
					doom_act_time = now_doom;
					doom_act_state = DOOM_ACT_FIRST_PRESS;
				}
				break;
			}
		}
#endif
		break;

	case UI_PAGE_PUBLIC:
#if UI_HAS_WHEEL
		feed_enter();
		break;
#endif
#if ENTER_FROM_HOLD
		/* One action button: the hold enters the list, then takes the
		 * highlighted conversation or picker row. */
		feed_enter();
		break;
#endif
		/* A short ENTER walks: one press steps the list, the chat
		 * or the picker forward after a beat; a second press walks
		 * the picker rows back up — "Отмена" is the way out of
		 * those — and inside the chat goes back to the list. */
		if (get_state()->qr_open) {
			if (k_work_delayable_is_pending(&feed_defer_work)) {
				k_work_cancel_delayable(&feed_defer_work);
				qr_picker_step(-1);
			} else {
				k_work_reschedule(&feed_defer_work,
						  K_MSEC(FEED_DOUBLE_MS));
			}
			break;
		}
		if (!get_state()->chat_open) {
			if (k_work_delayable_is_pending(&feed_defer_work)) {
				k_work_cancel_delayable(&feed_defer_work);
				chat_list_prev();
			} else {
				k_work_reschedule(&feed_defer_work,
						  K_MSEC(FEED_DOUBLE_MS));
			}
			break;
		}
		if (k_work_delayable_is_pending(&feed_defer_work)) {
			k_work_cancel_delayable(&feed_defer_work);
			chat_close();
		} else {
			k_work_reschedule(&feed_defer_work,
					  K_MSEC(FEED_DOUBLE_MS));
		}
		break;
#endif /* !ZEPHCORE_UI_SERVER */

#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_BUZZER:
		/* Cycle notification mode (same as the KEY_D tap action) */
		action_buzzer_toggle();
		break;
#endif /* !ZEPHCORE_UI_SERVER */

#if MC_DISPLAY_HAS_BACKLIGHT
	case UI_PAGE_BACKLIGHT:
		/* Toggle the backlight window on/off */
		action_backlight_toggle();
		break;
#endif

#if UI_WATCH
	case UI_PAGE_CLOCK:
#if UI_MENU_TAPS
		if (get_state()->clk_level > 0) {
			menu_tap(clock_settings_back);
			break;
		}
#endif
		clock_settings_enter();
		break;
#endif
#if UI_WATCH
	case UI_PAGE_STOPWATCH:
		/* One action button: the hold enters the page, then resets. */
		if (ENTER_FROM_HOLD && !get_state()->sw_focus) {
			get_state()->sw_focus = true;
		} else if (ENTER_FROM_HOLD) {
			stopwatch_reset();
		} else {
			stopwatch_toggle();
		}
		ui_request_render_now();
		break;
#endif
#if UI_STEPS
	case UI_PAGE_STEPS:
		mesh_setting_step(MESH_SETTING_STEPS);
		break;
#endif
#if UI_ALARMS
	case UI_PAGE_TIMER:
#if UI_MENU_TAPS
		if (get_state()->tmr_level > 0) {
			menu_tap(timer_page_back);
			break;
		}
#endif
		timer_page_enter();
		break;
#endif

	case UI_PAGE_LEDS:
		/* Toggle LED on/off */
		action_leds_toggle();
		break;

#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
	case UI_PAGE_BRIDGE:
		action_bridge_toggle();
		break;
#endif

#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_OFFGRID: {
		/* Double-press confirmation (CONFIRM_WINDOW_MS window) */
		struct ui_state *st_og = get_state();
		uint32_t now_og = k_uptime_get_32();

		if (st_og->offgrid_confirm_time != 0 &&
			(now_og - st_og->offgrid_confirm_time) <= CONFIG_ZEPHCORE_UI_CONFIRM_WINDOW_MS) {
			/* Confirmed — toggle offgrid mode */
			bool new_state = !st_og->offgrid_enabled;
			st_og->offgrid_enabled = new_state;
			st_og->offgrid_confirm_time = 0;
			mesh_set_offgrid_mode(new_state);
			LOG_INF("offgrid mode %s (button)", new_state ? "on" : "off");
		} else if (st_og->offgrid_enabled || mesh_offgrid_available()) {
			/* First press — enter confirmation state */
			st_og->offgrid_confirm_time = now_og;
		}
		schedule_render();
		break;
	}
#endif

	case UI_PAGE_DFU: {
		/* Double-press confirmation (CONFIRM_WINDOW_MS window) */
		struct ui_state *st_dfu = get_state();
		uint32_t now_dfu = k_uptime_get_32();

		/* Without USB the page only says so; a press does nothing. */
		if (ui_pages_dfu_needs_usb()) {
			st_dfu->dfu_confirm_time = 0;
			schedule_render();
			break;
		}
		if (st_dfu->dfu_confirm_time != 0 &&
			(now_dfu - st_dfu->dfu_confirm_time) <= CONFIG_ZEPHCORE_UI_CONFIRM_WINDOW_MS) {
			/* Confirmed — enter the DFU bootloader. */
			action_enter_dfu();
		} else {
			/* First press — enter confirmation state */
			st_dfu->dfu_confirm_time = now_dfu;
			schedule_render();
		}
		break;
	}

#if UI_UPDATE_OTA
	case UI_PAGE_OTA: {
		/* Double press, as DFU; BLE needs no USB. */
		struct ui_state *st_ota = get_state();
		uint32_t now_ota = k_uptime_get_32();

		if (st_ota->ota_confirm_time != 0 &&
			(now_ota - st_ota->ota_confirm_time) <= CONFIG_ZEPHCORE_UI_CONFIRM_WINDOW_MS) {
			st_ota->ota_confirm_time = 0;
			action_enter_ota();
		} else {
			st_ota->ota_confirm_time = now_ota;
			schedule_render();
		}
		break;
	}
#endif

	case UI_PAGE_SHUTDOWN: {
		/* Double-press confirmation (CONFIRM_WINDOW_MS window) */
		struct ui_state *st = get_state();
		uint32_t now = k_uptime_get_32();

		if (st->shutdown_confirm_time != 0 &&
			(now - st->shutdown_confirm_time) <= CONFIG_ZEPHCORE_UI_CONFIRM_WINDOW_MS) {
			/* Confirmed — shut down */
			ui_shutdown();
		} else {
			/* First press — enter confirmation state */
			st->shutdown_confirm_time = now;
			schedule_render();
		}
		break;
	}

	default:
		/* Other pages: no action on ENTER */
		break;
	}
#endif
}

static void action_flood_advert(unsigned int feedback_beeps)
{
	LOG_INF("flood advert requested");
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
	buzzer_play(feedback_beeps == 1 ? MELODY_BEEP_1 :
		    feedback_beeps == 5 ? MELODY_BEEP_5 : MELODY_BEEP_2);
#endif
	mesh_send_flood_advert();
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	ui_pages_advert_sent(true);
#endif
	schedule_render();
}

#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
static void action_sos(void)
{
	if (mesh_sos_cancel_if_active()) {
		LOG_INF("SOS cancellation requested");
		schedule_render();
		return;
	}
	if (ENTER_FROM_HOLD) {
		/* One action button: SOS sends from the first page only. */
		return;
	}

	LOG_INF("SOS requested");
	mesh_send_sos();
	schedule_render();
}
#endif

#ifndef ZEPHCORE_UI_SERVER
/* Cycles sound -> vibrate -> silent -> sound. Boards with no motor skip the
 * middle step, so they keep the plain on/off toggle they always had. */
/* Apply, confirm and save a notification mode. */
static void action_buzzer_set(uint8_t mode)
{
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
	if (zephcore_buzzer_mode_audible(mode)) {
		/* Enable first, then play the ascending confirmation */
		zephcore_buzzer_set_mode(mode, false);
		buzzer_play_toggle(BUZZER_SOUND, true);
	} else {
		/* Play the descending confirmation while still audible — the
		 * deferred mute lets it finish before sounds are suppressed. */
		buzzer_play_toggle(BUZZER_SOUND, false);
		zephcore_buzzer_set_mode(mode, true);
	}

	/* Persist across reboots */
	mesh_set_buzzer_mode(mode);
	get_state()->buzzer_mode = mode;
	LOG_INF("buzzer mode=%u", mode);
#if defined(CONFIG_BOARD_T1000_E)
	ui_led_confirm_state(mode != ZEPHCORE_BUZZER_OFF);
#endif
#else
	ARG_UNUSED(mode);
#endif
	schedule_render();
}

static void action_buzzer_toggle(void)
{
	action_buzzer_set(zephcore_buzzer_next_mode(get_state()->buzzer_mode));
}
#endif /* !ZEPHCORE_UI_SERVER */

static void action_leds_toggle(void)
{
	struct ui_state *s = get_state();
	bool new_disabled = !s->leds_disabled;

	if (mesh_charge_wait_active()) {
		LOG_INF("LEDs toggle ignored: chargewait active");
		return;
	}

	ui_set_leds_disabled(new_disabled);
	mesh_set_leds_disabled(new_disabled);
#if defined(CONFIG_BOARD_T1000_E)
	ui_led_confirm_state(!new_disabled);
#endif
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
	buzzer_play_toggle(BUZZER_LEDS, !new_disabled);
#endif
	LOG_INF("LEDs %s (user toggle)", new_disabled ? "disabled" : "enabled");
	schedule_render();
}

#if MC_DISPLAY_HAS_BACKLIGHT
static void action_backlight_toggle(void)
{
	/* The mesh thread owns the prefs; it brings back the window the
	 * user last chose when switching on. */
	mesh_bl_timeout_toggle();
	schedule_render();
}
#endif

#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
static void action_bridge_toggle(void)
{
	mesh_set_bridge_enabled(!get_state()->bridge_enabled);
}
#endif

static void action_gps_toggle(void)
{
	if (!gps_is_available()) {
		LOG_WRN("GPS toggle ignored — no GPS hardware");
		return;
	}
	if (mesh_charge_wait_active()) {
		LOG_INF("GPS toggle ignored: chargewait active");
		return;
	}

	bool now_enabled = !gps_is_enabled();

	LOG_INF("GPS toggle → %s", now_enabled ? "on" : "off");
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
	buzzer_play_toggle(BUZZER_GPS, now_enabled);
#endif
	/* Use persistent wrapper — same path as BLE CMD_SET_CUSTOM_VAR "gps" */
	mesh_gps_set_enabled(now_enabled);
#if defined(CONFIG_BOARD_T1000_E)
	ui_led_confirm_state(now_enabled);
#endif
}

#ifndef ZEPHCORE_UI_SERVER
#ifdef CONFIG_ZEPHCORE_COMPANION_WIFI
static void action_wifi_toggle(void)
{
	bool enabled = !get_state()->wifi_enabled;

	LOG_INF("WiFi toggle -> %s; rebooting", enabled ? "on" : "off");
	mesh_wifi_set_enabled_and_restart(enabled);
}
#endif
#endif /* !ZEPHCORE_UI_SERVER */


#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && defined(CONFIG_ZEPHCORE_CLI_DFU)
/* The light key held LIGHT_HOLD_DFU_MS on external power: the firmware-update
 * bootloader, as `start dfu`. On battery the hold does nothing more. The
 * delay is the long press of the M3 and T1000-E power key. */
#define LIGHT_HOLD_DFU_MS 1000U
static struct k_work_delayable light_hold_work;

static void light_hold_handler(struct k_work *work)
{
	ARG_UNUSED(work);
#if UI_ALARM_CLOCK
	/* Pressed before the alarm began to ring. */
	if (alarm_ringing() >= 0) {
		return;
	}
#endif
	if (ui_external_power_present()) {
		LOG_INF("light key held on external power: DFU");
		zephcore_reboot_to_bootloader();
	}
}
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
#ifndef ZEPHCORE_UI_SERVER
static void action_ble_toggle(void)
{
	struct ui_state *s = get_state();
	bool now_enabled = !s->ble_enabled;

	LOG_INF("BLE toggle → %s", now_enabled ? "on" : "off");
	s->ble_enabled = now_enabled;
	mesh_ble_set_enabled(now_enabled);
	schedule_render();
}
#endif /* !ZEPHCORE_UI_SERVER */

#if UI_UPDATE_OTA
static void action_enter_ota(void)
{
	LOG_INF("update action: BLE OTA");
	mesh_reboot_to_ota_dfu();
}
#endif

static void action_enter_dfu(void)
{
	LOG_INF("update action: %s", UI_DFU_ACTION_LABEL);

	if (IS_ENABLED(CONFIG_ZEPHCORE_BLE_OTA)) {
		/* ESP32: open the BLE OTA window; the node keeps running.
		 * Deferred to the mesh thread (see mesh_ble_ota_open()) --
		 * the render loop already polls mesh_ble_ota_remaining_s()
		 * every tick, so the screen catches up on its own. */
		mesh_ble_ota_open();
		get_state()->dfu_confirm_time = 0;
		schedule_render();
		return;
	}


#if UI_UPDATE_DFU
	mesh_reboot_to_dfu();
#endif
}
#endif /* CONFIG_ZEPHCORE_UI_DISPLAY */

void ui_shutdown(void)
{
#ifdef CONFIG_POWEROFF
	LOG_INF("deep sleep: shutting down...");

	/* Shutdown melody — blocking wait is fine on this terminal path. */
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
	buzzer_play_with(MELODY_SHUTDOWN, HAPTIC_LONG_DOUBLE);
	while (buzzer_is_playing() || haptic_is_playing()) {
		k_sleep(K_MSEC(50));
	}
	buzzer_stop();

	if (buzzer_is_quiet()) {
		ui_led_flash_shutdown();
	}
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	mc_display_on();
	mc_display_clear();
	const char *power_off = "ВЫКЛЮЧЕНО";
	uint8_t fw = mc_display_font_width();
	uint8_t fh = mc_display_font_height();
	int x = (fw && mc_display_width())
		? ((int)mc_display_width() - mc_display_text_cols(power_off) * fw) / 2 : 0;
	int y = (fh && mc_display_height())
		? ((int)mc_display_height() - fh) / 2 : 0;
	mc_display_text(x < 0 ? 0 : x, y < 0 ? 0 : y, power_off, false);
	mc_display_finalize();
	if (!mc_display_is_epd()) {
		k_sleep(K_MSEC(1000));
	}
#endif

	if (ui_request_manual_shutdown()) {
		return;
	}

	/* The one power-off path (adapters/board/zephyr_poweroff.c), shared
	 * with the joystick UI and the CLI. */
	zephcore_shutdown_reason_save(ZC_SHUTDOWN_USER);
	zephcore_power_off();
#else
	LOG_WRN("deep sleep: CONFIG_POWEROFF not enabled");
#endif
}

/* ========== Input Event Handler ========== */

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
/* Set when a button press woke the display; the action code that press
 * resolves to (emitted later by the longpress / multi-tap filters) is then
 * swallowed. Armed only when the wake press was a raw code with an action
 * code still to come. */
static bool display_woken_pending;
#endif

#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) || UI_ALARM_CLOCK
static bool is_ui_action_code(uint16_t code)
{
	switch (code) {
	case INPUT_KEY_1:
	case INPUT_KEY_B:
	case INPUT_KEY_D:
	case INPUT_KEY_C:
	case INPUT_KEY_E:
	case INPUT_KEY_H:
	case INPUT_KEY_POWER:
	case INPUT_KEY_F:
	case INPUT_KEY_RIGHT:
	case INPUT_KEY_LEFT:
	case INPUT_KEY_ENTER:
	case INPUT_KEY_UP:
	case INPUT_KEY_DOWN:
		return true;
	default:
		return false;
	}
}
#endif

#if defined(CONFIG_ZEPHCORE_UI_DISPLAY)
/* A rotary encoder detent (INPUT_REL_WHEEL, +1 clockwise). It wakes the
 * display and the clock face as a press does; then it flips the pages, or,
 * once ENTER has entered the feed's list, walks it (conversations, the open
 * chat's pages, the quick replies; the turn that pages forward walks up). */
static void ui_wheel(int dir)
{
	if (splash_active) {
		return;
	}
#if defined(CONFIG_ZEPHCORE_EASTER_EGG_DOOM) && !defined(ZEPHCORE_UI_SERVER)
	if (doom_game_is_running()) {
		return;
	}
#endif
#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
	if (get_state()->clock_face) {
		if (mc_display_is_on()) {
			clock_face_leave();
			mc_display_reset_auto_off();
		} else {
			mc_display_on();
		}
		schedule_render();
		return;
	}
	clock_face_arm();
#endif
	if (!mc_display_is_on()) {
		mc_display_on();
		schedule_render();
		return;
	}
	mc_display_reset_auto_off();

#ifndef ZEPHCORE_UI_SERVER
#if UI_WATCH
	if (ui_pages_current() == UI_PAGE_CLOCK && get_state()->clk_level > 0) {
		clock_settings_step(-dir);
		return;
	}
#endif
#if UI_ALARMS
	if (ui_pages_current() == UI_PAGE_TIMER && get_state()->tmr_level > 0) {
		timer_page_step(-dir);
		return;
	}
#endif
#if UI_HAS_WHEEL && !defined(ZEPHCORE_UI_SERVER)
	if (ui_pages_current() == UI_PAGE_GPS_HOME && get_state()->nav_focus) {
		mesh_wp_step(dir);
		return;
	}
#endif
	if (ui_pages_current() == UI_PAGE_PUBLIC && get_state()->feed_focus) {
		struct ui_state *s = get_state();

		dir = -dir;
		if (s->qr_open) {
			qr_picker_step(dir);
		} else if (s->chat_open) {
			if (dir > 0) {
				feed_page_next();
			} else {
				feed_page_prev();
			}
		} else if (dir > 0) {
			chat_list_next();
		} else {
			chat_list_prev();
		}
		return;
	}
#endif
	if (dir > 0) {
		action_page_next();
	} else {
		action_page_prev();
	}
}
#endif /* CONFIG_ZEPHCORE_UI_DISPLAY */

#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
/* 2 taps of the one action button, whichever code the board gives them
 * (KEY_LEFT, or KEY_B where 2 taps otherwise toggle the LEDs). On the
 * entered NAV page: out of it. On the entered feed: step the picker rows back
 * up — "Отмена" is the way out of those — else one level up (conversation,
 * out of the list). False anywhere else, so the page flips back. */
static bool one_button_double_tap(void)
{
	if (!ENTER_FROM_HOLD) {
		return false;
	}
	if (ui_pages_current() == UI_PAGE_GPS_HOME) {
		/* The entered NAV page: out of it. */
		if (!get_state()->nav_focus) {
			return false;
		}
		get_state()->home_save_confirm = 0;
		get_state()->nav_focus = false;
		ui_request_render_now();
		return true;
	}
#if UI_WATCH
	/* The entered CLOCK page: a level up; the entered STOPWATCH page:
	 * out of it. */
	if (ui_pages_current() == UI_PAGE_CLOCK && get_state()->clk_level > 0) {
		clock_settings_back();
		return true;
	}
	if (ui_pages_current() == UI_PAGE_STOPWATCH && get_state()->sw_focus) {
		get_state()->sw_focus = false;
		ui_request_render_now();
		return true;
	}
#endif
	if (ui_pages_current() != UI_PAGE_PUBLIC || !get_state()->feed_focus) {
		return false;
	}
	if (get_state()->qr_open) {
		qr_picker_step(-1);
	} else {
#if UI_FEED_FOCUS
		feed_back();
#endif
	}
	return true;
}
#endif

#if UI_ALARM_CLOCK
/* A ringing alarm: a key held this long stops it. */
#define ALARM_HOLD_MS 1500

static void alarm_hold_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	alarm_stop();
}

static K_WORK_DELAYABLE_DEFINE(alarm_hold_work, alarm_hold_handler);

/* Set by a raw key press taken for a ringing alarm: the action code the
 * longpress / multi-tap filters make of it later is swallowed too, so the
 * press does not also send an advert or arm an SOS. */
static bool alarm_action_pending;

/* Takes the user's keys while an alarm rings: a press snoozes it, one held
 * ALARM_HOLD_MS stops it. The light key (E) only snoozes. On a two-key
 * watch only ENTER acts; the page key is taken and does nothing. The status
 * inputs on the bus (GPS switch, charger) pass. */
static bool alarm_input(const struct input_event *evt)
{
	if (evt->type != INPUT_EV_KEY) {
		return alarm_ringing() >= 0;
	}
	bool action = is_ui_action_code(evt->code);

	/* The update key is a hold too: it must not reach DFU from an alarm. */
	if (evt->code == INPUT_KEY_U) {
		return alarm_ringing() >= 0;
	}
#if UI_MENU_TAPS
	if (evt->code == INPUT_KEY_0 && alarm_ringing() >= 0) {
		if (evt->value) {
			alarm_action_pending = true;
		}
		return true;
	}
	/* ENTER has its own key here, never a filter's delayed code. */
	const bool delayed = action && evt->code != INPUT_KEY_ENTER;
	if (!evt->value && evt->code != INPUT_KEY_ENTER) {
		return false;
	}
#else
	const bool delayed = action;
#endif

	if (!action && evt->code != INPUT_KEY_0 && evt->code != INPUT_KEY_A &&
	    evt->code != INPUT_KEY_L) {
		return false;
	}
	if (evt->value) {
		if (delayed && alarm_action_pending) {
			alarm_action_pending = false;
			return true;
		}
		if (alarm_ringing() < 0) {
			return false;
		}
		if (evt->code == INPUT_KEY_L) {
			alarm_snooze();
		} else {
			if (!action) {
				alarm_action_pending = true;
			}
			k_work_schedule(&alarm_hold_work, K_MSEC(ALARM_HOLD_MS));
		}
		return true;
	}
	if (!k_work_delayable_is_pending(&alarm_hold_work)) {
		/* Released after the hold stopped it, or not ours. */
		return false;
	}
	k_work_cancel_delayable(&alarm_hold_work);
	alarm_snooze();
	return true;
}
#endif

static void ui_input_cb(struct input_event *evt, void *user_data)
{
	ARG_UNUSED(user_data);

	/* The charger's lines are no presses. */
	if (evt->type == INPUT_EV_KEY && evt->code >= INPUT_KEY_F22 && evt->code <= INPUT_KEY_F24) {
#ifdef CONFIG_ZEPHCORE_UI_VOICE_CLOCK
		mesh_charger_changed();
#endif
		return;
	}
#ifdef CONFIG_ZEPHCORE_UI_TUNE
	if (evt->type == INPUT_EV_KEY && buzzer_tune_input(evt->code, evt->value != 0)) {
		return;
	}
#endif

#ifdef CONFIG_ZEPHCORE_UI_VOICE_CLOCK
	if (evt->type == INPUT_EV_KEY && evt->code == INPUT_KEY_0 && evt->value) {
		buzzer_stop_voice();
	}
#endif
#if UI_ALARM_CLOCK
	if (alarm_input(evt)) {
		return;
	}
#endif
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY)
	if (evt->type == INPUT_EV_REL && evt->code == INPUT_REL_WHEEL) {
		if (evt->value != 0) {
			int dir = evt->value > 0 ? 1 : -1;

			ui_wheel(zephcore_input_is_flipped() ? -dir : dir);
		}
		return;
	}
#endif
	if (evt->type != INPUT_EV_KEY) {
		return;
	}

	/* Joystick axis flip for upside-down mounts.  Mapped into a local rather
	 * than written back into the event: the input event is shared with every
	 * other INPUT_CALLBACK_DEFINE consumer on the bus, and this remap is a
	 * UI-layer convention, not a hardware fact.  Non-directional codes pass
	 * through untouched, so the tap-code and longpress paths are unaffected. */
	const uint16_t code = zephcore_input_map_code(evt->code);

#if defined(ZEPHCORE_COMPANION)
	/* ZEPHCORE: one press acknowledges a pending fall alarm. */
	if (evt->value) {
		mesh_fall_alarm_acknowledge();
	}
#endif

#if defined(CONFIG_ZEPHCORE_EASTER_EGG_DOOM) && !defined(ZEPHCORE_UI_SERVER)
	/* When Doom is running, intercept ALL input (presses AND releases) */
	if (doom_game_is_running()) {
		/* Double-click ENTER to exit: detect two presses within 500ms */
		if (code == INPUT_KEY_ENTER && evt->value) {
			static uint32_t doom_last_enter;
			uint32_t now = k_uptime_get_32();

			if (doom_last_enter != 0 &&
				(now - doom_last_enter) <= 500) {
				/* Double-click — exit Doom */
				doom_last_enter = 0;
				doom_game_stop();
				schedule_render();
				return;
			}
			doom_last_enter = now;
		}

		/* Forward all key events (press + release) to Doom */
		doom_game_input(code, evt->value);
		return;
	}
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	/* The light key (KEY_L): a press lights the display and its backlight
	 * for the auto-off interval and does nothing else; the clock face
	 * stays up, and there a press while lit puts the light out. On an encoder board's entered feed or CLOCK page it steps
	 * back; charging with the display off, it steps the charge light
	 * setting. Held on external power it enters DFU (light_hold_handler). */
	if (code == INPUT_KEY_L) {
#ifdef CONFIG_ZEPHCORE_CLI_DFU
		if (evt->value) {
			k_work_reschedule(&light_hold_work, K_MSEC(LIGHT_HOLD_DFU_MS));
		} else {
			k_work_cancel_delayable(&light_hold_work);
		}
#endif
#if defined(CONFIG_ZEPHCORE_UI_CHARGE_BREATH) && !defined(ZEPHCORE_UI_SERVER)
		/* Charging, display off: it steps the charge light setting. */
		if (evt->value && !mc_display_is_on() && mc_display_charge_light_active()) {
			mesh_charge_light_step();
			return;
		}
#endif
#if UI_HAS_WHEEL && !defined(ZEPHCORE_UI_SERVER)
		/* On the entered NAV page it is the way out. */
		if (evt->value && mc_display_is_on() &&
		    ui_pages_current() == UI_PAGE_GPS_HOME && get_state()->nav_focus &&
		    !get_state()->clock_face) {
			mc_display_reset_auto_off();
#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
			clock_face_arm();
#endif
			get_state()->home_save_confirm = 0;
			get_state()->nav_focus = false;
			ui_request_render_now();
			return;
		}
#endif
#if UI_WATCH
		/* On the entered CLOCK page it is the way back. */
		if (evt->value && mc_display_is_on() &&
		    ui_pages_current() == UI_PAGE_CLOCK && get_state()->clk_level > 0 &&
		    !get_state()->clock_face) {
			mc_display_reset_auto_off();
			clock_face_arm();
			clock_settings_back();
			return;
		}
#endif
#if UI_WATCH
		/* On the STOPWATCH page it resets the stopwatch. */
		if (evt->value && mc_display_is_on() &&
		    ui_pages_current() == UI_PAGE_STOPWATCH && !get_state()->clock_face) {
			mc_display_reset_auto_off();
			clock_face_arm();
			stopwatch_reset();
			ui_request_render_now();
			return;
		}
#endif
#if UI_ALARMS
		/* On the entered TIMER page it is the way back to the page. */
		if (evt->value && mc_display_is_on() &&
		    ui_pages_current() == UI_PAGE_TIMER && get_state()->tmr_level > 0 &&
		    !get_state()->clock_face) {
			mc_display_reset_auto_off();
			clock_face_arm();
			timer_page_back();
			return;
		}
#endif
#if UI_HAS_WHEEL && !defined(ZEPHCORE_UI_SERVER)
		/* On the entered feed it is the way back, level by level. */
		if (evt->value && mc_display_is_on() &&
		    ui_pages_current() == UI_PAGE_PUBLIC && get_state()->feed_focus &&
		    !get_state()->clock_face) {
			mc_display_reset_auto_off();
#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
			clock_face_arm();
#endif
			feed_back();
			return;
		}
#endif
		if (evt->value) {
#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
			if (!get_state()->clock_face) {
				clock_face_arm();
			} else if (clock_face_light_out()) {
				return;
			}
#endif
			mc_display_on();
			schedule_render();
		}
		return;
	}
#endif

#if defined(CONFIG_ZEPHCORE_CLI_DFU)
	/* KEY_U, a board's long-press code for the update key: on external
	 * power the firmware-update bootloader, as `start dfu`; on battery
	 * nothing. */
	if (code == INPUT_KEY_U) {
		if (evt->value && ui_external_power_present()) {
			LOG_INF("update key held on external power: DFU");
			zephcore_reboot_to_bootloader();
		}
		return;
	}
#endif

	/* GPS hardware switch (toggle switch, not momentary button).
	 * Needs both press (ON) and release (OFF) events,
	 * so handle before the release-event filter below. */
	if (code == INPUT_KEY_G) {
		bool gps_on = (evt->value != 0);
		LOG_INF("GPS switch → %s", gps_on ? "on" : "off");
		ui_set_gps_switch(true, gps_on);
		if (gps_is_available()) {
			mesh_gps_set_enabled(gps_on);
#if defined(CONFIG_BOARD_T1000_E)
			ui_led_confirm_state(gps_on);
#endif
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
			buzzer_play_toggle(BUZZER_GPS, gps_on);
#endif
		}
		return;
	}

	/* Only handle key press events (value=1), not releases (value=0) */
	if (!evt->value) {
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
		/* ZEPHCORE: GPS HOME measures the press — short toggles
		 * navigation, a hold of HOME_HOLD_MS arms the save confirm.
		 * The first page reuses the measure for the SOS launch: the
		 * hold arms (home_hold_handler), the short press sends. */
		if (code == INPUT_KEY_ENTER && home_press_active &&
		    (ui_pages_current() == UI_PAGE_GPS_HOME ||
		     ui_pages_current() == UI_PAGE_GEO ||
		     ui_pages_current() == UI_PAGE_PUBLIC ||
		     ui_pages_current() == UI_PAGE_MESSAGES ||
		     enter_measured_page())) {
			home_press_active = false;
			if (!k_work_delayable_is_pending(&home_hold_work)) {
				/* Hold already fired; the release ends it. */
				return;
			}
			k_work_cancel_delayable(&home_hold_work);
			if (ui_pages_current() == UI_PAGE_MESSAGES) {
				/* The short press of the SOS pair: arm. */
				sos_arm_launch();
			} else if (ui_pages_current() == UI_PAGE_PUBLIC ||
				   ui_pages_current() == UI_PAGE_GEO ||
				   enter_measured_page()) {
				/* Short press walks the list, the chat or a
				 * menu, or turns geo on/off; the hold is the
				 * other act. */
				action_page_enter();
			} else {
				action_home_key_short();
			}
		}
		if (code == INPUT_KEY_ENTER && enter_captured) {
			enter_captured = false;
			uint32_t held = k_uptime_get_32() - enter_press_at;
			if (held < HOME_HOLD_MS && !mesh_sos_cancel_if_active()) {
				action_page_enter();
			}
		}
#endif
		return;
	}

#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
	/* On the clock face a press with the display off only lights it; a
	 * press while it is lit takes the face down. On a two-button board
	 * ENTER is the light key there and the page key takes the face down,
	 * lit or not. Each is consumed like a wake, the action code it resolves
	 * to included. Every other press restarts the face's wait. */
	if (get_state()->clock_face) {
		const bool two_keys = UI_MENU_TAPS && MC_DISPLAY_HAS_BACKLIGHT;

		if (display_woken_pending && is_ui_action_code(code)) {
			display_woken_pending = false;
			return;
		}
		if (two_keys && code == INPUT_KEY_ENTER) {
			if (!clock_face_light_out()) {
				mc_display_on();
				schedule_render();
			}
			return;
		}
		if (two_keys || mc_display_is_on()) {
			clock_face_leave();
		}
		mc_display_on();
		display_woken_pending = !is_ui_action_code(code);
		schedule_render();
		return;
	}
	clock_face_arm();
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	/* Display off: wake it and consume the event. Arm display_woken_pending only
	 * if the consumed code is a raw one, whose action code arrives later. */
	if (!mc_display_is_on()) {
		mc_display_on();
		display_woken_pending = !is_ui_action_code(code);
		schedule_render();
		return;
	}

	/* Reset auto-off timer on any button press */
	mc_display_reset_auto_off();
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	/* Dismiss splash screen on any button press */
	if (splash_active) {
		k_work_cancel_delayable(&splash_work);
		splash_active = false;
		mc_display_epd_full_reset();

#ifdef ZEPHCORE_UI_SERVER
		ui_pages_set(UI_PAGE_STATUS);
#else
		ui_pages_set(UI_PAGE_MESSAGES);
#endif
#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
		clock_face_arm();
#endif
		schedule_render();
		return;
	}
#endif

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	/* This is the action the wake-up press resolved to — swallow it so the
	 * press only woke the display, on whatever page it was showing. */
	if (display_woken_pending && is_ui_action_code(code)) {
		display_woken_pending = false;
		return;
	}
#endif

	/* Map input key codes to UI actions. Which gesture produces which code is
	 * the board's business (tap-codes note at the top of this file). Raw KEY_A
	 * is not handled here: it feeds the multi-tap filter. */
	switch (code) {
	/* ===== Multi-tap outputs ===== */
	case INPUT_KEY_1: {
#if !IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
#if defined(ZEPHCORE_HEADLESS_ADVERT_GESTURE)
#ifndef ZEPHCORE_UI_SERVER
		if (mesh_sos_cancel_if_active()) {
			headless_single_action_cancel();
			break;
		}
#endif
		uint32_t deadline = k_uptime_get_32() + HEADLESS_GESTURE_ARM_WINDOW_MS;
		atomic_set(&headless_sos_deadline, deadline ? deadline : 1);
		k_work_reschedule(&headless_single_action_work,
			K_MSEC(HEADLESS_GESTURE_ARM_WINDOW_MS));
#ifdef CONFIG_ZEPHCORE_UI_VOICE_CLOCK
		if (buzzer_voice_on() &&
		    !IS_ENABLED(CONFIG_ZEPHCORE_HEADLESS_SINGLE_TAP_TRACKING)) {
			mesh_say_time();
		}
#endif
#elif !defined(ZEPHCORE_UI_SERVER)
		headless_sos_armed_until = k_uptime_get_32() + HEADLESS_GESTURE_ARM_WINDOW_MS;
#endif
#else
		/* One action button: inside a conversation the single tap
		 * reads on — the next page of its messages — and on the
		 * picker it steps the rows.  Everywhere else it is the
		 * window; on two-button boards KEY_1 comes from the page
		 * key and stays a window flip. */
#if UI_WATCH
		/* On the entered CLOCK page it steps the rows. */
		if (ENTER_FROM_HOLD && ui_pages_current() == UI_PAGE_CLOCK &&
		    get_state()->clk_level > 0) {
			clock_settings_step(1);
			break;
		}
		/* On the entered STOPWATCH page it starts or pauses. */
		if (ENTER_FROM_HOLD && ui_pages_current() == UI_PAGE_STOPWATCH &&
		    get_state()->sw_focus) {
			stopwatch_toggle();
			ui_request_render_now();
			break;
		}
#endif
#ifndef ZEPHCORE_UI_SERVER
		/* On the entered NAV page it walks the points. */
		if (ENTER_FROM_HOLD && ui_pages_current() == UI_PAGE_GPS_HOME &&
		    get_state()->nav_focus) {
			mesh_wp_cycle();
			break;
		}
		if (ENTER_FROM_HOLD && ui_pages_current() == UI_PAGE_PUBLIC &&
		    get_state()->feed_focus) {
			if (get_state()->qr_open) {
				qr_picker_step(1);
			} else if (get_state()->chat_open) {
				feed_page_next();
			} else {
				chat_list_next();
			}
			break;
		}
#endif /* !ZEPHCORE_UI_SERVER */
		action_page_next();
#endif
		break;
	}

	case INPUT_KEY_B:
		/* Toggle LED heartbeat (2 taps stock, 3 on a one-button screen) */
		action_leds_toggle();
		break;

#ifndef ZEPHCORE_UI_SERVER
	case INPUT_KEY_D:
		/* Cycle notification mode; no-op where UI_BUZZER=n */
		action_buzzer_toggle();
		break;
#endif /* !ZEPHCORE_UI_SERVER */

	case INPUT_KEY_C:
		/* Toggle GPS */
		action_gps_toggle();
		break;

	case INPUT_KEY_E:
		action_flood_advert(5);
		break;

	case INPUT_KEY_H:
#if !IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
#ifdef CONFIG_ZEPHCORE_UI_VOICE_CLOCK
		if (IS_ENABLED(CONFIG_ZEPHCORE_HEADLESS_SINGLE_TAP_TRACKING) &&
		    buzzer_voice_on()) {
			mesh_say_time();
			break;
		}
#endif
		if (IS_ENABLED(CONFIG_ZEPHCORE_HEADLESS_SINGLE_TAP_TRACKING)) {
			action_flood_advert(2);
		} else {
			mesh_tracking_toggle();
		}
#endif
		break;

	/* ===== Longpress output ===== */
	case INPUT_KEY_POWER:
	case INPUT_KEY_F:
#if !IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
#if defined(ZEPHCORE_HEADLESS_ADVERT_GESTURE)
		if (headless_single_action_claim_sos()) {
			mesh_send_sos();
			break;
		}
#else
		if (headless_sos_armed_until != 0 &&
		    (int32_t)(headless_sos_armed_until - k_uptime_get_32()) >= 0) {
			headless_sos_armed_until = 0;
			mesh_send_sos();
			break;
		}
#endif
#endif
#if defined(CONFIG_ZEPHCORE_CLI_DFU)
		if (ui_external_power_present()) {
			zephcore_reboot_to_bootloader();
			break;
		}
#endif
		ui_shutdown();
		break;

	/* ===== Joystick (Wio Tracker) ===== */
	case INPUT_KEY_RIGHT:
		action_page_next();
		break;

	case INPUT_KEY_LEFT:
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
#ifndef ZEPHCORE_UI_SERVER
		if (one_button_double_tap()) {
			break;
		}
#endif /* !ZEPHCORE_UI_SERVER */
#endif
		action_page_prev();
		break;

	case INPUT_KEY_ENTER:
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
		if (ui_pages_current() == UI_PAGE_GPS_HOME ||
		    ui_pages_current() == UI_PAGE_GEO) {
			/* The hold threshold fires while the key is still down. */
			home_press_active = true;
			k_work_reschedule(&home_hold_work, K_MSEC(HOME_HOLD_DELAY_MS));
			break;
		}
		if (ENTER_FROM_HOLD) {
			/* One action button: no tap-then-hold window to shadow the
			 * DFU/offgrid confirmations. SOS sends from the first
			 * page only — one hold arms, the next hold inside the
			 * confirm window sends. */
			if (companion_sos_cancel_available()) {
				enter_press_at = k_uptime_get_32();
				enter_captured = true;
				break;
			}
			if (ui_pages_current() == UI_PAGE_MESSAGES) {
				if ((int32_t)(k_uptime_get_32() - sos_confirm_until) < 0) {
					sos_confirm_until = 0;
					LOG_INF("SOS requested");
					mesh_send_sos();
				} else {
					sos_confirm_until = k_uptime_get_32() +
						CONFIG_ZEPHCORE_UI_CONFIRM_WINDOW_MS;
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_BUZZER)
					buzzer_play(MELODY_ACK);
#endif
				}
				break;
			}
			action_page_enter();
			break;
		}
		/* ZEPHCORE: the first page measures the action press too — a
		 * short press arms the SOS window, the hold inside it sends
		 * (home_hold_handler).  A running SOS owns the short press:
		 * that is the cancel. */
		if (ui_pages_current() == UI_PAGE_PUBLIC ||
		    ui_pages_current() == UI_PAGE_MESSAGES ||
		    enter_measured_page()) {
			if (companion_sos_cancel_available()) {
				enter_press_at = k_uptime_get_32();
				enter_captured = true;
				break;
			}
			home_press_active = true;
			k_work_reschedule(&home_hold_work, K_MSEC(HOME_HOLD_DELAY_MS));
			break;
		}
		if (companion_sos_cancel_available()) {
			enter_press_at = k_uptime_get_32();
			enter_captured = true;
			break;
		}
#endif
		action_page_enter();
		break;

	case INPUT_KEY_UP:
	case INPUT_KEY_DOWN:
		/* Joystick up/down - scroll within page (future) */
		break;

	default:
		break;
	}
}

/* Register input callback for ALL devices (no specific device filter) */
INPUT_CALLBACK_DEFINE(NULL, ui_input_cb, NULL);

/* ========== Public API ========== */

int ui_init(void)
{
	int ret;

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	k_work_init_delayable(&render_work, render_work_handler);
	k_work_init_delayable(&splash_work, splash_work_handler);
	k_work_init_delayable(&advert_defer_work, advert_defer_handler);
#ifndef ZEPHCORE_UI_SERVER
	k_work_init_delayable(&feed_defer_work, feed_defer_handler);
	k_work_init_delayable(&nav_refresh_work, nav_refresh_work_handler);
#endif
#endif
#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
	k_work_init_delayable(&clock_face_work, clock_face_work_handler);
#endif
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && defined(CONFIG_ZEPHCORE_CLI_DFU)
	k_work_init_delayable(&light_hold_work, light_hold_handler);
#endif
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
#ifndef ZEPHCORE_UI_SERVER
#if !ENTER_FROM_HOLD
	k_work_init_delayable(&home_defer_work, home_defer_handler);
#endif
	k_work_init_delayable(&home_hold_work, home_hold_handler);
#endif
#endif
#ifdef ZEPHCORE_HEADLESS_ADVERT_GESTURE
	k_work_init_delayable(&headless_single_action_work, headless_single_action_handler);
#endif
	gps_switch_read();

	/* Initialize buzzer (optional - may not be present) */
#ifdef CONFIG_ZEPHCORE_UI_TUNE
	ret = buzzer_init();
	if (ret == 0) {
		LOG_INF("buzzer ready");
	} else if (ret == -ENODEV) {
		LOG_INF("no buzzer hardware");
	} else {
		LOG_WRN("buzzer init failed: %d", ret);
	}
#endif

	/* Initialize display (optional - may not be present) */
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	ret = mc_display_init();
	if (ret == 0) {
		LOG_INF("display ready");

		/* Show splash screen */
		splash_active = true;
		ui_pages_render_splash();

		/* Start auto-off timer so display sleeps after timeout */
		mc_display_reset_auto_off();

		/* Schedule transition to home page */
		k_work_reschedule(&splash_work, K_MSEC(SPLASH_DURATION_MS));
	} else if (ret == -ENODEV) {
		LOG_INF("no display hardware");
	} else {
		LOG_WRN("display init failed: %d", ret);
	}
#endif

	ui_led_heartbeat_init();

	/* NOTE: startup chime is NOT played here. It's played from main()
	 * after loadPrefs() so we can respect the persisted buzzer_quiet setting.
	 * See ui_play_startup_chime(). */

	ui_initialized = true;
	LOG_INF("UI initialized");

	/* Suppress unused variable warning when both display and buzzer are disabled */
	ARG_UNUSED(ret);

	return 0;
}

/* One incoming message into its conversation.  The message body is written
 * before the ring indices move (ui_chat_push), so the renderer may read
 * from the UI task while this runs on the mesh thread. */
static void ui_feed_add(const char *chat_name, uint8_t kind, const char *text,
			uint32_t ts, bool own)
{
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
	struct ui_state *s = get_state();
	struct ui_chat *sel = NULL;
	bool in_feed = ui_pages_current() == UI_PAGE_PUBLIC && s->chat_open;
	struct ui_chat *c;

	if (in_feed) {
		sel = ui_chat_nth(&s->chats, s->chat_sel);
	}
	c = ui_chat_push(&s->chats, chat_name, kind, ts, text);
	if (c == NULL) {
		return;
	}
	/* The node's own message is not news to its reader: take back the
	 * unread bump ui_chat_push gives every message, and let the row
	 * wear the "Я" head with its outcome. */
	if (own) {
		ui_chat_set_own(c, ts);
		if (c->unread > 0) {
			c->unread--;
		}
	}
	if (c == sel) {
		/* It landed in the conversation on screen: it is being read,
		 * so it does not count as unread.  Jump to the newest — the
		 * ring is only a few messages deep, and a page being read
		 * can be evicted before any deferred redraw gets to it. */
		struct ui_feed_cursor zero = { 0, 0 };

		c->unread = 0;
		s->chat_view = zero;
		mc_display_on_for(5000);
		ui_request_render();
		return;
	}
	if (in_feed) {
		/* Another conversation while one is on screen: the feed is a
		 * filter.  Only the counter moves; the list shows it when the
		 * viewer walks back out. */
		return;
	}
	/* On the list every message is worth a look: light the panel and let
	 * the counter be seen.  Anywhere else the buzzer and LED carry it. */
	if (ui_pages_current() == UI_PAGE_PUBLIC && !s->chat_open) {
		mc_display_on_for(5000);
	}
	ui_request_render();
#else
	ARG_UNUSED(chat_name); (void)kind; (void)text; (void)ts; (void)own;
#endif
}

void ui_seed_chat(const char *name, uint8_t kind)
{
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
	if (name == NULL || name[0] == '\0') {
		return;
	}
	(void)ui_chat_ensure(&get_state()->chats, name, kind);
#else
	ARG_UNUSED(name); (void)kind;
#endif
}

void ui_forget_chat(const char *name)
{
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
	struct ui_state *s = get_state();
	int n;

	if (name == NULL || !ui_chat_remove(&s->chats, name)) {
		return;
	}
	/* The rows moved: leave the open conversation and keep the cursor
	 * on a row that is still there. */
	s->chat_open = false;
	n = ui_chat_list_len(&s->chats);
	if (s->chat_sel >= n) {
		s->chat_sel = (uint8_t)(n > 0 ? n - 1 : 0);
	}
	ui_request_render();
#else
	ARG_UNUSED(name);
#endif
}

void ui_notify_contact_msg(uint8_t path_len, const char *from_name,
			   const char *text, uint32_t ts, uint16_t msg_count,
			   uint8_t kind)
{
	ARG_UNUSED(path_len);
	ui_feed_add(from_name, kind, text, ts, false);
	ui_set_msg_count(msg_count);
	ui_notify(UI_EVENT_CONTACT_MSG);
}

void ui_notify_channel_msg(const char *channel_name, const char *text,
			   uint32_t ts, uint8_t path_len, uint16_t msg_count,
			   uint8_t kind)
{
	ARG_UNUSED(path_len);
	/* The mesh already prefixes the sender: sendGroupMessage(). */
	ui_feed_add(channel_name, kind, text, ts, false);
	ui_set_msg_count(msg_count);
	ui_notify(UI_EVENT_CHANNEL_MSG);
}

void ui_push_own_msg(const char *chat_name, bool is_group, const char *text,
		     uint32_t ts)
{
	/* A message the node itself just sent: the conversation view shows
	 * it like any other, but it is not news to its reader — no buzz,
	 * no queue count.  The conversation is open already, so the kind
	 * only fills in if the chat were somehow missing. */
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
	ui_feed_add(chat_name, is_group ? UI_CHAT_KIND_GROUP
					: UI_CHAT_KIND_DIRECT, text, ts, true);
#else
	ARG_UNUSED(chat_name); (void)is_group; (void)text; (void)ts;
#endif
}

void ui_own_msg_mark(const char *chat_name, uint32_t ts, uint8_t mark,
		     uint8_t heard)
{
#if defined(CONFIG_ZEPHCORE_UI_DISPLAY) && !defined(ZEPHCORE_UI_SERVER)
	struct ui_state *s = get_state();
	struct ui_chat *c = ui_chat_find(&s->chats, chat_name);

	if (c == NULL || !ui_chat_set_mark(c, ts, mark, heard)) {
		return;
	}
	ui_request_render_now();
#else
	ARG_UNUSED(chat_name); (void)ts; (void)mark; (void)heard;
#endif
}

#if !IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY)
bool ui_send_try_match_ack(uint32_t ack, uint8_t out_pubkey[6])
{
	/* No feed to stamp: a headless button board waits for no ACK. */
	ARG_UNUSED(ack); (void)out_pubkey;
	return false;
}
#endif

void ui_notify_packet_sent(void)
{
	/* Button UI has no per-packet tracking */
}

void ui_notify(enum ui_event event)
{
	if (!ui_initialized) {
		return;
	}

	bool is_msg_event = false;

	switch (event) {
	case UI_EVENT_CONTACT_MSG:
		is_msg_event = true;
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
		buzzer_play_msg(MELODY_MSG_CONTACT, !get_state()->app_connected);
#endif
		break;

	case UI_EVENT_CHANNEL_MSG:
		is_msg_event = true;
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
		buzzer_play_msg(MELODY_MSG_CHANNEL, !get_state()->app_connected);
#endif
		break;

	case UI_EVENT_ROOM_MSG:
		is_msg_event = true;
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
		buzzer_play_msg(MELODY_MSG_CHANNEL, !get_state()->app_connected);
#endif
		break;

	case UI_EVENT_ACK:
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
		buzzer_play(MELODY_ACK);
#endif
		break;

	case UI_EVENT_APP_CONNECTED:
		set_app_connected(true);
		break;

	case UI_EVENT_APP_DISCONNECTED:
		set_app_connected(false);
		break;

	default:
		break;
	}

	if (is_msg_event && !get_state()->app_connected) {
		ui_led_flash_msg();
#if IS_ENABLED(CONFIG_ZEPHCORE_UI_DISPLAY) && !IS_ENABLED(CONFIG_ZEPHCORE_UI_BUZZER)
		/* No buzzer to announce a message (e-paper T-Echo): flash the
		 * backlight twice so it is noticeable without a phone. */
		mc_display_backlight_blink(2);
#endif
	}

	/* Wake display on non-message notifications (app connect/disconnect etc).
	 * Message notifications use buzzer + LED flash instead of waking the display. */
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
#ifndef ZEPHCORE_UI_SERVER
	if (!is_msg_event) {
		mc_display_on();
		schedule_render();
	}
#endif
#endif
}

void ui_set_msg_count(uint16_t count)
{
	struct ui_state *s = get_state();

	if (s->msg_count == count) {
		return;
	}

	s->msg_count = count;

	if (!ui_initialized) {
		return;
	}

	/* Always render when the display is already on (user is looking). */
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (mc_display_is_on()) {
		schedule_render();
		return;
	}
#endif

	/* EPD is bistable and readable without backlight. If the user is parked
	 * on the messages page or the clock face, update the count silently via
	 * partial refresh without waking the backlight. Any other page: leave it
	 * for the next button press to avoid a pointless flash. */
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (mc_display_is_epd() &&
	    (ui_pages_current() == UI_PAGE_MESSAGES || s->clock_face)) {
		schedule_render();
	}
#endif
}

static void set_app_connected(bool connected)
{
	struct ui_state *s = get_state();

	s->app_connected = connected;

	if (ui_initialized) {
		schedule_render();
	}
}

void ui_set_radio_params(uint32_t freq_hz, uint8_t sf, uint16_t bw_khz_x10,
			 uint8_t cr, int8_t tx_power, int16_t noise_floor)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();
	bool changed = s->lora_freq_hz != freq_hz || s->lora_sf != sf ||
		       s->lora_bw_khz_x10 != bw_khz_x10 || s->lora_cr != cr ||
		       s->lora_tx_power != tx_power ||
		       s->lora_noise_floor != noise_floor;

	s->lora_freq_hz = freq_hz;
	s->lora_sf = sf;
	s->lora_bw_khz_x10 = bw_khz_x10;
	s->lora_cr = cr;
	s->lora_tx_power = tx_power;
	s->lora_noise_floor = noise_floor;

	if (changed) {
		schedule_render_auto();
	}
#else
	ARG_UNUSED(freq_hz);
	ARG_UNUSED(sf);
	ARG_UNUSED(bw_khz_x10);
	ARG_UNUSED(cr);
	ARG_UNUSED(tx_power);
	ARG_UNUSED(noise_floor);
#endif
}

void ui_set_radio_runtime(uint8_t sync_word,
			  uint16_t preamble_len, bool rx_duty_cycle,
			  bool radio_ready, bool in_rx, bool tx_active)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();
	bool changed = s->lora_sync_word != sync_word ||
		       s->lora_preamble_len != preamble_len ||
		       s->lora_rx_duty_cycle != rx_duty_cycle ||
		       s->lora_radio_ready != radio_ready ||
		       s->lora_in_rx != in_rx ||
		       s->lora_tx_active != tx_active;

	s->lora_sync_word = sync_word;
	s->lora_preamble_len = preamble_len;
	s->lora_rx_duty_cycle = rx_duty_cycle;
	s->lora_radio_ready = radio_ready;
	s->lora_in_rx = in_rx;
	s->lora_tx_active = tx_active;

	if (changed) {
		schedule_render_auto();
	}
#else
	ARG_UNUSED(sync_word);
	ARG_UNUSED(preamble_len);
	ARG_UNUSED(rx_duty_cycle);
	ARG_UNUSED(radio_ready);
	ARG_UNUSED(in_rx);
	ARG_UNUSED(tx_active);
#endif
}

void ui_set_radio_stats(uint32_t packets_rx, uint32_t packets_tx,
			uint32_t packets_err)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();
	bool activity_changed = packets_rx != s->lora_packets_rx ||
				packets_tx != s->lora_packets_tx;

	s->lora_packets_rx = packets_rx;
	s->lora_packets_tx = packets_tx;
	s->lora_packets_err = packets_err;

	if (ui_initialized && activity_changed && mc_display_has_color() &&
	    ui_pages_current() == UI_PAGE_TRAFFIC) {
		schedule_render();
	}
#else
	ARG_UNUSED(packets_rx);
	ARG_UNUSED(packets_tx);
	ARG_UNUSED(packets_err);
#endif
}

void ui_set_gps_data(bool has_fix, uint8_t sats,
			 int32_t lat_e7, int32_t lon_e7, int32_t alt_mm)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();

	s->gps_has_fix = has_fix;
	s->gps_satellites = sats;
	s->gps_lat_e7 = lat_e7;
	s->gps_lon_e7 = lon_e7;
	s->gps_alt_mm = alt_mm;
#else
	ARG_UNUSED(has_fix);
	ARG_UNUSED(sats);
	ARG_UNUSED(lat_e7);
	ARG_UNUSED(lon_e7);
	ARG_UNUSED(alt_mm);
#endif
}

void ui_set_battery(uint16_t mv, uint8_t pct)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();

	s->battery_mv = mv;
	s->battery_pct = pct;
#else
	ARG_UNUSED(mv);
	ARG_UNUSED(pct);
#endif
}

void ui_set_clock(uint32_t epoch)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();
	static enum time_sync_source last_src = TIME_SYNC_NONE;

	/* 1735689600 = 2025-01-01: the same "time is set" threshold the top-bar
	 * renderer uses. The clock only becomes visible once epoch crosses it. */
	bool was_valid = s->rtc_epoch > 1735689600;
	bool now_valid = epoch > 1735689600;

	s->rtc_epoch = epoch;

	/* Repaint the EPD (which only redraws on demand) when the visible top-bar
	 * clock/source-tag changes, so the user never has to change pages to see
	 * an update. Both transitions are picked up on the next housekeeping tick:
	 *   - clock first becomes valid  → boot RTC restore / first sync
	 *   - source tag changes         → L→A (app), →G (GPS fix), A→L (12h expiry)
	 * Steady state triggers nothing (epoch valid + source unchanged). */
	enum time_sync_source src = time_sync_get_source();
	bool source_changed = (src != last_src);
	last_src = src;

	if (now_valid && (!was_valid || source_changed)) {
		schedule_render();
	}

#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
	/* The face shows minutes: redraw it when one turns over. An e-paper
	 * panel is redrawn with the display off, backlight untouched. */
	static uint32_t last_minute;
	uint32_t minute = epoch / 60U;

	if (now_valid && minute != last_minute && s->clock_face) {
		last_minute = minute;
		schedule_render();
	}
#endif
#else
	ARG_UNUSED(epoch);
#endif
}

void ui_set_tz(int16_t minutes)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();

	if (s->tz_offset_min == minutes) {
		return;
	}
	s->tz_offset_min = minutes;

	/* EPD only redraws on demand, so a timezone change would otherwise not
	 * appear until something else forced a repaint. */
	schedule_render();
#else
	ARG_UNUSED(minutes);
#endif
}

void ui_add_recent(const char *name, int16_t rssi, uint32_t age_s)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();

	/* Shift entries down if full */
	if (s->recent_count >= 4) {
		memmove(&s->recent[1], &s->recent[0], sizeof(s->recent[0]) * 3);
	} else {
		if (s->recent_count > 0) {
			memmove(&s->recent[1], &s->recent[0],
				sizeof(s->recent[0]) * s->recent_count);
		}
		s->recent_count++;
	}

	/* Add new entry at top — sanitize UTF-8 to Latin-1 for display font */
	utf8_to_latin1(s->recent[0].name, name, sizeof(s->recent[0].name));
	s->recent[0].rssi = rssi;
	s->recent[0].age_s = age_s;
#else
	ARG_UNUSED(name);
	ARG_UNUSED(rssi);
	ARG_UNUSED(age_s);
#endif
}

void ui_clear_recent(void)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();

	s->recent_count = 0;
	memset(s->recent, 0, sizeof(s->recent));
#endif
}

void ui_set_node_name(const char *name)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();

	if (name) {
		strncpy(s->node_name, name, sizeof(s->node_name) - 1);
		s->node_name[sizeof(s->node_name) - 1] = '\0';
	}
	ui_pages_set_node_name(name);
#else
	ARG_UNUSED(name);
#endif
}

void ui_set_gps_available(bool available)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();
	bool changed = s->gps_available != available;

	s->gps_available = available;
	if (changed && ui_initialized) {
		ui_pages_gps_available_changed();
	}
#else
	ARG_UNUSED(available);
#endif
}

void ui_set_gps_switch(bool present, bool enabled)
{
	struct ui_state *s = get_state();
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	bool changed = s->gps_switch_present != present || s->gps_switch_on != enabled;
#endif

	s->gps_switch_present = present;
	s->gps_switch_on = enabled;

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (ui_initialized && changed &&
	    (ui_pages_current() == UI_PAGE_GPS || s->clock_face)) {
		schedule_render();
	}
#endif
}

bool ui_gps_switch_present(void)
{
	return get_state()->gps_switch_present;
}

bool ui_gps_switch_is_on(void)
{
	return get_state()->gps_switch_on;
}

void ui_set_gps_enabled(bool enabled)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();
	bool changed = s->gps_enabled != enabled;

	s->gps_enabled = enabled;

	if (ui_initialized && changed && ui_pages_current() == UI_PAGE_GPS) {
		schedule_render();
	}
#else
	ARG_UNUSED(enabled);
#endif
}

void ui_set_gps_state(uint8_t state, uint32_t last_fix_age_s, uint32_t next_search_s)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();

	s->gps_state = state;
	s->gps_last_fix_age_s = last_fix_age_s;
	s->gps_next_search_s = next_search_s;
#else
	ARG_UNUSED(state);
	ARG_UNUSED(last_fix_age_s);
	ARG_UNUSED(next_search_s);
#endif
}

void ui_set_ble_enabled(bool enabled)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	get_state()->ble_enabled = enabled;
#endif
	ui_led_set_ble_enabled(enabled);
}

void ui_set_link_transports(uint8_t mask)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();

	if (s->link_transports == mask) {
		return;
	}
	s->link_transports = mask;
#endif
	ui_led_set_ble_connected((mask & UI_LINK_BLE) != 0);
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (ui_initialized) {
		schedule_render();
	}
#endif
}

void ui_set_wifi(uint8_t state, const char *ssid, const char *ip, uint16_t port)
{
#if IS_ENABLED(CONFIG_ZEPHCORE_COMPANION_WIFI)
	struct ui_state *s = get_state();
	char new_ssid[sizeof(s->wifi_ssid)];
	char new_ip[sizeof(s->wifi_ip)];

	snprintf(new_ssid, sizeof(new_ssid), "%s", ssid ? ssid : "");
	snprintf(new_ip, sizeof(new_ip), "%s", ip ? ip : "");

	if (s->wifi_state == state && s->wifi_port == port &&
	    strcmp(s->wifi_ssid, new_ssid) == 0 && strcmp(s->wifi_ip, new_ip) == 0) {
		return;
	}
	s->wifi_state = state;
	s->wifi_port = port;
	memcpy(s->wifi_ssid, new_ssid, sizeof(new_ssid));
	memcpy(s->wifi_ip, new_ip, sizeof(new_ip));

	/* Repaint only a page that shows it; e-paper included, since this
	 * changes rarely. */
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (ui_initialized && ui_pages_current() == UI_PAGE_WIFI) {
		schedule_render();
	}
#endif
#else
	ARG_UNUSED(state);
	ARG_UNUSED(ssid);
	ARG_UNUSED(ip);
	ARG_UNUSED(port);
#endif
}

void ui_set_wifi_enabled(bool enabled)
{
#if IS_ENABLED(CONFIG_ZEPHCORE_COMPANION_WIFI)
	struct ui_state *s = get_state();

	if (s->wifi_enabled == enabled) {
		return;
	}
	s->wifi_enabled = enabled;
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	if (ui_initialized && ui_pages_current() == UI_PAGE_WIFI) {
		schedule_render();
	}
#endif
#else
	ARG_UNUSED(enabled);
#endif
}

void ui_set_buzzer_mode(uint8_t mode)
{
	struct ui_state *s = get_state();

	s->buzzer_mode = mode;
}

void ui_set_bridge_enabled(bool enabled)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();

	if (s->bridge_enabled == enabled) return;
	s->bridge_enabled = enabled;
	if (!enabled) s->bridge_connected = false;
	schedule_render();
#else
	ARG_UNUSED(enabled);
#endif
}

void ui_set_bridge_connected(bool connected)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();

	if (s->bridge_connected == connected) return;
	s->bridge_connected = connected;
	schedule_render();
#else
	ARG_UNUSED(connected);
#endif
}

void ui_set_bridge_status(const char *status)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();
	const char *next = status ? status : "off";

	if (strcmp(s->bridge_status, next) == 0) return;
	strncpy(s->bridge_status, next, sizeof(s->bridge_status) - 1);
	s->bridge_status[sizeof(s->bridge_status) - 1] = '\0';
	schedule_render();
#else
	ARG_UNUSED(status);
#endif
}

void ui_set_bridge_addresses(const char *local, const char *peer)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();
	const char *next_local = local ? local : "недоступен";
	const char *next_peer = peer ? peer : "не задан";

	if (strcmp(s->bridge_local_mac, next_local) == 0 &&
	    strcmp(s->bridge_peer_mac, next_peer) == 0) return;
	strncpy(s->bridge_local_mac, next_local, sizeof(s->bridge_local_mac) - 1);
	s->bridge_local_mac[sizeof(s->bridge_local_mac) - 1] = '\0';
	strncpy(s->bridge_peer_mac, next_peer, sizeof(s->bridge_peer_mac) - 1);
	s->bridge_peer_mac[sizeof(s->bridge_peer_mac) - 1] = '\0';
	schedule_render();
#else
	ARG_UNUSED(local);
	ARG_UNUSED(peer);
#endif
}

void ui_set_bridge_metrics(uint8_t priority, uint32_t forwarded, uint32_t skipped)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();

	if (s->bridge_priority == priority && s->bridge_forwarded == forwarded &&
	    s->bridge_skipped == skipped) return;
	s->bridge_priority = priority;
	s->bridge_forwarded = forwarded;
	s->bridge_skipped = skipped;
	schedule_render();
#else
	ARG_UNUSED(priority);
	ARG_UNUSED(forwarded);
	ARG_UNUSED(skipped);
#endif
}

#ifndef ZEPHCORE_UI_SERVER
void ui_set_offgrid_mode(bool enabled)
{
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
	struct ui_state *s = get_state();
	bool changed = s->offgrid_enabled != enabled;

	s->offgrid_enabled = enabled;
	if (changed) {
		schedule_render_auto();
	}
#else
	ARG_UNUSED(enabled);
#endif
}
#endif /* !ZEPHCORE_UI_SERVER */

#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
/* Schedule a redraw for an automatic (non-interactive) state update, e.g. a
 * live radio value changing. Skips EPD panels, which only repaint on real
 * events to avoid ~2s flashes. */
static void schedule_render_auto(void)
{
	if (!ui_initialized) {
		return;
	}

	/* EPD displays: skip periodic housekeeping renders.
	 * Each full e-paper refresh takes ~2s and causes visible flashing.
	 * All meaningful events (messages, BLE, GPS fix, button presses)
	 * already trigger renders via their own ui_set_*() → schedule_render().
	 * Housekeeping just updates slow-changing data (clock, contact ages)
	 * which will appear on the next event-driven render. */
	if (mc_display_is_epd()) {
		return;
	}

	schedule_render();
}
#endif

/* ========== LED heartbeat overrides (ui_common.c weak functions) ========== */

uint16_t ui_led_get_msg_count(void)
{
	return get_state()->msg_count;
}

void ui_led_on_disabled_changed(bool disabled)
{
	get_state()->leds_disabled = disabled;
}
