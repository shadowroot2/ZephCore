// prefs.json (helpers/PrefsJson.cpp over upstream's ConfigSerializer).
#include "test.h"
#include "PrefsJson.h"
#include "prefs_layout.h"

#include <cstring>
#include <string>

using namespace prefs_layout;

namespace {

class MemStream : public Stream {
public:
    std::string data;
    size_t pos = 0;
    explicit MemStream(std::string s = "") : data(std::move(s)) {}
    size_t write(uint8_t c) override { data.push_back((char)c); return 1; }
    int available() override { return (int)(data.size() - pos); }
    int read() override { return pos < data.size() ? (uint8_t)data[pos++] : -1; }
    int peek() override { return pos < data.size() ? (uint8_t)data[pos] : -1; }
};

}  // namespace

TEST(pjson_companion_roundtrip, "UNIT-PJSON-001", "Companion prefs survive prefs.json field for field") {
    NodePrefs p = sample();
    p.geo_lat_e7 = 475000000; p.geo_lon_e7 = -192500000;
    p.geo_saved = 1; p.geo_radius_m = 1500; p.geo_on = 1;
    p.geo_last_in_utc = 1166803462; p.geo_last_out_utc = 1166803803;
    MemStream s;
    CHECK(companionPrefsToJson(p, s));
    // The geo point is signed: a west/south coordinate must not serialize wrapped.
    CHECK(s.data.find("-192500000") != std::string::npos);
    CHECK(s.data.find("4102467296") == std::string::npos);
    NodePrefs q = defaults();
    CHECK(companionPrefsFromJson(q, s));
    // Every field of the binary layout, as a legacy file migrated to JSON.
    checkCompanion(q, p);
    // prefs.json only: not in the binary layout.
    CHECK(q.led_brightness == 42);
    CHECK(q.offgrid_home_freq == 869.618f);
    CHECK(q.gps_first_fix == 1800);
    CHECK(std::strcmp(q.ble_name, "My Radio") == 0);
    CHECK(q.cad_ceiling == 42);
    CHECK(q.geo_lat_e7 == 475000000 && q.geo_lon_e7 == -192500000);
    CHECK(q.geo_saved == 1 && q.geo_radius_m == 1500 && q.geo_on == 1);
    CHECK(q.geo_last_in_utc == 1166803462 && q.geo_last_out_utc == 1166803803);
}

TEST(pjson_server_roundtrip, "UNIT-PJSON-002", "Server prefs survive prefs.json field for field") {
    NodePrefs p = sample();
    MemStream s;
    CHECK(serverPrefsToJson(p, s));
    NodePrefs q = defaults();
    CHECK(serverPrefsFromJson(q, s));
    checkServer(q, p);
    CHECK(q.led_brightness == 42);
    CHECK(q.gps_first_fix == 1800);
    CHECK(q.cad_ceiling == 42);
    CHECK(q.twin_guard == 0);
    // Out of range in the file: the default, not a boundary.
    MemStream bad("{zc:{cad_ceil:200}}");
    NodePrefs r = defaults();
    CHECK(serverPrefsFromJson(r, bad) && r.cad_ceiling == CAD_CEILING_DEFAULT_S);
    // Low-battery auto-shutdown is a server setting too, not companion-only.
    CHECK(q.auto_shutdown_mv == 3300);
    // A file from before autoshutdown.threshold: an on cutoff becomes the threshold.
    CHECK(q.auto_shutdown_threshold_mv == 3300);
    MemStream thr("{zc:{auto_off_mv:0,aoff_set:1,aoff_thr:3600}}");
    NodePrefs t2 = defaults();
    CHECK(serverPrefsFromJson(t2, thr) && t2.auto_shutdown_mv == 0 && t2.auto_shutdown_threshold_mv == 3600);
    MemStream badthr("{zc:{auto_off_mv:0,aoff_set:1,aoff_thr:100}}");
    NodePrefs t3 = defaults();
    // Under the floor it rises to it: 2500 mV on the server roles, any cell profile.
    CHECK(serverPrefsFromJson(t3, badthr) && t3.auto_shutdown_threshold_mv == 2500);
    // A wait for charge survives a reboot with what it has to restore.
    NodePrefs w = defaults();
    w.chargewait_on = 1; w.chargewait_mv = 3550; w.chargewait_active = 1;
    w.chargewait_saved = 0x0B; w.chargewait_buzzer = 3; w.chargewait_since = 1765000000;
    MemStream ws;
    CHECK(serverPrefsToJson(w, ws));
    NodePrefs wq = defaults();
    CHECK(serverPrefsFromJson(wq, ws));
    CHECK(wq.chargewait_on == 1 && wq.chargewait_mv == 3550 && wq.chargewait_active == 1);
    CHECK(wq.chargewait_saved == 0x0B && wq.chargewait_buzzer == 3 && wq.chargewait_since == 1765000000);
    // An out-of-range threshold in the file falls back to the default.
    MemStream badcw("{zc:{cw_mv:100}}");
    NodePrefs c = defaults();
    CHECK(serverPrefsFromJson(c, badcw) && c.chargewait_mv == CHARGE_WAIT_DEFAULT_MV);
}

