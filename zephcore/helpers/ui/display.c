/*
 * ZephCore - Display Abstraction (CFB)
 * Copyright (c) 2025 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Wraps Zephyr's Character Framebuffer (CFB) subsystem.
 * Auto-detects any Zephyr-supported display from devicetree:
 *   1. "zephyr,display" chosen node (standard — works for any display)
 *   2. Legacy nodelabels: sh1106, ssd1306 (backwards compat)
 *
 * Resolution is queried from the driver at runtime — no hardcoded
 * dimensions.  Layout code should use mc_display_width/height().
 *
 * Auto-off timer turns display off after CONFIG_ZEPHCORE_UI_DISPLAY_AUTO_OFF_MS.
 */

#include "display.h"
#include "display_charset.h"
#include "ui_timezone.h"
#include "led_gate.h"
#include <zephyr/sys/iterable_sections.h>
#include "doom_game.h"
#include "pm_sleep_guard.h"

#include <zephyr/device.h>
#include <zephyr/display/cfb.h>

/* The CFB font table lives in an iterable section; declaring its bounds lets
 * this file index it the way cfb.c does (fb->fonts = TYPE_SECTION_START). */
TYPE_SECTION_START_EXTERN(struct cfb_font, cfb_font);
TYPE_SECTION_END_EXTERN(struct cfb_font, cfb_font);
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/regulator.h>
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
#include <zephyr/drivers/pwm.h>
#endif
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>

/* The SSD16xx EPD driver exposes ssd16xx_clear_red_ram() to reset the
 * partial-refresh old-frame reference after a periodic full refresh.  It is
 * only compiled when an SSD16xx-family panel is present in devicetree. */
#define ZEPHCORE_DISPLAY_HAS_SSD16XX \
	(DT_HAS_COMPAT_STATUS_OKAY(solomon_ssd1608) || \
	 DT_HAS_COMPAT_STATUS_OKAY(solomon_ssd1673) || \
	 DT_HAS_COMPAT_STATUS_OKAY(solomon_ssd1675a) || \
	 DT_HAS_COMPAT_STATUS_OKAY(solomon_ssd1680) || \
	 DT_HAS_COMPAT_STATUS_OKAY(solomon_ssd1681))
#if ZEPHCORE_DISPLAY_HAS_SSD16XX
#include <zephyr/display/ssd16xx.h>
#endif

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(zephcore_display, CONFIG_ZEPHCORE_BOARD_LOG_LEVEL);

/* ========== State ========== */

static const struct device *disp_dev;
static bool disp_on;

/* The display goes on or off. No SoC light sleep while it is on: someone is
 * using the UI (devdocs/lld/13-power-management.md, section 13). */
static void disp_set_on(bool on)
{
	if (on == disp_on) {
		return;
	}
	disp_on = on;
	if (on) {
		zc_pm_block_sleep();
	} else {
		zc_pm_unblock_sleep();
	}
}
static bool disp_initialized;
static bool disp_rotated;     /* panel flipped 180 degrees (upside-down mount) */

/* Runtime display geometry (queried from driver) */
static uint16_t disp_width;
static uint16_t disp_height;
static uint8_t  font_w;
static uint8_t  font_h;
static int small_font_idx;
static int large_font_idx;
static int active_font_idx;
static bool     is_epd;       /* true for e-paper displays */

const uint8_t *zephcore_font_6x8_glyph(uint8_t c);

#if MC_DISPLAY_COLOR_PANEL
static bool     has_color;    /* true when a raw RGB565 TFT is available */

#if IS_ENABLED(CONFIG_ZEPHCORE_DISPLAY_LARGE_FONT)
#define COLOR_FONT_SCALE_NUM 3
#define COLOR_FONT_SCALE_DEN 2
#else
#define COLOR_FONT_SCALE_NUM 1
#define COLOR_FONT_SCALE_DEN 1
#endif

#define COLOR_FONT_W (6 * COLOR_FONT_SCALE_NUM / COLOR_FONT_SCALE_DEN)
#define COLOR_FONT_H (8 * COLOR_FONT_SCALE_NUM / COLOR_FONT_SCALE_DEN)

#define COLOR_TEXT_MAX_CHARS 32
#define COLOR_MAX_OPS        72
#define COLOR_MAX_WIDTH      320

enum color_op_type {
	COLOR_OP_TEXT,
	COLOR_OP_RECT,
};

struct color_op {
	enum color_op_type type;
	int16_t x;
	int16_t y;
	int16_t w;
	int16_t h;
	uint16_t color;
	char text[COLOR_TEXT_MAX_CHARS];
};

static struct color_op color_ops[COLOR_MAX_OPS];
static uint8_t color_op_count;
static uint16_t color_line[COLOR_MAX_WIDTH];

static const struct device *color_dev =
	DEVICE_DT_GET_OR_NULL(MC_DISPLAY_COLOR_NODE);
#endif /* MC_DISPLAY_COLOR_PANEL */

/* Optional symmetric inset (pixels).  Shrinks reported width/height and
 * offsets all draw primitives so panels with edge artefacts can hide them
 * behind a clean background margin. */
#define DISP_INSET ((int)CONFIG_ZEPHCORE_DISPLAY_INSET)

/* Optional display backlight regulator (e.g. e-paper frontlight).
 * Boards define a "disp_pwr_enable" regulator-fixed node to gate the
 * backlight circuit.  When present, backlight follows display on/off. */
#if DT_NODE_EXISTS(DT_NODELABEL(disp_pwr_enable))
static const struct device *backlight_reg =
	DEVICE_DT_GET_OR_NULL(DT_NODELABEL(disp_pwr_enable));
#else
static const struct device *backlight_reg;
#endif

static bool backlight_on;

/* Night mode ("nightmode", "bl.night_start" .. "bl.night_end", local time):
 * at night the backlight lights at night_pct and nothing blinks. Off while
 * the clock is not set. */
static bool night_mode;
static bool night;
static uint16_t night_start;
static uint16_t night_end;
static uint32_t backlight_clock_utc;

/* Optional PWM backlight: lit at backlight_pct of full duty, night_pct at
 * night. */
#define CHARGE_BREATH (MC_DISPLAY_HAS_BACKLIGHT_PWM && IS_ENABLED(CONFIG_ZEPHCORE_UI_CHARGE_BREATH))
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
static const struct pwm_dt_spec backlight_pwm =
	PWM_DT_SPEC_GET(DT_NODELABEL(disp_backlight_pwm));
static uint8_t backlight_pct = 100;
static uint8_t night_pct = 10;

