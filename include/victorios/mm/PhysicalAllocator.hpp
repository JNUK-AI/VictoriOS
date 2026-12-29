#pragma once

#include "victorios/boot/BootInfo.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Memory management primitives for physical frames, paging, and kernel heap.
namespace victorios::mm {

/// @brief Standard x86_64 4 kB physical frame size in bytes.
inline constexpr uint64_t kFrameSize = 4096ULL;

/// @brief Low 1 MB physical boundary reserved for legacy firmware and BIOS data.
inline constexpr uint64_t kLowReservedLimit = 0x100000ULL;

/// @brief Bitmap-backed physical 4 kB page-frame allocator.
/// @satisfies VICTORIOS-MM-001
class PhysicalAllocator {
public:
    /// @brief Construct an uninitialized PhysicalAllocator with zero free frames.
    constexpr PhysicalAllocator() noexcept = default;

    /// @brief Initialise the frame bitmap from BootInfo memory regions and reserve active ranges.
    /// @param bootInfo Validated BootInfo structure from the bootloader.
    /// @param bitmapStorage Caller-provided byte buffer that stores 1 bit per physical frame.
    /// @param bitmapPhysicalBase Physical address of bitmapStorage for self-reservation.
    /// @return True when initialisation succeeds with valid BootInfo and non-empty bitmapStorage.
    bool initialize(const victorios::boot::BootInfo& bootInfo, victorios::types::Span<uint8_t> bitmapStorage,
        uint64_t bitmapPhysicalBase) noexcept
    {
        if (!bootInfo.isValid() || bitmapStorage.empty())
            return false;

        m_bitmap           = bitmapStorage.data();
        m_bitmapBytes      = bitmapStorage.size();
        m_refCounts        = nullptr;
        m_refCountCapacity = 0U;

        const uint64_t highestPhysical      = computeHighestUsableAddress(bootInfo);
        const size_t maxRepresentableFrames = m_bitmapBytes * 8U;
        const size_t discoveredFrames       = static_cast<size_t>(highestPhysical / kFrameSize);

        m_totalFrames = discoveredFrames < maxRepresentableFrames ? discoveredFrames : maxRepresentableFrames;
        if (m_totalFrames == 0U)
            return false;

        for (size_t i = 0U; i < m_bitmapBytes; ++i)
            m_bitmap[i] = 0xFFU;
        m_freeFrames = 0U;
        m_searchHint = 0U;

        markUsableRegionsFree(bootInfo);
        reserveBootArtifacts(bootInfo, bitmapPhysicalBase);
        return true;
    }

    /// @brief Mark all frames in a physical byte range as reserved.
    /// @param baseAddress Starting physical address of the range to reserve.
    /// @param lengthBytes Size of the range in bytes.
    void reserveRange(uint64_t baseAddress, uint64_t lengthBytes) noexcept
    {
        if ((m_bitmap == nullptr) || (lengthBytes == 0ULL))
            return;
        const uint64_t start = alignDown(baseAddress);
        const uint64_t end   = alignUp(baseAddress + lengthBytes);
        for (uint64_t addr = start; addr < end; addr += kFrameSize) {
            const size_t frame = static_cast<size_t>(addr / kFrameSize);
            if (frame >= m_totalFrames)
                break;
            if (!testBit(frame)) {
                setBit(frame);
                --m_freeFrames;
                if ((m_refCounts != nullptr) && (frame < m_refCountCapacity))
                    m_refCounts[frame] = 0U;
            }
        }
    }

    /// @brief Attach an external reference count array for shared Copy-on-Write (`CoW`) frames.
    /// @param refCounts Caller-provided span storing one 16-bit reference count per frame.
    /// @param refCountsPhysicalBase Physical address of `refCounts` for self-reservation, or zero when static.
    /// @return True when initialised and `refCounts` is non-empty.
    bool attachRefCounts(victorios::types::Span<uint16_t> refCounts, uint64_t refCountsPhysicalBase = 0ULL) noexcept
    {
        if ((m_bitmap == nullptr) || (m_totalFrames == 0U) || refCounts.empty())
            return false;

        m_refCounts        = refCounts.data();
        m_refCountCapacity = refCounts.size();
        for (size_t i = 0U; i < m_refCountCapacity; ++i)
            m_refCounts[i] = 0U;

        if (refCountsPhysicalBase != 0ULL) {
            reserveRange(refCountsPhysicalBase, alignUp(static_cast<uint64_t>(m_refCountCapacity) * sizeof(uint16_t)));
        }

        return true;
    }

