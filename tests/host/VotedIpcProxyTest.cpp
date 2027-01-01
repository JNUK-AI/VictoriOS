#include "victorios/sys/VotedIpcProxy.hpp"
#include "victorios/net/NetSocketTypes.hpp"

#include <cstddef>
#include <cstdint>
#include <gtest/gtest.h>

namespace {

using victorios::abi::IpcMessage;
using victorios::ipc::NetOp;
using victorios::sys::FaultReason;
using victorios::sys::kMaxRedundancyReplicas;
using victorios::sys::RedundancyGroup;
using victorios::sys::RedundancyGroupSpec;
using victorios::sys::RedundancyGroupTable;
using victorios::sys::ReplicaRole;
using victorios::sys::VoteDecision;
using victorios::sys::VotedFaultInjectKind;
using victorios::sys::VoteDigest;
using victorios::sys::VotedIpcPlan;
using victorios::sys::VotedIpcProxy;
using victorios::sys::VotedReplicaState;
using victorios::sys::VoteOutcome;

static_assert(offsetof(victorios::net::NetEndpointAddr, family) == 0U);
static_assert(offsetof(victorios::net::NetEndpointAddr, ipv4) == 4U);

RedundancyGroupSpec makeNetSpec(uint8_t voters, uint8_t quorum, uint8_t standbys, bool simplex)
{
    RedundancyGroupSpec spec {};
    spec.serviceId             = 4U;
    spec.voters                = voters;
    spec.quorum                = quorum;
    spec.standbys              = standbys;
    spec.heartbeatTimeoutTicks = 500ULL;
    spec.simplexFallback       = simplex;
    spec.autoCutoverOnEdacUe   = true;
    spec.distinctCpuAffinity   = true;
    spec.enabled               = true;
    return spec;
}

IpcMessage makeReply(NetOp op, uint64_t r0, uint64_t r1 = 0ULL)
{
    IpcMessage rep {};
    rep.label   = static_cast<uint64_t>(op);
    rep.regs[0] = r0;
    rep.regs[1] = r1;
    return rep;
}

TEST(VotedIpcProxyTest, RejectsInvalidConfigurationTuples)
{
    VotedIpcProxy proxy {};
    EXPECT_FALSE(proxy.isActive());
    EXPECT_FALSE(proxy.configure(0U, 2U, 2U, 1U, true));
    EXPECT_FALSE(proxy.configure(4U, 1U, 1U, 1U, true));
    EXPECT_FALSE(proxy.configure(4U, 2U, 1U, 1U, true));
    EXPECT_FALSE(proxy.configure(4U, 3U, 2U, 2U, true));
    EXPECT_FALSE(proxy.isActive());
    EXPECT_EQ(proxy.stateOf(9U), VotedReplicaState::Unused);
}

TEST(VotedIpcProxyTest, LockstepCommitAndSimplexFallbackOnDivergence)
{
    RedundancyGroupTable<2U> table {};
    ASSERT_TRUE(table.configureGroup(makeNetSpec(2U, 2U, 1U, true), 4U));
    ASSERT_TRUE(table.attachReplica(4U, 0U, 10ULL, 0x1000ULL, 1ULL));
    ASSERT_TRUE(table.attachReplica(4U, 1U, 11ULL, 0x2000ULL, 1ULL));
    ASSERT_TRUE(table.attachReplica(4U, 2U, 12ULL, 0x3000ULL, 1ULL));

    VotedIpcProxy proxy {};
    ASSERT_TRUE(proxy.configure(4U, 2U, 2U, 1U, true));
    EXPECT_EQ(proxy.replicaCount(), 3U);

    const uint8_t okBuf[4] { 1U, 2U, 3U, 4U };
    const VotedIpcPlan p0 = proxy.buildCallPlan(static_cast<uint64_t>(NetOp::Socket), nullptr, 0U, 0, false);
    EXPECT_FALSE(p0.hardwarePassthrough);
    EXPECT_EQ(p0.voterCount, 2U);
    EXPECT_EQ(p0.standbyCount, 1U);

    VoteDigest agree[kMaxRedundancyReplicas] {};
    agree[0]              = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::Socket, 0ULL), okBuf, sizeof(okBuf), 0U);
    agree[1]              = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::Socket, 0ULL), okBuf, sizeof(okBuf), 1U);
    const VoteDecision d0 = table.evaluateActiveVoteRound(4U, agree, p0.voterSlots, p0.voterCount, 2ULL);
    EXPECT_EQ(d0.outcome, VoteOutcome::Committed);
    uint8_t qMask = 0U;
    uint8_t pMask = 0U;
    proxy.applyVoteDecision(d0, p0, qMask, pMask);
    EXPECT_EQ(qMask, 0U);
    EXPECT_EQ(pMask, 0U);

    // Payload CRC mismatch must fail agreement even when registers match.
    const uint8_t badBuf[4] { 1U, 2U, 3U, 9U };
    VoteDigest split[kMaxRedundancyReplicas] {};
    split[0] = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::RecvFrom, 4ULL), okBuf, sizeof(okBuf), 0U);
    split[1] = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::RecvFrom, 4ULL), badBuf, sizeof(badBuf), 1U);
    const VoteDecision d1 = table.evaluateActiveVoteRound(4U, split, p0.voterSlots, p0.voterCount, 3ULL);
    EXPECT_EQ(d1.outcome, VoteOutcome::SimplexFallback);
    proxy.applyVoteDecision(d1, p0, qMask, pMask);
    EXPECT_EQ(qMask, (1U << 0U) | (1U << 1U));
    EXPECT_TRUE(proxy.inSimplexMode());
    EXPECT_EQ(proxy.stateOf(0U), VotedReplicaState::Quarantined);
    EXPECT_EQ(proxy.stateOf(1U), VotedReplicaState::Quarantined);
    EXPECT_EQ(proxy.stateOf(2U), VotedReplicaState::SimplexSafe);

    const VotedIpcPlan pAfter = proxy.buildCallPlan(static_cast<uint64_t>(NetOp::Bind), nullptr, 0U, 0, false);
    EXPECT_TRUE(pAfter.simplexMode);
    EXPECT_EQ(pAfter.voterCount, 1U);
    EXPECT_EQ(pAfter.voterSlots[0], 2U);
}

