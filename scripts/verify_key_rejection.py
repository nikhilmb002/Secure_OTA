#!/usr/bin/env python3
# Copyright (c) 2026 Secure OTA contributors
# SPDX-License-Identifier: Apache-2.0
"""Prove that MCUboot's verification step rejects the wrong key.

This is a host-side check of the exact signature format used on the device:

1. sign a deterministic payload with key A,
2. verify it with the matching public key (must pass),
3. verify it with an unrelated public key (must fail),
4. verify a payload signed by key B with key A (must fail),
5. flip one payload byte and verify again with key A (must fail),
6. verify an unsigned image (must fail).

Run it in CI and before provisioning a production bootloader. Exit status is
non-zero if any expectation is violated.
"""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

IMAGE_VERSION = "1.0.1+0"
SLOT_SIZE = 0x150000  # 1344 KiB, matching the ESP32-S3 layout
MAX_SECTORS = 384


def find_imgtool() -> list[str]:
    exe = shutil.which("imgtool")
    if exe:
        return [exe]
    if importlib.util.find_spec("imgtool") is not None:
        return [sys.executable, "-m", "imgtool"]
    raise SystemExit("error: imgtool is not installed (pip install imgtool)")


def make_payload(size: int = 64 * 1024) -> bytes:
    """Deterministic, non-compressible-looking payload."""
    out = bytearray()
    counter = 0
    while len(out) < size:
        out.extend(hashlib.sha256(f"secure-ota-{counter}".encode()).digest())
        counter += 1
    return bytes(out[:size])


def run(cmd: list[str]) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, capture_output=True, text=True)


def sign(imgtool: list[str], key: Path, src: Path, dst: Path) -> None:
    cmd = [
        *imgtool,
        "sign",
        "--key",
        str(key),
        "--version",
        IMAGE_VERSION,
        "--header-size",
        "0x200",
        "--align",
        "8",
        "--slot-size",
        hex(SLOT_SIZE),
        "--max-sectors",
        str(MAX_SECTORS),
        "--pad-header",
        "--pad",
        str(src),
        str(dst),
    ]
    result = run(cmd)
    if result.returncode != 0:
        raise SystemExit(
            "error: imgtool sign failed\n" + result.stdout + result.stderr
        )


def verify(imgtool: list[str], pub: Path, image: Path) -> int:
    result = run([*imgtool, "verify", "-k", str(pub), str(image)])
    return result.returncode


def export_public(key: Path, pub: Path) -> None:
    from cryptography.hazmat.primitives import serialization

    private_key = serialization.load_pem_private_key(key.read_bytes(), password=None)
    pub.write_bytes(
        private_key.public_key().public_bytes(
            encoding=serialization.Encoding.PEM,
            format=serialization.PublicFormat.SubjectPublicKeyInfo,
        )
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--keep",
        action="store_true",
        help="keep the generated images and keys for inspection",
    )
    args = parser.parse_args()

    imgtool = find_imgtool()
    workdir = Path(tempfile.mkdtemp(prefix="ota-keycheck-"))
    failures: list[str] = []

    def expect(name: str, actual_ok: bool, detail: str = "") -> None:
        status = "PASS" if actual_ok else "FAIL"
        print(f"[keycheck] {status}: {name}" + (f" ({detail})" if detail else ""))
        if not actual_ok:
            failures.append(name)

    try:
        key_a = workdir / "a.pem"
        key_b = workdir / "b.pem"
        pub_a = workdir / "a.pub.pem"
        pub_b = workdir / "b.pub.pem"

        for key, pub in ((key_a, pub_a), (key_b, pub_b)):
            result = run([*imgtool, "keygen", "-k", str(key), "-t", "ecdsa-p256"])
            if result.returncode != 0:
                raise SystemExit("error: imgtool keygen failed\n" + result.stderr)
            export_public(key, pub)

        payload = workdir / "payload.bin"
        payload.write_bytes(make_payload())
        signed_a = workdir / "signed_a.bin"
        signed_b = workdir / "signed_b.bin"
        sign(imgtool, key_a, payload, signed_a)
        sign(imgtool, key_b, payload, signed_b)

        expect("image signed by A verifies with A", verify(imgtool, pub_a, signed_a) == 0)
        expect(
            "image signed by A is rejected by B",
            verify(imgtool, pub_b, signed_a) != 0,
        )
        expect(
            "image signed by B is rejected by A",
            verify(imgtool, pub_a, signed_b) != 0,
        )
        expect(
            "unsigned payload is rejected by A",
            verify(imgtool, pub_a, payload) != 0,
        )

        tampered = workdir / "tampered.bin"
        data = bytearray(signed_a.read_bytes())
        # Header is 0x200 bytes; flip a byte inside the hashed payload, not in
        # the 0xFF padding region (padding is intentionally not hashed).
        payload_offset = 0x200 + 4096
        if payload_offset >= len(data):
            raise SystemExit("error: signed image is unexpectedly small")
        data[payload_offset] ^= 0xFF
        tampered.write_bytes(data)
        expect(
            "tampered image is rejected by A",
            verify(imgtool, pub_a, tampered) != 0,
        )

        if failures:
            print(f"[keycheck] {len(failures)} expectation(s) failed", file=sys.stderr)
            return 1
        print("[keycheck] all signature rejection checks passed")
        return 0
    finally:
        if args.keep:
            print(f"[keycheck] artifacts kept in {workdir}")
        else:
            shutil.rmtree(workdir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