TEST(pjson_backlight, "UNIT-PJSON-016", "Backlight off preserves its timeout across reloads") {
	NodePrefs p = defaults();
	p.bl_timeout_ms = 5000;
	CHECK(setBacklightEnabled(p, true) == 5000);
	CHECK(setBacklightEnabled(p, false) == 0);
	CHECK(setBacklightEnabled(p, false) == 0);
	CHECK(p.bl_window_ms == 5000);

	MemStream companion, server;
	CHECK(companionPrefsToJson(p, companion));
	CHECK(serverPrefsToJson(p, server));
	NodePrefs client = defaults(), repeater = defaults();
	CHECK(companionPrefsFromJson(client, companion));
	CHECK(serverPrefsFromJson(repeater, server));
	CHECK(client.bl_timeout_ms == 0 && repeater.bl_timeout_ms == 0);
	CHECK(setBacklightEnabled(client, true) == 5000);
	CHECK(setBacklightEnabled(repeater, true) == 5000);

	NodePrefs w = defaults();
	w.bl_timeout_ms = 5000;
	CHECK(backlightWindowMs(w) == 5000);
	setBacklightEnabled(w, false);
	CHECK(backlightWindowMs(w) == 5000);
	w.bl_window_ms = 0;
	CHECK(backlightWindowMs(w) == 10000);

	MemStream missing_window("{zc:{bl_timeout:0,bl_window:0}}");
	CHECK(companionPrefsFromJson(client, missing_window));
	CHECK(setBacklightEnabled(client, true) == 10000);
}

TEST(pjson_fall_default, "UNIT-PJSON-017", "Fall detection defaults off, a saved fall_en is kept") {
	NodePrefs p = defaults();
	CHECK(p.fall_enabled == 0);

	MemStream missing("{zc:{}}");
	CHECK(companionPrefsFromJson(p, missing));
	CHECK(p.fall_enabled == 0);

	MemStream on("{zc:{fall_en:1}}");
	CHECK(companionPrefsFromJson(p, on));
	CHECK(p.fall_enabled == 1);

	p.fall_enabled = 7;
	sanitizeNodePrefs(&p);
	CHECK(p.fall_enabled == 0);
}

TEST(pjson_upstream_file, "UNIT-PJSON-003", "A companion prefs.json as upstream v1.17 writes it loads") {
    MemStream s("{name:\"Up\",lat:1.5,lon:2.5,radio:{freq:869.6180,bw:62.5000,sf:8,cr:5,cad:1,"
                "int_thr:0,rxgain:1,fem_rxgain:0,fem_txgain:0,tx:20,af:9.0000,rxdelay:0,"
                "f_txdelay:0.5000,d_txdelay:0.3000,agc_int:0,hash_mode:1,multi_ack:0},"
                "gps:{en:0,int:300,adv_loc:0},repeat:{disable:0},comp:{auto_max:3,defs_nm:\"\","
                "defs_key:\"000102030405060708090A0B0C0D0E0F\",pin:0,buzz_q:1,vibe_q:0,auto_add:0,"
                "man_add:0,tel_base:0,tel_loc:0,tel_env:0,tz_offset:2},custom:{},"
                "wifi:{ssid:\"x\",pwd:\"y\",enabled:1}}");
    NodePrefs q = defaults();
    CHECK(companionPrefsFromJson(q, s));
    CHECK(std::strcmp(q.node_name, "Up") == 0);
    CHECK(q.sf == 8 && q.tx_power_dbm == 20 && q.freq == 869.618f && q.bw == 62.5f);
    CHECK(q.client_repeat == 1);
    CHECK(q.autoadd_max_hops == 3 && q.buzzer_quiet == 1 && q.tz_offset == 2);
    CHECK(q.default_scope_key[15] == 0x0F);
    CHECK(std::strcmp(q.wifi_ssid, "x") == 0 && std::strcmp(q.wifi_pwd, "y") == 0);
    // Keys upstream added after v1.17 (gps.ffix, comp.ble_name) keep their defaults when absent.
    CHECK(q.gps_first_fix == -1 && q.ble_name[0] == 0);
    // No "zc" object: ZephCore's own fields keep their defaults.
    NodePrefs d = defaults();
    CHECK(q.cad_auto == d.cad_auto && q.probe_interval == d.probe_interval && q.wake_on_msg == d.wake_on_msg);
    CHECK(q.cad_ceiling == 15);
    CHECK(q.twin_guard == 1);
}