    /// @brief Allocate a single free 4 kB physical frame.
    /// @return Physical byte address of the allocated frame, or zero when memory is exhausted.
    uint64_t allocateFrame() noexcept
    {
        if ((m_bitmap == nullptr) || (m_freeFrames == 0U))
            return 0ULL;

        size_t frame = 0U;
        if (!findFreeFrameInRange(m_searchHint, m_totalFrames, frame)
            && !findFreeFrameInRange(0U, m_searchHint, frame)) {
            return 0ULL;
        }
        setBit(frame);
        --m_freeFrames;
        if ((m_refCounts != nullptr) && (frame < m_refCountCapacity))
            m_refCounts[frame] = 1U;
        m_searchHint = (frame + 1U < m_totalFrames) ? (frame + 1U) : 0U;
        return static_cast<uint64_t>(frame) * kFrameSize;
    }

    /// @brief Allocate `frameCount` contiguous 4 kB physical frames.
    /// @param frameCount Positive number of consecutive 4 kB frames requested.
    /// @return Starting physical address of the contiguous run, or zero when unavailable.
    uint64_t allocateContiguousFrames(size_t frameCount) noexcept
    {
        if ((m_bitmap == nullptr) || (frameCount == 0U) || (frameCount > m_freeFrames) || (frameCount > m_totalFrames))
            return 0ULL;

        size_t runStart = 0U;
        size_t runLen   = 0U;
        for (size_t frame = 0U; frame < m_totalFrames; ++frame) {
            if (!testBit(frame)) {
                if (runLen == 0U)
                    runStart = frame;
                ++runLen;
                if (runLen == frameCount) {
                    for (size_t k = 0U; k < frameCount; ++k) {
                        setBit(runStart + k);
                        if ((m_refCounts != nullptr) && ((runStart + k) < m_refCountCapacity))
                            m_refCounts[runStart + k] = 1U;
                    }
                    m_freeFrames -= frameCount;
                    return static_cast<uint64_t>(runStart) * kFrameSize;
                }
            } else {
                runLen = 0U;
            }
        }
        return 0ULL;
    }

    /// @brief Attach an external permanent bad-frame quarantine bitmap for software `EDAC`.
    /// @param quarantineStorage Caller-provided byte buffer storing 1 bit per physical frame.
    /// @param quarantinePhysicalBase Physical address of `quarantineStorage` for self-reservation, or zero when
    /// static.
    /// @return True when initialised and `quarantineStorage` is non-empty.
    /// @satisfies VICTORIOS-EDAC-002-02
    bool attachQuarantineBitmap(
        victorios::types::Span<uint8_t> quarantineStorage, uint64_t quarantinePhysicalBase = 0ULL) noexcept
    {
        if ((m_bitmap == nullptr) || (m_totalFrames == 0U) || quarantineStorage.empty())
            return false;
        m_quarantineBitmap  = quarantineStorage.data();
        m_quarantineBytes   = quarantineStorage.size();
        m_quarantinedFrames = 0U;
        for (size_t i = 0U; i < m_quarantineBytes; ++i)
            m_quarantineBitmap[i] = 0U;
        if (quarantinePhysicalBase != 0ULL)
            reserveRange(quarantinePhysicalBase, alignUp(static_cast<uint64_t>(m_quarantineBytes)));
        return true;
    }