static uint8_t lit_pct(void)
{
	return night ? night_pct : backlight_pct;
}
#endif

/* Optional TFT panel VDD regulator (e.g. T114 P0.03).
 * Enabled once before CFB init and never disabled => panel VDD must stay on.
 * Screenless builds omit display.c entirely so this is never called. */
#if DT_NODE_EXISTS(DT_NODELABEL(tft_pwr_enable))
static const struct device *panel_vdd_reg =
	DEVICE_DT_GET_OR_NULL(DT_NODELABEL(tft_pwr_enable));
#else
static const struct device *panel_vdd_reg;
#endif

/* EPD frame change detection (Arduino-style):
 * hash draw calls across a frame and skip hardware flush if unchanged. */
static uint32_t epd_frame_hash;
static uint32_t epd_last_frame_hash = UINT_MAX;

/* Periodic full refresh: count partial refreshes and force a full refresh
 * every CONFIG_ZEPHCORE_DISPLAY_EPD_FULL_REFRESH_INTERVAL frames to clear
 * accumulated e-paper ghosting.  0 = disabled (partial-only). */
static uint32_t epd_partial_count;

static inline void epd_hash_bytes(const void *data, size_t len)
{
	if (!is_epd || !data || len == 0) {
		return;
	}

	const uint8_t *p = (const uint8_t *)data;

	for (size_t i = 0; i < len; i++) {
		/* FNV-1a */
		epd_frame_hash ^= p[i];
		epd_frame_hash *= 16777619u;
	}
}

static inline void epd_hash_u32(uint32_t v)
{
	epd_hash_bytes(&v, sizeof(v));
}

#if MC_DISPLAY_HAS_BACKLIGHT_PWM
static void backlight_pwm_write(bool on)
{
	uint32_t pulse = on ? (uint32_t)((uint64_t)backlight_pwm.period * lit_pct() / 100U) : 0U;
	int err = pwm_set_pulse_dt(&backlight_pwm, pulse);

	if (err) {
		LOG_WRN("backlight PWM: %d", err);
	}
}
#endif

static inline void backlight_set(bool on)
{
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	if (on != backlight_on && pwm_is_ready_dt(&backlight_pwm)) {
		backlight_pwm_write(on);
		backlight_on = on;
	}
#endif
	if (backlight_reg && device_is_ready(backlight_reg) && on != backlight_on) {
		if (on) {
			regulator_enable(backlight_reg);
		} else {
			regulator_disable(backlight_reg);
		}
		backlight_on = on;
	}
}

/* Backlight blink (message notice on boards without a buzzer): an even
 * number of toggles per blink, so the backlight ends where it started. */
static struct k_work_delayable backlight_blink_work;
static uint8_t backlight_blink_toggles_left;
static bool backlight_blink_past_night;

static void backlight_blink_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	if (backlight_blink_toggles_left == 0 || mc_display_get_auto_off_ms() == 0) {
		return;
	}
	if (night && !backlight_blink_past_night) {
		/* Cut short where the display wants it. */
		backlight_blink_toggles_left = 0;
		backlight_set(disp_on);
		return;
	}
	backlight_blink_toggles_left--;
	backlight_set(!backlight_on);
	if (backlight_blink_toggles_left > 0) {
		k_work_reschedule(&backlight_blink_work, K_MSEC(150));
	}
}

void mc_display_backlight_blink(uint8_t times, bool past_night)
{
	if (!disp_initialized || mc_display_get_auto_off_ms() == 0 ||
	    (night && !past_night) || backlight_blink_toggles_left > 0) {
		return;
	}
	backlight_blink_past_night = past_night;
	backlight_blink_toggles_left = (uint8_t)(times * 2U);
	k_work_reschedule(&backlight_blink_work, K_MSEC(150));
}

#if CHARGE_BREATH
/* Charge light: while requested and the display is off, the PWM backlight
 * breathes, stays lit or stays dark — breath_mode, set by
 * mc_display_set_charge_light(). Never while the backlight is switched off
 * or at night. breath_lock orders these writes against
 * the display coming on. */
#define BREATH_STEP_MS  40
#define BREATH_STEPS    60	/* per fade: 2.4 s in, 2.4 s out */
#define BREATH_PAUSE_MS 1000	/* dark between a fade-out and the next fade-in */
#define BREATH_HOLD_MS  1000	/* lit at the top before the fade-out */
static struct k_work_delayable breath_work;
static K_MUTEX_DEFINE(breath_lock);
static bool breath_requested;
static uint8_t breath_phase;
static uint8_t breath_mode = MC_CHARGE_LIGHT_FADE;

static bool breath_may_run(void)
{
	return breath_requested && !disp_on && !backlight_on && !night &&
	       mc_display_get_auto_off_ms() > 0 && pwm_is_ready_dt(&backlight_pwm);
}

static void breath_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	k_mutex_lock(&breath_lock, K_FOREVER);
	if (!breath_may_run()) {
		if (!backlight_on && pwm_is_ready_dt(&backlight_pwm)) {
			(void)pwm_set_pulse_dt(&backlight_pwm, 0);
		}
		k_mutex_unlock(&breath_lock);
		return;
	}
	if (breath_mode != MC_CHARGE_LIGHT_FADE) {
		backlight_pwm_write(breath_mode == MC_CHARGE_LIGHT_ON);
		k_mutex_unlock(&breath_lock);
		return;
	}
	/* Smoothstep s = 3t^2 - 2t^3 (t = i/N, s scaled by N^3), squared for the
	 * eye: slow out of the dark, easing into the top. */
	uint64_t i = breath_phase < BREATH_STEPS ? breath_phase : 2U * BREATH_STEPS - breath_phase;
	uint64_t n3 = (uint64_t)BREATH_STEPS * BREATH_STEPS * BREATH_STEPS;
	uint64_t s = 3U * BREATH_STEPS * i * i - 2U * i * i * i;
	uint32_t pulse = (uint32_t)((uint64_t)backlight_pwm.period * lit_pct() / 100U *
				    s / n3 * s / n3);

	(void)pwm_set_pulse_dt(&backlight_pwm, pulse);
	k_work_reschedule(&breath_work, K_MSEC(i == 0 ? BREATH_PAUSE_MS :
					       i == BREATH_STEPS ? BREATH_HOLD_MS : BREATH_STEP_MS));
	breath_phase = (uint8_t)((breath_phase + 1U) % (2U * BREATH_STEPS));
	k_mutex_unlock(&breath_lock);
}

