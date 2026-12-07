/*
 * SPDX-License-Identifier: MIT
 *
 * See zephyr_poweroff.h.
 *
 * On nRF52 the SoC enters System OFF (~1 µA) but GPIO output latches and
 * SENSE bits persist across the transition — so we must explicitly:
 *   - hold every power-enable GPIO LOW so external chips don't keep drawing
 *   - hold the LoRa radio in HW reset (its internal duty cycle would
 *     otherwise keep cycling autonomously, drawing mA)
 *   - wait out any held button (it can be the power-on input too) and arm
 *     sw0 as the wake source, unless the board opts out with
 *     zephcore,no-wake-after-poweroff (its RESET button powers it on)
 *
 * Non-nRF platforms likewise rely on nothing being armed as a wake source;
 * the DT wakeup-source property is inert on nRF and honoured elsewhere
 * only where a board's driver implements it.
 *
 * Boards with a soft-power rail (the MCU latches its own supply on) add a
 * "zephcore,poweroff-gpios" node; its pins are released last, which cuts the
 * rail outright instead of leaving it latched through System OFF.
 */

#include "zephyr_poweroff.h"

#include <ZephyrGPSManager.h>
#include <ZephyrFsUtil.h>

#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/regulator.h>
#include <zephyr/sys/poweroff.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/init.h>
#include "boot_info.h"

#if defined(CONFIG_SOC_FAMILY_NORDIC_NRF)
#include <hal/nrf_gpio.h>
#endif

LOG_MODULE_REGISTER(zephcore_poweroff, CONFIG_ZEPHCORE_BOARD_LOG_LEVEL);

/* ========== Shutdown reason ========== */

#define SHUTDOWN_FILE "/lfs/shutdn"

/* Written by firmware before the codes were upstream's. */
#define SHUTDOWN_LEGACY_LOW_BATTERY 1

void zephcore_shutdown_reason_save(uint8_t reason)
{
	(void)zephcore_fs_atomic_replace(SHUTDOWN_FILE, &reason, 1, "shutdown marker");
}

uint8_t zephcore_shutdown_reason(void)
{
	static bool taken;
	static uint8_t reason = ZC_SHUTDOWN_NONE;

	if (taken) {
		return reason;
	}
	taken = true;

	/* No marker is the normal case. Probe first: a failed open is logged at
	 * ERR by Zephyr's FS layer. */
	if (!zephcore_fs_exists(SHUTDOWN_FILE)) {
		return reason;
	}

	uint8_t code = 0;
	size_t len = 0;

	if (zephcore_fs_read_file(SHUTDOWN_FILE, &code, sizeof(code), &len) && len >= 1) {
		reason = (code == SHUTDOWN_LEGACY_LOW_BATTERY) ? ZC_SHUTDOWN_LOW_VOLTAGE : code;
	}
	/* Read or stray, it must not be reported twice. */
	zephcore_fs_remove(SHUTDOWN_FILE);
	return reason;
}

/* Upstream's strings (NRF52Board::getShutdownReasonString). */
const char *zephcore_shutdown_reason_str(uint8_t reason)
{
	switch (reason) {
	case ZC_SHUTDOWN_NONE:        return "None";
	case ZC_SHUTDOWN_LOW_VOLTAGE: return "Low Voltage";
	case ZC_SHUTDOWN_USER:        return "User Request";
	}
	return "Unknown";
}

/* ========== Power-off ========== */

__weak void ui_before_power_off(void)
{
}

__weak void zephcore_persist_before_off(void)
{
}

/* Sensor and buzzer power-gate regulators. GPS has its own; never BLE (that
 * corrupts controller state across the wake). */
static void power_regulators_off(void)
{
#if DT_NODE_EXISTS(DT_NODELABEL(sensor_power))
	const struct device *sensor_reg = DEVICE_DT_GET_OR_NULL(DT_NODELABEL(sensor_power));

	if (sensor_reg && device_is_ready(sensor_reg)) {
		regulator_disable(sensor_reg);
	}
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(buzzer_enable))
	const struct device *buzz_reg = DEVICE_DT_GET_OR_NULL(DT_NODELABEL(buzzer_enable));

	if (buzz_reg && device_is_ready(buzz_reg)) {
		regulator_disable(buzz_reg);
	}
#endif
}

/* Steps 3..6: the part that needs no subsystem, also run before any is up
 * (power_on_hold_check()). */
