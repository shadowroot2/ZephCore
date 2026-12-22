/*
 * Aosong AHT10 temperature + humidity sensor
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 */

#define DT_DRV_COMPAT aosong_aht10

#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/logging/log.h>

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

LOG_MODULE_REGISTER(aht10, CONFIG_SENSOR_LOG_LEVEL);

#define AHT10_CMD_RESET       0xBA
#define AHT10_STATUS_BUSY     BIT(7)
#define AHT10_STATUS_CAL      BIT(3)
#define AHT10_FRAME_LEN       6
#define AHT10_MEASURE_MS      80
#define AHT10_RAW_FULL_SCALE  1048576.0f

struct aht10_config {
	struct i2c_dt_spec bus;
};

struct aht10_data {
	uint32_t raw_humidity;
	uint32_t raw_temp;
};

/* Polls until the busy bit clears; the last byte read is left in *status. */
static int aht10_wait_idle(const struct i2c_dt_spec *bus, uint8_t *status)
{
	for (int i = 0; i < 10; i++) {
		if (i2c_read_dt(bus, status, 1) == 0 && !(*status & AHT10_STATUS_BUSY)) {
			return 0;
		}
		k_msleep(10);
	}
	return -EBUSY;
}

static int aht10_sample_fetch(const struct device *dev, enum sensor_channel chan)
{
	const struct aht10_config *cfg = dev->config;
	struct aht10_data *data = dev->data;
	static const uint8_t trigger[] = { 0xAC, 0x33, 0x00 };
	uint8_t f[AHT10_FRAME_LEN];
	int rc;

	if (chan != SENSOR_CHAN_ALL && chan != SENSOR_CHAN_AMBIENT_TEMP &&
	    chan != SENSOR_CHAN_HUMIDITY) {
		return -ENOTSUP;
	}

	rc = i2c_write_dt(&cfg->bus, trigger, sizeof(trigger));
	if (rc < 0) {
		return rc;
	}
	k_msleep(AHT10_MEASURE_MS);
	for (int i = 0; i < 5; i++) {
		rc = i2c_read_dt(&cfg->bus, f, sizeof(f));
		if (rc < 0) {
			return rc;
		}
		if (!(f[0] & AHT10_STATUS_BUSY)) {
			data->raw_humidity = ((uint32_t)f[1] << 12) | ((uint32_t)f[2] << 4) |
					     (f[3] >> 4);
			data->raw_temp = ((uint32_t)(f[3] & 0x0F) << 16) |
					 ((uint32_t)f[4] << 8) | f[5];
			return 0;
		}
		k_msleep(10);
	}
	return -EBUSY;
}

static int aht10_channel_get(const struct device *dev, enum sensor_channel chan,
			     struct sensor_value *val)
{
	struct aht10_data *data = dev->data;

	switch (chan) {
	case SENSOR_CHAN_AMBIENT_TEMP:
		return sensor_value_from_float(val,
			(float)data->raw_temp * 200.0f / AHT10_RAW_FULL_SCALE - 50.0f +
			(float)CONFIG_ZEPHCORE_AHT_TEMP_OFFSET_MILLIC / 1000.0f);
	case SENSOR_CHAN_HUMIDITY:
		return sensor_value_from_float(val,
			(float)data->raw_humidity * 100.0f / AHT10_RAW_FULL_SCALE);
	default:
		return -ENOTSUP;
	}
}

static DEVICE_API(sensor, aht10_api) = {
	.sample_fetch = aht10_sample_fetch,
	.channel_get = aht10_channel_get,
};

/* Adafruit_AHTX0 sequence, as Meshtastic: settle, soft reset, wait for idle,
 * calibrate (0xE1), then require the calibrated bit. */
static int aht10_init(const struct device *dev)
{
	const struct aht10_config *cfg = dev->config;
	static const uint8_t reset = AHT10_CMD_RESET;
	static const uint8_t calibrate[] = { 0xE1, 0x08, 0x00 };
	uint8_t status;

	if (!i2c_is_ready_dt(&cfg->bus)) {
		return -ENODEV;
	}
	k_msleep(20);

	for (int attempt = 0; attempt < 3; attempt++) {
		if (i2c_write_dt(&cfg->bus, &reset, 1) < 0) {
			k_msleep(20);
			continue;
		}
		k_msleep(20);
		(void)aht10_wait_idle(&cfg->bus, &status);
		/* A refused calibration write is tolerated, as Adafruit does. */
		(void)i2c_write_dt(&cfg->bus, calibrate, sizeof(calibrate));
		if (aht10_wait_idle(&cfg->bus, &status) == 0 && (status & AHT10_STATUS_CAL)) {
			LOG_INF("AHT10 at 0x%02x ready, offset %d mC", cfg->bus.addr,
				CONFIG_ZEPHCORE_AHT_TEMP_OFFSET_MILLIC);
			return 0;
		}
		k_msleep(20);
	}
	LOG_DBG("no calibrated AHT10 at 0x%02x", cfg->bus.addr);
	return -ENODEV;
}

#define AHT10_DEFINE(inst)                                                   \
	static struct aht10_data aht10_data_##inst;                          \
	static const struct aht10_config aht10_config_##inst = {             \
		.bus = I2C_DT_SPEC_INST_GET(inst),                           \
	};                                                                   \
	SENSOR_DEVICE_DT_INST_DEFINE(inst, aht10_init, NULL,                 \
				     &aht10_data_##inst, &aht10_config_##inst,\
				     POST_KERNEL, CONFIG_SENSOR_INIT_PRIORITY,\
				     &aht10_api);

DT_INST_FOREACH_STATUS_OKAY(AHT10_DEFINE)

#endif /* DT_HAS_COMPAT_STATUS_OKAY */
