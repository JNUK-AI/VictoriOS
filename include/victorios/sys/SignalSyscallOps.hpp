#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/arch/x86_64/Descriptors.hpp"
#include "victorios/mm/UserSpace.hpp"
#include "victorios/sched/Thread.hpp"
#include "victorios/sys/SignalState.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Pure kernel POSIX signal and interval-timer syscall state transitions.
namespace victorios::sys {

/// @brief Ring-3 code segment selector enforced on `SigReturn` `iretq` frames.
inline constexpr uint64_t kSigReturnUserCs = 0x23ULL;

/// @brief Ring-3 stack segment selector enforced on `SigReturn` `iretq` frames.
inline constexpr uint64_t kSigReturnUserSs = 0x1BULL;

/// @brief Minimum byte size required for a Ring-3 alternate signal stack (`MINSIGSTKSZ`).
inline constexpr uint64_t kMinAltStackBytes = 2048ULL;

/// @brief User-space `stack_t` layout for `SyscallNumber::SigAltStack`.
/// @satisfies VICTORIOS-SIG-001-01
struct UserAltStack {
    /// @brief Base pointer of the alternate signal stack.
    uint64_t sp { 0ULL };
    /// @brief Flags (`SS_ONSTACK`, `SS_DISABLE`).
    int32_t flags { 0 };
    /// @brief Alignment padding.
    uint32_t pad { 0U };
    /// @brief Byte length of the alternate signal stack.
    uint64_t size { 0ULL };
};

/// @brief Decoded `SetItimer` `arg0` fields.
/// @satisfies VICTORIOS-SIG-001-01
struct DecodedItimerArgs {
    /// @brief Interval timer selector (`ITIMER_REAL`, `ITIMER_VIRTUAL`, `ITIMER_PROF`).
    size_t which { 0U };
    /// @brief Optional override signal number encoded in bits `[55:48]`.
    int32_t sig { 0 };
    /// @brief Initial expiration countdown in timer ticks (`48`-bit unsigned value).
    uint64_t valueTicks { 0ULL };
};

/// @brief Validate a 64-bit signal number without 64-to-32-bit truncation aliasing.
/// @satisfies `VICTORIOS-SIG-001-01`
/// @param rawSig Raw 64-bit signal argument from user space.
/// @param allowZero True when signal zero is accepted as a probe.
/// @param outSig Output validated 32-bit signal number.
/// @return True when `rawSig` lies within `[allowZero ? 0 : 1, kMaxSignalNumber]`.
constexpr bool validateSignalNumber64(uint64_t rawSig, bool allowZero, int32_t& outSig) noexcept
{
    outSig = 0;
    if (rawSig > static_cast<uint64_t>(kMaxSignalNumber))
        return false;
    if ((rawSig == 0ULL) && !allowZero)
        return false;
    outSig = static_cast<int32_t>(rawSig);
    return true;
}

/// @brief Clear uncatchable `SIGKILL` and `SIGSTOP` bits from `rawMask`.
/// @satisfies `VICTORIOS-SIG-001-01`
/// @param rawMask Candidate 64-bit signal bitmask.
/// @return Sanitised signal mask with `SIGKILL` and `SIGSTOP` cleared.
constexpr uint64_t sanitizeSignalMask(uint64_t rawMask) noexcept
{
    return rawMask & ~(signalBit(kSigNumKill) | signalBit(kSigNumStop));
}

/// @brief Compute and bounds-check the Ring-3 `UserSignalFrame` address for `SigReturn`.
/// @satisfies `VICTORIOS-SIG-001-01`
/// @param rawRsp Caller stack pointer passed in `frame->arg0`.
/// @param outFrameAddr Output canonical user address of `UserSignalFrame`.
/// @return True when `rawRsp - 8` and the entire `UserSignalFrame` fit in canonical user space.
constexpr bool computeSigReturnFrameAddr(uint64_t rawRsp, uint64_t& outFrameAddr) noexcept
{
    outFrameAddr = 0ULL;
    if (rawRsp < sizeof(uint64_t))
        return false;
    const uint64_t addr = rawRsp - sizeof(uint64_t);
    if (!victorios::abi::isValidUserRange(addr, sizeof(UserSignalFrame), sizeof(UserSignalFrame)))
        return false;
    outFrameAddr = addr;
    return true;
}

/// @brief Build a Ring-3 `InterruptFrame` from a validated `UserSignalFrame` with sanitised selectors and `RFLAGS`.
/// @satisfies `VICTORIOS-SIG-001-01`
/// @param uf Restored user signal frame.
/// @param outFrame Output interrupt frame ready for `sigReturnIretq`.
constexpr void buildSanitizedSigReturnFrame(
    const UserSignalFrame& uf, victorios::arch::x86_64::InterruptFrame& outFrame) noexcept
{
    outFrame.r15    = uf.r15;
    outFrame.r14    = uf.r14;
    outFrame.r13    = uf.r13;
    outFrame.r12    = uf.r12;
    outFrame.r11    = uf.r11;
    outFrame.r10    = uf.r10;
    outFrame.r9     = uf.r9;
    outFrame.r8     = uf.r8;
    outFrame.rbp    = uf.rbp;
    outFrame.rdi    = uf.rdi;
    outFrame.rsi    = uf.rsi;
    outFrame.rdx    = uf.rdx;
    outFrame.rcx    = uf.rcx;
    outFrame.rbx    = uf.rbx;
    outFrame.rax    = uf.rax;
    outFrame.rip    = uf.rip;
    outFrame.cs     = kSigReturnUserCs;
    outFrame.rflags = (uf.rflags & victorios::abi::kUserRflagsMask) | victorios::abi::kUserRflagsForced;
    outFrame.rsp    = uf.rsp;
    outFrame.ss     = kSigReturnUserSs;
}

/// @brief Restore signal mask, `sigsuspend` state, and alternate-stack nesting depth on `SigReturn`.
/// @satisfies `VICTORIOS-SIG-001-01`
/// @param cur Active Ring-3 thread control block.
/// @param savedSigMask Saved signal mask read from `UserSignalFrame`.
constexpr void restoreSigReturnThreadState(victorios::sched::ThreadControlBlock& cur, uint64_t savedSigMask) noexcept
{
    cur.sigMask      = sanitizeSignalMask(savedSigMask);
    cur.inSigSuspend = false;
    if (cur.altStackDepth > 0U) {
        --cur.altStackDepth;
        if (cur.altStackDepth == 0U)
            cur.altStackFlags &= ~kAltStackOnStack;
    }
}

/// @brief Validate and apply a new Ring-3 alternate signal stack without address wraparound.
/// @satisfies `VICTORIOS-SIG-001-01`
/// @param cur Active Ring-3 thread control block.
/// @param ss User-provided `UserAltStack` descriptor.
/// @return Zero on success, `kErrInvalidArg`, `kErrPerm`, `kErrNoMem`, or `kErrFault`.
constexpr int64_t applyUserAltStack(victorios::sched::ThreadControlBlock& cur, const UserAltStack& ss) noexcept
{
    const uint32_t reqFlags = static_cast<uint32_t>(ss.flags);
    if ((reqFlags & ~kAltStackDisable) != 0U)
        return victorios::abi::kErrInvalidArg;
    if ((reqFlags & kAltStackDisable) != 0U) {
        cur.altStackBase  = 0ULL;
        cur.altStackSize  = 0ULL;
        cur.altStackFlags = kAltStackDisable;
        return 0LL;
    }
    if ((cur.altStackFlags & kAltStackOnStack) != 0U)
        return victorios::abi::kErrPerm;
    if (ss.size < kMinAltStackBytes)
        return victorios::abi::kErrNoMem;
    if (!victorios::abi::isCanonicalUserAddress(ss.sp) || (ss.size > (victorios::mm::kUserCanonicalLimit - ss.sp)))
        return victorios::abi::kErrFault;
    cur.altStackBase  = ss.sp;
    cur.altStackSize  = ss.size;
    cur.altStackFlags = 0U;
    return 0LL;
}

/// @brief Build a `PendingSigInfo` descriptor from `SigQueue` syscall arguments.
/// @satisfies `VICTORIOS-SIG-001-01`
/// @param valueArg Payload value from `frame->arg2`.
/// @param metaArg Packed `(code << 32) | pid` metadata from `frame->arg3`.
/// @param callerTgid Caller thread-group identifier used when `pid` is zero.
/// @param sig Validated signal number.
/// @return Populated `PendingSigInfo` record.
constexpr PendingSigInfo buildSigQueuePendingInfo(
    uint64_t valueArg, uint64_t metaArg, uint64_t callerTgid, int32_t sig) noexcept
{
    const uint32_t rawCode = static_cast<uint32_t>(metaArg >> 32U);
    const uint32_t rawPid  = static_cast<uint32_t>(metaArg & 0xFFFFFFFFULL);
    PendingSigInfo info {};
    info.sig         = sig;
    info.code        = rawCode != 0U ? static_cast<int32_t>(rawCode) : -1;
    info.pid         = rawPid != 0U ? static_cast<int32_t>(rawPid) : static_cast<int32_t>(callerTgid);
    info.valueOrAddr = valueArg;
    return info;
}

/// @brief Decode the packed `SetItimer` `arg0` bit-fields into timer selector, signal, and ticks.
/// @satisfies `VICTORIOS-SIG-001-02`
/// @param arg0 Packed `SetItimer` first syscall argument.
/// @return Decoded `which`, `sig`, and `valueTicks` fields.
constexpr DecodedItimerArgs decodeSetItimerArg0(uint64_t arg0) noexcept
{
    return DecodedItimerArgs {
        .which      = static_cast<size_t>((arg0 >> 56U) & 0xFFULL),
        .sig        = static_cast<int32_t>((arg0 >> 48U) & 0xFFULL),
        .valueTicks = arg0 & 0x0000FFFFFFFFFFFFULL,
    };
}

/// @brief Check whether `frameAddr` lies inside the thread's active alternate signal stack without overflow.
/// @satisfies `VICTORIOS-SIG-001-02`
/// @param frameAddr Computed Ring-3 signal frame address.
/// @param altBase Alternate stack base pointer.
/// @param altSize Alternate stack byte length.
/// @param altFlags Current thread alternate-stack flags.
/// @param actFlags Signal action flags (`SA_ONSTACK`).
/// @return True when delivery uses the alternate signal stack.
constexpr bool isFrameOnAltStack(
    uint64_t frameAddr, uint64_t altBase, uint64_t altSize, uint32_t altFlags, uint32_t actFlags) noexcept
{
    return ((actFlags & kSigFlagOnStack) != 0U) && ((altFlags & kAltStackDisable) == 0U) && (altBase != 0ULL)
        && (frameAddr >= altBase) && ((frameAddr - altBase) < altSize);
}

} // namespace victorios::sys
