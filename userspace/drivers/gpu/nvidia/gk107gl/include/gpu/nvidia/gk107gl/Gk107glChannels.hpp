#pragma once

#include "gpu/nvidia/gk107gl/Gk107glMm.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace gpu::nvidia::gk107gl {

/// @brief Kepler incrementing method header opcode shifted into bits `[31:29]`.
/// @satisfies VICTORIOS-DRV-GK107GL-003-01
inline constexpr uint32_t kKeplerIncrMethod = 0x20000000U;

/// @brief Kepler pushbuffer `NOP` padding word (zero-count incrementing method).
/// @satisfies VICTORIOS-DRV-GK107GL-003-01
inline constexpr uint32_t kKeplerNopWord = 0x20000000U;

/// @brief Compute subchannel index used for `KEPLER_COMPUTE_A`.
/// @satisfies VICTORIOS-DRV-GK107GL-003-01
inline constexpr uint8_t kSubchCompute = 1U;

/// @brief `DMA` copy subchannel index used for `KEPLER_DMA_COPY_A`.
/// @satisfies VICTORIOS-DRV-GK107GL-003-01
inline constexpr uint8_t kSubchCopy = 4U;

/// @brief `NVIDIA` `KEPLER_COMPUTE_A` engine class identifier.
/// @satisfies VICTORIOS-DRV-GK107GL-003-01
inline constexpr uint32_t kKeplerComputeAClass = 0xA0C0U;

/// @brief `NVIDIA` `KEPLER_DMA_COPY_A` engine class identifier.
/// @satisfies VICTORIOS-DRV-GK107GL-003-01
inline constexpr uint32_t kKeplerDmaCopyAClass = 0xA0B5U;

/// @brief Power-of-two dword capacity of one freestanding pushbuffer ring.
/// @satisfies VICTORIOS-DRV-GK107GL-003-01
inline constexpr size_t kPushRingDwords = 64U;

/// @brief Power-of-two entry capacity of one channel `GPFIFO` ring.
/// @satisfies VICTORIOS-DRV-GK107GL-003-01
inline constexpr size_t kGpFifoEntries = 16U;

/// @brief Eight-byte hardware `GPFIFO` pushbuffer fetch descriptor.
/// @satisfies VICTORIOS-DRV-GK107GL-003-02
struct GpFifoEntry {
    /// @brief Bits `[31:2]` of the pushbuffer `GPU` virtual address.
    uint32_t word0 { 0U };
    /// @brief Upper `GPU` address bits `[39:32]` and dword length in bits `[30:10]`.
    uint32_t word1 { 0U };
};

static_assert(sizeof(GpFifoEntry) == 8U, "GpFifoEntry must be 8 bytes");

/// @brief Hardware-visible `DMA` backing for one Kepler compute channel.
/// @satisfies VICTORIOS-DRV-GK107GL-003-05
struct ChannelRingBacking {
    /// @brief Mapped virtual pointer to `kPushRingDwords` contiguous `DMA` dwords.
    volatile uint32_t* pushVirt { nullptr };
    /// @brief `256`-byte aligned 40-bit `GPU` address of `pushVirt`.
    uint64_t pushGpuAddr { 0ULL };
    /// @brief Mapped virtual pointer to `kGpFifoEntries` `GPFIFO` descriptors.
    volatile GpFifoEntry* gpfifoVirt { nullptr };
    /// @brief `128`-byte aligned 40-bit `GPU` address of `gpfifoVirt`.
    uint64_t gpfifoGpuAddr { 0ULL };
    /// @brief Mapped virtual pointer to an `8`-byte semaphore writeback slot.
    volatile uint64_t* fenceVirt { nullptr };
    /// @brief `8`-byte aligned 40-bit `GPU` address of `fenceVirt`.
    uint64_t fenceGpuAddr { 0ULL };
    /// @brief Mapped virtual base address of the channel `USERD` page.
    uintptr_t userdVirt { 0U };
};

