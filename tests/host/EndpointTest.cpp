#include "victorios/ipc/Endpoint.hpp"
#include "victorios/ipc/ObjectTable.hpp"

#include <gtest/gtest.h>
#include <vector>

using victorios::ipc::Capability;
using victorios::ipc::CapabilityKind;
using victorios::ipc::CapabilityRights;
using victorios::ipc::CNode;
using victorios::ipc::Endpoint;
using victorios::ipc::IpcCallOptions;
using victorios::ipc::IpcMessage;
using victorios::ipc::IpcResult;
using victorios::ipc::IpcSendOptions;
using victorios::ipc::kEndpointQueueCapacity;
using victorios::ipc::kInvalidCapSlot;
using victorios::ipc::kRightAll;
using victorios::ipc::kRightRead;
using victorios::sched::kInvalidTid;
using victorios::sched::Scheduler;
using victorios::sched::ThreadControlBlock;
using victorios::sched::ThreadState;

namespace {

ThreadControlBlock makeThread(uint64_t tid, CNode* cnode)
{
    ThreadControlBlock tcb;
    tcb.tid       = tid;
    tcb.rootCNode = cnode;
    return tcb;
}

} // namespace

TEST(EndpointTest, TransfersReceiverFirstAndSenderFirstMessagesWithBadges)
{
    Scheduler sched;
    ThreadControlBlock idle   = makeThread(1ULL, nullptr);
    ThreadControlBlock server = makeThread(2ULL, nullptr);
    ThreadControlBlock client = makeThread(3ULL, nullptr);
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&server));
    ASSERT_TRUE(sched.addThread(&client));

    Endpoint ep(7ULL);
    EXPECT_EQ(ep.id(), 7ULL);

    // Receiver arrives first: blocks on empty send queue.
    IpcMessage rxMsg {};
    ASSERT_EQ(sched.scheduleNext(), &server);
    EXPECT_EQ(ep.receive(&server, rxMsg, sched), IpcResult::Blocked);
    EXPECT_EQ(server.state, ThreadState::Blocked);
    EXPECT_EQ(ep.receiveWaiterCount(), 1U);

    // Sender arrives: delivers immediately with kernel-stamped badge and wakes server.
    ASSERT_EQ(sched.scheduleNext(), &client);
    IpcMessage txMsg {
        .label           = 0x42ULL,
        .badge           = 0xDEADULL,
        .regs            = { 10ULL, 20ULL, 30ULL, 40ULL },
        .transferCapSlot = kInvalidCapSlot,
        .recvCapSlot     = kInvalidCapSlot,
    };
    EXPECT_EQ(ep.send(&client, txMsg, IpcSendOptions { .senderBadge = 0x10ULL }, sched), IpcResult::Delivered);
    EXPECT_EQ(server.state, ThreadState::Ready);
    EXPECT_EQ(ep.receiveWaiterCount(), 0U);
    EXPECT_EQ(rxMsg.label, 0x42ULL);
    EXPECT_EQ(rxMsg.badge, 0x10ULL);
    EXPECT_EQ(rxMsg.regs[2], 30ULL);

    // Sender arrives first while still current: blocks in send queue until receiver pulls it.
    ASSERT_EQ(sched.currentThread(), &client);
    txMsg.label = 0x99ULL;
    EXPECT_EQ(ep.send(&client, txMsg, IpcSendOptions { .senderBadge = 0x55ULL }, sched), IpcResult::Blocked);
    EXPECT_EQ(client.state, ThreadState::Blocked);
    EXPECT_EQ(ep.sendWaiterCount(), 1U);

    IpcMessage rxMsg2 {};
    ASSERT_EQ(sched.scheduleNext(), &server);
    EXPECT_EQ(ep.receive(&server, rxMsg2, sched), IpcResult::Delivered);
    EXPECT_EQ(client.state, ThreadState::Ready);
    EXPECT_EQ(ep.sendWaiterCount(), 0U);
    EXPECT_EQ(rxMsg2.label, 0x99ULL);
    EXPECT_EQ(rxMsg2.badge, 0x55ULL);
}