/* Starts the breath if it may run and is not already running. */
static void breath_kick(void)
{
	if (disp_initialized && breath_may_run() &&
	    !k_work_delayable_is_pending(&breath_work)) {
		breath_phase = 0;
		k_work_reschedule(&breath_work, K_NO_WAIT);
	}
}

/* Ends the charge light with the backlight dark; request cleared. */
static void breath_stop(void)
{
	k_mutex_lock(&breath_lock, K_FOREVER);
	breath_requested = false;
	k_work_cancel_delayable(&breath_work);
	if (!backlight_on && pwm_is_ready_dt(&backlight_pwm)) {
		(void)pwm_set_pulse_dt(&backlight_pwm, 0);
	}
	k_mutex_unlock(&breath_lock);
}
#else
static inline void breath_kick(void) { }
static inline void breath_stop(void) { }
#endif

/* Radio activity on the frontlight of a board without an LED (the board's
 * lora-tx-pwm-led alias names disp_backlight_pwm): lit for the transmit
 * whatever the backlight setting, since it answers to `leds` and night mode
 * (checked by the caller) alone; it only stays out of the way while the backlight or a
 * lit charge light holds the PWM. */
void ui_radio_flash(bool on)
{
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	if (!disp_initialized || backlight_on || !pwm_is_ready_dt(&backlight_pwm)) {
		return;
	}
#if CHARGE_BREATH
	if (breath_may_run() && breath_mode != MC_CHARGE_LIGHT_OFF) {
		return;
	}
#endif
	backlight_pwm_write(on);
#else
	ARG_UNUSED(on);
#endif
}

void mc_display_backlight_breathe(bool on)
{
#if CHARGE_BREATH
	if (!on) {
		if (breath_requested) {
			breath_stop();
		}
		return;
	}
	breath_requested = true;
	breath_kick();
#else
	ARG_UNUSED(on);
#endif
}

void mc_display_set_charge_light(uint8_t mode)
{
#if CHARGE_BREATH
	if (mode > MC_CHARGE_LIGHT_OFF) {
		mode = MC_CHARGE_LIGHT_FADE;
	}
	k_mutex_lock(&breath_lock, K_FOREVER);
	breath_mode = mode;
	breath_phase = 0;
	if (disp_initialized && breath_requested) {
		k_work_reschedule(&breath_work, K_NO_WAIT);
	}
	k_mutex_unlock(&breath_lock);
#else
	ARG_UNUSED(mode);
#endif
}

uint8_t mc_display_get_charge_light(void)
{
#if CHARGE_BREATH
	return breath_mode;
#else
	return MC_CHARGE_LIGHT_FADE;
#endif
}

bool mc_display_charge_light_active(void)
{
#if CHARGE_BREATH
	return disp_initialized && breath_requested;
#else
	return false;
#endif
}

static inline void panel_vdd_enable(void)
{
	if (panel_vdd_reg && device_is_ready(panel_vdd_reg)) {
		regulator_enable(panel_vdd_reg);
	}
}

#if MC_DISPLAY_COLOR_PANEL
static void color_overlay_probe(void)
{
	has_color = false;

	if (!color_dev || color_dev == disp_dev || !device_is_ready(color_dev)) {
		return;
	}

	struct display_capabilities caps;

	display_get_capabilities(color_dev, &caps);
	if ((caps.current_pixel_format == PIXEL_FORMAT_RGB_565 ||
	     caps.current_pixel_format == PIXEL_FORMAT_RGB_565X ||
	     (caps.supported_pixel_formats & (PIXEL_FORMAT_RGB_565 | PIXEL_FORMAT_RGB_565X))) &&
	    !(caps.screen_info & SCREEN_INFO_EPD)) {
		has_color = true;
		LOG_INF("display: color overlay enabled");
	}
}

static bool color_queue(enum color_op_type type, int x, int y, int w, int h,
			const char *text, uint16_t color)
{
	if (!has_color || color_op_count >= COLOR_MAX_OPS) {
		return false;
	}

	struct color_op *op = &color_ops[color_op_count++];

	op->type = type;
	op->x = (int16_t)x;
	op->y = (int16_t)y;
	op->w = (int16_t)w;
	op->h = (int16_t)h;
	op->color = color;
	op->text[0] = '\0';
	if (text) {
		strncpy(op->text, text, sizeof(op->text) - 1);
		op->text[sizeof(op->text) - 1] = '\0';
	}
	return true;
}

static void color_write_rect_now(int x, int y, int w, int h, uint16_t color)
{
	if (!has_color || w <= 0 || h <= 0) {
		return;
	}

	x += DISP_INSET;
	y += DISP_INSET;
	if (x < 0) {
		w += x;
		x = 0;
	}
	if (y < 0) {
		h += y;
		y = 0;
	}
	if (x + w > (int)disp_width) {
		w = (int)disp_width - x;
	}
	if (y + h > (int)disp_height) {
		h = (int)disp_height - y;
	}
	if (w <= 0 || h <= 0) {
		return;
	}
	if (w > COLOR_MAX_WIDTH) {
		w = COLOR_MAX_WIDTH;
	}

	uint16_t be = sys_cpu_to_be16(color);
	for (int i = 0; i < w; i++) {
		color_line[i] = be;
	}

	const struct display_buffer_descriptor desc = {
		.buf_size = (uint32_t)w * 2U,
		.width = (uint16_t)w,
		.height = 1U,
		.pitch = (uint16_t)w,
	};

	for (int row = 0; row < h; row++) {
		display_write(color_dev, (uint16_t)x, (uint16_t)(y + row),
			      &desc, color_line);
	}
}

static void color_write_char_now(int x, int y, uint8_t c, uint16_t color)
{
	uint16_t glyph_buf[COLOR_FONT_W * COLOR_FONT_H];
	const uint8_t *glyph = zephcore_font_6x8_glyph(c);
	uint16_t fg = sys_cpu_to_be16(color);
	uint16_t bg = sys_cpu_to_be16(MC_COLOR_BLACK);

	/* Nearest-neighbour upscale of the 6x8 glyph, mapped dest→src so
	 * every output pixel is written exactly once (a src→dest block copy
	 * with a fractional scale overwrites neighbouring blocks and thins
	 * strokes unevenly). */
	for (int py = 0; py < COLOR_FONT_H; py++) {
		int row = py * COLOR_FONT_SCALE_DEN / COLOR_FONT_SCALE_NUM;

		for (int px = 0; px < COLOR_FONT_W; px++) {
			int col = px * COLOR_FONT_SCALE_DEN / COLOR_FONT_SCALE_NUM;

			glyph_buf[py * COLOR_FONT_W + px] =
				((glyph[col] >> row) & 0x01) ? fg : bg;
		}
	}

	const struct display_buffer_descriptor desc = {
		.buf_size = sizeof(glyph_buf),
		.width = COLOR_FONT_W,
		.height = COLOR_FONT_H,
		.pitch = COLOR_FONT_W,
	};

	display_write(color_dev, (uint16_t)(x + DISP_INSET),
		      (uint16_t)(y + DISP_INSET), &desc, glyph_buf);
}

