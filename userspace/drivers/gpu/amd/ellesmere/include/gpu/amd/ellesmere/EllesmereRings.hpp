#pragma once

#include "gpu/amd/ellesmere/EllesmereTypes.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace gpu::amd::ellesmere {

/// @brief `PM4` packet type 3 discriminator shifted into bits `[31:30]`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-01
inline constexpr uint32_t kPm4Type3 = 3U << 30U;

/// @brief `PM4` Type-3 `NOP` opcode used for wrap padding.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-01
inline constexpr uint8_t kPkt3Nop = 0x10U;

/// @brief `PM4` Type-3 `DISPATCH_DIRECT` opcode for compute launches.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-01
inline constexpr uint8_t kPkt3DispatchDirect = 0x15U;

/// @brief `PM4` Type-3 `RELEASE_MEM` opcode emitting end-of-pipe fences.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-01
inline constexpr uint8_t kPkt3ReleaseMem = 0x49U;

/// @brief `PM4` Type-3 `SET_SH_REG` opcode programming shader registers.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-01
inline constexpr uint8_t kPkt3SetShReg = 0x76U;

/// @brief Power-of-two dword capacity of one freestanding command ring.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-01
inline constexpr size_t kCommandRingDwords = 64U;

/// @brief Encode a `PM4` Type-3 packet header from opcode and body dword count.
/// @param opcode Eight-bit `PM4` Type-3 opcode.
/// @param bodyDwords Number of payload dwords following the header (`1..16384`).
/// @param outHeader Receives the encoded 32-bit packet header.
/// @return True when `bodyDwords` fits the 14-bit count field.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
inline bool encodePm4Type3Header(uint8_t opcode, uint16_t bodyDwords, uint32_t& outHeader) noexcept
{
    outHeader = 0U;
    if ((bodyDwords == 0U) || (bodyDwords > 16384U))
        return false;
    const uint32_t countField = (static_cast<uint32_t>(bodyDwords) - 1U) & 0x3FFFU;
    outHeader                 = kPm4Type3 | (countField << 16U) | (static_cast<uint32_t>(opcode) << 8U);
    return true;
}

/// @brief Bounded power-of-two command ring supporting `PM4` wrapping and `EOP` fences.
/// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
class EllesmereCommandRing final {
public:
    /// @brief Construct an empty command ring with zeroed storage.
    constexpr EllesmereCommandRing() noexcept = default;

    /// @brief Reset ring pointers and clear all buffered dwords.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    void reset() noexcept
    {
        for (size_t i = 0U; i < kCommandRingDwords; ++i) {
            m_dwords[i] = 0U;
            if (m_hwBound && (m_hwRing != nullptr))
                m_hwRing[i] = 0U;
        }
        if (m_hwBound && (m_hwFence != nullptr))
            *m_hwFence = 0ULL;
        for (size_t i = 0U; i < kMaxInFlightFences; ++i) {
            m_pending[i].seq     = 0ULL;
            m_pending[i].endWptr = 0U;
            m_pending[i].dwords  = 0U;
        }
        m_rptr              = 0U;
        m_wptr              = 0U;
        m_used              = 0U;
        m_uncommittedDwords = 0U;
        m_pendingHead       = 0U;
        m_pendingCount      = 0U;
        m_nextFence         = 1ULL;
        m_doneFence         = 0ULL;
    }

    /// @brief Bind a hardware-visible `DMA` ring buffer and `64`-bit writeback fence slot.
    /// @param ringVirt Mapped virtual pointer to `kCommandRingDwords` `DMA` dwords.
    /// @param ringGpuAddr `256`-byte aligned `GPU` physical or virtual address of `ringVirt`.
    /// @param fenceVirt Mapped virtual pointer to an `8`-byte writeback fence word.
    /// @param fenceGpuAddr `8`-byte aligned `GPU` address of `fenceVirt`.
    /// @return True when addresses are aligned, non-zero, and disjoint.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-05
    bool bindHardware( // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores non-const DMA pointers
        volatile uint32_t* ringVirt, uint64_t ringGpuAddr, volatile uint64_t* fenceVirt, uint64_t fenceGpuAddr) noexcept
    {
        const uint64_t ringBytes = static_cast<uint64_t>(kCommandRingDwords) * sizeof(uint32_t);
        if ((ringVirt == nullptr) || (fenceVirt == nullptr))
            return false;
        if ((ringGpuAddr == 0ULL) || ((ringGpuAddr & 0xFFULL) != 0ULL) || (ringGpuAddr + ringBytes < ringGpuAddr))
            return false;
        if ((fenceGpuAddr == 0ULL) || ((fenceGpuAddr & 0x7ULL) != 0ULL) || (fenceGpuAddr + 8ULL < fenceGpuAddr))
            return false;
        const bool disjoint = ((fenceGpuAddr + 8ULL) <= ringGpuAddr) || ((ringGpuAddr + ringBytes) <= fenceGpuAddr);
        if (!disjoint)
            return false;
        m_hwRing       = ringVirt;
        m_ringGpuAddr  = ringGpuAddr;
        m_hwFence      = fenceVirt;
        m_fenceGpuAddr = fenceGpuAddr;
        m_hwBound      = true;
        reset();
        return true;
    }