TEST(VotedIpcProxyTest, LockstepWithoutSimplexReturnsDivergedNoQuorum)
{
    RedundancyGroupTable<2U> table {};
    ASSERT_TRUE(table.configureGroup(makeNetSpec(2U, 2U, 0U, false), 4U));
    ASSERT_TRUE(table.attachReplica(4U, 0U, 10ULL, 0x1000ULL, 1ULL));
    ASSERT_TRUE(table.attachReplica(4U, 1U, 11ULL, 0x2000ULL, 1ULL));
    VotedIpcProxy proxy {};
    ASSERT_TRUE(proxy.configure(4U, 2U, 2U, 0U, false));
    const VotedIpcPlan plan = proxy.buildCallPlan(static_cast<uint64_t>(NetOp::Listen), nullptr, 0U, 0, false);
    VoteDigest split[kMaxRedundancyReplicas] {};
    split[0]             = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::Listen, 0ULL), nullptr, 0U, 0U);
    split[1]             = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::Listen, 99ULL), nullptr, 0U, 1U);
    const VoteDecision d = table.evaluateActiveVoteRound(4U, split, plan.voterSlots, plan.voterCount, 2ULL);
    EXPECT_EQ(d.outcome, VoteOutcome::DivergedNoQuorum);
    uint8_t qMask = 0U;
    uint8_t pMask = 0U;
    proxy.applyVoteDecision(d, plan, qMask, pMask);
    EXPECT_EQ(qMask, static_cast<uint8_t>((1U << 0U) | (1U << 1U)));
    EXPECT_EQ(pMask, 0U);
    EXPECT_EQ(proxy.stateOf(0U), VotedReplicaState::Quarantined);
    EXPECT_EQ(proxy.stateOf(1U), VotedReplicaState::Quarantined);
    EXPECT_FALSE(proxy.inSimplexMode());
}

