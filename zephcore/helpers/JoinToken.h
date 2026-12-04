/* SPDX-License-Identifier: MIT */
#pragma once

/*
 * ZJ1 join tokens — one pasteable slip of "group name + channel key" for
 * `tracking join`. Body is "name\0key" (16-byte key) for a private group, or
 * bare "name\0" for a public one whose key derives from the name. Either way
 * the body is scrambled with a fixed mask, guarded by a CRC-16 and packed
 * into a 32-char alphabet:
 *
 *   ZJ1<base32(scramble(body) + crc16)>
 *
 * Scrambling hides the key from a glance, not from anyone holding the
 * firmware — the trust boundary is the phone chat that carries the slip.
 * The CRC only catches typos and truncation.
 */

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define JOIN_TOKEN_PREFIX	"ZJ1"
#define JOIN_TOKEN_NAME_MAX	31
#define JOIN_TOKEN_KEY_LEN	16

static const uint8_t join_token_mask[JOIN_TOKEN_KEY_LEN] = {
	0x7a, 0x23, 0xd1, 0x5e, 0xa9, 0x44, 0x08, 0xf6,
	0x3b, 0xc7, 0x61, 0x92, 0xe4, 0x1d, 0xb0, 0x58
};

/* 32 unambiguous characters: no I, L, O or U. */
static const char join_token_b32_alphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

static inline uint16_t join_token_crc16(const uint8_t *p, size_t n)
{
	uint16_t crc = 0xffff;

	for (size_t i = 0; i < n; i++) {
		crc ^= (uint16_t)p[i] << 8;
		for (int b = 0; b < 8; b++) {
			crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021)
					    : (uint16_t)(crc << 1);
		}
	}
	return crc;
}

/* Writes base32 of `n` bytes; returns the length, 0 when `out` is too small. */
static inline int join_token_b32_encode(const uint8_t *in, size_t n,
					char *out, size_t out_len)
{
	size_t need = (n * 8 + 4) / 5;
	unsigned bits = 0, val = 0;
	size_t o = 0;

	if (out_len < need + 1) {
		return 0;
	}
	for (size_t i = 0; i < n; i++) {
		val = (val << 8) | in[i];
		bits += 8;
		while (bits >= 5) {
			out[o++] = join_token_b32_alphabet[(val >> (bits - 5)) & 31];
			bits -= 5;
		}
	}
	if (bits > 0) {
		out[o++] = join_token_b32_alphabet[(val << (5 - bits)) & 31];
	}
	out[o] = '\0';
	return (int)o;
}

/* Returns the decoded length, -1 on any stray character or short buffer. */
static inline int join_token_b32_decode(const char *in, uint8_t *out,
					size_t out_len)
{
	unsigned bits = 0, val = 0;
	size_t o = 0;

	for (const char *c = in; *c != '\0'; c++) {
		const char *p = strchr(join_token_b32_alphabet, (unsigned char)*c);

		if (p == NULL) {
			return -1;
		}
		val = (val << 5) | (unsigned)(p - join_token_b32_alphabet);
		bits += 5;
		if (bits >= 8) {
			if (o >= out_len) {
				return -1;
			}
			out[o++] = (uint8_t)(val >> (bits - 8));
			bits -= 8;
		}
	}
	return (int)o;
}

/* Returns the token length, 0 on a bad name or a short buffer. `key` NULL
 * writes the public form — a name whose key derives from itself. */
static inline int join_token_encode(const char *name, const uint8_t *key,
				    char *out, size_t out_len)
{
	uint8_t body[JOIN_TOKEN_NAME_MAX + 1 + JOIN_TOKEN_KEY_LEN + 2];
	size_t nlen = strlen(name);
	size_t n;
	uint16_t crc;
	int m;

	if (nlen == 0 || nlen > JOIN_TOKEN_NAME_MAX) {
		return 0;
	}
	if (out_len < sizeof(JOIN_TOKEN_PREFIX)) {
		return 0;
	}
	memcpy(body, name, nlen);
	n = nlen;
	body[n++] = 0;
	if (key != NULL) {
		memcpy(body + n, key, JOIN_TOKEN_KEY_LEN);
		n += JOIN_TOKEN_KEY_LEN;
	}
	for (size_t i = 0; i < n; i++) {
		body[i] ^= join_token_mask[i % JOIN_TOKEN_KEY_LEN];
	}
	crc = join_token_crc16(body, n);
	body[n++] = (uint8_t)(crc >> 8);
	body[n++] = (uint8_t)(crc & 0xff);
	memcpy(out, JOIN_TOKEN_PREFIX, 3);
	m = join_token_b32_encode(body, n, out + 3, out_len - 3);
	return m > 0 ? m + 3 : 0;
}

/* Returns 1 for a private slip (the key lands in `key`), 2 for a public one,
 * 0 on anything malformed. `name_len` covers the NUL. */
static inline int join_token_decode(const char *token, char *name_out,
				    size_t name_len, uint8_t key[16])
{
	uint8_t body[JOIN_TOKEN_NAME_MAX + 1 + JOIN_TOKEN_KEY_LEN + 2];
	uint16_t crc;
	int n, sep = -1, tail;

	if (strncmp(token, JOIN_TOKEN_PREFIX, 3) != 0) {
		return 0;
	}
	n = join_token_b32_decode(token + 3, body, sizeof(body));
	if (n < 2 + 1 + 1) {
		return 0;
	}
	n -= 2;
	crc = join_token_crc16(body, (size_t)n);
	if (crc != (uint16_t)((body[n] << 8) | body[n + 1])) {
		return 0;
	}
	for (int i = 0; i < n; i++) {
		body[i] ^= join_token_mask[i % JOIN_TOKEN_KEY_LEN];
	}
	for (int i = 0; i < n; i++) {
		if (body[i] == 0) {
			sep = i;
			break;
		}
	}
	tail = n - sep - 1;
	if (sep <= 0 || sep > JOIN_TOKEN_NAME_MAX ||
	    (tail != 0 && tail != JOIN_TOKEN_KEY_LEN) ||
	    (size_t)sep + 1 > name_len) {
		return 0;
	}
	for (int i = 0; i < sep; i++) {
		if (body[i] == '\r' || body[i] == '\n') {
			return 0;
		}
	}
	memcpy(name_out, body, (size_t)sep);
	name_out[sep] = '\0';
	if (tail == 0) {
		return 2;
	}
	memcpy(key, body + sep + 1, JOIN_TOKEN_KEY_LEN);
	return 1;
}
