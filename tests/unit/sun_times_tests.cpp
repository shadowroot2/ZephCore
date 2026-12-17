#include "test.h"
#include <helpers/sun_times.h>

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