    /// @brief Permanently quarantine one 4 kB physical frame so it cannot return to the free pool.
    /// @param physicalAddress 4 kB-aligned physical frame address above `kLowReservedLimit`.
    /// @return True when newly or previously quarantined, or false on invalid input.
    /// @satisfies VICTORIOS-EDAC-002-02
    bool quarantineFrame(uint64_t physicalAddress) noexcept
    {
        if ((m_bitmap == nullptr) || (m_quarantineBitmap == nullptr) || ((physicalAddress & (kFrameSize - 1ULL)) != 0ULL)
            || (physicalAddress < kLowReservedLimit)) {
            return false;
        }
        const size_t frame = static_cast<size_t>(physicalAddress / kFrameSize);
        if ((frame >= m_totalFrames) || ((frame / 8U) >= m_quarantineBytes))
            return false;
        if (testQuarantineBit(frame))
            return true;
        setQuarantineBit(frame);
        ++m_quarantinedFrames;
        if (!testBit(frame)) {
            setBit(frame);
            --m_freeFrames;
            if ((m_refCounts != nullptr) && (frame < m_refCountCapacity))
                m_refCounts[frame] = 0U;
        }
        return true;
    }

    /// @brief Permanently quarantine every valid 4 kB frame intersecting `[baseAddress, endAddressExclusive)`.
    /// @param baseAddress Inclusive starting physical byte address.
    /// @param endAddressExclusive Exclusive ending physical byte address.
    /// @return Number of frames quarantined (including previously quarantined frames inside the range).
    /// @satisfies VICTORIOS-EDAC-002-02
    size_t quarantineRange(uint64_t baseAddress, uint64_t endAddressExclusive) noexcept
    {
        if ((m_bitmap == nullptr) || (m_quarantineBitmap == nullptr) || (baseAddress >= endAddressExclusive))
            return 0U;
        const uint64_t start = alignDown(baseAddress);
        const uint64_t maxEnd
            = (endAddressExclusive > UINT64_MAX - (kFrameSize - 1ULL)) ? alignDown(endAddressExclusive)
                                                                       : alignUp(endAddressExclusive);
        size_t count = 0U;
        for (uint64_t addr = start; addr < maxEnd; addr += kFrameSize) {
            if (quarantineFrame(addr))
                ++count;
            if (addr > UINT64_MAX - kFrameSize)
                break;
        }
        return count;
    }

    /// @brief Test whether a physical 4 kB frame is permanently quarantined.
    /// @param physicalAddress 4 kB-aligned physical frame address.
    /// @return True when quarantine tracking is active and the frame bit is set.
    /// @satisfies VICTORIOS-EDAC-002-02
    bool isFrameQuarantined(uint64_t physicalAddress) const noexcept
    {
        if ((m_quarantineBitmap == nullptr) || ((physicalAddress & (kFrameSize - 1ULL)) != 0ULL)
            || (physicalAddress < kLowReservedLimit)) {
            return false;
        }
        const size_t frame = static_cast<size_t>(physicalAddress / kFrameSize);
        if ((frame >= m_totalFrames) || ((frame / 8U) >= m_quarantineBytes))
            return false;
        return testQuarantineBit(frame);
    }

    /// @brief Return count of permanently quarantined 4 kB physical frames.
    /// @return Quarantined frame count.
    /// @satisfies VICTORIOS-EDAC-002-02
    size_t quarantinedFrames() const noexcept
    {
        return m_quarantinedFrames;
    }

    /// @brief Increment the reference count of an allocated frame for shared mappings.
    /// @param physicalAddress 4 kB-aligned physical address above the low reserved limit.
    /// @return True when reference counting is active and the count increments without overflow.
    bool retainFrame(uint64_t physicalAddress) noexcept
    {
        if ((m_bitmap == nullptr) || (m_refCounts == nullptr) || ((physicalAddress & (kFrameSize - 1ULL)) != 0ULL)
            || (physicalAddress < kLowReservedLimit))
            return false;
        const size_t frame = static_cast<size_t>(physicalAddress / kFrameSize);
        if ((frame >= m_totalFrames) || (frame >= m_refCountCapacity) || !testBit(frame))
            return false;
        if (testQuarantineBit(frame))
            return false;
        if ((m_refCounts[frame] == 0U) || (m_refCounts[frame] == 0xFFFFU))
            return false;
        ++m_refCounts[frame];
        return true;
    }

