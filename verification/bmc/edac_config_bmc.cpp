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

/// @brief Bounded model checking entry point for EdacConfig.hpp.
/// @return Zero when every assertion holds.
int main()
{
    const victorios::mm::EdacBuildCaps fullCaps = victorios::mm::defaultBuildCaps();
    const victorios::mm::EdacRuntimeConfig defCfg = victorios::mm::EdacConfigParser::defaultConfig(fullCaps);
    VICTORIOS_VERIFY_ASSERT(defCfg.domains[0].enforce != victorios::mm::EdacEnforce::StrictTrap);

    static constexpr char kCfgText[] =
        "boot.screen = quick\n"
        "boot.screen_max_frames = 8\n"
        "boot.bad_frames = 0x200000-0x202000\n"
        "scrub.pages_per_tick = 4\n"
        "servers.codec = replica_crc\n"
        "servers.enforce = cold_seal\n"
        "program./bin/crit.enforce = strict_trap\n";
    const victorios::types::Span<const uint8_t> span(
        static_cast<const uint8_t*>(static_cast<const void*>(kCfgText)), sizeof(kCfgText) - 1U);

    victorios::mm::EdacRuntimeConfig parsed {};
    const victorios::mm::EdacBuildCaps caps { true, false, false, true, false };
    VICTORIOS_VERIFY_ASSERT(victorios::mm::EdacConfigParser::parse(span, caps, parsed));
    VICTORIOS_VERIFY_ASSERT(parsed.domains[1].codec == victorios::mm::EdacCodec::SecDed64);
    const victorios::mm::EdacDomainPolicy crit
        = victorios::mm::EdacConfigParser::resolvePolicy(parsed, victorios::mm::EdacDomain::Userspace, "/bin/crit");
    VICTORIOS_VERIFY_ASSERT(crit.enforce == victorios::mm::EdacEnforce::ColdSeal);
    VICTORIOS_VERIFY_ASSERT(parsed.badRangeCount == 1U);
    VICTORIOS_VERIFY_ASSERT(victorios::mm::EdacConfigParser::encodeActiveFlags(parsed) != 0ULL);

    const uint32_t symMask = __VERIFIER_nondet_uint() & 7U;
    const victorios::mm::EdacBuildCaps symCaps {
        true, (symMask & 1U) != 0U, (symMask & 2U) != 0U, (symMask & 4U) != 0U, false
    };
    victorios::mm::EdacDomainPolicy symPol { victorios::mm::EdacCodec::ReplicaCrc,
        victorios::mm::EdacEnforce::StrictTrap, victorios::mm::EdacUePolicy::SigBus, 0U, true };
    victorios::mm::EdacConfigParser::clampPolicy(symPol, victorios::mm::EdacDomain::Kernel, symCaps);
    VICTORIOS_VERIFY_ASSERT(symPol.enforce != victorios::mm::EdacEnforce::StrictTrap);
    VICTORIOS_VERIFY_ASSERT(symPol.ceThreshold >= 1U);
    if (!symCaps.allowReplica) {
        VICTORIOS_VERIFY_ASSERT(symPol.codec != victorios::mm::EdacCodec::ReplicaCrc);
    }

    // Disabled EDAC clamps all domains to Off.
    static constexpr char kOffCfgText[] = "servers.codec = secded64\n";
    const victorios::types::Span<const uint8_t> offSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kOffCfgText)), sizeof(kOffCfgText) - 1U);
    const victorios::mm::EdacBuildCaps offCaps { false, false, false, false, false };
    victorios::mm::EdacRuntimeConfig offCfg {};
    VICTORIOS_VERIFY_ASSERT(victorios::mm::EdacConfigParser::parse(offSpan, offCaps, offCfg));
    VICTORIOS_VERIFY_ASSERT(offCfg.domains[0].codec == victorios::mm::EdacCodec::Off);
    VICTORIOS_VERIFY_ASSERT(offCfg.domains[1].codec == victorios::mm::EdacCodec::Off);
    VICTORIOS_VERIFY_ASSERT(offCfg.domains[2].codec == victorios::mm::EdacCodec::Off);

    // Malformed config fails closed back to defaults.
    static constexpr char kBadCfg[] = "bad_key = value\n";
    const victorios::types::Span<const uint8_t> badSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kBadCfg)), sizeof(kBadCfg) - 1U);
    VICTORIOS_VERIFY_ASSERT(!victorios::mm::EdacConfigParser::parse(badSpan, caps, parsed));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
