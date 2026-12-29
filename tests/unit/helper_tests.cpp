#include "test.h"
#include <TxtDataHelpers.h>
#include <ReplyEchoGuard.h>
#include <battery_curve.h>
#include <cli_short_setting.h>
#include <rgb_wheel.h>
#include <MeshcoreJson.h>
#include <mesh/MeshCore.h>
#include <algorithm>
#include <cstring>

#define CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE 1
#define CONFIG_LOG 1
#define CONFIG_POWEROFF 1
#define CONFIG_ZEPHCORE_CLI_DFU 1
#define CONFIG_ZEPHCORE_CLI_PWRMGT 1
#define CONFIG_ZEPHCORE_REPEATER_UPLINK 1
#define CONFIG_MQTT_LIB 1
#define CONFIG_ZEPHCORE_RADIO_LR2021 1
#define CONFIG_ZEPHCORE_UI_DISPLAY 1
#define CONFIG_ZEPHCORE_UI_BUZZER 1
#define CONFIG_ZEPHCORE_ROLE_COMPANION 1
#define MC_DISPLAY_HAS_BACKLIGHT 1
#define CONFIG_ZEPHCORE_WIFI_OTA 1
#define CONFIG_ZEPHCORE_MEM_STATS 1
#define CONFIG_ZEPHCORE_POWER_DIAG 1
#define CONFIG_ZEPHCORE_LOOP_WAKE_STATS 1
#define CONFIG_ZEPHCORE_COMPANION_WIFI 1
#define ZEPHCORE_FALL_DETECTOR 1
/* Host stand-in for the DT GNSS capability check used by the nav group. */
#define DT_HAS_COMPAT_STATUS_OKAY(x) 1
#include <CompanionCLIHelp.h>
#include <CompanionCLIAudio.h>
#include <CompanionSOSPolicy.h>
#include <GpsSwitchPolicy.h>
#include <GpsLease.h>
#include <SendFeedbackIndex.h>
#include <TrackingMessage.h>
#include <JoinToken.h>
#include <AlertGroup.h>
#include <RoomPosts.h>
#include <GeoFence.h>
#include <RepeaterCLIHelp.h>
#undef CONFIG_ZEPHCORE_ROLE_REPEATER_BRIDGE
#undef CONFIG_LOG
#undef CONFIG_POWEROFF
#undef CONFIG_ZEPHCORE_CLI_DFU
#undef CONFIG_ZEPHCORE_CLI_PWRMGT
#undef CONFIG_ZEPHCORE_REPEATER_UPLINK
#undef CONFIG_MQTT_LIB
#undef CONFIG_ZEPHCORE_RADIO_LR2021
#undef CONFIG_ZEPHCORE_UI_DISPLAY
#undef CONFIG_ZEPHCORE_UI_BUZZER
#undef CONFIG_ZEPHCORE_ROLE_COMPANION
#undef MC_DISPLAY_HAS_BACKLIGHT
#undef CONFIG_ZEPHCORE_WIFI_OTA
#undef CONFIG_ZEPHCORE_MEM_STATS
#undef CONFIG_ZEPHCORE_POWER_DIAG
#undef CONFIG_ZEPHCORE_LOOP_WAKE_STATS
#undef CONFIG_ZEPHCORE_COMPANION_WIFI
#undef ZEPHCORE_FALL_DETECTOR

