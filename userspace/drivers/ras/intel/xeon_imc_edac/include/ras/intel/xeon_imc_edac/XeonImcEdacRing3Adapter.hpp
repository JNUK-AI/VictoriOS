#pragma once

#include "SyscallStubs.hpp"
#include "ras/intel/xeon_imc_edac/XeonImcEdacDriver.hpp"

#include <stdint.h>

namespace ras::intel::xeon_imc_edac {

/// @brief Default Ring-3 capability slot holding the mapped uncore `ECAM` window.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-003-01
inline constexpr uint32_t kDefaultEcamCapSlot = 3U;

/// @brief Ring-3 helper mapping the capability-confined `ECAM` aperture.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-003-01
struct Ring3XeonImcEdacAdapter final {
    /// @brief Query and map the uncore `ECAM` capability frame into Ring-3 virtual space.
    /// @param ecamVirt Target virtual base address for the `ECAM` mapping.
    /// @param outPhys Receives the physical base address of the capability frame.
    /// @param writable True only when the capability grants write access.
    /// @return True when query and map syscalls succeed.
    /// @satisfies VICTORIOS-DRV-XEONIMCEDAC-003-01
    static bool mapEcam(uint64_t ecamVirt, uint64_t& outPhys, bool writable = false) noexcept
    {
        outPhys            = 0ULL;
        const int64_t phys = victorios::user::sysQueryFramePhys(kDefaultEcamCapSlot);
        if (phys <= 0LL)
            return false;
        if (victorios::user::sysMapFrame(kDefaultEcamCapSlot, ecamVirt, writable) != 0LL)
            return false;
        outPhys = static_cast<uint64_t>(phys);
        return true;
    }
};

/// @brief Default Ring-3 `IMC` `EDAC` driver bound to volatile `MMIO`.
/// @satisfies VICTORIOS-DRV-XEONIMCEDAC-003-02
using Ring3XeonImcEdacController = XeonImcEdacDriver<victorios::hal::VolatileMmio>;

} // namespace ras::intel::xeon_imc_edac
