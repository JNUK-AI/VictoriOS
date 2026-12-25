// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 8 --no-unwinding-assertions
#include "../../include/victorios/xcu/XcuFsCore.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern char nondet_char();
extern uint32_t nondet_uint();

int main()
{
    using victorios::xcu::computeBasename;
    using victorios::xcu::computeDirname;
    using victorios::xcu::formatLsMode;
    using victorios::xcu::parseChmodMode;
    using victorios::xcu::parseDdSize;

    char spec[4] { };
    for (int i = 0; i < 3; ++i)
        spec[i] = nondet_char();
    spec[3] = '\0';

    const uint32_t curMode = nondet_uint();
    uint32_t outMode = 0U;
    if (parseChmodMode(spec, curMode, outMode))
        assert((outMode & ~07777U) == 0U);
    assert(!parseChmodMode(nullptr, curMode, outMode));

    uint64_t bytes = 0U;
    (void)parseDdSize(spec, bytes);
    assert(parseDdSize("2k", bytes) && bytes == 2048U);

    char modeBuf[11] { };
    formatLsMode(curMode, modeBuf);
    assert(modeBuf[10] == '\0');
    assert(modeBuf[0] == 'd' || modeBuf[0] == 'l' || modeBuf[0] == 'p'
        || modeBuf[0] == 'c' || modeBuf[0] == 'b' || modeBuf[0] == 's'
        || modeBuf[0] == '-');

    const char* slice = nullptr;
    const size_t baseLen = computeBasename(spec, nullptr, slice);
    assert(slice != nullptr);
    assert(baseLen <= 3U);

    const size_t dirLen = computeDirname(spec, slice);
    assert(slice != nullptr);
    assert(dirLen >= 1U && dirLen <= 3U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