static FUNC_NORETURN void power_off_hw(void);

void zephcore_power_off(void)
{
	LOG_INF("Powering off");

	/* 0. Deferred flash writes, while every rail is still up. */
	zephcore_persist_before_off();

	/* 1. The UI: heartbeat LED, display (EPD keeps its image). */
	ui_before_power_off();

	/* 2. Power-enable GPIOs and rails off so peripherals don't keep drawing. */
	gps_power_off_for_shutdown();
	power_regulators_off();

	power_off_hw();
}

static void power_off_hw(void)
{
	/* 3. Hold LoRa radio in HW reset.
	 * SX126x/LR11xx duty-cycle mode would otherwise keep the radio cycling
	 * autonomously (mA) while the SoC is in System OFF.  nRF52 output
	 * latches persist across System OFF → chip stays in reset (~0 µA). */
#if DT_NODE_EXISTS(DT_ALIAS(lora0)) && DT_NODE_HAS_PROP(DT_ALIAS(lora0), reset_gpios)
	{
		static const struct gpio_dt_spec lora_reset =
			GPIO_DT_SPEC_GET(DT_ALIAS(lora0), reset_gpios);
		gpio_pin_configure_dt(&lora_reset, GPIO_OUTPUT_ACTIVE);
	}
#endif

	/* 4. Wait for the user to release any held button (it can be the
	 * power-on input too), then arm sw0 as the wake source — unless the
	 * board says its RESET button alone powers it back on
	 * (zephcore,no-wake-after-poweroff on the sw0 node).
	 * nRF only — other platforms rely on the DT wakeup-source property. */
#if defined(CONFIG_SOC_FAMILY_NORDIC_NRF) && DT_NODE_EXISTS(DT_ALIAS(sw0))
	{
		static const struct gpio_dt_spec sw0 =
			GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);

		gpio_pin_configure_dt(&sw0, GPIO_INPUT);

		int64_t deadline = k_uptime_get() + 5000;
		while (gpio_pin_get_dt(&sw0) && k_uptime_get() < deadline) {
			k_sleep(K_MSEC(10));
		}

#if !DT_PROP_OR(DT_ALIAS(sw0), zephcore_no_wake_after_poweroff, 0) && \
	!defined(CONFIG_BOARD_XIAO_NRF52840)
#define _SW0_NODE  DT_ALIAS(sw0)
#define _SW0_PORT  DT_PROP(DT_GPIO_CTLR(_SW0_NODE, gpios), port)
#define _SW0_PIN   DT_GPIO_PIN(_SW0_NODE, gpios)
#define _SW0_FLAGS DT_GPIO_FLAGS(_SW0_NODE, gpios)

		nrf_gpio_cfg_sense_input(
			NRF_GPIO_PIN_MAP(_SW0_PORT, _SW0_PIN),
			(_SW0_FLAGS & GPIO_PULL_UP)   ? NRF_GPIO_PIN_PULLUP   :
			(_SW0_FLAGS & GPIO_PULL_DOWN) ? NRF_GPIO_PIN_PULLDOWN :
						       NRF_GPIO_PIN_NOPULL,
			(_SW0_FLAGS & GPIO_ACTIVE_LOW) ? NRF_GPIO_PIN_SENSE_LOW
						       : NRF_GPIO_PIN_SENSE_HIGH);
#undef _SW0_NODE
#undef _SW0_PORT
#undef _SW0_PIN
#undef _SW0_FLAGS
#endif /* wake-on-button boards; XIAO uses USB/RESET only */
	}
#endif

	/* 4b. A key marked zephcore,no-wake-after-poweroff may still carry a
	 * GPIO SENSE armed by its driver (sense-edge-mask): clear it and any
	 * latched detect, or System OFF wakes on that key. */
#if defined(CONFIG_SOC_FAMILY_NORDIC_NRF)
#define _NOWAKE_KEY(node)                                                          \
	IF_ENABLED(DT_PROP_OR(node, zephcore_no_wake_after_poweroff, 0), ({             \
		uint32_t pin = NRF_GPIO_PIN_MAP(                                        \
			DT_PROP(DT_GPIO_CTLR(node, gpios), port), DT_GPIO_PIN(node, gpios)); \
		nrf_gpio_cfg_sense_set(pin, NRF_GPIO_PIN_NOSENSE);                      \
		nrf_gpio_pin_latch_clear(pin);                                          \
	}))
