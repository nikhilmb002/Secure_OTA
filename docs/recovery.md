# Recovery

There are three recovery paths. Which ones are available depends on how the
device was provisioned.

| Situation | Path |
| --- | --- |
| Application boots, but the update is bad | Automatic MCUboot revert (no operator action) |
| Application does not boot, bootloader is intact | Reboot without confirmation -> revert, or serial recovery if enabled |
| Bootloader damaged or device bricked | ROM download mode (only if Secure Boot is not enabled) or replacement |
| Secure Boot enabled, bootloader valid | Serial recovery is the only in-field path |

## Automatic revert (default)

The application only confirms an image after its self-test passes. An image
that crashes, hangs (watchdog reset) or fails a stage is never confirmed.
MCUboot swaps the previous image back on the next reset. This path needs no
tooling and is the primary recovery mechanism.

## Serial recovery

MCUboot's serial recovery runs inside the bootloader and accepts signed images
over UART, without booting the application. It is **not enabled by default**:
it costs flash in the already tight 64 KiB boot partition and gives physical
access to the update interface.

Enable it in a dedicated bootloader build:

```bash
west build -b esp32s3_devkitc/esp32s3/procpu app --sysbuild \
    -- -Dmcuboot_EXTRA_CONF_FILE="$PWD/sysbuild/mcuboot-serial.conf" \
       -DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE="$(pwd)/keys/dev/fw-signing.pem"
```

or with the helper:

```bash
python scripts/build.py --variant ble \
    --extra-mcuboot-conf sysbuild/mcuboot-serial.conf
```

Serial recovery increases MCUboot's size; `scripts/build.py` fails the build
if the bootloader no longer fits `boot_partition`. If it does not fit, disable
logging in the serial build before using it in production.

### Using it

1. Reset the device and send any SMP command within two seconds, or reset a
   device that has no valid application. MCUboot then stays in recovery (with
   no application it waits indefinitely; with one it leaves after two minutes
   without a command).
2. Upload a signed image:

```bash
mcumgr --conntype serial --connstring dev=COM7,baud=115200 image upload \
    build/ble/app/zephyr/zephyr.signed.bin
```

3. The bootloader verifies the signature and writes the image. Reset the device
   to boot it as a test image.

Recovery uses the same ECDSA public key as normal boot. An unsigned or
wrong-key image is rejected, so enabling recovery does not weaken the trust
chain.

## ROM download mode

Hold **BOOT**, tap **RESET**, release **BOOT**. The ESP32-S3 ROM exposes its
USB/serial bootloader and `west flash` works again.

This path requires that Secure Boot v2 is **not** enabled. On a device with
Secure Boot fused, the ROM only accepts an image signed with the Secure Boot
key; a plain `esptool` write is refused. Use serial recovery or replace the
unit.

A full-chip erase also erases the NVS storage partition, including BLE bonds
and boot counters. MCUboot will then boot the image in slot0 (or serial
recovery, if configured) as a fresh device. Re-provision after erasing.

## What not to do

- Do not disable image confirmation to "make recovery easier"; it also
  disables rollback.
- Do not ship a bootloader with a different MCUboot signing key than the
  application; the update will be rejected at boot.
- Do not enable serial recovery in production without physical access control.
