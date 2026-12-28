/*
 * ZephCore - UI Page Renderers
 * Copyright (c) 2025 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Multi-page UI system matching Arduino's ui-new HomeScreen implementation.
 * Each page renders via the display abstraction (any resolution/display type).
 *
 * Layout is resolution-independent — all positions derived from actual
 * display dimensions and font size queried at runtime:
 *   Top bar:    Node name left, battery right
 *   Dots row:   Page indicator dots (centered)
 *   Separator:  Horizontal line
 *   Content:    Page-specific rendering
 */

#include "ui_pages.h"
#include "ui_task.h"
#include "ui_mesh_actions.h"
#include "display.h"
#include "alarm.h"
#ifdef CONFIG_ZEPHCORE_UI_VOICE
#include "buzzer.h"
#endif
#include "stopwatch.h"
#include "steps.h"
#include <helpers/steps_text.h>
#include <helpers/backlight_steps.h>
#include <helpers/buzzer_gate.h>
#include <helpers/led_gate.h>
#include <helpers/tz_offset.h>
#include <helpers/sun_times.h>
#if UI_HAS_FALL
#include <FallDetector.h>
#endif
#include <helpers/ui/ui_timezone.h> /* ZEPHCORE: minute-resolution timezone */
#include <helpers/TrackingMessage.h>

extern bool companion_home_get_point(double *lat, double *lon, bool *saved,
				    const char **name, int *index);
extern bool companion_nav_active(void);

#include <time_sync.h>
#include <ZephyrGPSManager.h>
#include <ZephyrEnvSensors.h>

#include <zephyr/kernel.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(ui_pages, CONFIG_ZEPHCORE_BOARD_LOG_LEVEL);

/* ZephCore logo bitmap is defined in helpers/ui/ui_common.c and shared with
 * the joystick UI's splash. See display.h for declaration. */

/* ========== Layout ========== */
/* Layout is derived from the display and font dimensions at run time. The
 * UPPER_CASE macros call cached display getters.
 *   Row 0..FONT_H-1:  top bar (node name left, battery right)
 *   DOTS_Y..SEP_Y:    page indicator dots + separator line
 *   CONTENT_Y..end:   page-specific content */
/* Full-scale end of the radio page's TX power bar.  The board's configured
 * ceiling when it has one (same symbol CommonCLI clamps "set tx" against),
 * else the common SX126x/LR11xx maximum. */
#ifdef CONFIG_ZEPHCORE_MAX_TX_POWER_DBM
#define TX_POWER_BAR_MAX_DBM  CONFIG_ZEPHCORE_MAX_TX_POWER_DBM
#else
#define TX_POWER_BAR_MAX_DBM  22
#endif

#define FONT_W       mc_display_font_width()
#define FONT_H       mc_display_font_height()
#define DISP_W       mc_display_width()
#define DISP_H       mc_display_height()
#define TOP_BAR_Y    0
#define DOTS_Y       (FONT_H + 2)           /* just below top bar */
#define SEP_Y        (DOTS_Y + 4)           /* below dots */
#define MAX_CHARS    (DISP_W / (FONT_W ? FONT_W : 1))

/* ---- Tiny-panel mode (e.g. 64x32 wristband OLED) ----
 * When the panel is too short for the top bar + page dots + separator, drop
 * that chrome and hand the whole panel to page content, tightening the line
 * spacing so four rows of the 6x8 font fit in 32px.  Auto-detected from the
 * panel height, so 128x64 boards are unaffected.  There is no persistent title
 * bar on tiny panels — the page name is flashed briefly on a page change (see
 * tiny_flash_kick / render_tiny_title). */
static inline bool ui_tiny(void)
{
	return DISP_H < 48;
}

static inline int ui_line_h(void)
{
	return ui_tiny() ? FONT_H : (FONT_H + 2);   /* drop the inter-line gap */
}

static inline int ui_content_y(void)
{
	return ui_tiny() ? 0 : (SEP_Y + 4);         /* full height when tiny */
}

#define LINE_H       (ui_line_h())
#define CONTENT_Y    (ui_content_y())

/* Compact RGB565 palette for small color TFTs.  These are used only through
 * mc_display_has_color(); monochrome displays keep the existing CFB path. */
#define UI_COLOR_BG         MC_COLOR_BLACK
#define UI_COLOR_HEADER_BG  0x2104  /* dark neutral panel */
#define UI_COLOR_TITLE      MC_COLOR_LIGHT_GRAY  /* soft white, slightly recessed vs values */
#define UI_COLOR_LABEL      MC_COLOR_WHITE  /* small-TFT gamma renders mid-gray near-black */
#define UI_COLOR_VALUE      MC_COLOR_WHITE
#define UI_COLOR_OK         MC_COLOR_GREEN
#define UI_COLOR_ACTIVE     UI_COLOR_OK
#define UI_COLOR_WARN       0xffa0
#define UI_COLOR_ERROR      MC_COLOR_RED
#define UI_COLOR_DIM        MC_COLOR_LIGHT_GRAY  /* small-TFT gamma (T114) crushes anything
						  * darker toward black — in person this reads
						  * as a proper gray, not white (PR #62) */
#define UI_COLOR_DISABLED   UI_COLOR_DIM  /* off/disabled states dimmer than values */
#define UI_COLOR_FAINT      0x4208  /* dark structural fills (badge bg, separators, bar tracks) —
				     * decoration, must stay subtle so content pops against it */
#define UI_COLOR_TX         MC_COLOR_ORANGE
#define UI_COLOR_RX         UI_COLOR_OK

/* Glyph cell of the color renderer (display.c upscales the 6x8 font under
 * LARGE_FONT) — NOT the CFB font metrics, which can differ (10x16 vs 9x12). */
#define COLOR_FONT_W  mc_display_color_font_width()
#define COLOR_FONT_H  mc_display_color_font_height()
#define ACTIVITY_GRAPH_SAMPLES 16

/* Vertically center `total` rows of text within the content area and
 * return the y pixel position for row `idx` (0-based).  This replaces
 * the old hand-picked offsets (CONTENT_Y+16, +28, +34, ...) that were
 * calibrated for the 6x8 font and broke when switching to 10x16.
 * Works for any font size / display resolution. */
static inline int centered_row(int idx, int total)
{
	int content_h = (int)DISP_H - CONTENT_Y;
	int used_h = total * LINE_H;
	int top = (content_h - used_h) / 2;

	if (top < 0) {
		top = 0;
	}
	return CONTENT_Y + top + idx * LINE_H;
}

/* The press hint's row ("Press to ...", or the result that stands in for
 * it): the bottom of the panel, centred. */
#define HINT_Y ((int)DISP_H - LINE_H)

/* full where it fits the panel width in font_w columns, else brief. */
static const char *fit_text(const char *full, const char *brief, int font_w)
{
	int n = 0;

	for (const char *p = full; *p != '\0'; p++) {
		n += ((unsigned char)*p & 0xC0) != 0x80;
	}
	return n * font_w <= (int)DISP_W ? full : brief;
}

/* Row idx of total rows centred in the space above the hint row. */
static inline int centered_row_above_hint(int idx, int total)
{
	int top = (HINT_Y - CONTENT_Y - total * LINE_H) / 2;

	if (top < 0) {
		top = 0;
	}
	return CONTENT_Y + top + idx * LINE_H;
}

/* ========== Global State ========== */
static struct ui_state state;

/* Tiny-mode page-title flash: after a page change we show the page name for
 * TINY_FLASH_MS, then re-render into content (there is no persistent bar on
 * tiny panels).  The follow-up render is scheduled by the UI task via
 * ui_pages_flash_remaining_ms(). */
#define TINY_FLASH_MS 1000U
static uint32_t tiny_flash_until;

static void tiny_flash_kick(void)
{
	tiny_flash_until = k_uptime_get_32() + TINY_FLASH_MS;
}

#if MC_DISPLAY_COLOR_PANEL
static uint8_t activity_rx[ACTIVITY_GRAPH_SAMPLES];
static uint8_t activity_tx[ACTIVITY_GRAPH_SAMPLES];
static uint8_t activity_head;
static bool activity_initialized;
static uint32_t activity_last_rx;
static uint32_t activity_last_tx;
static uint32_t activity_last_sample_ms;
#endif

/* ========== Active Pages (role-dependent) ========== */
/* Repeater: minimal pages — status, radio, shutdown.
 * Companion: full page set matching Arduino UI.
 * Navigation walks this array instead of the raw enum. */

#ifdef ZEPHCORE_UI_SERVER
static const enum ui_page active_pages[] = {
	UI_PAGE_STATUS,
	UI_PAGE_RADIO,
#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
	UI_PAGE_BRIDGE,
	UI_PAGE_BRIDGE_INFO,
#endif
#if MC_DISPLAY_HAS_BACKLIGHT
	UI_PAGE_BACKLIGHT,
#endif
#if ZEPHCORE_HAS_LEDS
	UI_PAGE_LEDS,
#endif
#if UI_UPDATE_OTA
	UI_PAGE_OTA,
#endif
#if UI_UPDATE_AVAILABLE
	UI_PAGE_DFU,
#endif
	UI_PAGE_SHUTDOWN,
};
#else
static const enum ui_page active_pages[] = {
	UI_PAGE_MESSAGES,	/* on a watch only without the clock face */
	UI_PAGE_PUBLIC,
#if ZEPHCORE_HAS_GPS
	UI_PAGE_TRACKING, /* ZEPHCORE: safety/tracking pages */
	UI_PAGE_GPS_HOME,
	UI_PAGE_GEO,
	UI_PAGE_SOS,
	UI_PAGE_GPS,
#else
	UI_PAGE_SOS,
#endif
#if UI_STEPS
	UI_PAGE_STEPS,
#endif
#if UI_WATCH
	UI_PAGE_STOPWATCH,
#endif
#if UI_ALARMS
	UI_PAGE_TIMER,
#endif
#if defined(CONFIG_ZEPHCORE_UI_BUZZER) && !UI_WATCH
	UI_PAGE_BUZZER,		/* a watch has it as CLOCK -> Alerts */
#endif
#if UI_WATCH
	UI_PAGE_CLOCK,
#elif MC_DISPLAY_HAS_BACKLIGHT
	UI_PAGE_BACKLIGHT,
#endif
#if ZEPHCORE_HAS_LEDS && !UI_WATCH
	UI_PAGE_LEDS,		/* a watch has it as CLOCK -> Alerts */
#endif
	UI_PAGE_ADVERT,
	UI_PAGE_RECENT,
	UI_PAGE_RADIO,
	UI_PAGE_TRAFFIC,
	UI_PAGE_OFFGRID,
	UI_PAGE_BLUETOOTH,
#ifdef CONFIG_ZEPHCORE_COMPANION_WIFI
	UI_PAGE_WIFI,
#endif
#if UI_UPDATE_OTA
	UI_PAGE_OTA,
#endif
#if UI_UPDATE_AVAILABLE
	UI_PAGE_DFU,
#endif
	UI_PAGE_SHUTDOWN,
};
#endif

#define ACTIVE_PAGE_COUNT ((int)(sizeof(active_pages) / sizeof(active_pages[0])))

/* Whether a listed page is shown: TRACKING, NAV and GEO are left out while
 * the receiver in the devicetree has not answered (state.gps_available), as
 * a board without one does not list them; a watch's MESSAGES while the clock
 * face, which carries its content, is on. */
static bool page_shown(enum ui_page p)
{
#if UI_WATCH
	if (p == UI_PAGE_MESSAGES && state.clock_face_timeout_s != 0) {
		return false;
	}
#endif
#if ZEPHCORE_HAS_GPS && !defined(ZEPHCORE_UI_SERVER)
	if (!state.gps_available &&
	    (p == UI_PAGE_TRACKING || p == UI_PAGE_GPS_HOME || p == UI_PAGE_GEO)) {
		return false;
	}
#else
	ARG_UNUSED(p);
#endif
	return true;
}

/* Current index into active_pages[] */
static int current_page_idx;

/* ========== Helper: local wall clock ==========
 *
 * state.rtc_epoch is ALWAYS UTC.  The timezone offset is applied here, at
 * format time, and nowhere else: shifting the clock itself would read as a
 * backward jump to every timestamp consumer on the node (advert timestamps,
 * the repeater ACL's monotonic gate, MeshTimeSync), and a backward clock is a
 * silent mesh-wide mute.  Never write these values back into state. */
/* The zone the displayed digits are actually in.
 * Static buffer -- every caller is on the UI thread inside ui_pages_render(). */
static const char *tz_label(void)
{
	static char label[10];

	ui_timezone_format_label(label, sizeof(label));
	return label;
}

/* ========== Helper: Top Bar (Node Name + Battery) ========== */

/* One-char tag for where the displayed clock was last freshly synced from
 * (see time_sync_get_source() for the freshness window). Always returns a
 * letter — falls back to 'L' (local) when no recent external sync. */
static char time_source_tag(enum time_sync_source src)
{
	switch (src) {
	case TIME_SYNC_GPS:  return 'G';  /* GPS fix */
	case TIME_SYNC_APP:  return 'A';  /* phone/companion app */
	case TIME_SYNC_WIFI: return 'N';  /* network (SNTP) */
	case TIME_SYNC_MESH: return 'M';  /* mesh time-sync consensus */
	default:             return 'L';  /* local: manual/CLI or stale/none */
	}
}

static void render_top_bar(void)
{
	if (ui_tiny()) {
		return;   /* no room for a bar; page title is flashed on change */
	}

	bool color = mc_display_has_color();
	/* Right side: "HH:MM<S> XX%" — clock (with 1-char source tag) then
	 * battery, right-aligned.  Built first so the node name can be clipped
	 * to the space that remains on the left, preventing overlap. */
	char right[16] = "";
	int pos = 0;

	/* 24h clock from RTC epoch (only if time has been synced).
	 * Before sync, getCurrentTime() returns bare uptime (~seconds),
	 * so check for a sane epoch (after Jan 1 2025 = 1735689600). */
	if (state.rtc_epoch > 1735689600) {
		uint32_t day_sec = ui_local_day_seconds(state.rtc_epoch);
		uint8_t hh = day_sec / 3600;
		uint8_t mm = (day_sec % 3600) / 60;

		/* Source tag: G=GPS, A=app, N=network, L=local (always set). */
		char src = time_source_tag(time_sync_get_source());

		pos = snprintf(right, sizeof(right), "%02u:%02u%c ", hh, mm, src);
	}

	/* Battery percentage */
	if (state.battery_mv > 0) {
		uint8_t pct = state.battery_pct;

		snprintf(right + pos, sizeof(right) - pos, "%u%%", pct);
	}

	int right_x = DISP_W;
	if (right[0]) {
		int fw = color ? COLOR_FONT_W : FONT_W;
		uint16_t batt_color = UI_COLOR_VALUE;

		if (state.battery_mv > 0) {
			uint8_t pct = state.battery_pct;

			batt_color = (pct <= 15) ? UI_COLOR_ERROR :
				     (pct <= 30) ? UI_COLOR_WARN : UI_COLOR_OK;
		}

		right_x = DISP_W - ((int)strlen(right) * fw);
		if (color) {
			mc_display_color_text(right_x, TOP_BAR_Y, right, batt_color);
		} else {
			mc_display_text(right_x, TOP_BAR_Y, right, false);
		}
	}

	/* Node name on the left, clipped to the gap before the right block
	 * (one char-width of padding so it never touches the clock). */
	if (state.node_name[0]) {
		char name[16];
		int fw = color ? COLOR_FONT_W : FONT_W;
		int max_chars = (right_x - fw) / fw;

		if (max_chars > (int)sizeof(name) - 1) {
			max_chars = sizeof(name) - 1;
		}
		if (max_chars < 0) {
			max_chars = 0;
		}
		strncpy(name, state.node_name, max_chars);
		name[max_chars] = '\0';
		if (color) {
			mc_display_color_text(0, TOP_BAR_Y, name, UI_COLOR_TITLE);
		} else {
			mc_display_text(0, TOP_BAR_Y, name, false);
		}
	}
}

/* ========== Helper: Page Indicator Dots ========== */

static void render_page_indicator(void)
{
	if (ui_tiny()) {
		return;   /* no room for dots/separator on a tiny panel */
	}

	/* Centered dots matching Arduino layout:
	 * Each dot spaced 10px apart, centered on screen.
	 * Current page = filled 3x3 block, others = single pixel. */
	bool color = mc_display_has_color();
	int total = 0;
	int dot_spacing = 10;

	for (int i = 0; i < ACTIVE_PAGE_COUNT; i++) {
		total += page_shown(active_pages[i]);
	}
	int total_width = (total - 1) * dot_spacing;
	int start_x = (DISP_W - total_width) / 2;

	for (int i = 0, dot = 0; i < ACTIVE_PAGE_COUNT; i++) {
		if (!page_shown(active_pages[i])) {
			continue;
		}
		int x = start_x + dot++ * dot_spacing;

		if (i == current_page_idx) {
			/* Current page: filled 3x3 block */
			if (color) {
				mc_display_color_fill_rect(x - 2, DOTS_Y - 1, 5, 5,
							   UI_COLOR_ACTIVE);
			} else {
				mc_display_fill_rect(x - 1, DOTS_Y, 3, 3);
			}
		} else {
			/* Other pages: single pixel */
			if (color) {
				mc_display_color_fill_rect(x, DOTS_Y + 1, 1, 1,
							   UI_COLOR_DIM);
			} else {
				mc_display_fill_rect(x, DOTS_Y + 1, 1, 1);
			}
		}
	}

	/* Separator line below dots */
	if (color) {
		mc_display_color_fill_rect(0, SEP_Y, DISP_W, 1, UI_COLOR_FAINT);
	} else {
		mc_display_hline(0, SEP_Y, DISP_W);
	}
}

/* ========== Helper: Center text ========== */

/* Display width in columns: one UTF-8 character per glyph.  A byte count
 * pushes Cyrillic text off its mark — "Отмена" is 12 bytes, 6 columns. */
static inline int text_cols(const char *text)
{
	int n = 0;

	for (const char *p = text; *p != '\0'; p++) {
		if (((unsigned char)*p & 0xC0) != 0x80) {
			n++;
		}
	}
	return n;
}

/* Cuts text after cols columns, on a character boundary. */
static void clip_cols(char *text, int cols)
{
	int n = 0;

	for (char *p = text; *p != '\0'; p++) {
		if (((unsigned char)*p & 0xC0) != 0x80 && n++ == cols) {
			*p = '\0';
			return;
		}
	}
}

static void draw_centered(int y, const char *text)
{
	int len = text_cols(text);
	int x = (DISP_W - (len * FONT_W)) / 2;

	if (x < 0) {
		x = 0;
	}
	mc_display_text(x, y, text, false);
}

/* A mono page's centred rows above the hint, each in the 6x8 font magnified
 * as far as it fits the width (at most 3x) where that is larger than the
 * page font, else in the page font; the block centred between the content
 * top and the hint. The plain rows where the block does not fit. */
static void draw_centered_large(const char *const *rows, int n)
{
	int scale[4];
	int h = 0;

	n = MIN(n, (int)ARRAY_SIZE(scale));
	for (int i = 0; i < n; i++) {
		int s = MIN(3, (int)DISP_W / (MAX(1, text_cols(rows[i])) * 6));

		scale[i] = 6 * s > FONT_W ? s : 0;
		h += (scale[i] ? 8 * scale[i] + 2 : LINE_H) + (i ? 4 : 0);
	}
	if (CONTENT_Y + h > HINT_Y) {
		for (int i = 0; i < n; i++) {
			draw_centered(centered_row_above_hint(i, n), rows[i]);
		}
		return;
	}
	int y = CONTENT_Y + (HINT_Y - CONTENT_Y - h) / 2;

	for (int i = 0; i < n; i++) {
		if (scale[i]) {
			int w = text_cols(rows[i]) * 6 * scale[i] - scale[i];

			mc_display_text_scaled(((int)DISP_W - w) / 2, y + 1, rows[i], scale[i]);
			y += 8 * scale[i] + 2 + 4;
		} else {
			draw_centered(y, rows[i]);
			y += LINE_H + 4;
		}
	}
}

static void draw_centered_color(int y, const char *text, uint16_t color)
{
	int len = text_cols(text);
	int x = (DISP_W - (len * COLOR_FONT_W)) / 2;

	if (x < 0) {
		x = 0;
	}
	mc_display_color_text(x, y, text, color);
}

static void draw_color_segments_at(int x, int y, const char *label,
				   const char *value, uint16_t value_color)
{
	mc_display_color_text(x, y, label, UI_COLOR_LABEL);
	x += text_cols(label) * COLOR_FONT_W;
	mc_display_color_text(x, y, value, value_color);
}

static void draw_color_segments(int y, const char *label,
				const char *value, uint16_t value_color)
{
	draw_color_segments_at(0, y, label, value, value_color);
}

static int color_text_width(const char *text)
{
	return text_cols(text) * COLOR_FONT_W;
}

static void draw_badge(int x, int y, const char *text, uint16_t color)
{
	int w = color_text_width(text) + 4;

	mc_display_color_fill_rect(x, y - 1, w, COLOR_FONT_H + 2, UI_COLOR_FAINT);
	mc_display_color_text(x + 2, y, text, color);
}

static void draw_metric_bar(int x, int y, int w, int h, int value,
			    int max_value, uint16_t color)
{
	if (w <= 0 || h <= 0) {
		return;
	}
	if (max_value <= 0) {
		max_value = 1;
	}
	if (value < 0) {
		value = 0;
	}
	if (value > max_value) {
		value = max_value;
	}

	int filled = (w * value) / max_value;

	mc_display_color_fill_rect(x, y, w, h, UI_COLOR_FAINT);
	if (filled > 0) {
		mc_display_color_fill_rect(x, y, filled, h, color);
	}
}

static void fmt_compact_count(char *buf, size_t len, uint32_t value)
{
	if (value >= 1000000U) {
		snprintf(buf, len, "%luM", (unsigned long)(value / 1000000U));
	} else if (value >= 1000U) {
		snprintf(buf, len, "%luk", (unsigned long)(value / 1000U));
	} else {
		snprintf(buf, len, "%lu", (unsigned long)value);
	}
}

/* Short label for the current LoRa radio state, shared across pages. */
static const char *radio_state_label(void)
{
	return state.lora_tx_active ? "TX" :
	       state.lora_in_rx ? "RX" :
	       state.lora_radio_ready ? "ГОТОВ" : "ЖДЁТ";
}

#ifndef ZEPHCORE_UI_SERVER
/* The transport the app is connected on (BLE first when several are), for the
 * home page. Meaningful only while state.app_connected. */
static const char *link_label(void)
{
	return (state.link_transports & UI_LINK_BLE) ? "BLE" :
	       (state.link_transports & UI_LINK_TCP) ? "WiFi" :
	       (state.link_transports & UI_LINK_USB) ? "USB" : "App";
}
#endif

#ifndef ZEPHCORE_UI_SERVER
/* True when BLE itself has a client (not just some transport). */
static bool ble_link_up(void)
{
	return (state.link_transports & UI_LINK_BLE) != 0;
}
#endif /* !ZEPHCORE_UI_SERVER */

#if MC_DISPLAY_COLOR_PANEL
static uint8_t clamp_activity_delta(uint32_t delta)
{
	return (delta > 15U) ? 15U : (uint8_t)delta;
}

static void sample_activity_graph(void)
{
	uint32_t now = k_uptime_get_32();
	uint32_t rx = state.lora_packets_rx;
	uint32_t tx = state.lora_packets_tx;
	uint32_t rx_delta = 0;
	uint32_t tx_delta = 0;

	if (!activity_initialized) {
		activity_last_rx = rx;
		activity_last_tx = tx;
		activity_last_sample_ms = now;
		activity_initialized = true;
		return;
	}

	if (rx >= activity_last_rx) {
		rx_delta = rx - activity_last_rx;
	}
	if (tx >= activity_last_tx) {
		tx_delta = tx - activity_last_tx;
	}

	/* Age the graph slowly during quiet periods, but do not shift it on
	 * every incidental repaint. Counter wrap/reset simply records zero. */
	if (rx_delta == 0 && tx_delta == 0 &&
	    (now - activity_last_sample_ms) < 5000U) {
		return;
	}

	activity_last_rx = rx;
	activity_last_tx = tx;
	activity_last_sample_ms = now;
	activity_head = (activity_head + 1U) % ACTIVITY_GRAPH_SAMPLES;
	activity_rx[activity_head] = clamp_activity_delta(rx_delta);
	activity_tx[activity_head] = clamp_activity_delta(tx_delta);
}

static void draw_activity_graph(int x, int y, int w, int h)
{
	uint8_t max_v = 0;
	int mid = y + h / 2;
	int col_w = w / ACTIVITY_GRAPH_SAMPLES;

	if (col_w < 1) {
		col_w = 1;
	}

	sample_activity_graph();

	mc_display_color_fill_rect(x, y, w, h, UI_COLOR_BG);
	mc_display_color_fill_rect(x, mid, w, 1, UI_COLOR_FAINT);

	for (int i = 0; i < ACTIVITY_GRAPH_SAMPLES; i++) {
		uint8_t idx = (uint8_t)((activity_head + 1U + i) %
					ACTIVITY_GRAPH_SAMPLES);

		if (activity_rx[idx] > max_v) {
			max_v = activity_rx[idx];
		}
		if (activity_tx[idx] > max_v) {
			max_v = activity_tx[idx];
		}
	}
	if (max_v == 0) {
		mc_display_color_text(x + w - 30, y + 1, "RX", UI_COLOR_RX);
		mc_display_color_text(x + w - 14, y + 1, "TX", UI_COLOR_TX);
		return;
	}

	for (int i = 0; i < ACTIVITY_GRAPH_SAMPLES; i++) {
		uint8_t idx = (uint8_t)((activity_head + 1U + i) %
					ACTIVITY_GRAPH_SAMPLES);
		int bx = x + i * col_w;
		int draw_w = (col_w > 1) ? col_w - 1 : 1;
		int tx_h = ((h / 2 - 1) * activity_tx[idx]) / max_v;
		int rx_h = ((h / 2 - 1) * activity_rx[idx]) / max_v;

		if (tx_h > 0) {
			mc_display_color_fill_rect(bx, mid - tx_h, draw_w, tx_h,
						   UI_COLOR_TX);
		}
		if (rx_h > 0) {
			mc_display_color_fill_rect(bx, mid + 1, draw_w, rx_h,
						   UI_COLOR_RX);
		}
	}

	mc_display_color_text(x + w - 30, y + 1, "RX", UI_COLOR_RX);
	mc_display_color_text(x + w - 14, y + 1, "TX", UI_COLOR_TX);
}
#endif /* MC_DISPLAY_COLOR_PANEL */

/* ========== Page Renderers ========== */

/* ========== Tiny-panel page title (flashed on page change) ========== */

static const char *tiny_page_title(enum ui_page p)
{
	switch (p) {
#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_MESSAGES:  return "СООБЩЕНИЯ";
	case UI_PAGE_PUBLIC:    return "ЧАТЫ";
	case UI_PAGE_RECENT:    return "НЕДАВНИЕ";
#endif /* !ZEPHCORE_UI_SERVER */
	case UI_PAGE_RADIO:     return "РАДИО";
	case UI_PAGE_TRAFFIC:   return "ТРАФИК";
#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_BLUETOOTH: return "BLUETOOTH";
	case UI_PAGE_WIFI:      return "WIFI";
#endif /* !ZEPHCORE_UI_SERVER */
	case UI_PAGE_ADVERT:    return "ADVERT";
#if ZEPHCORE_HAS_GPS
	case UI_PAGE_GPS:       return "GPS";
#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_TRACKING:  return "ТРЕКИНГ";
#endif
#endif
#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_SOS:       return "SOS";
#if ZEPHCORE_HAS_GPS
	case UI_PAGE_GPS_HOME:  return "НАВИГАЦИЯ";
	case UI_PAGE_GEO:       return "ГЕОЗОНА";
#endif
#endif
#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_BUZZER:    return "ЗВУК";
#endif /* !ZEPHCORE_UI_SERVER */
	case UI_PAGE_BACKLIGHT: return "ПОДСВЕТКА";
	case UI_PAGE_LEDS:      return "LEDS";
	case UI_PAGE_SENSORS:   return "ДАТЧИКИ";
#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_OFFGRID:   return "OFFGRID";
#endif /* !ZEPHCORE_UI_SERVER */
	case UI_PAGE_DFU:       return "DFU";
	case UI_PAGE_OTA:       return "OTA";
#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
	case UI_PAGE_BRIDGE:    return "МОСТ";
	case UI_PAGE_BRIDGE_INFO:return "МОСТ ИНФО";
#endif /* CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE */
	case UI_PAGE_SHUTDOWN:  return "ВЫКЛЮЧЕНИЕ";
	case UI_PAGE_STATUS:    return "СТАТУС";
#if UI_WATCH
	case UI_PAGE_CLOCK:     return "НАСТРОЙКИ";
#endif
#if UI_WATCH
	case UI_PAGE_STOPWATCH: return "СЕКУНДОМЕР";
#endif
#if UI_ALARMS
	case UI_PAGE_TIMER:     return "ТАЙМЕР";
#endif
#if UI_STEPS
	case UI_PAGE_STEPS:     return "ШАГИ";
#endif
	default:                return "";
	}
}

static void render_tiny_title(void)
{
	const char *title = tiny_page_title(active_pages[current_page_idx]);
	int rows = (state.battery_mv > 0) ? 2 : 1;

	draw_centered(centered_row(0, rows), title);

	if (state.battery_mv > 0) {
		char buf[8];
		uint8_t pct = state.battery_pct;

		snprintf(buf, sizeof(buf), "%u%%", pct);
		draw_centered(centered_row(1, rows), buf);
	}
}

/*
 * Per-page renderer split: render_<page>() dispatches to render_<page>_mono()
 * or, on an RGB565 panel, render_<page>_color(), which is compiled only when
 * a `tft` node exists (MC_DISPLAY_COLOR_PANEL).
 */
#ifndef ZEPHCORE_UI_SERVER
static void render_messages_mono(void)
{
	/* Centered rows: messages, link, offgrid, uptime. */
	char buf[48];	/* UTF-8 */

	if (ui_tiny()) {
		snprintf(buf, sizeof(buf), "Сообщ:%u", state.msg_count);
		draw_centered(centered_row(0, 3), buf);
		if (state.app_connected) {
			snprintf(buf, sizeof(buf), "%s:подкл", link_label());
		} else {
			snprintf(buf, sizeof(buf), "BLE:%s",
				 state.ble_enabled ? "ожид" : "ВЫКЛ");
		}
		draw_centered(centered_row(1, 3), buf);

		uint32_t up_s = (uint32_t)(k_uptime_get() / 1000);

		snprintf(buf, sizeof(buf), "%uч%02uм",
			 (up_s % 86400) / 3600, (up_s % 3600) / 60);
		draw_centered(centered_row(2, 3), buf);
		return;
	}

	snprintf(buf, sizeof(buf), "Сообщения: %u", state.msg_count);
	draw_centered(centered_row(0, 4), buf);

	if (state.app_connected) {
		snprintf(buf, sizeof(buf), "< Подключено: %s >", link_label());
		draw_centered(centered_row(1, 4), buf);
	} else {
		draw_centered(centered_row(1, 4), "Ожидание приложения");
	}

	snprintf(buf, sizeof(buf), "OFFGRID: %s",
		 state.offgrid_enabled ? "ВКЛ" : "ВЫКЛ");
	draw_centered(centered_row(2, 4), buf);

	uint32_t up_s = (uint32_t)(k_uptime_get() / 1000);
	snprintf(buf, sizeof(buf), "Работа: %uд %uч %uм",
		 up_s / 86400, (up_s % 86400) / 3600, (up_s % 3600) / 60);
	draw_centered(centered_row(3, 4), buf);
}

#if MC_DISPLAY_COLOR_PANEL
static void render_messages_color(void)
{
	char buf[48];	/* UTF-8 */

	snprintf(buf, sizeof(buf), "Сообщения %u", state.msg_count);
	draw_centered_color(centered_row(0, 4), buf,
			    state.msg_count ? UI_COLOR_WARN : UI_COLOR_VALUE);

	if (state.app_connected) {
		snprintf(buf, sizeof(buf), "< Подключено: %s >", link_label());
		draw_centered_color(centered_row(1, 4), buf, UI_COLOR_OK);
	} else {
		draw_centered_color(centered_row(1, 4), "Ожидание приложения",
				    UI_COLOR_DISABLED);
	}

	snprintf(buf, sizeof(buf), "OFFGRID: %s",
		 state.offgrid_enabled ? "ВКЛ" : "ВЫКЛ");
	draw_centered_color(centered_row(2, 4), buf,
			    state.offgrid_enabled ? UI_COLOR_OK : UI_COLOR_VALUE);

	uint32_t up_s = (uint32_t)(k_uptime_get() / 1000);
	snprintf(buf, sizeof(buf), "Работа: %uд %uч %uм",
		 up_s / 86400, (up_s % 86400) / 3600, (up_s % 3600) / 60);
	draw_centered_color(centered_row(3, 4), buf, UI_COLOR_VALUE);
}
#endif /* MC_DISPLAY_COLOR_PANEL */

static void render_messages(void)
{
#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_messages_color();
		return;
	}
#endif
	render_messages_mono();
}

