/* SPDX-License-Identifier: MIT */
#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* RMC course over ground is noise at walking speeds: at or below this many
 * km/h the report carries no speed and no course, just the walking marker
 * and the maps link. */
#define TRACKING_REPORT_STANDSTILL_KMH 2U

/* Movement is displacement, never GNSS speed: this many meters of
 * displacement is a walk, anything within it is GPS drift. */
#define TRACKING_MOVEMENT_METERS 25.0

/* Eight compass sectors centered on the cardinal directions. */
static inline unsigned tracking_report_sector_index(uint32_t bearing_mdeg)
{
	return (bearing_mdeg + 22500U) / 45000U % 8U;
}

/* Literal-per-case instead of a static pointer table: the table was emitted
 * per including TU and its pointers kept data relocations. */
static inline const char *tracking_report_arrow(uint32_t bearing_mdeg)
{
	switch (tracking_report_sector_index(bearing_mdeg)) {
	case 0: return "⬆️";
	case 1: return "↗️";
	case 2: return "➡️";
	case 3: return "↘️";
	case 4: return "⬇️";
	case 5: return "↙️";
	case 6: return "⬅️";
	default: return "↖️";
	}
}

static inline const char *tracking_report_sector(uint32_t bearing_mdeg)
{
	switch (tracking_report_sector_index(bearing_mdeg)) {
	case 0: return "С";
	case 1: return "СВ";
	case 2: return "В";
	case 3: return "ЮВ";
	case 4: return "Ю";
	case 5: return "ЮЗ";
	case 6: return "З";
	default: return "СЗ";
	}
}

/* "https://maps.google.com/?q=%.5f,%.5f" — one literal for every message
 * that links to a position. */
static inline void tracking_maps_url(char *buf, size_t len,
				     double lat_deg, double lon_deg)
{
	snprintf(buf, len, "https://maps.google.com/?q=%.5f,%.5f",
		 lat_deg, lon_deg);
}

/* Channel keys in text: 32 hex chars for the 16 raw bytes. */
static inline void tracking_key_hex(char *out, const uint8_t key[16])
{
	static const char digits[] = "0123456789abcdef";

	for (int i = 0; i < 16; i++) {
		out[i * 2] = digits[key[i] >> 4];
		out[i * 2 + 1] = digits[key[i] & 0xf];
	}
	out[32] = '\0';
}

static inline bool tracking_key_parse(const char *s, uint8_t key[16])
{
	if (strlen(s) != 32) {
		return false;
	}
	for (int i = 0; i < 16; i++) {
		unsigned v = 0;
		for (int h = 0; h < 2; h++) {
			char c = s[i * 2 + h];
			v <<= 4;
			if (c >= '0' && c <= '9') {
				v |= (unsigned)(c - '0');
			} else if (c >= 'a' && c <= 'f') {
				v |= (unsigned)(c - 'a' + 10);
			} else if (c >= 'A' && c <= 'F') {
				v |= (unsigned)(c - 'A' + 10);
			} else {
				return false;
			}
		}
		key[i] = (uint8_t)v;
	}
	return true;
}

/* "8м", "9ч59м", "1д23ч15м" — minutes only, h+min, or d+h+min, with zero
 * parts dropped: "1ч" and "2д" instead of "1ч00м" and "2д0ч00м". Clamped at
 * 99д23ч59м so the worst case still fits the mesh text frame. */
static inline void tracking_duration_str(char *buf, size_t len, uint64_t ms)
{
	uint64_t min = (ms + 30000U) / 60000U;
	unsigned d, h, m;

	if (min > 99U * 24U * 60U + 23U * 60U + 59U) {
		min = 99U * 24U * 60U + 23U * 60U + 59U;
	}
	if (min < 60U) {
		snprintf(buf, len, "%uм", (unsigned)min);
		return;
	}
	d = (unsigned)(min / (24U * 60U));
	h = (unsigned)((min / 60U) % 24U);
	m = (unsigned)(min % 60U);
	if (d == 0) {
		if (m == 0) {
			snprintf(buf, len, "%uч", h);
		} else {
			snprintf(buf, len, "%uч%02uм", h, m);
		}
	} else if (h == 0 && m == 0) {
		snprintf(buf, len, "%uд", d);
	} else if (m == 0) {
		snprintf(buf, len, "%uд%uч", d, h);
	} else if (h == 0) {
		snprintf(buf, len, "%uд%uм", d, m);
	} else {
		snprintf(buf, len, "%uд%uч%02uм", d, h, m);
	}
}

