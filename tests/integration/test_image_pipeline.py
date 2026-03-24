# Copyright (c) 2026 Secure OTA contributors
# SPDX-License-Identifier: Apache-2.0
"""End-to-end checks on a signed MCUboot image, without hardware.

These tests sign a deterministic payload exactly as the build system does
(0x200 header, 8-byte alignment, 1344 KiB slot) and then inspect the result:

* the MCUboot v1 header is where the bootloader expects it,
* the version recorded in the header is the version that was requested,
* the signed image fits its slot,
* an image larger than its slot is refused at signing time,
* the signature only verifies with the matching public key.

The point is to catch signing/version/layout regressions in CI even when no
device is attached. Actual swap, revert and confirmation behaviour still
requires the hardware matrix in docs/testing.md.
"""

from __future__ import annotations

import hashlib
import importlib.util
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HAS_IMGTOOL = bool(shutil.which("imgtool")) or importlib.util.find_spec("imgtool") is not None

HEADER_SIZE = 0x200
SLOT_SIZE = 1344 * 1024
IMAGE_MAGIC = 0x96F3B83D
HEADER_STRUCT = struct.Struct("<IIHHIIBBHII")


def imgtool() -> list[str]:
    exe = shutil.which("imgtool")
    if exe:
        return [exe]
    return [sys.executable, "-m", "imgtool"]


def payload(size: int) -> bytes:
    out = bytearray()
    counter = 0
    while len(out) < size:
        out.extend(hashlib.sha256(f"secure-ota-pipeline-{counter}".encode()).digest())
        counter += 1
    return bytes(out[:size])


def parse_header(image: Path) -> dict[str, int]:
    raw = image.read_bytes()[: HEADER_SIZE]
    (
        magic,
        load_addr,
        header_size,
        pad,
        image_size,
        flags,
        major,
        minor,
        revision,
        build,
        pad2,
    ) = HEADER_STRUCT.unpack_from(raw, 0)

    return {
        "magic": magic,
        "load_addr": load_addr,
        "header_size": header_size,
        "pad": pad,
        "image_size": image_size,
        "flags": flags,
        "major": major,
        "minor": minor,
        "revision": revision,
        "build": build,
        "pad2": pad2,
    }


@unittest.skipUnless(HAS_IMGTOOL, "imgtool is not installed")
class ImagePipelineTest(unittest.TestCase):
    def setUp(self) -> None:
        self.workdir = Path(tempfile.mkdtemp(prefix="ota-pipeline-"))
        self.addCleanup(shutil.rmtree, self.workdir, True)
        self.key = self.workdir / "signing.pem"
        self.pub = self.workdir / "signing.pub.pem"
        subprocess.run(
            [*imgtool(), "keygen", "-k", str(self.key), "-t", "ecdsa-p256"],
            check=True,
            capture_output=True,
        )

        from cryptography.hazmat.primitives import serialization

        private = serialization.load_pem_private_key(self.key.read_bytes(), password=None)
        self.pub.write_bytes(
            private.public_key().public_bytes(
                encoding=serialization.Encoding.PEM,
                format=serialization.PublicFormat.SubjectPublicKeyInfo,
            )
        )

    def sign(self, src: Path, dst: Path, version: str, slot_size: int = SLOT_SIZE) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [
                *imgtool(),
                "sign",
                "--key",
                str(self.key),
                "--version",
                version,
                "--header-size",
                hex(HEADER_SIZE),
                "--align",
                "8",
                "--slot-size",
                hex(slot_size),
                "--max-sectors",
                str(slot_size // 4096),
                "--pad-header",
                "--pad",
                str(src),
                str(dst),
            ],
            capture_output=True,
            text=True,
        )

    def test_header_and_version_roundtrip(self) -> None:
        src = self.workdir / "payload.bin"
        src.write_bytes(payload(96 * 1024))
        image = self.workdir / "image.bin"

        result = self.sign(src, image, "2.3.4+5")
        self.assertEqual(result.returncode, 0, result.stderr)

        header = parse_header(image)
        self.assertEqual(header["magic"], IMAGE_MAGIC)
        self.assertEqual(header["header_size"], HEADER_SIZE)
        self.assertEqual((header["major"], header["minor"], header["revision"], header["build"]),
                         (2, 3, 4, 5))
        # MCUboot records the payload size in the header, excluding the
        # header/padding area itself.
        self.assertEqual(header["image_size"], 96 * 1024)
        self.assertLessEqual(image.stat().st_size, SLOT_SIZE)

        verified = subprocess.run(
            [*imgtool(), "verify", "-k", str(self.pub), str(image)],
            capture_output=True,
            text=True,
        )
        self.assertEqual(verified.returncode, 0, verified.stderr)
        self.assertIn("2.3.4+5", verified.stdout)

    def test_padded_image_fills_the_slot(self) -> None:
        src = self.workdir / "payload.bin"
        src.write_bytes(payload(64 * 1024))
        image = self.workdir / "image.bin"

        result = self.sign(src, image, "1.0.0+0")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(image.stat().st_size, SLOT_SIZE)
        self.assertLess(parse_header(image)["image_size"], SLOT_SIZE)

    def test_oversized_image_is_refused(self) -> None:
        src = self.workdir / "payload.bin"
        src.write_bytes(payload(SLOT_SIZE))
        image = self.workdir / "image.bin"

        result = self.sign(src, image, "1.0.0+0")
        self.assertNotEqual(result.returncode, 0, "imgtool accepted an image larger than its slot")
        self.assertFalse(image.exists())

    def test_version_overflow_is_refused(self) -> None:
        src = self.workdir / "payload.bin"
        src.write_bytes(payload(16 * 1024))
        image = self.workdir / "image.bin"

        result = self.sign(src, image, "1.2.65536+0")
        self.assertNotEqual(result.returncode, 0, "imgtool accepted a 16-bit revision overflow")


if __name__ == "__main__":
    unittest.main()
