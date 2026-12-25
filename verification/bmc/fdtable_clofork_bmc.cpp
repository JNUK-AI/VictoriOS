// @esbmc-no-irep2-adjust
#include "victorios/sys/FdTable.hpp"

#include <assert.h>

extern "C" bool __VERIFIER_nondet_bool(void);

using victorios::sys::FdEntry;
using victorios::sys::FdKind;
using victorios::sys::FdTable;

int main()
{
    FdTable parent;
    parent.initializeStdio();
    const int32_t keepFd = parent.allocate(FdEntry { FdKind::VfsFile, 10, 0ULL, 0U, false, false });
    const int32_t dropFd = parent.allocate(FdEntry { FdKind::VfsFile, 11, 0ULL, 0U, false, true });
    assert(keepFd == 3 && dropFd == 4);

    // cloneFrom must drop clofork descriptors and keep non-clofork descriptors.
    FdTable child;
    child.cloneFrom(parent);
    assert(child.getConst(keepFd) != nullptr);
    assert(child.getConst(dropFd) == nullptr);

    // dupFromWithFlags propagates symbolic cloexec and clofork flags accurately.
    const bool symCloexec = __VERIFIER_nondet_bool();
    const bool symClofork = __VERIFIER_nondet_bool();
    const int32_t dupFd = parent.dupFromWithFlags(keepFd, 10, symCloexec, symClofork);
    assert(dupFd == 10);
    const FdEntry* entry = parent.getConst(dupFd);
    assert(entry != nullptr && entry->cloexec == symCloexec && entry->clofork == symClofork);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