/* The arrival notice: "<head>\n📍 <point>\n⏱️: <dur>\n📏 <dist>\n<link>".
 * `len` is the send budget after the headline (MAX_TEXT_LEN minus the
 * "name: " prefix on LoRa); when it does not fit, the ⏱ and 📏 lines drop
 * in that order so the maps link — always last — survives whole. */
static inline void nav_format_arrival(char *buf, size_t len, const char *head,
				      int point_idx, const char *point_name,
				      const char *dur, const char *dist,
				      const char *url)
{
	int n = snprintf(buf, len, "%s\n📍 %d-%s\n⏱️: %s\n📏 %s\n%s",
			 head, point_idx, point_name, dur, dist, url);
	if (n > 0 && (size_t)n < len) {
		return;
	}
	n = snprintf(buf, len, "%s\n📍 %d-%s\n📏 %s\n%s",
		     head, point_idx, point_name, dist, url);
	if (n > 0 && (size_t)n < len) {
		return;
	}
	snprintf(buf, len, "%s\n📍 %d-%s\n%s", head, point_idx, point_name, url);
}

/* One tracking report: "🏃 12 км/ч ↗️ СВ\n📍 <maps link>" while the GNSS speed
 * and course are trustworthy, "🏃\n📍 <maps link>" below that. A walk out of
 * a standstill no heartbeat reported opens with "🅿️ <dur>" — how long the
 * node sat still. */
static inline void tracking_format_report(char *buf, size_t len,
					  double lat_deg, double lon_deg,
					  uint32_t speed_mms,
					  uint32_t bearing_mdeg,
					  uint32_t pause_ms)
{
	char url[48], dur[16];
	unsigned kph = (unsigned)((speed_mms * 36U + 5000U) / 10000U);
	int n = 0;

	if (pause_ms > 0) {
		tracking_duration_str(dur, sizeof(dur), pause_ms);
		n = snprintf(buf, len, "🅿️ %s\n", dur);
		if (n < 0 || (size_t)n >= len) {
			return;
		}
	}
	tracking_maps_url(url, sizeof(url), lat_deg, lon_deg);
	if (kph <= TRACKING_REPORT_STANDSTILL_KMH) {
		snprintf(buf + n, len - (size_t)n, "🏃\n📍 %s", url);
		return;
	}
	snprintf(buf + n, len - (size_t)n, "🏃 %u км/ч %s %s\n📍 %s",
		 kph, tracking_report_arrow(bearing_mdeg),
		 tracking_report_sector(bearing_mdeg), url);
}

/* A standstill heartbeat: "🅿️ <dur>\n📍 <maps link>" — the node is here, the
 * link works, and this is how long it has not been moving. */
static inline void tracking_format_still(char *buf, size_t len,
					double lat_deg, double lon_deg,
					uint32_t still_ms)
{
	char url[48], dur[16];

	tracking_duration_str(dur, sizeof(dur), still_ms);
	tracking_maps_url(url, sizeof(url), lat_deg, lon_deg);
	snprintf(buf, len, "🅿️ %s\n📍 %s", dur, url);
}

/* ===== Report tick: walk now, heartbeat on a standstill ===== */

enum tracking_tick_action {
	TRACKING_TICK_SKIP = 0,
	TRACKING_TICK_MOVE,
	TRACKING_TICK_STILL,
};

struct tracking_tick_state {
	int64_t still_since_ms;	/* the "not moving since" clock: the last
				 * movement, else the first fix */
	int64_t beat_ms;	/* the stand's last heartbeat, 0 = none */
	bool stood;		/* a standstill tick was seen since the move */
};

struct tracking_tick_result {
	enum tracking_tick_action action;
	uint32_t pause_ms;	/* > 0: the walk report opens with "🅿️ <dur>" */
	uint32_t still_ms;	/* the heartbeat's "not moving" label */
};

/* Saturates a stand age: a stand of months must not wrap the label back to
 * hours. */
static inline uint32_t tracking_tick_age(int64_t since_ms, int64_t now_ms)
{
	uint64_t age_ms = (uint64_t)(now_ms - since_ms);

	return age_ms > UINT32_MAX ? UINT32_MAX : (uint32_t)age_ms;
}

/* One report tick. A walk (25 m over the measurement) reports at once; a
 * standstill reports as a heartbeat on every third interval after the last
 * movement, carrying how long the node has not been moving. A walk out of a
 * standstill carries the same number as its pause prefix — but only when no
 * heartbeat went out; one that did already told the story. The state advances
 * on the decision — a send that cannot queue is backlogged, not lost. */
