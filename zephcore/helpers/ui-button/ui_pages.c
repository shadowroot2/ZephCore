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
#include <helpers/buzzer_gate.h>
#include <helpers/led_gate.h>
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
	UI_PAGE_SHUTDOWN,
#if UI_UPDATE_AVAILABLE
	UI_PAGE_DFU,
#endif
};
#else
static const enum ui_page active_pages[] = {
#if !UI_WATCH
	UI_PAGE_MESSAGES,	/* a watch's clock face carries its content */
#endif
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
#if defined(CONFIG_ZEPHCORE_UI_BUZZER) && !UI_WATCH
	UI_PAGE_BUZZER,		/* a watch has it as CLOCK -> Alerts */
#endif
#if UI_WATCH
	UI_PAGE_CLOCK,
#elif MC_DISPLAY_HAS_BACKLIGHT
	UI_PAGE_BACKLIGHT,
#endif
#if ZEPHCORE_HAS_LEDS
	UI_PAGE_LEDS,
#endif
	UI_PAGE_ADVERT,
	UI_PAGE_RECENT,
	UI_PAGE_RADIO,
	UI_PAGE_TRAFFIC,
	UI_PAGE_BLUETOOTH,
#ifdef CONFIG_ZEPHCORE_COMPANION_WIFI
	UI_PAGE_WIFI,
#endif
	UI_PAGE_OFFGRID,
	UI_PAGE_SHUTDOWN,
#if UI_UPDATE_AVAILABLE
	UI_PAGE_DFU,
#endif
};
#endif

