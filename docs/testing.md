# Testing

The project uses four layers of tests. The first two run anywhere, the third
needs a Zephyr toolchain, and the fourth needs the board.

## 1. Portable policy tests (seconds)

```bash
python scripts/run_host_tests.py
```

Compiles `lib/ota_policy` with the host compiler (`$CC`, otherwise gcc, clang
or zig) with `-Wall -Wextra -Werror` and ASan/UBSan, then runs 60+ checks on
version parsing, comparison, upgrade acceptance and the boot decision. This is
the fastest way to touch the decision logic.

## 2. Workspace checks (seconds)

```bash
python scripts/check_api.py
python scripts/verify_key_rejection.py
python -m unittest discover -s tests/integration -v
```

- `check_api.py` downloads the headers and Kconfig files this project uses
  from the Zephyr revision pinned in `west.yml` and fails if a symbol moved.
- `verify_key_rejection.py` signs and verifies images with two keys to prove
  wrong-key, unsigned and tampered images are rejected.
- The integration suite also checks the MCUboot header layout, version
  encoding, slot fit and the no-private-keys-in-git rule.

These three checks are what CI runs on every pull request before spending time
on the firmware build.

## 3. Firmware and ztest (minutes, needs west)

```bash
# The workspace is created in the parent directory of this repository; Zephyr
# and the modules are therefore checked out next to it.
west init -l .
west update
pip install -r "$(west topdir)/zephyr/scripts/requirements.txt"

# Policy suite on native_sim (the 64-bit variant needs no multilib support)
west twister -T tests/ztest -p native_sim/native/64 --inline-logs

# Both transports
python scripts/build.py --variant ble
python scripts/build.py --variant wifi
```

`west twister` compiles the same policy logic for `native_sim`, which catches
compiler and configuration differences between the host and Zephyr builds. The
builds are also exercised by CI for the real board target.

On a 32-bit host or when you want the 32-bit `native_sim` target, install
`gcc-multilib` and run `west twister -T tests/ztest -p native_sim`.

## 4. Hardware matrix (hours, needs a DevKitC-1)

Flash the BLE variant and connect the console (115200 8N1 on the UART port).

| # | Test | Procedure | Pass criterion |
| --- | --- | --- | --- |
| H1 | First boot | Flash `build/ble`, reset | Console shows a confirmed image; MCUboot boots without swap. |
| H2 | BLE upload | `upload.py --variant ble upload ... --test`, then `reset` | New version runs, self-test passes, `image list` shows it confirmed. |
| H3 | UDP upload | Same with `--variant wifi` and the device's DHCP address | As H2. |
| H4 | Broken image | `ota inject on`, upload a new image, reset | Console shows `injected` stage failure; after the next reset MCUboot reverts to the previous version. |
| H5 | Crash loop | Build an image that fails the flash stage (see `self_test.c`) | Attempt counter reaches 3 and the device reverts without operator action. |
| H6 | Hang in self-test | Temporarily add `k_sleep(K_FOREVER)` to a stage in a scratch build | Watchdog resets the SoC; the unconfirmed image is reverted. |
| H7 | Wrong key | Sign with a second key, upload, reset | Upload may succeed; console shows MCUboot refusing the image; old image keeps running. |
| H8 | Tampered image | Flip a byte in the payload, upload, reset | Boot validation fails; old image keeps running. |
| H9 | Downgrade | Upload an older signed version | Rejected by MCUboot (`downgrade prevention`) and by the application policy. |
| H10 | Power loss during upload | Pull power mid-upload, restore | Incomplete slot1 is not booted; slot0 still runs. |
| H11 | Power loss during swap | Pull power during the first seconds after `reset` | Device returns to a bootable image on the next power-up; no brick. |
| H12 | Repeated updates | Perform H2 five times in a row | Slot contents rotate, storage does not fill, no boot counter leaks. |

Record the board, module flash size, Zephyr revision, imgtool version and the
public key fingerprint in the release notes. A test is only "passed" if it was
run on hardware, not in CI.

## CI

`.github/workflows/ci.yml` runs:

1. host policy tests,
2. workspace checks (API drift, key rejection, integration suite),
3. `twister` on `native_sim/native/64`,
4. BLE and Wi-Fi builds for `esp32s3_devkitc/esp32s3/procpu`,
5. image and bootloader size checks for each variant (`build.py` fails if the
   signed image or MCUboot no longer fits its partition).

CI does not possess a production key. It generates an ephemeral development
key, and every build artifact is disposable. Release signing happens on the
offline host described in [key-management.md](key-management.md).

## What is not covered

- RF behaviour, BLE throughput and Wi-Fi roaming on real networks.
- Power consumption during upload.
- Flash wear over thousands of updates (NVS wear levelling is assumed, not
  measured).
- Secure Boot v2 and flash encryption provisioning; see
  [secure-boot.md](secure-boot.md).