TEST(EndpointTest, ExecutesCallAndReplyAcrossBothArrivalOrdersAndHandlesCapabilities)
{
    Scheduler sched;
    CNode serverCNode;
    CNode clientCNode;
    ASSERT_TRUE(clientCNode.insert(4U,
        Capability {
            .kind     = CapabilityKind::MemoryFrame,
            .rights   = CapabilityRights { kRightRead | victorios::ipc::kRightGrant },
            .objectId = 900ULL,
            .badge    = 0ULL,
        }));

    ThreadControlBlock idle   = makeThread(1ULL, nullptr);
    ThreadControlBlock server = makeThread(2ULL, &serverCNode);
    ThreadControlBlock client = makeThread(3ULL, &clientCNode);
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&server));
    ASSERT_TRUE(sched.addThread(&client));

    Endpoint ep(1ULL);

    // 1. Server waiting first, client calls with Grant capability transfer, server replies.
    IpcMessage serverReq {};
    ASSERT_EQ(sched.scheduleNext(), &server);
    EXPECT_EQ(ep.receive(&server, serverReq, sched), IpcResult::Blocked);

    IpcMessage clientReq {
        .label           = 0x1001ULL,
        .badge           = 0ULL,
        .regs            = { 0x1234ULL, 0ULL, 0ULL, 0ULL },
        .transferCapSlot = 4U,
        .recvCapSlot     = 5U,
    };
    IpcMessage clientRep {};

    // Attempting grant transfer without Grant right is denied without popping receiver.
    ASSERT_EQ(sched.scheduleNext(), &client);
    EXPECT_EQ(ep.call(&client, clientReq, clientRep, IpcCallOptions { .senderBadge = 0x10ULL }, sched),
        IpcResult::PermissionDenied);
    EXPECT_EQ(ep.receiveWaiterCount(), 1U);

    // Retrying with canGrant = true delivers request + delegates cap into server slot 5.
    EXPECT_EQ(
        ep.call(&client, clientReq, clientRep, IpcCallOptions { .senderBadge = 0x10ULL, .canGrant = true }, sched),
        IpcResult::Blocked);
    EXPECT_EQ(server.state, ThreadState::Ready);
    EXPECT_EQ(client.state, ThreadState::Blocked);
    EXPECT_EQ(server.replyTargetTid, client.tid);
    EXPECT_EQ(serverReq.badge, 0x10ULL);
    const Capability* delegated = serverCNode.lookup(5U);
    ASSERT_NE(delegated, nullptr);
    EXPECT_EQ(delegated->objectId, 900ULL);

    ASSERT_EQ(sched.scheduleNext(), &server);
    const IpcMessage replyPayload {
        .label           = 0x2001ULL,
        .badge           = 0ULL,
        .regs            = { 0x1235ULL, 0x10ULL, 0ULL, 0ULL },
        .transferCapSlot = kInvalidCapSlot,
        .recvCapSlot     = kInvalidCapSlot,
    };
    victorios::sched::ThreadControlBlock* wokenCaller = nullptr;
    EXPECT_EQ(ep.reply(&server, replyPayload, sched, &wokenCaller), IpcResult::Delivered);
    EXPECT_EQ(wokenCaller, &client);
    EXPECT_EQ(client.state, ThreadState::Ready);
    EXPECT_EQ(clientRep.label, 0x2001ULL);
    EXPECT_EQ(clientRep.regs[0], 0x1235ULL);
    EXPECT_EQ(server.replyTargetTid, kInvalidTid);

    // Calling reply again when no caller waits returns NoWaiter and clears output.
    EXPECT_EQ(ep.reply(&server, replyPayload, sched, &wokenCaller), IpcResult::NoWaiter);
    EXPECT_EQ(wokenCaller, nullptr);

    // 2. Client calls first, server receives and then replies.
    clientReq.transferCapSlot = kInvalidCapSlot;
    clientReq.recvCapSlot     = kInvalidCapSlot;
    ASSERT_EQ(sched.scheduleNext(), &client);
    EXPECT_EQ(
        ep.call(&client, clientReq, clientRep, IpcCallOptions { .senderBadge = 0x20ULL }, sched), IpcResult::Blocked);
    EXPECT_EQ(ep.sendWaiterCount(), 1U);

    ASSERT_EQ(sched.scheduleNext(), &server);
    IpcMessage serverReq2 {};
    EXPECT_EQ(ep.receive(&server, serverReq2, sched), IpcResult::Delivered);
    EXPECT_EQ(serverReq2.badge, 0x20ULL);
    EXPECT_EQ(client.state, ThreadState::Blocked);
    EXPECT_EQ(ep.reply(&server, replyPayload, sched), IpcResult::Delivered);
    EXPECT_EQ(client.state, ThreadState::Ready);
}

