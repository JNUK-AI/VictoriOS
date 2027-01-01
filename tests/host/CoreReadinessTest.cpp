#include "victorios/fs/MountProviderOps.hpp"
#include "victorios/hal/InputEvent.hpp"
#include "victorios/hal/Ps2Mouse.hpp"
#include "victorios/ipc/Endpoint.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/mm/SharedRegion.hpp"
#include "victorios/mm/VmSyscallOps.hpp"
#include "victorios/net/ScmRightsOps.hpp"
#include "victorios/sched/Scheduler.hpp"
#include "victorios/sys/PollBatchOps.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <vector>

namespace {

struct MockPoolBackend {
    size_t freed { 0U };
    uint64_t allocateZeroedFrame() noexcept
    {
        return 0ULL;
    }
    bool freeFrame(uint64_t) noexcept
    {
        ++freed;
        return true;
    }
    void* physToVirt(uint64_t) noexcept
    {
        return nullptr;
    }
};

} // namespace

TEST(CoreReadinessTest, PollBatchCountAndWireSize)
{
    EXPECT_EQ(sizeof(victorios::sys::PollBatchWireItem), 8U);
    EXPECT_TRUE(victorios::sys::isValidPollBatchCount(0U));
    EXPECT_TRUE(victorios::sys::isValidPollBatchCount(victorios::sys::kMaxPollBatchItems));
    EXPECT_FALSE(victorios::sys::isValidPollBatchCount(victorios::sys::kMaxPollBatchItems + 1U));
    EXPECT_LE(
        victorios::sys::kMaxPollBatchItems * sizeof(victorios::sys::PollBatchWireItem), victorios::ipc::kIpcDataMax);
}

TEST(CoreReadinessTest, TranslateWirePollEvents)
{
    using namespace victorios::sys;
    const int16_t rw = static_cast<int16_t>(kPollBitIn | kPollBitOut | kPollBitRdNorm | kPollBitWrNorm);
    EXPECT_EQ(translateWirePollEvents(rw, 0x100ULL), static_cast<int16_t>(kPollBitOut | kPollBitWrNorm));
    EXPECT_EQ(translateWirePollEvents(rw, 0x101ULL), rw);
    EXPECT_EQ(translateWirePollEvents(kPollBitIn, 0x01ULL), kPollBitIn);
    EXPECT_EQ(translateWirePollEvents(kPollBitOut, 0x04ULL), kPollBitOut);
    EXPECT_EQ(translateWirePollEvents(kPollBitIn, 0x08ULL), kPollBitErr);
    EXPECT_EQ(translateWirePollEvents(kPollBitIn, 0x10ULL), kPollBitHup);
    EXPECT_EQ(translateWirePollEvents(kPollBitIn, 0x04ULL), 0);
}

TEST(CoreReadinessTest, ComputePollSleepTicks)
{
    using namespace victorios::sys;
    EXPECT_EQ(computePollSleepTicks(0, 0ULL, false), 0ULL);
    EXPECT_EQ(computePollSleepTicks(0, 5ULL, true), 0ULL);
    EXPECT_EQ(computePollSleepTicks(-1, 0ULL, false), UINT64_MAX);
    EXPECT_EQ(computePollSleepTicks(-1, 0ULL, true), kExternalPollSliceTicks);
    EXPECT_EQ(computePollSleepTicks(50, 0ULL, false), 5ULL);
    EXPECT_EQ(computePollSleepTicks(50, 2ULL, false), 3ULL);
    EXPECT_EQ(computePollSleepTicks(50, 5ULL, false), 0ULL);
    EXPECT_EQ(computePollSleepTicks(50, 1ULL, true), kExternalPollSliceTicks);
    EXPECT_EQ(computePollSleepTicks(1, 0ULL, true), 1ULL);
}

TEST(CoreReadinessTest, NewIpcOpcodesMatchModel)
{
    EXPECT_EQ(static_cast<uint64_t>(victorios::ipc::DriverOp::FbGetInfo), 0x10AULL);
    EXPECT_EQ(static_cast<uint64_t>(victorios::ipc::DriverOp::InputPoll), 0x10FULL);
    EXPECT_EQ(static_cast<uint64_t>(victorios::ipc::VfsOp::MountRegister), 0x22FULL);
    EXPECT_EQ(static_cast<uint64_t>(victorios::ipc::VfsOp::MountUnregister), 0x230ULL);
    EXPECT_EQ(static_cast<uint64_t>(victorios::ipc::PosixOp::PollBatch), 0x37DULL);
    EXPECT_EQ(static_cast<uint64_t>(victorios::ipc::PosixOp::PollEpochMap), 0x37EULL);
    EXPECT_EQ(static_cast<uint64_t>(victorios::ipc::PosixOp::Umount), 0x384ULL);
}

