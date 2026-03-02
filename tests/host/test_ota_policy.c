/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Portable host-side tests for lib/ota_policy.
 *
 * These tests need no Zephyr installation: they compile the library twice
 * (once as C99, once with a stricter warning set in CI) and exercise the same
 * decision logic that the firmware links. The ztest suite in
 * tests/ztest/ota_policy covers the same ground on native_sim for coverage
 * reporting; this harness is what developers run locally and what CI runs
 * before the Zephyr matrix.
 *
 * Build and run:
 *   python scripts/run_host_tests.py
 */

#include <stdio.h>
#include <string.h>

#include "ota_policy.h"

static int checks;
static int failures;

#define CHECK(cond)                                                                    \
	do {                                                                           \
		checks++;                                                              \
		if (!(cond)) {                                                         \
			failures++;                                                    \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		}                                                                      \
	} while (0)

#define CHECK_STR(actual, expected)                                                      \
	do {                                                                             \
		checks++;                                                                \
		if (strcmp((actual), (expected)) != 0) {                                 \
			failures++;                                                      \
			fprintf(stderr, "FAIL %s:%d: expected \"%s\", got \"%s\"\n",     \
				__FILE__, __LINE__, (expected), (actual));               \
		}                                                                        \
	} while (0)

static struct ota_version ver(uint8_t major, uint8_t minor, uint8_t revision, uint32_t build)
{
	struct ota_version v = {
		.major = major,
		.minor = minor,
		.revision = revision,
		.build = build,
	};

	return v;
}

static struct ota_upgrade_request upgrade(struct ota_version version, bool trusted)
{
	struct ota_upgrade_request req = {
		.version = version,
		.image_size = 600U * 1024U,
		.slot_size = 1344U * 1024U,
		.trusted_key = trusted,
	};

	return req;
}

static void test_parse_valid(void)
{
	struct ota_version v;
	char buf[OTA_VERSION_STR_MAX];

	CHECK(ota_version_parse("1.2.3+4", &v) == 0);
	CHECK(v.major == 1 && v.minor == 2 && v.revision == 3 && v.build == 4);

	CHECK(ota_version_parse("0.0.0", &v) == 0);
	CHECK(v.build == 0);

	CHECK(ota_version_parse("255.255.65535+4294967295", &v) == 0);
	CHECK(v.major == 255 && v.revision == 65535 && v.build == 4294967295U);

	CHECK(ota_version_parse("2.10.7+0", &v) == 0);
	CHECK(ota_version_to_str(&v, buf, sizeof(buf)) == 0);
	CHECK_STR(buf, "2.10.7+0");

	/* Longest representable version must still fit the public buffer size. */
	CHECK(ota_version_parse("255.255.65535+4294967295", &v) == 0);
	CHECK(ota_version_to_str(&v, buf, sizeof(buf)) == 0);
	CHECK_STR(buf, "255.255.65535+4294967295");
}

static void test_parse_invalid(void)
{
	static const char *const bad[] = {
		"",
		"1",
		"1.",
		"1.2",
		"1.2.",
		"1.2.3.",
		".1.2.3",
		"1..2",
		"1.2.3+",
		"1.2.3+abc",
		"1.2.3-rc1",
		"1.2.3+1+2",
		" 1.2.3",
		"1.2.3 ",
		"256.0.0",
		"0.256.0",
		"0.0.65536",
		"0.0.0+4294967296",
		"-1.0.0",
	};

	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		struct ota_version v;

		CHECK(ota_version_parse(bad[i], &v) != 0);
	}

	CHECK(ota_version_parse(NULL, &(struct ota_version){0}) != 0);
}

static void test_to_str_bounds(void)
{
	struct ota_version v = ver(1, 2, 3, 4);
	char small[6];

	CHECK(ota_version_to_str(&v, small, sizeof(small)) != 0);
	CHECK(ota_version_to_str(&v, NULL, 8) != 0);
	CHECK(ota_version_to_str(NULL, small, sizeof(small)) != 0);
}

static void test_compare(void)
{
	CHECK(ota_version_cmp(&(struct ota_version){1, 0, 0, 0}, &(struct ota_version){2, 0, 0, 0}) < 0);
	CHECK(ota_version_cmp(&(struct ota_version){1, 2, 0, 0}, &(struct ota_version){1, 1, 9, 9}) > 0);
	CHECK(ota_version_cmp(&(struct ota_version){1, 1, 3, 0}, &(struct ota_version){1, 1, 3, 1}) < 0);
	CHECK(ota_version_cmp(&(struct ota_version){1, 1, 3, 1}, &(struct ota_version){1, 1, 3, 1}) == 0);
	CHECK(ota_version_cmp(&(struct ota_version){1, 1, 3, 4294967295U},
			      &(struct ota_version){1, 1, 3, 0}) > 0);
}

static void test_upgrade_accept(void)
{
	struct ota_version running = ver(1, 0, 0, 0);
	struct ota_version minimum = ver(1, 0, 0, 0);
	struct ota_upgrade_request req = upgrade(ver(1, 1, 0, 0), true);

	struct ota_upgrade_decision d = ota_policy_check_upgrade(&req, &running, &minimum);

	CHECK(d.verdict == OTA_VERDICT_ACCEPT);

	/* Build-number-only increments are a valid upgrade (CI rebuilds). */
	req = upgrade(ver(1, 0, 0, 1), true);
	d = ota_policy_check_upgrade(&req, &running, &minimum);
	CHECK(d.verdict == OTA_VERDICT_ACCEPT);

	/* Jumping several releases is fine as long as the minimum is met. */
	req = upgrade(ver(2, 9, 9, 0), true);
	d = ota_policy_check_upgrade(&req, &running, &minimum);
	CHECK(d.verdict == OTA_VERDICT_ACCEPT);

	/* A version above the running image but below the floor is refused. */
	minimum = ver(1, 5, 0, 0);
	req = upgrade(ver(1, 2, 0, 0), true);
	d = ota_policy_check_upgrade(&req, &running, &minimum);
	CHECK(d.verdict == OTA_VERDICT_REJECT_DOWNGRADE);
}

