# Security policy

## Reporting a vulnerability

Please do not open a public issue for security defects. Email the maintainer
at `nikhilmb002@gmail.com` with:

- affected version or commit,
- a description of the issue and its impact,
- reproduction steps or a proof of concept,
- any suggested mitigation.

You will receive an acknowledgement within five working days. Please allow a
reasonable disclosure window while a fix is prepared.

## Supported versions

| Version | Supported |
| --- | --- |
| 1.x | Yes |
| < 1.0 | No (development snapshots) |

## What this project protects against

- Booting an image that was not signed by the trusted private key.
- Booting a corrupted or truncated image.
- Permanently bricking the device after a failed update (automatic revert).
- Downgrade to an older signed image (MCUboot downgrade prevention plus an
  application-level minimum version).
- Unintended image installation from a stale upload (hash and test-state
  checks).

## What this project does not protect against

- A compromised signing key. Key custody is out of scope for the firmware.
- An attacker with physical access and an unlocked bootloader / disabled secure
  boot. Enable ESP32-S3 Secure Boot v2 and flash encryption for production.
- Plaintext SMP over UDP. Use DTLS or an isolated network if confidentiality
  matters.
- Denial of service. Anyone who can reach the SMP transport can start an
  upload or request a reboot. Rate limiting and transport-level authorization
  belong to the product.

## Secure configuration checklist

See [docs/production-checklist.md](docs/production-checklist.md). At minimum:

1. Produce release images with an offline key on a trusted host.
2. Enable Secure Boot v2 and flash encryption before field deployment.
3. Replace development BLE pairing settings with an authenticated scheme.
4. Keep the serial/SMP debug transports disabled in production builds.
5. Verify `imgtool verify` output and the MCUboot public key hash as part of
   release approval.