/// @brief Encode one Kepler incrementing pushbuffer method header word.
/// @param subchannel Three-bit subchannel index `[0..7]`.
/// @param methodByteOffset Four-byte aligned method offset in `[0..0x3FFC]`.
/// @param count Payload dword count in `[1..0x1FFF]`.
/// @param outHeader Receives the encoded 32-bit method header word.
/// @return True when all fields fit Kepler method header bounds.
/// @satisfies VICTORIOS-DRV-GK107GL-003-02
inline bool encodeKeplerMethodHeader(
    uint8_t subchannel, uint16_t methodByteOffset, uint16_t count, uint32_t& outHeader) noexcept
{
    outHeader = 0U;
    if ((subchannel >= 8U) || ((methodByteOffset & 0x3U) != 0U) || (methodByteOffset > 0x3FFCU))
        return false;
    if ((count == 0U) || (count > 0x1FFFU))
        return false;
    outHeader = kKeplerIncrMethod | (static_cast<uint32_t>(count) << 16U) | (static_cast<uint32_t>(subchannel) << 13U)
        | (static_cast<uint32_t>(methodByteOffset) >> 2U);
    return true;
}

/// @brief Encode one eight-byte Kepler `GPFIFO` descriptor entry.
/// @param pushGpuVa Four-byte aligned 40-bit `GPU` virtual address of the pushbuffer slice.
/// @param dwordCount Number of dwords fetched from `pushGpuVa` (`1..0x1FFFFF`).
/// @param outEntry Receives the encoded `GpFifoEntry`.
/// @return True when address and length fit Kepler `GPFIFO` bounds.
/// @satisfies VICTORIOS-DRV-GK107GL-003-02
inline bool encodeGpFifoEntry(uint64_t pushGpuVa, uint32_t dwordCount, GpFifoEntry& outEntry) noexcept
{
    outEntry.word0 = 0U;
    outEntry.word1 = 0U;
    if ((pushGpuVa == 0ULL) || ((pushGpuVa & 0x3ULL) != 0ULL) || ((pushGpuVa & ~kKeplerGpuVaMask) != 0ULL))
        return false;
    if ((dwordCount == 0U) || (dwordCount > 0x1FFFFFU))
        return false;
    outEntry.word0 = static_cast<uint32_t>(pushGpuVa & 0xFFFFFFFCULL);
    outEntry.word1 = static_cast<uint32_t>((pushGpuVa >> 32U) & 0xFFULL) | (dwordCount << 10U);
    return true;
}

/// @brief Check whether two byte ranges `[a, a + aLen)` and `[b, b + bLen)` are disjoint.
/// @param a First range start address.
/// @param aLen First range byte length.
/// @param b Second range start address.
/// @param bLen Second range byte length.
/// @return True when neither overflows and the ranges do not overlap.
/// @satisfies VICTORIOS-DRV-GK107GL-003-05
inline bool rangesDisjoint(uint64_t a, uint64_t aLen, uint64_t b, uint64_t bLen) noexcept
{
    if ((a + aLen < a) || (b + bLen < b))
        return false;
    return ((a + aLen) <= b) || ((b + bLen) <= a);
}

/// @brief Bounded power-of-two pushbuffer and `GPFIFO` ring with semaphore writebacks.
/// @satisfies VICTORIOS-DRV-GK107GL-003-02
class Gk107glPushRing final {
public:
    /// @brief Construct an empty pushbuffer ring with zeroed storage.
    constexpr Gk107glPushRing() noexcept = default;

