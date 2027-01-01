#include "victorios/sys/VotedVfsProxy.hpp"

#include <gtest/gtest.h>

#include <stdint.h>

namespace {

using victorios::abi::IpcMessage;
using victorios::abi::kInvalidCapSlot;
using victorios::ipc::BlkOp;
using victorios::ipc::DriverOp;
using victorios::ipc::kIpcDataMax;
using victorios::ipc::kIpcPathMax;
using victorios::ipc::VfsOp;
using victorios::sys::kMaxRedundancyReplicas;
using victorios::sys::kVfsDeferredMountStatus;
using victorios::sys::kVfsDeferredWireReqBytes;
using victorios::sys::kVfsFbInfoBytes;
using victorios::sys::kVfsRtcDateTimeBytes;
using victorios::sys::kVfsStatFsBytes;
using victorios::sys::RedundancyVoter;
using victorios::sys::VfsFaultInjectKind;
using victorios::sys::VfsOutboundRecordSpec;
using victorios::sys::VfsOutboundReplayLog;
using victorios::sys::VfsOutboundReplayResult;
using victorios::sys::VfsOutboundTarget;
using victorios::sys::VfsReplyPayloadSpec;
using victorios::sys::VoteDecision;
using victorios::sys::VoteDigest;
using victorios::sys::VotedIpcPlan;
using victorios::sys::VotedReplicaState;
using victorios::sys::VotedVfsProxy;
using victorios::sys::VoteOutcome;

TEST(VotedVfsProxyTest, RejectsInvalidConfigsAndSupportsActiveStandbyAndTmr)
{
    VotedVfsProxy proxy {};
    EXPECT_FALSE(proxy.isActive());
    EXPECT_FALSE(proxy.configure(0U, 1U, 1U, 1U, true));
    EXPECT_FALSE(proxy.configure(3U, 1U, 1U, 0U, true));
    EXPECT_FALSE(proxy.configure(3U, 2U, 1U, 0U, true));

    ASSERT_TRUE(proxy.configure(3U, 1U, 1U, 1U, true));
    EXPECT_TRUE(proxy.isActive());
    EXPECT_EQ(proxy.replicaCount(), 2U);
    EXPECT_EQ(proxy.stateOf(0U), VotedReplicaState::ActiveVoter);
    EXPECT_EQ(proxy.stateOf(1U), VotedReplicaState::HotStandby);
    EXPECT_EQ(proxy.stateOf(99U), VotedReplicaState::Unused);

    const VotedIpcPlan standbyPlan = proxy.buildCallPlan();
    ASSERT_EQ(standbyPlan.voterCount, 1U);
    EXPECT_EQ(standbyPlan.voterSlots[0], 0U);
    ASSERT_EQ(standbyPlan.standbyCount, 1U);
    EXPECT_EQ(standbyPlan.standbySlots[0], 1U);

    EXPECT_EQ(proxy.quarantineSlotForEdac(0U), static_cast<uint8_t>(1U << 0U));
    EXPECT_EQ(proxy.quarantineSlotForEdac(0U), 0U);
    EXPECT_EQ(proxy.stateOf(0U), VotedReplicaState::Quarantined);
    EXPECT_EQ(proxy.stateOf(1U), VotedReplicaState::ActiveVoter);

    ASSERT_TRUE(proxy.configure(3U, 3U, 2U, 1U, true));
    EXPECT_EQ(proxy.replicaCount(), 4U);
    const VotedIpcPlan tmrPlan = proxy.buildCallPlan();
    ASSERT_EQ(tmrPlan.voterCount, 3U);
    ASSERT_EQ(tmrPlan.standbyCount, 1U);
    EXPECT_EQ(tmrPlan.standbySlots[0], 3U);

    proxy.reset();
    EXPECT_FALSE(proxy.isActive());
    EXPECT_EQ(proxy.replicaCount(), 0U);
    EXPECT_EQ(proxy.votedRounds(), 0ULL);
}

TEST(VotedVfsProxyTest, OutboundReplayLogRecordsMatchesAndRejectsMismatch)
{
    VfsOutboundReplayLog<2U, 1U> log {};
    IpcMessage req {};
    req.label   = static_cast<uint64_t>(DriverOp::FbGetMapCap);
    req.regs[0] = 1ULL;
    req.regs[1] = 20U;
    IpcMessage rep {};
    rep.label           = req.label;
    rep.regs[0]         = 0ULL;
    rep.transferCapSlot = 20U;
    rep.recvCapSlot     = 5U;

    VfsOutboundRecordSpec spec { VfsOutboundTarget::Driver, req, 0x11223344U, 0LL, rep, 32U };
    int16_t slot = -1;
    ASSERT_TRUE(log.recordCall(spec, slot));
    EXPECT_EQ(slot, 0);
    EXPECT_EQ(log.recordedCount(), 1U);
    EXPECT_EQ(log.usedDataSlots(), 1U);

    // Data slot pool exhaustion latches sticky overflow fail-closed.
    int16_t slot2 = -1;
    EXPECT_FALSE(log.recordCall(spec, slot2));
    EXPECT_EQ(slot2, -1);
    EXPECT_TRUE(log.overflowed());
    spec.replyDataLen = 0U;
    EXPECT_FALSE(log.recordCall(spec, slot2));
    log.beginReplay();
    VfsOutboundReplayResult ovOut {};
    EXPECT_FALSE(log.matchReplay(VfsOutboundTarget::Driver, req, 0x11223344U, ovOut));

    // After reset, record one payload-bearing call followed by a register-only call.
    log.reset();
    EXPECT_FALSE(log.overflowed());
    spec.replyDataLen = 32U;
    spec.replyRc      = 0LL;
    ASSERT_TRUE(log.recordCall(spec, slot));
    spec.replyDataLen = 0U;
    spec.replyRc      = -32LL;
    ASSERT_TRUE(log.recordCall(spec, slot2));
    EXPECT_EQ(slot2, -1);
    EXPECT_EQ(log.recordedCount(), 2U);

    // Entry capacity exhausted.
    EXPECT_FALSE(log.recordCall(spec, slot2));
    EXPECT_TRUE(log.overflowed());
    log.beginReplay();
    EXPECT_FALSE(log.matchReplay(VfsOutboundTarget::Driver, req, 0x11223344U, ovOut));

    // Re-record within exact capacity for replay verification.
    log.reset();
    spec.replyDataLen = 32U;
    spec.replyRc      = 0LL;
    ASSERT_TRUE(log.recordCall(spec, slot));
    spec.replyDataLen = 0U;
    spec.replyRc      = -32LL;
    ASSERT_TRUE(log.recordCall(spec, slot2));

    log.beginReplay();
    VfsOutboundReplayResult out {};
    out.replyRc = -1LL;
    out.clear();
    EXPECT_EQ(out.replyRc, 0LL);
    EXPECT_EQ(out.dataSlot, -1);
    victorios::sys::VfsOutboundCallRecord tmpRec {};
    tmpRec.label = 1ULL;
    tmpRec.clear();
    EXPECT_EQ(tmpRec.label, 0ULL);
    VfsReplyPayloadSpec tmpSpec { true, 8U };
    tmpSpec.clear();
    EXPECT_FALSE(tmpSpec.hashPath);
    EXPECT_EQ(tmpSpec.dataBytes, 0U);
    ASSERT_TRUE(log.matchReplay(VfsOutboundTarget::Driver, req, 0x11223344U, out));
    EXPECT_EQ(out.replyRc, 0LL);
    EXPECT_EQ(out.dataSlot, 0);
    EXPECT_EQ(out.replyDataLen, 32U);
    EXPECT_EQ(out.reply.transferCapSlot, kInvalidCapSlot);
    EXPECT_EQ(out.reply.recvCapSlot, kInvalidCapSlot);
    EXPECT_EQ(log.replayCursor(), 1U);

    // Mismatched CRC, target, label, or register must fail closed.
    EXPECT_FALSE(log.matchReplay(VfsOutboundTarget::Driver, req, 0xDEADU, out));
    EXPECT_FALSE(log.matchReplay(VfsOutboundTarget::Block, req, 0x11223344U, out));
    IpcMessage badReq = req;
    badReq.regs[0]    = 99ULL;
    EXPECT_FALSE(log.matchReplay(VfsOutboundTarget::Driver, badReq, 0x11223344U, out));
    badReq       = req;
    badReq.label = static_cast<uint64_t>(DriverOp::RtcRead);
    EXPECT_FALSE(log.matchReplay(VfsOutboundTarget::Driver, badReq, 0x11223344U, out));

    // Exact match on second record preserves negative failover return code.
    ASSERT_TRUE(log.matchReplay(VfsOutboundTarget::Driver, req, 0x11223344U, out));
    EXPECT_EQ(out.replyRc, -32LL);
    EXPECT_FALSE(log.matchReplay(VfsOutboundTarget::Driver, req, 0x11223344U, out));

    log.reset();
    EXPECT_EQ(log.recordedCount(), 0U);
    EXPECT_EQ(log.replayCursor(), 0U);
    EXPECT_EQ(log.usedDataSlots(), 0U);
}

TEST(VotedVfsProxyTest, ClassifiesReplyAndOutboundPayloadsAccurately)
{
    EXPECT_EQ(
        VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::Open), kVfsDeferredMountStatus).dataBytes,
        kVfsDeferredWireReqBytes);
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::Stat), 0LL).dataBytes,
        sizeof(victorios::ipc::StatExtMeta));
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::Lstat), -2LL).dataBytes, 0U);
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::Fstat), 0LL).dataBytes,
        sizeof(victorios::ipc::StatExtMeta));
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::Read), 123LL).dataBytes, 123U);
    EXPECT_EQ(
        VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::Read), 999999LL).dataBytes, kIpcDataMax);
    EXPECT_TRUE(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::ReadDir), 4LL).hashPath);
    EXPECT_FALSE(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::GetPath), 0LL).hashPath);
    EXPECT_EQ(
        VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::StatFs), 0LL).dataBytes, kVfsStatFsBytes);
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::RtcRead), 0LL).dataBytes,
        kVfsRtcDateTimeBytes);
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::FbGetInfo), 0LL).dataBytes,
        kVfsFbInfoBytes);
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::RasGetReport), 0LL).dataBytes,
        sizeof(victorios::ipc::PlatformRasSnapshot));
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::RasGetReport), -5LL).dataBytes, 0U);
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::AudioIo), 0LL).dataBytes,
        sizeof(victorios::ipc::PlatformAudioInfo));
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::AudioIo), -5LL).dataBytes, 0U);
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::GpuCtl), -5LL).dataBytes,
        sizeof(victorios::ipc::PlatformGpuReply));
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplyPayload(static_cast<uint64_t>(VfsOp::Close), 0LL).dataBytes, 0U);

    IpcMessage req {};
    req.label   = static_cast<uint64_t>(DriverOp::ConsoleWrite);
    req.regs[0] = 42ULL;
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReqDataBytes(VfsOutboundTarget::Driver, req), 42U);
    req.label = static_cast<uint64_t>(DriverOp::RtcWrite);
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReqDataBytes(VfsOutboundTarget::Driver, req), kVfsRtcDateTimeBytes);
    req.label   = static_cast<uint64_t>(DriverOp::AudioIo);
    req.regs[0] = 1ULL;
    req.regs[1] = 256ULL;
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReqDataBytes(VfsOutboundTarget::Driver, req), 256U);
    req.regs[0] = 0ULL;
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReqDataBytes(VfsOutboundTarget::Driver, req), 0U);
    req.label = static_cast<uint64_t>(DriverOp::GpuCtl);
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReqDataBytes(VfsOutboundTarget::Driver, req),
        sizeof(victorios::ipc::PlatformGpuRequest));
    req.label = static_cast<uint64_t>(DriverOp::RtcRead);
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReqDataBytes(VfsOutboundTarget::Driver, req), 0U);
    req.label   = static_cast<uint64_t>(BlkOp::WriteSectors);
    req.regs[1] = 3ULL;
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReqDataBytes(VfsOutboundTarget::Block, req), 1536U);
    req.regs[1] = 100ULL;
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReqDataBytes(VfsOutboundTarget::Block, req), (kIpcDataMax / 512U) * 512U);
    req.label = static_cast<uint64_t>(BlkOp::Flush);
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReqDataBytes(VfsOutboundTarget::Block, req), 0U);

    EXPECT_EQ(VotedVfsProxy::classifyOutboundReplyDataBytes(
                  VfsOutboundTarget::Driver, static_cast<uint64_t>(DriverOp::ConsoleRead), 7LL),
        7U);
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReplyDataBytes(
                  VfsOutboundTarget::Driver, static_cast<uint64_t>(DriverOp::RtcRead), 0LL),
        kVfsRtcDateTimeBytes);
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReplyDataBytes(
                  VfsOutboundTarget::Driver, static_cast<uint64_t>(DriverOp::FbGetInfo), 0LL),
        kVfsFbInfoBytes);
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReplyDataBytes(
                  VfsOutboundTarget::Driver, static_cast<uint64_t>(DriverOp::RasGetReport), 0LL),
        sizeof(victorios::ipc::PlatformRasSnapshot));
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReplyDataBytes(
                  VfsOutboundTarget::Driver, static_cast<uint64_t>(DriverOp::RasGetReport), -1LL),
        0U);
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReplyDataBytes(
                  VfsOutboundTarget::Driver, static_cast<uint64_t>(DriverOp::AudioIo), 0LL),
        sizeof(victorios::ipc::PlatformAudioInfo));
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReplyDataBytes(
                  VfsOutboundTarget::Driver, static_cast<uint64_t>(DriverOp::AudioIo), -1LL),
        0U);
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReplyDataBytes(
                  VfsOutboundTarget::Driver, static_cast<uint64_t>(DriverOp::GpuCtl), -1LL),
        sizeof(victorios::ipc::PlatformGpuReply));
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReplyDataBytes(
                  VfsOutboundTarget::Driver, static_cast<uint64_t>(DriverOp::ConsoleWrite), 5LL),
        0U);
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReplyDataBytes(
                  VfsOutboundTarget::Block, static_cast<uint64_t>(BlkOp::ReadSectors), 2LL),
        1024U);
    EXPECT_EQ(VotedVfsProxy::classifyOutboundReplyDataBytes(
                  VfsOutboundTarget::Block, static_cast<uint64_t>(BlkOp::ReadSectors), -5LL),
        0U);
}