TEST(EndpointTest, RejectsInvalidArgsAndEnforcesQueueCapacity)
{
    Scheduler sched;
    ThreadControlBlock idle = makeThread(1ULL, nullptr);
    ASSERT_TRUE(sched.initialize(&idle));

    Endpoint ep(3ULL);
    IpcMessage msg {};

    EXPECT_EQ(ep.send(nullptr, msg, IpcSendOptions {}, sched), IpcResult::InvalidArg);
    EXPECT_EQ(ep.receive(nullptr, msg, sched), IpcResult::InvalidArg);
    EXPECT_EQ(ep.call(nullptr, msg, msg, IpcCallOptions {}, sched), IpcResult::InvalidArg);
    EXPECT_EQ(ep.reply(nullptr, msg, sched), IpcResult::NoWaiter);
    EXPECT_EQ(sched.findThread(kInvalidTid), nullptr);
    EXPECT_EQ(sched.findThread(999ULL), nullptr);

    // Missing source capability fails validation even when canGrant is true.
    CNode emptyCNode;
    ThreadControlBlock badSender = makeThread(50ULL, &emptyCNode);
    msg.transferCapSlot          = 2U;
    msg.recvCapSlot              = 2U;
    EXPECT_EQ(ep.send(&badSender, msg, IpcSendOptions { .canGrant = true }, sched), IpcResult::InvalidArg);
    msg.transferCapSlot = kInvalidCapSlot;

    // Fill send queue up to kEndpointQueueCapacity (128) and verify QueueFull on 129th waiter.
    EXPECT_EQ(kEndpointQueueCapacity, 128U);
    std::vector<ThreadControlBlock> senders(kEndpointQueueCapacity + 1U);
    for (size_t i = 0U; i < kEndpointQueueCapacity; ++i) {
        senders[i].tid = 100ULL + i;
        ASSERT_TRUE(sched.addThread(&senders[i]));
        ASSERT_EQ(sched.scheduleNext(), &senders[i]);
        EXPECT_EQ(ep.send(&senders[i], msg, IpcSendOptions {}, sched), IpcResult::Blocked);
    }
    EXPECT_EQ(ep.sendWaiterCount(), kEndpointQueueCapacity);
    senders[kEndpointQueueCapacity].tid = 250ULL;
    ASSERT_TRUE(sched.addThread(&senders[kEndpointQueueCapacity]));
    ASSERT_EQ(sched.scheduleNext(), &senders[kEndpointQueueCapacity]);
    EXPECT_EQ(ep.send(&senders[kEndpointQueueCapacity], msg, IpcSendOptions {}, sched), IpcResult::QueueFull);

    // Also test receive queue capacity exhaustion on a fresh Endpoint.
    Endpoint rxEp(4ULL);
    for (size_t i = 0U; i < kEndpointQueueCapacity; ++i) {
        senders[i].state = ThreadState::Ready;
        ASSERT_EQ(sched.scheduleNext(), &senders[i]);
        EXPECT_EQ(rxEp.receive(&senders[i], msg, sched), IpcResult::Blocked);
    }
    EXPECT_EQ(rxEp.receive(&idle, msg, sched), IpcResult::QueueFull);
}