TEST(pjson_legacy_geo_wrap, "UNIT-PJSON-013",
     "A legacy uint32-wrapped geo point reads back signed and junk saturates") {
    // The pre-int32 firmware stored southern/western points wrapped; the
    // value must narrow to the same bits on every host width (strtol
    // saturates on 32-bit targets, so the reader takes 64-bit strides).
    MemStream s("{zc:{geo_lat_e7:475000000,geo_lon_e7:4102467296}}");
    NodePrefs q = defaults();
    CHECK(companionPrefsFromJson(q, s));
    CHECK(q.geo_lat_e7 == 475000000 && q.geo_lon_e7 == -192500000);
    // Overflow past uint32 saturates to the clamp — it must not truncate
    // into another plausible coordinate.
    MemStream s2("{zc:{geo_lat_e7:5000000000}}");
    NodePrefs q2 = defaults();
    CHECK(companionPrefsFromJson(q2, s2));
    CHECK(q2.geo_lat_e7 == 900000000);
}

TEST(pjson_parse_errors, "UNIT-PJSON-004", "A broken prefs.json leaves prefs untouched, an empty object changes nothing") {
    const char *broken[] = { "{name:\"x\"", "{radio:{sf:9}", "name:\"x\"}", "{na-me:1}" };
    for (const char *text : broken) {
        NodePrefs q = sample();
        MemStream s(text);
        if (companionPrefsFromJson(q, s)) throw std::runtime_error(std::string("accepted: ") + text);
        checkCompanion(q, sample());
    }
    NodePrefs q = sample();
    MemStream s("{}");
    CHECK(serverPrefsFromJson(q, s));
    checkServer(q, sample());
}

TEST(pjson_strings, "UNIT-PJSON-005", "Quotes, backslashes, newlines and UTF-8 in strings round trip") {
    NodePrefs p = sample();
    strcpy(p.node_name, "A \"q\" \\b \xF0\x9F\x93\xA1");
    strcpy(p.owner_info, "line1\nline2\r\"x\"");
    strcpy(p.wifi_pwd, "p\"w\\d");
    MemStream s;
    CHECK(serverPrefsToJson(p, s));
    NodePrefs q = defaults();
    CHECK(serverPrefsFromJson(q, s));
    CHECK(std::strcmp(q.node_name, p.node_name) == 0);
    CHECK(std::strcmp(q.owner_info, p.owner_info) == 0);
    MemStream c;
    CHECK(companionPrefsToJson(p, c));
    NodePrefs r = defaults();
    CHECK(companionPrefsFromJson(r, c));
    CHECK(std::strcmp(r.wifi_pwd, p.wifi_pwd) == 0);
}

TEST(pjson_radio_floats, "UNIT-PJSON-006", "Frequencies and bandwidths survive the 4-decimal float encoding exactly") {
    const float freqs[] = { 433.175f, 433.875f, 868.1f, 869.4125f, 869.525f, 869.618f, 902.125f,
                            915.0f, 916.575f, 918.25f, 923.2f, 2400.0f, 2450.12f };
    const float bws[] = { 7.8f, 10.4f, 15.6f, 20.8f, 31.25f, 41.7f, 62.5f, 125.0f, 250.0f, 500.0f };
    for (float f : freqs) {
        for (float bw : bws) {
            NodePrefs p = sample();
            p.freq = f; p.bw = bw;
            MemStream s;
            CHECK(companionPrefsToJson(p, s));
            NodePrefs q = defaults();
            CHECK(companionPrefsFromJson(q, s));
            if (q.freq != f || q.bw != bw)
                throw std::runtime_error("freq " + std::to_string(f) + " bw " + std::to_string(bw));
        }
    }
}

TEST(pjson_bad_radio, "UNIT-PJSON-007", "An implausible radio preset in prefs.json falls back to the defaults") {
    MemStream s("{name:\"Z\",radio:{freq:5000,sf:9,tx:14},gps:{int:900}}");
    NodePrefs q = defaults();
    CHECK(serverPrefsFromJson(q, s));
    CHECK(q.freq == mesh::LoRaConfig::FREQ_MHZ);
    CHECK(q.sf == mesh::LoRaConfig::SPREADING_FACTOR);
    CHECK(q.tx_power_dbm == mesh::LoRaConfig::TX_POWER_DBM);
    CHECK(std::strcmp(q.node_name, "Z") == 0);
    CHECK(q.gps_interval == 900);
}

TEST(pjson_server_gps_upgrade, "UNIT-PJSON-008", "Server gps.en: a file without zc.gps_set is upgraded to on once, then honoured") {
    // Written before slice 10, when servers ran the GPS whatever gps.en said.
    MemStream old_file("{name:\"R\",gps:{en:0,int:172800}}");
    NodePrefs q = defaults();
    CHECK(serverPrefsFromJson(q, old_file));
    CHECK(q.gps_enabled == 1 && q.gps_enabled_set == 1);

    // `gps off` after the upgrade: saved with the marker, so it holds.
    q.gps_enabled = 0;
    MemStream s;
    CHECK(serverPrefsToJson(q, s));
    NodePrefs r = defaults();
    r.gps_enabled = 1;
    CHECK(serverPrefsFromJson(r, s));
    CHECK(r.gps_enabled == 0 && r.gps_enabled_set == 1);

    // The companion has no such history: its gps.en is taken as written.
    MemStream comp("{name:\"C\",gps:{en:0}}");
    NodePrefs c = defaults();
    c.gps_enabled = 1;
    CHECK(companionPrefsFromJson(c, comp));
    CHECK(c.gps_enabled == 0);
}

