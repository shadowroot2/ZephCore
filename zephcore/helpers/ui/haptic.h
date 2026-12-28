/*
 * ZephCore - Haptic feedback
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Vibration alerts on boards with a motor: a DRV2605 (ti,drv2605) or a PWM
 * pin (the vibration-motor alias). Every call
 * is a no-op on boards without one.
 */

#ifndef ZEPHCORE_HAPTIC_H
#define ZEPHCORE_HAPTIC_H

#include <helpers/buzzer_gate.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Initialize the motor from devicetree.
 * @return 0 on success, -ENODEV if the board has no haptic driver
 */
int haptic_init(void);

enum haptic_effect {
	HAPTIC_CLICK,       /* one short click */
	HAPTIC_DOUBLE,      /* two clicks */
	HAPTIC_LONG,        /* one second */
	HAPTIC_TRIPLE,      /* three clicks */
	HAPTIC_LONG_DOUBLE, /* two of one second */
};

/** Play an effect. No-op if disabled or uninitialized. */
void haptic_pulse(enum haptic_effect effect);

/** True while the last effect is still running. */
bool haptic_is_playing(void);

/** Confirm a button action: a click per tap, a pause, then a click for on or
 * HAPTIC_LONG for off. No-op if disabled. */
void haptic_pulse_toggle(int taps, bool on);

/** haptic_pulse() past the notification mode: a tune's beat, the vibro sample. */
void haptic_alert(enum haptic_effect effect);

/**
 * Enable or disable vibration. Driven by the notification mode.
 * @param deferred when disabling, let the effect in flight finish
 */
void haptic_set_enabled(bool enabled, bool deferred);

/** @return true if the board has a working vibration motor */
bool haptic_available(void);

/** Stop the effect that is running. */
void haptic_stop(void);

/** Set the drive strength of every effect, 1 (weak) to HAPTIC_STRENGTH_MAX.
 * @return 0, or a negative errno: no motor, or the bus failed */
int haptic_set_strength(uint8_t level);

#ifdef __cplusplus
}
#endif

#endif /* ZEPHCORE_HAPTIC_H */