    /// @brief Reset ring pointers and clear all buffered pushbuffer and `GPFIFO` words.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-02
    void reset() noexcept
    {
        for (size_t i = 0U; i < kPushRingDwords; ++i) {
            m_dwords[i] = 0U;
            if (m_hwBound && (m_hwPush != nullptr))
                m_hwPush[i] = 0U;
        }
        if (m_hwBound && (m_hwGpFifo != nullptr)) {
            for (size_t j = 0U; j < kGpFifoEntries; ++j) {
                m_hwGpFifo[j].word0 = 0U;
                m_hwGpFifo[j].word1 = 0U;
            }
        }
        if (m_hwBound && (m_hwFence != nullptr))
            *m_hwFence = 0ULL;
        for (size_t i = 0U; i < kMaxInFlightFences; ++i) {
            m_pending[i].seq       = 0ULL;
            m_pending[i].endWptr   = 0U;
            m_pending[i].dwords    = 0U;
            m_pending[i].gpEntries = 0U;
        }
        m_rptr              = 0U;
        m_wptr              = 0U;
        m_used              = 0U;
        m_gpPut             = 0U;
        m_gpUsed            = 0U;
        m_uncommittedDwords = 0U;
        m_uncommittedGp     = 0U;
        m_pendingHead       = 0U;
        m_pendingCount      = 0U;
        m_nextFence         = 1ULL;
        m_doneFence         = 0ULL;
    }

    /// @brief Bind hardware-visible pushbuffer, `GPFIFO`, and semaphore writeback buffers.
    /// @param backing Validated `DMA` ring pointers and aligned 40-bit `GPU` addresses.
    /// @return True when pointers are non-null, aligned, within 40 bits, and pairwise disjoint.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-05
    bool bindHardware(const ChannelRingBacking& backing) noexcept
    {
        if (!validateBacking(backing))
            return false;
        m_hwPush        = backing.pushVirt;
        m_pushGpuAddr   = backing.pushGpuAddr;
        m_hwGpFifo      = backing.gpfifoVirt;
        m_gpfifoGpuAddr = backing.gpfifoGpuAddr;
        m_hwFence       = backing.fenceVirt;
        m_fenceGpuAddr  = backing.fenceGpuAddr;
        m_hwBound       = true;
        reset();
        return true;
    }

    /// @brief Detach any hardware-visible `DMA` backing and zero internal state.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-05
    void resetHardwareBinding() noexcept
    {
        m_hwPush        = nullptr;
        m_pushGpuAddr   = 0ULL;
        m_hwGpFifo      = nullptr;
        m_gpfifoGpuAddr = 0ULL;
        m_hwFence       = nullptr;
        m_fenceGpuAddr  = 0ULL;
        m_hwBound       = false;
        reset();
    }

    /// @brief Report whether hardware-visible `DMA` buffers are currently bound.
    /// @return True after `bindHardware()` succeeds and before reset.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-05
    [[nodiscard]] bool isHardwareBound() const noexcept
    {
        return m_hwBound;
    }

    /// @brief Return free dword capacity currently available in the pushbuffer.
    /// @return Count of free dwords in `[0..kPushRingDwords]`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-05
    [[nodiscard]] size_t freeDwords() const noexcept
    {
        return kPushRingDwords - m_used;
    }

    /// @brief Validate `DMA` backing alignment, 40-bit bounds, and pairwise disjointness.
    /// @param backing Candidate `ChannelRingBacking` structure.
    /// @return True when every hardware constraint passes.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-05
    static bool isValidBacking(const ChannelRingBacking& backing) noexcept
    {
        return validateBacking(backing);
    }

    /// @brief Report whether `dwordCount` contiguous dwords fit in the pushbuffer and `GPFIFO`.
    /// @param dwordCount Number of dwords required (including method header).
    /// @return True when pushbuffer and `GPFIFO` capacity are sufficient.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-02
    [[nodiscard]] bool canWrite(size_t dwordCount) const noexcept
    {
        if ((dwordCount == 0U) || (dwordCount > (kPushRingDwords - m_used)))
            return false;
        return !m_hwBound || (m_gpUsed < (kGpFifoEntries - 1U));
    }