    /// @brief Query the active reference count of a physical 4 kB frame.
    /// @param physicalAddress 4 kB-aligned physical frame address.
    /// @return Reference count (`0` when free or invalid, `1` when untracked, or tracked count).
    uint16_t frameRefCount(uint64_t physicalAddress) const noexcept
    {
        if ((m_bitmap == nullptr) || ((physicalAddress & (kFrameSize - 1ULL)) != 0ULL)
            || (physicalAddress < kLowReservedLimit))
            return 0U;
        const size_t frame = static_cast<size_t>(physicalAddress / kFrameSize);
        if ((frame >= m_totalFrames) || !testBit(frame))
            return 0U;
        if ((m_refCounts != nullptr) && (frame < m_refCountCapacity))
            return m_refCounts[frame];
        return 1U;
    }

    /// @brief Release a previously allocated 4 kB physical frame back to the free pool.
    /// @param physicalAddress 4 kB-aligned physical address of the frame to free.
    /// @return True when the reference count drops or the frame returns to the free pool.
    bool freeFrame(uint64_t physicalAddress) noexcept
    {
        if ((m_bitmap == nullptr) || ((physicalAddress & (kFrameSize - 1ULL)) != 0ULL))
            return false;
        if (physicalAddress < kLowReservedLimit)
            return false;
        const size_t frame = static_cast<size_t>(physicalAddress / kFrameSize);
        if ((frame >= m_totalFrames) || !testBit(frame))
            return false;
        if ((m_refCounts != nullptr) && (frame < m_refCountCapacity)) {
            if (m_refCounts[frame] == 0U)
                return false;
            if (m_refCounts[frame] > 1U) {
                --m_refCounts[frame];
                return true;
            }
            m_refCounts[frame] = 0U;
        }
        if (testQuarantineBit(frame))
            return true;
        clearBit(frame);
        ++m_freeFrames;
        if (frame < m_searchHint)
            m_searchHint = frame;
        return true;
    }

    /// @brief Return total tracked physical frames.
    /// @return Frame count tracked in the bitmap.
    size_t totalFrames() const noexcept
    {
        return m_totalFrames;
    }

    /// @brief Return count of currently unallocated frames.
    /// @return Free 4 kB frame count.
    size_t freeFrames() const noexcept
    {
        return m_freeFrames;
    }

    /// @brief Return count of currently reserved or allocated frames.
    /// @return Used 4 kB frame count.
    size_t usedFrames() const noexcept
    {
        return m_totalFrames - m_freeFrames;
    }

private:
    /// @brief Align a physical address downward to a 4 kB frame boundary.
    /// @param addr Input physical byte address.
    /// @return Frame-aligned address less than or equal to addr.
    static constexpr uint64_t alignDown(uint64_t addr) noexcept
    {
        return addr & ~(kFrameSize - 1ULL);
    }

    /// @brief Align a physical address upward to a 4 kB frame boundary.
    /// @param addr Input physical byte address.
    /// @return Frame-aligned address greater than or equal to addr.
    static constexpr uint64_t alignUp(uint64_t addr) noexcept
    {
        return (addr + kFrameSize - 1ULL) & ~(kFrameSize - 1ULL);
    }

    /// @brief Find the highest exclusive physical byte address across usable memory regions.
    /// @param bootInfo Validated BootInfo structure.
    /// @return Highest usable exclusive physical address.
    static uint64_t computeHighestUsableAddress(const victorios::boot::BootInfo& bootInfo) noexcept
    {
        uint64_t highestPhysical = 0ULL;
        for (uint32_t i = 0U; i < bootInfo.regionCount; ++i) {
            const victorios::boot::MemoryRegion& region = bootInfo.regions[i];
            if ((region.kind != victorios::boot::MemoryKind::Usable) || (region.lengthBytes == 0ULL))
                continue;
            const uint64_t end = region.baseAddress + region.lengthBytes;
            if (end > highestPhysical)
                highestPhysical = end;
        }
        return highestPhysical;
    }

