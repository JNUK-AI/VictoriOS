#include "gpu/nvidia/gk107gl/Gk107glMm.hpp"

namespace gpu::nvidia::gk107gl {

/// @satisfies VICTORIOS-DRV-GK107GL-002-03
bool isValidMmioOffset(uint32_t byteOffset) noexcept
{
    return ((byteOffset & 0x3U) == 0U) && (byteOffset <= (kBar0MmioBytes - 4U));
}

/// @satisfies VICTORIOS-DRV-GK107GL-002-03
bool encodeKeplerPte(uint64_t physAddr, uint64_t flags, uint64_t& outPte) noexcept
{
    outPte = 0ULL;
    if (((physAddr & 0xFFFULL) != 0ULL) || ((physAddr & ~kKeplerGpuVaMask) != 0ULL))
        return false;
    constexpr uint64_t kAllowedFlags
        = kPtePresent | kPteSupervisor | kPteReadOnly | kPteTargetSysmem | kPteTargetNonCoh | kPteVolatile;
    if ((flags & ~kAllowedFlags) != 0ULL)
        return false;
    const uint64_t physField = (physAddr >> kPtePhysShift) & kPtePhysFieldMask;
    outPte                   = physField | flags;
    return true;
}

/// @satisfies VICTORIOS-DRV-GK107GL-002-03
uint64_t decodeKeplerPtePhys(uint64_t pte) noexcept
{
    return (pte & kPtePhysFieldMask) << kPtePhysShift;
}

/// @satisfies VICTORIOS-DRV-GK107GL-002-03
bool VramCarveOutAllocator::configure(
    uint64_t totalVramBytes, uint64_t gopReserveBytes, uint64_t channelReserveBytes) noexcept
{
    m_totalBytes                  = 0ULL;
    m_channelBase                 = 0ULL;
    m_generalBase                 = 0ULL;
    m_cursor                      = 0ULL;
    const uint64_t gopAligned     = (gopReserveBytes + 0xFFFULL) & ~0xFFFULL;
    const uint64_t channelAligned = (channelReserveBytes + 0xFFFULL) & ~0xFFFULL;
    if ((gopAligned < gopReserveBytes) || (channelAligned < channelReserveBytes))
        return false;
    if ((gopAligned > totalVramBytes) || (channelAligned > (totalVramBytes - gopAligned)))
        return false;
    m_totalBytes  = totalVramBytes;
    m_channelBase = gopAligned;
    m_generalBase = gopAligned + channelAligned;
    m_cursor      = m_generalBase;
    return true;
}

/// @satisfies VICTORIOS-DRV-GK107GL-002-03
bool VramCarveOutAllocator::allocate(uint64_t byteCount, uint64_t& outOffset) noexcept
{
    outOffset = 0ULL;
    if (byteCount == 0ULL)
        return false;
    const uint64_t aligned = (byteCount + 0xFFFULL) & ~0xFFFULL;
    if ((aligned < byteCount) || (aligned > (m_totalBytes - m_cursor)))
        return false;
    outOffset = m_cursor;
    m_cursor += aligned;
    return true;
}

/// @satisfies VICTORIOS-DRV-GK107GL-002-03
uint64_t VramCarveOutAllocator::generalBase() const noexcept
{
    return m_generalBase;
}

/// @satisfies VICTORIOS-DRV-GK107GL-002-03
uint64_t VramCarveOutAllocator::cursor() const noexcept
{
    return m_cursor;
}

/// @satisfies VICTORIOS-DRV-GK107GL-002-08
bool encodeKeplerPde(uint64_t smallPtPhys, KeplerMemTarget target, uint8_t sizeCode, KeplerPde& outPde) noexcept
{
    outPde.word0 = 0U;
    outPde.word1 = 0U;
    if ((target == KeplerMemTarget::None) || (sizeCode > 3U))
        return false;
    if (((smallPtPhys & 0xFFFULL) != 0ULL) || ((smallPtPhys & ~kKeplerGpuVaMask) != 0ULL))
        return false;
    const uint32_t addrField = static_cast<uint32_t>((smallPtPhys >> kPtePhysShift) & kPtePhysFieldMask);
    const uint32_t sizeBits  = static_cast<uint32_t>(sizeCode) << 2U;
    outPde.word1             = addrField | sizeBits | static_cast<uint32_t>(target);
    return true;
}

/// @satisfies VICTORIOS-DRV-GK107GL-002-08
uint64_t decodeKeplerPdeSmallPtPhys(const KeplerPde& pde) noexcept
{
    return (static_cast<uint64_t>(pde.word1) & kPtePhysFieldMask) << kPtePhysShift;
}

} // namespace gpu::nvidia::gk107gl
