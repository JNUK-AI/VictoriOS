# Engineering Report: Integrate Iron Duke Copy-on-Write Filesystem

- **Date:** `2027-01-02`
- **Scope:** `27` modified files (`+1048` / `-169` lines), `34` new integration files (`5103` lines), submodule `external/fs/ironduke`

## 1. Executive Summary

This commit integrates the formally verified C++23 copy-on-write filesystem **Iron Duke** into **VictoriOS** as a non-recursive Git submodule under `external/fs/ironduke`.
It adds multi-client `AHCI` routing in `blk.elf`, a dedicated Ring-3 `ironduke.elf` server, and `vfs.elf` mount and rootfs handoff delegation.
It also adds read-only `UEFI` verified boot with `TCG2` `PCR` measurement, host `irondukectl-host`, and Ring-3 `/bin/irondukectl`.
Formal `Z3`, `TLA+`, and `ESBMC` proofs, a stateful `libFuzzer` target, and `QEMU`/`OVMF` suites verify the full bridge.
Verification uncovered and fixed a `526 kB` `UEFI` stack frame triple fault under `-smp 4`.
It also fixed `pledge` promise bits in `irondukectl`, missing `ExtentAllocator` initialisation, and `kIpcDataMax` payload clamping in `vfs.elf`.

## 2. Architectural and Behavioural Analysis

The integration isolates upstream Iron Duke sources from VictoriOS recursive sweeps.
Existing `ext2` (`/mnt`) and ramdisk (`/`) behaviour remains unchanged when opt-in configuration is absent.
`blk.elf` demultiplexes callers by badge (`0x05` for `vfs.elf`, `0x06` for `ironduke.elf`) across up to three `SATA` ports.
It bypasses `BlkCryptoVolume` for raw Iron Duke sectors to avoid double encryption.

`BOOTX64.EFI` probes Iron Duke `GPT` partitions solely when `\EFI\VICTORIOS\ironduke.cfg` exists on the `ESP`.
It verifies Boot Environments in `Trial`, `Active`, and `Fallback` order and halts fail-closed on full corruption.
It then measures the root digest into `PCR 10` and emits the `4096 B` `ironduke.boot` module inside `BootInfo` v6 (`11 <= 16`).

```mermaid
flowchart LR
    UEFI["BOOTX64.EFI (Read-Only GPT + PCR 10)"]
    Kernel["kernel.elf (BootInfo v6 + Caps)"]
    Init["init.elf (Service 6 Supervision)"]
    Blk["blk.elf (3 SATA Ports, Badge Mux)"]
    ID["ironduke.elf (4 SMP Workers)"]
    VFS["vfs.elf (/mnt/ironduke, /, /dev/ironduke)"]
    Ctl["/bin/irondukectl (pledge + unveil)"]
    UEFI -->|"ironduke.boot (4096 B)"| Kernel
    Kernel --> Init
    Kernel --> ID
    Kernel --> VFS
    Ctl -->|"VfsOp::IronDukeCtl"| VFS
    VFS -->|"8192 B Auth Frame"| ID
    ID -->|"Raw 8-Sector IPC"| Blk
```

```mermaid
sequenceDiagram
    autonumber
    participant Boot as BOOTX64.EFI
    participant Vfs as vfs.elf
    participant Id as ironduke.elf
    participant Blk as blk.elf
    Boot->>Boot: Read ironduke.cfg and GPT (read-only)
    Boot->>Boot: Verify Trial -> Active -> Fallback
    Boot->>Boot: Extend PCR 10 and emit ironduke.boot
    Id->>Blk: Probe ports {3, 4, 0, 1} (badge 0x06)
    Blk-->>Id: Raw 512 B sectors (bypass BlkCrypto)
    Id->>Id: Recover superblock and initExtentAllocator
    Vfs->>Id: Handshake 32 B CSPRNG key (badge 0x07)
    Id-->>Vfs: Mounted generation and status
    Vfs->>Id: Authenticated IronDukeOp frame
```

## 3. Mathematical and Scientific Formulation

Modified core-repository line churn across the `27` tracked files (excluding submodule internals) is:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 1048 - 169 = 879
$$

$$
\mu_L = \frac{1048 + 169}{27} = 45.07\ \text{churn/file}
$$

Handle allocation in `include/victorios/fs/IronDukeBridgeOps.hpp` partitions Iron Duke descriptors cleanly from `ext2` and ramdisk handles:

