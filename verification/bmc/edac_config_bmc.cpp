// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/mm/EdacConfig.hpp"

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

/// @brief Bounded model checking entry point for EdacConfig.hpp parsing and policy resolution.
/// @return Zero when every assertion holds.
int main()
{
    const victorios::mm::EdacBuildCaps fullCaps   = victorios::mm::defaultBuildCaps();
    const victorios::mm::EdacRuntimeConfig defCfg = victorios::mm::EdacConfigParser::defaultConfig(fullCaps);
    VICTORIOS_VERIFY_ASSERT(defCfg.domains[0].enforce != victorios::mm::EdacEnforce::StrictTrap);

    static constexpr char kCfgText[] = "servers.codec = replica_crc\n"
                                       "servers.enforce = cold_seal\n"
                                       "program./bin/crit.enforce = strict_trap\n";
    const victorios::types::Span<const uint8_t> span(
        static_cast<const uint8_t*>(static_cast<const void*>(kCfgText)), sizeof(kCfgText) - 1U);

    victorios::mm::EdacRuntimeConfig parsed {};
    const victorios::mm::EdacBuildCaps concreteCaps { true, false, true, true, false };
    VICTORIOS_VERIFY_ASSERT(victorios::mm::EdacConfigParser::parse(span, concreteCaps, parsed));
    VICTORIOS_VERIFY_ASSERT(parsed.domains[1].codec == victorios::mm::EdacCodec::ReplicaCrc);
    VICTORIOS_VERIFY_ASSERT(parsed.domains[1].enforce == victorios::mm::EdacEnforce::ColdSeal);
    const victorios::mm::EdacDomainPolicy crit
        = victorios::mm::EdacConfigParser::resolvePolicy(parsed, victorios::mm::EdacDomain::Userspace, "/bin/crit");
    VICTORIOS_VERIFY_ASSERT(crit.enforce == victorios::mm::EdacEnforce::ColdSeal);
    VICTORIOS_VERIFY_ASSERT(victorios::mm::EdacConfigParser::encodeActiveFlags(parsed) != 0ULL);

    static constexpr char kSymCfg[] = "servers.codec = replica_crc\n";
    const victorios::types::Span<const uint8_t> symSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kSymCfg)), sizeof(kSymCfg) - 1U);
    victorios::mm::EdacRuntimeConfig symParsed {};
    const uint32_t symAllow = __VERIFIER_nondet_uint() & 1U;
    if (symAllow == 0U) {
        const victorios::mm::EdacBuildCaps symCaps { true, false, false, true, false };
        VICTORIOS_VERIFY_ASSERT(victorios::mm::EdacConfigParser::parse(symSpan, symCaps, symParsed));
        VICTORIOS_VERIFY_ASSERT(symParsed.domains[1].codec == victorios::mm::EdacCodec::SecDed64);
    } else {
        const victorios::mm::EdacBuildCaps symCaps { true, false, true, true, false };
        VICTORIOS_VERIFY_ASSERT(victorios::mm::EdacConfigParser::parse(symSpan, symCaps, symParsed));
        VICTORIOS_VERIFY_ASSERT(symParsed.domains[1].codec == victorios::mm::EdacCodec::ReplicaCrc);
    }

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
