/*
 * ZephCore - the watch's stopwatch (UI_WATCH)
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * The STOPWATCH page's stopwatch, in RAM, on uptime. Each full minute it
 * runs it flashes the backlight and, on a watch with a buzzer, beeps once;
 * a start or a pause beeps too.
 */

#ifndef ZEPHCORE_STOPWATCH_H
#define ZEPHCORE_STOPWATCH_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void stopwatch_toggle(void);
void stopwatch_reset(void);
uint32_t stopwatch_s(void);
bool stopwatch_running(void);

#ifdef __cplusplus
}
#endif

#endif