TEST(EndpointTest, ReplyTransfersAttenuatedCapabilityAndProtectsExistingSlots)
{
    Scheduler sched;
    CNode serverCNode;
    CNode clientCNode;
    ASSERT_TRUE(serverCNode.insert(10U,
        Capability {
            .kind     = CapabilityKind::MemoryFrame,
            .rights   = CapabilityRights { kRightAll },
            .objectId = 4242ULL,
            .badge    = 0ULL,
        }));
    ASSERT_TRUE(serverCNode.insert(11U,
        Capability {
            .kind     = CapabilityKind::MemoryFrame,
            .rights   = CapabilityRights { victorios::ipc::kRightRead },
            .objectId = 4243ULL,
            .badge    = 0ULL,
        }));
    ASSERT_TRUE(clientCNode.insert(1U,
        Capability {
            .kind     = CapabilityKind::Endpoint,
            .rights   = CapabilityRights { victorios::ipc::kRightWrite },
            .objectId = 77ULL,
            .badge    = 0x100ULL,
        }));
    ASSERT_TRUE(clientCNode.insert(3U,
        Capability {
            .kind     = CapabilityKind::MemoryFrame,
            .rights   = CapabilityRights { victorios::ipc::kRightRead },
            .objectId = 1111ULL,
            .badge    = 0ULL,
        }));

    ThreadControlBlock idle   = makeThread(1ULL, nullptr);
    ThreadControlBlock server = makeThread(2ULL, &serverCNode);
    ThreadControlBlock client = makeThread(3ULL, &clientCNode);
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&client));
    ASSERT_TRUE(sched.addThread(&server));

    Endpoint ep(77ULL);
    IpcMessage req {};
    IpcMessage rep {};
    ASSERT_EQ(sched.scheduleNext(), &client);
    EXPECT_EQ(ep.call(&client, req, rep, IpcCallOptions { .senderBadge = 0x100ULL }, sched), IpcResult::Blocked);
    ASSERT_EQ(sched.scheduleNext(), &server);
    IpcMessage rx {};
    EXPECT_EQ(ep.receive(&server, rx, sched), IpcResult::Delivered);

    // Reject missing grant right, missing source slot, and clobbering an Endpoint slot.
    IpcMessage badReply {
        .label           = 1ULL,
        .badge           = 0ULL,
        .regs            = {},
        .transferCapSlot = 11U,
        .recvCapSlot     = 3U,
    };
    EXPECT_EQ(Endpoint::reply(&server, badReply, sched), IpcResult::PermissionDenied);
    badReply.transferCapSlot = 99U;
    EXPECT_EQ(Endpoint::reply(&server, badReply, sched), IpcResult::InvalidArg);
    badReply.transferCapSlot = 10U;
    badReply.recvCapSlot     = 1U;
    EXPECT_EQ(Endpoint::reply(&server, badReply, sched), IpcResult::InvalidArg);

    // Valid grant replaces prior non-grant MemoryFrame in slot 3 and strips kRightGrant.
    IpcMessage goodReply {
        .label           = 2ULL,
        .badge           = 0ULL,
        .regs            = {},
        .transferCapSlot = 10U,
        .recvCapSlot     = 3U,
    };
    EXPECT_EQ(Endpoint::reply(&server, goodReply, sched), IpcResult::Delivered);
    const Capability* delegated = clientCNode.lookup(3U);
    ASSERT_NE(delegated, nullptr);
    EXPECT_EQ(delegated->objectId, 4242ULL);
    EXPECT_TRUE(delegated->hasRights(victorios::ipc::kRightRead | victorios::ipc::kRightWrite));
    EXPECT_FALSE(delegated->hasRights(victorios::ipc::kRightGrant));
    EXPECT_EQ(client.state, ThreadState::Ready);
}