TEST(pjson_tz_fraction, "UNIT-PJSON-009", "A quarter-hour timezone survives prefs.json; upstream's float tz_offset loads") {
    NodePrefs p = sample();
    p.tz_offset = 5.75f;
    MemStream s;
    CHECK(companionPrefsToJson(p, s));
    NodePrefs q = defaults();
    CHECK(companionPrefsFromJson(q, s));
    CHECK(q.tz_offset == 5.75f);
    p.tz_offset = -9.5f;
    MemStream t;
    CHECK(serverPrefsToJson(p, t));
    q = defaults();
    CHECK(serverPrefsFromJson(q, t));
    CHECK(q.tz_offset == -9.5f);
    // Upstream v1.18+ writes the float with four decimals.
    MemStream u("{comp:{tz_offset:5.5000}}");
    q = defaults();
    CHECK(companionPrefsFromJson(q, u));
    CHECK(q.tz_offset == 5.5f);
}

TEST(pjson_shadow_tz_migration, "UNIT-PJSON-010", "ShadoW minute timezones migrate once to float hours without losing custom prefs") {
    struct Legacy { const char *text; float hours; int minutes; };
    const Legacy files[] = {
        {"{comp:{tz_offset:0},zc:{tz_min:300,track_int:17,track_group:\"#walk\",fall_sens:4}}", 5.0f, 300},
        {"{comp:{tz_offset:5},zc:{tz_min:345}}", 5.75f, 345},
        {"{comp:{tz_offset:-3},zc:{tz_min:-210}}", -3.5f, -210},
        {"{comp:{tz_offset:5},zc:{tz_min:0}}", 0.0f, 0},
        {"{comp:{tz_offset:0}}", 0.0f, 0},
        {"{comp:{tz_offset:-9.5},zc:{tz_min:32767}}", -9.5f, -570},
    };
    for (const auto &file : files) {
        NodePrefs p = defaults();
        MemStream old(file.text);
        CHECK(companionPrefsFromJson(p, old));
        CHECK(p.tz_offset == file.hours);
        CHECK(p.ui_timezone_offset_minutes == file.minutes);
        MemStream saved;
        CHECK(companionPrefsToJson(p, saved));
        CHECK(saved.data.find("tz_min") == std::string::npos);
        NodePrefs q = defaults();
        CHECK(companionPrefsFromJson(q, saved));
        CHECK(q.tz_offset == file.hours);
        CHECK(q.ui_timezone_offset_minutes == file.minutes);
        CHECK(q.tracking_interval_minutes == p.tracking_interval_minutes);
        CHECK(std::strcmp(q.tracking_group_name, p.tracking_group_name) == 0);
        CHECK(q.fall_sensitivity == p.fall_sensitivity);
    }
    NodePrefs p = defaults();
    MemStream custom(files[0].text);
    CHECK(companionPrefsFromJson(p, custom));
    CHECK(p.tracking_interval_minutes == 17);
    CHECK(std::strcmp(p.tracking_group_name, "#walk") == 0);
    CHECK(p.fall_sensitivity == 4);
}

TEST(pjson_geo_radius_guard, "UNIT-PJSON-011", "geo.radius 0 on flash means unset and out-of-range clamps") {
    NodePrefs p = defaults();
    CHECK(p.geo_radius_m == 200);
    p.geo_radius_m = 0;
    sanitizeNodePrefs(&p);
    CHECK(p.geo_radius_m == 200);
    p.geo_radius_m = 10;
    sanitizeNodePrefs(&p);
    CHECK(p.geo_radius_m == 50);
    p.geo_radius_m = 60000;
    sanitizeNodePrefs(&p);
    CHECK(p.geo_radius_m == 50000);
}

TEST(pjson_interval_clamp, "UNIT-PJSON-014",
     "Interval clamps land on the documented minimum, not the default") {
    NodePrefs p = defaults();
    p.tracking_interval_minutes = 3;
    p.nav_telemetry_interval_min = 1;
    sanitizeNodePrefs(&p);
    CHECK(p.tracking_interval_minutes == 5);
    CHECK(p.nav_telemetry_interval_min == 5);
}

TEST(pjson_geo_defaults, "UNIT-PJSON-012", "initNodePrefs puts the Almaty default point in home slots and geo") {
    NodePrefs p = defaults();
    CHECK(p.home_lat[0] == 43.241117 && p.home_lon[0] == 76.927301);
    CHECK(p.geo_lat_e7 == 432411170 && p.geo_lon_e7 == 769273010);
    CHECK(p.geo_saved == 0 && p.geo_radius_m == 200 && p.geo_on == 0);
    CHECK(p.geo_last_in_utc == 0 && p.geo_last_out_utc == 0);
}

