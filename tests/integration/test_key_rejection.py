# Copyright (c) 2026 Secure OTA contributors
# SPDX-License-Identifier: Apache-2.0
"""Host-side security checks for the signing chain."""

from __future__ import annotations

import importlib.util
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HAS_IMGTOOL = bool(shutil.which("imgtool")) or importlib.util.find_spec("imgtool") is not None


@unittest.skipUnless(HAS_IMGTOOL, "imgtool is not installed")
class KeyRejectionTest(unittest.TestCase):
    def test_wrong_key_and_tampering_are_rejected(self) -> None:
        result = subprocess.run(
            [sys.executable, str(ROOT / "scripts" / "verify_key_rejection.py")],
            capture_output=True,
            text=True,
            cwd=ROOT,
        )
        self.assertEqual(
            result.returncode,
            0,
            msg=f"stdout:\n{result.stdout}\nstderr:\n{result.stderr}",
        )
        self.assertIn("all signature rejection checks passed", result.stdout)


class RepositoryHygieneTest(unittest.TestCase):
    def test_no_private_keys_are_tracked(self) -> None:
        git = shutil.which("git")
        if git is None:
            self.skipTest("git not available")

        result = subprocess.run(
            [git, "ls-files"],
            capture_output=True,
            text=True,
            cwd=ROOT,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        offenders = [
            line
            for line in result.stdout.splitlines()
            if line.endswith((".pem", ".key")) and not line.endswith(".gitkeep")
        ]
        self.assertEqual(offenders, [], f"signing material is tracked: {offenders}")

    def test_key_directory_is_ignored(self) -> None:
        git = shutil.which("git")
        if git is None:
            self.skipTest("git not available")

        probe = "keys/dev/does-not-exist.pem"
        result = subprocess.run(
            [git, "check-ignore", "-q", probe],
            cwd=ROOT,
        )
        self.assertEqual(result.returncode, 0, f"{probe} is not git-ignored")


if __name__ == "__main__":
    unittest.main()
