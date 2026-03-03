/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Self-test stages.
 *
 * These checks are intentionally cheap and deterministic. They exist to catch
 * an image that is correctly signed but cannot operate on this hardware (bad
 * flash partitions, broken clock tree, exhausted heap, dead entropy source),
 * not to perform a full hardware qualification. A hang in this file is itself
 * a failure because the watchdog is armed around the whole sequence.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>

#include "boot_guard.h"
#include "fw_info.h"
#include "self_test.h"

LOG_MODULE_REGISTER(ota_selftest, LOG_LEVEL_INF);

#define STAGE_FIRMWARE "firmware"
#define STAGE_ENTROPY  "entropy"
#define STAGE_HEAP     "heap"
#define STAGE_INJECTED "injected"

struct stage {
	const char *name;
	int (*run)(void);
};

static int stage_firmware(void)
{
	struct fw_info info;
	int rc = fw_info_read(&info);

	if (rc != 0) {
		return rc;
	}

	if (!info.slot[info.active_slot].valid) {
		return -ENOENT;
	}

	/* A real Zephyr image is far larger than this; anything smaller means
	 * the header or the slot mapping is wrong.
	 */
	if (info.slot[info.active_slot].image_size < 64U * 1024U) {
		return -EINVAL;
	}

	return 0;
}

static int stage_entropy(void)
{
	uint32_t previous = sys_rand32_get();

	for (int i = 0; i < 8; i++) {
		uint32_t value = sys_rand32_get();

		if (value != previous && value != 0U) {
			return 0;
		}
		previous = value;
	}

	return -EIO;
}

static int stage_heap(void)
{
	void *block = k_malloc(4U * 1024U);

	if (block == NULL) {
		return -ENOMEM;
	}

	/* Touch every page so a broken heap is caught here, not later. */
	memset(block, 0xA5, 4U * 1024U);
	k_free(block);

	return 0;
}

static int stage_injected_fault(void)
{
#if defined(CONFIG_APP_SELFTEST_FAULT_INJECT)
	if (boot_guard_take_fault_injection()) {
		return -EIO;
	}
#endif
	return 0;
}

static const struct stage stages[] = {
	{STAGE_FIRMWARE, stage_firmware},
	{STAGE_ENTROPY, stage_entropy},
	{STAGE_HEAP, stage_heap},
	{STAGE_INJECTED, stage_injected_fault},
};

struct watchdog_handle {
	const struct device *dev;
	int channel;
};

static int watchdog_arm(struct watchdog_handle *wdt)
{
	wdt->dev = NULL;
	wdt->channel = -1;

	if (!IS_ENABLED(CONFIG_WATCHDOG) || !DT_HAS_ALIAS(watchdog0)) {
		return -ENOTSUP;
	}

	wdt->dev = DEVICE_DT_GET(DT_ALIAS(watchdog0));
	if (!device_is_ready(wdt->dev)) {
		wdt->dev = NULL;
		return -ENODEV;
	}

	struct wdt_timeout_cfg cfg = {
		.flags = WDT_FLAG_RESET_SOC,
		.window = {
			.min = 0U,
			.max = CONFIG_APP_SELFTEST_WATCHDOG_TIMEOUT_MS,
		},
	};

	wdt->channel = wdt_install_timeout(wdt->dev, &cfg);
	if (wdt->channel < 0) {
		int rc = wdt->channel;

		wdt->dev = NULL;
		wdt->channel = -1;
		return rc;
	}

	if (wdt_setup(wdt->dev, 0) != 0) {
		wdt->dev = NULL;
		return -EIO;
	}

	return 0;
}

static void watchdog_feed(const struct watchdog_handle *wdt)
{
	if (wdt->dev != NULL) {
		(void)wdt_feed(wdt->dev, wdt->channel);
	}
}

static void watchdog_disarm(const struct watchdog_handle *wdt)
{
	if (wdt->dev != NULL) {
		(void)wdt_disable(wdt->dev);
	}
}

int self_test_run(struct self_test_report *report)
{
	struct watchdog_handle wdt;
	int64_t start = k_uptime_get();
	int rc;

	if (report == NULL) {
		return -EINVAL;
	}

	*report = (struct self_test_report){0};

	rc = watchdog_arm(&wdt);
	report->watchdog_armed = (rc == 0);
	if (rc != 0) {
		LOG_WRN("self-test running without watchdog: %d", rc);
		if (IS_ENABLED(CONFIG_APP_SELFTEST_REQUIRE_WATCHDOG)) {
			report->error = rc;
			report->failed_stage = "watchdog";
			return rc;
		}
	}

	LOG_INF("self-test: %zu stages, watchdog %s", ARRAY_SIZE(stages),
		report->watchdog_armed ? "armed" : "unavailable");

	for (size_t i = 0U; i < ARRAY_SIZE(stages); i++) {
		watchdog_feed(&wdt);

		rc = stages[i].run();
		if (rc != 0) {
			report->error = rc;
			report->failed_stage = stages[i].name;
			report->duration_ms = (uint32_t)(k_uptime_get() - start);
			LOG_ERR("self-test stage \"%s\" failed: %d", stages[i].name, rc);

			/* Disarm before returning: the caller decides whether to
			 * reset immediately (boot policy) or report the failure
			 * (shell). A hang inside a stage is still caught by the
			 * armed watchdog.
			 */
			watchdog_disarm(&wdt);
			return rc;
		}
	}

	watchdog_feed(&wdt);
	watchdog_disarm(&wdt);

	report->passed = true;
	report->duration_ms = (uint32_t)(k_uptime_get() - start);
	LOG_INF("self-test passed in %u ms", report->duration_ms);

	return 0;
}
