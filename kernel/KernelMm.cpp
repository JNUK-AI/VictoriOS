#include "KernelDeclarations.hpp"

namespace victorios::kernel {

/// @brief Allocate and zero one 4 kB physical frame.
uint64_t KernelPageBackend::allocateZeroedFrame() const noexcept
{
    uint64_t phys = 0ULL;
    {
        victorios::smp::ScopedLockGuard guard(kernelState().pmmLock);
        phys = allocator->allocateFrame();
    }
    if (phys == 0ULL) {
        return 0ULL;
    }
    victorios::mm::zeroizePage4K(physToVirt(phys));
    return phys;
}

/// @brief Allocate one 4 kB physical frame without zeroing (for full-page overwrites).
uint64_t KernelPageBackend::allocateRawFrame() const noexcept
{
    victorios::smp::ScopedLockGuard guard(kernelState().pmmLock);
    return allocator->allocateFrame();
}

/// @brief Allocate and zero contiguous 4 kB frames for one `SharedIpcBuffer`.
uint64_t KernelPageBackend::allocateZeroedIpcBuffer() const noexcept
{
    uint64_t phys = 0ULL;
    {
        victorios::smp::ScopedLockGuard guard(kernelState().pmmLock);
        phys = allocator->allocateContiguousFrames(kIpcBufferPages);
    }
    if (phys == 0ULL) {
        return 0ULL;
    }
    zeroizeIpcBuffer(phys);
    return phys;
}

/// @brief Zero every 4 kB page backing a contiguous `SharedIpcBuffer` region.
void KernelPageBackend::zeroizeIpcBuffer(uint64_t physBase) const noexcept
{
    for (size_t i = 0U; i < kIpcBufferPages; ++i) {
        void* page = physToVirt(physBase + static_cast<uint64_t>(i) * victorios::mm::kPageSize4K);
        if (page != nullptr) {
            victorios::mm::zeroizePage4K(page);
        }
    }
}

/// @brief Return one 4 kB physical frame to the PhysicalAllocator.
bool KernelPageBackend::freeFrame(uint64_t phys) const noexcept
{
    victorios::smp::ScopedLockGuard guard(kernelState().pmmLock);
    return allocator->freeFrame(phys);
}

/// @brief Increment the reference count of an allocated frame for Copy-on-Write (`CoW`) sharing.
bool KernelPageBackend::retainFrame(uint64_t phys) const noexcept
{
    victorios::smp::ScopedLockGuard guard(kernelState().pmmLock);
    return allocator->retainFrame(phys);
}

/// @brief Query the active reference count of a physical 4 kB frame.
uint16_t KernelPageBackend::frameRefCount(uint64_t phys) const noexcept
{
    victorios::smp::ScopedLockGuard guard(kernelState().pmmLock);
    return allocator->frameRefCount(phys);
}

/// @brief Return the global Higher-Half Direct Map (`HHDM`) virtual base offset.
/// @satisfies VICTORIOS-CXXABI-001-04
uint64_t kernelHhdmOffset() noexcept
{
    return kernelState().kernelHhdmOffset;
}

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
    if (victorios::mm::overlapsProtectedVdso(frame->arg0, frame->arg1))
        return victorios::abi::kErrPermission;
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
    if (victorios::mm::overlapsProtectedVdso(frame->arg0, frame->arg1))
        return victorios::abi::kErrPermission;
    if (verifyProtExecMapping((prot & 2ULL) != 0ULL, (prot & 4ULL) != 0ULL, false) != 0LL)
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

/// @brief Verify one user virtual page `pageVirt` is mapped writable, resolving `CoW` or stack growth.
/// @param pml4Phys Physical root `PML4` address.
/// @param pageVirt 4 kB-aligned Ring-3 virtual page address.
/// @return True when `pageVirt` is present and writable.
/// @satisfies VICTORIOS-CXXABI-001-04
bool ensureSingleUserPageWritable(uint64_t pml4Phys, uint64_t pageVirt) noexcept
{
    KernelState& st         = kernelState();
    const uint64_t stackMin = victorios::mm::kUserStackTop - kMaxUserStackBytes;
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(pml4Phys));
    uint64_t phys  = 0ULL;
    uint64_t flags = 0ULL;
    if (mapper.translate(pml4Phys, pageVirt, phys, flags)) {
        if ((flags & victorios::mm::kFlagUser) == 0ULL) {
            return false;
        }
        if ((flags & victorios::mm::kFlagWritable) != 0ULL) {
            return true;
        }
        if ((flags & victorios::mm::kFlagEdacSealed) != 0ULL) {
            return edacUnsealWritablePageForKernelLocked(pml4Phys, pageVirt, phys);
        }
        if ((flags & victorios::mm::kFlagCow) == 0ULL) {
            return false;
        }
        victorios::mm::UserAddressSpace<KernelPageBackend> cowSpace(*st.activePageBackend);
        if (!cowSpace.resolveCowFault(pml4Phys, pageVirt)) {
            return false;
        }
        broadcastTlbShootdownRange(pml4Phys, pageVirt, 1ULL);
        __atomic_fetch_add(&st.cowFaultCount, 1ULL, __ATOMIC_RELAXED);
        return true;
    }
    if ((pageVirt < stackMin) || (pageVirt >= victorios::mm::kUserStackTop)) {
        return false;
    }
    const uint64_t framePhys = st.activePageBackend->allocateZeroedFrame();
    if (framePhys == 0ULL) {
        return false;
    }
    if (!mapper.mapPage4K(pml4Phys, pageVirt, framePhys,
            victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute)) {
        (void)st.activePageBackend->freeFrame(framePhys);
        return false;
    }
    asm volatile("invlpg (%0)" : : "r"(pageVirt) : "memory");
    return true;
}

