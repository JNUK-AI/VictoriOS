#include "victorios/arch/CetPkuMitigations.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();
extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    const uint32_t ebx                            = __VERIFIER_nondet_uint();
    const uint32_t ecx                            = __VERIFIER_nondet_uint();
    const uint32_t edx                            = __VERIFIER_nondet_uint();
    const victorios::arch::CpuMitigationCaps caps = victorios::arch::detectCpuMitigations(ebx, ecx, edx);

    uint64_t cr4Mask      = 0ULL;
    const uint64_t cetMsr = victorios::arch::buildCetConfig(caps, true, true, cr4Mask);
    if (!caps.cetShstk && !caps.cetIbt) {
        assert(cetMsr == 0ULL && cr4Mask == 0ULL);
    }

    const uint64_t specCtrl = victorios::arch::computeSpecCtrlMsr(caps, true);
    if (!caps.ibrs && !caps.stibp) {
        assert(specCtrl == 0ULL);
    }

    uint32_t pkru       = __VERIFIER_nondet_uint();
    const uint8_t keyId = static_cast<uint8_t>(__VERIFIER_nondet_uchar() % 20U);
    const bool updated  = victorios::arch::applyPkruKey(pkru, keyId, true, false);
    assert(updated == (keyId < 16U));
    if (updated) {
        const uint32_t slot = (pkru >> (static_cast<uint32_t>(keyId) * 2U)) & 0x3U;
        assert(slot == 0x1U);
    }

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
