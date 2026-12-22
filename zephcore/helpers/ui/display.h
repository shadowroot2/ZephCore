/*
 * ZephCore - Display Abstraction (CFB)
 * Copyright (c) 2025 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Wraps Zephyr's Character Framebuffer (CFB) subsystem with:
 * - Auto-detection from devicetree (any Zephyr-supported display)
 * - Runtime resolution query (supports any size, not just 128x64)
 * - Auto-off timer via k_work_delayable
 * - Simple text/rect drawing API for UI pages
 *
 * All functions prefixed mc_display_ to avoid collision with
 * Zephyr's display_* namespace in <zephyr/drivers/display.h>.
 */

#ifndef ZEPHCORE_DISPLAY_H
#define ZEPHCORE_DISPLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/devicetree.h>

#include "display_charset.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Initialize the display from devicetree.
 * Detects any Zephyr-supported display via:
 *   1. "zephyr,display" chosen node (standard)
 *   2. Legacy nodelabels: sh1106, ssd1306 (backwards compat)
 *
 * Queries actual resolution from driver — no hardcoded dimensions.
 *
 * @return 0 on success, negative errno on failure, -ENODEV if no display
 */
int mc_display_init(void);

/**
 * Get display width in pixels (queried from hardware at init).
 * Returns 0 if display not initialized.
 */
uint16_t mc_display_width(void);

/**
 * Get display height in pixels (queried from hardware at init).
 * Returns 0 if display not initialized.
 */
uint16_t mc_display_height(void);

/**
 * Get active font width in pixels.
 * Returns 0 if display not initialized.
 */
uint8_t mc_display_font_width(void);

/* Switch to the NAV page's larger font for the next draws (and back). */
void mc_display_font_large(bool on);

/**
 * Get active font height in pixels.
 * Returns 0 if display not initialized.
 */
uint8_t mc_display_font_height(void);

/**
 * Turn display on (wake from blanking).
 * Resets the auto-off timer.
 */
void mc_display_on(void);

/**
 * Turn display off (blanking).
 */
void mc_display_off(void);
void mc_display_backlight_off(void);

/**
 * Flash the backlight `times` times (2 toggles each, 150 ms step) and leave
 * it where it was. No-op without a backlight regulator, with the backlight
 * switched off, during a running blink, or at night unless `past_night` (a
 * ringing alarm; it blinks at the night brightness); an explicit
 * mc_display_on/off cancels it. For boards that announce messages with the
 * backlight because they have no buzzer, and for a ringing alarm.
 */
void mc_display_backlight_blink(uint8_t times, bool past_night);

/**
 * @return true if the display is currently on
 */
bool mc_display_is_on(void);

/**
 * @return true if the display is an e-paper (EPD) type.
 * EPD displays have slow refresh (~2s) and use zero power when static,
 * so callers should use longer update intervals and skip blanking.
 */
bool mc_display_is_epd(void);

/* True when the panel carries its own backlight (an e-paper frontlight or
 * similar) that the driver switches with display on/off. */
bool mc_display_has_backlight(void);

/* Color overlay support is compiled only when the devicetree names a raw
 * RGB565 TFT, by the `zephcore,color-tft` chosen node (for a panel in an
 * upstream DTS) or the `tft` nodelabel. Other boards get mono inlines. */
#if DT_HAS_CHOSEN(zephcore_color_tft)
#define MC_DISPLAY_COLOR_NODE DT_CHOSEN(zephcore_color_tft)
#elif DT_NODE_EXISTS(DT_NODELABEL(tft))
#define MC_DISPLAY_COLOR_NODE DT_NODELABEL(tft)
#else
#define MC_DISPLAY_COLOR_NODE DT_INVALID_NODE
#endif

#define MC_DISPLAY_COLOR_PANEL DT_NODE_EXISTS(MC_DISPLAY_COLOR_NODE)

/*
 * The panel node mc_display_init() will bind to, resolved at compile time in
 * the same priority order the runtime lookup uses.  Only needed to ask
 * compile-time questions about the panel; the device handle itself still
 * comes from the runtime lookup.
 */
