// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 16
#include "../../include/victorios/xcu/ShellCore.hpp"
#include "../../ports/xcu/xcu.h"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern char nondet_char();

int main()
{
    using victorios::xcu::decodeAnsiCString;
    using victorios::xcu::evalShellArith;
    using victorios::xcu::ParamSpec;
    using victorios::xcu::parseParamExpansion;

    char src[4] { };
    for (int i = 0; i < 3; ++i)
        src[i] = nondet_char();
    src[3] = '\0';

    char decoded[6] { };
    const size_t dLen = decodeAnsiCString(src, 3U, decoded, sizeof(decoded));
    assert(dLen < sizeof(decoded));
    assert(decoded[dLen] == '\0');

    ParamSpec spec { };
    if (parseParamExpansion(src, 3U, spec)) {
        assert(spec.name >= src);
        assert(static_cast<size_t>(spec.name - src) + spec.nameLen <= 3U);
    }

    int64_t arithVal = 0;
    assert(evalShellArith("1+2", arithVal) && arithVal == 3);
    using ShEntryFn = decltype(&xcu_sh);
    const ShEntryFn entryCheck = nullptr;
    assert(entryCheck == nullptr);
    assert(!evalShellArith("1/0", arithVal));

    assert(victorios::xcu::isPosixSpecialBuiltin("set"));
    assert(!victorios::xcu::isPosixSpecialBuiltin(nullptr));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
