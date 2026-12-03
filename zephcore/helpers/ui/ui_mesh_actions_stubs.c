/*
 * SPDX-License-Identifier: MIT
 * Weak stubs for the update (DFU/OTA) actions of the button UI.
 *
 * Repeater and room server builds with a display compile ui_task.c and
 * ui_pages.c, which reference these. The real implementations live in
 * ui_mesh_actions.cpp and are linked only for companion builds.
 */

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/kernel.h>
__attribute__((weak)) bool mesh_ble_ota_open(void) { return false; }
__attribute__((weak)) uint32_t mesh_ble_ota_remaining_s(void) { return 0; }