TEST(CoreReadinessTest, SharedRegionPoolSupports256MbAndFallback)
{
    using namespace victorios::mm;
    MockPoolBackend backend;
    SharedRegionTable<4U, 2U> table;
    EXPECT_EQ(table.maxRegionPages(), 2U);

    uint64_t idFallback = 0ULL;
    const uint64_t threeFrames[3] { 0x1000ULL, 0x2000ULL, 0x3000ULL };
    EXPECT_FALSE(table.createFromPages(threeFrames, 3U, idFallback));

    std::vector<uint64_t> pool(8U, 0ULL);
    EXPECT_FALSE(table.attachPool(nullptr, 8U, 8U));
    EXPECT_FALSE(table.attachPool(pool.data(), 1U, 2U));
    EXPECT_FALSE(table.attachPool(pool.data(), 8U, kMaxSharedRegionPages + 1U));
    ASSERT_TRUE(table.attachPool(pool.data(), pool.size(), 8U));
    EXPECT_EQ(table.maxRegionPages(), 8U);

    uint64_t idA = 0ULL;
    uint64_t idB = 0ULL;
    uint64_t idC = 0ULL;
    ASSERT_TRUE(table.createFromPages(threeFrames, 3U, idA));
    EXPECT_FALSE(table.attachPool(pool.data(), pool.size(), 8U));
    ASSERT_TRUE(table.createFromPages(threeFrames, 3U, idB));
    EXPECT_FALSE(table.createFromPages(threeFrames, 3U, idC));
    ASSERT_TRUE(table.find(idA)->usesPool);
    EXPECT_EQ(table.find(idA)->poolOffset, 0U);
    EXPECT_EQ(table.pageAt(*table.find(idA), 2U), 0x3000ULL);
    EXPECT_EQ(table.pageAt(*table.find(idA), 99U), 0ULL);
    EXPECT_EQ(table.find(idB)->poolOffset, 3U);

    uint64_t idInline = 0ULL;
    ASSERT_TRUE(table.createFromPages(threeFrames, 1U, idInline));
    EXPECT_EQ(table.pageAt(*table.find(idInline), 0U), 0x1000ULL);
    ASSERT_TRUE(table.destroy(idInline, backend));

    ASSERT_TRUE(table.destroy(idA, backend));
    ASSERT_TRUE(table.createFromPages(threeFrames, 3U, idC));
    EXPECT_EQ(table.find(idC)->poolOffset, 0U);
    table.reset(backend);
    EXPECT_EQ(backend.freed, 10U);

    std::vector<uint64_t> fullPool(kMaxSharedRegionPages, 0ULL);
    std::vector<uint64_t> fullFrames(kMaxSharedRegionPages, 0ULL);
    for (size_t i = 0U; i < kMaxSharedRegionPages; ++i)
        fullFrames[i] = (static_cast<uint64_t>(i) + 1ULL) * kPageSize4K;
    SharedRegionTable<2U, kFallbackSharedRegionPages> fullTable;
    ASSERT_TRUE(fullTable.attachPool(fullPool.data(), fullPool.size(), kMaxSharedRegionPages));
    uint64_t idFull = 0ULL;
    ASSERT_TRUE(fullTable.createFromPages(fullFrames.data(), kMaxSharedRegionPages, idFull));
    EXPECT_EQ(fullTable.find(idFull)->pageCount, kMaxSharedRegionPages);
}

TEST(CoreReadinessTest, VmCreateSharedCapDynamicLimitAndOverflow)
{
    using namespace victorios::mm;
    EXPECT_EQ(selectSharedRegionMaxPages(kMinSharedRegionPoolRamBytes - 1ULL), kFallbackSharedRegionPages);
    EXPECT_EQ(selectSharedRegionMaxPages(kMinSharedRegionPoolRamBytes), kMaxSharedRegionPages);

    victorios::ipc::CNode cnode;
    EXPECT_EQ(validateVmCreateSharedCapArgsWithLimit(&cnode, kUserMmapBase, 1ULL, 0ULL, 0ULL),
        victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateVmCreateSharedCapArgsWithLimit(
                  &cnode, kUserMmapBase, kFallbackSharedRegionPages + 1ULL, 0ULL, kFallbackSharedRegionPages),
        victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateVmCreateSharedCapArgsWithLimit(
                  &cnode, kUserMmapBase, kMaxSharedRegionPages, 0ULL, kMaxSharedRegionPages),
        0LL);
    EXPECT_EQ(validateVmCreateSharedCapArgsWithLimit(
                  &cnode, kUserMmapBase, kMaxSharedRegionPages + 1ULL, 0ULL, kMaxSharedRegionPages),
        victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateVmCreateSharedCapArgsWithLimit(&cnode, kUserMmapBase, UINT64_MAX, 0ULL, kMaxSharedRegionPages),
        victorios::abi::kErrInvalidArg);
}

