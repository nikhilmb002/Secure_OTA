/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include "boot_guard.h"

LOG_MODULE_REGISTER(boot_guard, LOG_LEVEL_INF);

#define KEY_ATTEMPTS "ota/boots"
#define KEY_FAULT    "ota/fault"

static uint8_t attempts;
static bool fault_armed;

void boot_guard_init(void)
{
	uint8_t stored = 0;
	ssize_t rc;

	attempts = 0U;
	fault_armed = false;

	rc = settings_subsys_init();
	if (rc != 0) {
		LOG_ERR("settings subsystem init failed: %d", rc);
		return;
	}

	rc = settings_load_one(KEY_ATTEMPTS, &stored, sizeof(stored));
	if (rc == (ssize_t)sizeof(stored)) {
		attempts = stored;
		if (attempts > CONFIG_APP_MAX_BOOT_ATTEMPTS) {
			/*
			 * The limit was lowered between releases. Clamp instead
			 * of trusting a stale, larger value.
			 */
			attempts = CONFIG_APP_MAX_BOOT_ATTEMPTS;
		}
		LOG_DBG("restored boot attempts: %u", attempts);
	} else if (rc < 0 && rc != -ENOENT) {
		LOG_WRN("cannot read boot attempts: %d", rc);
	}

	stored = 0U;
	rc = settings_load_one(KEY_FAULT, &stored, sizeof(stored));
	if (rc == (ssize_t)sizeof(stored)) {
		fault_armed = stored != 0U;
		if (fault_armed) {
			LOG_WRN("self-test fault injection is armed for this boot");
		}
	}
}

uint8_t boot_guard_attempts(void)
{
	return attempts;
}

int boot_guard_record_boot(void)
{
	int rc;

	if (attempts < UINT8_MAX) {
		attempts++;
	}

	rc = settings_save_one(KEY_ATTEMPTS, &attempts, sizeof(attempts));
	if (rc != 0) {
		LOG_ERR("cannot persist boot attempts: %d", rc);
	}

	return rc;
}

int boot_guard_clear(void)
{
	int rc;

	attempts = 0U;
	rc = settings_delete(KEY_ATTEMPTS);
	if (rc != 0 && rc != -ENOENT) {
		LOG_WRN("cannot clear boot attempts: %d", rc);
		return rc;
	}

	return 0;
}

int boot_guard_arm_fault_injection(bool enable)
{
	uint8_t value = enable ? 1U : 0U;
	int rc;

	fault_armed = enable;
	rc = settings_save_one(KEY_FAULT, &value, sizeof(value));
	if (rc != 0) {
		LOG_ERR("cannot persist fault flag: %d", rc);
	}

	return rc;
}

bool boot_guard_take_fault_injection(void)
{
	bool armed = fault_armed;

	if (!armed) {
		return false;
	}

	fault_armed = false;
	(void)settings_delete(KEY_FAULT);
	LOG_WRN("consumed injected self-test failure");
	return true;
}
