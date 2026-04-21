# Production checklist

Use this list for every release that leaves the lab. Each line names how it is
verified, not just what is desired.

## Build and signing

- [ ] Release image built from a tagged commit on the offline signing host.
- [ ] `imgtool` version and Zephyr revision recorded in the release notes.
- [ ] `imgtool verify -k <production-public-key> zephyr.signed.bin` succeeds.
- [ ] The same image fails verification with the development public key.
- [ ] `python scripts/build.py` reported the image and MCUboot inside their
      partitions.
- [ ] Public key fingerprint recorded; the bootloader on the device was built
      with the same key.
- [ ] `git ls-files` contains no `*.pem`, `*.key` or signing scripts with
      embedded material.

## Device provisioning

- [ ] ESP32-S3 Secure Boot v2 enabled and its digest keys burned (see
      [secure-boot.md](secure-boot.md)).
- [ ] Flash encryption enabled for production; keys generated on-device.
- [ ] UART/JTAG debug access disabled or physically protected.
- [ ] MCUboot serial recovery disabled, or restricted per
      [recovery.md](recovery.md).
- [ ] Bootloader, application and storage partitions match
      [flash-layout.md](flash-layout.md).
- [ ] `ota status` shows a confirmed image and a clean boot-attempt counter.

## Configuration

- [ ] `CONFIG_APP_SHELL=n` or the shell removed from the production image.
- [ ] `CONFIG_APP_SELFTEST_FAULT_INJECT=n`.
- [ ] `CONFIG_APP_MIN_VERSION` raised to the oldest version allowed in the
      field.
- [ ] Transport credentials not compiled in as defaults; SSID/PSK provided by
      provisioning, not the repository.
- [ ] BLE SMP access restricted (bonded peers, authenticated pairing) if BLE
      is enabled.
- [ ] UDP transport isolated to an update VLAN, or wrapped in DTLS.
- [ ] Log level reduced; no secrets, keys or full image hashes in logs.

## Rollout

- [ ] Update campaign tested on at least one unit of each hardware revision.
- [ ] A known-good previous image exists and its version is known.
- [ ] Rollback tested on hardware with the fault injector (`ota inject on`).
- [ ] Monitoring records running version, boot attempts and reset reason.
- [ ] A halted campaign can be resumed without re-uploading to devices that
      already confirmed.
- [ ] Power-loss tests (H10/H11) passed on the release candidate.

## After deployment

- [ ] First devices confirmed within the expected window.
- [ ] No device repeatedly reporting an unconfirmed image.
- [ ] The signing key used for the release remains available for the next
      release, or rotation is planned.
- [ ] Old images are not distributed after `CONFIG_APP_MIN_VERSION` is raised.

## Incident response

If a signing key is suspected compromised:

1. Stop the campaign.
2. Treat all images signed with the key as untrusted.
3. Prepare a new bootloader that trusts the new key (rotation procedure in
   [key-management.md](key-management.md)).
4. Prepare a recovery path for devices that cannot receive a new bootloader.
5. Publish the recall according to your security policy.
