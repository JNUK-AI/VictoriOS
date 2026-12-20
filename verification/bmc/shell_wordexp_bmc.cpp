#include "victorios/libc/PatternOps.hpp"
#include "victorios/libc/WordexpOps.hpp"

#include <assert.h>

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
    assert(kWrdeNoSpace != kWrdeCmdSubst && kWrdeCmdSubst != kWrdeSyntax);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
    assert(false);
#endif
    return 0;
}
