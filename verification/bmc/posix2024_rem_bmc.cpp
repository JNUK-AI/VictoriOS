#define _POSIX_C_SOURCE 202405L
#include "../../libc/include/features.h"

#include <assert.h>

#ifdef _VICTORIOS_LEGACY_ISSUE7
#error "Strict _POSIX_C_SOURCE=202405L must hide removed Issue 7 interfaces"
#endif

static_assert(_POSIX_C_SOURCE == 202405L, "Strict POSIX.1-2024 mode active");

int main()
{
    const bool legacyEnabled =
#ifdef _VICTORIOS_LEGACY_ISSUE7
        true;
#else
        false;
#endif
    assert(!legacyEnabled);
#ifdef VICTORIOS_BMC_VACUITY_PROBE
    assert(false);
#endif
    return 0;
}
