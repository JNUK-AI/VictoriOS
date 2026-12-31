#include "KernelDeclarations.hpp"
#include "victorios/sys/PledgePolicy.hpp"

namespace victorios::kernel {

namespace {

/// @brief Maximum tracked thread slots for kernel `pledge` enforcement.
constexpr size_t kMaxPledgeSlots = 128U;

/// @brief Per-slot `pledge` confinement record keyed by thread identifier.
/// @satisfies VICTORIOS-MAC-001-02
struct ThreadPledgeSlot {
    /// @brief Owning thread identifier (`0` means empty slot).
    uint64_t tid { 0ULL };
    /// @brief Irrevocable `pledge` promise mask and capability ceiling.
    victorios::sys::PledgeState state {};
};

/// @brief Find an existing pledge slot for `tid`, or allocate a fresh slot when `create` is true.
/// @param slots Fixed array of pledge slots.
/// @param tid Target thread identifier.
/// @param create True to claim an empty slot when absent.
/// @return Matching slot pointer, or `nullptr` when absent or full.
/// @satisfies VICTORIOS-MAC-001-02
ThreadPledgeSlot* lookupPledgeSlot(ThreadPledgeSlot slots[kMaxPledgeSlots], uint64_t tid, bool create) noexcept
{
    if (tid == 0ULL) {
        return nullptr;
    }
    ThreadPledgeSlot* freeSlot = nullptr;
    for (size_t i = 0U; i < kMaxPledgeSlots; ++i) {
        if (slots[i].tid == tid) {
            return &slots[i];
        }
        if ((freeSlot == nullptr) && (slots[i].tid == 0ULL)) {
            freeSlot = &slots[i];
        }
    }
    if (create && (freeSlot != nullptr)) {
        freeSlot->tid   = tid;
        freeSlot->state = victorios::sys::PledgeState {};
        return freeSlot;
    }
    return nullptr;
}

/// @brief Return the kernel-global pledge table guarded by `schedLock`.
/// @return Mutable reference to the static pledge slot table.
/// @satisfies VICTORIOS-MAC-001-02
ThreadPledgeSlot* pledgeSlots() noexcept
{
    static ThreadPledgeSlot slots[kMaxPledgeSlots] {};
    return slots;
}

} // namespace

/// @brief Handle `SyscallNumber::Pledge` narrowing the calling thread's promise mask and cap ceiling.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame (`arg0` promise mask, `arg1` capability ceiling).
/// @return Zero on success, or negative kernel errno on widening attempt.
/// @satisfies VICTORIOS-MAC-001-02
int64_t sysPledge(const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || (frame == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    victorios::smp::ScopedLockGuard guard(kernelState().schedLock);
    ThreadPledgeSlot* slot = lookupPledgeSlot(pledgeSlots(), cur->tid, true);
    if (slot == nullptr) {
        return victorios::abi::kErrNoMem;
    }
    const uint32_t reqMask = static_cast<uint32_t>(frame->arg0);
    const uint32_t capCeil = (frame->arg1 == 0ULL) ? slot->state.capRightsCeiling : static_cast<uint32_t>(frame->arg1);
    if (!victorios::sys::narrowPledge(slot->state, reqMask)
        || !victorios::sys::attenuateCapCeiling(slot->state, capCeil)) {
        return victorios::abi::kErrPerm;
    }
    return 0LL;
}

/// @brief Reject syscalls disallowed by the caller's locked `pledge` promise mask.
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
    victorios::smp::ScopedLockGuard guard(kernelState().schedLock);
    const ThreadPledgeSlot* slot = lookupPledgeSlot(pledgeSlots(), cur->tid, false);
    if (slot == nullptr) {
        return 0LL;
    }
    return victorios::sys::isSyscallAllowed(slot->state, num) ? 0LL : victorios::abi::kErrPerm;
}

/// @brief Propagate a locked parent's `pledge` ceiling monotonically onto a forked child thread.
/// @param parentTid Parent thread identifier.
/// @param childTid Newly forked child thread identifier.
/// @return True when inherited cleanly or parent unlocked.
/// @satisfies VICTORIOS-MAC-001-02
bool inheritPledgeOnFork(uint64_t parentTid, uint64_t childTid) noexcept
{
    victorios::smp::ScopedLockGuard guard(kernelState().schedLock);
    const ThreadPledgeSlot* parent = lookupPledgeSlot(pledgeSlots(), parentTid, false);
    if (parent == nullptr) {
        return true;
    }
    ThreadPledgeSlot* child = lookupPledgeSlot(pledgeSlots(), childTid, true);
    if (child == nullptr) {
        return false;
    }
    child->state = parent->state;
    return true;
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
    victorios::smp::ScopedLockGuard guard(kernelState().schedLock);
    const ThreadPledgeSlot* slot = lookupPledgeSlot(pledgeSlots(), cur->tid, false);
    if (slot == nullptr) {
        return requestedRights;
    }
    return requestedRights & slot->state.capRightsCeiling;
}

} // namespace victorios::kernel
