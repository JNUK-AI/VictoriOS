#include "KernelDeclarations.hpp"

/// @brief Platform PCI probing, VT-d isolation, and capability minting for `drv.elf`.
namespace victorios::kernel {

/// @brief Registered capability frame handles and metadata for optional platform devices.
/// @satisfies VICTORIOS-SMP-001-26
struct PlatformDeviceState {
    /// @brief Frame IDs `[xhciMmio, xhciDma, ehciMmio, ehciDma, hdaMmio, hdaDma, info]`.
    uint64_t frames[7] {};
    /// @brief Read-only metadata snapshot shared with `drv.elf`.
    victorios::ipc::PlatformDeviceInfo info {};
};

/// @brief Return singleton mutable platform device probe state.
/// @return Mutable reference to `PlatformDeviceState`.
/// @satisfies VICTORIOS-SMP-001-26
static PlatformDeviceState& platformState() noexcept
{
    static PlatformDeviceState state {};
    return state;
}

/// @brief Probe Intel `C610`/`ICH9` `SMBus` (`00:1f.3`) and enable `I/O` decoding safely.
/// @satisfies VICTORIOS-SMP-001-26
static void probeI801Smbus() noexcept
{
    using Pci = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    victorios::hal::PciDeviceLocation loc {};
    constexpr uint16_t kIds[2] { 0x8D22U, 0x2930U };
    bool found = false;
    for (uint16_t devId : kIds) {
        if (Pci::findDeviceAllBuses(0x8086U, devId, loc)) {
            found = true;
            break;
        }
    }
    if (!found) {
        return;
    }
    const uint32_t rawBar4 = Pci::readConfig32(loc.bus, loc.device, loc.function, 0x20U);
    if ((rawBar4 & 0x01U) == 0U) {
        return;
    }
    const uint16_t ioBase = static_cast<uint16_t>(rawBar4 & 0xFFE0U);
    if (ioBase == 0U) {
        return;
    }
    const uint32_t cmd = Pci::readConfig32(loc.bus, loc.device, loc.function, victorios::hal::kPciRegCommandStatus);
    Pci::writeConfig32(loc.bus, loc.device, loc.function, victorios::hal::kPciRegCommandStatus,
        (cmd & 0x0000FFFFU) | static_cast<uint32_t>(1U << 0U));
    const uint32_t hostcDword = Pci::readConfig32(loc.bus, loc.device, loc.function, 0x40U);
    const uint32_t hostcByte  = hostcDword & 0xFFU;
    const uint8_t cleanHostc  = static_cast<uint8_t>((hostcByte & ~0x06U) | 0x01U);
    Pci::writeConfig32(
        loc.bus, loc.device, loc.function, 0x40U, (hostcDword & 0xFFFFFF00U) | static_cast<uint32_t>(cleanHostc));
    PlatformDeviceState& ps      = platformState();
    ps.info.i801IoBase           = ioBase;
    ps.info.i801SpdWriteDisabled = static_cast<uint8_t>(((cleanHostc & 0x10U) != 0U) ? 1U : 0U);
    ps.info.presentMask          = static_cast<uint8_t>(ps.info.presentMask | 0x01U);
    g_console.writeString("[VICTORIOS] PCI i801_smbus: OK\n");
}

/// @brief Allocate `DMA`, attach a VT-d domain, register frames, and enable bus mastering.
/// @param pageBackend Active physical page backend.
/// @param vtdTables Active Intel VT-d domain table.
/// @param vtdReady In/out flag tracking VT-d table validity.
/// @param loc Discovered `PCI` location.
/// @param cfg Packed parameters `{domainId, mmioBytes, dmaPages, frameSlot}`.
/// @return True when frames registered cleanly.
/// @satisfies VICTORIOS-SMP-001-26
static bool attachPlatformMmio(KernelPageBackend& pageBackend,
    victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables, bool& vtdReady,
    const victorios::hal::PciDeviceLocation& loc, const uint64_t (&cfg)[4]) noexcept
{
    const uint16_t domainId = static_cast<uint16_t>(cfg[0]);
    const uint64_t mmioSize = cfg[1];
    const size_t dmaPages   = static_cast<size_t>(cfg[2]);
    const size_t slot       = static_cast<size_t>(cfg[3]);
    const uint64_t barPhys  = loc.bar0 & ~0xFFFULL;
    const uint64_t dmaPhys  = pageBackend.allocator->allocateContiguousFrames(dmaPages);
    if ((barPhys == 0ULL) || (dmaPhys == 0ULL)) {
        if (dmaPhys != 0ULL) {
            freeContiguousDmaFrames(pageBackend, dmaPhys, dmaPages);
        }
        return false;
    }
    const uint64_t dmaBytes = static_cast<uint64_t>(dmaPages) * victorios::mm::kPageSize4K;
    memset(pageBackend.physToVirt(dmaPhys), 0, dmaBytes);
    if (vtdReady) {
        uint64_t slpt = 0ULL;
        if (!vtdTables.createDomain(domainId, slpt) || !vtdTables.mapDmaRange(slpt, dmaPhys, dmaPhys, dmaPages, true)
            || !vtdTables.attachDevice(loc.bus, loc.device, loc.function, domainId, slpt)) {
            vtdReady = false;
            freeContiguousDmaFrames(pageBackend, dmaPhys, dmaPages);
            return false;
        }
    }
    KernelState& st         = kernelState();
    PlatformDeviceState& ps = platformState();
    if (!st.objectTable.registerFrame(barPhys, mmioSize, ps.frames[slot], true)
        || !st.objectTable.registerFrame(dmaPhys, dmaBytes, ps.frames[slot + 1U], false)) {
        ps.frames[slot]      = 0ULL;
        ps.frames[slot + 1U] = 0ULL;
        freeContiguousDmaFrames(pageBackend, dmaPhys, dmaPages);
        return false;
    }
    victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::enableBusMasterAndMemory(
        loc.bus, loc.device, loc.function);
    return true;
}

/// @brief Probe `xHCI` and `EHCI` controllers and attach them to dedicated VT-d domains.
/// @param pageBackend Active physical page backend.
/// @param vtdTables Active Intel VT-d domain table.
/// @param vtdReady In/out flag tracking VT-d table validity.
/// @satisfies VICTORIOS-SMP-001-26
static void probeUsbAndAudioDevices(KernelPageBackend& pageBackend,
    victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables, bool& vtdReady) noexcept
{
    using Pci               = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    PlatformDeviceState& ps = platformState();
    victorios::hal::PciDeviceLocation loc {};
    if (Pci::findDeviceByClassAllBuses(0x0CU, 0x03U, 0x30U, loc) && (loc.bar0 != 0ULL)) {
        const uint64_t cfg[4] { 3ULL, 0x4000ULL, 18ULL, 0ULL };
        if (attachPlatformMmio(pageBackend, vtdTables, vtdReady, loc, cfg)) {
            ps.info.xhciDmaBytes = static_cast<uint32_t>(18U * victorios::mm::kPageSize4K);
            ps.info.presentMask  = static_cast<uint8_t>(ps.info.presentMask | 0x02U);
            g_console.writeString("[VICTORIOS] PCI xhci: OK\n");
        }
    }
    loc = victorios::hal::PciDeviceLocation {};
    if (Pci::findDeviceByClassAllBuses(0x0CU, 0x03U, 0x20U, loc) && (loc.bar0 != 0ULL)) {
        const uint64_t cfg[4] { 4ULL, 0x1000ULL, 3ULL, 2ULL };
        if (attachPlatformMmio(pageBackend, vtdTables, vtdReady, loc, cfg)) {
            ps.info.ehciBarOffset = static_cast<uint32_t>(loc.bar0 & 0xFFFULL);
            ps.info.presentMask   = static_cast<uint8_t>(ps.info.presentMask | 0x04U);
            g_console.writeString("[VICTORIOS] PCI ehci: OK\n");
        }
    }
    loc                 = victorios::hal::PciDeviceLocation {};
    const bool foundHda = Pci::findDeviceByClassAllBuses(0x04U, 0x03U, 0x00U, loc)
        || Pci::findDeviceByClassAllBuses(0x04U, 0x03U, 0x80U, loc);
    if (foundHda && (loc.bar0 != 0ULL)) {
        const uint64_t cfg[4] { 5ULL, 0x4000ULL, 4ULL, 4ULL };
        if (attachPlatformMmio(pageBackend, vtdTables, vtdReady, loc, cfg)) {
            ps.info.presentMask = static_cast<uint8_t>(ps.info.presentMask | 0x08U);
            g_console.writeString("[VICTORIOS] PCI hda: OK\n");
        }
    }
}

/// @brief Probe `SMBus`, `xHCI`, `EHCI`, and `HDA` controllers and share metadata with `drv.elf`.
/// @satisfies VICTORIOS-SMP-001-26
void probePlatformDevices(KernelPageBackend& pageBackend, victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables,
    bool requireVtd, bool& vtdReady) noexcept
{
    PlatformDeviceState& ps = platformState();
    probeI801Smbus();
    if (!(requireVtd && !vtdReady)) {
        probeUsbAndAudioDevices(pageBackend, vtdTables, vtdReady);
    }
    if (ps.info.presentMask == 0U) {
        return;
    }
    const uint64_t infoPhys = pageBackend.allocateZeroedFrame();
    if (infoPhys == 0ULL) {
        return;
    }
    *static_cast<victorios::ipc::PlatformDeviceInfo*>(pageBackend.physToVirt(infoPhys)) = ps.info;
    if (!kernelState().objectTable.registerFrame(infoPhys, victorios::mm::kPageSize4K, ps.frames[6], false)) {
        ps.frames[6] = 0ULL;
        (void)pageBackend.freeFrame(infoPhys);
    }
}

/// @brief Mint optional `SMBus`, `xHCI`, `EHCI`, and `HDA` capabilities into `drv.elf`.
/// @satisfies VICTORIOS-SMP-001-26
bool populateDrvPlatformCaps(victorios::ipc::CNode& cnode) noexcept
{
    const PlatformDeviceState& ps                 = platformState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr uint32_t kRd                        = victorios::ipc::kRightRead;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    if (ps.info.i801IoBase != 0U) {
        const victorios::ipc::Capability ioCap { victorios::ipc::CapabilityKind::IoPort,
            victorios::ipc::CapabilityRights { kRw }, victorios::ipc::encodeIoPortRange(ps.info.i801IoBase, 32U),
            0ULL };
        if (!cnode.insert(9U, ioCap)) {
            return false;
        }
    }
    const uint32_t slots[6] { 10U, 11U, 12U, 13U, 14U, 15U };
    for (size_t i = 0U; i < 6U; ++i) {
        if (ps.frames[i] != 0ULL) {
            const victorios::ipc::Capability cap { kMem, victorios::ipc::CapabilityRights { kRw }, ps.frames[i], 0ULL };
            if (!cnode.insert(slots[i], cap)) {
                return false;
            }
        }
    }
    if (ps.frames[6] != 0ULL) {
        const victorios::ipc::Capability infoCap { kMem, victorios::ipc::CapabilityRights { kRd }, ps.frames[6], 0ULL };
        return cnode.insert(17U, infoCap);
    }
    return true;
}

} // namespace victorios::kernel
