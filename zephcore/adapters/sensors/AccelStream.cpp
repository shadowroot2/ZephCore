/* SPDX-License-Identifier: MIT */

#include "AccelStream.h"

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/regulator.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>
#include <helpers/tap_detect.h>

LOG_MODULE_REGISTER(zephcore_accel, CONFIG_ZEPHCORE_MAIN_LOG_LEVEL);

namespace {

#define SC7A20_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(silan_sc7a20)
#define HAS_SC7A20 DT_HAS_COMPAT_STATUS_OKAY(silan_sc7a20)
#define HAS_ACCEL_POWER DT_NODE_EXISTS(DT_ALIAS(accel_power))

#if HAS_SC7A20
constexpr uint8_t I2C_ADDR_SC7A20 = DT_REG_ADDR(SC7A20_NODE);
constexpr uint8_t SC7A20_CTRL_REG1 = 0x20;
constexpr uint8_t SC7A20_CTRL_REG4 = 0x23;
constexpr uint8_t SC7A20_CTRL_REG5 = 0x24;
constexpr uint8_t SC7A20_FIFO_EN = BIT(6);
constexpr uint8_t SC7A20_FIFO_CTRL = 0x2E;
constexpr uint8_t SC7A20_FIFO_STREAM = 0x80;
constexpr uint8_t SC7A20_FIFO_SRC = 0x2F;
constexpr uint8_t SC7A20_FIFO_OVRN = BIT(6);
constexpr uint8_t SC7A20_FIFO_EMPTY = BIT(5);
constexpr uint8_t SC7A20_FIFO_FSS = 0x1F;
constexpr uint8_t SC7A20_ODR_50HZ_XYZ = 0x47;
constexpr uint8_t SC7A20_ODR_400HZ_XYZ = 0x77;
/* 50 Hz into a 32-deep FIFO, emptied every 240 ms (12 samples). With a tap
 * user the chip runs at 400 Hz, the FIFO is emptied every 60 ms (24 samples),
 * every sample goes to the tap detector and every 8th to the users, still
 * 50 Hz. */
constexpr uint32_t SAMPLE_PERIOD_MS = 20;
constexpr uint32_t TICK_MS = 240;
constexpr uint32_t FAST_SAMPLE_PERIOD_US = 2500;
constexpr uint32_t FAST_TICK_MS = 60;
constexpr uint8_t FAST_DECIMATION = 8;
#else
constexpr uint8_t I2C_ADDR_QMA6100 = 0x12;
constexpr uint32_t SAMPLE_PERIOD_MS = 20;
constexpr uint32_t TICK_MS = SAMPLE_PERIOD_MS;
constexpr uint32_t FAST_SAMPLE_PERIOD_US = SAMPLE_PERIOD_MS * 1000;
constexpr uint32_t FAST_TICK_MS = TICK_MS;
constexpr uint8_t FAST_DECIMATION = 1;
#endif
constexpr uint8_t READ_ERRORS_BEFORE_REINIT = 5;
/* Its own queue: an e-paper refresh holds the system workqueue for up to 2 s,
 * longer than the FIFO lasts (32 samples, 640 ms). */
constexpr int ACCEL_WQ_PRIORITY = 2;

K_THREAD_STACK_DEFINE(accel_wq_stack, 1024);
static struct k_work_q accel_wq;

#if HAS_SC7A20
static const struct device *const i2c = DEVICE_DT_GET(DT_BUS(SC7A20_NODE));
#else
static const struct device *const i2c = DEVICE_DT_GET(DT_NODELABEL(i2c0));
#endif
#if HAS_ACCEL_POWER
static const struct device *const accel_power = DEVICE_DT_GET(DT_ALIAS(accel_power));
#endif
#if defined(CONFIG_BOARD_T1000_E)
static const struct device *const t1000_sensor_power =
	DEVICE_DT_GET(DT_NODELABEL(sensor_power));
static const struct device *const t1000_sensor_enable =
	DEVICE_DT_GET(DT_NODELABEL(t1000_sensor_enable));
#endif

static struct k_work_delayable sample_work;
static K_MUTEX_DEFINE(stream_lock);
static accel_sample_fn users[ACCEL_USERS];
static accel_tap_fn tap_user;
static uint8_t consecutive_read_errors;
static uint8_t decimation_phase;
static struct tap_detect tapper;
static bool running;
static bool available;
static bool sample_work_initialized;
#if HAS_ACCEL_POWER
static bool accel_power_enabled;
#endif
#if defined(CONFIG_BOARD_T1000_E)
static bool sensor_power_held;
static bool sensor_enable_held;
#endif

static int accel_power_on(void)
{
#if HAS_ACCEL_POWER
	if (accel_power_enabled) {
		return 0;
	}
	if (!device_is_ready(accel_power)) {
		return -ENODEV;
	}
	int rc = regulator_enable(accel_power);
	if (rc == 0) {
		accel_power_enabled = true;
	}
	return rc;
#else
	return 0;
#endif
}

static void accel_power_off(void)
{
#if defined(CONFIG_BOARD_T1000_E)
	if (sensor_enable_held) {
		(void)regulator_disable(t1000_sensor_enable);
		sensor_enable_held = false;
	}
#endif
#if HAS_ACCEL_POWER
	if (accel_power_enabled) {
		(void)regulator_disable(accel_power);
		accel_power_enabled = false;
	}
#elif HAS_SC7A20
	/* No power switch: CTRL_REG1 = 0 is the part's power-down mode. */
	(void)i2c_reg_write_byte(i2c, I2C_ADDR_SC7A20, 0x20, 0x00);
#endif
#if defined(CONFIG_BOARD_T1000_E)
	if (sensor_power_held) {
		(void)regulator_disable(t1000_sensor_power);
		sensor_power_held = false;
	}
#endif
}

#if HAS_SC7A20
/* The data rate (400 Hz for the tap detector, 50 Hz otherwise) and the FIFO,
 * emptied by bypass, then streaming. */
static int accel_mode_config(bool tap)
{
	const uint8_t regs[][2] = {
		{ SC7A20_CTRL_REG1, tap ? SC7A20_ODR_400HZ_XYZ : SC7A20_ODR_50HZ_XYZ },
		{ SC7A20_FIFO_CTRL, 0x00 },
		{ SC7A20_CTRL_REG5, SC7A20_FIFO_EN },
		{ SC7A20_FIFO_CTRL, SC7A20_FIFO_STREAM },
	};
	int rc = 0;

	for (size_t i = 0; rc == 0 && i < ARRAY_SIZE(regs); i++) {
		rc = i2c_reg_write_byte(i2c, I2C_ADDR_SC7A20, regs[i][0], regs[i][1]);
	}
	decimation_phase = 0;
	tap_detect_reset(&tapper);
	return rc;
}

static int accel_init(void)
{
	uint8_t whoami = 0;
	int rc;

	rc = accel_power_on();
	if (rc != 0) {
		return rc;
	}
	k_sleep(K_MSEC(10));
	rc = i2c_reg_read_byte(i2c, I2C_ADDR_SC7A20, 0x0F, &whoami);
	if (rc != 0 || whoami != 0x11) {
		LOG_WRN("SC7A20H not found (rc=%d id=0x%02x)", rc, whoami);
		return -ENODEV;
	}
	/* BDU + high resolution + +/-8 g, then the rate and the FIFO. */
	rc = i2c_reg_write_byte(i2c, I2C_ADDR_SC7A20, SC7A20_CTRL_REG4, 0xA8);
	if (rc == 0) {
		rc = accel_mode_config(tap_user != nullptr);
	}
	return rc;
}

/* Samples waiting in the FIFO; one read of OUT_X_L..OUT_Z_H pops one. */
static int accel_pending(uint8_t *count)
{
	uint8_t src;
	int rc = i2c_reg_read_byte(i2c, I2C_ADDR_SC7A20, SC7A20_FIFO_SRC, &src);

	if (rc != 0) {
		return rc;
	}
	if (src & SC7A20_FIFO_OVRN) {
		LOG_WRN("accelerometer FIFO overrun");
	}
	*count = (src & SC7A20_FIFO_EMPTY) ? 0 : (src & SC7A20_FIFO_FSS);
	return 0;
}

static int accel_read_mg(int32_t *x, int32_t *y, int32_t *z)
{
	uint8_t data[6];
	int rc = i2c_burst_read(i2c, I2C_ADDR_SC7A20, 0x28 | BIT(7), data, sizeof(data));
	if (rc != 0) {
		return rc;
	}
	/* 12-bit left-aligned, high resolution, +/-8 g = 4 mg/LSB. */
	*x = ((int16_t)((uint16_t)data[1] << 8 | data[0]) >> 4) * 4;
	*y = ((int16_t)((uint16_t)data[3] << 8 | data[2]) >> 4) * 4;
	*z = ((int16_t)((uint16_t)data[5] << 8 | data[4]) >> 4) * 4;
	return 0;
}
#else
static int qma6100_update_reg(uint8_t reg, uint8_t mask, uint8_t value)
{
	uint8_t current;
	int rc = i2c_reg_read_byte(i2c, I2C_ADDR_QMA6100, reg, &current);

	if (rc != 0) {
		return rc;
	}
	return i2c_reg_write_byte(i2c, I2C_ADDR_QMA6100, reg,
		(current & ~mask) | (value & mask));
}

static int accel_init(void)
{
	uint8_t whoami = 0;
	int rc;

	/* T1000-E powers its I2C rail from P1.6 and the QMA6100P itself from
	 * P1.7.  This order and 20ms settling time match the board reference
	 * firmware. P0.4 is kept high too: it is part of the shared sensor rail. */
	if (!device_is_ready(t1000_sensor_power) ||
	    !device_is_ready(t1000_sensor_enable)) {
		return -ENODEV;
	}
	if (!sensor_power_held) {
		rc = regulator_enable(t1000_sensor_power);
		if (rc != 0) {
			return rc;
		}
		sensor_power_held = true;
	}
	rc = accel_power_on();
	if (rc != 0) {
		return rc;
	}
	if (!sensor_enable_held) {
		rc = regulator_enable(t1000_sensor_enable);
		if (rc != 0) {
			return rc;
		}
		sensor_enable_held = true;
	}
	k_sleep(K_MSEC(20));
	/* The T1000-E QMA6100P can leave SDA low while its rail comes up.  The
	 * nRF TWIM recovery generates the same SCL recovery clocks used by the
	 * reference firmware before probing the sensor. */
	rc = i2c_recover_bus(i2c);
	if (rc != 0) {
		LOG_WRN("QMA6100P I2C recovery failed: %d", rc);
	}
	rc = i2c_reg_read_byte(i2c, I2C_ADDR_QMA6100, 0x00, &whoami);

	if (rc != 0 || whoami != 0x90) {
		LOG_WRN("QMA6100P not found (rc=%d id=0x%02x)", rc, whoami);
		return -ENODEV;
	}

	/* Preserve the board's known-good clock and filter setup.  Explicitly
	 * replacing PM/ODR changed the measured fall waveform on real hardware. */
	rc = i2c_reg_write_byte(i2c, I2C_ADDR_QMA6100, 0x36, 0xB6);
	if (rc == 0) {
		k_sleep(K_MSEC(5));
		rc = i2c_reg_write_byte(i2c, I2C_ADDR_QMA6100, 0x36, 0x00);
	}
	if (rc == 0) {
		k_sleep(K_MSEC(20));
		rc = qma6100_update_reg(0x0F, 0x0F, 0x04); /* +/-8g */
	}
	if (rc == 0) {
		rc = qma6100_update_reg(0x11, BIT(7), BIT(7)); /* active */
	}
	return rc;
}

static int accel_read_mg(int32_t *x, int32_t *y, int32_t *z)
{
	uint8_t data[6];
	int rc = i2c_burst_read(i2c, I2C_ADDR_QMA6100, 0x01, data, sizeof(data));
	if (rc != 0) {
		return rc;
	}
	/* QMA6100P samples are signed 14-bit, left aligned by two bits.
	 * In +/-8 g mode one g is 1024 LSB. */
	int16_t raw_x = (int16_t)(((uint16_t)data[1] << 8 | data[0]) >> 2);
	int16_t raw_y = (int16_t)(((uint16_t)data[3] << 8 | data[2]) >> 2);
	int16_t raw_z = (int16_t)(((uint16_t)data[5] << 8 | data[4]) >> 2);
	if (raw_x & BIT(13)) raw_x |= (int16_t)~0x3FFF;
	if (raw_y & BIT(13)) raw_y |= (int16_t)~0x3FFF;
	if (raw_z & BIT(13)) raw_z |= (int16_t)~0x3FFF;
	*x = (int32_t)raw_x * 1000 / 1024;
	*y = (int32_t)raw_y * 1000 / 1024;
	*z = (int32_t)raw_z * 1000 / 1024;
	return 0;
}

/* No FIFO in use: one sample per tick. */
static int accel_pending(uint8_t *count)
{
	*count = 1;
	return 0;
}

#endif


static void deliver(const struct accel_sample *sample)
{
	for (int i = 0; i < ACCEL_USERS; i++) {
		if (users[i] != nullptr) {
			users[i](sample);
		}
	}
}

static void stream_sample(struct k_work *work)
{
	ARG_UNUSED(work);
	uint8_t count = 0;
	int rc;

	if (!running) {
		return;
	}
	const bool fast = tap_user != nullptr;
	const uint32_t period_us = fast ? FAST_SAMPLE_PERIOD_US : SAMPLE_PERIOD_MS * 1000U;
	const uint8_t every = fast ? FAST_DECIMATION : 1;
	bool tapped = false;

	rc = accel_pending(&count);
	uint32_t now = k_uptime_get_32();

	for (uint8_t i = 0; rc == 0 && i < count; i++) {
		struct accel_sample s;

		rc = accel_read_mg(&s.x, &s.y, &s.z);
		if (rc == 0 && fast) {
			s.t_ms = now - (uint32_t)(count - 1U - i) * period_us / 1000U;
			if (tap_detect_feed(&tapper, s.x, s.y, s.z, s.t_ms) == TAP_DOUBLE) {
				tapped = true;
			}
		}
		if (rc == 0 && decimation_phase == 0) {
			s.t_ms = now - (uint32_t)(count - 1U - i) * period_us / 1000U;
			deliver(&s);
		}
		if (rc == 0) {
			decimation_phase = (uint8_t)((decimation_phase + 1U) % every);
		}
	}
	if (tapped && tap_user != nullptr) {
		tap_user();
	}
	if (rc == 0) {
		consecutive_read_errors = 0;
	} else if (++consecutive_read_errors >= READ_ERRORS_BEFORE_REINIT) {
		/* P1.6 is shared with the ADC front-end.  A transient power or bus
		 * failure must not leave the users silently without samples. */
		LOG_WRN("accelerometer read failed; reinitializing");
		consecutive_read_errors = 0;
		deliver(nullptr);
		available = accel_init() == 0;
	}

	k_work_schedule_for_queue(&accel_wq, &sample_work,
				  K_MSEC(tap_user != nullptr ? FAST_TICK_MS : TICK_MS));
}

static bool any_user(void)
{
	for (int i = 0; i < ACCEL_USERS; i++) {
		if (users[i] != nullptr) {
			return true;
		}
	}
	return tap_user != nullptr;
}

/* Under stream_lock: power the chip up and start the tick, unless running. */
static int stream_up(void)
{
	int rc = 0;

	if (!sample_work_initialized) {
		static const struct k_work_queue_config cfg = { .name = "accel_wq" };

		k_work_queue_init(&accel_wq);
		k_work_queue_start(&accel_wq, accel_wq_stack,
				   K_THREAD_STACK_SIZEOF(accel_wq_stack), ACCEL_WQ_PRIORITY, &cfg);
		k_work_init_delayable(&sample_work, stream_sample);
		sample_work_initialized = true;
	}
	if (!running) {
		if (!device_is_ready(i2c)) {
			rc = -ENODEV;
		} else {
			rc = accel_init();
		}
		available = rc == 0;
		if (rc != 0) {
			accel_power_off();
			return rc;
		}
		consecutive_read_errors = 0;
		running = true;
		k_work_schedule_for_queue(&accel_wq, &sample_work, K_MSEC(TICK_MS));
		LOG_INF("accelerometer stream on");
	}
	return 0;
}

/* Under stream_lock: power the chip down once the last user has gone. */
static void stream_down_if_idle(void)
{
	if (running && !any_user()) {
		running = false;
		struct k_work_sync sync;

		(void)k_work_cancel_delayable_sync(&sample_work, &sync);
		accel_power_off();
		available = false;
		LOG_INF("accelerometer stream off");
	}
}

} // namespace

