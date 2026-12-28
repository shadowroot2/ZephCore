/*
 * SPDX-License-Identifier: MIT
 * PrefsJson - prefs.json for both roles. See PrefsJson.h.
 */

#include "PrefsJson.h"

namespace {

/* radio{} and gps{}: the same keys in both of upstream's trees. Not written:
 * "cad" (ZephCore always runs CAD), "agc_int" (periodic AGC reset removed),
 * "fem_txgain" (no such setting here). */
class RadioJson : public ConfigSerializer {
	NodePrefs *_p;

protected:
	void structure() override
	{
		def("freq", _p->freq);
		def("bw", _p->bw);
		def("sf", _p->sf);
		def("cr", _p->cr);
		def("int_thr", _p->interference_threshold);
		def("rxgain", _p->rx_boost);
		def("fem_rxgain", _p->fem_rxgain);
		def("tx", _p->tx_power_dbm);
		def("af", _p->airtime_factor);
		def("rxdelay", _p->rx_delay_base);
		def("f_txdelay", _p->tx_delay_factor);
		def("d_txdelay", _p->direct_tx_delay_factor);
		def("hash_mode", _p->path_hash_mode);
		def("multi_ack", _p->multi_acks);
	}

public:
	explicit RadioJson(NodePrefs *p) : _p(p) {}
};

class GpsJson : public ConfigSerializer {
	NodePrefs *_p;

protected:
	void structure() override
	{
		def("en", _p->gps_enabled);
		def("int", _p->gps_interval);
		def("adv_loc", _p->advert_loc_policy);
		def("ffix", _p->gps_first_fix);
#ifdef CONFIG_ZEPHCORE_GPS_GUARD
		def("fence", _p->gps_fence);
		def("guard", _p->gps_guard);
#endif
	}

public:
	explicit GpsJson(NodePrefs *p) : _p(p) {}
};

/* zc{}: ZephCore's own settings, common to both roles */
class ZcCommonJson : public ConfigSerializer {
protected:
	NodePrefs *_p;

