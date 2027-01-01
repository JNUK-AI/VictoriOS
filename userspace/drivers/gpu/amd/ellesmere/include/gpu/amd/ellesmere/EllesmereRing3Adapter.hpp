#pragma once

#include "SyscallStubs.hpp"
#include "gpu/amd/ellesmere/EllesmereDriver.hpp"

#include <stdint.h>

namespace gpu::amd::ellesmere {

/// @brief Default Ring-3 capability slot holding `BAR5` `MMIO` registers.
/// @satisfies VICTORIOS-DRV-ELLESMERE-006-01
inline constexpr uint32_t kDefaultMmioCapSlot = 3U;

/// @brief Default Ring-3 capability slot holding `BAR0` `VRAM` memory.
/// @satisfies VICTORIOS-DRV-ELLESMERE-006-01
inline constexpr uint32_t kDefaultVramCapSlot = 4U;

/// @brief Default Ring-3 capability slot holding `BAR2` doorbell memory.
/// @satisfies VICTORIOS-DRV-ELLESMERE-006-01
inline constexpr uint32_t kDefaultDoorbellCapSlot = 5U;

/// @brief Ring-3 helper mapping capability-confined `GPU` apertures.
/// @satisfies VICTORIOS-DRV-ELLESMERE-006-01
struct Ring3EllesmereAdapter final {
    /// @brief Map `BAR5` `MMIO` and `BAR0` `VRAM` capabilities cleanly.
    /// @param mmioVirt Target virtual address for `BAR5`.
    /// @param vramVirt Target virtual address for `BAR0`.
    /// @param outVramPhys Receives the physical base address of `BAR0`.
    /// @return True when both capabilities map and the physical query succeeds.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-006-02
    static bool mapAndQuery(uint64_t mmioVirt, uint64_t vramVirt, uint64_t& outVramPhys) noexcept
    {
        outVramPhys            = 0ULL;
        const int64_t vramPhys = victorios::user::sysQueryFramePhys(kDefaultVramCapSlot);
        if (vramPhys <= 0LL)
            return false;
        if (victorios::user::sysMapFrame(kDefaultMmioCapSlot, mmioVirt, true) != 0LL)
            return false;
        if (victorios::user::sysMapFrame(kDefaultVramCapSlot, vramVirt, true) != 0LL) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - rollback partial mapping
            (void)victorios::user::sysUnmapFrame(mmioVirt);
            return false;
        }
        outVramPhys = static_cast<uint64_t>(vramPhys);
        return true;
    }
};

/// @brief Default Ring-3 `AMD` Ellesmere driver bound to volatile `MMIO`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-006-02
using Ring3EllesmereController = EllesmereDriver<victorios::hal::VolatileMmio>;

} // namespace gpu::amd::ellesmere
