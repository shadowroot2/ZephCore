/* SPDX-License-Identifier: MIT */
#pragma once

/*
 * The server roles' alerts group (`alerts.group`): a public "#name", whose key
 * derives from the name, or a private bare name that carries its own 16-byte
 * key. No clock, no heap, no storage.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "JoinToken.h"

#define ALERT_GROUP_NAME_SIZE 32

/* `arg` (`len` bytes, a leading '#' ignored) in its stored form: "#name" when
 * public, the bare name when private. False when it is empty, does not fit
 * with its '#' or holds a line break. */
static inline bool alert_group_form(const char *arg, size_t len, bool is_private,
				    char out[ALERT_GROUP_NAME_SIZE])
{
	size_t o = 0;

	if (len > 0 && arg[0] == '#') {
		arg++;
		len--;
	}
	if (len == 0 || len + (is_private ? 0U : 1U) >= ALERT_GROUP_NAME_SIZE) {
		return false;
	}
	for (size_t i = 0; i < len; i++) {
		if (arg[i] == '\r' || arg[i] == '\n' || arg[i] == '\0') {
			return false;
		}
	}
	memset(out, 0, ALERT_GROUP_NAME_SIZE);
	if (!is_private) {
		out[o++] = '#';
	}
	memcpy(out + o, arg, len);
	return true;
}

/* A ZJ1 join token as a group: 1 private (`key` set), 2 public, 0 bad. */
static inline int alert_group_from_token(const char *token, char out[ALERT_GROUP_NAME_SIZE],
					 uint8_t key[JOIN_TOKEN_KEY_LEN])
{
	char name[JOIN_TOKEN_NAME_MAX + 1];
	int kind = join_token_decode(token, name, sizeof(name), key);

	if (kind == 0 || !alert_group_form(name, strlen(name), kind == 1, out)) {
		return 0;
	}
	return kind;
}
