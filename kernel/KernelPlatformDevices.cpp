#include "KernelDeclarations.hpp"

/// @brief Platform PCI probing, VT-d isolation, and capability minting for `drv.elf`.
namespace victorios::kernel {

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
    recordPendingBusMaster(loc.bus, loc.device, loc.function);
    return true;
}

/// @brief Attach one `EHCI` controller to its VT-d domain and register its frame pair.
/// @param pageBackend Active physical page backend.
/// @param vtdTables Active Intel VT-d domain table.
/// @param vtdReady In/out flag tracking VT-d table validity.
/// @param loc Discovered `EHCI` `PCI` location.
/// @param idx Zero-based `EHCI` controller index (`0` or `1`).
/// @return True when attached and registered cleanly.
/// @satisfies VICTORIOS-SMP-001-31
static bool attachEhciController(KernelPageBackend& pageBackend,
    victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables, bool& vtdReady,
    const victorios::hal::PciDeviceLocation& loc, size_t idx) noexcept
{
    if (idx == 0U) {
        const uint64_t cfg[4] { 4ULL, 0x1000ULL, 3ULL, 2ULL };
        if (!attachPlatformMmio(pageBackend, vtdTables, vtdReady, loc, cfg)) {
            return false;
        }
        platformState().info.ehciBarOffset = static_cast<uint32_t>(loc.bar0 & 0xFFFULL);
        platformState().info.presentMask   = static_cast<uint8_t>(platformState().info.presentMask | 0x04U);
        configurePlatformDeviceIrq(loc, 1U);
        return true;
    }
    const uint64_t barPhys = loc.bar0 & ~0xFFFULL;
    const uint64_t dmaPhys = pageBackend.allocator->allocateContiguousFrames(3U);
    if ((barPhys == 0ULL) || (dmaPhys == 0ULL)) {
        if (dmaPhys != 0ULL) {
            freeContiguousDmaFrames(pageBackend, dmaPhys, 3U);
        }
        return false;
    }
    const uint64_t dmaBytes = 3ULL * victorios::mm::kPageSize4K;
    memset(pageBackend.physToVirt(dmaPhys), 0, dmaBytes);
    if (vtdReady) {
        uint64_t slpt = 0ULL;
        if (!vtdTables.createDomain(11U, slpt) || !vtdTables.mapDmaRange(slpt, dmaPhys, dmaPhys, 3U, true)
            || !vtdTables.attachDevice(loc.bus, loc.device, loc.function, 11U, slpt)) {
            vtdReady = false;
            freeContiguousDmaFrames(pageBackend, dmaPhys, 3U);
            return false;
        }
    }
    KernelState& st         = kernelState();
    PlatformDeviceState& ps = platformState();
    if (!st.objectTable.registerFrame(barPhys, 0x1000ULL, ps.ehci1Frames[0], true)
        || !st.objectTable.registerFrame(dmaPhys, dmaBytes, ps.ehci1Frames[1], false)) {
        ps.ehci1Frames[0] = 0ULL;
        ps.ehci1Frames[1] = 0ULL;
        freeContiguousDmaFrames(pageBackend, dmaPhys, 3U);
        return false;
    }
    recordPendingBusMaster(loc.bus, loc.device, loc.function);
    ps.info.ehci1BarOffset = static_cast<uint16_t>(loc.bar0 & 0xFFFULL);
    ps.info.presentMask    = static_cast<uint8_t>(ps.info.presentMask | 0x40U);
    configurePlatformDeviceIrq(loc, 2U);
    return true;
}