    /// @brief Mark every frame inside usable BootInfo memory regions as free.
    /// @param bootInfo Validated BootInfo structure.
    void markUsableRegionsFree(const victorios::boot::BootInfo& bootInfo) noexcept
    {
        for (uint32_t i = 0U; i < bootInfo.regionCount; ++i) {
            const victorios::boot::MemoryRegion& region = bootInfo.regions[i];
            if (region.kind != victorios::boot::MemoryKind::Usable)
                continue;
            const uint64_t start = alignUp(region.baseAddress);
            const uint64_t end   = alignDown(region.baseAddress + region.lengthBytes);
            for (uint64_t addr = start; addr + kFrameSize <= end; addr += kFrameSize) {
                const size_t frame = static_cast<size_t>(addr / kFrameSize);
                if (frame >= m_totalFrames)
                    break;
                if (testBit(frame)) {
                    clearBit(frame);
                    ++m_freeFrames;
                }
            }
        }
    }

    /// @brief Reserve low memory, kernel image, boot modules, and bitmap storage.
    /// @param bootInfo Validated BootInfo structure.
    /// @param bitmapPhysicalBase Physical base address of the bitmap buffer.
    void reserveBootArtifacts(const victorios::boot::BootInfo& bootInfo, uint64_t bitmapPhysicalBase) noexcept
    {
        reserveRange(0ULL, kLowReservedLimit);
        reserveRange(bootInfo.kernelPhysicalBase, bootInfo.kernelSizeBytes);
        for (uint32_t i = 0U; i < bootInfo.moduleCount; ++i) {
            const victorios::boot::BootModule& mod = bootInfo.modules[i];
            if (mod.sizeBytes != 0ULL)
                reserveRange(mod.physicalBase, mod.sizeBytes);
        }
        if (bitmapPhysicalBase != 0ULL)
            reserveRange(bitmapPhysicalBase, alignUp(static_cast<uint64_t>(m_bitmapBytes)));
    }

    /// @brief Scan 64-bit bitmap words starting at `byteIdx` for a free bit before `endFrame`.
    /// @param byteIdx In/out byte cursor advanced past full 64-bit words.
    /// @param endByte Exclusive upper byte index.
    /// @param endFrame Exclusive upper frame index.
    /// @param outFrame Receives the first free frame index when found.
    /// @return True when a free frame was found inside the scanned 64-bit words.
    bool findFreeFrameInWords(size_t& byteIdx, size_t endByte, size_t endFrame, size_t& outFrame) const noexcept
    {
        while (byteIdx + 8U <= endByte) {
            uint64_t word = 0ULL;
            __builtin_memcpy(&word, m_bitmap + byteIdx, sizeof(word));
            if (word != ~0ULL) {
                const size_t candidate = byteIdx * 8U + static_cast<size_t>(__builtin_ctzll(~word));
                if (candidate < endFrame) {
                    outFrame = candidate;
                    return true;
                }
                return false;
            }
            byteIdx += 8U;
        }
        return false;
    }

    /// @brief Scan `[startFrame, endFrame)` for the first zero bit using 64-bit word loads.
    /// @param startFrame Inclusive starting frame index.
    /// @param endFrame Exclusive ending frame index.
    /// @param outFrame Output receiving the discovered free frame index.
    /// @return True when a free frame is found, or false otherwise.
    bool findFreeFrameInRange(size_t startFrame, size_t endFrame, size_t& outFrame) const noexcept
    {
        if (startFrame >= endFrame)
            return false;

        size_t byteIdx        = startFrame / 8U;
        const size_t endByte  = (endFrame + 7U) / 8U;
        const size_t startBit = startFrame & 7U;
        if (startBit != 0U) {
            const uint8_t mask = static_cast<uint8_t>((1U << startBit) - 1U);
            const uint8_t masked
                = static_cast<uint8_t>(static_cast<unsigned int>(m_bitmap[byteIdx]) | static_cast<unsigned int>(mask));
            if (masked != 0xFFU) {
                const size_t candidate
                    = byteIdx * 8U + static_cast<size_t>(__builtin_ctz(~static_cast<unsigned int>(masked)));
                if (candidate < endFrame) {
                    outFrame = candidate;
                    return true;
                }
                return false;
            }
            ++byteIdx;
        }

        if (findFreeFrameInWords(byteIdx, endByte, endFrame, outFrame))
            return true;

        while (byteIdx < endByte) {
            const uint8_t byte = m_bitmap[byteIdx];
            if (byte != 0xFFU) {
                const size_t candidate
                    = byteIdx * 8U + static_cast<size_t>(__builtin_ctz(~static_cast<unsigned int>(byte)));
                if (candidate < endFrame) {
                    outFrame = candidate;
                    return true;
                }
                return false;
            }
            ++byteIdx;
        }
        return false;
    }