    /// @brief Append one Kepler incrementing method with `NOP` padding across wrap.
    /// @param subchannel Three-bit subchannel index `[0..7]`.
    /// @param methodByteOffset Four-byte aligned method offset.
    /// @param payload Payload dword span (`>= 1` dword).
    /// @return True when the method was queued cleanly.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-02
    bool appendMethod(
        uint8_t subchannel, uint16_t methodByteOffset, victorios::types::Span<const uint32_t> payload) noexcept
    {
        if ((payload.data() == nullptr) || (payload.size() == 0U) || (payload.size() >= kPushRingDwords))
            return false;
        uint32_t hdr = 0U;
        if (!encodeKeplerMethodHeader(subchannel, methodByteOffset, static_cast<uint16_t>(payload.size()), hdr))
            return false;
        const size_t total = payload.size() + 1U;
        const size_t tail  = kPushRingDwords - m_wptr;
        const size_t pad   = (total > tail) ? tail : 0U;
        if (!canWrite(total + pad))
            return false;
        for (size_t p = 0U; p < pad; ++p)
            pushRaw(kKeplerNopWord);
        const size_t startSlot = m_wptr;
        pushRaw(hdr);
        for (size_t i = 0U; i < payload.size(); ++i)
            pushRaw(payload[i]);
        recordGpFifo(startSlot, static_cast<uint32_t>(total));
        return true;
    }

    /// @brief Emit `NV906F_SEMAPHORE_A..D` releasing a 4-byte fence to `GPU` memory.
    /// @param outFence Receives the allocated monotonic fence sequence number.
    /// @return True when hardware backing is bound and the release packet was queued.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-05
    bool emitHardwareSemaphore(uint64_t& outFence) noexcept
    {
        outFence = 0ULL;
        if (!m_hwBound || (m_fenceGpuAddr == 0ULL) || (m_pendingCount >= kMaxInFlightFences)
            || (m_nextFence > 0xFFFFFFFFULL)) {
            return false;
        }
        const uint64_t seq      = m_nextFence;
        const uint32_t body[4U] = {
            static_cast<uint32_t>((m_fenceGpuAddr >> 32U) & 0xFFULL),
            static_cast<uint32_t>(m_fenceGpuAddr & 0xFFFFFFFFULL),
            static_cast<uint32_t>(seq & 0xFFFFFFFFULL),
            0x00000002U, // RELEASE | ONE_WORD (4 bytes within validated 8-byte slot)
        };
        if (!appendMethod(0U, 0x0010U, victorios::types::Span<const uint32_t>(body, 4U)))
            return false;
        const size_t tail         = (m_pendingHead + m_pendingCount) & (kMaxInFlightFences - 1U);
        m_pending[tail].seq       = seq;
        m_pending[tail].endWptr   = m_wptr;
        m_pending[tail].dwords    = m_uncommittedDwords;
        m_pending[tail].gpEntries = m_uncommittedGp;
        ++m_pendingCount;
        m_uncommittedDwords = 0U;
        m_uncommittedGp     = 0U;
        ++m_nextFence;
        outFence = seq;
        return true;
    }

    /// @brief Read the hardware semaphore writeback slot and reclaim ring capacity.
    /// @return Highest hardware-retired fence sequence number.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-05
    uint64_t pollHardwareFence() noexcept
    {
        if (m_hwBound && (m_hwFence != nullptr))
            retireTo(static_cast<uint64_t>(static_cast<uint32_t>(*m_hwFence)));
        return m_doneFence;
    }

    /// @brief Advance the completed fence watermark up to `completedFence` safely.
    /// @param completedFence Hardware-reported completed fence sequence number.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-02
    void retireTo(uint64_t completedFence) noexcept
    {
        if ((completedFence <= m_doneFence) || (completedFence == UINT64_MAX))
            return;
        if (m_hwBound && (completedFence >= m_nextFence))
            return;
        if (m_pendingCount > 0U) {
            if (completedFence >= m_nextFence)
                return;
            while (m_pendingCount > 0U) {
                const PendingFence& head = m_pending[m_pendingHead];
                if (head.seq > completedFence)
                    break;
                m_rptr        = head.endWptr;
                m_used        = (m_used >= head.dwords) ? (m_used - head.dwords) : 0U;
                m_gpUsed      = (m_gpUsed >= head.gpEntries) ? (m_gpUsed - head.gpEntries) : 0U;
                m_pendingHead = (m_pendingHead + 1U) & (kMaxInFlightFences - 1U);
                --m_pendingCount;
            }
            m_doneFence = completedFence;
            return;
        }
        if (!m_hwBound) {
            m_doneFence = completedFence;
            m_rptr      = m_wptr;
            m_used      = 0U;
            m_gpUsed    = 0U;
        }
    }

