# Secure OTA for ESP32-S3

[![ci](https://github.com/nikhilmb002/Secure_OTA/actions/workflows/ci.yml/badge.svg)](https://github.com/nikhilmb002/Secure_OTA/actions/workflows/ci.yml)

Signed, dual-slot firmware updates for the ESP32-S3 using Zephyr, MCUboot and
MCUmgr over Bluetooth LE or Wi-Fi, with automatic rollback when a new image
cannot prove that it works.

**Status: v1.0.0.** The boot chain, both transports and the rollback path are
implemented and covered by host and CI tests. The hardware acceptance matrix in
[docs/testing.md](docs/testing.md) still has to be executed on a DevKitC-1
before a production release; see [Known limitations](#known-limitations).

## Guarantees

| Property | Mechanism |
| --- | --- |
| Only trusted firmware runs | MCUboot verifies SHA-256 and ECDSA P-256 over every candidate image |
| A failed update cannot brick the device | Previous image stays in slot1; MCUboot reverts an unconfirmed test image |
| Broken-but-signed images are reverted | Application self-test (watchdog supervised) gates confirmation |
| Crash loops end | NVS boot-attempt counter; after 3 unconfirmed boots the application resets without confirming |
| Updates are atomic | Image is written to the inactive slot; only the bootloader swaps slots |
| Downgrades are refused | MCUboot downgrade prevention; the application reports a staged-image policy verdict |
| No signing keys in git | Generated locally, git-ignored, checked in CI |

## Target hardware

| Item | Value |
| --- | --- |
| Board | `esp32s3_devkitc/esp32s3/procpu` (ESP32-S3-DevKitC-1, 8 MB flash) |
| RTOS | Zephyr v4.3.1 (pinned in `west.yml`) |
| Bootloader | MCUboot, swap-using-scratch, ECDSA P-256 |
| Flash layout | Upstream Espressif 4 MB AMP map: 64 KiB MCUboot, 2 × 1344 KiB slots, 124 KiB scratch, 192 KiB NVS |
| Transports | SMP over BLE GATT or SMP over UDP (port 1337) |

Only the first 4 MB of the module are used by the default partition map. The
layout is the upstream Zephyr board layout, so the ROM loader, sysbuild and
future Zephyr upgrades see exactly what they expect. See
[docs/flash-layout.md](docs/flash-layout.md) for the map and how to extend it.

## Repository layout

```
app/                 Zephyr application: boot policy, self-test, transports, shell
app/conf/            Transport build fragments (ble.conf, wifi.conf)
lib/ota_policy/      Portable version and update-decision logic
sysbuild/            MCUboot configuration, devicetree overlay, serial recovery
keys/                Key generation guide (signing material is never committed)
scripts/             Key, build, flash, upload and verification tooling
tests/               Host policy tests, integration tests, native_sim ztest suites
docs/                Architecture, layout, keys, transports, testing, runbooks
.github/workflows/   CI: host checks, ztest, BLE and Wi-Fi firmware builds
```

## Quick start

```bash
pip install -r requirements.txt

# Initialise the workspace. `west init -l .` puts the workspace in the parent
# directory (the standard layout for an application that is its own manifest
# repository), so Zephyr lands next to this checkout, not inside it.
west init -l .
west update
pip install -r "$(west topdir)/zephyr/scripts/requirements.txt"

# Development signing key (never commit it)
python scripts/gen_keys.py --out keys/dev

# Build + sign one variant
python scripts/build.py --variant ble

# Flash (hold BOOT, tap RESET, release BOOT first)
python scripts/flash.py --variant ble

# Upload over BLE and mark the image for a test boot
python scripts/upload.py --variant ble upload \
    build/ble/app/zephyr/zephyr.signed.bin --test
```

The device self-tests the new image and confirms it automatically. To watch
the decision, keep the console at 115200 8N1 or run `ota status` in the shell.

For Wi-Fi, use `--variant wifi`; see
[docs/mcumgr-usage.md](docs/mcumgr-usage.md) for connection strings and
troubleshooting.

## Testing

```bash
python scripts/run_host_tests.py          # policy logic, seconds
python scripts/check_api.py               # pinned-Zephyr API drift
python scripts/verify_key_rejection.py    # wrong-key / tamper rejection
python -m unittest discover -s tests/integration -v
west twister -T tests/ztest -p native_sim --inline-logs
```

The complete plan, including the 12-step hardware matrix and the CI pipeline,
is in [docs/testing.md](docs/testing.md).

## Security

- Read [SECURITY.md](SECURITY.md) before deploying and
  [docs/key-management.md](docs/key-management.md) before handling keys.
- Production devices need ESP32-S3 Secure Boot v2 and flash encryption; see
  [docs/secure-boot.md](docs/secure-boot.md).
- The transports are not the security boundary. BLE uses Just Works pairing on
  a headless devkit and UDP is plaintext. Authenticity of firmware comes from
  the MCUboot signature; restrict who can reach the SMP endpoint and treat
  physical access accordingly.
- The release checklist is [docs/production-checklist.md](docs/production-checklist.md);
  recovery options are in [docs/recovery.md](docs/recovery.md).

## Known limitations

- **Hardware validation is outstanding.** The code is built and unit-tested in
  CI, but this project was not flashed on a DevKitC-1 during development. Run
  the hardware matrix before shipping.
- The application cannot independently verify an image signature without
  duplicating MCUboot; its minimum-version check is a diagnostic, not the
  enforcement point.
- BLE and Wi-Fi are separate builds: the ESP32-S3 Wi-Fi driver requires a
  single-core (`!SMP`) Zephyr build.
- There is no cloud backend, delta update, or image encryption in this release.
- The 4 MB default map leaves the upper 4 MB of an 8 MB module unused.

## License

Apache-2.0. See [LICENSE](LICENSE).
