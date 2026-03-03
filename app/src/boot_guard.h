/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Persisted boot-attempt accounting.
 *
 * MCUboot only knows whether an image was confirmed. It does not know how
 * many times the application tried and failed to reach a healthy state. This
 * module keeps that counter in NVS so the policy survives resets and power
 * loss, and so a device that resets before self-test cannot loop forever.
 */

#ifndef APP_BOOT_GUARD_H_
#define APP_BOOT_GUARD_H_

#include <stdbool.h>
#include <stdint.h>

/** Load persisted state. Must be called once, before any other function. */
void boot_guard_init(void);

/** Number of unconfirmed boots, including the current one. */
uint8_t boot_guard_attempts(void);

/** Persist the current boot. Returns 0 on success. */
int boot_guard_record_boot(void);

/** Clear the counter and the persisted entry. Returns 0 on success. */
int boot_guard_clear(void);

/*
 * Test support: arm a self-test failure for the next boot only. The flag is
 * consumed by self_test_run() before any stage executes, so rolling back to
 * the previous image does not inherit the injected fault.
 */
int boot_guard_arm_fault_injection(bool enable);

/** Read and clear the one-shot fault flag. */
bool boot_guard_take_fault_injection(void);

#endif /* APP_BOOT_GUARD_H_ */
