/*
 * ZephCore - Haptic feedback (DRV2605, or a motor on a PWM pin)
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 */

#include "haptic.h"

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(zephcore_haptic, CONFIG_ZEPHCORE_SENSORS_LOG_LEVEL);

#if ZEPHCORE_HAS_HAPTIC

static K_MUTEX_DEFINE(haptic_lock);
static bool haptic_ready;
static bool haptic_enabled = true;

/* How long each effect runs, a click's tail included. */
static const uint16_t effect_ms[] = {
	[HAPTIC_CLICK] = 100,
	[HAPTIC_DOUBLE] = 450,
	[HAPTIC_LONG] = 1000,
	[HAPTIC_TRIPLE] = 800,
	[HAPTIC_LONG_DOUBLE] = 2400,
};

/* Each drive: motor_init(), motor_start(), motor_stop() and motor_strength()
 * (percent of the full drive), the last three under haptic_lock. */
#if DT_HAS_COMPAT_STATUS_OKAY(ti_drv2605)

#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/haptics.h>
#include <zephyr/drivers/haptics/drv2605.h>

#define HAPTIC_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(ti_drv2605)

#if DT_PROP(HAPTIC_NODE, zephyr_deferred_init)
/* Wake a deferred-init DRV2605 and run its init here. The enable pin is
 * asserted, with a wait, before device_init(): the driver reads the status
 * register right after raising EN. */
static void haptic_deferred_init(const struct device *dev)
{
	static const struct gpio_dt_spec en =
		GPIO_DT_SPEC_GET_OR(HAPTIC_NODE, en_gpios, {0});
	int rc;

	if (en.port != NULL && gpio_is_ready_dt(&en)) {
		if (gpio_pin_configure_dt(&en, GPIO_OUTPUT_ACTIVE) == 0) {
			/* 250 us is the datasheet figure; 1 ms costs nothing on a
			 * one-shot boot path and covers the rail as well. */
			k_msleep(1);
		}
	}

	rc = device_init(dev);
	LOG_DBG("haptic deferred init: rc=%d ready=%d", rc,
		(int)device_is_ready(dev));
}
#else
static inline void haptic_deferred_init(const struct device *dev) { ARG_UNUSED(dev); }
#endif

static const struct device *const haptic_dev = DEVICE_DT_GET(HAPTIC_NODE);

/* Library effects: 1 = "Strong Click - 100%", 16 = "1000 ms Alert - 100%"
 * (the one upstream plays for a message). */
#define HAPTIC_ROM(...) { \
	.trigger = DRV2605_MODE_INTERNAL_TRIGGER, \
	.library = DRV2605_LIBRARY_LRA, \
	.seq_regs = { __VA_ARGS__ }, \
}
static struct drv2605_rom_data effects[] = {
	[HAPTIC_CLICK] = HAPTIC_ROM(1),
	[HAPTIC_DOUBLE] = HAPTIC_ROM(1, DRV2605_WAVEFORM_SEQUENCER_WAIT_MS(250), 1),
	[HAPTIC_LONG] = HAPTIC_ROM(16),
	[HAPTIC_TRIPLE] = HAPTIC_ROM(1, DRV2605_WAVEFORM_SEQUENCER_WAIT_MS(250), 1,
				     DRV2605_WAVEFORM_SEQUENCER_WAIT_MS(250), 1),
	[HAPTIC_LONG_DOUBLE] = HAPTIC_ROM(16, DRV2605_WAVEFORM_SEQUENCER_WAIT_MS(400), 16),
};

static int haptic_load(enum haptic_effect effect)
{
	const union drv2605_config_data cfg = { .rom_data = &effects[effect] };

	return drv2605_haptic_config(haptic_dev, DRV2605_HAPTICS_SOURCE_ROM, &cfg);
}

static int motor_stop(void)
{
	return haptics_stop_output(haptic_dev);
}

static int motor_start(enum haptic_effect effect)
{
	int rc = haptic_load(effect);

	return rc == 0 ? haptics_start_output(haptic_dev) : rc;
}

static int motor_strength(uint8_t pct)
{
	return drv2605_set_drive_level(haptic_dev, pct);
}

static int motor_init(void)
{
	int rc;

	if (!device_is_ready(haptic_dev)) {
		haptic_deferred_init(haptic_dev);
	}
	if (!device_is_ready(haptic_dev)) {
		/* The DRV2605 driver logs its own reason at debug level, so say
		 * enough here to tell "chip absent" from "bus down". */
		const struct device *bus = DEVICE_DT_GET(DT_BUS(HAPTIC_NODE));

		LOG_WRN("haptic %s not ready (addr 0x%02x, bus %s %s) — "
			"build with CONFIG_HAPTICS_LOG_LEVEL_DBG for the cause",
			haptic_dev->name, (unsigned int)DT_REG_ADDR(HAPTIC_NODE),
			bus->name, device_is_ready(bus) ? "up" : "DOWN");
		return -ENODEV;
	}

	rc = haptic_load(HAPTIC_CLICK);
	if (rc < 0) {
		LOG_WRN("haptic config failed: %d", rc);
	}
	return rc;
}

#else /* vibration-motor alias: a motor switched by a PWM pin */

#include <zephyr/drivers/pwm.h>

static const struct pwm_dt_spec motor = PWM_DT_SPEC_GET(DT_ALIAS(vibration_motor));
static uint8_t motor_pct = 100;