/// @brief Discover up to `maxCount` `EHCI` controllers across reachable `PCI` buses.
/// @param outLocs Destination array of discovered locations.
/// @param maxCount Capacity of `outLocs`.
/// @return Number of matching controllers written.
/// @satisfies VICTORIOS-SMP-001-31
static size_t findEhciControllers(victorios::hal::PciDeviceLocation* outLocs, size_t maxCount) noexcept
{
    using Pci = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    uint8_t buses[256] {};
    const size_t busCount = Pci::discoverReachableBuses(buses, 256U);
    size_t found          = 0U;
    for (size_t b = 0U; (b < busCount) && (found < maxCount); ++b) {
        for (uint8_t dev = 0U; (dev < 32U) && (found < maxCount); ++dev) {
            const uint32_t id0 = Pci::readConfig32(buses[b], dev, 0U, victorios::hal::kPciRegVendorDevice);
            if (static_cast<uint16_t>(id0 & 0xFFFFU) == 0xFFFFU)
                continue;
            const uint32_t hdr  = Pci::readConfig32(buses[b], dev, 0U, victorios::hal::kPciRegHeaderType);
            const uint8_t maxFn = static_cast<uint8_t>((((hdr >> 16U) & 0x80U) != 0U) ? 8U : 1U);
            for (uint8_t fn = 0U; (fn < maxFn) && (found < maxCount); ++fn) {
                const uint32_t ids = Pci::readConfig32(buses[b], dev, fn, victorios::hal::kPciRegVendorDevice);
                const uint32_t cls = Pci::readConfig32(buses[b], dev, fn, victorios::hal::kPciRegClassRev);
                if ((static_cast<uint16_t>(ids & 0xFFFFU) == 0xFFFFU) || ((cls >> 8U) != 0x000C0320U))
                    continue;
                const uint32_t irq = Pci::readConfig32(buses[b], dev, fn, victorios::hal::kPciRegInterrupt);
                outLocs[found++]   = victorios::hal::PciDeviceLocation {
                    .bus      = buses[b],
                    .device   = dev,
                    .function = fn,
                    .irqLine  = static_cast<uint8_t>(irq & 0xFFU),
                    .irqPin   = static_cast<uint8_t>((irq >> 8U) & 0xFFU),
                    .vendorId = static_cast<uint16_t>(ids & 0xFFFFU),
                    .deviceId = static_cast<uint16_t>(ids >> 16U),
                    .bar0     = static_cast<uint64_t>(Pci::readConfig32(buses[b], dev, fn, victorios::hal::kPciRegBar0))
                        & 0xFFFFFFF0ULL,
                    .bar5 = 0ULL,
                };
            }
        }
    }
    return found;
}

/// @brief Probe `xHCI`, dual `EHCI`, and `HDA` controllers and attach them to VT-d domains.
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
        const uint64_t cfg[4] { 3ULL, 0x10000ULL, 34ULL, 0ULL };
        if (attachPlatformMmio(pageBackend, vtdTables, vtdReady, loc, cfg)) {
            ps.info.xhciDmaBytes = static_cast<uint32_t>(34U * victorios::mm::kPageSize4K);
            ps.info.presentMask  = static_cast<uint8_t>(ps.info.presentMask | 0x02U);
            configurePlatformDeviceIrq(loc, 0U);
            g_console.writeString("[VICTORIOS] PCI xhci: OK\n");
        }
    }
    victorios::hal::PciDeviceLocation ehciLocs[2] {};
    const size_t ehciFound = findEhciControllers(ehciLocs, 2U);
    uint8_t ehciAttached   = 0U;
    for (size_t i = 0U; i < ehciFound; ++i) {
        if ((ehciLocs[i].bar0 != 0ULL)
            && attachEhciController(pageBackend, vtdTables, vtdReady, ehciLocs[i], ehciAttached)) {
            ++ehciAttached;
        }
    }
    if (ehciAttached > 0U) {
        ps.info.ehciCount = ehciAttached;
        g_console.writeString("[VICTORIOS] PCI ehci: OK\n");
    }
    loc                 = victorios::hal::PciDeviceLocation {};
    const bool foundHda = Pci::findDeviceByClassAllBuses(0x04U, 0x03U, 0x00U, loc)
        || Pci::findDeviceByClassAllBuses(0x04U, 0x03U, 0x80U, loc);
    if (foundHda && (loc.bar0 != 0ULL)) {
        const uint64_t cfg[4] { 5ULL, 0x4000ULL, 4ULL, 4ULL };
        if (attachPlatformMmio(pageBackend, vtdTables, vtdReady, loc, cfg)) {
            ps.info.presentMask = static_cast<uint8_t>(ps.info.presentMask | 0x08U);
            configurePlatformDeviceIrq(loc, 3U);
            g_console.writeString("[VICTORIOS] PCI hda: OK\n");
        }
    }
}