TEST(EndpointTest, UnlinksWaitersFromQueuesAndAllEndpointsAndRejectsExitedReply)
{
    Scheduler sched;
    ThreadControlBlock idle   = makeThread(1ULL, nullptr);
    ThreadControlBlock server = makeThread(2ULL, nullptr);
    ThreadControlBlock s1     = makeThread(10ULL, nullptr);
    ThreadControlBlock s2     = makeThread(11ULL, nullptr);
    ThreadControlBlock s3     = makeThread(12ULL, nullptr);
    ThreadControlBlock r1     = makeThread(20ULL, nullptr);
    ThreadControlBlock r2     = makeThread(21ULL, nullptr);
    ThreadControlBlock r3     = makeThread(22ULL, nullptr);
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&server));
    ASSERT_TRUE(sched.addThread(&s1));
    ASSERT_TRUE(sched.addThread(&s2));
    ASSERT_TRUE(sched.addThread(&s3));
    ASSERT_TRUE(sched.addThread(&r1));
    ASSERT_TRUE(sched.addThread(&r2));
    ASSERT_TRUE(sched.addThread(&r3));

    victorios::ipc::ObjectTable table;
    uint64_t ep1Id = 0ULL;
    uint64_t ep2Id = 0ULL;
    Endpoint* ep1  = table.createEndpoint(ep1Id);
    Endpoint* ep2  = table.createEndpoint(ep2Id);
    ASSERT_NE(ep1, nullptr);
    ASSERT_NE(ep2, nullptr);
    EXPECT_EQ(table.endpointAt(0U), ep1);
    EXPECT_EQ(table.endpointAt(1U), ep2);
    EXPECT_EQ(table.endpointAt(2U), nullptr);

    IpcMessage msg { .label = 1ULL };
    IpcMessage rep {};
    EXPECT_FALSE(ep1->unlinkThread(nullptr));
    EXPECT_EQ(table.unlinkThreadFromAllEndpoints(nullptr), 0U);

    // Block s1, s2, s3 on ep1 send queue, unlink middle (s2), head (s1), and tail (s3).
    ASSERT_EQ(sched.scheduleNext(), &server);
    ASSERT_EQ(sched.scheduleNext(), &s1);
    msg.label = 100ULL;
    EXPECT_EQ(ep1->send(&s1, msg, IpcSendOptions { .senderBadge = 0x1ULL }, sched), IpcResult::Blocked);
    ASSERT_EQ(sched.scheduleNext(), &s2);
    msg.label = 200ULL;
    EXPECT_EQ(ep1->call(&s2, msg, rep, IpcCallOptions { .senderBadge = 0x2ULL }, sched), IpcResult::Blocked);
    ASSERT_EQ(sched.scheduleNext(), &s3);
    msg.label = 300ULL;
    EXPECT_EQ(ep1->send(&s3, msg, IpcSendOptions { .senderBadge = 0x3ULL }, sched), IpcResult::Blocked);
    EXPECT_EQ(ep1->sendWaiterCount(), 3U);

    EXPECT_TRUE(ep1->unlinkThread(&s2));
    EXPECT_EQ(ep1->sendWaiterCount(), 2U);
    EXPECT_EQ(s2.pendingSend, nullptr);
    EXPECT_EQ(s2.pendingIpc, nullptr);
    EXPECT_FALSE(s2.waitingForReply);
    EXPECT_FALSE(ep1->unlinkThread(&s2));

    // Block r1, r2, r3 on ep2 receive queue, then let server drain ep1 in FIFO order (s1 then s3).
    IpcMessage rx {};
    ASSERT_EQ(sched.scheduleNext(), &r1);
    EXPECT_EQ(ep2->receive(&r1, rx, sched), IpcResult::Blocked);
    ASSERT_EQ(sched.scheduleNext(), &r2);
    EXPECT_EQ(ep2->receive(&r2, rx, sched), IpcResult::Blocked);
    ASSERT_EQ(sched.scheduleNext(), &r3);
    EXPECT_EQ(ep2->receive(&r3, rx, sched), IpcResult::Blocked);
    EXPECT_EQ(ep2->receiveWaiterCount(), 3U);

    ASSERT_EQ(sched.scheduleNext(), &server);
    EXPECT_EQ(ep1->receive(&server, rx, sched), IpcResult::Delivered);
    EXPECT_EQ(rx.badge, 0x1ULL);
    EXPECT_EQ(ep1->receive(&server, rx, sched), IpcResult::Delivered);
    EXPECT_EQ(rx.badge, 0x3ULL);
    EXPECT_EQ(ep1->sendWaiterCount(), 0U);

    r1.replyTargetTid = s1.tid;
    EXPECT_EQ(table.unlinkThreadFromAllEndpoints(&r1), 1U);
    EXPECT_EQ(r1.replyTargetTid, kInvalidTid);
    EXPECT_EQ(r1.pendingIpc, nullptr);
    EXPECT_EQ(ep2->receiveWaiterCount(), 2U);
    EXPECT_EQ(table.unlinkThreadFromAllEndpoints(&r2), 1U);
    EXPECT_EQ(ep2->receiveWaiterCount(), 1U);
    EXPECT_EQ(table.unlinkThreadFromAllEndpoints(&r3), 1U);
    EXPECT_EQ(ep2->receiveWaiterCount(), 0U);

    // Endpoint::reply must reject a caller whose state is no longer Blocked.
    server.replyTargetTid = s1.tid;
    s1.waitingForReply    = true;
    s1.pendingIpc         = &rep;
    s1.state              = ThreadState::Exited;
    EXPECT_EQ(Endpoint::reply(&server, msg, sched), IpcResult::NoWaiter);
    EXPECT_EQ(server.replyTargetTid, kInvalidTid);
}