/* ========== PUBLIC feed ========== */

static void render_chat_list(int rows, bool color, uint16_t sel_color,
			     uint16_t val_color, uint16_t warn_color)
{
	int y = CONTENT_Y;
	int n = ui_chat_list_len(&state.chats);
	int shown = 0;
	int first = 0;
	/* The bottom row tells how to open one; the list gets the rest. */
	int list_rows = rows > 1 ? rows - 1 : rows;

	if (n == 0) {
		if (color) {
			draw_centered_color(centered_row(0, 1), "(нет чатов)",
					    UI_COLOR_DISABLED);
		} else {
			draw_centered(centered_row(0, 1), "(нет чатов)");
		}
	} else {
		/* Keep the selection on screen: page the window around it. */
		if (n > list_rows && state.chat_sel >= list_rows) {
			first = state.chat_sel - list_rows + 1;
		}
		for (int i = first; i < n && shown < list_rows; i++, shown++) {
			const struct ui_chat *c = ui_chat_nth(&state.chats, i);
			const char *mark = "";
			char buf[48];
			char count[16] = "";

			if (c == NULL) {
				break;
			}
			/* Private things name themselves: a group, a room.
			 * A direct chat needs no marker — it is just a name. */
			if (c->kind == UI_CHAT_KIND_GROUP) {
				mark = "[G]";
			} else if (c->kind == UI_CHAT_KIND_ROOM) {
				mark = "[R]";
			}
			/* The name is cut so the row, with its unread count,
			 * stays on one line. */
			if (c->unread > 0) {
				snprintf(count, sizeof(count), " (%u)", (unsigned)c->unread);
			}
			snprintf(buf, sizeof(buf), "%s%s", mark, c->name);
			clip_cols(buf, (color ? (int)DISP_W / COLOR_FONT_W : MAX_CHARS) - text_cols(count));
			strncat(buf, count, sizeof(buf) - strlen(buf) - 1);
			if (color) {
				uint16_t col = (i == state.chat_sel &&
						(!UI_FEED_FOCUS || state.feed_focus)) ? sel_color
						: (c->unread > 0 ? warn_color
								 : val_color);

				mc_display_color_text(0, y, buf, col);
			} else {
				mc_display_text(0, y, buf, false);
				if (i == state.chat_sel && (!UI_FEED_FOCUS || state.feed_focus)) {
					/* A selected row is a solid band:
					 * text inverting with the band reads
					 * better on an e-paper than inverted
					 * glyphs alone. */
					mc_display_invert_rect(0, y,
							       (int)DISP_W,
							       LINE_H);
				}
			}
			y += LINE_H;
		}
	}
	if (rows > 1) {
		int bottom_y = (int)DISP_H - LINE_H;
		const char *hint = !UI_HAS_WHEEL ? "Держи - открыть" :
				   state.feed_focus ? "Открыть / E - назад" : "Нажми для выбора";

		if (bottom_y < CONTENT_Y) {
			bottom_y = CONTENT_Y;
		}
		if (color) {
			draw_centered_color(bottom_y, hint, UI_COLOR_DISABLED);
		} else {
			draw_centered(bottom_y, hint);
		}
	}
}

/* The quick-reply picker over the open conversation: the conversation's
 * name centred like in its own view, then the presets and "Отмена",
 * centred, as the last row. */
static void render_qr_picker(int rows, int cols, bool color, uint16_t sel_color,
			     uint16_t val_color)
{
	int y = CONTENT_Y;
	int total = (int)state.qr_count + 1;
	int shown = 0;
	int first = 0;
	int list_rows = rows > 1 ? rows - 1 : rows;
	const struct ui_chat *c = ui_chat_nth(&state.chats, state.chat_sel);
	const char *name = (c != NULL) ? c->name : "";

	if (color) {
		draw_centered_color(y, name, UI_COLOR_TITLE);
	} else {
		draw_centered(y, name);
	}
	y += LINE_H;

	if (total > list_rows && (int)state.qr_sel >= list_rows) {
		first = (int)state.qr_sel - list_rows + 1;
	}
	for (int i = first; i < total && shown < list_rows; i++, shown++) {
		int cancel = (i == (int)state.qr_count);
		const char *text = cancel ? "Отмена" : state.qr_text[i];
		char row[UI_FEED_TEXT_LEN + 8];

		/* A preset past the panel is cut at a word and marked with
		 * "..." so the cut is visible; cfb_print would wrap the
		 * overflow onto the row below. */
		if (text_cols(text) > cols && cols > 3) {
			const char *p = text;

			ui_feed_wrap_row(row, sizeof(row), &p, cols - 3);
			strcat(row, "...");
			text = row;
		}

		if (color) {
			uint16_t col = (i == (int)state.qr_sel) ? sel_color
							       : val_color;

			if (cancel) {
				draw_centered_color(y, text, col);
			} else {
				mc_display_color_text(0, y, text, col);
			}
		} else {
			if (cancel) {
				draw_centered(y, text);
			} else {
				mc_display_text(0, y, text, false);
			}
			if (i == (int)state.qr_sel) {
				mc_display_invert_rect(0, y, (int)DISP_W,
						       LINE_H);
			}
		}
		y += LINE_H;
	}
}

static void render_public_rows(int cols, bool color, uint16_t title_color)
{
	const struct ui_state *s = &state;
	const struct ui_chat *c;
	int rows = (DISP_H - CONTENT_Y) / LINE_H;
	int y = CONTENT_Y;
	int shown = 0;
	int text_rows = rows > 1 ? rows - 1 : 0;	/* the name takes one row */
	struct ui_chat_iter it;
	char row[UI_FEED_TEXT_LEN + 32];

	if (rows <= 0) {
		return;
	}
	/* The quick-reply picker takes the page over the conversation. */
	if (s->qr_open) {
		if (color) {
			render_qr_picker(rows, cols, true, UI_COLOR_ACTIVE,
					 UI_COLOR_VALUE);
		} else {
			render_qr_picker(rows, cols, false, UI_COLOR_VALUE,
					 UI_COLOR_VALUE);
		}
		return;
	}
	/* The page is the conversation list until one is opened, then that
	 * conversation's messages. */
	if (!s->chat_open) {
		if (color) {
			render_chat_list(rows, true, UI_COLOR_ACTIVE,
					 UI_COLOR_VALUE, UI_COLOR_WARN);
		} else {
			render_chat_list(rows, false, UI_COLOR_VALUE,
					 UI_COLOR_VALUE, UI_COLOR_VALUE);
		}
		return;
	}
	c = ui_chat_nth(&state.chats, s->chat_sel);
	if (c == NULL || c->count == 0) {
		if (color) {
			draw_centered_color(centered_row(0, 1), "(нет сообщений)",
					    UI_COLOR_DISABLED);
		} else {
			draw_centered(centered_row(0, 1), "(нет сообщений)");
		}
		return;
	}
	/* The conversation names the page: its own name, centred, above the
	 * messages.  The rows below carry only time and text. */
	if (color) {
		draw_centered_color(y, c->name, UI_COLOR_TITLE);
	} else {
		draw_centered(y, c->name);
	}
	y += LINE_H;
	ui_chat_iter_init(&it, c, s->chat_view, s->rtc_epoch,
			  s->tz_offset_min, cols);
	while (shown < text_rows &&
	       ui_chat_iter_next(&it, row, sizeof(row))) {
		/* A channel message leads with its sender on the time's line:
		 * band it the way a list row is banded, so the message starts
		 * where the band starts. */
		if (color) {
			mc_display_color_text(0, y, row,
					      it.row_is_head ? UI_COLOR_TITLE
							     : title_color);
		} else {
			mc_display_text(0, y, row, false);
		}
		if (it.row_is_head) {
			mc_display_invert_rect(0, y, (int)DISP_W, LINE_H);
		} else if (!color && it.row_time_cols > 0) {
			/* The direct chats run their one-liners together; the
			 * inverted time is the seam between them. */
			mc_display_invert_rect(0, y,
					       it.row_time_cols * FONT_W,
					       LINE_H);
		}
		y += LINE_H;
		shown++;
	}
}