extern "C" int accel_stream_start(enum accel_user user, accel_sample_fn fn)
{
	if (user >= ACCEL_USERS || fn == nullptr) {
		return -EINVAL;
	}
	k_mutex_lock(&stream_lock, K_FOREVER);
	int rc = stream_up();

	if (rc == 0) {
		users[user] = fn;
	}
	k_mutex_unlock(&stream_lock);
	return rc;
}

extern "C" void accel_stream_stop(enum accel_user user)
{
	if (user >= ACCEL_USERS) {
		return;
	}
	k_mutex_lock(&stream_lock, K_FOREVER);
	users[user] = nullptr;
	stream_down_if_idle();
	k_mutex_unlock(&stream_lock);
}

extern "C" int accel_stream_tap_start(accel_tap_fn fn)
{
#if HAS_SC7A20
	if (fn == nullptr) {
		return -EINVAL;
	}
	k_mutex_lock(&stream_lock, K_FOREVER);
	int rc = stream_up();

	if (rc == 0) {
		tap_user = fn;
		rc = accel_mode_config(true);
		if (rc != 0) {
			tap_user = nullptr;
			(void)accel_mode_config(false);
		}
	}
	if (rc == 0) {
		/* The 60 ms tick from now, not after the 240 ms one already set. */
		k_work_reschedule_for_queue(&accel_wq, &sample_work, K_MSEC(FAST_TICK_MS));
	} else {
		stream_down_if_idle();
	}
	k_mutex_unlock(&stream_lock);
	return rc;
#else
	ARG_UNUSED(fn);
	return -ENOTSUP;
#endif
}

