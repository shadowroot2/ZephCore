/*
 * ZephCore - the time in words, and the sound of a word
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The order of WORDS in tools/voice_clock/make_voice.py. 0..20 are themselves. */
enum voice_word {
	VOICE_20 = 20,
	VOICE_CHAS,
	VOICE_CHASA,
	VOICE_CHASOV,
	VOICE_HOUR_WORDS,	/* a full hour needs no more */
	VOICE_30 = VOICE_HOUR_WORDS,
	VOICE_40,
	VOICE_50,
	VOICE_60,
	VOICE_70,
	VOICE_80,
	VOICE_90,
	VOICE_100,
	VOICE_ODNA,
	VOICE_DVE,
	VOICE_MINUTA,
	VOICE_MINUTY,
	VOICE_MINUT,
	VOICE_PROCENT,
	VOICE_PROCENTA,
	VOICE_PROCENTOV,
	VOICE_UNSET,
	VOICE_TOGGLE,		/* the order of enum buzzer_toggle */
	VOICE_ON = VOICE_TOGGLE + 4,
	VOICE_OFF,
	VOICE_WORDS
};

/* Two for the number and one for the unit, twice. */
#define VOICE_PHRASE_MAX 6

/* n (0..100), then its unit; the three forms follow each other from unit. */
static inline int voice_number(int n, bool feminine, uint8_t unit, uint8_t *out)
{
	int count = 0;
	int last = n;

	if (n > 20) {
		out[count++] = (uint8_t)(n < 30 ? VOICE_20 : VOICE_30 + n / 10 - 3);
		last = n % 10;
	}
	if (last != 0 || n == 0) {
		out[count++] = (uint8_t)(feminine && (last == 1 || last == 2) ? VOICE_ODNA + last - 1 : last);
	}
	out[count++] = (uint8_t)(unit + (last == 1 ? 0 : last >= 2 && last <= 4 ? 1 : 2));
	return count;
}

/* The words of a minute of the day; a full hour has no minutes. */
static inline int voice_time(int minute_of_day, uint8_t out[VOICE_PHRASE_MAX])
{
	int count = voice_number(minute_of_day / 60, false, VOICE_CHAS, out);

	if (minute_of_day % 60 != 0) {
		count += voice_number(minute_of_day % 60, true, VOICE_MINUTA, out + count);
	}
	return count;
}

/* A charge in percent, 0..100. */
static inline int voice_percent(int pct, uint8_t out[VOICE_PHRASE_MAX])
{
	return voice_number(pct, false, VOICE_PROCENT, out);
}

/* IMA ADPCM decoder state; zero at the start of a word. */
struct voice_adpcm {
	int32_t pred;
	int32_t index;
};

static inline int16_t voice_adpcm_step(struct voice_adpcm *s, uint8_t code)
{
	static const int16_t steps[89] = {
		7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
		73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449,
		494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272,
		2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
		11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
	};
	static const int8_t index_step[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
	int32_t step = steps[s->index];
	int32_t diff = step >> 3;

	diff += (code & 4) ? step : 0;
	diff += (code & 2) ? step >> 1 : 0;
	diff += (code & 1) ? step >> 2 : 0;
	s->pred += (code & 8) ? -diff : diff;
	s->pred = s->pred > 32767 ? 32767 : s->pred < -32768 ? -32768 : s->pred;
	s->index += index_step[code & 7];
	s->index = s->index < 0 ? 0 : s->index > 88 ? 88 : s->index;
	return (int16_t)s->pred;
}

/* The player (voice_clock.c), used by buzzer.c only, which owns the amplifier
 * and serializes the calls. done runs in an interrupt after the last word. */
void voice_pwm_start(const uint8_t *words, int count, void (*done)(void));
/* Silences the pin and gives it back to the buzzer's PWM. */
void voice_pwm_stop(void);

#ifdef __cplusplus
}
#endif