TEST(CoreReadinessTest, ScmRightsValidateEncodeTruncateAndQueue)
{
    using namespace victorios::net;
    int32_t outFds[kMaxScmRightsFds] {};
    size_t outCount = 0U;
    EXPECT_EQ(validateScmCmsg(nullptr, 0U, outFds, outCount), 0LL);
    EXPECT_EQ(validateScmCmsg(nullptr, 16U, outFds, outCount), victorios::abi::kErrInvalidArg);

    const int32_t sendFds[3] { 3, 4, 5 };
    uint8_t wire[kMaxScmWireControlBytes] {};
    const size_t encLen = encodeScmCmsg(wire, sizeof(wire), sendFds, 3U);
    ASSERT_EQ(encLen, kScmCmsgDataOffset + 12U);
    ASSERT_EQ(validateScmCmsg(wire, encLen, outFds, outCount), 0LL);
    ASSERT_EQ(outCount, 3U);
    EXPECT_EQ(outFds[0], 3);
    EXPECT_EQ(outFds[2], 5);

    // Negative FD rejected with kErrBadCap; wrong type/alignment rejected with kErrInvalidArg.
    const int32_t negFd[1] { -1 };
    const size_t negLen = encodeScmCmsg(wire, sizeof(wire), negFd, 1U);
    EXPECT_EQ(validateScmCmsg(wire, negLen, outFds, outCount), victorios::abi::kErrBadCap);
    EXPECT_EQ(validateScmCmsg(wire, 12U, outFds, outCount), victorios::abi::kErrInvalidArg);

    ScmWireCmsgHdr badHdr { static_cast<uint32_t>(kScmCmsgDataOffset + 4U), kWireSolSocket, 99 };
    std::memcpy(wire, &badHdr, sizeof(badHdr));
    EXPECT_EQ(validateScmCmsg(wire, kScmCmsgDataOffset + 4U, outFds, outCount), victorios::abi::kErrInvalidArg);

    // Cycle guard rejects AF_UNIX sockets while allowing other descriptor kinds.
    EXPECT_FALSE(isTransferableScmEntry(victorios::sys::FdEntry { victorios::sys::FdKind::Closed, -1 }, false));
    EXPECT_FALSE(isTransferableScmEntry(victorios::sys::FdEntry { victorios::sys::FdKind::Socket, 1 }, true));
    EXPECT_TRUE(isTransferableScmEntry(victorios::sys::FdEntry { victorios::sys::FdKind::Socket, 1 }, false));
    EXPECT_TRUE(isTransferableScmEntry(victorios::sys::FdEntry { victorios::sys::FdKind::Shm, 0 }, false));

    // Truncation calculation.
    bool trunc = false;
    EXPECT_EQ(computeScmDeliverCount(3U, 15U, trunc), 0U);
    EXPECT_TRUE(trunc);
    EXPECT_EQ(computeScmDeliverCount(3U, kScmCmsgDataOffset + 8U, trunc), 2U);
    EXPECT_TRUE(trunc);
    EXPECT_EQ(computeScmDeliverCount(3U, kScmCmsgDataOffset + 12U, trunc), 3U);
    EXPECT_FALSE(trunc);

    // Queue FIFO ordering and full-capacity rejection.
    ScmRightsQueue q;
    const victorios::sys::FdEntry e1 { victorios::sys::FdKind::Shm, 1 };
    const victorios::sys::FdEntry e2 { victorios::sys::FdKind::Shm, 2 };
    ASSERT_TRUE(q.enqueue(7, &e1, 1U));
    ASSERT_TRUE(q.enqueue(7, &e2, 1U));
    EXPECT_TRUE(q.hasPendingForTarget(7));
    EXPECT_FALSE(q.hasPendingForTarget(8));
    ScmRightsBundle b {};
    ASSERT_TRUE(q.peekOldestForTarget(7, b));
    EXPECT_EQ(b.entries[0].backendId, 1);
    ASSERT_TRUE(q.popOldestForTarget(7, b));
    EXPECT_EQ(b.entries[0].backendId, 1);
    ASSERT_TRUE(q.popOldestForTarget(7, b));
    EXPECT_EQ(b.entries[0].backendId, 2);
    EXPECT_EQ(q.activeCount(), 0U);

    for (size_t i = 0U; i < kMaxScmQueueDepth; ++i)
        ASSERT_TRUE(q.enqueue(1, &e1, 1U));
    EXPECT_FALSE(q.enqueue(1, &e1, 1U));
}

