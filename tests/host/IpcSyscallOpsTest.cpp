#include "victorios/ipc/SyscallOps.hpp"

#include <gtest/gtest.h>

using namespace victorios::ipc;

TEST(IpcSyscallOpsTest, ResolveCapabilityRejectsNullOutOfRangeAndHighBitAlias)
{
    CNode cnode;
    const Capability epCap { CapabilityKind::Endpoint, CapabilityRights { kRightRead | kRightWrite }, 10ULL, 3ULL };
    ASSERT_TRUE(cnode.insert(2U, epCap));

    int64_t err = 0LL;
    EXPECT_EQ(resolveCapability(nullptr, 2ULL, CapabilityKind::Endpoint, kRightRead, err), nullptr);
    EXPECT_EQ(err, victorios::abi::kErrBadCap);

    EXPECT_EQ(resolveCapability(&cnode, kCNodeSlots, CapabilityKind::Endpoint, kRightRead, err), nullptr);
    EXPECT_EQ(err, victorios::abi::kErrBadCap);

    EXPECT_EQ(resolveCapability(&cnode, (1ULL << 32U) | 2ULL, CapabilityKind::Endpoint, kRightRead, err), nullptr);
    EXPECT_EQ(err, victorios::abi::kErrBadCap);

    EXPECT_EQ(resolveCapability(&cnode, 0ULL, CapabilityKind::Endpoint, kRightRead, err), nullptr);
    EXPECT_EQ(err, victorios::abi::kErrBadCap);

    EXPECT_EQ(resolveCapability(&cnode, 2ULL, CapabilityKind::MemoryFrame, kRightRead, err), nullptr);
    EXPECT_EQ(err, victorios::abi::kErrBadCap);

    EXPECT_EQ(resolveCapability(&cnode, 2ULL, CapabilityKind::Endpoint, kRightGrant, err), nullptr);
    EXPECT_EQ(err, victorios::abi::kErrPermission);

    const Capability* ok = resolveCapability(&cnode, 2ULL, CapabilityKind::Endpoint, kRightRead, err);
    ASSERT_NE(ok, nullptr);
    EXPECT_EQ(err, 0LL);
    EXPECT_EQ(ok->objectId, 10ULL);
}

