/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>

#include <zephyr/dfu/mcuboot.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "boot_guard.h"
#include "ota_manager.h"
#include "self_test.h"

LOG_MODULE_REGISTER(ota_manager, LOG_LEVEL_INF);

static enum ota_boot_action last_action = OTA_BOOT_CONTINUE;
static const char *last_reason = "not evaluated";

static int minimum_version(struct ota_version *out)
{
	int rc = ota_version_parse(CONFIG_APP_MIN_VERSION, out);

	if (rc != 0) {
		LOG_ERR("CONFIG_APP_MIN_VERSION \"%s\" is malformed; "
			"application-level downgrade check disabled",
			CONFIG_APP_MIN_VERSION);
		*out = (struct ota_version){0};
	}

	return rc;
}

enum ota_manager_boot_result ota_manager_boot(void)
{
	struct fw_info info = {0};
	struct self_test_report test;
	struct ota_boot_state state;
	struct ota_boot_decision decision;
	uint8_t attempts;
	int rc;

	boot_guard_init();
	(void)boot_guard_record_boot();
	attempts = boot_guard_attempts();

	rc = fw_info_read(&info);
	if (rc != 0) {
		LOG_ERR("cannot read image state: %d", rc);
	}

	if (info.confirmed) {
		int clear_rc = boot_guard_clear();

		if (clear_rc != 0) {
			LOG_WRN("failed to reset boot counter: %d", clear_rc);
		}
		last_action = OTA_BOOT_CONTINUE;
		last_reason = "image already confirmed";
		LOG_INF("running confirmed image %u.%u.%u+%u (slot %u)",
			info.slot[info.active_slot].version.major,
			info.slot[info.active_slot].version.minor,
			info.slot[info.active_slot].version.revision,
			info.slot[info.active_slot].version.build, info.active_slot);
		return OTA_MANAGER_BOOT_CONFIRMED;
	}

	LOG_WRN("running an unconfirmed image (boot attempt %u/%u)", attempts,
		CONFIG_APP_MAX_BOOT_ATTEMPTS);

	rc = self_test_run(&test);
	state = (struct ota_boot_state){
		.image_confirmed = false,
		.self_test_passed = test.passed,
		.boot_attempts = attempts,
		.max_boot_attempts = CONFIG_APP_MAX_BOOT_ATTEMPTS,
	};
	decision = ota_policy_boot(&state);
	last_action = decision.action;
	last_reason = decision.reason;

	switch (decision.action) {
	case OTA_BOOT_CONFIRM:
		rc = boot_write_img_confirmed();
		if (rc != 0) {
			LOG_ERR("cannot confirm image: %d", rc);
			return OTA_MANAGER_BOOT_WAITING;
		}
		(void)boot_guard_clear();
		LOG_INF("image confirmed: %s", decision.reason);
		return OTA_MANAGER_BOOT_CONFIRMED;

	case OTA_BOOT_REVERT:
		LOG_ERR("image rejected: %s; resetting to roll back", decision.reason);
		return OTA_MANAGER_BOOT_REVERT;

	case OTA_BOOT_CONTINUE:
	default:
		LOG_WRN("image stays unconfirmed: %s", decision.reason);
		return OTA_MANAGER_BOOT_WAITING;
	}
}

int ota_manager_status(struct ota_status *status)
{
	if (status == NULL) {
		return -EINVAL;
	}

	status->boot_attempts = boot_guard_attempts();
	status->max_boot_attempts = CONFIG_APP_MAX_BOOT_ATTEMPTS;
	status->last_action = last_action;
	status->last_reason = last_reason;

	return fw_info_read(&status->fw);
}

int ota_manager_confirm(void)
{
	int rc = boot_write_img_confirmed();

	if (rc == 0) {
		(void)boot_guard_clear();
		last_action = OTA_BOOT_CONFIRM;
		last_reason = "confirmed by operator";
	}

	return rc;
}

struct ota_upgrade_decision ota_manager_check_staged(const struct ota_status *status)
{
	struct ota_version minimum;
	struct ota_upgrade_request req;
	struct ota_upgrade_decision rejected = {
		.verdict = OTA_VERDICT_REJECT_MALFORMED,
		.reason = "no status",
	};

	if (status == NULL) {
		return rejected;
	}

	(void)minimum_version(&minimum);

	req = (struct ota_upgrade_request){
		.version = status->fw.slot[1].version,
		.image_size = status->fw.slot[1].image_size,
		.slot_size = status->fw.slot_size,
		/*
		 * Cryptographic trust is decided by MCUboot when the staged
		 * image is booted; the application cannot verify the signature
		 * without duplicating the bootloader. This field therefore only
		 * says that a parseable staged image exists.
		 */
		.trusted_key = status->fw.slot[1].valid,
	};

	return ota_policy_check_upgrade(&req, &status->fw.slot[status->fw.active_slot].version,
					&minimum);
}

void ota_manager_log_status(const struct ota_status *status)
{
	char running[OTA_VERSION_STR_MAX] = "invalid";
	char staged[OTA_VERSION_STR_MAX] = "invalid";

	if (status == NULL) {
		return;
	}

	if (status->fw.slot[status->fw.active_slot].valid) {
		(void)ota_version_to_str(&status->fw.slot[status->fw.active_slot].version, running,
					 sizeof(running));
	}
	if (status->fw.slot[1].valid) {
		(void)ota_version_to_str(&status->fw.slot[1].version, staged, sizeof(staged));
	}

	LOG_INF("firmware: running %s (slot %u, %s), staged %s, swap=%s", running,
		status->fw.active_slot, status->fw.confirmed ? "confirmed" : "unconfirmed", staged,
		fw_info_swap_type_str(mcuboot_swap_type()));
	LOG_INF("boot attempts %u/%u, last policy action %d (%s)", status->boot_attempts,
		status->max_boot_attempts, status->last_action, status->last_reason);
}
