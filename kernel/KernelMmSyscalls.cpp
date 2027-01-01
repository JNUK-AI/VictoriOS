#include "KernelDeclarations.hpp"

/// @brief Virtual memory, resource-limit, and auxiliary memory syscall handlers.
namespace victorios::kernel {

namespace {

/// @brief Map anonymous user pages up to the `70.37 TB` virtual arena ceiling.
/// @satisfies VICTORIOS-CXXABI-001-04
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @return Mapped virtual base on success, or negative kernel errno.
int64_t handleVmMap(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    if (!victorios::sys::isValidVmMapRequest(frame->arg1, frame->arg2, victorios::abi::kMaxVmMapBytes)) {
        return victorios::abi::kErrInvalidArg;
    }
    const bool writable   = (frame->arg2 & 2ULL) != 0ULL;
    const bool executable = (frame->arg2 & 4ULL) != 0ULL;
    if (verifyProtExecMapping(writable, executable, false) != 0LL)
        return victorios::abi::kErrPermission;
    const uint64_t alignedBytes
        = (frame->arg1 + victorios::mm::kPageSize4K - 1ULL) & ~(victorios::mm::kPageSize4K - 1ULL);
    if ((frame->arg0 != 0ULL) && victorios::mm::overlapsProtectedVdso(frame->arg0, alignedBytes)) {
        return victorios::abi::kErrPermission;
    }
    uint64_t virtBase        = frame->arg0;
    const int64_t reserveErr = reserveUserMappingRange(cur, alignedBytes, virtBase);
    if (reserveErr != 0LL) {
        return reserveErr;
    }
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    bool mapOk = false;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        mapOk = userSpace.mapAnonymousRegion(cur->pml4Physical,
            victorios::mm::AnonymousRegionSpec { virtBase, alignedBytes, writable, executable },
            [&](uint64_t pageVirt) noexcept { broadcastTlbShootdownRange(cur->pml4Physical, pageVirt, 1ULL); });
    }
    if (!mapOk) {
        return victorios::abi::kErrNoMem;
    }
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        if (cur->signalTableIdx < kMaxSignalTables) {
            st.processMappedBytes[cur->signalTableIdx] += alignedBytes;
        }
    }
    for (uint64_t off = 0ULL; off < alignedBytes; off += victorios::mm::kPageSize4K) {
        asm volatile("invlpg (%0)" : : "r"(virtBase + off) : "memory");
    }
    return static_cast<int64_t>(virtBase);
}

/// @brief Handle `SyscallNumber::VmUnmap` for anonymous user mappings.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-CXXABI-001-04
int64_t handleVmUnmap(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    if ((frame->arg1 == 0ULL) || (frame->arg1 > (victorios::mm::kUserMmapLimit - victorios::mm::kUserMmapBase))) {
        return victorios::abi::kErrInvalidArg;
    }
    if (victorios::mm::overlapsProtectedVdso(frame->arg0, frame->arg1)) {
        return victorios::abi::kErrPermission;
    }
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    uint64_t unmappedPages = 0ULL;
    bool ok                = false;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        ok = userSpace.unmapAnonymousRegionRange(
            cur->pml4Physical, frame->arg0, frame->arg1,
            [&](uint64_t vaStart, uint64_t pages) noexcept {
                for (uint64_t p = 0ULL; p < pages; ++p) {
                    edacUnregisterPage(cur->pml4Physical, vaStart + (p * victorios::mm::kPageSize4K));
                }
                broadcastTlbShootdownRange(cur->pml4Physical, vaStart, pages);
            },
            &unmappedPages);
    }
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        if (cur->signalTableIdx < kMaxSignalTables) {
            st.processMappedBytes[cur->signalTableIdx]
                = victorios::mm::saturatingSubMappedBytes(st.processMappedBytes[cur->signalTableIdx], unmappedPages);
        }
    }
    return ok ? 0LL : victorios::abi::kErrInvalidArg;
}

/// @brief Handle `SyscallNumber::VmProtect` updating page protection bits.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-CXXABI-001-04
int64_t handleVmProtect(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    const uint64_t prot = frame->arg2;
    if (!victorios::sys::isValidVmProtectRequest(
            frame->arg1, prot, victorios::mm::kUserMmapLimit - victorios::mm::kUserMmapBase)) {
        return victorios::abi::kErrInvalidArg;
    }
    if (victorios::mm::overlapsProtectedVdso(frame->arg0, frame->arg1)
        || (verifyProtExecMapping((prot & 2ULL) != 0ULL, (prot & 4ULL) != 0ULL, false) != 0LL))
        return victorios::abi::kErrPermission;
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    bool permDenied = false;
    bool ok         = false;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        ok = userSpace.protectRegionRange(
            cur->pml4Physical, frame->arg0, frame->arg1, static_cast<uint32_t>(prot),
            [&](uint64_t vaStart, uint64_t pages) noexcept {
                broadcastTlbShootdownRange(cur->pml4Physical, vaStart, pages);
            },
            &permDenied);
    }
    if (!ok) {
        return permDenied ? victorios::abi::kErrPermission : victorios::abi::kErrNoMem;
    }
    return 0LL;
}