static void color_write_text_now(int x, int y, const char *text, uint16_t color)
{
	if (!has_color || !text) {
		return;
	}

	for (const char *p = text; *p; p++, x += COLOR_FONT_W) {
		uint8_t c = (uint8_t)*p;

		if (c < 32) {
			c = '?';
		}
		if (x + COLOR_FONT_W > (int)mc_display_width() || y + COLOR_FONT_H > (int)mc_display_height()) {
			break;
		}
		color_write_char_now(x, y, c, color);
	}
}

static void color_ops_reset(void)
{
	color_op_count = 0;
}

static void color_flush_ops(void)
{
	if (!has_color) {
		color_op_count = 0;
		return;
	}

	for (uint8_t i = 0; i < color_op_count; i++) {
		struct color_op *op = &color_ops[i];

		if (op->type == COLOR_OP_RECT) {
			color_write_rect_now(op->x, op->y, op->w, op->h, op->color);
		} else {
			color_write_text_now(op->x, op->y, op->text, op->color);
		}
	}
	color_op_count = 0;
}

#else /* !MC_DISPLAY_COLOR_PANEL */

static void color_overlay_probe(void)
{
}

static void color_ops_reset(void)
{
}

static void color_flush_ops(void)
{
}

#endif /* MC_DISPLAY_COLOR_PANEL */

/* Auto-off work */
static struct k_work_delayable auto_off_work;
static bool auto_off_hold;

/* E-paper off: the controller goes to deep sleep (the image stays); the
 * driver wakes it on the next draw. LLD 11. */
static void epd_sleep(void)
{
#if ZEPHCORE_DISPLAY_HAS_SSD16XX
	if (is_epd) {
		ssd16xx_deep_sleep(disp_dev);
	}
#endif
}

static void auto_off_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	/* Don't blank display while Doom easter egg is playing or while a
	 * hold pins the backlight on (navigation). */
	if (doom_game_is_running() || auto_off_hold) {
		return;
	}
	/* E-paper content persists without power — blanking wastes a full
	 * refresh cycle (~2s) for no benefit.  Just turn off the backlight
	 * and mark display "off" so the next button press triggers
	 * mc_display_on() → backlight restore. */
	if (is_epd) {
		backlight_set(false);
		disp_set_on(false);
		epd_sleep();
		breath_kick();
		return;
	}
	if (disp_on) {
		mc_display_off();
	}
}

/* ========== Early blanking ==========
 * OLED controllers switch the panel on during driver init and show stale
 * VRAM. Send Display OFF right after the driver, before main(). */
static int display_early_blank(void)
{
	const struct device *dev = NULL;

	/* Try standard chosen node first */
#if DT_HAS_CHOSEN(zephyr_display)
	dev = DEVICE_DT_GET_OR_NULL(DT_CHOSEN(zephyr_display));
#endif
	/* Legacy nodelabel fallback */
	if (!dev) {
		dev = DEVICE_DT_GET_OR_NULL(DT_NODELABEL(sh1106));
	}
	if (!dev) {
		dev = DEVICE_DT_GET_OR_NULL(DT_NODELABEL(ssd1306));
	}
	if (dev && device_is_ready(dev)) {
		/* EPD displays are bistable and already show clean white after
		 * driver init's full refresh.  Calling blanking_on here would
		 * leave blanking_on=true so the subsequent blanking_off in
		 * mc_display_init() triggers an extra unnecessary full refresh.
		 * Skip blanking for EPD; OLED still needs it to hide stale VRAM. */
		struct display_capabilities caps;

		display_get_capabilities(dev, &caps);
		if (!(caps.screen_info & SCREEN_INFO_EPD)) {
			display_blanking_on(dev);
		}
	}
	return 0;
}
SYS_INIT(display_early_blank, APPLICATION, 99);

/* ========== Public API ========== */

