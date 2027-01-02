# `irondukectl` Architecture

`irondukectl` provides the VictoriOS operator interface for the Iron Duke copy-on-write filesystem.

## Modes

- **InfoOnly**: Handles `--help`, `--version`, and parse errors under `stdio` confinement without opening files.
- **LiveDevice**: Opens `/dev/ironduke` under strict `/dev/ironduke` (`rw`) confinement and forwards `IronDukeOp` `ioctl` commands.
- **OfflineImage**: Formats (`mkfs`) or inspects a single offline image path under single-path confinement, or runs `conformance` self-checks.

## Host vs Ring-3 Binaries

- `irondukectl-host` builds directly from unmodified `external/fs/ironduke/src/irondukectl/main.cpp` for build-time image provisioning.
- `/usr/bin/irondukectl` builds from `src/IronDukeCtlClient.cpp` and `src/Main.cpp` as a static position-independent executable (PIE) in `ramdisk.tar`.

## Exit Codes

| Code | Name | Meaning |
| :--- | :--- | :--- |
| `0` | `Ok` | Command completed without error. |
| `1` | `UsageError` | Invalid command, flag, or missing path argument. |
| `2` | `IntegrityError` | Merkle, superblock, or conformance verification failed. |
| `3` | `ConflictError` | Permission, lock, state conflict, or sandbox confinement denial. |
| `4` | `StorageFault` | Underlying device or file I/O failed. |