TEST(IpcSyscallOpsTest, MintAndRevokeEnforceBoundsAndSharedRegionOwnership)
{
    CNode cnode;
    const Capability epCap { CapabilityKind::Endpoint, CapabilityRights { kRightRead | kRightWrite }, 20ULL, 0ULL };
    const Capability memOwner { CapabilityKind::MemoryFrame, CapabilityRights { kRightRead | kRightGrant }, 77ULL,
        0ULL };
    const Capability memBadged { CapabilityKind::MemoryFrame, CapabilityRights { kRightRead | kRightGrant }, 78ULL,
        5ULL };
    const Capability memNoGrant { CapabilityKind::MemoryFrame, CapabilityRights { kRightRead }, 79ULL, 0ULL };

    ASSERT_TRUE(cnode.insert(0U, epCap));
    ASSERT_TRUE(cnode.insert(1U, memOwner));
    ASSERT_TRUE(cnode.insert(2U, memBadged));
    ASSERT_TRUE(cnode.insert(3U, memNoGrant));

    EXPECT_EQ(mintCapabilitySlot(nullptr, 0ULL, 4ULL, kRightRead, 1ULL), victorios::abi::kErrBadCap);
    EXPECT_EQ(mintCapabilitySlot(&cnode, (1ULL << 32U), 4ULL, kRightRead, 1ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(mintCapabilitySlot(&cnode, 0ULL, (1ULL << 32U) | 4ULL, kRightRead, 1ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(mintCapabilitySlot(&cnode, 10ULL, 4ULL, kRightRead, 1ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(mintCapabilitySlot(&cnode, 0ULL, 4ULL, kRightRead, 99ULL), 0LL);
    ASSERT_NE(cnode.lookup(4U), nullptr);
    EXPECT_EQ(cnode.lookup(4U)->badge, 99ULL);

    EXPECT_EQ(revokeCapabilitySlot(nullptr, 0ULL).status, victorios::abi::kErrBadCap);
    EXPECT_EQ(revokeCapabilitySlot(&cnode, (1ULL << 32U) | 1ULL).status, victorios::abi::kErrBadCap);
    EXPECT_EQ(revokeCapabilitySlot(&cnode, 99ULL).status, victorios::abi::kErrBadCap);

    const CapRevokeOutcome ownerRes = revokeCapabilitySlot(&cnode, 1ULL);
    EXPECT_EQ(ownerRes.status, 0LL);
    EXPECT_TRUE(ownerRes.destroySharedRegion);
    EXPECT_EQ(ownerRes.sharedObjectId, 77ULL);
    EXPECT_EQ(cnode.lookup(1U), nullptr);

    const CapRevokeOutcome badgedRes = revokeCapabilitySlot(&cnode, 2ULL);
    EXPECT_EQ(badgedRes.status, 0LL);
    EXPECT_FALSE(badgedRes.destroySharedRegion);

    const CapRevokeOutcome noGrantRes = revokeCapabilitySlot(&cnode, 3ULL);
    EXPECT_EQ(noGrantRes.status, 0LL);
    EXPECT_FALSE(noGrantRes.destroySharedRegion);

    const CapRevokeOutcome epRes = revokeCapabilitySlot(&cnode, 0ULL);
    EXPECT_EQ(epRes.status, 0LL);
    EXPECT_FALSE(epRes.destroySharedRegion);
}

TEST(IpcSyscallOpsTest, FastIpcPackingAndUnpackingPreservePayloadWithoutCapGrants)
{
    victorios::abi::SyscallFrame frame {};
    frame.arg1 = 0x1234ULL;
    frame.arg2 = 0xAAAULL;
    frame.arg3 = 0xBBBULL;
    frame.arg4 = 0xCCCULL;
    frame.arg5 = 0xDDDULL;

    const IpcMessage packed = packFastIpcMessage(frame);
    EXPECT_EQ(packed.label, 0x1234ULL);
    EXPECT_EQ(packed.regs[0], 0xAAAULL);
    EXPECT_EQ(packed.regs[1], 0xBBBULL);
    EXPECT_EQ(packed.regs[2], 0xCCCULL);
    EXPECT_EQ(packed.regs[3], 0xDDDULL);
    EXPECT_EQ(packed.transferCapSlot, kInvalidCapSlot);
    EXPECT_EQ(packed.recvCapSlot, kInvalidCapSlot);

    IpcMessage reply {};
    reply.label   = 0x5555ULL;
    reply.regs[0] = 1ULL;
    reply.regs[1] = 2ULL;
    reply.regs[2] = 3ULL;
    reply.regs[3] = 4ULL;
    unpackFastCallReply(reply, frame);
    EXPECT_EQ(frame.arg1, 0x5555ULL);
    EXPECT_EQ(frame.arg2, 1ULL);
    EXPECT_EQ(frame.arg3, 2ULL);
    EXPECT_EQ(frame.arg4, 3ULL);
    EXPECT_EQ(frame.arg5, 4ULL);

    IpcMessage req {};
    req.badge      = 0x12ULL;
    req.label      = 0xABCDULL;
    req.senderTgid = 7ULL;
    req.senderTid  = 9ULL;
    req.regs[0]    = 11ULL;
    req.regs[1]    = 22ULL;
    req.regs[2]    = 33ULL;
    req.regs[3]    = 44ULL;
    unpackFastReplyRecvRequest(req, frame);
    EXPECT_EQ(frame.arg0, (0x12ULL << 32U) | 0xABCDULL);
    EXPECT_EQ(frame.arg1, (7ULL << 32U) | 9ULL);
    EXPECT_EQ(frame.arg2, 11ULL);
    EXPECT_EQ(frame.arg3, 22ULL);
    EXPECT_EQ(frame.arg4, 33ULL);
    EXPECT_EQ(frame.arg5, 44ULL);
}

TEST(IpcSyscallOpsTest, ValidatePortIoAndIrqCapabilities)
{
    CNode cnode;
    const Capability ioRo { CapabilityKind::IoPort, CapabilityRights { kRightRead }, encodeIoPortRange(0x3F8U, 8U),
        0ULL };
    const Capability ioRw { CapabilityKind::IoPort, CapabilityRights { kRightRead | kRightWrite },
        encodeIoPortRange(0x3F8U, 8U), 0ULL };
    const Capability irqCap { CapabilityKind::Irq, CapabilityRights { kRightRead }, encodeIrqGsi(12U), 0ULL };
    ASSERT_TRUE(cnode.insert(0U, ioRo));
    ASSERT_TRUE(cnode.insert(1U, ioRw));
    ASSERT_TRUE(cnode.insert(2U, irqCap));

    uint16_t port = 0U;
    EXPECT_EQ(validatePortIoCap(nullptr, 0ULL, 0x3F8ULL, 0ULL, port), victorios::abi::kErrBadCap);
    EXPECT_EQ(validatePortIoCap(&cnode, 0ULL, 0x10000ULL, 0ULL, port), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validatePortIoCap(&cnode, 0ULL, 0x3F8ULL, 2ULL, port), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validatePortIoCap(&cnode, 0ULL, 0x400ULL, 0ULL, port), victorios::abi::kErrPermission);
    EXPECT_EQ(validatePortIoCap(&cnode, 0ULL, 0x3F8ULL, 1ULL, port), victorios::abi::kErrPermission);
    EXPECT_EQ(validatePortIoCap(&cnode, 0ULL, 0x3FAULL, 0ULL, port), 0LL);
    EXPECT_EQ(port, 0x3FAU);
    EXPECT_EQ(validatePortIoCap(&cnode, 1ULL, 0x3F8ULL, 1ULL, port), 0LL);
    EXPECT_EQ(port, 0x3F8U);

    uint32_t gsi = 0U;
    EXPECT_EQ(validateIrqCapGsi(nullptr, 2ULL, kRightRead, 24U, gsi), victorios::abi::kErrBadCap);
    EXPECT_EQ(validateIrqCapGsi(&cnode, 2ULL, kRightWrite, 24U, gsi), victorios::abi::kErrPermission);
    EXPECT_EQ(validateIrqCapGsi(&cnode, 2ULL, kRightRead, 12U, gsi), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateIrqCapGsi(&cnode, 2ULL, kRightRead, 24U, gsi), 0LL);
    EXPECT_EQ(gsi, 12U);
}

TEST(IpcSyscallOpsTest, ComputeAbsRealRemainingTicksIsOverflowSafeAndPositive)
{
    EXPECT_EQ(computeAbsRealRemainingTicks(0ULL, 10LL, 0LL), 1ULL);
    EXPECT_EQ(computeAbsRealRemainingTicks(10000000000ULL, 10LL, 0LL), 1ULL);
    EXPECT_EQ(computeAbsRealRemainingTicks(10010000000ULL, 10LL, 0LL), 1ULL);
    EXPECT_EQ(computeAbsRealRemainingTicks(10010000001ULL, 10LL, 0LL), 2ULL);
    EXPECT_EQ(computeAbsRealRemainingTicks(UINT64_MAX, 0LL, 0LL),
        (UINT64_MAX / victorios::abi::kNsPerTick) + ((UINT64_MAX % victorios::abi::kNsPerTick) != 0ULL ? 1ULL : 0ULL));
    EXPECT_EQ(computeAbsRealRemainingTicks(UINT64_MAX, INT64_MAX, 0LL), 1ULL);
    EXPECT_EQ(computeAbsRealRemainingTicks(20000000ULL, -5LL, -1LL), 2ULL);
}

TEST(IpcSyscallOpsTest, SelectBestFutexWaiterHandoffAndSchedPolicyValidation)
{
    victorios::sched::Scheduler sched;
    victorios::sched::ThreadControlBlock idle {};
    idle.tid       = 100ULL;
    idle.isCpuIdle = true;
    ASSERT_TRUE(sched.initialize(&idle));

    victorios::sched::ThreadControlBlock t1 {};
    victorios::sched::ThreadControlBlock t2 {};
    victorios::sched::ThreadControlBlock t3 {};
    t1.tid             = 1ULL;
    t1.futexKey        = 0x2000ULL;
    t1.schedPriority   = 5;
    t1.futexEnqueueSeq = 2ULL;

    t2.tid             = 2ULL;
    t2.futexKey        = 0x2000ULL;
    t2.schedPriority   = 10;
    t2.futexEnqueueSeq = 3ULL;

    t3.tid             = 3ULL;
    t3.futexKey        = 0x2000ULL;
    t3.schedPriority   = 10;
    t3.futexEnqueueSeq = 1ULL;

    ASSERT_TRUE(sched.addThread(&t1));
    ASSERT_TRUE(sched.addThread(&t2));
    ASSERT_TRUE(sched.addThread(&t3));
    t1.state = victorios::sched::ThreadState::Blocked;
    t2.state = victorios::sched::ThreadState::Blocked;
    t3.state = victorios::sched::ThreadState::Blocked;
    EXPECT_EQ(selectBestFutexWaiter(sched, 0x9999ULL), nullptr);
    EXPECT_EQ(selectBestFutexWaiter(sched, 0x2000ULL), &t3);

    t1.state       = victorios::sched::ThreadState::Blocked;
    bool handedOff = false;
    EXPECT_EQ(selectHandoffNext(sched, 0U, &t1, &t2, handedOff), &t2);
    EXPECT_TRUE(handedOff);

    EXPECT_NE(selectHandoffNext(sched, 0U, &t1, nullptr, handedOff), nullptr);
    EXPECT_FALSE(handedOff);

    t3.state = victorios::sched::ThreadState::Running;
    (void)selectHandoffNext(sched, 0U, &t1, &t3, handedOff);
    EXPECT_FALSE(handedOff);

    EXPECT_EQ(validateSchedSetPolicyArgs(victorios::sched::kSchedOther, 0, false), 0LL);
    EXPECT_EQ(validateSchedSetPolicyArgs(victorios::sched::kSchedFifo, 10, false), victorios::abi::kErrPerm);
    EXPECT_EQ(validateSchedSetPolicyArgs(victorios::sched::kSchedFifo, 10, true), 0LL);
    EXPECT_EQ(validateSchedSetPolicyArgs(victorios::sched::kSchedRr, 10, true), 0LL);
    EXPECT_EQ(validateSchedSetPolicyArgs(victorios::sched::kSchedSporadic, 10, true), 0LL);
    EXPECT_EQ(validateSchedSetPolicyArgs(99, 0, true), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateSchedSetPolicyArgs(victorios::sched::kSchedOther, -1, true), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateSchedSetPolicyArgs(victorios::sched::kSchedOther, victorios::sched::kSchedPriorityMax + 1, true),
        victorios::abi::kErrInvalidArg);
}

TEST(IpcSyscallOpsTest, TryResolveCapabilitySnapshotMatchesResolveCapability)
{
    CNode cnode;
    const Capability epCap { CapabilityKind::Endpoint, CapabilityRights { kRightRead | kRightWrite }, 55ULL, 9ULL };
    ASSERT_TRUE(cnode.insert(4U, epCap));

    Capability out {};
    int64_t err = 0LL;

    EXPECT_TRUE(tryResolveCapabilitySnapshot(
        nullptr, 4ULL, CapabilityRequirement { CapabilityKind::Endpoint, kRightRead }, out, err));
    EXPECT_EQ(err, victorios::abi::kErrBadCap);
    EXPECT_FALSE(out.isValid());

    EXPECT_TRUE(tryResolveCapabilitySnapshot(
        &cnode, kCNodeSlots, CapabilityRequirement { CapabilityKind::Endpoint, kRightRead }, out, err));
    EXPECT_EQ(err, victorios::abi::kErrBadCap);

    EXPECT_TRUE(tryResolveCapabilitySnapshot(
        &cnode, 0ULL, CapabilityRequirement { CapabilityKind::Endpoint, kRightRead }, out, err));
    EXPECT_EQ(err, victorios::abi::kErrBadCap);

    EXPECT_TRUE(tryResolveCapabilitySnapshot(
        &cnode, 4ULL, CapabilityRequirement { CapabilityKind::MemoryFrame, kRightRead }, out, err));
    EXPECT_EQ(err, victorios::abi::kErrBadCap);

    EXPECT_TRUE(tryResolveCapabilitySnapshot(
        &cnode, 4ULL, CapabilityRequirement { CapabilityKind::Endpoint, kRightGrant }, out, err));
    EXPECT_EQ(err, victorios::abi::kErrPermission);
    EXPECT_FALSE(out.isValid());

    EXPECT_TRUE(tryResolveCapabilitySnapshot(
        &cnode, 4ULL, CapabilityRequirement { CapabilityKind::Endpoint, kRightRead }, out, err));
    EXPECT_EQ(err, 0LL);
    EXPECT_TRUE(out.isValid());
    EXPECT_EQ(out.objectId, 55ULL);
    EXPECT_EQ(out.badge, 9ULL);

    EXPECT_EQ(validateCapabilitySnapshot(epCap, CapabilityKind::Endpoint, kRightWrite), 0LL);
    EXPECT_EQ(validateCapabilitySnapshot(epCap, CapabilityKind::Endpoint, kRightGrant), victorios::abi::kErrPermission);
    EXPECT_EQ(validateCapabilitySnapshot(Capability {}, CapabilityKind::Endpoint, 0U), victorios::abi::kErrBadCap);

    // 32-bit badge ceiling and saturating tick addition.
    EXPECT_EQ(mintCapabilitySlot(&cnode, 4ULL, 5ULL, kRightRead, 1ULL << 32U), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(mintCapabilitySlot(&cnode, 4ULL, 5ULL, kRightRead, kMaxFastIpcBadge), 0LL);
    EXPECT_EQ(saturatingAddTicks(UINT64_MAX - 5ULL, 10ULL), UINT64_MAX);
    EXPECT_EQ(saturatingAddTicks(100ULL, 25ULL), 125ULL);
}