static void render_public(void)
{
	if (mc_display_has_color()) {
		render_public_rows(DISP_W / (COLOR_FONT_W ? COLOR_FONT_W : 1), true,
				   UI_COLOR_VALUE);
		return;
	}
	render_public_rows((int)MAX_CHARS, false, UI_COLOR_VALUE);
}

static void render_recent(void)
{
	if (state.recent_count == 0) {
		if (mc_display_has_color()) {
			draw_centered_color(centered_row(0, 1), "никого не слышно",
					    UI_COLOR_DISABLED);
		} else {
			draw_centered(centered_row(0, 1), "(никого не слышно)");
		}
		return;
	}

	int y = CONTENT_Y;

	for (int i = 0; i < state.recent_count && i < 4; i++) {
		/* age_s is recomputed from RTC timestamps each housekeeping
		 * cycle (~5s), so it's always fresh and monotonic. */
		uint32_t age_s = state.recent[i].age_s;

		/* Format elapsed time */
		char time_str[16];

		if (age_s < 60) {
			snprintf(time_str, sizeof(time_str), "%uс", age_s);
		} else if (age_s < 3600) {
			snprintf(time_str, sizeof(time_str), "%uм", age_s / 60);
		} else if (age_s < 86400) {
			snprintf(time_str, sizeof(time_str), "%uч", age_s / 3600);
		} else {
			snprintf(time_str, sizeof(time_str), "%uд", age_s / 86400);
		}

		/* Name left-aligned, time right-aligned */
		char buf[40];

		snprintf(buf, sizeof(buf), "%-13s %s",
			 state.recent[i].name, time_str);
		if (mc_display_has_color()) {
			uint16_t age_color = (age_s < 300) ? UI_COLOR_OK :
					     (age_s < 3600) ? UI_COLOR_WARN
							    : UI_COLOR_DISABLED;

			mc_display_color_text(0, y, state.recent[i].name,
					      UI_COLOR_VALUE);
			mc_display_color_text(DISP_W - color_text_width(time_str),
					      y, time_str, age_color);
		} else {
			mc_display_text(0, y, buf, false);
		}
		y += LINE_H;
	}
}

#endif /* !ZEPHCORE_UI_SERVER */

static void render_radio_mono(void)
{
	char buf[32];
	int y = CONTENT_Y;
	uint32_t freq_mhz = state.lora_freq_hz / 1000000;
	uint32_t freq_frac = (state.lora_freq_hz % 1000000 + 500) / 1000;
	uint16_t bw_int = state.lora_bw_khz_x10 / 10;
	uint16_t bw_frac = state.lora_bw_khz_x10 % 10;
	const char *packet_state = radio_state_label();
	const char *rx_mode = state.lora_rx_duty_cycle ? "DC" : "CONT";

	if (ui_tiny()) {
		snprintf(buf, sizeof(buf), "%u.%uM", freq_mhz, freq_frac / 100);
		draw_centered(centered_row(0, 3), buf);
		snprintf(buf, sizeof(buf), "SF%u BW%u", state.lora_sf, bw_int);
		draw_centered(centered_row(1, 3), buf);
		snprintf(buf, sizeof(buf), "P%d %s", state.lora_tx_power, rx_mode);
		draw_centered(centered_row(2, 3), buf);
		return;
	}

	if (bw_frac) {
		snprintf(buf, sizeof(buf), "%u.%03u BW%u.%u",
			 freq_mhz, freq_frac, bw_int, bw_frac);
	} else {
		snprintf(buf, sizeof(buf), "%u.%03u BW%u",
			 freq_mhz, freq_frac, bw_int);
	}
	mc_display_text(0, y, buf, false);
	y += LINE_H;

	snprintf(buf, sizeof(buf), "SF%u CR%u SW%02X P%u",
		 state.lora_sf, state.lora_cr, state.lora_sync_word,
		 state.lora_preamble_len);
	mc_display_text(0, y, buf, false);
	y += LINE_H;

	snprintf(buf, sizeof(buf), "TX:%ddBm %s/%s",
		 state.lora_tx_power, packet_state, rx_mode);
	mc_display_text(0, y, buf, false);
	y += LINE_H;

	snprintf(buf, sizeof(buf), "NF%d R%lu T%lu E%lu",
		 state.lora_noise_floor,
		 (unsigned long)state.lora_packets_rx,
		 (unsigned long)state.lora_packets_tx,
		 (unsigned long)state.lora_packets_err);
	mc_display_text(0, y, buf, false);
}

#if MC_DISPLAY_COLOR_PANEL
static void render_radio_color(void)
{
	char buf[32];
	int y = CONTENT_Y;
	uint32_t freq_mhz = state.lora_freq_hz / 1000000;
	uint32_t freq_frac = (state.lora_freq_hz % 1000000 + 500) / 1000;
	uint16_t bw_int = state.lora_bw_khz_x10 / 10;
	uint16_t bw_frac = state.lora_bw_khz_x10 % 10;
	const char *packet_state = radio_state_label();
	const char *rx_mode = state.lora_rx_duty_cycle ? "DC" : "CONT";

	{
		uint16_t state_color = state.lora_tx_active ? UI_COLOR_WARN :
				       state.lora_in_rx ? UI_COLOR_ACTIVE :
				       state.lora_radio_ready ? UI_COLOR_OK
							      : UI_COLOR_DISABLED;
		uint16_t tx_color = UI_COLOR_OK;
		/* Scale the TX bar against the board's hardware ceiling, not
		 * against the current setting — the old max came from APC
		 * (effective vs. configured power) and with APC gone both ends
		 * would be lora_tx_power, pinning the bar permanently full. */
		int max_tx = TX_POWER_BAR_MAX_DBM;
		int badge_x;

		mc_display_color_fill_rect(0, y - 1, DISP_W, COLOR_FONT_H + 2,
					   UI_COLOR_HEADER_BG);
		mc_display_color_text(2, y, "RADIO", UI_COLOR_TITLE);
		badge_x = DISP_W - color_text_width(rx_mode) - 6;
		draw_badge(badge_x, y, rx_mode,
			   state.lora_rx_duty_cycle ? UI_COLOR_WARN : UI_COLOR_ACTIVE);
		badge_x -= color_text_width(packet_state) + 8;
		/* "ГОТОВ"/"ЖДЁТ" where the title leaves room, else RDY/WAIT. */
		if (badge_x < 2 + color_text_width("RADIO") + 4 && !state.lora_tx_active &&
		    !state.lora_in_rx) {
			badge_x += color_text_width(packet_state);
			packet_state = state.lora_radio_ready ? "RDY" : "WAIT";
			badge_x -= color_text_width(packet_state);
		}
		draw_badge(badge_x, y, packet_state, state_color);
		y += LINE_H;

		if (bw_frac) {
			snprintf(buf, sizeof(buf), "%u.%03u BW%u.%u",
				 freq_mhz, freq_frac, bw_int, bw_frac);
		} else {
			snprintf(buf, sizeof(buf), "%u.%03u BW%u",
				 freq_mhz, freq_frac, bw_int);
		}
		draw_color_segments(y, "RF ", buf, UI_COLOR_VALUE);
		y += LINE_H;

		snprintf(buf, sizeof(buf), "SF%u CR%u SW%02X P%u",
			 state.lora_sf, state.lora_cr, state.lora_sync_word,
			 state.lora_preamble_len);
		draw_color_segments(y, "LoRa ", buf, UI_COLOR_VALUE);
		y += LINE_H;

		snprintf(buf, sizeof(buf), "%ddBm", state.lora_tx_power);
		draw_color_segments(y, "TX ", buf, tx_color);
		draw_metric_bar(DISP_W - 50, y + 2, 48, 5, state.lora_tx_power,
				max_tx, tx_color);
		y += LINE_H;

		char rx_count[6];
		char tx_count[6];
		char err_count[6];

		fmt_compact_count(rx_count, sizeof(rx_count), state.lora_packets_rx);
		fmt_compact_count(tx_count, sizeof(tx_count), state.lora_packets_tx);
		fmt_compact_count(err_count, sizeof(err_count), state.lora_packets_err);
		snprintf(buf, sizeof(buf), "NF%d R%s T%s E%s",
			 state.lora_noise_floor, rx_count, tx_count, err_count);
		draw_color_segments(y, "PKT ", buf,
				    state.lora_packets_err ? UI_COLOR_ERROR
							   : UI_COLOR_VALUE);
		return;
	}
}
#endif /* MC_DISPLAY_COLOR_PANEL */

static void render_radio(void)
{
#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_radio_color();
		return;
	}
#endif
	render_radio_mono();
}

static void render_traffic_mono(void)
{
	char rx_count[6];
	char tx_count[6];
	char err_count[6];
	char buf[32];
	int y = CONTENT_Y;

	fmt_compact_count(rx_count, sizeof(rx_count), state.lora_packets_rx);
	fmt_compact_count(tx_count, sizeof(tx_count), state.lora_packets_tx);
	fmt_compact_count(err_count, sizeof(err_count), state.lora_packets_err);

	draw_centered(y, "Трафик");
	y += LINE_H;

	snprintf(buf, sizeof(buf), "RX:%s TX:%s", rx_count, tx_count);
	mc_display_text(0, y, buf, false);
	y += LINE_H;

	if (state.lora_packets_err > 0) {
		snprintf(buf, sizeof(buf), "ОШИБ:%s", err_count);
		mc_display_text(0, y, buf, false);
	}
}

#if MC_DISPLAY_COLOR_PANEL
static void render_traffic_color(void)
{
	char rx_count[6];
	char tx_count[6];
	char err_count[6];
	char buf[32];
	int y = CONTENT_Y;
	int graph_y;
	int graph_h;
	int x;

	fmt_compact_count(rx_count, sizeof(rx_count), state.lora_packets_rx);
	fmt_compact_count(tx_count, sizeof(tx_count), state.lora_packets_tx);
	fmt_compact_count(err_count, sizeof(err_count), state.lora_packets_err);

	mc_display_color_fill_rect(0, y - 1, DISP_W, COLOR_FONT_H + 2,
				   UI_COLOR_HEADER_BG);
	mc_display_color_text(2, y, "ТРАФИК", UI_COLOR_TITLE);
	if (state.lora_packets_err > 0) {
		snprintf(buf, sizeof(buf), "E %s", err_count);
		mc_display_color_text(DISP_W - color_text_width(buf), y, buf,
				      UI_COLOR_ERROR);
	}
	y += LINE_H;

	x = 0;
	mc_display_color_text(x, y, "RX ", UI_COLOR_LABEL);
	x += 3 * COLOR_FONT_W;
	mc_display_color_text(x, y, rx_count, UI_COLOR_RX);
	x += color_text_width(rx_count) + 10;
	mc_display_color_text(x, y, "TX ", UI_COLOR_LABEL);
	x += 3 * COLOR_FONT_W;
	mc_display_color_text(x, y, tx_count, UI_COLOR_TX);

	graph_y = y + LINE_H + 2;
	graph_h = (int)DISP_H - graph_y - 2;
	if (graph_h < 16) {
		graph_h = 16;
	}
	draw_activity_graph(2, graph_y, DISP_W - 4, graph_h);
}
#endif /* MC_DISPLAY_COLOR_PANEL */

static void render_traffic(void)
{
#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color() && DISP_W >= 120 && DISP_H >= 64) {
		render_traffic_color();
		return;
	}
#endif
	render_traffic_mono();
}

#ifndef ZEPHCORE_UI_SERVER
static void render_bluetooth_mono(void)
{
	const char *row = !state.ble_enabled ? "BLE: ВЫКЛ" :
			  ble_link_up() ? "BLE: подключен" : "BLE: ожидание";

	draw_centered_large(&row, 1);
	draw_centered(HINT_Y, state.ble_enabled ? "Выключить Bluetooth" : "Включить Bluetooth");
}

#if MC_DISPLAY_COLOR_PANEL
static void render_bluetooth_color(void)
{
	int y = CONTENT_Y;
	uint16_t color = !state.ble_enabled ? UI_COLOR_DISABLED :
			 ble_link_up() ? UI_COLOR_OK : UI_COLOR_WARN;

	draw_badge(0, y, "BLE", color);
	mc_display_color_text(32, y,
			      !state.ble_enabled ? "ВЫКЛ" :
			      ble_link_up() ? "подключен" : "ожидание",
			      color);
	draw_centered_color(HINT_Y,
			    state.ble_enabled ? "Выключить Bluetooth"
					      : "Включить Bluetooth",
			    UI_COLOR_VALUE);
}
#endif /* MC_DISPLAY_COLOR_PANEL */

static void render_bluetooth(void)
{
#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_bluetooth_color();
		return;
	}
#endif
	render_bluetooth_mono();
}

#ifdef CONFIG_ZEPHCORE_COMPANION_WIFI
/* WiFi page: state, network, and the address the app connects to. */
static void render_wifi_mono(void)
{
	char buf[24];

	if (!state.wifi_enabled) {
		draw_centered(centered_row_above_hint(0, 1), "WiFi: ВЫКЛ");
		draw_centered(HINT_Y, "Включить WiFi");
		return;
	}
	draw_centered(HINT_Y, "Выключить WiFi");
	if (state.wifi_state == UI_WIFI_OFF) {
		draw_centered(centered_row_above_hint(0, 2), "WiFi: ВКЛ");
		draw_centered(centered_row_above_hint(1, 2), "Сеть не задана");
		return;
	}
	if (state.wifi_state == UI_WIFI_JOINING) {
		draw_centered(centered_row_above_hint(0, 2), "WiFi: подключение");
		draw_centered(centered_row_above_hint(1, 2), state.wifi_ssid);
		return;
	}

	draw_centered(centered_row_above_hint(0, 3), state.wifi_ssid);
	snprintf(buf, sizeof(buf), "%s:%u", state.wifi_ip, state.wifi_port);
	draw_centered(centered_row_above_hint(1, 3), buf);
	draw_centered(centered_row_above_hint(2, 3),
		      (state.link_transports & UI_LINK_TCP) ? "Приложение: есть"
							    : "Приложение: нет");
}

#if MC_DISPLAY_COLOR_PANEL
static void render_wifi_color(void)
{
	int y = CONTENT_Y;
	char buf[24];
	uint16_t color = !state.wifi_enabled ? UI_COLOR_DISABLED :
			 state.wifi_state == UI_WIFI_UP ? UI_COLOR_OK :
			 state.wifi_state == UI_WIFI_JOINING ? UI_COLOR_WARN :
			 UI_COLOR_LABEL;

	draw_badge(0, y, "WiFi", color);
	mc_display_color_text(color_text_width("WiFi") + 8, y,
			      !state.wifi_enabled ? "ВЫКЛ" :
			      state.wifi_state == UI_WIFI_UP ? "подключен" :
			      state.wifi_state == UI_WIFI_JOINING ? "подключение" : "ВЫКЛ",
			      color);
	y += LINE_H + (FONT_H / 4);

	if (!state.wifi_enabled) {
		draw_centered_color(HINT_Y, "Включить WiFi", UI_COLOR_VALUE);
		return;
	}
	draw_centered_color(HINT_Y, "Выключить WiFi", UI_COLOR_VALUE);
	if (state.wifi_state == UI_WIFI_OFF) {
		draw_centered_color(y, "Сеть не задана", UI_COLOR_LABEL);
		return;
	}
	draw_color_segments(y, "SSID ", state.wifi_ssid, UI_COLOR_VALUE);
	y += LINE_H;
	if (state.wifi_state == UI_WIFI_JOINING) {
		return;
	}
	snprintf(buf, sizeof(buf), "%s:%u", state.wifi_ip, state.wifi_port);
	draw_color_segments(y, "IP   ", buf, UI_COLOR_VALUE);
	y += LINE_H;
	draw_color_segments(y, "Прил ",
			    (state.link_transports & UI_LINK_TCP) ? "есть" : "нет",
			    (state.link_transports & UI_LINK_TCP) ? UI_COLOR_OK
								  : UI_COLOR_DISABLED);
}
#endif /* MC_DISPLAY_COLOR_PANEL */

static void render_wifi(void)
{
#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_wifi_color();
		return;
	}
#endif
	render_wifi_mono();
}
#endif /* CONFIG_ZEPHCORE_COMPANION_WIFI */
#endif /* !ZEPHCORE_UI_SERVER */

static void render_advert_mono(void)
{
	/* Check for recent "Sent!" feedback (show for 2 seconds) */
	uint32_t now = k_uptime_get_32();
	bool just_sent = (state.advert_sent_time > 0 &&
			  (now - state.advert_sent_time) < 2000);

	static const char *const rows[] = { "Advert соседям", "(2 нажатия: Flood)" };

	draw_centered_large(rows, 2);

	if (just_sent) {
		draw_centered(HINT_Y, state.advert_was_flood ?
			      fit_text("> Flood отправлен! <", "Flood отправлен!", FONT_W) :
			      fit_text(">>> Отправлен! <<<", "Отправлен!", FONT_W));
	} else {
		draw_centered(HINT_Y, "Нажми для отправки");
	}
}

#if MC_DISPLAY_COLOR_PANEL
static void render_advert_color(void)
{
	uint32_t now = k_uptime_get_32();
	bool just_sent = (state.advert_sent_time > 0 &&
			  (now - state.advert_sent_time) < 2000);
	int y = CONTENT_Y;

	draw_badge(0, y, "ADV", just_sent ? UI_COLOR_OK : UI_COLOR_ACTIVE);
	mc_display_color_text(32, y, "Advert соседям", UI_COLOR_VALUE);
	y += LINE_H + (FONT_H / 2);
	draw_centered_color(y, "2 нажатия: Flood", UI_COLOR_LABEL);

	if (just_sent) {
		draw_centered_color(HINT_Y,
				    state.advert_was_flood ? "Flood отправлен!" : "Отправлен!",
				    UI_COLOR_OK);
	} else {
		draw_centered_color(HINT_Y, "Нажми для отправки", UI_COLOR_VALUE);
	}
}
#endif /* MC_DISPLAY_COLOR_PANEL */

static void render_advert(void)
{
#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_advert_color();
		return;
	}
#endif
	render_advert_mono();
}

/* ZEPHCORE: safety and periodic location pages. */
#ifndef ZEPHCORE_UI_SERVER
static void render_sos_mono(void)
{
	uint32_t now = k_uptime_get_32();
	bool recent = state.sos_sent_time > 0 &&
		(now - state.sos_sent_time) < 2000;

	/* Large where it fits: the verb, then SOS at twice its size, both as far
	 * as the width allows, centred between the content top and the hint. */
	const char *verb = state.sos_waiting_fix ? "Отменить" : "Отправить";
	int s1 = MIN(3, (int)DISP_W / (text_cols(verb) * 6));
	int s2 = MIN(2 * s1, (int)DISP_W / (3 * 6));
	int h = 8 * s1 + 4 + 7 * s2;

	if (s1 >= 2 && CONTENT_Y + h <= HINT_Y - LINE_H) {
		int y = CONTENT_Y + (HINT_Y - CONTENT_Y - h) / 2;
		int w1 = text_cols(verb) * 6 * s1 - s1;
		int w2 = 3 * 6 * s2 - s2;

		mc_display_text_scaled(((int)DISP_W - w1) / 2, y, verb, s1);
		mc_display_text_scaled(((int)DISP_W - w2) / 2, y + 8 * s1 + 4, "SOS", s2);
	} else {
		draw_centered(centered_row_above_hint(0, 1),
			      state.sos_waiting_fix ? "Отменить SOS" : "Отправить SOS");
	}
	if (state.sos_waiting_fix) {
		draw_centered(HINT_Y, "Нажми для отмены");
	} else if (recent) {
		draw_centered(HINT_Y, state.sos_send_failed ? "SOS ОШИБКА!" :
			      fit_text("> SOS ОТПРАВЛЕН! <", "SOS ОТПРАВЛЕН!", FONT_W));
	} else {
		draw_centered(HINT_Y, "Нажми для отправки");
	}
}

#if MC_DISPLAY_COLOR_PANEL
static void render_sos_color(void)
{
	uint32_t now = k_uptime_get_32();
	bool recent = state.sos_sent_time > 0 &&
		(now - state.sos_sent_time) < 2000;
	int y = CONTENT_Y;

	draw_badge(0, y, "SOS", state.sos_waiting_fix ? UI_COLOR_WARN : UI_COLOR_ERROR);
	mc_display_color_text(32, y, "Сигнал бедствия", UI_COLOR_VALUE);
	if (state.sos_waiting_fix) {
		draw_centered_color(HINT_Y, "Нажми для отмены", UI_COLOR_WARN);
	} else if (recent) {
		draw_centered_color(HINT_Y, state.sos_send_failed ? "SOS ОШИБКА!" : "SOS ОТПРАВЛЕН!",
				    state.sos_send_failed ? UI_COLOR_ERROR : UI_COLOR_OK);
	} else {
		draw_centered_color(HINT_Y, "Нажми для отправки", UI_COLOR_VALUE);
	}
}
#endif

