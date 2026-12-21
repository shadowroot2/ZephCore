#include "test.h"
#include <cstring>
#include <RoutingPolicy.h>
#include <OffgridPolicy.h>
#include <ChargeWaitPolicy.h>
#include <RateLimiter.h>
#include <mesh/Maintenance.h>
using namespace mesh;

TEST(reply_routes, "UNIT-POLICY-001", "Reply routing and scope truth tables") {
    const ReplyRoute routes[] = {REPLY_ROUTE_FLOOD, REPLY_ROUTE_DIRECT_OUT_PATH,
        REPLY_ROUTE_DIRECT_SUPPLIED, REPLY_ROUTE_DIRECT_SUPPLIED,
        REPLY_ROUTE_PATH_RETURN, REPLY_ROUTE_PATH_RETURN, REPLY_ROUTE_PATH_RETURN, REPLY_ROUTE_PATH_RETURN};
    const ReplyScope scopes[] = {REPLY_SCOPE_NONE, REPLY_SCOPE_DEFAULT, REPLY_SCOPE_NONE,
        REPLY_SCOPE_NONE, REPLY_SCOPE_REQUEST, REPLY_SCOPE_REQUEST, REPLY_SCOPE_REQUEST, REPLY_SCOPE_REQUEST};
    for (int bits = 0; bits < 8; ++bits) {
        CHECK(chooseReplyRoute(bits & 4, bits & 2, bits & 1) == routes[bits]);
        CHECK(chooseReplyScope(bits & 4, bits & 2, bits & 1) == scopes[bits]);
    }
}
TEST(hop_limits, "UNIT-POLICY-002", "Scoped unscoped and advert hop boundaries") {
    Packet p;
    p.transport_codes[0] = 0x1234; p.transport_codes[1] = 0;
    for (uint8_t route : {ROUTE_TYPE_FLOOD, ROUTE_TYPE_TRANSPORT_FLOOD}) {
        for (uint8_t type : {PAYLOAD_TYPE_ADVERT, PAYLOAD_TYPE_TXT_MSG}) {
            p.header = route | (type << 2);
            unsigned limit = type == PAYLOAD_TYPE_ADVERT ? 2 : (route == ROUTE_TYPE_FLOOD ? 3 : 5);
            for (unsigned hops = 0; hops <= 6; ++hops) {
                p.setPathHashSizeAndCount(3, hops);
                CHECK(isFloodHopLimitExceeded(&p, 5, 3, 2) == (hops >= limit));
            }
        }
    }
    p.header = ROUTE_TYPE_FLOOD; p.path_len = 0;
    CHECK(isFloodHopLimitExceeded(&p, 5, 0, 2));
}
TEST(code_zero_unscoped, "UNIT-POLICY-003", "Transport flood with code 0 is un-scoped, other codes and routes are not") {
    Packet p;
    p.transport_codes[1] = 0x5678;
    for (uint16_t code : {0x0000, 0x0001, 0xFFFE}) {
        p.transport_codes[0] = code;
        p.header = ROUTE_TYPE_TRANSPORT_FLOOD | (PAYLOAD_TYPE_TXT_MSG << 2);
        CHECK(isUnscopedFlood(&p) == (code == 0));
        p.setPathHashSizeAndCount(1, 3);
        CHECK(isFloodHopLimitExceeded(&p, 5, 3, 2) == (code == 0));
        p.setPathHashSizeAndCount(1, 0);
        CHECK(isFloodHopLimitExceeded(&p, 5, 0, 2) == (code == 0));
        p.header = ROUTE_TYPE_TRANSPORT_DIRECT | (PAYLOAD_TYPE_TXT_MSG << 2);
        CHECK(!isUnscopedFlood(&p));
        p.header = ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_TXT_MSG << 2);
        CHECK(isUnscopedFlood(&p));
        p.header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_TXT_MSG << 2);
        CHECK(!isUnscopedFlood(&p));
    }
}
TEST(rate_window, "UNIT-RATE-001", "Rate window threshold expiry and reset") {
    RateLimiter limiter(2, 10);
    CHECK(limiter.allow(100)); CHECK(limiter.allow(101));
    CHECK(!limiter.allow(109)); CHECK(limiter.allow(110));
    CHECK(limiter.allow(111)); CHECK(!limiter.allow(112));
    limiter.reset(); CHECK(limiter.allow(113)); CHECK(limiter.allow(114));
    CHECK(!limiter.allow(115));
}
TEST(maintenance_wrap, "UNIT-TIME-001", "Maintenance deadlines across uint32 wrap") {
    CHECK(maintenanceUntil(100, 101) == 1);
    CHECK(maintenanceUntil(100, 100) == 0);
    CHECK(maintenanceUntil(100, 99) == 0);
    CHECK(maintenanceUntil(0xFFFFFFF0u, 0x10u) == 32);
    CHECK(maintenanceUntil(0x10u, 0xFFFFFFF0u) == 0);
    CHECK(maintenanceSooner(MAINTENANCE_IDLE, 32) == 32);
    CHECK(maintenanceSooner(0, MAINTENANCE_IDLE) == 0);
}