/// @brief Decode one 64-bit prefetchable `PCI` `BAR` pair with power-of-two alignment.
/// @param loc Discovered `PCI` device coordinates.
/// @param barLowReg Configuration offset of the low `BAR` dword.
/// @param minAlign Required power-of-two alignment in bytes.
/// @return Decoded physical base address, or zero when invalid.
/// @satisfies VICTORIOS-SMP-001-27
static uint64_t readAlignedBar64(
    const victorios::hal::PciDeviceLocation& loc, uint8_t barLowReg, uint64_t minAlign) noexcept
{
    using Pci             = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    const uint32_t barLow = Pci::readConfig32(loc.bus, loc.device, loc.function, barLowReg);
    if ((barLow & 0x01U) != 0U)
        return 0ULL;
    const uint64_t lo  = static_cast<uint64_t>(barLow & 0xFFFFFFF0U);
    const bool is64Bit = (barLow & 0x06U) == 0x04U;
    const uint32_t hi
        = is64Bit ? Pci::readConfig32(loc.bus, loc.device, loc.function, static_cast<uint8_t>(barLowReg + 4U)) : 0U;
    const uint64_t out = lo | (static_cast<uint64_t>(hi) << 32U);
    if ((out == 0ULL) || ((out & (minAlign - 1ULL)) != 0ULL))
        return 0ULL;
    return out;
}

/// @brief Store discovered `GK107GL` slot metadata into `PlatformDeviceInfo`.
/// @param loc Discovered `PCI` coordinates.
/// @param idx Zero-based board `GPU` index `[0..3]`.
/// @param bar1 Decoded 64-bit physical `BAR1` base address.
/// @param bar3 Decoded 64-bit physical `BAR3` base address.
/// @satisfies VICTORIOS-SMP-001-27
static void recordGk107glSlot(
    const victorios::hal::PciDeviceLocation& loc, size_t idx, uint64_t bar1, uint64_t bar3) noexcept
{
    using Pci                         = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    const uint32_t subsys             = Pci::readConfig32(loc.bus, loc.device, loc.function, 0x2CU);
    platformState().info.gk107gl[idx] = victorios::ipc::Gk107glPlatformSlot {
        .bus            = loc.bus,
        .device         = loc.device,
        .function       = loc.function,
        .irqLine        = loc.irqLine,
        .deviceId       = loc.deviceId,
        .subsysDeviceId = static_cast<uint16_t>(subsys >> 16U),
        .bar1VramPhys   = bar1,
        .bar3InstPhys   = bar3,
    };
}

/// @brief Validate display class code and aligned `BAR0`, `BAR1`, and `BAR3` bases.
/// @param loc Discovered `PCI` coordinates.
/// @param bar0 Decoded 32-bit `BAR0` `MMIO` base address.
/// @param bar1 Decoded 64-bit `BAR1` `VRAM` base address.
/// @param bar3 Decoded 64-bit `BAR3` instance base address.
/// @return True when class and all three `BAR` apertures satisfy `GK107GL` requirements.
/// @satisfies VICTORIOS-SMP-001-27
static bool isValidGk107glBars(
    const victorios::hal::PciDeviceLocation& loc, uint64_t bar0, uint64_t bar1, uint64_t bar3) noexcept
{
    using Pci               = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    const uint32_t classRev = Pci::readConfig32(loc.bus, loc.device, loc.function, victorios::hal::kPciRegClassRev);
    return (((classRev >> 24U) & 0xFFU) == 0x03U) && (bar0 != 0ULL) && ((bar0 & 0xFFFFFFULL) == 0ULL) && (bar1 != 0ULL)
        && (bar3 != 0ULL);
}

