#pragma once

#include "SyscallStubs.hpp"
#include "net/intel/i210/I210Driver.hpp"

#include <stdint.h>

namespace net::intel::i210 {

/// @brief Default Ring-3 capability slot holding the `I210` `MMIO` frame capability.
/// @satisfies VICTORIOS-DRV-I210-004-01
inline constexpr uint32_t kDefaultMmioCapSlot = 3U;

/// @brief Default Ring-3 capability slot holding the `I210` `DMA` frame capability.
/// @satisfies VICTORIOS-DRV-I210-004-01
inline constexpr uint32_t kDefaultDmaCapSlot = 4U;

/// @brief Ring-3 helper mapping capability-confined `I210` `MMIO` and `DMA` regions.
/// @satisfies VICTORIOS-DRV-I210-004-01
struct Ring3I210Adapter final {
    /// @brief Map `MMIO` and `DMA` capabilities and retrieve the `DMA` physical address.
    /// @param mmioVirt Target virtual address for `BAR0`.
    /// @param dmaVirt Target virtual address for the `DMA` pool.
    /// @param outDmaPhys Receives the physical base address of the `DMA` pool.
    /// @return True when both capabilities map and the physical query succeeds.
    /// @satisfies VICTORIOS-DRV-I210-004-02
    static bool mapAndQuery(uint64_t mmioVirt, uint64_t dmaVirt, uint64_t& outDmaPhys) noexcept
    {
        outDmaPhys            = 0ULL;
        const int64_t dmaPhys = victorios::user::sysQueryFramePhys(kDefaultDmaCapSlot);
        if (dmaPhys <= 0LL)
            return false;
        if (victorios::user::sysMapFrame(kDefaultMmioCapSlot, mmioVirt, true) != 0LL)
            return false;
        if (victorios::user::sysMapFrame(kDefaultDmaCapSlot, dmaVirt, true) != 0LL) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - rollback partial mapping
            (void)victorios::user::sysUnmapFrame(mmioVirt);
            return false;
        }
        outDmaPhys = static_cast<uint64_t>(dmaPhys);
        return true;
    }
};

/// @brief Default Ring-3 Intel `I210` controller bound to volatile `MMIO`.
/// @satisfies VICTORIOS-DRV-I210-004-02
using Ring3I210Controller = I210Driver<victorios::hal::VolatileMmio>;

} // namespace net::intel::i210