int mc_display_init(void)
{
	/* Find display device from devicetree.
	 * Priority: zephyr,display chosen > sh1106 nodelabel > ssd1306 nodelabel.
	 * This supports any Zephyr display driver (SSD1306, SH1106, ST7735,
	 * ILI9341, SSD1681 e-ink, etc.) via the standard chosen mechanism. */
#if DT_HAS_CHOSEN(zephyr_display)
	disp_dev = DEVICE_DT_GET_OR_NULL(DT_CHOSEN(zephyr_display));
#endif
	if (!disp_dev) {
		disp_dev = DEVICE_DT_GET_OR_NULL(DT_NODELABEL(sh1106));
	}
	if (!disp_dev) {
		disp_dev = DEVICE_DT_GET_OR_NULL(DT_NODELABEL(ssd1306));
	}

	if (!disp_dev || !device_is_ready(disp_dev)) {
		LOG_INF("no display found - display disabled");
		return -ENODEV;
	}

	/* Query actual resolution from display driver */
	struct display_capabilities caps;

	display_get_capabilities(disp_dev, &caps);
	disp_width = caps.x_resolution;
	disp_height = caps.y_resolution;
	is_epd = (caps.screen_info & SCREEN_INFO_EPD) != 0;

	LOG_INF("display: %ux%u%s", disp_width, disp_height,
		is_epd ? " (e-paper)" : "");
	color_overlay_probe();

	/* OLED: blank before CFB init so stale VRAM isn't visible while we
	 * build the first frame.  EPD: driver init already performed a clean
	 * full refresh — the panel shows white.  Skip blanking to avoid the
	 * extra full refresh that blanking_off would trigger. */
	if (!is_epd) {
		display_blanking_on(disp_dev);
	}

	/* Enable panel VDD before CFB init so the controller is powered
	 * when the init sequence is sent over SPI. */
	panel_vdd_enable();

	/* Initialize CFB */
	int ret = cfb_framebuffer_init(disp_dev);

	if (ret) {
		LOG_ERR("CFB init failed: %d", ret);
		return ret;
	}

	/* Font selection: the smallest height by default; with LARGE_FONT the
	 * smallest font at least 16 high, falling back to the smallest overall.
	 * A font that does not start at ASCII (the 10x16 extension holds only
	 * slots 128-255) is never the panel font — it would tofu every label. */
	const bool want_large = IS_ENABLED(CONFIG_ZEPHCORE_DISPLAY_LARGE_FONT);
	int num_fonts = cfb_get_numof_fonts(disp_dev);

	LOG_DBG("display: %d fonts available", num_fonts);

	int best_idx = -1;
	uint8_t best_h = 255;

	for (int i = 0; i < num_fonts; i++) {
		uint8_t fw = 0, fh = 0;

		cfb_get_font_size(disp_dev, i, &fw, &fh);
		LOG_DBG("  font[%d]: %ux%u", i, fw, fh);
		{
			const struct cfb_font *f = &TYPE_SECTION_START(cfb_font)[i];

			if (f->first_char > ' ') {
				continue;
			}
		}
		if (want_large) {
			if (fh >= 16 && fh < best_h) {
				best_h = fh;
				best_idx = i;
			}
		} else {
			if (fh < best_h) {
				best_h = fh;
				best_idx = i;
			}
		}
	}
	if (best_idx < 0) {
		/* No font satisfied the LARGE_FONT threshold — fall back to
		 * the smallest so we still render something. */
		best_idx = 0;
		best_h = 255;
		for (int i = 0; i < num_fonts; i++) {
			uint8_t fw = 0, fh = 0;

			cfb_get_font_size(disp_dev, i, &fw, &fh);
			{
				const struct cfb_font *f =
					&TYPE_SECTION_START(cfb_font)[i];

				if (f->first_char > ' ') {
					continue;
				}
			}
			if (fh < best_h) {
				best_h = fh;
				best_idx = i;
			}
		}
	}

	/* NAV page font: the largest one that fits a distance line ("99.99 km",
	 * 8 chars) across the panel width. */
	int large_idx = -1;
	{
		uint8_t large_w = 0;

		for (int i = 0; i < num_fonts; i++) {
			uint8_t fw = 0, fh = 0;

			cfb_get_font_size(disp_dev, i, &fw, &fh);
			{
				const struct cfb_font *f =
					&TYPE_SECTION_START(cfb_font)[i];

				if (f->first_char > ' ') {
					continue;
				}
			}
			if ((int)fw * 8 <= (int)mc_display_width() && fw > large_w) {
				large_w = fw;
				large_idx = i;
			}
		}
	}
	if (large_idx < 0) {
		large_idx = best_idx;
	}
	small_font_idx = best_idx;
	large_font_idx = large_idx;
	active_font_idx = best_idx;
	cfb_framebuffer_set_font(disp_dev, best_idx);
	cfb_get_font_size(disp_dev, best_idx, &font_w, &font_h);
	LOG_INF("display: selected font[%d] (%ux%u), NAV font[%d]",
		best_idx, font_w, font_h, large_idx);

	/* CFB inversion no longer needed — Zephyr commit 2374ef62f97 fixed
	 * the MONO10/MONO01 polarity logic in cfb_framebuffer_finalize().
	 * SSD1306 OLED reports MONO01 by default, which CFB now handles
	 * correctly (white pixels on black background) without manual invert. */

	/* E-paper is the exception: the page is white and the ink is black.
	 * ssd16xx reported MONO10 until Zephyr b3150095671, so CFB flipped the
	 * frame for us; it now reports MONO01 (a set RAM bit is a white pixel),
	 * which CFB passes through as white text on a black page.  Keyed on the
	 * reported format so it is a no-op against a driver that still says
	 * MONO10.  mc_display_text()'s invert toggles are relative to this. */
	if (is_epd && caps.current_pixel_format == PIXEL_FORMAT_MONO01) {
		cfb_framebuffer_invert(disp_dev);
	}

	/* Clear CPU-side framebuffer (zeroes the RAM buffer — no SPI transfer). */
	cfb_framebuffer_clear(disp_dev, false);

	/* Unblank the display so the driver uses partial refresh for all
	 * subsequent renders (ssd16xx: partial_refresh = !blanking_on).
	 * OLED: also push a blank frame first to clear stale VRAM.
	 * EPD: skip the frame push — partial refresh will write real content. */
	if (!is_epd) {
		cfb_framebuffer_finalize(disp_dev);
	}
	display_blanking_off(disp_dev);
	backlight_set(true);
	disp_set_on(true);
	disp_initialized = true;

	/* Set up auto-off timer and schedule initial timeout */
	k_work_init_delayable(&auto_off_work, auto_off_handler);
	k_work_init_delayable(&backlight_blink_work, backlight_blink_handler);
#if CHARGE_BREATH
	k_work_init_delayable(&breath_work, breath_handler);
#endif
	mc_display_reset_auto_off();

	LOG_INF("display initialized (%ux%u, font %ux%u)",
		disp_width, disp_height, font_w, font_h);
	return 0;
}

uint16_t mc_display_width(void)
{
	int w = (int)disp_width - 2 * DISP_INSET;

	return (w > 0) ? (uint16_t)w : 0;
}

uint16_t mc_display_height(void)
{
	int h = (int)disp_height - 2 * DISP_INSET;

	return (h > 0) ? (uint16_t)h : 0;
}

uint8_t mc_display_font_width(void)
{
	return font_w;
}

uint8_t mc_display_font_height(void)
{
	return font_h;
}

#if MC_DISPLAY_COLOR_PANEL
uint8_t mc_display_color_font_width(void)
{
	return COLOR_FONT_W;
}

uint8_t mc_display_color_font_height(void)
{
	return COLOR_FONT_H;
}
#endif

void mc_display_on(void)
{
	if (!disp_initialized) {
		return;
	}
	k_work_cancel_delayable(&backlight_blink_work);
	backlight_blink_toggles_left = 0;

#if CHARGE_BREATH
	k_mutex_lock(&breath_lock, K_FOREVER);
	k_work_cancel_delayable(&breath_work);
#endif
	if (!disp_on) {
		/* EPD: content persists (bistable) — no need to unblank,
		 * just restore backlight.  OLED: actually unblank. */
		if (!is_epd) {
			display_blanking_off(disp_dev);
		}
		disp_set_on(true);
	}
	/* A 0 policy keeps the backlight dark forever. The breath left the
	 * PWM at some duty with backlight_on false: write the level. */
#if CHARGE_BREATH
	if (!backlight_on && pwm_is_ready_dt(&backlight_pwm)) {
		backlight_pwm_write(false);
	}
#endif
	backlight_set(mc_display_get_auto_off_ms() > 0);
#if CHARGE_BREATH
	k_mutex_unlock(&breath_lock);
#endif

	mc_display_reset_auto_off();
}

void mc_display_backlight_off(void)
{
	if (disp_initialized) {
		breath_stop();
		backlight_set(false);
	}
}

