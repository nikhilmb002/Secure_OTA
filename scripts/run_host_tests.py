#!/usr/bin/env python3
# Copyright (c) 2026 Secure OTA contributors
# SPDX-License-Identifier: Apache-2.0
"""Compile and run the portable host test suites.

Uses $CC when set, otherwise the first working compiler of cc/gcc/clang/zig.
No Zephyr checkout is required, which keeps the policy tests fast enough to run
on every save and lets CI validate the logic before the (much slower) firmware
build.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
POLICY = ROOT / "lib" / "ota_policy"

WARNINGS = [
    "-Wall",
    "-Wextra",
    "-Werror",
    "-Wshadow",
    "-Wpointer-arith",
    "-Wstrict-prototypes",
    "-Wmissing-prototypes",
    "-Wcast-qual",
    "-Wundef",
]


def find_compiler(explicit: str | None) -> list[str]:
    candidates: list[str] = []

    if explicit:
        candidates.append(explicit)
    if os.environ.get("CC"):
        candidates.append(os.environ["CC"])

    candidates.extend(["cc", "gcc", "clang"])

    for name in candidates:
        exe = shutil.which(name)
        if exe:
            return [exe]

    zig = shutil.which("zig")
    if zig:
        return [zig, "cc"]

    # The ziglang wheel used in CI and on Windows exposes the compiler here.
    try:
        import ziglang  # type: ignore

        zig = Path(ziglang.__file__).parent / ("zig.exe" if os.name == "nt" else "zig")
        if zig.exists():
            return [str(zig), "cc"]
    except ImportError:
        pass

    raise SystemExit(
        "error: no C compiler found. Set CC or install gcc/clang/zig."
    )


def run(cmd: list[str], cwd: Path | None = None) -> int:
    print("[host-tests] $", " ".join(cmd))
    return subprocess.run(cmd, cwd=cwd).returncode


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", help="compiler to use (default: auto-detect)")
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=ROOT / "build" / "host-tests",
        help="directory for the test binaries",
    )
    parser.add_argument(
        "--no-sanitize",
        action="store_true",
        help="disable ASan/UBSan (used on toolchains that do not support them)",
    )
    args = parser.parse_args()

    cc = find_compiler(args.cc)
    out_dir = args.out_dir
    out_dir.mkdir(parents=True, exist_ok=True)

    sanitize = not args.no_sanitize
    extra = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if sanitize else []

    tests = [
        ("test_ota_policy", [ROOT / "tests" / "host" / "test_ota_policy.c"]),
    ]

    for name, sources in tests:
        exe = out_dir / (name + (".exe" if os.name == "nt" else ""))
        cmd = [
            *cc,
            "-std=c99",
            "-g",
            "-O1",
            *WARNINGS,
            *extra,
            f"-I{POLICY / 'include'}",
            *[str(src) for src in sources],
            str(POLICY / "ota_policy.c"),
            "-o",
            str(exe),
        ]
        if run(cmd) != 0:
            print(f"[host-tests] build failed: {name}", file=sys.stderr)
            return 1
        if run([str(exe)]) != 0:
            print(f"[host-tests] test failed: {name}", file=sys.stderr)
            return 1

    print(f"[host-tests] {len(tests)} suite(s) passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
