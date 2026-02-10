/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/dfu/mcuboot.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(app, LOG_LEVEL_INF);

int main(void)
{
	LOG_INF("Secure OTA for ESP32-S3");
	LOG_INF("upgrade mode: %d", mcuboot_swap_type());
	LOG_INF("image confirmed: %d", boot_is_img_confirmed());

	/*
	 * Bootstrap behaviour: confirm immediately so that the first bring-up
	 * images are not reverted. This is replaced by the self-test gated
	 * confirmation flow in a later change.
	 */
	if (!boot_is_img_confirmed()) {
		int err = boot_write_img_confirmed();

		if (err != 0) {
			LOG_ERR("failed to confirm image: %d", err);
		} else {
			LOG_INF("image confirmed");
		}
	}

	return 0;
}
