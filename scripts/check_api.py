#!/usr/bin/env python3
# Copyright (c) 2026 Secure OTA contributors
# SPDX-License-Identifier: Apache-2.0
"""Check that the Zephyr APIs used by this project exist in the pinned release.

The firmware cannot be built on every developer machine, but API drift after a
Zephyr upgrade is exactly the kind of breakage that is easy to miss in review.
This script downloads the few headers the application depends on from the
revision pinned in west.yml and verifies that every symbol we reference is
still declared.

Run it in CI before the (slower) Zephyr build matrix, and after bumping
west.yml.

    python scripts/check_api.py
"""

from __future__ import annotations

import argparse
import re
import sys
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RAW = "https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/{rev}/{path}"

# header -> symbols referenced by app/ (declarations, macros or struct fields)
REQUIRED: dict[str, tuple[str, ...]] = {
    "include/zephyr/dfu/mcuboot.h": (
        "boot_read_bank_header",
        "boot_is_img_confirmed",
        "boot_write_img_confirmed",
        "boot_fetch_active_slot",
        "mcuboot_swap_type",
        "BOOT_SWAP_TYPE_TEST",
        "BOOT_SWAP_TYPE_REVERT",
    ),
    "include/zephyr/settings/settings.h": (
        "settings_subsys_init",
        "settings_load_one",
        "settings_save_one",
        "settings_delete",
    ),
    "include/zephyr/drivers/watchdog.h": (
        "wdt_install_timeout",
        "wdt_setup",
        "wdt_feed",
        "wdt_disable",
        "WDT_FLAG_RESET_SOC",
        "struct wdt_timeout_cfg",
    ),
    "include/zephyr/random/random.h": ("sys_rand32_get",),
    "include/zephyr/bluetooth/bluetooth.h": (
        "bt_enable",
        "bt_le_adv_start",
        "BT_LE_ADV_CONN_FAST_1",
    ),
    "include/zephyr/bluetooth/conn.h": ("BT_CONN_CB_DEFINE",),
    "include/zephyr/net/net_if.h": ("net_if_get_default", "net_if_is_up"),
    "include/zephyr/net/net_mgmt.h": (
        "net_mgmt",
        "net_mgmt_init_event_callback",
        "net_mgmt_add_event_callback",
    ),
    "include/zephyr/net/wifi_mgmt.h": (
        "struct wifi_connect_req_params",
        "struct wifi_status",
        "NET_REQUEST_WIFI_CONNECT",
        "NET_EVENT_WIFI_CONNECT_RESULT",
        "NET_EVENT_WIFI_DISCONNECT_RESULT",
    ),
    "include/zephyr/net/wifi.h": (
        "WIFI_SECURITY_TYPE_PSK",
        "WIFI_SECURITY_TYPE_NONE",
        "WIFI_CHANNEL_ANY",
    ),
    "include/zephyr/net/dhcpv4.h": ("net_dhcpv4_start",),
    "subsys/testsuite/ztest/include/zephyr/ztest_test.h": ("ZTEST_SUITE",),
    "subsys/testsuite/ztest/include/zephyr/ztest_assert.h": (
        "zassert_ok",
        "zassert_not_ok",
        "zassert_str_equal",
    ),
}

# Kconfig symbols that are easy to rename across releases.
KCONFIG_SOURCES = {
    "modules/Kconfig.mcuboot": (
        "config MCUBOOT_BOOTLOADER_MODE_SWAP_SCRATCH",
        "config MCUBOOT_BOOTLOADER_NO_DOWNGRADE",
    ),
    "subsys/dfu/Kconfig": (
        "config MCUBOOT_IMG_MANAGER",
        "config IMG_MANAGER",
    ),
    "subsys/settings/Kconfig": ("config SETTINGS_NVS",),
    "subsys/mgmt/mcumgr/Kconfig": ("menuconfig MCUMGR",),
    "subsys/mgmt/mcumgr/grp/img_mgmt/Kconfig": ("menuconfig MCUMGR_GRP_IMG",),
    "subsys/mgmt/mcumgr/transport/Kconfig.bluetooth": (
        "menuconfig MCUMGR_TRANSPORT_BT",
    ),
    "subsys/mgmt/mcumgr/transport/Kconfig.udp": (
        "config MCUMGR_TRANSPORT_UDP",
        "config MCUMGR_TRANSPORT_UDP_PORT",
    ),
    "share/sysbuild/images/bootloader/Kconfig": (
        "config BOOTLOADER_MCUBOOT",
        "config BOOT_SIGNATURE_TYPE_ECDSA_P256",
        "config BOOT_SIGNATURE_KEY_FILE",
        "config MCUBOOT_MODE_SWAP_SCRATCH",
    ),
    "subsys/testsuite/ztest/Kconfig": (
        "config ZTEST",
        "config ZTEST_ASSERT_VERBOSE",
    ),
}


def pinned_revision() -> str:
    text = (ROOT / "west.yml").read_text(encoding="utf-8")
    match = re.search(r"^\s*revision:\s*(\S+)\s*$", text, re.MULTILINE)
    if match is None:
        raise SystemExit("error: no revision found in west.yml")
    return match.group(1)


def fetch(rev: str, path: str) -> str | None:
    url = RAW.format(rev=rev, path=path)
    try:
        with urllib.request.urlopen(url, timeout=30) as response:
            return response.read().decode("utf-8", errors="replace")
    except urllib.error.HTTPError as exc:
        if exc.code == 404:
            return None
        raise


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--revision", help="Zephyr revision (default: west.yml)")
    args = parser.parse_args()

    rev = args.revision or pinned_revision()
    print(f"[api] checking Zephyr {rev}")

    failures: list[str] = []

    for path, symbols in REQUIRED.items():
        text = fetch(rev, path)
        if text is None:
            failures.append(f"{path}: header not found")
            continue
        for symbol in symbols:
            if symbol not in text:
                failures.append(f"{path}: missing {symbol}")

    for path, symbols in KCONFIG_SOURCES.items():
        text = fetch(rev, path)
        if text is None:
            failures.append(f"{path}: Kconfig file not found")
            continue
        for symbol in symbols:
            if symbol not in text:
                failures.append(f"{path}: missing \"{symbol}\"")

    if failures:
        for failure in failures:
            print(f"[api] FAIL: {failure}", file=sys.stderr)
        return 1

    total = sum(len(v) for v in REQUIRED.values()) + sum(
        len(v) for v in KCONFIG_SOURCES.values()
    )
    print(f"[api] {total} symbols present in Zephyr {rev}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