static void test_upgrade_reject(void)
{
	struct ota_version running = ver(1, 4, 0, 2);
	struct ota_version minimum = ver(1, 0, 0, 0);
	struct ota_upgrade_request req;
	struct ota_upgrade_decision d;

	/* Same version: nothing to do. */
	req = upgrade(ver(1, 4, 0, 2), true);
	d = ota_policy_check_upgrade(&req, &running, &minimum);
	CHECK(d.verdict == OTA_VERDICT_REJECT_DOWNGRADE);

	/* Older version. */
	req = upgrade(ver(1, 3, 9, 9), true);
	d = ota_policy_check_upgrade(&req, &running, &minimum);
	CHECK(d.verdict == OTA_VERDICT_REJECT_DOWNGRADE);

	/* Wrong key. */
	req = upgrade(ver(2, 0, 0, 0), false);
	d = ota_policy_check_upgrade(&req, &running, &minimum);
	CHECK(d.verdict == OTA_VERDICT_REJECT_UNTRUSTED_KEY);

	/* Oversized image. */
	req = upgrade(ver(2, 0, 0, 0), true);
	req.image_size = req.slot_size + 1U;
	d = ota_policy_check_upgrade(&req, &running, &minimum);
	CHECK(d.verdict == OTA_VERDICT_REJECT_MALFORMED);

	/* Empty image. */
	req.image_size = 0;
	d = ota_policy_check_upgrade(&req, &running, &minimum);
	CHECK(d.verdict == OTA_VERDICT_REJECT_MALFORMED);

	/* Image exactly filling the slot is accepted at the boundary. */
	req.image_size = req.slot_size;
	req.version = ver(2, 0, 0, 0);
	d = ota_policy_check_upgrade(&req, &running, &minimum);
	CHECK(d.verdict == OTA_VERDICT_ACCEPT);

	/* Null arguments never crash. */
	d = ota_policy_check_upgrade(NULL, &running, &minimum);
	CHECK(d.verdict == OTA_VERDICT_REJECT_MALFORMED);
	d = ota_policy_check_upgrade(&req, NULL, &minimum);
	CHECK(d.verdict == OTA_VERDICT_REJECT_MALFORMED);
	d = ota_policy_check_upgrade(&req, &running, NULL);
	CHECK(d.verdict == OTA_VERDICT_REJECT_MALFORMED);
}

static void test_boot_confirmed(void)
{
	struct ota_boot_state state = {
		.image_confirmed = true,
		.self_test_passed = false,
		.boot_attempts = 1,
		.max_boot_attempts = 3,
	};

	CHECK(ota_policy_boot(&state).action == OTA_BOOT_CONTINUE);
}

static void test_boot_self_test(void)
{
	struct ota_boot_state state = {
		.image_confirmed = false,
		.self_test_passed = true,
		.boot_attempts = 1,
		.max_boot_attempts = 3,
	};

	CHECK(ota_policy_boot(&state).action == OTA_BOOT_CONFIRM);
}

static void test_boot_attempt_budget(void)
{
	struct ota_boot_state state = {
		.image_confirmed = false,
		.self_test_passed = false,
		.boot_attempts = 1,
		.max_boot_attempts = 3,
	};

	CHECK(ota_policy_boot(&state).action == OTA_BOOT_CONTINUE);
	state.boot_attempts = 2;
	CHECK(ota_policy_boot(&state).action == OTA_BOOT_CONTINUE);
	state.boot_attempts = 3;
	CHECK(ota_policy_boot(&state).action == OTA_BOOT_REVERT);
	state.boot_attempts = 255;
	CHECK(ota_policy_boot(&state).action == OTA_BOOT_REVERT);

	/* A zero budget still allows exactly one attempt. */
	state.boot_attempts = 1;
	state.max_boot_attempts = 0;
	CHECK(ota_policy_boot(&state).action == OTA_BOOT_REVERT);
	state.boot_attempts = 0;
	CHECK(ota_policy_boot(&state).action == OTA_BOOT_CONTINUE);

	/* Confirmation wins even over an exhausted budget. */
	state.boot_attempts = 255;
	state.self_test_passed = true;
	CHECK(ota_policy_boot(&state).action == OTA_BOOT_CONFIRM);
}

static void test_boot_null(void)
{
	CHECK(ota_policy_boot(NULL).action == OTA_BOOT_CONTINUE);
}

int main(void)
{
	test_parse_valid();
	test_parse_invalid();
	test_to_str_bounds();
	test_compare();
	test_upgrade_accept();
	test_upgrade_reject();
	test_boot_confirmed();
	test_boot_self_test();
	test_boot_attempt_budget();
	test_boot_null();

	if (failures != 0) {
		fprintf(stderr, "%d/%d checks failed\n", failures, checks);
		return 1;
	}

	printf("%d checks passed\n", checks);
	return 0;
}
