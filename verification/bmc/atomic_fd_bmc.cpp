// @esbmc-no-irep2-adjust
#include "victorios/sys/FdTable.hpp"

#include <assert.h>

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

    // dup3 duplicates atomically with requested cloexec/clofork flags.
    assert(fds.dup3(src, 8, true, true) == 8);
    const FdEntry* e = fds.getConst(8);
    assert(e != nullptr && e->kind == FdKind::PipeRead && e->cloexec && e->clofork);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
    assert(false);
#endif
    return 0;
}
