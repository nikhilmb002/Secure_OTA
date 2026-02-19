# Key management

## Algorithm and root of trust

MCUboot is built with **ECDSA P-256 (secp256r1) + SHA-256**. The bootloader
embeds the public key; the private key signs application images. The key
selection is made at build time:

```
SB_CONFIG_BOOT_SIGNATURE_TYPE_ECDSA_P256=y
SB_CONFIG_BOOT_SIGNATURE_KEY_FILE="${APP_DIR}/../keys/dev/fw-signing.pem"
```

The same key file is used by sysbuild to sign the application image. MCUboot
stores the public half in its read-only code; the private half never leaves the
build/signing environment.

> RSA-2048/3072 also works with MCUboot, but does not fit comfortably in this
> project's 64 KiB bootloader partition and produces much larger manifests.
> ECDSA P-256 is the supported configuration.

## Key hierarchy used by this project

| Key | Location | Purpose | Committed? |
| --- | --- | --- | --- |
| Development signing key | `keys/dev/fw-signing.pem` | Local builds, CI smoke tests, fault injection | **No** (git-ignored) |
| Development public key | `keys/dev/fw-signing.pub.pem` | Reference / `imgtool verify` | No |
| Production signing key | Offline HSM or air-gapped signing host | Release images | **Never** |
| ESP32-S3 Secure Boot key | Offline, provisioned in eFuse | Verifies the MCUboot binary itself | **Never** |

The production key must be generated on the signing host, backed up according
to the organisation's key ceremony, and never copied to a developer laptop or
CI runner.

## Generating development keys

```bash
python scripts/gen_keys.py --out keys/dev
```

This writes:

```
keys/dev/fw-signing.pem       # private key, mode 0600
keys/dev/fw-signing.pub.pem   # public key
```

`imgtool` is used when available; the script falls back to `openssl`. The
private key is ignored by git. Do not "temporarily" remove the ignore rule.

Expected result:

```
$ python scripts/gen_keys.py --out keys/dev
[gen_keys] generated ECDSA P-256 key: keys/dev/fw-signing.pem
[gen_keys] public key:                 keys/dev/fw-signing.pub.pem
[gen_keys] build with: python scripts/build.py --variant ble
```

## Production key ceremony (summary)

1. Prepare an air-gapped or HSM-backed signing host with a pinned toolchain
   (`imgtool` version recorded in the release manifest).
2. Generate the P-256 key inside the HSM, or on the offline host with a
   hardware RNG and full-disk encryption.
3. Export only the public key to the build system that produces MCUboot. The
   bootloader can be built by anyone; only signing requires the private key.
4. Build and sign the release application on the signing host:
   ```bash
   west build -b esp32s3_devkitc/esp32s3/procpu app --sysbuild \
       -DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE=/secure/keys/prod-fw-signing.pem
   west sign -d build/app -t imgtool -- --key /secure/keys/prod-fw-signing.pem \
       --version 1.4.2+0
   ```
5. Record SHA-256 hashes of the MCUboot binary and the signed application in
   the release record.
6. Verify the signature independently before flashing:
   ```bash
   imgtool verify -k keys/prod/fw-signing.pub.pem build/app/zephyr/zephyr.signed.bin
   ```

## Rotation

MCUboot supports multiple verification keys: `SB_CONFIG_BOOT_SIGNATURE_KEY_FILE`
accepts a comma-separated list. The **first** entry signs the application; later
entries are public-key-only and are trusted for verification. Rotation works as
follows:

1. Ship a bootloader release that trusts both the current key (signing) and the
   next key (verification-only, public PEM).
2. Once the fleet runs that bootloader, switch the signing key to the new
   private key.
3. After the fleet has fully migrated, ship a bootloader that only trusts the
   new key.

Limitations:

- Rotation requires a bootloader update, which itself must be signed with the
  currently trusted key.
- Removing a compromised key from a deployed bootloader is impossible without
  re-provisioning. Treat compromise as a recall event.
- The ESP32-S3 Secure Boot key is independent and cannot be rotated without
  eFuse key-slot planning; see [secure-boot.md](secure-boot.md).

## CI and automation

CI must not possess a production key. The build workflow generates an ephemeral
development key, builds both transports, and runs the wrong-key rejection test.
Release workflows should stop at producing an *unsigned* application plus a
signing request for the offline host.

If the private key is ever required in CI for a non-production purpose, scope
it to an environment with manual approval, short-lived credentials, and no
artifact containing the key.

## Automated rejection test

`scripts/verify_key_rejection.py` exercises the exact signature format used by
the bootloader:

```bash
python scripts/verify_key_rejection.py
```

Expected output:

```
[keycheck] PASS: image signed by A verifies with A
[keycheck] PASS: image signed by A is rejected by B
[keycheck] PASS: image signed by B is rejected by A
[keycheck] PASS: unsigned payload is rejected by A
[keycheck] PASS: tampered image is rejected by A
[keycheck] all signature rejection checks passed
```

The test deliberately tampers with a byte inside the hashed payload region, not
in the MCUboot padding area. Padding is not covered by the image hash, which is
why an upload that only changes trailing padding is not a signature bypass.

CI runs this test on every push. Run it locally after changing keys, imgtool
versions, or image layout parameters.

## Verification checklist

- [ ] `git ls-files | grep -E '\.(pem|key)$'` returns nothing.
- [ ] `imgtool verify -k <public> <signed image>` succeeds.
- [ ] The same image fails verification with a different public key.
- [ ] A flipped byte in the payload fails verification.
- [ ] The bootloader on the device was built from the recorded public key.
- [ ] The release record contains image hashes and tool versions.
