#include "victorios/sched/Scheduler.hpp"
#include "victorios/sys/ProcFs.hpp"
#include "victorios/sys/RedundancyGroup.hpp"
#include "victorios/sys/StandbyFailover.hpp"

#include <gtest/gtest.h>
#include <string>

namespace {

using victorios::abi::RedundancyTelemetry;
using victorios::sys::FaultReason;
using victorios::sys::kMaxRedundancyReplicas;
using victorios::sys::ProcFs;
using victorios::sys::ProcPathKind;
using victorios::sys::RedundancyBuildCaps;
using victorios::sys::RedundancyConfigParser;
using victorios::sys::RedundancyGroup;
using victorios::sys::RedundancyGroupSpec;
using victorios::sys::RedundancyGroupTable;
using victorios::sys::RedundancyMode;
using victorios::sys::RedundancyRuntimeConfig;
using victorios::sys::RedundancyVoter;
using victorios::sys::ReplicaRole;
using victorios::sys::VoteDecision;
using victorios::sys::VoteDigest;
using victorios::sys::VoteOutcome;

VoteDigest makeDigest(uint64_t label, uint64_t value, uint32_t crc, uint32_t replicaId)
{
    VoteDigest d {};
    d.label         = label;
    d.regs[0]       = value;
    d.payloadCrc32c = crc;
    d.replicaId     = replicaId;
    d.valid         = true;
    return d;
}

victorios::types::Span<const uint8_t> asSpan(const char* text)
{
    return victorios::types::Span<const uint8_t>(
        static_cast<const uint8_t*>(static_cast<const void*>(text)), std::char_traits<char>::length(text));
}

RedundancyGroupSpec makeSpec(uint32_t serviceId, uint8_t v, uint8_t k, uint8_t s, bool simplex = true)
{
    RedundancyGroupSpec spec {};
    spec.serviceId             = serviceId;
    spec.voters                = v;
    spec.quorum                = k;
    spec.standbys              = s;
    spec.heartbeatTimeoutTicks = 20ULL;
    spec.simplexFallback       = simplex;
    spec.autoCutoverOnEdacUe   = true;
    spec.distinctCpuAffinity   = true;
    spec.enabled               = true;
    return spec;
}

TEST(RedundancyConfigTest, ValidatesStrictQuorumAndCapacityTuples)
{
    EXPECT_TRUE(RedundancyConfigParser::isValidTuple(1U, 1U, 0U));
    EXPECT_TRUE(RedundancyConfigParser::isValidTuple(1U, 1U, 3U));
    EXPECT_TRUE(RedundancyConfigParser::isValidTuple(2U, 2U, 2U));
    EXPECT_TRUE(RedundancyConfigParser::isValidTuple(3U, 2U, 1U));
    EXPECT_TRUE(RedundancyConfigParser::isValidTuple(4U, 3U, 0U));

    EXPECT_FALSE(RedundancyConfigParser::isValidTuple(0U, 0U, 0U));
    EXPECT_FALSE(RedundancyConfigParser::isValidTuple(5U, 3U, 0U));
    EXPECT_FALSE(RedundancyConfigParser::isValidTuple(2U, 1U, 0U));
    EXPECT_FALSE(RedundancyConfigParser::isValidTuple(3U, 1U, 0U));
    EXPECT_FALSE(RedundancyConfigParser::isValidTuple(4U, 2U, 0U));
    EXPECT_FALSE(RedundancyConfigParser::isValidTuple(3U, 2U, 2U));
    EXPECT_FALSE(RedundancyConfigParser::isValidTuple(2U, 3U, 0U));

    EXPECT_EQ(RedundancyConfigParser::modeForTuple(0U, 0U), RedundancyMode::Off);
    EXPECT_EQ(RedundancyConfigParser::modeForTuple(1U, 1U), RedundancyMode::ActiveStandby);
    EXPECT_EQ(RedundancyConfigParser::modeForTuple(2U, 1U), RedundancyMode::Lockstep);
    EXPECT_EQ(RedundancyConfigParser::modeForTuple(3U, 1U), RedundancyMode::Tmr);
}

TEST(RedundancyConfigTest, ParsesConfigClampsBuildCapsAndFailsClosed)
{
    const RedundancyBuildCaps full { true, true, true, true };
    const char* cfgText = "# Sample redundancy policy\n"
                          "redundancy.enabled = true\n"
                          "redundancy.default_heartbeat_ticks = 40\n"
                          "group.drv.service_id = 1\n"
                          "group.drv.voters = 1\n"
                          "group.drv.quorum = 1\n"
                          "group.drv.standbys = 2\n"
                          "group.drv.heartbeat_ticks = 25\n"
                          "group.drv.simplex = false\n"
                          "group.drv.edac_ue_cutover = true\n"
                          "group.drv.distinct_cpu = true\n"
                          "group.vfs.service_id = 3\n"
                          "group.vfs.voters = 3\n"
                          "group.vfs.quorum = 2\n"
                          "group.vfs.standbys = 1\n"
                          "group.vfs.simplex = 1\n";

    RedundancyRuntimeConfig parsed {};
    ASSERT_TRUE(RedundancyConfigParser::parse(asSpan(cfgText), full, parsed));
    EXPECT_TRUE(parsed.enabled);
    EXPECT_EQ(parsed.groupCount, 2U);
    EXPECT_EQ(parsed.groups[0].heartbeatTimeoutTicks, 25ULL);
    EXPECT_EQ(parsed.groups[1].heartbeatTimeoutTicks, 40ULL);
    EXPECT_EQ(parsed.groups[1].voters, 3U);
    EXPECT_EQ(parsed.groups[1].quorum, 2U);
    EXPECT_TRUE(parsed.groups[1].simplexFallback);
    EXPECT_NE(RedundancyConfigParser::encodeActiveFlags(parsed), 0ULL);
    RedundancyRuntimeConfig fourVoter {};
    fourVoter.enabled           = true;
    fourVoter.groupCount        = 1U;
    fourVoter.groups[0].enabled = true;
    fourVoter.groups[0].voters  = 4U;
    fourVoter.groups[0].quorum  = 3U;
    const uint64_t encoded4     = RedundancyConfigParser::encodeActiveFlags(fourVoter);
    EXPECT_EQ((encoded4 >> 6U) & 0x3ULL, 3ULL);

    // Clamp TMR down to Lockstep and disable Simplex when build forbids both.
    const RedundancyBuildCaps noTmrNoSimplex { true, true, false, false };
    ASSERT_TRUE(RedundancyConfigParser::parse(asSpan(cfgText), noTmrNoSimplex, parsed));
    EXPECT_EQ(parsed.groups[1].voters, 2U);
    EXPECT_EQ(parsed.groups[1].quorum, 2U);
    EXPECT_FALSE(parsed.groups[1].simplexFallback);

    // Clamp TMR down to ActiveStandby when both TMR and Lockstep are disabled.
    const RedundancyBuildCaps activeOnly { true, false, false, false };
    ASSERT_TRUE(RedundancyConfigParser::parse(asSpan(cfgText), activeOnly, parsed));
    EXPECT_EQ(parsed.groups[1].voters, 1U);
    EXPECT_EQ(parsed.groups[1].quorum, 1U);
    EXPECT_EQ(parsed.groups[1].standbys, 1U);

    // Disabled build clamps every group off.
    const RedundancyBuildCaps offCaps { false, false, false, false };
    ASSERT_TRUE(RedundancyConfigParser::parse(asSpan(cfgText), offCaps, parsed));
    EXPECT_FALSE(parsed.enabled);
    EXPECT_EQ(parsed.groups[0].voters, 0U);

    // Empty config succeeds with defaults.
    EXPECT_TRUE(RedundancyConfigParser::parse(asSpan(""), full, parsed));
    EXPECT_EQ(parsed.groupCount, 3U);

    // Malformed configs fail closed back to defaultConfig(caps).
    EXPECT_FALSE(RedundancyConfigParser::parse(asSpan("bad_key = 1\n"), full, parsed));
    EXPECT_EQ(parsed.groupCount, 3U);
    EXPECT_FALSE(RedundancyConfigParser::parse(asSpan("group.x.voters = 3\ngroup.x.quorum = 1\n"), full, parsed));
    EXPECT_FALSE(RedundancyConfigParser::parse(asSpan("group.x.service_id = 0\n"), full, parsed));
    EXPECT_FALSE(RedundancyConfigParser::parse(asSpan("group.x.unknown = 1\n"), full, parsed));
    EXPECT_FALSE(RedundancyConfigParser::parse(asSpan("group.x.simplex = maybe\n"), full, parsed));
    EXPECT_FALSE(RedundancyConfigParser::parse(asSpan("no_equals_line\n"), full, parsed));
    EXPECT_FALSE(RedundancyConfigParser::parse(asSpan("group..voters = 1\n"), full, parsed));
    EXPECT_FALSE(RedundancyConfigParser::parse(asSpan("redundancy.default_heartbeat_ticks = 0\n"), full, parsed));
    EXPECT_FALSE(RedundancyConfigParser::parse(asSpan("group.x.standbys = 9\n"), full, parsed));
    EXPECT_FALSE(RedundancyConfigParser::parse(asSpan("group.x.heartbeat_ticks = 0\n"), full, parsed));
}

TEST(RedundancyVoterTest, HandlesQuorumLockstepTmrAndSimplex)
{
    VoteDigest replies[kMaxRedundancyReplicas] {};
    // Invalid tuple fails closed.
    VoteDecision d = RedundancyVoter::evaluate(replies, 3U, 1U, true);
    EXPECT_EQ(d.outcome, VoteOutcome::DivergedNoQuorum);

    // TMR 2-of-3 commits majority and flags the single dissenter.
    replies[0] = makeDigest(10U, 100U, 0xAAU, 0U);
    replies[1] = makeDigest(10U, 999U, 0xBBU, 1U);
    replies[2] = makeDigest(10U, 100U, 0xAAU, 2U);
    d          = RedundancyVoter::evaluate(replies, 3U, 2U, false);
    EXPECT_EQ(d.outcome, VoteOutcome::Committed);
    EXPECT_EQ(d.agreeCount, 2U);
    EXPECT_EQ(d.agreeingMask, (1U << 0U) | (1U << 2U));
    EXPECT_EQ(d.dissentingMask, (1U << 1U));
    EXPECT_EQ(d.winningDigest.regs[0], 100U);

    // Lockstep 2-of-2 divergence blocks commit when Simplex is disabled.
    VoteDigest lock[kMaxRedundancyReplicas] {};
    lock[0] = makeDigest(20U, 1U, 0x11U, 0U);
    lock[1] = makeDigest(20U, 2U, 0x22U, 1U);
    d       = RedundancyVoter::evaluate(lock, 2U, 2U, false);
    EXPECT_EQ(d.outcome, VoteOutcome::DivergedNoQuorum);
    EXPECT_EQ(d.dissentingMask, 0x3U);

    // Lockstep divergence falls back to Simplex when enabled.
    d = RedundancyVoter::evaluate(lock, 2U, 2U, true);
    EXPECT_EQ(d.outcome, VoteOutcome::SimplexFallback);
    EXPECT_EQ(d.winningIndex, 0U);

    // Pending while quorum remains reachable.
    VoteDigest partial[kMaxRedundancyReplicas] {};
    partial[0] = makeDigest(30U, 7U, 0x77U, 0U);
    d          = RedundancyVoter::evaluate(partial, 3U, 2U, false);
    EXPECT_EQ(d.outcome, VoteOutcome::Pending);

    // Two distinct replies with one voter still absent remains Pending for streaming TMR (3, 2).
    partial[1] = makeDigest(30U, 8U, 0x88U, 1U);
    d          = RedundancyVoter::evaluate(partial, 3U, 2U, false);
    EXPECT_EQ(d.outcome, VoteOutcome::Pending);

    // Terminal round treats absent/invalid voter 2 as failed: never Pending, sets bit 2.
    d = RedundancyVoter::evaluate(partial, 3U, 2U, false, true);
    EXPECT_EQ(d.outcome, VoteOutcome::DivergedNoQuorum);
    EXPECT_EQ(d.dissentingMask, 0x7U);

    d = RedundancyVoter::evaluate(partial, 3U, 2U, true, true);
    EXPECT_EQ(d.outcome, VoteOutcome::SimplexFallback);
    EXPECT_EQ(d.winningIndex, 0U);
    EXPECT_EQ(d.dissentingMask, 0x7U);

    VoteDigest single[kMaxRedundancyReplicas] {};
    single[0] = makeDigest(31U, 9U, 0x99U, 0U);
    d         = RedundancyVoter::evaluate(single, 3U, 2U, false, true);
    EXPECT_EQ(d.outcome, VoteOutcome::DivergedNoQuorum);
    EXPECT_EQ(d.dissentingMask, 0x7U);

    d = RedundancyVoter::evaluate(single, 3U, 2U, true, true);
    EXPECT_EQ(d.outcome, VoteOutcome::SimplexFallback);
    EXPECT_EQ(d.winningIndex, 0U);
    EXPECT_EQ(d.dissentingMask, (1U << 1U) | (1U << 2U));
}

TEST(RedundancyGroupTest, ActiveStandbyEnforcesSingleGateAndEdacUeCutover)
{
    RedundancyGroupTable<4U> table {};
    ASSERT_TRUE(table.configureGroup(makeSpec(1U, 1U, 1U, 1U, false), 4U));
    const RedundancyGroup* g = table.findGroup(1U);
    ASSERT_NE(g, nullptr);
    EXPECT_EQ(g->replicas[0].cpuAffinity, 0U);
    EXPECT_EQ(g->replicas[1].cpuAffinity, 1U);

    ASSERT_TRUE(table.attachReplica(1U, 0U, 100ULL, 0x1000ULL, 0ULL));
    ASSERT_TRUE(table.attachReplica(1U, 1U, 101ULL, 0x2000ULL, 0ULL));
    EXPECT_EQ(table.countOpenOutputGates(1U), 1U);
    EXPECT_TRUE(g->replicas[0].outputGateOpen);
    EXPECT_FALSE(g->replicas[1].outputGateOpen);
    EXPECT_EQ(g->replicas[1].role, ReplicaRole::HotStandby);

    EXPECT_TRUE(table.recordHeartbeat(1U, 0U, 10ULL));
    EXPECT_EQ(table.checkHeartbeats(25ULL), 0U);

    // EDAC UE immediately revokes primary and promotes HotStandby.
    EXPECT_EQ(table.reportEdacUeByPml4(0x1000ULL, 26ULL), 1U);
    EXPECT_EQ(g->replicas[0].role, ReplicaRole::Quarantined);
    EXPECT_FALSE(g->replicas[0].outputGateOpen);
    EXPECT_EQ(g->replicas[0].lastFault, FaultReason::EdacUncorrectable);
    EXPECT_EQ(g->replicas[1].role, ReplicaRole::ActivePrimary);
    EXPECT_TRUE(g->replicas[1].outputGateOpen);
    EXPECT_EQ(table.countOpenOutputGates(1U), 1U);

    // Heartbeat timeout revokes replica 1 when no standby remains.
    EXPECT_EQ(table.checkHeartbeats(100ULL), 1U);
    EXPECT_EQ(table.countOpenOutputGates(1U), 0U);

    // Replenish returns quarantined replica strictly as HotStandby (gate closed).
    ASSERT_TRUE(table.replenishStandby(1U, 0U, 102ULL, 0x3000ULL, 101ULL));
    EXPECT_EQ(g->replicas[0].role, ReplicaRole::HotStandby);
    EXPECT_FALSE(g->replicas[0].outputGateOpen);
    EXPECT_FALSE(table.replenishStandby(1U, 0U, 103ULL, 0x4000ULL, 102ULL));
    EXPECT_TRUE(table.reportReplicaFault(1U, 0U, FaultReason::ManualRevoke, 103ULL));
}

TEST(RedundancyGroupTest, VotingQuarantinesDissenterPromotesStandbyAndEntersSimplex)
{
    RedundancyGroupTable<4U> table {};
    ASSERT_TRUE(table.configureGroup(makeSpec(3U, 3U, 2U, 1U, true), 4U));
    ASSERT_TRUE(table.attachReplica(3U, 0U, 200ULL, 0x10000ULL, 0ULL));
    ASSERT_TRUE(table.attachReplica(3U, 1U, 201ULL, 0x20000ULL, 0ULL));
    ASSERT_TRUE(table.attachReplica(3U, 2U, 202ULL, 0x30000ULL, 0ULL));
    ASSERT_TRUE(table.attachReplica(3U, 3U, 203ULL, 0x40000ULL, 0ULL));

    VoteDigest votes[kMaxRedundancyReplicas] {};
    votes[0]             = makeDigest(7U, 42U, 0x1234U, 0U);
    votes[1]             = makeDigest(7U, 99U, 0xBAD0U, 1U);
    votes[2]             = makeDigest(7U, 42U, 0x1234U, 2U);
    const VoteDecision d = table.evaluateVoteRound(3U, votes, 5ULL);
    EXPECT_EQ(d.outcome, VoteOutcome::Committed);
    const RedundancyGroup* g = table.findGroup(3U);
    ASSERT_NE(g, nullptr);
    EXPECT_EQ(g->replicas[1].role, ReplicaRole::Quarantined);
    EXPECT_EQ(g->replicas[3].role, ReplicaRole::ActiveVoter);

    // Losing two more voters drops active voters below K=2 and triggers SimplexSafe.
    ASSERT_TRUE(table.reportReplicaFault(3U, 0U, FaultReason::ProcessExit, 6ULL));
    ASSERT_TRUE(table.reportReplicaFault(3U, 2U, FaultReason::ProcessExit, 7ULL));
    EXPECT_TRUE(g->inSimplexFallback);
    EXPECT_EQ(table.countOpenOutputGates(3U), 1U);

    RedundancyTelemetry tel {};
    EXPECT_TRUE(table.copyTelemetry(0xABCDULL, tel));
    EXPECT_EQ(tel.groupCount, 1ULL);
    EXPECT_EQ(tel.votedCommits, 1ULL);
    EXPECT_EQ(tel.divergences, 1ULL);
    EXPECT_EQ(tel.failovers, 1ULL);
    EXPECT_EQ(tel.simplexFallbacks, 1ULL);
    EXPECT_EQ(tel.activeFlags, 0xABCDULL);

    table.reset();
    EXPECT_EQ(table.telemetry(0ULL).groupCount, 0ULL);
    EXPECT_EQ(table.groupAt(0U), nullptr);
}

TEST(RedundancyGroupTest, FormatsProcRedundancyTelemetry)
{
    int32_t pid = 0;
    int32_t fd  = -1;
    EXPECT_EQ(ProcFs::parsePathWithCaller("/proc/redundancy", 1, pid, fd), ProcPathKind::Redundancy);

    RedundancyTelemetry info {};
    info.groupCount       = 3ULL;
    info.activeReplicas   = 6ULL;
    info.standbyReplicas  = 3ULL;
    info.votedCommits     = 12ULL;
    info.quorumFailures   = 1ULL;
    info.divergences      = 2ULL;
    info.failovers        = 3ULL;
    info.edacUeCutovers   = 1ULL;
    info.simplexFallbacks = 1ULL;
    info.activeFlags      = 0x1234ULL;

    char buf[512] {};
    const size_t n = ProcFs::formatRedundancyInfo(info, buf, sizeof(buf));
    ASSERT_GT(n, 40U);
    const std::string text(buf, n);
    EXPECT_NE(text.find("RedundancyFlags:    0x0000000000001234\n"), std::string::npos);
    EXPECT_NE(text.find("GroupCount:         3\n"), std::string::npos);
    EXPECT_NE(text.find("VotedCommits:       12\n"), std::string::npos);
    EXPECT_NE(text.find("EdacUeCutovers:     1\n"), std::string::npos);
    EXPECT_NE(text.find("SimplexFallbacks:   1\n"), std::string::npos);
}

TEST(StandbyFailoverTest, EnforcesDisjointArmingAndEdacUeCutover)
{
    using victorios::mm::EdacCodec;
    using victorios::mm::EdacUePolicy;
    using victorios::sys::FailoverPhase;
    using victorios::sys::FailoverStep;
    using victorios::sys::isCorruptibleEdacCodec;
    using victorios::sys::shouldPanicOnEdacUe;
    using victorios::sys::StandbyFailoverController;

    EXPECT_FALSE(isCorruptibleEdacCodec(EdacCodec::Off));
    EXPECT_TRUE(isCorruptibleEdacCodec(EdacCodec::Crc32c));
    EXPECT_TRUE(isCorruptibleEdacCodec(EdacCodec::SecDed64));
    EXPECT_TRUE(isCorruptibleEdacCodec(EdacCodec::ReplicaCrc));

    EXPECT_FALSE(shouldPanicOnEdacUe(EdacUePolicy::Log, false));
    EXPECT_FALSE(shouldPanicOnEdacUe(EdacUePolicy::SigBus, false));
    EXPECT_TRUE(shouldPanicOnEdacUe(EdacUePolicy::Panic, false));
    EXPECT_FALSE(shouldPanicOnEdacUe(EdacUePolicy::Panic, true));

    StandbyFailoverController ctrl {};
    EXPECT_FALSE(ctrl.isActive());
    EXPECT_FALSE(ctrl.isPromoted());
    EXPECT_EQ(ctrl.phase(), FailoverPhase::Inactive);
    EXPECT_FALSE(ctrl.arm(0ULL, 0x2000ULL));
    EXPECT_FALSE(ctrl.arm(0x1000ULL, 0ULL));
    EXPECT_FALSE(ctrl.arm(0x1000ULL, 0x1000ULL));

    bool reportCrash = true;
    EXPECT_EQ(ctrl.pollFailover(true, false, reportCrash), FailoverStep::None);
    EXPECT_FALSE(reportCrash);
    EXPECT_FALSE(ctrl.notifyEdacUe(0x1000ULL));
    EXPECT_EQ(ctrl.pollShutdown(false), FailoverStep::None);

    ASSERT_TRUE(ctrl.arm(0x1000ULL, 0x2000ULL));
    EXPECT_TRUE(ctrl.isActive());
    EXPECT_FALSE(ctrl.isPromoted());
    EXPECT_EQ(ctrl.primaryPml4(), 0x1000ULL);
    EXPECT_EQ(ctrl.standbyPml4(), 0x2000ULL);
    EXPECT_EQ(ctrl.pollFailover(false, false, reportCrash), FailoverStep::None);
    EXPECT_FALSE(ctrl.notifyEdacUe(0ULL));
    EXPECT_FALSE(ctrl.notifyEdacUe(0x9999ULL));
    ASSERT_TRUE(ctrl.notifyEdacUe(0x1000ULL));

    EXPECT_EQ(ctrl.pollFailover(false, true, reportCrash), FailoverStep::RevokePrimary);
    EXPECT_FALSE(reportCrash);
    EXPECT_EQ(ctrl.phase(), FailoverPhase::RevokingPrimary);
    EXPECT_EQ(ctrl.pollFailover(false, true, reportCrash), FailoverStep::WaitPrimaryOffCpu);
    EXPECT_FALSE(reportCrash);
    EXPECT_EQ(ctrl.pollFailover(false, false, reportCrash), FailoverStep::PromoteStandby);
    EXPECT_FALSE(reportCrash);
    EXPECT_TRUE(ctrl.isPromoted());
    EXPECT_EQ(ctrl.pollFailover(true, false, reportCrash), FailoverStep::None);
    EXPECT_EQ(ctrl.pollShutdown(false), FailoverStep::None);
    EXPECT_FALSE(ctrl.notifyEdacUe(0x1000ULL));

    ctrl.reset();
    EXPECT_FALSE(ctrl.isActive());
    EXPECT_EQ(ctrl.primaryPml4(), 0ULL);
    EXPECT_EQ(ctrl.standbyPml4(), 0ULL);
}

TEST(StandbyFailoverTest, ReportsCrashOnceAndWaitsOffCpuOnShutdown)
{
    using victorios::sys::FailoverPhase;
    using victorios::sys::FailoverStep;
    using victorios::sys::StandbyFailoverController;

    StandbyFailoverController ctrl {};
    ASSERT_TRUE(ctrl.arm(0x3000ULL, 0x4000ULL));

    bool reportCrash = false;
    EXPECT_EQ(ctrl.pollFailover(true, true, reportCrash), FailoverStep::RevokePrimary);
    EXPECT_TRUE(reportCrash);
    EXPECT_EQ(ctrl.pollFailover(true, true, reportCrash), FailoverStep::WaitPrimaryOffCpu);
    EXPECT_FALSE(reportCrash);
    EXPECT_EQ(ctrl.pollFailover(true, false, reportCrash), FailoverStep::PromoteStandby);
    EXPECT_FALSE(reportCrash);

    ASSERT_TRUE(ctrl.arm(0x5000ULL, 0x6000ULL));
    EXPECT_EQ(ctrl.pollShutdown(true), FailoverStep::StopStandby);
    EXPECT_EQ(ctrl.phase(), FailoverPhase::ShuttingDown);
    EXPECT_EQ(ctrl.pollShutdown(true), FailoverStep::WaitStandbyOffCpu);
    EXPECT_EQ(ctrl.pollShutdown(false), FailoverStep::ReclaimStandby);
    EXPECT_EQ(ctrl.phase(), FailoverPhase::Inactive);
    EXPECT_FALSE(ctrl.isActive());
}

TEST(StandbyFailoverTest, ParsesLiveFaultInjectModes)
{
    using victorios::sys::LiveFaultInjectMode;
    using victorios::sys::parseLiveFaultInjectMode;

    EXPECT_EQ(parseLiveFaultInjectMode(""), LiveFaultInjectMode::Scrub);
    EXPECT_EQ(parseLiveFaultInjectMode("\n"), LiveFaultInjectMode::Scrub);
    EXPECT_EQ(parseLiveFaultInjectMode("  scrub\r\n"), LiveFaultInjectMode::Scrub);
    EXPECT_EQ(parseLiveFaultInjectMode("pf"), LiveFaultInjectMode::PageFault);
    EXPECT_EQ(parseLiveFaultInjectMode("\tpage_fault \n"), LiveFaultInjectMode::PageFault);
    EXPECT_EQ(parseLiveFaultInjectMode("posix_standby_ue"), LiveFaultInjectMode::PosixStandbyUe);
    EXPECT_EQ(parseLiveFaultInjectMode("ce_migrate\n"), LiveFaultInjectMode::CeMigrate);
    EXPECT_EQ(parseLiveFaultInjectMode("unknown"), LiveFaultInjectMode::Scrub);
}

TEST(RedundancyConfigTest, ParsesHybridWatchdogInflightSettingsAndRecommendedWake)
{
    const RedundancyBuildCaps full { true, true, true, true };
    const char* cfgText = "redundancy.enabled = true\n"
                          "redundancy.default_heartbeat_ticks = 400\n"
                          "redundancy.default_inflight_ticks = 40\n"
                          "group.drv.service_id = 1\n"
                          "group.drv.voters = 1\n"
                          "group.drv.quorum = 1\n"
                          "group.drv.standbys = 1\n"
                          "group.drv.inflight_ticks = 25\n"
                          "group.net.service_id = 4\n"
                          "group.net.voters = 2\n"
                          "group.net.quorum = 2\n"
                          "group.net.standbys = 1\n"
                          "group.vfs.service_id = 3\n"
                          "group.vfs.voters = 1\n"
                          "group.vfs.quorum = 1\n"
                          "group.vfs.standbys = 0\n"
                          "group.vfs.inflight_ticks = 0\n";

    RedundancyRuntimeConfig parsed {};
    ASSERT_TRUE(RedundancyConfigParser::parse(asSpan(cfgText), full, parsed));
    EXPECT_EQ(parsed.defaultHeartbeatTicks, 400ULL);
    EXPECT_EQ(parsed.defaultInflightTicks, 40ULL);
    EXPECT_EQ(parsed.groups[0].inflightTimeoutTicks, 25ULL);
    EXPECT_EQ(parsed.groups[1].inflightTimeoutTicks, 40ULL);
    EXPECT_EQ(parsed.groups[2].inflightTimeoutTicks, 0ULL);
    EXPECT_EQ(RedundancyConfigParser::recommendedIdleWakeTicks(0ULL), 0ULL);
    EXPECT_EQ(RedundancyConfigParser::recommendedIdleWakeTicks(1ULL), 1ULL);
    EXPECT_EQ(RedundancyConfigParser::recommendedIdleWakeTicks(50ULL), 25ULL);
    EXPECT_EQ(RedundancyConfigParser::recommendedIdleWakeTicks(500ULL), 250ULL);
    EXPECT_FALSE(RedundancyConfigParser::parse(asSpan("redundancy.default_inflight_ticks = 9999999\n"), full, parsed));
    EXPECT_FALSE(RedundancyConfigParser::parse(asSpan("group.drv.inflight_ticks = bad\n"), full, parsed));
}

TEST(RedundancyGroupTest, EnforcesHybridIdentityHeartbeatAndInflightDeadlines)
{
    RedundancyGroupTable<2U> table {};
    RedundancyGroupSpec spec   = makeSpec(1U, 1U, 1U, 1U, false);
    spec.heartbeatTimeoutTicks = 500ULL;
    spec.inflightTimeoutTicks  = 20ULL;
    ASSERT_TRUE(table.configureGroup(spec, 4U));
    ASSERT_TRUE(table.attachReplica(1U, 0U, 10ULL, 0x1000ULL, 1ULL));
    ASSERT_TRUE(table.attachReplica(1U, 1U, 11ULL, 0x2000ULL, 1ULL));

    uint64_t wakeTicks = 0ULL;
    EXPECT_FALSE(table.recordHeartbeatByIdentity(0ULL, 0x1000ULL, 10ULL, wakeTicks));
    EXPECT_FALSE(table.recordHeartbeatByIdentity(10ULL, 0x9999ULL, 10ULL, wakeTicks));
    EXPECT_TRUE(table.recordHeartbeatByIdentity(10ULL, 0x1000ULL, 100ULL, wakeTicks));
    EXPECT_EQ(wakeTicks, 250ULL);
    EXPECT_TRUE(table.recordHeartbeatByIdentity(11ULL, 0x2000ULL, 100ULL, wakeTicks));
    EXPECT_EQ(wakeTicks, 250ULL);

    // Distinct rapid requests reset the in-flight start tick and do not trip.
    ASSERT_TRUE(table.updateReplicaInflight(1U, 0U, true, 1ULL, 110ULL));
    EXPECT_EQ(table.checkHeartbeats(125ULL), 0U);
    ASSERT_TRUE(table.updateReplicaInflight(1U, 0U, true, 2ULL, 125ULL));
    EXPECT_EQ(table.checkHeartbeats(140ULL), 0U);
    ASSERT_TRUE(table.updateReplicaInflight(1U, 0U, false, 2ULL, 141ULL));
    EXPECT_EQ(table.checkHeartbeats(200ULL), 0U);

    // Stuck in-flight request (same seq) trips InflightTimeout before idle deadline.
    ASSERT_TRUE(table.updateReplicaInflight(1U, 0U, true, 3ULL, 210ULL));
    uint64_t expired[2] {};
    FaultReason reasons[2] {};
    EXPECT_EQ(table.checkHeartbeats(231ULL, expired, 2U, reasons), 1U);
    EXPECT_EQ(expired[0], 0x1000ULL);
    EXPECT_EQ(reasons[0], FaultReason::InflightTimeout);
    const RedundancyGroup* const g = table.findGroup(1U);
    ASSERT_NE(g, nullptr);
    EXPECT_EQ(g->replicas[0].role, ReplicaRole::Quarantined);
    EXPECT_EQ(g->replicas[0].lastFault, FaultReason::InflightTimeout);
    EXPECT_EQ(g->replicas[1].role, ReplicaRole::ActivePrimary);
    EXPECT_FALSE(table.recordHeartbeatByIdentity(10ULL, 0x1000ULL, 240ULL, wakeTicks));

    victorios::sys::StandbyFailoverController ctrl {};
    ASSERT_TRUE(ctrl.arm(0x1000ULL, 0x2000ULL));
    EXPECT_FALSE(ctrl.notifyHeartbeatTimeout(0x9999ULL));
    EXPECT_TRUE(ctrl.notifyHeartbeatTimeout(0x1000ULL));
    bool reportCrash = false;
    EXPECT_EQ(ctrl.pollFailover(false, false, reportCrash), victorios::sys::FailoverStep::RevokePrimary);
    EXPECT_FALSE(reportCrash);
    EXPECT_EQ(ctrl.pollFailover(false, false, reportCrash), victorios::sys::FailoverStep::PromoteStandby);
    EXPECT_EQ(ctrl.activeSlot(), 1U);
    EXPECT_EQ(ctrl.standbySlot(), 0U);
    EXPECT_TRUE(ctrl.canRespawnStandby());
}

TEST(RedundancyGroupTest, SupportsSymmetricFailoverRespawnAndModeParsing)
{
    EXPECT_EQ(victorios::sys::parseLiveFaultInjectMode("idle_stall\n"), victorios::sys::LiveFaultInjectMode::IdleStall);
    EXPECT_EQ(
        victorios::sys::parseLiveFaultInjectMode("heartbeat_stall"), victorios::sys::LiveFaultInjectMode::IdleStall);
    EXPECT_EQ(victorios::sys::parseLiveFaultInjectMode("inflight_stall\n"),
        victorios::sys::LiveFaultInjectMode::InflightStall);
    EXPECT_EQ(
        victorios::sys::parseLiveFaultInjectMode("double_scrub\n"), victorios::sys::LiveFaultInjectMode::DoubleScrub);
    EXPECT_EQ(
        victorios::sys::parseLiveFaultInjectMode("vote_lockstep\n"), victorios::sys::LiveFaultInjectMode::VoteLockstep);
    EXPECT_EQ(victorios::sys::parseLiveFaultInjectMode("vote_tmr\n"), victorios::sys::LiveFaultInjectMode::VoteTmr);
    EXPECT_EQ(
        victorios::sys::parseLiveFaultInjectMode("net_edac_ue\n"), victorios::sys::LiveFaultInjectMode::NetEdacUe);
    EXPECT_EQ(
        victorios::sys::parseLiveFaultInjectMode("user_sigbus\n"), victorios::sys::LiveFaultInjectMode::UserSigBus);
    EXPECT_EQ(victorios::sys::parseLiveFaultInjectMode("vfs_standby_ue\n"),
        victorios::sys::LiveFaultInjectMode::VfsStandbyUe);
    EXPECT_EQ(
        victorios::sys::parseLiveFaultInjectMode("vfs_tmr_sdc\n"), victorios::sys::LiveFaultInjectMode::VfsTmrSdc);
    EXPECT_EQ(victorios::sys::parseLiveFaultInjectMode("vfs_tmr_ue\n"), victorios::sys::LiveFaultInjectMode::VfsTmrUe);
    EXPECT_EQ(victorios::sys::parseLiveFaultInjectMode("blk_scrub\n"), victorios::sys::LiveFaultInjectMode::BlkScrub);
    EXPECT_EQ(victorios::sys::parseLiveFaultInjectMode("blk_idle_stall\n"),
        victorios::sys::LiveFaultInjectMode::BlkIdleStall);
    EXPECT_EQ(victorios::sys::parseLiveFaultInjectMode("blk_inflight_stall\n"),
        victorios::sys::LiveFaultInjectMode::BlkInflightStall);

    victorios::sys::StandbyFailoverController ctrl {};
    ASSERT_TRUE(ctrl.arm(0x1000ULL, 0x2000ULL));
    EXPECT_FALSE(ctrl.completeStandbyRespawn(0x3000ULL));
    bool reportCrash = false;
    for (uint32_t round = 0U; round < victorios::sys::kMaxStandbyRespawns; ++round) {
        const uint8_t beforeSlot   = ctrl.activeSlot();
        const uint64_t activePml4  = ctrl.primaryPml4();
        const uint64_t nextStandby = 0x3000ULL + (static_cast<uint64_t>(round) * 0x1000ULL);
        EXPECT_TRUE(ctrl.notifyEdacUe(activePml4));
        EXPECT_EQ(ctrl.pollFailover(false, true, reportCrash), victorios::sys::FailoverStep::RevokePrimary);
        EXPECT_EQ(ctrl.pollFailover(false, false, reportCrash), victorios::sys::FailoverStep::PromoteStandby);
        EXPECT_EQ(ctrl.activeSlot(), static_cast<uint8_t>(1U - beforeSlot));
        EXPECT_FALSE(ctrl.completeStandbyRespawn(0ULL));
        EXPECT_FALSE(ctrl.completeStandbyRespawn(ctrl.primaryPml4()));
        ASSERT_TRUE(ctrl.completeStandbyRespawn(nextStandby));
        EXPECT_EQ(ctrl.respawnCount(), round + 1U);
        EXPECT_EQ(ctrl.phase(), victorios::sys::FailoverPhase::Armed);
    }
    EXPECT_TRUE(ctrl.notifyEdacUe(ctrl.primaryPml4()));
    EXPECT_EQ(ctrl.pollFailover(false, false, reportCrash), victorios::sys::FailoverStep::RevokePrimary);
    EXPECT_EQ(ctrl.pollFailover(false, false, reportCrash), victorios::sys::FailoverStep::PromoteStandby);
    EXPECT_FALSE(ctrl.canRespawnStandby());
    EXPECT_FALSE(ctrl.completeStandbyRespawn(0x9000ULL));
}

TEST(RedundancyGroupTest, PreemptsPriorityThreadToIdleForFailoverService)
{
    victorios::sched::Scheduler sched {};
    victorios::sched::ThreadControlBlock idle {};
    victorios::sched::ThreadControlBlock worker {};
    idle.tid             = 1ULL;
    idle.isCpuIdle       = true;
    worker.tid           = 2ULL;
    worker.isUser        = true;
    worker.schedPolicy   = victorios::sched::kSchedRr;
    worker.schedPriority = victorios::sched::kSchedPriorityMax;
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&worker));
    ASSERT_EQ(sched.scheduleNextForCpu(0U), &worker);
    ASSERT_EQ(sched.preemptToIdleOnCpu(0U), &idle);
    EXPECT_EQ(worker.state, victorios::sched::ThreadState::Ready);
}

