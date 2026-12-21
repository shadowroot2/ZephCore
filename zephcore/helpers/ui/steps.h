/*
 * ZephCore - the step counter (UI_STEP_COUNTER)
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Steps since local midnight, in RAM, from the accelerometer stream
 * (helpers/step_counter.h). The setting lives in NodePrefs ("steps"); the
 * mesh thread hands it over with steps_enable() and rolls the day over
 * with steps_tick(), which hands back the day that ended for its report.
 */

#ifndef ZEPHCORE_STEPS_H
#define ZEPHCORE_STEPS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Start or stop counting; the count is kept while stopped. */
void steps_enable(bool on);
/* The setting, on even if the accelerometer did not start. */
bool steps_enabled(void);
uint32_t steps_today(void);
/* The clock, UTC, and the display's offset: a new local day starts at 0.
 * True when the day before it ended while counting: *steps is its count,
 * *day its local day (days since 1970). */
bool steps_tick(uint32_t utc, int16_t tz_minutes, uint32_t *steps, uint32_t *day);

#ifdef __cplusplus
}
#endif

#endif