TEST(EndpointTest, StampsAuthenticatedSenderTidAndTgidAndClearsOnReply)
{
    Scheduler sched;
    ThreadControlBlock idle   = makeThread(1ULL, nullptr);
    ThreadControlBlock server = makeThread(2ULL, nullptr);
    ThreadControlBlock worker = makeThread(33ULL, nullptr);
    worker.tgid               = 30ULL;
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&server));
    ASSERT_TRUE(sched.addThread(&worker));

    Endpoint ep(9ULL);
    IpcMessage rx {};
    ASSERT_EQ(sched.scheduleNext(), &server);
    EXPECT_EQ(ep.receive(&server, rx, sched), IpcResult::Blocked);

    ASSERT_EQ(sched.scheduleNext(), &worker);
    IpcMessage forgedReq {
        .label      = 0x77ULL,
        .badge      = 0x999ULL,
        .regs       = { 1ULL, 2ULL, 3ULL, 4ULL },
        .senderTid  = 9999ULL,
        .senderTgid = 8888ULL,
    };
    IpcMessage clientRep {};
    ThreadControlBlock* wokenReceiver = nullptr;
    EXPECT_EQ(ep.call(&worker, forgedReq, clientRep,
                  IpcCallOptions { .senderBadge = 0x105ULL, .outWokenReceiver = &wokenReceiver }, sched),
        IpcResult::Blocked);
    EXPECT_EQ(wokenReceiver, &server);
    EXPECT_EQ(rx.badge, 0x105ULL);
    EXPECT_EQ(rx.senderTid, 33ULL);
    EXPECT_EQ(rx.senderTgid, 30ULL);

    ASSERT_EQ(sched.scheduleNext(), &server);
    IpcMessage srvReply {
        .label      = 0x88ULL,
        .regs       = { 0ULL, 0ULL, 0ULL, 0ULL },
        .senderTid  = 2ULL,
        .senderTgid = 2ULL,
    };
    EXPECT_EQ(Endpoint::reply(&server, srvReply, sched), IpcResult::Delivered);
    EXPECT_EQ(clientRep.label, 0x88ULL);
    EXPECT_EQ(clientRep.senderTid, 0ULL);
    EXPECT_EQ(clientRep.senderTgid, 0ULL);
}

TEST(EndpointTest, SupportsDeferredWakeCachedReplyTargetAndStalePointerFallback)
{
    Scheduler sched;
    ThreadControlBlock idle   = makeThread(1ULL, nullptr);
    ThreadControlBlock server = makeThread(2ULL, nullptr);
    ThreadControlBlock client = makeThread(3ULL, nullptr);
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&server));
    ASSERT_TRUE(sched.addThread(&client));

    Endpoint ep(12ULL);
    IpcMessage rx {};
    ASSERT_EQ(sched.scheduleNext(), &server);
    EXPECT_EQ(ep.receive(&server, rx, sched), IpcResult::Blocked);

    // deferWake = true leaves the matched receiver Blocked for directHandoff.
    ASSERT_EQ(sched.scheduleNext(), &client);
    IpcMessage req { .label = 0x55ULL };
    IpcMessage rep {};
    ThreadControlBlock* wokenReceiver = nullptr;
    EXPECT_EQ(
        ep.call(&client, req, rep,
            IpcCallOptions { .senderBadge = 0x7ULL, .deferWake = true, .outWokenReceiver = &wokenReceiver }, sched),
        IpcResult::Blocked);
    EXPECT_EQ(wokenReceiver, &server);
    EXPECT_EQ(server.state, ThreadState::Blocked);
    EXPECT_EQ(server.replyTargetTid, client.tid);
    EXPECT_EQ(server.replyTargetPtr, &client);

    // Simulate a stale replyTargetPtr (mismatched tid): reply falls back to scheduler lookup.
    server.replyTargetPtr           = &idle;
    ThreadControlBlock* wokenCaller = nullptr;
    const IpcMessage replyMsg { .label = 0xAAULL };
    EXPECT_EQ(Endpoint::reply(&server, replyMsg, sched, &wokenCaller, true), IpcResult::Delivered);
    EXPECT_EQ(wokenCaller, &client);
    EXPECT_EQ(client.state, ThreadState::Blocked);
    EXPECT_EQ(server.replyTargetPtr, nullptr);
    EXPECT_EQ(rep.label, 0xAAULL);

    // ObjectTable O(1) lookup rejects forged objectId with matching low slot byte.
    victorios::ipc::ObjectTable table;
    uint64_t epId     = 0ULL;
    Endpoint* created = table.createEndpoint(epId);
    ASSERT_NE(created, nullptr);
    EXPECT_EQ(table.findEndpoint(epId), created);
    EXPECT_EQ(table.findEndpointIndex(epId), 0U);
    EXPECT_EQ(table.findEndpoint(epId + 256ULL), nullptr);
    EXPECT_EQ(table.findEndpointIndex(epId + 256ULL), victorios::ipc::kMaxEndpoints);
}