static void render_sos(void)
{
#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_sos_color();
		return;
	}
#endif
	render_sos_mono();
}

#endif /* !ZEPHCORE_UI_SERVER */
#if ZEPHCORE_HAS_GPS
/* A coordinate in 1e-7 degrees as "-43.24112" (5 decimals, ~1 m). */
static int coord_e7_str(char *buf, size_t len, int32_t e7)
{
	uint32_t a = e7 < 0 ? (uint32_t)-(int64_t)e7 : (uint32_t)e7;

	return snprintf(buf, len, "%s%u.%05u", e7 < 0 ? "-" : "", (unsigned)(a / 10000000U),
			(unsigned)(a % 10000000U / 100U));
}

#ifndef ZEPHCORE_UI_SERVER
/* The page's rows: "Трекинг:", the group (cut to the panel width with
 * "...", never wrapped), its privacy and the interval. */
#define TRACKING_ROWS 4

/* A blank row after "Трекинг:" where it fits with the rows above the hint. */
static int tracking_gap(void)
{
	return CONTENT_Y + (TRACKING_ROWS + 1) * LINE_H <= HINT_Y ? LINE_H : 0;
}

/* The press hint, where the rows leave the bottom row free. */
static bool tracking_hint_fits(int y)
{
	return y <= HINT_Y;
}

/* "Группа: <name>" in cols columns: a long name is cut with "...". */
static void tracking_group_line(char *buf, size_t len, int cols)
{
	const char *name = state.tracking_group;
	int avail = cols - text_cols("Группа: ");
	char cut[sizeof(state.tracking_group)];

	if (text_cols(name) > avail && avail > 3) {
		int n = 0;
		size_t i = 0;

		for (; name[i] != '\0'; i++) {
			if (((unsigned char)name[i] & 0xC0) != 0x80 && n++ == avail - 3) {
				break;
			}
		}
		if (i > sizeof(cut) - 4) {
			i = sizeof(cut) - 4;
		}
		memcpy(cut, name, i);
		strcpy(cut + i, "...");
		name = cut;
	}
	snprintf(buf, len, "Группа: %s", name);
}

/* "Интервал: 5 мин", "1 час", "2 часа", "5 часов", "1 ч 30 мин". */
static void tracking_interval_line(char *buf, size_t len)
{
	unsigned int m = state.tracking_interval_minutes;
	unsigned int h = m / 60U;

	if (m < 60U) {
		snprintf(buf, len, "Интервал: %u мин", m);
	} else if (m % 60U != 0) {
		snprintf(buf, len, "Интервал: %u ч %u мин", h, m % 60U);
	} else {
		unsigned int d = h % 10U;
		bool teen = h % 100U >= 11U && h % 100U <= 14U;

		snprintf(buf, len, "Интервал: %u %s", h,
			 !teen && d == 1U ? "час" :
			 !teen && d >= 2U && d <= 4U ? "часа" : "часов");
	}
}

static void render_tracking_mono(void)
{
	char buf[56];
	int y = CONTENT_Y;

	snprintf(buf, sizeof(buf), "Трекинг: %s",
		 state.tracking_enabled ? "ВКЛ" : "ВЫКЛ");
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	y += tracking_gap();
	tracking_group_line(buf, sizeof(buf), MAX_CHARS);
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "Тип: %s",
		 state.tracking_private ? "приватная" : "публичная");
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	tracking_interval_line(buf, sizeof(buf));
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	if (tracking_hint_fits(y)) {
		draw_centered(HINT_Y, state.tracking_enabled ?
			      "Выключить трекинг" : "Включить трекинг");
	}
}

#if MC_DISPLAY_COLOR_PANEL
static void render_tracking_color(void)
{
	char buf[56];
	int y = CONTENT_Y;

	snprintf(buf, sizeof(buf), "Трекинг: %s",
		 state.tracking_enabled ? "ВКЛ" : "ВЫКЛ");
	mc_display_color_text(0, y, buf,
		state.tracking_enabled ? UI_COLOR_OK : UI_COLOR_LABEL);
	y += LINE_H;
	y += tracking_gap();
	tracking_group_line(buf, sizeof(buf), DISP_W / COLOR_FONT_W);
	mc_display_color_text(0, y, buf, UI_COLOR_LABEL);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "Тип: %s",
		 state.tracking_private ? "приватная" : "публичная");
	mc_display_color_text(0, y, buf, UI_COLOR_LABEL);
	y += LINE_H;
	tracking_interval_line(buf, sizeof(buf));
	mc_display_color_text(0, y, buf, UI_COLOR_LABEL);
	y += LINE_H;
	if (tracking_hint_fits(y)) {
		draw_centered_color(HINT_Y,
				    state.tracking_enabled ? "Выключить трекинг" : "Включить трекинг",
				    UI_COLOR_VALUE);
	}
}
#endif

#if ZEPHCORE_HAS_GPS
/* The GEO page: the toggle and the zone (centre, radius, where we are). */
/* A distance as the GEO page writes it: "420 м", "3.4 км", "30 км". */
static void geo_meters_str(char *buf, size_t len, int32_t m)
{
	if (m < 1000) {
		snprintf(buf, len, "%d м", (int)m);
	} else if (m < 10000) {
		snprintf(buf, len, "%d.%d км", (int)(m / 1000), (int)((m % 1000) / 100));
	} else {
		snprintf(buf, len, "%d км", (int)(m / 1000));
	}
}

static void render_geo(void)
{
	char lines[5][32];
	char d[16];
	int n = 0;
	bool color = mc_display_has_color();

	/* The centre save's progress; a result stays 5 s. */
	int8_t sv = state.geo_save;

	if (sv > UI_GEO_SAVE_WAITING && k_uptime_get_32() - state.geo_save_at >= 5000U) {
		sv = UI_GEO_SAVE_IDLE;
	}
	if (sv < UI_GEO_SAVE_IDLE || sv > UI_GEO_SAVE_BUSY) {
		sv = UI_GEO_SAVE_IDLE;
	}
	snprintf(lines[n++], sizeof(lines[0]), "Геозона: %s", state.geo_enabled ? "ВКЛ" : "ВЫКЛ");
	if (sv == UI_GEO_SAVE_WAITING) {
		/* While a fix is awaited it stands where the centre will. */
		snprintf(lines[n], sizeof(lines[0]), "Ожидание GPS...");
	} else {
		int at = coord_e7_str(lines[n], sizeof(lines[0]), state.geo_lat_e7);

		lines[n][at++] = ',';
		coord_e7_str(lines[n] + at, sizeof(lines[0]) - at, state.geo_lon_e7);
	}
	n++;
	geo_meters_str(d, sizeof(d), state.geo_radius_m);
	snprintf(lines[n++], sizeof(lines[0]), "Радиус: %s", d);
	if (state.geo_zone == UI_GEO_ZONE_NOFIX) {
		snprintf(lines[n++], sizeof(lines[0]), "Зона: нет фикса");
	} else {
		/* Outside: the way in, to the zone's edge. Inside: to its
		 * centre. */
		bool out = state.geo_zone == UI_GEO_ZONE_OUTSIDE;
		int32_t edge = out ? state.geo_dist_m - (int32_t)state.geo_radius_m :
				     state.geo_dist_m;

		if (edge < 0) {
			edge = 0;
		}
		geo_meters_str(d, sizeof(d), edge);
		snprintf(lines[n++], sizeof(lines[0]), "%s: %s", out ? "Снаружи" : "Внутри", d);
	}

	/* Two hint rows: the press, and the hold or the save's result. Both
	 * blank while a fix is awaited (it shows in the centre's row). */
	static const char *const save_text[] = {
		"Держи - сохранить", "", "Центр сохранён!", "Нет фикса GPS", "Сейчас нельзя!",
	};
	int y = CONTENT_Y;
	int hint_y = (int)DISP_H - LINE_H;
	int press_y = hint_y - LINE_H;
	const char *hint = sv == UI_GEO_SAVE_WAITING ? "" :
			   state.geo_enabled ? "Выключить геозону" : "Включить геозону";
	/* On a mono panel the centre's latitude and longitude stand a row
	 * each, magnified as far as the longer fits the width (at most 3x), when
	 * the page still fits with them; else one row "lat,lon". */
	char lat[16], lon[16];
	int big = 1;
	int extra = 0;	/* what the two large rows take over the one row */

	if (!color && sv != UI_GEO_SAVE_WAITING) {
		int cols = MAX(coord_e7_str(lat, sizeof(lat), state.geo_lat_e7),
			       coord_e7_str(lon, sizeof(lon), state.geo_lon_e7));

		big = MIN(3, (int)DISP_W / (cols * 6));
		extra = 2 * (8 * big + 2) - LINE_H;
		if (big < 2 || CONTENT_Y + n * LINE_H + extra > press_y) {
			big = 1;
			extra = 0;
		}
	}
	for (int i = 0; i < n && y + LINE_H <= press_y; i++, y += LINE_H) {
		if (i == 1 && big > 1) {
			int row_h = 8 * big + 2;

			for (int k = 0; k < 2; k++) {
				const char *c = k == 0 ? lat : lon;
				int w = (int)strlen(c) * 6 * big - big;

				mc_display_text_scaled(((int)DISP_W - w) / 2, y + 1, c, big);
				y += row_h;
			}
			/* The loop adds the row the centre would have taken. */
			y -= LINE_H;
		} else if (color && i == 1) {
			/* The centre's coordinates (row 1) stand centred. */
			draw_centered_color(y, lines[i], UI_COLOR_LABEL);
		} else if (color) {
			mc_display_color_text(0, y, lines[i], i == 0 && state.geo_enabled ?
					      UI_COLOR_OK : UI_COLOR_LABEL);
		} else if (i == 1) {
			draw_centered(y, lines[i]);
		} else {
			mc_display_text(0, y, lines[i], false);
		}
		/* The large centre has a quarter of the free space above and
		 * below it; the rest stays over the press hint. Else blank
		 * rows after the toggle and after the centre, each only where all
		 * the rows still fit with it. */
		if (big > 1) {
			if (i <= 1) {
				y += (press_y - CONTENT_Y - n * LINE_H - extra) / 4;
			}
		} else if ((i == 0 && CONTENT_Y + (n + 1) * LINE_H <= press_y) ||
			   (i == 1 && CONTENT_Y + (n + 2) * LINE_H <= press_y)) {
			y += LINE_H;
		}
	}
	if (color) {
		draw_centered_color(press_y, hint, UI_COLOR_VALUE);
		draw_centered_color(hint_y, save_text[sv],
				    sv == UI_GEO_SAVE_SAVED ? UI_COLOR_OK :
				    sv >= UI_GEO_SAVE_NOFIX ? UI_COLOR_WARN : UI_COLOR_VALUE);
	} else {
		draw_centered(press_y, hint);
		draw_centered(hint_y, save_text[sv]);
	}
}
#endif

static void render_tracking(void)
{
#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_tracking_color();
		return;
	}
#endif
	render_tracking_mono();
}
#endif /* !ZEPHCORE_UI_SERVER */


/* Seconds as the GPS page writes them: "3м 20с", "1ч 05м", "12с". */
static void fmt_duration(char *buf, size_t len, uint32_t secs)
{
	if (secs >= 3600) {
		snprintf(buf, len, "%uч %02uм", secs / 3600, (secs % 3600) / 60);
	} else if (secs >= 60) {
		snprintf(buf, len, "%uм %02uс", secs / 60, secs % 60);
	} else {
		snprintf(buf, len, "%uс", secs);
	}
}

/* "7 из 18": the satellites in the fix, of those the receiver sees (GSV). */
static const char *gps_sats_str(char *buf, size_t len)
{
	struct gps_state_info gsi;

	gps_get_state_info(&gsi);
	if (gsi.visible_satellites >= state.gps_satellites && gsi.visible_satellites > 0) {
		snprintf(buf, len, "%u из %u", state.gps_satellites, gsi.visible_satellites);
	} else {
		snprintf(buf, len, "%u", state.gps_satellites);
	}
	return buf;
}

static void render_gps(void)
{
	char buf[32];
	int y = CONTENT_Y;
	bool color = mc_display_has_color();

	if (ui_tiny()) {
		if (state.gps_switch_present && !state.gps_switch_on) {
			draw_centered(centered_row(0, 2), "Тумблер");
			draw_centered(centered_row(1, 2), "GPS ВЫКЛ");
		} else if (!state.gps_available) {
			draw_centered(centered_row(0, 1), "Нет GPS");
		} else if (!state.gps_enabled) {
			draw_centered(centered_row(0, 1), "GPS ВЫКЛ");
		} else if (state.gps_state == 2) {
			snprintf(buf, sizeof(buf), "Спутн: %u", state.gps_satellites);
			draw_centered(centered_row(0, 2), "Поиск");
			draw_centered(centered_row(1, 2), buf);
		} else if (state.gps_state == 1) {
			draw_centered(centered_row(0, 2), "Ожидание");
			if (state.gps_last_fix_age_s != UINT32_MAX) {
				/* The last fix's age alone: "фикс" does not fit. */
				fmt_duration(buf, sizeof(buf), state.gps_last_fix_age_s);
				draw_centered(centered_row(1, 2), buf);
			}
		} else {
			draw_centered(centered_row(0, 1), "GPS ВЫКЛ");
		}
		return;
	}

	if (state.gps_switch_present && !state.gps_switch_on) {
		if (color) {
			draw_badge(0, y, "GPS", UI_COLOR_DISABLED);
			mc_display_color_text(32, y, "тумблер ВЫКЛ", UI_COLOR_DISABLED);
		} else {
			mc_display_text(0, y, "Тумблер GPS: ВЫКЛ", false);
		}
		draw_centered(HINT_Y, "Включи тумблер GPS");
		return;
	}

	/* No GPS hardware on this board */
	if (!state.gps_available) {
		if (color) {
			draw_badge(0, y, "GPS", UI_COLOR_DISABLED);
			mc_display_color_text(32, y, "не подключен", UI_COLOR_DISABLED);
		} else {
			mc_display_text(0, y, "GPS: не подключен", false);
		}
		return;
	}

	/* The state, a blank row where there is room, what the receiver
	 * knows, and the press at the bottom. */
	char lines[4][48];	/* UTF-8: Cyrillic is two bytes a letter */
	int n = 0;
	char tbuf[24];
	int hint_y = (int)DISP_H - LINE_H;
	const char *hint = state.gps_enabled ? "Выключить GPS" : "Включить GPS";

	if (color) {
		draw_badge(0, y, "GPS", state.gps_enabled ? UI_COLOR_OK : UI_COLOR_DISABLED);
		mc_display_color_text(32, y, state.gps_enabled ? "ВКЛ" : "ВЫКЛ",
				      state.gps_enabled ? UI_COLOR_OK : UI_COLOR_DISABLED);
	} else {
		snprintf(buf, sizeof(buf), "GPS: %s", state.gps_enabled ? "ВКЛ" : "ВЫКЛ");
		mc_display_text(0, y, buf, false);
	}
	y += LINE_H;
	if (CONTENT_Y + 5 * LINE_H <= hint_y) {
		y += LINE_H;
	}

	if (state.gps_enabled && state.gps_has_fix) {
		int at;

		at = coord_e7_str(lines[n], sizeof(lines[0]), state.gps_lat_e7);
		lines[n][at++] = ',';
		coord_e7_str(lines[n] + at, sizeof(lines[0]) - at, state.gps_lon_e7);
		n++;
		snprintf(lines[n++], sizeof(lines[0]), "Спутн: %s (FIX)",
			 gps_sats_str(tbuf, sizeof(tbuf)));
		snprintf(lines[n++], sizeof(lines[0]), "Высота: %d м", (int)(state.gps_alt_mm / 1000));
	} else if (state.gps_enabled && state.gps_state == 2) {
		/* Acquiring */
		snprintf(lines[n++], sizeof(lines[0]), "Поиск, спутн: %s",
			 gps_sats_str(tbuf, sizeof(tbuf)));
		if (state.gps_last_fix_age_s != UINT32_MAX) {
			fmt_duration(tbuf, sizeof(tbuf), state.gps_last_fix_age_s);
			snprintf(lines[n++], sizeof(lines[0]), "Фикс: %s назад", tbuf);
		} else {
			snprintf(lines[n++], sizeof(lines[0]), "Фикса ещё не было");
		}
	} else if (state.gps_enabled && state.gps_state == 1) {
		/* Standby between fix cycles */
		if (state.gps_last_fix_age_s != UINT32_MAX) {
			fmt_duration(tbuf, sizeof(tbuf), state.gps_last_fix_age_s);
			snprintf(lines[n++], sizeof(lines[0]), "Фикс: %s назад", tbuf);
		} else {
			snprintf(lines[n++], sizeof(lines[0]), "Фикса ещё не было");
		}
		if (state.gps_next_search_s > 0) {
			fmt_duration(tbuf, sizeof(tbuf), state.gps_next_search_s);
			snprintf(lines[n++], sizeof(lines[0]), "Поиск через: %s", tbuf);
		}
	}
	/* The duty in effect, as `get gps duty`. */
	if (state.gps_enabled) {
		uint32_t duty = gps_get_poll_interval_sec();

		if (duty == 0) {
			snprintf(lines[n++], sizeof(lines[0]), "Опрос: постоянно");
		} else {
			fmt_duration(tbuf, sizeof(tbuf), duty);
			snprintf(lines[n++], sizeof(lines[0]), "Опрос: раз в %s", tbuf);
		}
	}
	for (int i = 0; i < n && y + LINE_H <= hint_y; i++, y += LINE_H) {
		if (color) {
			mc_display_color_text(0, y, lines[i],
					      state.gps_has_fix ? UI_COLOR_VALUE : UI_COLOR_WARN);
		} else {
			mc_display_text(0, y, lines[i], false);
		}
	}
	if (color) {
		draw_centered_color(hint_y, hint, UI_COLOR_VALUE);
	} else {
		draw_centered(hint_y, hint);
	}
}

#endif

#ifndef ZEPHCORE_UI_SERVER
/* A buzzer mode as the screen names it; the CLI keeps
 * zephcore_buzzer_mode_name(). */
static const char *buzzer_mode_ru(uint8_t mode)
{
	switch (mode) {
	case ZEPHCORE_BUZZER_ON:      return "звук+вибро";
	case ZEPHCORE_BUZZER_VIBRATE: return "вибро";
	case ZEPHCORE_BUZZER_SOUND:   return "звук";
	default:                      return "тихо";
	}
}

/* Without a vibration motor it is sound on/off; with one, four modes. */
static void render_buzzer(void)
{
	char buf[40];
	uint8_t next = zephcore_buzzer_next_mode(state.buzzer_mode);

	if (!zephcore_buzzer_has_vibrate()) {
		snprintf(buf, sizeof(buf), "Звук: %s",
			 state.buzzer_mode == ZEPHCORE_BUZZER_OFF ? "ВЫКЛ" : "ВКЛ");
		mc_display_text(0, CONTENT_Y, buf, false);
		draw_centered(HINT_Y, next == ZEPHCORE_BUZZER_OFF ? "Выключить звук" : "Включить звук");
		return;
	}
	snprintf(buf, sizeof(buf), "Звук: %s", buzzer_mode_ru(state.buzzer_mode));
	mc_display_text(0, CONTENT_Y, buf, false);
	snprintf(buf, sizeof(buf), "Нажми для %s", buzzer_mode_ru(next));
	draw_centered(HINT_Y, buf);
}
#endif /* !ZEPHCORE_UI_SERVER */

#if MC_DISPLAY_HAS_BACKLIGHT
/* The backlight window as the screens name it: "Подсветка: 5с" or
 * "Подсветка: ВЫКЛ"; a PWM one "Подсветка: 50%", its window on the row below
 * (backlight_timeout_text). */
static void backlight_state_text(char *buf, size_t n)
{
	uint32_t bl = mc_display_get_auto_off_ms();

	if (bl == 0) {
		snprintf(buf, n, "Подсветка: ВЫКЛ");
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	} else {
		snprintf(buf, n, "Подсветка: %u%%", (unsigned)mc_display_get_backlight_pct());
#else
	} else if (bl % 1000 == 0) {
		snprintf(buf, n, "Подсветка: %uс", (unsigned)(bl / 1000));
	} else {
		snprintf(buf, n, "Подсветка: %uмс", (unsigned)bl);
#endif
	}
}

/* A PWM backlight's window, for its own row: "Таймаут: 10с" — off too,
 * the window "bl on" brings back. False when there is no such row. */