    /// @brief Read a single bit from the frame allocation bitmap.
    /// @param frame Frame index strictly less than m_totalFrames.
    /// @return True when the frame bit equals one (reserved or allocated).
    bool testBit(size_t frame) const noexcept
    {
        return (static_cast<unsigned int>(m_bitmap[frame / 8U])
                   & static_cast<unsigned int>(static_cast<uint8_t>(1U << (frame % 8U))))
            != 0U;
    }

    /// @brief Set a single bit in the frame allocation bitmap to one.
    /// @param frame Frame index strictly less than m_totalFrames.
    void setBit(size_t frame) noexcept
    {
        const size_t idx = frame / 8U;
        m_bitmap[idx]    = static_cast<uint8_t>(static_cast<unsigned int>(m_bitmap[idx])
            | static_cast<unsigned int>(static_cast<uint8_t>(1U << (frame % 8U))));
    }

    /// @brief Clear a single bit in the frame allocation bitmap to zero.
    /// @param frame Frame index strictly less than m_totalFrames.
    void clearBit(size_t frame) noexcept
    {
        const size_t idx = frame / 8U;
        m_bitmap[idx]    = static_cast<uint8_t>(static_cast<unsigned int>(m_bitmap[idx])
            & static_cast<unsigned int>(static_cast<uint8_t>(~(1U << (frame % 8U)))));
    }

    /// @brief Test whether a frame index is marked inside the permanent quarantine bitmap.
    /// @param frame Frame index strictly less than `m_totalFrames`.
    /// @return True when quarantine tracking is active and the frame bit is set.
    bool testQuarantineBit(size_t frame) const noexcept
    {
        if ((m_quarantineBitmap == nullptr) || ((frame / 8U) >= m_quarantineBytes))
            return false;
        return (static_cast<unsigned int>(m_quarantineBitmap[frame / 8U])
                   & static_cast<unsigned int>(static_cast<uint8_t>(1U << (frame % 8U))))
            != 0U;
    }

    /// @brief Mark a frame index permanently inside the quarantine bitmap.
    /// @param frame Frame index covered by `m_quarantineBitmap`.
    void setQuarantineBit(size_t frame) noexcept
    {
        const size_t idx        = frame / 8U;
        m_quarantineBitmap[idx] = static_cast<uint8_t>(static_cast<unsigned int>(m_quarantineBitmap[idx])
            | static_cast<unsigned int>(static_cast<uint8_t>(1U << (frame % 8U))));
    }

    /// @brief Pointer to caller-owned frame bitmap storage.
    uint8_t* m_bitmap { nullptr };
    /// @brief Size of m_bitmap in bytes.
    size_t m_bitmapBytes { 0U };
    /// @brief Total physical frames tracked by m_bitmap.
    size_t m_totalFrames { 0U };
    /// @brief Count of free physical frames available for allocation.
    size_t m_freeFrames { 0U };
    /// @brief Next-fit search hint index in frames.
    size_t m_searchHint { 0U };
    /// @brief Optional pointer to per-frame 16-bit reference counters.
    uint16_t* m_refCounts { nullptr };
    /// @brief Number of frame slots covered by `m_refCounts`.
    size_t m_refCountCapacity { 0U };
    /// @brief Optional pointer to permanent bad-frame quarantine bitmap storage.
    uint8_t* m_quarantineBitmap { nullptr };
    /// @brief Size of `m_quarantineBitmap` in bytes.
    size_t m_quarantineBytes { 0U };
    /// @brief Total permanently quarantined physical frames.
    size_t m_quarantinedFrames { 0U };
};

} // namespace victorios::mm