TEST(RedundancyGroupTest, SimplexFallbackPromotesSurvivingReplicaWithOpenGate)
{
    RedundancyGroupTable<2U> table {};
    ASSERT_TRUE(table.configureGroup(makeSpec(4U, 2U, 2U, 1U, true), 4U));
    ASSERT_TRUE(table.attachReplica(4U, 0U, 20ULL, 0x1000ULL, 1ULL));
    ASSERT_TRUE(table.attachReplica(4U, 1U, 21ULL, 0x2000ULL, 1ULL));
    ASSERT_TRUE(table.attachReplica(4U, 2U, 22ULL, 0x3000ULL, 1ULL));
    VoteDigest split[kMaxRedundancyReplicas] {};
    split[0] = makeDigest(1U, 11ULL, 0x11U, 0U);
    split[1] = makeDigest(1U, 22ULL, 0x22U, 1U);
    uint8_t slotMap[kMaxRedundancyReplicas] { 0U, 1U, 0U, 0U };
    const VoteDecision d = table.evaluateActiveVoteRound(4U, split, slotMap, 2U, 5ULL);
    ASSERT_EQ(d.outcome, VoteOutcome::SimplexFallback);
    const RedundancyGroup* const g = table.findGroup(4U);
    ASSERT_NE(g, nullptr);
    EXPECT_EQ(g->replicas[0].role, ReplicaRole::Quarantined);
    EXPECT_EQ(g->replicas[1].role, ReplicaRole::Quarantined);
    EXPECT_EQ(g->replicas[2].role, ReplicaRole::SimplexSafe);
    EXPECT_TRUE(g->replicas[2].outputGateOpen);
    EXPECT_EQ(table.countOpenOutputGates(4U), 1U);
}

} // namespace