static bool backlight_timeout_text(char *buf, size_t n)
{
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	snprintf(buf, n, "Таймаут: %uс",
		 (unsigned)(uint16_t)(mc_display_get_auto_off_window_ms() / 1000));
	return true;
#else
	ARG_UNUSED(buf);
	ARG_UNUSED(n);
#endif
	return false;
}

/* What a press does: the next step of stepBacklightLevel() on a PWM
 * backlight, of stepBacklightTimeout() without. */
static const char *backlight_hint(bool color)
{
	bool off = mc_display_get_auto_off_ms() == 0;
	static char hint[32];	/* UTF-8: "Нажми для 100%" is 22 bytes */
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	uint8_t pct = mc_display_get_backlight_pct();

	if (off || pct < 100) {
		snprintf(hint, sizeof(hint), "Нажми для %u%%",
			 off ? 10U : (unsigned)(pct / 10 + 1) * 10U);
		return hint;
	}
#else
	uint16_t next_s = bl_window_next_s(off ? 0 : mc_display_get_auto_off_ms() / 1000U);

	if (next_s != 0) {
		snprintf(hint, sizeof(hint), "Нажми для %uс", (unsigned)next_s);
		return hint;
	}
#endif
	if (color) {
		return off ? "Включить подсветку" : "Выключить подсветку";
	}
	return off ? "Включить подсветку" : "Выключить подсветку";
}
#endif

static void render_leds_mono(void)
{
	char buf[24];
	int y = CONTENT_Y;

	snprintf(buf, sizeof(buf), "LEDS: %s",
		 state.leds_disabled ? "ВЫКЛ" : "ВКЛ");
	mc_display_text(0, y, buf, false);
	draw_centered(HINT_Y,
		      state.leds_disabled ? "Включить LEDS" : "Выключить LEDS");
}

#if MC_DISPLAY_COLOR_PANEL
static void render_leds_color(void)
{
	int y = CONTENT_Y;

	draw_badge(0, y, "LED", state.leds_disabled ? UI_COLOR_DISABLED
						      : UI_COLOR_OK);
	mc_display_color_text(32, y,
			      state.leds_disabled ? "ВЫКЛ" : "ВКЛ",
			      state.leds_disabled ? UI_COLOR_DISABLED
						  : UI_COLOR_OK);
	draw_centered_color(HINT_Y,
			    state.leds_disabled ? "Включить LEDS"
						: "Выключить LEDS",
			    UI_COLOR_VALUE);
}
#endif /* MC_DISPLAY_COLOR_PANEL */

#if MC_DISPLAY_HAS_BACKLIGHT
static void render_backlight_mono(void)
{
	char buf[40];	/* UTF-8 */
	int y = CONTENT_Y;

	backlight_state_text(buf, sizeof(buf));
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	if (backlight_timeout_text(buf, sizeof(buf))) {
		mc_display_text(0, y, buf, false);
		y += LINE_H;
	}

	draw_centered(HINT_Y, backlight_hint(false));
}

#if MC_DISPLAY_COLOR_PANEL
static void render_backlight_color(void)
{
	char buf[40];	/* UTF-8 */
	int y = CONTENT_Y;
	bool off = mc_display_get_auto_off_ms() == 0;

	backlight_state_text(buf, sizeof(buf));
	mc_display_color_text(0, y, buf,
			      off ? UI_COLOR_DISABLED : UI_COLOR_VALUE);
	y += LINE_H;
	if (backlight_timeout_text(buf, sizeof(buf))) {
		mc_display_color_text(0, y, buf, UI_COLOR_VALUE);
		y += LINE_H;
	}
	draw_centered_color(HINT_Y, backlight_hint(true), UI_COLOR_VALUE);
}
#endif /* MC_DISPLAY_COLOR_PANEL */

static void render_backlight(void)
{
#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_backlight_color();
		return;
	}
#endif
	render_backlight_mono();
}
#endif /* MC_DISPLAY_HAS_BACKLIGHT */

#if UI_WATCH
/* A local minute of the day on the CLOCK page: H:MM, or H:MM AM|PM when
 * state.clock_12h. */
static const char *clock_minute_text(uint16_t minute, char *buf, size_t len)
{
	if (state.clock_12h) {
		char hm[6];
		bool pm;

		ui_format_12h(minute * 60U, hm, sizeof(hm), &pm);
		snprintf(buf, len, "%s %s", hm, pm ? "PM" : "AM");
	} else {
		snprintf(buf, len, "%u:%02u", minute / 60U, minute % 60U);
	}
	return buf;
}
#endif

#if UI_ALARMS
/* The section row's value: the time, or ВЫКЛ. */
#define UI_CLK_ALARM_SECTION (-1)

static const char *clock_alarm_value(int idx, int item, char *buf, size_t len)
{
	bool on;
	uint16_t minute;
	uint8_t days, tune;

	alarm_get((uint8_t)idx, &on, &minute, &days, &tune);
	switch (item) {
	case UI_CLK_ALARM_SECTION:
		if (!on) {
			return "ВЫКЛ";
		}
		return clock_minute_text(minute, buf, len);
	case MESH_ALARM_ON:
		return on ? "ВКЛ" : "ВЫКЛ";
	case MESH_ALARM_HOUR:
		if (state.clock_12h) {
			unsigned h = (minute / 60U) % 12U;

			snprintf(buf, len, "%u %s", h ? h : 12U, minute >= 12U * 60U ? "PM" : "AM");
		} else {
			snprintf(buf, len, "%02u", minute / 60U);
		}
		return buf;
	case MESH_ALARM_MINUTE:
		snprintf(buf, len, "%02u", minute % 60U);
		return buf;
	case MESH_ALARM_DAYS:
		return days == ALARM_DAYS_ONCE ? "Один раз" :
		       days == ALARM_DAYS_DAILY ? "Ежедн." :
		       days == ALARM_DAYS_WEEKDAYS ? "Пн-Пт" :
		       days == ALARM_DAYS_WEEKENDS ? "Сб-Вс" : "Свои";
	default:
		return alarm_tune_names[tune];
	}
}

#endif

#if UI_WATCH
#if ZEPHCORE_HAS_NIGHT
/* Оповещения -> Ночной режим, Ночь с, Ночь до. */
static const char *clock_night_value(int item, char *buf, size_t len)
{
	uint16_t start, end;

	if (item == UI_CLK_NIGHT) {
		return zephcore_night_mode() ? "ВКЛ" : "ВЫКЛ";
	}
	zephcore_night_get_window(&start, &end);
	if (start == end) {
		return "ВЫКЛ";
	}
	return clock_minute_text(item == UI_CLK_NIGHT_FROM ? start : end, buf, len);
}
#endif

/* The CLOCK page. Level 0 and 1 list the sections (highlighted once
 * entered), level 2 a section's settings: the name left, the value right.
 * The backlight values are the display layer's, which every change goes
 * through. */
static const char *clock_bl_value(int item, char *buf, size_t len)
{
	static const char *const charge[] = { "Дыхание", "ВКЛ", "ВЫКЛ" };

	switch (item) {
	case UI_CLK_BRIGHTNESS:
		if (mc_display_get_auto_off_ms() == 0) {
			return "ВЫКЛ";
		}
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
		snprintf(buf, len, "%u%%", mc_display_get_backlight_pct());
		return buf;
#else
		return "ВКЛ";
#endif
	case UI_CLK_TIMEOUT:
		snprintf(buf, len, "%uс", (unsigned)(mc_display_get_auto_off_window_ms() / 1000U));
		return buf;
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	case UI_CLK_NIGHT_LEVEL:
		snprintf(buf, len, "%u%%", mc_display_get_night_pct());
		return buf;
#endif
#if UI_WRIST_WAKE
	case UI_CLK_WRIST:
		return state.wrist_wake ? "ВКЛ" : "ВЫКЛ";
#endif
#if UI_TAP_WAKE
	case UI_CLK_TAP:
		return state.tap_wake ? "ВКЛ" : "ВЫКЛ";
#endif
#ifdef CONFIG_ZEPHCORE_UI_CHARGE_BREATH
	case UI_CLK_CHARGE:
		return charge[MIN(mc_display_get_charge_light(), ARRAY_SIZE(charge) - 1)];
#endif

	default:
		ARG_UNUSED(charge);
		return "";
	}
}

static const char *clock_alert_value(int item, char *buf, size_t len)
{
	switch (item) {
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
	case UI_CLK_ALERT_MODE:
		return zephcore_buzzer_mode_audible(state.buzzer_mode) ? "ВКЛ" : "ВЫКЛ";
#endif
#if ZEPHCORE_HAS_NIGHT
	case UI_CLK_NIGHT:
	case UI_CLK_NIGHT_FROM:
	case UI_CLK_NIGHT_TO:
		return clock_night_value(item, buf, len);
#endif
#if UI_ALARMS
	case UI_CLK_ALERT_CHIME:
		return alarm_chime() ? "ВКЛ" : "ВЫКЛ";
#ifdef CONFIG_ZEPHCORE_UI_VOICE
	case UI_CLK_ALERT_VOICE:
		return buzzer_voice_on() ? "ВКЛ" : "ВЫКЛ";
#endif
#endif
#if UI_CLK_HAS_FLASH
	case UI_CLK_ALERT_FLASH: {
		static const char *const radio[] = { "TX", "RX", "ВКЛ" };
		uint8_t m = zephcore_leds_radio_mode();

		return state.leds_disabled || m >= ARRAY_SIZE(radio) ? "ВЫКЛ" : radio[m];
	}
#endif
#if UI_HAS_FALL
	case UI_CLK_ALERT_FALL:
		return fall_detector_is_enabled() ? "ВКЛ" : "ВЫКЛ";
	case UI_CLK_ALERT_FALL_SENS:
		snprintf(buf, len, "%u", fall_detector_get_sensitivity());
		return buf;
#endif
#ifndef ZEPHCORE_UI_SERVER
	case UI_CLK_ALERT_SUN:
		return mesh_sun_notice_enabled() ? "ВКЛ" : "ВЫКЛ";
#endif
	default:
		ARG_UNUSED(buf);
		ARG_UNUSED(len);
		return "";
	}
}

#if UI_CLK_HAS_SCREEN
static const char *clock_screen_value(int item)
{
	switch (item) {
#if MC_DISPLAY_ROTATE_SUPPORTED
	case UI_CLK_SCREEN_ROTATE:
		return mc_display_is_rotated() ? "180°" : "0°";
#endif
#if UI_HAS_WHEEL
	case UI_CLK_SCREEN_INPUT:
		return zephcore_input_is_flipped() ? "Против часовой" : "По часовой";
#endif
	default:
		return "";
	}
}
#endif

static void render_clock_settings(void)
{
	static const char *const sections[UI_CLK_SECTIONS] = {
		"Часы",
#if UI_ALARMS
		"Будильники",
#endif
		"Подсветка",
		"Оповещения",
#if UI_CLK_HAS_SCREEN
		"Спец. возможности",
#endif
	};
	static const char *const face_items[UI_CLK_FACE_ITEMS] = {
		"Отображать через", "Часовой пояс", "Формат времени", "Вид даты",
#if UI_ALARMS
		"Повтор будильника",
#endif
	};
	static const char *const bl_items[UI_CLK_BL_ITEMS] = {
		"Таймаут",
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
		"Яркость", "Яркость ночью",
#else
		"Подсветка",
#endif
#if UI_WRIST_WAKE
		"Подъём запястья",
#endif
#if UI_TAP_WAKE
		"Двойной тап",
#endif
#ifdef CONFIG_ZEPHCORE_UI_CHARGE_BREATH
		"Зарядка",
#endif
	};
	static const char *const alert_items[UI_CLK_ALERT_ITEMS] = {
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
		"Звук",
#endif
#if UI_CLK_HAS_FLASH
		"Вспышка",
#endif
#if UI_HAS_FALL
		"Падение", "Чувствит.",
#endif
#if ZEPHCORE_HAS_NIGHT
		"Ночной режим", "Ночь с", "Ночь до",
#endif
#if UI_ALARMS
		"Каждый час",
#ifdef CONFIG_ZEPHCORE_UI_VOICE
		"Время голосом",
#endif
#endif
#ifndef ZEPHCORE_UI_SERVER
		"Рассвет/закат",
#endif
	};
#if UI_CLK_HAS_SCREEN
	static const char *const screen_items[UI_CLK_SCREEN_ITEMS] = {
#if MC_DISPLAY_ROTATE_SUPPORTED
		"Поворот",
#endif
#if UI_HAS_WHEEL
		"Энкодер",
#endif
	};
	bool screen = state.clk_sec == UI_CLK_SEC_SCREEN;
#else
	static const char *const screen_items[1] = { "" };
	bool screen = false;
#endif
	char buf[16];
	int y = CONTENT_Y;
	bool in_items = state.clk_level >= 2;
	bool face = state.clk_sec == UI_CLK_SEC_WATCHFACE;
	bool alerts = state.clk_sec == UI_CLK_SEC_ALERTS;
#if UI_ALARMS
	static const char *const alarm_items[MESH_ALARM_FIELDS] = {
		"Включён", "Часы", "Минуты", "Повтор", "Мелодия"
	};
	/* Будильники lists the alarms; one of them, its settings. */
	bool alarm = state.clk_sec == UI_CLK_SEC_ALARMS;
	bool alarm_list = alarm && state.clk_level == 2;
	char label_buf[ALARM_NAME_SIZE];
#else
	bool alarm = false;
	bool alarm_list = false;
#endif
	int n = !in_items ? UI_CLK_SECTIONS : face ? UI_CLK_FACE_ITEMS :
		alarm_list ? ALARM_COUNT : alarm ? UI_CLK_ALARM_ITEMS :
#if UI_CLK_HAS_SCREEN
		screen ? UI_CLK_SCREEN_ITEMS :
#endif
		alerts ? UI_CLK_ALERT_ITEMS : UI_CLK_BL_ITEMS;

	for (int i = 0; i < n; i++) {
		if (in_items) {
			const char *v;
			const char *label;

			if (face && i == UI_CLK_FACE_DELAY) {
				snprintf(buf, sizeof(buf), "%uс", state.clock_face_timeout_s);
				v = state.clock_face_timeout_s ? buf : "ВЫКЛ";
#if UI_ALARMS
			} else if (face && i == UI_CLK_SNOOZE) {
				/* Minutes, no unit: the name takes 17 of 20 columns. */
				snprintf(buf, sizeof(buf), "%u", alarm_snooze_minutes());
				v = buf;
#endif
			} else if (face && i == UI_CLK_FACE_TZ) {
				tz_offset_format_label(state.tz_offset_min, buf, sizeof(buf));
				v = buf;
			} else if (face) {
				v = i == UI_CLK_TIME_FORMAT ? (state.clock_12h ? "AM/PM" : "24ч") :
				    (state.date_iso ? "гггг-мм-дд" : "дд.мм.гггг");
			} else if (alerts) {
				v = clock_alert_value(i, buf, sizeof(buf));
#if UI_CLK_HAS_SCREEN
			} else if (screen) {
				v = clock_screen_value(i);
#endif
#if UI_ALARMS
			} else if (alarm_list) {
				/* The name and its time, or ВЫКЛ. */
				v = clock_alarm_value(i, UI_CLK_ALARM_SECTION, buf, sizeof(buf));
			} else if (alarm && i == 0) {
				v = "";	/* the name row: the name alone */
			} else if (alarm) {
				v = clock_alarm_value(state.clk_alarm, i - 1, buf, sizeof(buf));
#endif
			} else {
				v = clock_bl_value(i, buf, sizeof(buf));
			}
#if UI_ALARMS
			if (alarm_list || (alarm && i == 0)) {
				/* The name, cut to the panel short of the value. */
				alarm_name(alarm_list ? (uint8_t)i : state.clk_alarm, label_buf,
					   sizeof(label_buf));
				clip_cols(label_buf, MAX_CHARS - (v[0] ? text_cols(v) + 1 : 0));
			}
			label = alarm_list || (alarm && i == 0) ? label_buf :
				alarm ? alarm_items[i - 1] :
#else
			label =
#endif
				face ? face_items[i] : alerts ? alert_items[i] :
				screen ? screen_items[i] : bl_items[i];
			mc_display_text(0, y, label, false);
			mc_display_text(DISP_W - text_cols(v) * FONT_W, y, v, false);
		} else {
			mc_display_text(0, y, sections[i], false);
		}
		if (state.clk_level > 0 && i == state.clk_sel) {
			mc_display_invert_rect(0, y, (int)DISP_W, LINE_H);
		}
		y += LINE_H;
	}
	draw_centered((int)DISP_H - LINE_H,
		      state.clk_level == 0 ? (ENTER_FROM_HOLD ? "Держи - открыть" : "Нажми для выбора") :
#if UI_HAS_WHEEL
		      in_items && !alarm_list ? "Изменить / E - назад" : "Открыть / E - назад");
#else
		      in_items && !alarm_list ? "Держи - изменить" : "Держи - открыть");
#endif
}
#endif

static void render_leds(void)
{
#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_leds_color();
		return;
	}
#endif
	render_leds_mono();
}

#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
/* ZEPHCORE: repeater bridge status pages. */
static const char *bridge_status_short(void)
{
	const char *status = state.bridge_status[0] ? state.bridge_status :
		(state.bridge_connected ? "connected" : "waiting");

	if (strcmp(status, "connected") == 0) return "подкл";
	if (strcmp(status, "waiting") == 0) return "ждёт";
	if (strcmp(status, "no peer") == 0) return "нет пары";
	if (strcmp(status, "timeout") == 0) return "таймаут";
	if (strcmp(status, "error") == 0) return "ошибка";
	if (strcmp(status, "off") == 0) return "ВЫКЛ";
	return "?";
}

static void render_bridge_mono(void)
{
	char buf[48];	/* UTF-8 */
	int y = CONTENT_Y;

	if (state.bridge_enabled) {
		snprintf(buf, sizeof(buf), "Мост: ВКЛ (%s)", bridge_status_short());
	} else {
		snprintf(buf, sizeof(buf), "Мост: ВЫКЛ");
	}
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "MC: %s", state.bridge_local_mac[0] ?
		 state.bridge_local_mac : "недоступен");
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "PR: %s", state.bridge_peer_mac[0] ?
		 state.bridge_peer_mac : "не задан");
	mc_display_text(0, y, buf, false);
	draw_centered(HINT_Y, state.bridge_enabled ? "Выключить мост" : "Включить мост");
}

#if MC_DISPLAY_COLOR_PANEL
static void render_bridge_color(void)
{
	char buf[48];	/* UTF-8 */
	int y = CONTENT_Y;

	draw_badge(0, y, "BRG", state.bridge_enabled ? UI_COLOR_OK : UI_COLOR_DISABLED);
	if (state.bridge_enabled) {
		snprintf(buf, sizeof(buf), "ВКЛ (%s)", bridge_status_short());
	} else {
		snprintf(buf, sizeof(buf), "ВЫКЛ");
	}
	mc_display_color_text(32, y, buf,
			      state.bridge_enabled ? UI_COLOR_OK : UI_COLOR_DISABLED);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "MC: %s", state.bridge_local_mac[0] ?
		 state.bridge_local_mac : "недоступен");
	mc_display_color_text(0, y, buf, UI_COLOR_VALUE);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "PR: %s", state.bridge_peer_mac[0] ?
		 state.bridge_peer_mac : "не задан");
	mc_display_color_text(0, y, buf, UI_COLOR_VALUE);
	draw_centered_color(HINT_Y, state.bridge_enabled ? "Выключить мост" : "Включить мост",
			    UI_COLOR_VALUE);
}
#endif

static void render_bridge(void)
{
#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_bridge_color();
		return;
	}
#endif
	render_bridge_mono();
}

static void render_bridge_info(void)
{
	char buf[48];
	int y = CONTENT_Y;
	const uint32_t min_delay_s = (uint32_t)state.bridge_priority * 5U;
	const uint32_t max_delay_s = (uint32_t)state.bridge_priority * 30U;

	snprintf(buf, sizeof(buf), "Приоритет: %u", state.bridge_priority);
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	if (state.bridge_priority == 0) {
		mc_display_text(0, y, "Задержка: нет", false);
	} else {
		snprintf(buf, sizeof(buf), "Задержка: %u-%uс", min_delay_s, max_delay_s);
		mc_display_text(0, y, buf, false);
	}
	y += LINE_H;
	snprintf(buf, sizeof(buf), "Переслано: %u", state.bridge_forwarded);
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "Пропущено: %u", state.bridge_skipped);
	mc_display_text(0, y, buf, false);
}
#endif /* CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE */

#ifndef ZEPHCORE_UI_SERVER
#if ZEPHCORE_HAS_GPS
/* The NAV page's small-font distance row in Russian: "2.34 км", "420 м",
 * and the eight-point direction "С" .. "СЗ". The large readout keeps
 * nav_distance_str()/nav_cardinal_en(): its font has no Cyrillic. */
