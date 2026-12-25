// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 20
#include "../../include/victorios/xcu/XcuSystemUtils.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern char nondet_char();
extern bool nondet_bool();

int main()
{
    using victorios::xcu::classifyGetconfVar;
    using victorios::xcu::expandGettextEscapes;
    using victorios::xcu::GetconfKind;
    using victorios::xcu::isLocaledefSectionHeader;
    using victorios::xcu::isSupportedIconvCodeset;
    using victorios::xcu::kMaxNgettextCount;
    using victorios::xcu::LocaleKeyword;
    using victorios::xcu::lookupLocaleKeyword;
    using victorios::xcu::parseNgettextCount;

    char sym[6] { };
    for (int i = 0; i < 5; ++i)
        sym[i] = nondet_char();
    sym[5] = '\0';

    const GetconfKind kind = classifyGetconfVar(sym, nondet_bool());
    assert(kind == GetconfKind::Unknown || kind == GetconfKind::Sysconf
        || kind == GetconfKind::Confstr || kind == GetconfKind::Pathconf);
    assert(classifyGetconfVar(nullptr, false) == GetconfKind::Unknown);
    assert(classifyGetconfVar("PAGESIZE", false) == GetconfKind::Sysconf);
    assert(classifyGetconfVar("PATH", false) == GetconfKind::Confstr);
    assert(classifyGetconfVar("PATH_MAX", true) == GetconfKind::Pathconf);

    char out[8] { };
    const size_t written = expandGettextEscapes(sym, out, sizeof(out));
    assert(written < sizeof(out));
    assert(out[written] == '\0');
    assert(expandGettextEscapes(nullptr, out, sizeof(out)) == 0U);
    assert(out[0] == '\0');

    unsigned long count = 0UL;
    if (parseNgettextCount(sym, count))
        assert(count <= kMaxNgettextCount);
    assert(!parseNgettextCount(nullptr, count));
    assert(!parseNgettextCount("", count));

    assert(!isSupportedIconvCodeset(nullptr));
    assert(isSupportedIconvCodeset("UTF-8"));
    (void)isSupportedIconvCodeset(sym);

    assert(lookupLocaleKeyword(nullptr) == LocaleKeyword::Unknown);
    assert(lookupLocaleKeyword("charmap") == LocaleKeyword::Charmap);
    (void)lookupLocaleKeyword(sym);

    assert(!isLocaledefSectionHeader(nullptr));
    assert(isLocaledefSectionHeader("LC_CTYPE"));
    (void)isLocaledefSectionHeader(sym);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