TEST(VotedVfsProxyTest, HashesPathAndDataAndAppliesTmrAndSimplexDecisions)
{
    VotedVfsProxy proxy {};
    ASSERT_TRUE(proxy.configure(3U, 3U, 2U, 1U, true));
    EXPECT_FALSE(proxy.shouldInjectSdc(VfsFaultInjectKind::TmrSdc));
    EXPECT_FALSE(proxy.shouldInjectSdc(VfsFaultInjectKind::TmrSdc));
    EXPECT_FALSE(proxy.shouldInjectSdc(VfsFaultInjectKind::TmrSdc));
    EXPECT_FALSE(proxy.shouldInjectSdc(VfsFaultInjectKind::TmrSdc));
    EXPECT_TRUE(proxy.shouldInjectSdc(VfsFaultInjectKind::TmrSdc));
    EXPECT_FALSE(proxy.shouldInjectSdc(VfsFaultInjectKind::TmrSdc));
    EXPECT_EQ(proxy.votedRounds(), 6ULL);

    IpcMessage rep {};
    rep.label   = static_cast<uint64_t>(VfsOp::ReadDir);
    rep.regs[0] = 3LL;
    uint8_t pathA[kIpcPathMax] { 'a', 'b', 'c', 0U };
    uint8_t pathB[kIpcPathMax] { 'a', 'b', 'x', 0U };
    const uint8_t bodyA[4] { 1U, 2U, 3U, 4U };
    const uint8_t bodyB[4] { 1U, 2U, 3U, 9U };
    const VfsReplyPayloadSpec spec { true, 4U };
    const VoteDigest dA = VotedVfsProxy::makeReplyDigest(rep, pathA, bodyA, spec, 0U);
    const VoteDigest dB = VotedVfsProxy::makeReplyDigest(rep, pathB, bodyA, spec, 1U);
    const VoteDigest dC = VotedVfsProxy::makeReplyDigest(rep, pathA, bodyB, spec, 2U);
    EXPECT_FALSE(dA.matchesPayload(dB));
    EXPECT_FALSE(dA.matchesPayload(dC));

    const VotedIpcPlan plan = proxy.buildCallPlan();
    VoteDigest votes[kMaxRedundancyReplicas] {};
    votes[0]               = dA;
    votes[1]               = dB;
    votes[2]               = VotedVfsProxy::makeReplyDigest(rep, pathA, bodyA, spec, 2U);
    const VoteDecision dec = RedundancyVoter::evaluate(votes, plan.voterCount, 2U, true);
    uint8_t qMask          = 0U;
    uint8_t pMask          = 0U;
    proxy.applyVoteDecision(dec, plan, qMask, pMask);
    EXPECT_EQ(dec.outcome, VoteOutcome::Committed);
    EXPECT_EQ(qMask, static_cast<uint8_t>(1U << 1U));
    EXPECT_EQ(pMask, static_cast<uint8_t>(1U << 3U));
    EXPECT_EQ(proxy.stateOf(1U), VotedReplicaState::Quarantined);
    EXPECT_EQ(proxy.stateOf(3U), VotedReplicaState::ActiveVoter);

    // Exhaust active voters to exercise SimplexFallback with S=0 and S=2.
    ASSERT_TRUE(proxy.configure(3U, 2U, 2U, 0U, true));
    const VotedIpcPlan lsPlan = proxy.buildCallPlan();
    VoteDigest split[kMaxRedundancyReplicas] {};
    split[0]              = dA;
    split[1]              = dB;
    const VoteDecision sf = RedundancyVoter::evaluate(split, lsPlan.voterCount, 2U, true);
    proxy.applyVoteDecision(sf, lsPlan, qMask, pMask);
    EXPECT_TRUE(proxy.inSimplexMode());
    EXPECT_EQ(proxy.stateOf(0U), VotedReplicaState::SimplexSafe);
    EXPECT_EQ(proxy.stateOf(1U), VotedReplicaState::Quarantined);

    ASSERT_TRUE(proxy.configure(3U, 2U, 2U, 2U, true));
    const VotedIpcPlan lsTwo = proxy.buildCallPlan();
    proxy.applyVoteDecision(sf, lsTwo, qMask, pMask);
    EXPECT_EQ(proxy.stateOf(2U), VotedReplicaState::SimplexSafe);
    EXPECT_EQ(proxy.stateOf(3U), VotedReplicaState::HotStandby);

    // EDAC quarantine degrades to SimplexSafe when standbys are absent.
    ASSERT_TRUE(proxy.configure(3U, 3U, 2U, 0U, true));
    EXPECT_EQ(proxy.quarantineSlotForEdac(0U), static_cast<uint8_t>(1U << 0U));
    EXPECT_EQ(proxy.quarantineSlotForEdac(1U), static_cast<uint8_t>(1U << 1U));
    EXPECT_TRUE(proxy.inSimplexMode());
    EXPECT_EQ(proxy.stateOf(2U), VotedReplicaState::SimplexSafe);
}

