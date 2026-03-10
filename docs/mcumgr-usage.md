# Firmware updates over MCUmgr/SMP

Two transports are available, selected at build time. Both speak the standard
MCUmgr SMP protocol and use the same image management group, so the same
client and the same upload procedure apply.

| Variant | Build command | Transport | Default endpoint |
| --- | --- | --- | --- |
| `ble` | `python scripts/build.py --variant ble` | Bluetooth LE GATT | `peer_name=SecureOTA-S3` |
| `wifi` | `python scripts/build.py --variant wifi` | UDP/IPv4 | `<device-ip>:1337` |

## Client

Use upstream `mcumgr` (Go) or `smpmgr` (Python). Examples below use `mcumgr`;
`smpmgr` takes the same image commands.

```bash
go install github.com/apache/mynewt-mcumgr-cli/mcumgr@latest
# or
pip install smpmgr
```

### Connection strings

```bash
# Bluetooth LE (host must have a working HCI, e.g. hci0)
CONN="--conntype ble --connstring peer_name=SecureOTA-S3"

# UDP over Wi-Fi
CONN="--conntype udp --connstring 192.0.2.10:1337"
```

## Update procedure

```bash
# 1. Inspect the device and the staged slot
mcumgr $CONN image list

# 2. Upload to the secondary slot. The upload is chunked and can be resumed
#    by re-running the command after a link failure.
mcumgr $CONN image upload build/ble/app/zephyr/zephyr.signed.bin

# 3. Mark the uploaded image for a test boot. Use the hash printed by
#    `image list`.
mcumgr $CONN image test <hash>

# 4. Reset. MCUboot verifies the image and boots it from slot1 by swapping.
mcumgr $CONN reset

# 5. Watch the console. The application runs its self-test and confirms the
#    image automatically. No manual confirm step is required after a healthy
#    boot; `image confirm` exists for bench use only.
mcumgr $CONN image list
```

An image that crashes, hangs, fails its self-test, or exceeds the three-attempt
budget is never confirmed. On the next reset MCUboot swaps the previous image
back. The application logs the failing stage before resetting.

## What the client will see

- `image list` reports two slots with their versions, hashes and flags
  (`bootable`, `pending`, `confirmed`, `active`).
- `upload` writes only to the inactive slot; the running image is never
  modified in place.
- A wrong-key image may upload successfully (SMP does not verify signatures)
  but MCUboot refuses to boot it and keeps the current image. The management
  API will still show it as a pending image until the next reset, when the
  bootloader rejects it.

## Troubleshooting

| Symptom | Likely cause |
| --- | --- |
| `image upload` times out at the start | No BLE connection, or the device is not advertising (check the console). |
| Upload stalls around 30 s | BLE supervision timeout; move closer or raise `CONFIG_BT_CTLR_...` buffers. |
| `image test` returns `bad state` | Another upload is in progress, or the upload was incomplete. Check `image list` and retry the upload. |
| Device boot loops after upload | The new image is failing its self-test. Let the attempt budget expire; MCUboot reverts. |
| `image upload` over UDP fails immediately | Wrong IP, device not associated, or port 1337 blocked. |

## Security notes

- SMP is unauthenticated at the application layer. Anyone who can connect over
  BLE or reach UDP port 1337 can upload an image or request a reset.
- On BLE, the SMP characteristic defaults to requiring encryption and
  authentication when `CONFIG_BT_SMP` is enabled, but the devkit uses Just
  Works pairing. Treat BLE access as trusted-network access.
- Over UDP the traffic is plaintext. Use an isolated update network or add
  DTLS before exposing it to untrusted peers.
- Authentication of the *image* is enforced by MCUboot, not by SMP. A stolen
  transport session cannot install an image signed by an unknown key.

See [architecture.md](architecture.md) and [production-checklist.md](production-checklist.md).
