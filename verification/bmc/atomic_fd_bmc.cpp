// @esbmc-no-irep2-adjust
#include "victorios/sys/FdTable.hpp"

#include <assert.h>

extern "C" bool __VERIFIER_nondet_bool(void);

using victorios::sys::FdEntry;
using victorios::sys::FdKind;
using victorios::sys::FdTable;
using victorios::sys::kMaxFds;

int main()
{
    FdTable fds;
    fds.initializeStdio();
    const int32_t src = fds.allocate(FdEntry { FdKind::PipeRead, 5, 0ULL, 0U, false, false });
    assert(src == 3);

    // dup3 rejects equal source/destination and out-of-range targets.
    assert(fds.dup3(src, src, true, false) == -1);
    assert(fds.dup3(src, -1, true, true) == -1);
    assert(fds.dup3(src, static_cast<int32_t>(kMaxFds), true, true) == -1);
    assert(fds.dup3(src, static_cast<int32_t>(kMaxFds + 10U), true, true) == -1);

    // dup3 duplicates atomically with symbolic cloexec/clofork flags.
    const bool symCloexec = __VERIFIER_nondet_bool();
    const bool symClofork = __VERIFIER_nondet_bool();
    assert(fds.dup3(src, 8, symCloexec, symClofork) == 8);
    const FdEntry* e = fds.getConst(8);
    assert(e != nullptr && e->kind == FdKind::PipeRead && e->cloexec == symCloexec
        && e->clofork == symClofork);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
