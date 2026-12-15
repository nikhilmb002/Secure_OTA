#!/usr/bin/env python3
# Copyright (c) 2026 Secure OTA contributors
# SPDX-License-Identifier: Apache-2.0
"""Build one transport variant of the Secure OTA firmware.

The script wraps `west build --sysbuild` so that every developer produces the
same image: same board, same signing key, same version, same transport
fragment. It also performs a post-build sanity check on the signed image
(slot fit and, when the public key is available, signature verification).

Examples:

    python scripts/build.py --variant ble
    python scripts/build.py --variant wifi --build-dir build/wifi-local
    python scripts/build.py --variant ble --version 1.0.0+0 --pristine
"""

from __future__ import annotations

import argparse
import importlib.util
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BOARD = "esp32s3_devkitc/esp32s3/procpu"
SLOT_SIZE = 1344 * 1024  # matches the ESP32-S3 4 MB AMP layout
HEADER_AND_TRAILER = 8 * 1024  # conservative allowance for metadata
BOOT_PARTITION = 64 * 1024  # boot_partition on the same layout

VARIANTS = {
    "ble": "conf/ble.conf",
    "wifi": "conf/wifi.conf",
    "none": None,
}


def west_command() -> list[str]:
    exe = shutil.which("west")
    if exe:
        return [exe]

    if importlib.util.find_spec("west") is not None:
        return [sys.executable, "-m", "west"]

    raise SystemExit("error: west is not installed (pip install west)")


def imgtool_command() -> list[str] | None:
    exe = shutil.which("imgtool")
    if exe:
        return [exe]
    if importlib.util.find_spec("imgtool") is not None:
        return [sys.executable, "-m", "imgtool"]
    return None


def default_version() -> str:
    version = (ROOT / "VERSION").read_text(encoding="utf-8").strip()
    return version if "+" in version else f"{version}+0"


def find_signed_image(build_dir: Path) -> Path | None:
    candidates = [
        build_dir / "app" / "zephyr" / "zephyr.signed.bin",
        build_dir / "zephyr" / "zephyr.signed.bin",
    ]
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    return None


def check_bootloader(build_dir: Path) -> bool:
    """Fail if MCUboot no longer fits its 64 KiB partition."""
    candidates = [
        build_dir / "mcuboot" / "zephyr" / "zephyr.bin",
        build_dir / "bootloader" / "mcuboot" / "zephyr" / "zephyr.bin",
    ]

    for candidate in candidates:
        if candidate.is_file():
            size = candidate.stat().st_size
            if size > BOOT_PARTITION:
                print(
                    f"[build] FAIL: MCUboot is {size} bytes and overflows its "
                    f"{BOOT_PARTITION}-byte partition",
                    file=sys.stderr,
                )
                return False
            print(f"[build] MCUboot: {size} / {BOOT_PARTITION} bytes "
                  f"({100 * size // BOOT_PARTITION}% of partition)")
            return True

    print("[build] MCUboot binary not found; size check skipped")
    return True


def verify_image(image: Path, key: Path, imgtool: list[str] | None) -> bool:
    size = image.stat().st_size

    if size > SLOT_SIZE - HEADER_AND_TRAILER:
        print(
            f"[build] FAIL: image is {size} bytes; the slot is {SLOT_SIZE} bytes "
            f"and needs ~{HEADER_AND_TRAILER} for metadata",
            file=sys.stderr,
        )
        return False

    print(f"[build] signed image: {image} ({size} / {SLOT_SIZE} bytes)")

    if imgtool is None:
        print("[build] imgtool not available; skipping signature verification")
        return True

    result = subprocess.run(
        [*imgtool, "verify", "-k", str(key), str(image)],
        capture_output=True,
        text=True,
    )
    if result.returncode != 0:
        print(f"[build] FAIL: imgtool verify failed\n{result.stdout}{result.stderr}",
              file=sys.stderr)
        return False

    print("[build] signature and digest verified")
    return True


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--variant", choices=sorted(VARIANTS), default="ble")
    parser.add_argument("--board", default=BOARD)
    parser.add_argument("--build-dir", type=Path)
    parser.add_argument(
        "--version",
        default=default_version(),
        help="image version, major.minor.revision+build (default: VERSION)",
    )
    parser.add_argument(
        "--key",
        type=Path,
        default=ROOT / "keys" / "dev" / "fw-signing.pem",
        help="signing private key (default: keys/dev/fw-signing.pem)",
    )
    parser.add_argument("--pristine", action="store_true", help="discard the build directory")
    parser.add_argument(
        "--extra-mcuboot-conf",
        type=Path,
        action="append",
        help="extra Kconfig fragment for the MCUboot image, applied after "
        "sysbuild/mcuboot.conf (repeatable)",
    )
    parser.add_argument(
        "--no-mcuboot-conf",
        action="store_true",
        help="build MCUboot with its upstream defaults instead of the "
        "project fragment",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="print the command without executing it",
    )
    args = parser.parse_args()

    build_dir = args.build_dir or ROOT / "build" / args.variant
    key = args.key.resolve()
    pub = key.with_suffix(".pub.pem")

    if not key.is_file():
        raise SystemExit(
            f"error: signing key not found: {key}\n"
            "       generate one with: python scripts/gen_keys.py --out keys/dev"
        )

    conf = VARIANTS[args.variant]
    west = ["west"] if args.dry_run else west_command()
    cmd = [
        *west,
        "build",
        "-b",
        args.board,
        str(ROOT / "app"),
        "--sysbuild",
        "-d",
        str(build_dir),
        "--",
        f'-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE="{key.as_posix()}"',
        f'-DCONFIG_MCUBOOT_IMGTOOL_SIGN_VERSION="{args.version}"',
    ]
    if conf is not None:
        cmd.append(f"-Dapp_EXTRA_CONF_FILE={(ROOT / 'app' / conf).as_posix()}")
    mcuboot_confs: list[Path] = []
    if not args.no_mcuboot_conf:
        mcuboot_confs.append(ROOT / "sysbuild" / "mcuboot.conf")
    mcuboot_confs.extend(args.extra_mcuboot_conf or [])

    if mcuboot_confs:
        resolved = []
        for mcuboot_conf in mcuboot_confs:
            mcuboot_conf = mcuboot_conf.resolve()
            if not mcuboot_conf.is_file():
                raise SystemExit(f"error: MCUboot fragment not found: {mcuboot_conf}")
            resolved.append(mcuboot_conf.as_posix())
        cmd.append(f"-Dmcuboot_EXTRA_CONF_FILE={';'.join(resolved)}")
    if args.pristine:
        cmd.append("-p=always")

    print("[build] $", " ".join(cmd))
    if args.dry_run:
        return 0

    rc = subprocess.run(cmd, cwd=ROOT).returncode
    if rc != 0:
        print("[build] west build failed", file=sys.stderr)
        return rc

    image = find_signed_image(build_dir)
    if image is None:
        print(f"[build] FAIL: no signed image under {build_dir}", file=sys.stderr)
        return 1

    verify_key = pub if pub.is_file() else key
    if not check_bootloader(build_dir):
        return 1

    return 0 if verify_image(image, verify_key, imgtool_command()) else 1


if __name__ == "__main__":
    sys.exit(main())