TEST(EndpointTest, SelectsCpuLocalWaitingWorkerWithFifoFallback)
{
    Scheduler sched;
    ThreadControlBlock idle   = makeThread(1ULL, nullptr);
    ThreadControlBlock w0     = makeThread(2ULL, nullptr);
    ThreadControlBlock w1     = makeThread(3ULL, nullptr);
    ThreadControlBlock w2     = makeThread(4ULL, nullptr);
    ThreadControlBlock client = makeThread(5ULL, nullptr);
    w0.affinityCpu            = 0U;
    w1.affinityCpu            = 1U;
    w2.affinityCpu            = 2U;
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&w0));
    ASSERT_TRUE(sched.addThread(&w1));
    ASSERT_TRUE(sched.addThread(&w2));
    ASSERT_TRUE(sched.addThread(&client));

    Endpoint ep(20ULL);
    IpcMessage rx {};
    ASSERT_EQ(sched.scheduleNext(), &w0);
    EXPECT_EQ(ep.receive(&w0, rx, sched), IpcResult::Blocked);
    ASSERT_EQ(sched.scheduleNext(), &w1);
    EXPECT_EQ(ep.receive(&w1, rx, sched), IpcResult::Blocked);
    ASSERT_EQ(sched.scheduleNext(), &w2);
    EXPECT_EQ(ep.receive(&w2, rx, sched), IpcResult::Blocked);

    // Caller on CPU 1 wakes w1 ahead of FIFO head w0.
    ASSERT_EQ(sched.scheduleNext(), &client);
    IpcMessage req { .label = 0x77ULL };
    IpcMessage rep {};
    ThreadControlBlock* woken = nullptr;
    EXPECT_EQ(
        ep.call(&client, req, rep,
            IpcCallOptions { .senderBadge = 0x1ULL, .callerCpuId = 1U, .deferWake = true, .outWokenReceiver = &woken },
            sched),
        IpcResult::Blocked);
    EXPECT_EQ(woken, &w1);
    EXPECT_EQ(w1.replyTargetTid, client.tid);
    const IpcMessage replyMsg { .label = 0x88ULL };
    EXPECT_EQ(Endpoint::reply(&w1, replyMsg, sched), IpcResult::Delivered);

    // Caller on CPU 3 (no matching worker) falls back to FIFO head w0.
    ASSERT_EQ(sched.scheduleNext(), &client);
    EXPECT_EQ(ep.send(&client, req, IpcSendOptions { .senderBadge = 0x2ULL, .callerCpuId = 3U }, sched),
        IpcResult::Delivered);
    EXPECT_EQ(w0.state, ThreadState::Ready);
    EXPECT_EQ(ep.receiveWaiterCount(), 1U);
}

TEST(EndpointTest, AbortsBlockedCallersWhenAwaitedServerExits)
{
    Scheduler sched;
    ThreadControlBlock idle   = makeThread(1ULL, nullptr);
    ThreadControlBlock server = makeThread(2ULL, nullptr);
    ThreadControlBlock client = makeThread(3ULL, nullptr);
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&server));
    ASSERT_TRUE(sched.addThread(&client));

    Endpoint ep(30ULL);
    IpcMessage rx {};
    ASSERT_EQ(sched.scheduleNext(), &server);
    ASSERT_EQ(ep.receive(&server, rx, sched), IpcResult::Blocked);

    ASSERT_EQ(sched.scheduleNext(), &client);
    IpcMessage req { .label = 0x55ULL };
    IpcMessage rep {};
    ASSERT_EQ(ep.call(&client, req, rep, IpcCallOptions { .senderBadge = 0x9ULL }, sched), IpcResult::Blocked);
    EXPECT_EQ(client.awaitedServerTid, server.tid);
    EXPECT_FALSE(client.ipcPeerExited);

    sched.exitThread(&server, -1LL);
    EXPECT_EQ(client.state, ThreadState::Ready);
    EXPECT_FALSE(client.waitingForReply);
    EXPECT_TRUE(client.ipcPeerExited);
}

TEST(EndpointTest, ReportsWhetherFrontSenderRequestsCapabilityGrant)
{
    Scheduler sched;
    CNode cnode;
    ASSERT_TRUE(cnode.insert(2U,
        Capability {
            .kind     = CapabilityKind::MemoryFrame,
            .rights   = CapabilityRights { kRightRead | victorios::ipc::kRightGrant },
            .objectId = 777ULL,
            .badge    = 0ULL,
        }));
    ThreadControlBlock idle    = makeThread(1ULL, nullptr);
    ThreadControlBlock senderA = makeThread(2ULL, &cnode);
    ThreadControlBlock senderB = makeThread(3ULL, &cnode);
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&senderA));
    ASSERT_TRUE(sched.addThread(&senderB));

    Endpoint ep(40ULL);
    EXPECT_FALSE(ep.frontSenderHasCapGrant());

    IpcMessage noGrant { .label = 1ULL, .transferCapSlot = kInvalidCapSlot, .recvCapSlot = kInvalidCapSlot };
    IpcMessage withGrant { .label = 2ULL, .transferCapSlot = 2U, .recvCapSlot = 4U };
    ASSERT_EQ(sched.scheduleNext(), &senderA);
    ASSERT_EQ(ep.send(&senderA, noGrant, IpcSendOptions {}, sched), IpcResult::Blocked);
    EXPECT_FALSE(ep.frontSenderHasCapGrant());

    IpcMessage rx {};
    ASSERT_EQ(sched.scheduleNext(), &senderB);
    ASSERT_EQ(ep.receive(&senderB, rx, sched), IpcResult::Delivered);
    EXPECT_FALSE(ep.frontSenderHasCapGrant());

    ASSERT_EQ(ep.send(&senderB, withGrant, IpcSendOptions { .canGrant = true }, sched), IpcResult::Blocked);
    EXPECT_TRUE(ep.frontSenderHasCapGrant());
}