/// @brief Attach one discovered `GK107GL` `GPU` to its own VT-d domain and register frames.
/// @param pageBackend Active physical page backend.
/// @param vtdTables Active Intel VT-d domain table.
/// @param vtdReady In/out flag tracking VT-d table validity.
/// @param loc Discovered `PCI` coordinates.
/// @param idx Zero-based board `GPU` index `[0..3]`.
/// @return True when frames registered cleanly.
/// @satisfies VICTORIOS-SMP-001-27
static bool attachGk107glGpu(KernelPageBackend& pageBackend,
    victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables, bool& vtdReady,
    const victorios::hal::PciDeviceLocation& loc, size_t idx) noexcept
{
    const uint64_t bar0 = loc.bar0 & ~0xFFFULL;
    const uint64_t bar1 = readAlignedBar64(loc, 0x14U, 0x08000000ULL);
    const uint64_t bar3 = readAlignedBar64(loc, 0x1CU, 0x02000000ULL);
    if (!isValidGk107glBars(loc, bar0, bar1, bar3))
        return false;
    constexpr size_t kDmaPages = 16U;
    const uint64_t dmaPhys     = pageBackend.allocator->allocateContiguousFrames(kDmaPages);
    if (dmaPhys == 0ULL)
        return false;
    const uint64_t dmaBytes = static_cast<uint64_t>(kDmaPages) * victorios::mm::kPageSize4K;
    memset(pageBackend.physToVirt(dmaPhys), 0, dmaBytes);
    if (vtdReady) {
        const uint16_t domId = static_cast<uint16_t>(6U + idx);
        uint64_t slpt        = 0ULL;
        if (!vtdTables.createDomain(domId, slpt) || !vtdTables.mapDmaRange(slpt, dmaPhys, dmaPhys, kDmaPages, true)
            || !vtdTables.attachDevice(loc.bus, loc.device, loc.function, domId, slpt)) {
            vtdReady = false;
            freeContiguousDmaFrames(pageBackend, dmaPhys, kDmaPages);
            return false;
        }
    }
    KernelState& st         = kernelState();
    PlatformDeviceState& ps = platformState();
    const size_t base       = idx * 2U;
    if (!st.objectTable.registerFrame(bar0, 0x01000000ULL, ps.gpuFrames[base], true)
        || !st.objectTable.registerFrame(dmaPhys, dmaBytes, ps.gpuFrames[base + 1U], false)) {
        ps.gpuFrames[base]      = 0ULL;
        ps.gpuFrames[base + 1U] = 0ULL;
        freeContiguousDmaFrames(pageBackend, dmaPhys, kDmaPages);
        return false;
    }
    recordPendingBusMaster(loc.bus, loc.device, loc.function);
    recordGk107glSlot(loc, idx, bar1, bar3);
    configurePlatformDeviceIrq(loc, static_cast<uint8_t>(5U + idx));
    return true;
}

/// @brief Probe up to four `NVIDIA` `GK107GL` GPUs across reachable `PCI` buses.
/// @param pageBackend Active physical page backend.
/// @param vtdTables Active Intel VT-d domain table.
/// @param vtdReady In/out flag tracking VT-d table validity.
/// @satisfies VICTORIOS-SMP-001-27
static void probeGk107glGpus(KernelPageBackend& pageBackend,
    victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables, bool& vtdReady) noexcept
{
    using Pci = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    constexpr uint16_t kIds[3U] { 0x0FF2U, 0x0FFAU, 0x0FFEU };
    PlatformDeviceState& ps = platformState();
    size_t attached         = 0U;
    for (size_t k = 0U; (k < 3U) && (attached < 4U); ++k) {
        victorios::hal::PciDeviceLocation locs[4U] {};
        const size_t found = Pci::findDevicesAllBuses(0x10DEU, kIds[k], locs, 4U - attached);
        for (size_t i = 0U; (i < found) && (attached < 4U); ++i) {
            if (attachGk107glGpu(pageBackend, vtdTables, vtdReady, locs[i], attached))
                ++attached;
        }
    }
    if (attached > 0U) {
        ps.info.gk107glCount = static_cast<uint8_t>(attached);
        ps.info.presentMask  = static_cast<uint8_t>(ps.info.presentMask | 0x10U);
        g_console.writeString("[VICTORIOS] PCI gk107gl: OK\n");
    }
}

/// @brief Validate display class code and aligned `BAR0`, `BAR2`, and `BAR5` bases for Ellesmere.
/// @param loc Discovered `PCI` coordinates.
/// @param bar0 Decoded 64-bit `BAR0` `VRAM` base address.
/// @param bar2 Decoded 64-bit `BAR2` doorbell base address.
/// @param bar5Raw Raw 32-bit `BAR5` configuration dword.
/// @return True when class and all three `BAR` apertures satisfy Ellesmere requirements.
/// @satisfies VICTORIOS-SMP-001-28
static bool isValidEllesmereBars(
    const victorios::hal::PciDeviceLocation& loc, uint64_t bar0, uint64_t bar2, uint32_t bar5Raw) noexcept
{
    using Pci               = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    const uint32_t classRev = Pci::readConfig32(loc.bus, loc.device, loc.function, victorios::hal::kPciRegClassRev);
    const uint64_t bar5     = static_cast<uint64_t>(bar5Raw & 0xFFFC0000U);
    return (((classRev >> 24U) & 0xFFU) == 0x03U) && (bar0 != 0ULL) && (bar2 != 0ULL) && ((bar5Raw & 0x01U) == 0U)
        && (bar5 != 0ULL);
}