/// @brief Try to resolve a Copy-on-Write (`CoW`) write page fault at `cr2`.
/// @param cur Active user thread.
/// @param cr2 Faulting virtual address.
/// @param errorCode Page fault error code.
/// @return True when resolved via `resolveCowFault`.
/// @satisfies VICTORIOS-CXXABI-001-04
bool tryResolveCowPageFault(const victorios::sched::ThreadControlBlock* cur, uint64_t cr2, uint64_t errorCode) noexcept
{
    if (((errorCode & 3ULL) != 3ULL) || (cr2 >= victorios::mm::kUserCanonicalLimit) || (cur == nullptr)
        || (cur->pml4Physical == 0ULL)) {
        return false;
    }
    KernelState& st = kernelState();
    victorios::mm::UserAddressSpace<KernelPageBackend> cowSpace(*st.activePageBackend);
    bool resolved = false;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        if (cowSpace.resolveCowFault(cur->pml4Physical, cr2)) {
            const uint64_t pageVirt = cr2 & ~(victorios::mm::kPageSize4K - 1ULL);
            broadcastTlbShootdownRange(cur->pml4Physical, pageVirt, 1ULL);
            resolved = true;
        }
    }
    if (resolved) {
        __atomic_fetch_add(&st.cowFaultCount, 1ULL, __ATOMIC_RELAXED);
    }
    return resolved;
}

/// @brief Check if a Ring-0 page fault hit a `userCopyBytesAsm` or `userLoadU32Asm` fixup window.
/// @param frame Saved interrupt frame for the `#PF`.
/// @return True when redirected to the fixup landing pad.
/// @satisfies VICTORIOS-CXXABI-001-04
bool tryFixupUserCopyFault(victorios::arch::x86_64::InterruptFrame* frame) noexcept
{
    if ((frame->cs & 3ULL) != 0ULL) {
        return false;
    }
    const uint64_t copyBegin = ptrToAddr(userCopyFaultBegin);
    const uint64_t copyEnd   = ptrToAddr(userCopyFaultEnd);
    if ((frame->rip >= copyBegin) && (frame->rip < copyEnd)) {
        frame->rip = ptrToAddr(userCopyFaultLanding);
        frame->rflags &= ~(1ULL << 18U);
        return true;
    }
    const uint64_t loadBegin = ptrToAddr(userLoad32FaultBegin);
    const uint64_t loadEnd   = ptrToAddr(userLoad32FaultEnd);
    if ((frame->rip >= loadBegin) && (frame->rip < loadEnd)) {
        frame->rip = ptrToAddr(userLoad32FaultLanding);
        frame->rflags &= ~(1ULL << 18U);
        return true;
    }
    return false;
}