namespace {

struct MockMousePortIo {
    static inline uint8_t s_status { 0xFFU };
    static inline uint8_t s_readQueue[16] {};
    static inline size_t s_readHead { 0U };
    static inline size_t s_readCount { 0U };
    static inline uint8_t s_written[32] {};
    static inline size_t s_writeCount { 0U };

    static void reset(uint8_t status, const uint8_t* replies = nullptr, size_t n = 0U) noexcept
    {
        s_status     = status;
        s_readHead   = 0U;
        s_readCount  = n < 16U ? n : 16U;
        s_writeCount = 0U;
        for (size_t i = 0U; i < s_readCount; ++i)
            s_readQueue[i] = replies[i];
    }

    static void writeByte(uint16_t, uint8_t value) noexcept
    {
        if (s_writeCount < 32U)
            s_written[s_writeCount++] = value;
    }

    static uint8_t readByte(uint16_t port) noexcept
    {
        if (port == victorios::hal::kPs2StatusPort)
            return s_status;
        if (s_readHead < s_readCount)
            return s_readQueue[s_readHead++];
        return 0U;
    }
};

} // namespace

TEST(CoreReadinessTest, InputEventQueueBoundsAndDropOldest)
{
    using namespace victorios::hal;
    static_assert(sizeof(InputEvent) == 16U);
    InputEventQueue q;
    EXPECT_TRUE(q.isEmpty());
    EXPECT_FALSE(q.isFull());
    InputEvent out {};
    EXPECT_FALSE(q.tryPop(out));

    for (size_t i = 0U; i < kInputQueueCapacity; ++i)
        q.push(InputEvent { i, static_cast<uint16_t>(InputEventType::Key), static_cast<uint16_t>(i & 0x7FU), 1 });
    EXPECT_TRUE(q.isFull());
    EXPECT_EQ(q.droppedCount(), 0ULL);

    q.push(InputEvent { 999ULL, static_cast<uint16_t>(InputEventType::Key), 0x1EU, 0 });
    EXPECT_TRUE(q.isFull());
    EXPECT_EQ(q.droppedCount(), 1ULL);
    ASSERT_TRUE(q.tryPop(out));
    EXPECT_EQ(out.timestampTicks, 1ULL);
    q.reset();
    EXPECT_TRUE(q.isEmpty());
    EXPECT_EQ(q.droppedCount(), 0ULL);
}

