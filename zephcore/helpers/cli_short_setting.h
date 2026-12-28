/*
 * SPDX-License-Identifier: MIT
 * ZephCore cli_short_setting - on/off settings as short CLI commands
 *
 * Bare "<key>" reads a setting and "<key> <value>" writes it; the line is
 * rewritten to "get <key>" / "set <key> <value>" for the get/set handlers.
 * "get <key>" and "set <key> ..." are not commands.
 */

#pragma once

#include <stddef.h>
#include <stdio.h>
#include <string.h>

enum cli_short_result {
	CLI_SHORT_NONE,      /* not this key: line unchanged */
	CLI_SHORT_REWRITTEN, /* out holds the get/set line */
	CLI_SHORT_OLD_FORM,  /* "get <key>" / "set <key> ...": refuse it */
};

static inline bool cli_short_key_at(const char *line, const char *key)
{
	const size_t n = strlen(key);

	return strncmp(line, key, n) == 0 && (line[n] == '\0' || line[n] == ' ');
}

static inline cli_short_result cli_short_setting(const char *line, const char *key,
						 char *out, size_t cap)
{
	if ((strncmp(line, "get ", 4) == 0 || strncmp(line, "set ", 4) == 0) &&
	    cli_short_key_at(line + 4, key)) {
		return CLI_SHORT_OLD_FORM;
	}
	if (!cli_short_key_at(line, key)) {
		return CLI_SHORT_NONE;
	}
	const int len = snprintf(out, cap, "%s %s", line[strlen(key)] ? "set" : "get", line);

	return len > 0 && (size_t)len < cap ? CLI_SHORT_REWRITTEN : CLI_SHORT_NONE;
}

/* `buzz [on|off|vibrate|sound]`: the short command of the `buzzer` setting (companion and
 * room server). */
static inline cli_short_result cli_buzz_command(const char *line, char *out, size_t cap)
{
	if (strcmp(line, "get buzzer") == 0 || strcmp(line, "set buzzer") == 0 ||
	    strncmp(line, "set buzzer ", 11) == 0) {
		return CLI_SHORT_OLD_FORM;
	}
	if (strcmp(line, "buzz") != 0 && strcmp(line, "buzz on") != 0 && strcmp(line, "buzz off") != 0 &&
	    strcmp(line, "buzz vibrate") != 0 && strcmp(line, "buzz sound") != 0) {
		return CLI_SHORT_NONE;
	}
	const int len = snprintf(out, cap, "%s buzzer%s", line[4] ? "set" : "get", line + 4);

	return len > 0 && (size_t)len < cap ? CLI_SHORT_REWRITTEN : CLI_SHORT_NONE;
}
