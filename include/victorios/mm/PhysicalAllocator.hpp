#pragma once

#include "victorios/boot/BootInfo.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Memory management primitives for physical frames, paging, and kernel heap.
namespace victorios::mm {

/// @brief Standard x86_64 4 KiB physical frame size in bytes.
inline constexpr uint64_t kFrameSize = 4096ULL;

/// @brief Low 1 MiB physical boundary reserved for legacy firmware and BIOS data.
inline constexpr uint64_t kLowReservedLimit = 0x100000ULL;

/// @brief Bitmap-backed physical 4 KiB page-frame allocator.
class PhysicalAllocator {
public:
    /// @brief Construct an uninitialized PhysicalAllocator with zero free frames.
    constexpr PhysicalAllocator() noexcept = default;

    /// @brief Initialize the frame bitmap from BootInfo memory regions and reserve active ranges.
    /// @param bootInfo Validated BootInfo structure from the bootloader.
    /// @param bitmapStorage Caller-provided byte buffer that stores 1 bit per physical frame.
    /// @param bitmapPhysicalBase Physical address of bitmapStorage for self-reservation.
    /// @return True when initialization succeeds with valid BootInfo and non-empty bitmapStorage.
    bool initialize(const victorios::boot::BootInfo& bootInfo,
        victorios::types::Span<uint8_t> bitmapStorage,
        uint64_t bitmapPhysicalBase) noexcept
    {
        if (!bootInfo.isValid() || bitmapStorage.empty())
            return false;

        m_bitmap = bitmapStorage.data();
        m_bitmapBytes = bitmapStorage.size();
        m_refCounts = nullptr;
        m_refCountCapacity = 0U;

        uint64_t highestPhysical = 0ULL;
        for (uint32_t i = 0U; i < bootInfo.regionCount; ++i) {
            const auto& region = bootInfo.regions[i];
            if (region.kind != victorios::boot::MemoryKind::Usable || region.lengthBytes == 0ULL)
                continue;
            const uint64_t end = region.baseAddress + region.lengthBytes;
            if (end > highestPhysical)
                highestPhysical = end;
        }

        const size_t maxRepresentableFrames = m_bitmapBytes * 8U;
        const size_t discoveredFrames = static_cast<size_t>(highestPhysical / kFrameSize);
        m_totalFrames = discoveredFrames < maxRepresentableFrames
            ? discoveredFrames
            : maxRepresentableFrames;
        if (m_totalFrames == 0U)
            return false;

        for (size_t i = 0U; i < m_bitmapBytes; ++i)
            m_bitmap[i] = 0xFFU;
        m_freeFrames = 0U;
        m_searchHint = 0U;

        for (uint32_t i = 0U; i < bootInfo.regionCount; ++i) {
            const auto& region = bootInfo.regions[i];
            if (region.kind != victorios::boot::MemoryKind::Usable)
                continue;
            const uint64_t start = alignUp(region.baseAddress);
            const uint64_t end = alignDown(region.baseAddress + region.lengthBytes);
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

        reserveRange(0ULL, kLowReservedLimit);
        reserveRange(bootInfo.kernelPhysicalBase, bootInfo.kernelSizeBytes);
        for (uint32_t i = 0U; i < bootInfo.moduleCount; ++i) {
            const auto& mod = bootInfo.modules[i];
            if (mod.sizeBytes != 0ULL)
                reserveRange(mod.physicalBase, mod.sizeBytes);
        }
        if (bitmapPhysicalBase != 0ULL)
            reserveRange(bitmapPhysicalBase, alignUp(static_cast<uint64_t>(m_bitmapBytes)));

        return true;
    }

    /// @brief Mark all frames in a physical byte range as reserved.
    /// @param baseAddress Starting physical address of the range to reserve.
    /// @param lengthBytes Size of the range in bytes.
    void reserveRange(uint64_t baseAddress, uint64_t lengthBytes) noexcept
    {
        if (m_bitmap == nullptr || lengthBytes == 0ULL)
            return;
        const uint64_t start = alignDown(baseAddress);
        const uint64_t end = alignUp(baseAddress + lengthBytes);
        for (uint64_t addr = start; addr < end; addr += kFrameSize) {
            const size_t frame = static_cast<size_t>(addr / kFrameSize);
            if (frame >= m_totalFrames)
                break;
            if (!testBit(frame)) {
                setBit(frame);
                --m_freeFrames;
            }
        }
    }

    /// @brief Attach an external reference count array for shared Copy-on-Write (`CoW`) frames.
    /// @param refCounts Caller-provided span storing one 16-bit reference count per frame.
    /// @param refCountsPhysicalBase Physical address of `refCounts` for self-reservation, or zero when static.
    /// @return True when initialized and `refCounts` is non-empty.
    bool attachRefCounts(victorios::types::Span<uint16_t> refCounts,
        uint64_t refCountsPhysicalBase = 0ULL) noexcept
    {
        if (m_bitmap == nullptr || m_totalFrames == 0U || refCounts.empty())
            return false;

        m_refCounts = refCounts.data();
        m_refCountCapacity = refCounts.size();
        for (size_t i = 0U; i < m_refCountCapacity; ++i)
            m_refCounts[i] = 0U;

        if (refCountsPhysicalBase != 0ULL) {
            reserveRange(refCountsPhysicalBase,
                alignUp(static_cast<uint64_t>(m_refCountCapacity) * sizeof(uint16_t)));
        }

        const size_t tracked = m_totalFrames < m_refCountCapacity ? m_totalFrames : m_refCountCapacity;
        const size_t minTrackedFrame = static_cast<size_t>(kLowReservedLimit / kFrameSize);
        for (size_t frame = minTrackedFrame; frame < tracked; ++frame) {
            if (testBit(frame))
                m_refCounts[frame] = 1U;
        }
        return true;
    }

    /// @brief Allocate a single free 4 KiB physical frame.
    /// @return Physical byte address of the allocated frame, or zero when memory is exhausted.
    uint64_t allocateFrame() noexcept
    {
        if (m_bitmap == nullptr || m_freeFrames == 0U)
            return 0ULL;

        for (size_t offset = 0U; offset < m_totalFrames; ++offset) {
            const size_t frame = (m_searchHint + offset) % m_totalFrames;
            if (!testBit(frame)) {
                setBit(frame);
                --m_freeFrames;
                if (m_refCounts != nullptr && frame < m_refCountCapacity)
                    m_refCounts[frame] = 1U;
                m_searchHint = (frame + 1U) % m_totalFrames;
                return static_cast<uint64_t>(frame) * kFrameSize;
            }
        }
        return 0ULL;
    }

    /// @brief Allocate `frameCount` contiguous 4 KiB physical frames.
    /// @param frameCount Positive number of consecutive 4 KiB frames requested.
    /// @return Starting physical address of the contiguous run, or zero when unavailable.
    uint64_t allocateContiguousFrames(size_t frameCount) noexcept
    {
        if (m_bitmap == nullptr || frameCount == 0U || frameCount > m_freeFrames || frameCount > m_totalFrames)
            return 0ULL;

        size_t runStart = 0U;
        size_t runLen = 0U;
        for (size_t frame = 0U; frame < m_totalFrames; ++frame) {
            if (!testBit(frame)) {
                if (runLen == 0U)
                    runStart = frame;
                ++runLen;
                if (runLen == frameCount) {
                    for (size_t k = 0U; k < frameCount; ++k) {
                        setBit(runStart + k);
                        if (m_refCounts != nullptr && (runStart + k) < m_refCountCapacity)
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

    /// @brief Increment the reference count of an allocated frame for shared mappings.
    /// @param physicalAddress 4 KiB-aligned physical address above the low reserved limit.
    /// @return True when reference counting is active and the count increments without overflow.
    bool retainFrame(uint64_t physicalAddress) noexcept
    {
        if (m_bitmap == nullptr || m_refCounts == nullptr
            || (physicalAddress & (kFrameSize - 1ULL)) != 0ULL
            || physicalAddress < kLowReservedLimit)
            return false;
        const size_t frame = static_cast<size_t>(physicalAddress / kFrameSize);
        if (frame >= m_totalFrames || frame >= m_refCountCapacity || !testBit(frame))
            return false;
        if (m_refCounts[frame] == 0U || m_refCounts[frame] == 0xFFFFU)
            return false;
        ++m_refCounts[frame];
        return true;
    }

    /// @brief Query the active reference count of a physical 4 KiB frame.
    /// @param physicalAddress 4 KiB-aligned physical frame address.
    /// @return Reference count (`0` when free or invalid, `1` when untracked, or tracked count).
    uint16_t frameRefCount(uint64_t physicalAddress) const noexcept
    {
        if (m_bitmap == nullptr || (physicalAddress & (kFrameSize - 1ULL)) != 0ULL
            || physicalAddress < kLowReservedLimit)
            return 0U;
        const size_t frame = static_cast<size_t>(physicalAddress / kFrameSize);
        if (frame >= m_totalFrames || !testBit(frame))
            return 0U;
        if (m_refCounts != nullptr && frame < m_refCountCapacity)
            return m_refCounts[frame];
        return 1U;
    }

    /// @brief Release a previously allocated 4 KiB physical frame back to the free pool.
    /// @param physicalAddress 4 KiB-aligned physical address of the frame to free.
    /// @return True when the reference count drops or the frame returns to the free pool.
    bool freeFrame(uint64_t physicalAddress) noexcept
    {
        if (m_bitmap == nullptr || (physicalAddress & (kFrameSize - 1ULL)) != 0ULL)
            return false;
        if (physicalAddress < kLowReservedLimit)
            return false;
        const size_t frame = static_cast<size_t>(physicalAddress / kFrameSize);
        if (frame >= m_totalFrames || !testBit(frame))
            return false;
        if (m_refCounts != nullptr && frame < m_refCountCapacity) {
            if (m_refCounts[frame] > 1U) {
                --m_refCounts[frame];
                return true;
            }
            m_refCounts[frame] = 0U;
        }
        clearBit(frame);
        ++m_freeFrames;
        if (frame < m_searchHint)
            m_searchHint = frame;
        return true;
    }

    /// @brief Return total tracked physical frames.
    /// @return Frame count tracked in the bitmap.
    size_t totalFrames() const noexcept { return m_totalFrames; }

    /// @brief Return count of currently unallocated frames.
    /// @return Free 4 KiB frame count.
    size_t freeFrames() const noexcept { return m_freeFrames; }

    /// @brief Return count of currently reserved or allocated frames.
    /// @return Used 4 KiB frame count.
    size_t usedFrames() const noexcept { return m_totalFrames - m_freeFrames; }

private:
    /// @brief Align a physical address downward to a 4 KiB frame boundary.
    /// @param addr Input physical byte address.
    /// @return Frame-aligned address less than or equal to addr.
    static constexpr uint64_t alignDown(uint64_t addr) noexcept
    {
        return addr & ~(kFrameSize - 1ULL);
    }

    /// @brief Align a physical address upward to a 4 KiB frame boundary.
    /// @param addr Input physical byte address.
    /// @return Frame-aligned address greater than or equal to addr.
    static constexpr uint64_t alignUp(uint64_t addr) noexcept
    {
        return (addr + kFrameSize - 1ULL) & ~(kFrameSize - 1ULL);
    }

    /// @brief Read a single bit from the frame allocation bitmap.
    /// @param frame Frame index strictly less than m_totalFrames.
    /// @return True when the frame bit equals one (reserved or allocated).
    bool testBit(size_t frame) const noexcept
    {
        return (m_bitmap[frame / 8U] & static_cast<uint8_t>(1U << (frame % 8U))) != 0U;
    }

    /// @brief Set a single bit in the frame allocation bitmap to one.
    /// @param frame Frame index strictly less than m_totalFrames.
    void setBit(size_t frame) noexcept
    {
        m_bitmap[frame / 8U] |= static_cast<uint8_t>(1U << (frame % 8U));
    }

    /// @brief Clear a single bit in the frame allocation bitmap to zero.
    /// @param frame Frame index strictly less than m_totalFrames.
    void clearBit(size_t frame) noexcept
    {
        m_bitmap[frame / 8U] &= static_cast<uint8_t>(~(1U << (frame % 8U)));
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
};

} // namespace victorios::mm
