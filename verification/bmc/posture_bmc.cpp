// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/sys/RedundancyConfig.hpp"
#include "victorios/sys/SecurityPosture.hpp"
#include "victorios/sys/SimplexWorkerSupervisor.hpp"
#include "victorios/sys/VotedSecurityGate.hpp"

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

/// @brief Bounded model checking entry point for SecurityPosture.hpp and posture redundancy defaults.
/// @return Zero when every assertion holds.
int main()
{
    const uint32_t rawPosture = __VERIFIER_nondet_uint() & 7U;
    const uint32_t rawSec     = __VERIFIER_nondet_uint() & 3U;
    const uint32_t rawRam     = __VERIFIER_nondet_uint() & 0x1FFFU;
    if (rawPosture <= 4U) {
        const auto posture = static_cast<victorios::sys::PostureId>(rawPosture);
        const auto sec     = static_cast<victorios::sys::SecurityProfileId>(rawSec);

        const victorios::sys::PosturePolicy policy = victorios::sys::SecurityPostureParser::resolvePolicy(posture, sec);
        VICTORIOS_VERIFY_ASSERT(policy.minRamMb >= 512U);
        VICTORIOS_VERIFY_ASSERT(policy.advisor2bRamMb == 3072U);
        VICTORIOS_VERIFY_ASSERT(policy.advisor4bRamMb == 4096U);
        VICTORIOS_VERIFY_ASSERT(policy.maxIpcOverheadPct <= 20U);

        const bool ramOk = victorios::sys::SecurityPostureParser::checkHostRamFloor(policy, rawRam);
        VICTORIOS_VERIFY_ASSERT(ramOk == (rawRam >= policy.minRamMb));

        const victorios::sys::RedundancyBuildCaps caps = victorios::sys::buildCapsForPosture(posture);
        if (posture == victorios::sys::PostureId::Workstation) {
            VICTORIOS_VERIFY_ASSERT(!caps.enabled);
        }
        if (posture == victorios::sys::PostureId::CriticalInfrastructure) {
            VICTORIOS_VERIFY_ASSERT(caps.enabled && caps.allowTmr);
        }
    }

    const victorios::sys::RedundancyBuildCaps full { true, true, true, true };
    const auto wsCfg   = victorios::sys::defaultRedundancyForPosture(victorios::sys::PostureId::Workstation, full);
    const auto homeCfg = victorios::sys::defaultRedundancyForPosture(victorios::sys::PostureId::AgingHomelab, full);
    const auto critCfg
        = victorios::sys::defaultRedundancyForPosture(victorios::sys::PostureId::CriticalInfrastructure, full);
    VICTORIOS_VERIFY_ASSERT(!wsCfg.enabled);
    VICTORIOS_VERIFY_ASSERT(homeCfg.enabled);
    VICTORIOS_VERIFY_ASSERT(critCfg.enabled);

    static constexpr char kValid[] = "posture=internet_service\nhost_ram_mb=2048\n";
    const victorios::types::Span<const uint8_t> validSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kValid)), sizeof(kValid) - 1U);
    victorios::sys::PosturePolicy parsed {};
    VICTORIOS_VERIFY_ASSERT(victorios::sys::SecurityPostureParser::parse(validSpan, parsed));
    VICTORIOS_VERIFY_ASSERT(parsed.requireSignedExec);

    static constexpr char kTooSmall[] = "posture=critical_infrastructure\nhost_ram_mb=2048\n";
    const victorios::types::Span<const uint8_t> smallSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kTooSmall)), sizeof(kTooSmall) - 1U);
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::SecurityPostureParser::parse(smallSpan, parsed));

    static constexpr char kBadKey[] = "bad=1\n";
    const victorios::types::Span<const uint8_t> badSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kBadKey)), sizeof(kBadKey) - 1U);
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::SecurityPostureParser::parse(badSpan, parsed));

    static constexpr char kDowngrade[] = "posture=critical_infrastructure\nrequire_tpm2=false\n";
    const victorios::types::Span<const uint8_t> downSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kDowngrade)), sizeof(kDowngrade) - 1U);
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::SecurityPostureParser::parse(downSpan, parsed));

    // Majority quorum policy gate and dissenter tracking.
    victorios::sys::VoteBallot ballot {};
    victorios::sys::resetVoteRound(ballot, victorios::sys::PolicyMutation::Firewall, 0xCAFEULL);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::submitPolicyVote(ballot, 0U, 0xCAFEULL));
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::commitQuorumMutation(ballot));
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::submitPolicyVote(ballot, 1U, 0xBADULL));
    VICTORIOS_VERIFY_ASSERT((ballot.dissentMask & 2U) != 0U);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::submitPolicyVote(ballot, 2U, 0xCAFEULL));
    VICTORIOS_VERIFY_ASSERT(victorios::sys::commitQuorumMutation(ballot));

    // Simplex worker fault -> zeroise -> respawn lifecycle.
    victorios::sys::SimplexSlot slot {};
    slot.ephemeralKey[0] = 0x5AU;
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::handleWorkerTrap(slot, victorios::sys::WorkerFaultReason::PledgeTrap, 0ULL));
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::respawnVerifiedWorker(slot, true, 10ULL));
    VICTORIOS_VERIFY_ASSERT(victorios::sys::zeroiseAndQuarantine(slot));
    VICTORIOS_VERIFY_ASSERT(slot.ephemeralKey[0] == 0U);
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::respawnVerifiedWorker(slot, false, 10ULL));
    VICTORIOS_VERIFY_ASSERT(victorios::sys::respawnVerifiedWorker(slot, true, 10ULL));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
