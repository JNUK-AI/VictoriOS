#include "UefiTypes.hpp"

/// @brief UEFI bootloader implementation namespace.
namespace uefi {
/// @brief UEFI paging, Higher-Half Direct Map (`HHDM`) mapping, entropy collection, and boot metadata setup.
namespace detail {

/// @brief Classify a UEFI memory type into VictoriOS `MemoryKind`.
/// @satisfies VICTORIOS-BOOT-002-03
victorios::boot::MemoryKind classifyMemory(uint32_t efiType) noexcept
{
    switch (static_cast<EfiMemoryType>(efiType)) {
    case EfiMemoryType::ConventionalMemory:
    case EfiMemoryType::BootServicesCode:
    case EfiMemoryType::BootServicesData:
        return victorios::boot::MemoryKind::Usable;
    case EfiMemoryType::AcpiReclaimMemory:
        return victorios::boot::MemoryKind::AcpiReclaimable;
    case EfiMemoryType::LoaderCode:
    case EfiMemoryType::LoaderData:
        return victorios::boot::MemoryKind::BootloaderReclaimable;
    default:
        return victorios::boot::MemoryKind::Reserved;
    }
}

/// @brief Read one UEFI memory descriptor safely from a byte buffer.
/// @satisfies VICTORIOS-BOOT-002-03
EfiMemoryDescriptor readMemoryDescriptor(const uint8_t* mapBuffer, uint64_t offset) noexcept
{
    EfiMemoryDescriptor desc {};
    memcpy(&desc, mapBuffer + offset, sizeof(desc));
    return desc;
}

/// @brief Compute aligned highest physical span requiring `HHDM` and identity mapping.
/// @satisfies VICTORIOS-BOOT-002-03
uint64_t computeHighestMappedPhysical(const UefiMemoryMapView& mapView) noexcept
{
    uint64_t highest         = kInitialMapBytes;
    const uint64_t descBytes = sizeof(EfiMemoryDescriptor);
    if ((mapView.buffer == nullptr) || (mapView.descriptorSize < descBytes))
        return highest;
    for (uint64_t off = 0ULL; off + descBytes <= mapView.size; off += mapView.descriptorSize) {
        const EfiMemoryDescriptor desc = readMemoryDescriptor(mapView.buffer, off);
        const uint64_t length          = desc.numberOfPages * victorios::elf::kPageSize;
        if ((length == 0ULL) || (desc.physicalStart > UINT64_MAX - length))
            continue;
        const uint64_t end = desc.physicalStart + length;
        if (end > highest)
            highest = end;
    }
    if (highest > kMaxHhdmMapBytes)
        return kMaxHhdmMapBytes;
    const uint64_t aligned = (highest + victorios::mm::kPageSize2M - 1ULL) & ~(victorios::mm::kPageSize2M - 1ULL);
    return aligned <= kMaxHhdmMapBytes ? aligned : kMaxHhdmMapBytes;
}

/// @brief Map identity and HHDM 2 MB pages across the detected physical address span.
/// @param mapper Page table mapper using the boot frame pool.
/// @param pml4Phys Physical base address of the root Page Map Level 4 (PML4) table.
/// @param hhdmMapBytes Physical byte span to map.
/// @return True when every 2 MB identity and HHDM mapping succeeds.
/// @satisfies VICTORIOS-BOOT-002-03
inline bool mapIdentityAndHhdm(
    victorios::mm::PageTableMapper<BootPageBackend>& mapper, uint64_t pml4Phys, uint64_t hhdmMapBytes) noexcept
{
    const uint64_t mapSpan = hhdmMapBytes > kInitialMapBytes ? hhdmMapBytes : kInitialMapBytes;
    for (uint64_t offset = 0ULL; offset < mapSpan; offset += victorios::mm::kPageSize2M) {
        if (!mapper.mapPage2M(pml4Phys, offset, offset, victorios::mm::kFlagPresent))
            return false;
        if (!mapper.mapPage2M(pml4Phys, victorios::mm::kHhdmBase + offset, offset,
                victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute))
            return false;
    }
    return true;
}

/// @brief Map one loadable kernel ELF segment with W^X 4 kB page permissions.
/// @param mapper Page table mapper using the boot frame pool.
/// @param pml4Phys Physical base address of the root PML4 table.
/// @param config Page table build configuration.
/// @param seg Loadable segment descriptor to map.
/// @return True when all 4 kB pages of `seg` map cleanly.
/// @satisfies VICTORIOS-BOOT-002-03
inline bool mapKernelSegment(victorios::mm::PageTableMapper<BootPageBackend>& mapper, uint64_t pml4Phys,
    const PageTableBuildConfig& config, const LoadSegmentDesc& seg) noexcept
{
    if (seg.memsz == 0ULL)
        return true;

    const uint64_t pageStart = seg.vaddr & ~(victorios::mm::kPageSize4K - 1ULL);
    const uint64_t pageEnd
        = (seg.vaddr + seg.memsz + victorios::mm::kPageSize4K - 1ULL) & ~(victorios::mm::kPageSize4K - 1ULL);
    const bool isWritable = (seg.flags & victorios::elf::kSegmentFlagWrite) != 0U;
    uint64_t flags        = victorios::mm::kFlagPresent;
    if (isWritable)
        flags |= victorios::mm::kFlagWritable;
    if ((seg.flags & victorios::elf::kSegmentFlagExec) == 0U)
        flags |= victorios::mm::kFlagNoExecute;

    for (uint64_t virt = pageStart; virt < pageEnd; virt += victorios::mm::kPageSize4K) {
        const uint64_t phys = config.kernelPhysBase + (virt - config.virtualStart);
        if (!mapper.mapPage4K(pml4Phys, virt, phys, flags))
            return false;
        if (!isWritable) {
            const uint64_t hhdmVirt = victorios::mm::kHhdmBase + phys;
            (void)mapper.splitPage2M(pml4Phys, hhdmVirt);
            if (!mapper.mapPage4K(pml4Phys, hhdmVirt, phys, victorios::mm::kFlagNoExecute))
                return false;
        }
    }
    return true;
}

/// @brief Build early 4-level identity, `HHDM`, and kernel page tables below 4 GB.
/// @satisfies VICTORIOS-BOOT-002-03
uint64_t buildKernelPageTables(const PageTableBuildConfig& config) noexcept
{
    BootPageBackend backend {
        .poolBase    = config.poolBase,
        .totalFrames = kPageTablePoolFrames,
        .nextFrame   = 0U,
    };
    const uint64_t pml4Phys = backend.allocateZeroedFrame();
    if (pml4Phys == 0ULL)
        return 0ULL;

    victorios::mm::PageTableMapper<BootPageBackend> mapper(backend);
    if (!mapIdentityAndHhdm(mapper, pml4Phys, config.hhdmMapBytes))
        return 0ULL;

    for (size_t i = 0U; i < config.segmentCount; ++i) {
        if (!mapKernelSegment(mapper, pml4Phys, config, config.segments[i]))
            return 0ULL;
    }

    return pml4Phys;
}

/// @brief Read one 64-bit random word from `RDSEED` or `RDRAND` when supported by `CPUID`.
/// @param out Output random 64-bit word.
/// @return True when hardware produced a fresh random word.
/// @satisfies VICTORIOS-BOOT-002-03
inline bool tryHardwareRng64(uint64_t& out) noexcept
{
    uint32_t maxLeaf = 0U;
    uint32_t dummyB  = 0U;
    uint32_t dummyC  = 0U;
    uint32_t dummyD  = 0U;
    asm volatile("cpuid" : "=a"(maxLeaf), "=b"(dummyB), "=c"(dummyC), "=d"(dummyD) : "a"(0U), "c"(0U));
    if (maxLeaf >= 7U) {
        uint32_t eax7 = 7U;
        uint32_t ebx7 = 0U;
        uint32_t ecx7 = 0U;
        uint32_t edx7 = 0U;
        asm volatile("cpuid" : "+a"(eax7), "=b"(ebx7), "+c"(ecx7), "=d"(edx7));
        if ((ebx7 & (1U << 18U)) != 0U) {
            for (uint32_t attempt = 0U; attempt < 8U; ++attempt) {
                uint64_t val = 0ULL;
                uint8_t ok   = 0U;
                asm volatile("rdseed %0; setc %1" : "=r"(val), "=qm"(ok));
                if (ok != 0U) {
                    out = val;
                    return true;
                }
            }
        }
    }
    if (maxLeaf >= 1U) {
        uint32_t eax1 = 1U;
        uint32_t ebx1 = 0U;
        uint32_t ecx1 = 0U;
        uint32_t edx1 = 0U;
        asm volatile("cpuid" : "+a"(eax1), "=b"(ebx1), "+c"(ecx1), "=d"(edx1));
        if ((ecx1 & (1U << 30U)) != 0U) {
            for (uint32_t attempt = 0U; attempt < 10U; ++attempt) {
                uint64_t val = 0ULL;
                uint8_t ok   = 0U;
                asm volatile("rdrand %0; setc %1" : "=r"(val), "=qm"(ok));
                if (ok != 0U) {
                    out = val;
                    return true;
                }
            }
        }
    }
    return false;
}

/// @brief Gather hardware and firmware boot entropy for kernel `CSPRNG` seeding.
/// @satisfies VICTORIOS-BOOT-002-03
void collectBootEntropy(EfiBootServices* bs, uint8_t outEntropy[victorios::boot::kBootEntropyBytes]) noexcept
{
    for (size_t i = 0U; i < victorios::boot::kBootEntropyBytes; ++i)
        outEntropy[i] = 0U;

    if ((bs != nullptr) && (bs->hdr.headerSize >= 328U) && (bs->locateProtocol != nullptr)) {
        void* rngRaw = nullptr;
        if ((bs->locateProtocol(&kRngProtocolGuid, nullptr, &rngRaw) == kEfiSuccess) && (rngRaw != nullptr)) {
            EfiRngProtocol* const rng = static_cast<EfiRngProtocol*>(rngRaw);
            if (rng->getRng != nullptr)
                (void)rng->getRng(rng, nullptr, victorios::boot::kBootEntropyBytes, outEntropy);
        }
    }

    for (size_t w = 0U; w < victorios::boot::kBootEntropyBytes / 8U; ++w) {
        uint64_t hwWord = 0ULL;
        if (tryHardwareRng64(hwWord)) {
            for (size_t b = 0U; b < 8U; ++b)
                outEntropy[w * 8U + b] ^= static_cast<unsigned int>(static_cast<uint8_t>((hwWord >> (b * 8U)) & 0xFFU));
        }
        uint32_t lo = 0U;
        uint32_t hi = 0U;
        asm volatile("rdtsc" : "=a"(lo), "=d"(hi));
        const uint64_t tsc = (static_cast<uint64_t>(hi) << 32U) | static_cast<uint64_t>(lo);
        for (size_t b = 0U; b < 8U; ++b)
            outEntropy[w * 8U + b] ^= static_cast<unsigned int>(static_cast<uint8_t>((tsc >> (b * 8U)) & 0xFFU));
    }
}

/// @brief Append a memory region and carve out any overlapping immutable `KernelAndModules` sub-range.
/// @param acc Region accumulator storing normalised entries and usable byte totals.
/// @param region Candidate physical memory range.
/// @param kind Normalised region classification.
/// @param immutable Immutable physical sub-range to mark as `KernelAndModules`.
/// @satisfies VICTORIOS-BOOT-002-03
inline void appendRegionWithCarveout(
    RegionAccumulator& acc, PhysicalRange region, victorios::boot::MemoryKind kind, PhysicalRange immutable) noexcept
{
    if ((region.length == 0ULL) || (acc.count >= victorios::boot::kMaxMemoryRegions))
        return;
    const uint64_t end    = region.base + region.length;
    const uint64_t immEnd = immutable.base + immutable.length;
    if ((immutable.length == 0ULL) || (end <= immutable.base) || (region.base >= immEnd)
        || (kind == victorios::boot::MemoryKind::KernelAndModules)) {
        acc.append(region, kind);
        return;
    }

    const uint64_t ovStart = region.base > immutable.base ? region.base : immutable.base;
    const uint64_t ovEnd   = end < immEnd ? end : immEnd;
    if (region.base < ovStart)
        acc.append(PhysicalRange { region.base, ovStart - region.base }, kind);
    if (ovStart < ovEnd)
        acc.append(PhysicalRange { ovStart, ovEnd - ovStart }, victorios::boot::MemoryKind::KernelAndModules);
    if (ovEnd < end)
        acc.append(PhysicalRange { ovEnd, end - ovEnd }, kind);
}

/// @brief Normalise UEFI memory map descriptors and carve out immutable kernel and page-table ranges.
/// @param params Boot handoff parameters containing the raw UEFI memory map and immutable ranges.
/// @param acc Destination region accumulator.
/// @satisfies VICTORIOS-BOOT-002-03
inline void populateMemoryRegions(const BootHandoffParams& params, RegionAccumulator& acc) noexcept
{
    for (uint64_t offset = 0ULL; (offset + sizeof(EfiMemoryDescriptor) <= params.memoryMap.size)
        && (acc.count < victorios::boot::kMaxMemoryRegions);
        offset += params.memoryMap.descriptorSize) {
        const EfiMemoryDescriptor desc = readMemoryDescriptor(params.memoryMap.buffer, offset);
        const PhysicalRange rawRange { desc.physicalStart, desc.numberOfPages * victorios::elf::kPageSize };
        const victorios::boot::MemoryKind kind = classifyMemory(desc.type);

        victorios::boot::MemoryRegion splitBuf[4] {};
        RegionAccumulator splitAcc { splitBuf, 0U, 0ULL };
        appendRegionWithCarveout(splitAcc, rawRange, kind, params.kernelPhys);
        for (uint32_t s = 0U; (s < splitAcc.count) && (acc.count < victorios::boot::kMaxMemoryRegions); ++s) {
            const PhysicalRange part { splitBuf[s].baseAddress, splitBuf[s].lengthBytes };
            appendRegionWithCarveout(acc, part, splitBuf[s].kind, params.ptPool);
        }
    }
}

/// @brief Populate the `BootInfo` handoff structure before the kernel jump.
/// @satisfies VICTORIOS-BOOT-002-04
void populateBootInfo(const BootHandoffParams& params) noexcept
{
    RegionAccumulator acc { params.regions, 0U, 0ULL };
    populateMemoryRegions(params, acc);

    victorios::boot::BootInfo* const bootInfo = params.bootInfo;
    bootInfo->magic                           = victorios::boot::kBootInfoMagic;
    bootInfo->version                         = victorios::boot::kBootInfoVersion;
    bootInfo->regionCount                     = acc.count;
    bootInfo->kernelPhysicalBase              = params.kernelPhys.base;
    bootInfo->kernelVirtualBase               = params.kernelVirtStart;
    bootInfo->kernelSizeBytes                 = params.kernelPhys.length;
    bootInfo->hhdmOffset                      = victorios::mm::kHhdmBase;
    bootInfo->pml4PhysicalBase                = params.pml4Phys;
    bootInfo->acpiRsdpPhysical                = params.acpiRsdpPhys;
    bootInfo->totalUsableBytes                = acc.usableBytes;
    bootInfo->regions                         = addressToPointer<const victorios::boot::MemoryRegion*>(
        pointerToAddress(params.regions) + victorios::mm::kHhdmBase);
    bootInfo->moduleCount = params.moduleCount;
    bootInfo->reserved0   = 0U;
    bootInfo->modules     = params.moduleCount > 0U ? addressToPointer<const victorios::boot::BootModule*>(
                                                          pointerToAddress(params.modules) + victorios::mm::kHhdmBase)
                                                    : nullptr;
    for (size_t i = 0U; i < victorios::boot::kBootEntropyBytes; ++i)
        bootInfo->bootEntropy[i] = params.bootEntropy[i];
    bootInfo->framebuffer = params.framebuffer;
    bootInfo->badRam      = params.badRam;
    if ((params.badRam.badFrameCount > 0U) && (params.badRam.badFrames != nullptr)) {
        bootInfo->badRam.badFrames
            = addressToPointer<const uint64_t*>(pointerToAddress(params.badRam.badFrames) + victorios::mm::kHhdmBase);
    }
}

} // namespace detail
} // namespace uefi
