#include "victorios/sys/SignalSyscallOps.hpp"

#include <gtest/gtest.h>

using namespace victorios::sys;

TEST(SignalSyscallOpsTest, Validates64BitSignalNumbersAndSanitizesMasks)
{
    int32_t sig = -1;
    EXPECT_FALSE(validateSignalNumber64(0ULL, false, sig));
    EXPECT_TRUE(validateSignalNumber64(0ULL, true, sig));
    EXPECT_EQ(sig, 0);

    EXPECT_TRUE(validateSignalNumber64(static_cast<uint64_t>(kMaxSignalNumber), false, sig));
    EXPECT_EQ(sig, kMaxSignalNumber);

    EXPECT_FALSE(validateSignalNumber64(static_cast<uint64_t>(kMaxSignalNumber) + 1ULL, true, sig));
    EXPECT_FALSE(validateSignalNumber64((1ULL << 32U) | 9ULL, true, sig));

    const uint64_t cleaned = sanitizeSignalMask(~0ULL);
    EXPECT_EQ(cleaned & signalBit(kSigNumKill), 0ULL);
    EXPECT_EQ(cleaned & signalBit(kSigNumStop), 0ULL);
    EXPECT_NE(cleaned & signalBit(kSigNumSegv), 0ULL);
}

TEST(SignalSyscallOpsTest, ValidatesSigReturnAddrFrameHardeningAndThreadRestore)
{
    uint64_t ufAddr = 0ULL;
    EXPECT_FALSE(computeSigReturnFrameAddr(0ULL, ufAddr));
    EXPECT_FALSE(computeSigReturnFrameAddr(7ULL, ufAddr));
    EXPECT_FALSE(computeSigReturnFrameAddr(8ULL, ufAddr));
    EXPECT_FALSE(computeSigReturnFrameAddr(victorios::mm::kUserCanonicalLimit, ufAddr));
    EXPECT_TRUE(computeSigReturnFrameAddr(0x7FFF0000ULL, ufAddr));
    EXPECT_EQ(ufAddr, 0x7FFF0000ULL - sizeof(uint64_t));

    UserSignalFrame uf { };
    uf.rax    = 1ULL;
    uf.rbx    = 2ULL;
    uf.rcx    = 3ULL;
    uf.rdx    = 4ULL;
    uf.rsi    = 5ULL;
    uf.rdi    = 6ULL;
    uf.rbp    = 7ULL;
    uf.r8     = 8ULL;
    uf.r9     = 9ULL;
    uf.r10    = 10ULL;
    uf.r11    = 11ULL;
    uf.r12    = 12ULL;
    uf.r13    = 13ULL;
    uf.r14    = 14ULL;
    uf.r15    = 15ULL;
    uf.rip    = 0x401000ULL;
    uf.rsp    = 0x7FFF1000ULL;
    uf.rflags = ~0ULL;

    victorios::arch::x86_64::InterruptFrame iret { };
    buildSanitizedSigReturnFrame(uf, iret);
    EXPECT_EQ(iret.rax, 1ULL);
    EXPECT_EQ(iret.r15, 15ULL);
    EXPECT_EQ(iret.rip, 0x401000ULL);
    EXPECT_EQ(iret.rsp, 0x7FFF1000ULL);
    EXPECT_EQ(iret.cs, kSigReturnUserCs);
    EXPECT_EQ(iret.ss, kSigReturnUserSs);
    EXPECT_EQ(iret.rflags & 0x0000000000077100ULL, 0ULL);
    EXPECT_EQ(iret.rflags & victorios::abi::kUserRflagsForced, victorios::abi::kUserRflagsForced);

    victorios::sched::ThreadControlBlock thr { };
    thr.inSigSuspend  = true;
    thr.altStackFlags = kAltStackOnStack;
    thr.altStackDepth = 2U;
    restoreSigReturnThreadState(thr, ~0ULL);
    EXPECT_FALSE(thr.inSigSuspend);
    EXPECT_EQ(thr.altStackDepth, 1U);
    EXPECT_NE(thr.altStackFlags & kAltStackOnStack, 0U);
    EXPECT_EQ(thr.sigMask & signalBit(kSigNumKill), 0ULL);

    restoreSigReturnThreadState(thr, 0ULL);
    EXPECT_EQ(thr.altStackDepth, 0U);
    EXPECT_EQ(thr.altStackFlags & kAltStackOnStack, 0U);
    restoreSigReturnThreadState(thr, 0ULL);
    EXPECT_EQ(thr.altStackDepth, 0U);
}