$$
\forall s \in [0, 64), \quad h(s) = \text{0x30000} + s \in [\text{0x30000}, \text{0x30040}) \subset [0, 2^{31} - 1]
$$

Every non-zero `DispatchStatus` byte $d \in [1, 255]$ satisfies `translateIronDukeDispatchError(d) < 0`, preserving fail-closed error propagation across `IPC` boundaries.

## 4. Quantitative Findings and Visualisations

```mermaid
xychart-beta
    title "New Lines by Integration Subsystem (LOC)"
    x-axis ["UEFI Boot", "Server+VFS", "irondukectl", "Models", "Tests+Fuzz", "Proofs"]
    y-axis "Lines of Code" 0 --> 1200
    bar [681, 1000, 1116, 729, 727, 264]
```

| Subsystem | Key Files | Lines |
| :--- | :--- | ---: |
| `UEFI` Verified Boot | `boot/uefi/EfiIronDukeBoot.cpp`, `UefiTypes.hpp`, `EfiMain.cpp`, `EfiVerifiedBoot.cpp` | `681` new + `121` net |
| Ring-3 Server & `VFS` Bridge | `userspace/ironduke/*`, `userspace/vfs/VfsIronDukeMount.cpp` | `999` new |
| `irondukectl` Toolchain | `userspace/programs/irondukectl/*`, `docs/man/man1/irondukectl.1` | `1221` new |
| `SysML` v2 Models | `models/sysml/requirements/ironduke_reqs.sysml`, `ironduke_verify.sysml` | `729` new |
| Formal Proofs | `verification/smt/*`, `verification/tla/*`, `verification/bmc/*` | `264` new |
| Tests & Fuzzers | `tests/{ci,host,fuzz,qemu}/*` | `727` new |

## 5. Verification Evidence

| Verification Check | Result | Notes |
| :--- | :--- | :--- |
| `cmake --build build` | `PASS` | Clean build across `BOOTX64.EFI`, `kernel.elf`, `blk.elf`, `vfs.elf`, `ironduke.elf`, `irondukectl.elf`, `irondukectl-host` |
| `host_unit_tests` & `irondukectl_tests` | `PASS` | ABI, bridge, mount, handle, sandbox, and offline `mkfs` suites green |
| `irondukectl_asan_tests` | `PASS` | `4/4` tests green under `ASan` and `UBSan` (upstream modular wrap disabled) |
| `ironduke_freestanding_headers_smoke` | `PASS` | All `12` Iron Duke modules compile under `-ffreestanding -nostdinc++` |
| `irondukectl_host_smoke` | `PASS` | `--help`, `--version`, and `--no-colour --json conformance` return `0` |
| `qemu_uefi_boot_test` & `qemu_smp4_boot_test` | `PASS` | Regression boots green after fixing `526 kB` `UEFI` stack frame |
| `qemu_ironduke_mount_test` | `PASS` | `-smp 1` and `-smp 4` mount `/mnt/ironduke` and run live `/bin/irondukectl` |
| `qemu_ironduke_uefi_boot_test` | `PASS` | `4/4` scenarios: absent config, opt-in handoff, `Trial` fallback, fail-closed halt |
| `Z3` (`ironduke_bridge_proof.py`, `irondukectl_proof.py`) | `PASS` | All soundness `unsat`, witness `sat`, and mutant `sat` checks green |
| `TLA+`/`TLC` (`IronDukeIpcProtocol.tla`) | `PASS` | `131` states generated, `30` distinct states, `0` errors |
| `ESBMC` (`ironduke_bridge_bmc.cpp`) | `PASS` | Verified with `--unwind 65 --overflow-check`; vacuity probe caught |
| `libFuzzer` (`FuzzIronDukeBridge.cpp`) | `PASS` | `5000/5000` stateful differential runs clean (`41 MB` resident set size (RSS)) |
| `host_coverage_check` | `PASS` | Aggregate and per-file `gcov` floors met |
| `doxygen_coverage_check`, `ste100_style_check`, `module_dag_check`, `code_standards_check` | `PASS` | All static, documentation, style, directed acyclic graph (DAG), and `MISRA` checks green |
| `SysML` v2 & zero-orphan audit | `PASS` | Verified via `syster` and `audit_zero_orphan_code` with zero waivers |