static const struct {
	uint16_t on_ms;
	uint16_t off_ms;
	uint8_t count;
} patterns[] = {
	[HAPTIC_CLICK] = { 80, 0, 1 },
	[HAPTIC_DOUBLE] = { 80, 250, 2 },
	[HAPTIC_LONG] = { 1000, 0, 1 },
	[HAPTIC_TRIPLE] = { 80, 250, 3 },
	[HAPTIC_LONG_DOUBLE] = { 1000, 400, 2 },
};
static enum haptic_effect cur;
static uint8_t steps_left; /* on and off steps of the running effect */

static void motor_work_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(motor_work, motor_work_handler);

static int motor_set(bool on)
{
	return pwm_set_pulse_dt(&motor, on ? motor.period / 100 * motor_pct : 0);
}

static void motor_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);

	k_mutex_lock(&haptic_lock, K_FOREVER);
	if (steps_left > 0) {
		const bool on = --steps_left % 2 != 0;

		(void)motor_set(on);
		if (steps_left > 0) {
			k_work_reschedule(&motor_work,
				K_MSEC(on ? patterns[cur].on_ms : patterns[cur].off_ms));
		}
	}
	k_mutex_unlock(&haptic_lock);
}

static int motor_stop(void)
{
	steps_left = 0;
	k_work_cancel_delayable(&motor_work);
	return motor_set(false);
}

static int motor_start(enum haptic_effect effect)
{
	cur = effect;
	steps_left = patterns[effect].count * 2;
	k_work_reschedule(&motor_work, K_NO_WAIT);
	return 0;
}

static int motor_strength(uint8_t pct)
{
	motor_pct = pct;
	return 0;
}

static int motor_init(void)
{
	if (!pwm_is_ready_dt(&motor)) {
		LOG_WRN("vibration motor PWM not ready");
		return -ENODEV;
	}
	return motor_set(false);
}

#endif

static uint32_t play_started_ms;
static uint16_t play_ms;

static void haptic_play(enum haptic_effect effect)
{
	int rc;

	k_mutex_lock(&haptic_lock, K_FOREVER);
	rc = motor_stop();
	if (rc == 0) {
		rc = motor_start(effect);
	}
	play_started_ms = k_uptime_get_32();
	play_ms = rc == 0 ? effect_ms[effect] : 0;
	k_mutex_unlock(&haptic_lock);
	if (rc < 0) {
		LOG_WRN("haptic effect %d failed: %d", (int)effect, rc);
	}
}

#define TAP_CLICK_MS 200
#define TAP_PAUSE_MS 700  /* from the last tap's click to on / off */

static void toggle_work_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(toggle_work, toggle_work_handler);
static atomic_t taps_left;
static atomic_t toggle_on;

static void toggle_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	const atomic_val_t left = atomic_dec(&taps_left);

	if (left <= 0) {
		haptic_play(atomic_get(&toggle_on) ? HAPTIC_CLICK : HAPTIC_LONG);
		return;
	}
	haptic_play(HAPTIC_CLICK);
	k_work_reschedule(&toggle_work, K_MSEC(left > 1 ? TAP_CLICK_MS : TAP_PAUSE_MS));
}

int haptic_init(void)
{
	int rc = motor_init();

	haptic_ready = rc == 0;
	if (haptic_ready) {
		LOG_INF("haptic driver ready");
	}
	return rc;
}

void haptic_pulse(enum haptic_effect effect)
{
	if (haptic_ready && haptic_enabled) {
		k_work_cancel_delayable(&toggle_work);
		haptic_play(effect);
	}
}

bool haptic_is_playing(void)
{
	return k_uptime_get_32() - play_started_ms < play_ms;
}

void haptic_pulse_toggle(int taps, bool on)
{
	if (haptic_ready && haptic_enabled) {
		atomic_set(&toggle_on, on);
		atomic_set(&taps_left, taps);
		k_work_reschedule(&toggle_work, K_NO_WAIT);
	}
}

void haptic_alert(enum haptic_effect effect)
{
	if (haptic_ready) {
		k_work_cancel_delayable(&toggle_work);
		haptic_play(effect);
	}
}

void haptic_stop(void)
{
	if (haptic_ready) {
		k_mutex_lock(&haptic_lock, K_FOREVER);
		(void)motor_stop();
		play_ms = 0;
		k_mutex_unlock(&haptic_lock);
	}
}

void haptic_set_enabled(bool enabled, bool deferred)
{
	haptic_enabled = enabled;

	if (!enabled && !deferred && haptic_ready) {
		k_work_cancel_delayable(&toggle_work);
		haptic_stop();
	}
}

int haptic_set_strength(uint8_t level)
{
	/* Percent of the full drive. */
	static const uint8_t pct[HAPTIC_STRENGTH_MAX] = { 25, 60, 100 };
	int rc;

	if (!haptic_ready || level < 1 || level > HAPTIC_STRENGTH_MAX) {
		return -EINVAL;
	}
	k_mutex_lock(&haptic_lock, K_FOREVER);
	rc = motor_strength(pct[level - 1]);
	k_mutex_unlock(&haptic_lock);
	return rc;
}

bool haptic_available(void)
{
	return haptic_ready;
}

#else /* no motor — link-compatible stubs */

int haptic_init(void) { return -ENODEV; }
void haptic_pulse(enum haptic_effect effect) { ARG_UNUSED(effect); }
void haptic_alert(enum haptic_effect effect) { ARG_UNUSED(effect); }
bool haptic_is_playing(void) { return false; }
void haptic_pulse_toggle(int taps, bool on) { ARG_UNUSED(taps); ARG_UNUSED(on); }
void haptic_set_enabled(bool enabled, bool deferred) { ARG_UNUSED(enabled); ARG_UNUSED(deferred); }
int haptic_set_strength(uint8_t level) { ARG_UNUSED(level); return -ENODEV; }
void haptic_stop(void) { }
bool haptic_available(void) { return false; }

#endif