TEST(CoreReadinessTest, Ps2MouseDecoderFramingButtonsDeltasAndWheel)
{
    using namespace victorios::hal;
    Ps2MouseDecoder dec;
    dec.feedByte(0x00U, 1ULL);
    EXPECT_EQ(dec.resyncCount(), 1ULL);

    // Standard 3-byte packet: left+right pressed, dx=-10, raw dy=+4 -> relY=-4.
    dec.feedByte(0x1BU, 2ULL); // 0x08 sync | 0x01 L | 0x02 R | 0x10 Xneg
    dec.feedByte(0xF6U, 2ULL); // 246 - 256 = -10
    dec.feedByte(0x04U, 2ULL); // -4 inverted
    EXPECT_EQ(dec.packetCount(), 1ULL);
    EXPECT_EQ(dec.buttons(), 0x03U);
    InputEvent ev {};
    ASSERT_TRUE(dec.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kBtnLeft);
    EXPECT_EQ(ev.value, kKeyPress);
    ASSERT_TRUE(dec.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kBtnRight);
    EXPECT_EQ(ev.value, kKeyPress);
    ASSERT_TRUE(dec.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kRelX);
    EXPECT_EQ(ev.value, -10);
    ASSERT_TRUE(dec.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kRelY);
    EXPECT_EQ(ev.value, -4);
    EXPECT_FALSE(dec.tryPopEvent(ev));

    // Overflow clamp and 4-byte IntelliMouse wheel.
    dec.setHasWheel(true);
    dec.feedByte(0xC8U, 3ULL); // sync | Xovf | Yovf (buttons released)
    dec.feedByte(0x00U, 3ULL);
    dec.feedByte(0x00U, 3ULL);
    dec.feedByte(0x01U, 3ULL); // wheel +1
    ASSERT_TRUE(dec.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kBtnLeft);
    EXPECT_EQ(ev.value, kKeyRelease);
    ASSERT_TRUE(dec.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kBtnRight);
    EXPECT_EQ(ev.value, kKeyRelease);
    ASSERT_TRUE(dec.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kRelX);
    EXPECT_EQ(ev.value, 255);
    ASSERT_TRUE(dec.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kRelY);
    EXPECT_EQ(ev.value, -255);
    ASSERT_TRUE(dec.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kRelWheel);
    EXPECT_EQ(ev.value, 1);

    // Negative wheel (-8).
    dec.feedByte(0x08U, 4ULL);
    dec.feedByte(0x00U, 4ULL);
    dec.feedByte(0x00U, 4ULL);
    dec.feedByte(0x08U, 4ULL);
    EXPECT_TRUE(dec.hasWheel());
    EXPECT_TRUE(dec.hasEvents());
    ASSERT_TRUE(dec.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kRelWheel);
    EXPECT_EQ(ev.value, -8);

    // Negative overflow clamp (Xneg+Xovf, Yneg+Yovf) and staging ring wrap.
    dec.feedByte(0xF8U, 5ULL); // sync | Xneg | Yneg | Xovf | Yovf
    dec.feedByte(0x00U, 5ULL);
    dec.feedByte(0x00U, 5ULL);
    dec.feedByte(0x00U, 5ULL);
    ASSERT_TRUE(dec.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kRelX);
    EXPECT_EQ(ev.value, -255);
    ASSERT_TRUE(dec.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kRelY);
    EXPECT_EQ(ev.value, 255);
    for (uint32_t i = 0U; i < 8U; ++i) {
        dec.feedByte(0x08U, 10ULL + i);
        dec.feedByte(0x01U, 10ULL + i);
        dec.feedByte(0x01U, 10ULL + i);
        dec.feedByte(0x01U, 10ULL + i);
    }
    EXPECT_TRUE(dec.hasEvents());
    dec.reset();
    EXPECT_FALSE(dec.hasWheel());
    EXPECT_FALSE(dec.hasEvents());
}

TEST(CoreReadinessTest, Ps2MouseHardwareInitHeadlessAndWheelNegotiation)
{
    using namespace victorios::hal;
    MockMousePortIo::reset(0xFFU);
    Ps2Mouse<MockMousePortIo> mouse;
    EXPECT_FALSE(mouse.initialize());
    MockMousePortIo::reset(kPs2StatusInputFull);
    EXPECT_FALSE(mouse.initialize());
    MockMousePortIo::reset(0x00U);
    EXPECT_FALSE(mouse.initialize());

    const uint8_t replies[] { 0xFAU, 0xFAU, 0xFAU, 0xFAU, 0xFAU, 0xFAU, 0xFAU, 0xFAU, 0x03U, 0xFAU };
    const uint8_t nackReplies[] { 0xFEU };
    // Reject non-AUXB keyboard bytes when waiting for auxiliary mouse ACK.
    MockMousePortIo::reset(kPs2StatusOutputFull, replies, sizeof(replies));
    EXPECT_FALSE(mouse.initialize());
    MockMousePortIo::reset(
        static_cast<uint8_t>(kPs2StatusOutputFull | kPs2StatusAuxData), nackReplies, sizeof(nackReplies));
    EXPECT_FALSE(mouse.initialize());
    MockMousePortIo::reset(static_cast<uint8_t>(kPs2StatusOutputFull | kPs2StatusAuxData), replies, sizeof(replies));
    EXPECT_TRUE(mouse.initialize());
    EXPECT_TRUE(mouse.hasWheel());
    mouse.feedAuxByte(0x00U, 4ULL);
    EXPECT_EQ(mouse.resyncCount(), 1ULL);
    mouse.feedAuxByte(0x08U, 5ULL);
    mouse.feedAuxByte(0x02U, 5ULL);
    mouse.feedAuxByte(0x00U, 5ULL);
    mouse.feedAuxByte(0x0FU, 5ULL);
    EXPECT_EQ(mouse.packetCount(), 1ULL);
    InputEvent ev {};
    ASSERT_TRUE(mouse.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kRelX);
    EXPECT_EQ(ev.value, 2);
    ASSERT_TRUE(mouse.tryPopEvent(ev));
    EXPECT_EQ(ev.code, kRelWheel);
    EXPECT_EQ(ev.value, -1);
}

