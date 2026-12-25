#include "victorios/libc/SyncOps.hpp"

#include <assert.h>

extern "C" int __VERIFIER_nondet_int(void);

using victorios::libc::isValidSyncClockId;
using victorios::libc::kMutexErrorCheck;
using victorios::libc::kMutexNormal;
using victorios::libc::kMutexRecursive;
using victorios::libc::kSyncErrInval;
using victorios::libc::MutexState;

int main()
{
    // 1. Only CLOCK_REALTIME (0) and CLOCK_MONOTONIC (1) are valid clockwait IDs.
    const int clk = __VERIFIER_nondet_int();
    assert(isValidSyncClockId(clk) == (clk == 0 || clk == 1));

    // 2. MutexState::init rejects invalid mutex types cleanly.
    MutexState mtx;
    const int mtype = __VERIFIER_nondet_int();
    if (mtype != kMutexNormal && mtype != kMutexRecursive && mtype != kMutexErrorCheck)
        assert(mtx.init(mtype) == kSyncErrInval);
    else
        assert(mtx.init(mtype) == 0);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
