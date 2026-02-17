#!/usr/bin/env python3
# Copyright (c) 2026 Secure OTA contributors
# SPDX-License-Identifier: Apache-2.0
"""Generate the development firmware signing key.

The private key is written with restrictive permissions and is ignored by git.
Production keys must be generated on the offline signing host; this script is
for development and CI only.
"""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import os
import shutil
import subprocess
import sys
from pathlib import Path

KEY_TYPE = "ecdsa-p256"
DEFAULT_NAME = "fw-signing"


def find_imgtool() -> list[str] | None:
    exe = shutil.which("imgtool")
    if exe:
        return [exe]
    if importlib.util.find_spec("imgtool") is not None:
        return [sys.executable, "-m", "imgtool"]
    return None


def run(cmd: list[str]) -> None:
    print("[gen_keys] $", " ".join(cmd))
    subprocess.run(cmd, check=True)


def generate_with_imgtool(imgtool: list[str], key_path: Path) -> None:
    run([*imgtool, "keygen", "-k", str(key_path), "-t", KEY_TYPE])


def generate_with_openssl(key_path: Path) -> None:
    if shutil.which("openssl") is None:
        raise SystemExit(
            "error: neither imgtool nor openssl is available.\n"
            "       pip install imgtool"
        )
    run(
        [
            "openssl",
            "ecparam",
            "-name",
            "prime256v1",
            "-genkey",
            "-noout",
            "-out",
            str(key_path),
        ]
    )


def export_public_key(key_path: Path, pub_path: Path) -> str | None:
    """Write the public PEM and return its SHA-256 fingerprint (hex)."""
    try:
        from cryptography.hazmat.primitives import serialization

        private_key = serialization.load_pem_private_key(key_path.read_bytes(), password=None)
        public_key = private_key.public_key()
        pem = public_key.public_bytes(
            encoding=serialization.Encoding.PEM,
            format=serialization.PublicFormat.SubjectPublicKeyInfo,
        )
        der = public_key.public_bytes(
            encoding=serialization.Encoding.DER,
            format=serialization.PublicFormat.SubjectPublicKeyInfo,
        )
        pub_path.write_bytes(pem)
        return hashlib.sha256(der).hexdigest()
    except ImportError:
        pass

    if shutil.which("openssl") is None:
        return None

    run(["openssl", "pkey", "-in", str(key_path), "-pubout", "-out", str(pub_path)])
    der = subprocess.run(
        [
            "openssl",
            "pkey",
            "-pubin",
            "-in",
            str(pub_path),
            "-outform",
            "DER",
        ],
        check=True,
        capture_output=True,
    ).stdout
    return hashlib.sha256(der).hexdigest()


def is_git_ignored(path: Path) -> bool:
    try:
        result = subprocess.run(
            ["git", "check-ignore", "-q", str(path)],
            capture_output=True,
        )
    except FileNotFoundError:
        return False
    return result.returncode == 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--out",
        type=Path,
        default=Path("keys/dev"),
        help="output directory (default: keys/dev)",
    )
    parser.add_argument(
        "--name",
        default=DEFAULT_NAME,
        help=f"key basename without extension (default: {DEFAULT_NAME})",
    )
    parser.add_argument(
        "--force",
        action="store_true",
        help="overwrite an existing key pair (destroys the old key)",
    )
    args = parser.parse_args()

    key_path = args.out / f"{args.name}.pem"
    pub_path = args.out / f"{args.name}.pub.pem"

    if key_path.exists() and not args.force:
        raise SystemExit(
            f"error: {key_path} already exists; use --force to replace it.\n"
            "       Replacing a key invalidates the bootloader's embedded public key."
        )

    args.out.mkdir(parents=True, exist_ok=True)
    try:
        os.chmod(args.out, 0o700)
    except OSError:
        pass

    imgtool = find_imgtool()
    if imgtool is not None:
        generate_with_imgtool(imgtool, key_path)
    else:
        generate_with_openssl(key_path)

    fingerprint = export_public_key(key_path, pub_path)

    try:
        os.chmod(key_path, 0o600)
        os.chmod(pub_path, 0o644)
    except OSError:
        pass

    print(f"[gen_keys] generated {KEY_TYPE} key: {key_path}")
    print(f"[gen_keys] public key:               {pub_path}")
    if fingerprint:
        print(f"[gen_keys] public key SHA-256:       {fingerprint}")
    print("[gen_keys] build with: python scripts/build.py --variant ble")

    if not is_git_ignored(key_path):
        print(
            f"[gen_keys] WARNING: {key_path} is not git-ignored; "
            "do not commit it.",
            file=sys.stderr,
        )

    return 0


if __name__ == "__main__":
    sys.exit(main())