/// @brief Store discovered `AMD` Ellesmere slot metadata into `PlatformDeviceInfo`.
/// @param loc Discovered `PCI` coordinates.
/// @param bar0 Decoded 64-bit `BAR0` `VRAM` base address.
/// @param bar2 Decoded 64-bit `BAR2` doorbell base address.
/// @satisfies VICTORIOS-SMP-001-28
static void recordEllesmereSlot(const victorios::hal::PciDeviceLocation& loc, uint64_t bar0, uint64_t bar2) noexcept
{
    using Pci                      = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    const uint32_t subsys          = Pci::readConfig32(loc.bus, loc.device, loc.function, 0x2CU);
    platformState().info.ellesmere = victorios::ipc::EllesmerePlatformSlot {
        .bus              = loc.bus,
        .device           = loc.device,
        .function         = loc.function,
        .irqLine          = loc.irqLine,
        .deviceId         = loc.deviceId,
        .subsysDeviceId   = static_cast<uint16_t>(subsys >> 16U),
        .bar0VramPhys     = bar0,
        .bar2DoorbellPhys = bar2,
    };
}

/// @brief Attach one discovered `AMD` Ellesmere `GPU` to VT-d domain `10` and register frames.
/// @param pageBackend Active physical page backend.
/// @param vtdTables Active Intel VT-d domain table.
/// @param vtdReady In/out flag tracking VT-d table validity.
/// @param loc Discovered `PCI` coordinates.
/// @return True when frames registered cleanly.
/// @satisfies VICTORIOS-SMP-001-28
static bool attachEllesmereGpu(KernelPageBackend& pageBackend,
    victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables, bool& vtdReady,
    const victorios::hal::PciDeviceLocation& loc) noexcept
{
    using Pci              = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    const uint64_t bar0    = readAlignedBar64(loc, 0x10U, 0x10000000ULL);
    const uint64_t bar2    = readAlignedBar64(loc, 0x18U, 0x00200000ULL);
    const uint32_t bar5Raw = Pci::readConfig32(loc.bus, loc.device, loc.function, 0x24U);
    if (!isValidEllesmereBars(loc, bar0, bar2, bar5Raw))
        return false;
    const uint64_t bar5        = static_cast<uint64_t>(bar5Raw & 0xFFFC0000U);
    constexpr size_t kDmaPages = 4U;
    const uint64_t dmaPhys     = pageBackend.allocator->allocateContiguousFrames(kDmaPages);
    if (dmaPhys == 0ULL)
        return false;
    const uint64_t dmaBytes = static_cast<uint64_t>(kDmaPages) * victorios::mm::kPageSize4K;
    memset(pageBackend.physToVirt(dmaPhys), 0, dmaBytes);
    if (vtdReady) {
        uint64_t slpt = 0ULL;
        if (!vtdTables.createDomain(10U, slpt) || !vtdTables.mapDmaRange(slpt, dmaPhys, dmaPhys, kDmaPages, true)
            || !vtdTables.attachDevice(loc.bus, loc.device, loc.function, 10U, slpt)) {
            vtdReady = false;
            freeContiguousDmaFrames(pageBackend, dmaPhys, kDmaPages);
            return false;
        }
    }
    KernelState& st         = kernelState();
    PlatformDeviceState& ps = platformState();
    if (!st.objectTable.registerFrame(bar5, 0x00040000ULL, ps.ellesmereFrames[0], true)
        || !st.objectTable.registerFrame(bar2, 0x00200000ULL, ps.ellesmereFrames[1], true)
        || !st.objectTable.registerFrame(dmaPhys, dmaBytes, ps.ellesmereFrames[2], false)) {
        ps.ellesmereFrames[0] = 0ULL;
        ps.ellesmereFrames[1] = 0ULL;
        ps.ellesmereFrames[2] = 0ULL;
        freeContiguousDmaFrames(pageBackend, dmaPhys, kDmaPages);
        return false;
    }
    recordPendingBusMaster(loc.bus, loc.device, loc.function);
    recordEllesmereSlot(loc, bar0, bar2);
    configurePlatformDeviceIrq(loc, 4U);
    return true;
}

