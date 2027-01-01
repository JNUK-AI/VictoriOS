#include "victorios/sys/PosixMqTable.hpp"

#include <cstring>
#include <gtest/gtest.h>

using victorios::sys::PosixMqAttr;
using victorios::sys::PosixMqTable;
using victorios::sys::PosixSemTable;

TEST(PosixMqTableTest, OpenSendPriorityRecvAndUnlink)
{
    PosixMqTable mq;
    PosixMqAttr attr {};
    attr.maxmsg      = 4;
    attr.msgsize     = 32;
    const int64_t id = mq.mqOpen({ "/q1", true, false, 0644U, &attr });
    ASSERT_GE(id, 0LL);

    // Re-open without create returns the same queue.
    EXPECT_EQ(mq.mqOpen({ "/q1", false, false, 0U, nullptr }), id);
    // O_CREAT|O_EXCL on an existing name fails.
    EXPECT_EQ(mq.mqOpen({ "/q1", true, true, 0U, nullptr }), victorios::abi::kErrExist);
    // Missing queue without create fails.
    EXPECT_EQ(mq.mqOpen({ "/nope", false, false, 0U, nullptr }), victorios::abi::kErrNoEnt);

    const uint8_t m1[] = "low";
    const uint8_t m2[] = "high";
    EXPECT_EQ(mq.mqSend(static_cast<int32_t>(id), 1U, m1, 3U), 0LL);
    EXPECT_EQ(mq.mqSend(static_cast<int32_t>(id), 9U, m2, 4U), 0LL);

    uint8_t buf[32] {};
    size_t outLen = 0U;
    uint32_t prio = 0U;
    ASSERT_EQ(mq.mqRecv(static_cast<int32_t>(id), buf, sizeof(buf), outLen, prio), 0LL);
    EXPECT_EQ(prio, 9U);
    EXPECT_EQ(outLen, 4U);
    EXPECT_EQ(std::memcmp(buf, "high", 4U), 0);
    ASSERT_EQ(mq.mqRecv(static_cast<int32_t>(id), buf, sizeof(buf), outLen, prio), 0LL);
    EXPECT_EQ(prio, 1U);
    EXPECT_EQ(mq.mqRecv(static_cast<int32_t>(id), buf, sizeof(buf), outLen, prio), victorios::abi::kErrAgain);

    PosixMqAttr got {};
    ASSERT_EQ(mq.mqGetAttr(static_cast<int32_t>(id), got), 0LL);
    EXPECT_EQ(got.maxmsg, 4LL);
    EXPECT_EQ(got.curmsgs, 0LL);

    EXPECT_EQ(mq.mqSetAttr(static_cast<int32_t>(id), 1LL), 0LL);
    ASSERT_EQ(mq.mqGetAttr(static_cast<int32_t>(id), got), 0LL);
    EXPECT_EQ(got.flags, 1LL);

    EXPECT_EQ(mq.mqClose(static_cast<int32_t>(id)), 0LL);
    EXPECT_EQ(mq.mqUnlink("/q1"), 0LL);
    EXPECT_EQ(mq.mqUnlink("/q1"), victorios::abi::kErrNoEnt);
}

