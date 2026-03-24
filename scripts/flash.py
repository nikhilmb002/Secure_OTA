#!/usr/bin/env python3
# Copyright (c) 2026 Secure OTA contributors
# SPDX-License-Identifier: Apache-2.0
"""Flash a built image with west.

    python scripts/flash.py --variant ble
    python scripts/flash.py --variant wifi --erase
    python scripts/flash.py --variant ble --build-dir build/ble-local

The ESP32-S3 ROM loader needs the board in download mode: hold BOOT, tap
RESET, release BOOT. west uses the `esp32` runner (esptool) by default for
this board.
"""

from __future__ import annotations

import argparse
import importlib.util
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def west_command() -> list[str]:
    exe = shutil.which("west")
    if exe:
        return [exe]
    if importlib.util.find_spec("west") is not None:
        return [sys.executable, "-m", "west"]
    raise SystemExit("error: west is not installed (pip install west)")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--variant", choices=["ble", "wifi", "none"], default="ble")
    parser.add_argument("--build-dir", type=Path)
    parser.add_argument("--erase", action="store_true", help="erase the whole flash first")
    parser.add_argument("--runner", help="west runner override (default: board default)")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()

    build_dir = args.build_dir or ROOT / "build" / args.variant
    if not (build_dir / "build.ninja").is_file():
        raise SystemExit(
            f"error: {build_dir} does not contain a build\n"
            f"       run: python scripts/build.py --variant {args.variant}"
        )

    cmd = [*west_command(), "flash", "-d", str(build_dir)]
    if args.runner:
        cmd.extend(["--runner", args.runner])
    if args.erase:
        cmd.append("--erase")

    print("[flash] $", " ".join(cmd))
    if args.dry_run:
        return 0

    rc = subprocess.run(cmd, cwd=ROOT).returncode
    if rc != 0:
        print("[flash] west flash failed", file=sys.stderr)
    return rc


if __name__ == "__main__":
    sys.exit(main())
