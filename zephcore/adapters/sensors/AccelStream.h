#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One accelerometer sample in mg, stamped with the uptime it was taken at. */
struct accel_sample {
	int32_t x;
	int32_t y;
	int32_t z;
	uint32_t t_ms;
};

/* The stream's users; the chip runs while any of them is started. */
enum accel_user {
	ACCEL_USER_FALL,
	ACCEL_USER_WRIST,
	ACCEL_USER_STEPS,
	ACCEL_USERS
};

/* Called on the stream's own workqueue for every sample, oldest first. A NULL
 * sample means the chip was re-initialised: drop what came before. */
typedef void (*accel_sample_fn)(const struct accel_sample *sample);

/* Start delivering samples to fn. The first user powers the chip up.
 * Returns 0, or a negative errno when the chip cannot be brought up. */
int accel_stream_start(enum accel_user user, accel_sample_fn fn);
/* Stop delivering to the user. The last user powers the chip down. */
void accel_stream_stop(enum accel_user user);
/* A double tap on the chip's own detector (SC7A20), reported on the stream's
 * workqueue. The tap user keeps the chip running like a sample user.
 * -ENOTSUP where the chip has no tap detector. */
typedef void (*accel_tap_fn)(void);
int accel_stream_tap_start(accel_tap_fn fn);
void accel_stream_tap_stop(void);
/* At boot, with no user started: a chip without a power switch of its own
 * (an SC7A20 on a shared rail) that answers its ID is put in power-down, as
 * a warm reboot may have left it sampling. 0, or the bus error. */
int accel_stream_park(void);
/* The chip answered its last initialisation. */
bool accel_stream_available(void);
/* Time between two samples. */
uint32_t accel_stream_period_ms(void);


#ifdef __cplusplus
}
#endif