#define _NOWAKE_KEYS(node) DT_FOREACH_CHILD_STATUS_OKAY(node, _NOWAKE_KEY)
	DT_FOREACH_STATUS_OKAY(gpio_keys, _NOWAKE_KEYS)
#undef _NOWAKE_KEYS
#undef _NOWAKE_KEY
#endif

	/* 5. Release the board power latch, dead last: loads are already off and
	 * step 4 has seen the button released (it is also the power-on input). On
	 * battery this does not return; on USB we fall through to System OFF. */
#if DT_HAS_COMPAT_STATUS_OKAY(zephcore_poweroff_gpios)
	{
#define _PWROFF_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(zephcore_poweroff_gpios)
		static const struct gpio_dt_spec poweroff_gpios[] = {
			DT_FOREACH_PROP_ELEM_SEP(_PWROFF_NODE, gpios,
						 GPIO_DT_SPEC_GET_BY_IDX, (,))
		};

		for (size_t i = 0; i < ARRAY_SIZE(poweroff_gpios); i++) {
			gpio_pin_configure_dt(&poweroff_gpios[i], GPIO_OUTPUT_INACTIVE);
		}
#undef _PWROFF_NODE
	}
#endif

	/* 6. System OFF. */
#ifdef CONFIG_POWEROFF
	sys_poweroff();
#else
	LOG_WRN("CONFIG_POWEROFF not enabled: rebooting instead");
	sys_reboot(SYS_REBOOT_COLD);
#endif
	CODE_UNREACHABLE;
}

/* A wake from System OFF by sw0 counts only once the wake keys are held
 * together for CONFIG_ZEPHCORE_POWER_ON_HOLD_MS: sw0, and the wake-key2 alias
 * where the board has one. They get POWER_ON_GRACE_MS to come down together;
 * after it, let go (three apart samples in a row, so contact bounce is not a
 * release) and the node goes back off before any subsystem starts. Runs right
 * after boot_info.c has the reset cause (POST_KERNEL 40), ahead of the
 * display, radio and sensor drivers. A USB plug-in (VBUS, RESET_POR) is not
 * such a wake and boots as before. */
#if defined(CONFIG_SOC_FAMILY_NORDIC_NRF) && DT_NODE_EXISTS(DT_ALIAS(sw0)) && \
	CONFIG_ZEPHCORE_POWER_ON_HOLD_MS > 0
#define POWER_ON_GRACE_MS 500

static const struct gpio_dt_spec wake_key = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
#if DT_NODE_EXISTS(DT_ALIAS(wake_key2))
static const struct gpio_dt_spec wake_key2 = GPIO_DT_SPEC_GET(DT_ALIAS(wake_key2), gpios);
#endif

static bool wake_keys_held(void)
{
	bool held = gpio_pin_get_dt(&wake_key) > 0;

#if DT_NODE_EXISTS(DT_ALIAS(wake_key2))
	held = held && gpio_pin_get_dt(&wake_key2) > 0;
#endif
	return held;
}

static int power_on_hold_check(void)
{
	uint32_t cause;

	if (!zephcore_boot_reset_cause(&cause) || !(cause & RESET_LOW_POWER_WAKE) ||
	    gpio_pin_configure_dt(&wake_key, GPIO_INPUT) != 0) {
		return 0;
	}
#if DT_NODE_EXISTS(DT_ALIAS(wake_key2))
	if (gpio_pin_configure_dt(&wake_key2, GPIO_INPUT) != 0) {
		return 0;
	}
#endif
	int64_t start = k_uptime_get();
	int64_t held_since = -1;
	int apart = 0;

	for (;; k_msleep(10)) {
		int64_t now = k_uptime_get();

		if (wake_keys_held()) {
			apart = 0;
			if (held_since < 0) {
				held_since = now;
			}
			if (now - held_since >= CONFIG_ZEPHCORE_POWER_ON_HOLD_MS) {
				return 0;
			}
		} else {
			held_since = -1;
			if (now - start >= POWER_ON_GRACE_MS && ++apart >= 3) {
				LOG_INF("Wake keys not held %d ms: back off",
					CONFIG_ZEPHCORE_POWER_ON_HOLD_MS);
				power_off_hw();
			}
		}
	}
}

SYS_INIT(power_on_hold_check, POST_KERNEL, 41);
#endif
