#include "test.h"
#include <helpers/alarm_rules.h>

namespace {

/* 2026-12-14, a Monday, 00:00 local. */
constexpr uint32_t MONDAY = 1797206400U;

} // namespace

TEST(alarm_weekday, "UNIT-UI-018", "Weekdays count from Monday; 1970-01-01 was a Thursday") {
    CHECK(alarm_weekday(0) == 3);
    CHECK(alarm_weekday(MONDAY) == 0);
    CHECK(alarm_weekday(MONDAY + 6 * 86400U + 86399U) == 6);
    CHECK(alarm_weekday(MONDAY + 7 * 86400U) == 0);
}

TEST(alarm_due_minute, "UNIT-UI-019", "An alarm rings once as a tick passes its minute, on its days only") {
    uint32_t at = MONDAY + 7 * 3600U + 30 * 60U;    /* Monday 7:30 */

    CHECK(!alarm_due(450, ALARM_DAYS_ONCE, at - 10, at - 5));
    CHECK(alarm_due(450, ALARM_DAYS_ONCE, at - 5, at));
    CHECK(alarm_due(450, ALARM_DAYS_ONCE, at - 3, at + 2));
    CHECK(!alarm_due(450, ALARM_DAYS_ONCE, at, at + 5));          /* already rung */
    CHECK(alarm_due(450, ALARM_DAYS_WEEKDAYS, at - 5, at));
    CHECK(!alarm_due(450, ALARM_DAYS_WEEKENDS, at - 5, at));
    CHECK(alarm_due(450, ALARM_DAYS_WEEKENDS, at + 5 * 86400U - 5, at + 5 * 86400U)); /* Saturday */
    CHECK(alarm_due(450, 1U << 0, at - 5, at));                    /* mo */
    CHECK(!alarm_due(450, 1U << 1, at - 5, at));                   /* tu */
}

TEST(alarm_due_edges, "UNIT-UI-020", "Midnight crossing counts the day before; a clock jump rings nothing") {
    uint32_t midnight = MONDAY + 86400U;                            /* Tuesday 0:00 */

    /* 23:59 Monday, the tick lands on Tuesday. */
    CHECK(alarm_due(1439, 1U << 0, midnight - 65, midnight + 5));
    CHECK(!alarm_due(1439, 1U << 1, midnight - 65, midnight + 5));
    /* 0:00 Tuesday. */
    CHECK(alarm_due(0, 1U << 1, midnight - 5, midnight));
    CHECK(!alarm_due(0, 1U << 0, midnight - 5, midnight));
    /* The clock set forward over it, or moved back. */
    CHECK(!alarm_due(0, ALARM_DAYS_DAILY, midnight - ALARM_CATCH_UP_S - 1, midnight));
    CHECK(alarm_due(0, ALARM_DAYS_DAILY, midnight - ALARM_CATCH_UP_S, midnight));
    CHECK(!alarm_due(0, ALARM_DAYS_DAILY, midnight + 60, midnight));
}

TEST(alarm_days_text, "UNIT-UI-021", "Repeat steps the presets and reads/writes the CLI forms") {
    CHECK(alarm_days_next(ALARM_DAYS_ONCE) == ALARM_DAYS_DAILY);
    CHECK(alarm_days_next(ALARM_DAYS_DAILY) == ALARM_DAYS_WEEKDAYS);
    CHECK(alarm_days_next(ALARM_DAYS_WEEKDAYS) == ALARM_DAYS_WEEKENDS);
    CHECK(alarm_days_next(ALARM_DAYS_WEEKENDS) == ALARM_DAYS_ONCE);
    CHECK(alarm_days_next(0x15) == ALARM_DAYS_ONCE);

    char buf[24];
    alarm_days_format(ALARM_DAYS_WEEKDAYS, buf, sizeof(buf));
    CHECK(std::strcmp(buf, "weekdays") == 0);
    alarm_days_format(0x15, buf, sizeof(buf));
    CHECK(std::strcmp(buf, "mo,we,fr") == 0);
    alarm_days_format(0x7E, buf, sizeof(buf));
    CHECK(std::strcmp(buf, "tu,we,th,fr,sa,su") == 0);

    CHECK(alarm_days_parse("once") == ALARM_DAYS_ONCE);
    CHECK(alarm_days_parse("daily") == ALARM_DAYS_DAILY);
    CHECK(alarm_days_parse("mo,we,fr") == 0x15);
    CHECK(alarm_days_parse("su") == 0x40);
    CHECK(alarm_days_parse("mo,xx") == -1);
    CHECK(alarm_days_parse("monday") == -1);
    CHECK(alarm_days_parse("") == -1);
}