/// @brief Probe for an `AMD` Ellesmere/Polaris `GPU` across reachable `PCI` buses.
/// @param pageBackend Active physical page backend.
/// @param vtdTables Active Intel VT-d domain table.
/// @param vtdReady In/out flag tracking VT-d table validity.
/// @satisfies VICTORIOS-SMP-001-28
static void probeEllesmereGpu(KernelPageBackend& pageBackend,
    victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables, bool& vtdReady) noexcept
{
    using Pci = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    constexpr uint16_t kIds[3U] { 0x67DFU, 0x67EFU, 0x6FDFU };
    PlatformDeviceState& ps = platformState();
    for (uint16_t devId : kIds) {
        victorios::hal::PciDeviceLocation loc {};
        if (Pci::findDeviceAllBuses(0x1002U, devId, loc) && attachEllesmereGpu(pageBackend, vtdTables, vtdReady, loc)) {
            ps.info.presentMask = static_cast<uint8_t>(ps.info.presentMask | 0x20U);
            g_console.writeString("[VICTORIOS] PCI ellesmere: OK\n");
            return;
        }
    }
}

/// @brief Insert `AMD` Ellesmere `BAR5`, `BAR2`, and `DMA` frame capabilities into slots `26..28`.
/// @param cnode Target driver server CNode.
/// @return True when all present capabilities inserted cleanly.
/// @satisfies VICTORIOS-SMP-001-28
static bool insertEllesmereCaps(victorios::ipc::CNode& cnode) noexcept
{
    const PlatformDeviceState& ps                 = platformState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    for (size_t i = 0U; i < 3U; ++i) {
        if (ps.ellesmereFrames[i] != 0ULL) {
            const victorios::ipc::Capability cap { kMem, victorios::ipc::CapabilityRights { kRw },
                ps.ellesmereFrames[i], 0ULL };
            if (!cnode.insert(static_cast<uint32_t>(26U + i), cap)) {
                return false;
            }
        }
    }
    return true;
}

/// @brief Probe `SMBus`, `xHCI`, `EHCI`, `HDA`, `GPU`, and `RAS` controllers and share metadata with `drv.elf`.
/// @satisfies VICTORIOS-SMP-001-26
void probePlatformDevices(const victorios::boot::BootInfo* bootInfo, KernelPageBackend& pageBackend,
    victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables, bool requireVtd, bool& vtdReady) noexcept
{
    PlatformDeviceState& ps = platformState();
    probeI801Smbus();
    if (bootInfo != nullptr) {
        probePlatformMcfgAndRas(bootInfo->acpiRsdpPhysical);
    }
    if (!(requireVtd && !vtdReady)) {
        probeUsbAndAudioDevices(pageBackend, vtdTables, vtdReady);
        probeGk107glGpus(pageBackend, vtdTables, vtdReady);
        probeEllesmereGpu(pageBackend, vtdTables, vtdReady);
    }
    if ((ps.info.presentMask == 0U) && (ps.info.ecamBus0Present == 0U) && (ps.info.ecamUncorePresent == 0U)) {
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

/// @brief Insert read-only `ECAM` (`29..30`) and secondary `EHCI` (`31..32`) frame caps into `drv.elf`.
/// @param cnode Target driver server CNode.
/// @return True when all present frames inserted cleanly.
/// @satisfies VICTORIOS-SMP-001-26
static bool insertEcamAndEhci1Caps(victorios::ipc::CNode& cnode) noexcept
{
    const PlatformDeviceState& ps                 = platformState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr uint32_t kRd                        = victorios::ipc::kRightRead;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    for (size_t i = 0U; i < 2U; ++i) {
        if (ps.ecamFrames[i] != 0ULL) {
            const victorios::ipc::Capability cap { kMem, victorios::ipc::CapabilityRights { kRd }, ps.ecamFrames[i],
                0ULL };
            if (!cnode.insert(victorios::ipc::kDrvCapEcamBus0 + static_cast<uint32_t>(i), cap))
                return false;
        }
        if (ps.ehci1Frames[i] != 0ULL) {
            const victorios::ipc::Capability cap { kMem, victorios::ipc::CapabilityRights { kRw }, ps.ehci1Frames[i],
                0ULL };
            if (!cnode.insert(victorios::ipc::kDrvCapEhci1Mmio + static_cast<uint32_t>(i), cap))
                return false;
        }
    }
    return true;
}

/// @brief Mint `GK107GL` `MMIO`/`DMA` capability slots (`18..25`) into `drv.elf`.
/// @param cnode Target `drv.elf` CNode.
/// @return True when all present `GPU` capabilities inserted cleanly.
/// @satisfies VICTORIOS-SMP-001-26
static bool insertGk107glCaps(victorios::ipc::CNode& cnode) noexcept
{
    const PlatformDeviceState& ps                 = platformState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    for (size_t g = 0U; g < 8U; ++g) {
        if ((ps.gpuFrames[g] != 0ULL)
            && !cnode.insert(static_cast<uint32_t>(18U + g),
                victorios::ipc::Capability { kMem, victorios::ipc::CapabilityRights { kRw }, ps.gpuFrames[g], 0ULL })) {
            return false;
        }
    }
    return true;
}

/// @brief Mint optional `SMBus`, `xHCI`, `EHCI`, `HDA`, `GPU`, `ECAM`, and `Irq` capabilities into `drv.elf`.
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
        if (!cnode.insert(9U, ioCap))
            return false;
    }
    const uint32_t slots[6] { 10U, 11U, 12U, 13U, 14U, 15U };
    for (size_t i = 0U; i < 6U; ++i) {
        if ((ps.frames[i] != 0ULL)
            && !cnode.insert(slots[i],
                victorios::ipc::Capability { kMem, victorios::ipc::CapabilityRights { kRw }, ps.frames[i], 0ULL })) {
            return false;
        }
    }
    if (!insertGk107glCaps(cnode) || !insertEcamAndEhci1Caps(cnode) || !insertEllesmereCaps(cnode)
        || !insertPlatformIrqCaps(cnode)) {
        return false;
    }
    if (ps.frames[6] != 0ULL) {
        return cnode.insert(
            17U, victorios::ipc::Capability { kMem, victorios::ipc::CapabilityRights { kRd }, ps.frames[6], 0ULL });
    }
    return true;
}

