// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/sys/RedundancyConfig.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Bounded model checking entry point for RedundancyConfig.hpp.
/// @return Zero when every assertion holds.
int main()
{
    const victorios::sys::RedundancyBuildCaps full { true, true, true, true };
    const victorios::sys::RedundancyRuntimeConfig defCfg = victorios::sys::RedundancyConfigParser::defaultConfig(full);
    VICTORIOS_VERIFY_ASSERT(defCfg.enabled && defCfg.groupCount == 3U);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::RedundancyConfigParser::isValidTuple(3U, 2U, 1U));
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::RedundancyConfigParser::isValidTuple(3U, 1U, 1U));
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::RedundancyConfigParser::isValidTuple(3U, 2U, 2U));
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::RedundancyConfigParser::modeForTuple(1U, 1U) == victorios::sys::RedundancyMode::ActiveStandby);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::RedundancyConfigParser::modeForTuple(2U, 1U) == victorios::sys::RedundancyMode::Lockstep);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::RedundancyConfigParser::modeForTuple(3U, 1U) == victorios::sys::RedundancyMode::Tmr);

    static constexpr char kCfg[] =
        "group.a.service_id=1\n"
        "group.a.voters=3\n"
        "group.a.quorum=2\n"
        "group.a.standbys=1\n";
    const victorios::types::Span<const uint8_t> span(
        static_cast<const uint8_t*>(static_cast<const void*>(kCfg)), sizeof(kCfg) - 1U);

    victorios::sys::RedundancyRuntimeConfig parsed {};
    const victorios::sys::RedundancyBuildCaps noTmr { true, true, false, false };
    VICTORIOS_VERIFY_ASSERT(victorios::sys::RedundancyConfigParser::parse(span, noTmr, parsed));
    VICTORIOS_VERIFY_ASSERT(parsed.groupCount == 1U);
    VICTORIOS_VERIFY_ASSERT(parsed.groups[0].voters == 2U && parsed.groups[0].quorum == 2U);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::RedundancyConfigParser::encodeActiveFlags(parsed) != 0ULL);

    const uint8_t sv     = static_cast<uint8_t>(__VERIFIER_nondet_uint() & 7U);
    const uint8_t sk     = static_cast<uint8_t>(__VERIFIER_nondet_uint() & 7U);
    const uint8_t ss     = static_cast<uint8_t>(__VERIFIER_nondet_uint() & 7U);
    const bool expected  = (sv >= 1U) && (sv <= 4U) && (sk >= 1U) && (sk <= sv) && ((2U * sk) > sv) && ((sv + ss) <= 4U);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::RedundancyConfigParser::isValidTuple(sv, sk, ss) == expected);

    const victorios::sys::RedundancyBuildCaps offCaps { false, false, false, false };
    victorios::sys::RedundancyRuntimeConfig offCfg {};
    VICTORIOS_VERIFY_ASSERT(victorios::sys::RedundancyConfigParser::parse(span, offCaps, offCfg));
    VICTORIOS_VERIFY_ASSERT(!offCfg.enabled && offCfg.groups[0].voters == 0U);

    static constexpr char kBad[] = "unknown=1\n";
    const victorios::types::Span<const uint8_t> badSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kBad)), sizeof(kBad) - 1U);
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::RedundancyConfigParser::parse(badSpan, full, parsed));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