TEST(pjson_quick_reply, "UNIT-PJSON-015",
     "Quick-reply presets fill the slots and qr0..qr6 round trip in prefs.json") {
    NodePrefs p = defaults();
    static const char *presets[7] = {
        "✅ Да", "❌ Нет", "👍 Хорошо", "📥 Принял", "🚶 В пути",
        "📍 На месте", "👋 Привет",
    };
    for (int i = 0; i < 7; i++) {
        CHECK(std::strcmp(p.quick_reply[i], presets[i]) == 0);
    }
    /* A slot is 30 Cyrillic characters: 60 bytes of text and the NUL. */
    CHECK(sizeof(p.quick_reply[0]) == 61);
    char full[61];
    char *w = full;
    for (int i = 0; i < 30; i++) { memcpy(w, "ю", 2); w += 2; }
    *w = '\0';
    strcpy(p.quick_reply[0], full);
    /* An empty slot is legal and just shows nothing to send. */
    p.quick_reply[6][0] = '\0';
    MemStream s;
    CHECK(companionPrefsToJson(p, s));
    NodePrefs q = defaults();
    CHECK(companionPrefsFromJson(q, s));
    CHECK(std::strcmp(q.quick_reply[0], full) == 0);
    CHECK(std::strcmp(q.quick_reply[3], "📥 Принял") == 0);
    CHECK(q.quick_reply[6][0] == '\0');
    /* sanitizeNodePrefs NUL-terminates every slot it is handed. */
    memset(q.quick_reply[2], 'x', sizeof(q.quick_reply[2]));
    sanitizeNodePrefs(&q);
    CHECK(q.quick_reply[2][sizeof(q.quick_reply[2]) - 1] == '\0');
}

TEST(pjson_clock_timeout, "UNIT-PJSON-018", "clock.timeout defaults to off, survives prefs.json, is capped at 3600") {
	NodePrefs p = defaults();
	CHECK(p.clock_timeout_s == 0);

	p.clock_timeout_s = 45;
	MemStream companion, server;
	CHECK(companionPrefsToJson(p, companion));
	CHECK(serverPrefsToJson(p, server));
	NodePrefs client = defaults(), repeater = defaults();
	CHECK(companionPrefsFromJson(client, companion));
	CHECK(serverPrefsFromJson(repeater, server));
	CHECK(client.clock_timeout_s == 45 && repeater.clock_timeout_s == 45);

	MemStream missing("{zc:{}}");
	NodePrefs m = defaults();
	CHECK(companionPrefsFromJson(m, missing));
	CHECK(m.clock_timeout_s == 0);

	MemStream big("{zc:{clock_to:9999}}");
	NodePrefs b = defaults();
	CHECK(companionPrefsFromJson(b, big));
	CHECK(b.clock_timeout_s == 3600);
}

TEST(pjson_snooze, "UNIT-PJSON-034", "clock.snooze defaults to 5, survives prefs.json, out of 5..60 is the default") {
	NodePrefs p = defaults();
	CHECK(p.snooze_min == 5);

	p.snooze_min = 37;
	MemStream saved;
	CHECK(companionPrefsToJson(p, saved));
	NodePrefs back = defaults();
	CHECK(companionPrefsFromJson(back, saved));
	CHECK(back.snooze_min == 37);

	for (const char *json : {"{zc:{}}", "{zc:{snooze:4}}", "{zc:{snooze:61}}"}) {
		MemStream in(json);
		NodePrefs q = defaults();
		CHECK(companionPrefsFromJson(q, in));
		CHECK(q.snooze_min == 5);
	}
}

TEST(pjson_backlight_level, "UNIT-PJSON-019", "Backlight brightness and day/night window: defaults, prefs.json, range") {
	NodePrefs p = defaults();
	CHECK(p.bl_brightness == 100 && p.night_start_min == 1380 && p.night_end_min == 480);

	p.bl_brightness = 40; p.night_start_min = 1320; p.night_end_min = 450;
	MemStream companion, server;
	CHECK(companionPrefsToJson(p, companion));
	CHECK(serverPrefsToJson(p, server));
	NodePrefs client = defaults(), repeater = defaults();
	CHECK(companionPrefsFromJson(client, companion));
	CHECK(serverPrefsFromJson(repeater, server));
	CHECK(client.bl_brightness == 40 && client.night_start_min == 1320 && client.night_end_min == 450);
	CHECK(repeater.bl_brightness == 40 && repeater.night_start_min == 1320 && repeater.night_end_min == 450);

	MemStream bad("{zc:{bl_bright:0,night_start:2000,night_end:1440}}");
	NodePrefs b = defaults();
	CHECK(companionPrefsFromJson(b, bad));
	CHECK(b.bl_brightness == 100 && b.night_start_min == 1439 && b.night_end_min == 1439);
}

