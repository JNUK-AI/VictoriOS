# Driver Template and Repository Wiring Reference

Use this reference alongside [SKILL.md](../SKILL.md) when creating or wiring a driver under `userspace/drivers/<category>/<vendor>/<device>/`.

Keep `userspace/drv/` strictly for the core `drv.elf` system server. Use `generic` as `<vendor>` for vendor-neutral class standards (for example `usb/generic/xhci`, `usb/generic/ehci`, and `audio/generic/hda`).

## 1. Canonical Directory Tree

Model external drivers on `userspace/libs/sse/`, adding freestanding Ring-3 server/adapter code, `verification/bmc/`, and `verification/tcb_assumptions.md`:

```text
userspace/drivers/<category>/<vendor>/<device>/
├── AGENTS.md
├── ARCHITECTURE.md
├── CMakeLists.txt
├── README.md
├── include/<category>/<vendor>/<device>/
│   └── <Device>Driver.hpp        # Verifiable freestanding C++23 core (concept-based I/O)
├── src/
│   └── <Device>Driver.cpp        # Optional pure helper compilation units (zero host STL)
├── server/                       # Optional Ring-3 static-PIE server entrypoint
│   └── <Device>Main.cpp
├── models/sysml/
│   └── <Device>Model.sysml       # SysML v2 requirements, blocks, and traces
├── verification/
│   ├── tcb_assumptions.md        # Hardware/MMIO/DMA assumptions for this driver
│   ├── bmc/
│   │   └── <device>_bmc.cpp      # ESBMC/CBMC harness with vacuity probe
│   ├── smt/
│   │   └── <device>_proof.py     # Z3 bitvector proofs + check_sat non-vacuity
│   ├── tla/
│   │   ├── <Device>.tla          # Concurrency / IRQ / ring protocol model
│   │   └── <Device>.cfg
│   └── fuzz/                     # Required when parsing untrusted firmware/wire data
│       └── fuzz_<device>.cpp
└── tests/
    └── <Device>Test.cpp          # Host GTest suite with deterministic mock bus/MMIO
```

## 2. SysML v2 Driver Model Template (`<Device>Model.sysml`)

Use the `VICTORIOS-DRV-<DEVICE>-NNN` ID prefix because `vanguard.toml`'s `satisfies_id_regex` already matches `VICTORIOS-[A-Z0-9.\-]+`. Match the `@NormativeRef` and `@VerificationTrace` field names used in `userspace/libs/sse/models/sysml/SSEModel.sysml`. The example below uses `userspace/drivers/smbus/intel/i801/`:

```sysml
package I801Standards {
    doc /* Normative hardware specification catalogue for userspace/drivers/smbus/intel/i801. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata record describing an external hardware datasheet or specification. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

    item I801Datasheet : NormativeSpecification {
        doc /* Authoritative datasheet governing the Intel C610/X99 SMBus controller registers. */
        :>> identifier = "Intel C610/X99 PCH Datasheet";
        :>> title = "SMBus Host Controller Programming Reference";
        :>> version = "Rev X.Y";
        :>> uri = "https://example.invalid/i801-datasheet";
    }
}

package I801Types {
    doc /* Value types and lifecycle states for the Intel I801 SMBus driver. */
    private import ScalarValues::*;

    attribute def I801ControllerProfile {
        doc /* Runtime safety profile of the SMBus hardware controller. */
        attribute is_initialized : Boolean;
        attribute io_confined : Boolean;
    }
}

package I801Requirements {
    doc /* Requirements governing userspace/drivers/smbus/intel/i801. */
    private import I801Types::*;
    private import I801Standards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DRV-I801-001'> I801InitBoundsRequirement {
        doc /* The driver shall validate hardware parameters before enabling SMBus transfers. */
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Programming Reference";
            clause = "Sec. X.Y Initialisation";
            normType = "shall";
        }
        subject profile : I801ControllerProfile;
        require constraint {
            profile.is_initialized implies profile.io_confined
        }
    }

    requirement def <'VICTORIOS-DRV-I801-001-01'> I801InitBoundsHeader {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Programming Reference";
            clause = "Sec. X.Y Register Map";
            normType = "shall";
        }
        doc /* The driver header shall declare bounded register layouts and init guards. */
    }

    requirement def <'VICTORIOS-DRV-I801-001-02'> I801InitBoundsImpl {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Programming Reference";
            clause = "Sec. X.Y Initialisation";
            normType = "shall";
        }
        doc /* The driver implementation shall reject invalid apertures and fail closed on timeout. */
    }

    dependency i801001_standards from I801InitBoundsRequirement to I801Datasheet;
}

package I801Blocks {
    doc /* Structural contract for the I801Driver component. */
    private import I801Types::*;
    private import I801Requirements::*;

    part def I801Driver {
        doc /* Concept-parameterised freestanding Intel I801 SMBus driver core. */
        attribute profile : I801ControllerProfile;
        assert satisfy requirement i801001 : I801InitBoundsRequirement by profile;
    }
}

package I801Verification {
    doc /* Verification traces for userspace/drivers/smbus/intel/i801 requirements. */
    private import I801Requirements::*;
    private import I801Blocks::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyI801001 {
        doc /* Traces parent requirement VICTORIOS-DRV-I801-001 to code, proofs, and tests. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-001";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Driver.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801InitBoundsRequirement;
        }
    }

    verification def TraceI80100101 {
        doc /* Traces leaf requirement VICTORIOS-DRV-I801-001-01 to I801Driver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-001-01";
            parentRequirementId = "VICTORIOS-DRV-I801-001";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Driver.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801InitBoundsHeader;
        }
    }

    verification def TraceI80100102 {
        doc /* Traces leaf requirement VICTORIOS-DRV-I801-001-02 to I801Driver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-001-02";
            parentRequirementId = "VICTORIOS-DRV-I801-001";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Driver.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801InitBoundsImpl;
        }
    }
}
```