extern "C" void accel_stream_tap_stop(void)
{
#if HAS_SC7A20
	k_mutex_lock(&stream_lock, K_FOREVER);
	if (tap_user != nullptr) {
		tap_user = nullptr;
		if (running) {
			(void)accel_mode_config(false);
		}
		stream_down_if_idle();
	}
	k_mutex_unlock(&stream_lock);
#endif
}

extern "C" int accel_stream_park(void)
{
#if HAS_SC7A20 && !HAS_ACCEL_POWER
	uint8_t whoami = 0;
	int rc = 0;

	k_mutex_lock(&stream_lock, K_FOREVER);
	if (!running) {
		rc = device_is_ready(i2c) ? 0 : -ENODEV;
		if (rc == 0) {
			rc = i2c_reg_read_byte(i2c, I2C_ADDR_SC7A20, 0x0F, &whoami);
		}
		if (rc == 0 && whoami == 0x11) {
			rc = i2c_reg_write_byte(i2c, I2C_ADDR_SC7A20, SC7A20_CTRL_REG1, 0x00);
		}
	}
	k_mutex_unlock(&stream_lock);
	return rc;
#else
	return 0;
#endif
}

extern "C" bool accel_stream_available(void)
{
	return available;
}

extern "C" uint32_t accel_stream_period_ms(void)
{
	return SAMPLE_PERIOD_MS;
}