/// @brief Try to grow the Ring-3 stack by mapping one zeroed 4 kB page at `cr2`.
/// @param cur Active user thread.
/// @param cr2 Faulting virtual address.
/// @param errorCode Page fault error code.
/// @return True when the demand stack page mapped cleanly.
/// @satisfies VICTORIOS-CXXABI-001-04
bool tryGrowUserStack(const victorios::sched::ThreadControlBlock* cur, uint64_t cr2, uint64_t errorCode) noexcept
{
    KernelState& st         = kernelState();
    const uint64_t stackMin = victorios::mm::kUserStackTop - kMaxUserStackBytes;
    if ((cur == nullptr) || (cur->pml4Physical == 0ULL) || ((errorCode & 1ULL) != 0ULL) || (cr2 < stackMin)
        || (cr2 >= victorios::mm::kUserStackTop)) {
        return false;
    }
    const uint64_t pageVirt = cr2 & ~(victorios::mm::kPageSize4K - 1ULL);
    victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    uint64_t existingPhys  = 0ULL;
    uint64_t existingFlags = 0ULL;
    if (mapper.translate(cur->pml4Physical, pageVirt, existingPhys, existingFlags)
        && ((existingFlags & victorios::mm::kFlagPresent) != 0ULL)
        && ((existingFlags & victorios::mm::kFlagUser) != 0ULL)) {
        return true;
    }
    const uint64_t phys = st.activePageBackend->allocateZeroedFrame();
    if (phys == 0ULL) {
        return false;
    }
    if (mapper.mapPage4K(cur->pml4Physical, pageVirt, phys,
            victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute)) {
        asm volatile("invlpg (%0)" : : "r"(pageVirt) : "memory");
        return true;
    }
    (void)st.activePageBackend->freeFrame(phys);
    return false;
}

/// @brief Deliver `SIGSEGV` or `SIGBUS` for an unresolved Ring-3 page fault.
/// @param cur Active user thread.
/// @param frame Saved interrupt frame.
/// @param cr2 Faulting virtual address.
/// @satisfies VICTORIOS-MM-002-03
void deliverUserPageFaultSignal(
    victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame, uint64_t cr2) noexcept
{
    KernelState& st                            = kernelState();
    const victorios::mm::PageFaultSignal pfSig = victorios::mm::classifyUserPageFault(*cur, cr2, frame->errorCode);
    victorios::sys::PendingSigInfo faultInfo {};
    faultInfo.sig         = pfSig.sigNum;
    faultInfo.code        = pfSig.sigCode;
    faultInfo.valueOrAddr = cr2;
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        (void)st.signalTables[cur->signalTableIdx].enqueueSignal(faultInfo);
    }
    deliverPendingSignalFromInterrupt(cur, frame);
}

/// @brief Advance `cand` past any boot kernel, excluded slice, or boot module overlap.
/// @param bootInfo Boot descriptor table.
/// @param cand In/out candidate physical base address.
/// @param alignedBytes Byte length of the required slice.
/// @param excludeBase Excluded region physical base.
/// @param excludeLen Excluded region byte length.
/// @return True when an overlap forced `cand` to advance.
/// @satisfies VICTORIOS-MM-002-03
bool advancePastBootOverlaps(const victorios::boot::BootInfo* bootInfo, uint64_t& cand, uint64_t alignedBytes,
    uint64_t excludeBase, uint64_t excludeLen) noexcept
{
    const uint64_t candEnd  = cand + alignedBytes;
    const uint64_t pageMask = ~(victorios::mm::kPageSize4K - 1ULL);
    if ((bootInfo->kernelSizeBytes != 0ULL) && (cand < bootInfo->kernelPhysicalBase + bootInfo->kernelSizeBytes)
        && (candEnd > bootInfo->kernelPhysicalBase)) {
        cand
            = (bootInfo->kernelPhysicalBase + bootInfo->kernelSizeBytes + victorios::mm::kPageSize4K - 1ULL) & pageMask;
        return true;
    }
    if ((excludeLen != 0ULL) && (cand < excludeBase + excludeLen) && (candEnd > excludeBase)) {
        cand = (excludeBase + excludeLen + victorios::mm::kPageSize4K - 1ULL) & pageMask;
        return true;
    }
    for (uint32_t m = 0U; m < bootInfo->moduleCount; ++m) {
        const victorios::boot::BootModule& mod = bootInfo->modules[m];
        if ((mod.sizeBytes != 0ULL) && (cand < mod.physicalBase + mod.sizeBytes) && (candEnd > mod.physicalBase)) {
            cand = (mod.physicalBase + mod.sizeBytes + victorios::mm::kPageSize4K - 1ULL) & pageMask;
            return true;
        }
    }
    return false;
}

