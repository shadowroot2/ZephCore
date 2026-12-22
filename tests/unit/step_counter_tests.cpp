#include "test.h"
#include <helpers/step_counter.h>

#include <cmath>
#include <vector>

namespace {

const double PI = 3.14159265358979323846;

/* A swinging wrist at 50 Hz for ms: gravity on z, the magnitude rising and
 * falling by amp_mg once a period_ms. The steps counted. */
uint32_t walk(struct step_counter *c, uint32_t *t, uint32_t period_ms, int32_t amp_mg, uint32_t ms)
{
	uint32_t steps = 0;
	for (uint32_t end = *t + ms; *t < end; *t += 20) {
		double s = std::sin(2 * PI * (double)(*t % period_ms) / period_ms);
		int32_t z = -1000 - (int32_t)(amp_mg * s);
		steps += step_counter_feed(c, 120, -80, z, *t);
	}
	return steps;
}

/* Bumps of amp_mg, 240 ms wide, at the given times from *t, then still
 * until ms. */
uint32_t bumps(struct step_counter *c, uint32_t *t, const std::vector<uint32_t> &at, int32_t amp_mg,
	       uint32_t ms)
{
	uint32_t steps = 0;
	uint32_t start = *t;
	for (uint32_t end = *t + ms; *t < end; *t += 20) {
		double m = 1000;
		for (uint32_t a : at) {
			double dt = (double)(*t - start) - a;
			if (dt > -120 && dt < 120) {
				m += amp_mg * 0.5 * (1 + std::cos(PI * dt / 120));
			}
		}
		steps += step_counter_feed(c, 0, 0, -(int32_t)m, *t);
	}
	return steps;
}

} // namespace

TEST(step_counter_walk, "UNIT-UI-026", "A walk counts each step, its first run included") {
	struct step_counter c;
	uint32_t t = 5000;
	step_counter_reset(&c);
	uint32_t n = walk(&c, &t, 550, 400, 55000);	/* 100 steps */
	CHECK(n >= 98 && n <= 100);
	n = walk(&c, &t, 1200, 250, 24000);		/* a slow walk, 20 steps */
	CHECK(n >= 19 && n <= 20);
}

TEST(step_counter_run, "UNIT-UI-027", "A run, three steps a second, counts each step") {
	struct step_counter c;
	uint32_t t = 0;
	step_counter_reset(&c);
	uint32_t n = walk(&c, &t, 333, 900, 30000);	/* 90 steps */
	CHECK(n >= 88 && n <= 90);
}

TEST(step_counter_still, "UNIT-UI-028", "A node at rest, a short burst, or a shake count nothing") {
	struct step_counter c;
	uint32_t t = 0;
	step_counter_reset(&c);
	CHECK(walk(&c, &t, 550, 40, 10000) == 0);	/* sensor noise */
	CHECK(walk(&c, &t, 550, 400, 550 * 6) == 0);	/* 6 steps, then stop */
	CHECK(walk(&c, &t, 550, 0, 5000) == 0);
	CHECK(walk(&c, &t, 100, 600, 10000) == 0);	/* 10 Hz shaking */
	CHECK(walk(&c, &t, 550, 0, 5000) == 0);
	CHECK(walk(&c, &t, 550, 400, 550 * 20) >= 19);	/* a walk still counts */
}

TEST(step_counter_irregular, "UNIT-UI-029", "Arm movements at uneven intervals count nothing") {
	struct step_counter c;
	uint32_t t = 0;
	step_counter_reset(&c);
	CHECK(bumps(&c, &t, { 200, 500, 1500, 1900, 3200, 3600, 4300, 5800, 6200, 7400, 7800, 9000,
			      9400, 10600 }, 500, 12000) == 0);
}

TEST(step_counter_pause_and_double, "UNIT-UI-030", "A pause ends a walk; two peaks in one step count once") {
	struct step_counter c;
	uint32_t t = 0;
	step_counter_reset(&c);
	std::vector<uint32_t> at;
	for (uint32_t i = 0; i < 12; i++) {
		at.push_back(300 + i * 600);
	}
	for (uint32_t i = 0; i < 12; i++) {
		at.push_back(300 + 12 * 600 + 3000 + i * 600);	/* 3 s stop, 12 more */
	}
	CHECK(bumps(&c, &t, at, 400, 300 + 24 * 600 + 4000) == 24);

	std::vector<uint32_t> dbl;
	for (uint32_t i = 0; i < 16; i++) {
		dbl.push_back(300 + i * 600);
		dbl.push_back(300 + i * 600 + 200);		/* heel, then toe */
	}
	step_counter_reset(&c);
	CHECK(bumps(&c, &t, dbl, 400, 300 + 16 * 600 + 1000) == 16);
}

TEST(step_counter_floating, "UNIT-UI-033", "The threshold floats: a weak walk counts, a strong step's second peak does not") {
	struct step_counter c;
	uint32_t t = 0;
	step_counter_reset(&c);
	/* 100 mg either way: under a fixed 120 mg threshold. */
	uint32_t n = walk(&c, &t, 550, 100, 55000);
	CHECK(n >= 98 && n <= 100);

	/* A pocket: 1.5 g a step, then a bump of half that, 85 steps. */
	std::vector<uint32_t> at;
	for (uint32_t i = 0; i < 85; i++) {
		at.push_back(150 + i * 700);
		at.push_back(450 + i * 700);
	}
	step_counter_reset(&c);
	t = 0;
	uint32_t total = 0;
	uint32_t start = t;
	for (uint32_t end = t + 85 * 700; t < end; t += 20) {
		double m = 1000;
		for (size_t k = 0; k < at.size(); k++) {
			double dt = (double)(t - start) - at[k];
			if (dt > -120 && dt < 120) {
				m += (k % 2 ? 750 : 1500) * 0.5 * (1 + std::cos(PI * dt / 120));
			}
		}
		total += step_counter_feed(&c, 0, 0, -(int32_t)m, t);
	}
	CHECK(total >= 84 && total <= 86);

	/* Shaking at 10 Hz, 1 g either way: no step. */
	CHECK(walk(&c, &t, 100, 1000, 20000) == 0);
}
