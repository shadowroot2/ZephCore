#include "test.h"
#include <helpers/wrist_raise.h>

namespace {

/* Feed a constant reading at 50 Hz for ms; count the raises. */
int hold(struct wrist_raise *w, uint32_t *t, int32_t x, int32_t y, int32_t z, uint32_t ms)
{
    int fired = 0;
    for (uint32_t end = *t + ms; *t < end; *t += 20) {
        fired += wrist_raise_feed(w, x, y, z, *t) ? 1 : 0;
    }
    return fired;
}

} // namespace

TEST(wrist_raise_fires_once, "UNIT-UI-007", "Arm down then face up and held fires exactly once") {
    struct wrist_raise w;
    uint32_t t = 1000;
    wrist_raise_reset(&w);
    CHECK(hold(&w, &t, 1000, 0, 0, 1000) == 0);     /* arm hanging */
    CHECK(hold(&w, &t, 0, 0, -1000, 600) == 1);     /* face up, held */
    CHECK(hold(&w, &t, 0, 0, -1000, 3000) == 0);    /* still up: no repeat */
    CHECK(hold(&w, &t, 0, -1000, 0, 500) == 0);     /* down again */
    CHECK(hold(&w, &t, 0, 0, -1000, 600) == 1);
}

TEST(wrist_raise_face_down_never, "UNIT-UI-010", "The face turned down (the arm swinging back) never fires") {
    struct wrist_raise w;
    uint32_t t = 0;
    wrist_raise_reset(&w);
    CHECK(hold(&w, &t, 1000, 0, 0, 500) == 0);
    CHECK(hold(&w, &t, 0, 0, 1000, 600) == 0);
    CHECK(hold(&w, &t, 1000, 0, 0, 500) == 0);
    CHECK(hold(&w, &t, 300, 0, 950, 600) == 0);
}

TEST(wrist_raise_flat_never, "UNIT-UI-008", "A node lying flat, or tilting only a little, never fires") {
    struct wrist_raise w;
    uint32_t t = 0;
    wrist_raise_reset(&w);
    CHECK(hold(&w, &t, 0, 0, -1000, 5000) == 0);
    CHECK(hold(&w, &t, 600, 0, -800, 1000) == 0);   /* 37 degrees: not vertical */
    CHECK(hold(&w, &t, 0, 0, -1000, 1000) == 0);
}

TEST(wrist_raise_needs_hold_and_window, "UNIT-UI-009", "A glance shorter than the hold, or a slow tilt, does not fire") {
    struct wrist_raise w;
    uint32_t t = 0;
    wrist_raise_reset(&w);
    CHECK(hold(&w, &t, 1000, 0, 0, 500) == 0);
    CHECK(hold(&w, &t, 0, 0, -1000, 100) == 0);     /* up for 100 ms only */
    CHECK(hold(&w, &t, 1000, 0, 0, 500) == 0);
    /* Vertical, then 1.5 s between 45 and 60 degrees, then up: too slow. */
    CHECK(hold(&w, &t, 780, 0, -620, 1500) == 0);
    CHECK(hold(&w, &t, 0, 0, -1000, 600) == 0);
    /* A free fall reading is not a pose. */
    CHECK(hold(&w, &t, 1000, 0, 0, 500) == 0);
    CHECK(hold(&w, &t, 0, 0, -100, 600) == 0);
}