/// @brief Record a `PCI` device to enable `BusMaster` only after VT-d translation succeeds.
/// @satisfies VICTORIOS-SEC-IOMMU-001-04
void recordPendingBusMaster(uint8_t bus, uint8_t device, uint8_t function) noexcept
{
    PlatformDeviceState& ps = platformState();
    if (ps.pendingBusMasterCount < 16U) {
        ps.pendingBusMasters[ps.pendingBusMasterCount++] = victorios::hal::PciDeviceLocation {
            .bus      = bus,
            .device   = device,
            .function = function,
        };
    }
}

/// @brief Map and probe all discovered Intel VT-d `DRHD` units using `16 kB` apertures.
/// @satisfies VICTORIOS-SEC-IOMMU-001-04
bool mapAndProbeDmarUnits(const victorios::hal::DmarInfo& dmarInfo,
    victorios::mm::PageTableMapper<KernelPageBackend>& mapper,
    victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables) noexcept
{
    KernelState& st               = kernelState();
    constexpr uint64_t kMmioFlags = victorios::mm::kFlagWritable | victorios::mm::kFlagCacheDisable
        | victorios::mm::kFlagWriteThrough | victorios::mm::kFlagNoExecute;
    st.iommuCount = 0U;
    for (size_t u = 0U; (u < dmarInfo.unitCount) && (u < victorios::hal::kMaxDmarUnits); ++u) {
        const uint64_t basePage  = 16ULL + (u * victorios::hal::kVtdMmioPages);
        const uint64_t iommuVirt = victorios::mm::kMmioRemapBase + (basePage * victorios::mm::kPageSize4K);
        for (size_t p = 0U; p < victorios::hal::kVtdMmioPages; ++p) {
            const uint64_t off  = static_cast<uint64_t>(p) * victorios::mm::kPageSize4K;
            const uint64_t phys = dmarInfo.units[u].registerBase + off;
            if (!mapper.mapPage4K(st.kernelPml4Phys, iommuVirt + off, phys, kMmioFlags)) {
                return false;
            }
            asm volatile("invlpg (%0)" : : "r"(iommuVirt + off) : "memory");
        }
        if (!st.iommus[u].probe(static_cast<uintptr_t>(iommuVirt))) {
            return false;
        }
        ++st.iommuCount;
    }
    victorios::hal::VtdCommonCaps common {};
    if (!victorios::hal::IommuVtd<victorios::hal::VolatileMmio>::intersectCapabilities(
            st.iommus, st.iommuCount, common)) {
        return false;
    }
    st.iommuAllCoherent = common.allCoherent;
    return vtdTables.initialize(common.awCode, common.maxDomains, common.allCoherent);
}

