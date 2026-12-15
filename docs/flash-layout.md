# Flash layout

## Default map

The application uses the partition map that ships with the upstream Zephyr
`esp32s3_devkitc/esp32s3/procpu` board target (`dts/vendor/espressif/partitions_0x0_amp_4M.dtsi`,
included by the board devicetree). It is reproduced here for review:

| Partition | Label | Offset | Size | Purpose |
| --- | --- | ---: | ---: | --- |
| `boot_partition` | `mcuboot` | `0x000000` | 64 KiB | MCUboot (second-stage bootloader) |
| `sys_partition` | `sys` | `0x010000` | 64 KiB | Reserved by the Espressif layout |
| `slot0_partition` | `image-0` | `0x020000` | 1344 KiB | Running application |
| `slot1_partition` | `image-1` | `0x170000` | 1344 KiB | Staged update / previous image |
| `slot0_appcpu_partition` | `image-0-appcpu` | `0x2C0000` | 448 KiB | Reserved for an AMP app-core image |
| `slot1_appcpu_partition` | `image-1-appcpu` | `0x330000` | 448 KiB | Reserved for an AMP app-core image |
| `slot0_lpcore_partition` | `image-0-lpcore` | `0x3A0000` | 32 KiB | Reserved for a low-power-core image |
| `slot1_lpcore_partition` | `image-1-lpcore` | `0x3A8000` | 32 KiB | Reserved for a low-power-core image |
| `storage_partition` | `storage` | `0x3B0000` | 192 KiB | NVS: settings, boot counters, BLE bonds |
| `scratch_partition` | `image-scratch` | `0x3E0000` | 124 KiB | MCUboot swap scratch |
| `coredump_partition` | `coredump` | `0x3FF000` | 4 KiB | Crash dump |

All offsets are 4 KiB aligned; 4 KiB is the ESP32 flash sector size. The image
ends exactly at the 4 MiB boundary.

```
0x000000  +------------------+
          | MCUboot  64 KiB  |
0x010000  +------------------+
          | sys      64 KiB  |
0x020000  +------------------+
          | slot0  1344 KiB  |  <- running image, XIP
0x170000  +------------------+
          | slot1  1344 KiB  |  <- uploaded image, never executed in place
0x2C0000  +------------------+
          | AMP app-core     |  448 KiB x2, reserved
0x3A0000  +------------------+
          | LP-core         |  32 KiB x2, reserved
0x3B0000  +------------------+
          | storage 192 KiB  |  NVS
0x3E0000  +------------------+
          | scratch 124 KiB  |  MCUboot swap scratch
0x3FF000  +------------------+
          | coredump  4 KiB  |
0x400000  +------------------+
```

## Why this map

- **It already exists upstream.** No custom partition table means fewer
  surprises with the ESP32-S3 ROM loader, Zephyr's sysbuild image assembly, and
  future Zephyr upgrades.
- **The scratch partition exists.** Swap-using-scratch is MCUboot's
  best-tested algorithm. The alternative (`swap-using-move`) works without a
  scratch partition but reserves space at the end of each slot and has more
  edge cases on XIP flash.
- **Two independent slots.** 1344 KiB is ample for the application
  (turnkey images are typically 500–800 KiB with Wi-Fi); the previous image
  must remain intact for rollback.
- **NVS is separate from image slots.** Settings writes (boot counters, BLE
  bonds) can never corrupt a firmware slot.

The 4 MB map is used even on the 8 MB DevKitC-1 module: it is portable across
flash sizes, and the application does not need the upper 4 MB. The unused
region is not exposed to the application, so accidental writes are impossible.

## MCUboot sizing constraints

| Constraint | Value | Where configured |
| --- | --- | --- |
| Bootloader partition | 64 KiB | Board devicetree |
| Slot sector count | 336 (1344 KiB / 4 KiB) | `CONFIG_BOOT_MAX_IMG_SECTORS_AUTO` (MCUboot derives it from the partition table) |
| Scratch size | 124 KiB (31 sectors) | Board devicetree |
| Slot size used by imgtool | 1344 KiB | Derived from the devicetree by sysbuild |
| Signature | ECDSA P-256 + SHA-256 | `sysbuild.conf` |

MCUboot tracks one status record per sector of a slot. `BOOT_MAX_IMG_SECTORS_AUTO`
computes that bound from the flash erase size and the slot size at build time,
which is why `sysbuild/mcuboot.conf` does not pin a number: the value follows
the partition table. If you ever disable the automatic mode
(`CONFIG_BOOT_MAX_IMG_SECTORS_AUTO=n`), the manual
`CONFIG_BOOT_MAX_IMG_SECTORS` **must** be at least the largest slot's sector
count; if it is smaller, MCUboot cannot track the swap and boot validation fails
with an image-too-large style error.

The effective maximum application size is slightly below 1344 KiB because
MCUboot stores an image header and a trailer (TLV hash/signature, swap status).
MCUmgr rejects uploads that exceed the slot; `imgtool` rejects images that do
not fit during signing. Treat 1.3 MiB as the practical ceiling.

### If the bootloader does not fit

The 64 KiB boot partition is tight for ECDSA + logging. The current
configuration saves space with `CONFIG_SIZE_OPTIMIZATIONS`, relies on the
ESP32-S3 MCUboot defaults that disable the console and the log subsystem, and
builds no serial recovery. If an MCUboot upgrade pushes the image over 64 KiB:

1. Increase `boot_partition` to 128 KiB and move `sys_partition`/`slot0` by
   64 KiB (decrease slot0 and slot1 by 32 KiB each to keep the map aligned), or
2. Reduce MCUboot features (disable logging entirely), or
3. Keep the bootloader pinned and sign the application with the existing image.

Any layout change requires updating:

- the board overlay (partition nodes),
- `CONFIG_BOOT_MAX_IMG_SECTORS` (only if the automatic mode is disabled),
- the slot size used by the signing tooling,
- `docs/flash-layout.md` and the hardware test record.

## Using the upper 4 MB (optional)

The upstream board devicetree defines the partition nodes directly, so a simple
overlay cannot add a second pair of slots without replacing them. Options:

1. **Downstream board definition** (recommended): copy the board directory,
   include `partitions_0x0_amp_8M.dtsi`, and select the custom board in
   `west build`. Keep the same `boot_partition` offset and size so the
   bootloader stays compatible.
2. **Overlay with `delete-node`**: remove the reserved AMP/LP-core partitions
   and extend slot1/storage. This is fragile across Zephyr upgrades and is not
   used by this project.

Do not change the flash map of a device that is already in the field: MCUboot
locates slots through the devicetree compiled into the bootloader, so a layout
change requires a bootloader update and a migration plan.

## Storage lifetime

The boot counter is written once per unconfirmed boot and deleted on
confirmation. NVS wear-levels across the 192 KiB storage partition. A device
that reboots continuously without ever confirming will wear the partition
faster, but the boot guard stops confirming after `CONFIG_APP_MAX_BOOT_ATTEMPTS`
and MCUboot reverts, which returns the device to a stable state.
