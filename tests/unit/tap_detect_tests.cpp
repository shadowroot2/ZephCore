#include "test.h"
#include <helpers/tap_detect.h>

namespace {

/* 400 Hz: 2.5 ms per sample, timestamps in whole ms. */
struct feeder {
    struct tap_detect d;
    uint32_t us = 1000000;
    int knocks = 0;
    int doubles = 0;

    feeder() { tap_detect_reset(&d); }
    void sample(int32_t z)
    {
        enum tap_event e = tap_detect_feed(&d, 0, 0, z, us / 1000);
        knocks += e == TAP_KNOCK ? 1 : 0;
        doubles += e == TAP_DOUBLE ? 1 : 0;
        us += 2500;
    }
    void still(uint32_t ms)
    {
        for (uint32_t end = us + ms * 1000; us < end;) {
            sample(-1000);
        }
    }
    /* A knock: a spike that rings for 20 ms. */
    void knock(int32_t mg = 2000)
    {
        for (int i = 0; i < 8; i++) {
            sample(i % 2 == 0 ? -1000 + mg : -1000 - mg / 2);
        }
    }
};

} // namespace

TEST(tap_double_fires, "UNIT-UI-011", "Two knocks 200 ms apart, quiet around them, are one double tap") {
    feeder f;
    f.still(500);
    f.knock();
    f.still(200);
    f.knock();
    f.still(500);
    CHECK(f.doubles == 1);
    CHECK(f.knocks == 2);
}

TEST(tap_weak_second, "UNIT-UI-015", "The second knock needs only half the threshold, the first the whole") {
    feeder f;
    f.still(500);
    f.knock();
    f.still(300);
    f.knock(600);       /* a 900 mg jump */
    f.still(500);
    CHECK(f.doubles == 1);
    f.still(500);
    f.knock(600);
    f.still(300);
    f.knock();
    f.still(500);
    CHECK(f.doubles == 1);
}

TEST(tap_rising_knock, "UNIT-UI-016", "A knock that rises over two samples still starts a pair") {
    feeder f;
    f.still(500);
    f.sample(-1000 + 800);
    f.knock(2800);
    f.still(200);
    f.sample(-1000 + 500);
    f.knock();
    f.still(500);
    CHECK(f.doubles == 1);
}

TEST(tap_face_up_only, "UNIT-UI-017", "A pair with the face not up is no double tap") {
    feeder f;
    for (uint32_t end = f.us + 1000 * 1000; f.us < end;) {
        f.sample(0);                 /* the face vertical */
    }
    for (int i = 0; i < 8; i++) {
        f.sample(i % 2 == 0 ? 2000 : -1000);
    }
    for (uint32_t end = f.us + 200 * 1000; f.us < end;) {
        f.sample(0);
    }
    for (int i = 0; i < 8; i++) {
        f.sample(i % 2 == 0 ? 2000 : -1000);
    }
    for (uint32_t end = f.us + 1000 * 1000; f.us < end;) {
        f.sample(0);
    }
    CHECK(f.doubles == 0);
}

TEST(tap_single_and_slow_never, "UNIT-UI-012", "One knock, or two too far apart, is no double tap") {
    feeder f;
    f.still(500);
    f.knock();
    f.still(1000);
    CHECK(f.doubles == 0);
    f.knock();
    f.still(500);
    f.knock();
    f.still(600);
    CHECK(f.doubles == 0);
    CHECK(f.knocks == 3);
}

TEST(tap_ringing_and_soft, "UNIT-UI-013", "A knock's ringing or a soft bump is no double tap") {
    feeder f;
    f.still(500);
    f.knock();
    f.knock();          /* back to back: still the same knock */
    f.still(1000);
    CHECK(f.doubles == 0);
    f.knock(800);       /* below the threshold */
    f.still(200);
    f.knock(800);
    f.still(1000);
    CHECK(f.knocks == 1);
    CHECK(f.doubles == 0);
}

TEST(tap_series_never, "UNIT-UI-014", "A burst of three, steps or shaking without quiet around a pair never fire") {
    feeder f;
    f.still(500);
    for (int i = 0; i < 3; i++) {   /* three knocks 150 ms apart */
        f.knock();
        f.still(130);
    }
    f.still(1000);
    CHECK(f.doubles == 0);
    for (int i = 0; i < 12; i++) {  /* a knock every 300 ms */
        f.knock();
        f.still(280);
    }
    f.still(1000);
    CHECK(f.doubles == 0);
    for (int i = 0; i < 12; i++) {  /* a knock every 200 ms */
        f.knock();
        f.still(180);
    }
    f.still(1000);
    CHECK(f.doubles == 0);
    for (int i = 0; i < 4; i++) {   /* dancing: soft jumps, then a pair */
        f.knock(600);
        f.still(130);
    }
    f.knock();
    f.still(200);
    f.knock();
    f.still(1000);
    CHECK(f.doubles == 0);
    f.knock();                       /* quiet again: a real double tap */
    f.still(200);
    f.knock();
    f.still(500);
    CHECK(f.doubles == 1);
}
