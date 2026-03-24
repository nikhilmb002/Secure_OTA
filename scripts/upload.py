#!/usr/bin/env python3
# Copyright (c) 2026 Secure OTA contributors
# SPDX-License-Identifier: Apache-2.0
"""Push a signed image with the reference MCUmgr client.

    python scripts/upload.py --variant ble upload build/ble/app/zephyr/zephyr.signed.bin --test
    python scripts/upload.py --variant ble list
    python scripts/upload.py --variant wifi --connstring 192.0.2.10:1337 list
    python scripts/upload.py --variant ble reset

This is a convenience wrapper around `mcumgr`, not a reimplementation of SMP.
The same operations can be run by hand; see docs/mcumgr-usage.md.
"""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

BLE_PEER = "peer_name=SecureOTA-S3"
DEFAULT_UDP = "192.0.2.10:1337"

HASH_RE = re.compile(r"hash:\s*([0-9a-fA-F]+)")


def mcumgr_command() -> list[str]:
    exe = shutil.which("mcumgr")
    if exe:
        return [exe]
    raise SystemExit(
        "error: mcumgr is not installed\n"
        "       go install github.com/apache/mynewt-mcumgr-cli/mcumgr@latest"
    )


def client(args: argparse.Namespace) -> list[str]:
    return ["mcumgr"] if args.dry_run else mcumgr_command()


def connection(args: argparse.Namespace) -> list[str]:
    conntype = args.conntype or ("ble" if args.variant == "ble" else "udp")
    connstring = args.connstring or (BLE_PEER if conntype == "ble" else DEFAULT_UDP)

    cmd = ["--conntype", conntype, "--connstring", connstring]
    if conntype == "ble" and args.hci is not None:
        cmd.extend(["--hci", str(args.hci)])
    return cmd


def run(cmd: list[str], dry_run: bool) -> subprocess.CompletedProcess[str]:
    print("[upload] $", " ".join(cmd))
    if dry_run:
        return subprocess.CompletedProcess(cmd, 0, "", "")
    return subprocess.run(cmd, text=True, capture_output=True)


def upload(args: argparse.Namespace) -> int:
    base = [*client(args), *connection(args)]
    image = Path(args.image)
    if not image.is_file():
        raise SystemExit(f"error: image not found: {image}")

    result = run([*base, "image", "upload", str(image)], args.dry_run)
    sys.stdout.write(result.stdout)
    sys.stderr.write(result.stderr)
    if result.returncode != 0:
        return result.returncode

    if not args.test:
        print("[upload] uploaded; mark it for a test boot with `image test <hash>`")
        return 0

    if args.dry_run:
        return 0

    # Newer mcumgr prints the hash after a successful upload; fall back to
    # asking the device when the output format changes.
    match = HASH_RE.search(result.stdout)
    if match is None:
        listing = run([*base, "image", "list"], False)
        match = HASH_RE.search(listing.stdout)
    if match is None:
        print("[upload] cannot determine image hash; run `image list` manually",
              file=sys.stderr)
        return 1

    test = run([*base, "image", "test", match.group(1)], args.dry_run)
    sys.stdout.write(test.stdout)
    sys.stderr.write(test.stderr)
    if test.returncode == 0:
        print(f"[upload] image {match.group(1)} marked for test; reset to apply")
    return test.returncode


def simple(args: argparse.Namespace, subcommand: list[str]) -> int:
    result = run([*client(args), *connection(args), *subcommand], args.dry_run)
    sys.stdout.write(result.stdout)
    sys.stderr.write(result.stderr)
    return result.returncode


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--variant", choices=["ble", "wifi"], default="ble")
    parser.add_argument("--conntype", choices=["ble", "udp"])
    parser.add_argument("--connstring", help="MCUmgr connection string")
    parser.add_argument("--hci", type=int, help="BLE HCI adapter index")
    parser.add_argument("--dry-run", action="store_true")

    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--dry-run", action="store_true", default=argparse.SUPPRESS)

    sub = parser.add_subparsers(dest="command", required=True)

    up = sub.add_parser("upload", help="upload a signed image", parents=[common])
    up.add_argument("image")
    up.add_argument("--test", action="store_true", help="mark the image for a test boot")

    listing = sub.add_parser("list", help="show image slots", parents=[common])
    listing.set_defaults(handler=lambda a: simple(a, ["image", "list"]))

    test = sub.add_parser("test", help="mark an uploaded image for a test boot", parents=[common])
    test.add_argument("hash")

    confirm = sub.add_parser(
        "confirm", help="confirm the running image (bench only)", parents=[common]
    )
    confirm.add_argument("hash")

    reset = sub.add_parser("reset", help="reboot the device", parents=[common])
    reset.set_defaults(handler=lambda a: simple(a, ["reset"]))

    args = parser.parse_args()

    if args.command == "upload":
        return upload(args)
    if args.command == "test":
        return simple(args, ["image", "test", args.hash])
    if args.command == "confirm":
        return simple(args, ["image", "confirm", args.hash])

    handler = getattr(args, "handler", None)
    if handler is None:
        parser.error("no command selected")
    return int(handler(args))


if __name__ == "__main__":
    sys.exit(main())
