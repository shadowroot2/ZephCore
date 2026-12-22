#include "test.h"
#include <helpers/sun_times.h>
#include <helpers/sun_notice.h>

namespace {

/* Noon UTC of a date, as a local epoch the same day for the zones below. */
constexpr uint32_t day_epoch(uint32_t days_since_1970) { return days_since_1970 * 86400U + 43200U; }

constexpr uint32_t JUN_21_2026 = 20625U;
constexpr uint32_t DEC_21_2026 = 20808U;
constexpr uint32_t JUL_04_2026 = 20638U;
constexpr uint32_t JAN_01_2026 = 20454U;

bool near(uint16_t got, int want) { return got >= want - 3 && got <= want + 3; }

} // namespace

TEST(sun_times_cities, "UNIT-UI-024", "Sunrise and sunset in local time match the almanac within 3 min") {
    struct Case { uint32_t day; int16_t tz; double lat, lon; int rise, set; };
    const Case cases[] = {
        {JUN_21_2026, 180, 55.7558, 37.6173, 3 * 60 + 44, 21 * 60 + 18},   /* Moscow */
        {DEC_21_2026, 180, 55.7558, 37.6173, 8 * 60 + 58, 15 * 60 + 57},
        {DEC_21_2026, 0, 51.5074, -0.1278, 8 * 60 + 4, 15 * 60 + 53},      /* London */
        {JUL_04_2026, -240, 40.7128, -74.0060, 5 * 60 + 29, 20 * 60 + 31}, /* New York */
        {JAN_01_2026, 660, -33.8688, 151.2093, 5 * 60 + 47, 20 * 60 + 9}, /* Sydney */
    };
    for (const auto &c : cases) {
        uint16_t rise = 0, set = 0;

        CHECK(sun_times(day_epoch(c.day), c.tz, c.lat, c.lon, &rise, &set) == SUN_RISES_SETS);
        CHECK(near(rise, c.rise));
        CHECK(near(set, c.set));
    }
}

TEST(sun_times_polar, "UNIT-UI-025", "Beyond the polar circle: polar night in December, polar day in June") {
    uint16_t rise = 0, set = 0;

    CHECK(sun_times(day_epoch(DEC_21_2026), 180, 68.97, 33.07, &rise, &set) == SUN_POLAR_NIGHT);
    CHECK(sun_times(day_epoch(JUN_21_2026), 180, 68.97, 33.07, &rise, &set) == SUN_POLAR_DAY);
}

TEST(sun_notice_ticks, "UNIT-UI-034", "Sunrise and sunset notices fire once as the clock passes them, never at boot or on a jump") {
    /* Moscow, 21 Dec 2026: sunrise about 08:58, sunset about 15:57 local. */
    const int16_t tz = 180;
    const double lat = 55.7558, lon = 37.6173;
    const uint32_t midnight = DEC_21_2026 * 86400U;
    struct sun_notice n = {};
    uint16_t rise = 0, set = 0;
    unsigned rises = 0, sets = 0;

    /* A day ticked every 5 s: one sunrise, one sunset, at their minutes. */
    for (uint32_t t = midnight; t < midnight + 86400U; t += 5) {
        enum sun_event e = sun_notice_tick(&n, t, tz, lat, lon, &rise, &set);
        uint32_t min = (t - midnight) / 60U;

        if (e == SUN_EVENT_RISE) {
            rises++;
            CHECK(min == rise);
            CHECK(near(rise, 8 * 60 + 58));
        } else if (e == SUN_EVENT_SET) {
            sets++;
            CHECK(min == set);
            CHECK(near(set, 15 * 60 + 57));
        }
    }
    CHECK(rises == 1);
    CHECK(sets == 1);

    /* The first tick after sunrise: nothing (a boot). */
    struct sun_notice boot = {};
    CHECK(sun_notice_tick(&boot, midnight + 9 * 3600, tz, lat, lon, &rise, &set) == SUN_EVENT_NONE);
    CHECK(sun_notice_tick(&boot, midnight + 9 * 3600 + 5, tz, lat, lon, &rise, &set) == SUN_EVENT_NONE);

    /* A clock set forward over sunset: nothing; back over it: nothing. */
    struct sun_notice jump = {};
    sun_notice_tick(&jump, midnight + 12 * 3600, tz, lat, lon, &rise, &set);
    CHECK(sun_notice_tick(&jump, midnight + 17 * 3600, tz, lat, lon, &rise, &set) == SUN_EVENT_NONE);
    CHECK(sun_notice_tick(&jump, midnight + 15 * 3600, tz, lat, lon, &rise, &set) == SUN_EVENT_NONE);
    CHECK(sun_notice_tick(&jump, midnight + 17 * 3600, tz, lat, lon, &rise, &set) == SUN_EVENT_NONE);

    /* A gap of up to 10 min still reports the sunset it crossed. */
    struct sun_notice gap = {};
    sun_notice_tick(&gap, midnight + 15 * 3600 + 50 * 60, tz, lat, lon, &rise, &set);
    CHECK(sun_notice_tick(&gap, midnight + 16 * 3600, tz, lat, lon, &rise, &set) == SUN_EVENT_SET);

    /* Polar night: no notices all day. */
    struct sun_notice polar = {};
    unsigned any = 0;
    for (uint32_t t = midnight; t < midnight + 86400U; t += 60) {
        any += sun_notice_tick(&polar, t, tz, 68.97, 33.07, &rise, &set) != SUN_EVENT_NONE;
    }
    CHECK(any == 0);
}
