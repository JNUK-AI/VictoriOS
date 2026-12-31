// @esbmc-sources: userspace/drivers/ras/intel/xeon_imc_edac/src/XeonImcEdacTypes.cpp
// @esbmc-extra-flags: --unwind 20
#include "ras/intel/xeon_imc_edac/XeonImcEdacDriver.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);
extern "C" uint64_t __VERIFIER_nondet_ulong(void);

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
    using namespace ras::intel::xeon_imc_edac;

    const uint32_t tad  = __VERIFIER_nondet_uint();
    const uint64_t phys = __VERIFIER_nondet_ulong();
    uint8_t ch          = 0U;
    if (decodeTadChannel(tad, phys, ch))
        assert(ch < kMaxImcChannels);

    const uint32_t reg = __VERIFIER_nondet_uint();
    uint16_t evenCnt   = 0U;
    uint16_t oddCnt    = 0U;
    bool ovf           = false;
    decodeCorrErrCnt(reg, evenCnt, oddCnt, ovf);
    assert(evenCnt <= 0x7FFFU);
    assert(oddCnt <= 0x7FFFU);
    assert(ovf == ((reg & 0x80008000U) != 0U));

    uint8_t tempC  = 0U;
    bool overTemp  = false;
    bool throttled = false;
    decodeDimmTempStatus(reg, tempC, overTemp, throttled);
    assert(overTemp == ((reg & (1U << 16U)) != 0U));
    assert(throttled == ((reg & (1U << 17U)) != 0U));

    ImcChannelInfo info {};
    assert(!probeImcChannelPci<MockBmcPci>(0xFFU, 32U, 2U, info));
    assert(!probeImcChannelPci<MockBmcPci>(0xFFU, 0x14U, 8U, info));

    XeonImcEdacDriver<MockBmcMmio> drv;
    ImcFaultReport report {};
    assert(!drv.isReady());
    assert(drv.readChannelReport(info, report) == ImcEdacStatus::NotReady);
    assert(drv.clearChannelCounters(info) == ImcEdacStatus::NotReady);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