When adding the **first** driver under `userspace/drivers/`, add `part def ExternalUserspaceDrivers` to `models/sysml/architecture/system.sysml` (parallel to `ExternalUserspaceLibraries`), wire a `part drivers : ExternalUserspaceDrivers;` usage inside `VictoriOsSystem`, and import each driver's `<Device>Blocks::*`.

## 3. Freestanding C++23 Driver Core and Ring-3 Server Patterns

### Verifiable Driver Core (`include/<category>/<vendor>/<device>/<Device>Driver.hpp`)

Match `include/victorios/hal/AhciBlock.hpp` and `include/victorios/hal/E1000Nic.hpp`. Align the C++23 namespace to the directory path (`MISRA-M23-022`), for example `smbus::intel::i801` or `usb::generic::xhci`:

- Zero host STL headers (`<stdint.h>`, `<stddef.h>`, `victorios::types`).
- Template on `victorios::hal::MmioDevice`, `Mmio64Device`, `PortIoDevice`, or `PortIo32Device` (or a driver-local concept) so host `GTest` and `ESBMC`/`CBMC` substitute deterministic mocks.
- Validate all hardware struct sizes with `static_assert(sizeof(...) == ...)`.
- Bound every polling loop with a `constexpr uint32_t kMaxPollIterations`.
- Fail closed on null DMA pointers, zero physical bases, invalid BAR sizes, or timeouts. Zero recycled DMA memory before reuse.

```cpp
#pragma once

#include "victorios/hal/LocalApic.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace smbus::intel::i801 {

/// @brief Maximum register poll iterations before timing out.
inline constexpr uint32_t kI801MaxPollIters = 10000U;

/// @brief Hardware descriptor layout (size verified statically).
struct I801Desc {
    /// @brief Physical buffer address.
    uint64_t addr { 0ULL };
    /// @brief Transfer length in bytes.
    uint32_t length { 0U };
    /// @brief Hardware status and control bits.
    uint32_t flags { 0U };
};

static_assert(sizeof(I801Desc) == 16U, "I801Desc must be 16 bytes");

/// @brief Concept-parameterised freestanding Intel I801 SMBus controller driver.
/// @tparam Mmio 32-bit MMIO transport satisfying `MmioDevice`.
/// @satisfies VICTORIOS-DRV-I801-001-01
template <victorios::hal::MmioDevice Mmio> class I801Driver {
public:
    /// @brief Construct an uninitialised driver instance.
    constexpr I801Driver() noexcept = default;

    /// @brief Initialise MMIO base, DMA buffer, and controller state.
    /// @param mmioBase Mapped virtual MMIO base address.
    /// @param dmaVirt Virtual base address of zeroed DMA pool.
    /// @param dmaPhys Physical (or IOVA) base address of `dmaVirt`.
    /// @return True when hardware reports ready within bounded retries.
    /// @satisfies VICTORIOS-DRV-I801-001-02
    bool initialize(uintptr_t mmioBase, uint8_t* dmaVirt, uint64_t dmaPhys) noexcept
    {
        if ((mmioBase == 0U) || (dmaVirt == nullptr) || (dmaPhys == 0ULL)) {
            return false;
        }
        m_mmioBase    = mmioBase;
        m_dmaVirt     = dmaVirt;
        m_dmaPhys     = dmaPhys;
        m_initialized = true;
        return true;
    }

    /// @brief Report whether the controller initialised cleanly.
    /// @return True when ready for I/O requests.
    [[nodiscard]] constexpr bool isInitialized() const noexcept { return m_initialized; }

private:
    /// @brief Mapped virtual MMIO register base address.
    uintptr_t m_mmioBase { 0U };
    /// @brief Virtual address of contiguous DMA buffer.
    uint8_t* m_dmaVirt { nullptr };
    /// @brief Physical base address of contiguous DMA buffer.
    uint64_t m_dmaPhys { 0ULL };
    /// @brief True after successful initialisation.
    bool m_initialized { false };
};

} // namespace smbus::intel::i801
```

