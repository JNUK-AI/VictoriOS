// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: -ffreestanding -Ilibc/include
#include "victorios/libc/PatternOps.hpp"
#include "victorios/libc/WordexpOps.hpp"

#include <wordexp.h>

#include <assert.h>

extern "C" int __VERIFIER_nondet_int(void);
extern "C" unsigned long __VERIFIER_nondet_ulong(void);

using victorios::libc::fnMatch;
using victorios::libc::kFnmPathname;
using victorios::libc::kMaxWordexpWord;
using victorios::libc::kMaxWordexpWords;
using victorios::libc::kWrdeCmdSubst;
using victorios::libc::kWrdeNoSpace;
using victorios::libc::kWrdeSyntax;

int main()
{
    // 1. Null, empty, wildcard, bracket, and pathname-bounded matching in fnMatch.
    assert(fnMatch(nullptr, "a", 0) != 0);
    assert(fnMatch("a", nullptr, 0) != 0);
    assert(fnMatch("", "", 0) == 0);
    assert(fnMatch("*.sh", "init.sh", kFnmPathname) == 0);
    assert(fnMatch("a/*/c", "a/b/c", kFnmPathname) == 0);
    assert(fnMatch("a/*/c", "a/b/d/c", kFnmPathname) != 0);
    assert(fnMatch("[a-z]?", "x1", 0) == 0);
    assert(fnMatch("[a-z]?", "99", 0) != 0);

    // 2. Wordexp limits and error codes remain strictly positive and distinct.
    assert(kMaxWordexpWords == 64U && kMaxWordexpWord == 256U);
    assert(kWrdeNoSpace == 1 && kWrdeCmdSubst == 4 && kWrdeSyntax == 5);
    assert(WRDE_NOSPACE == kWrdeNoSpace && sizeof(wordexp_t) > 0U);
    static_assert(sizeof(victorios::libc::WordexpResult) > 0U);
    assert(victorios::libc::detail::isWordexpSpace(' '));
    assert(!victorios::libc::detail::isWordexpNameChar('-'));
    const int symFlags = __VERIFIER_nondet_int();
    assert(fnMatch("", "", symFlags) == 0);

    // 3. Symbolic verification of RegexParser group depth and count guards.
    const unsigned long symDepth = __VERIFIER_nondet_ulong();
    const unsigned long symSub   = __VERIFIER_nondet_ulong();
    const bool allowed           = victorios::libc::canEnterRegexGroup(symDepth, symSub);
    if (symDepth >= victorios::libc::kMaxRegexDepth || symSub >= victorios::libc::kMaxRegexNodes)
        assert(!allowed);
    else
        assert(allowed);

    // 4. Single-step inductive check: parseAtom rejects '(' at kMaxRegexDepth without recursing.
    victorios::libc::RegexProgram prog {};
    victorios::libc::detail::RegexParser parser { prog, "(a)", true, false, false, 0, false,
        victorios::libc::kMaxRegexDepth };
    assert(parser.parseAtom() == -1 && parser.error);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
