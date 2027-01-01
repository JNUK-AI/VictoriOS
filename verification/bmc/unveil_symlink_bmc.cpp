#include "victorios/fs/UnveilTable.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    victorios::fs::UnveilTable tbl {};
    assert(victorios::fs::addUnveilRule(
        tbl, victorios::types::StringView("/usr/share", 10U), static_cast<uint8_t>(victorios::fs::UnveilRights::Read)));
    victorios::fs::lockUnveilTable(tbl);
    assert(!victorios::fs::addUnveilRule(
        tbl, victorios::types::StringView("/etc", 4U), static_cast<uint8_t>(victorios::fs::UnveilRights::Read)));

    const uint32_t depth = __VERIFIER_nondet_uint() % 16U;
    const bool ok        = victorios::fs::checkUnveilAccess(tbl, victorios::types::StringView("/usr/share/bosun", 16U),
        static_cast<uint8_t>(victorios::fs::UnveilRights::Read), depth);
    assert(ok == (depth <= victorios::fs::kMaxUnveilSymlinkDepth));
    assert(!victorios::fs::checkUnveilAccess(tbl, victorios::types::StringView("/usr/share/../etc", 17U),
        static_cast<uint8_t>(victorios::fs::UnveilRights::Read), 0U));
    assert(!victorios::fs::checkUnveilAccess(tbl, victorios::types::StringView("/etc/passwd", 11U),
        static_cast<uint8_t>(victorios::fs::UnveilRights::Read), 0U));

    char out[victorios::fs::kMaxUnveilPathLen] {};
    size_t outLen = 0U;
    assert(victorios::fs::canonicaliseUnveilPath(victorios::types::StringView("/a//b/./c", 9U), out, outLen));
    assert(outLen == 6U);
    const char nulPath[] = "/usr/share/a\0b";
    assert(!victorios::fs::canonicaliseUnveilPath(victorios::types::StringView(nulPath, 14U), out, outLen));
    assert(!victorios::fs::checkUnveilAccess(
        tbl, victorios::types::StringView(nulPath, 14U), static_cast<uint8_t>(victorios::fs::UnveilRights::Read), 0U));
    const victorios::types::StringView badChain[2] {
        victorios::types::StringView("/usr/share/a", 12U),
        victorios::types::StringView("/etc/shadow", 11U),
    };
    assert(
        !victorios::fs::checkUnveilPathChain(tbl, badChain, static_cast<uint8_t>(victorios::fs::UnveilRights::Read)));
    const victorios::types::StringView goodChain[2] {
        victorios::types::StringView("/usr/share/a", 12U),
        victorios::types::StringView("/usr/share/b", 12U),
    };
    assert(
        victorios::fs::checkUnveilPathChain(tbl, goodChain, static_cast<uint8_t>(victorios::fs::UnveilRights::Read)));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
