# Secure OTA for ESP32-S3

Signed, dual-slot firmware updates for ESP32-S3 using Zephyr, MCUboot, and
MCUmgr over Bluetooth LE or Wi-Fi.

> **Project status: bootstrap (February 2026).** The boot chain and DFU
> transports are under active development. See [docs/architecture.md](docs/architecture.md)
> for the target design and [docs/testing.md](docs/testing.md) for the validation plan.

## Goals

- **Authenticated firmware only.** MCUboot verifies an ECDSA P-256 signature
  over every candidate image before it is executed. Images signed with an
  unknown key are never booted.
- **Atomic, power-fail-safe updates.** An image is written to the secondary
  slot while the device keeps running. Swapping happens in the bootloader,
  with MCUboot's status area providing resume-on-interrupt semantics.
- **Automatic rollback.** A new image boots as a *test* image. The application
  runs a self-test, confirms the image only on success, and lets MCUboot revert
  to the last known-good image when confirmation does not arrive (crash, hang,
  watchdog reset, or failed self-test).
- **Two in-field transports.** MCUmgr/SMP over BLE (primary) and over UDP on
  Wi-Fi (experimental), sharing one image management implementation.
- **Downgrade resistance.** MCUboot's downgrade prevention and an application
  minimum-version guard reject older, validly signed images.

## Target hardware

| Item | Value |
| --- | --- |
| Board | `esp32s3_devkitc/esp32s3/procpu` (ESP32-S3-DevKitC-1, 8 MB flash) |
| RTOS | Zephyr v4.3.1 (pinned in `west.yml`) |
| Bootloader | MCUboot, swap-using-scratch, ECDSA P-256 |
| Flash layout | Zephyr ESP32-S3 4 MB AMP layout: 64 KiB MCUboot, 2 × 1344 KiB slots, 124 KiB scratch |

The 8 MB board ships with an 8 MB flash part while the upstream board
devicetree uses the portable 4 MB partition map. Only the first 4 MB are used
by default; [docs/flash-layout.md](docs/flash-layout.md) documents how to move
to a larger custom map.

## Repository layout

```
app/                 Zephyr application (boot policy, self-test, transports)
lib/ota_policy/      Portable update-policy logic (host- and ztest-tested)
sysbuild/            MCUboot image configuration and devicetree overlay
keys/                Key generation guide (signing material is never committed)
scripts/             Key generation, signing, DFU and build helpers
tests/               ztest suites and host-side model-based DFU tests
docs/                Architecture, layout, key management, runbooks
```

## Getting started

```bash
pip install west
west init -l .
west update
pip install -r zephyr/scripts/requirements.txt
pip install imgtool

python scripts/gen_keys.py --out keys/dev
python scripts/build.py --variant ble
python scripts/flash.py --variant ble
```

Then follow [docs/mcumgr-usage.md](docs/mcumgr-usage.md) to upload and confirm
an image over BLE, UDP, or a serial console.

## Security

The private signing key never belongs in this repository. Development keys are
generated locally and git-ignored; production builds must be signed offline.
Read [SECURITY.md](SECURITY.md) before deploying and
[docs/key-management.md](docs/key-management.md) before handling keys.

## License

Apache-2.0. See [LICENSE](LICENSE).