### Static Position-Independent Executable (`PIE`) Ring-3 Server/Adapter (`server/<Device>Main.cpp`)

Match `userspace/blk/BlkMain.cpp` and `userspace/net/NetMain.cpp`:

- Entry point marked `extern "C" __attribute__((no_stack_protector)) [[noreturn]]`.
- First call: `victorios::user::initServerStackGuard();`.
- Map IPC, MMIO, and DMA capability frames with `sysQueryFramePhys()` and `sysMapFrame()`.
- Use `sysPortIo()` for capability-bounded x86 port I/O.
- Use `sysIrqWait()` and `sysIrqAck()` for hardware interrupt handling.
- Loop on `sysIpcReplyRecvFast()` (or `sysIpcReplyRecv()` when transferring capabilities).
- Link as static `PIE` with `-nostdlib -pie --no-dynamic-linker -Bsymbolic -z max-page-size=0x1000 -z separate-code -z relro -z now`.

### Kernel Capability and VT-d IOMMU Checklist

When a device runs in its own Ring-3 server or requires DMA/IRQ access:

1. Allocate contiguous DMA frames in `kernel/KernelMain.cpp` (`probeHardwareAndIommu` path) and zero them.
2. When `vtdReady` is true, create a unique domain ID in `VtdDomainTable` and map the device DMA range (`mapDmaRange`).
   Call `attachDevice(bus, device, function, domainId, slpt)`. On failure, roll back with `freeContiguousDmaFrames`.
3. Register MMIO and DMA frames via `ObjectTable::registerFrame` (MMIO marked device/uncached).
4. Route hardware IRQ via `IoApic::routeIrq` (or MSI/MSI-X once added in Phase 0) and insert the `CapabilityKind::Irq` slot.
5. Provision endpoint, IPC buffer, MMIO, DMA, IO-port, and IRQ capabilities in `kernel/KernelBootServers.cpp`.
6. Declare IPC opcodes and fixed Ring-3 mapping addresses in `include/victorios/ipc/ServiceProtocol.hpp` and mirror them in `models/sysml/abi/ipc_protocol.sysml`.

## 4. Formal Verification Templates

### ESBMC / CBMC Harness (`verification/bmc/<device>_bmc.cpp`)

Match `verification/bmc/blk_ipc_bmc.cpp` and `verification/bmc/net_hal_bmc.cpp`. Never add `--no-unwinding-assertions`. Always include the vacuity probe:

```cpp
// @esbmc-extra-flags: --unwind 16
#include "smbus/intel/i801/I801Driver.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);

struct MockMmio {
    static uint32_t read32(uintptr_t, uint32_t) noexcept { return 0U; }
    static void write32(uintptr_t, uint32_t, uint32_t) noexcept { }
};

int main()
{
    uint8_t dma[16] {};
    smbus::intel::i801::I801Driver<MockMmio> drv;
    assert(!drv.isInitialized());
    assert(!drv.initialize(0U, dma, 0x200000ULL));
    assert(!drv.initialize(0x1000U, nullptr, 0x200000ULL));
    assert(!drv.initialize(0x1000U, dma, 0ULL));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
```

### `Z3` SMT Proof (`verification/smt/<device>_proof.py`)

Match `verification/smt/iommu_vtd_proof.py`:

- Write `prove(name, prop)` asserting `z3.Not(prop)` is `z3.unsat`.
- Write `check_sat(name, constraint)` asserting concrete valid instances are `z3.sat` (non-vacuous).
- Prove BAR/DMA range non-overflow, page alignment, ring index wraparound bounds, bitfield encoding injectivity, and disjointness against kernel memory.

### TLA+ Model (`verification/tla/<Device>.tla` + `<Device>.cfg`)

Every `.tla` file requires a sibling `.cfg` file. Model concurrent ring producer/consumer indices, IRQ mask/ack transitions, or reset/reclaim ownership to verify deadlock freedom and mutual exclusion.

## 5. Build, `vanguard.toml`, and Hook Wiring Checklist

### Already Covered by Existing Globs

Do **not** duplicate these — `vanguard.toml` already scans them automatically:

