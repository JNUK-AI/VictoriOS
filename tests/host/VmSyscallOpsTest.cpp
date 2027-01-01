#include "victorios/mm/VmSyscallOps.hpp"
#include "victorios/sys/SignalState.hpp"

#include <gtest/gtest.h>

using namespace victorios::mm;

TEST(VmSyscallOpsTest, CheckVmResourceLimitsPreventsWraparoundBypass)
{
    ProcessVmLimits lim {};
    lim.mappedBytes   = 4096ULL;
    lim.rlimitAs      = 8192ULL;
    lim.rlimitMemlock = 8192ULL;
    lim.mlockFuture   = false;

    EXPECT_EQ(checkVmResourceLimits(lim, 4096ULL), 0LL);
    EXPECT_EQ(checkVmResourceLimits(lim, 8192ULL), victorios::abi::kErrNoMem);
    EXPECT_EQ(checkVmResourceLimits(lim, UINT64_MAX - 2048ULL), victorios::abi::kErrNoMem);

    lim.rlimitAs    = ~0ULL;
    lim.mlockFuture = true;
    EXPECT_EQ(checkVmResourceLimits(lim, 4096ULL), 0LL);
    EXPECT_EQ(checkVmResourceLimits(lim, 8192ULL), victorios::abi::kErrAgain);
    EXPECT_EQ(checkVmResourceLimits(lim, UINT64_MAX - 2048ULL), victorios::abi::kErrAgain);

    lim.rlimitMemlock = ~0ULL;
    EXPECT_EQ(checkVmResourceLimits(lim, 65536ULL), 0LL);
}

TEST(VmSyscallOpsTest, ReserveMmapBumpAddressEnforcesMmapWindowBounds)
{
    uint64_t cursor = 0ULL;
    uint64_t vbase  = 0x100000ULL;
    EXPECT_EQ(reserveMmapBumpAddress(cursor, 4096ULL, vbase), 0LL);
    EXPECT_EQ(vbase, 0x100000ULL);
    EXPECT_EQ(cursor, 0ULL);

    vbase = 0ULL;
    EXPECT_EQ(reserveMmapBumpAddress(cursor, 4096ULL, vbase), 0LL);
    EXPECT_EQ(vbase, kUserMmapBase);
    EXPECT_EQ(cursor, kUserMmapBase + 4096ULL);

    vbase = 0ULL;
    EXPECT_EQ(reserveMmapBumpAddress(cursor, 0ULL, vbase), victorios::abi::kErrNoMem);

    uint64_t badCursor = kUserMmapBase - 4096ULL;
    vbase              = 0ULL;
    EXPECT_EQ(reserveMmapBumpAddress(badCursor, 4096ULL, vbase), victorios::abi::kErrNoMem);

    uint64_t nearEnd = kUserMmapLimit - 4096ULL;
    vbase            = 0ULL;
    EXPECT_EQ(reserveMmapBumpAddress(nearEnd, 8192ULL, vbase), victorios::abi::kErrNoMem);
    EXPECT_EQ(reserveMmapBumpAddress(nearEnd, 4096ULL, vbase), 0LL);
    EXPECT_EQ(vbase, kUserMmapLimit - 4096ULL);
    EXPECT_EQ(nearEnd, kUserMmapLimit);

    vbase = 0ULL;
    EXPECT_EQ(reserveMmapBumpAddress(nearEnd, 4096ULL, vbase), victorios::abi::kErrNoMem);

    uint64_t stableCursor = kUserMmapBase + 8192ULL;
    vbase                 = 0ULL;
    EXPECT_EQ(reserveMmapBumpAddress(stableCursor, 0ULL, vbase), victorios::abi::kErrNoMem);
    EXPECT_EQ(stableCursor, kUserMmapBase + 8192ULL);
}