TEST(CoreReadinessTest, EndpointReplyRelaysGrantOnlyToProtectedServer)
{
    using namespace victorios::ipc;
    using namespace victorios::sched;
    Scheduler sched;
    CNode srvCNode;
    CNode relayCNode;
    CNode cliCNode;
    ASSERT_TRUE(
        srvCNode.insert(10U, Capability { CapabilityKind::MemoryFrame, CapabilityRights { kRightAll }, 999ULL, 0ULL }));

    ThreadControlBlock idle {};
    idle.tid   = 1ULL;
    idle.state = ThreadState::Ready;
    ThreadControlBlock srv {};
    srv.tid               = 2ULL;
    srv.state             = ThreadState::Ready;
    srv.isProtectedServer = true;
    srv.rootCNode         = &srvCNode;
    ThreadControlBlock relay {};
    relay.tid               = 3ULL;
    relay.state             = ThreadState::Ready;
    relay.isProtectedServer = true;
    relay.rootCNode         = &relayCNode;
    ThreadControlBlock cli {};
    cli.tid               = 4ULL;
    cli.state             = ThreadState::Ready;
    cli.isProtectedServer = false;
    cli.rootCNode         = &cliCNode;

    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&srv));
    ASSERT_TRUE(sched.addThread(&relay));
    ASSERT_TRUE(sched.addThread(&cli));

    // Hop 1: protected server -> protected server preserves kRightGrant.
    Endpoint ep1(11ULL);
    IpcMessage req {};
    IpcMessage rep {};
    ASSERT_EQ(sched.scheduleNext(), &srv);
    ASSERT_EQ(sched.scheduleNext(), &relay);
    EXPECT_EQ(ep1.call(&relay, req, rep, IpcCallOptions { .senderBadge = 1ULL }, sched), IpcResult::Blocked);
    ASSERT_EQ(sched.scheduleNext(), &cli);
    ASSERT_EQ(sched.scheduleNext(), &srv);
    IpcMessage rx {};
    EXPECT_EQ(ep1.receive(&srv, rx, sched), IpcResult::Delivered);
    IpcMessage relayReply { .label = 1ULL, .badge = 0ULL, .regs = {}, .transferCapSlot = 10U, .recvCapSlot = 20U };
    EXPECT_EQ(Endpoint::reply(&srv, relayReply, sched), IpcResult::Delivered);
    ASSERT_NE(relayCNode.lookup(20U), nullptr);
    EXPECT_TRUE(relayCNode.lookup(20U)->hasRights(kRightGrant | kRightRead | kRightWrite));

    // Hop 2: protected server -> non-server client ALWAYS strips kRightGrant.
    Endpoint ep2(12ULL);
    ASSERT_EQ(sched.scheduleNext(), &relay);
    ASSERT_EQ(sched.scheduleNext(), &cli);
    EXPECT_EQ(ep2.call(&cli, req, rep, IpcCallOptions { .senderBadge = 2ULL }, sched), IpcResult::Blocked);
    ASSERT_EQ(sched.scheduleNext(), &srv);
    ASSERT_EQ(sched.scheduleNext(), &relay);
    EXPECT_EQ(ep2.receive(&relay, rx, sched), IpcResult::Delivered);
    IpcMessage cliReply { .label = 2ULL, .badge = 0ULL, .regs = {}, .transferCapSlot = 20U, .recvCapSlot = 3U };
    EXPECT_EQ(Endpoint::reply(&relay, cliReply, sched), IpcResult::Delivered);
    ASSERT_NE(cliCNode.lookup(3U), nullptr);
    EXPECT_TRUE(cliCNode.lookup(3U)->hasRights(kRightRead | kRightWrite));
    EXPECT_FALSE(cliCNode.lookup(3U)->hasRights(kRightGrant));
}

