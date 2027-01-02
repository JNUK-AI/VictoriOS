#include "KernelDeclarations.hpp"
#include "victorios/hal/PcieEcam.hpp"

/// @brief Platform `MCFG`/`ECAM` discovery, `MSI` allocation, `IRQ` revocation, and `EDAC` forwarding.
namespace victorios::kernel {

/// @brief Return singleton mutable platform device probe state.
/// @satisfies VICTORIOS-SMP-001-29
PlatformDeviceState& platformState() noexcept
{
    static PlatformDeviceState state {};
    return state;
}

/// @brief Read one 32-bit `PCI` config dword from a mapped `ECAM` bus base via `KernelPhysReader`.
/// @param busPhys Physical base address of the `1 MB` `ECAM` window for one bus.
/// @param dev `PCI` device number `[0..31]`.
/// @param fn `PCI` function number `[0..7]`.
/// @param off 4-byte aligned register offset.
/// @return Read 32-bit value, or `0xFFFFFFFF` when unreadable.
/// @satisfies VICTORIOS-SMP-001-29
static uint32_t readEcamDwordPhys(uint64_t busPhys, uint8_t dev, uint8_t fn, uint16_t off) noexcept
{
    const uint64_t addr = busPhys + (static_cast<uint64_t>(dev) << 15U) + (static_cast<uint64_t>(fn) << 12U)
        + static_cast<uint64_t>(off);
    const auto* ptr = static_cast<const volatile uint32_t*>(KernelPhysReader::readPtr(addr));
    return (ptr != nullptr) ? *ptr : 0xFFFFFFFFU;
}

/// @brief Probe bus `00` `IIO` `RAS` and uncore bus `0xFF` `PCU`/`IMC` devices using `ECAM` windows.
/// @param bus0Phys Physical base address of the bus `00` `1 MB` `ECAM` window, or zero.
/// @param uncorePhys Physical base address of the bus `0xFF` `1 MB` `ECAM` window, or zero.
/// @satisfies VICTORIOS-SMP-001-29
static void discoverRasTopology(uint64_t bus0Phys, uint64_t uncorePhys) noexcept
{
    PlatformDeviceState& ps = platformState();
    if (bus0Phys != 0ULL) {
        const uint32_t iioId = readEcamDwordPhys(bus0Phys, 0x05U, 0x02U, 0x00U);
        if (static_cast<uint16_t>(iioId & 0xFFFFU) != 0xFFFFU) {
            ps.info.iioRasPresent = 1U;
        }
    }
    if (uncorePhys == 0ULL) {
        return;
    }
    const uint32_t pcu0 = readEcamDwordPhys(uncorePhys, 0x1EU, 0x00U, 0x00U);
    const uint32_t pcu2 = readEcamDwordPhys(uncorePhys, 0x1EU, 0x02U, 0x00U);
    if ((static_cast<uint16_t>(pcu0 & 0xFFFFU) != 0xFFFFU) || (static_cast<uint16_t>(pcu2 & 0xFFFFU) != 0xFFFFU)) {
        ps.info.pcuPresent = 1U;
    }
    constexpr uint8_t kImcDevs[4] { 0x14U, 0x14U, 0x17U, 0x17U };
    constexpr uint8_t kImcFns[4] { 0x02U, 0x03U, 0x02U, 0x03U };
    uint8_t count = 0U;
    for (size_t i = 0U; i < 4U; ++i) {
        const uint32_t imcId = readEcamDwordPhys(uncorePhys, kImcDevs[i], kImcFns[i], 0x00U);
        if (static_cast<uint16_t>(imcId & 0xFFFFU) != 0xFFFFU) {
            ps.info.imcDevices[count]   = kImcDevs[i];
            ps.info.imcFunctions[count] = kImcFns[i];
            ++count;
        }
    }
    ps.info.imcChannelCount = count;
}

/// @brief Locate bus `00` and uncore bus `0xFF` `ECAM` physical bases in an `MCFG` table.
/// @param mcfgInfo Parsed `ACPI` `MCFG` segment descriptor table.
/// @param outBus0Phys Receives bus `00` `1 MB` `ECAM` physical base, or zero.
/// @param outUncorePhys Receives bus `0xFF` `1 MB` `ECAM` physical base, or zero.
/// @param outSegGroup Receives segment group number for bus `00`.
/// @satisfies VICTORIOS-SMP-001-29
static void findMcfgBusWindows(const victorios::hal::McfgInfo& mcfgInfo, uint64_t& outBus0Phys, uint64_t& outUncorePhys,
    uint16_t& outSegGroup) noexcept
{
    outBus0Phys   = 0ULL;
    outUncorePhys = 0ULL;
    outSegGroup   = 0U;
    for (size_t i = 0U; i < mcfgInfo.segmentCount; ++i) {
        const victorios::hal::McfgSegment& seg = mcfgInfo.segments[i];
        if (seg.startBus == 0U) {
            outBus0Phys = seg.baseAddress;
            outSegGroup = seg.segmentGroup;
            break;
        }
    }
    for (size_t i = 0U; i < mcfgInfo.segmentCount; ++i) {
        const victorios::hal::McfgSegment& seg = mcfgInfo.segments[i];
        if ((seg.endBus == 0xFFU) && ((outBus0Phys == 0ULL) || (seg.segmentGroup == outSegGroup))) {
            outUncorePhys = seg.baseAddress + (static_cast<uint64_t>(0xFFU - seg.startBus) << 20U);
            break;
        }
    }
}

/// @brief Probe `ACPI` `MCFG` `ECAM` windows and Xeon `IIO`/`IMC`/`PCU` `RAS` functions.
/// @satisfies VICTORIOS-SMP-001-29
void probePlatformMcfgAndRas(uint64_t rsdpPhys) noexcept
{
    victorios::hal::McfgInfo mcfgInfo {};
    if (!victorios::hal::AcpiMcfgParser<KernelPhysReader>::parse(rsdpPhys, mcfgInfo)) {
        return;
    }
    KernelState& st         = kernelState();
    PlatformDeviceState& ps = platformState();
    uint64_t bus0Phys       = 0ULL;
    uint64_t uncorePhys     = 0ULL;
    findMcfgBusWindows(mcfgInfo, bus0Phys, uncorePhys, ps.info.ecamSegmentGroup);
    if ((bus0Phys != 0ULL) && st.objectTable.registerFrame(bus0Phys, 0x100000ULL, ps.ecamFrames[0], true)) {
        ps.info.ecamBus0Present = 1U;
    }
    if ((uncorePhys != 0ULL) && st.objectTable.registerFrame(uncorePhys, 0x100000ULL, ps.ecamFrames[1], true)) {
        ps.info.ecamUncorePresent = 1U;
    }
    discoverRasTopology(
        ps.info.ecamBus0Present != 0U ? bus0Phys : 0ULL, ps.info.ecamUncorePresent != 0U ? uncorePhys : 0ULL);
    if (ps.info.ecamBus0Present != 0U) {
        g_console.writeString("[VICTORIOS] PCI ecam/ras: OK\n");
    }
}

/// @brief Attempt to allocate and program one `PCI` `MSI` route targeting `destLapic`.
/// @param loc Discovered `PCI` location.
/// @param irqBitIdx Bit index (`0..8`) matching `kDrvCapXhciIrq + irqBitIdx`.
/// @param destLapic Destination local `APIC` identifier.
/// @return True when an `MSI` route was assigned.
/// @satisfies VICTORIOS-SMP-001-30
static bool tryAssignMsiRoute(
    const victorios::hal::PciDeviceLocation& loc, uint8_t irqBitIdx, uint8_t destLapic) noexcept
{
    KernelState& st         = kernelState();
    PlatformDeviceState& ps = platformState();
    uint32_t msiIdx         = UINT32_MAX;
    for (uint32_t cand = 32U; cand < 63U; ++cand) {
        if ((st.msiAllocatedMask & (1ULL << cand)) == 0ULL) {
            msiIdx = cand;
            break;
        }
    }
    if (msiIdx >= 63U) {
        return false;
    }
    victorios::hal::MsiMessage msg {};
    const uint8_t vec = static_cast<uint8_t>(victorios::arch::x86_64::kVectorIrqBase + msiIdx);
    const victorios::hal::PciBdf bdf { 0U, loc.bus, loc.device, loc.function };
    if (!victorios::hal::PcieMsiEncoder::encodeLapicMsi(destLapic, vec, false, false, msg)
        || !victorios::hal::PcieMsiEncoder::programPciMsi<victorios::hal::X86PortIo>(bdf, msg)) {
        return false;
    }
    st.msiAllocatedMask |= (1ULL << msiIdx);
    ps.irqGsis[irqBitIdx] = msiIdx;
    ps.info.msiActiveMask |= (1U << static_cast<uint32_t>(irqBitIdx));
    ps.info.irqSlotMask |= (1U << static_cast<uint32_t>(irqBitIdx));
    return true;
}

/// @brief Allocate a standard `PCI` `MSI` route or `IOAPIC` `GSI` for one platform device.
/// @satisfies VICTORIOS-SMP-001-30
void configurePlatformDeviceIrq(const victorios::hal::PciDeviceLocation& loc, uint8_t irqBitIdx) noexcept
{
    if (irqBitIdx >= 9U) {
        return;
    }
    KernelState& st         = kernelState();
    PlatformDeviceState& ps = platformState();
    ps.irqGsis[irqBitIdx]   = UINT32_MAX;

    const uint8_t rawLapicId = static_cast<uint8_t>(st.lapic.readId());
    const uint8_t destLapic  = (rawLapicId != 0U) ? rawLapicId : st.cpuLapicIds[0];
    if (tryAssignMsiRoute(loc, irqBitIdx, destLapic) || !st.ioApicReady) {
        return;
    }
    const uint32_t gsi = static_cast<uint32_t>(loc.irqLine);
    if ((gsi == 0U) || (gsi >= victorios::arch::x86_64::kMaxIoApicIrqs) || !st.ioApic.ownsGsi(gsi)) {
        return;
    }
    const uint8_t vec = static_cast<uint8_t>(victorios::arch::x86_64::kVectorIrqBase + gsi);
    victorios::smp::ScopedLockGuard ioGuard(st.ioApicLock);
    const victorios::hal::IoApicRouteConfig routeCfg { vec, destLapic, true, true, true };
    if (st.ioApic.routeGsi(gsi, routeCfg)) {
        ps.irqGsis[irqBitIdx] = gsi;
        ps.info.irqSlotMask |= (1U << static_cast<uint32_t>(irqBitIdx));
    }
}

/// @brief Insert platform `Irq` capability slots (`33..41`) into `drv.elf`.
/// @satisfies VICTORIOS-SMP-001-30
bool insertPlatformIrqCaps(victorios::ipc::CNode& cnode) noexcept
{
    const PlatformDeviceState& ps = platformState();
    constexpr uint32_t kRw        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    for (uint32_t i = 0U; i < 9U; ++i) {
        const uint32_t gsi = ps.irqGsis[i];
        if (gsi < victorios::arch::x86_64::kMaxIoApicIrqs) {
            const victorios::ipc::Capability irqCap { victorios::ipc::CapabilityKind::Irq,
                victorios::ipc::CapabilityRights { kRw }, victorios::ipc::encodeIrqGsi(gsi), 0ULL };
            if (!cnode.insert(victorios::ipc::kDrvCapXhciIrq + i, irqCap)) {
                return false;
            }
        }
    }
    return true;
}

/// @brief Revoke optional platform capabilities (`9..15` and `17..41`) from `drv.elf`.
/// @satisfies VICTORIOS-REDUND-004-12
bool revokeDrvPlatformCaps(victorios::ipc::CNode& cnode) noexcept
{
    for (uint32_t slot = victorios::ipc::kDrvCapI801Io; slot <= victorios::ipc::kDrvCapHdaDma; ++slot) {
        if ((cnode.lookup(slot) != nullptr) && !cnode.revoke(slot)) {
            return false;
        }
    }
    for (uint32_t slot = victorios::ipc::kDrvCapPlatformInfo; slot <= (victorios::ipc::kDrvCapGk107glIrqBase + 3U);
        ++slot) {
        if ((cnode.lookup(slot) != nullptr) && !cnode.revoke(slot)) {
            return false;
        }
    }
    return true;
}

/// @brief Atomic guard ensuring one CPU logs and broadcasts halt during fatal `#MC`.
/// @satisfies VICTORIOS-SMP-001-29
// misra-cpp23-exempt: MISRA-M23-015 (constexpr-cpp23) - atomic cross-CPU panic serialisation guard
static uint32_t g_mceFatalClaimed = 0U;

/// @brief Broadcast `kVectorIpiHalt` to every online peer CPU during a fatal `#MC`.
/// @param st Active global kernel state.
/// @satisfies VICTORIOS-SMP-001-30
static void haltPeerCpusForMce(const KernelState& st) noexcept
{
    const uint32_t selfCpu = currentCpuId();
    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if ((cpu != selfCpu) && (__atomic_load_n(&st.cpuOnline[cpu], __ATOMIC_ACQUIRE) != 0U)) {
            st.lapic.sendFixedIpi(st.cpuLapicIds[cpu], victorios::arch::x86_64::kVectorIpiHalt);
        }
    }
}

