/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Bench diagnostics. Only compiled when CONFIG_APP_SHELL is enabled; the
 * production configuration leaves the shell out entirely.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/reboot.h>

#include "boot_guard.h"
#include "ota_manager.h"
#include "self_test.h"

static void print_slot(const struct shell *sh, const char *name,
		       const struct fw_slot_info *slot)
{
	char version[OTA_VERSION_STR_MAX] = "invalid";

	if (slot->valid) {
		(void)ota_version_to_str(&slot->version, version, sizeof(version));
		shell_print(sh, "  %-7s %s (%u bytes)", name, version, slot->image_size);
	} else {
		shell_print(sh, "  %-7s <empty>", name);
	}
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct ota_status status;
	int rc = ota_manager_status(&status);

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (rc != 0 && rc != -ENOENT) {
		shell_error(sh, "cannot read status: %d", rc);
		return rc;
	}

	shell_print(sh, "running slot:  %u", status.fw.active_slot);
	shell_print(sh, "confirmed:     %s", status.fw.confirmed ? "yes" : "no");
	shell_print(sh, "update:        %s", status.fw.update_pending ? "pending"
					     : status.fw.revert_pending ? "revert pending"
									: "none");
	shell_print(sh, "slot size:     %u bytes", status.fw.slot_size);
	print_slot(sh, "slot0", &status.fw.slot[0]);
	print_slot(sh, "slot1", &status.fw.slot[1]);
	shell_print(sh, "boot attempts: %u/%u", status.boot_attempts,
		    status.max_boot_attempts);
	shell_print(sh, "last decision: %d (%s)", status.last_action, status.last_reason);

	return 0;
}

static const char *verdict_str(enum ota_verdict verdict)
{
	switch (verdict) {
	case OTA_VERDICT_ACCEPT:
		return "accept";
	case OTA_VERDICT_REJECT_MALFORMED:
		return "reject (malformed)";
	case OTA_VERDICT_REJECT_UNTRUSTED_KEY:
		return "reject (untrusted key)";
	case OTA_VERDICT_REJECT_DOWNGRADE:
		return "reject (downgrade)";
	default:
		return "reject (unknown)";
	}
}

static int cmd_staged(const struct shell *sh, size_t argc, char **argv)
{
	struct ota_status status;
	struct ota_upgrade_decision decision;
	int rc = ota_manager_status(&status);

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (rc != 0 && rc != -ENOENT) {
		shell_error(sh, "cannot read status: %d", rc);
		return rc;
	}

	if (!status.fw.slot[1].valid) {
		shell_print(sh, "no staged image in slot1");
		return 0;
	}

	decision = ota_manager_check_staged(&status);
	shell_print(sh, "staged image policy: %s", verdict_str(decision.verdict));
	shell_print(sh, "reason: %s", decision.reason);
	shell_print(sh, "MCUboot is the enforcing party; this is a pre-flight check.");

	return decision.verdict == OTA_VERDICT_ACCEPT ? 0 : 1;
}

static int cmd_confirm(const struct shell *sh, size_t argc, char **argv)
{
	int rc = ota_manager_confirm();

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (rc != 0) {
		shell_error(sh, "confirmation failed: %d", rc);
		return rc;
	}

	shell_print(sh, "image marked confirmed");
	return 0;
}

static int cmd_selftest(const struct shell *sh, size_t argc, char **argv)
{
	struct self_test_report report;
	int rc;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	rc = self_test_run(&report);
	if (rc != 0) {
		shell_error(sh, "self-test failed at \"%s\": %d",
			    report.failed_stage != NULL ? report.failed_stage : "?",
			    report.error);
		return rc;
	}

	shell_print(sh, "self-test passed in %u ms (watchdog %s)", report.duration_ms,
		    report.watchdog_armed ? "armed" : "unavailable");
	return 0;
}

static int cmd_rollback(const struct shell *sh, size_t argc, char **argv)
{
	struct ota_status status;
	int rc = ota_manager_status(&status);

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (rc != 0 && rc != -ENOENT) {
		shell_error(sh, "cannot read status: %d", rc);
		return rc;
	}

	if (status.fw.confirmed) {
		shell_warn(sh, "the running image is confirmed; MCUboot will not revert it");
		shell_warn(sh, "upload and test a new image, or reflash the previous one");
		return -EACCES;
	}

	shell_warn(sh, "rebooting without confirmation; MCUboot will revert");
	k_sleep(K_MSEC(100));
	sys_reboot(SYS_REBOOT_COLD);

	return 0;
}

static int cmd_inject(const struct shell *sh, size_t argc, char **argv)
{
	bool enable = true;
	int rc;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

#if defined(CONFIG_APP_SELFTEST_FAULT_INJECT)
	if (argc > 1) {
		if (strcmp(argv[1], "off") == 0) {
			enable = false;
		} else if (strcmp(argv[1], "on") != 0) {
			shell_error(sh, "usage: ota inject [on|off]");
			return -EINVAL;
		}
	}

	rc = boot_guard_arm_fault_injection(enable);
	if (rc != 0) {
		shell_error(sh, "cannot persist injection flag: %d", rc);
		return rc;
	}

	shell_print(sh, "self-test failure %s for the next boot",
		    enable ? "armed" : "disarmed");
	return 0;
#else
	shell_error(sh, "fault injection is disabled in this build");
	return -ENOTSUP;
#endif
}

SHELL_STATIC_SUBCMD_SET_CREATE(
	ota_cmds,
	SHELL_CMD(status, NULL, "Show image, slot and boot-attempt state", cmd_status),
	SHELL_CMD(staged, NULL, "Evaluate the staged image against the local policy", cmd_staged),
	SHELL_CMD(confirm, NULL, "Force image confirmation (bench only)", cmd_confirm),
	SHELL_CMD(selftest, NULL, "Run the self-test without confirming", cmd_selftest),
	SHELL_CMD(rollback, NULL, "Reboot without confirming to trigger a revert", cmd_rollback),
	SHELL_CMD_ARG(inject, NULL, "Arm a self-test failure for the next boot [on|off]",
		      cmd_inject, 1, 1),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(ota, &ota_cmds, "Secure OTA diagnostics", NULL);