/// @brief Map the permanent read-only `vDSO` clock page into `userPml4Phys`.
/// @satisfies VICTORIOS-MM-002-03
bool mapVdsoIntoUserSpace(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, uint64_t userPml4Phys) noexcept
{
    const uint64_t vdsoPhys = kernelState().vdsoPagePhys;
    if (vdsoPhys == 0ULL) {
        return true;
    }
    return userSpace.mapSharedRegion(userPml4Phys,
        victorios::mm::SharedRegionSpec {
            victorios::mm::kUserVdsoPageAddr, vdsoPhys, victorios::mm::kPageSize4K, false, false });
}

/// @brief Copy `len` bytes from Ring-3 address `uSrc` into kernel buffer `kDst`.
/// @satisfies VICTORIOS-MM-002-03
bool copyFromUser(void* kDst, uint64_t uSrc, size_t len) noexcept
{
    if (kDst == nullptr) {
        return false;
    }
    if (len == 0U) {
        return true;
    }
    if (!victorios::abi::isCanonicalUserAddress(uSrc)
        || (static_cast<uint64_t>(len) > (victorios::mm::kUserCanonicalLimit - uSrc))) {
        return false;
    }
    return userCopyBytesAsm(kDst, addrToConstPtr<void>(uSrc), len, static_cast<uint64_t>(g_smapEnabled)) != 0ULL;
}

/// @brief Copy `len` bytes from kernel buffer `kSrc` into Ring-3 address `uDst`.
/// @satisfies VICTORIOS-MM-002-03
bool copyToUser(uint64_t uDst, const void* kSrc, size_t len) noexcept
{
    if (kSrc == nullptr) {
        return false;
    }
    if (len == 0U) {
        return true;
    }
    if (!victorios::abi::isCanonicalUserAddress(uDst)
        || (static_cast<uint64_t>(len) > (victorios::mm::kUserCanonicalLimit - uDst))) {
        return false;
    }
    return userCopyBytesAsm(addrToPtr<void>(uDst), kSrc, len, static_cast<uint64_t>(g_smapEnabled)) != 0ULL;
}

/// @brief Copy a bounded null-terminated string from Ring 3 into kernel buffer `kDst`.
/// @satisfies VICTORIOS-MM-002-03
bool copyUserCString(uint64_t uSrc, char* kDst, size_t kCap, size_t& outLen) noexcept
{
    outLen = 0U;
    if ((kDst == nullptr) || (kCap == 0U) || !victorios::abi::isCanonicalUserAddress(uSrc)) {
        return false;
    }
    size_t len = 0U;
    while (len + 1U < kCap) {
        char ch = '\0';
        if (!copyFromUser(&ch, uSrc + static_cast<uint64_t>(len), 1U)) {
            return false;
        }
        if (ch == '\0') {
            break;
        }
        kDst[len++] = ch;
    }
    kDst[len] = '\0';
    outLen    = len;
    return true;
}

/// @brief Safely load one aligned 32-bit word from Ring 3 with `#PF` fixup.
/// @satisfies VICTORIOS-MM-002-03
bool loadUserU32(uint64_t uAddr, uint32_t& outVal) noexcept
{
    if (!victorios::abi::isCanonicalUserAddress(uAddr)
        || (sizeof(uint32_t) > (victorios::mm::kUserCanonicalLimit - uAddr))) {
        return false;
    }
    return userLoadU32Asm(addrToConstPtr<uint32_t>(uAddr), &outVal, static_cast<uint64_t>(g_smapEnabled)) != 0ULL;
}

/// @brief Verify that `[addr, addr + size)` is user-mapped (and optionally writable) in `pml4Phys`.
/// @satisfies VICTORIOS-MM-002-03
bool checkUserMapped(uint64_t pml4Phys, uint64_t addr, size_t size, bool requireWrite) noexcept
{
    KernelState& st = kernelState();
    if ((pml4Phys == 0ULL) || (size == 0ULL) || !victorios::abi::isCanonicalUserAddress(addr)
        || (static_cast<uint64_t>(size) > (victorios::mm::kUserCanonicalLimit - addr))
        || (st.activePageBackend == nullptr)) {
        return false;
    }
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    const uint64_t pageStart = addr & ~(victorios::mm::kPageSize4K - 1ULL);
    const uint64_t pageEnd   = (addr + static_cast<uint64_t>(size) + victorios::mm::kPageSize4K - 1ULL)
        & ~(victorios::mm::kPageSize4K - 1ULL);
    for (uint64_t v = pageStart; v < pageEnd; v += victorios::mm::kPageSize4K) {
        uint64_t phys  = 0ULL;
        uint64_t flags = 0ULL;
        if (!mapper.translate(pml4Phys, v, phys, flags) || ((flags & victorios::mm::kFlagUser) == 0ULL)) {
            return false;
        }
        if (requireWrite && ((flags & victorios::mm::kFlagWritable) == 0ULL)) {
            return false;
        }
    }
    return true;
}