/// @brief Print decoded primary `#MC` fault metadata.
/// @param summary Completed `MCA` bank scan summary.
/// @satisfies VICTORIOS-SMP-001-30
static void printMcaSummary(const victorios::arch::x86_64::McaScanSummary& summary) noexcept
{
    g_console.writeString("[VICTORIOS] #MC bank=");
    g_console.writeHex(summary.firstFault.bank);
    g_console.writeString(" cat=");
    g_console.writeHex(static_cast<uint64_t>(summary.firstFault.category));
    g_console.writeString(" cod=");
    g_console.writeHex(summary.firstFault.mcaCode);
    g_console.writeString(" uc=");
    g_console.writeHex(summary.firstFault.uncorrected ? 1ULL : 0ULL);
    g_console.writeString(" addr=");
    g_console.writeHex(summary.firstFault.address);
    g_console.writeString("\n");
}

/// @brief Yield briefly on broadcast `#MC` peers lacking a primary error code so the faulting CPU logs first.
/// @param summary Completed `MCA` bank scan summary for the current CPU.
/// @param hasBanks True when at least one valid `MCA` bank was found.
/// @satisfies VICTORIOS-SMP-001-30
static void yieldBroadcastMcePeer(const victorios::arch::x86_64::McaScanSummary& summary, bool hasBanks) noexcept
{
    const bool hasPrimary = hasBanks && ((summary.firstFault.mcaCode != 0U) || (summary.firstFault.modelCode != 0U));
    if (hasPrimary) {
        return;
    }
    for (uint32_t spin = 0U; spin < 65536U; ++spin) {
        if (__atomic_load_n(&g_mceFatalClaimed, __ATOMIC_ACQUIRE) != 0U) {
            haltForever();
        }
        asm volatile("pause");
    }
}

/// @brief Handle `#MC` safely, resuming corrected errors or halting peers on fatal faults.
/// @return True when a corrected `#MC` was cleared and execution can resume.
/// @satisfies VICTORIOS-SMP-001-30
bool handleMachineCheckException() noexcept
{
    const KernelState& st = kernelState();
    victorios::arch::x86_64::McaScanSummary summary {};
    const bool hasBanks
        = st.hasMca && victorios::arch::x86_64::scanMcaBanks<victorios::arch::x86_64::X86McaMsr>(summary);
    if (hasBanks && !summary.uncorrectedFound && !summary.firstFault.processorContextCorrupt
        && summary.restartIpValid) {
        victorios::arch::x86_64::clearCorrectedMcaBanks<victorios::arch::x86_64::X86McaMsr>(summary.bankCount);
        return true;
    }
    yieldBroadcastMcePeer(summary, hasBanks);
    if (__atomic_exchange_n(&g_mceFatalClaimed, 1U, __ATOMIC_ACQ_REL) != 0U) {
        haltForever();
    }
    haltPeerCpusForMce(st);
    if (hasBanks) {
        printMcaSummary(summary);
    }
    return false;
}

} // namespace victorios::kernel
