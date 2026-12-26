// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 20
#include "victorios/libc/FenvOps.hpp"
#include "victorios/libc/MathOps.hpp"
#include "victorios/libc/Runtime.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);
extern "C" uint64_t __VERIFIER_nondet_ulong(void);

int main()
{
    using victorios::libc::FenvState;
    using victorios::libc::kFeAllExcep;
    using victorios::libc::kFeToNearest;
    using victorios::libc::kFeTowardZero;
    using victorios::libc::kMxcsrExcAll;
    using victorios::libc::kX87RoundShift;
    using victorios::libc::kX87RoundZero;

    // FenvOps rounding/exception bit masks stay disjoint and bounded.
    FenvState st {};
    const uint32_t symEx = __VERIFIER_nondet_uint();
    st.flags = symEx & kFeAllExcep;
    st.round = kFeTowardZero;
    assert((st.flags & ~kFeAllExcep) == 0U);
    assert(st.round == kFeTowardZero);
    assert(kFeToNearest == 0U);
    assert(kMxcsrExcAll == kFeAllExcep);
    assert(kX87RoundZero != kX87RoundShift);

    // MathOps bit-preserving absolute value and copysign invariants.
    const uint64_t symBits = __VERIFIER_nondet_ulong();
    const double symVal = victorios::libc::bitsToDouble(symBits);
    const double absVal = victorios::libc::fAbs(symVal);
    assert((victorios::libc::doubleToBits(absVal) & (1ULL << 63U)) == 0ULL);
    assert(victorios::libc::signBit(victorios::libc::copySign(1.0, -1.0)));
    assert(!victorios::libc::signBit(victorios::libc::copySign(1.0, 1.0)));

    // Runtime errno/TLS helper constants stay sane.
    assert(victorios::libc::kAtExitCapacity > 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