    /// @brief Return the current `GPFIFO` producer index (`GP_PUT`).
    /// @return Index in `[0..kGpFifoEntries)`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-02
    [[nodiscard]] uint32_t gpPutIndex() const noexcept
    {
        return static_cast<uint32_t>(m_gpPut);
    }

    /// @brief Return the current pushbuffer write pointer index.
    /// @return Dword index in `[0..kPushRingDwords)`.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-02
    [[nodiscard]] size_t writePointer() const noexcept
    {
        return m_wptr;
    }

    /// @brief Return the dword stored at pushbuffer slot `index`.
    /// @param index Zero-based slot index strictly below `kPushRingDwords`.
    /// @return Stored dword, or zero when out of bounds.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-02
    [[nodiscard]] uint32_t dwordAt(size_t index) const noexcept
    {
        if (index >= kPushRingDwords)
            return 0U;
        return (m_hwBound && (m_hwPush != nullptr)) ? m_hwPush[index] : m_dwords[index];
    }

    /// @brief Return the highest retired fence sequence number.
    /// @return Completed fence counter.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-02
    [[nodiscard]] uint64_t completedFence() const noexcept
    {
        return m_doneFence;
    }

private:
    /// @brief Check whether a 40-bit `GPU` address is non-zero and satisfies `alignMask`.
    /// @param addr Candidate `GPU` address.
    /// @param alignMask Power-of-two minus one alignment mask.
    /// @return True when valid and aligned within 40 bits.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-05
    static bool isAlignedGpuAddr(uint64_t addr, uint64_t alignMask) noexcept
    {
        return (addr != 0ULL) && ((addr & alignMask) == 0ULL) && ((addr & ~kKeplerGpuVaMask) == 0ULL);
    }

    /// @brief Validate alignment, 40-bit ceilings, and pairwise disjointness of `DMA` backing.
    /// @param b Candidate `ChannelRingBacking` structure.
    /// @return True when every hardware constraint passes.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-05
    static bool validateBacking(const ChannelRingBacking& b) noexcept
    {
        const uint64_t pushBytes   = static_cast<uint64_t>(kPushRingDwords) * sizeof(uint32_t);
        const uint64_t gpfifoBytes = static_cast<uint64_t>(kGpFifoEntries) * sizeof(GpFifoEntry);
        if ((b.pushVirt == nullptr) || (b.gpfifoVirt == nullptr) || (b.fenceVirt == nullptr))
            return false;
        if (!isAlignedGpuAddr(b.pushGpuAddr, 0xFFULL) || !isAlignedGpuAddr(b.gpfifoGpuAddr, 0x7FULL)
            || !isAlignedGpuAddr(b.fenceGpuAddr, 0x7ULL)) {
            return false;
        }
        return rangesDisjoint(b.pushGpuAddr, pushBytes, b.gpfifoGpuAddr, gpfifoBytes)
            && rangesDisjoint(b.pushGpuAddr, pushBytes, b.fenceGpuAddr, 8ULL)
            && rangesDisjoint(b.gpfifoGpuAddr, gpfifoBytes, b.fenceGpuAddr, 8ULL);
    }

    /// @brief Maximum tracked in-flight semaphore fence watermarks.
    static constexpr size_t kMaxInFlightFences = 16U;

    /// @brief Per-fence ring and `GPFIFO` consumption watermark entry.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-02
    struct PendingFence {
        /// @brief Issued monotonic fence sequence number.
        uint64_t seq { 0ULL };
        /// @brief Pushbuffer write pointer following the semaphore release.
        size_t endWptr { 0U };
        /// @brief Pushbuffer dwords consumed since the previous fence.
        size_t dwords { 0U };
        /// @brief `GPFIFO` entries consumed since the previous fence.
        size_t gpEntries { 0U };
    };

