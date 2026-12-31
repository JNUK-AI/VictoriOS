// @esbmc-sources: userspace/drivers/ras/intel/xeon_iio_ras/src/XeonIioRasTypes.cpp
// @esbmc-extra-flags: --unwind 20
#include "ras/intel/xeon_iio_ras/XeonIioRasDriver.hpp"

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
    using namespace ras::intel::xeon_iio_ras;

    const uint32_t gferr = __VERIFIER_nondet_uint();
    const uint32_t gnerr = __VERIFIER_nondet_uint();
    const uint32_t vtd   = __VERIFIER_nondet_uint();
    const uint32_t aerU  = __VERIFIER_nondet_uint();
    const uint32_t aerC  = __VERIFIER_nondet_uint();

    const IioFaultSeverity sev = classifyIioSeverity(gferr, gnerr, vtd, aerU, aerC);
    const IioRootCause cause   = classifyIioRootCause(gferr, gnerr, vtd, aerU, aerC);
    if ((gferr == 0U) && (gnerr == 0U) && (vtd == 0U) && (aerU == 0U) && (aerC == 0U)) {
        assert(sev == IioFaultSeverity::None);
        assert(cause == IioRootCause::None);
    }
    if (gferr != 0U)
        assert(sev == IioFaultSeverity::Fatal);

    XeonIioRasDeviceInfo info {};
    assert(!probeXeonIioRasPci<MockBmcPci>(0U, 32U, 0U, info));
    assert(!probeXeonIioRasPci<MockBmcPci>(0U, 5U, 8U, info));

    XeonIioRasDriver<MockBmcMmio> drv;
    IioFaultAttribution report {};
    assert(!drv.isReady());
    assert(drv.captureAttribution(victorios::hal::PciBdf { 0U, 0U, 3U, 2U }, report) == IioRasStatus::NotReady);
    assert(drv.clearErrors(victorios::hal::PciBdf { 0U, 0U, 3U, 2U }, report) == IioRasStatus::NotReady);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
