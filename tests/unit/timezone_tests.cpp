#include "test.h"
#include <helpers/ui/ui_timezone.h>
#include <cstring>

TEST(ui_timezone_display, "UNIT-UI-002", "Display timezone labels fit E-Paper rows and local epochs stay bounded") {
    struct Zone { int16_t minutes; const char *label; };
    const Zone zones[] = {
        {0, "UTC"}, {300, "GMT+5"}, {330, "GMT+5:30"}, {345, "GMT+5:45"},
        {-210, "GMT-3:30"}, {630, "GMT+1030"}, {765, "GMT+1245"},
        {825, "GMT+1345"}, {-720, "GMT-12"}, {840, "GMT+14"},
    };
    for (const auto &zone : zones) {
        ui_set_timezone_offset_minutes(zone.minutes);
        char label[12];
        ui_timezone_format_label(label, sizeof(label));
        CHECK(std::strcmp(label, zone.label) == 0);
        CHECK(std::strlen(label) <= 8);
        const uint32_t utc = 1767225600U;
        CHECK(ui_local_epoch(utc) == utc + (int32_t)zone.minutes * 60);
        CHECK(ui_local_day_seconds(utc) == ui_local_epoch(utc) % 86400U);
    }
    ui_set_timezone_offset_minutes(-210);
    CHECK(ui_local_epoch(0) == 0);
    char tiny[1] = {'x'};
    ui_timezone_format_label(tiny, sizeof(tiny));
    CHECK(tiny[0] == 0);
    char untouched = 'x';
    ui_timezone_format_label(&untouched, 0);
    CHECK(untouched == 'x');
    ui_set_timezone_offset_minutes(300);
}

TEST(ui_clock_face, "UNIT-UI-003", "Watch face time and date are local, across midnight and a leap day") {
    struct Case { int16_t tz; uint32_t utc; const char *hhmm; const char *date; };
    const Case cases[] = {
        {0, 1796688000U, "00:00", "08.12.2026"},
        {300, 1796688000U, "05:00", "08.12.2026"},
        {300, 1796669999U, "23:59", "07.12.2026"},
        {300, 1796670000U, "00:00", "08.12.2026"},
        {-210, 1767225600U, "20:30", "31.12.2025"},
        {330, 1709164800U, "05:30", "29.02.2024"},
    };
    for (const auto &c : cases) {
        ui_set_timezone_offset_minutes(c.tz);
        char hhmm[6];
        char date[11];
        ui_format_local_clock(c.utc, hhmm, sizeof(hhmm), date, sizeof(date));
        CHECK(std::strcmp(hhmm, c.hhmm) == 0);
        CHECK(std::strcmp(date, c.date) == 0);
    }
    ui_set_timezone_offset_minutes(300);
}

TEST(ui_clock_12h, "UNIT-UI-005", "The 12-hour face: 12:00 AM at midnight, 12:00 PM at noon, no leading zero") {
    struct Case { uint32_t s; const char *text; bool pm; };
    const Case cases[] = {
        {0, "12:00", false},
        {59, "12:00", false},
        {3600 + 5 * 60, "1:05", false},
        {11 * 3600 + 59 * 60, "11:59", false},
        {12 * 3600, "12:00", true},
        {13 * 3600 + 30 * 60, "1:30", true},
        {23 * 3600 + 59 * 60, "11:59", true},
        {86400 + 9 * 3600, "9:00", false},
    };
    for (const auto &c : cases) {
        char out[6];
        bool pm = !c.pm;
        ui_format_12h(c.s, out, sizeof(out), &pm);
        CHECK(std::strcmp(out, c.text) == 0);
        CHECK(pm == c.pm);
    }
}

TEST(ui_date_format, "UNIT-UI-006", "The face's date: DD.MM.YYYY or YYYY-MM-DD, local, across midnight") {
    char d[11];
    ui_set_timezone_offset_minutes(300);
    ui_format_local_date(1796669999U, false, d, sizeof(d));
    CHECK(std::strcmp(d, "07.12.2026") == 0);
    ui_format_local_date(1796669999U, true, d, sizeof(d));
    CHECK(std::strcmp(d, "2026-12-07") == 0);
    ui_format_local_date(1796670000U, true, d, sizeof(d));
    CHECK(std::strcmp(d, "2026-12-08") == 0);
    ui_set_timezone_offset_minutes(330);
    ui_format_local_date(1709164800U, true, d, sizeof(d));
    CHECK(std::strcmp(d, "2024-02-29") == 0);
    ui_set_timezone_offset_minutes(300);
}

TEST(ui_backlight_window, "UNIT-UI-004", "Backlight times parse as H:MM or HH:MM; the window wraps midnight") {
    CHECK(ui_parse_hhmm("7:30") == 450);
    CHECK(ui_parse_hhmm("07:30") == 450);
    CHECK(ui_parse_hhmm("0:00") == 0);
    CHECK(ui_parse_hhmm("23:59") == 1439);
    const char *bad[] = {"", ":30", "7", "7:3", "7:300", "24:00", "7:60", "123:00", "7:30 ", "a:00",
                         "99999999999:00"};
    for (const char *s : bad) {
        CHECK(ui_parse_hhmm(s) == -1);
    }

    CHECK(ui_minute_in_window(0, 0, 0) && ui_minute_in_window(1000, 600, 600));
    CHECK(ui_minute_in_window(450, 450, 1320) && ui_minute_in_window(1319, 450, 1320));
    CHECK(!ui_minute_in_window(1320, 450, 1320) && !ui_minute_in_window(449, 450, 1320));
    CHECK(ui_minute_in_window(1140, 1140, 420) && ui_minute_in_window(0, 1140, 420));
    CHECK(ui_minute_in_window(419, 1140, 420));
    CHECK(!ui_minute_in_window(420, 1140, 420) && !ui_minute_in_window(1139, 1140, 420));
}

TEST(ui_night_now, "UNIT-UI-036", "Night mode: on, a window and a set clock, local [start, end) across midnight") {
    ui_set_timezone_offset_minutes(300);
    const uint32_t day = 1767225600U - 300U * 60U; /* local 2026-01-01 00:00 at UTC+5 */
    const uint16_t from = 23 * 60, to = 8 * 60;
    CHECK(ui_night_now(true, from, to, day + 23U * 3600U));
    CHECK(!ui_night_now(true, from, to, day + 23U * 3600U - 60U));
    CHECK(ui_night_now(true, from, to, day + 86400U + 8U * 3600U - 60U));
    CHECK(!ui_night_now(true, from, to, day + 86400U + 8U * 3600U));
    CHECK(ui_night_now(true, from, to, day + 3U * 3600U));
    CHECK(!ui_night_now(false, from, to, day + 23U * 3600U));
    CHECK(!ui_night_now(true, from, from, day + 23U * 3600U));
    CHECK(!ui_night_now(true, from, to, 1735689600U));
    ui_set_timezone_offset_minutes(0);
    CHECK(!ui_night_now(true, from, to, day + 23U * 3600U));
    ui_set_timezone_offset_minutes(300);
}