/// @brief Break any `CoW` read-only pages in `[addr, addr + size)` before kernel writes.
/// @satisfies VICTORIOS-MM-002-03
bool ensureUserPagesWritable(uint64_t pml4Phys, uint64_t addr, size_t size) noexcept
{
    if ((pml4Phys == 0ULL) || (size == 0ULL) || !victorios::abi::isCanonicalUserAddress(addr)
        || (kernelState().activePageBackend == nullptr)
        || (static_cast<uint64_t>(size) > (victorios::mm::kUserCanonicalLimit - addr))) {
        return false;
    }
    const uint64_t pageStart = addr & ~(victorios::mm::kPageSize4K - 1ULL);
    const uint64_t pageEnd   = (addr + static_cast<uint64_t>(size) + victorios::mm::kPageSize4K - 1ULL)
        & ~(victorios::mm::kPageSize4K - 1ULL);
    for (uint64_t v = pageStart; v < pageEnd; v += victorios::mm::kPageSize4K) {
        if (!ensureSingleUserPageWritable(pml4Phys, v)) {
            return false;
        }
    }
    return true;
}

/// @brief Dispatch secondary memory-limit and info syscalls.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when handled.
/// @satisfies VICTORIOS-MM-002-03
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

/// @brief Dispatch virtual memory, frame mapping, and resource-limit syscalls.
/// @satisfies VICTORIOS-MM-002-06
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

/// @brief Check whether `rip` lies inside a `userCopyBytesAsm` or `userLoadU32Asm` fault window.
/// @param rip Saved instruction pointer from `#PF`.
/// @return True when `rip` is inside an exception-table-covered user copy window.
/// @satisfies VICTORIOS-MM-002-06
bool isInUserCopyWindow(uint64_t rip) noexcept
{
    const uint64_t copyBegin = ptrToAddr(userCopyFaultBegin);
    const uint64_t copyEnd   = ptrToAddr(userCopyFaultEnd);
    const uint64_t loadBegin = ptrToAddr(userLoad32FaultBegin);
    const uint64_t loadEnd   = ptrToAddr(userLoad32FaultEnd);
    return ((rip >= copyBegin) && (rip < copyEnd)) || ((rip >= loadBegin) && (rip < loadEnd));
}

/// @brief Attempt `CoW` or stack-growth recovery when a Ring-0 `userCopy` fault hits user space.
/// @param cur Active user thread.
/// @param frame Saved interrupt frame for the `#PF`.
/// @param cr2 Faulting virtual address.
/// @return True when the fault was resolved cleanly.
/// @satisfies VICTORIOS-MM-002-06
bool tryRecoverUserCopyFault(
    victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame, uint64_t cr2) noexcept
{
    if (((frame->cs & 3ULL) != 0ULL) || !isInUserCopyWindow(frame->rip) || (cur == nullptr) || !cur->isUser
        || (cr2 >= victorios::mm::kUserCanonicalLimit)) {
        return false;
    }
    return tryResolveEdacPageFault(cur, frame, cr2) || tryResolveCowPageFault(cur, cr2, frame->errorCode)
        || tryGrowUserStack(cur, cr2, frame->errorCode);
}

/// @brief Resolve a `#PF` exception including `userCopy` fixups, `CoW`, and stack demand paging.
/// @satisfies VICTORIOS-MM-002-06
bool handlePageFaultInterrupt(victorios::arch::x86_64::InterruptFrame* frame) noexcept
{
    uint64_t cr2 = 0ULL;
    asm volatile("mov %%cr2, %0" : "=r"(cr2));
    if (((frame->cs & 3ULL) == 3ULL) || ((frame->rflags & (1ULL << 9U)) != 0ULL)) {
        asm volatile("sti" : : : "memory");
    }
    victorios::sched::ThreadControlBlock* cur = kernelState().scheduler.currentThreadForCpu(currentCpuId());
    if (tryRecoverUserCopyFault(cur, frame, cr2) || tryFixupUserCopyFault(frame)) {
        return true;
    }
    if (tryResolveEdacPageFault(cur, frame, cr2)) {
        return true;
    }
    if (tryResolveCowPageFault(cur, cr2, frame->errorCode)) {
        return true;
    }
    if ((frame->cs & 3ULL) != 3ULL) {
        return false;
    }
    if (tryGrowUserStack(cur, cr2, frame->errorCode)) {
        return true;
    }
    if ((cur != nullptr) && cur->isUser && (cur->signalTableIdx < kMaxSignalTables)) {
        deliverUserPageFaultSignal(cur, frame, cr2);
        return true;
    }
    return false;
}

