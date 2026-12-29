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
        for (size_t i = 0U; i < kCommandRingDwords; ++i)
            m_dwords[i] = 0U;
        m_rptr      = 0U;
        m_wptr      = 0U;
        m_used      = 0U;
        m_nextFence = 1ULL;
        m_doneFence = 0ULL;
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
        outFence                = 0ULL;
        const uint64_t seq      = m_nextFence;
        const uint32_t body[2U] = { static_cast<uint32_t>(seq & 0xFFFFFFFFULL), static_cast<uint32_t>(seq >> 32U) };
        if (!appendPacket(kPkt3ReleaseMem, victorios::types::Span<const uint32_t>(body, 2U)))
            return false;
        ++m_nextFence;
        outFence = seq;
        return true;
    }

    /// @brief Advance the completed fence watermark and drain ring occupancy.
    /// @param completedFence Hardware-reported completed fence sequence number.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    void retireTo(uint64_t completedFence) noexcept
    {
        if (completedFence > m_doneFence) {
            m_doneFence = completedFence;
            m_rptr      = m_wptr;
            m_used      = 0U;
        }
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
        return (index < kCommandRingDwords) ? m_dwords[index] : 0U;
    }

    /// @brief Return the highest retired fence sequence number.
    /// @return Completed fence counter.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    uint64_t completedFence() const noexcept
    {
        return m_doneFence;
    }

private:
    /// @brief Write one dword at `m_wptr` and advance with power-of-two masking.
    /// @param value Dword value to append.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-003-02
    void pushRaw(uint32_t value) noexcept
    {
        m_dwords[m_wptr] = value;
        m_wptr           = (m_wptr + 1U) & (kCommandRingDwords - 1U);
        ++m_used;
    }

    /// @brief Buffered command ring dwords.
    uint32_t m_dwords[kCommandRingDwords] {};
    /// @brief Consumer read pointer index.
    size_t m_rptr { 0U };
    /// @brief Producer write pointer index.
    size_t m_wptr { 0U };
    /// @brief Occupied dword count.
    size_t m_used { 0U };
    /// @brief Next monotonic fence sequence number.
    uint64_t m_nextFence { 1ULL };
    /// @brief Highest retired fence sequence number.
    uint64_t m_doneFence { 0ULL };
};

} // namespace gpu::amd::ellesmere