void mc_display_off(void)
{
	if (!disp_initialized) {
		return;
	}
	k_work_cancel_delayable(&backlight_blink_work);
	breath_stop();

	if (disp_on) {
		display_blanking_on(disp_dev);
		backlight_set(false);
		disp_set_on(false);
	}
}

bool mc_display_is_on(void)
{
	return disp_on;
}

bool mc_display_is_epd(void)
{
	return is_epd;
}

bool mc_display_has_backlight(void)
{
	return backlight_reg != NULL || MC_DISPLAY_HAS_BACKLIGHT_PWM;
}

void mc_display_set_backlight_pct(uint8_t pct)
{
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	backlight_pct = CLAMP(pct, 1U, 100U);
	if (backlight_on && pwm_is_ready_dt(&backlight_pwm)) {
		backlight_pwm_write(true);
	}
#else
	ARG_UNUSED(pct);
#endif
}

static void night_apply(void)
{
	bool now = false;

	if (night_mode && night_start != night_end && backlight_clock_utc > 1735689600U) {
		uint16_t minute = (uint16_t)(ui_local_day_seconds(backlight_clock_utc) / 60U);

		now = ui_minute_in_window(minute, night_start, night_end);
	}
	if (now == night) {
		return;
	}
	night = now;
	zephcore_night_set(now);
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	if (backlight_on && pwm_is_ready_dt(&backlight_pwm)) {
		backlight_pwm_write(true);
	}
#endif
#if CHARGE_BREATH
	if (now && disp_initialized) {
		/* The handler darkens a running charge light. */
		k_work_reschedule(&breath_work, K_NO_WAIT);
	}
#endif
	breath_kick();
}

void mc_display_set_night(bool enabled, uint8_t pct)
{
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	night_pct = CLAMP(pct, 1U, 100U);
	if (night && backlight_on && pwm_is_ready_dt(&backlight_pwm)) {
		backlight_pwm_write(true);
	}
#else
	ARG_UNUSED(pct);
#endif
	night_mode = enabled;
	night_apply();
}

bool mc_display_get_night_mode(void)
{
	return night_mode;
}

uint8_t mc_display_get_night_pct(void)
{
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	return night_pct;
#else
	return 100;
#endif
}

void mc_display_get_night_window(uint16_t *start_min, uint16_t *end_min)
{
	*start_min = night_start;
	*end_min = night_end;
}

void mc_display_set_night_window(uint16_t start_min, uint16_t end_min)
{
	night_start = start_min;
	night_end = end_min;
	night_apply();
}

void mc_display_backlight_clock(uint32_t utc_epoch)
{
	backlight_clock_utc = utc_epoch;
	night_apply();
}

uint8_t mc_display_get_backlight_pct(void)
{
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	return backlight_pct;
#else
	return 100;
#endif
}

int mc_display_set_rotated(bool rotated)
{
#if !MC_DISPLAY_ROTATE_SUPPORTED
	ARG_UNUSED(rotated);
	return -ENOTSUP;
#else
	if (!disp_initialized) {
		return -ENODEV;
	}
	if (rotated == disp_rotated) {
		return 0;
	}

	/* Panel-level remap: the driver rewrites SEGMENT_MAP + COM_OUTPUT_SCAN
	 * and the existing framebuffer contents come back out mirrored on both
	 * axes.  Nothing to redraw, and no cost on subsequent frames. */
	/* Relative to the panel's mounting (the devicetree rotation, in 90-degree
	 * steps: enum display_orientation). */
	const int base = DT_PROP_OR(MC_DISPLAY_NODE, rotation, 0) / 90;
	int ret = display_set_orientation(disp_dev,
					  (enum display_orientation)((base + (rotated ? 2 : 0)) % 4));

	if (ret) {
		LOG_WRN("display rotate %s failed: %d",
			rotated ? "180" : "normal", ret);
		return ret;
	}

	disp_rotated = rotated;
	if (is_epd) {
		/* The panel's old-frame RAM is in the previous order: send the
		 * next frame whatever its hash, through a full refresh. */
		epd_last_frame_hash = UINT_MAX;
		epd_partial_count = CONFIG_ZEPHCORE_DISPLAY_EPD_FULL_REFRESH_INTERVAL > 0 ?
			CONFIG_ZEPHCORE_DISPLAY_EPD_FULL_REFRESH_INTERVAL - 1 : 0;
	}
	LOG_INF("display rotated %s", rotated ? "180" : "normal");
	return 0;
#endif
}

bool mc_display_is_rotated(void)
{
	return disp_rotated;
}

#if MC_DISPLAY_COLOR_PANEL
bool mc_display_has_color(void)
{
	return has_color;
}
#endif

void mc_display_clear(void)
{
	if (!disp_initialized) {
		return;
	}

	color_ops_reset();
	if (is_epd) {
		epd_frame_hash = 2166136261u;
	}
	cfb_framebuffer_clear(disp_dev, false);
}

/* One already-sanitized display slot drawn from whichever font carries it.
 * Zephyr's panel fonts stop at ASCII; slots 128-255 (Cyrillic, Latin-1) come
 * from the ZephCore extension font at the same pitch, so a run of either
 * script sits on one grid.  Returns the advance in pixels. */
static int draw_slot(int x, int y, uint8_t slot)
{
	int idx = 0;
	int best = -1;
	int best_score = -1;
	int w = font_w ? font_w : 1;

	/* Several fonts may carry the slot (the 6x8 master covers 32-255):
	 * prefer the one at the active font's pitch so a mixed string stays
	 * on one grid. */
	STRUCT_SECTION_FOREACH(cfb_font, f) {
		if (slot >= f->first_char && slot <= f->last_char) {
			int score = (f->width == font_w && f->height == font_h)
					? 2
					: 1;

			if (score > best_score) {
				best_score = score;
				best = idx;
			}
		}
		idx++;
	}
	if (best < 0) {
		return w;
	}
	{
		char one[2] = { (char)slot, '\0' };
		uint8_t fw = 0, fh = 0;

		if (cfb_get_font_size(disp_dev, (uint8_t)best, &fw, &fh) == 0) {
			w = fw;
		}
		cfb_framebuffer_set_font(disp_dev, (uint8_t)best);
		cfb_print(disp_dev, one, (int16_t)(x + DISP_INSET),
			  (int16_t)(y + DISP_INSET));
		cfb_framebuffer_set_font(disp_dev, (uint8_t)active_font_idx);
	}
	return w;
}

