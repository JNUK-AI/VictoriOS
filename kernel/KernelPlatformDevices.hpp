#pragma once

#include "KernelInternal.hpp"

#include "victorios/ipc/PlatformProtocol.hpp"

namespace victorios::kernel {

/// @brief Registered capability frame handles, `IRQ` routes, and metadata for optional platform devices.
/// @satisfies VICTORIOS-SMP-001-32
struct PlatformDeviceState {
    /// @brief Frame IDs `[xhciMmio, xhciDma, ehci0Mmio, ehci0Dma, hdaMmio, hdaDma, info]`.
    uint64_t frames[7] {};
    /// @brief Frame IDs for secondary `EHCI` (`{BAR0 MMIO, DMA}`).
    uint64_t ehci1Frames[2] {};
    /// @brief Read-only `ECAM` frame IDs (`{bus 00, bus 0xFF}`).
    uint64_t ecamFrames[2] {};
    /// @brief Frame IDs for up to four `GK107GL` GPUs (`{BAR0, DMA}` pairs).
    uint64_t gpuFrames[8] {};
    /// @brief Frame IDs for `AMD` Ellesmere (`{BAR5 MMIO, BAR2 Doorbell, DMA, BAR0 VRAM}`).
    uint64_t ellesmereFrames[4] {};
    /// @brief Assigned `GSI` or virtual `MSI` index (`0..63`, `UINT32_MAX` when absent) for slots `33..41`.
    uint32_t irqGsis[9] { UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
        UINT32_MAX, UINT32_MAX };
    /// @brief Read-only metadata snapshot shared with `drv.elf`.
    victorios::ipc::PlatformDeviceInfo info {};
    /// @brief Deferred `PCI` device coordinates awaiting `BusMaster` enable after VT-d activation.
    victorios::hal::PciDeviceLocation pendingBusMasters[16] {};
    /// @brief Number of deferred `PCI` device entries in `pendingBusMasters`.
    size_t pendingBusMasterCount { 0U };
};

/// @brief Record a `PCI` device to enable `BusMaster` only after VT-d translation succeeds.
/// @param bus `PCI` bus number.
/// @param device `PCI` device slot.
/// @param function `PCI` function number.
/// @satisfies VICTORIOS-SEC-IOMMU-001-05
void recordPendingBusMaster(uint8_t bus, uint8_t device, uint8_t function) noexcept;

/// @brief Map and probe all discovered Intel VT-d `DRHD` units using `16 kB` apertures.
/// @param dmarInfo Parsed `ACPI` `DMAR` table.
/// @param mapper Active kernel page table mapper.
/// @param vtdTables Domain table builder to initialise with intersected capabilities.
/// @return True when every unit mapped, probed, intersected, and initialised cleanly.
/// @satisfies VICTORIOS-SEC-IOMMU-001-05
bool mapAndProbeDmarUnits(const victorios::hal::DmarInfo& dmarInfo,
    victorios::mm::PageTableMapper<KernelPageBackend>& mapper,
    victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables) noexcept;

/// @brief Enable interrupt remapping and `DMA` translation on every probed VT-d unit.
/// @param pageBackend Active physical page backend for optional `IRTE` allocation.
/// @param rootPhys Physical address of the VT-d root table.
/// @satisfies VICTORIOS-SEC-IOMMU-001-05
void enableAllDmarUnits(KernelPageBackend& pageBackend, uint64_t rootPhys) noexcept;

/// @brief Enable `BusMaster` on deferred `PCI` devices when safe, or drop `DMA` capabilities fail-closed.
/// @param requireVtd True when hardware `DMAR` units were detected and translation is mandatory.
/// @satisfies VICTORIOS-SEC-IOMMU-001-05
void finalizeDeferredBusMasters(bool requireVtd) noexcept;

/// @brief Return singleton mutable platform device probe state.
/// @return Mutable reference to `PlatformDeviceState`.
/// @satisfies VICTORIOS-SMP-001-32
PlatformDeviceState& platformState() noexcept;

/// @brief Probe reachable `PCI` buses for an Intel `e1000` or `I210`/`igb` network controller.
/// @param outLoc Receives the matched `PCI` device location and `BAR0`.
/// @param outDmaPages Receives the `DMA` pool size in 4 kB pages for the matched controller.
/// @param outBanner Receives the static boot log line identifying the matched controller.
/// @return True when a supported `NIC` was discovered.
/// @satisfies VICTORIOS-SMP-001-32
bool findSupportedNic(victorios::hal::PciDeviceLocation& outLoc, size_t& outDmaPages, const char*& outBanner) noexcept;

/// @brief Return a contiguous `DMA` frame run back to the physical page allocator.
/// @param pageBackend Active physical page backend.
/// @param dmaPhys Starting physical address of the contiguous run.
/// @param pageCount Number of `4 kB` pages to return.
/// @satisfies VICTORIOS-SMP-001-32
void freeContiguousDmaFrames(KernelPageBackend& pageBackend, uint64_t dmaPhys, size_t pageCount) noexcept;

/// @brief Probe `ACPI` `MCFG` `ECAM` windows and Xeon `IIO`/`IMC`/`PCU` `RAS` functions.
/// @param rsdpPhys Physical address of firmware `ACPI` `RSDP`.
/// @satisfies VICTORIOS-SMP-001-32
void probePlatformMcfgAndRas(uint64_t rsdpPhys) noexcept;

/// @brief Allocate a standard `PCI` `MSI` route or `IOAPIC` `GSI` for one platform device.
/// @param loc Discovered `PCI` location.
/// @param irqBitIdx Bit index (`0..8`) matching `kDrvCapXhciIrq + irqBitIdx`.
/// @satisfies VICTORIOS-SMP-001-32
void configurePlatformDeviceIrq(const victorios::hal::PciDeviceLocation& loc, uint8_t irqBitIdx) noexcept;

/// @brief Probe `SMBus`, `xHCI`, `EHCI`, `HDA`, `GPU`, and `RAS` controllers and share metadata with `drv.elf`.
/// @param bootInfo Validated boot descriptor passed from UEFI bootloader.
/// @param pageBackend Active physical page backend.
/// @param vtdTables Active Intel VT-d domain table.
/// @param requireVtd True when hardware `DMAR` units were detected and translation is mandatory.
/// @param vtdReady In/out flag tracking VT-d table validity.
/// @satisfies VICTORIOS-SMP-001-32
void probePlatformDevices(const victorios::boot::BootInfo* bootInfo, KernelPageBackend& pageBackend,
    victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables, bool requireVtd, bool& vtdReady) noexcept;

/// @brief Mint optional platform `MMIO`, `DMA`, `ECAM`, and `Irq` capabilities into `drv.elf`.
/// @param cnode Target driver server CNode.
/// @return True when all discovered platform capabilities inserted cleanly.
/// @satisfies VICTORIOS-SMP-001-32
bool populateDrvPlatformCaps(victorios::ipc::CNode& cnode) noexcept;

/// @brief Revoke optional platform capabilities (`9..15` and `17..41`) from `drv.elf`.
/// @param cnode Target driver server CNode.
/// @return True when all populated platform slots revoked cleanly.
/// @satisfies VICTORIOS-SMP-001-32
bool revokeDrvPlatformCaps(victorios::ipc::CNode& cnode) noexcept;

/// @brief Insert platform `Irq` capability slots (`33..41`) into `drv.elf`.
/// @param cnode Target driver server CNode.
/// @return True when all active `Irq` slots inserted cleanly.
/// @satisfies VICTORIOS-SMP-001-32
bool insertPlatformIrqCaps(victorios::ipc::CNode& cnode) noexcept;

/// @brief Return true when any online CPU or live thread still references `pml4`.
/// @param pml4 Physical root `PML4` address to check.
/// @return True when `pml4` is still actively referenced.
bool isPml4StillReferencedUnlocked(uint64_t pml4) noexcept;

/// @brief Populate `edacBadRamSet` from `BootInfo` and `ramdisk.tar` before early `PMM` allocations.
/// @param bootInfo Validated boot descriptor passed by `BOOTX64.EFI`.
void collectEarlyBadRamFrames(const victorios::boot::BootInfo* bootInfo) noexcept;

/// @brief Seed the forward-secure audit epoch key from kernel entropy during boot.
void initKernelSecurityAudit() noexcept;

/// @brief Seal one kernel security event into the forward-secure audit chain.
/// @param kind Event category recorded into `/proc/security`.
/// @param subjectId Identifier of the denied or contained entity.
/// @return True when sealed and formatted cleanly.
bool recordKernelSecurityEvent(victorios::sys::AuditEventKind kind, uint32_t subjectId) noexcept;

/// @brief Handle `#MC` safely, resuming corrected errors or halting peers on fatal faults.
/// @return True when a corrected `#MC` was cleared and execution can resume.
bool handleMachineCheckException() noexcept;

} // namespace victorios::kernel