    /// @brief Detach any hardware-visible `DMA` ring and fence writeback binding.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-05
    void resetHardwareBinding() noexcept
    {
        m_hwRing       = nullptr;
        m_ringGpuAddr  = 0ULL;
        m_hwFence      = nullptr;
        m_fenceGpuAddr = 0ULL;
        m_hwBound      = false;
        reset();
    }

    /// @brief Report whether a hardware-visible `DMA` ring and writeback fence are bound.
    /// @return True after `bindHardware()` succeeds and before `resetHardwareBinding()`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-05
    bool isHardwareBound() const noexcept
    {
        return m_hwBound;
    }

    /// @brief Return free dword capacity currently available in the ring.
    /// @return Number of unoccupied dwords in `[0..kCommandRingDwords]`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-05
    size_t freeDwords() const noexcept
    {
        return kCommandRingDwords - m_used;
    }

    /// @brief Report whether `dwordCount` contiguous dwords fit in the ring.
    /// @param dwordCount Number of dwords required (including header).
    /// @return True when free capacity is sufficient.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    bool canWrite(size_t dwordCount) const noexcept
    {
        return (dwordCount > 0U) && (dwordCount <= (kCommandRingDwords - m_used));
    }

    /// @brief Append one `PM4` Type-3 packet with `NOP` padding across ring wrap.
    /// @param opcode Eight-bit `PM4` Type-3 opcode.
    /// @param payload Payload dword span (`>= 1` dword).
    /// @return True when the packet was queued cleanly.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    bool appendPacket(uint8_t opcode, victorios::types::Span<const uint32_t> payload) noexcept
    {
        if ((payload.data() == nullptr) || (payload.size() == 0U) || (payload.size() >= kCommandRingDwords))
            return false;
        uint32_t hdr = 0U;
        if (!encodePm4Type3Header(opcode, static_cast<uint16_t>(payload.size()), hdr))
            return false;
        const size_t total = payload.size() + 1U;
        const size_t tail  = kCommandRingDwords - m_wptr;
        const size_t pad   = (total > tail) ? tail : 0U;
        if (!canWrite(total + pad))
            return false;
        for (size_t p = 0U; p < pad; ++p)
            pushRaw(kPm4Type3 | (static_cast<uint32_t>(kPkt3Nop) << 8U));
        pushRaw(hdr);
        for (size_t i = 0U; i < payload.size(); ++i)
            pushRaw(payload[i]);
        return true;
    }

    /// @brief Emit a `RELEASE_MEM` packet allocating the next monotonic 64-bit `EOP` fence.
    /// @param outFence Receives the allocated fence sequence number.
    /// @return True when the fence packet was appended cleanly.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    bool emitFence(uint64_t& outFence) noexcept
    {
        outFence = 0ULL;
        if ((m_pendingCount >= kMaxInFlightFences) || (m_nextFence == UINT64_MAX))
            return false;
        const uint64_t seq      = m_nextFence;
        const uint32_t body[2U] = { static_cast<uint32_t>(seq & 0xFFFFFFFFULL), static_cast<uint32_t>(seq >> 32U) };
        if (!appendPacket(kPkt3ReleaseMem, victorios::types::Span<const uint32_t>(body, 2U)))
            return false;
        recordPendingFence(seq);
        ++m_nextFence;
        outFence = seq;
        return true;
    }

    /// @brief Emit a `RELEASE_MEM` packet writing a `64`-bit fence directly to `GPU` memory.
    /// @param outFence Receives the allocated fence sequence number.
    /// @return True when hardware backing is bound and the packet was queued.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-05
    bool emitHardwareFence(uint64_t& outFence) noexcept
    {
        outFence = 0ULL;
        if (!m_hwBound || (m_fenceGpuAddr == 0ULL) || (m_pendingCount >= kMaxInFlightFences)
            || (m_nextFence == UINT64_MAX)) {
            return false;
        }
        const uint64_t seq      = m_nextFence;
        const uint32_t body[6U] = {
            0x00000028U, // CACHE_FLUSH_AND_INV_TS_EVENT | EVENT_INDEX(5)
            0x00000002U, // DATA_SEL = 64-bit immediate, DST_SEL = mem
            static_cast<uint32_t>(m_fenceGpuAddr & 0xFFFFFFFFULL),
            static_cast<uint32_t>(m_fenceGpuAddr >> 32U),
            static_cast<uint32_t>(seq & 0xFFFFFFFFULL),
            static_cast<uint32_t>(seq >> 32U),
        };
        if (!appendPacket(kPkt3ReleaseMem, victorios::types::Span<const uint32_t>(body, 6U)))
            return false;
        recordPendingFence(seq);
        ++m_nextFence;
        outFence = seq;
        return true;
    }

