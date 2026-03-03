/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Power-on self-test that gates image confirmation.
 */

#ifndef APP_SELF_TEST_H_
#define APP_SELF_TEST_H_

#include <stdbool.h>
#include <stdint.h>

struct self_test_report {
	bool passed;
	const char *failed_stage;
	int error;
	uint32_t duration_ms;
	bool watchdog_armed;
};

/**
 * Run all self-test stages under watchdog supervision.
 *
 * The report is always populated. Injection, when armed, is consumed by this
 * call even if the test passes, so a fault cannot leak into a later boot.
 *
 * @retval 0 if every stage passed
 * @retval negative error of the first failing stage
 */
int self_test_run(struct self_test_report *report);

#endif /* APP_SELF_TEST_H_ */
