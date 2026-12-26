#include "victorios/abi/Syscall.hpp"
#include "victorios/arch/x86_64/Descriptors.hpp"
#include "victorios/mm/UserSpace.hpp"

#include <gtest/gtest.h>

using namespace victorios::abi;

TEST(SyscallTest, EncodesStarMsrMatchingM2GdtLayout)
{
    // With sysretBase=0x10: user SS=(0x10+8)|3=0x1B, user CS=(0x10+16)|3=0x23.
    const uint64_t star
        = encodeStarMsr(victorios::arch::x86_64::kSelectorKernelCode, victorios::arch::x86_64::kSelectorKernelData);
    EXPECT_EQ(star, 0x0010000800000000ULL);
    EXPECT_EQ(static_cast<uint16_t>((star >> 32U) & 0xFFFFU), 0x0008U);
    EXPECT_EQ(static_cast<uint16_t>((star >> 48U) & 0xFFFFU), 0x0010U);
}

TEST(SyscallTest, ValidatesCanonicalUserAddressesAndBuffers)
{
    EXPECT_FALSE(isCanonicalUserAddress(0ULL));
    EXPECT_TRUE(isCanonicalUserAddress(0x400000ULL));
    EXPECT_TRUE(isCanonicalUserAddress(victorios::mm::kUserCanonicalLimit - 1ULL));
    EXPECT_FALSE(isCanonicalUserAddress(victorios::mm::kUserCanonicalLimit));
    EXPECT_FALSE(isCanonicalUserAddress(0xFFFFFFFF80000000ULL));

    EXPECT_TRUE(isValidUserBuffer(0x400000ULL, 32ULL));
    EXPECT_TRUE(isValidUserBuffer(victorios::mm::kUserCanonicalLimit - 16ULL, 16ULL));
    EXPECT_FALSE(isValidUserBuffer(0ULL, 16ULL));
    EXPECT_FALSE(isValidUserBuffer(0x400000ULL, 0ULL));
    EXPECT_FALSE(isValidUserBuffer(0x400000ULL, kMaxDebugWriteBytes + 1ULL));
    EXPECT_FALSE(isValidUserBuffer(victorios::mm::kUserCanonicalLimit, 1ULL));
    EXPECT_FALSE(isValidUserBuffer(victorios::mm::kUserCanonicalLimit - 8ULL, 16ULL));
    EXPECT_FALSE(isValidUserBuffer(UINT64_MAX - 4ULL, 16ULL));

    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::IpcSend), 5ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::IpcReceive), 6ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::IpcCall), 7ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::IpcReply), 8ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::IpcReplyRecv), 58ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::CapMint), 9ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::MapFrame), 10ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::UnmapFrame), 11ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::ProcSpawn), 12ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::VmMap), 13ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::VmUnmap), 14ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::SetFsBase), 15ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::ForkProcess), 16ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::ExecImage), 17ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::WaitTid), 18ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::GetTicks), 19ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::ReadConsole), 20ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::KillTid), 21ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::QueryFrameSize), 22ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::PortIo), 37ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::WallClock), 38ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::IrqWait), 39ULL);
    EXPECT_EQ(static_cast<uint64_t>(SyscallNumber::IrqAck), 40ULL);
    EXPECT_TRUE(isValidUserRange(0x400000ULL, kMaxExecImageBytes, kMaxExecImageBytes));
    EXPECT_FALSE(isValidUserRange(0x400000ULL, kMaxExecImageBytes + 1ULL, kMaxExecImageBytes));
    EXPECT_EQ(kErrNoEnt, -2LL);
    EXPECT_EQ(kErrBadCap, -9LL);
    EXPECT_EQ(kErrChild, -10LL);
    EXPECT_EQ(kErrNoMem, -12LL);
    EXPECT_EQ(kErrPermission, -13LL);
    EXPECT_EQ(kErrBusy, -16LL);
    EXPECT_EQ(kErrExist, -17LL);
    EXPECT_EQ(kErrNotDir, -20LL);
    EXPECT_EQ(kErrIsDir, -21LL);
    EXPECT_EQ(kErrPipe, -32LL);
    EXPECT_EQ(kFmaskValue, 0x0000000000047700ULL);
    EXPECT_EQ(kUserRflagsMask & 0x47100ULL, 0ULL);
    EXPECT_EQ(kUserRflagsForced, 0x0000000000000202ULL);
}