TEST(string_capacity, "UNIT-STRING-001", "String copies terminate and respect zero exact and short capacities") {
    for (size_t size = 0; size <= 10; ++size) {
        std::vector<char> out(size + 2, '#');
        StrHelper::strncpy(out.data() + 1, "abcd", size);
        CHECK(out.front() == '#' && out.back() == '#');
        if (size) CHECK(std::string(out.data() + 1) == std::string("abcd").substr(0, size - 1));
        std::fill(out.begin(), out.end(), '#');
        StrHelper::strzcpy(out.data() + 1, "abcd", size);
        CHECK(out.front() == '#' && out.back() == '#');
        if (size) {
            auto copied = std::min(size_t(4), size - 1);
            CHECK(std::string(out.data() + 1) == std::string("abcd").substr(0, copied));
            for (size_t i = copied; i < size; ++i) CHECK(out[i + 1] == 0);
        }
    }
}
TEST(string_normalization, "UNIT-STRING-002", "Decimal trimming and blank classification") {
    const char *input[] = {"250.000", "62.500", "0.0010", "-10.000", "1000", "", "1.25"};
    const char *expected[] = {"250", "62.5", "0.001", "-10", "1000", "", "1.25"};
    for (unsigned i = 0; i < 7; ++i) {
        char buffer[32]; std::strcpy(buffer, input[i]); StrHelper::stripTrailingZeros(buffer);
        CHECK(std::strcmp(buffer, expected[i]) == 0);
    }
    CHECK(StrHelper::isBlank(nullptr) && StrHelper::isBlank("") && StrHelper::isBlank(" \t\r\n"));
    CHECK(!StrHelper::isBlank(" a ") && !StrHelper::isBlank("0"));
}
TEST(text_then_padding, "UNIT-STRING-003", "A received text is printable characters followed only by zero padding") {
    auto ok = [](std::vector<uint8_t> bytes, size_t pad = 0) {
        bytes.insert(bytes.end(), pad, 0);
        return StrHelper::isTextThenPadding(bytes.data(), bytes.size());
    };
    auto text = [](const char *s) { return std::vector<uint8_t>(s, s + std::strlen(s)); };
    CHECK(ok(text("get name"), 3));
    CHECK(ok(text("exactly-11!")));                       // fills the block: no terminator, no padding
    CHECK(ok(text("set name K\xC3\xA9kes \xF0\x9F\x93\xA1"), 5));   // UTF-8
    CHECK(ok(text("two\nlines\r\n\tindented"), 2));
    CHECK(ok({}, 11) && ok({}));                           // empty text
    CHECK(!ok(text("get name\x01"), 2));                   // control character inside the text
    CHECK(!ok(text("get name\x1B[0m"), 2));
    CHECK(!ok(text("get name\xFF"), 2));
    std::vector<uint8_t> tail = text("get name");          // bytes after the terminator
    tail.insert(tail.end(), {0, 0x01, 0x11, 0x22});
    CHECK(!ok(tail, 4));
    tail = text("get name");
    tail.insert(tail.end(), {0, 0, 0, 0xFF});
    CHECK(!ok(tail));
    CHECK(!ok({0, 0x01}, 9));                              // empty text, then data
    // A plain text may carry its attempt number (4 and up) right after the terminator.
    auto plain = [](std::vector<uint8_t> bytes, size_t pad = 0) {
        bytes.insert(bytes.end(), pad, 0);
        return StrHelper::isTextThenPadding(bytes.data(), bytes.size(), true);
    };
    std::vector<uint8_t> retry = text("hello");
    retry.insert(retry.end(), {0, 4});
    CHECK(plain(retry, 9) && plain(retry) && !ok(retry, 9));
    retry.back() = 254;
    CHECK(plain(retry, 9));
    for (uint8_t bad : {uint8_t(1), uint8_t(3), uint8_t(0xFF)}) {   // not attempt numbers
        retry.back() = bad;
        CHECK(!plain(retry, 9));
    }
    retry.back() = 7;
    retry.push_back(0x55);                                 // anything after the attempt number
    CHECK(!plain(retry, 8));
    CHECK(plain(text("hello"), 11) && !plain(text("hello\x01"), 2));
    // The padding hint of zcpfs builds: NUL, attempt number or zero, 0x5A, then zeros.
    std::vector<uint8_t> hint = text("hello");
    hint.insert(hint.end(), {0, 0, 0x5A});
    CHECK(plain(hint) && plain(hint, 8) && !ok(hint, 8));
    hint[hint.size() - 2] = 9;                             // a late retry with the hint
    CHECK(plain(hint, 8));
    for (uint8_t bad : {uint8_t(1), uint8_t(3), uint8_t(0xFF)}) {
        hint[hint.size() - 2] = bad;
        CHECK(!plain(hint, 8));
    }
    hint[hint.size() - 2] = 0;
    hint.push_back(0x01);                                  // anything after the hint
    CHECK(!plain(hint, 7));
    std::vector<uint8_t> not_hint = text("hello");
    not_hint.insert(not_hint.end(), {0, 0, 0x5B});
    CHECK(!plain(not_hint, 8));
    not_hint = text("hello");
    not_hint.insert(not_hint.end(), {0, 0x5A});            // the hint byte where the attempt number goes: an attempt number
    CHECK(plain(not_hint, 8));
}
TEST(login_password_field, "UNIT-STRING-004", "A path return whose path reaches the password field is not a login") {
    // A login is [timestamp 4][password] (repeater) or [timestamp 4][sync_since 4][password] (room),
    // zero padded to the AES block. Genuine ones pass.
    auto login = [](std::vector<uint8_t> head, const char *pw) {
        std::vector<uint8_t> pt = head;
        pt.insert(pt.end(), pw, pw + std::strlen(pw));
        pt.resize((pt.size() + 15) / 16 * 16, 0);
        return pt;
    };
    for (const char *pw : {"", "password", "fifteen-chars!!"}) {
        auto rep = login({1, 2, 3, 0x6A}, pw);
        auto room = login({1, 2, 3, 0x6A, 9, 9, 9, 9}, pw);
        CHECK(StrHelper::isTextThenPadding(&rep[4], rep.size() - 4));
        CHECK(StrHelper::isTextThenPadding(&room[8], room.size() - 8));
    }
    // A path return is [path_len][path][extra_type][extra]. Whatever the attacker writes into the
    // echoed path, the non-zero extra_type lands in or after the password field and fails it.
    for (size_t offset : {size_t(4), size_t(8)}) {
        for (size_t n = offset - 1; n <= 63; ++n) {
            for (uint8_t extra_type : {uint8_t(0x01), uint8_t(0x03), uint8_t(0xFF)}) {
                for (size_t nul = offset; nul <= 1 + n; ++nul) {   // where the attacker ends the password
                    std::vector<uint8_t> pt(1 + n, 'a');
                    pt[0] = uint8_t(n);
                    for (size_t i = nul; i < pt.size(); ++i) pt[i] = 0;
                    pt.push_back(extra_type);
                    pt.insert(pt.end(), 4, 0);                     // extra: worst case all zero
                    pt.resize((pt.size() + 15) / 16 * 16, 0);
                    CHECK(!StrHelper::isTextThenPadding(&pt[offset], pt.size() - offset));
                }
            }
        }
    }
    // A shorter path is not caught here: with a 4-byte extra (a reciprocal path, an ACK) the
    // plaintext ends before the room's password field, which then reads as a blank password.
    // The room's blank re-login therefore must not move last_timestamp (LLD 07 section 28).
    for (size_t n = 0; n <= 2; ++n) {
        std::vector<uint8_t> pt(1 + n, 0xEE);
        pt[0] = uint8_t(n);
        pt.push_back(0xFF);
        pt.insert(pt.end(), 4, 0xA5);
        pt.resize(16, 0);
        CHECK(StrHelper::isTextThenPadding(&pt[8], pt.size() - 8));
    }
}
TEST(keep_alive_padding, "UNIT-STRING-005", "A room keep-alive is 9 bytes, then zero padding") {
    // Genuine: [timestamp 4][0x02][sync_since 4], zero padded to the AES block.
    std::vector<uint8_t> ka = {1, 2, 3, 0x6A, 0x02, 9, 9, 9, 9};
    ka.resize(16, 0);
    CHECK(StrHelper::isZeroPadding(&ka[9], ka.size() - 9));
    CHECK(StrHelper::isZeroPadding(ka.data(), 0));
    // A path return read as a keep-alive: once the path reaches byte 4 (the request type) the
    // extra_type, or the extra after it, lands at byte 9 or later.
    for (size_t n = 8; n <= 63; ++n) {
        for (uint8_t extra_type : {uint8_t(0x01), uint8_t(0x03), uint8_t(0xFF)}) {
            std::vector<uint8_t> pt(1 + n, 0);
            pt[0] = uint8_t(n);
            pt[4] = 0x02;
            pt.push_back(extra_type);
            pt.insert(pt.end(), 4, 0);                         // extra: worst case all zero
            pt.resize((pt.size() + 15) / 16 * 16, 0);
            CHECK(!StrHelper::isZeroPadding(&pt[9], pt.size() - 9));
        }
    }
    for (size_t n = 4; n <= 7; ++n) {                          // shorter: the extra's bytes land there
        std::vector<uint8_t> pt(1 + n, 0);
        pt[0] = uint8_t(n);
        pt[4] = 0x02;
        pt.push_back(0xFF);
        pt.insert(pt.end(), 4, 0xA5);
        pt.resize(16, 0);
        CHECK(!StrHelper::isZeroPadding(&pt[9], pt.size() - 9));
    }
}
TEST(reply_echo_guard, "UNIT-STRING-006", "A server's own CLI reply is recognised when it comes back") {
    ReplyEchoGuard guard;
    auto reply = [](uint32_t ts, const char *text) {
        std::vector<uint8_t> pt(5);
        std::memcpy(pt.data(), &ts, 4);
        pt[4] = 1 << 2;                                        // TXT_TYPE_CLI_DATA
        pt.insert(pt.end(), text, text + std::strlen(text));
        return pt;
    };
    auto first = reply(1000, "password now: hunter2");
    CHECK(!guard.matches(first.data(), first.size()));         // nothing sent yet
    guard.note(first.data(), first.size());
    CHECK(guard.matches(first.data(), first.size()));
    auto other_time = reply(1001, "password now: hunter2");    // the admin typing the same text
    auto other_text = reply(1000, "password now: hunter3");
    CHECK(!guard.matches(other_time.data(), other_time.size()));
    CHECK(!guard.matches(other_text.data(), other_text.size()));
    for (uint32_t i = 0; i < ReplyEchoGuard::SLOTS - 1; ++i) { // still held with the table full
        auto r = reply(2000 + i, "OK");
        guard.note(r.data(), r.size());
    }
    CHECK(guard.matches(first.data(), first.size()));
    auto last = reply(3000, "OK");
    guard.note(last.data(), last.size());                      // the oldest is replaced
    CHECK(!guard.matches(first.data(), first.size()) && guard.matches(last.data(), last.size()));
}
TEST(rtc_unique, "UNIT-RTC-001", "Unique timestamps survive repeated and backward wall time") {
    struct RTC : mesh::RTCClock {
        uint32_t now = 100;
        uint32_t getCurrentTime() override { return now; }
        void setCurrentTime(uint32_t value) override { now = value; }
    } rtc;
    CHECK(rtc.getCurrentTimeUnique() == 100); CHECK(rtc.getCurrentTimeUnique() == 101);
    rtc.now = 50; CHECK(rtc.getCurrentTimeUnique() == 102);
    rtc.now = 200; CHECK(rtc.getCurrentTimeUnique() == 200);
}
TEST(repeater_remote_help, "UNIT-CLI-001", "Repeater remote help is categorized and packet bounded") {
    const char *commands[] = {
        "help", "?", "help id", "help rf", "help rf.adv", "help cad",
        "help mesh", "help flood", "help find", "help region", "help access", "help gps",
		"help ui", "help power", "help bat", "help alerts", "help sensor", "help stat",
		"help log", "help sys", "help bridge", "help bridge.cfg", "help uplink"
    };
    for (const char *command : commands) {
        const char *reply = repeater_remote_cli_help(command);
        CHECK(reply != nullptr);
        CHECK(std::strlen(reply) < 158);
    }
    CHECK(repeater_remote_cli_help("help unknown") == nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help"), "| bridge | bridge.cfg |") != nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help bridge"), "get bridge.mac") != nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help bridge"), "set bridge.key") == nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help bridge"), "bridge [on|off|ping|unpair|bonds]\n") ==
	      repeater_remote_cli_help("help bridge"));
	CHECK(std::strcmp(repeater_remote_cli_help("help bridge.cfg"),
	                  "set bridge.key <32-hex>\nget/set bridge.peer\n"
	                  "get/set bridge.priority\nget/set bridge.type") == 0);
	CHECK(std::strstr(repeater_remote_cli_help("help bridge", false), "bridge unpair") == nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help bridge", false), "bridge logs") == nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help bridge", false), "bridge bonds") == nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help bridge", false), "bridge [on|off|ping]\n") != nullptr);
    CHECK(std::strstr(repeater_remote_cli_help("help"), "uplink") != nullptr);
	const char *groups_help = repeater_remote_cli_help("help");
	CHECK(std::strstr(groups_help, "id") < std::strstr(groups_help, "access"));
	CHECK(std::strstr(groups_help, "id | access | alerts | rf | ") == groups_help);
	CHECK(std::strstr(groups_help, "\nhelp <grp>") != nullptr);
	CHECK(std::strstr(groups_help, "access") < std::strstr(groups_help, "rf"));
	CHECK(std::strstr(groups_help, "rf") < std::strstr(groups_help, "region"));
	CHECK(std::strstr(groups_help, "region") < std::strstr(groups_help, "cad"));
	CHECK(std::strstr(groups_help, "bridge") < std::strstr(groups_help, "stat"));
	CHECK(std::strstr(groups_help, "uplink") < std::strstr(groups_help, "stat"));
	CHECK(std::strstr(groups_help, "stat") < std::strstr(groups_help, "log"));
	CHECK(std::strstr(groups_help, "log") < std::strstr(groups_help, "sys"));
    CHECK(std::strstr(repeater_remote_cli_help("help id"), "get prv.key") == nullptr);
	CHECK(std::strstr(groups_help, "| mesh | flood | ui | find | gps | power |") != nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help sys"), "\nget role\n") != nullptr);
	const char *id_help = repeater_remote_cli_help("help id");
	CHECK(std::strstr(id_help, "get role") == nullptr);
	CHECK(std::strstr(id_help, "password") == nullptr);
	CHECK(std::strstr(id_help, "get public.key") < std::strstr(id_help, "set prv.key"));
	const char *access_help = repeater_remote_cli_help("help access");
	CHECK(std::strstr(access_help, "password <value>") != nullptr);
	CHECK(std::strstr(access_help, "get/set guest.password") != nullptr);
	CHECK(std::strstr(access_help, "setperm") != nullptr);
	CHECK(std::strcmp(repeater_remote_cli_help("help ui"),
	                  "display.rotate [on|off]\ninput.rotate [on|off]\nleds [on|off]\n"
	                  "get/set leds.brightness\nget/set leds.hb\nget/set leds.radio\n"
	                  "get/set tz.offset\nhelp light") == 0);
	CHECK(std::strcmp(repeater_remote_cli_help("help light"), "get/set bl.timeout (s)") == 0);
	const char *gps_help = repeater_remote_cli_help("help gps");
	CHECK(std::strstr(gps_help, "gps [on|off|once|sync|fix|period|firstfix|setloc|advert]\n") ==
	      gps_help);
	CHECK(std::strstr(gps_help, "\nget gps\n") == nullptr);
	CHECK(std::strcmp(repeater_remote_cli_help("help log"), "log start\nlog stop") == 0);
    CHECK(std::strstr(repeater_remote_cli_help("help rf"), "set freq") == nullptr);
    CHECK(std::strstr(repeater_remote_cli_help("help rf"), "tempradio") != nullptr);
	const char *rf_help = repeater_remote_cli_help("help rf");
	CHECK(std::strstr(rf_help, "get freq\nget freqerr\nget/set af\nget/set dutycycle\n"
				   "get/set path.hash.mode\nget/set radio\nget/set tx\n") == rf_help);
	CHECK(std::strstr(rf_help, "get/set:") == nullptr);
	CHECK(std::strstr(rf_help, "\nhelp rf.adv") != nullptr);
	CHECK(std::strcmp(repeater_remote_cli_help("help rf.adv"),
	                  "get/set extra.sf\nget/set int.thresh\nget/set radio.fem.rxgain\n"
	                  "get/set radio.rxgain\nget/set rxduty") == 0);
	const char *cad_help = repeater_remote_cli_help("help cad");
	CHECK(std::strcmp(cad_help,
	                  "get cad\nget cad.stats\nget txdelay\nset cad.reset\n"
	                  "get/set cad.auto\nget/set cad.busycap\nget/set cad.ceiling (5-59 s)\n"
	                  "get/set cad.offset\nget/set probe.interval") == 0);
	CHECK(std::strstr(repeater_remote_cli_help("help stat"), "clear stats\nget lbt.stats") != nullptr);
	CHECK(repeater_remote_cli_help("help lbt") == nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help mesh"), "advert[.zerohop]\nmeshtimesync [on|off]\n") ==
	      repeater_remote_cli_help("help mesh"));
	CHECK(std::strcmp(repeater_remote_cli_help("help flood"),
	                  "get/set flood.advert.interval\nget/set flood.max\n"
	                  "get/set flood.max.advert\nget/set flood.max.unscoped") == 0);
	CHECK(std::strstr(repeater_remote_cli_help("help find"), "discover.neighbors\n") ==
	      repeater_remote_cli_help("help find"));
	CHECK(std::strstr(repeater_remote_cli_help("help uplink"),
	                  "get uplink.status\nget/set uplink.enable\nset uplink.wifi.psk\n") ==
	      repeater_remote_cli_help("help uplink"));
    CHECK(repeater_remote_cli_help("help radio") == nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help id"), "guest.password") == nullptr);
    CHECK(std::strstr(repeater_remote_cli_help("help mesh"), "flood.") == nullptr);
    CHECK(std::strstr(repeater_remote_cli_help("help mesh"), "backoff.multiplier") == nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help mesh"), "get/set twin.guard") != nullptr);
    CHECK(std::strstr(repeater_remote_cli_help("help find"), "discover.neighbors") != nullptr);
    CHECK(std::strstr(repeater_remote_cli_help("help find"), "flood.") == nullptr);
    CHECK(repeater_remote_cli_help("help mesh.2") == nullptr);
    CHECK(std::strstr(repeater_remote_cli_help("help access"), "setperm") != nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help sys"), "start ota") != nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help"), "| bat |") != nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help"), "batt") == nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help power"), "bat.alert.threshold") == nullptr);
	CHECK(std::strcmp(repeater_remote_cli_help("help bat"),
	                  "bat\nchargewait [on|off]\nautoshutdown [on|off]\nget/set adc.multiplier\n"
	                  "get/set autoshutdown.threshold\nget/set chargewait.threshold") == 0);
	CHECK(std::strcmp(repeater_remote_cli_help("help alerts"),
	                  "bat.alert [on|off]\nbat.stats [on|off]\nshutdown.alert [on|off]\n"
	                  "get/set alerts.group\nget/set bat.alert.interval\nget/set bat.alert.threshold") == 0);
	CHECK(std::strcmp(repeater_remote_cli_help("help access"),
	                  "alerts join [<token>|y]\npassword <value>\nsetperm <permissions> <pubkey>\n"
	                  "get/set alerts.group.key\nget/set alerts.private\nget/set guest.password") == 0);
	CHECK(std::strstr(repeater_remote_cli_help("help power"), "chargewait") == nullptr);
	CHECK(repeater_remote_cli_help("help batt") == nullptr);
	CHECK(repeater_remote_cli_help("help battery") == nullptr);
	CHECK(repeater_remote_cli_help("help power.2") == nullptr);
    CHECK(std::strstr(repeater_remote_cli_help("help sys"), "\nshutdown") != nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help sys"), "shutdown y") == nullptr);
	CHECK(std::strstr(repeater_remote_cli_help("help sys"), "clkreboot") == nullptr);
}
TEST(companion_cli_help, "UNIT-CLI-002", "Companion app and remote help are categorized and frame bounded") {
    const char *app_commands[] = {
        "help", "?", "help id", "help rf", "help cad", "help mesh", "help gps",
        "help wifi", "help nav", "help geo", "help sos", "help alerts", "help extra", "help ui",
        "help light", "help power", "help stat", "help sys"
    };
    for (const char *command : app_commands) {
        const char *reply = companion_app_cli_help(command);
        CHECK(reply != nullptr);
        CHECK(std::strlen(reply) <= 172);
    }
	for (const char *command : app_commands) {
		const char *reply = companion_remote_cli_help(
			std::strcmp(command, "help mesh") == 0 ? "help advert" : command);
		CHECK(reply != nullptr);
		CHECK(std::strlen(reply) < 158);
	}
	CHECK(std::strcmp(companion_app_cli_help("help cad"),
	                  "get cad\nget cad.stats\nget lbt.stats\nset cad.reset\nget/set cad.auto\n"
	                  "get/set cad.busycap\nget/set cad.ceiling (5-59 s)\nget/set cad.offset\n"
	                  "get/set probe.interval") == 0);
	const char *app_ui = companion_app_cli_help("help ui");
	CHECK(std::strstr(app_ui, "buzz [on|off]\n") == app_ui);
	CHECK(std::strstr(app_ui, "leds [on|off]\n") != nullptr);
	CHECK(std::strstr(app_ui, "leds [on|off]\n") < std::strstr(app_ui, "get/set"));
	CHECK(std::strcmp(companion_app_cli_help("help light"),
	                  "bl [on|off]\nget/set bl.timeout (s)") == 0);
	CHECK(std::strstr(app_ui, "\nnightmode [on|off]\n") != nullptr);
	CHECK(std::strstr(app_ui, "\nget/set night.end (H:MM)\nget/set night.start") != nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help ui"), "\nnightmode [on|off]\n") != nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help ui"), "get buzzer") == nullptr);
	CHECK(!companion_remote_cli_command_allowed("set tracking.interval 10"));
	CHECK(companion_remote_cli_command_allowed("get tracking.interval"));
	CHECK(std::strcmp(companion_remote_cli_help("help cad"),
	                  "get cad\nset cad.auto\nset cad.busycap\nset cad.offset\n"
	                  "set cad.reset\nset probe.interval") == 0);
	CHECK(std::strstr(companion_remote_cli_help("help stat"), "stats-core\nget dc.restarts") != nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help sys"), "dc.restarts") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help sys"), "uptime\nmeshtimesync [on|off]\nget role\nreboot") != nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help advert"), "meshtimesync") == nullptr);
	CHECK(companion_remote_cli_command_allowed("meshtimesync"));
	CHECK(companion_remote_cli_command_allowed("happy"));
	CHECK(companion_remote_cli_command_allowed("get tz.offset"));
	CHECK(companion_remote_cli_command_allowed("meshtimesync on"));
	CHECK(std::strstr(companion_remote_cli_help("help sys"), "bootloader") == nullptr);
	CHECK(std::strlen(companion_remote_cli_help("help rf.adv")) < 158);
	CHECK(std::strstr(companion_remote_cli_help("help rf"), "get/set:") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help rf"), "extra.sf") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help rf.adv"), "get/set radio.fem.rxgain") != nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help advert"), "advert\nadvert.zerohop\n") != nullptr);
	CHECK(companion_remote_cli_help("help mesh") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help"), "id | rf | rf.adv | cad") != nullptr);
	CHECK(std::strlen(companion_remote_cli_help("help flood")) < 158);
	CHECK(std::strstr(companion_remote_cli_help("help advert"), "flood") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help"), "advert | flood | ui | light | gps") != nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help light"), "bl [on|off]\n") == companion_remote_cli_help("help light"));
	CHECK(std::strstr(companion_app_cli_help("help light"), "get/set bl.timeout") != nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help"), "| alerts | clock | extra | power") != nullptr);
	CHECK(std::strcmp(companion_remote_cli_help("help clock"), "sunset [on|off]\nget tz.offset") == 0);
	CHECK(std::strstr(companion_app_cli_help("help"), "| alerts | clock | extra | power") != nullptr);
	CHECK(std::strstr(companion_app_cli_help("help clock"), "clock sync\nsunset [on|off]\ntime <epoch>\n") ==
	      companion_app_cli_help("help clock"));
	CHECK(std::strstr(companion_app_cli_help("help sys"), "tz") == nullptr);
	CHECK(!companion_remote_cli_command_allowed("bl on extra"));
	CHECK(!companion_remote_cli_command_allowed("bl offline"));
	CHECK(std::strstr(companion_app_cli_help("help"), "| mesh | quick-reply | ui | light | gps") != nullptr);
	CHECK(std::strstr(companion_app_cli_help("help quick-reply"), "reply get <n>") != nullptr);
	CHECK(companion_app_cli_help("help reply") == nullptr);
	CHECK(companion_remote_cli_help("help quick-reply") == nullptr);
	CHECK(companion_remote_cli_help("help unknown") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help id"), "prv.key") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help extra"), "v.contact") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help ui"), "rotate") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help wifi"), "set wifi.enabled") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help alerts"), "autoshutdown.alert [on|off]") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help alerts"), "autoshutdown.alert") != nullptr);
	CHECK(std::strstr(companion_app_cli_help("help alerts"), "autoshutdown.alert [on|off]") != nullptr);
	CHECK(std::strstr(companion_app_cli_help("help power"), "autoshutdown.alert") == nullptr);
	CHECK(std::strcmp(companion_remote_cli_help("help sys"),
	                  "ver\nboard\nuptime\nmeshtimesync [on|off]\nget role\nreboot\nshutdown") == 0);
	CHECK(std::strstr(companion_remote_cli_help("help extra"), "offgrid") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help wifi"), "wifi.ssid") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help stat"), "clear stats") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help sys"), "start ota") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help sys"), "start dfu") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help sys"), "erase") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help geo"), "geo [on|off|save|log]") != nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help geo"), "geo.point") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help geo"), "43.241117") != nullptr);
	const char *local_only[] = {
		"get wifi.pwd", "set wifi.pwd secret", "set wifi.ssid network", "set wifi.clear",
		"set pin 123456", "get pin", "set freq 869.525", "set radio 869.525,125,9,5",
		"set tx 22", "set adc.multiplier 1.0", "autoshutdown on", "autoshutdown off",
		"set autoshutdown.threshold 3000",
		"poweroff", "offgrid on", "offgrid off", "wp clear", "wp 1", "nav start", "nav stop",
		"wp save", "wp save 2", "wp save 2 Base", "wp name 2 TEST", "wp name TEST",
		"nav.telemetry", "nav.telemetry on", "nav.telemetry off",
		"get nav.telemetry.interval", "set nav.telemetry.interval 10",
		"get nav.interval", "set nav.interval 2",
		"autoshutdown.alert on", "autoshutdown.alert off", "display.rotate", "display.rotate on",
		"input.rotate", "input.rotate on", "get v.contact", "set v.contact on",
		"set wifi.enabled 0", "get bootloader.ver", "clock sync", "time 1700000000", "tz", "set tz.offset 5",
		"get v.batteryalert", "set v.batteryalert 3400",
		"get geo.radius", "set geo.radius 3000",
		"get wifi.ssid", "clear stats", "start ota", "start dfu", "get buzzer",
	};
	for (const char *command : local_only) {
		CHECK(!companion_remote_cli_command_allowed(command));
	}
	for (const char *command : {"sos join", "sos join y", "sos join ZJ1abc", "alerts join",
				    "alerts join y", "get sos.group", "get alerts.group"}) {
		CHECK(companion_remote_cli_command_allowed(command));
	}
	for (const char *command : {"set sos.group #x", "set sos.private 1", "get sos.group.key",
				    "set alerts.group.key 00", "set alerts.private 1"}) {
		CHECK(!companion_remote_cli_command_allowed(command));
	}
	CHECK(std::strstr(companion_app_cli_help("help sos"), "sos join [<token>|y]") != nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help alerts"), "get alerts.group") != nullptr);
	const char *remote_allowed[] = {
		"get wifi.enabled", "autoshutdown.alert", "get freq", "get radio", "get tx",
		"set af 3", "get adc.multiplier", "autoshutdown", "get autoshutdown.threshold", "reboot",
		"buzz", "buzz vibrate", "buzz sound", "leds", "bl", "bl on", "bl off", "gps", "tracking", "nav", "wp list",
		"geo", "geo on", "geo off", "geo log", "geo save", "set geo.center", "bat", "get geo.center",
		"tracking join", "tracking join y", "tracking join ZJ1abc", "shutdown", "shutdown y",
		"set geo.center 43.241117,76.927301",
	};
	for (const char *command : remote_allowed) {
		CHECK(companion_remote_cli_command_allowed(command));
	}
}
TEST(cli_buzz_command, "UNIT-CLI-004", "buzz [on|off|vibrate|sound] is the buzzer setting's short command; get/set buzzer are refused") {
	char out[48];

	CHECK(cli_buzz_command("buzz", out, sizeof(out)) == CLI_SHORT_REWRITTEN);
	CHECK(std::strcmp(out, "get buzzer") == 0);
	CHECK(cli_buzz_command("buzz on", out, sizeof(out)) == CLI_SHORT_REWRITTEN);
	CHECK(std::strcmp(out, "set buzzer on") == 0);
	CHECK(cli_buzz_command("buzz off", out, sizeof(out)) == CLI_SHORT_REWRITTEN);
	CHECK(std::strcmp(out, "set buzzer off") == 0);
	CHECK(cli_buzz_command("buzz vibrate", out, sizeof(out)) == CLI_SHORT_REWRITTEN);
	CHECK(std::strcmp(out, "set buzzer vibrate") == 0);
	CHECK(cli_buzz_command("buzz sound", out, sizeof(out)) == CLI_SHORT_REWRITTEN);
	CHECK(std::strcmp(out, "set buzzer sound") == 0);
	for (const char *old : {"get buzzer", "set buzzer", "set buzzer 2", "set buzzer on"}) {
		CHECK(cli_buzz_command(old, out, sizeof(out)) == CLI_SHORT_OLD_FORM);
	}
	for (const char *other : {"leds", "leds on", "buzzer", "buzz on extra", "buzz vibrat", "buzz 2", "get buzzer.x"}) {
		CHECK(cli_buzz_command(other, out, sizeof(out)) == CLI_SHORT_NONE);
	}
	CHECK(cli_buzz_command("buzz off", out, 8) == CLI_SHORT_NONE);
}
TEST(rgb_wheel_sweep, "UNIT-LED-RGB-001", "The message sweep goes red, green, blue, red at a constant brightness") {
	uint8_t c[3];

	for (int pos = 0; pos <= 255; pos++) {
		rgb_wheel((uint8_t)pos, c);
		CHECK(c[0] + c[1] + c[2] == 255);
		if (pos % 85 == 0) {
			CHECK(c[pos / 85 % 3] == 255);
		}
	}
}
TEST(companion_cli_audio, "UNIT-CLI-003", "Remote companion CLI suppresses operation notifications") {
	CHECK(!companion_cli_silent_notifications(0));
	CHECK(companion_cli_silent_notifications(1));
	CHECK(companion_cli_silent_notifications(0xFFFFFFFFU));
}
TEST(companion_sos_cancel, "UNIT-SOS-001", "Only a pending manual SOS is button-cancelable") {
	CHECK(!companion_sos_button_cancelable(false, false));
	CHECK(companion_sos_button_cancelable(true, false));
	CHECK(!companion_sos_button_cancelable(true, true));
	CHECK(std::strcmp(COMPANION_SOS_CANCELED_TEXT, "❌ SOS отменён") == 0);
}
TEST(companion_sos_final_and_fall_off, "UNIT-SOS-002",
     "A refused final send retries on the waiting cadence and fall off reaches a ringing alarm") {
	/* First final send goes out at once; after a refusal only the waiting
	 * cadence allows another. */
	CHECK(companion_sos_final_send_due(false, false));
	CHECK(companion_sos_final_send_due(false, true));
	CHECK(!companion_sos_final_send_due(true, false));
	CHECK(companion_sos_final_send_due(true, true));
	/* The retry gives up after its bound instead of holding the GPS lease
	 * and the log forever on a missing channel. */
	CHECK(!companion_sos_give_up(SOS_FINAL_RETRY_MAX - 1));
	CHECK(companion_sos_give_up(SOS_FINAL_RETRY_MAX));
	/* The alarm outlives the sos state (the final send clears it), so fall
	 * off must see a ringing alarm even with no pending sos; a live pending
	 * fall counts too, a replaced or finished sos does not. */
	CHECK(companion_fall_off_live(true, false, false));
	CHECK(companion_fall_off_live(false, true, true));
	CHECK(!companion_fall_off_live(false, true, false));
	CHECK(!companion_fall_off_live(false, false, false));
}
TEST(tracking_report_format, "UNIT-TRACK-001", "Tracking report carries speed and course only above the noise floor") {
	char buf[160];
	tracking_format_report(buf, sizeof(buf), 55.75580, 37.61730, 3333, 45000, 0);
	CHECK(std::strcmp(buf, "🏃 12 км/ч ↗️ СВ\n📍 https://maps.google.com/?q=55.75580,37.61730") == 0);
	tracking_format_report(buf, sizeof(buf), 55.75580, 37.61730, 0, 0, 0);
	CHECK(std::strcmp(buf, "🏃\n📍 https://maps.google.com/?q=55.75580,37.61730") == 0);
	tracking_format_report(buf, sizeof(buf), 55.75580, 37.61730, 555, 180000, 0);
	CHECK(std::strcmp(buf, "🏃\n📍 https://maps.google.com/?q=55.75580,37.61730") == 0);
	/* A walk out of a standstill opens with how long it lasted. */
	tracking_format_report(buf, sizeof(buf), 55.75580, 37.61730, 3333, 45000, 900000);
	CHECK(std::strcmp(buf, "🅿️ 15м\n🏃 12 км/ч ↗️ СВ\n📍 https://maps.google.com/?q=55.75580,37.61730") == 0);
	tracking_format_report(buf, sizeof(buf), 55.75580, 37.61730, 0, 0, 35700000);
	CHECK(std::strcmp(buf, "🅿️ 9ч55м\n🏃\n📍 https://maps.google.com/?q=55.75580,37.61730") == 0);
	/* A standstill heartbeat: here is the node, the link and how long it
	 * has not been moving. */
	tracking_format_still(buf, sizeof(buf), 55.75580, 37.61730, 1800000);
	CHECK(std::strcmp(buf, "🅿️ 30м\n📍 https://maps.google.com/?q=55.75580,37.61730") == 0);
	CHECK(std::strcmp(tracking_report_arrow(0), "⬆️") == 0);
	CHECK(std::strcmp(tracking_report_sector(0), "С") == 0);
	CHECK(std::strcmp(tracking_report_sector(22500), "СВ") == 0);
	CHECK(std::strcmp(tracking_report_sector(112500), "ЮВ") == 0);
	CHECK(std::strcmp(tracking_report_sector(202500), "ЮЗ") == 0);
	CHECK(std::strcmp(tracking_report_sector(359999), "С") == 0);
	CHECK(std::strcmp(tracking_report_sector(360000), "С") == 0);
}
TEST(tracking_odometer_stats, "UNIT-TRACK-002", "A standstill window books no distance") {
	struct tracking_odometer o;

	/* Each measurement window is booked under the tick's 25 m verdict. */
	tracking_odometer_reset(&o, 0);
	tracking_odometer_note_speed(&o, 555);
	tracking_odometer_on_measure(&o, 60000, 100200, true);
	CHECK(o.moving_ms == 60000 && o.stops == 0);
	CHECK(o.distance_mm == 100200);
	CHECK(o.max_speed_mms == 555);
	/* A standstill window: its drift is not distance, and its speed does
	 * not book a max either. */
	tracking_odometer_note_speed(&o, 3000);
	tracking_odometer_on_measure(&o, 120000, 400, false);
	CHECK(o.stopped_ms == 60000 && o.stops == 1);
	CHECK(o.distance_mm == 100200);
	CHECK(o.max_speed_mms == 555);
	/* A fix gap books time under its own verdict; the gap's displacement
	 * lands on the measurement that ends it. */
	tracking_odometer_on_gap(&o, 180000, true);
	CHECK(o.moving_ms == 120000 && o.stops == 1);
	CHECK(o.distance_mm == 100200);
	tracking_odometer_note_speed(&o, 5000);
	tracking_odometer_on_measure(&o, 240000, 25000, true);
	CHECK(o.moving_ms == 180000);
	CHECK(o.distance_mm == 125200);
	CHECK(o.max_speed_mms == 5000);
	/* The session end closes the tail as standstill and its stop. */
	tracking_odometer_finish(&o, 270000);
	CHECK(o.stopped_ms == 90000 && o.stops == 2);
	CHECK(o.moving_ms == 180000);
}
TEST(tracking_summary_format, "UNIT-TRACK-003", "Session summary fits the mesh frame and pins the format") {
	struct tracking_odometer o;
	memset(&o, 0, sizeof(o));
	char buf[160];
	tracking_format_summary(buf, sizeof(buf), &o, 55751240000LL, 37618420000LL, true);
	CHECK(std::strcmp(buf, "🏁 0.0км (0.0 / 0 км/ч)\n⏱️ 0м\n🚶 0м\n"
		"🅿️ 0м (0)\n"
		"📍 https://maps.google.com/?q=55.75124,37.61842") == 0);
	o.distance_mm = 999900000;
	o.moving_ms = 45300000;
	o.stopped_ms = 35700000;
	o.stops = 99;
	o.max_speed_mms = 34445;
	tracking_format_summary(buf, sizeof(buf), &o, -123456780000LL, -89123450000LL, true);
	CHECK(std::strlen(buf) <= 159);
	CHECK(std::strstr(buf, "999.9км") != nullptr);
	CHECK(std::strstr(buf, "🅿️ 9ч55м (99)") != nullptr);
	CHECK(std::strstr(buf, "км/ч") != nullptr);
	CHECK(std::strstr(buf, "-123.45678,-89.12345") != nullptr);
	/* When the stats crowd the frame the 🚶 line goes first, then ⏱️, so
	 * the maps link — always last — survives whole. */
	tracking_format_summary(buf, 130, &o, -123456780000LL, -89123450000LL, true);
	CHECK(std::strstr(buf, "🚶") == nullptr);
	CHECK(std::strstr(buf, "⏱️") != nullptr);
	CHECK(std::strstr(buf, "-123.45678,-89.12345") != nullptr);
	tracking_format_summary(buf, 115, &o, -123456780000LL, -89123450000LL, true);
	CHECK(std::strstr(buf, "🚶") == nullptr);
	CHECK(std::strstr(buf, "⏱️") == nullptr);
	CHECK(std::strstr(buf, "🏁 999.9км") != nullptr);
	CHECK(std::strstr(buf, "-123.45678,-89.12345") != nullptr);
	tracking_format_summary(buf, sizeof(buf), &o, 0, 0, false);
	CHECK(std::strstr(buf, "maps.google.com") == nullptr);
	/* Durations grow a day part once they pass 24 h: "1д23ч15м", and the
	 * text frame forces the 99д23ч59м ceiling. */
	char dur[16];
	tracking_duration_str(dur, sizeof(dur), 170100000ULL);
	CHECK(std::strcmp(dur, "1д23ч15м") == 0);
	tracking_duration_str(dur, sizeof(dur), 86400000ULL * 100);
	CHECK(std::strcmp(dur, "99д23ч59м") == 0);
	tracking_duration_str(dur, sizeof(dur), 35700000ULL);
	CHECK(std::strcmp(dur, "9ч55м") == 0);
	/* Zero parts drop: "1ч" and "2д", not "1ч00м" and "2д0ч00м". */
	tracking_duration_str(dur, sizeof(dur), 3600000ULL);
	CHECK(std::strcmp(dur, "1ч") == 0);
	tracking_duration_str(dur, sizeof(dur), 86400000ULL * 2);
	CHECK(std::strcmp(dur, "2д") == 0);
	tracking_duration_str(dur, sizeof(dur), 86400000ULL * 2 + 4 * 3600000ULL);
	CHECK(std::strcmp(dur, "2д4ч") == 0);
	tracking_duration_str(dur, sizeof(dur), 86400000ULL * 2 + 15 * 60000ULL);
	CHECK(std::strcmp(dur, "2д15м") == 0);
}
TEST(join_token, "UNIT-TRACK-005", "A join token round-trips the group name and key") {
	char token[128], name[32], long_name[32];
	uint8_t key[16], key2[16];

	for (int i = 0; i < 16; i++) {
		key[i] = (uint8_t)(i * 7 + 1);
	}
	CHECK(join_token_encode("семья", key, token, sizeof(token)) > 0);
	CHECK(std::strncmp(token, "ZJ1", 3) == 0);
	CHECK(join_token_decode(token, name, sizeof(name), key2) == 1);
	CHECK(std::strcmp(name, "семья") == 0);
	CHECK(std::memcmp(key, key2, 16) == 0);
	/* A flipped character fails the CRC instead of joining the wrong
	 * group with a half-decoded key. */
	token[10] = (char)((token[10] == 'A') ? 'B' : 'A');
	CHECK(join_token_decode(token, name, sizeof(name), key2) == 0);
	CHECK(join_token_decode("hello", name, sizeof(name), key2) == 0);
	CHECK(join_token_decode("ZJ1", name, sizeof(name), key2) == 0);
	/* A max-length name and a name with spaces survive. */
	memset(long_name, 'x', 31);
	long_name[31] = '\0';
	CHECK(join_token_encode(long_name, key, token, sizeof(token)) > 0);
	CHECK(join_token_decode(token, name, sizeof(name), key2) == 1);
	CHECK(std::strcmp(name, long_name) == 0);
	CHECK(join_token_encode("моя группа", key, token, sizeof(token)) > 0);
	CHECK(join_token_decode(token, name, sizeof(name), key2) == 1);
	CHECK(std::strcmp(name, "моя группа") == 0);
	/* An empty name is not a token. */
	CHECK(join_token_encode("", key, token, sizeof(token)) == 0);
	/* A public slip carries no key: the key derives from the name. */
	CHECK(join_token_encode("#семья", NULL, token, sizeof(token)) > 0);
	CHECK(join_token_decode(token, name, sizeof(name), key2) == 2);
	CHECK(std::strcmp(name, "#семья") == 0);
	/* The key text form: 32 hex chars, nothing else parses. */
	char hex[33];
	uint8_t key3[16];
	tracking_key_hex(hex, key);
	CHECK(std::strlen(hex) == 32);
	CHECK(tracking_key_parse(hex, key3) == true);
	CHECK(std::memcmp(key, key3, 16) == 0);
	CHECK(tracking_key_parse("abcd", key3) == false);
}
struct FakePost {
	uint32_t post_timestamp;
	int id;
	void clear() { post_timestamp = 0; id = 0; }
};
TEST(room_posts_compact, "UNIT-ROOM-001", "room.posts keeps the newest posts, oldest first, and frees the rest") {
	FakePost p[8] = {};
	/* A full ring of 8, written past the end: slot 3 holds the oldest. */
	for (int i = 0; i < 8; i++) {
		p[(i + 3) % 8] = FakePost{(uint32_t)(100 + i), i};
	}
	CHECK(room_posts_compact(p, 8, 5) == 0);
	for (int i = 0; i < 5; i++) {
		CHECK(p[i].id == 3 + i);  /* the newest five, oldest first */
	}
	for (int i = 5; i < 8; i++) {
		CHECK(p[i].post_timestamp == 0);
	}
	/* Growing keeps them and writes after the last one. */
	CHECK(room_posts_compact(p, 8, 8) == 5);
	CHECK(p[4].id == 7 && p[5].post_timestamp == 0);
	/* Fewer posts than the limit: all stay. */
	FakePost q[4] = {};
	q[2] = FakePost{50, 1};
	CHECK(room_posts_compact(q, 4, 3) == 1);
	CHECK(q[0].id == 1 && q[2].post_timestamp == 0);
}
TEST(alert_group_form, "UNIT-ALERTGRP-001", "The alerts group is \"#name\" when public and the bare name when private") {
	char out[ALERT_GROUP_NAME_SIZE], long_name[32];

	CHECK(alert_group_form("repeaters", 9, false, out));
	CHECK(std::strcmp(out, "#repeaters") == 0);
	CHECK(alert_group_form("#repeaters", 10, false, out));
	CHECK(std::strcmp(out, "#repeaters") == 0);
	CHECK(alert_group_form("#repeaters", 10, true, out));
	CHECK(std::strcmp(out, "repeaters") == 0);
	/* 31 bytes in all: a public name leaves one byte for its '#'. */
	memset(long_name, 'x', 31);
	long_name[31] = '\0';
	CHECK(alert_group_form(long_name, 31, true, out));
	CHECK(std::strcmp(out, long_name) == 0);
	CHECK(!alert_group_form(long_name, 31, false, out));
	CHECK(alert_group_form(long_name, 30, false, out));
	CHECK(std::strlen(out) == 31);
	CHECK(!alert_group_form("", 0, false, out));
	CHECK(!alert_group_form("#", 1, true, out));
	CHECK(!alert_group_form("a\nb", 3, false, out));
}
TEST(alert_group_token, "UNIT-ALERTGRP-002", "A join token becomes the group it names, in its stored form") {
	char token[128], out[ALERT_GROUP_NAME_SIZE];
	uint8_t key[16], key2[16];

	for (int i = 0; i < 16; i++) {
		key[i] = (uint8_t)(i * 5 + 3);
	}
	CHECK(join_token_encode("ретрансляторы", key, token, sizeof(token)) > 0);
	CHECK(alert_group_from_token(token, out, key2) == 1);
	CHECK(std::strcmp(out, "ретрансляторы") == 0);
	CHECK(std::memcmp(key, key2, 16) == 0);
	/* A crafted private "#name" slip keeps no '#'. */
	CHECK(join_token_encode("#repeaters", key, token, sizeof(token)) > 0);
	CHECK(alert_group_from_token(token, out, key2) == 1);
	CHECK(std::strcmp(out, "repeaters") == 0);
	/* A public slip is the "#name" form, with or without the '#' in it. */
	CHECK(join_token_encode("#repeaters", NULL, token, sizeof(token)) > 0);
	CHECK(alert_group_from_token(token, out, key2) == 2);
	CHECK(std::strcmp(out, "#repeaters") == 0);
	CHECK(join_token_encode("repeaters", NULL, token, sizeof(token)) > 0);
	CHECK(alert_group_from_token(token, out, key2) == 2);
	CHECK(std::strcmp(out, "#repeaters") == 0);
	/* A 31-byte public name has no room for its '#'. */
	char long_name[32];
	memset(long_name, 'x', 31);
	long_name[31] = '\0';
	CHECK(join_token_encode(long_name, NULL, token, sizeof(token)) > 0);
	CHECK(alert_group_from_token(token, out, key2) == 0);
	CHECK(alert_group_from_token("ZJ1", out, key2) == 0);
}
TEST(tracking_tick_plan, "UNIT-TRACK-004", "A walk reports at once, a standstill heartbeats every third interval") {
	struct tracking_tick_state s = {};
	struct tracking_tick_result r;

	/* The "not moving" clock runs from the last movement; walks never
	 * wear a pause prefix. */
	s.still_since_ms = 300000;
	r = tracking_tick_plan(&s, true, 600000, 300000);
	CHECK(r.action == TRACKING_TICK_MOVE && r.pause_ms == 0);
	r = tracking_tick_plan(&s, true, 900000, 300000);
	CHECK(r.action == TRACKING_TICK_MOVE && r.pause_ms == 0);
	/* Standstill: silent until the third interval, then the heartbeat
	 * carries how long the node has not been moving. */
	r = tracking_tick_plan(&s, false, 1200000, 300000);
	CHECK(r.action == TRACKING_TICK_SKIP && s.stood);
	r = tracking_tick_plan(&s, false, 1500000, 300000);
	CHECK(r.action == TRACKING_TICK_SKIP);
	r = tracking_tick_plan(&s, false, 1800000, 300000);
	CHECK(r.action == TRACKING_TICK_STILL && r.still_ms == 900000);
	r = tracking_tick_plan(&s, false, 2100000, 300000);
	CHECK(r.action == TRACKING_TICK_SKIP);
	r = tracking_tick_plan(&s, false, 2400000, 300000);
	CHECK(r.action == TRACKING_TICK_SKIP);
	r = tracking_tick_plan(&s, false, 2700000, 300000);
	CHECK(r.action == TRACKING_TICK_STILL && r.still_ms == 1800000);
	/* A walk out of a heartbeated stand keeps its usual form: the beats
	 * already told the story. */
	r = tracking_tick_plan(&s, true, 3000000, 300000);
	CHECK(r.action == TRACKING_TICK_MOVE && r.pause_ms == 0);
	/* A stand too short for a heartbeat prefixes the next walk. */
	r = tracking_tick_plan(&s, false, 3300000, 300000);
	CHECK(r.action == TRACKING_TICK_SKIP);
	r = tracking_tick_plan(&s, true, 3600000, 300000);
	CHECK(r.action == TRACKING_TICK_MOVE && r.pause_ms == 600000);
	CHECK(!s.stood && s.beat_ms == 0);
	/* A stand of months saturates its label instead of wrapping it back
	 * to hours. */
	s = {};
	s.still_since_ms = 1;
	r = tracking_tick_plan(&s, false, 100000000000LL, 300000);
	CHECK(r.action == TRACKING_TICK_STILL && r.still_ms == UINT32_MAX);
}
TEST(nav_format, "UNIT-NAV-001", "Distance, bearing and cardinal labels for navigation") {
	char buf[24];
	nav_distance_str(buf, sizeof(buf), 840.4);
	CHECK(std::strcmp(buf, "840 m") == 0);
	nav_distance_str(buf, sizeof(buf), 2341.0);
	CHECK(std::strcmp(buf, "2.34 km") == 0);
	nav_distance_str(buf, sizeof(buf), 1000.0);
	CHECK(std::strcmp(buf, "1.00 km") == 0);
	double north = nav_bearing_deg(43.241117, 76.927301, 43.251117, 76.927301);
	CHECK(north > 350.0 || north < 10.0);
	double east = nav_bearing_deg(43.241117, 76.927301, 43.241117, 76.937301);
	CHECK(east > 80.0 && east < 100.0);
	CHECK(std::strcmp(nav_cardinal_en(0), "N") == 0);
	CHECK(std::strcmp(nav_cardinal_en(46), "NE") == 0);
	CHECK(std::strcmp(nav_cardinal_en(180), "S") == 0);
	CHECK(std::strcmp(nav_cardinal_en(359), "N") == 0);
}
TEST(nav_wrongway, "UNIT-NAV-002", "Wrong-way ladder steps at 30 m and resets on approach") {
	struct nav_wrongway w;
	nav_wrongway_reset(&w);
	CHECK(!nav_wrongway_update(&w, 100.0));
	CHECK(!nav_wrongway_update(&w, 110.0));
	CHECK(nav_wrongway_update(&w, 145.0));
	CHECK(!nav_wrongway_update(&w, 150.0));
	CHECK(nav_wrongway_update(&w, 185.0));
	CHECK(!nav_wrongway_update(&w, 180.0));
	CHECK(!nav_wrongway_update(&w, 200.0));
	CHECK(nav_wrongway_update(&w, 235.0));
	nav_wrongway_reset(&w);
	nav_wrongway_update(&w, 100.0);
	CHECK(!nav_wrongway_update(&w, 102.0));
	CHECK(!nav_wrongway_update(&w, 101.0));
	CHECK(!nav_wrongway_update(&w, 103.0));
	CHECK(!nav_wrongway_update(&w, 102.0));
}
TEST(nav_report, "UNIT-NAV-003", "Periodic vContact report carries distance, sector and arrow") {
	char buf[32];
	nav_report_str(buf, sizeof(buf), 2341.0, 46.0);
	CHECK(std::strcmp(buf, "2.34 км  СВ  ↗️") == 0);
	nav_report_str(buf, sizeof(buf), 840.4, 0.0);
	CHECK(std::strcmp(buf, "840 м  С  ⬆️") == 0);
	CHECK(std::strlen(buf) <= 159);
}
TEST(nav_arrival, "UNIT-NAV-004", "Arrival fires on the readout distance, rounding metres up to the radius") {
	/* The screen rounds to whole metres (25.4 -> "25 m"), so the trigger
	 * must accept anything that still reads inside the radius. */
	CHECK(nav_arrival_reached(0.0, 25.0));
	CHECK(nav_arrival_reached(24.9, 25.0));
	CHECK(nav_arrival_reached(25.4, 25.0));
	CHECK(!nav_arrival_reached(25.6, 25.0));
	CHECK(!nav_arrival_reached(30.0, 25.0));
	CHECK(nav_arrival_reached(14.4, 14.5));
	CHECK(!nav_arrival_reached(15.6, 14.5));
}
TEST(geofence_fsm, "UNIT-GEO-001", "Exit fires on the first fix beyond, return at hysteresis and re-arms") {
	struct geofence_state g;
	geofence_reset(&g);
	CHECK(geofence_update(&g, 100.0, 3000.0) == GEO_EVENT_NONE);
	CHECK(geofence_update(&g, 3000.0, 3000.0) == GEO_EVENT_NONE);
	/* First fix beyond the radius fires the exit, exactly once. */
	CHECK(geofence_update(&g, 3100.0, 3000.0) == GEO_EVENT_EXIT);
	CHECK(geofence_update(&g, 3500.0, 3000.0) == GEO_EVENT_NONE);
	/* Return needs the hysteresis band: 2980 is still out. */
	CHECK(geofence_update(&g, 2980.0, 3000.0) == GEO_EVENT_NONE);
	CHECK(geofence_update(&g, 2940.0, 3000.0) == GEO_EVENT_REENTER);
	/* Re-armed: the next beyond fix fires a second exit. */
	CHECK(geofence_update(&g, 3100.0, 3000.0) == GEO_EVENT_EXIT);
}
TEST(geofence_small_radius, "UNIT-GEO-006",
     "A minimum-radius zone keeps a return band and NaN points are refused") {
	struct geofence_state g;
	double lat, lon;

	/* At GEO_RADIUS_M_MIN the 50 m hysteresis clamps to half the radius:
	 * the return line sits at 25 m, not below zero. */
	geofence_reset(&g);
	CHECK(geofence_update(&g, 60.0, 50.0) == GEO_EVENT_EXIT);
	CHECK(geofence_update(&g, 30.0, 50.0) == GEO_EVENT_NONE);
	CHECK(geofence_update(&g, 25.0, 50.0) == GEO_EVENT_NONE);
	CHECK(geofence_update(&g, 24.0, 50.0) == GEO_EVENT_REENTER);
	/* Above twice the hysteresis the classic 50 m band stands. */
	geofence_reset(&g);
	CHECK(geofence_update(&g, 3100.0, 3000.0) == GEO_EVENT_EXIT);
	CHECK(geofence_update(&g, 2960.0, 3000.0) == GEO_EVENT_NONE);
	CHECK(geofence_update(&g, 2940.0, 3000.0) == GEO_EVENT_REENTER);
	/* NaN/inf must not pass as coordinates. */
	CHECK(!geofence_parse_point("nan,nan", &lat, &lon));
	CHECK(!geofence_parse_point("-nan,76.9", &lat, &lon));
	CHECK(!geofence_parse_point("43.2,nan", &lat, &lon));
	CHECK(!geofence_parse_point("inf,76.9", &lat, &lon));
	CHECK(!geofence_parse_point("43.2,-inf", &lat, &lon));
	CHECK(geofence_parse_point("-33.87,151.21", &lat, &lon));
	CHECK(lat < -33.8699 && lat > -33.8701);
	CHECK(lon > 151.2099 && lon < 151.2101);
}
TEST(geofence_boot, "UNIT-GEO-005", "After boot the first fix reports the zone state exactly once") {
	struct geofence_state g;
	geofence_boot_arm(&g);
	/* First fix inside: one return message, then quiet. */
	CHECK(geofence_update(&g, 100.0, 3000.0) == GEO_EVENT_REENTER);
	CHECK(geofence_update(&g, 100.0, 3000.0) == GEO_EVENT_NONE);
	/* First fix beyond: one exit message, then quiet. */
	geofence_boot_arm(&g);
	CHECK(geofence_update(&g, 3100.0, 3000.0) == GEO_EVENT_EXIT);
	CHECK(geofence_update(&g, 3100.0, 3000.0) == GEO_EVENT_NONE);
	/* No boot arm: silent inside. */
	geofence_reset(&g);
	CHECK(geofence_update(&g, 100.0, 3000.0) == GEO_EVENT_NONE);
}
TEST(geofence_msg, "UNIT-GEO-002", "Exit and return messages pin the template and fit the send budget") {
	char buf[160];
	geofence_format_msg(buf, sizeof(buf), true, 3000.0, 3500.0, 43.24112, 76.92730);
	CHECK(std::strcmp(buf, "🚪 Вышел из геозоны\n📐 3км\n📏 3.5км\n"
			      "📍 https://maps.google.com/?q=43.24112,76.92730") == 0);
	/* Worst-case budget: MAX_TEXT_LEN 160 minus a 31-char node name and
	 * the ": " the send path prefixes; the map link must survive it. */
	CHECK(std::strlen(buf) <= 127);
	geofence_format_msg(buf, sizeof(buf), false, 3000.0, 2900.0, 43.24112, 76.92730);
	CHECK(std::strcmp(buf, "✅ Вернулся в геозону\n📐 3км\n📏 2.9км\n"
			      "📍 https://maps.google.com/?q=43.24112,76.92730") == 0);
	CHECK(std::strlen(buf) <= 127);
	/* Tight budget: the radius line goes first, the link stays whole. */
	geofence_format_msg(buf, 100, true, 3000.0, 3500.0, 43.24112, 76.92730);
	CHECK(std::strstr(buf, "📐") == nullptr);
	CHECK(std::strstr(buf, "https://maps.google.com/?q=43.24112,76.92730") != nullptr);
	CHECK(std::strlen(buf) + 1 <= 100);
}
TEST(geofence_parse, "UNIT-GEO-003", "set geo.center accepts exactly two in-range numbers") {
	double lat, lon;
	CHECK(geofence_parse_point("43.24112,76.92730", &lat, &lon));
	CHECK(lat > 43.241 && lat < 43.242 && lon > 76.927 && lon < 76.928);
	CHECK(geofence_parse_point("  -45.5  -120.25  ", &lat, &lon));
	CHECK(lat == -45.5 && lon == -120.25);
	CHECK(geofence_parse_point("90 180", &lat, &lon));
	CHECK(!geofence_parse_point("91 0", &lat, &lon));
	CHECK(!geofence_parse_point("0 181", &lat, &lon));
	CHECK(!geofence_parse_point("abc def", &lat, &lon));
	CHECK(!geofence_parse_point("43.2", &lat, &lon));
	CHECK(!geofence_parse_point("43.2 76.9 1", &lat, &lon));
	CHECK(!geofence_parse_point("", &lat, &lon));
}
TEST(geofence_defaults, "UNIT-GEO-004", "The default point is Almaty 43.241117 76.927301 for home and geo") {
	CHECK(GEO_LAT7_DEFAULT == 432411170);
	CHECK(GEO_LON7_DEFAULT == 769273010);
	CHECK(ZC_POINT_DEFAULT_LAT_E7 / 1e7 == 43.241117);
	CHECK(ZC_POINT_DEFAULT_LON_E7 / 1e7 == 76.927301);
}
TEST(companion_wp_save, "UNIT-CLI-005", "wp save parses slot and name and pins the 10-char limit") {
	int slot;
	char name[12];
	CHECK(companion_wp_save_parse("", 4, &slot, name, sizeof(name)) == NULL);
	CHECK(slot == 4);
	CHECK(std::strcmp(name, "") == 0);
	CHECK(companion_wp_save_parse("  ", 4, &slot, name, sizeof(name)) == NULL);
	CHECK(slot == 4);
	CHECK(companion_wp_save_parse("3", 4, &slot, name, sizeof(name)) == NULL);
	CHECK(slot == 2);
	CHECK(companion_wp_save_parse("3 My House", 4, &slot, name, sizeof(name)) == NULL);
	CHECK(slot == 2);
	CHECK(std::strcmp(name, "My House") == 0);
	CHECK(companion_wp_save_parse(" 2 Base  ", 4, &slot, name, sizeof(name)) == NULL);
	CHECK(slot == 1);
	CHECK(std::strcmp(name, "Base") == 0);
	CHECK(companion_wp_save_parse("Base", 4, &slot, name, sizeof(name)) == NULL);
	CHECK(slot == 4);
	CHECK(std::strcmp(name, "Base") == 0);
	CHECK(companion_wp_save_parse("10 1234567890", 4, &slot, name, sizeof(name)) == NULL);
	CHECK(slot == 9);
	CHECK(std::strcmp(name, "1234567890") == 0);
	CHECK(std::strcmp(companion_wp_save_parse("0", 4, &slot, name, sizeof(name)),
			  "Error: wp 1..10") == 0);
	CHECK(std::strcmp(companion_wp_save_parse("11", 4, &slot, name, sizeof(name)),
			  "Error: wp 1..10") == 0);
	CHECK(std::strcmp(companion_wp_save_parse("3.5", 4, &slot, name, sizeof(name)),
			  "Error: wp 1..10") == 0);
	CHECK(std::strcmp(companion_wp_save_parse("1 Base", 4, &slot, name, sizeof(name)),
			  "Error: point 1 stays GPS HOME") == 0);
	CHECK(std::strcmp(companion_wp_save_parse("3 12345678901", 4, &slot, name, sizeof(name)),
			  "Error: name max 10 chars") == 0);
}
TEST(companion_wp_save_autonames, "UNIT-CLI-006", "A set name survives every save; only FREE becomes SAVED") {
	CHECK(companion_wp_save_autonames(1, "FREE"));
	CHECK(!companion_wp_save_autonames(1, "HOME"));
	CHECK(!companion_wp_save_autonames(1, "SAVED"));
	CHECK(!companion_wp_save_autonames(0, "FREE"));
	CHECK(!companion_wp_save_autonames(0, "GPS HOME"));
}
TEST(companion_reply, "UNIT-CLI-007", "reply get/set parses the slot and pins the 30-char limit") {
	int slot;
	char text[61];
	char many[128];
	char *w;
	CHECK(companion_reply_parse("3", &slot, text, sizeof(text)) == NULL);
	CHECK(slot == 2);
	CHECK(std::strcmp(text, "") == 0);
	CHECK(companion_reply_parse(" 1 Буду позже  ", &slot, text, sizeof(text)) == NULL);
	CHECK(slot == 0);
	CHECK(std::strcmp(text, "Буду позже") == 0);
	CHECK(companion_reply_parse("7 012345678901234567890123456789",
				    &slot, text, sizeof(text)) == NULL);
	CHECK(slot == 6);
	CHECK(std::strcmp(text, "012345678901234567890123456789") == 0);
	CHECK(std::strcmp(companion_reply_parse("0", &slot, text, sizeof(text)),
			  "Error: reply 1..7") == 0);
	CHECK(std::strcmp(companion_reply_parse("8", &slot, text, sizeof(text)),
			  "Error: reply 1..7") == 0);
	CHECK(std::strcmp(companion_reply_parse("3.5", &slot, text, sizeof(text)),
			  "Error: reply 1..7") == 0);
	CHECK(std::strcmp(companion_reply_parse("", &slot, text, sizeof(text)),
			  "Error: reply 1..7") == 0);
	/* 30 Cyrillic characters fill the slot; 31 are refused. */
	w = many;
	memcpy(w, "5 ", 2);
	w += 2;
	for (int i = 0; i < 30; i++) {
		memcpy(w, "а", 2);
		w += 2;
	}
	*w = '\0';
	CHECK(companion_reply_parse(many, &slot, text, sizeof(text)) == NULL);
	CHECK(slot == 4);
	CHECK(std::strlen(text) == 60);
	memcpy(w, "а", 2);
	w += 2;
	*w = '\0';
	CHECK(std::strcmp(companion_reply_parse(many, &slot, text, sizeof(text)),
			  "Error: reply max 30 chars") == 0);
	/* 30 three-byte characters count as 30 but outgrow the slot. */
	w = many;
	memcpy(w, "5 ", 2);
	w += 2;
	for (int i = 0; i < 30; i++) {
		memcpy(w, "中", 3);
		w += 3;
	}
	*w = '\0';
	CHECK(std::strcmp(companion_reply_parse(many, &slot, text, sizeof(text)),
			  "Error: reply max 30 chars") == 0);
}
TEST(gps_switch_policy, "UNIT-UI-001", "A physical GPS switch overrides the saved startup state") {
	CHECK(gps_switch_effective_enabled(false, false, true));
	CHECK(!gps_switch_effective_enabled(false, true, false));
	CHECK(!gps_switch_effective_enabled(true, false, true));
	CHECK(gps_switch_effective_enabled(true, true, false));
}
TEST(gps_lease_owner, "UNIT-GPSLEASE-001",
     "The save pipeline holds the GPS lease and one holder answers for the group") {
	CHECK(gps_lease_held_by(false, false, false, false, false) == GPS_LEASE_FREE);
	/* The wp/geo save force-lease is a holder like any feature. */
	CHECK(gps_lease_held_by(false, false, false, true, false) == GPS_LEASE_SAVE);
	/* Priority order: tracking, nav, sos, save, geo. */
	CHECK(gps_lease_held_by(true, true, true, true, true) == GPS_LEASE_TRACKING);
	CHECK(gps_lease_held_by(false, true, true, true, true) == GPS_LEASE_NAV);
	CHECK(gps_lease_held_by(false, false, true, true, true) == GPS_LEASE_SOS);
	CHECK(gps_lease_held_by(false, false, false, true, true) == GPS_LEASE_SAVE);
	CHECK(gps_lease_held_by(false, false, false, false, true) == GPS_LEASE_GEO);
}
TEST(battery_curve, "UNIT-BATTERY-001", "Battery endpoints interpolation multicell scaling and monotonicity") {
    CHECK(battery_curve_lookup(&battery_curve_default, 0) == 0);
    CHECK(battery_curve_lookup(&battery_curve_default, 3100) == 0);
    CHECK(battery_curve_lookup(&battery_curve_default, 4190) == 100);
    CHECK(battery_curve_lookup(&battery_curve_default, 3720) == 50);
    const uint16_t points[] = {4200, 3600, 3000};
    battery_curve_t twoCell{points, 3, 2};
    CHECK(battery_curve_lookup(&twoCell, 7800) == 75);
    CHECK(battery_curve_lookup(&twoCell, 6600) == 25);
    unsigned previous = 0;
    for (unsigned mv = 0; mv <= 65535; ++mv) {
        auto percent = battery_curve_lookup(&battery_curve_default, mv);
        CHECK(percent >= previous && percent <= 100); previous = percent;
    }
}
TEST(mqtt_status_json, "UNIT-MQTT-001", "Status JSON carries the counters CoreScope derives airtime and error rate from") {
    MeshcoreStatusJson sj = {"online", 0, "node", "AB", "869.618,62.5,7,5", "board", "fw",
                             3700, 60, 0, 2, -101, 11, 22, 33, 44, 55, true};
    char out[1024];
    int n = meshcore_build_status_json(out, sizeof(out), &sj);
    CHECK(n > 0 && n < (int)sizeof(out));
    const std::string json(out);
    for (const char *field : {"\"noise_floor\":-101,", "\"tx_air_secs\":11,", "\"rx_air_secs\":22,",
                              "\"recv_errors\":33,", "\"packets_recv\":44,", "\"packets_sent\":55}",
                              "\"repeat\":\"on\""})
        CHECK(json.find(field) != std::string::npos);
}

