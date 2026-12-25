// @esbmc-no-irep2-adjust
#include "victorios/libc/SpawnOps.hpp"

#include <assert.h>

extern "C" int __VERIFIER_nondet_int(void);

using victorios::libc::kMaxSpawnActions;
using victorios::libc::spawnAddChdir;
using victorios::libc::spawnAddFchdir;
using victorios::libc::SpawnFileActions;

int main()
{
    SpawnFileActions fa { };

    // Invalid chdir / fchdir inputs fail closed without mutating fa.count.
    assert(spawnAddChdir(fa, nullptr) == -1);
    assert(spawnAddChdir(fa, "") == -1);
    assert(fa.count == 0U);

    const int negFd = __VERIFIER_nondet_int();
    if (negFd < 0)
        assert(spawnAddFchdir(fa, negFd) == -1);
    assert(fa.count == 0U);

    // Valid chdir and fchdir record exact kinds and payloads.
    assert(spawnAddChdir(fa, "/bin") == 0);
    assert(fa.count == 1U && fa.items[0].kind == 3U && fa.items[0].path[0] == '/');

    assert(spawnAddFchdir(fa, 7) == 0);
    assert(fa.count == 2U && fa.items[1].kind == 4U && fa.items[1].fd == 7);

    // Full action list fails closed.
    fa.count = kMaxSpawnActions;
    assert(spawnAddChdir(fa, "/bin") == -1);
    assert(spawnAddFchdir(fa, 7) == -1);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
