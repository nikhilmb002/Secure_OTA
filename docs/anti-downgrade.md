# Downgrade resistance

An attacker who can reach the SMP transport can replay an old, validly signed
image. Signatures alone cannot distinguish a fresh image from one released a
year ago, so downgrade protection needs a version rule in addition to the
signature check.

## Two layers

| Layer | Enforced by | Blocks |
| --- | --- | --- |
| Bootloader downgrade prevention | MCUboot (`CONFIG_BOOT_DOWNGRADE_PREVENTION=y`) | Swapping a verified image whose version is lower than the running one |
| Application policy | `lib/ota_policy`, used by `ota staged` and the boot path | Staged images below the configured minimum or not newer than the running image |

Only the bootloader layer is a security boundary. It runs before any
application code and cannot be bypassed by an attacker who controls SMP.
The application layer exists to catch mistakes earlier (a bad release process,
a mislabelled artifact) and to give operators a readable reason.

## MCUboot semantics

- Versions are compared as `major.minor.revision.build`.
- With `CONFIG_BOOT_DOWNGRADE_PREVENTION`, MCUboot refuses to swap in an image
  that is older than the image currently in slot0.
- The **revert** path is not a downgrade. If a test image fails to confirm,
  MCUboot swaps the previous, older image back. That is required for rollback
  and is allowed by design.
- The check is applied at swap time, not at upload time. The SMP upload may
  complete and `image list` may show the staged image; the refusal appears at
  the next reset.

## Version format

```
major.minor.revision+build
  1   .  4  .   2   +  7
```

- `major`, `minor`: 8 bits each.
- `revision`: 16 bits (matches MCUboot's image header, not an 8-bit patch
  level).
- `build`: 32 bits. Use it for CI rebuilds of the same source revision; an
  increment here is a valid upgrade.

The application policy rejects versions below `CONFIG_APP_MIN_VERSION`
(default `1.0.0+0`). Raise it when an old release must never run again, for
example after a security fix. Raising it does not brick a device that is
already running an older image; it only refuses *new* images below the floor.

## Operational consequences

- **You cannot roll back to a version below the current one by uploading it.**
  If an update is bad, let the automatic revert path run, or sign a new image
  with a higher version that contains the previous code.
- **Emergency downgrade**: an operator who must run older code has to sign a
  new image with an incremented version (a "rollback release"). This keeps the
  version monotonic and the audit trail intact. It is the only supported way
  to move backwards in the field.
- **Do not disable downgrade prevention in production** to make an incident
  easier. That also re-opens replay of any historical image with a valid
  signature.

## Verifying

On the device:

```bash
uart:~$ ota staged
staged image policy: reject (downgrade)
reason: image is not newer than the running version
MCUboot is the enforcing party; this is a pre-flight check.
```

On the build host, the policy rules are covered by the host tests and ztest
suites:

```bash
python scripts/run_host_tests.py
```

The hardware matrix in [testing.md](testing.md) includes the required
end-to-end downgrade test (H9).
