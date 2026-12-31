#include "bosun/BosunBriefing.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();

int main()
{
    const bosun::HardwareBriefing b4 = bosun::buildHardwareBriefing(4096ULL, true, true, true, 512ULL);
    char buf[128] {};
    assert(bosun::formatBriefingText(b4, buf, sizeof(buf)) > 0U);
    assert(bosun::formatBriefingText(b4, nullptr, sizeof(buf)) == 0U);
    assert(bosun::formatBriefingText(b4, buf, 16U) == 0U);

    const uint8_t code = __VERIFIER_nondet_uchar() % 6U;
    assert(bosun::explainSecurityDenial(code) != nullptr);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
