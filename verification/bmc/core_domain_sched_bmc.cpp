#include "victorios/sched/CoreDomainSched.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();

int main()
{
    victorios::sched::CorePairState pair {};
    const uint8_t d0 = static_cast<uint8_t>(__VERIFIER_nondet_uchar() % 5U);
    const uint8_t d1 = static_cast<uint8_t>(__VERIFIER_nondet_uchar() % 5U);
    const uint8_t s  = static_cast<uint8_t>(__VERIFIER_nondet_uchar() % 3U);

    const victorios::sched::SecurityDomain dom0 = static_cast<victorios::sched::SecurityDomain>(d0);
    const victorios::sched::SecurityDomain dom1 = static_cast<victorios::sched::SecurityDomain>(d1);

    (void)victorios::sched::markTaskDomain(pair, 0U, dom0);
    const bool ok = victorios::sched::markTaskDomain(pair, s, dom1);
    if (s > 1U) {
        assert(!ok);
    }
    assert(victorios::sched::canCoSchedule(pair.sibling0, pair.sibling1));

    const victorios::sched::SecurityDomain cands[2] {
        victorios::sched::SecurityDomain::UntrustedParser,
        victorios::sched::SecurityDomain::GeneralUser,
    };
    const size_t picked = victorios::sched::selectSafeSiblingTask(pair, 1U, cands, 2U);
    assert(picked < 2U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