static void nav_distance_ru(char *buf, size_t len, double meters)
{
	char *unit;

	nav_distance_str(buf, len, meters);
	unit = strrchr(buf, ' ');
	if (unit != NULL && (size_t)(unit - buf) + sizeof(" км") <= len) {
		strcpy(unit, strcmp(unit, " km") == 0 ? " км" : " м");
	}
}

static const char *nav_cardinal_ru(double bearing_deg)
{
	static const char *const names[] = { "С", "СВ", "В", "ЮВ", "Ю", "ЮЗ", "З", "СЗ" };

	return names[(unsigned)((bearing_deg + 22.5) / 45.0) % 8U];
}

static void render_gps_home(void)
{
	char buf[24];
	int y = CONTENT_Y;
	double home_lat = 0, home_lon = 0;
	bool saved = false;
	const char *home_name = "";
	int home_index = 0;

	if ((state.home_status == HOME_STATUS_SAVED ||
	     state.home_status >= HOME_STATUS_NOT_SAVED) &&
	    (int32_t)(k_uptime_get_32() - state.home_status_until) >= 0) {
		state.home_status = HOME_STATUS_IDLE;
	}
	companion_home_get_point(&home_lat, &home_lon, &saved, &home_name, &home_index);
	bool have_fix = false;
	double dist_m = 0, bearing_deg = 0;
	if (state.home_status != HOME_STATUS_WAITING) {
		struct gps_position pos = {};
		if (gps_is_enabled() && gps_get_last_known_position(&pos) && pos.valid &&
		    (k_uptime_get() - pos.timestamp_ms) <= 30000) {
			dist_m = tracking_distance_m(pos.latitude_ndeg, pos.longitude_ndeg,
				(int64_t)(home_lat * 1e9), (int64_t)(home_lon * 1e9));
			bearing_deg = nav_bearing_deg(pos.latitude_ndeg / 1e9,
					pos.longitude_ndeg / 1e9, home_lat, home_lon);
			have_fix = true;
		}
	}
	/* Fix just appeared: wake the backlight the same way a BLE connect
	 * does — display.c turns it back off on its auto-off timer. */
	{
		static bool had_fix;
		if (have_fix && !had_fix) {
			mc_display_on();
		}
		had_fix = have_fix;
	}
	snprintf(buf, sizeof(buf), "%d-%s", home_index + 1, home_name);
	mc_display_text(0, y, buf, false);
	{
		struct gps_state_info gsi = {};
		char sbuf[8];
		unsigned sats;
		int w;

		gps_get_state_info(&gsi);
		sats = have_fix ? (gsi.satellites > 99 ? 99 : gsi.satellites) : 0;
		snprintf(sbuf, sizeof(sbuf), "%u%s", sats, have_fix ? "F" : "");
		w = (int)strlen(sbuf) * (int)mc_display_font_width();
		mc_display_text((int)DISP_W - w, y, sbuf, false);
	}
	y += LINE_H;

	if (!state.nav_active) {
		/* While navigating the big center readout replaces this row. */
		if (have_fix) {
			int w;
			nav_distance_ru(buf, sizeof(buf), dist_m);
			mc_display_text(0, y, buf, false);
			w = 2 * (int)mc_display_font_width();
			mc_display_text((int)DISP_W - w, y, nav_cardinal_ru(bearing_deg), false);
		} else {
			mc_display_text(0, y, "?? км", false);
			mc_display_text(DISP_W - 10, y, "?", false);
		}
	}
	if (state.home_status == HOME_STATUS_WAITING) {
		draw_centered((int)DISP_H / 2 - LINE_H / 2, "Ожидание GPS...");
	} else if (state.home_status == HOME_STATUS_SAVED) {
		/* Keep the backlight alive for the whole SAVED moment. */
		mc_display_on();
		draw_centered((int)DISP_H / 2 - LINE_H / 2, "СОХРАНЕНО!");
	} else if (state.home_wrong_way_until != 0 &&
		   (int32_t)(k_uptime_get_32() - state.home_wrong_way_until) < 0) {
		mc_display_on();
		draw_centered((int)DISP_H / 2 - LINE_H / 2, "НЕ ТУДА!");
	} else if (state.nav_active) {
		/* Navigating: the center is the readout — distance over
		 * direction, one font size up. The default font is restored
		 * right away; the rest of the page keeps it. */
		int bh;

		mc_display_font_large(true);
		bh = (int)mc_display_font_height();
		if (have_fix) {
			nav_distance_str(buf, sizeof(buf), dist_m);
		} else {
			strcpy(buf, "?? km");
		}
		draw_centered((int)DISP_H / 2 - bh, buf);
		draw_centered((int)DISP_H / 2,
			      have_fix ? nav_cardinal_en(bearing_deg) : "?");
		mc_display_font_large(false);
	} else {
		char buf2[24];
		/* The point's coordinates, in the largest 6x8 magnification
		 * whose two rows fit the width and the space between the
		 * distance row and GO!; the page font where none does. */
		int top = CONTENT_Y + 2 * LINE_H;
		int bottom = (int)DISP_H - 2 * LINE_H;
		int cols, scale = 0;

		snprintf(buf, sizeof(buf), "%.5f", home_lat);
		snprintf(buf2, sizeof(buf2), "%.5f", home_lon);
		if (!saved) {
			/* A slot never saved holds a placeholder, not a place:
			 * GO! refuses it. */
			strcpy(buf, "Точка");
			strcpy(buf2, "не сохранена");
		}
		cols = MAX(text_cols(buf), text_cols(buf2));
		for (int sc = 2; 6 * sc * cols <= (int)DISP_W &&
				 2 * 8 * sc + sc <= bottom - top; sc++) {
			scale = sc;
		}
		if (scale > 0) {
			int y0 = top + (bottom - top - (2 * 8 * scale + scale)) / 2;

			mc_display_text_scaled(((int)DISP_W - 6 * scale * text_cols(buf)) / 2,
					       y0, buf, scale);
			mc_display_text_scaled(((int)DISP_W - 6 * scale * text_cols(buf2)) / 2,
					       y0 + 9 * scale, buf2, scale);
		} else {
			draw_centered((int)DISP_H / 2 - LINE_H, buf);
			draw_centered((int)DISP_H / 2, buf2);
		}
	}
	const char *hint = ENTER_FROM_HOLD ? "Держи 5с - сохранить" : "Держи - сохранить";
	if (state.home_status == HOME_STATUS_SAVED) {
		hint = "Сохранено!";
	} else if (state.home_status == HOME_STATUS_NOFIX) {
		hint = "Нет фикса GPS";
	} else if (state.home_status == HOME_STATUS_NOT_SAVED) {
		hint = "Точка не сохранена";
	} else if (state.home_status == HOME_STATUS_NO_GPS) {
		hint = "GPS недоступен!";
	} else if (state.home_status == HOME_STATUS_BUSY) {
		hint = "Сохранение точки...";
	} else if (state.home_save_confirm != 0) {
		hint = "Подтвердить?";
	}
#if UI_FEED_FOCUS
	/* The page is entered first (E or a double tap leaves it). */
	if (!state.nav_focus && state.home_status != HOME_STATUS_WAITING) {
		draw_centered((int)DISP_H - LINE_H,
			      UI_HAS_WHEEL ? "Нажми для выбора" : "Держи - открыть");
		return;
	}
#endif
	if (state.home_status != HOME_STATUS_WAITING) {
		draw_centered((int)DISP_H - 2 * LINE_H,
			      state.nav_active ? "СТОП" : "ПОЕХАЛИ!");
		if (!state.nav_active) {
			draw_centered((int)DISP_H - LINE_H, hint);
		}
	}
}

#endif
#endif /* !ZEPHCORE_UI_SERVER */

static void render_sensors(void)
{
	char buf[24];
	int y = CONTENT_Y;
	bool color = mc_display_has_color();

	/* Lazy read: only fetch sensors when the user is actually looking at
	 * this page.  Render is event-driven (schedule_render only on real UI
	 * events), so this never fires periodically when idle. */
	struct env_data edata;
	bool have_env = env_sensors_available() && env_sensors_read(&edata) == 0;

	if (have_env && edata.has_temperature) {
		int16_t t10 = (int16_t)(edata.temperature_c * 10);
		snprintf(buf, sizeof(buf), "Temp: %d.%d C",
			 t10 / 10, abs(t10 % 10));
		if (color) {
			draw_color_segments(y, "TMP ", buf, UI_COLOR_VALUE);
		} else {
			mc_display_text(0, y, buf, false);
		}
		y += LINE_H;
	}

	if (have_env && edata.has_pressure) {
		snprintf(buf, sizeof(buf), "Press: %u hPa",
			 (unsigned)edata.pressure_hpa);
		if (color) {
			draw_color_segments(y, "BAR ", buf, UI_COLOR_VALUE);
		} else {
			mc_display_text(0, y, buf, false);
		}
		y += LINE_H;
	}

	if (have_env && edata.has_humidity) {
		uint16_t h10 = (uint16_t)(edata.humidity_pct * 10);
		snprintf(buf, sizeof(buf), "Humid: %u.%u%%",
			 h10 / 10, h10 % 10);
		if (color) {
			draw_color_segments(y, "HUM ", buf, UI_COLOR_VALUE);
		} else {
			mc_display_text(0, y, buf, false);
		}
		y += LINE_H;
	}

	/* Battery at bottom */
	snprintf(buf, sizeof(buf), "Batt: %u%% (%umV)",
		 state.battery_pct,
		 state.battery_mv);
	if (color) {
		uint8_t pct = state.battery_pct;
		uint16_t batt_color = (pct <= 15) ? UI_COLOR_ERROR :
				      (pct <= 30) ? UI_COLOR_WARN : UI_COLOR_OK;

		snprintf(buf, sizeof(buf), "%u%% %umV", pct, state.battery_mv);
		draw_color_segments(y, "BAT ", buf, batt_color);
		draw_metric_bar(DISP_W - 44, y + 2, 42, 5, pct, 100, batt_color);
	} else {
		mc_display_text(0, y, buf, false);
	}
}

#ifndef ZEPHCORE_UI_SERVER
static void render_offgrid_mono(void)
{
	char buf[32];

	snprintf(buf, sizeof(buf), "Статус: %s",
		 state.offgrid_enabled ? "ВКЛ" : "ВЫКЛ");
	const char *const rows[] = { "Режим OFFGRID", buf };

	draw_centered_large(rows, 2);

	if (state.offgrid_confirm_time != 0) {
		draw_centered(HINT_Y, "Нажми подтвердить");
	} else {
		draw_centered(HINT_Y,
				  state.offgrid_enabled ? "Выключить" :
				  mesh_offgrid_available() ? "Включить"
							   : "Не на этой частоте");
	}
}

#if MC_DISPLAY_COLOR_PANEL
static void render_offgrid_color(void)
{
	char buf[32];
	int y = CONTENT_Y;

	draw_badge(0, y, "GRID", state.offgrid_enabled ? UI_COLOR_ACTIVE
							: UI_COLOR_DISABLED);
	mc_display_color_text(38, y, "ретрансляция",
			      state.offgrid_enabled ? UI_COLOR_ACTIVE
						    : UI_COLOR_LABEL);
	y += LINE_H + 4;
	snprintf(buf, sizeof(buf), "Статус %s",
		 state.offgrid_enabled ? "ВКЛ" : "ВЫКЛ");
	draw_centered_color(y, buf,
			    state.offgrid_enabled ? UI_COLOR_ACTIVE
						  : UI_COLOR_DISABLED);
	draw_centered_color(HINT_Y,
			    state.offgrid_confirm_time != 0 ?
				    "Нажми подтвердить" :
				    (state.offgrid_enabled ? "Выключить" :
				     mesh_offgrid_available() ? "Включить"
							      : "Не на этой частоте"),
			    state.offgrid_confirm_time != 0 ? UI_COLOR_WARN
							    : UI_COLOR_VALUE);
}
#endif /* MC_DISPLAY_COLOR_PANEL */

static void render_offgrid(void)
{
	/* Check if confirmation has expired */
	if (state.offgrid_confirm_time != 0 &&
		(k_uptime_get_32() - state.offgrid_confirm_time) > CONFIG_ZEPHCORE_UI_CONFIRM_WINDOW_MS) {
		state.offgrid_confirm_time = 0;
	}

#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_offgrid_color();
		return;
	}
#endif
	render_offgrid_mono();
}
#endif /* !ZEPHCORE_UI_SERVER */

bool ui_pages_dfu_needs_usb(void)
{
	return UI_UPDATE_DFU && ui_external_power_known() && !ui_external_power_present();
}

void ui_set_external_power(bool present)
{
	if (present == state.ext_power) {
		return;
	}
	state.ext_power = present;

	bool lit = present && !mc_display_is_on();

	if (lit) {
		mc_display_on_for(UI_POWER_LIGHT_MS);
	}
	if (lit || state.current_page == UI_PAGE_DFU || state.clock_face) {
		ui_request_render();
	}
}

/* The DFU page's line without USB, shortened where the panel is narrower. */
static const char *dfu_usb_text(int font_w)
{
	return fit_text("Подключи USB-кабель", "Подключи USB", font_w);
}

/* Without USB: the line above under the title, no hint, presses ignored. */
static void render_dfu_mono(void)
{
	const char *const rows[] = { UI_DFU_ACTION_LABEL, dfu_usb_text(FONT_W) };

	if (ui_pages_dfu_needs_usb()) {
		draw_centered_large(rows, 2);
		return;
	}
	draw_centered_large(rows, 1);
	if (mesh_ble_ota_remaining_s() > 0) {
		draw_centered(HINT_Y, "BLE OTA открыто");
	} else if (state.dfu_confirm_time != 0) {
		draw_centered(HINT_Y, "Нажми подтвердить");
	} else {
		draw_centered(HINT_Y, "Войти в DFU");
	}
}

#if MC_DISPLAY_COLOR_PANEL
static void render_dfu_color(void)
{
	int y = CONTENT_Y;

	draw_badge(0, y, "DFU", state.dfu_confirm_time != 0
					? UI_COLOR_WARN : UI_COLOR_ACTIVE);
	mc_display_color_text(32, y, UI_DFU_ACTION_LABEL, UI_COLOR_VALUE);
	if (ui_pages_dfu_needs_usb()) {
		draw_centered_color(y + LINE_H + 4, dfu_usb_text(COLOR_FONT_W), UI_COLOR_WARN);
		return;
	}
	if (mesh_ble_ota_remaining_s() > 0) {
		draw_centered_color(HINT_Y, "BLE OTA открыто", UI_COLOR_ACTIVE);
		return;
	}
	draw_centered_color(HINT_Y,
			    state.dfu_confirm_time != 0 ?
				    "Нажми подтвердить" : "Войти в DFU",
			    state.dfu_confirm_time != 0 ? UI_COLOR_WARN
							: UI_COLOR_VALUE);
}
#endif /* MC_DISPLAY_COLOR_PANEL */

#if UI_UPDATE_OTA
/* The OTA page: `start ota` over the bootloader's BLE DFU, on battery too. */
static void render_ota(void)
{
	if (state.ota_confirm_time != 0 &&
		(k_uptime_get_32() - state.ota_confirm_time) > CONFIG_ZEPHCORE_UI_CONFIRM_WINDOW_MS) {
		state.ota_confirm_time = 0;
	}
	const bool pending = state.ota_confirm_time != 0;
	const char *hint = pending ? "Нажми подтвердить" : "Войти в OTA";

#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		int y = CONTENT_Y;

		draw_badge(0, y, "OTA", pending ? UI_COLOR_WARN : UI_COLOR_ACTIVE);
		mc_display_color_text(32, y, "BLE OTA", UI_COLOR_VALUE);
		draw_centered_color(HINT_Y, hint, pending ? UI_COLOR_WARN : UI_COLOR_VALUE);
		return;
	}
#endif
	static const char *const row = "BLE OTA";

	draw_centered_large(&row, 1);
	draw_centered(HINT_Y, hint);
}
#endif

static void render_dfu(void)
{
	/* Check if confirmation has expired */
	if (state.dfu_confirm_time != 0 &&
		(k_uptime_get_32() - state.dfu_confirm_time) > CONFIG_ZEPHCORE_UI_CONFIRM_WINDOW_MS) {
		state.dfu_confirm_time = 0;
	}
	/* No USB: no confirm can be under way. */
	if (ui_pages_dfu_needs_usb()) {
		state.dfu_confirm_time = 0;
	}

#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_dfu_color();
		return;
	}
#endif
	render_dfu_mono();
}

static void render_shutdown_mono(void)
{
	static const char *const row = "Выключение";

	draw_centered_large(&row, 1);
	draw_centered(HINT_Y, state.shutdown_confirm_time != 0 ?
		      "Нажми подтвердить" : "Нажми запуск");
}

#if MC_DISPLAY_COLOR_PANEL
static void render_shutdown_color(void)
{
	int y = CONTENT_Y;

	draw_badge(0, y, "PWR", state.shutdown_confirm_time != 0
					? UI_COLOR_WARN : UI_COLOR_ERROR);
	mc_display_color_text(32, y, "выключение", UI_COLOR_VALUE);
	draw_centered_color(HINT_Y,
			    state.shutdown_confirm_time != 0 ?
				    "Нажми подтвердить" : "Нажми запуск",
			    state.shutdown_confirm_time != 0 ? UI_COLOR_WARN
							    : UI_COLOR_VALUE);
}
#endif /* MC_DISPLAY_COLOR_PANEL */

static void render_shutdown(void)
{
	/* Check if confirmation has expired */
	if (state.shutdown_confirm_time != 0 &&
		(k_uptime_get_32() - state.shutdown_confirm_time) > CONFIG_ZEPHCORE_UI_CONFIRM_WINDOW_MS) {
		state.shutdown_confirm_time = 0;
	}

#if MC_DISPLAY_COLOR_PANEL
	if (mc_display_has_color()) {
		render_shutdown_color();
		return;
	}
#endif
	render_shutdown_mono();
}

#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
/* Face icons, MSB first, rows padded to bytes. */
struct face_icon {
	const uint8_t *bits;
	uint8_t w;
	uint8_t h;
};

static const uint8_t charge_bits[] = {	/* lightning bolt: on external power */
	0x0F, 0x1E, 0x1C, 0x38, 0x7F, 0xFE, 0x1C, 0x18, 0x30, 0x20, 0x60, 0x40, 0x80,
};
static const struct face_icon charge_icon = { charge_bits, 8, 13 };

#ifndef ZEPHCORE_UI_SERVER
static const uint8_t ble_bits[] = {	/* Bluetooth rune: advertising */
	0x08, 0x0C, 0x0A, 0x49, 0x2A, 0x1C, 0x08, 0x1C, 0x2A, 0x49, 0x0A, 0x0C, 0x08,
};
static const uint8_t ble_conn_bits[] = {	/* the rune between dots: connected */
	0x01, 0x00, 0x01, 0x80, 0x01, 0x40, 0x09, 0x20, 0x05, 0x40, 0x03, 0x80, 0xC1, 0x0C,
	0x03, 0x80, 0x05, 0x40, 0x09, 0x20, 0x01, 0x40, 0x01, 0x80, 0x01, 0x00,
};
static const uint8_t msg_bits[] = {	/* envelope */
	0xFF, 0xF8, 0xC0, 0x18, 0xA0, 0x28, 0x90, 0x48, 0x88, 0x88, 0x85, 0x08,
	0x82, 0x08, 0x80, 0x08, 0xFF, 0xF8,
};
static const struct face_icon ble_icon = { ble_bits, 8, 13 };
static const struct face_icon ble_conn_icon = { ble_conn_bits, 14, 13 };
static const struct face_icon msg_icon = { msg_bits, 13, 9 };
#endif
#if ZEPHCORE_HAS_GPS
static const uint8_t gps_bits[] = {	/* location pin */
	0x1C, 0x00, 0x63, 0x00, 0x41, 0x00, 0x88, 0x80, 0x9C, 0x80, 0x88, 0x80, 0x41, 0x00,
	0x41, 0x00, 0x22, 0x00, 0x22, 0x00, 0x14, 0x00, 0x14, 0x00, 0x08, 0x00,
};
static const uint8_t gps_fix_bits[] = {	/* the pin filled: a fix */
	0x1C, 0x00, 0x7F, 0x00, 0x7F, 0x00, 0xF7, 0x80, 0xE3, 0x80, 0xF7, 0x80, 0x7F, 0x00,
	0x7F, 0x00, 0x3E, 0x00, 0x3E, 0x00, 0x1C, 0x00, 0x1C, 0x00, 0x08, 0x00,
};
static const struct face_icon gps_icon = { gps_bits, 9, 13 };
static const struct face_icon gps_fix_icon = { gps_fix_bits, 9, 13 };
#ifndef ZEPHCORE_UI_SERVER
static const uint8_t trk_bits[] = {	/* pin sending waves: tracking */
	0x07, 0x00, 0x08, 0x80, 0x50, 0x50, 0x92, 0x48, 0x90, 0x48, 0x48, 0x90,
	0x08, 0x80, 0x05, 0x00, 0x05, 0x00, 0x02, 0x00,
};
static const uint8_t geo_bits[] = {	/* zone: geofence */
	0x0E, 0x00, 0x31, 0x80, 0x40, 0x40, 0x40, 0x40, 0x84, 0x20, 0x8E, 0x20,
	0x84, 0x20, 0x40, 0x40, 0x40, 0x40, 0x31, 0x80, 0x0E, 0x00,
};
static const uint8_t nav_bits[] = {	/* arrow: navigation */
	0x04, 0x00, 0x04, 0x00, 0x0E, 0x00, 0x0E, 0x00, 0x1F, 0x00, 0x1F, 0x00,
	0x3F, 0x80, 0x3B, 0x80, 0x71, 0xC0, 0x60, 0xC0, 0x80, 0x20,
};
static const struct face_icon trk_icon = { trk_bits, 13, 10 };
static const struct face_icon geo_icon = { geo_bits, 11, 11 };
static const struct face_icon nav_icon = { nav_bits, 11, 11 };
#endif
#endif

