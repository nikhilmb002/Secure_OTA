# Signing keys

This directory holds **development** signing material only. Real keys are never
committed.

```
keys/
├── README.md          # this file
└── dev/               # generated locally, git-ignored
    ├── fw-signing.pem
    └── fw-signing.pub.pem
```

Generate a development key pair:

```bash
python scripts/gen_keys.py --out keys/dev
```

Then build and sign:

```bash
python scripts/build.py --variant ble
```

## Rules

1. Never commit `*.pem` files. The repository `.gitignore` excludes them.
2. A development key can be recreated at any time, but the bootloader must be
   rebuilt after replacing it: MCUboot embeds the *public* key at build time.
3. Production signing happens on an offline host or in an HSM. See
   [../docs/key-management.md](../docs/key-management.md).
4. The `.gitkeep` file only keeps the directory structure in git.
