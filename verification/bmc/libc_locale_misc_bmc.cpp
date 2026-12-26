// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 12
#include "victorios/libc/FtwOps.hpp"
#include "victorios/libc/IconvOps.hpp"
#include "victorios/libc/LocaleOps.hpp"
#include "victorios/libc/SearchOps.hpp"
#include "victorios/libc/SyslogOps.hpp"
#include "victorios/libc/TimeAndPath.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);
extern "C" int32_t __VERIFIER_nondet_int(void);

int main()
{
    // IconvOps ASCII UTF-8 roundtrip stays exact and bounded.
    const uint32_t symCp = __VERIFIER_nondet_uint() & 0x7FU;
    uint8_t utf8Buf[4] {};
    const size_t encLen = victorios::libc::utf8Encode(utf8Buf, sizeof(utf8Buf), symCp);
    assert(encLen == 1U);
    uint32_t decCp = 0U;
    size_t used = 0U;
    assert(victorios::libc::utf8Decode(utf8Buf, encLen, decCp, used));
    assert(decCp == symCp && used == 1U);

    // LocaleOps locale parsing and digit predicate consistency.
    victorios::libc::LocaleMode locMode {};
    (void)victorios::libc::parseLocaleName("C.UTF-8", locMode);
    assert(locMode == victorios::libc::LocaleMode::Utf8);
    assert(victorios::libc::isWDigit('5'));
    assert(!victorios::libc::isWDigit('z'));

    // SearchOps hash table rejects empty lookup safely.
    static victorios::libc::SearchHashTable ht {};
    assert(victorios::libc::searchHashFind(ht, "k") == nullptr);

    // SyslogOps mask predicate and month labels stay bounded and exact.
    const int symMask = __VERIFIER_nondet_int();
    const int symPri = __VERIFIER_nondet_int() & 7;
    assert(victorios::libc::syslogMaskAllows(symMask, symPri)
        == ((static_cast<unsigned int>(symMask) & (1U << static_cast<unsigned int>(symPri))) != 0U));
    assert(victorios::libc::syslogMonthLabel(1)[0] == 'J');
    assert(victorios::libc::syslogMonthLabel(99)[0] == '?');

    // TimeAndPath epoch zero maps to 1970-01-01 (tm_year = 70).
    victorios::libc::CalendarTime ct {};
    victorios::libc::epochToCalendar(0LL, ct);
    assert(ct.year == 70 && ct.mon == 0 && ct.mday == 1);

    // FtwOps path join respects output capacity.
    char joined[16] {};
    assert(victorios::libc::ftwJoinPath("/a", "b", joined, sizeof(joined)));
    assert(joined[0] == '/' && joined[1] == 'a' && joined[2] == '/' && joined[3] == 'b' && joined[4] == '\0');

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