TEST(CoreReadinessTest, ExternalMountPrefixAndProtectedPaths)
{
    using namespace victorios::fs;
    using victorios::types::StringView;
    EXPECT_EQ(sizeof(MountWireReq), 320U);
    EXPECT_EQ(sizeof(MountWireRep), 304U);
    EXPECT_EQ(sizeof(MountCompletedEnvelope), 312U);
    EXPECT_EQ(kMountTransferPages * 4096U, kMountTransferBytes);

    StringView rel {};
    EXPECT_TRUE(matchPrefix(StringView("/mnt/ai", 7U), StringView("/mnt/ai", 7U), rel));
    EXPECT_EQ(rel.size(), 1U);
    EXPECT_EQ(rel[0], '/');
    EXPECT_TRUE(matchPrefix(StringView("/mnt/ai/docs", 12U), StringView("/mnt/ai", 7U), rel));
    EXPECT_EQ(rel.size(), 5U);
    EXPECT_FALSE(matchPrefix(StringView("/mnt/ai2", 8U), StringView("/mnt/ai", 7U), rel));
    EXPECT_FALSE(matchPrefix(StringView("/mnt/a", 6U), StringView("/mnt/ai", 7U), rel));
    EXPECT_FALSE(matchPrefix(StringView("/other", 6U), StringView("/mnt/ai", 7U), rel));
    EXPECT_FALSE(matchPrefix(StringView("/other", 6U), StringView("mnt", 3U), rel));

    EXPECT_TRUE(isProtectedMountPath(StringView("/", 1U)));
    EXPECT_TRUE(isProtectedMountPath(StringView("", 0U)));
    EXPECT_TRUE(isProtectedMountPath(StringView("/dev", 4U)));
    EXPECT_TRUE(isProtectedMountPath(StringView("/dev/fb0", 8U)));
    EXPECT_TRUE(isProtectedMountPath(StringView("/proc", 5U)));
    EXPECT_TRUE(isProtectedMountPath(StringView("/proc/1", 7U)));
    EXPECT_FALSE(isProtectedMountPath(StringView("/mnt/ai", 7U)));
    EXPECT_FALSE(isProtectedMountPath(StringView("/device", 7U)));

    EXPECT_TRUE(isDotSegment(StringView(".", 1U)));
    EXPECT_TRUE(isDotSegment(StringView("..", 2U)));
    EXPECT_FALSE(isDotSegment(StringView("ai", 2U)));

    EXPECT_TRUE(isNormalizedMountPrefix(StringView("/mnt/ai", 7U)));
    EXPECT_FALSE(isNormalizedMountPrefix(StringView("/", 1U)));
    EXPECT_FALSE(isNormalizedMountPrefix(StringView("mnt/ai", 6U)));
    EXPECT_FALSE(isNormalizedMountPrefix(StringView("/mnt/ai/", 8U)));
    EXPECT_FALSE(isNormalizedMountPrefix(StringView("/mnt//ai", 8U)));
    EXPECT_FALSE(isNormalizedMountPrefix(StringView("/mnt/./ai", 9U)));
    EXPECT_FALSE(isNormalizedMountPrefix(StringView("/mnt/../ai", 10U)));
}

