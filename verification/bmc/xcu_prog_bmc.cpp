// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 8 --no-unwinding-assertions
#include "../../include/victorios/xcu/XcuProgCore.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern char nondet_char();

int main()
{
    using victorios::xcu::AwkField;
    using victorios::xcu::classifyFindPredicate;
    using victorios::xcu::evalBcIntegerExpr;
    using victorios::xcu::evalTestBinaryOp;
    using victorios::xcu::FindPredKind;
    using victorios::xcu::parsePrintfSpec;
    using victorios::xcu::PrintfSpec;
    using victorios::xcu::splitAwkFields;

    char sym[4] { };
    for (int i = 0; i < 3; ++i)
        sym[i] = nondet_char();
    sym[3] = '\0';

    AwkField fields[3] { };
    const victorios::xcu::AwkSplitRequest awkReq { sym, 3U, ':', false };
    const size_t nf = splitAwkFields(awkReq, fields, 3U);
    assert(nf <= 3U);
    for (size_t i = 0U; i < nf; ++i) {
        assert(fields[i].start >= sym);
        assert(static_cast<size_t>(fields[i].start - sym) + fields[i].len <= 3U);
    }

    int64_t val = 0;
    assert(evalBcIntegerExpr("2^5", val) && val == 32);
    assert(!evalBcIntegerExpr("2^99", val));

    PrintfSpec spec { };
    if (parsePrintfSpec(sym, spec))
        assert(spec.consumed >= 2U);
    assert(!parsePrintfSpec(nullptr, spec));

    bool cmpRes = false;
    (void)evalTestBinaryOp(sym, "-eq", "1", cmpRes);
    assert(evalTestBinaryOp("abc", "=", "abc", cmpRes) && cmpRes);

    assert(classifyFindPredicate("-name") == FindPredKind::Name);
    assert(classifyFindPredicate(nullptr) == FindPredKind::Unknown);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
