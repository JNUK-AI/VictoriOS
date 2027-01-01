#include "victorios/sys/VotedPosixProxy.hpp"

#include <gtest/gtest.h>

namespace {

using namespace victorios::sys;
using victorios::abi::IpcMessage;

TEST(VotedPosixProxyTest, ConfiguresPromotesOnLeaderQuarantineAndDigestsReplies)
{
    VotedPosixProxy proxy;
    EXPECT_FALSE(proxy.configure(0U, 1U, 1U, 1U, true));
    EXPECT_FALSE(proxy.configure(5U, 2U, 2U, 1U, true));
    EXPECT_FALSE(proxy.configure(5U, 1U, 2U, 1U, true));
    EXPECT_FALSE(proxy.configure(5U, 1U, 1U, 0U, true));

    ASSERT_TRUE(proxy.configure(5U, 1U, 1U, 1U, true));
    EXPECT_EQ(proxy.leaderSlot(), 0U);
    EXPECT_EQ(proxy.standbySlot(), 1U);
    EXPECT_EQ(proxy.activeReplicaCount(), 2U);
    EXPECT_TRUE(proxy.allowsSimplexFallback());
    EXPECT_EQ(proxy.stateOf(2U), PosixReplicaState::Unused);

    bool promoted = false;
    EXPECT_FALSE(proxy.quarantineSlot(2U, promoted));
    ASSERT_TRUE(proxy.quarantineSlot(0U, promoted));
    EXPECT_TRUE(promoted);
    EXPECT_EQ(proxy.leaderSlot(), 1U);
    EXPECT_EQ(proxy.standbySlot(), kInvalidPosixReplicaSlot);
    EXPECT_EQ(proxy.activeReplicaCount(), 1U);
    EXPECT_EQ(proxy.failovers(), 1ULL);
    EXPECT_FALSE(proxy.quarantineSlot(0U, promoted));

    ASSERT_TRUE(proxy.quarantineSlot(1U, promoted));
    EXPECT_FALSE(promoted);
    EXPECT_EQ(proxy.leaderSlot(), kInvalidPosixReplicaSlot);
    EXPECT_EQ(proxy.activeReplicaCount(), 0U);

    proxy.recordRoundCompleted();
    proxy.recordDivergence();
    EXPECT_EQ(proxy.completedRounds(), 1ULL);
    EXPECT_EQ(proxy.divergences(), 1ULL);

    IpcMessage a {};
    a.label      = 11ULL;
    a.regs[0]    = 42ULL;
    IpcMessage b = a;
    EXPECT_EQ(VotedPosixProxy::computeReplyDigest(a, 0x1234U), VotedPosixProxy::computeReplyDigest(b, 0x1234U));
    b.regs[0] = 43ULL;
    EXPECT_NE(VotedPosixProxy::computeReplyDigest(a, 0x1234U), VotedPosixProxy::computeReplyDigest(b, 0x1234U));

    proxy.reset();
    EXPECT_EQ(proxy.activeReplicaCount(), 0U);
    EXPECT_EQ(proxy.failovers(), 0ULL);
}

TEST(VotedPosixProxyTest, RecordsReplaysAndBoundsOutboundIpcCalls)
{
    PosixOutboundReplayLog<2U, 1U> log;
    IpcMessage req {};
    req.label   = 0x22ULL;
    req.regs[0] = 7ULL;
    IpcMessage rep {};
    rep.label   = 0x22ULL;
    rep.regs[0] = 99ULL;

    int16_t slot = -1;
    ASSERT_TRUE(log.recordCall(PosixOutboundRecordSpec { PosixOutboundTarget::Vfs, req, 0xAAU, 0LL, rep, true }, slot));
    EXPECT_EQ(slot, 0);
    EXPECT_TRUE(
        log.recordCall(PosixOutboundRecordSpec { PosixOutboundTarget::Net, req, 0xBBU, -5LL, rep, false }, slot));
    EXPECT_EQ(slot, -1);
    EXPECT_EQ(log.count(), 2U);
    EXPECT_FALSE(log.recordCall(PosixOutboundRecordSpec { PosixOutboundTarget::Init, req, 0U, 0LL, rep, false }, slot));
    EXPECT_TRUE(log.overflowed());

    log.reset();
    EXPECT_EQ(log.count(), 0U);
    EXPECT_FALSE(log.overflowed());
    ASSERT_TRUE(log.recordCall(PosixOutboundRecordSpec { PosixOutboundTarget::Vfs, req, 0xAAU, 0LL, rep, true }, slot));
    EXPECT_FALSE(
        log.recordCall(PosixOutboundRecordSpec { PosixOutboundTarget::Vfs, req, 0xAAU, 0LL, rep, true }, slot));
    EXPECT_TRUE(log.overflowed());

    log.reset();
    ASSERT_TRUE(log.recordCall(PosixOutboundRecordSpec { PosixOutboundTarget::Vfs, req, 0xAAU, 0LL, rep, true }, slot));
    PosixOutboundReplayResult out {};
    IpcMessage badReq = req;
    badReq.regs[0]    = 8ULL;
    EXPECT_FALSE(log.matchReplay(PosixOutboundTarget::Net, req, 0xAAU, out));
    EXPECT_FALSE(log.matchReplay(PosixOutboundTarget::Vfs, badReq, 0xAAU, out));
    EXPECT_TRUE(log.matchReplay(PosixOutboundTarget::Vfs, req, 0xAAU, out));
    EXPECT_EQ(out.replyRc, 0LL);
    EXPECT_EQ(out.reply.regs[0], 99ULL);
    EXPECT_TRUE(out.hasReplyBuf);
    EXPECT_EQ(out.dataSlot, 0);
    EXPECT_EQ(log.replayCursor(), 1U);
    EXPECT_FALSE(log.matchReplay(PosixOutboundTarget::Vfs, req, 0xAAU, out));
}

TEST(VotedPosixProxyTest, RecordsReplaysAndBoundsSyscallOutcomes)
{
    PosixSyscallReplayLog<2U, 1U> log;
    int16_t slot = -1;
    ASSERT_TRUE(log.record(PosixSyscallArgs { 10ULL, 1ULL, 2ULL, 0ULL, 0ULL }, 123LL, 80U, slot));
    EXPECT_EQ(slot, 0);
    EXPECT_FALSE(log.record(PosixSyscallArgs { 11ULL, 0ULL, 0ULL, 0ULL, 0ULL }, 0LL, 80U, slot));
    EXPECT_TRUE(log.overflowed());

    log.reset();
    EXPECT_FALSE(
        log.record(PosixSyscallArgs { 11ULL, 0ULL, 0ULL, 0ULL, 0ULL }, 0LL, kMaxPosixSyscallDataBytes + 1U, slot));
    EXPECT_TRUE(log.overflowed());

    log.reset();
    ASSERT_TRUE(log.record(PosixSyscallArgs { 10ULL, 1ULL, 2ULL, 0ULL, 0ULL }, 123LL, 16U, slot));
    ASSERT_TRUE(log.record(PosixSyscallArgs { 12ULL, 3ULL, 4ULL, 0ULL, 0ULL }, -1LL, 0U, slot));
    EXPECT_EQ(slot, -1);
    EXPECT_FALSE(log.record(PosixSyscallArgs { 13ULL, 0ULL, 0ULL, 0ULL, 0ULL }, 0LL, 0U, slot));
    EXPECT_TRUE(log.overflowed());

    log.reset();
    ASSERT_TRUE(log.record(PosixSyscallArgs { 10ULL, 1ULL, 2ULL, 77ULL, 88ULL }, 123LL, 16U, slot));
    PosixSyscallRecord rec {};
    EXPECT_FALSE(log.matchReplay(PosixSyscallArgs { 99ULL, 1ULL, 2ULL, 77ULL, 88ULL }, rec));
    EXPECT_FALSE(log.matchReplay(PosixSyscallArgs { 10ULL, 1ULL, 2ULL, 76ULL, 88ULL }, rec));
    EXPECT_FALSE(log.matchReplay(PosixSyscallArgs { 10ULL, 1ULL, 2ULL, 77ULL, 87ULL }, rec));
    EXPECT_TRUE(log.matchReplay(PosixSyscallArgs { 10ULL, 1ULL, 2ULL, 77ULL, 88ULL }, rec));
    EXPECT_EQ(rec.retVal, 123LL);
    EXPECT_EQ(rec.dataSlot, 0);
    EXPECT_EQ(rec.dataLen, 16U);
    EXPECT_EQ(log.replayCursor(), 1U);
    EXPECT_FALSE(log.matchReplay(PosixSyscallArgs { 10ULL, 1ULL, 2ULL, 77ULL, 88ULL }, rec));

    log.reset();
    ASSERT_TRUE(
        log.record(PosixSyscallArgs { 50ULL, 0x1000ULL, 1ULL, 0ULL, 0ULL }, 64LL, 64U * sizeof(uint64_t), slot));
    EXPECT_EQ(slot, 0);
    EXPECT_TRUE(log.matchReplay(PosixSyscallArgs { 50ULL, 0x1000ULL, 1ULL, 0ULL, 0ULL }, rec));
    EXPECT_EQ(rec.retVal, 64LL);
    EXPECT_EQ(rec.dataLen, 512U);
    EXPECT_FALSE(log.overflowed());
    log.reset();
    EXPECT_FALSE(log.record(PosixSyscallArgs { 50ULL, 0x1000ULL, 513ULL, 0ULL, 0ULL }, 0LL, 513U, slot));
    EXPECT_TRUE(log.overflowed());
}

TEST(VotedPosixProxyTest, ClassifiesPosixAndOutboundSlices)
{
    EXPECT_TRUE(VotedPosixProxy::isPooledClientBadge(0x100ULL));
    EXPECT_TRUE(VotedPosixProxy::isPooledClientBadge(0x17FULL));
    EXPECT_FALSE(VotedPosixProxy::isPooledClientBadge(0x180ULL));
    EXPECT_FALSE(VotedPosixProxy::isPooledClientBadge(0x01ULL));

    victorios::abi::IpcMessage req {};
    victorios::abi::IpcMessage rep {};
    req.label   = static_cast<uint64_t>(victorios::ipc::PosixOp::GetCreds);
    req.regs[1] = 1ULL;
    EXPECT_TRUE(VotedPosixProxy::classifyPosixReqSlice(req, true).empty());
    EXPECT_TRUE(VotedPosixProxy::classifyPosixReplySlice(req, rep, true).empty());
    EXPECT_FALSE(VotedPosixProxy::classifyPosixReplySlice(req, rep, false).empty());

    req.label   = static_cast<uint64_t>(victorios::ipc::PosixOp::Write);
    req.regs[2] = 64ULL;
    EXPECT_EQ(VotedPosixProxy::classifyPosixReqSlice(req, true).dataBytes, 64U);
    EXPECT_EQ(VotedPosixProxy::classifyPosixReqSlice(req, false).dataBytes, victorios::ipc::kIpcDataMax);
    EXPECT_TRUE(VotedPosixProxy::classifyPosixReplySlice(req, rep, true).empty());

    req.label               = static_cast<uint64_t>(victorios::ipc::PosixOp::Readlink);
    rep.regs[0]             = 12ULL;
    const IpcBufSlice rlRep = VotedPosixProxy::classifyPosixReplySlice(req, rep, true);
    EXPECT_FALSE(rlRep.usePath);
    EXPECT_EQ(rlRep.dataBytes, 12U);

    req.label                = static_cast<uint64_t>(victorios::ipc::NetOp::SendTo);
    req.regs[1]              = 20ULL;
    req.regs[2]              = 0ULL;
    const IpcBufSlice outNet = VotedPosixProxy::classifyOutboundReqSlice(PosixOutboundTarget::Net, req);
    EXPECT_FALSE(outNet.usePath);
    EXPECT_EQ(outNet.dataBytes, 20U);
    EXPECT_TRUE(VotedPosixProxy::classifyOutboundReplySlice(PosixOutboundTarget::Net, req.label, 20LL).empty());
    EXPECT_TRUE(VotedPosixProxy::classifyOutboundReqSlice(PosixOutboundTarget::Init, req).empty());
}

} // namespace
