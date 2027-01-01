// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/sys/RedundancyGroup.hpp"
#include "victorios/sys/StandbyFailover.hpp"
#include "victorios/sys/VotedIpcProxy.hpp"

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
    primarySpec.serviceId                 = 1U;
    primarySpec.voters                    = 1U;
    primarySpec.quorum                    = 1U;
    primarySpec.standbys                  = 1U;
    primarySpec.heartbeatTimeoutTicks     = 10ULL;
    primarySpec.inflightTimeoutTicks      = 5ULL;
    primarySpec.inflightTimeoutConfigured = true;
    primarySpec.autoCutoverOnEdacUe       = true;
    primarySpec.distinctCpuAffinity       = true;
    primarySpec.enabled                   = true;
    VICTORIOS_VERIFY_ASSERT(table.configureGroup(primarySpec, 4U));
    VICTORIOS_VERIFY_ASSERT(table.attachReplica(1U, 0U, 100ULL, 0x1000ULL, 1ULL));
    VICTORIOS_VERIFY_ASSERT(table.attachReplica(1U, 1U, 101ULL, 0x2000ULL, 1ULL));
    VICTORIOS_VERIFY_ASSERT(table.countOpenOutputGates(1U) == 1U);
    const uint64_t symTick = static_cast<uint64_t>(__VERIFIER_nondet_uint() & 7U) + 1ULL;
    VICTORIOS_VERIFY_ASSERT(table.recordHeartbeat(1U, 0U, symTick));
    VICTORIOS_VERIFY_ASSERT(table.reportEdacUeByPml4(0x1000ULL, 6ULL) == 1U);
    VICTORIOS_VERIFY_ASSERT(table.countOpenOutputGates(1U) == 1U);
    VICTORIOS_VERIFY_ASSERT(table.checkHeartbeats(30ULL) == 1U);
    VICTORIOS_VERIFY_ASSERT(table.replenishStandby(1U, 0U, 102ULL, 0x3000ULL, 31ULL));
    uint64_t hbWake = 0ULL;
    VICTORIOS_VERIFY_ASSERT(table.recordHeartbeatByIdentity(102ULL, 0x3000ULL, 32ULL, hbWake));
    VICTORIOS_VERIFY_ASSERT(hbWake == 5ULL);
    VICTORIOS_VERIFY_ASSERT(table.updateReplicaInflight(1U, 0U, true, 1ULL, 33ULL));
    VICTORIOS_VERIFY_ASSERT(table.reportReplicaFault(1U, 0U, victorios::sys::FaultReason::ManualRevoke, 34ULL));
    VICTORIOS_VERIFY_ASSERT(table.attachReplica(1U, 0U, 103ULL, 0x2000ULL, 34ULL));
    VICTORIOS_VERIFY_ASSERT(table.updateReplicaInflight(1U, 0U, true, 2ULL, 35ULL));
    uint64_t expiredPml4[1] {};
    VICTORIOS_VERIFY_ASSERT(table.checkHeartbeats(41ULL, expiredPml4, 1U) == 1U);
    VICTORIOS_VERIFY_ASSERT(expiredPml4[0] == 0x2000ULL);
    VICTORIOS_VERIFY_ASSERT(table.findGroup(1U)->replicas[0].lastFault == victorios::sys::FaultReason::InflightTimeout);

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
    votes[0]                             = makeDigest(0x55ULL, 0U);
    votes[1]                             = makeDigest(0x99ULL, 1U);
    votes[2]                             = makeDigest(0x55ULL, 2U);
    const victorios::sys::VoteDecision d = table.evaluateVoteRound(3U, votes, 40ULL);
    VICTORIOS_VERIFY_ASSERT(d.outcome == victorios::sys::VoteOutcome::Committed);
    VICTORIOS_VERIFY_ASSERT(d.winningDigest.regs[0] == 0x55ULL && d.dissentingMask == (1U << 1U));
    VICTORIOS_VERIFY_ASSERT(table.findGroup(3U) != nullptr && table.groupAt(0U) != nullptr);

    victorios::abi::RedundancyTelemetry tel {};
    VICTORIOS_VERIFY_ASSERT(table.copyTelemetry(1ULL, tel));
    VICTORIOS_VERIFY_ASSERT(tel.groupCount == 2ULL && tel.votedCommits == 1ULL && tel.edacUeCutovers == 1ULL);
    table.reset();
    VICTORIOS_VERIFY_ASSERT(table.telemetry(0ULL).groupCount == 0ULL);

    // Verify Active-Standby failover controller invariants symbolically.
    victorios::sys::StandbyFailoverController fc {};
    VICTORIOS_VERIFY_ASSERT(!fc.arm(0x1000ULL, 0x1000ULL));
    VICTORIOS_VERIFY_ASSERT(!fc.arm(0ULL, 0x2000ULL));
    VICTORIOS_VERIFY_ASSERT(fc.arm(0x1000ULL, 0x2000ULL));
    VICTORIOS_VERIFY_ASSERT(fc.primaryPml4() != fc.standbyPml4());
    const uint32_t symMode     = __VERIFIER_nondet_uint() & 3U;
    const bool symPrimaryOnCpu = (symMode & 1U) != 0U;
    const bool symUeMode       = (symMode & 2U) != 0U;
    const bool symStandbyOnCpu = (__VERIFIER_nondet_uint() & 1U) != 0U;
    bool reportCrash           = false;
    if (symUeMode) {
        VICTORIOS_VERIFY_ASSERT(fc.notifyEdacUe(0x1000ULL) || fc.notifyHeartbeatTimeout(0x1000ULL));
        VICTORIOS_VERIFY_ASSERT(
            fc.pollFailover(false, symPrimaryOnCpu, reportCrash) == victorios::sys::FailoverStep::RevokePrimary);
        VICTORIOS_VERIFY_ASSERT(!reportCrash);
    } else {
        VICTORIOS_VERIFY_ASSERT(
            fc.pollFailover(true, symPrimaryOnCpu, reportCrash) == victorios::sys::FailoverStep::RevokePrimary);
        VICTORIOS_VERIFY_ASSERT(reportCrash);
    }
    const victorios::sys::FailoverStep secondStep = fc.pollFailover(true, symPrimaryOnCpu, reportCrash);
    VICTORIOS_VERIFY_ASSERT(!reportCrash);
    if (symPrimaryOnCpu) {
        VICTORIOS_VERIFY_ASSERT(secondStep == victorios::sys::FailoverStep::WaitPrimaryOffCpu);
        VICTORIOS_VERIFY_ASSERT(!fc.isPromoted());
    } else {
        VICTORIOS_VERIFY_ASSERT(secondStep == victorios::sys::FailoverStep::PromoteStandby);
        VICTORIOS_VERIFY_ASSERT(fc.isPromoted());
    }
    VICTORIOS_VERIFY_ASSERT(fc.arm(0x3000ULL, 0x4000ULL));
    VICTORIOS_VERIFY_ASSERT(fc.pollShutdown(symStandbyOnCpu) == victorios::sys::FailoverStep::StopStandby);
    const victorios::sys::FailoverStep shutStep = fc.pollShutdown(symStandbyOnCpu);
    if (symStandbyOnCpu) {
        VICTORIOS_VERIFY_ASSERT(shutStep == victorios::sys::FailoverStep::WaitStandbyOffCpu);
        VICTORIOS_VERIFY_ASSERT(fc.isActive());
    } else {
        VICTORIOS_VERIFY_ASSERT(shutStep == victorios::sys::FailoverStep::ReclaimStandby);
        VICTORIOS_VERIFY_ASSERT(!fc.isActive());
    }
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::shouldPanicOnEdacUe(victorios::mm::EdacUePolicy::Panic, true));
    VICTORIOS_VERIFY_ASSERT(victorios::sys::shouldPanicOnEdacUe(victorios::mm::EdacUePolicy::Panic, false));
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::isCorruptibleEdacCodec(victorios::mm::EdacCodec::Off));
    VICTORIOS_VERIFY_ASSERT(victorios::sys::isCorruptibleEdacCodec(victorios::mm::EdacCodec::ReplicaCrc));
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::parseLiveFaultInjectMode("pf") == victorios::sys::LiveFaultInjectMode::PageFault);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::parseLiveFaultInjectMode(" page_fault\n") == victorios::sys::LiveFaultInjectMode::PageFault);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::parseLiveFaultInjectMode("") == victorios::sys::LiveFaultInjectMode::Scrub);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::parseLiveFaultInjectMode("scrub\n") == victorios::sys::LiveFaultInjectMode::Scrub);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::parseLiveFaultInjectMode("idle_stall\n") == victorios::sys::LiveFaultInjectMode::IdleStall);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::parseLiveFaultInjectMode("inflight_stall\n")
        == victorios::sys::LiveFaultInjectMode::InflightStall);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::parseLiveFaultInjectMode("double_scrub\n") == victorios::sys::LiveFaultInjectMode::DoubleScrub);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::parseLiveFaultInjectMode("vote_lockstep\n")
        == victorios::sys::LiveFaultInjectMode::VoteLockstep);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::parseLiveFaultInjectMode("vote_tmr\n") == victorios::sys::LiveFaultInjectMode::VoteTmr);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::parseLiveFaultInjectMode("net_edac_ue\n") == victorios::sys::LiveFaultInjectMode::NetEdacUe);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::parseLiveFaultInjectMode("user_sigbus\n") == victorios::sys::LiveFaultInjectMode::UserSigBus);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::parseLiveFaultInjectMode("vfs_standby_ue\n")
        == victorios::sys::LiveFaultInjectMode::VfsStandbyUe);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::parseLiveFaultInjectMode("vfs_tmr_sdc\n") == victorios::sys::LiveFaultInjectMode::VfsTmrSdc);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::parseLiveFaultInjectMode("vfs_tmr_ue\n") == victorios::sys::LiveFaultInjectMode::VfsTmrUe);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::parseLiveFaultInjectMode("blk_scrub\n") == victorios::sys::LiveFaultInjectMode::BlkScrub);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::parseLiveFaultInjectMode("blk_idle_stall\n")
        == victorios::sys::LiveFaultInjectMode::BlkIdleStall);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::parseLiveFaultInjectMode("blk_inflight_stall\n")
        == victorios::sys::LiveFaultInjectMode::BlkInflightStall);
    VICTORIOS_VERIFY_ASSERT(fc.arm(0x5000ULL, 0x6000ULL));
    VICTORIOS_VERIFY_ASSERT(fc.notifyEdacUe(0x5000ULL));
    VICTORIOS_VERIFY_ASSERT(fc.pollFailover(false, false, reportCrash) == victorios::sys::FailoverStep::RevokePrimary);
    VICTORIOS_VERIFY_ASSERT(fc.pollFailover(false, false, reportCrash) == victorios::sys::FailoverStep::PromoteStandby);
    VICTORIOS_VERIFY_ASSERT(fc.activeSlot() == 1U && fc.standbySlot() == 0U && fc.canRespawnStandby());
    VICTORIOS_VERIFY_ASSERT(!fc.completeStandbyRespawn(0x6000ULL));
    VICTORIOS_VERIFY_ASSERT(fc.completeStandbyRespawn(0x7000ULL));
    VICTORIOS_VERIFY_ASSERT(fc.respawnCount() == 1U && fc.phase() == victorios::sys::FailoverPhase::Armed);
    fc.reset();
    VICTORIOS_VERIFY_ASSERT(fc.phase() == victorios::sys::FailoverPhase::Inactive);

    // Verify VotedIpcProxy slot-mapped quarantine, payload CRC mismatch, and Simplex fallback.
    victorios::sys::VotedIpcProxy vp {};
    VICTORIOS_VERIFY_ASSERT(vp.configure(4U, 3U, 2U, 1U, true));
    const victorios::sys::VotedIpcPlan p1
        = vp.buildCallPlan(static_cast<uint64_t>(victorios::ipc::NetOp::Bind), nullptr, 0U, 0, false);
    VICTORIOS_VERIFY_ASSERT(p1.voterCount == 3U && p1.standbyCount == 1U);
    victorios::abi::IpcMessage sockReq {};
    sockReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::Socket);
    sockReq.regs[0] = 2ULL;
    sockReq.regs[1] = 3ULL;
    sockReq.regs[2] = 1ULL;
    sockReq.regs[3] = 1ULL;
    vp.trackSocketOp(static_cast<uint64_t>(victorios::ipc::NetOp::Socket), sockReq, 2LL);
    VICTORIOS_VERIFY_ASSERT(
        vp.buildCallPlan(static_cast<uint64_t>(victorios::ipc::NetOp::SendTo), nullptr, 0U, 2, false)
            .hardwarePassthrough);
    vp.setHwOwnerSocket(2, 7);
    VICTORIOS_VERIFY_ASSERT(vp.socketMeta(2).hwOwnerSockId == 7);
    victorios::abi::IpcMessage closeReq {};
    closeReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::Close);
    closeReq.regs[0] = 2ULL;
    vp.trackSocketOp(static_cast<uint64_t>(victorios::ipc::NetOp::Close), closeReq, 0LL);
    VICTORIOS_VERIFY_ASSERT(
        !vp.buildCallPlan(static_cast<uint64_t>(victorios::ipc::NetOp::SendTo), nullptr, 0U, 2, false)
            .hardwarePassthrough);
    vp.markExternalSocket(5);
    VICTORIOS_VERIFY_ASSERT(
        vp.buildCallPlan(static_cast<uint64_t>(victorios::ipc::NetOp::RecvFrom), nullptr, 0U, 5, false)
            .hardwarePassthrough);
    const uint8_t extAddr[8] { 2U, 0U, 0U, 0U, 2U, 2U, 0U, 10U };
    VICTORIOS_VERIFY_ASSERT(
        vp.buildCallPlan(static_cast<uint64_t>(victorios::ipc::NetOp::Connect), extAddr, 8U, 0, false)
            .hardwarePassthrough);
    VICTORIOS_VERIFY_ASSERT(!vp.shouldInjectSdc(victorios::sys::VotedFaultInjectKind::LockstepSdc));
    VICTORIOS_VERIFY_ASSERT(!vp.shouldInjectSdc(victorios::sys::VotedFaultInjectKind::LockstepSdc));
    VICTORIOS_VERIFY_ASSERT(vp.shouldInjectSdc(victorios::sys::VotedFaultInjectKind::LockstepSdc));
    VICTORIOS_VERIFY_ASSERT(!vp.shouldInjectSdc(victorios::sys::VotedFaultInjectKind::LockstepSdc));
    VICTORIOS_VERIFY_ASSERT(vp.votedRounds() == 4ULL);
    victorios::abi::IpcMessage okMsg {};
    okMsg.label = static_cast<uint64_t>(victorios::ipc::NetOp::Bind);
    const uint8_t bufA[2] { 1U, 2U };
    const uint8_t bufB[2] { 1U, 9U };
    const victorios::sys::VoteDigest dA = victorios::sys::VotedIpcProxy::makeReplyDigest(okMsg, bufA, 2U, 0U);
    const victorios::sys::VoteDigest dB = victorios::sys::VotedIpcProxy::makeReplyDigest(okMsg, bufB, 2U, 1U);
    VICTORIOS_VERIFY_ASSERT(!dA.matchesPayload(dB));
    uint8_t rPathA[victorios::ipc::kIpcPathMax] {};
    uint8_t rPathB[victorios::ipc::kIpcPathMax] {};
    rPathA[4] = 1U;
    rPathB[4] = 2U;
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::VotedIpcProxy::makeRecvFromDigest(okMsg, rPathA, nullptr, 0U, 0U)
            .matchesPayload(victorios::sys::VotedIpcProxy::makeRecvFromDigest(okMsg, rPathB, nullptr, 0U, 1U)));
    victorios::sys::VoteDigest vr[victorios::sys::kMaxRedundancyReplicas] {};
    vr[0]                                 = dA;
    vr[1]                                 = dB;
    vr[2]                                 = victorios::sys::VotedIpcProxy::makeReplyDigest(okMsg, bufA, 2U, 2U);
    const victorios::sys::VoteDecision vd = victorios::sys::RedundancyVoter::evaluate(vr, p1.voterCount, 2U, true);
    uint8_t qMask                         = 0U;
    uint8_t pMask                         = 0U;
    vp.applyVoteDecision(vd, p1, qMask, pMask);
    VICTORIOS_VERIFY_ASSERT(vd.outcome == victorios::sys::VoteOutcome::Committed);
    VICTORIOS_VERIFY_ASSERT(qMask == (1U << 1U) && pMask == (1U << 3U));
    const victorios::sys::VotedIpcPlan p2
        = vp.buildCallPlan(static_cast<uint64_t>(victorios::ipc::NetOp::Accept), nullptr, 0U, 0, false);
    VICTORIOS_VERIFY_ASSERT(p2.voterSlots[0] == 0U && p2.voterSlots[1] == 2U && p2.voterSlots[2] == 3U);

    victorios::sys::VotedIpcProxy vpNoSimplex {};
    VICTORIOS_VERIFY_ASSERT(vpNoSimplex.configure(4U, 2U, 2U, 0U, false));
    victorios::sys::VoteDigest ls[victorios::sys::kMaxRedundancyReplicas] {};
    ls[0] = dA;
    ls[1] = dB;
    VICTORIOS_VERIFY_ASSERT(victorios::sys::RedundancyVoter::evaluate(ls, 2U, 2U, false).outcome
        == victorios::sys::VoteOutcome::DivergedNoQuorum);
    victorios::sys::VoteDigest partialFinal[victorios::sys::kMaxRedundancyReplicas] {};
    partialFinal[0] = dA;
    partialFinal[1] = dB;
    const victorios::sys::VoteDecision termDiv
        = victorios::sys::RedundancyVoter::evaluate(partialFinal, 3U, 2U, false, true);
    VICTORIOS_VERIFY_ASSERT(
        termDiv.outcome == victorios::sys::VoteOutcome::DivergedNoQuorum && termDiv.dissentingMask == 0x7U);
    const victorios::sys::VoteDecision termSimplex
        = victorios::sys::RedundancyVoter::evaluate(partialFinal, 3U, 2U, true, true);
    VICTORIOS_VERIFY_ASSERT(
        termSimplex.outcome == victorios::sys::VoteOutcome::SimplexFallback && termSimplex.dissentingMask == 0x7U);
    victorios::sys::VoteDigest singleFinal[victorios::sys::kMaxRedundancyReplicas] {};
    singleFinal[0] = dA;
    const victorios::sys::VoteDecision singleSimplex
        = victorios::sys::RedundancyVoter::evaluate(singleFinal, 3U, 2U, true, true);
    VICTORIOS_VERIFY_ASSERT(singleSimplex.outcome == victorios::sys::VoteOutcome::SimplexFallback
        && singleSimplex.dissentingMask == ((1U << 1U) | (1U << 2U)));
    VICTORIOS_VERIFY_ASSERT(vp.configure(4U, 2U, 2U, 0U, true));
    const victorios::sys::VotedIpcPlan pZero
        = vp.buildCallPlan(static_cast<uint64_t>(victorios::ipc::NetOp::Listen), nullptr, 0U, 0, false);
    const victorios::sys::VoteDecision sf0 = victorios::sys::RedundancyVoter::evaluate(ls, 2U, 2U, true);
    vp.applyVoteDecision(sf0, pZero, qMask, pMask);
    VICTORIOS_VERIFY_ASSERT(vp.inSimplexMode() && vp.stateOf(0U) == victorios::sys::VotedReplicaState::SimplexSafe
        && vp.stateOf(1U) == victorios::sys::VotedReplicaState::Quarantined);
    VICTORIOS_VERIFY_ASSERT(vp.configure(4U, 2U, 2U, 2U, true));
    const victorios::sys::VotedIpcPlan pTwo
        = vp.buildCallPlan(static_cast<uint64_t>(victorios::ipc::NetOp::Listen), nullptr, 0U, 0, false);
    vp.applyVoteDecision(sf0, pTwo, qMask, pMask);
    VICTORIOS_VERIFY_ASSERT(vp.stateOf(2U) == victorios::sys::VotedReplicaState::SimplexSafe
        && vp.stateOf(3U) == victorios::sys::VotedReplicaState::HotStandby);
    VICTORIOS_VERIFY_ASSERT(vp.configure(4U, 2U, 2U, 1U, true));
    VICTORIOS_VERIFY_ASSERT(vp.quarantineSlotForEdac(0U) == (1U << 0U));
    VICTORIOS_VERIFY_ASSERT(vp.stateOf(2U) == victorios::sys::VotedReplicaState::ActiveVoter);
    VICTORIOS_VERIFY_ASSERT(vp.quarantineSlotForEdac(1U) == (1U << 1U) && vp.inSimplexMode());
    const victorios::sys::IpcBufSlice emptyNet = victorios::sys::VotedIpcProxy::classifyNetReqSlice(closeReq);
    VICTORIOS_VERIFY_ASSERT(emptyNet.empty());
    const victorios::sys::IpcBufSlice bindRep
        = victorios::sys::VotedIpcProxy::classifyNetReplySlice(static_cast<uint64_t>(victorios::ipc::NetOp::Bind), 0LL);
    VICTORIOS_VERIFY_ASSERT(bindRep.usePath && !bindRep.copyCredsTail && (bindRep.dataBytes == 0U));
    victorios::ipc::SharedIpcBuffer srcBuf {};
    victorios::ipc::SharedIpcBuffer dstBuf {};
    srcBuf.path[0] = 'x';
    bindRep.copyBetween(dstBuf, srcBuf);
    VICTORIOS_VERIFY_ASSERT(dstBuf.path[0] == 'x');
    VICTORIOS_VERIFY_ASSERT(bindRep.computeDigest(srcBuf) != 0U);
    VICTORIOS_VERIFY_ASSERT(emptyNet.computeDigest(srcBuf) == 0U);
    vp.reset();
    VICTORIOS_VERIFY_ASSERT(!vp.isActive() && vp.replicaCount() == 0U && vp.votedRounds() == 0ULL
        && vp.stateOf(0U) == victorios::sys::VotedReplicaState::Unused);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