void mc_display_text(int x, int y, const char *text, bool invert)
{
	char slots[96];
	bool all_ascii = true;
	int i;

	if (!disp_initialized || !text) {
		return;
	}

	if (invert) {
		cfb_framebuffer_invert(disp_dev);
	}

	if (is_epd) {
		epd_hash_u32((uint32_t)x);
		epd_hash_u32((uint32_t)y);
		epd_hash_u32(invert ? 1u : 0u);
		epd_hash_bytes(text, strlen(text));
	}

	/* Unicode -> 8-bit display slots.  Raw UTF-8 would be looked up byte
	 * by byte and land on tofu in every panel font. */
	utf8_to_display(slots, text, sizeof(slots));

	for (i = 0; slots[i] != '\0'; i++) {
		if ((uint8_t)slots[i] >= 128) {
			all_ascii = false;
			break;
		}
	}
	if (all_ascii) {
		/* Common case: one call, the panel's own font, its own wrap. */
		cfb_print(disp_dev, slots, (int16_t)(x + DISP_INSET),
			  (int16_t)(y + DISP_INSET));
	} else {
		for (i = 0; slots[i] != '\0'; i++) {
			uint8_t slot = (uint8_t)slots[i];

			if (slot < 128) {
				/* One glyph at a time: cfb_print runs to the
				 * end of the string, and everything past an
				 * ASCII letter would be looked up in the panel
				 * font's ASCII range and turn to tofu. */
				char one[2] = { (char)slot, '\0' };

				cfb_print(disp_dev, one,
					  (int16_t)(x + DISP_INSET),
					  (int16_t)(y + DISP_INSET));
				x += font_w ? font_w : 1;
			} else {
				x += draw_slot(x, y, slot);
			}
		}
	}

	if (invert) {
		cfb_framebuffer_invert(disp_dev);
	}
}

#if MC_DISPLAY_COLOR_PANEL
void mc_display_color_text(int x, int y, const char *text, uint16_t color)
{
	char slots[96];

	if (!disp_initialized || !text) {
		return;
	}
	/* The colour path draws bytes through the 6x8 glyph table, so it
	 * wants display slots, not UTF-8. */
	utf8_to_display(slots, text, sizeof(slots));

	if (!color_queue(COLOR_OP_TEXT, x, y, 0, 0, slots, color)) {
		mc_display_text(x, y, text, false);
	}
}
#endif

void mc_display_fill_rect(int x, int y, int w, int h)
{
	if (!disp_initialized) {
		return;
	}

	/* CFB doesn't have a native fill_rect, so we draw line by line */
	const int row_clamp = (int)disp_height - DISP_INSET;

	if (is_epd) {
		epd_hash_u32((uint32_t)x);
		epd_hash_u32((uint32_t)y);
		epd_hash_u32((uint32_t)w);
		epd_hash_u32((uint32_t)h);
	}
	for (int row = y + DISP_INSET; row < y + h + DISP_INSET && row < row_clamp; row++) {
		struct cfb_position start = { .x = x + DISP_INSET, .y = row };
		struct cfb_position end = { .x = x + w - 1 + DISP_INSET, .y = row };
		cfb_draw_line(disp_dev, &start, &end);
	}
}

#if MC_DISPLAY_COLOR_PANEL
void mc_display_color_fill_rect(int x, int y, int w, int h, uint16_t color)
{
	if (!disp_initialized) {
		return;
	}

	if (!color_queue(COLOR_OP_RECT, x, y, w, h, NULL, color)) {
		mc_display_fill_rect(x, y, w, h);
	}
}
#endif

void mc_display_hline(int x, int y, int w)
{
	if (!disp_initialized) {
		return;
	}

	struct cfb_position start = { .x = x + DISP_INSET, .y = y + DISP_INSET };
	struct cfb_position end = { .x = x + w - 1 + DISP_INSET, .y = y + DISP_INSET };

	if (is_epd) {
		epd_hash_u32((uint32_t)x);
		epd_hash_u32((uint32_t)y);
		epd_hash_u32((uint32_t)w);
	}
	cfb_draw_line(disp_dev, &start, &end);
}

void mc_display_invert_rect(int x, int y, int w, int h)
{
	if (!disp_initialized) {
		return;
	}
	if (is_epd) {
		/* The band is part of the frame: without it a selection that
		 * moves over the same text leaves the hash unchanged and the
		 * panel never refreshes. */
		epd_hash_u32(0x42414E44u);	/* "BAND" */
		epd_hash_u32((uint32_t)x);
		epd_hash_u32((uint32_t)y);
		epd_hash_u32((uint32_t)w);
		epd_hash_u32((uint32_t)h);
	}
	cfb_invert_area(disp_dev,
		(uint16_t)(x + DISP_INSET), (uint16_t)(y + DISP_INSET),
		(uint16_t)w, (uint16_t)h
	);
}

void mc_display_xbm(int x, int y, const uint8_t *data, int w, int h)
{
	if (!disp_initialized || !data) {
		return;
	}

	/* Adafruit drawBitmap format (MSB first): row-major, bit 7 = leftmost.
	 * This matches the Arduino MeshCore logo data from icons.h.
	 * Each row is padded to byte boundary: bytes_per_row = (w+7)/8 */
	int bytes_per_row = (w + 7) / 8;
	size_t bitmap_len = (size_t)bytes_per_row * (size_t)h;

	if (is_epd) {
		epd_hash_u32((uint32_t)x);
		epd_hash_u32((uint32_t)y);
		epd_hash_u32((uint32_t)w);
		epd_hash_u32((uint32_t)h);
		epd_hash_bytes(data, bitmap_len);
	}

	for (int row = 0; row < h; row++) {
		for (int col = 0; col < w; col++) {
			int byte_idx = row * bytes_per_row + col / 8;
			int bit_idx = 7 - (col % 8);  /* MSB first */

			if (data[byte_idx] & (1 << bit_idx)) {
				struct cfb_position pos = {
					.x = (int16_t)(x + col + DISP_INSET),
					.y = (int16_t)(y + row + DISP_INSET)
				};
				cfb_draw_point(disp_dev, &pos);
			}
		}
	}
}

int mc_display_text_cols(const char *text)
{
	int n = 0;

	for (const char *p = text; p && *p; p++) {
		n += ((unsigned char)*p & 0xC0) != 0x80;
	}
	return n;
}

