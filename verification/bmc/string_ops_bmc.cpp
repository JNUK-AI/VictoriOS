// @esbmc-extra-flags: --unwind 10
#include "victorios/libc/PatternOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);
extern "C" uint32_t __VERIFIER_nondet_uint(void);

int main()
{
    // 1. explicitBzero overwrites every byte of a symbolic buffer with zero.
    uint8_t buf[8] {
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
    };
    victorios::libc::explicitBzero(buf, sizeof(buf));
    for (size_t i = 0U; i < sizeof(buf); ++i)
        assert(buf[i] == 0U);

    // Null pointer and zero length are safe no-ops.
    victorios::libc::explicitBzero(nullptr, 8U);
    victorios::libc::explicitBzero(buf, 0U);

    // 2. strNlen never reads past maxLen.
    const char text[4] { 'a', 'b', 'c', 'd' };
    assert(victorios::libc::strNlen(text, 0U) == 0U);
    assert(victorios::libc::strNlen(text, 2U) == 2U);
    assert(victorios::libc::strNlen(text, 4U) == 4U);

    // 3. Regex recursion depth and group count stay strictly bounded.
    const uint32_t depth    = __VERIFIER_nondet_uint();
    const uint32_t subCount = __VERIFIER_nondet_uint();
    const bool expectedCanEnter
        = (depth < victorios::libc::kMaxRegexDepth && subCount < victorios::libc::kMaxRegexNodes);
    assert(victorios::libc::canEnterRegexGroup(depth, subCount) == expectedCanEnter);

    // 4. fnMatch matches "a?c" iff the first byte is 'a', middle byte is non-NUL, and third is 'c'.
    const char symStr[4] {
        static_cast<char>(__VERIFIER_nondet_uchar()),
        static_cast<char>(__VERIFIER_nondet_uchar()),
        static_cast<char>(__VERIFIER_nondet_uchar()),
        '\0',
    };
    const bool expectMatch = (symStr[0] == 'a' && symStr[1] != '\0' && symStr[2] == 'c');
    assert(victorios::libc::fnMatch("a?c", symStr, 0) == (expectMatch ? 0 : 1));

    // 5. RegexExec NFA definitions remain well-formed.
    static_assert(sizeof(victorios::libc::detail::NfaProgram) > 0U);
    static_assert(victorios::libc::detail::NfaOp::Match != victorios::libc::detail::NfaOp::Split);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