TEST(pjson_night_mode, "UNIT-PJSON-028", "Night mode and its brightness: defaults, prefs.json, range, CLOCK page steps") {
	NodePrefs p = defaults();
	CHECK(p.night_mode == 0 && p.bl_night == 10);

	p.night_mode = 1; p.bl_night = 7;
	MemStream companion, server;
	CHECK(companionPrefsToJson(p, companion));
	CHECK(serverPrefsToJson(p, server));
	NodePrefs client = defaults(), repeater = defaults();
	CHECK(companionPrefsFromJson(client, companion));
	CHECK(serverPrefsFromJson(repeater, server));
	CHECK(client.night_mode == 1 && client.bl_night == 7);
	CHECK(repeater.night_mode == 1 && repeater.bl_night == 7);

	MemStream bad("{zc:{night:5,bl_night:0}}");
	NodePrefs b = defaults();
	CHECK(companionPrefsFromJson(b, bad));
	CHECK(b.night_mode == 0 && b.bl_night == 10);

	// 5 -> 10 -> 20 -> 30 -> 50 -> 5; a level set by bl.night goes up a step.
	p.bl_night = 5;
	for (uint8_t level : { 10, 20, 30, 50, 5 }) {
		CHECK(stepNightLevel(p) == level && p.bl_night == level);
	}
	p.bl_night = 12;
	CHECK(stepNightLevel(p) == 20);
	p.bl_night = 100;
	CHECK(stepNightLevel(p) == 5);
}

TEST(pjson_alarm_name, "UNIT-PJSON-029", "Alarm names: empty by default, kept in prefs.json, terminated on load") {
	NodePrefs p = defaults();
	for (int i = 0; i < ALARM_COUNT; i++) {
		CHECK(p.alarm_name[i][0] == '\0');
	}

	strcpy(p.alarm_name[0], "Покормить кота");
	strcpy(p.alarm_name[4], "a \"b\"");
	MemStream out;
	CHECK(companionPrefsToJson(p, out));
	NodePrefs back = defaults();
	CHECK(companionPrefsFromJson(back, out));
	CHECK(strcmp(back.alarm_name[0], "Покормить кота") == 0);
	CHECK(strcmp(back.alarm_name[4], "a \"b\"") == 0);
	CHECK(back.alarm_name[1][0] == '\0');

	MemStream long_name("{zc:{alarm2_name:\"0123456789012345678901234567890123456789\"}}");
	NodePrefs l = defaults();
	CHECK(companionPrefsFromJson(l, long_name));
	CHECK(strlen(l.alarm_name[1]) == ALARM_NAME_SIZE - 1);
}

TEST(pjson_backlight_step, "UNIT-PJSON-020", "The PWM BACKLIGHT page steps off, 10, 20 ... 100 %, off") {
	NodePrefs p = defaults();
	p.bl_timeout_ms = 5000;
	p.bl_brightness = 100;

	CHECK(stepBacklightLevel(p) == 0 && p.bl_timeout_ms == 0);
	for (uint8_t level = 10; level <= 100; level += 10) {
		CHECK(stepBacklightLevel(p) == 5000 && p.bl_brightness == level);
	}
	CHECK(stepBacklightLevel(p) == 0 && p.bl_window_ms == 5000);

	// A level set by bl.brightness goes to the next step above it.
	CHECK(stepBacklightLevel(p) == 5000 && p.bl_brightness == 10);
	p.bl_brightness = 45;
	CHECK(stepBacklightLevel(p) == 5000 && p.bl_brightness == 50);
	p.bl_brightness = 1;
	CHECK(stepBacklightLevel(p) == 5000 && p.bl_brightness == 10);
}

TEST(pjson_backlight_window_step, "UNIT-PJSON-021", "Backlight Timeout steps 3, 5, 10, 15, 20, 30, 60 s and round") {
	NodePrefs p = defaults();
	p.bl_timeout_ms = 3000;

	static const uint32_t expect[] = { 5, 10, 15, 20, 30, 60, 3 };
	for (uint32_t s : expect) {
		CHECK(stepBacklightWindow(p) == s * 1000U);
		CHECK(p.bl_timeout_ms == s * 1000U && p.bl_window_ms == s * 1000U);
	}
	// Off: only the kept window moves, the backlight stays off.
	setBacklightEnabled(p, false);
	CHECK(stepBacklightWindow(p) == 5000U && p.bl_timeout_ms == 0 && p.bl_window_ms == 5000U);
	CHECK(setBacklightEnabled(p, true) == 5000U);
	// A window between steps goes to the next step above it.
	p.bl_timeout_ms = 25000;
	CHECK(stepBacklightWindow(p) == 30000U);
	p.bl_timeout_ms = 120000;
	CHECK(stepBacklightWindow(p) == 3000U);
}

