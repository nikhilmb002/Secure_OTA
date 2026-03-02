/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * ztest coverage for the portable update policy. The same cases run on the
 * host through tests/host/test_ota_policy.c; keeping both means the logic is
 * checked with Zephyr's toolchain and without it.
 */

#include <zephyr/ztest.h>

#include "ota_policy.h"

#define RUNNING_V1_0_0 ((struct ota_version){1, 0, 0, 0})

static struct ota_upgrade_request request_for(uint8_t major, uint8_t minor, bool trusted)
{
	struct ota_upgrade_request req = {
		.version = {major, minor, 0, 0},
		.image_size = 700U * 1024U,
		.slot_size = 1344U * 1024U,
		.trusted_key = trusted,
	};

	return req;
}

ZTEST(ota_version, test_parse_roundtrip)
{
	struct ota_version v;
	char buf[OTA_VERSION_STR_MAX];

	zassert_ok(ota_version_parse("3.14.15+92653", &v));
	zassert_equal(v.major, 3);
	zassert_equal(v.minor, 14);
	zassert_equal(v.revision, 15);
	zassert_equal(v.build, 92653);

	zassert_ok(ota_version_to_str(&v, buf, sizeof(buf)));
	zassert_str_equal(buf, "3.14.15+92653");

	zassert_ok(ota_version_parse("1.2.65535+0", &v));
	zassert_equal(v.revision, 65535);
	zassert_equal(v.build, 0);
	zassert_not_ok(ota_version_parse("1.2.65536+0", &v));
}

ZTEST(ota_version, test_parse_rejects_malformed)
{
	static const char *const inputs[] = {
		"", "1", "1.2", "1.2.", "1.2.3.4", "a.b.c", "1.2.3+", "1.2.3-rc",
		"256.0.0", "0.0.0+4294967296", " 1.0.0", "1.0.0 ",
	};

	ARRAY_FOR_EACH(inputs, i) {
		struct ota_version v;

		zassert_not_ok(ota_version_parse(inputs[*i], &v), "accepted \"%s\"", inputs[*i]);
	}
}

ZTEST(ota_version, test_compare)
{
	struct ota_version a = {1, 2, 3, 4};
	struct ota_version b = {1, 2, 3, 5};
	struct ota_version c = {1, 2, 3, 4};

	zassert_true(ota_version_cmp(&a, &b) < 0);
	zassert_true(ota_version_cmp(&b, &a) > 0);
	zassert_equal(ota_version_cmp(&a, &c), 0);
	zassert_true(ota_version_cmp(&(struct ota_version){2, 0, 0, 0},
				      &(struct ota_version){1, 255, 255, 255}) > 0);
}

ZTEST(ota_policy_upgrade, test_accepts_newer_trusted_image)
{
	struct ota_version running = RUNNING_V1_0_0;
	struct ota_version minimum = RUNNING_V1_0_0;
	struct ota_upgrade_request req = request_for(1, 1, true);

	zassert_equal(ota_policy_check_upgrade(&req, &running, &minimum).verdict,
		      OTA_VERDICT_ACCEPT);
}

ZTEST(ota_policy_upgrade, test_rejects_untrusted_key)
{
	struct ota_version running = RUNNING_V1_0_0;
	struct ota_version minimum = RUNNING_V1_0_0;
	struct ota_upgrade_request req = request_for(2, 0, false);

	zassert_equal(ota_policy_check_upgrade(&req, &running, &minimum).verdict,
		      OTA_VERDICT_REJECT_UNTRUSTED_KEY);
}

ZTEST(ota_policy_upgrade, test_rejects_downgrade)
{
	struct ota_version running = {1, 4, 0, 2};
	struct ota_version minimum = RUNNING_V1_0_0;
	struct ota_upgrade_request req = {.version = {1, 3, 9, 9},
					  .image_size = 1024,
					  .slot_size = 4096,
					  .trusted_key = true};

	zassert_equal(ota_policy_check_upgrade(&req, &running, &minimum).verdict,
		      OTA_VERDICT_REJECT_DOWNGRADE);
}

ZTEST(ota_policy_upgrade, test_rejects_same_version)
{
	struct ota_version v = {1, 0, 0, 0};
	struct ota_upgrade_request req = {.version = {1, 0, 0, 0},
					  .image_size = 1024,
					  .slot_size = 4096,
					  .trusted_key = true};

	zassert_equal(ota_policy_check_upgrade(&req, &v, &v).verdict,
		      OTA_VERDICT_REJECT_DOWNGRADE);
}

ZTEST(ota_policy_upgrade, test_enforces_minimum_version)
{
	struct ota_version running = RUNNING_V1_0_0;
	struct ota_version minimum = {1, 5, 0, 0};
	struct ota_upgrade_request req = request_for(1, 2, true);

	zassert_equal(ota_policy_check_upgrade(&req, &running, &minimum).verdict,
		      OTA_VERDICT_REJECT_DOWNGRADE);
}

ZTEST(ota_policy_upgrade, test_rejects_oversized_image)
{
	struct ota_version running = RUNNING_V1_0_0;
	struct ota_upgrade_request req = request_for(2, 0, true);

	req.image_size = req.slot_size + 1;
	zassert_equal(ota_policy_check_upgrade(&req, &running, &running).verdict,
		      OTA_VERDICT_REJECT_MALFORMED);

	req.image_size = req.slot_size;
	zassert_equal(ota_policy_check_upgrade(&req, &running, &running).verdict,
		      OTA_VERDICT_ACCEPT);
}

ZTEST(ota_policy_boot, test_confirmed_image_continues)
{
	struct ota_boot_state state = {
		.image_confirmed = true,
		.max_boot_attempts = 3,
		.boot_attempts = 1,
	};

	zassert_equal(ota_policy_boot(&state).action, OTA_BOOT_CONTINUE);
}

ZTEST(ota_policy_boot, test_successful_self_test_confirms)
{
	struct ota_boot_state state = {
		.self_test_passed = true,
		.max_boot_attempts = 3,
		.boot_attempts = 1,
	};

	zassert_equal(ota_policy_boot(&state).action, OTA_BOOT_CONFIRM);
}

ZTEST(ota_policy_boot, test_budget_exhaustion_reverts)
{
	struct ota_boot_state state = {
		.max_boot_attempts = 3,
	};

	for (uint8_t attempt = 1; attempt <= 3; attempt++) {
		state.boot_attempts = attempt;
		enum ota_boot_action expected =
			attempt < 3 ? OTA_BOOT_CONTINUE : OTA_BOOT_REVERT;

		zassert_equal(ota_policy_boot(&state).action, expected,
			      "unexpected action for attempt %u", attempt);
	}
}

#if defined(CONFIG_ZTEST_NEW_API)
ZTEST_SUITE(ota_version, NULL, NULL, NULL, NULL, NULL);
ZTEST_SUITE(ota_policy_upgrade, NULL, NULL, NULL, NULL, NULL);
ZTEST_SUITE(ota_policy_boot, NULL, NULL, NULL, NULL, NULL);
#endif
