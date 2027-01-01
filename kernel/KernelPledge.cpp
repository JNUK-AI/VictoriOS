#include "KernelDeclarations.hpp"
#include "victorios/sys/ForwardSecureAudit.hpp"
#include "victorios/sys/PledgePolicy.hpp"

namespace victorios::kernel {

/// @brief Handle `SyscallNumber::Pledge` narrowing the calling thread's promise mask and cap ceiling.
/// @param cur Active caller thread whose embedded pledge state is narrowed atomically.
/// @param frame Saved syscall register frame (`arg0` promise mask, `arg1` capability ceiling or `UINT64_MAX`).
/// @return Zero on success, or negative kernel errno on invalid input or widening attempt.
/// @satisfies VICTORIOS-MAC-001-02
int64_t sysPledge(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || (frame == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    const bool badMask = (frame->arg0 >> 32U) != 0ULL;
    const bool badCap  = (frame->arg1 != victorios::sys::kPledgeKeepCapCeiling) && ((frame->arg1 >> 32U) != 0ULL);
    if (badMask || badCap) {
        return victorios::abi::kErrInvalidArg;
    }
    victorios::smp::ScopedLockGuard guard(kernelState().schedLock);
    victorios::sys::PledgeState local {
        .allowedMask      = cur->pledgeAllowedMask,
        .capRightsCeiling = cur->pledgeCapRightsCeiling,
        .locked           = cur->pledgeLocked,
    };
    const uint32_t reqMask = static_cast<uint32_t>(frame->arg0);
    const uint32_t capCeil = (frame->arg1 == victorios::sys::kPledgeKeepCapCeiling)
        ? local.capRightsCeiling
        : static_cast<uint32_t>(frame->arg1);
    if (!victorios::sys::narrowPledge(local, reqMask) || !victorios::sys::attenuateCapCeiling(local, capCeil)) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort audit event emission
        (void)recordKernelSecurityEvent(victorios::sys::AuditEventKind::PledgeDeny, static_cast<uint32_t>(cur->tid));
        return victorios::abi::kErrPerm;
    }
    cur->pledgeAllowedMask      = local.allowedMask;
    cur->pledgeCapRightsCeiling = local.capRightsCeiling;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&cur->pledgeLocked, local.locked, __ATOMIC_RELEASE);
    return 0LL;
}

/// @brief Reject syscalls disallowed by the caller's locked `pledge` promise mask (`IF=0`-safe).
/// @param cur Active caller thread.
/// @param num Requested system call number.
/// @return Zero when permitted, or `kErrPerm` when denied.
/// @satisfies VICTORIOS-MAC-001-02
int64_t checkThreadPledgeTrap(
    const victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallNumber num) noexcept
{
    if ((cur == nullptr) || (num == victorios::abi::SyscallNumber::Pledge)) {
        return 0LL;
    }
    if (!__atomic_load_n(&cur->pledgeLocked, __ATOMIC_ACQUIRE)) {
        return 0LL;
    }
    const victorios::sys::PledgeState state {
        .allowedMask      = __atomic_load_n(&cur->pledgeAllowedMask, __ATOMIC_ACQUIRE),
        .capRightsCeiling = __atomic_load_n(&cur->pledgeCapRightsCeiling, __ATOMIC_ACQUIRE),
        .locked           = true,
    };
    if (!victorios::sys::isSyscallAllowed(state, num)) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort audit event emission
        (void)recordKernelSecurityEvent(victorios::sys::AuditEventKind::PledgeDeny, static_cast<uint32_t>(cur->tid));
        return victorios::abi::kErrPerm;
    }
    return 0LL;
}

/// @brief Propagate a locked parent's `pledge` ceiling monotonically onto a child thread.
/// @param parent Parent thread control block.
/// @param child Newly created child thread control block.
/// @satisfies VICTORIOS-MAC-001-02
void inheritPledgeOnFork(
    const victorios::sched::ThreadControlBlock* parent, victorios::sched::ThreadControlBlock& child) noexcept
{
    if (parent == nullptr) {
        return;
    }
    child.pledgeAllowedMask      = __atomic_load_n(&parent->pledgeAllowedMask, __ATOMIC_ACQUIRE);
    child.pledgeCapRightsCeiling = __atomic_load_n(&parent->pledgeCapRightsCeiling, __ATOMIC_ACQUIRE);
    child.pledgeLocked           = __atomic_load_n(&parent->pledgeLocked, __ATOMIC_ACQUIRE);
}

/// @brief Attenuate transferred capability rights against the caller's `pledge` ceiling.
/// @param cur Active caller thread.
/// @param requestedRights Candidate capability rights bitmask.
/// @return Attenuated rights bitmask guaranteed never to exceed caller ceiling.
/// @satisfies VICTORIOS-MAC-001-02
uint32_t enforceIpcCapCeiling(const victorios::sched::ThreadControlBlock* cur, uint32_t requestedRights) noexcept
{
    if (cur == nullptr) {
        return 0U;
    }
    if (!__atomic_load_n(&cur->pledgeLocked, __ATOMIC_ACQUIRE)) {
        return requestedRights;
    }
    return requestedRights & __atomic_load_n(&cur->pledgeCapRightsCeiling, __ATOMIC_ACQUIRE);
}

} // namespace victorios::kernel