/// @brief Resolve the target process signal table index for `SetRlimit*` syscalls.
/// @param cur Active caller thread.
/// @param targetTid Optional target thread identifier (`0` for caller).
/// @param outIdx Output signal table index.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-CXXABI-001-04
int64_t resolveRlimitTargetIdx(
    const victorios::sched::ThreadControlBlock* cur, uint64_t targetTid, uint32_t& outIdx) noexcept
{
    outIdx = cur->signalTableIdx;
    if (targetTid == 0ULL) {
        return 0LL;
    }
    if (!isPosixServerThread(cur)) {
        return victorios::abi::kErrPerm;
    }
    victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
    const victorios::sched::ThreadControlBlock* target = kernelState().scheduler.findThread(targetTid);
    if ((target == nullptr) || !target->isUser || (target->signalTableIdx >= kMaxSignalTables)) {
        return victorios::abi::kErrSrch;
    }
    outIdx = target->signalTableIdx;
    return 0LL;
}

/// @brief Apply either `RLIMIT_AS` or `RLIMIT_MEMLOCK` for the caller or a POSIX-server target thread.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @param isMemlock True for `RLIMIT_MEMLOCK`, false for `RLIMIT_AS`.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-CXXABI-001-04
int64_t handleSetProcessRlimit(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, bool isMemlock) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (cur->signalTableIdx >= kMaxSignalTables)) {
        return victorios::abi::kErrInvalidArg;
    }
    victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
    uint32_t targetIdx       = cur->signalTableIdx;
    const int64_t resolveErr = resolveRlimitTargetIdx(cur, frame->arg2, targetIdx);
    if (resolveErr != 0LL) {
        return resolveErr;
    }
    const bool posixOverride    = isPosixServerThread(cur) && (frame->arg2 != 0ULL);
    uint64_t* curArr            = isMemlock ? st.processRlimitMemlock : st.processRlimitAs;
    uint64_t* maxArr            = isMemlock ? st.processRlimitMemlockMax : st.processRlimitAsMax;
    const bool keepMax          = ((frame->arg2 | frame->arg1) == 0ULL) && (frame->arg0 != 0ULL);
    const uint64_t requestedMax = keepMax ? maxArr[targetIdx] : frame->arg1;
    if (!victorios::sys::canApplyKernelRlimit(frame->arg0, requestedMax, maxArr[targetIdx], posixOverride)) {
        return frame->arg0 > requestedMax ? victorios::abi::kErrInvalidArg : victorios::abi::kErrPerm;
    }
    curArr[targetIdx] = frame->arg0;
    maxArr[targetIdx] = requestedMax;
    return 0LL;
}

/// @brief Dispatch secondary memory-limit and info syscalls.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when handled.
/// @satisfies VICTORIOS-CXXABI-001-04
bool dispatchMmAuxSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    switch (static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber)) {
    case victorios::abi::SyscallNumber::VmSetFileVma:
        outRet = handleVmSetFileVma(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::SetRlimitAs:
        outRet = handleSetProcessRlimit(cur, frame, false);
        return true;
    case victorios::abi::SyscallNumber::SetRlimitMemlock:
        outRet = handleSetProcessRlimit(cur, frame, true);
        return true;
    case victorios::abi::SyscallNumber::SetMlockFuture:
        outRet = handleSetMlockFuture(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::MemInfo:
        outRet = handleMemInfo(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::EdacInfo:
        outRet = handleEdacInfo(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::RedundancyInfo:
        outRet = handleRedundancyInfo(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::RedundancyHeartbeat:
        outRet = handleRedundancyHeartbeat(cur);
        return true;
    case victorios::abi::SyscallNumber::QueryVirtPhys:
        outRet = victorios::abi::kErrPermission;
        return true;
    default:
        return false;
    }
}

} // namespace

/// @brief Dispatch virtual memory, frame mapping, and resource-limit syscalls.
/// @satisfies VICTORIOS-CXXABI-001-04
bool dispatchMmSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    switch (static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber)) {
    case victorios::abi::SyscallNumber::MapFrame:
        outRet = handleMapFrame(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::UnmapFrame:
        outRet = handleUnmapFrame(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::VmMap:
        outRet = handleVmMap(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::VmUnmap:
        outRet = handleVmUnmap(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::VmProtect:
        outRet = handleVmProtect(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::VmMapShared:
        outRet = handleVmMapShared(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::VmCreateSharedCap:
        outRet = handleVmCreateSharedCap(cur, frame);
        return true;
    default:
        return dispatchMmAuxSyscall(cur, frame, outRet);
    }
}

} // namespace victorios::kernel