#define ACTIVE_PAGE_COUNT ((int)(sizeof(active_pages) / sizeof(active_pages[0])))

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
	int total = ACTIVE_PAGE_COUNT;
	int dot_spacing = 10;
	int total_width = (total - 1) * dot_spacing;
	int start_x = (DISP_W - total_width) / 2;

	for (int i = 0; i < total; i++) {
		int x = start_x + i * dot_spacing;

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

static void draw_centered(int y, const char *text)
{
	int len = text_cols(text);
	int x = (DISP_W - (len * FONT_W)) / 2;

	if (x < 0) {
		x = 0;
	}
	mc_display_text(x, y, text, false);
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

#if MC_DISPLAY_COLOR_PANEL
static bool use_compact_color_home(void)
{
	return mc_display_has_color() && DISP_W <= 180 && DISP_H <= 100;
}
#endif

/* Short label for the current LoRa radio state, shared across pages. */
static const char *radio_state_label(void)
{
	return state.lora_tx_active ? "TX" :
	       state.lora_in_rx ? "RX" :
	       state.lora_radio_ready ? "RDY" : "WAIT";
}

/* The transport the app is connected on (BLE first when several are), for the
 * home page. Meaningful only while state.app_connected. */
static const char *link_label(void)
{
	return (state.link_transports & UI_LINK_BLE) ? "BLE" :
	       (state.link_transports & UI_LINK_TCP) ? "WiFi" :
	       (state.link_transports & UI_LINK_USB) ? "USB" : "App";
}

#if MC_DISPLAY_COLOR_PANEL
/* The home page's link badge: "<transport> OK" while an app is connected,
 * else whether BLE is advertising or off. */
static const char *link_badge(char *buf, size_t len)
{
	if (state.app_connected) {
		snprintf(buf, len, "%s OK", link_label());
		return buf;
	}
	return state.ble_enabled ? "BLE ADV" : "BLE OFF";
}

static uint16_t link_badge_color(void)
{
	return state.app_connected ? UI_COLOR_OK :
	       state.ble_enabled ? UI_COLOR_WARN : UI_COLOR_DISABLED;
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
	case UI_PAGE_MESSAGES:  return "MESSAGES";
	case UI_PAGE_PUBLIC:    return "PUBLIC";
	case UI_PAGE_RECENT:    return "RECENT";
#endif /* !ZEPHCORE_UI_SERVER */
	case UI_PAGE_RADIO:     return "RADIO";
	case UI_PAGE_TRAFFIC:   return "TRAFFIC";
#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_BLUETOOTH: return "BLUETOOTH";
	case UI_PAGE_WIFI:      return "WIFI";
#endif /* !ZEPHCORE_UI_SERVER */
	case UI_PAGE_ADVERT:    return "ADVERT";
#if ZEPHCORE_HAS_GPS
	case UI_PAGE_GPS:       return "GPS";
#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_TRACKING:  return "TRACKING";
#endif
#endif
#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_SOS:       return "SOS";
#if ZEPHCORE_HAS_GPS
	case UI_PAGE_GPS_HOME:  return "NAV";
	case UI_PAGE_GEO:       return "GEO";
#endif
#endif
#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_BUZZER:    return "BUZZER";
#endif /* !ZEPHCORE_UI_SERVER */
	case UI_PAGE_BACKLIGHT: return "BACKLIGHT";
	case UI_PAGE_LEDS:      return "LEDS";
	case UI_PAGE_SENSORS:   return "SENSORS";
#ifndef ZEPHCORE_UI_SERVER
	case UI_PAGE_OFFGRID:   return "OFFGRID";
#endif /* !ZEPHCORE_UI_SERVER */
	case UI_PAGE_DFU:       return "DFU";
#if defined(CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE)
	case UI_PAGE_BRIDGE:    return "BRIDGE";
	case UI_PAGE_BRIDGE_INFO:return "BRG INFO";
#endif /* CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE */
	case UI_PAGE_SHUTDOWN:  return "SHUTDOWN";
	case UI_PAGE_STATUS:    return "STATUS";
#if UI_WATCH
	case UI_PAGE_CLOCK:     return "CLOCK";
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
	/* 3 centered rows: msg count, link status, offgrid status */
	char buf[24];

	if (ui_tiny()) {
		snprintf(buf, sizeof(buf), "MSG:%u", state.msg_count);
		draw_centered(centered_row(0, 3), buf);
		if (state.app_connected) {
			snprintf(buf, sizeof(buf), "%s:conn", link_label());
		} else {
			snprintf(buf, sizeof(buf), "BLE:%s",
				 state.ble_enabled ? "adv" : "off");
		}
		draw_centered(centered_row(1, 3), buf);

		uint32_t up_s = (uint32_t)(k_uptime_get() / 1000);

		snprintf(buf, sizeof(buf), "%uh%02um",
			 (up_s % 86400) / 3600, (up_s % 3600) / 60);
		draw_centered(centered_row(2, 3), buf);
		return;
	}

	snprintf(buf, sizeof(buf), "MSG: %u", state.msg_count);
	draw_centered(centered_row(0, 4), buf);

	if (state.app_connected) {
		snprintf(buf, sizeof(buf), "< Connected: %s >", link_label());
		draw_centered(centered_row(1, 4), buf);
	} else {
		draw_centered(centered_row(1, 4), "Waiting for app...");
	}

	snprintf(buf, sizeof(buf), "Offgrid: %s",
		 state.offgrid_enabled ? "ON" : "OFF");
	draw_centered(centered_row(2, 4), buf);

	uint32_t up_s = (uint32_t)(k_uptime_get() / 1000);
	snprintf(buf, sizeof(buf), "Up: %ud %uh %um",
		 up_s / 86400, (up_s % 86400) / 3600, (up_s % 3600) / 60);
	draw_centered(centered_row(3, 4), buf);
}

#if MC_DISPLAY_COLOR_PANEL
static void render_messages_color(void)
{
	char buf[24];

	snprintf(buf, sizeof(buf), "MSG %u", state.msg_count);
	draw_centered_color(centered_row(0, 4), buf,
			    state.msg_count ? UI_COLOR_WARN : UI_COLOR_VALUE);

	if (state.app_connected) {
		snprintf(buf, sizeof(buf), "< Connected: %s >", link_label());
		draw_centered_color(centered_row(1, 4), buf, UI_COLOR_OK);
	} else {
		draw_centered_color(centered_row(1, 4), "Waiting for app...",
				    UI_COLOR_DISABLED);
	}

	snprintf(buf, sizeof(buf), "Offgrid: %s",
		 state.offgrid_enabled ? "ON" : "OFF");
	draw_centered_color(centered_row(2, 4), buf,
			    state.offgrid_enabled ? UI_COLOR_OK : UI_COLOR_VALUE);

	uint32_t up_s = (uint32_t)(k_uptime_get() / 1000);
	snprintf(buf, sizeof(buf), "Up: %ud %uh %um",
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
			draw_centered_color(centered_row(0, 1), "(no chats)",
					    UI_COLOR_DISABLED);
		} else {
			draw_centered(centered_row(0, 1), "(no chats)");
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
			if (c->unread > 0) {
				snprintf(buf, sizeof(buf), "%s%s (%u)", mark,
					 c->name, (unsigned)c->unread);
			} else {
				snprintf(buf, sizeof(buf), "%s%s", mark,
					 c->name);
			}
			if (color) {
				uint16_t col = (i == state.chat_sel &&
						(!UI_HAS_WHEEL || state.feed_focus)) ? sel_color
						: (c->unread > 0 ? warn_color
								 : val_color);

				mc_display_color_text(0, y, buf, col);
			} else {
				mc_display_text(0, y, buf, false);
				if (i == state.chat_sel && (!UI_HAS_WHEEL || state.feed_focus)) {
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
		const char *hint = !UI_HAS_WHEEL ? "Long press ENTER" :
				   state.feed_focus ? "Push: open E: back" : "Push to select";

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
			draw_centered_color(centered_row(0, 1), "(no messages)",
					    UI_COLOR_DISABLED);
		} else {
			draw_centered(centered_row(0, 1), "(no messages)");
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
			draw_centered_color(centered_row(0, 1), "no contacts heard",
					    UI_COLOR_DISABLED);
		} else {
			draw_centered(centered_row(0, 1), "(no contacts heard)");
		}
		return;
	}

	int y = CONTENT_Y;

	for (int i = 0; i < state.recent_count && i < 4; i++) {
		/* age_s is recomputed from RTC timestamps each housekeeping
		 * cycle (~5s), so it's always fresh and monotonic. */
		uint32_t age_s = state.recent[i].age_s;

		/* Format elapsed time */
		char time_str[8];

		if (age_s < 60) {
			snprintf(time_str, sizeof(time_str), "%us", age_s);
		} else if (age_s < 3600) {
			snprintf(time_str, sizeof(time_str), "%um", age_s / 60);
		} else if (age_s < 86400) {
			snprintf(time_str, sizeof(time_str), "%uh", age_s / 3600);
		} else {
			snprintf(time_str, sizeof(time_str), "%ud", age_s / 86400);
		}

		/* Name left-aligned, time right-aligned */
		char buf[24];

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

	draw_centered(y, "Traffic");
	y += LINE_H;

	snprintf(buf, sizeof(buf), "RX:%s TX:%s", rx_count, tx_count);
	mc_display_text(0, y, buf, false);
	y += LINE_H;

	if (state.lora_packets_err > 0) {
		snprintf(buf, sizeof(buf), "ERR:%s", err_count);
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
	mc_display_color_text(2, y, "TRAFFIC", UI_COLOR_TITLE);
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
	if (!state.ble_enabled) {
		draw_centered(centered_row(0, 2), "BLE: OFF");
		draw_centered(centered_row(1, 2), "Press to Enable");
		return;
	}

	if (ble_link_up()) {
		draw_centered(centered_row(0, 2), "BLE: Connected");
		draw_centered(centered_row(1, 2), "Press to Disable");
	} else {
		draw_centered(centered_row(0, 2), "BLE: Advertising");
		draw_centered(centered_row(1, 2), "Press to Disable");
	}
}

#if MC_DISPLAY_COLOR_PANEL
static void render_bluetooth_color(void)
{
	int y = CONTENT_Y;
	uint16_t color = !state.ble_enabled ? UI_COLOR_DISABLED :
			 ble_link_up() ? UI_COLOR_OK : UI_COLOR_WARN;

	draw_badge(0, y, "BLE", color);
	mc_display_color_text(32, y,
			      !state.ble_enabled ? "disabled" :
			      ble_link_up() ? "connected" : "advertising",
			      color);
	y += LINE_H + (FONT_H / 4);
	draw_centered_color(y,
			    state.ble_enabled ? "Press to disable"
					      : "Press to enable",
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
		draw_centered(centered_row(0, 2), "WiFi: OFF");
		draw_centered(centered_row(1, 2), "Press to enable");
		return;
	}
	if (state.wifi_state == UI_WIFI_OFF) {
		draw_centered(centered_row(0, 3), "WiFi: ON");
		draw_centered(centered_row(1, 3), "No network set");
		draw_centered(centered_row(2, 3), "Press to disable");
		return;
	}
	if (state.wifi_state == UI_WIFI_JOINING) {
		draw_centered(centered_row(0, 3), "WiFi: Joining");
		draw_centered(centered_row(1, 3), state.wifi_ssid);
		draw_centered(centered_row(2, 3), "Press to disable");
		return;
	}

	draw_centered(centered_row(0, 4), state.wifi_ssid);
	snprintf(buf, sizeof(buf), "%s:%u", state.wifi_ip, state.wifi_port);
	draw_centered(centered_row(1, 4), buf);
	draw_centered(centered_row(2, 4),
		      (state.link_transports & UI_LINK_TCP) ? "App connected"
							    : "No app");
	draw_centered(centered_row(3, 4), "Press to disable");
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
			      !state.wifi_enabled ? "off" :
			      state.wifi_state == UI_WIFI_UP ? "connected" :
			      state.wifi_state == UI_WIFI_JOINING ? "joining" : "off",
			      color);
	y += LINE_H + (FONT_H / 4);

	if (!state.wifi_enabled) {
		draw_centered_color(y, "Press to enable", UI_COLOR_VALUE);
		return;
	}
	if (state.wifi_state == UI_WIFI_OFF) {
		draw_centered_color(y, "No network set", UI_COLOR_LABEL);
		y += LINE_H;
		draw_centered_color(y, "Press to disable", UI_COLOR_VALUE);
		return;
	}
	draw_color_segments(y, "SSID ", state.wifi_ssid, UI_COLOR_VALUE);
	y += LINE_H;
	if (state.wifi_state == UI_WIFI_JOINING) {
		draw_centered_color(y, "Press to disable", UI_COLOR_VALUE);
		return;
	}
	snprintf(buf, sizeof(buf), "%s:%u", state.wifi_ip, state.wifi_port);
	draw_color_segments(y, "IP   ", buf, UI_COLOR_VALUE);
	y += LINE_H;
	draw_color_segments(y, "App  ",
			    (state.link_transports & UI_LINK_TCP) ? "connected" : "none",
			    (state.link_transports & UI_LINK_TCP) ? UI_COLOR_OK
								  : UI_COLOR_DISABLED);
	y += LINE_H;
	draw_centered_color(y, "Press to disable", UI_COLOR_VALUE);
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

	draw_centered(centered_row(0, 3), "Send Zero-Hop Advert");

	if (just_sent) {
		if (state.advert_was_flood) {
			draw_centered(centered_row(1, 3), ">> Flood Sent! <<");
		} else {
			draw_centered(centered_row(1, 3), ">>> Sent! <<<");
		}
	} else {
		draw_centered(centered_row(1, 3), "Press to Send");
	}

	draw_centered(centered_row(2, 3), "(2x Press: Flood)");
}

#if MC_DISPLAY_COLOR_PANEL
static void render_advert_color(void)
{
	uint32_t now = k_uptime_get_32();
	bool just_sent = (state.advert_sent_time > 0 &&
			  (now - state.advert_sent_time) < 2000);
	int y = CONTENT_Y;

	draw_badge(0, y, "ADV", just_sent ? UI_COLOR_OK : UI_COLOR_ACTIVE);
	mc_display_color_text(32, y, "Zero-hop advert", UI_COLOR_VALUE);
	y += LINE_H + (FONT_H / 2);

	if (just_sent) {
		draw_centered_color(y,
				    state.advert_was_flood ? "Flood sent" : "Sent",
				    UI_COLOR_OK);
	} else {
		draw_centered_color(y, "Press to send", UI_COLOR_VALUE);
	}
	y += LINE_H;
	draw_centered_color(y, "2x press: flood", UI_COLOR_LABEL);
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

	draw_centered(centered_row(0, 2), state.sos_waiting_fix ? "Cancel SOS" : "Send SOS");
	if (state.sos_waiting_fix) {
		draw_centered(centered_row(1, 2), "Press to Cancel");
	} else if (recent) {
		draw_centered(centered_row(1, 2),
			      state.sos_send_failed ? "SOS failed" : ">>> SOS Sent! <<<");
	} else {
		draw_centered(centered_row(1, 2), "Press to Send");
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
	mc_display_color_text(32, y, "Emergency message", UI_COLOR_VALUE);
	y += LINE_H + 2;
	if (state.sos_waiting_fix) {
		draw_centered_color(y, "Press to cancel", UI_COLOR_WARN);
	} else if (recent) {
		draw_centered_color(y, state.sos_send_failed ? "SOS failed" : "SOS sent",
				    state.sos_send_failed ? UI_COLOR_ERROR : UI_COLOR_OK);
	} else {
		draw_centered_color(y, "Press to send", UI_COLOR_VALUE);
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
#ifndef ZEPHCORE_UI_SERVER
static void render_tracking_mono(void)
{
	char buf[32];
	int y = CONTENT_Y;

	if (!state.gps_available) {
		draw_centered(centered_row(0, 2), "Tracking unavailable");
		draw_centered(centered_row(1, 2), "No GPS");
		return;
	}

	snprintf(buf, sizeof(buf), "Tracking: %s",
		 state.tracking_enabled ? "on" : "off");
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "Interval: %um",
		 state.tracking_interval_minutes);
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	draw_centered(y + 8, state.tracking_enabled ?
		      "Press to Disable" : "Press to Enable");
}

#if MC_DISPLAY_COLOR_PANEL
static void render_tracking_color(void)
{
	char buf[32];
	int y = CONTENT_Y;

	if (!state.gps_available) {
		draw_centered_color(y, "No GPS", UI_COLOR_WARN);
		return;
	}
	snprintf(buf, sizeof(buf), "Tracking: %s",
		 state.tracking_enabled ? "on" : "off");
	mc_display_color_text(0, y, buf,
		state.tracking_enabled ? UI_COLOR_OK : UI_COLOR_LABEL);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "Interval: %um",
		 state.tracking_interval_minutes);
	mc_display_color_text(0, y, buf, UI_COLOR_LABEL);
	y += LINE_H;
	draw_centered_color(y + 8,
			    state.tracking_enabled ? "Press to Disable" : "Press to Enable",
			    UI_COLOR_VALUE);
}
#endif

#if ZEPHCORE_HAS_GPS
/* The GEO page: the toggle and the zone (centre, radius, where we are). */
static int geo_coord_str(char *buf, size_t len, int32_t e7)
{
	uint32_t a = e7 < 0 ? (uint32_t)-(int64_t)e7 : (uint32_t)e7;

	return snprintf(buf, len, "%s%u.%05u", e7 < 0 ? "-" : "", (unsigned)(a / 10000000U),
			(unsigned)(a % 10000000U / 100U));
}

static void geo_meters_str(char *buf, size_t len, int32_t m)
{
	if (m < 1000) {
		snprintf(buf, len, "%d m", (int)m);
	} else {
		snprintf(buf, len, "%d.%d km", (int)(m / 1000), (int)((m % 1000) / 100));
	}
}

static void render_geo(void)
{
	char lines[5][32];
	char d[16];
	int n = 0;
	bool color = mc_display_has_color();

	if (!state.gps_available) {
		draw_centered(centered_row(0, 1), "No GPS");
		return;
	}
	snprintf(lines[n++], sizeof(lines[0]), "Geo: %s", state.geo_enabled ? "ON" : "OFF");
	geo_meters_str(d, sizeof(d), state.geo_radius_m);
	snprintf(lines[n++], sizeof(lines[0]), "Radius: %s", d);
	int at = geo_coord_str(lines[n], sizeof(lines[0]), state.geo_lat_e7);

	lines[n][at++] = ',';
	geo_coord_str(lines[n] + at, sizeof(lines[0]) - at, state.geo_lon_e7);
	n++;
	if (state.geo_zone == UI_GEO_ZONE_NOFIX) {
		snprintf(lines[n++], sizeof(lines[0]), "Zone: NO FIX");
	} else {
		geo_meters_str(d, sizeof(d), state.geo_dist_m);
		snprintf(lines[n++], sizeof(lines[0]), "%s %s",
			 state.geo_zone == UI_GEO_ZONE_OUTSIDE ? "OUTSIDE" : "INSIDE", d);
	}

	/* Two hint rows: the press, and the hold or the save's progress (a
	 * result stays 5 s). */
	static const char *const save_text[] = {
		"Hold to SAVE center", "Waiting for GPS...", "Center SAVED!",
		"No GPS fix", "Can't save now",
	};
	int y = CONTENT_Y;
	int hint_y = (int)DISP_H - LINE_H;
	int press_y = hint_y - LINE_H;
	const char *hint = state.geo_enabled ? "Press to Disable" : "Press to Enable";
	int8_t sv = state.geo_save;

	if (sv > UI_GEO_SAVE_WAITING && k_uptime_get_32() - state.geo_save_at >= 5000U) {
		sv = UI_GEO_SAVE_IDLE;
	}
	if (sv < 0 || sv >= (int8_t)ARRAY_SIZE(save_text)) {
		sv = UI_GEO_SAVE_IDLE;
	}
	for (int i = 0; i < n && y + LINE_H <= press_y; i++, y += LINE_H) {
		if (color) {
			mc_display_color_text(0, y, lines[i], i == 0 && state.geo_enabled ?
					      UI_COLOR_OK : UI_COLOR_LABEL);
		} else {
			mc_display_text(0, y, lines[i], false);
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


/* Format seconds into compact time string: "3m20s", "1h05m", "12s" */
static void fmt_duration(char *buf, size_t len, uint32_t secs)
{
	if (secs >= 3600) {
		snprintf(buf, len, "%uh%02um", secs / 3600, (secs % 3600) / 60);
	} else if (secs >= 60) {
		snprintf(buf, len, "%um%02us", secs / 60, secs % 60);
	} else {
		snprintf(buf, len, "%us", secs);
	}
}

static void render_gps(void)
{
	char buf[32];
	int y = CONTENT_Y;
	bool color = mc_display_has_color();

	if (ui_tiny()) {
		if (state.gps_switch_present && !state.gps_switch_on) {
			draw_centered(centered_row(0, 2), "GPS switch");
			draw_centered(centered_row(1, 2), "OFF");
		} else if (!state.gps_available) {
			draw_centered(centered_row(0, 1), "No GPS");
		} else if (!state.gps_enabled) {
			draw_centered(centered_row(0, 1), "GPS off");
		} else if (state.gps_state == 2) {
			snprintf(buf, sizeof(buf), "Sats:%u", state.gps_satellites);
			draw_centered(centered_row(0, 2), "Searching");
			draw_centered(centered_row(1, 2), buf);
		} else if (state.gps_state == 1) {
			draw_centered(centered_row(0, 2), "Standby");
			if (state.gps_last_fix_age_s != UINT32_MAX) {
				char tb[12];

				fmt_duration(tb, sizeof(tb), state.gps_last_fix_age_s);
				snprintf(buf, sizeof(buf), "fix %s", tb);
				draw_centered(centered_row(1, 2), buf);
			}
		} else {
			draw_centered(centered_row(0, 1), "GPS off");
		}
		return;
	}

	if (state.gps_switch_present && !state.gps_switch_on) {
		if (color) {
			draw_badge(0, y, "GPS", UI_COLOR_DISABLED);
			mc_display_color_text(32, y, "switch off", UI_COLOR_DISABLED);
		} else {
			mc_display_text(0, y, "GPS switch: off", false);
		}
		draw_centered(y + LINE_H + 8, "Use GPS switch");
		return;
	}

	/* No GPS hardware on this board */
	if (!state.gps_available) {
		if (color) {
			draw_badge(0, y, "GPS", UI_COLOR_DISABLED);
			mc_display_color_text(32, y, "not detected", UI_COLOR_DISABLED);
		} else {
			mc_display_text(0, y, "GPS: not detected", false);
		}
		return;
	}

	/* GPS enabled/disabled state */
	snprintf(buf, sizeof(buf), "GPS: %s",
		 state.gps_enabled ? "on" : "off");
	if (color) {
		draw_badge(0, y, "GPS", state.gps_enabled ? UI_COLOR_OK
							    : UI_COLOR_DISABLED);
		mc_display_color_text(32, y, state.gps_enabled ? "on" : "off",
				      state.gps_enabled ? UI_COLOR_OK
							: UI_COLOR_DISABLED);
	} else {
		mc_display_text(0, y, buf, false);
	}
	y += LINE_H;

	if (!state.gps_enabled) {
		if (color) {
			draw_centered_color(y + 8, "Press to enable", UI_COLOR_VALUE);
		} else {
			draw_centered(y + 8, "Press to Enable");
		}
		return;
	}

	/* State-dependent display */
	if (state.gps_state == 2) {
		/* ACQUIRING — actively searching for satellites */
		snprintf(buf, sizeof(buf), "Searching... sat:%u",
			 state.gps_satellites);
		if (color) {
			draw_color_segments(y, "SAT ", buf, UI_COLOR_WARN);
		} else {
			mc_display_text(0, y, buf, false);
		}
		y += LINE_H;

		/* Show last fix age if we have one */
		if (state.gps_last_fix_age_s != UINT32_MAX) {
			char tbuf[12];

			fmt_duration(tbuf, sizeof(tbuf), state.gps_last_fix_age_s);
			snprintf(buf, sizeof(buf), "Last fix: %s ago", tbuf);
			if (color) {
				draw_color_segments(y, "FIX ", buf, UI_COLOR_VALUE);
			} else {
				mc_display_text(0, y, buf, false);
			}
		} else {
			if (color) {
				mc_display_color_text(0, y, "No fix yet", UI_COLOR_WARN);
			} else {
				mc_display_text(0, y, "No fix yet", false);
			}
		}
	} else if (state.gps_state == 1) {
		/* STANDBY — sleeping between fix cycles */
		if (state.gps_last_fix_age_s != UINT32_MAX) {
			char tbuf[12];

			fmt_duration(tbuf, sizeof(tbuf), state.gps_last_fix_age_s);
			snprintf(buf, sizeof(buf), "Last fix: %s ago", tbuf);
			if (color) {
				draw_color_segments(y, "FIX ", buf, UI_COLOR_VALUE);
			} else {
				mc_display_text(0, y, buf, false);
			}
			y += LINE_H;
		} else {
			if (color) {
				mc_display_color_text(0, y, "No fix yet", UI_COLOR_WARN);
			} else {
				mc_display_text(0, y, "No fix yet", false);
			}
			y += LINE_H;
		}

		if (state.gps_next_search_s > 0) {
			char tbuf[12];

			fmt_duration(tbuf, sizeof(tbuf), state.gps_next_search_s);
			snprintf(buf, sizeof(buf), "Next search: %s", tbuf);
			if (color) {
				draw_color_segments(y, "NEXT ", buf, UI_COLOR_LABEL);
			} else {
				mc_display_text(0, y, buf, false);
			}
		}
	} else {
		/* OFF — shouldn't reach here if gps_enabled is true */
		if (color) {
			mc_display_color_text(0, y, "GPS off", UI_COLOR_DISABLED);
		} else {
			mc_display_text(0, y, "GPS off", false);
		}
	}
}

#endif

#ifndef ZEPHCORE_UI_SERVER
static void render_buzzer(void)
{
	char buf[24];
	int y = CONTENT_Y;

	uint8_t next = zephcore_buzzer_next_mode(state.buzzer_mode);

	snprintf(buf, sizeof(buf), "Alert: %s",
		 zephcore_buzzer_mode_name(state.buzzer_mode));
	mc_display_text(0, y, buf, false);
	y += LINE_H;

	snprintf(buf, sizeof(buf), "Press for %s", zephcore_buzzer_mode_name(next));
	draw_centered(y + 8, buf);
}
#endif /* !ZEPHCORE_UI_SERVER */

#if MC_DISPLAY_HAS_BACKLIGHT
/* The backlight window as the screens name it: "Backlight: 5s" or
 * "Backlight: off". */
static void backlight_state_text(char *buf, size_t n)
{
	uint32_t bl = mc_display_get_auto_off_ms();

	if (bl == 0) {
		snprintf(buf, n, "Backlight: off");
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	} else {
		snprintf(buf, n, "Backlight: %u%% %us",
			 (unsigned)mc_display_get_backlight_pct(), (unsigned)(uint16_t)(bl / 1000));
#else
	} else if (bl % 1000 == 0) {
		snprintf(buf, n, "Backlight: %us", (unsigned)(bl / 1000));
	} else {
		snprintf(buf, n, "Backlight: %ums", (unsigned)bl);
#endif
	}
}

/* What a press does: on a PWM backlight the next step of stepBacklightLevel(). */
static const char *backlight_hint(bool color)
{
	bool off = mc_display_get_auto_off_ms() == 0;
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
	static char hint[16];
	uint8_t pct = mc_display_get_backlight_pct();

	if (off || pct < 100) {
		snprintf(hint, sizeof(hint), "Press for %u%%",
			 off ? 10U : (unsigned)(pct / 10 + 1) * 10U);
		return hint;
	}
#endif
	if (color) {
		return off ? "Press to enable" : "Press to disable";
	}
	return off ? "Press to Enable" : "Press to Disable";
}
#endif

static void render_leds_mono(void)
{
	char buf[24];
	int y = CONTENT_Y;

	snprintf(buf, sizeof(buf), "LEDs: %s",
		 state.leds_disabled ? "off" : "on");
	mc_display_text(0, y, buf, false);
	y += LINE_H;

	draw_centered(y + 8,
			  state.leds_disabled ? "Press to Enable" : "Press to Disable");
}

#if MC_DISPLAY_COLOR_PANEL
static void render_leds_color(void)
{
	int y = CONTENT_Y;

	draw_badge(0, y, "LED", state.leds_disabled ? UI_COLOR_DISABLED
						      : UI_COLOR_OK);
	mc_display_color_text(32, y,
			      state.leds_disabled ? "off" : "on",
			      state.leds_disabled ? UI_COLOR_DISABLED
						  : UI_COLOR_OK);
	y += LINE_H + 4;
	draw_centered_color(y,
			    state.leds_disabled ? "Press to enable"
						: "Press to disable",
			    UI_COLOR_VALUE);
}
#endif /* MC_DISPLAY_COLOR_PANEL */

#if MC_DISPLAY_HAS_BACKLIGHT
static void render_backlight_mono(void)
{
	char buf[24];
	int y = CONTENT_Y;

	backlight_state_text(buf, sizeof(buf));
	mc_display_text(0, y, buf, false);
	y += LINE_H;

	draw_centered(y + 8, backlight_hint(false));
}

#if MC_DISPLAY_COLOR_PANEL
static void render_backlight_color(void)
{
	char buf[24];
	int y = CONTENT_Y;
	bool off = mc_display_get_auto_off_ms() == 0;

	backlight_state_text(buf, sizeof(buf));
	mc_display_color_text(0, y, buf,
			      off ? UI_COLOR_DISABLED : UI_COLOR_VALUE);
	y += LINE_H + 4;
	draw_centered_color(y, backlight_hint(true), UI_COLOR_VALUE);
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
/* The CLOCK page. Level 0 and 1 list the sections (highlighted once
 * entered), level 2 a section's settings: the name left, the value right.
 * The backlight values are the display layer's, which every change goes
 * through. */
static const char *clock_bl_value(int item, char *buf, size_t len)
{
	static const char *const charge[] = { "Fade", "On", "Off" };

	switch (item) {
	case UI_CLK_BRIGHTNESS:
		if (mc_display_get_auto_off_ms() == 0) {
			return "Off";
		}
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
		snprintf(buf, len, "%u%%", mc_display_get_backlight_pct());
		return buf;
#else
		return "On";
#endif
	case UI_CLK_TIMEOUT:
		snprintf(buf, len, "%us", (unsigned)(mc_display_get_auto_off_window_ms() / 1000U));
		return buf;
#ifdef CONFIG_ZEPHCORE_UI_CHARGE_BREATH
	case UI_CLK_CHARGE:
		return charge[MIN(mc_display_get_charge_light(), ARRAY_SIZE(charge) - 1)];
#endif
	default:
		ARG_UNUSED(charge);
		return "";
	}
}

static void render_clock_settings(void)
{
	static const char *const sections[UI_CLK_SECTIONS] = {
		"Watchface", "Backlight", "Format",
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
		"Alerts",
#endif
	};
	static const char *const face_items[UI_CLK_FACE_ITEMS] = { "Timeout" };
	static const char *const bl_items[UI_CLK_BL_ITEMS] = {
#if MC_DISPLAY_HAS_BACKLIGHT_PWM
		"Brightness",
#else
		"Backlight",
#endif
		"Timeout",
#ifdef CONFIG_ZEPHCORE_UI_CHARGE_BREATH
		"Charge",
#endif
	};
	static const char *const format_items[UI_CLK_FORMAT_ITEMS] = { "Time", "Date" };
	char buf[12];
	int y = CONTENT_Y;
	bool in_items = state.clk_level == 2;
	bool face = state.clk_sec == UI_CLK_SEC_WATCHFACE;
	bool bl = state.clk_sec == UI_CLK_SEC_BACKLIGHT;
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
	bool alerts = state.clk_sec == UI_CLK_SEC_ALERTS;
#else
	bool alerts = false;
#endif
	int n = !in_items ? UI_CLK_SECTIONS : face ? UI_CLK_FACE_ITEMS :
		bl ? UI_CLK_BL_ITEMS : alerts ? UI_CLK_ALERT_ITEMS : UI_CLK_FORMAT_ITEMS;

	for (int i = 0; i < n; i++) {
		if (in_items) {
			const char *v;

			if (face) {
				snprintf(buf, sizeof(buf), "%us", state.clock_face_timeout_s);
				v = buf;
#ifdef CONFIG_ZEPHCORE_UI_BUZZER
			} else if (alerts) {
				v = zephcore_buzzer_mode_audible(state.buzzer_mode) ? "On" : "Off";
#endif
			} else if (bl) {
				v = clock_bl_value(i, buf, sizeof(buf));
			} else {
				v = i == UI_CLK_TIME_FORMAT ? (state.clock_12h ? "12h" : "24h") :
				    (state.date_iso ? "YYYY-mm-dd" : "dd.mm.YYYY");
			}
			mc_display_text(0, y, face ? face_items[i] : bl ? bl_items[i] :
					alerts ? "Buzzer" : format_items[i], false);
			mc_display_text(DISP_W - (int)strlen(v) * FONT_W, y, v, false);
		} else {
			mc_display_text(0, y, sections[i], false);
		}
		if (state.clk_level > 0 && i == state.clk_sel) {
			mc_display_invert_rect(0, y, (int)DISP_W, LINE_H);
		}
		y += LINE_H;
	}
	draw_centered((int)DISP_H - LINE_H,
		      state.clk_level == 0 ? "Push to select" :
		      in_items ? "Push: change E: back" : "Push: open E: back");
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

	if (strcmp(status, "connected") == 0) return "conn";
	if (strcmp(status, "waiting") == 0) return "wait";
	if (strcmp(status, "no peer") == 0) return "nopr";
	if (strcmp(status, "timeout") == 0) return "tout";
	if (strcmp(status, "error") == 0) return "err";
	if (strcmp(status, "off") == 0) return "off";
	return "?";
}

static void render_bridge_mono(void)
{
	char buf[28];
	int y = CONTENT_Y;

	if (state.bridge_enabled) {
		snprintf(buf, sizeof(buf), "Bridge: on (%s)", bridge_status_short());
	} else {
		snprintf(buf, sizeof(buf), "Bridge: off");
	}
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "MC: %s", state.bridge_local_mac[0] ?
		 state.bridge_local_mac : "unavailable");
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "PR: %s", state.bridge_peer_mac[0] ?
		 state.bridge_peer_mac : "not set");
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	draw_centered(y + 2, state.bridge_enabled ? "Press to Disable" : "Press to Enable");
}

#if MC_DISPLAY_COLOR_PANEL
static void render_bridge_color(void)
{
	char buf[28];
	int y = CONTENT_Y;

	draw_badge(0, y, "BRG", state.bridge_enabled ? UI_COLOR_OK : UI_COLOR_DISABLED);
	if (state.bridge_enabled) {
		snprintf(buf, sizeof(buf), "on (%s)", bridge_status_short());
	} else {
		snprintf(buf, sizeof(buf), "off");
	}
	mc_display_color_text(32, y, buf,
			      state.bridge_enabled ? UI_COLOR_OK : UI_COLOR_DISABLED);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "MC: %s", state.bridge_local_mac[0] ?
		 state.bridge_local_mac : "unavailable");
	mc_display_color_text(0, y, buf, UI_COLOR_VALUE);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "PR: %s", state.bridge_peer_mac[0] ?
		 state.bridge_peer_mac : "not set");
	mc_display_color_text(0, y, buf, UI_COLOR_VALUE);
	y += LINE_H + 2;
	draw_centered_color(y, state.bridge_enabled ? "Press to disable" : "Press to enable",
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
	char buf[28];
	int y = CONTENT_Y;
	const uint32_t min_delay_s = (uint32_t)state.bridge_priority * 5U;
	const uint32_t max_delay_s = (uint32_t)state.bridge_priority * 30U;

	snprintf(buf, sizeof(buf), "Priority: %u", state.bridge_priority);
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	if (state.bridge_priority == 0) {
		mc_display_text(0, y, "Delay: immediate", false);
	} else {
		snprintf(buf, sizeof(buf), "Delay: %u-%us", min_delay_s, max_delay_s);
		mc_display_text(0, y, buf, false);
	}
	y += LINE_H;
	snprintf(buf, sizeof(buf), "Forwarded: %u", state.bridge_forwarded);
	mc_display_text(0, y, buf, false);
	y += LINE_H;
	snprintf(buf, sizeof(buf), "Skipped: %u", state.bridge_skipped);
	mc_display_text(0, y, buf, false);
}
#endif /* CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE */

#ifndef ZEPHCORE_UI_SERVER
#if ZEPHCORE_HAS_GPS
static void render_gps_home(void)
{
	char buf[24];
	int y = CONTENT_Y;
	double home_lat = 0, home_lon = 0;
	bool saved = false;
	const char *home_name = "";
	int home_index = 0;

	if (state.home_status == HOME_STATUS_SAVED &&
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
			nav_distance_str(buf, sizeof(buf), dist_m);
			mc_display_text(0, y, buf, false);
			w = 2 * (int)mc_display_font_width();
			mc_display_text((int)DISP_W - w, y, nav_cardinal_en(bearing_deg), false);
		} else {
			mc_display_text(0, y, "?? km", false);
			mc_display_text(DISP_W - 10, y, "?", false);
		}
	}
	if (state.home_status == HOME_STATUS_WAITING) {
		draw_centered((int)DISP_H / 2 - LINE_H / 2, "Waiting GPS FIX...");
	} else if (state.home_status == HOME_STATUS_SAVED) {
		/* Keep the backlight alive for the whole SAVED moment. */
		mc_display_on();
		draw_centered((int)DISP_H / 2 - LINE_H / 2, "SAVED!");
	} else if (state.home_wrong_way_until != 0 &&
		   (int32_t)(k_uptime_get_32() - state.home_wrong_way_until) < 0) {
		mc_display_on();
		draw_centered((int)DISP_H / 2 - LINE_H / 2, "Wrong WAY!");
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

		snprintf(buf, sizeof(buf), "%.4f", home_lat);
		snprintf(buf2, sizeof(buf2), "%.4f", home_lon);
		draw_centered((int)DISP_H / 2 - LINE_H, buf);
		draw_centered((int)DISP_H / 2, buf2);
	}
	const char *hint = ENTER_FROM_HOLD ? "Hold 5+ sec SAVE" : "Hold to SAVE";
	if (state.home_status == HOME_STATUS_SAVED) {
		hint = "Saved";
	} else if (state.home_status == HOME_STATUS_NOFIX) {
		hint = "No FIX";
	} else if (state.home_save_confirm != 0) {
		hint = "Confirm SAVE";
	}
#if UI_HAS_WHEEL
	/* An encoder board: the page is entered first (E leaves it). */
	if (!state.nav_focus && state.home_status != HOME_STATUS_WAITING) {
		draw_centered((int)DISP_H - LINE_H, "Push to select");
		return;
	}
#endif
	if (state.home_status != HOME_STATUS_WAITING) {
		draw_centered((int)DISP_H - 2 * LINE_H,
			      state.nav_active ? "STOP" : "GO!");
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
	char buf[24];

	draw_centered(centered_row(0, 3), "Offgrid Mode");

	snprintf(buf, sizeof(buf), "Status: %s",
		 state.offgrid_enabled ? "ON" : "OFF");
	draw_centered(centered_row(1, 3), buf);

	if (state.offgrid_confirm_time != 0) {
		draw_centered(centered_row(2, 3), "Press to confirm");
	} else {
		draw_centered(centered_row(2, 3),
				  state.offgrid_enabled ? "Press to Disable" :
				  mesh_offgrid_available() ? "Press to Enable"
							   : "Not on this band");
	}
}

#if MC_DISPLAY_COLOR_PANEL
static void render_offgrid_color(void)
{
	char buf[24];
	int y = CONTENT_Y;

	draw_badge(0, y, "GRID", state.offgrid_enabled ? UI_COLOR_ACTIVE
							: UI_COLOR_DISABLED);
	mc_display_color_text(38, y, "client repeat",
			      state.offgrid_enabled ? UI_COLOR_ACTIVE
						    : UI_COLOR_LABEL);
	y += LINE_H + 4;
	snprintf(buf, sizeof(buf), "Status %s",
		 state.offgrid_enabled ? "on" : "off");
	draw_centered_color(y, buf,
			    state.offgrid_enabled ? UI_COLOR_ACTIVE
						  : UI_COLOR_DISABLED);
	y += LINE_H;
	draw_centered_color(y,
			    state.offgrid_confirm_time != 0 ?
				    "Press to confirm" :
				    (state.offgrid_enabled ? "Press to disable" :
				     mesh_offgrid_available() ? "Press to enable"
							      : "Not on this band"),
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

static void render_dfu_mono(void)
{
	draw_centered(centered_row(0, 2), UI_DFU_ACTION_LABEL);
	if (mesh_ble_ota_remaining_s() > 0) {
		draw_centered(centered_row(1, 2), "Window open");
	} else if (state.dfu_confirm_time != 0) {
		draw_centered(centered_row(1, 2), "Press to confirm");
	} else {
		draw_centered(centered_row(1, 2), "Press to Run");
	}
}

#if MC_DISPLAY_COLOR_PANEL
static void render_dfu_color(void)
{
	int y = CONTENT_Y;

	draw_badge(0, y, "DFU", state.dfu_confirm_time != 0
					? UI_COLOR_WARN : UI_COLOR_ACTIVE);
	mc_display_color_text(32, y, UI_DFU_ACTION_LABEL, UI_COLOR_VALUE);
	y += LINE_H + 4;
	if (mesh_ble_ota_remaining_s() > 0) {
		draw_centered_color(y, "Window open", UI_COLOR_ACTIVE);
		return;
	}
	draw_centered_color(y,
			    state.dfu_confirm_time != 0 ?
				    "Press to confirm" : "Press to run",
			    state.dfu_confirm_time != 0 ? UI_COLOR_WARN
							: UI_COLOR_VALUE);
}
#endif /* MC_DISPLAY_COLOR_PANEL */

static void render_dfu(void)
{
	/* Check if confirmation has expired */
	if (state.dfu_confirm_time != 0 &&
		(k_uptime_get_32() - state.dfu_confirm_time) > CONFIG_ZEPHCORE_UI_CONFIRM_WINDOW_MS) {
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
	draw_centered(centered_row(0, 2), "Power Off");
	if (state.shutdown_confirm_time != 0) {
		draw_centered(centered_row(1, 2), "Press to confirm");
	} else {
		draw_centered(centered_row(1, 2), "Press to Run");
	}
}

#if MC_DISPLAY_COLOR_PANEL
static void render_shutdown_color(void)
{
	int y = CONTENT_Y;

	draw_badge(0, y, "PWR", state.shutdown_confirm_time != 0
					? UI_COLOR_WARN : UI_COLOR_ERROR);
	mc_display_color_text(32, y, "power off", UI_COLOR_VALUE);
	y += LINE_H + 4;
	draw_centered_color(y,
			    state.shutdown_confirm_time != 0 ?
				    "Press to confirm" : "Press to run",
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

/* Watch face. Top row: a battery (filled to the charge) and the percentage
 * left, and in the right corner the icons of what is on — BLE (the rune
 * between dots while a client is connected), tracking, geofence,
 * navigation, GPS (filled with a fix) with the satellites in view, none at
 * 0 (as last pushed: the count alone never repaints the face). Then local
 * HH:MM as large as the panel allows (12-hour H:MM with AM/PM on the row
 * above, at its right, when state.clock_12h; the date YYYY-MM-DD when
 * state.date_iso), above it an envelope with the count of
 * messages waiting for the app while there are any, under it the uptime, and
 * the date one row above the bottom, the 6x8 font at FACE_DATE_SCALE. The
 * 6x8 cell has a blank last column and row. */
static void render_clock(void)
{
	char hhmm[6] = "--:--";
	char date[11] = "";
	char buf[16];
	const char *ampm = NULL;
	int x;

	if (state.rtc_epoch > 1735689600) {
		ui_format_local_clock(state.rtc_epoch, hhmm, sizeof(hhmm),
				      date, sizeof(date));
		if (state.date_iso) {
			ui_format_local_date(state.rtc_epoch, true, date, sizeof(date));
		}
		if (state.clock_12h) {
			bool pm;

			ui_format_12h(ui_local_day_seconds(state.rtc_epoch), hhmm,
				      sizeof(hhmm), &pm);
			ampm = pm ? "PM" : "AM";
		}
	}

	/* Top left: the battery and the percentage. */
	if (state.battery_mv > 0) {
		face_battery_draw(0, TOP_BAR_Y, state.battery_pct);
		snprintf(buf, sizeof(buf), "%u%%", state.battery_pct);
		mc_display_text(FACE_BATT_W + FACE_ICON_GAP, TOP_BAR_Y, buf, false);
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

	/* Between the top row and the date, evenly spaced: the messages waiting
	 * (only while there are any; its place is kept), the clock, the uptime. */
	int top = TOP_BAR_Y + FONT_H;
	int date_h = 7 * FACE_DATE_SCALE;
	int date_y = DISP_H - LINE_H - date_h - 2;
	int avail = date_y - top;
	int scale = MAX(1, MIN(DISP_W / 30, (avail - 2 * FONT_H - 8) / 8));
	int gap = MAX(0, (avail - 2 * FONT_H - 7 * scale) / 4);
	int msg_y = top + gap;
	int y = msg_y + FONT_H + gap;
	int up_y = y + 7 * scale + gap;

	int time_w = (int)strlen(hhmm) * 6 * scale - scale;

	x = (DISP_W - time_w) / 2;
	mc_display_text_scaled(MAX(0, x), MAX(0, y), hhmm, scale);
	/* 12-hour clock: AM/PM on the row above, flush with the digits' right. */
	if (ampm) {
		mc_display_text(MIN(DISP_W, x + time_w) - 2 * FONT_W, msg_y, ampm, false);
	}
#ifndef ZEPHCORE_UI_SERVER
	if (state.msg_count > 0) {
		int w;

		snprintf(buf, sizeof(buf), "%u", state.msg_count);
		w = msg_icon.w + FACE_ICON_GAP + (int)strlen(buf) * FONT_W;
		x = (DISP_W - w) / 2;
		face_icon_draw(x, msg_y, &msg_icon);
		mc_display_text(x + msg_icon.w + FACE_ICON_GAP, msg_y, buf, false);
	}
#else
	ARG_UNUSED(msg_y);
#endif

	uint32_t up_s = (uint32_t)(k_uptime_get() / 1000);

	if (up_s >= 86400U) {
		snprintf(buf, sizeof(buf), "%ud %uh %um", up_s / 86400U,
			 (up_s % 86400U) / 3600U, (up_s % 3600U) / 60U);
	} else {
		snprintf(buf, sizeof(buf), "%uh %um", up_s / 3600U, (up_s % 3600U) / 60U);
	}
	draw_centered(up_y, buf);

	if (date[0]) {
		int date_w = (int)strlen(date) * 6 * FACE_DATE_SCALE - FACE_DATE_SCALE;

		mc_display_text_scaled(MAX(0, (DISP_W - date_w) / 2), date_y, date,
				       FACE_DATE_SCALE);
	}
}
#endif

static void render_status(void)
{
	char buf[28];
	int y = CONTENT_Y;
	bool color = mc_display_has_color();

	if (ui_tiny()) {
		uint32_t up_s = (uint32_t)(k_uptime_get() / 1000);

		snprintf(buf, sizeof(buf), "Up %ud%02uh",
			 up_s / 86400, (up_s % 86400) / 3600);
		draw_centered(centered_row(0, 3), buf);

		if (state.rtc_epoch > 1735689600) {
			uint32_t ds = ui_local_day_seconds(state.rtc_epoch);

			snprintf(buf, sizeof(buf), "%02u:%02u %s",
				 (unsigned)(ds / 3600), (unsigned)((ds % 3600) / 60),
				 tz_label());
		} else {
			snprintf(buf, sizeof(buf), "no time");
		}
		draw_centered(centered_row(1, 3), buf);

		if (state.battery_mv > 0) {
			uint8_t pct = state.battery_pct;

			snprintf(buf, sizeof(buf), "Batt %u%%", pct);
			draw_centered(centered_row(2, 3), buf);
		}
		return;
	}

	/* Role label */
	if (color) {
		draw_badge(0, y, "MODE", UI_COLOR_ACTIVE);
		mc_display_color_text(38, y, "repeater", UI_COLOR_VALUE);
	} else {
		draw_centered(y, "REPEATER");
	}
	y += LINE_H;

	/* Uptime */
	uint32_t up_s = (uint32_t)(k_uptime_get() / 1000);
	uint32_t days = up_s / 86400;
	uint32_t hours = (up_s % 86400) / 3600;
	uint32_t mins = (up_s % 3600) / 60;

	snprintf(buf, sizeof(buf), "Up: %ud %uh %um", days, hours, mins);
	if (color) {
		draw_color_segments(y, "UP ", buf, UI_COLOR_VALUE);
	} else {
		mc_display_text(0, y, buf, false);
	}
	y += LINE_H;

	/* Clock — only if RTC has been synced (after Jan 1 2025) */
	if (state.rtc_epoch > 1735689600) {
		uint32_t day_sec = ui_local_day_seconds(state.rtc_epoch);
		uint8_t hh = day_sec / 3600;
		uint8_t mm = (day_sec % 3600) / 60;
		uint8_t ss = day_sec % 60;

		/* "T:" rather than "Time:" so an 8-character zone label still fits
		 * the 20-column budget of the 200x200 e-paper boards, which pair
		 * CONFIG_ZEPHCORE_DISPLAY_LARGE_FONT (10x16) with this page. */
		snprintf(buf, sizeof(buf), "T: %02u:%02u:%02u %s", hh, mm, ss,
			 tz_label());
		if (color) {
			draw_color_segments(y, "CLK ", buf, UI_COLOR_OK);
		} else {
			mc_display_text(0, y, buf, false);
		}
	} else {
		if (color) {
			draw_color_segments(y, "CLK ", "not synced", UI_COLOR_WARN);
		} else {
			mc_display_text(0, y, "T: not synced", false);
		}
	}
	y += LINE_H;

	/* Battery */
	if (state.battery_mv > 0) {
		uint8_t pct = state.battery_pct;

		snprintf(buf, sizeof(buf), "Batt: %u%% (%umV)", pct, state.battery_mv);
		if (color) {
			uint16_t batt_color = (pct <= 15) ? UI_COLOR_ERROR :
					      (pct <= 30) ? UI_COLOR_WARN : UI_COLOR_OK;

			snprintf(buf, sizeof(buf), "%u%% %umV", pct, state.battery_mv);
			draw_color_segments(y, "BAT ", buf, batt_color);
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

#ifdef CONFIG_ZEPHCORE_UI_CLOCK_FACE
	/* The clock face owns the whole panel. */
	if (state.clock_face) {
		render_clock();
		mc_display_finalize();
		return;
	}
#endif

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
	current_page_idx++;
	if (current_page_idx >= ACTIVE_PAGE_COUNT) {
		current_page_idx = 0;
	}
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
	current_page_idx--;
	if (current_page_idx < 0) {
		current_page_idx = ACTIVE_PAGE_COUNT - 1;
	}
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
		if (active_pages[i] == page) {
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

void ui_pages_set_tracking(bool enabled, uint16_t interval_minutes)
{
	state.tracking_enabled = enabled;
	state.tracking_interval_minutes = interval_minutes;
}

void ui_pages_set_geo_save(int8_t status)
{
	state.geo_save = status;
	state.geo_save_at = k_uptime_get_32();
	ui_request_render();
}

void ui_pages_set_geofence(bool enabled, uint16_t radius_m, int32_t lat_e7,
			   int32_t lon_e7, int8_t zone, int32_t dist_m)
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
	/* SAVED! shows for five seconds, then the coordinates return. */
	state.home_status_until = status == HOME_STATUS_SAVED ?
		k_uptime_get_32() + 5000U : 0;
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
