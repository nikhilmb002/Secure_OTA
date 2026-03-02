/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "ota_policy.h"

#define UINT8_MAX_VALUE UINT8_MAX
#define UINT16_MAX_VALUE UINT16_MAX
#define UINT32_MAX_VALUE UINT32_MAX

static bool is_digit(char c)
{
	return c >= '0' && c <= '9';
}

/*
 * Parse an unsigned decimal field without relying on `unsigned long` width.
 * Windows (LLP64) and a number of embedded ABIs define long as 32 bits, where
 * a 2^32 build number would silently wrap instead of being rejected.
 */
static bool parse_uint(const char **cursor, uint64_t max, uint64_t *out)
{
	const char *p = *cursor;
	uint64_t value = 0;
	size_t digits = 0;

	while (is_digit(*p)) {
		/* 10 digits cannot overflow 64 bits; anything longer is rejected. */
		if (digits >= 10) {
			return false;
		}
		value = value * 10U + (uint64_t)(*p - '0');
		if (value > max) {
			return false;
		}
		p++;
		digits++;
	}

	if (digits == 0) {
		return false;
	}

	*cursor = p;
	*out = value;
	return true;
}

int ota_version_parse(const char *str, struct ota_version *out)
{
	const char *p = str;
	uint64_t major;
	uint64_t minor;
	uint64_t revision;
	uint64_t build = 0;

	if (str == NULL || out == NULL || *str == '\0') {
		return -EINVAL;
	}

	if (!parse_uint(&p, UINT8_MAX_VALUE, &major) || *p++ != '.') {
		return -EINVAL;
	}
	if (!parse_uint(&p, UINT8_MAX_VALUE, &minor) || *p++ != '.') {
		return -EINVAL;
	}
	if (!parse_uint(&p, UINT16_MAX_VALUE, &revision)) {
		return -EINVAL;
	}
	if (*p == '+') {
		p++;
		if (!parse_uint(&p, UINT32_MAX_VALUE, &build)) {
			return -EINVAL;
		}
	}
	if (*p != '\0') {
		return -EINVAL;
	}

	out->major = (uint8_t)major;
	out->minor = (uint8_t)minor;
	out->revision = (uint16_t)revision;
	out->build = (uint32_t)build;
	return 0;
}

int ota_version_cmp(const struct ota_version *a, const struct ota_version *b)
{
	if (a == NULL || b == NULL) {
		return 0;
	}
	if (a->major != b->major) {
		return (int)a->major - (int)b->major;
	}
	if (a->minor != b->minor) {
		return (int)a->minor - (int)b->minor;
	}
	if (a->revision != b->revision) {
		return (int)a->revision - (int)b->revision;
	}
	if (a->build != b->build) {
		return a->build < b->build ? -1 : 1;
	}
	return 0;
}

int ota_version_to_str(const struct ota_version *ver, char *buf, size_t len)
{
	int written;

	if (ver == NULL || buf == NULL || len == 0U) {
		return -EINVAL;
	}

	written = snprintf(buf, len, "%u.%u.%u+%u", ver->major, ver->minor, ver->revision,
			   ver->build);
	if (written < 0 || (size_t)written >= len) {
		return -EINVAL;
	}
	return 0;
}

struct ota_upgrade_decision ota_policy_check_upgrade(
	const struct ota_upgrade_request *req,
	const struct ota_version *running,
	const struct ota_version *min_version)
{
	struct ota_upgrade_decision decision = {
		.verdict = OTA_VERDICT_REJECT_MALFORMED,
		.reason = "invalid request",
	};

	if (req == NULL || running == NULL || min_version == NULL) {
		return decision;
	}

	if (req->image_size == 0U || req->slot_size == 0U ||
	    req->image_size > req->slot_size) {
		decision.reason = "image does not fit the secondary slot";
		return decision;
	}

	if (!req->trusted_key) {
		decision.verdict = OTA_VERDICT_REJECT_UNTRUSTED_KEY;
		decision.reason = "image key is not trusted";
		return decision;
	}

	if (ota_version_cmp(&req->version, min_version) < 0) {
		decision.verdict = OTA_VERDICT_REJECT_DOWNGRADE;
		decision.reason = "image is older than the minimum version";
		return decision;
	}

	if (ota_version_cmp(&req->version, running) <= 0) {
		decision.verdict = OTA_VERDICT_REJECT_DOWNGRADE;
		decision.reason = "image is not newer than the running version";
		return decision;
	}

	decision.verdict = OTA_VERDICT_ACCEPT;
	decision.reason = "image accepted";
	return decision;
}

struct ota_boot_decision ota_policy_boot(const struct ota_boot_state *state)
{
	struct ota_boot_decision decision = {
		.action = OTA_BOOT_CONTINUE,
		.reason = "no decision",
	};
	uint8_t max_attempts;

	if (state == NULL) {
		decision.reason = "invalid boot state";
		return decision;
	}

	if (state->image_confirmed) {
		decision.reason = "image already confirmed";
		return decision;
	}

	if (state->self_test_passed) {
		decision.action = OTA_BOOT_CONFIRM;
		decision.reason = "self-test passed";
		return decision;
	}

	max_attempts = state->max_boot_attempts;
	if (max_attempts == 0U) {
		max_attempts = 1U;
	}

	if (state->boot_attempts >= max_attempts) {
		decision.action = OTA_BOOT_REVERT;
		decision.reason = "boot attempt budget exhausted";
		return decision;
	}

	decision.reason = "waiting for a successful self-test";
	return decision;
}
