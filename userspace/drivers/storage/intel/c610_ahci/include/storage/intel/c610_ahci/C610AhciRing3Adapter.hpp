#pragma once

#include "SyscallStubs.hpp"
#include "storage/intel/c610_ahci/C610AhciDriver.hpp"

#include <stdint.h>

namespace storage::intel::c610_ahci {

/// @brief Default Ring-3 capability slot holding the `AHCI` `MMIO` frame capability.
/// @satisfies VICTORIOS-DRV-C610AHCI-004-01
inline constexpr uint32_t kDefaultMmioCapSlot = 3U;

/// @brief Default Ring-3 capability slot holding the `AHCI` `DMA` frame capability.
/// @satisfies VICTORIOS-DRV-C610AHCI-004-01
inline constexpr uint32_t kDefaultDmaCapSlot = 4U;

/// @brief Ring-3 helper mapping capability-confined `AHCI` `MMIO` and `DMA` regions.
/// @satisfies VICTORIOS-DRV-C610AHCI-004-01
struct Ring3C610AhciAdapter final {
    /// @brief Map `MMIO` and `DMA` capabilities and retrieve the `DMA` physical address.
    /// @param mmioVirt Target user virtual address for `ABAR`.
    /// @param dmaVirt Target user virtual address for the contiguous `DMA` buffer.
    /// @param outDmaPhys Receives the physical base address of the mapped `DMA` buffer.
    /// @return True when both capabilities map and the physical query succeeds.
    /// @satisfies VICTORIOS-DRV-C610AHCI-004-02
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

/// @brief Default Ring-3 Intel C610/X99 `AHCI` controller bound to volatile `MMIO`.
/// @satisfies VICTORIOS-DRV-C610AHCI-004-02
using Ring3C610AhciController = C610AhciDriver<victorios::hal::VolatileMmio>;

} // namespace storage::intel::c610_ahci
