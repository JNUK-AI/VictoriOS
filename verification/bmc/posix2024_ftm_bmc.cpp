#include "../../libc/include/features.h"

#include <assert.h>

#ifndef _POSIX_C_SOURCE
#error "_POSIX_C_SOURCE must default to 202405L"
#endif
#ifndef _XOPEN_SOURCE
#error "_XOPEN_SOURCE must default to 800"
#endif

static_assert(_POSIX_C_SOURCE == 202405L, "POSIX.1-2024 feature-test macro required");
static_assert(_XOPEN_SOURCE == 800, "XSI Issue 8 feature-test macro required");

int main()
{
    assert(_POSIX_C_SOURCE == 202405L);
    assert(_XOPEN_SOURCE == 800);
#ifdef VICTORIOS_BMC_VACUITY_PROBE
    assert(false);
#endif
    return 0;
}