TEST(VotedIpcProxyTest, TmrMasksDissenterPromotesStandbyAndMapsSecondDissenter)
{
    RedundancyGroupTable<2U> table {};
    ASSERT_TRUE(table.configureGroup(makeNetSpec(3U, 2U, 1U, true), 4U));
    for (uint32_t r = 0U; r < 4U; ++r) {
        ASSERT_TRUE(table.attachReplica(4U, r, 100ULL + r, 0x1000ULL * (r + 1U), 1ULL));
    }
    VotedIpcProxy proxy {};
    ASSERT_TRUE(proxy.configure(4U, 3U, 2U, 1U, true));

    // One-shot SDC fires strictly on round 3.
    EXPECT_FALSE(proxy.shouldInjectSdc(VotedFaultInjectKind::TmrSdc));
    EXPECT_FALSE(proxy.shouldInjectSdc(VotedFaultInjectKind::TmrSdc));
    EXPECT_TRUE(proxy.shouldInjectSdc(VotedFaultInjectKind::TmrSdc));
    EXPECT_FALSE(proxy.shouldInjectSdc(VotedFaultInjectKind::TmrSdc));
    EXPECT_EQ(proxy.votedRounds(), 4ULL);

    const VotedIpcPlan p1 = proxy.buildCallPlan(static_cast<uint64_t>(NetOp::Bind), nullptr, 0U, 0, false);
    ASSERT_EQ(p1.voterCount, 3U);
    VoteDigest r1[kMaxRedundancyReplicas] {};
    r1[0]                 = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::Bind, 0ULL), nullptr, 0U, 0U);
    r1[1]                 = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::Bind, 0x55AAULL), nullptr, 0U, 1U);
    r1[2]                 = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::Bind, 0ULL), nullptr, 0U, 2U);
    const VoteDecision d1 = table.evaluateActiveVoteRound(4U, r1, p1.voterSlots, p1.voterCount, 5ULL);
    EXPECT_EQ(d1.outcome, VoteOutcome::Committed);
    uint8_t qMask = 0U;
    uint8_t pMask = 0U;
    proxy.applyVoteDecision(d1, p1, qMask, pMask);
    EXPECT_EQ(qMask, static_cast<uint8_t>(1U << 1U));
    EXPECT_EQ(pMask, static_cast<uint8_t>(1U << 3U));

    // Next round operates on {0, 2, 3}; dissent at compact index 2 must quarantine physical slot 3!
    const VotedIpcPlan p2 = proxy.buildCallPlan(static_cast<uint64_t>(NetOp::Accept), nullptr, 0U, 0, false);
    ASSERT_EQ(p2.voterCount, 3U);
    EXPECT_EQ(p2.voterSlots[0], 0U);
    EXPECT_EQ(p2.voterSlots[1], 2U);
    EXPECT_EQ(p2.voterSlots[2], 3U);
    VoteDigest r2[kMaxRedundancyReplicas] {};
    r2[0]                 = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::Accept, 7ULL), nullptr, 0U, 0U);
    r2[1]                 = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::Accept, 7ULL), nullptr, 0U, 2U);
    r2[2]                 = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::Accept, 9ULL), nullptr, 0U, 3U);
    const VoteDecision d2 = table.evaluateActiveVoteRound(4U, r2, p2.voterSlots, p2.voterCount, 6ULL);
    EXPECT_EQ(d2.outcome, VoteOutcome::Committed);
    proxy.applyVoteDecision(d2, p2, qMask, pMask);
    EXPECT_EQ(qMask, static_cast<uint8_t>(1U << 3U));
    EXPECT_EQ(pMask, 0U);
    const RedundancyGroup* const g = table.findGroup(4U);
    ASSERT_NE(g, nullptr);
    EXPECT_EQ(g->replicas[1].role, ReplicaRole::Quarantined);
    EXPECT_EQ(g->replicas[1].lastFault, FaultReason::VoteDivergence);
    EXPECT_EQ(g->replicas[3].role, ReplicaRole::Quarantined);
    EXPECT_EQ(g->replicas[3].lastFault, FaultReason::VoteDivergence);
}