TEST(EndpointTest, PledgeCapCeilingAttenuatesAndBlocksDelegation)
{
    Scheduler sched;
    CNode senderCNode;
    CNode receiverCNode;
    ASSERT_TRUE(senderCNode.insert(2U,
        Capability {
            .kind     = CapabilityKind::MemoryFrame,
            .rights   = CapabilityRights { kRightAll },
            .objectId = 9001ULL,
            .badge    = 0ULL,
        }));
    ThreadControlBlock idle       = makeThread(1ULL, nullptr);
    ThreadControlBlock sender     = makeThread(2ULL, &senderCNode);
    ThreadControlBlock receiver   = makeThread(3ULL, &receiverCNode);
    sender.pledgeLocked           = true;
    sender.pledgeCapRightsCeiling = kRightRead;
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&receiver));
    ASSERT_TRUE(sched.addThread(&sender));

    Endpoint ep(41ULL);
    IpcMessage rx {};
    ASSERT_EQ(sched.scheduleNext(), &receiver);
    ASSERT_EQ(ep.receive(&receiver, rx, sched), IpcResult::Blocked);

    IpcMessage tx { .label = 7ULL, .transferCapSlot = 2U, .recvCapSlot = 5U };
    ASSERT_EQ(sched.scheduleNext(), &sender);
    EXPECT_EQ(ep.send(&sender, tx, IpcSendOptions { .canGrant = true }, sched), IpcResult::Delivered);
    const Capability* const got = receiverCNode.lookup(5U);
    ASSERT_NE(got, nullptr);
    EXPECT_EQ(got->rights.mask, kRightRead);

    // Zero ceiling denies any capability delegation on send and reply.
    sender.pledgeCapRightsCeiling = 0U;
    IpcMessage txZero { .label = 8ULL, .transferCapSlot = 2U, .recvCapSlot = 6U };
    ASSERT_EQ(sched.scheduleNext(), &receiver);
    ASSERT_EQ(ep.receive(&receiver, rx, sched), IpcResult::Blocked);
    ASSERT_EQ(sched.scheduleNext(), &sender);
    EXPECT_EQ(ep.send(&sender, txZero, IpcSendOptions { .canGrant = true }, sched), IpcResult::PermissionDenied);
    EXPECT_EQ(receiverCNode.lookup(6U), nullptr);

    // Non-grantable capability cannot be re-delegated on send, and kRightGrant is stripped for non-servers.
    ASSERT_TRUE(senderCNode.insert(3U,
        Capability {
            .kind     = CapabilityKind::MemoryFrame,
            .rights   = CapabilityRights { victorios::ipc::kRightRead },
            .objectId = 9002ULL,
            .badge    = 0ULL,
        }));
    sender.pledgeLocked = false;
    IpcMessage txNoGrant { .label = 9ULL, .transferCapSlot = 3U, .recvCapSlot = 7U };
    ASSERT_EQ(sched.scheduleNext(), &receiver);
    ASSERT_EQ(ep.receive(&receiver, rx, sched), IpcResult::Blocked);
    ASSERT_EQ(sched.scheduleNext(), &sender);
    EXPECT_EQ(ep.send(&sender, txNoGrant, IpcSendOptions { .canGrant = true }, sched), IpcResult::PermissionDenied);
    EXPECT_EQ(receiverCNode.lookup(7U), nullptr);

    IpcMessage txGrant { .label = 10ULL, .transferCapSlot = 2U, .recvCapSlot = 8U };
    EXPECT_EQ(ep.send(&sender, txGrant, IpcSendOptions { .canGrant = true }, sched), IpcResult::Delivered);
    const Capability* const stripped = receiverCNode.lookup(8U);
    ASSERT_NE(stripped, nullptr);
    EXPECT_FALSE(stripped->hasRights(victorios::ipc::kRightGrant));
}
