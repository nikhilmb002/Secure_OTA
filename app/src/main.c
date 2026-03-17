/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Application entry point.
 *
 * Order matters: the boot policy runs before any transport starts. A new image
 * is confirmed only after its self-test has passed, so an image that cannot
 * operate never gets the chance to mark itself healthy.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/reboot.h>

#include "ota_manager.h"
#include "transports.h"

LOG_MODULE_REGISTER(app, LOG_LEVEL_INF);

/* Give the console a moment to flush a rollback reason before resetting. */
#define REVERT_FLUSH_DELAY K_MSEC(250)

int main(void)
{
	enum ota_manager_boot_result boot;
	struct ota_status status;

	LOG_INF("Secure OTA %s for %s", CONFIG_MCUBOOT_IMGTOOL_SIGN_VERSION,
		CONFIG_BOARD_TARGET);

	boot = ota_manager_boot();

	if (boot == OTA_MANAGER_BOOT_REVERT) {
		LOG_ERR("unconfirmed image rejected; resetting to the previous image");
		k_sleep(REVERT_FLUSH_DELAY);
		sys_reboot(SYS_REBOOT_COLD);
	}

	if (ota_manager_status(&status) == 0) {
		ota_manager_log_status(&status);
	}

	if (IS_ENABLED(CONFIG_APP_TRANSPORT_BLE)) {
		int rc = transports_start_ble();

		if (rc != 0) {
			LOG_ERR("BLE transport unavailable: %d", rc);
		}
	}

	if (IS_ENABLED(CONFIG_APP_TRANSPORT_WIFI)) {
		int rc = transports_start_wifi();

		if (rc != 0) {
			LOG_ERR("Wi-Fi transport unavailable: %d", rc);
		}
	}

	LOG_INF("boot policy complete; image %s", boot == OTA_MANAGER_BOOT_CONFIRMED
						  ? "confirmed"
						  : "waiting for confirmation");

	return 0;
}