TEST(VotedIpcProxyTest, ClassifiesHardwarePassthroughAndLoopbackTraffic)
{
    VotedIpcProxy proxy {};
    ASSERT_TRUE(proxy.configure(4U, 2U, 2U, 1U, true));
    EXPECT_TRUE(
        proxy.buildCallPlan(static_cast<uint64_t>(NetOp::NicStatus), nullptr, 0U, -1, false).hardwarePassthrough);

    uint8_t loopback[8] { 2U, 0U, 0U, 0U, 0x01U, 0x00U, 0x00U, 0x7FU };
    uint8_t gateway[8] { 2U, 0U, 0U, 0U, 0x02U, 0x02U, 0x00U, 0x0AU };
    EXPECT_FALSE(proxy.buildCallPlan(static_cast<uint64_t>(NetOp::Connect), loopback, sizeof(loopback), 0, false)
            .hardwarePassthrough);
    EXPECT_TRUE(proxy.buildCallPlan(static_cast<uint64_t>(NetOp::Connect), gateway, sizeof(gateway), 0, false)
            .hardwarePassthrough);
    EXPECT_FALSE(proxy.buildCallPlan(static_cast<uint64_t>(NetOp::SendTo), gateway, sizeof(gateway), 0, false)
            .hardwarePassthrough);
    EXPECT_TRUE(proxy.buildCallPlan(static_cast<uint64_t>(NetOp::SendTo), gateway, sizeof(gateway), 0, true)
            .hardwarePassthrough);

    IpcMessage sockReq {};
    sockReq.label   = static_cast<uint64_t>(NetOp::Socket);
    sockReq.regs[0] = 2ULL;
    sockReq.regs[1] = 3ULL;
    sockReq.regs[2] = 1ULL;
    sockReq.regs[3] = 1ULL;
    proxy.trackSocketOp(static_cast<uint64_t>(NetOp::Socket), sockReq, 5LL);
    EXPECT_TRUE(proxy.buildCallPlan(static_cast<uint64_t>(NetOp::RecvFrom), nullptr, 0U, 5, false).hardwarePassthrough);
    EXPECT_FALSE(proxy.buildCallPlan(static_cast<uint64_t>(NetOp::AddRef), nullptr, 0U, 5, false).hardwarePassthrough);
    EXPECT_FALSE(
        proxy.buildCallPlan(static_cast<uint64_t>(NetOp::RecvFrom), nullptr, 0U, 4, false).hardwarePassthrough);
    IpcMessage closeReq {};
    closeReq.label   = static_cast<uint64_t>(NetOp::Close);
    closeReq.regs[0] = 5ULL;
    proxy.trackSocketOp(static_cast<uint64_t>(NetOp::Close), closeReq, 0LL);
    EXPECT_FALSE(
        proxy.buildCallPlan(static_cast<uint64_t>(NetOp::RecvFrom), nullptr, 0U, 5, false).hardwarePassthrough);

    proxy.markExternalSocket(2);
    EXPECT_TRUE(proxy.buildCallPlan(static_cast<uint64_t>(NetOp::PollFd), nullptr, 0U, 2, false).hardwarePassthrough);
    EXPECT_EQ(proxy.socketMeta(99).open, false);
}

