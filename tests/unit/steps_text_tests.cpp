#include "test.h"
#include <helpers/steps_text.h>

#include <cstring>

TEST(steps_text_count, "UNIT-UI-031", "A step count reads with a space between thousands") {
	char buf[14];
	steps_text_count(0, buf, sizeof(buf));
	CHECK(std::strcmp(buf, "0") == 0);
	steps_text_count(999, buf, sizeof(buf));
	CHECK(std::strcmp(buf, "999") == 0);
	steps_text_count(1000, buf, sizeof(buf));
	CHECK(std::strcmp(buf, "1 000") == 0);
	steps_text_count(99000, buf, sizeof(buf));
	CHECK(std::strcmp(buf, "99 000") == 0);
	steps_text_count(4294967295U, buf, sizeof(buf));
	CHECK(std::strcmp(buf, "4 294 967 295") == 0);
	char small[4];
	steps_text_count(99000, small, sizeof(small));
	CHECK(std::strcmp(small, "99") == 0);	/* cut short, never a trailing space */
}

TEST(steps_text_word, "UNIT-UI-032", "The noun after a step count agrees with it") {
	CHECK(std::strcmp(steps_text_word(1), "шаг") == 0);
	CHECK(std::strcmp(steps_text_word(21), "шаг") == 0);
	CHECK(std::strcmp(steps_text_word(101), "шаг") == 0);
	CHECK(std::strcmp(steps_text_word(2), "шага") == 0);
	CHECK(std::strcmp(steps_text_word(34), "шага") == 0);
	CHECK(std::strcmp(steps_text_word(0), "шагов") == 0);
	CHECK(std::strcmp(steps_text_word(5), "шагов") == 0);
	CHECK(std::strcmp(steps_text_word(10), "шагов") == 0);
	CHECK(std::strcmp(steps_text_word(11), "шагов") == 0);
	CHECK(std::strcmp(steps_text_word(12), "шагов") == 0);
	CHECK(std::strcmp(steps_text_word(14), "шагов") == 0);
	CHECK(std::strcmp(steps_text_word(111), "шагов") == 0);
	CHECK(std::strcmp(steps_text_word(99000), "шагов") == 0);
}