#if DT_HAS_CHOSEN(zephyr_display)
#define MC_DISPLAY_NODE DT_CHOSEN(zephyr_display)
#elif DT_NODE_EXISTS(DT_NODELABEL(sh1106))
#define MC_DISPLAY_NODE DT_NODELABEL(sh1106)
#elif DT_NODE_EXISTS(DT_NODELABEL(ssd1306))
#define MC_DISPLAY_NODE DT_NODELABEL(ssd1306)
#else
#define MC_DISPLAY_NODE DT_INVALID_NODE
#endif

/*
 * 180-degree rotation support, decided at compile time: an SSD1306/SH1106
 * panel that uses the controller's whole height from page 0 (page-offset 0,
 * height == multiplex-ratio + 1). Other families and windowed panels are
 * excluded on purpose.
 */
#if DT_NODE_HAS_COMPAT(MC_DISPLAY_NODE, solomon_ssd1306) || \
	DT_NODE_HAS_COMPAT(MC_DISPLAY_NODE, sinowealth_sh1106)
#define MC_DISPLAY_ROTATE_SUPPORTED                             \
	(DT_PROP_OR(MC_DISPLAY_NODE, page_offset, 1) == 0 &&        \
	 DT_PROP_OR(MC_DISPLAY_NODE, height, 0) ==                  \
		 DT_PROP_OR(MC_DISPLAY_NODE, multiplex_ratio, 0) + 1)
/* SSD16xx e-paper: the driver's data-entry mode, 180 degrees from the
 * devicetree rotation; the framebuffer layout is the same both ways. */
#elif DT_NODE_HAS_COMPAT(MC_DISPLAY_NODE, solomon_ssd1608) || \
	DT_NODE_HAS_COMPAT(MC_DISPLAY_NODE, solomon_ssd1673) || \
	DT_NODE_HAS_COMPAT(MC_DISPLAY_NODE, solomon_ssd1675a) || \
	DT_NODE_HAS_COMPAT(MC_DISPLAY_NODE, solomon_ssd1680) || \
	DT_NODE_HAS_COMPAT(MC_DISPLAY_NODE, solomon_ssd1681)
#define MC_DISPLAY_ROTATE_SUPPORTED 1
#else
#define MC_DISPLAY_ROTATE_SUPPORTED 0
#endif

/* A board whose backlight is its own switch (an e-paper frontlight): a
 * regulator ("disp_pwr_enable") or a PWM channel ("disp_backlight_pwm", a
 * pwm-leds child, which also dims). Only those show and set a backlight
 * window. */
#define MC_DISPLAY_HAS_BACKLIGHT_PWM DT_NODE_EXISTS(DT_NODELABEL(disp_backlight_pwm))
#define MC_DISPLAY_HAS_BACKLIGHT \
	(DT_NODE_EXISTS(DT_NODELABEL(disp_pwr_enable)) || MC_DISPLAY_HAS_BACKLIGHT_PWM)

/**
 * Brightness of a PWM backlight in percent (1..100), applied live while it is
 * lit and kept for the next time it lights. No-op without a PWM backlight.
 */
void mc_display_set_backlight_pct(uint8_t pct);
uint8_t mc_display_get_backlight_pct(void);

/**
 * Night mode: with it enabled, in the night [start, end) (local minutes
 * since midnight, end < start wraps midnight, equal = no night) the
 * backlight lights at the night brightness (1..100 %, PWM only) and the
 * message blink, charge light, radio flash (zephcore_night_active()) and
 * buzzer stay off. mc_display_backlight_clock() feeds the UTC time it is
 * checked against; until a set clock arrives it is day.
 */
void mc_display_set_night_window(uint16_t start_min, uint16_t end_min);
void mc_display_set_night(bool enabled, uint8_t pct);
bool mc_display_get_night_mode(void);
uint8_t mc_display_get_night_pct(void);
void mc_display_backlight_clock(uint32_t utc_epoch);

/* Charge light (CONFIG_ZEPHCORE_UI_CHARGE_BREATH): true runs the PWM
 * backlight's charge indication while the display is off (not when the
 * backlight is switched off or at night); false ends it and
 * resets its mode. Polled by the caller; no-op without the option. */
void mc_display_backlight_breathe(bool on);
/* The charge light's mode (prefs.charge_light, "bl.charge"). */
#define MC_CHARGE_LIGHT_FADE 0	/* breathing */
#define MC_CHARGE_LIGHT_ON   1	/* lit */
#define MC_CHARGE_LIGHT_OFF  2	/* dark */
void mc_display_set_charge_light(uint8_t mode);
uint8_t mc_display_get_charge_light(void);
/* A charge light is requested (on external power, the option built). */
bool mc_display_charge_light_active(void);