static inline struct tracking_tick_result
tracking_tick_plan(struct tracking_tick_state *s, bool moved, int64_t now_ms,
		   uint32_t interval_ms)
{
	struct tracking_tick_result r = { TRACKING_TICK_SKIP, 0, 0 };
	int64_t gate_ms = (int64_t)3 * interval_ms;
	int64_t ref_ms;

	if (moved) {
		r.action = TRACKING_TICK_MOVE;
		if (s->stood && s->beat_ms == 0 &&
		    s->still_since_ms > 0 && now_ms > s->still_since_ms) {
			r.pause_ms = tracking_tick_age(s->still_since_ms, now_ms);
		}
		s->still_since_ms = now_ms;
		s->beat_ms = 0;
		s->stood = false;
		return r;
	}

	s->stood = true;
	ref_ms = s->beat_ms > 0 ? s->beat_ms : s->still_since_ms;
	if (now_ms - ref_ms < gate_ms) {
		return r;
	}
	r.action = TRACKING_TICK_STILL;
	if (s->still_since_ms > 0 && now_ms > s->still_since_ms) {
		r.still_ms = tracking_tick_age(s->still_since_ms, now_ms);
	}
	s->beat_ms = now_ms;
	return r;
}

/* ===== Deferred points: a report no neighbour repeated, re-sent later =====
 * The buffer keeps when and where; the message says both so a point that
 * arrives late still has its moment: "🕓 12:34 📍 <maps link>". */

struct tracking_deferred_point {
	uint32_t time_s; /* wall clock at the fix (RTC, unix seconds) */
	int64_t lat_ndeg;
	int64_t lon_ndeg;
};

/* One deferred point, local wall clock via tz_minutes from UTC. */
static inline void tracking_format_deferred_point(char *buf, size_t len,
	const struct tracking_deferred_point *p, int16_t tz_minutes)
{
	char url[48];
	int64_t local = (int64_t)p->time_s + (int64_t)tz_minutes * 60;
	uint32_t day_sec = (uint32_t)(((local % 86400) + 86400) % 86400);

	tracking_maps_url(url, sizeof(url), p->lat_ndeg / 1e9, p->lon_ndeg / 1e9);
	snprintf(buf, len, "🕓 %02u:%02u 📍 %s",
		 day_sec / 3600U, (day_sec % 3600U) / 60U, url);
}

/* Up to two deferred points per message: "🕓 12:34 📍 <link>\n🕓 12:39
 * 📍 <link>". `len` is the send budget after the "name: " prefix; a point
 * is dropped whole rather than cutting a maps link. Returns how many points
 * were packed. */
static inline int tracking_format_deferred(char *buf, size_t len,
	const struct tracking_deferred_point *pts, int n, int16_t tz_minutes)
{
	int packed = 0;
	size_t off = 0;
	int i;

	buf[0] = '\0';
	for (i = 0; i < n; i++) {
		char line[72];
		size_t line_len, need;

		tracking_format_deferred_point(line, sizeof(line), &pts[i], tz_minutes);
		line_len = strlen(line);
		need = line_len + (off ? 1U : 0U);
		if (off + need > len) {
			break;
		}
		if (off) {
			buf[off++] = '\n';
		}
		memcpy(buf + off, line, line_len);
		off += line_len;
		packed++;
	}
	buf[off] = '\0';
	return packed;
}

/* ===== Navigation to a saved point ===== */

static inline double nav_bearing_deg(double lat0, double lon0, double lat1, double lon1)
{
	const double deg_to_rad = 0.017453292519943295;
	double dlon = (lon1 - lon0) * deg_to_rad;
	double y = sin(dlon) * cos(lat1 * deg_to_rad);
	double x = cos(lat0 * deg_to_rad) * sin(lat1 * deg_to_rad) -
		   sin(lat0 * deg_to_rad) * cos(lat1 * deg_to_rad) * cos(dlon);
	double deg = atan2(y, x) / deg_to_rad;

	if (deg < 0) {
		deg += 360.0;
	}
	return deg;
}

/* "2.34 km" from 1 km up, whole meters below. */
static inline void nav_distance_str(char *buf, size_t len, double meters)
{
	if (meters >= 1000.0) {
		unsigned hundredths = (unsigned)(meters * 100.0 + 0.5);

		snprintf(buf, len, "%u.%02u km", hundredths / 100000U,
			 (hundredths / 1000U) % 100U);
	} else {
		snprintf(buf, len, "%u m", (unsigned)(meters + 0.5));
	}
}

