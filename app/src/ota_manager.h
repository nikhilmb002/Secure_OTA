/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Firmware update orchestration: boot policy, confirmation, status.
 */

#ifndef APP_OTA_MANAGER_H_
#define APP_OTA_MANAGER_H_

#include <stdbool.h>
#include <stdint.h>

#include "fw_info.h"
#include "ota_policy.h"

enum ota_manager_boot_result {
	/** Image is confirmed, or was just confirmed by this call. */
	OTA_MANAGER_BOOT_CONFIRMED = 0,
	/** Unconfirmed image is still within its attempt budget. */
	OTA_MANAGER_BOOT_WAITING,
	/** Attempt budget exhausted; the caller must reset to roll back. */
	OTA_MANAGER_BOOT_REVERT,
};

struct ota_status {
	struct fw_info fw;
	uint8_t boot_attempts;
	uint8_t max_boot_attempts;
	enum ota_boot_action last_action;
	const char *last_reason;
};

/** Run the boot policy. Call exactly once per boot, before transports start. */
enum ota_manager_boot_result ota_manager_boot(void);

/** Snapshot the current state for the shell and logs. */
int ota_manager_status(struct ota_status *status);

/** Force confirmation (shell/bench only; bypasses the self-test gate). */
int ota_manager_confirm(void);

/** Re-evaluate the staged image against the local upgrade policy. */
struct ota_upgrade_decision ota_manager_check_staged(const struct ota_status *status);

/** Log a one-line summary and the slot table. */
void ota_manager_log_status(const struct ota_status *status);

#endif /* APP_OTA_MANAGER_H_ */
