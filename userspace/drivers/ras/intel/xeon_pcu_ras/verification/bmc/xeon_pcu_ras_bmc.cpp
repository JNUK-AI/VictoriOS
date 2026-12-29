// @esbmc-sources: userspace/drivers/ras/intel/xeon_pcu_ras/src/XeonPcuRasTypes.cpp
// @esbmc-extra-flags: --unwind 20
#include "ras/intel/xeon_pcu_ras/XeonPcuRasDriver.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);

namespace {

struct MockBmcPci {
    static uint32_t readDword(uint16_t) noexcept
    {
        return 0xFFFFFFFFU;
    }

    static void writeDword(uint16_t, uint32_t) noexcept {}
};

struct MockBmcMmio {
    static uint32_t read32(uintptr_t, uint32_t) noexcept
    {
        return 0U;
    }

    static void write32(uintptr_t, uint32_t, uint32_t) noexcept {}
};

} // namespace

int main()
{
    using namespace ras::intel::xeon_pcu_ras;

    const uint32_t errSrc = __VERIFIER_nondet_uint();
    PcuResetCause cause {};
    decodeMcaErrSrcLog(errSrc, cause);
    assert(cause.anyLatched == ((errSrc & 0xBC000000U) != 0U));
    if (cause.caterr)
        assert(cause.anyLatched);

    const uint32_t thermReg = __VERIFIER_nondet_uint();
    const uint32_t pwrReg   = __VERIFIER_nondet_uint();
    PcuThermalPowerFault tp {};
    decodeThermPowerStatus(thermReg, pwrReg, tp);
    assert(tp.thermTrip == ((thermReg & 1U) != 0U));
    assert(tp.powerLimitClipped == ((pwrReg & 1U) != 0U));

    XeonPcuDeviceInfo info {};
    assert(!probePcuPci<MockBmcPci>(0xFFU, 32U, 0U, info));
    assert(!probePcuPci<MockBmcPci>(0xFFU, 0x1EU, 8U, info));

    XeonPcuRasDriver<MockBmcMmio> drv;
    PcuFaultReport report {};
    assert(!drv.isReady());
    assert(drv.captureFaultReport(report) == PcuRasStatus::NotReady);
    assert(drv.clearErrSrcLog(0x80000000U) == PcuRasStatus::NotReady);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