TEST(PosixMqTableTest, QueueFullAndOversizeAreRejected)
{
    PosixMqTable mq;
    PosixMqAttr attr {};
    attr.maxmsg      = 2;
    attr.msgsize     = 8;
    const int64_t id = mq.mqOpen({ "/q2", true, false, 0644U, &attr });
    ASSERT_GE(id, 0LL);
    const uint8_t m[4] = { 1, 2, 3, 4 };
    EXPECT_EQ(mq.mqSend(static_cast<int32_t>(id), 0U, m, 4U), 0LL);
    EXPECT_EQ(mq.mqSend(static_cast<int32_t>(id), 0U, m, 4U), 0LL);
    EXPECT_EQ(mq.mqSend(static_cast<int32_t>(id), 0U, m, 4U), victorios::abi::kErrAgain);
    const uint8_t big[16] = {};
    EXPECT_EQ(mq.mqSend(static_cast<int32_t>(id), 0U, big, 16U), victorios::abi::kErrMsgSize);
    // Bad name and bad id handling.
    EXPECT_EQ(mq.mqOpen({ "no-slash", true, false, 0U, nullptr }), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(mq.mqSend(99, 0U, m, 1U), victorios::abi::kErrInvalidArg);
}

TEST(PosixMqTableTest, InvalidAttrRejectedBeforeSlotAllocated)
{
    PosixMqTable mq;
    PosixMqAttr attr {};
    attr.msgsize = 40;
    // A rejected mq_open must not leave a phantom queue behind: the same
    // name must be creatable afterwards with a valid attribute.
    attr.maxmsg = 0;
    EXPECT_EQ(mq.mqOpen({ "/q25", true, false, 0644U, &attr }), victorios::abi::kErrInvalidArg);
    attr.maxmsg = -1;
    EXPECT_EQ(mq.mqOpen({ "/q25", true, false, 0644U, &attr }), victorios::abi::kErrInvalidArg);
    attr.maxmsg = -2147483648LL;
    EXPECT_EQ(mq.mqOpen({ "/q25", true, false, 0644U, &attr }), victorios::abi::kErrInvalidArg);
    attr.msgsize = 0;
    attr.maxmsg  = 10;
    EXPECT_EQ(mq.mqOpen({ "/q25", true, false, 0644U, &attr }), victorios::abi::kErrInvalidArg);
    attr.msgsize = -5;
    EXPECT_EQ(mq.mqOpen({ "/q25", true, false, 0644U, &attr }), victorios::abi::kErrInvalidArg);
    // Valid creation with the same name now succeeds.
    attr.msgsize     = 40;
    const int64_t id = mq.mqOpen({ "/q25", true, false, 0644U, &attr });
    ASSERT_GE(id, 0LL);
    // Large-but-legal attributes are accepted (limits are ceilings, not storage).
    PosixMqAttr big {};
    big.maxmsg        = 666;
    big.msgsize       = 777;
    const int64_t id2 = mq.mqOpen({ "/qbig", true, false, 0644U, &big });
    ASSERT_GE(id2, 0LL);
    PosixMqAttr got {};
    ASSERT_EQ(mq.mqGetAttr(static_cast<int32_t>(id2), got), 0LL);
    EXPECT_EQ(got.maxmsg, 666LL);
    EXPECT_EQ(got.msgsize, 777LL);
    // Beyond the ceiling is rejected.
    big.maxmsg = 1025;
    EXPECT_EQ(mq.mqOpen({ "/qhuge", true, false, 0644U, &big }), victorios::abi::kErrInvalidArg);
    big.maxmsg  = 10;
    big.msgsize = 1025;
    EXPECT_EQ(mq.mqOpen({ "/qhuge2", true, false, 0644U, &big }), victorios::abi::kErrInvalidArg);
}

TEST(PosixMqTableTest, RecvBufferSmallerThanMsgsizeIsMsgSize)
{
    PosixMqTable mq;
    PosixMqAttr attr {};
    attr.maxmsg      = 4;
    attr.msgsize     = 32;
    const int64_t id = mq.mqOpen({ "/q3", true, false, 0644U, &attr });
    ASSERT_GE(id, 0LL);
    const uint8_t m[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    EXPECT_EQ(mq.mqSend(static_cast<int32_t>(id), 0U, m, 8U), 0LL);
    uint8_t buf[32] {};
    size_t outLen = 0U;
    uint32_t prio = 0U;
    // Buffer smaller than mq_msgsize must fail with EMSGSIZE and keep the message.
    EXPECT_EQ(mq.mqRecv(static_cast<int32_t>(id), buf, 16U, outLen, prio), victorios::abi::kErrMsgSize);
    ASSERT_EQ(mq.mqRecv(static_cast<int32_t>(id), buf, sizeof(buf), outLen, prio), 0LL);
    EXPECT_EQ(outLen, 8U);
}

TEST(PosixMqTableTest, EqualPrioritiesAreFifo)
{
    PosixMqTable mq;
    PosixMqAttr attr {};
    attr.maxmsg      = 8;
    attr.msgsize     = 8;
    const int64_t id = mq.mqOpen({ "/q4", true, false, 0644U, &attr });
    ASSERT_GE(id, 0LL);
    const uint8_t a[1] = { 'a' };
    const uint8_t b[1] = { 'b' };
    const uint8_t c[1] = { 'c' };
    EXPECT_EQ(mq.mqSend(static_cast<int32_t>(id), 5U, a, 1U), 0LL);
    EXPECT_EQ(mq.mqSend(static_cast<int32_t>(id), 5U, b, 1U), 0LL);
    EXPECT_EQ(mq.mqSend(static_cast<int32_t>(id), 5U, c, 1U), 0LL);
    uint8_t buf[8] {};
    size_t outLen = 0U;
    uint32_t prio = 0U;
    ASSERT_EQ(mq.mqRecv(static_cast<int32_t>(id), buf, sizeof(buf), outLen, prio), 0LL);
    EXPECT_EQ(buf[0], 'a');
    ASSERT_EQ(mq.mqRecv(static_cast<int32_t>(id), buf, sizeof(buf), outLen, prio), 0LL);
    EXPECT_EQ(buf[0], 'b');
    ASSERT_EQ(mq.mqRecv(static_cast<int32_t>(id), buf, sizeof(buf), outLen, prio), 0LL);
    EXPECT_EQ(buf[0], 'c');
}

TEST(PosixMqTableTest, NotifyRegistrationAndDeliveryTrigger)
{
    PosixMqTable mq;
    PosixMqAttr attr {};
    attr.maxmsg      = 4;
    attr.msgsize     = 8;
    const int64_t id = mq.mqOpen({ "/q5", true, false, 0644U, &attr });
    ASSERT_GE(id, 0LL);
    const int32_t qid = static_cast<int32_t>(id);
    // Registering twice is EBUSY.
    EXPECT_EQ(mq.mqNotify(qid, 42, 10, true), 0LL);
    EXPECT_EQ(mq.mqNotify(qid, 43, 11, true), victorios::abi::kErrBusy);
    // Deregistration clears the slot.
    EXPECT_EQ(mq.mqNotify(qid, 42, 10, false), 0LL);
    EXPECT_EQ(mq.mqNotify(qid, 42, 10, true), 0LL);
    // Sending to an empty queue arms exactly one notification.
    const uint8_t m[1] = { 7 };
    EXPECT_EQ(mq.mqSend(qid, 0U, m, 1U), 0LL);
    int32_t pid = 0;
    int32_t sig = 0;
    EXPECT_TRUE(mq.takeNotify(qid, pid, sig));
    EXPECT_EQ(pid, 42);
    EXPECT_EQ(sig, 10);
    // The notification fires once only.
    EXPECT_FALSE(mq.takeNotify(qid, pid, sig));
    // A non-empty queue does not re-arm the notification.
    EXPECT_EQ(mq.mqSend(qid, 0U, m, 1U), 0LL);
    EXPECT_FALSE(mq.takeNotify(qid, pid, sig));
    // After re-registering and draining, a send to the empty queue fires again.
    EXPECT_EQ(mq.mqNotify(qid, 42, 10, true), 0LL);
    uint8_t buf[8] {};
    size_t outLen = 0U;
    uint32_t prio = 0U;
    ASSERT_EQ(mq.mqRecv(qid, buf, sizeof(buf), outLen, prio), 0LL);
    ASSERT_EQ(mq.mqRecv(qid, buf, sizeof(buf), outLen, prio), 0LL);
    EXPECT_EQ(mq.mqSend(qid, 0U, m, 1U), 0LL);
    EXPECT_TRUE(mq.takeNotify(qid, pid, sig));
    // Closing the queue clears the registration.
    EXPECT_EQ(mq.mqClose(qid), 0LL);
    EXPECT_FALSE(mq.takeNotify(qid, pid, sig));
}

TEST(PosixMqTableTest, ClosingAnotherProcessDoesNotClearNotifyRegistration)
{
    PosixMqTable mq;
    PosixMqAttr attr {};
    attr.maxmsg      = 4;
    attr.msgsize     = 8;
    const int64_t id = mq.mqOpen({ "/q6", true, false, 0644U, &attr });
    ASSERT_GE(id, 0LL);
    const int32_t qid = static_cast<int32_t>(id);
    // Second open keeps refs == 2.
    ASSERT_EQ(mq.mqOpen({ "/q6", false, false, 0U, nullptr }), id);
    ASSERT_EQ(mq.mqNotify(qid, 100, 10, true), 0LL);
    // PID 200 closing its descriptor must preserve PID 100's notification.
    ASSERT_EQ(mq.mqClose(qid, 200), 0LL);
    const uint8_t m[1] = { 9 };
    ASSERT_EQ(mq.mqSend(qid, 0U, m, 1U), 0LL);
    int32_t pid = 0;
    int32_t sig = 0;
    EXPECT_TRUE(mq.takeNotify(qid, pid, sig));
    EXPECT_EQ(pid, 100);
    EXPECT_EQ(sig, 10);
    ASSERT_EQ(mq.mqClose(qid, 100), 0LL);
}

TEST(PosixMqTableTest, BlockedReceiverSuppressesNotification)
{
    PosixMqTable mq;
    PosixMqAttr attr {};
    attr.maxmsg      = 4;
    attr.msgsize     = 8;
    const int64_t id = mq.mqOpen({ "/q6", true, false, 0644U, &attr });
    ASSERT_GE(id, 0LL);
    const int32_t qid = static_cast<int32_t>(id);
    EXPECT_EQ(mq.mqNotify(qid, 7, 12, true), 0LL);
    // A process blocked in mq_receive gets the message directly: no notify.
    EXPECT_EQ(mq.mqWaiter(qid, 1LL), 0LL);
    const uint8_t m[1] = { 1 };
    EXPECT_EQ(mq.mqSend(qid, 0U, m, 1U), 0LL);
    int32_t pid = 0;
    int32_t sig = 0;
    EXPECT_FALSE(mq.takeNotify(qid, pid, sig));
    // The registration survives a suppressed delivery (still EBUSY).
    EXPECT_EQ(mq.mqNotify(qid, 7, 12, true), victorios::abi::kErrBusy);
    // Once no waiter remains, an empty-queue send arms the notification again.
    EXPECT_EQ(mq.mqWaiter(qid, -1LL), 0LL);
    uint8_t buf[8] {};
    size_t outLen = 0U;
    uint32_t prio = 0U;
    ASSERT_EQ(mq.mqRecv(qid, buf, sizeof(buf), outLen, prio), 0LL);
    EXPECT_EQ(mq.mqSend(qid, 0U, m, 1U), 0LL);
    EXPECT_TRUE(mq.takeNotify(qid, pid, sig));
    EXPECT_EQ(sig, 12);
}

TEST(PosixSemTableTest, OpenWaitPostGetValueAndUnlink)
{
    PosixSemTable sems;
    const int64_t id = sems.semOpen({ "/s1", true, false, 0644U, 2U });
    ASSERT_GE(id, 0LL);
    EXPECT_EQ(sems.semOpen({ "/s1", false, false, 0U, 0U }), id);
    EXPECT_EQ(sems.semOpen({ "/s1", true, true, 0U, 0U }), victorios::abi::kErrExist);
    EXPECT_EQ(sems.semOpen({ "/missing", false, false, 0U, 0U }), victorios::abi::kErrNoEnt);
    EXPECT_EQ(sems.semOpen({ "/big", true, false, 0U, 40000U }), victorios::abi::kErrInvalidArg);

    int32_t value = -1;
    ASSERT_EQ(sems.semGetValue(static_cast<int32_t>(id), value), 0LL);
    EXPECT_EQ(value, 2);
    EXPECT_EQ(sems.semWait(static_cast<int32_t>(id), -1LL, false), 0LL);
    EXPECT_EQ(sems.semWait(static_cast<int32_t>(id), -1LL, false), 0LL);
    EXPECT_EQ(sems.semWait(static_cast<int32_t>(id), 0LL, true), victorios::abi::kErrAgain);
    EXPECT_EQ(sems.semPost(static_cast<int32_t>(id)), 0LL);
    ASSERT_EQ(sems.semGetValue(static_cast<int32_t>(id), value), 0LL);
    EXPECT_EQ(value, 1);
    EXPECT_EQ(sems.semClose(static_cast<int32_t>(id)), 0LL);
    EXPECT_EQ(sems.semUnlink("/s1"), 0LL);
    EXPECT_EQ(sems.semUnlink("/s1"), victorios::abi::kErrNoEnt);
    EXPECT_EQ(sems.semClose(static_cast<int32_t>(id)), 0LL); // drops the last reference
    EXPECT_EQ(sems.semPost(static_cast<int32_t>(id)), victorios::abi::kErrBadCap);
}

TEST(PosixMqTableTest, ShmOpenAccessMaskFromOflag)
{
    using victorios::sys::kAccessRead;
    using victorios::sys::kAccessWrite;
    EXPECT_EQ(victorios::sys::shmOpenAccessMask(0ULL), kAccessRead);
    EXPECT_EQ(victorios::sys::shmOpenAccessMask(victorios::sys::kOflagAccessWriteOnly), kAccessWrite);
    EXPECT_EQ(victorios::sys::shmOpenAccessMask(victorios::sys::kOflagAccessReadWrite), kAccessRead | kAccessWrite);
    // O_TRUNC on a read-only open still requires write access.
    EXPECT_EQ(victorios::sys::shmOpenAccessMask(victorios::sys::kOflagTrunc), kAccessRead | kAccessWrite);
    EXPECT_EQ(victorios::sys::shmOpenAccessMask(victorios::sys::kOflagAccessReadWrite | victorios::sys::kOflagTrunc),
        kAccessRead | kAccessWrite);
}

TEST(PosixSemTableTest, ReopenDacEnforcesReadWriteOnExistingSemaphore)
{
    PosixSemTable sems;
    // Owner uid 1 creates a read-only semaphore (mode 0444).
    victorios::sys::ProcessCredentials owner = victorios::sys::ProcessCredentials::root();
    owner.uid                                = 1U;
    owner.euid                               = 1U;
    ASSERT_GE(sems.semOpen({ "/dac", true, false, 0444U, 1U, &owner }), 0LL);

    // Same user reopening with read-write access is denied: owner bits are r--.
    EXPECT_EQ(sems.semOpen({ "/dac", true, false, 0222U, 1U, &owner, victorios::sys::kSemOpenAccessMask }),
        victorios::abi::kErrPermission);

    // A world-readable/writable semaphore reopens cleanly for a stranger.
    victorios::sys::ProcessCredentials other = victorios::sys::ProcessCredentials::root();
    other.uid                                = 2U;
    other.euid                               = 2U;
    ASSERT_GE(sems.semOpen({ "/open", true, false, 0666U, 1U, &owner }), 0LL);
    EXPECT_GE(sems.semOpen({ "/open", false, false, 0U, 0U, &other, victorios::sys::kSemOpenAccessMask }), 0LL);

    // Stranger cannot open the 0444 semaphore read-write either.
    EXPECT_EQ(sems.semOpen({ "/dac", false, false, 0U, 0U, &other, victorios::sys::kSemOpenAccessMask }),
        victorios::abi::kErrPermission);
}

TEST(PosixMqTableTest, EnforcesDacOnReopenAndUnlink)
{
    PosixMqTable mq;
    victorios::sys::ProcessCredentials owner {};
    owner.uid  = 1000U;
    owner.euid = 1000U;
    owner.gid  = 1000U;
    owner.egid = 1000U;
    victorios::sys::ProcessCredentials other {};
    other.uid  = 2000U;
    other.euid = 2000U;
    other.gid  = 2000U;
    other.egid = 2000U;

    ASSERT_GE(mq.mqOpen({ "/qpriv", true, false, 0640U, nullptr, &owner,
                  victorios::sys::kAccessRead | victorios::sys::kAccessWrite }),
        0LL);
    EXPECT_EQ(mq.mqOpen({ "/qpriv", false, false, 0U, nullptr, &other, victorios::sys::kAccessRead }),
        victorios::abi::kErrPermission);
    EXPECT_EQ(mq.mqUnlink("/qpriv", &other), victorios::abi::kErrPermission);
    EXPECT_EQ(mq.mqUnlink("/qpriv", &owner), 0LL);
}