/// @brief Populate one 4 kB Intel VT-d Interrupt Remapping Table targeting the BSP local `APIC`.
/// @param pageBackend Active physical page backend.
/// @return Physical address of the populated table, or zero on failure.
/// @satisfies VICTORIOS-SEC-IOMMU-001-04
static uint64_t buildVtdIrTable(KernelPageBackend& pageBackend) noexcept
{
    const uint64_t irPhys = pageBackend.allocateZeroedFrame();
    if (irPhys == 0ULL) {
        return 0ULL;
    }
    auto* entries = static_cast<victorios::hal::VtdIrte*>(pageBackend.physToVirt(irPhys));
    if (entries == nullptr) {
        (void)pageBackend.freeFrame(irPhys);
        return 0ULL;
    }
    const KernelState& st   = kernelState();
    const uint8_t destLapic = st.cpuLapicIds[0];
    for (size_t v = 0U; v < 256U; ++v) {
        entries[v] = victorios::hal::makeXapicIrte(static_cast<uint8_t>(v), destLapic, false);
    }
    if (!st.iommuAllCoherent) {
        const uintptr_t start = ptrToAddr(entries) & ~static_cast<uintptr_t>(63U);
        const uintptr_t end   = ptrToAddr(entries) + victorios::mm::kPageSize4K;
        for (uintptr_t addr = start; addr < end; addr += 64U) {
            asm volatile("clflush (%0)" : : "r"(addr) : "memory");
        }
        asm volatile("sfence" : : : "memory");
    }
    return irPhys;
}

/// @brief Enable interrupt remapping and `DMA` translation on every probed VT-d unit.
/// @satisfies VICTORIOS-SEC-IOMMU-001-04
void enableAllDmarUnits(KernelPageBackend& pageBackend, uint64_t rootPhys) noexcept
{
    KernelState& st  = kernelState();
    st.iommuRootPhys = rootPhys;
    bool needIr      = false;
    for (size_t u = 0U; u < st.iommuCount; ++u) {
        if (st.iommus[u].supportsInterruptRemapping()) {
            needIr = true;
        }
    }
    if (needIr && (st.iommuIrTablePhys == 0ULL)) {
        st.iommuIrTablePhys = buildVtdIrTable(pageBackend);
        if (st.iommuIrTablePhys == 0ULL) {
            return;
        }
    }
    for (size_t u = 0U; u < st.iommuCount; ++u) {
        if (!st.iommus[u].setRootTable(st.iommuRootPhys) || !st.iommus[u].invalidateGlobal()
            || !st.iommus[u].enableInterruptRemapping(st.iommuIrTablePhys, 7U) || !st.iommus[u].enableTranslation()
            || st.iommus[u].hasPendingFault()) {
            return;
        }
    }
    st.iommuReady = true;
    g_console.writeString("[VICTORIOS] IOMMU VT-d: OK\n");
}

/// @brief Enable `BusMaster` on deferred `PCI` devices when safe, or drop `DMA` capabilities fail-closed.
/// @satisfies VICTORIOS-SEC-IOMMU-001-04
void finalizeDeferredBusMasters(bool requireVtd) noexcept
{
    KernelState& st         = kernelState();
    PlatformDeviceState& ps = platformState();
    if (requireVtd && !st.iommuReady) {
        st.nicMmioFrameId = 0ULL;
        st.nicDmaFrameId  = 0ULL;
        st.blkMmioFrameId = 0ULL;
        st.blkDmaFrameId  = 0ULL;
        for (size_t i = 0U; i < 6U; ++i) {
            ps.frames[i] = 0ULL;
        }
        ps.ehci1Frames[0] = 0ULL;
        ps.ehci1Frames[1] = 0ULL;
        for (size_t i = 0U; i < 8U; ++i) {
            ps.gpuFrames[i] = 0ULL;
        }
        for (size_t i = 0U; i < 3U; ++i) {
            ps.ellesmereFrames[i] = 0ULL;
        }
        ps.info.presentMask &= 0x01U;
        ps.pendingBusMasterCount = 0U;
        return;
    }
    using Pci = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    for (size_t i = 0U; i < ps.pendingBusMasterCount; ++i) {
        const victorios::hal::PciDeviceLocation& loc = ps.pendingBusMasters[i];
        Pci::enableBusMasterAndMemory(loc.bus, loc.device, loc.function);
    }
    ps.pendingBusMasterCount = 0U;
}

} // namespace victorios::kernel
