#pragma once

#include "SyscallStubs.hpp"
#include "gpu/nvidia/gk107gl/Gk107glDriver.hpp"

#include <stdint.h>

namespace gpu::nvidia::gk107gl {

/// @brief Default Ring-3 capability slot holding `BAR0` `MMIO` registers.
/// @satisfies VICTORIOS-DRV-GK107GL-006-01
inline constexpr uint32_t kDefaultBar0MmioCapSlot = 3U;

/// @brief Default Ring-3 capability slot holding `BAR1` `VRAM` memory.
/// @satisfies VICTORIOS-DRV-GK107GL-006-01
inline constexpr uint32_t kDefaultBar1VramCapSlot = 4U;

/// @brief Default Ring-3 capability slot holding `BAR3` instance memory.
/// @satisfies VICTORIOS-DRV-GK107GL-006-01
inline constexpr uint32_t kDefaultBar3InstCapSlot = 5U;

/// @brief Ring-3 helper mapping capability-confined `GK107GL` `GPU` apertures.
/// @satisfies VICTORIOS-DRV-GK107GL-006-01
struct Ring3Gk107glAdapter final {
    /// @brief Map `BAR0` `MMIO`, `BAR1` `VRAM`, and `BAR3` instance capabilities safely.
    /// @param mmioVirt Target virtual address for `BAR0`.
    /// @param vramVirt Target virtual address for `BAR1`.
    /// @param instVirt Target virtual address for `BAR3`.
    /// @param outVramPhys Receives the physical base address of `BAR1`.
    /// @return True when all capabilities map and the physical query succeeds.
    /// @satisfies VICTORIOS-DRV-GK107GL-006-02
    static bool mapAndQuery(uint64_t mmioVirt, uint64_t vramVirt, uint64_t instVirt, uint64_t& outVramPhys) noexcept
    {
        outVramPhys            = 0ULL;
        const int64_t vramPhys = victorios::user::sysQueryFramePhys(kDefaultBar1VramCapSlot);
        if (vramPhys <= 0LL)
            return false;
        if (victorios::user::sysMapFrame(kDefaultBar0MmioCapSlot, mmioVirt, true) != 0LL)
            return false;
        if (victorios::user::sysMapFrame(kDefaultBar1VramCapSlot, vramVirt, true) != 0LL) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - rollback partial mapping
            (void)victorios::user::sysUnmapFrame(mmioVirt);
            return false;
        }
        if (victorios::user::sysMapFrame(kDefaultBar3InstCapSlot, instVirt, true) != 0LL) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - rollback partial mappings
            (void)victorios::user::sysUnmapFrame(vramVirt);
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - rollback partial mappings
            (void)victorios::user::sysUnmapFrame(mmioVirt);
            return false;
        }
        outVramPhys = static_cast<uint64_t>(vramPhys);
        return true;
    }
};

/// @brief Default Ring-3 `NVIDIA` `GK107GL` driver bound to volatile `MMIO`.
/// @satisfies VICTORIOS-DRV-GK107GL-006-02
using Ring3Gk107glController = Gk107glDriver<victorios::hal::VolatileMmio>;

} // namespace gpu::nvidia::gk107gl
