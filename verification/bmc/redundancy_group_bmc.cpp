// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/sys/RedundancyGroup.hpp"

#include <stddef.h>
#include <stdint.h>

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Build a concrete `VoteDigest` for bounded model checking.
/// @param value Payload word copied into register zero.
/// @param id Replica index.
/// @return Valid `VoteDigest`.
static victorios::sys::VoteDigest makeDigest(uint64_t value, uint32_t id) noexcept
{
    victorios::sys::VoteDigest d {};
    d.label         = 10U;
    d.regs[0]       = value;
    d.payloadCrc32c = static_cast<uint32_t>(value);
    d.replicaId     = id;
    d.valid         = true;
    return d;
}

/// @brief Bounded model checking entry point for RedundancyVoter.hpp and RedundancyGroup.hpp.
/// @return Zero when every assertion holds.
int main()
{
    victorios::sys::RedundancyGroupTable<2U> table {};

    victorios::sys::RedundancyGroupSpec primarySpec {};
    primarySpec.serviceId             = 1U;
    primarySpec.voters                = 1U;
    primarySpec.quorum                = 1U;
    primarySpec.standbys              = 1U;
    primarySpec.heartbeatTimeoutTicks = 10ULL;
    primarySpec.autoCutoverOnEdacUe   = true;
    primarySpec.distinctCpuAffinity   = true;
    primarySpec.enabled               = true;
    VICTORIOS_VERIFY_ASSERT(table.configureGroup(primarySpec, 4U));
    VICTORIOS_VERIFY_ASSERT(table.attachReplica(1U, 0U, 100ULL, 0x1000ULL, 1ULL));
    VICTORIOS_VERIFY_ASSERT(table.attachReplica(1U, 1U, 101ULL, 0x2000ULL, 1ULL));
    VICTORIOS_VERIFY_ASSERT(table.countOpenOutputGates(1U) == 1U);
    VICTORIOS_VERIFY_ASSERT(table.recordHeartbeat(1U, 0U, 5ULL));
    VICTORIOS_VERIFY_ASSERT(table.reportEdacUeByPml4(0x1000ULL, 6ULL) == 1U);
    VICTORIOS_VERIFY_ASSERT(table.countOpenOutputGates(1U) == 1U);
    VICTORIOS_VERIFY_ASSERT(table.checkHeartbeats(30ULL) == 1U);
    VICTORIOS_VERIFY_ASSERT(table.replenishStandby(1U, 0U, 102ULL, 0x3000ULL, 31ULL));
    VICTORIOS_VERIFY_ASSERT(table.reportReplicaFault(1U, 0U, victorios::sys::FaultReason::ManualRevoke, 32ULL));

    victorios::sys::RedundancyGroupSpec tmrSpec {};
    tmrSpec.serviceId             = 3U;
    tmrSpec.voters                = 3U;
    tmrSpec.quorum                = 2U;
    tmrSpec.standbys              = 1U;
    tmrSpec.heartbeatTimeoutTicks = 20ULL;
    tmrSpec.simplexFallback       = true;
    tmrSpec.distinctCpuAffinity   = true;
    tmrSpec.enabled               = true;
    VICTORIOS_VERIFY_ASSERT(table.configureGroup(tmrSpec, 4U));
    VICTORIOS_VERIFY_ASSERT(table.attachReplica(3U, 0U, 200ULL, 0x4000ULL, 1ULL));
    VICTORIOS_VERIFY_ASSERT(table.attachReplica(3U, 1U, 201ULL, 0x5000ULL, 1ULL));
    VICTORIOS_VERIFY_ASSERT(table.attachReplica(3U, 2U, 202ULL, 0x6000ULL, 1ULL));
    VICTORIOS_VERIFY_ASSERT(table.attachReplica(3U, 3U, 203ULL, 0x7000ULL, 1ULL));

    victorios::sys::VoteDigest votes[victorios::sys::kMaxRedundancyReplicas] {};
    votes[0] = makeDigest(0x55ULL, 0U);
    votes[1] = makeDigest(0x99ULL, 1U);
    votes[2] = makeDigest(0x55ULL, 2U);
    const victorios::sys::VoteDecision d = table.evaluateVoteRound(3U, votes, 40ULL);
    VICTORIOS_VERIFY_ASSERT(d.outcome == victorios::sys::VoteOutcome::Committed);
    VICTORIOS_VERIFY_ASSERT(d.winningDigest.regs[0] == 0x55ULL && d.dissentingMask == (1U << 1U));
    VICTORIOS_VERIFY_ASSERT(table.findGroup(3U) != nullptr && table.groupAt(0U) != nullptr);

    const victorios::abi::RedundancyTelemetry tel = table.telemetry(1ULL);
    VICTORIOS_VERIFY_ASSERT(tel.groupCount == 2ULL && tel.votedCommits == 1ULL && tel.edacUeCutovers == 1ULL);
    table.reset();
    VICTORIOS_VERIFY_ASSERT(table.telemetry(0ULL).groupCount == 0ULL);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
