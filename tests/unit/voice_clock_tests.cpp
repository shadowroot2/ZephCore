#include "test.h"
#include <helpers/ui/voice_clock.h>

#include <string>

namespace {

const char *const WORDS[VOICE_WORDS] = {
	"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16", "17", "18",
	"19", "20", "час", "часа", "часов", "30", "40", "50", "60", "70", "80", "90", "100",
	"одна", "две", "минута", "минуты", "минут", "процент", "процента", "процентов", "?",
	"трекинг", "звук", "свет", "джи-пи-эс", "включён", "выключен",
};

std::string say(int h, int m)
{
	uint8_t w[VOICE_PHRASE_MAX];
	int n = voice_time(h * 60 + m, w);
	std::string s;
	for (int i = 0; i < n; i++) {
		s += (i ? " " : "") + std::string(WORDS[w[i]]);
	}
	return s;
}

std::string percent(int pct)
{
	uint8_t w[VOICE_PHRASE_MAX];
	int n = voice_percent(pct, w);
	std::string s;
	for (int i = 0; i < n; i++) {
		s += (i ? " " : "") + std::string(WORDS[w[i]]);
	}
	return s;
}

}  // namespace

TEST(voice_time_words, "UNIT-VOICE-001", "the time in Russian words, with its number and gender") {
	CHECK(say(7, 30) == "7 часов 30 минут");
	CHECK(say(0, 0) == "0 часов");
	CHECK(say(1, 1) == "1 час одна минута");
	CHECK(say(2, 2) == "2 часа две минуты");
	CHECK(say(11, 11) == "11 часов 11 минут");
	CHECK(say(12, 14) == "12 часов 14 минут");
	CHECK(say(20, 20) == "20 часов 20 минут");
	CHECK(say(21, 41) == "20 1 час 40 одна минута");
	CHECK(say(22, 52) == "20 2 часа 50 две минуты");
	CHECK(say(23, 59) == "20 3 часа 50 9 минут");
}

TEST(voice_time_bounds, "UNIT-VOICE-002", "every minute of a day fits the phrase and names real words") {
	for (int t = 0; t < 24 * 60; t++) {
		uint8_t w[VOICE_PHRASE_MAX];
		int n = voice_time(t, w);
		CHECK(n >= 2 && n <= VOICE_PHRASE_MAX);
		for (int i = 0; i < n; i++) {
			CHECK(w[i] < (t % 60 == 0 ? VOICE_HOUR_WORDS : VOICE_UNSET));
		}
	}
}

TEST(voice_percent_words, "UNIT-VOICE-004", "the charge in Russian words, 0 to 100") {
	CHECK(percent(0) == "0 процентов");
	CHECK(percent(1) == "1 процент");
	CHECK(percent(11) == "11 процентов");
	CHECK(percent(22) == "20 2 процента");
	CHECK(percent(60) == "60 процентов");
	CHECK(percent(71) == "70 1 процент");
	CHECK(percent(85) == "80 5 процентов");
	CHECK(percent(94) == "90 4 процента");
	CHECK(percent(100) == "100 процентов");
}

TEST(voice_adpcm_decode, "UNIT-VOICE-003", "the ADPCM decoder steps, saturates and keeps its index in range") {
	voice_adpcm s = {};
	CHECK(voice_adpcm_step(&s, 7) == 11 && s.index == 8);
	CHECK(voice_adpcm_step(&s, 8) == 9 && s.index == 7);
	for (int i = 0; i < 100; i++) {
		voice_adpcm_step(&s, 7);
	}
	CHECK(s.pred == 32767 && s.index == 88);
	for (int i = 0; i < 100; i++) {
		voice_adpcm_step(&s, 15);
	}
	CHECK(s.pred == -32768 && s.index == 88);
	for (int i = 0; i < 100; i++) {
		voice_adpcm_step(&s, 0);
	}
	CHECK(s.index == 0);
}