void mc_display_text_scaled(int x, int y, const char *text, int scale)
{
	char slots[64];

	if (!disp_initialized || !text || scale < 1) {
		return;
	}
	/* UTF-8 to the 8-bit slots the 6x8 master carries (Cyrillic too). */
	utf8_to_display(slots, text, sizeof(slots));

	for (const char *p = slots; *p; p++, x += 6 * scale) {
		const uint8_t *glyph = zephcore_font_6x8_glyph((uint8_t)*p);

		for (int col = 0; col < 6; col++) {
			int row = 0;

			/* One rectangle per vertical run of set pixels. */
			while (row < 8) {
				if (!((glyph[col] >> row) & 0x01)) {
					row++;
					continue;
				}
				int start = row;

				while (row < 8 && ((glyph[col] >> row) & 0x01)) {
					row++;
				}
				mc_display_fill_rect(x + col * scale, y + start * scale,
						     scale, (row - start) * scale);
			}
		}
	}
}

void mc_display_finalize(void)
{
	if (!disp_initialized) {
		return;
	}

	/* Don't let CFB overwrite display while Doom is rendering directly */
	if (doom_game_is_running()) {
		return;
	}

	if (is_epd && epd_frame_hash == epd_last_frame_hash) {
		return;
	}

	const int full_interval = CONFIG_ZEPHCORE_DISPLAY_EPD_FULL_REFRESH_INTERVAL;

	if (is_epd && full_interval > 0 && ++epd_partial_count >= (uint32_t)full_interval) {
		/* Periodic full refresh to clear ghosting: full-refresh the panel to white,
		 * then redraw the current frame as a partial. Going through white is
		 * required. */
		display_blanking_on(disp_dev);
#if ZEPHCORE_DISPLAY_HAS_SSD16XX
		ssd16xx_fill_ram_white(disp_dev);
#endif
		display_blanking_off(disp_dev);
		cfb_framebuffer_finalize(disp_dev);
		epd_partial_count = 0;
		epd_last_frame_hash = epd_frame_hash;
		if (!disp_on) {
			epd_sleep();
		}
		return;
	}

	cfb_framebuffer_finalize(disp_dev);
	color_flush_ops();

	if (is_epd) {
		epd_last_frame_hash = epd_frame_hash;
		/* Drawn while off (e.g. a clock tick): back to sleep. */
		if (!disp_on) {
			epd_sleep();
		}
	}
}

static uint32_t auto_off_ms_override;
static bool auto_off_override_set;	/* 0 is a real value: never light */

/* The lit window "bl on" brings back: the last non-zero auto-off, or what
 * mc_display_set_auto_off_window_ms() says while the backlight is off. */
static uint32_t auto_off_window_ms;

void mc_display_set_auto_off_window_ms(uint32_t ms)
{
	auto_off_window_ms = ms;
}

uint32_t mc_display_get_auto_off_window_ms(void)
{
	return auto_off_window_ms != 0 ? auto_off_window_ms : mc_display_get_auto_off_ms();
}

void mc_display_set_auto_off_ms(uint32_t ms)
{
	auto_off_ms_override = ms;
	auto_off_override_set = true;
	if (ms != 0) {
		auto_off_window_ms = ms;
	}
	if (ms == 0) {
		/* The backlight never lights again. */
		k_work_cancel_delayable(&backlight_blink_work);
		backlight_blink_toggles_left = 0;
		backlight_set(false);
		k_work_cancel_delayable(&auto_off_work);
	} else {
		mc_display_reset_auto_off();
	}
}

uint32_t mc_display_get_auto_off_ms(void)
{
	if (auto_off_override_set) {
		return auto_off_ms_override;
	}
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY_AUTO_OFF_MS
	return CONFIG_ZEPHCORE_UI_DISPLAY_AUTO_OFF_MS;
#else
	return 0;
#endif
}

void mc_display_reset_auto_off(void)
{
	uint32_t timeout;

	if (!disp_initialized) {
		return;
	}
	timeout = mc_display_get_auto_off_ms();
	if (timeout > 0) {
		k_work_reschedule(&auto_off_work, K_MSEC(timeout));
	}
}

void mc_display_auto_off_now(void)
{
	if (disp_initialized) {
		k_work_reschedule(&auto_off_work, K_NO_WAIT);
	}
}

void mc_display_on_for(uint32_t ms)
{
	if (!disp_initialized) {
		return;
	}
	mc_display_on();
	if (ms > 0) {
		/* mc_display_on() armed the normal timeout; replace it with
		 * the one-shot the caller asked for. */
		k_work_reschedule(&auto_off_work, K_MSEC(ms));
	}
}

void mc_display_set_auto_off_hold(bool hold)
{
	auto_off_hold = hold;
	if (!hold) {
		mc_display_reset_auto_off();
	}
}

void mc_display_epd_full_reset(void)
{
	if (!disp_initialized || !is_epd) {
		return;
	}

	/* Force the SSD16xx path back through a full-refresh cycle before
	 * entering steady-state partial updates for page rendering. */
	display_blanking_on(disp_dev);
	display_blanking_off(disp_dev);
	epd_last_frame_hash = UINT_MAX;
	epd_partial_count = 0;

	/* After splash handoff, keep frontlight off; next user interaction
	 * wakes it via mc_display_on(). */
	backlight_set(false);
	disp_set_on(false);
}

void mc_display_epd_commit(void)
{
	if (!disp_initialized || !is_epd) {
		return;
	}

	/* mc_display_off() leaves SSD16xx blanked so an EPD consumes no power.
	 * CFB can still fill the controller RAM while blanked, but cannot update
	 * the physical panel until blanking is released. */
	display_blanking_off(disp_dev);
}

const struct device *mc_display_get_device(void)
{
	return disp_initialized ? disp_dev : NULL;
}

/* ========== UTF-8 to display-charset sanitizer ==========
 *
 * utf8_to_display() lives in display_charset.h (shared with host tests).
 * The 6x8 font hosts the Russian alphabet in slots 128-193 and Latin-1
 * A circumflex..y diaeresis in 194-255 (see cfb_font_0608.c). */

/* Legacy entry point: transcode + trim leading spaces (names are sometimes
 * space-padded to game sort order). */
void utf8_to_latin1(char *dst, const char *src, size_t dst_size)
{
	utf8_to_display(dst, src, dst_size);

	size_t start = 0;
	while (dst[start] == ' ') {
		start++;
	}
	if (start > 0) {
		memmove(dst, dst + start, strlen(dst + start) + 1);
	}
}

void mc_display_font_large(bool on)
{
	if (!disp_initialized) {
		return;
	}
	int idx = on ? large_font_idx : small_font_idx;

	active_font_idx = idx;
	cfb_framebuffer_set_font(disp_dev, idx);
	cfb_get_font_size(disp_dev, idx, &font_w, &font_h);
}
