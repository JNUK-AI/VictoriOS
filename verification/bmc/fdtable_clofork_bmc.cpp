// @esbmc-no-irep2-adjust
#include "victorios/sys/FdTable.hpp"

#include <assert.h>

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

    // dupFromWithFlags sets cloexec and clofork accurately on the new descriptor.
    const int32_t dupFd = parent.dupFromWithFlags(keepFd, 10, true, true);
    assert(dupFd == 10);
    const FdEntry* entry = parent.getConst(dupFd);
    assert(entry != nullptr && entry->cloexec && entry->clofork);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
    assert(false);
#endif
    return 0;
}
