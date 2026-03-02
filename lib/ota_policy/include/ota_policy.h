/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Portable OTA policy.
 *
 * This module contains no Zephyr dependencies so that the decision logic can
 * be unit-tested on native_sim and reused by host tooling. It deliberately
 * performs no flash or cryptographic operations.
 */

#ifndef OTA_POLICY_H_
#define OTA_POLICY_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Maximum length of a formatted "major.minor.revision+build" string,
 * including the terminating NUL: "255.255.65535+4294967295".
 */
#define OTA_VERSION_STR_MAX 25

/** Default number of unconfirmed boots before the application gives up. */
#define OTA_POLICY_DEFAULT_MAX_BOOT_ATTEMPTS 3

/**
 * Parsed MCUboot image version.
 *
 * Field widths match MCUboot's image header: revision is 16 bits, while major
 * and minor are 8 bits. Keeping the same widths means an image that MCUboot
 * accepts is never mis-parsed by the policy layer.
 */
struct ota_version {
	uint8_t major;
	uint8_t minor;
	uint16_t revision;
	uint32_t build;
};

/** Outcome of validating a candidate image before it is staged. */
enum ota_verdict {
	OTA_VERDICT_ACCEPT = 0,
	OTA_VERDICT_REJECT_MALFORMED,
	OTA_VERDICT_REJECT_UNTRUSTED_KEY,
	OTA_VERDICT_REJECT_DOWNGRADE,
};

/** Action the application should take after a boot. */
enum ota_boot_action {
	OTA_BOOT_CONTINUE = 0,  /**< Keep running; do not confirm yet. */
	OTA_BOOT_CONFIRM,       /**< Self-test passed; confirm the image. */
	OTA_BOOT_REVERT,        /**< Give up; let MCUboot revert on reset. */
};

struct ota_upgrade_request {
	struct ota_version version;
	uint32_t image_size;
	uint32_t slot_size;      /**< Usable bytes in the secondary slot. */
	bool trusted_key;        /**< Signature key id matched the trust store. */
};

struct ota_upgrade_decision {
	enum ota_verdict verdict;
	const char *reason;
};

struct ota_boot_state {
	bool image_confirmed;
	bool self_test_passed;
	uint8_t boot_attempts;   /**< Unconfirmed boots including the current one. */
	uint8_t max_boot_attempts;
};

struct ota_boot_decision {
	enum ota_boot_action action;
	const char *reason;
};

/**
 * Parse "major.minor.revision" with an optional "+build" suffix.
 *
 * major and minor must fit in 8 bits, revision in 16 bits and build in 32
 * bits; wider values are rejected rather than truncated.
 *
 * @retval 0 on success
 * @retval -EINVAL if the string is empty, malformed, or out of range
 */
int ota_version_parse(const char *str, struct ota_version *out);

/**
 * Compare two versions, including the build number.
 *
 * @retval <0 if @p a is older than @p b
 * @retval  0 if equal
 * @retval >0 if @p a is newer than @p b
 */
int ota_version_cmp(const struct ota_version *a, const struct ota_version *b);

/**
 * Format a version as "major.minor.revision+build".
 *
 * @return 0 on success, -EINVAL on invalid arguments or insufficient space.
 */
int ota_version_to_str(const struct ota_version *ver, char *buf, size_t len);

/**
 * Decide whether a candidate image may be staged.
 *
 * Rules: the image must fit, be signed by a trusted key, be strictly newer
 * than the running version, and not be older than the configured minimum
 * version.
 *
 * @param req          Candidate image properties (required).
 * @param running      Version currently executing (required).
 * @param min_version  Lowest acceptable version (required).
 */
struct ota_upgrade_decision ota_policy_check_upgrade(
	const struct ota_upgrade_request *req,
	const struct ota_version *running,
	const struct ota_version *min_version);

/**
 * Decide what to do with the currently running image.
 *
 * A confirmed image always continues. An unconfirmed image is confirmed once
 * the self-test passes, and the application asks for a revert after the boot
 * attempt budget is exhausted.
 *
 * @param state Boot state (required).
 */
struct ota_boot_decision ota_policy_boot(const struct ota_boot_state *state);

#ifdef __cplusplus
}
#endif

#endif /* OTA_POLICY_H_ */
