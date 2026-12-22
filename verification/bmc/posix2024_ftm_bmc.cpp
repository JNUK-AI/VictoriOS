#include "../../libc/include/features.h"

#include <assert.h>
#include <stdint.h>

#ifndef _POSIX_C_SOURCE
#error "_POSIX_C_SOURCE must default to 202405L"
#endif
#ifndef _XOPEN_SOURCE
#error "_XOPEN_SOURCE must default to 800"
#endif

static_assert(_POSIX_C_SOURCE == 202405L, "POSIX.1-2024 feature-test macro required");
static_assert(_XOPEN_SOURCE == 800, "XSI Issue 8 feature-test macro required");

extern "C" uint32_t __VERIFIER_nondet_uint(void);

int main()
{
    assert(_POSIX_C_SOURCE == 202405L);
    assert(_XOPEN_SOURCE == 800);
    const uint32_t symVer = __VERIFIER_nondet_uint();
    if (symVer < _POSIX_C_SOURCE)
        assert(symVer < 202405L);
#ifdef VICTORIOS_BMC_VACUITY_PROBE
    assert(false);
#endif
    return 0;
}
