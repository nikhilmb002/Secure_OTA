# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html)
for the image version (`major.minor.revision+build`).

## [Unreleased]

### Fixed

- The firmware CI job now initialises the west workspace correctly. `west
  init -l .` creates the workspace in the *parent* of the manifest repository,
  so Zephyr and the modules are checked out next to the repository; the job
  still looked for `zephyr/scripts/requirements.txt` inside it and failed
  before any build ran. The workflow, the README and `docs/testing.md` now use
  `west topdir` for those paths, and the `native_sim` ztest run uses the
  64-bit board variant so no multilib toolchain is needed.
- The `ota_policy` ztest suite is now actually executed. It was declared with
  twister's `type: unit`, which only pairs with the `unit` architecture, so
  `west twister -T tests/ztest` discovered no instances for `native_sim`; the
  scenario now uses `platform_allow` instead, which is the only key twister
  accepts for that. The `ZTEST_SUITE` registrations were additionally guarded
  by `CONFIG_ZTEST_NEW_API`, a symbol that no longer exists, so even a manual
  build would have registered zero suites.
- `sysbuild/mcuboot.conf` is applied by `scripts/build.py` on every build.
  The fragment was documented as the bootloader policy but nothing passed it
  to sysbuild, so every image was built with MCUboot's ESP32-S3 defaults.
  Those defaults also leave `CONFIG_BOOT_VALIDATE_SLOT0` and MCUboot's
  downgrade prevention off, which is the opposite of what the release claims.
  While wiring it up, `CONFIG_BOOT_DOWNGRADE_PREVENTION` was corrected to
  `CONFIG_MCUBOOT_DOWNGRADE_PREVENTION`, and two symbols that do not exist
  (`CONFIG_BOOT_SERIAL`, `CONFIG_BOOT_MAX_IMG_SECTORS` overriding the
  automatic sector count) were removed. `--extra-mcuboot-conf` now appends a
  second fragment (used by the serial recovery build) instead of replacing the
  product policy.
- `scripts/check_api.py` now checks the ztest headers and Kconfig symbols too,
  and the suite no longer force-enables coverage; use `twister --coverage`.

### Added

- `esptool>=5.0.2` in `requirements.txt`. Zephyr's ESP32 SoC support refuses to
  configure without the `esptool` CLI on `PATH`, so building the firmware needed
  a package that was not documented anywhere.
- `NOTICE` with the project's copyright line and third-party attributions;
  the Apache-2.0 appendix in `LICENSE` now names the copyright holder.

## [1.0.0] - 2026-04-27

First release: signed dual-slot firmware updates for the ESP32-S3 DevKitC-1
with automatic rollback.

### Added

- MCUboot boot chain for `esp32s3_devkitc/esp32s3/procpu`, built with
  sysbuild and signed with ECDSA P-256 (`SB_CONFIG_BOOT_SIGNATURE_TYPE_ECDSA_P256`).
- Dual-slot flash layout documentation for the upstream Espressif 4 MB AMP
  partition map, including the 124 KiB swap scratch area and sizing rules.
- Application boot policy: NVS boot-attempt counter, watchdog-supervised
  self-test, confirmation only after all stages pass, revert after the
  attempt budget is exhausted.
- Portable `lib/ota_policy` for version parsing/comparison, upgrade
  acceptance and boot decisions; covered by host tests and a `native_sim`
  ztest suite.
- MCUmgr/SMP image management over Bluetooth LE and over UDP on Wi-Fi.
- `ota` shell commands: `status`, `staged`, `confirm`, `selftest`, `rollback`
  and a one-shot fault injector for rollback testing.
- Downgrade resistance through MCUboot's downgrade prevention plus an
  application minimum-version policy.
- Key tooling: development key generation, wrong-key/tamper rejection tests
  and a no-private-keys-in-git check.
- Build, flash and upload helpers, with post-build checks for image size,
  MCUboot partition fit and signature validity.
- GitHub Actions CI: host policy tests, pinned-API drift check, key
  rejection and image pipeline suites, `native_sim` ztest, and builds for
  both transports.
- Documentation: architecture, flash layout, key management, MCUmgr usage,
  testing matrix, downgrade resistance, production checklist, ESP32-S3
  Secure Boot and flash encryption, recovery, and security policy.
- Opt-in MCUboot serial recovery fragment.

### Changed

- Version strings follow MCUboot's field widths: 8-bit major/minor, 16-bit
  revision, 32-bit build.

### Security

- The bootloader never executes an image whose hash or ECDSA signature does
  not verify against the embedded public key.
- The application never confirms an image that fails its self-test, so a
  correctly signed but non-functional image is reverted.
- An internal pre-release review confirmed no signing material is committed;
  `scripts/verify_key_rejection.py` and the repository hygiene tests enforce
  this in CI.

### Known limitations

- No hardware validation was performed in this repository's development
  environment. The hardware matrix in [docs/testing.md](docs/testing.md) must
  be executed on a DevKitC-1 before a production release.
- SMP over BLE uses Just Works pairing on the devkit and SMP over UDP is
  plaintext; both transports require network-level restrictions in
  production.
- The application cannot cryptographically verify images itself; it relies on
  MCUboot and only reports policy verdicts.
- The upper 4 MB of an 8 MB module is unused by the default partition map.