TEST(send_feedback_index, "UNIT-SENDIDX-001", "Send feedback index pops by timestamp and evicts oldest") {
    SendFeedbackIndex idx;
    uint32_t h = 999;
    CHECK(!idx.pop(1, h));
    idx.add(1, 111);
    idx.add(2, 222);
    idx.add(1, 333);
    CHECK(idx.pop(1, h) && h == 111);
    CHECK(idx.pop(1, h) && h == 333);
    CHECK(!idx.pop(1, h));
    CHECK(idx.pop(2, h) && h == 222);
    CHECK(!idx.pop(2, h));
    idx.add(10, 1000);
    idx.add(11, 1001);
    idx.add(12, 1002);
    idx.add(13, 1003);
    idx.add(14, 1004);
    CHECK(!idx.pop(10, h));
    CHECK(idx.pop(11, h) && h == 1001);
    CHECK(idx.pop(12, h) && h == 1002);
    CHECK(idx.pop(13, h) && h == 1003);
    CHECK(idx.pop(14, h) && h == 1004);
    CHECK(!idx.pop(11, h));
}

TEST(cli_short_setting, "UNIT-CLI-008", "On/off settings are short commands; their get/set forms are refused") {
	char out[48];

	CHECK(cli_short_setting("leds", "leds", out, sizeof(out)) == CLI_SHORT_REWRITTEN);
	CHECK(std::strcmp(out, "get leds") == 0);
	CHECK(cli_short_setting("display.rotate on", "display.rotate", out, sizeof(out)) == CLI_SHORT_REWRITTEN);
	CHECK(std::strcmp(out, "set display.rotate on") == 0);
	CHECK(cli_short_setting("get bl.tap", "bl.tap", out, sizeof(out)) == CLI_SHORT_OLD_FORM);
	CHECK(cli_short_setting("set hourbeep off", "hourbeep", out, sizeof(out)) == CLI_SHORT_OLD_FORM);
	CHECK(cli_short_setting("set leds", "leds", out, sizeof(out)) == CLI_SHORT_OLD_FORM);
	for (const char *other : {"leds.hb", "leds.hb off", "get leds.hb", "set leds.radio tx", "ledsx", "bl"}) {
		CHECK(cli_short_setting(other, "leds", out, sizeof(out)) == CLI_SHORT_NONE);
	}
	CHECK(cli_short_setting("leds on", "leds", out, 8) == CLI_SHORT_NONE);
}