static inline const char *nav_cardinal_en(double bearing_deg)
{
	unsigned idx = (unsigned)((bearing_deg + 22.5) / 45.0) % 8U;

	switch (idx) {
	case 0: return "N";
	case 1: return "NE";
	case 2: return "E";
	case 3: return "SE";
	case 4: return "S";
	case 5: return "SW";
	case 6: return "W";
	default: return "NW";
	}
}

/* "2.34 км" from 1 km up, whole meters below (Russian units). */
static inline void nav_distance_ru_str(char *buf, size_t len, double meters)
{
	if (meters >= 1000.0) {
		unsigned hundredths = (unsigned)(meters * 100.0 + 0.5);

		snprintf(buf, len, "%u.%02u км", hundredths / 100000U,
			 (hundredths / 1000U) % 100U);
	} else {
		snprintf(buf, len, "%u м", (unsigned)(meters + 0.5));
	}
}

/* "2.34 км  СВ  ↗️" — distance, target sector and the travel arrow. */
static inline void nav_report_str(char *buf, size_t len, double dist_m,
				  double bearing_deg)
{
	char d[16];

	nav_distance_ru_str(d, sizeof(d), dist_m);
	snprintf(buf, len, "%s  %s  %s", d,
		 tracking_report_sector((uint32_t)(bearing_deg * 1000.0)),
		 tracking_report_arrow((uint32_t)(bearing_deg * 1000.0)));
}

/* Arrival fires on the distance the screen shows: the readout rounds to
 * whole metres, so raw 25.4 ("25 m") must count inside a 25 m radius. */
static inline bool nav_arrival_reached(double dist_m, double radius_m)
{
	return dist_m < radius_m + 0.5;
}

/* Wrong-way ladder: the distance grew by 30 m stepwise since the last sample
 * where it shrank — 30, 60, 90 ... away from the current position. Any
 * approach resets the ladder, so standing still on GPS jitter cannot
 * retrigger. Floats: the struct sits in RAM on every board. */
struct nav_wrongway {
	float prev_dist_m;
	float away_m;
	float mark_m;
};

static inline void nav_wrongway_reset(struct nav_wrongway *w)
{
	w->prev_dist_m = -1.0f;
	w->away_m = 0.0f;
	w->mark_m = 30.0f;
}

/* Feed the current distance; returns true at each new 30 m step away. */
static inline bool nav_wrongway_update(struct nav_wrongway *w, double dist_m)
{
	if (w->prev_dist_m < 0.0f) {
		w->prev_dist_m = (float)dist_m;
		return false;
	}
	double delta = dist_m - w->prev_dist_m;
	w->prev_dist_m = (float)dist_m;
	if (delta > 0.0) {
		w->away_m += (float)delta;
		if (w->away_m >= w->mark_m) {
			w->mark_m += 30.0f;
			return true;
		}
	} else {
		w->away_m = 0.0f;
		w->mark_m = 30.0f;
	}
	return false;
}

/* ===== Hike odometer: one tracking session, from tracking on to tracking
 * off. Pure logic — the report tick closes each measurement window with its
 * own 25 m verdict, so a standstill books no distance: drift in a stand
 * stays out of the walked path. ===== */

struct tracking_odometer {
	uint32_t distance_mm;
	uint32_t moving_ms;
	uint32_t stopped_ms;
	uint16_t stops;
	uint32_t max_speed_mms;
	uint32_t seg_max_speed_mms;
	int64_t anchor_ms;
	bool was_moving;
};

static inline void tracking_odometer_reset(struct tracking_odometer *o, int64_t now_ms)
{
	memset(o, 0, sizeof(*o));
	o->anchor_ms = now_ms;
}

static inline double tracking_distance_m(int64_t lat0_ndeg, int64_t lon0_ndeg,
					 int64_t lat1_ndeg, int64_t lon1_ndeg)
{
	const double deg_to_rad = 0.017453292519943295;
	double dlat = (lat1_ndeg - lat0_ndeg) / 1e9 * deg_to_rad;
	double dlon = (lon1_ndeg - lon0_ndeg) / 1e9 * deg_to_rad;
	double lat_mid = (lat0_ndeg + lat1_ndeg) / 2e9 * deg_to_rad;
	double x = dlon * cos(lat_mid);

	return 6371000.0 * sqrt(x * x + dlat * dlat);
}

/* The fix hook samples the window's max speed; the window books it only
 * when its measurement turns out to be movement. */
static inline void tracking_odometer_note_speed(struct tracking_odometer *o,
						uint32_t speed_mms)
{
	if (speed_mms > o->seg_max_speed_mms) {
		o->seg_max_speed_mms = speed_mms;
	}
}