    /// @brief Write one dword at `m_wptr` and advance with power-of-two masking.
    /// @param value Dword value to append.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-02
    void pushRaw(uint32_t value) noexcept
    {
        m_dwords[m_wptr] = value;
        if (m_hwBound && (m_hwPush != nullptr))
            m_hwPush[m_wptr] = value;
        m_wptr = (m_wptr + 1U) & (kPushRingDwords - 1U);
        ++m_used;
        ++m_uncommittedDwords;
    }

    /// @brief Emit one `GPFIFO` entry referencing the appended pushbuffer slice.
    /// @param startSlot Starting dword index inside the pushbuffer ring.
    /// @param dwordCount Number of dwords to fetch.
    /// @satisfies VICTORIOS-DRV-GK107GL-003-05
    void recordGpFifo(size_t startSlot, uint32_t dwordCount) noexcept
    {
        if (!m_hwBound || (m_hwGpFifo == nullptr))
            return;
        GpFifoEntry entry {};
        const uint64_t gpuVa = m_pushGpuAddr + (static_cast<uint64_t>(startSlot) * sizeof(uint32_t));
        if (encodeGpFifoEntry(gpuVa, dwordCount, entry)) {
            m_hwGpFifo[m_gpPut].word0 = entry.word0;
            m_hwGpFifo[m_gpPut].word1 = entry.word1;
            m_gpPut                   = (m_gpPut + 1U) & (kGpFifoEntries - 1U);
            ++m_gpUsed;
            ++m_uncommittedGp;
        }
    }

    /// @brief Buffered pushbuffer dwords.
    uint32_t m_dwords[kPushRingDwords] {};
    /// @brief Circular queue of pending fence watermarks.
    PendingFence m_pending[kMaxInFlightFences] {};
    /// @brief Hardware-visible `DMA` pushbuffer pointer when bound.
    volatile uint32_t* m_hwPush { nullptr };
    /// @brief `GPU` address of the bound pushbuffer.
    uint64_t m_pushGpuAddr { 0ULL };
    /// @brief Hardware-visible `GPFIFO` descriptor ring pointer when bound.
    volatile GpFifoEntry* m_hwGpFifo { nullptr };
    /// @brief `GPU` address of the bound `GPFIFO` ring.
    uint64_t m_gpfifoGpuAddr { 0ULL };
    /// @brief Hardware-visible 64-bit semaphore writeback pointer when bound.
    volatile uint64_t* m_hwFence { nullptr };
    /// @brief `GPU` address of the bound semaphore slot.
    uint64_t m_fenceGpuAddr { 0ULL };
    /// @brief Consumer read pointer index.
    size_t m_rptr { 0U };
    /// @brief Producer write pointer index.
    size_t m_wptr { 0U };
    /// @brief Occupied dword count.
    size_t m_used { 0U };
    /// @brief Next `GPFIFO` producer index (`GP_PUT`).
    size_t m_gpPut { 0U };
    /// @brief Occupied `GPFIFO` descriptor count.
    size_t m_gpUsed { 0U };
    /// @brief Pushbuffer dwords written since the previous semaphore release.
    size_t m_uncommittedDwords { 0U };
    /// @brief `GPFIFO` descriptors written since the previous semaphore release.
    size_t m_uncommittedGp { 0U };
    /// @brief Head index of the pending fence watermark queue.
    size_t m_pendingHead { 0U };
    /// @brief Number of unretired fence watermarks in `m_pending`.
    size_t m_pendingCount { 0U };
    /// @brief Next monotonic fence sequence number.
    uint64_t m_nextFence { 1ULL };
    /// @brief Highest retired fence sequence number.
    uint64_t m_doneFence { 0ULL };
    /// @brief True when hardware `DMA` backing is bound.
    bool m_hwBound { false };
};

} // namespace gpu::nvidia::gk107gl