#if UI_WATCH
static const uint8_t sunrise_bits[] = {	/* an arrow up off the horizon */
	0x10, 0x38, 0x7C, 0x10, 0x10, 0x00, 0xFE,
};
static const uint8_t sunset_bits[] = {	/* an arrow down to the horizon */
	0x10, 0x10, 0x7C, 0x38, 0x10, 0x00, 0xFE,
};
static const struct face_icon sunrise_icon = { sunrise_bits, 7, 7 };
static const struct face_icon sunset_icon = { sunset_bits, 7, 7 };
#endif
#if UI_STEPS
/* Footprints: the day's steps. */
static const uint8_t steps_bits[] = {
	0x70, 0x00, 0xF8, 0x00, 0xF8, 0x00, 0xF8, 0x00, 0x71, 0xC0, 0x03, 0xE0,
	0x73, 0xE0, 0x73, 0xE0, 0x01, 0xC0, 0x00, 0x00, 0x01, 0xC0, 0x01, 0xC0,
};
static const uint8_t steps_small_bits[] = {
	0xC0, 0xC0, 0xD8, 0x18, 0xD8, 0x00, 0x18,
};
static const struct face_icon steps_icon = { steps_bits, 11, 12 };
static const struct face_icon steps_small_icon = { steps_small_bits, 5, 7 };
#endif
#if UI_ALARMS
/* Bells, filled: an alarm is on. A little taller than the capitals of the
 * 10x16 and the 6x8 font beside them (AM/PM). */
static const uint8_t alarm_bits[] = {
	0x04, 0x00, 0x0E, 0x00, 0x1F, 0x00, 0x3F, 0x80, 0x3F, 0x80, 0x3F, 0x80,
	0x3F, 0x80, 0x7F, 0xC0, 0xFF, 0xE0, 0xFF, 0xE0, 0x00, 0x00, 0x0E, 0x00,
};
static const uint8_t alarm_small_bits[] = {
	0x20, 0x70, 0x70, 0x70, 0xF8, 0xF8, 0x20,
};
static const struct face_icon alarm_icon = { alarm_bits, 11, 12 };
static const struct face_icon alarm_small_icon = { alarm_small_bits, 5, 7 };

static bool any_alarm_on(void)
{
	for (uint8_t i = 0; i < ALARM_COUNT; i++) {
		bool on;
		uint16_t minute;
		uint8_t days, tune;

		alarm_get(i, &on, &minute, &days, &tune);
		if (on) {
			return true;
		}
	}
	return false;
}
#endif

#define FACE_ICON_GAP   4
#define FACE_DATE_SCALE 3	/* the 6x8 font, 18x24 a cell */
#define FACE_BATT_TERM_W 3	/* the terminal, on the right */
#define FACE_BATT_TERM_H 7
#define FACE_BATT_W     30	/* a 27x13 body and the terminal */
#define FACE_BATT_H     13
#define FACE_BATT_FILL  (FACE_BATT_W - FACE_BATT_TERM_W - 2) /* the inside at 100 % */

/* The battery at x, centred on a text row at y: the inside of the body
 * filled to the charge, from the far end towards the terminal. */
static void face_battery_draw(int x, int y, uint8_t pct)
{
	int top = y + MAX(0, (FONT_H - FACE_BATT_H) / 2);
	int body_w = FACE_BATT_W - FACE_BATT_TERM_W;
	int fill = (FACE_BATT_FILL * MIN(pct, 100) + 50) / 100;

	mc_display_fill_rect(x, top, body_w, 1);
	mc_display_fill_rect(x, top + FACE_BATT_H - 1, body_w, 1);
	mc_display_fill_rect(x, top, 1, FACE_BATT_H);
	mc_display_fill_rect(x + body_w - 1, top, 1, FACE_BATT_H);
	mc_display_fill_rect(x + body_w, top + (FACE_BATT_H - FACE_BATT_TERM_H) / 2,
			     FACE_BATT_TERM_W, FACE_BATT_TERM_H);
	if (fill > 0) {
		mc_display_fill_rect(x + 1, top + 1, fill, FACE_BATT_H - 2);
	}
}

/* An icon at x, centred on a text row at y. */
static void face_icon_draw(int x, int y, const struct face_icon *icon)
{
	mc_display_xbm(x, y + MAX(0, (FONT_H - icon->h) / 2), icon->bits, icon->w, icon->h);
}

/* The face's time and date, local: HH:MM, or H:MM with *ampm "AM"/"PM"
 * when state.clock_12h; the date YYYY-MM-DD when state.date_iso. Left at
 * "--:--" and "" until the clock is set. */
static void face_time(char hhmm[6], char date[11], const char **ampm)
{
	*ampm = NULL;
	if (state.rtc_epoch <= 1735689600) {
		return;
	}
	ui_format_local_clock(state.rtc_epoch, hhmm, 6, date, 11);
	if (state.date_iso) {
		ui_format_local_date(state.rtc_epoch, true, date, 11);
	}
	if (state.clock_12h) {
		bool pm;

		ui_format_12h(ui_local_day_seconds(state.rtc_epoch), hhmm, 6, &pm);
		*ampm = pm ? "PM" : "AM";
	}
}

/* The face's rows between the top row and the date, evenly spaced: the
 * messages waiting, the clock at `scale`, the uptime; then the date, midway
 * between the uptime and the bottom row. */
struct face_rows {
	int gap;	/* between the rows */
	int msg_y;
	int time_y;
	int scale;
	int up_y;
	int date_y;
};

static void face_rows(struct face_rows *r)
{
	int top = TOP_BAR_Y + FONT_H;
	int date_h = 7 * FACE_DATE_SCALE;
	int avail;
	int gap;

	r->date_y = DISP_H - LINE_H - date_h - 2;
	avail = r->date_y - top;
	r->scale = MAX(1, MIN(DISP_W / 30, (avail - 2 * FONT_H - 8) / 8));
	gap = MAX(0, (avail - 2 * FONT_H - 7 * r->scale) / 4);
	r->gap = gap;
	r->msg_y = top + gap;
	r->time_y = r->msg_y + FONT_H + gap;
	r->up_y = r->time_y + 7 * r->scale + gap;
	/* The date midway between the uptime's row and the bottom row. */
	r->date_y = (r->up_y + FONT_H + (int)DISP_H - LINE_H - date_h) / 2;
}

/* The time at the face's place and size, AM/PM on the row above, flush with
 * the digits' right; the date under it all. */
/* The right edge of the time's digits. */
static int face_time_right(const struct face_rows *r, const char *hhmm)
{
	int time_w = (int)strlen(hhmm) * 6 * r->scale - r->scale;

	return MIN((int)DISP_W, ((int)DISP_W - time_w) / 2 + time_w);
}

static void face_draw_time(const struct face_rows *r, const char *hhmm, const char *date,
			   const char *ampm)
{
	int time_w = (int)strlen(hhmm) * 6 * r->scale - r->scale;
	int x = (DISP_W - time_w) / 2;

	mc_display_text_scaled(MAX(0, x), MAX(0, r->time_y), hhmm, r->scale);
	if (ampm) {
		mc_display_text(face_time_right(r, hhmm) - 2 * FONT_W, r->msg_y, ampm, false);
	}
	if (date[0]) {
		int date_w = (int)strlen(date) * 6 * FACE_DATE_SCALE - FACE_DATE_SCALE;

		mc_display_text_scaled(MAX(0, (DISP_W - date_w) / 2), r->date_y, date,
				       FACE_DATE_SCALE);
	}
}

#if UI_WATCH
/* The face's sun row at y: the sunrise at the left edge and the sunset at
 * the right, at the node's position on today's local date, in the face's
 * format, or the polar day or night centred. False without a position or a
 * set clock. */
static bool face_sun_draw(int y)
{
	uint16_t rise, set;
	char a[12], b[12];
	enum sun_day sun;

	if (!state.pos_valid || state.rtc_epoch <= 1735689600) {
		return false;
	}
	sun = sun_times(state.rtc_epoch + (int32_t)state.tz_offset_min * 60, state.tz_offset_min,
			state.pos_lat_e6 / 1e6, state.pos_lon_e6 / 1e6, &rise, &set);
	if (sun != SUN_RISES_SETS) {
		draw_centered(y, sun == SUN_POLAR_DAY ? "Полярный день" : "Полярная ночь");
		return true;
	}
	clock_minute_text(rise, a, sizeof(a));
	clock_minute_text(set, b, sizeof(b));

	int text_gap = 2;
	int x = (int)DISP_W - (int)strlen(b) * FONT_W;

	face_icon_draw(0, y, &sunrise_icon);
	mc_display_text(sunrise_icon.w + text_gap, y, a, false);
	face_icon_draw(x - text_gap - sunset_icon.w, y, &sunset_icon);
	mc_display_text(x, y, b, false);
	return true;
}
#endif

/* Watch face. Top row: a battery (filled to the charge) and the percentage
 * left, and in the right corner the icons of what is on — BLE (the rune
 * between dots while a client is connected), tracking, geofence,
 * navigation, GPS (filled with a fix) with the satellites in view, none at
 * 0 (as last pushed: the count alone never repaints the face). Then local
 * HH:MM as large as the panel allows (12-hour H:MM with AM/PM on the row
 * above, at its right, when state.clock_12h; the date YYYY-MM-DD when
 * state.date_iso), above it an envelope with the count of
 * messages waiting for the app while there are any, under it the uptime, and
 * the date one row above the bottom, the 6x8 font at FACE_DATE_SCALE; the
 * day's steps at the left of the AM/PM row while counted. The 6x8 cell has
 * a blank last column and row. */
static void render_clock(void)
{
	char hhmm[6] = "--:--";
	char date[11] = "";
	char buf[32];	/* UTF-8 uptime "12д 3ч 15м" */
	const char *ampm;
	struct face_rows rows;
	int x;

	face_time(hhmm, date, &ampm);

	/* Top left: the battery, a bolt on external power, the percentage. */
	if (state.battery_mv > 0) {
		x = FACE_BATT_W + FACE_ICON_GAP;
		face_battery_draw(0, TOP_BAR_Y, state.battery_pct);
		if (state.ext_power) {
			/* As far from the battery as the digits, which start 3
			 * columns into their cell, are from the bolt. */
			x += 3;
			face_icon_draw(x, TOP_BAR_Y, &charge_icon);
			x += charge_icon.w + FACE_ICON_GAP;
		}
		snprintf(buf, sizeof(buf), "%u%%", state.battery_pct);
		mc_display_text(x, TOP_BAR_Y, buf, false);
	}

	/* Top right: the icons of what is on, laid out, then drawn. */
	const struct face_icon *icons[5];
	int n_icons = 0;
	char sats[4] = "";
	int group_w = 0;

#ifndef ZEPHCORE_UI_SERVER
	if (state.ble_enabled) {
		icons[n_icons++] = ble_link_up() ? &ble_conn_icon : &ble_icon;
	}
#endif
#if ZEPHCORE_HAS_GPS
#ifndef ZEPHCORE_UI_SERVER
	if (state.tracking_enabled) {
		icons[n_icons++] = &trk_icon;
	}
	if (state.geo_enabled) {
		icons[n_icons++] = &geo_icon;
	}
	if (state.nav_active) {
		icons[n_icons++] = &nav_icon;
	}
#endif
	if (state.gps_enabled) {
		icons[n_icons++] = state.gps_has_fix ? &gps_fix_icon : &gps_icon;
		if (state.gps_satellites > 0) {
			snprintf(sats, sizeof(sats), "%u", state.gps_satellites);
		}
	}
#endif
	for (int i = 0; i < n_icons; i++) {
		group_w += icons[i]->w + (i ? FACE_ICON_GAP : 0);
	}
	if (sats[0]) {
		group_w += 1 + (int)strlen(sats) * FONT_W;
	}
	x = DISP_W - group_w;
	for (int i = 0; i < n_icons; i++) {
		face_icon_draw(x, TOP_BAR_Y, icons[i]);
		x += icons[i]->w + FACE_ICON_GAP;
	}
	if (sats[0]) {
		mc_display_text(x - FACE_ICON_GAP + 1, TOP_BAR_Y, sats, false);
	}

	/* The messages waiting (only while there are any; its place is kept),
	 * the clock, the uptime, the date. */
	face_rows(&rows);
	face_draw_time(&rows, hhmm, date, ampm);
#if UI_ALARMS
	/* A bell while an alarm is on: before AM/PM, or where AM/PM would end. */
	if (any_alarm_on()) {
		const struct face_icon *bell = FONT_H >= 16 ? &alarm_icon : &alarm_small_icon;
		int right = face_time_right(&rows, hhmm);

		face_icon_draw(ampm ? right - 2 * FONT_W - 2 - bell->w : right - bell->w,
			       rows.msg_y, bell);
	}
#endif
#if UI_STEPS
	/* The day's steps at the left of the AM/PM row while counted, as far in
	 * from the left edge as AM/PM is from the right one. */
	if (steps_enabled()) {
		const struct face_icon *feet = FONT_H >= 16 ? &steps_icon : &steps_small_icon;
		int left = (int)DISP_W - face_time_right(&rows, hhmm);

		snprintf(buf, sizeof(buf), "%u", (unsigned)steps_today());
		face_icon_draw(left, rows.msg_y, feet);
		mc_display_text(left + feet->w + 2, rows.msg_y, buf, false);
	}
#endif
#ifndef ZEPHCORE_UI_SERVER
	if (state.msg_count > 0) {
		int w;

		snprintf(buf, sizeof(buf), "%u", state.msg_count);
		w = msg_icon.w + FACE_ICON_GAP + (int)strlen(buf) * FONT_W;
		x = (DISP_W - w) / 2;
		face_icon_draw(x, rows.msg_y, &msg_icon);
		mc_display_text(x + msg_icon.w + FACE_ICON_GAP, rows.msg_y, buf, false);
	}
#endif

	/* The uptime under the clock, or on the bottom row below the sun where
	 * the node is. */
	int up_y = rows.up_y;

#if UI_WATCH
	/* The sun half a gap nearer the time than the uptime's row. */
	if (face_sun_draw(rows.up_y - rows.gap / 2)) {
		up_y = (int)DISP_H - LINE_H;
	}
#endif
	uint32_t up_s = (uint32_t)(k_uptime_get() / 1000);

	if (up_s >= 86400U) {
		snprintf(buf, sizeof(buf), "%uд %uч %uм", up_s / 86400U,
			 (up_s % 86400U) / 3600U, (up_s % 3600U) / 60U);
	} else {
		snprintf(buf, sizeof(buf), "%uч %uм", up_s / 3600U, (up_s % 3600U) / 60U);
	}
	draw_centered(up_y, buf);
}

#if UI_ALARMS
static const uint8_t bell_bits[] = {	/* a bell: an alarm is ringing */
	0x00, 0x18, 0x00, 0x00, 0x3C, 0x00, 0x00, 0xFF, 0x00, 0x03, 0xFF, 0xC0,
	0x07, 0xFF, 0xE0, 0x0F, 0xFF, 0xF0, 0x0F, 0xFF, 0xF0, 0x1F, 0xFF, 0xF8,
	0x1F, 0xFF, 0xF8, 0x1F, 0xFF, 0xF8, 0x1F, 0xFF, 0xF8, 0x1F, 0xFF, 0xF8,
	0x1F, 0xFF, 0xF8, 0x3F, 0xFF, 0xFC, 0x3F, 0xFF, 0xFC, 0x7F, 0xFF, 0xFE,
	0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x3C, 0x00,
	0x00, 0x3C, 0x00, 0x00, 0x18, 0x00,
};
static const struct face_icon bell_icon = { bell_bits, 24, 22 };

/* A ringing alarm owns the panel: the time and the date where the clock
 * face has them, the bell in the messages' row, the alarm's name in the
 * uptime's, twice the font's size where it fits, the keys at the bottom. */
#define ALARM_NAME_SCALE 2

static void render_alarm(int idx)
{
	char hhmm[6] = "--:--";
	char date[11] = "";
	char name[ALARM_NAME_SIZE];
	const char *ampm;
	struct face_rows rows;
	int name_w;

	face_time(hhmm, date, &ampm);
	face_rows(&rows);
	face_draw_time(&rows, hhmm, date, ampm);
	mc_display_xbm((DISP_W - bell_icon.w) / 2,
		       MAX(0, rows.msg_y + (FONT_H - bell_icon.h) / 2),
		       bell_icon.bits, bell_icon.w, bell_icon.h);

	alarm_name((uint8_t)idx, name, sizeof(name));
	name_w = text_cols(name) * 6 * ALARM_NAME_SCALE - ALARM_NAME_SCALE;
	if (name_w <= (int)DISP_W) {
		mc_display_text_scaled((DISP_W - name_w) / 2,
				       rows.up_y + (FONT_H - 8 * ALARM_NAME_SCALE) / 2,
				       name, ALARM_NAME_SCALE);
	} else {
		clip_cols(name, MAX_CHARS);
		draw_centered(rows.up_y, name);
	}
	char hint[80];

	snprintf(hint, sizeof(hint),
		 UI_HAS_WHEEL ? "E - %u мин, держи энкодер - выкл" :
		 ENTER_FROM_HOLD ? "Держи - выкл, нажми - %u мин" :
		 "E: держи - выкл, нажми - %u мин", alarm_snooze_minutes());
	const int cols = text_cols(hint);

	/* Too long for the page font: the 6x8 font shows it whole. */
	if (cols * FONT_W > (int)DISP_W) {
		mc_display_text_scaled(((int)DISP_W - cols * 6) / 2,
				       (int)DISP_H - LINE_H + (LINE_H - 8) / 2, hint, 1);
	} else {
		draw_centered((int)DISP_H - LINE_H, hint);
	}
}
#endif
#endif

#if UI_WATCH
/* The scale of a stopwatch or timer reading: the clock face's where it
 * fits the width. */
static int timer_reading_scale(const char *text)
{
	return MAX(1, MIN((int)DISP_W / 30, (int)DISP_W / ((int)strlen(text) * 6)));
}

/* A reading centred across at y; returns its height. */
static int timer_reading_draw(int y, uint32_t seconds)
{
	char buf[16];
	int scale, w;

	timer_format(seconds, buf, sizeof(buf));
	scale = timer_reading_scale(buf);
	w = (int)strlen(buf) * 6 * scale - scale;
	mc_display_text_scaled(MAX(0, ((int)DISP_W - w) / 2), y, buf, scale);
	return 8 * scale;
}

/* The STOPWATCH page: its reading large in the middle of the panel,
 * Запущен / Пауза above it; a press starts or pauses it, the light key
 * resets it (ui_task.c). */
static void render_stopwatch(void)
{
	char buf[16];
	uint32_t s = stopwatch_s();
	int scale;
	int y;

	timer_format(s, buf, sizeof(buf));
	scale = timer_reading_scale(buf);
	/* The digits' 7 lit rows on the panel's middle. */
	y = ((int)DISP_H - 7 * scale) / 2;
	draw_centered(y - 2 * LINE_H, stopwatch_running() ? "Запущен" : s ? "Пауза" : "");
	timer_reading_draw(y, s);
#if UI_HAS_WHEEL
	draw_centered((int)DISP_H - LINE_H,
		      stopwatch_running() ? "Пауза / E - сброс" : "Старт / E - сброс");
#elif ENTER_FROM_HOLD
	draw_centered((int)DISP_H - LINE_H,
		      !state.sw_focus ? "Держи - открыть" :
		      stopwatch_running() ? "Пауза/держи - сброс" : "Старт/держи - сброс");
#else
	draw_centered((int)DISP_H - LINE_H,
		      stopwatch_running() ? "Пауза/держи - сброс" : "Старт/держи - сброс");
#endif
}
#endif

