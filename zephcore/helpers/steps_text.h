/* SPDX-License-Identifier: MIT */
#pragma once

/* A step count as the watch shows it: "99 000" and the noun after it. */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* The count with a space between thousands, "99 000"; out holds 14 bytes. */
static inline void steps_text_count(uint32_t n, char *out, size_t cap)
{
	char digits[11];
	int len = snprintf(digits, sizeof(digits), "%lu", (unsigned long)n);
	size_t o = 0;

	for (int i = 0; i < len && o + 1 < cap; i++) {
		if (i > 0 && (len - i) % 3 == 0) {
			if (o + 2 >= cap) {
				break;
			}
			out[o++] = ' ';
		}
		out[o++] = digits[i];
	}
	if (cap > 0) {
		out[o] = '\0';
	}
}

/* The noun after a count: 1 шаг, 2 шага, 5 шагов, 11 шагов, 21 шаг. */
static inline const char *steps_text_word(uint32_t n)
{
	uint32_t d10 = n % 10U;
	uint32_t d100 = n % 100U;

	if (d10 == 1U && d100 != 11U) {
		return "шаг";
	}
	if (d10 >= 2U && d10 <= 4U && (d100 < 12U || d100 > 14U)) {
		return "шага";
	}
	return "шагов";
}