TEST(VotedIpcProxyTest, SimplexFallbackHandlesZeroAndTwoStandbysCleanly)
{
    RedundancyGroupTable<2U> t0 {};
    ASSERT_TRUE(t0.configureGroup(makeNetSpec(2U, 2U, 0U, true), 4U));
    ASSERT_TRUE(t0.attachReplica(4U, 0U, 10ULL, 0x1000ULL, 1ULL));
    ASSERT_TRUE(t0.attachReplica(4U, 1U, 11ULL, 0x2000ULL, 1ULL));
    VotedIpcProxy p0 {};
    ASSERT_TRUE(p0.configure(4U, 2U, 2U, 0U, true));
    const VotedIpcPlan plan0 = p0.buildCallPlan(static_cast<uint64_t>(NetOp::Bind), nullptr, 0U, 0, false);
    VoteDigest split[kMaxRedundancyReplicas] {};
    split[0]              = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::Bind, 1ULL), nullptr, 0U, 0U);
    split[1]              = VotedIpcProxy::makeReplyDigest(makeReply(NetOp::Bind, 2ULL), nullptr, 0U, 1U);
    const VoteDecision d0 = t0.evaluateActiveVoteRound(4U, split, plan0.voterSlots, plan0.voterCount, 2ULL);
    uint8_t qMask         = 0U;
    uint8_t pMask         = 0U;
    p0.applyVoteDecision(d0, plan0, qMask, pMask);
    EXPECT_EQ(qMask, static_cast<uint8_t>(1U << 1U));
    EXPECT_EQ(pMask, 0U);
    EXPECT_EQ(p0.stateOf(0U), VotedReplicaState::SimplexSafe);
    EXPECT_EQ(t0.findGroup(4U)->replicas[0].role, ReplicaRole::SimplexSafe);
    EXPECT_EQ(t0.findGroup(4U)->replicas[1].role, ReplicaRole::Quarantined);

    RedundancyGroupTable<2U> t2 {};
    ASSERT_TRUE(t2.configureGroup(makeNetSpec(2U, 2U, 2U, true), 4U));
    for (uint32_t r = 0U; r < 4U; ++r) {
        ASSERT_TRUE(t2.attachReplica(4U, r, 20ULL + r, 0x1000ULL * (r + 1U), 1ULL));
    }
    VotedIpcProxy p2 {};
    ASSERT_TRUE(p2.configure(4U, 2U, 2U, 2U, true));
    const VotedIpcPlan plan2 = p2.buildCallPlan(static_cast<uint64_t>(NetOp::Bind), nullptr, 0U, 0, false);
    const VoteDecision d2    = t2.evaluateActiveVoteRound(4U, split, plan2.voterSlots, plan2.voterCount, 3ULL);
    p2.applyVoteDecision(d2, plan2, qMask, pMask);
    EXPECT_EQ(qMask, static_cast<uint8_t>((1U << 0U) | (1U << 1U)));
    EXPECT_EQ(pMask, static_cast<uint8_t>(1U << 2U));
    EXPECT_EQ(p2.stateOf(2U), VotedReplicaState::SimplexSafe);
    EXPECT_EQ(p2.stateOf(3U), VotedReplicaState::HotStandby);
    EXPECT_EQ(p2.selectHealthyOwnerCandidate(), 2U);
    EXPECT_FALSE(p2.transferHardwareOwner(0U));
    EXPECT_TRUE(p2.transferHardwareOwner(2U));
    EXPECT_EQ(p2.hardwareOwnerSlot(), 2U);
    EXPECT_EQ(p2.buildCallPlan(static_cast<uint64_t>(NetOp::NicStatus), nullptr, 0U, 0, false).hardwareOwnerSlot, 2U);
    EXPECT_EQ(t2.findGroup(4U)->replicas[2].role, ReplicaRole::SimplexSafe);
    EXPECT_EQ(t2.findGroup(4U)->replicas[3].role, ReplicaRole::HotStandby);
    EXPECT_EQ(p2.buildCallPlan(static_cast<uint64_t>(NetOp::Bind), nullptr, 0U, 0, false).voterCount, 1U);
}

TEST(VotedIpcProxyTest, QuarantineEdacHwCloseAndRecvFromPathDigest)
{
    VotedIpcProxy proxy {};
    ASSERT_TRUE(proxy.configure(4U, 2U, 2U, 1U, true));
    EXPECT_EQ(proxy.quarantineSlotForEdac(9U), 0U);
    EXPECT_EQ(proxy.quarantineSlotForEdac(0U), static_cast<uint8_t>(1U << 0U));
    EXPECT_EQ(proxy.quarantineSlotForEdac(0U), 0U);
    EXPECT_EQ(proxy.stateOf(2U), VotedReplicaState::ActiveVoter);
    EXPECT_EQ(proxy.quarantineSlotForEdac(1U), static_cast<uint8_t>(1U << 1U));
    EXPECT_TRUE(proxy.inSimplexMode());
    EXPECT_EQ(proxy.stateOf(2U), VotedReplicaState::SimplexSafe);

    IpcMessage tcpReq {};
    tcpReq.label   = static_cast<uint64_t>(NetOp::Socket);
    tcpReq.regs[0] = 2ULL;
    tcpReq.regs[1] = 1ULL;
    tcpReq.regs[2] = 6ULL;
    tcpReq.regs[3] = 0ULL;
    proxy.trackSocketOp(static_cast<uint64_t>(NetOp::Socket), tcpReq, 3LL);
    EXPECT_EQ(proxy.socketMeta(3).type, 1);
    EXPECT_EQ(proxy.socketMeta(3).hwOwnerSockId, -1);
    proxy.setHwOwnerSocket(3, 9);
    const VotedIpcPlan closePlan = proxy.buildCallPlan(static_cast<uint64_t>(NetOp::Close), nullptr, 0U, 3, false);
    EXPECT_EQ(closePlan.hwCloseSockId, 9);

    uint8_t pathA[victorios::ipc::kIpcPathMax] {};
    uint8_t pathB[victorios::ipc::kIpcPathMax] {};
    pathA[4]              = 1U;
    pathB[4]              = 2U;
    const IpcMessage rep0 = makeReply(NetOp::RecvFrom, 0ULL);
    const VoteDigest dA   = VotedIpcProxy::makeRecvFromDigest(rep0, pathA, nullptr, 0U, 0U);
    const VoteDigest dB   = VotedIpcProxy::makeRecvFromDigest(rep0, pathB, nullptr, 0U, 1U);
    EXPECT_FALSE(dA.matchesPayload(dB));
}