TEST(VmSyscallOpsTest, ParseVmMapSharedArgsEnforcesWxAndAlignment)
{
    VmMapSharedRequest req {};
    EXPECT_EQ(parseVmMapSharedArgs(0ULL, 1ULL, req), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(parseVmMapSharedArgs((kUserMmapLimit - kUserMmapBase) + 1ULL, 1ULL, req), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(parseVmMapSharedArgs(4096ULL, 0x8ULL, req), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(parseVmMapSharedArgs(4096ULL, 6ULL, req), victorios::abi::kErrInvalidArg);

    EXPECT_EQ(parseVmMapSharedArgs(5000ULL, (3ULL << 32U) | 3ULL, req), 0LL);
    EXPECT_EQ(req.protBits, 3ULL);
    EXPECT_EQ(req.pageOffset, 3ULL);
    EXPECT_EQ(req.alignedBytes, 8192ULL);
    EXPECT_EQ(req.pageCount, 2ULL);
    EXPECT_EQ(req.neededRights, victorios::ipc::kRightRead | victorios::ipc::kRightWrite);

    EXPECT_EQ(parseVmMapSharedArgs(4096ULL, 5ULL, req), 0LL);
    EXPECT_EQ(req.neededRights, victorios::ipc::kRightRead);
}

TEST(VmSyscallOpsTest, ValidateVmCreateSharedCapArgsChecksBoundsAnd64BitSlots)
{
    victorios::ipc::CNode cnode;
    const victorios::ipc::Capability existing { victorios::ipc::CapabilityKind::Endpoint,
        victorios::ipc::CapabilityRights { victorios::ipc::kRightRead }, 1ULL, 0ULL };
    ASSERT_TRUE(cnode.insert(0U, existing));

    EXPECT_EQ(validateVmCreateSharedCapArgs(nullptr, kUserMmapBase, 1ULL, 1ULL), victorios::abi::kErrBadCap);
    EXPECT_EQ(validateVmCreateSharedCapArgs(&cnode, kUserMmapBase, 0ULL, 1ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateVmCreateSharedCapArgs(&cnode, kUserMmapBase, kMaxSharedRegionPages + 1ULL, 1ULL),
        victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateVmCreateSharedCapArgs(&cnode, kUserMmapBase + 16ULL, 1ULL, 1ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(
        validateVmCreateSharedCapArgs(&cnode, kUserMmapBase - 4096ULL, 1ULL, 1ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateVmCreateSharedCapArgs(&cnode, kUserMmapLimit, 1ULL, 1ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(
        validateVmCreateSharedCapArgs(&cnode, kUserMmapLimit - 4096ULL, 2ULL, 1ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateVmCreateSharedCapArgs(&cnode, kUserMmapBase, 1ULL, 0ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateVmCreateSharedCapArgs(&cnode, kUserMmapBase, 1ULL, (1ULL << 32U) | 1ULL),
        victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateVmCreateSharedCapArgs(&cnode, kUserMmapBase, 2ULL, 1ULL), 0LL);
}

TEST(VmSyscallOpsTest, RegisterFileVmaClassifyPageFaultAndSaturatingUnmap)
{
    victorios::sched::ThreadControlBlock thr {};
    EXPECT_EQ(registerFileBackedVma(thr, kUserMmapBase, 4096ULL, 100ULL), victorios::abi::kErrBadCap);

    thr.isUser = true;
    EXPECT_EQ(registerFileBackedVma(thr, 0ULL, 4096ULL, 100ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(registerFileBackedVma(thr, kUserMmapBase, 0ULL, 100ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(registerFileBackedVma(thr, kUserCanonicalLimit, 4096ULL, 100ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(
        registerFileBackedVma(thr, kUserCanonicalLimit - 4096ULL, 8192ULL, 100ULL), victorios::abi::kErrInvalidArg);

    EXPECT_EQ(registerFileBackedVma(thr, kUserMmapBase, 8192ULL, 100ULL), 0LL);
    EXPECT_EQ(registerFileBackedVma(thr, kUserMmapBase + 16384ULL, 4096ULL, UINT64_MAX), 0LL);

    const PageFaultSignal bus = classifyUserPageFault(thr, kUserMmapBase + 4096ULL, 0ULL);
    EXPECT_EQ(bus.sigNum, victorios::sys::kSigNumBus);
    EXPECT_EQ(bus.sigCode, 2);

    const PageFaultSignal segvProt = classifyUserPageFault(thr, kUserMmapBase + 16ULL, 1ULL);
    EXPECT_EQ(segvProt.sigNum, victorios::sys::kSigNumSegv);
    EXPECT_EQ(segvProt.sigCode, 2);

    const PageFaultSignal segvUnmapped = classifyUserPageFault(thr, kUserMmapBase + 16384ULL, 0ULL);
    EXPECT_EQ(segvUnmapped.sigNum, victorios::sys::kSigNumSegv);
    EXPECT_EQ(segvUnmapped.sigCode, 1);

    constexpr size_t kVmaCount = sizeof(thr.vmas) / sizeof(thr.vmas[0]);
    for (size_t i = 2U; i < kVmaCount; ++i) {
        EXPECT_EQ(registerFileBackedVma(thr, kUserMmapBase + (i + 2U) * 4096ULL, 4096ULL, 4096ULL), 0LL);
    }
    EXPECT_EQ(registerFileBackedVma(thr, kUserMmapBase + 0x100000ULL, 4096ULL, 4096ULL), victorios::abi::kErrNoMem);

    EXPECT_EQ(saturatingSubMappedBytes(8192ULL, 1ULL), 4096ULL);
    EXPECT_EQ(saturatingSubMappedBytes(4096ULL, 3ULL), 0ULL);
    EXPECT_EQ(saturatingSubMappedBytes(4096ULL, UINT64_MAX), 0ULL);
    EXPECT_TRUE(isProtectedVdsoAddress(kUserVdsoPageAddr));
    EXPECT_FALSE(isProtectedVdsoAddress(kUserMmapBase));
    EXPECT_TRUE(overlapsProtectedVdso(kUserVdsoPageAddr - 4096ULL, 8192ULL));
    EXPECT_TRUE(overlapsProtectedVdso(kUserVdsoPageAddr, 4096ULL));
    EXPECT_TRUE(overlapsProtectedVdso(kUserVdsoPageAddr + 16ULL, 16ULL));
    EXPECT_FALSE(overlapsProtectedVdso(kUserVdsoPageAddr - 4096ULL, 4096ULL));
    EXPECT_FALSE(overlapsProtectedVdso(kUserVdsoPageAddr + 4096ULL, 4096ULL));

    EXPECT_EQ(validateFixedUserMmapRange(0ULL, 4096ULL), 0LL);
    EXPECT_EQ(validateFixedUserMmapRange(kUserMmapBase, 4096ULL), 0LL);
    EXPECT_EQ(validateFixedUserMmapRange(kUserVdsoPageAddr, 4096ULL), victorios::abi::kErrPermission);
    EXPECT_EQ(validateFixedUserMmapRange(kUserVdsoPageAddr + 16ULL, 4096ULL), victorios::abi::kErrPermission);
    EXPECT_EQ(validateFixedUserMmapRange(kUserMmapBase + 16ULL, 4096ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateFixedUserMmapRange(0xFFFF800000000000ULL, 4096ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateFixedUserMmapRange(kUserMmapLimit, 4096ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateFixedUserMmapRange(kUserMmapLimit - 4096ULL, 8192ULL), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(validateFixedUserMmapRange(kUserMmapBase, 0ULL), victorios::abi::kErrInvalidArg);
}