#if UI_STEPS
/* The STEPS page: the day's steps large in the middle of the panel, "99 000"
 * as wide as the panel takes, the noun under them, the counter's state above;
 * a press turns it on or off (ui_task.c). */
#define STEPS_WORD_SCALE 3
static void render_steps(void)
{
	char buf[14];
	uint32_t n = steps_today();
	const char *word = steps_text_word(n);
	bool on = steps_enabled();
	int scale, w, y, h;

	steps_text_count(n, buf, sizeof(buf));
	scale = timer_reading_scale(buf);
	/* The digits and the noun, 7 lit rows each, a third of the digits'
	 * height apart, on the panel's middle. */
	h = 7 * scale + 7 * scale / 3 + 7 * STEPS_WORD_SCALE;
	y = ((int)DISP_H - h) / 2;
	draw_centered(MAX(CONTENT_Y, y - LINE_H - 4), on ? "Шагомер: ВКЛ" : "Шагомер: ВЫКЛ");
	w = (int)strlen(buf) * 6 * scale - scale;
	mc_display_text_scaled(MAX(0, ((int)DISP_W - w) / 2), y, buf, scale);
	y += 7 * scale + 7 * scale / 3;
	w = text_cols(word) * 6 * STEPS_WORD_SCALE - STEPS_WORD_SCALE;
	mc_display_text_scaled(MAX(0, ((int)DISP_W - w) / 2), y, word, STEPS_WORD_SCALE);
	draw_centered((int)DISP_H - LINE_H, on ? "Выключить шагомер" : "Включить шагомер");
}
#endif

#if UI_ALARMS

/* The TIMER page: what is left, large, then its rows; entered, the encoder
 * moves along the rows and a press runs one. */
static void render_timer(void)
{
	static const char *const labels[UI_TMR_ITEMS] = { "Минуты", "", "Сброс" };
	char reading[16];
	int scale;
	int y;

	timer_format(timer_left_s(), reading, sizeof(reading));
	scale = timer_reading_scale(reading);
	/* The rows under the reading's place; the digits' 7 lit rows midway
	 * between the separator and them. */
	y = CONTENT_Y + LINE_H / 2 + 8 * scale + LINE_H;
	timer_reading_draw(SEP_Y + 1 + (y - SEP_Y - 1 - 7 * scale) / 2, timer_left_s());
	for (int i = 0; i < UI_TMR_ITEMS; i++) {
		char buf[8] = "";
		const char *v = buf;
		const char *label = labels[i];

		if (i == UI_TMR_TIMER) {
			label = timer_running() ? "Пауза" : "Старт";
		} else if (i == UI_TMR_MINUTES) {
			snprintf(buf, sizeof(buf), "%u", timer_minutes());
		}
		mc_display_text(0, y, label, false);
		mc_display_text(DISP_W - text_cols(v) * FONT_W, y, v, false);
		if (state.tmr_level > 0 && i == state.tmr_sel) {
			mc_display_invert_rect(0, y, (int)DISP_W, LINE_H);
		}
		y += LINE_H;
	}
	draw_centered((int)DISP_H - LINE_H,
		      state.tmr_level == 0 ? "Нажми для выбора" :
		      UI_HAS_WHEEL ? "Нажми / E - назад" : "Держи - выбрать");
}
#endif

static void render_status(void)
{
	char buf[48];	/* UTF-8 */
	int y = CONTENT_Y;
	bool color = mc_display_has_color();

	if (ui_tiny()) {
		uint32_t up_s = (uint32_t)(k_uptime_get() / 1000);

		snprintf(buf, sizeof(buf), "Раб %uд%02uч",
			 up_s / 86400, (up_s % 86400) / 3600);
		draw_centered(centered_row(0, 3), buf);

		if (state.rtc_epoch > 1735689600) {
			uint32_t ds = ui_local_day_seconds(state.rtc_epoch);

			snprintf(buf, sizeof(buf), "%02u:%02u %s",
				 (unsigned)(ds / 3600), (unsigned)((ds % 3600) / 60),
				 tz_label());
		} else {
			snprintf(buf, sizeof(buf), "нет врем.");
		}
		draw_centered(centered_row(1, 3), buf);

		if (state.battery_mv > 0) {
			uint8_t pct = state.battery_pct;

			snprintf(buf, sizeof(buf), "Бат %u%%", pct);
			draw_centered(centered_row(2, 3), buf);
		}
		return;
	}

	/* Role label */
#if defined(CONFIG_ZEPHCORE_ROLE_ROOM_SERVER)
	static const char role[] = "СЕРВЕР", role_lc[] = "сервер";
#else
	static const char role[] = "РЕПИТЕР", role_lc[] = "репитер";
#endif
	if (color) {
		draw_badge(0, y, "РЕЖИМ", UI_COLOR_ACTIVE);
		mc_display_color_text(color_text_width("РЕЖИМ") + 8, y, role_lc, UI_COLOR_VALUE);
	} else {
		draw_centered(y, role);
	}
	y += LINE_H;

	/* Uptime */
	uint32_t up_s = (uint32_t)(k_uptime_get() / 1000);
	uint32_t days = up_s / 86400;
	uint32_t hours = (up_s % 86400) / 3600;
	uint32_t mins = (up_s % 3600) / 60;

	if (color) {
		snprintf(buf, sizeof(buf), "%uд %uч %uм", days, hours, mins);
		draw_color_segments(y, "Работа ", buf, UI_COLOR_VALUE);
	} else {
		snprintf(buf, sizeof(buf), "Работа: %uд %uч %uм", days, hours, mins);
		mc_display_text(0, y, buf, false);
	}
	y += LINE_H;

	/* Clock — only if RTC has been synced (after Jan 1 2025) */
	if (state.rtc_epoch > 1735689600) {
		uint32_t day_sec = ui_local_day_seconds(state.rtc_epoch);
		uint8_t hh = day_sec / 3600;
		uint8_t mm = (day_sec % 3600) / 60;
		uint8_t ss = day_sec % 60;

		if (color) {
			snprintf(buf, sizeof(buf), "%02u:%02u:%02u %s", hh, mm, ss, tz_label());
			draw_color_segments(y, "Время ", buf, UI_COLOR_OK);
		} else {
			/* "Время:", or "T:" where a long zone label would not fit. */
			snprintf(buf, sizeof(buf), "Время: %02u:%02u:%02u %s", hh, mm, ss,
				 tz_label());
			if (text_cols(buf) * FONT_W > (int)DISP_W) {
				snprintf(buf, sizeof(buf), "T: %02u:%02u:%02u %s", hh, mm, ss,
					 tz_label());
			}
			mc_display_text(0, y, buf, false);
		}
	} else {
		if (color) {
			draw_color_segments(y, "Время ", "не задано", UI_COLOR_WARN);
		} else {
			mc_display_text(0, y, "Время не задано", false);
		}
	}
	y += LINE_H;

	/* Battery */
	if (state.battery_mv > 0) {
		uint8_t pct = state.battery_pct;

		/* "Батарея:", or "Бат:" where the line would not fit. */
		snprintf(buf, sizeof(buf), "Батарея: %u%% (%uмВ)", pct, state.battery_mv);
		if (text_cols(buf) * FONT_W > (int)DISP_W) {
			snprintf(buf, sizeof(buf), "Бат: %u%% (%uмВ)", pct, state.battery_mv);
		}
		if (color) {
			uint16_t batt_color = (pct <= 15) ? UI_COLOR_ERROR :
					      (pct <= 30) ? UI_COLOR_WARN : UI_COLOR_OK;

			snprintf(buf, sizeof(buf), "%u%% %uмВ", pct, state.battery_mv);
			draw_color_segments(y, "Бат ", buf, batt_color);
			draw_metric_bar(DISP_W - 44, y + 2, 42, 5, pct, 100,
					batt_color);
		} else {
			mc_display_text(0, y, buf, false);
		}
	}
}

/* ========== Page render dispatch ========== */

typedef void (*page_render_fn)(void);

static const page_render_fn renderers[] = {
#ifndef ZEPHCORE_UI_SERVER
	[UI_PAGE_MESSAGES]  = render_messages,
	[UI_PAGE_PUBLIC]    = render_public,
	[UI_PAGE_RECENT]    = render_recent,
#endif /* !ZEPHCORE_UI_SERVER */
	[UI_PAGE_RADIO]     = render_radio,
	[UI_PAGE_TRAFFIC]   = render_traffic,
#ifndef ZEPHCORE_UI_SERVER
	[UI_PAGE_BLUETOOTH] = render_bluetooth,
#ifdef CONFIG_ZEPHCORE_COMPANION_WIFI
	[UI_PAGE_WIFI]      = render_wifi,
#endif
#endif /* !ZEPHCORE_UI_SERVER */
	[UI_PAGE_ADVERT]    = render_advert,
#if ZEPHCORE_HAS_GPS
	[UI_PAGE_GPS]       = render_gps,
#ifndef ZEPHCORE_UI_SERVER
	[UI_PAGE_TRACKING]  = render_tracking,
#endif
#endif
#ifndef ZEPHCORE_UI_SERVER
	[UI_PAGE_SOS]       = render_sos,
#if ZEPHCORE_HAS_GPS
	[UI_PAGE_GPS_HOME]  = render_gps_home,
#endif
#endif
#ifndef ZEPHCORE_UI_SERVER
	[UI_PAGE_BUZZER]    = render_buzzer,
#endif /* !ZEPHCORE_UI_SERVER */
#if MC_DISPLAY_HAS_BACKLIGHT
	[UI_PAGE_BACKLIGHT] = render_backlight,
#endif
	[UI_PAGE_LEDS]      = render_leds,
	[UI_PAGE_SENSORS]   = render_sensors,
#ifndef ZEPHCORE_UI_SERVER
	[UI_PAGE_OFFGRID]   = render_offgrid,
#endif /* !ZEPHCORE_UI_SERVER */
	[UI_PAGE_DFU]       = render_dfu,
#if UI_UPDATE_OTA
	[UI_PAGE_OTA]       = render_ota,
#endif
#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
	[UI_PAGE_BRIDGE]    = render_bridge,
	[UI_PAGE_BRIDGE_INFO] = render_bridge_info,
#endif /* CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE */
	[UI_PAGE_SHUTDOWN]  = render_shutdown,
	[UI_PAGE_STATUS]    = render_status,
#if !defined(ZEPHCORE_UI_SERVER) && ZEPHCORE_HAS_GPS
	[UI_PAGE_GEO]       = render_geo,
#endif
#if UI_WATCH
	[UI_PAGE_CLOCK]     = render_clock_settings,
#endif
#if UI_WATCH
	[UI_PAGE_STOPWATCH] = render_stopwatch,
#if UI_STEPS
	[UI_PAGE_STEPS]     = render_steps,
#endif
#endif
#if UI_ALARMS
	[UI_PAGE_TIMER]     = render_timer,
#endif
};

/* ========== Public API ========== */

struct ui_state *ui_pages_get_state(void)
{
	return &state;
}

void ui_pages_render(void)
{
	/* Refresh battery lazily — ADC only fires when the cached reading is
	 * stale (≥30 s).  Render is event-driven, so during idle this never
	 * runs.  Telemetry / stats paths bypass the cache entirely. */
	ui_refresh_battery();

	mc_display_clear();

	/* Tiny panels flash the page title briefly after a change, then fall
	 * through to content on the follow-up render (scheduled by the UI task
	 * via ui_pages_flash_remaining_ms()). */
	if (ui_tiny() && k_uptime_get_32() < tiny_flash_until) {
		render_tiny_title();
		mc_display_finalize();
		return;
	}

#if UI_ALARMS
	int ringing = alarm_ringing();

	if (ringing >= 0) {
		render_alarm(ringing);
		mc_display_finalize();
		return;
	}
#endif
#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
	/* The clock face owns the whole panel. */
	if (state.clock_face) {
		render_clock();
		mc_display_finalize();
		return;
	}
#endif

	/* A page hidden while it was up (the receiver went missing) gives way
	 * to the next one shown. */
	if (!page_shown(active_pages[current_page_idx])) {
		ui_pages_next();
	}
	render_top_bar();
	render_page_indicator();

	enum ui_page page = active_pages[current_page_idx];

	if (page < UI_PAGE_COUNT && renderers[page]) {
		renderers[page]();
	}

	mc_display_finalize();
}

/* Milliseconds until the tiny-panel title flash expires (0 when not flashing).
 * The UI task uses this to schedule the one follow-up render that swaps the
 * flashed title for page content. */
uint32_t ui_pages_refresh_ms(void)
{
#if UI_WATCH
	enum ui_page page = active_pages[current_page_idx];

	bool ticking = page == UI_PAGE_STOPWATCH && stopwatch_running();

#if UI_STEPS
	ticking = ticking || (page == UI_PAGE_STEPS && steps_enabled());
#endif

#if UI_ALARMS
	ticking = (ticking || (page == UI_PAGE_TIMER && timer_running())) &&
		  alarm_ringing() < 0;
#endif
	if (!state.clock_face && ticking) {
		return 1000U - k_uptime_get_32() % 1000U;
	}
#endif
	return 0;
}

uint32_t ui_pages_flash_remaining_ms(void)
{
	if (!ui_tiny()) {
		return 0;
	}

	uint32_t now = k_uptime_get_32();

	return (now < tiny_flash_until) ? (tiny_flash_until - now) : 0;
}

void ui_pages_render_splash(void)
{
	mc_display_clear();

	/* ZephCore logo bitmap (128x13px) — center horizontally */
	int logo_w = 128;
	int logo_h = 13;
	int logo_x = (DISP_W >= logo_w) ? (DISP_W - logo_w) / 2 : 0;
	int y = 3;

	mc_display_xbm(logo_x, y, zephcore_logo, logo_w, logo_h);
	y += logo_h + LINE_H;

	/* "MeshCore on Zephyr" centered below logo */
	draw_centered(y, "MeshCore on Zephyr");
	y += LINE_H;

#ifdef FIRMWARE_DISPLAY_VERSION
	draw_centered(y, FIRMWARE_DISPLAY_VERSION);
	y += LINE_H;
#endif

	/* Build date centered below (format: "2026 Feb 15") */
#ifdef FIRMWARE_BUILD_DATE
	draw_centered(y, FIRMWARE_BUILD_DATE);
#endif

	/* ShadoW overlay signature is part of both display UI splash variants. */
	int signature_y = (int)DISP_H - FONT_H - 2;
	draw_centered(signature_y < 0 ? 0 : signature_y, "Tuned by ShadoW");

	mc_display_finalize();
}

void ui_pages_next(void)
{
	state.shutdown_confirm_time = 0;  /* Reset confirmation on navigate */
	tiny_flash_kick();
	do {
		current_page_idx++;
		if (current_page_idx >= ACTIVE_PAGE_COUNT) {
			current_page_idx = 0;
		}
	} while (!page_shown(active_pages[current_page_idx]));
	state.current_page = active_pages[current_page_idx];
#ifndef ZEPHCORE_UI_SERVER
	if (state.current_page != UI_PAGE_GPS_HOME) {
		state.home_save_confirm = 0;
	}
	ui_home_refresh_set(state.current_page == UI_PAGE_GPS_HOME || state.nav_active);
#endif
}

void ui_pages_prev(void)
{
	state.shutdown_confirm_time = 0;  /* Reset confirmation on navigate */
	tiny_flash_kick();
	do {
		current_page_idx--;
		if (current_page_idx < 0) {
			current_page_idx = ACTIVE_PAGE_COUNT - 1;
		}
	} while (!page_shown(active_pages[current_page_idx]));
	state.current_page = active_pages[current_page_idx];
#ifndef ZEPHCORE_UI_SERVER
	if (state.current_page != UI_PAGE_GPS_HOME) {
		state.home_save_confirm = 0;
	}
	ui_home_refresh_set(state.current_page == UI_PAGE_GPS_HOME || state.nav_active);
#endif
}

void ui_pages_set(enum ui_page page)
{
	tiny_flash_kick();
	/* Find page in active list, fall back to first active page */
	for (int i = 0; i < ACTIVE_PAGE_COUNT; i++) {
		if (active_pages[i] == page && page_shown(page)) {
			current_page_idx = i;
			state.current_page = page;
#ifndef ZEPHCORE_UI_SERVER
			if (page != UI_PAGE_GPS_HOME) {
				state.home_save_confirm = 0;
			}
			ui_home_refresh_set(page == UI_PAGE_GPS_HOME || state.nav_active);
#endif
			return;
		}
	}
	/* Page not in active list — go to first active page */
	current_page_idx = 0;
	state.current_page = active_pages[0];
}

void ui_pages_gps_available_changed(void)
{
	ui_request_render();
}

enum ui_page ui_pages_current(void)
{
	return active_pages[current_page_idx];
}

void ui_pages_set_node_name(const char *name)
{
	if (name) {
		/* Sanitize UTF-8 to Latin-1 (strips emojis, keeps accents) */
		utf8_to_latin1(state.node_name, name, sizeof(state.node_name));
	}
}

void ui_pages_advert_sent(bool flood)
{
	state.advert_sent_time = k_uptime_get_32();
	state.advert_was_flood = flood;
}

#ifndef ZEPHCORE_UI_SERVER
void ui_pages_sos_waiting(void)
{
	state.sos_waiting_fix = true;
	state.sos_sent_time = 0;
	state.sos_send_failed = false;
}

void ui_pages_sos_sent(bool success)
{
	state.sos_waiting_fix = false;
	state.sos_sent_time = k_uptime_get_32();
	state.sos_send_failed = !success;
}

void ui_pages_sos_clear(void)
{
	state.sos_waiting_fix = false;
	state.sos_sent_time = 0;
	state.sos_send_failed = false;
}

int ui_pages_feed_page_rows(void)
{
	int rows = (DISP_H - CONTENT_Y) / LINE_H;

	return rows > 1 ? rows - 1 : (rows > 0 ? rows : 1);
}

void ui_pages_set_tracking_group(const char *name, bool is_private)
{
	strncpy(state.tracking_group, name ? name : "", sizeof(state.tracking_group) - 1);
	state.tracking_group[sizeof(state.tracking_group) - 1] = '\0';
	state.tracking_private = is_private;
	ui_request_render();
}

void ui_pages_set_tracking(bool enabled, uint16_t interval_minutes)
{
	state.tracking_enabled = enabled;
	state.tracking_interval_minutes = interval_minutes;
}

void ui_set_geo_save(int8_t status)
{
	state.geo_save = status;
	state.geo_save_at = k_uptime_get_32();
	ui_request_render();
}

void ui_set_geofence(bool enabled, uint16_t radius_m, int32_t lat_e7, int32_t lon_e7,
		     int8_t zone, int32_t dist_m)
{
	bool changed = state.geo_enabled != enabled || state.geo_radius_m != radius_m ||
		       state.geo_lat_e7 != lat_e7 || state.geo_lon_e7 != lon_e7 ||
		       state.geo_zone != zone;
	bool moved = state.geo_dist_m != dist_m;

	state.geo_enabled = enabled;
	state.geo_radius_m = radius_m;
	state.geo_lat_e7 = lat_e7;
	state.geo_lon_e7 = lon_e7;
	state.geo_zone = zone;
	state.geo_dist_m = dist_m;
	if (changed || (moved && ui_pages_current() == UI_PAGE_GEO)) {
		ui_request_render();
	}
}

void ui_pages_set_home_status(int status)
{
	state.home_status = status;
	/* SAVED! shows for five seconds, a refused GO! three, then the
	 * coordinates and the hint return. */
	state.home_status_until = status == HOME_STATUS_SAVED ? k_uptime_get_32() + 5000U :
				  status >= HOME_STATUS_NOT_SAVED ? k_uptime_get_32() + 3000U : 0;
	ui_request_render();
}

void ui_pages_set_nav_active(bool active)
{
	state.nav_active = active;
	ui_home_refresh_set(active || state.current_page == UI_PAGE_GPS_HOME);
	ui_request_render();
}

/* The 3 s "Wrong WAY!" window is display timing; the trigger lives in the
 * common navigation tick. */
void ui_pages_set_home_wrong_way(bool active)
{
	state.home_wrong_way_until = active ? k_uptime_get_32() + 3000U : 0;
	ui_request_render();
}
#endif /* !ZEPHCORE_UI_SERVER */