- `[traceability].component_model_globs`: `["userspace/drivers/*/*/*", "userspace/libs/*", "userspace/programs/*"]`
- `[sysml].subcomponent_globs`: `["userspace/**/models/sysml"]`
- `[traceability].tcb_globs`: `["userspace/**/verification/tcb_assumptions.md"]`
- `[proofs].smt_globs`, `tla_globs`, `bmc_globs`: `userspace/**/verification/{smt,tla,bmc}/...`
- `[format].targets`: `userspace` (`.hpp`, `.cpp`, `.cl`)
- `[ste100.comment_targets]`: `userspace` (`.hpp`, `.cpp`, `.cl`)

### Already Pre-Wired (Repository-Level)

- `userspace/drivers/CMakeLists.txt` (with `VICTORIOS_DRIVERS_BUILD_TESTS`) and root `CMakeLists.txt` `add_subdirectory(userspace/drivers)`.
- `vanguard.toml`: `DRV` in `satisfies_id_regex`, `"userspace/drivers"` in `[ste100]` (`markdown_dirs`, `python_roots`), `security_static_scan` (`scan_roots`), and `[code_standards]` (`python_roots`).
- `tools/victorios_verify_hooks.py`: `_audit_external_userspace_drivers` enforcing `<category>/<vendor>/<device>/`, valid non-keyword slugs, `models/sysml/*.sysml`, proofs, sibling `.cfg` files, docs, `CMakeLists.txt`, `verification/tcb_assumptions.md`, and traceability.

### Must Be Updated When Adding a Driver

Let `<rel>` be `<category>/<vendor>/<device>` and `<drv>` be `userspace/drivers/<rel>`.

1. **`userspace/drivers/CMakeLists.txt`**: `add_subdirectory(<rel>)` (or chain through category/vendor `CMakeLists.txt`).
2. **Root `CMakeLists.txt`**:
   - Add `set_tests_properties(<device>_tests DIRECTORY <drv> PROPERTIES LABELS "unit")`.
   - When adding a Ring-3 server ELF, add its build rule and copy it into `victorios-esp.img`.
3. **`vanguard.toml`**:
   - `[doxygen.ast_profiles]`: add or extend a freestanding driver profile (`umbrella_header_dirs`, `tu_dirs`, `-ffreestanding`, `-I{source_root}/include`, `-I{source_root}/<drv>/include`).
   - `[sanitisers]`: add `"<drv>/include"` to `include_dirs`; add a `[[sanitisers.test_suites]]` entry for `<device>_asan_tests`; add `[[sanitisers.fuzz_targets]]` when `verification/fuzz/fuzz_<device>.cpp` exists.
   - `[code_standards]`: add `<drv>/include`, `<drv>/src`, and optional `<drv>/server` to `cpp_roots`, and add `<drv>/include` to `include_dirs`.
     Add `<category>`, `<vendor>`, and `<device>` to `architecture_modules` as needed for namespace alignment.
4. **`docs/acronym-allowlist.json`**: if you add unexpanded hardware acronyms, append them here.
   Examples include `ECAM`, `MCFG`, `MSI`, `MSIX`, `XHCI`, `EHCI`, `HDA`, `SMBUS`, `GART`, `TRB`, `PM4`, `SDMA`, and `DCE`.

## 6. QEMU 10.x Emulation Matrix

| Device Family | QEMU Machine / Device Flag | Notes |
| :--- | :--- | :--- |
| PCIe / ECAM / multi-bus | `-machine q35` | Provides `MMCFG`/`ECAM` and PCIe root ports. |
| Intel VT-d IOMMU | `-device intel-iommu,intremap=on` | Exercises `DRHD` parsing and per-device DMA isolation. |
| C610/X99 AHCI SATA | `-device ich9-ahci,id=ahci` | Standard ICH9/C610 AHCI register model. |
| C610/X99 SMBus | `-device ich9-smb` | Emulates Intel I801/ICH9 SMBus controller. |
| Intel I210 GbE | `-device igb` | Closest Intel `82575`/`I210`/`I225` family advanced ring model in QEMU 10.x; verify IDs with mocks. |
| Intel xHCI USB 3 | `-device qemu-xhci` | Exercises TRB rings, DCBAA, scratchpads, and root hub ports. |
| Intel EHCI USB 2 | `-device usb-ehci` | Exercises async/periodic schedules and port routing. |
| Intel `HD` Audio | `-device intel-hda -device hda-duplex` | Exercises CORB/RIRB, codec verbs, and BDL DMA streams. |
| AMD Ellesmere GPU | *No faithful QEMU GPU model* | Verify with host mocks, fuzzers, SMT/BMC/TLA+, and staged bare-metal bring-up. |