/**
 * Rotate the panel 180 degrees, for cases that mount the screen upside down
 * (e.g. the Meshnology N37E kit for the Wio Tracker L1).
 *
 * Takes effect on the next frame; the caller does not need to redraw.  On
 * panels outside MC_DISPLAY_ROTATE_SUPPORTED this is a no-op that reports
 * the failure instead of pretending to have rotated.
 *
 * @param rotated true for 180 degrees, false for the panel's native orientation
 * @return 0 on success, -ENOTSUP if the panel cannot rotate, -ENODEV if no
 *         display was initialized, or the driver's negative errno
 */
int mc_display_set_rotated(bool rotated);

/**
 * @return true if the panel is currently rotated 180 degrees.
 */
bool mc_display_is_rotated(void);
/* The night of night mode, local minutes (start == end: no night). */
void mc_display_get_night_window(uint16_t *start_min, uint16_t *end_min);

/**
 * @return true when a raw RGB565-capable color panel is available for
 * optional color overlays. Monochrome displays return false.
 */
#if MC_DISPLAY_COLOR_PANEL
bool mc_display_has_color(void);
#else
static inline bool mc_display_has_color(void)
{
	return false;
}
#endif

/**
 * Glyph cell size of the color overlay renderer in pixels.  The 6x8 font
 * is upscaled 1.5x under CONFIG_ZEPHCORE_DISPLAY_LARGE_FONT, so this can
 * differ from the CFB font metrics — layout math for color pages must use
 * these, not mc_display_font_width/height().  On monochrome builds
 * mc_display_color_text() falls back to the CFB path, so these fall back
 * to the CFB metrics too.
 */
#if MC_DISPLAY_COLOR_PANEL
uint8_t mc_display_color_font_width(void);
uint8_t mc_display_color_font_height(void);
#else
static inline uint8_t mc_display_color_font_width(void)
{
	return mc_display_font_width();
}

static inline uint8_t mc_display_color_font_height(void)
{
	return mc_display_font_height();
}
#endif

/**
 * Clear the framebuffer (fill with black).
 * Call before rendering a new frame.
 */
void mc_display_clear(void);

/**
 * Draw text at position.
 *
 * @param x      X position in pixels
 * @param y      Y position in pixels
 * @param text   Null-terminated string
 * @param invert If true, draw black text on white background
 */
void mc_display_text(int x, int y, const char *text, bool invert);

/* Common RGB565 colors for optional color-capable pages. */
#define MC_COLOR_BLACK    0x0000
#define MC_COLOR_WHITE    0xffff
#define MC_COLOR_GREEN    0x07e0
#define MC_COLOR_CYAN     0x07ff
#define MC_COLOR_YELLOW   0xffe0
#define MC_COLOR_ORANGE   0xfd20
#define MC_COLOR_RED      0xf800
#define MC_COLOR_BLUE     0x001f
#define MC_COLOR_GRAY       0x8410  /* true mid-gray — small-TFT gamma may crush it near-black */
#define MC_COLOR_LIGHT_GRAY 0xef7d  /* ~93% white — reads as soft white on small TFTs */

/**
 * Draw text using RGB565 color when supported. On non-color displays this
 * falls back to mc_display_text(..., invert=false).
 *
 * Color overlays are flushed after the normal CFB frame in mc_display_finalize().
 */
#if MC_DISPLAY_COLOR_PANEL
void mc_display_color_text(int x, int y, const char *text, uint16_t color);
#else
static inline void mc_display_color_text(int x, int y, const char *text,
					 uint16_t color)
{
	(void)color;
	mc_display_text(x, y, text, false);
}
#endif

/**
 * Draw a filled rectangle.
 *
 * @param x  Top-left X
 * @param y  Top-left Y
 * @param w  Width
 * @param h  Height
 */
void mc_display_fill_rect(int x, int y, int w, int h);

/**
 * Draw a filled rectangle using RGB565 color when supported. On non-color
 * displays this falls back to mc_display_fill_rect().
 */