/// @brief Locate a usable physical memory region for early PMM metadata arrays.
/// @satisfies VICTORIOS-MM-002-06
uint64_t findUsableMetadataRegion(const victorios::boot::BootInfo* bootInfo, uint64_t requiredBytes,
    uint64_t excludeBase, uint64_t excludeLen) noexcept
{
    if ((bootInfo == nullptr) || (requiredBytes == 0ULL)) {
        return 0ULL;
    }
    const uint64_t alignedBytes
        = (requiredBytes + victorios::mm::kPageSize4K - 1ULL) & ~(victorios::mm::kPageSize4K - 1ULL);
    constexpr uint64_t kMaxMapped = 64ULL * 1024ULL * 1024ULL * 1024ULL;
    for (uint32_t i = 0U; i < bootInfo->regionCount; ++i) {
        const victorios::boot::MemoryRegion& r = bootInfo->regions[i];
        if ((r.kind != victorios::boot::MemoryKind::Usable) || (r.lengthBytes < alignedBytes)) {
            continue;
        }
        uint64_t cand
            = r.baseAddress < victorios::mm::kLowReservedLimit ? victorios::mm::kLowReservedLimit : r.baseAddress;
        cand                = (cand + victorios::mm::kPageSize4K - 1ULL) & ~(victorios::mm::kPageSize4K - 1ULL);
        const uint64_t rEnd = r.baseAddress + r.lengthBytes;
        while ((cand < kMaxMapped) && (cand <= rEnd) && (rEnd - cand >= alignedBytes)) {
            if (!advancePastBootOverlaps(bootInfo, cand, alignedBytes, excludeBase, excludeLen)) {
                return cand;
            }
        }
    }
    return 0ULL;
}

/// @brief Unmap all 4 kB guard pages beneath static kernel and `IST` stacks.
/// @satisfies VICTORIOS-MM-002-06
void unmapKernelStackGuards(victorios::mm::PageTableMapper<KernelPageBackend>& mapper) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    (void)mapper.unmapPage4K(st.kernelPml4Phys, ptrToAddr(kernel_stack_guard));
    (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.bootstrapRsp0Stack.guardAddr());
    (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.workerAStack.guardAddr());
    (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.workerBStack.guardAddr());
    (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.userKernelStack.guardAddr());
    (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.initKernelStack.guardAddr());
    (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.clientKernelStack.guardAddr());
    for (size_t i = 0U; i < 6U; ++i) {
        (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.m5KernelStacks[i].guardAddr());
    }
    for (size_t i = 0U; i < 7U; ++i) {
        (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.m6KernelStacks[i].guardAddr());
    }
    (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.drvStandbyKernelStack.guardAddr());
    (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.blkStandby.kernelStack.guardAddr());
    (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.votedPosix.kernelStack.guardAddr());
    for (size_t i = 0U; i < 3U; ++i) {
        (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.votedNetKernelStacks[i].guardAddr());
        (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.votedVfsKernelStacks[i].guardAddr());
    }
    for (size_t i = 0U; i < kMaxSpawnedUserThreads; ++i) {
        (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.spawnedKernelStacks[i].guardAddr());
    }
    for (size_t i = 0U; i < kMaxForkThreads; ++i) {
        (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.forkKernelStacks[i].guardAddr());
    }
    for (size_t i = 0U; i < victorios::smp::kMaxSmpCpus; ++i) {
        (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.cpuIst1Stacks[i].guardAddr());
        (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.cpuIst2Stacks[i].guardAddr());
        (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.cpuIst3Stacks[i].guardAddr());
        (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.cpuIst4Stacks[i].guardAddr());
        (void)mapper.unmapPage4K(st.kernelPml4Phys, bss.apKernelStacks[i].guardAddr());
    }
    loadCr3AndTrack(st.kernelPml4Phys);
}

} // namespace victorios::kernel