TEST(pjson_backlight_timeout_step, "UNIT-PJSON-026", "The BACKLIGHT page without PWM steps off, 3, 5 ... 60 s, off") {
	NodePrefs p = defaults();
	setBacklightEnabled(p, false);

	static const uint32_t expect[] = { 3, 5, 10, 15, 20, 30, 60 };
	for (uint32_t s : expect) {
		CHECK(stepBacklightTimeout(p) == s * 1000U);
		CHECK(p.bl_timeout_ms == s * 1000U && p.bl_window_ms == s * 1000U);
	}
	// Past the last preset: off, the 60 s window kept for "bl on".
	CHECK(stepBacklightTimeout(p) == 0 && p.bl_timeout_ms == 0 && p.bl_window_ms == 60000U);
	CHECK(stepBacklightTimeout(p) == 3000U);
	// A window set by "bl.timeout" between presets goes to the next one above.
	p.bl_timeout_ms = 25000;
	CHECK(stepBacklightTimeout(p) == 30000U);
	p.bl_timeout_ms = 120000;
	CHECK(stepBacklightTimeout(p) == 0 && p.bl_timeout_ms == 0);
}

TEST(pjson_clock_face_step, "UNIT-PJSON-025", "Watchface Timeout steps off, 5, 10, 15, 20, 30, 45, 60, 120, 300 s and round") {
	NodePrefs p = defaults();
	p.clock_timeout_s = 5;

	static const uint16_t expect[] = { 10, 15, 20, 30, 45, 60, 120, 300, 0, 5 };
	for (uint16_t s : expect) {
		CHECK(stepClockFaceTimeout(p) == s && p.clock_timeout_s == s);
	}
	p.clock_timeout_s = 0;		// off
	CHECK(stepClockFaceTimeout(p) == 5);
	p.clock_timeout_s = 25;		// between steps
	CHECK(stepClockFaceTimeout(p) == 30);
	p.clock_timeout_s = 3600;
	CHECK(stepClockFaceTimeout(p) == 0);
}

TEST(pjson_charge_light, "UNIT-PJSON-022", "clock.charge: default fade, prefs.json, out of range back to fade") {
	NodePrefs p = defaults();
	CHECK(p.charge_light == CHARGE_LIGHT_FADE);

	p.charge_light = CHARGE_LIGHT_OFF;
	MemStream companion, server;
	CHECK(companionPrefsToJson(p, companion));
	CHECK(serverPrefsToJson(p, server));
	NodePrefs client = defaults(), repeater = defaults();
	CHECK(companionPrefsFromJson(client, companion));
	CHECK(serverPrefsFromJson(repeater, server));
	CHECK(client.charge_light == CHARGE_LIGHT_OFF && repeater.charge_light == CHARGE_LIGHT_OFF);

	MemStream bad("{zc:{chg_light:7}}");
	NodePrefs b = defaults();
	CHECK(companionPrefsFromJson(b, bad));
	CHECK(b.charge_light == CHARGE_LIGHT_FADE);
}

TEST(pjson_clock_format, "UNIT-PJSON-023", "clock.format: default 24-hour, prefs.json, a bad byte back to 24") {
	NodePrefs p = defaults();
	CHECK(p.clock_12h == 0);

	p.clock_12h = 1;
	MemStream companion, server;
	CHECK(companionPrefsToJson(p, companion));
	CHECK(serverPrefsToJson(p, server));
	NodePrefs client = defaults(), repeater = defaults();
	CHECK(companionPrefsFromJson(client, companion));
	CHECK(serverPrefsFromJson(repeater, server));
	CHECK(client.clock_12h == 1 && repeater.clock_12h == 1);

	MemStream bad("{zc:{clock_12h:5}}");
	NodePrefs b = defaults();
	CHECK(companionPrefsFromJson(b, bad));
	CHECK(b.clock_12h == 0);
}

TEST(pjson_date_format, "UNIT-PJSON-024", "date.format: default DD.MM.YYYY, prefs.json, a bad byte back to it") {
	NodePrefs p = defaults();
	CHECK(p.date_iso == 0);

	p.date_iso = 1;
	MemStream companion, server;
	CHECK(companionPrefsToJson(p, companion));
	CHECK(serverPrefsToJson(p, server));
	NodePrefs client = defaults(), repeater = defaults();
	CHECK(companionPrefsFromJson(client, companion));
	CHECK(serverPrefsFromJson(repeater, server));
	CHECK(client.date_iso == 1 && repeater.date_iso == 1);

	MemStream bad("{zc:{date_iso:3}}");
	NodePrefs b = defaults();
	CHECK(companionPrefsFromJson(b, bad));
	CHECK(b.date_iso == 0);
}

