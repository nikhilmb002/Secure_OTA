# Architecture

## Scope

This project provides an in-field firmware update path for an ESP32-S3 running
Zephyr. It covers:

1. A root of trust in the bootloader (MCUboot + ECDSA P-256 public key).
2. A dual-slot flash layout with an MCUboot scratch area.
3. An SMP server (MCUmgr image management) exposed over BLE and UDP.
4. An application-side boot policy: self-test, image confirmation, boot
   attempt accounting, and minimum-version enforcement.
5. Tooling for key generation, signing, upload, verification, and fault
   injection.

It deliberately does **not** implement a cloud backend, fleet management,
delta updates, or image encryption. Those are extension points, not shipped
features.

## Boot chain

```
ESP32-S3 ROM
    |
    v
MCUboot @ 0x000000  (64 KiB)
    |  - verifies image hash + ECDSA P-256 signature with embedded public key
    |  - validates version / downgrade policy
    |  - swaps slot1 -> slot0 (scratch algorithm) when an update is pending
    v
Application @ 0x020000 (slot0)
    |  - runs hardware self-test under watchdog supervision
    |  - checks minimum acceptable version
    |  - confirms the image only if all checks pass
    v
MCUmgr SMP server (BLE / UDP / optional serial)
```

The application never writes to slot0 at runtime. New images are uploaded to
slot1, and only the bootloader moves them. This keeps the running image
immutable while an update is in progress.

## Update sequence

```
Operator                     Device                         MCUboot
   |                           |                               |
   |-- SMP image upload ------>|  write slot1, erase lazily    |
   |-- SMP image test -------->|  mark slot1 for test boot     |
   |                           |                               |
   |                         reboot --------------------------->|
   |                           |<---- swap slot1 -> slot0 ------|
   |                           |                               |
   |                           |  self-test (WDT armed)        |
   |                           |  pass: confirm image --------->|  status=confirmed
   |                           |  fail: do not confirm         |
   |                           |                               |
   |                         reboot --------------------------->|
   |                           |<---- revert to previous -------|
```

Two independent mechanisms protect the device:

- **MCUboot** refuses to boot an image whose signature, hash, or manifest is
  invalid, and reverts an unconfirmed test image on the next reset.
- **The application** refuses to confirm an image that fails its self-test or
  minimum-version policy, so MCUboot's revert path is taken even when the image
  is correctly signed but functionally broken.

## Components

| Component | Responsibility |
| --- | --- |
| `lib/ota_policy` | Pure C policy: version parsing/comparison, upgrade acceptance, boot decision. No Zephyr dependencies, unit-tested on `native_sim`. |
| `app/src/boot_guard.c` | Persists unconfirmed boot attempts in NVS; resets on confirmation. |
| `app/src/self_test.c` | Watchdog-supervised image/flash/TRNG sanity checks; optional fault injection. |
| `app/src/ota_manager.c` | Aggregates image status (running/staged version, pending/confirmed), enforces minimum version. |
| `app/src/fw_info.c` | Reads image metadata via `img_mgmt_*`; used by logs and shell. |
| `app/src/smp_ble.c` | Enables the BLE stack and starts connectable advertising; MCUmgr registers the SMP GATT service. |
| `app/src/wifi_sta.c` | Connects the ESP32-S3 Wi-Fi station, runs DHCP; MCUmgr's UDP transport listens on port 1337. |
| `app/src/ota_shell.c` | `ota status`, `ota confirm`, `ota selftest`, `ota rollback` diagnostics. |

## Trust boundaries

- **Bootloader is the security boundary.** It contains the public key and the
  verification code. Application-side checks are defense in depth and
  availability features, not the root of trust.
- **Transport is not trusted.** SMP requests are unauthenticated at the
  application layer. BLE links require encryption but use Just Works pairing by
  default on a headless devkit; UDP is plaintext unless DTLS is enabled. An
  attacker who can reach the SMP server can upload a *validly signed* image and
  trigger a reboot. In production, restrict the transport (bonded peers, DTLS,
  network isolation) and treat image authenticity as the real control.
- **Keys are the crown jewels.** A leaked signing key defeats the entire chain.
  See [key-management.md](key-management.md).

## Failure modes

| Failure | Behaviour |
| --- | --- |
| Power loss during upload | Incomplete image lacks a valid hash; MCUboot rejects it. Previous image keeps running. |
| Power loss during swap | MCUboot's status area records progress and resumes/reverts on the next boot. |
| Image signed with unknown key | Upload may succeed, boot validation fails, MCUboot keeps running slot0. |
| Correctly signed but broken image | Self-test fails, image is not confirmed, MCUboot reverts on the next reset. |
| Application hang during self-test | Watchdog resets; unconfirmed test image is reverted. |
| Repeated crash loop | `boot_guard` counts unconfirmed boots, logs critical, and stops confirming; MCUboot reverts. |
| Version downgrade attempt | MCUboot downgrade prevention rejects; application minimum-version guard also rejects. |

## Design decisions

- **ECDSA P-256 instead of RSA.** Smaller signatures and keys, substantially
  smaller bootloader footprint (MCUboot must fit in 64 KiB on this layout).
- **Swap-using-scratch instead of overwrite-only.** Overwrite-only cannot
  revert; the entire automatic-rollback requirement depends on retaining the
  previous image.
- **Scratch instead of swap-move/offset.** The upstream ESP32-S3 devicetree
  already provides a 124 KiB `image-scratch` partition, and scratch mode is the
  best-tested MCUboot configuration. See [flash-layout.md](flash-layout.md).
- **UDP and BLE as separate build variants.** ESP32-S3 Wi-Fi requires a
  single-core build (`WIFI_ESP32` depends on `!SMP`) and has a large RAM
  footprint; combining both radios in one image was not a goal for v1.0.
- **MCUmgr image group, not a custom protocol.** Standard tooling (`mcumgr`,
  `smpmgr`, Android/iOS SMP clients) works out of the box and the upload state
  machine is already power-fail aware.

## Future work

- DTLS for SMP-over-UDP with per-device certificates.
- MCUboot serial recovery for bricked devices.
- Staged rollout metadata (campaign ID, expiry) in a protected TLV.
- A/B validation on the application CPU (ESP32-S3 dual-core AMP image).