TEST(VotedIpcProxyTest, ClassifiesNetBufferSlicesAndCopiesRegions)
{
    using victorios::sys::IpcBufSlice;
    IpcMessage req {};
    req.label = static_cast<uint64_t>(NetOp::Socket);
    EXPECT_TRUE(VotedIpcProxy::classifyNetReqSlice(req).empty());
    req.label = static_cast<uint64_t>(NetOp::Bind);
    EXPECT_TRUE(VotedIpcProxy::classifyNetReqSlice(req).usePath);
    EXPECT_EQ(VotedIpcProxy::classifyNetReqSlice(req).dataBytes, 0U);
    req.label                   = static_cast<uint64_t>(NetOp::SendTo);
    req.regs[1]                 = 64ULL;
    req.regs[2]                 = 0ULL;
    const IpcBufSlice sendSlice = VotedIpcProxy::classifyNetReqSlice(req);
    EXPECT_FALSE(sendSlice.usePath);
    EXPECT_EQ(sendSlice.dataBytes, 64U);
    EXPECT_TRUE(VotedIpcProxy::classifyNetReplySlice(static_cast<uint64_t>(NetOp::Bind), 0LL).usePath);
    EXPECT_TRUE(VotedIpcProxy::classifyNetReplySlice(static_cast<uint64_t>(NetOp::Bind), -1LL).empty());
    EXPECT_TRUE(VotedIpcProxy::classifyNetReplySlice(static_cast<uint64_t>(NetOp::Accept), -1LL).empty());
    EXPECT_TRUE(VotedIpcProxy::classifyNetReplySlice(static_cast<uint64_t>(NetOp::SockName), -1LL).empty());
    EXPECT_TRUE(VotedIpcProxy::classifyNetReplySlice(static_cast<uint64_t>(NetOp::PeerName), -1LL).empty());
    const IpcBufSlice recvRep = VotedIpcProxy::classifyNetReplySlice(static_cast<uint64_t>(NetOp::RecvFrom), 32LL);
    EXPECT_TRUE(recvRep.usePath);
    EXPECT_EQ(recvRep.dataBytes, 32U);
    EXPECT_EQ(VotedIpcProxy::classifyNetReplySlice(0x999ULL, 0LL).dataBytes, victorios::ipc::kIpcDataMax);

    victorios::ipc::SharedIpcBuffer src {};
    victorios::ipc::SharedIpcBuffer dst {};
    src.path[0]                              = 'P';
    src.data[0]                              = 0xAAU;
    src.data[victorios::ipc::kIpcPayloadMax] = 0x55U;
    const IpcBufSlice credSlice { true, true, 16U };
    credSlice.copyBetween(dst, src);
    EXPECT_EQ(dst.path[0], 'P');
    EXPECT_EQ(dst.data[0], 0xAAU);
    EXPECT_EQ(dst.data[victorios::ipc::kIpcPayloadMax], 0x55U);
    EXPECT_NE(credSlice.computeDigest(src), 0U);
    EXPECT_EQ(IpcBufSlice {}.computeDigest(src), 0U);
}

} // namespace