TEST(VotedVfsProxyTest, ClassifiesVfsSlicesAndReusesResetLog)
{
    using victorios::sys::IpcBufSlice;
    IpcMessage req {};
    req.label                    = static_cast<uint64_t>(VfsOp::Fstat);
    const IpcBufSlice fstatSlice = VotedVfsProxy::classifyVfsReqSlice(req);
    EXPECT_FALSE(fstatSlice.usePath);
    EXPECT_TRUE(fstatSlice.copyCredsTail);
    EXPECT_EQ(fstatSlice.dataBytes, 0U);
    req.label                   = static_cast<uint64_t>(VfsOp::Stat);
    const IpcBufSlice statSlice = VotedVfsProxy::classifyVfsReqSlice(req);
    EXPECT_TRUE(statSlice.usePath);
    EXPECT_TRUE(statSlice.copyCredsTail);
    EXPECT_EQ(statSlice.dataBytes, 0U);
    req.label                    = static_cast<uint64_t>(VfsOp::Write);
    req.regs[2]                  = 128ULL;
    const IpcBufSlice writeSlice = VotedVfsProxy::classifyVfsReqSlice(req);
    EXPECT_FALSE(writeSlice.usePath);
    EXPECT_TRUE(writeSlice.copyCredsTail);
    EXPECT_EQ(writeSlice.dataBytes, 128U);
    req.label = static_cast<uint64_t>(VfsOp::Rename);
    EXPECT_EQ(VotedVfsProxy::classifyVfsReqSlice(req).dataBytes, kIpcPathMax);
    EXPECT_EQ(VotedVfsProxy::classifyVfsReplySlice(static_cast<uint64_t>(VfsOp::Stat), 0LL).dataBytes,
        sizeof(victorios::ipc::StatExtMeta));

    VfsOutboundReplayLog<8U, 4U> log {};
    int16_t slot = -1;
    VfsOutboundRecordSpec spec {};
    spec.target       = VfsOutboundTarget::Driver;
    spec.req.label    = static_cast<uint64_t>(DriverOp::RtcRead);
    spec.replyDataLen = 12U;
    ASSERT_TRUE(log.recordCall(spec, slot));
    EXPECT_EQ(slot, 0);
    log.reset();
    EXPECT_EQ(log.recordedCount(), 0U);
    EXPECT_EQ(log.usedDataSlots(), 0U);
    spec.req.label    = static_cast<uint64_t>(DriverOp::ConsolePoll);
    spec.replyDataLen = 0U;
    ASSERT_TRUE(log.recordCall(spec, slot));
    EXPECT_EQ(slot, -1);
    log.beginReplay();
    VfsOutboundReplayResult out {};
    EXPECT_TRUE(log.matchReplay(VfsOutboundTarget::Driver, spec.req, 0U, out));

    // Sticky overflow latch prevents subsequent recording and follower replay.
    VfsOutboundReplayLog<2U, 1U> smallLog {};
    spec.replyDataLen = 4U;
    ASSERT_TRUE(smallLog.recordCall(spec, slot));
    EXPECT_FALSE(smallLog.overflowed());
    ASSERT_FALSE(smallLog.recordCall(spec, slot));
    EXPECT_TRUE(smallLog.overflowed());
    spec.replyDataLen = 0U;
    EXPECT_FALSE(smallLog.recordCall(spec, slot));
    smallLog.beginReplay();
    EXPECT_FALSE(smallLog.matchReplay(VfsOutboundTarget::Driver, spec.req, 0U, out));
    smallLog.reset();
    EXPECT_FALSE(smallLog.overflowed());

    // Per-voter staged write log overlays local reads and detects payload divergence.
    victorios::sys::VfsStagedWriteLog<2U> wLog0 {};
    victorios::sys::VfsStagedWriteLog<2U> wLog1 {};
    uint8_t pool[victorios::sys::kMaxVfsStagedWritePool][victorios::sys::kVfsBlkSectorBytes] {};
    pool[0][0] = 0xABU;
    pool[0][1] = 0xCDU;
    EXPECT_TRUE(wLog0.stageWrite(victorios::sys::VfsStagedWriteSpec { 10ULL, 1U, 512U, 0x1111U, 0 }));
    EXPECT_TRUE(wLog1.stageWrite(victorios::sys::VfsStagedWriteSpec { 10ULL, 1U, 512U, 0x2222U, 0 }));
    EXPECT_NE(wLog0.summaryDigest(), wLog1.summaryDigest());
    uint8_t readBuf[1024] {};
    const victorios::sys::VfsReadOverlaySpec rSpec { 9ULL, 2U, readBuf, sizeof(readBuf) };
    wLog0.overlayReadSectors(pool, rSpec);
    EXPECT_EQ(readBuf[0], 0U);
    EXPECT_EQ(readBuf[512], 0xABU);
    EXPECT_EQ(readBuf[513], 0xCDU);
    EXPECT_TRUE(wLog0.stageWrite(victorios::sys::VfsStagedWriteSpec { 12ULL, 1U, 512U, 0x3333U, 0 }));
    EXPECT_FALSE(wLog0.stageWrite(victorios::sys::VfsStagedWriteSpec { 13ULL, 1U, 512U, 0x4444U, 0 }));
    EXPECT_TRUE(wLog0.overflowed());
    wLog0.reset();
    EXPECT_FALSE(wLog0.overflowed());
    // Multi-sector overlay spans contiguous 512-byte pool slots cleanly.
    pool[1][0] = 0x11U;
    pool[2][1] = 0x22U;
    EXPECT_TRUE(wLog0.stageWrite(victorios::sys::VfsStagedWriteSpec { 20ULL, 2U, 1024U, 0x5555U, 1 }));
    uint8_t multiRead[1024] {};
    const victorios::sys::VfsReadOverlaySpec multiSpec { 20ULL, 2U, multiRead, sizeof(multiRead) };
    wLog0.overlayReadSectors(pool, multiSpec);
    EXPECT_EQ(multiRead[0], 0x11U);
    EXPECT_EQ(multiRead[513], 0x22U);
}

} // namespace