TEST(SignalSyscallOpsTest, AppliesAltStackEnforcesCanonicalRangeAndDecodesQueueAndItimer)
{
    victorios::sched::ThreadControlBlock thr { };
    UserAltStack ss { };

    ss.flags = 0x4;
    EXPECT_EQ(applyUserAltStack(thr, ss), victorios::abi::kErrInvalidArg);

    ss.flags = static_cast<int32_t>(kAltStackDisable);
    EXPECT_EQ(applyUserAltStack(thr, ss), 0LL);
    EXPECT_EQ(thr.altStackFlags, kAltStackDisable);

    thr.altStackFlags = kAltStackOnStack;
    ss.flags          = 0;
    ss.sp             = 0x100000ULL;
    ss.size           = 4096ULL;
    EXPECT_EQ(applyUserAltStack(thr, ss), victorios::abi::kErrPerm);

    thr.altStackFlags = 0U;
    ss.size           = kMinAltStackBytes - 1ULL;
    EXPECT_EQ(applyUserAltStack(thr, ss), victorios::abi::kErrNoMem);

    ss.size = 4096ULL;
    ss.sp   = 0ULL;
    EXPECT_EQ(applyUserAltStack(thr, ss), victorios::abi::kErrFault);

    ss.sp   = victorios::mm::kUserCanonicalLimit - 2048ULL;
    ss.size = 4096ULL;
    EXPECT_EQ(applyUserAltStack(thr, ss), victorios::abi::kErrFault);

    ss.sp   = 0x200000ULL;
    ss.size = 8192ULL;
    EXPECT_EQ(applyUserAltStack(thr, ss), 0LL);
    EXPECT_EQ(thr.altStackBase, 0x200000ULL);
    EXPECT_EQ(thr.altStackSize, 8192ULL);
    EXPECT_EQ(thr.altStackFlags, 0U);

    EXPECT_TRUE(isFrameOnAltStack(0x200100ULL, 0x200000ULL, 8192ULL, 0U, kSigFlagOnStack));
    EXPECT_FALSE(isFrameOnAltStack(0x200100ULL, 0x200000ULL, 8192ULL, 0U, 0U));
    EXPECT_FALSE(isFrameOnAltStack(0x200100ULL, 0x200000ULL, 8192ULL, kAltStackDisable, kSigFlagOnStack));
    EXPECT_FALSE(isFrameOnAltStack(0x100000ULL, 0x200000ULL, 8192ULL, 0U, kSigFlagOnStack));
    EXPECT_FALSE(isFrameOnAltStack(0x202000ULL, 0x200000ULL, 8192ULL, 0U, kSigFlagOnStack));

    const PendingSigInfo defInfo = buildSigQueuePendingInfo(0x1234ULL, 0ULL, 42ULL, 10);
    EXPECT_EQ(defInfo.sig, 10);
    EXPECT_EQ(defInfo.code, -1);
    EXPECT_EQ(defInfo.pid, 42);
    EXPECT_EQ(defInfo.valueOrAddr, 0x1234ULL);

    const PendingSigInfo customInfo
        = buildSigQueuePendingInfo(0x5678ULL, (static_cast<uint64_t>(7U) << 32U) | 99ULL, 42ULL, 12);
    EXPECT_EQ(customInfo.code, 7);
    EXPECT_EQ(customInfo.pid, 99);

    const uint64_t packedItimer = (2ULL << 56U) | (27ULL << 48U) | 0x123456ULL;
    const DecodedItimerArgs dec = decodeSetItimerArg0(packedItimer);
    EXPECT_EQ(dec.which, 2U);
    EXPECT_EQ(dec.sig, 27);
    EXPECT_EQ(dec.valueTicks, 0x123456ULL);
}