static inline void tracking_odometer_advance(struct tracking_odometer *o,
					     int64_t now_ms, bool moving)
{
	int64_t dt = now_ms - o->anchor_ms;

	if (dt < 0) {
		dt = 0;
	}
	if (moving) {
		o->moving_ms += (uint32_t)dt;
		if (o->seg_max_speed_mms > o->max_speed_mms) {
			o->max_speed_mms = o->seg_max_speed_mms;
		}
		o->was_moving = true;
	} else {
		o->stopped_ms += (uint32_t)dt;
		if (o->was_moving) {
			o->stops++;
			o->was_moving = false;
		}
	}
	o->anchor_ms = now_ms;
	o->seg_max_speed_mms = 0;
}

/* One measurement window closed by the tick: `moving` is its 25 m verdict,
 * `dist_mm` its displacement — only a moving window books the distance. */
static inline void tracking_odometer_on_measure(struct tracking_odometer *o,
						int64_t now_ms, uint32_t dist_mm,
						bool moving)
{
	if (moving) {
		o->distance_mm += dist_mm;
	}
	tracking_odometer_advance(o, now_ms, moving);
}

/* A fix-gap tick: time only, under the gap's own verdict — the gap's
 * displacement lands on the measurement that ends it. */
static inline void tracking_odometer_on_gap(struct tracking_odometer *o,
					    int64_t now_ms, bool moving)
{
	tracking_odometer_advance(o, now_ms, moving);
}

/* Closes the trailing stretch as standstill: the session end cuts the
 * window short, and a walk to the finish is confirmed by its stop. */
static inline void tracking_odometer_finish(struct tracking_odometer *o, int64_t now_ms)
{
	if (now_ms > o->anchor_ms) {
		o->stopped_ms += (uint32_t)(now_ms - o->anchor_ms);
	}
	if (o->was_moving) {
		o->stops++;
	}
}

/* "🏁 12.4км (8.2 / 24 км/ч)" plus the total, walk and standstill lines and
 * the finish link. When the numbers crowd the frame the 🚶 and ⏱️ lines drop
 * in that order so the maps link — always last — survives whole. */
static inline void tracking_format_summary(char *buf, size_t len,
					   const struct tracking_odometer *o,
					   int64_t end_lat_ndeg, int64_t end_lon_ndeg,
					   bool has_fix)
{
	char total[16], moving[16], stopbuf[16], url[48];
	const char *lead = "", *tail = "";
	unsigned km10 = (unsigned)((o->distance_mm + 50000U) / 100000U);
	unsigned avg10 = o->moving_ms
		? (unsigned)(((uint64_t)o->distance_mm * 36U + o->moving_ms / 2) / o->moving_ms)
		: 0;
	unsigned maxk = (unsigned)((o->max_speed_mms * 36U + 5000U) / 10000U);
	int n;

	tracking_duration_str(total, sizeof(total), o->moving_ms + o->stopped_ms);
	tracking_duration_str(moving, sizeof(moving), o->moving_ms);
	tracking_duration_str(stopbuf, sizeof(stopbuf), o->stopped_ms);
	if (has_fix) {
		tracking_maps_url(url, sizeof(url),
				  end_lat_ndeg / 1e9, end_lon_ndeg / 1e9);
		lead = "\n📍 ";
		tail = url;
	}
	n = snprintf(buf, len,
		     "🏁 %u.%uкм (%u.%u / %u км/ч)\n⏱️ %s\n🚶 %s\n"
		     "🅿️ %s (%u)%s%s",
		     km10 / 10, km10 % 10, avg10 / 10, avg10 % 10, maxk,
		     total, moving, stopbuf, o->stops, lead, tail);
	if (n > 0 && (size_t)n < len) {
		return;
	}
	n = snprintf(buf, len,
		     "🏁 %u.%uкм (%u.%u / %u км/ч)\n⏱️ %s\n"
		     "🅿️ %s (%u)%s%s",
		     km10 / 10, km10 % 10, avg10 / 10, avg10 % 10, maxk,
		     total, stopbuf, o->stops, lead, tail);
	if (n > 0 && (size_t)n < len) {
		return;
	}
	snprintf(buf, len,
		 "🏁 %u.%uкм (%u.%u / %u км/ч)\n"
		 "🅿️ %s (%u)%s%s",
		 km10 / 10, km10 % 10, avg10 / 10, avg10 % 10, maxk,
		 stopbuf, o->stops, lead, tail);
}