TEST(pjson_sos_alerts_groups, "UNIT-PJSON-027", "sos and alerts groups: defaults #sos / #zephcore, prefs.json, a bad name back to the default") {
	NodePrefs p = defaults();
	CHECK(std::strcmp(p.sos_group_name, "#sos") == 0 && p.sos_private == 0);
	CHECK(std::strcmp(p.alerts_group_name, "#zephcore") == 0 && p.alerts_private == 0);
	CHECK(p.group_announce == 0);

	std::strcpy(p.sos_group_name, "family");
	p.sos_private = 1;
	std::strcpy(p.sos_group_key_hex, "00112233445566778899aabbccddeeff");
	std::strcpy(p.alerts_group_name, "#base");
	p.group_announce = GROUP_ANNOUNCE_SOS | GROUP_ANNOUNCE_TRACKING;
	MemStream out;
	CHECK(companionPrefsToJson(p, out));
	NodePrefs q = defaults();
	CHECK(companionPrefsFromJson(q, out));
	CHECK(std::strcmp(q.sos_group_name, "family") == 0 && q.sos_private == 1);
	CHECK(std::strcmp(q.sos_group_key_hex, "00112233445566778899aabbccddeeff") == 0);
	CHECK(std::strcmp(q.alerts_group_name, "#base") == 0 && q.alerts_private == 0);
	CHECK(q.group_announce == (GROUP_ANNOUNCE_SOS | GROUP_ANNOUNCE_TRACKING));

	MemStream bad("{zc:{sos_group:\"#\",sos_priv:1,alr_group:\"\",alr_priv:5,grp_ann:255}}");
	NodePrefs b = defaults();
	CHECK(companionPrefsFromJson(b, bad));
	CHECK(std::strcmp(b.sos_group_name, "#sos") == 0 && b.sos_private == 0);
	CHECK(std::strcmp(b.alerts_group_name, "#zephcore") == 0 && b.alerts_private == 0);
	CHECK(b.group_announce == GROUP_ANNOUNCE_ALL);
}

TEST(pjson_chime, "UNIT-PJSON-030", "chime: off by default, kept in prefs.json, a bad byte back to off") {
	NodePrefs p = defaults();
	CHECK(p.chime == 0);

	p.chime = 1;
	MemStream out;
	CHECK(companionPrefsToJson(p, out));
	NodePrefs back = defaults();
	CHECK(companionPrefsFromJson(back, out));
	CHECK(back.chime == 1);

	MemStream bad("{zc:{chime:7}}");
	NodePrefs b = defaults();
	CHECK(companionPrefsFromJson(b, bad));
	CHECK(b.chime == 0);
}

TEST(pjson_vibro, "UNIT-PJSON-VIBRO-001", "vibro: weak by default, kept in prefs.json, a bad byte back to weak") {
	NodePrefs p = defaults();
	CHECK(p.vibro == 1);

	p.vibro = 2;
	MemStream out;
	CHECK(companionPrefsToJson(p, out));
	NodePrefs back = defaults();
	CHECK(companionPrefsFromJson(back, out));
	CHECK(back.vibro == 2);

	for (const char *json : {"{zc:{vibro:0}}", "{zc:{vibro:4}}"}) {
		MemStream bad(json);
		NodePrefs b = defaults();
		CHECK(companionPrefsFromJson(b, bad));
		CHECK(b.vibro == 1);
	}
}

TEST(pjson_steps, "UNIT-PJSON-031", "steps: off by default, kept in prefs.json, a bad byte back to off") {
	NodePrefs p = defaults();
	CHECK(p.steps == 0);

	p.steps = 1;
	MemStream out;
	CHECK(companionPrefsToJson(p, out));
	NodePrefs back = defaults();
	CHECK(companionPrefsFromJson(back, out));
	CHECK(back.steps == 1);

	MemStream bad("{zc:{steps:7}}");
	NodePrefs b = defaults();
	CHECK(companionPrefsFromJson(b, bad));
	CHECK(b.steps == 0);
}

TEST(pjson_sun, "UNIT-PJSON-032", "sunset: on by default and in an old prefs.json, kept off, a bad byte back to on") {
	NodePrefs p = defaults();
	CHECK(p.sun_notice == 1);

	MemStream old("{zc:{steps:1}}");
	NodePrefs o = defaults();
	CHECK(companionPrefsFromJson(o, old));
	CHECK(o.sun_notice == 1);

	p.sun_notice = 0;
	MemStream out;
	CHECK(companionPrefsToJson(p, out));
	NodePrefs back = defaults();
	CHECK(companionPrefsFromJson(back, out));
	CHECK(back.sun_notice == 0);

	MemStream bad("{zc:{sunset:7}}");
	NodePrefs b = defaults();
	CHECK(companionPrefsFromJson(b, bad));
	CHECK(b.sun_notice == 1);
}

TEST(pjson_voice, "UNIT-PJSON-033", "voice: on by default and in an old prefs.json, kept off, a bad byte back to on") {
	NodePrefs p = defaults();
	CHECK(p.voice == 1);

	MemStream old("{zc:{sunset:1}}");
	NodePrefs o = defaults();
	CHECK(companionPrefsFromJson(o, old));
	CHECK(o.voice == 1);

	p.voice = 0;
	MemStream out;
	CHECK(companionPrefsToJson(p, out));
	NodePrefs back = defaults();
	CHECK(companionPrefsFromJson(back, out));
	CHECK(back.voice == 0);

	MemStream bad("{zc:{voice:7}}");
	NodePrefs b = defaults();
	CHECK(companionPrefsFromJson(b, bad));
	CHECK(b.voice == 1);
}