    /// @brief Read the hardware writeback fence slot and reclaim completed ring capacity.
    /// @return Highest hardware-retired fence sequence number.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-05
    uint64_t pollHardwareFence() noexcept
    {
        if (m_hwBound && (m_hwFence != nullptr))
            retireTo(*m_hwFence);
        return m_doneFence;
    }

    /// @brief Advance the completed fence watermark up to `completedFence` without dropping live packets.
    /// @param completedFence Hardware-reported completed fence sequence number.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    void retireTo(uint64_t completedFence) noexcept
    {
        if ((completedFence <= m_doneFence) || (completedFence >= m_nextFence) || (completedFence == UINT64_MAX))
            return;
        while (m_pendingCount > 0U) {
            const PendingFence& head = m_pending[m_pendingHead];
            if (head.seq > completedFence)
                break;
            m_rptr        = head.endWptr;
            m_used        = (m_used >= head.dwords) ? (m_used - head.dwords) : 0U;
            m_pendingHead = (m_pendingHead + 1U) & (kMaxInFlightFences - 1U);
            --m_pendingCount;
        }
        m_doneFence = completedFence;
    }

    /// @brief Return the current write pointer index.
    /// @return Dword index in `[0..kCommandRingDwords)`.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    size_t writePointer() const noexcept
    {
        return m_wptr;
    }

    /// @brief Return the dword stored at ring slot `index`.
    /// @param index Zero-based slot index strictly below `kCommandRingDwords`.
    /// @return Stored dword, or zero when out of bounds.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    uint32_t dwordAt(size_t index) const noexcept
    {
        if (index >= kCommandRingDwords)
            return 0U;
        return (m_hwBound && (m_hwRing != nullptr)) ? m_hwRing[index] : m_dwords[index];
    }

    /// @brief Return the highest retired fence sequence number.
    /// @return Completed fence counter.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    uint64_t completedFence() const noexcept
    {
        return m_doneFence;
    }

private:
    /// @brief Maximum tracked in-flight fence watermarks (power of two).
    static constexpr size_t kMaxInFlightFences = 16U;

    /// @brief Per-fence ring consumption watermark entry.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    struct PendingFence {
        /// @brief Issued monotonic fence sequence number.
        uint64_t seq { 0ULL };
        /// @brief Ring write pointer immediately following the fence packet.
        size_t endWptr { 0U };
        /// @brief Total ring dwords consumed since the previous fence.
        size_t dwords { 0U };
    };

    /// @brief Record the ring watermark covering `seq` and reset uncommitted count.
    /// @param seq Issued monotonic fence sequence number.
    void recordPendingFence(uint64_t seq) noexcept
    {
        const size_t tail       = (m_pendingHead + m_pendingCount) & (kMaxInFlightFences - 1U);
        m_pending[tail].seq     = seq;
        m_pending[tail].endWptr = m_wptr;
        m_pending[tail].dwords  = m_uncommittedDwords;
        ++m_pendingCount;
        m_uncommittedDwords = 0U;
    }

    /// @brief Write one dword at `m_wptr` and advance with power-of-two masking.
    /// @param value Dword value to append.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    void pushRaw(uint32_t value) noexcept
    {
        m_dwords[m_wptr] = value;
        if (m_hwBound && (m_hwRing != nullptr))
            m_hwRing[m_wptr] = value;
        m_wptr = (m_wptr + 1U) & (kCommandRingDwords - 1U);
        ++m_used;
        ++m_uncommittedDwords;
    }

    /// @brief Buffered command ring dwords.
    uint32_t m_dwords[kCommandRingDwords] {};
    /// @brief Circular queue of pending fence watermarks.
    PendingFence m_pending[kMaxInFlightFences] {};
    /// @brief Hardware-visible `DMA` ring pointer when bound.
    volatile uint32_t* m_hwRing { nullptr };
    /// @brief `GPU` address of the bound hardware ring.
    uint64_t m_ringGpuAddr { 0ULL };
    /// @brief Hardware-visible `64`-bit writeback fence pointer when bound.
    volatile uint64_t* m_hwFence { nullptr };
    /// @brief `GPU` address of the bound writeback fence slot.
    uint64_t m_fenceGpuAddr { 0ULL };
    /// @brief Consumer read pointer index.
    size_t m_rptr { 0U };
    /// @brief Producer write pointer index.
    size_t m_wptr { 0U };
    /// @brief Occupied dword count.
    size_t m_used { 0U };
    /// @brief Dwords written since the previous issued fence.
    size_t m_uncommittedDwords { 0U };
    /// @brief Head index of the pending fence watermark queue.
    size_t m_pendingHead { 0U };
    /// @brief Number of unretired fence watermarks in `m_pending`.
    size_t m_pendingCount { 0U };
    /// @brief Next monotonic fence sequence number.
    uint64_t m_nextFence { 1ULL };
    /// @brief Highest retired fence sequence number.
    uint64_t m_doneFence { 0ULL };
    /// @brief True when a hardware-visible ring and fence are bound.
    bool m_hwBound { false };
};

} // namespace gpu::amd::ellesmere
