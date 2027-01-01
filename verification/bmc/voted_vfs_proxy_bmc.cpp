// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/sys/VotedVfsProxy.hpp"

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

/// @brief Bounded model checking entry point for VotedVfsProxy.hpp.
/// @return Zero when every assertion holds.
int main()
{
    victorios::sys::VfsOutboundReplayLog<4U, 2U> log {};
    victorios::abi::IpcMessage req {};
    req.label   = static_cast<uint64_t>(victorios::ipc::DriverOp::FbGetMapCap);
    req.regs[0] = static_cast<uint64_t>(__VERIFIER_nondet_uint() & 7U);
    victorios::abi::IpcMessage rep {};
    rep.label           = req.label;
    rep.regs[0]         = 0ULL;
    rep.transferCapSlot = 20U;
    rep.recvCapSlot     = 5U;

    victorios::sys::VfsOutboundRecordSpec recSpec {};
    recSpec.target       = victorios::sys::VfsOutboundTarget::Driver;
    recSpec.req          = req;
    recSpec.reqDataCrc   = 0x1234U;
    recSpec.replyRc      = 0LL;
    recSpec.reply        = rep;
    recSpec.replyDataLen = 32U;
    int16_t dataSlot     = -1;
    VICTORIOS_VERIFY_ASSERT(log.recordCall(recSpec, dataSlot));
    VICTORIOS_VERIFY_ASSERT(dataSlot == 0 && log.recordedCount() == 1U && log.usedDataSlots() == 1U);

    log.beginReplay();
    victorios::sys::VfsOutboundReplayResult replay {};
    replay.clear();
    victorios::sys::VfsOutboundCallRecord tmpRec {};
    tmpRec.clear();
    victorios::sys::VfsReplyPayloadSpec tmpSpec {};
    tmpSpec.clear();
    VICTORIOS_VERIFY_ASSERT(log.matchReplay(victorios::sys::VfsOutboundTarget::Driver, req, 0x1234U, replay));
    VICTORIOS_VERIFY_ASSERT(replay.dataSlot == 0 && replay.replyDataLen == 32U);
    VICTORIOS_VERIFY_ASSERT(replay.reply.transferCapSlot == victorios::abi::kInvalidCapSlot);
    VICTORIOS_VERIFY_ASSERT(log.replayCursor() == 1U);
    VICTORIOS_VERIFY_ASSERT(!log.matchReplay(victorios::sys::VfsOutboundTarget::Driver, req, 0x9999U, replay));
    log.reset();
    VICTORIOS_VERIFY_ASSERT(log.recordedCount() == 0U && log.replayCursor() == 0U && log.usedDataSlots() == 0U);

    victorios::sys::VotedVfsProxy vp {};
    VICTORIOS_VERIFY_ASSERT(!vp.configure(0U, 1U, 1U, 1U, true));
    VICTORIOS_VERIFY_ASSERT(!vp.configure(3U, 1U, 1U, 0U, true));
    VICTORIOS_VERIFY_ASSERT(vp.configure(3U, 1U, 1U, 1U, true));
    VICTORIOS_VERIFY_ASSERT(vp.quarantineSlotForEdac(0U) == (1U << 0U));
    VICTORIOS_VERIFY_ASSERT(vp.stateOf(1U) == victorios::sys::VotedReplicaState::ActiveVoter);

    VICTORIOS_VERIFY_ASSERT(vp.configure(3U, 3U, 2U, 1U, true));
    const victorios::sys::VotedIpcPlan p1 = vp.buildCallPlan();
    VICTORIOS_VERIFY_ASSERT(p1.voterCount == 3U && p1.standbyCount == 1U);
    VICTORIOS_VERIFY_ASSERT(!vp.shouldInjectSdc(victorios::sys::VfsFaultInjectKind::TmrSdc));
    VICTORIOS_VERIFY_ASSERT(vp.votedRounds() == 1ULL);

    victorios::abi::IpcMessage okMsg {};
    okMsg.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Read);
    okMsg.regs[0] = 2ULL;
    const uint8_t bufA[2] { 1U, 2U };
    const uint8_t bufB[2] { 1U, 9U };
    const victorios::sys::VfsReplyPayloadSpec pSpec
        = victorios::sys::VotedVfsProxy::classifyVfsReplyPayload(okMsg.label, 2LL);
    VICTORIOS_VERIFY_ASSERT(pSpec.dataBytes == 2U);
    const victorios::sys::VoteDigest dA
        = victorios::sys::VotedVfsProxy::makeReplyDigest(okMsg, nullptr, bufA, pSpec, 0U);
    const victorios::sys::VoteDigest dB
        = victorios::sys::VotedVfsProxy::makeReplyDigest(okMsg, nullptr, bufB, pSpec, 1U);
    VICTORIOS_VERIFY_ASSERT(!dA.matchesPayload(dB));

    victorios::sys::VoteDigest votes[victorios::sys::kMaxRedundancyReplicas] {};
    votes[0] = dA;
    votes[1] = dB;
    votes[2] = victorios::sys::VotedVfsProxy::makeReplyDigest(okMsg, nullptr, bufA, pSpec, 2U);
    const victorios::sys::VoteDecision vd = victorios::sys::RedundancyVoter::evaluate(votes, p1.voterCount, 2U, true);
    uint8_t qMask                         = 0U;
    uint8_t pMask                         = 0U;
    vp.applyVoteDecision(vd, p1, qMask, pMask);
    VICTORIOS_VERIFY_ASSERT(vd.outcome == victorios::sys::VoteOutcome::Committed);
    VICTORIOS_VERIFY_ASSERT(qMask == (1U << 1U) && pMask == (1U << 3U));

    VICTORIOS_VERIFY_ASSERT(vp.configure(3U, 2U, 2U, 0U, true));
    const victorios::sys::VotedIpcPlan pZero = vp.buildCallPlan();
    victorios::sys::VoteDigest split[victorios::sys::kMaxRedundancyReplicas] {};
    split[0]                              = dA;
    split[1]                              = dB;
    const victorios::sys::VoteDecision sf = victorios::sys::RedundancyVoter::evaluate(split, 2U, 2U, true);
    vp.applyVoteDecision(sf, pZero, qMask, pMask);
    VICTORIOS_VERIFY_ASSERT(vp.inSimplexMode() && vp.stateOf(0U) == victorios::sys::VotedReplicaState::SimplexSafe);
    VICTORIOS_VERIFY_ASSERT(vp.stateOf(1U) == victorios::sys::VotedReplicaState::Quarantined);

    const victorios::sys::IpcBufSlice vfsReqSlice = victorios::sys::VotedVfsProxy::classifyVfsReqSlice(okMsg);
    VICTORIOS_VERIFY_ASSERT(!vfsReqSlice.usePath && vfsReqSlice.copyCredsTail && (vfsReqSlice.dataBytes == 0U));
    const victorios::sys::IpcBufSlice vfsRepSlice
        = victorios::sys::VotedVfsProxy::classifyVfsReplySlice(okMsg.label, 2LL);
    VICTORIOS_VERIFY_ASSERT(!vfsRepSlice.usePath && (vfsRepSlice.dataBytes == 2U));

    victorios::sys::VfsOutboundReplayLog<2U, 1U> ovLog {};
    int16_t ovSlot = -1;
    victorios::sys::VfsOutboundRecordSpec ovSpec {};
    ovSpec.target       = victorios::sys::VfsOutboundTarget::Block;
    ovSpec.req          = okMsg;
    ovSpec.replyDataLen = 4U;
    VICTORIOS_VERIFY_ASSERT(ovLog.recordCall(ovSpec, ovSlot));
    VICTORIOS_VERIFY_ASSERT(!ovLog.recordCall(ovSpec, ovSlot) && ovLog.overflowed());
    ovLog.beginReplay();
    victorios::sys::VfsOutboundReplayResult ovRes {};
    VICTORIOS_VERIFY_ASSERT(!ovLog.matchReplay(victorios::sys::VfsOutboundTarget::Block, okMsg, 0U, ovRes));

    victorios::sys::VfsStagedWriteLog<2U> stLog {};
    const uint64_t symLba = static_cast<uint64_t>(__VERIFIER_nondet_uint());
    VICTORIOS_VERIFY_ASSERT(stLog.stageWrite(victorios::sys::VfsStagedWriteSpec { symLba, 1U, 512U, 0x1234U, 0 }));
    VICTORIOS_VERIFY_ASSERT(stLog.count() == 1U && stLog.entryAt(0U) != nullptr && stLog.entryAt(0U)->lba == symLba);
    VICTORIOS_VERIFY_ASSERT(!stLog.stageWrite(victorios::sys::VfsStagedWriteSpec { symLba, 1U, 512U, 0x1234U, -1 }));
    VICTORIOS_VERIFY_ASSERT(stLog.overflowed());
    stLog.reset();
    VICTORIOS_VERIFY_ASSERT(stLog.count() == 0U && !stLog.overflowed());
    VICTORIOS_VERIFY_ASSERT(stLog.stageWrite(victorios::sys::VfsStagedWriteSpec { 1ULL, 1U, 512U, 0x1234U, 0 }));
    VICTORIOS_VERIFY_ASSERT(stLog.stageWrite(victorios::sys::VfsStagedWriteSpec { 2ULL, 1U, 512U, 0x5678U, 1 }));
    VICTORIOS_VERIFY_ASSERT(!stLog.stageWrite(victorios::sys::VfsStagedWriteSpec { 3ULL, 1U, 512U, 0x9ABCU, 2 }));
    VICTORIOS_VERIFY_ASSERT(stLog.overflowed());

    victorios::sys::VfsStagedWriteLog<2U> dgLog1 {};
    victorios::sys::VfsStagedWriteLog<2U> dgLog2 {};
    VICTORIOS_VERIFY_ASSERT(dgLog1.stageWrite(victorios::sys::VfsStagedWriteSpec { 7ULL, 1U, 512U, 0x1234U, 0 }));
    VICTORIOS_VERIFY_ASSERT(dgLog2.stageWrite(victorios::sys::VfsStagedWriteSpec { 7ULL, 1U, 512U, 0x5678U, 0 }));
    VICTORIOS_VERIFY_ASSERT(dgLog1.summaryDigest() != dgLog2.summaryDigest());
    vp.reset();
    VICTORIOS_VERIFY_ASSERT(!vp.isActive() && vp.replicaCount() == 0U && vp.votedRounds() == 0ULL);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