#if MC_DISPLAY_COLOR_PANEL
void mc_display_color_fill_rect(int x, int y, int w, int h, uint16_t color);
#else
static inline void mc_display_color_fill_rect(int x, int y, int w, int h,
					      uint16_t color)
{
	(void)color;
	mc_display_fill_rect(x, y, w, h);
}
#endif

/**
 * Draw a horizontal line.
 */
void mc_display_hline(int x, int y, int w);

/**
 * Invert a rectangular region of the framebuffer.
 * Pixels that are on (white) become off (black) and vice versa.
 * Used to create clean dark-background modal overlays.
 */
void mc_display_invert_rect(int x, int y, int w, int h);

/**
 * Draw a monochrome bitmap (Adafruit/Arduino format).
 * MSB first, row-major, 1=foreground.
 * Compatible with Arduino's drawBitmap() and MeshCore icons.h data.
 *
 * @param x      Top-left X position
 * @param y      Top-left Y position
 * @param data   Bitmap data (MSB first, row-major)
 * @param w      Width in pixels
 * @param h      Height in pixels
 */
void mc_display_xbm(int x, int y, const uint8_t *data, int w, int h);

/** Columns a UTF-8 string takes on the panel: one per character. */
int mc_display_text_cols(const char *text);

/**
 * Draw UTF-8 text in the built-in 6x8 font magnified `scale` times: each
 * glyph cell is 6*scale x 8*scale pixels, one per character. Independent of
 * the active CFB font.
 */
void mc_display_text_scaled(int x, int y, const char *text, int scale);

/**
 * ZephCore logo bitmap (128 × 13 px, MSB-first, row-major).
 * Shared by both UI variants' splash screens. Defined in ui_common.c.
 */
#define ZEPHCORE_LOGO_W  128
#define ZEPHCORE_LOGO_H  13
extern const uint8_t zephcore_logo[];

/**
 * Flush the framebuffer to the display hardware.
 * Call after all drawing operations for a frame are complete.
 */
void mc_display_finalize(void);

/**
 * Reset the auto-off timer (called on user interaction).
 */
void mc_display_reset_auto_off(void);
/* Let the auto-off happen now: the backlight goes dark, e-paper keeps its image. */
void mc_display_auto_off_now(void);
/* Light the display for `ms` and then let the auto-off timer take it: a
 * one-shot wake that does not touch the user's screen-off setting. */
void mc_display_on_for(uint32_t ms);

/* The display auto-off window in ms (0 = the backlight never lights).
 * The override set by mc_display_set_auto_off_ms wins over the board's
 * CONFIG_ZEPHCORE_UI_DISPLAY_AUTO_OFF_MS. */
uint32_t mc_display_get_auto_off_ms(void);

/**
 * Override the auto-off timeout (0 = revert to Kconfig default).
 * Call from the UI layer when the user changes the screen-off duration
 * so the Kconfig-driven timer and the UI timer stay in sync.
 */
void mc_display_set_auto_off_ms(uint32_t ms);

/**
 * The lit window "bl on" brings back, for a settings page: the last non-zero
 * auto-off; while the backlight is off, the caller sets it from its prefs
 * (bl_window_ms).
 */
void mc_display_set_auto_off_window_ms(uint32_t ms);
uint32_t mc_display_get_auto_off_window_ms(void);

/**
 * Pin the display (and its backlight) on while held: the auto-off timer
 * never blanks it. Releasing re-arms the timer from now.
 */
void mc_display_set_auto_off_hold(bool hold);

/**
 * EPD-only: force a full panel reset cycle before normal page rendering.
 * No-op on non-EPD displays or when display is not initialized.
 */
void mc_display_epd_full_reset(void);

/**
 * EPD-only: commit the already-rendered framebuffer when the panel was
 * blanked by auto-off.  No-op for non-EPD displays.
 */
void mc_display_epd_commit(void);

/**
 * Get the raw display device pointer.
 * Used by easter egg (Doom) to bypass CFB and write directly.
 * Returns NULL if display not initialized.
 */
const struct device *mc_display_get_device(void);

/**
 * utf8_to_display() + leading-space trim (names are sometimes space-padded
 * to game sort order).
 */
void utf8_to_latin1(char *dst, const char *src, size_t dst_size);

#ifdef __cplusplus
}
#endif

#endif /* ZEPHCORE_DISPLAY_H */