namespace {
NodePrefs offgridPrefs(float freq, uint8_t repeat = 0, float home = 0.0f) {
    NodePrefs p{};
    p.freq = freq; p.bw = 62.5f; p.sf = 7; p.cr = 5; p.tx_power_dbm = 22;
    p.client_repeat = repeat; p.offgrid_home_freq = home;
    return p;
}
}  // namespace

TEST(offgrid_freq_pick, "UNIT-OFFGRID-001", "Off-grid frequency: the three allowed, nearest per band, none above sub-GHz") {
    CHECK(isOffgridFreq(433.0f) && isOffgridFreq(869.495f) && isOffgridFreq(918.0f));
    CHECK(!isOffgridFreq(869.618f) && !isOffgridFreq(869.494f) && !isOffgridFreq(910.525f));
    CHECK(isOffgridFreqKhz(869495) && !isOffgridFreqKhz(869496));
    CHECK(nearestOffgridFreqKhz(869.618f) == 869495);
    CHECK(nearestOffgridFreqKhz(868.1f) == 869495);
    CHECK(nearestOffgridFreqKhz(910.525f) == 918000);
    CHECK(nearestOffgridFreqKhz(927.875f) == 918000);
    CHECK(nearestOffgridFreqKhz(433.875f) == 433000);
    CHECK(nearestOffgridFreqKhz(150.0f) == 433000);
    CHECK(nearestOffgridFreqKhz(869.495f) == 869495);
    CHECK(nearestOffgridFreqKhz(2445.0f) == 0);
    CHECK(nearestOffgridFreqKhz(0.0f) == 0);
}
TEST(offgrid_toggle, "UNIT-OFFGRID-002", "Off-grid toggle: to the off-grid frequency and back, preset otherwise untouched") {
    NodePrefs p = offgridPrefs(869.618f);
    CHECK(!offgridActive(p));
    CHECK(offgridSet(p, true) == OFFGRID_RETUNED);
    CHECK(offgridActive(p) && p.freq == 869.495f && p.offgrid_home_freq == 869.618f);
    CHECK(p.bw == 62.5f && p.sf == 7 && p.cr == 5 && p.tx_power_dbm == 22);
    CHECK(offgridSet(p, true) == OFFGRID_UNCHANGED);
    CHECK(offgridSet(p, false) == OFFGRID_RETUNED);
    CHECK(!offgridActive(p) && p.freq == 869.618f && p.offgrid_home_freq == 0.0f && p.client_repeat == 0);
    CHECK(offgridSet(p, false) == OFFGRID_UNCHANGED);

    // Already on an off-grid frequency (the app left it there): flag only, both ways.
    p = offgridPrefs(918.0f);
    CHECK(offgridSet(p, true) == OFFGRID_SET);
    CHECK(offgridActive(p) && p.freq == 918.0f && p.offgrid_home_freq == 0.0f);
    CHECK(offgridSet(p, false) == OFFGRID_SET);
    CHECK(!offgridActive(p) && p.freq == 918.0f);

    // No off-grid frequency on 2.4 GHz: refused, nothing changes.
    p = offgridPrefs(2445.0f);
    CHECK(offgridSet(p, true) == OFFGRID_NO_BAND);
    CHECK(p.client_repeat == 0 && p.freq == 2445.0f && p.offgrid_home_freq == 0.0f);
}
TEST(offgrid_normalize, "UNIT-OFFGRID-003", "Off-grid: a repeat flag on a mesh frequency is dropped, app and CLI edits drop the home frequency") {
    // What the pre-1.17.8 device toggle left behind.
    NodePrefs p = offgridPrefs(869.618f, 1);
    CHECK(!offgridActive(p));
    CHECK(offgridNormalize(p) && p.client_repeat == 0 && p.freq == 869.618f);
    CHECK(!offgridNormalize(p));
    // Off-grid mode on is left alone, home frequency included.
    p = offgridPrefs(869.495f, 1, 869.618f);
    CHECK(!offgridNormalize(p) && offgridActive(p) && p.offgrid_home_freq == 869.618f);
    // The app turned repeat off and stayed on the off-grid frequency.
    p = offgridPrefs(869.495f, 0, 869.618f);
    offgridFreqEdited(p);
    CHECK(p.offgrid_home_freq == 0.0f && p.freq == 869.495f && p.client_repeat == 0);
    // The app moved to another off-grid frequency with repeat on: stays on, home gone.
    p = offgridPrefs(433.0f, 1, 869.618f);
    offgridFreqEdited(p);
    CHECK(offgridActive(p) && p.offgrid_home_freq == 0.0f);
    CHECK(offgridSet(p, false) == OFFGRID_SET && p.freq == 433.0f);
    // The CLI set a mesh frequency while off-grid mode was on: off, and nothing to return to.
    p = offgridPrefs(868.0f, 1, 869.618f);
    offgridFreqEdited(p);
    CHECK(p.client_repeat == 0 && p.offgrid_home_freq == 0.0f && p.freq == 868.0f);
}