TEST(CoreReadinessTest, ExternalMountTableLifecycleAndRecursion)
{
    using namespace victorios::fs;
    using victorios::types::StringView;
    ExternalMountTable table;
    EXPECT_FALSE(table.hasActiveMounts());
    EXPECT_EQ(table.activeCount(), 0U);
    EXPECT_EQ(table.findById(0U), nullptr);
    EXPECT_EQ(table.findById(kMaxExternalMounts), nullptr);

    EXPECT_EQ(table.registerMount(0U, StringView("/mnt/ai", 7U), 0, 0U), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(table.registerMount(0U, StringView("/dev/x", 6U), 10, 0U), victorios::abi::kErrBusy);
    EXPECT_EQ(table.registerMount(0U, StringView("/mnt/ai/", 8U), 10, 0U), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(table.registerMount(static_cast<uint32_t>(kMaxExternalMounts), StringView("/mnt/ai", 7U), 10, 0U),
        victorios::abi::kErrNoMem);

    ASSERT_EQ(table.registerMount(0U, StringView("/mnt/ai", 7U), 10, 1U), 0LL);
    ASSERT_EQ(table.registerMount(1U, StringView("/mnt/ai/sub", 11U), 20, 0U), 0LL);
    EXPECT_EQ(table.registerMount(0U, StringView("/mnt/dup", 8U), 30, 0U), victorios::abi::kErrBusy);
    EXPECT_EQ(table.registerMount(2U, StringView("/mnt/ai", 7U), 30, 0U), victorios::abi::kErrBusy);
    EXPECT_EQ(table.activeCount(), 2U);
    EXPECT_TRUE(table.hasActiveMounts());
    ASSERT_NE(table.findById(0U), nullptr);
    EXPECT_EQ(table.findById(0U)->ownerPid, 10);

    uint32_t mountId = 99U;
    StringView rel {};
    EXPECT_EQ(table.resolvePath(StringView("/tmp/x", 6U), 11, mountId, rel), 1LL);
    EXPECT_EQ(table.resolvePath(StringView("/mnt/ai/f", 9U), 10, mountId, rel), victorios::abi::kErrDeadlk);
    ASSERT_EQ(table.resolvePath(StringView("/mnt/ai/sub/f", 13U), 11, mountId, rel), 0LL);
    EXPECT_EQ(mountId, 1U);
    EXPECT_EQ(rel.size(), 2U);
    EXPECT_EQ(rel[1], 'f');
    EXPECT_EQ(table.resolvePath(StringView("/mnt/ai/sub/f", 13U), 20, mountId, rel), victorios::abi::kErrDeadlk);

    EXPECT_EQ(table.checkOwnerRecursion(0U, 10), victorios::abi::kErrDeadlk);
    EXPECT_EQ(table.checkOwnerRecursion(0U, 11), 0LL);
    EXPECT_EQ(table.checkOwnerRecursion(2U, 11), victorios::abi::kErrNotConn);
    EXPECT_EQ(table.checkOwnerRecursion(static_cast<uint32_t>(kMaxExternalMounts), 11), victorios::abi::kErrNotConn);

    uint32_t rmId = 99U;
    EXPECT_EQ(table.unregisterByPrefix(StringView("/dev", 4U), rmId), victorios::abi::kErrBusy);
    EXPECT_EQ(table.unregisterByPrefix(StringView("/mnt/missing", 12U), rmId), victorios::abi::kErrNoEnt);
    EXPECT_EQ(table.unregisterByPrefix(StringView("/mnt/ai", 7U), rmId), 0LL);
    EXPECT_EQ(rmId, 0U);
    EXPECT_EQ(table.unregisterById(0U), victorios::abi::kErrNoEnt);
    EXPECT_EQ(table.unregisterById(static_cast<uint32_t>(kMaxExternalMounts)), victorios::abi::kErrNoEnt);
    EXPECT_EQ(table.unregisterById(1U), 0LL);
    EXPECT_FALSE(table.hasActiveMounts());

    ASSERT_EQ(table.registerMount(3U, StringView("/mnt/reset", 10U), 15, 0U), 0LL);
    table.reset();
    EXPECT_EQ(table.activeCount(), 0U);
}

/// @brief Verify additional boundary guards and queue overflow rollbacks across core modules.
/// @satisfies VICTORIOS-CORE-005-02
TEST(CoreReadinessTest, Phase5BoundaryAndRollbackGuards)
{
    using namespace victorios::fs;
    using namespace victorios::hal;
    using namespace victorios::net;
    using namespace victorios::sys;

    EXPECT_FALSE(isValidPollBatchCount(kMaxPollBatchItems + 1U));
    EXPECT_EQ(computePollSleepTicks(0, 0ULL, true), 0ULL);
    EXPECT_EQ(computePollSleepTicks(50, 5ULL, false), 0ULL);
    EXPECT_EQ(computePollSleepTicks(-1, 0ULL, true), kExternalPollSliceTicks);
    EXPECT_EQ(computePollSleepTicks(-1, 0ULL, false), UINT64_MAX);

    EXPECT_EQ(alignScmLength(SIZE_MAX), SIZE_MAX);
    bool truncated = false;
    EXPECT_EQ(computeScmDeliverCount(3U, kScmCmsgDataOffset, truncated), 0U);
    EXPECT_TRUE(truncated);
    EXPECT_EQ(encodeScmCmsg(nullptr, 64U, nullptr, 1U), 0U);

    InputEventQueue queue;
    for (size_t i = 0U; i < kInputQueueCapacity + 5U; ++i)
        queue.push(InputEvent { static_cast<uint64_t>(i), static_cast<uint16_t>(InputEventType::Syn), 0U, 0 });
    EXPECT_EQ(queue.count(), kInputQueueCapacity);
    EXPECT_EQ(queue.droppedCount(), 5ULL);

    Ps2MouseDecoder mouse;
    mouse.setHasWheel(true);
    mouse.feedByte(0x00U, 1ULL);
    EXPECT_EQ(mouse.resyncCount(), 1ULL);
    mouse.feedByte(kPs2MouseSyncBit, 2ULL);
    mouse.feedByte(0x01U, 2ULL);
    mouse.feedByte(0x02U, 2ULL);
    mouse.feedByte(0x0FU, 2ULL);
    EXPECT_EQ(mouse.packetCount(), 1ULL);

    ExternalMountTable table;
    for (uint32_t i = 0U; i < static_cast<uint32_t>(kMaxExternalMounts); ++i) {
        char buf[16] { '/', 'm', 'n', 't', '/', 'p', static_cast<char>('0' + i) };
        ASSERT_EQ(table.registerMount(i, victorios::types::StringView(buf, 7U), static_cast<int32_t>(i + 1U), 0U), 0LL);
    }
    EXPECT_EQ(table.activeCount(), kMaxExternalMounts);
    EXPECT_EQ(table.registerMount(static_cast<uint32_t>(kMaxExternalMounts),
                  victorios::types::StringView("/mnt/overflow", 13U), 99, 0U),
        victorios::abi::kErrNoMem);
}
