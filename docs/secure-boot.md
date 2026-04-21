# ESP32-S3 Secure Boot v2 and flash encryption

MCUboot authenticates the application. It does not authenticate itself: the
ESP32-S3 ROM does that, using its own public key stored in eFuse. A complete
chain for a fielded device is:

```
ESP32-S3 ROM  --verifies-->  MCUboot  --verifies-->  application (slot0)
     |                          |
 eFuse Secure Boot v2       ECDSA P-256 public key
 key digest (RSA-3072)      compiled into MCUboot
```

Without Secure Boot v2 an attacker with physical access can flash a different
bootloader and forever bypass MCUboot. Without flash encryption they can read
the image and the NVS contents. Both are irreversible on ESP32-S3, so plan the
key ceremony before burning anything.

## Prerequisites

- `esptool`/`espsecure`/`espefuse` available (`pip install esptool`).
- One RSA-3072 Secure Boot key generated offline and backed up.
- One ECDSA P-256 MCUboot key generated offline (see
  [key-management.md](key-management.md)).
- A way to keep the Secure Boot private key offline: once the digest is burned,
  only that key can sign new bootloaders.

## 1. Generate the Secure Boot v2 key

```bash
espsecure.py generate_signing_key --version 2 secure-boot-key.pem
```

Store it offline. Export only the public key for verification:

```bash
espsecure.py extract_public_key --keyfile secure-boot-key.pem \
    --output secure-boot-key.pub.pem
```

## 2. Build

Build MCUboot and the application; keep the unsigned bootloader binary:

```bash
python scripts/build.py --variant ble --version 1.0.0+0
# build/ble/mcuboot/zephyr/zephyr.bin
```

## 3. Sign the MCUboot image digest

```bash
espsecure.py sign_data --version 2 \
    --keyfile secure-boot-key.pem \
    --output build/ble/mcuboot/zephyr/zephyr.signed-secureboot.bin \
    build/ble/mcuboot/zephyr/zephyr.bin
```

The signed bootloader must still fit `boot_partition` (64 KiB). `build.py`
does not include the appended RSA signature in its check; verify the signed
file size separately:

```powershell
(Get-Item build/ble/mcuboot/zephyr/zephyr.signed-secureboot.bin).Length
```

If it exceeds 64 KiB, reduce MCUboot features (disable logging, serial
recovery) before proceeding. Do not shrink the partition without a full layout
migration.

## 4. Provision a blank device

```bash
esptool.py --chip esp32s3 -p /dev/ttyUSB0 write_flash 0x0 \
    build/ble/mcuboot/zephyr/zephyr.signed-secureboot.bin
esptool.py --chip esp32s3 -p /dev/ttyUSB0 write_flash 0x20000 \
    build/ble/app/zephyr/zephyr.signed.bin
```

Then, before enabling secure boot, verify the bootloader runs and the
application confirms.

## 5. Burn the digest and enable Secure Boot

```bash
espefuse.py --chip esp32s3 -p /dev/ttyUSB0 burn_key BLOCK_KEY0 \
    secure-boot-key.pub.pem SECURE_BOOT_DIGEST0
espefuse.py --chip esp32s3 -p /dev/ttyUSB0 burn_efuse SECURE_BOOT_EN
```

**This is irreversible.** After the reset, the ROM only boots a bootloader
signed with the matching key. Keep a provisioned, working device as a
reference and do not burn keys on a fleet until a full update cycle has passed
on a pilot unit.

## 6. Enable flash encryption

```bash
espefuse.py --chip esp32s3 -p /dev/ttyUSB0 burn_efuse SPI_BOOT_CRYPT_CNT 1
```

With release mode enabled, plaintext re-flashing is disabled. Update paths
then depend on the encrypted bootloader/application being correctly built and
on MCUboot's swap. Test the complete update-and-rollback cycle **before**
enabling encryption on any production unit.

## Operational notes

- Secure Boot and the MCUboot key are independent. Losing the Secure Boot key
  means no future bootloader update. Losing the MCUboot key means no future
  application update.
- An eFuse key slot cannot be reused for a different purpose after burning.
- A device with Secure Boot enabled cannot be recovered by flashing over the
  ROM loader; use MCUboot serial recovery if enabled, or replace the unit.
- The development configuration in this repository leaves both features
  disabled. That is acceptable only for bench units.
