#include "victorios/ipc/Endpoint.hpp"

#include <gtest/gtest.h>

using victorios::ipc::Capability;
using victorios::ipc::CapabilityKind;
using victorios::ipc::CapabilityRights;
using victorios::ipc::CNode;
using victorios::ipc::Endpoint;
using victorios::ipc::IpcMessage;
using victorios::ipc::IpcResult;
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
    tcb.tid = tid;
    tcb.rootCNode = cnode;
    return tcb;
}

} // namespace

TEST(EndpointTest, TransfersReceiverFirstAndSenderFirstMessagesWithBadges)
{
    Scheduler sched;
    ThreadControlBlock idle = makeThread(1ULL, nullptr);
    ThreadControlBlock server = makeThread(2ULL, nullptr);
    ThreadControlBlock client = makeThread(3ULL, nullptr);
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&server));
    ASSERT_TRUE(sched.addThread(&client));

    Endpoint ep(7ULL);
    EXPECT_EQ(ep.id(), 7ULL);

    // Receiver arrives first: blocks on empty send queue.
    IpcMessage rxMsg { };
    ASSERT_EQ(sched.scheduleNext(), &server);
    EXPECT_EQ(ep.receive(&server, rxMsg, sched), IpcResult::Blocked);
    EXPECT_EQ(server.state, ThreadState::Blocked);
    EXPECT_EQ(ep.receiveWaiterCount(), 1U);

    // Sender arrives: delivers immediately with kernel-stamped badge and wakes server.
    ASSERT_EQ(sched.scheduleNext(), &client);
    IpcMessage txMsg {
        .label = 0x42ULL,
        .badge = 0xDEADULL,
        .regs = { 10ULL, 20ULL, 30ULL, 40ULL },
        .transferCapSlot = kInvalidCapSlot,
        .recvCapSlot = kInvalidCapSlot,
    };
    EXPECT_EQ(ep.send(&client, txMsg, 0x10ULL, false, sched), IpcResult::Delivered);
    EXPECT_EQ(server.state, ThreadState::Ready);
    EXPECT_EQ(ep.receiveWaiterCount(), 0U);
    EXPECT_EQ(rxMsg.label, 0x42ULL);
    EXPECT_EQ(rxMsg.badge, 0x10ULL);
    EXPECT_EQ(rxMsg.regs[2], 30ULL);

    // Sender arrives first while still current: blocks in send queue until receiver pulls it.
    ASSERT_EQ(sched.currentThread(), &client);
    txMsg.label = 0x99ULL;
    EXPECT_EQ(ep.send(&client, txMsg, 0x55ULL, false, sched), IpcResult::Blocked);
    EXPECT_EQ(client.state, ThreadState::Blocked);
    EXPECT_EQ(ep.sendWaiterCount(), 1U);

    IpcMessage rxMsg2 { };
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
    ASSERT_TRUE(clientCNode.insert(4U, Capability {
                                           .kind = CapabilityKind::MemoryFrame,
                                           .rights = CapabilityRights { kRightRead },
                                           .objectId = 900ULL,
                                           .badge = 0ULL,
                                       }));

    ThreadControlBlock idle = makeThread(1ULL, nullptr);
    ThreadControlBlock server = makeThread(2ULL, &serverCNode);
    ThreadControlBlock client = makeThread(3ULL, &clientCNode);
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&server));
    ASSERT_TRUE(sched.addThread(&client));

    Endpoint ep(1ULL);

    // 1. Server waiting first, client calls with Grant capability transfer, server replies.
    IpcMessage serverReq { };
    ASSERT_EQ(sched.scheduleNext(), &server);
    EXPECT_EQ(ep.receive(&server, serverReq, sched), IpcResult::Blocked);

    IpcMessage clientReq {
        .label = 0x1001ULL,
        .badge = 0ULL,
        .regs = { 0x1234ULL, 0ULL, 0ULL, 0ULL },
        .transferCapSlot = 4U,
        .recvCapSlot = 5U,
    };
    IpcMessage clientRep { };

    // Attempting grant transfer without Grant right is denied without popping receiver.
    ASSERT_EQ(sched.scheduleNext(), &client);
    EXPECT_EQ(ep.call(&client, clientReq, clientRep, 0x10ULL, false, sched), IpcResult::PermissionDenied);
    EXPECT_EQ(ep.receiveWaiterCount(), 1U);

    // Retrying with canGrant = true delivers request + delegates cap into server slot 5.
    EXPECT_EQ(ep.call(&client, clientReq, clientRep, 0x10ULL, true, sched), IpcResult::Blocked);
    EXPECT_EQ(server.state, ThreadState::Ready);
    EXPECT_EQ(client.state, ThreadState::Blocked);
    EXPECT_EQ(server.replyTargetTid, client.tid);
    EXPECT_EQ(serverReq.badge, 0x10ULL);
    const Capability* delegated = serverCNode.lookup(5U);
    ASSERT_NE(delegated, nullptr);
    EXPECT_EQ(delegated->objectId, 900ULL);

    ASSERT_EQ(sched.scheduleNext(), &server);
    const IpcMessage replyPayload {
        .label = 0x2001ULL,
        .badge = 0ULL,
        .regs = { 0x1235ULL, 0x10ULL, 0ULL, 0ULL },
        .transferCapSlot = kInvalidCapSlot,
        .recvCapSlot = kInvalidCapSlot,
    };
    EXPECT_EQ(ep.reply(&server, replyPayload, sched), IpcResult::Delivered);
    EXPECT_EQ(client.state, ThreadState::Ready);
    EXPECT_EQ(clientRep.label, 0x2001ULL);
    EXPECT_EQ(clientRep.regs[0], 0x1235ULL);
    EXPECT_EQ(server.replyTargetTid, kInvalidTid);

    // Calling reply again when no caller waits returns NoWaiter.
    EXPECT_EQ(ep.reply(&server, replyPayload, sched), IpcResult::NoWaiter);

    // 2. Client calls first, server receives and then replies.
    clientReq.transferCapSlot = kInvalidCapSlot;
    clientReq.recvCapSlot = kInvalidCapSlot;
    ASSERT_EQ(sched.scheduleNext(), &client);
    EXPECT_EQ(ep.call(&client, clientReq, clientRep, 0x20ULL, false, sched), IpcResult::Blocked);
    EXPECT_EQ(ep.sendWaiterCount(), 1U);

    ASSERT_EQ(sched.scheduleNext(), &server);
    IpcMessage serverReq2 { };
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
    IpcMessage msg { };

    EXPECT_EQ(ep.send(nullptr, msg, 0ULL, false, sched), IpcResult::InvalidArg);
    EXPECT_EQ(ep.receive(nullptr, msg, sched), IpcResult::InvalidArg);
    EXPECT_EQ(ep.call(nullptr, msg, msg, 0ULL, false, sched), IpcResult::InvalidArg);
    EXPECT_EQ(ep.reply(nullptr, msg, sched), IpcResult::NoWaiter);
    EXPECT_EQ(sched.findThread(kInvalidTid), nullptr);
    EXPECT_EQ(sched.findThread(999ULL), nullptr);

    // Missing source capability fails validation even when canGrant is true.
    CNode emptyCNode;
    ThreadControlBlock badSender = makeThread(50ULL, &emptyCNode);
    msg.transferCapSlot = 2U;
    msg.recvCapSlot = 2U;
    EXPECT_EQ(ep.send(&badSender, msg, 0ULL, true, sched), IpcResult::InvalidArg);
    msg.transferCapSlot = kInvalidCapSlot;

    // Fill send queue up to kEndpointQueueCapacity and verify QueueFull on 17th waiter.
    ThreadControlBlock senders[kEndpointQueueCapacity + 1U];
    for (size_t i = 0U; i < kEndpointQueueCapacity; ++i) {
        senders[i].tid = 100ULL + i;
        ASSERT_TRUE(sched.addThread(&senders[i]));
        ASSERT_EQ(sched.scheduleNext(), &senders[i]);
        EXPECT_EQ(ep.send(&senders[i], msg, 0ULL, false, sched), IpcResult::Blocked);
    }
    EXPECT_EQ(ep.sendWaiterCount(), kEndpointQueueCapacity);
    senders[kEndpointQueueCapacity].tid = 200ULL;
    ASSERT_TRUE(sched.addThread(&senders[kEndpointQueueCapacity]));
    ASSERT_EQ(sched.scheduleNext(), &senders[kEndpointQueueCapacity]);
    EXPECT_EQ(ep.send(&senders[kEndpointQueueCapacity], msg, 0ULL, false, sched), IpcResult::QueueFull);

    // Also test receive queue capacity exhaustion on a fresh Endpoint.
    Endpoint rxEp(4ULL);
    for (size_t i = 0U; i < kEndpointQueueCapacity; ++i) {
        senders[i].state = ThreadState::Ready;
        ASSERT_EQ(sched.scheduleNext(), &senders[i]);
        EXPECT_EQ(rxEp.receive(&senders[i], msg, sched), IpcResult::Blocked);
    }
    EXPECT_EQ(rxEp.receive(&idle, msg, sched), IpcResult::QueueFull);
}
