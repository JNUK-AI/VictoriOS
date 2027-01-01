#include "victorios/sys/PledgePolicy.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    victorios::sys::PledgeState st {};
    const uint32_t m1 = __VERIFIER_nondet_uint();
    const uint32_t m2 = __VERIFIER_nondet_uint();
    assert(victorios::sys::narrowPledge(st, m1));
    assert(st.locked);
    const uint32_t afterFirst = st.allowedMask;
    const bool secondOk       = victorios::sys::narrowPledge(st, m2);
    assert((st.allowedMask & ~afterFirst) == 0U);
    if (!secondOk) {
        assert(st.allowedMask == afterFirst);
    }

    const uint32_t c1 = __VERIFIER_nondet_uint();
    assert(victorios::sys::attenuateCapCeiling(st, c1));
    assert((st.capRightsCeiling & ~c1) == 0U);
    assert(victorios::sys::attenuateCapCeiling(st, 0U));
    assert(st.capRightsCeiling == 0U);
    assert(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::Exit));
    assert(!victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::PortIo));
    assert(!victorios::sys::isSyscallAllowed(st, static_cast<victorios::abi::SyscallNumber>(999ULL)));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