	void structure() override
	{
		def("leds_off", _p->leds_disabled);
		def("leds_radio", _p->leds_radio_mode);
		def("leds_hb", _p->leds_hb_mode);
		def("leds_brightness", _p->led_brightness);
		def("rx_dc", _p->rx_duty_cycle);
		def("mts", _p->meshtimesync);
		def("cad_auto", _p->cad_auto);
		def("cad_off", _p->cad_offset);
		def("cad_base", _p->cad_base);
		def("probe_int", _p->probe_interval);
		def("busycap", _p->cad_busycap);
		def("cad_ceil", _p->cad_ceiling);
		def("xsf", (void *)_p->extra_sf, EXTRA_SF_MAX);
		def("disp_rot", _p->display_rotate);
		def("in_rot", _p->input_rotate);
		def("bl_timeout", _p->bl_timeout_ms);
		def("bl_window", _p->bl_window_ms);
		def("clock_to", _p->clock_timeout_s);
		def("bl_bright", _p->bl_brightness);
		def("night", _p->night_mode);
		def("night_start", _p->night_start_min);
		def("night_end", _p->night_end_min);
		def("bl_night", _p->bl_night);
		def("chg_light", _p->charge_light);
		def("clock_12h", _p->clock_12h);
		def("date_iso", _p->date_iso);
		def("bl_wrist", _p->bl_wrist);
		def("bl_tap", _p->bl_tap);
		def("steps", _p->steps);
		def("sunset", _p->sun_notice);
		def("voice", _p->voice);
		def("vibro", _p->vibro);
		def("alarm_on", _p->alarm_on);
		def("chime", _p->chime);
		def("snooze", _p->snooze_min);
		for (int i = 0; i < ALARM_COUNT; i++) {
			static const char *const keys[ALARM_COUNT][4] = {
				{ "alarm1_min", "alarm1_days", "alarm1_tune", "alarm1_name" },
				{ "alarm2_min", "alarm2_days", "alarm2_tune", "alarm2_name" },
				{ "alarm3_min", "alarm3_days", "alarm3_tune", "alarm3_name" },
				{ "alarm4_min", "alarm4_days", "alarm4_tune", "alarm4_name" },
				{ "alarm5_min", "alarm5_days", "alarm5_tune", "alarm5_name" },
			};

			def(keys[i][0], _p->alarm_min[i]);
			def(keys[i][1], _p->alarm_days[i]);
			def(keys[i][2], _p->alarm_tune[i]);
			def(keys[i][3], _p->alarm_name[i], sizeof(_p->alarm_name[i]));
		}
		def("pwr_sav_set", _p->powersaving_set);
		def("gps_stby", _p->gps_standby_max);
		/* Low-battery auto-shutdown: every role that protects a cell, not
		 * just the companion. */
		def("auto_off_mv", _p->auto_shutdown_mv);
		def("aoff_set", _p->auto_shutdown_set);
		def("aoff_thr", _p->auto_shutdown_threshold_mv);
	}

public:
	explicit ZcCommonJson(NodePrefs *p) : _p(p) {}
};

/* ── Companion: upstream examples/companion_radio/NodePrefs.h ──────── */

class RepeatDisableJson : public ConfigSerializer {
protected:
	void structure() override { def("disable", disable); }

public:
	uint8_t disable = 1;
};

class CompJson : public ConfigSerializer {
	NodePrefs *_p;

protected:
	void structure() override
	{
		def("auto_max", _p->autoadd_max_hops);
		def("defs_nm", _p->default_scope_name, sizeof(_p->default_scope_name));
		def("defs_key", (void *)_p->default_scope_key, sizeof(_p->default_scope_key));
		def("pin", _p->ble_pin);
		def("ble_name", _p->ble_name, sizeof(_p->ble_name));
		def("buzz_q", _p->buzzer_quiet);
		def("auto_add", _p->autoadd_config);
		def("man_add", _p->manual_add_contacts);
		def("tel_base", _p->telemetry_mode_base);
		def("tel_loc", _p->telemetry_mode_loc);
		def("tel_env", _p->telemetry_mode_env);
		def("tz_offset", _p->tz_offset);
	}

public:
	explicit CompJson(NodePrefs *p) : _p(p) {}
};

class WifiJson : public ConfigSerializer {
	NodePrefs *_p;

protected:
	void structure() override
	{
		def("ssid", _p->wifi_ssid, sizeof(_p->wifi_ssid));
		def("pwd", _p->wifi_pwd, sizeof(_p->wifi_pwd));
		def("enabled", _p->wifi_enabled);
	}

public:
	explicit WifiJson(NodePrefs *p) : _p(p) {}
};

class ZcCompanionJson : public ZcCommonJson {
protected:
	void structure() override
	{
		ZcCommonJson::structure();
		def("ble_off", _p->ble_disabled);
		def("bright", _p->display_brightness);
		def("wake", _p->wake_on_msg);
		def("scr_off", _p->screen_off_secs);
		def("vc_en", _p->v_contact_enabled);
		def("vc_flags", _p->v_contact_flags);
		def("vbat_mv", _p->v_battery_alert_mv);
		if (_context->op() == READ) {
			def("tz_min", _p->ui_timezone_offset_minutes);
		}
		def("aoff_em", _p->auto_shutdown_emergency);
		def("track_int", _p->tracking_interval_minutes);
		def("track_group", _p->tracking_group_name,
		    sizeof(_p->tracking_group_name));
		def("track_priv", _p->tracking_private);
		def("track_key", _p->tracking_group_key_hex,
		    sizeof(_p->tracking_group_key_hex));
		def("sos_group", _p->sos_group_name, sizeof(_p->sos_group_name));
		def("sos_priv", _p->sos_private);
		def("sos_key", _p->sos_group_key_hex, sizeof(_p->sos_group_key_hex));
		def("alr_group", _p->alerts_group_name, sizeof(_p->alerts_group_name));
		def("alr_priv", _p->alerts_private);
		def("alr_key", _p->alerts_group_key_hex, sizeof(_p->alerts_group_key_hex));
		def("grp_ann", _p->group_announce);
		def("nav_int", _p->nav_report_interval_min);
		def("navt_en", _p->nav_telemetry_enabled);
		def("navt_int", _p->nav_telemetry_interval_min);
		def("fall_sens", _p->fall_sensitivity);
		def("fall_en", _p->fall_enabled);
#define HOME_POINT_DEFS(n) \
		def("home" #n "_lat", _p->home_lat[n]); \
		def("home" #n "_lon", _p->home_lon[n]); \
		def("home" #n "_saved", _p->home_saved[n]); \
		def("home" #n "_name", _p->home_name[n], sizeof(_p->home_name[n]))
		HOME_POINT_DEFS(0); HOME_POINT_DEFS(1); HOME_POINT_DEFS(2);
		HOME_POINT_DEFS(3); HOME_POINT_DEFS(4); HOME_POINT_DEFS(5);
		HOME_POINT_DEFS(6); HOME_POINT_DEFS(7); HOME_POINT_DEFS(8);
		HOME_POINT_DEFS(9);
#undef HOME_POINT_DEFS
		def("geo_lat_e7", _p->geo_lat_e7);
		def("geo_lon_e7", _p->geo_lon_e7);
		def("geo_saved", _p->geo_saved);
		def("geo_on", _p->geo_on);
		def("geo_in_ts", _p->geo_last_in_utc);
		def("geo_out_ts", _p->geo_last_out_utc);
		def("geo_stat_day", _p->geo_stat_day);
		def("geo_out_sec", _p->geo_out_sec);
		def("geo_stat_in", _p->geo_stat_in);
		def("geo_stat_out", _p->geo_stat_out);
		def("geo_radius", _p->geo_radius_m);
		def("adc_mult", _p->adc_multiplier);
#ifdef CONFIG_ZEPHCORE_UI_DISPLAY
#define QUICK_REPLY_DEFS(n) def("qr" #n, _p->quick_reply[n], sizeof(_p->quick_reply[n]))
		QUICK_REPLY_DEFS(0); QUICK_REPLY_DEFS(1); QUICK_REPLY_DEFS(2);
		QUICK_REPLY_DEFS(3); QUICK_REPLY_DEFS(4); QUICK_REPLY_DEFS(5);
		QUICK_REPLY_DEFS(6);
#undef QUICK_REPLY_DEFS
#endif
		def("pwr_sav_en", _p->powersaving_enabled);
		def("og_home", _p->offgrid_home_freq);
	}

public:
	explicit ZcCompanionJson(NodePrefs *p) : ZcCommonJson(p) {}
};

class CompanionJson : public ConfigSerializer {
	NodePrefs *_p;
	RadioJson _radio;
	GpsJson _gps;
	RepeatDisableJson _repeat;
	CompJson _comp;
	WifiJson _wifi;
	ZcCompanionJson _zc;

protected:
	void structure() override
	{
		def("name", _p->node_name, sizeof(_p->node_name));
		def("lat", _p->node_lat);
		def("lon", _p->node_lon);
		def("radio", _radio);
		def("gps", _gps);
		def("repeat", _repeat);
		def("comp", _comp);
		def("wifi", _wifi);
		def("zc", _zc);
	}

public:
	explicit CompanionJson(NodePrefs *p)
		: _p(p), _radio(p), _gps(p), _comp(p), _wifi(p), _zc(p)
	{
		/* upstream: repeat.disable; ours: client_repeat (1 = forward) */
		_repeat.disable = p->client_repeat ? 0 : 1;
	}

	bool save(Stream &s) { return saveSerial(s); }
	bool load(Stream &s)
	{
		bool ok = loadSerial(s);

		_p->client_repeat = _repeat.disable ? 0 : 1;
		return ok;
	}
};

/* ── Servers: upstream helpers/CommonCLI.h ──────────────────────────── */

class RepeatJson : public ConfigSerializer {
	NodePrefs *_p;

protected:
	void structure() override
	{
		def("disable", _p->disable_fwd);
		def("f_max", _p->flood_max);
		def("f_max_uns", _p->flood_max_unscoped);
		def("f_max_adv", _p->flood_max_advert);
		def("loop", _p->loop_detect);
	}

public:
	explicit RepeatJson(NodePrefs *p) : _p(p) {}
};

class RoomJson : public ConfigSerializer {
	NodePrefs *_p;

protected:
	void structure() override { def("rd_only", _p->allow_read_only); }

public:
	explicit RoomJson(NodePrefs *p) : _p(p) {}
};

class PowerJson : public ConfigSerializer {
	NodePrefs *_p;

protected:
	void structure() override
	{
		def("adc_mult", _p->adc_multiplier);
		def("pwr_sav_en", _p->powersaving_enabled);
	}

public:
	explicit PowerJson(NodePrefs *p) : _p(p) {}
};

class ZcServerJson : public ZcCommonJson {
protected:
	void structure() override
	{
		ZcCommonJson::structure();
		def("tz_offset", _p->tz_offset);
		def("backoff", _p->backoff_multiplier);
		def("disc_ts", _p->discovery_mod_timestamp);
		def("gps_set", _p->gps_enabled_set);
		def("twin", _p->twin_guard);
		def("aoff_em", _p->auto_shutdown_emergency);
		def("room_posts", _p->room_posts);
		def("cw_on", _p->chargewait_on);
		def("cw_mv", _p->chargewait_mv);
		def("cw_act", _p->chargewait_active);
		def("cw_saved", _p->chargewait_saved);
		def("cw_buzz", _p->chargewait_buzzer);
		def("cw_since", _p->chargewait_since);
	}

public:
	explicit ZcServerJson(NodePrefs *p) : ZcCommonJson(p) {}
};

class ServerJson : public ConfigSerializer {
	NodePrefs *_p;
	RadioJson _radio;
	GpsJson _gps;
	RepeatJson _repeat;
	RoomJson _room;
	PowerJson _power;
	ZcServerJson _zc;

protected:
	void structure() override
	{
		def("name", _p->node_name, sizeof(_p->node_name));
		def("pass", _p->password, sizeof(_p->password));
		def("guest", _p->guest_password, sizeof(_p->guest_password));
		def("owner", _p->owner_info, sizeof(_p->owner_info));
		def("adv_int", _p->advert_interval);
		def("f_adv_int", _p->flood_advert_interval);
		def("lat", _p->node_lat);
		def("lon", _p->node_lon);
		def("radio", _radio);
		def("gps", _gps);
		def("repeat", _repeat);
		def("room", _room);
		def("power", _power);
		def("zc", _zc);
	}

public:
	explicit ServerJson(NodePrefs *p)
		: _p(p), _radio(p), _gps(p), _repeat(p), _room(p), _power(p), _zc(p) {}

	bool save(Stream &s) { return saveSerial(s); }
	bool load(Stream &s) { return loadSerial(s); }
};

void saneRadio(NodePrefs &p)
{
	if (p.freq < ZC_RADIO_FREQ_MIN_MHZ || p.freq > ZC_RADIO_FREQ_MAX_MHZ ||
	    p.sf < 5 || p.sf > 12 ||
	    p.bw < ZC_RADIO_BW_MIN_KHZ || p.bw > ZC_RADIO_BW_MAX_KHZ) {
		p.freq = mesh::LoRaConfig::FREQ_MHZ;
		p.bw = mesh::LoRaConfig::BANDWIDTH_KHZ;
		p.sf = mesh::LoRaConfig::SPREADING_FACTOR;
		p.cr = mesh::LoRaConfig::CODING_RATE;
		p.tx_power_dbm = mesh::LoRaConfig::TX_POWER_DBM;
	}
}

}  // namespace

/* Writing only reads the struct; the serializer API takes references. */

bool companionPrefsToJson(const NodePrefs &p, Stream &out)
{
	CompanionJson j(const_cast<NodePrefs *>(&p));

	return j.save(out);
}

bool serverPrefsToJson(const NodePrefs &p, Stream &out)
{
	ServerJson j(const_cast<NodePrefs *>(&p));

	return j.save(out);
}

bool companionPrefsFromJson(NodePrefs &p, Stream &in)
{
	NodePrefs t = p;
	t.ui_timezone_offset_minutes = INT16_MAX;
	CompanionJson j(&t);

	/* Absent keys keep the caller's value: clear the marker first, so a file
	 * from before it existed is recognised (NodePrefs.h). */
	t.auto_shutdown_set = 0;
	t.powersaving_set = 0;
	if (!j.load(in)) {
		return false;
	}
	/* ShadoW 1.18.0 stored the display zone separately, in minutes. */
	if (t.ui_timezone_offset_minutes != INT16_MAX &&
	    t.ui_timezone_offset_minutes >= -720 && t.ui_timezone_offset_minutes <= 840) {
		t.tz_offset = t.ui_timezone_offset_minutes / 60.0f;
	}
	auto_shutdown_upgrade(&t);
	powersaving_upgrade(&t);
	saneRadio(t);
	sanitizeNodePrefs(&t);
	t.ui_timezone_offset_minutes = tz_offset_minutes(t.tz_offset);
	p = t;
	return true;
}

bool serverPrefsFromJson(NodePrefs &p, Stream &in)
{
	NodePrefs t = p;
	ServerJson j(&t);

	/* Absent keys keep the caller's value, so clear the marker first: a
	 * file from before it existed was written by firmware that ran the GPS
	 * regardless of gps.en, and keeps doing so (NodePrefs.h). */
	t.gps_enabled_set = 0;
	t.powersaving_set = 0;
	if (!j.load(in)) {
		return false;
	}
	if (!t.gps_enabled_set) {
		t.gps_enabled = 1;
		t.gps_enabled_set = 1;
	}
	powersaving_upgrade(&t);
	saneRadio(t);
	sanitizeNodePrefs(&t);
	p = t;
	return true;
}