TEST(charge_wait_round_trip, "UNIT-POLICY-004", "Charge wait parks repeat GPS LEDs, turns meshtimesync on, restores all") {
    NodePrefs p; initNodePrefs(&p);
    p.disable_fwd = 0; p.gps_enabled = 1; p.leds_disabled = 0; p.meshtimesync = 0;
    chargeWaitEnter(p, 1, 1000);
    CHECK(p.chargewait_active == 1);
    CHECK(p.disable_fwd == 1 && p.gps_enabled == 0 && p.leds_disabled == 1 && p.meshtimesync == 1);
    CHECK(p.chargewait_since == 1000);
    /* A second start while waiting must not overwrite what was saved. */
    chargeWaitEnter(p, 0, 2000);
    CHECK(p.chargewait_since == 1000);  // a second start keeps the first time
    CHECK(chargeWaitExit(p, 0) == 1);
    CHECK(p.chargewait_active == 0 && p.chargewait_since == 0);
    CHECK(p.disable_fwd == 0 && p.gps_enabled == 1 && p.leds_disabled == 0 && p.meshtimesync == 0);
}
TEST(charge_wait_keeps_off_settings, "UNIT-POLICY-005", "Charge wait restores settings that were already off as off") {
    NodePrefs p; initNodePrefs(&p);
    p.disable_fwd = 1; p.gps_enabled = 0; p.leds_disabled = 1; p.meshtimesync = 1;
    chargeWaitEnter(p, 0, 2000);
    CHECK(chargeWaitExit(p, 3) == 0);
    CHECK(p.disable_fwd == 1 && p.gps_enabled == 0 && p.leds_disabled == 1 && p.meshtimesync == 1);
    /* Not waiting: exit changes nothing and keeps the current buzzer mode. */
    p.disable_fwd = 0;
    CHECK(chargeWaitExit(p, 2) == 2);
    CHECK(p.disable_fwd == 0);
}
TEST(charge_wait_resume_pct, "UNIT-POLICY-006", "Charge wait ends 5 points above the threshold charge, capped at 100") {
    CHECK(chargeWaitResumePct(0) == 5);
    CHECK(chargeWaitResumePct(20) == 25);
    CHECK(chargeWaitResumePct(96) == 100);
    CHECK(chargeWaitResumePct(100) == 100);
}
TEST(charge_wait_parked_commands, "UNIT-POLICY-007", "Charge wait refuses the commands that change what it parks, nothing else") {
    for (const char *c : {"set repeat on", "set repeat off", "leds 1", "leds on", "leds off ",
                          "gps on", "gps off", "gps once", "gps period 300", "meshtimesync off"}) {
        CHECK(chargeWaitParksCommand(c));
    }
    for (const char *c : {"get repeat", "leds", "gps", "gps sync", "gps fix", "gps period",
                          "meshtimesync", "meshtimesync ", "leds ", "set leds.brightness 50", "set leds.hb off", "gps onx",
                          "chargewait off", "chargewait", "autoshutdown off"}) {
        CHECK(!chargeWaitParksCommand(c));
    }
}
TEST(charge_wait_idle, "UNIT-POLICY-008", "Charge wait idle time is known only with a start time the clock has passed") {
    CHECK(chargeWaitIdleSecs(1000, 4600) == 3600);
    CHECK(chargeWaitIdleSecs(1000, 1000) == 0);
    CHECK(chargeWaitIdleSecs(0, 4600) == 0);      // no start time
    CHECK(chargeWaitIdleSecs(5000, 4600) == 0);   // clock reads before the start
}
TEST(charge_wait_status, "UNIT-POLICY-009", "Charge wait state text for chargewait and bat") {
    NodePrefs p; initNodePrefs(&p);
    char out[48];
    p.chargewait_mv = 3400;
    chargeWaitStatus(out, sizeof(out), p, 25);
    CHECK(std::strcmp(out, "off (3400 mV)") == 0);
    p.chargewait_on = 1;
    chargeWaitStatus(out, sizeof(out), p, 25);
    CHECK(std::strcmp(out, "on, 3400 mV") == 0);
    p.chargewait_active = 1;
    chargeWaitStatus(out, sizeof(out), p, 25);
    CHECK(std::strcmp(out, "on, 3400 mV, waiting until 25%") == 0);
}
