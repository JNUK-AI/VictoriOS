#include "KernelInternal.hpp"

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
uint64_t kernelHhdmOffset() noexcept
{
    return kernelState().kernelHhdmOffset;
}

namespace {

/// @brief Reclaim exited dynamic `ProcSpawn` thread slots.
/// @param cur Active thread running on the current CPU.
void reclaimSpawnedSlotsUnlocked(const victorios::sched::ThreadControlBlock* cur) noexcept
{
    KernelState& st = kernelState();
    for (size_t i = 0U; i < kMaxSpawnedUserThreads; ++i) {
        if (!st.spawnedSlotUsed[i] || (&st.spawnedThreads[i] == cur)) {
            continue;
        }
        if ((st.spawnedThreads[i].state == victorios::sched::ThreadState::Exited)
            && (__atomic_load_n(&st.spawnedThreads[i].onCpu, __ATOMIC_ACQUIRE) == 0U)) {
            discardFpuOwnerIfMatching(&st.spawnedThreads[i]);
            (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.spawnedThreads[i]);
            (void)st.scheduler.removeExitedThread(st.spawnedThreads[i].tid);
            st.spawnedSlotUsed[i] = false;
        }
    }
}

/// @brief Reclaim exited dynamic `ProcSpawn` and orphaned `ForkProcess` thread slots.
/// @param cur Active thread running on the current CPU.
void reclaimExitedThreadSlotsUnlocked(const victorios::sched::ThreadControlBlock* cur) noexcept
{
    KernelState& st = kernelState();
    reclaimSpawnedSlotsUnlocked(cur);
    for (size_t i = 0U; i < kMaxForkThreads; ++i) {
        if (!st.forkSlotUsed[i] || (&st.forkThreads[i] == cur)) {
            continue;
        }
        if ((st.forkThreads[i].state != victorios::sched::ThreadState::Exited)
            || (__atomic_load_n(&st.forkThreads[i].onCpu, __ATOMIC_ACQUIRE) != 0U)) {
            continue;
        }
        const victorios::sched::ThreadControlBlock* parent = st.scheduler.findThread(st.forkThreads[i].parentTid);
        if ((parent == nullptr) || (parent->state == victorios::sched::ThreadState::Exited)) {
            discardFpuOwnerIfMatching(&st.forkThreads[i]);
            (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.forkThreads[i]);
            (void)st.scheduler.removeExitedThread(st.forkThreads[i].tid);
            st.forkSlotUsed[i] = false;
        }
    }
}

/// @brief Reclaim unreferenced client IPC pool slots and zero their backing frames.
void reclaimUnusedClientSlotsUnlocked() noexcept
{
    KernelState& st = kernelState();
    if (st.activePageBackend == nullptr) {
        return;
    }
    const size_t tcount = st.scheduler.threadCount();
    for (uint32_t s = 1U; s < static_cast<uint32_t>(kMaxClientPoolSlots); ++s) {
        if (!st.clientSlotInUse[s]) {
            continue;
        }
        bool slotReferenced = false;
        for (size_t t = 0U; t < tcount; ++t) {
            const victorios::sched::ThreadControlBlock* thr = st.scheduler.threadAt(t);
            if ((thr != nullptr) && thr->isUser && (thr->state != victorios::sched::ThreadState::Unused)
                && (thr->state != victorios::sched::ThreadState::Exited) && (thr->clientSlot == s)) {
                slotReferenced = true;
                break;
            }
        }
        if (!slotReferenced) {
            if (st.clientPoolFrames[s] != 0ULL) {
                st.activePageBackend->zeroizeIpcBuffer(st.clientPoolFrames[s]);
            }
            st.clientSlotInUse[s] = false;
        }
    }
}

/// @brief Return true when any online CPU or live thread still references `pml4`.
/// @param pml4 Physical root `PML4` address to check.
/// @return True when `pml4` is still actively referenced.
bool isPml4StillReferencedUnlocked(uint64_t pml4) noexcept
{
    KernelState& st = kernelState();
    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if ((__atomic_load_n(&st.cpuOnline[cpu], __ATOMIC_ACQUIRE) != 0U)
            && (__atomic_load_n(&st.cpuActiveCr3[cpu], __ATOMIC_SEQ_CST) == pml4)) {
            return true;
        }
    }
    const size_t count = st.scheduler.threadCount();
    for (size_t t = 0U; t < count; ++t) {
        const victorios::sched::ThreadControlBlock* thr = st.scheduler.threadAt(t);
        if ((thr != nullptr) && (thr->state != victorios::sched::ThreadState::Unused)
            && (thr->state != victorios::sched::ThreadState::Exited) && (thr->pml4Physical == pml4)) {
            return true;
        }
    }
    return false;
}

/// @brief Drain unreferenced `pendingDestroyPml4s` entries into `toDestroy`.
/// @param pureActiveCr3 Active CR3 physical root on this CPU.
/// @param toDestroy Output array receiving `PML4` roots safe to destroy.
/// @param destroyCount In/out count of roots collected into `toDestroy`.
/// @param stillPending In/out flag set true when any queued `PML4` remains in use.
void collectReclaimablePml4sUnlocked(
    uint64_t pureActiveCr3, uint64_t* toDestroy, size_t& destroyCount, bool& stillPending) noexcept
{
    KernelState& st = kernelState();
    if (st.activePageBackend == nullptr) {
        return;
    }
    const size_t count = st.scheduler.threadCount();
    for (size_t i = 0U; i < kMaxPendingDestroyPml4s; ++i) {
        const uint64_t pml4 = st.pendingDestroyPml4s[i];
        if ((pml4 == 0ULL) || (pml4 == pureActiveCr3)) {
            continue;
        }
        if (isPml4StillReferencedUnlocked(pml4)) {
            stillPending = true;
            continue;
        }
        for (size_t t = 0U; t < count; ++t) {
            victorios::sched::ThreadControlBlock* thr = st.scheduler.threadAt(t);
            if ((thr != nullptr) && (thr->pml4Physical == pml4)) {
                thr->pml4Physical = 0ULL;
            }
        }
        toDestroy[destroyCount++] = pml4;
        st.pendingDestroyPml4s[i] = 0ULL;
    }
}

/// @brief Release signal table slots no longer referenced by any live user thread.
void reclaimUnusedSignalTablesUnlocked() noexcept
{
    KernelState& st    = kernelState();
    const size_t count = st.scheduler.threadCount();
    for (uint32_t s = 0U; s < static_cast<uint32_t>(kMaxSignalTables); ++s) {
        if (!st.signalTableUsed[s]) {
            continue;
        }
        bool sigInUse = false;
        for (size_t t = 0U; t < count; ++t) {
            const victorios::sched::ThreadControlBlock* thr = st.scheduler.threadAt(t);
            if ((thr != nullptr) && thr->isUser && (thr->state != victorios::sched::ThreadState::Unused)
                && (thr->state != victorios::sched::ThreadState::Exited) && (thr->signalTableIdx == s)) {
                sigInUse = true;
                break;
            }
        }
        if (!sigInUse) {
            st.signalTableUsed[s] = false;
        }
    }
}

/// @brief Check `RLIMIT_AS` and `MCL_FUTURE` limits and reserve a virtual base when `virtBase` is zero.
/// @param cur Active Ring-3 thread requesting the mapping.
/// @param alignedBytes Page-aligned byte length of the mapping.
/// @param virtBase In/out requested or allocated virtual base address.
/// @return Zero on success, or negative kernel errno.
int64_t reserveUserMappingRange(
    victorios::sched::ThreadControlBlock* cur, uint64_t alignedBytes, uint64_t& virtBase) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
    if (cur->signalTableIdx < kMaxSignalTables) {
        const victorios::mm::ProcessVmLimits limits {
            .mappedBytes   = st.processMappedBytes[cur->signalTableIdx],
            .rlimitAs      = st.processRlimitAs[cur->signalTableIdx],
            .rlimitMemlock = st.processRlimitMemlock[cur->signalTableIdx],
            .mlockFuture   = st.processMlockFuture[cur->signalTableIdx],
        };
        const int64_t limitErr = victorios::mm::checkVmResourceLimits(limits, alignedBytes);
        if (limitErr != 0LL) {
            return limitErr;
        }
        const int64_t bumpErr = victorios::mm::reserveMmapBumpAddress(
            st.processNextMmapAddr[cur->signalTableIdx], alignedBytes, virtBase);
        if (bumpErr != 0LL) {
            return bumpErr;
        }
        cur->nextMmapAddr = st.processNextMmapAddr[cur->signalTableIdx];
        return 0LL;
    }
    return victorios::mm::reserveMmapBumpAddress(cur->nextMmapAddr, alignedBytes, virtBase);
}

/// @brief Retain physical frames from `virtBase` for `VmCreateSharedCap`.
/// @param cur Active Ring-3 thread owning the source mapping.
/// @param virtBase Starting page-aligned virtual address.
/// @param pageCount Number of 4 kB pages to retain.
/// @param frames Scratch buffer receiving retained physical addresses.
/// @return Zero on success, or negative kernel errno after rollback.
int64_t retainSharedCapPages(
    const victorios::sched::ThreadControlBlock* cur, uint64_t virtBase, uint64_t pageCount, uint64_t* frames) noexcept
{
    KernelState& st = kernelState();
    size_t retained = 0U;
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    for (size_t i = 0U; i < static_cast<size_t>(pageCount); ++i) {
        uint64_t phys           = 0ULL;
        uint64_t flags          = 0ULL;
        const uint64_t pageVirt = virtBase + static_cast<uint64_t>(i) * victorios::mm::kPageSize4K;
        if (!mapper.translate(cur->pml4Physical, pageVirt, phys, flags)
            || ((flags & victorios::mm::kFlagPresent) == 0ULL) || ((flags & victorios::mm::kFlagUser) == 0ULL)
            || ((flags & victorios::mm::kFlagCow) != 0ULL)) {
            for (size_t r = 0U; r < retained; ++r) {
                (void)st.activePageBackend->freeFrame(frames[r]);
            }
            return victorios::abi::kErrFault;
        }
        if (!st.activePageBackend->retainFrame(phys)) {
            for (size_t r = 0U; r < retained; ++r) {
                (void)st.activePageBackend->freeFrame(frames[r]);
            }
            return victorios::abi::kErrNoMem;
        }
        frames[retained++] = phys;
    }
    return 0LL;
}

/// @brief Handle `SyscallNumber::VmCreateSharedCap` for the current Ring-3 thread.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
[[gnu::noinline]] int64_t handleVmCreateSharedCap(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (cur->rootCNode == nullptr) || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    const uint64_t virtBase  = frame->arg0;
    const uint64_t pageCount = frame->arg1;
    const int64_t argErr
        = victorios::mm::validateVmCreateSharedCapArgs(cur->rootCNode, virtBase, pageCount, frame->arg2);
    if (argErr != 0LL) {
        return argErr;
    }
    const uint32_t dstCapSlot = static_cast<uint32_t>(frame->arg2);
    const uint64_t savedIrq   = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    const uint32_t cpuIdx   = currentCpuId();
    uint64_t* frames        = kernelBss().sharedCapScratchFrames[cpuIdx < victorios::smp::kMaxSmpCpus ? cpuIdx : 0U];
    const int64_t retainErr = retainSharedCapPages(cur, virtBase, pageCount, frames);
    if (retainErr != 0LL) {
        return retainErr;
    }
    uint64_t objectId = 0ULL;
    bool created      = false;
    {
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        created = st.sharedRegions.createFromPages(frames, static_cast<size_t>(pageCount), objectId);
    }
    if (!created) {
        for (size_t r = 0U; r < static_cast<size_t>(pageCount); ++r) {
            (void)st.activePageBackend->freeFrame(frames[r]);
        }
        return victorios::abi::kErrNoMem;
    }
    const victorios::ipc::Capability cap {
        .kind     = victorios::ipc::CapabilityKind::MemoryFrame,
        .rights   = victorios::ipc::CapabilityRights { victorios::ipc::kRightAll },
        .objectId = objectId,
        .badge    = 0ULL,
    };
    if (!cur->rootCNode->insert(dstCapSlot, cap)) {
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        (void)st.sharedRegions.destroy(objectId, *st.activePageBackend);
        return victorios::abi::kErrInvalidArg;
    }
    return 0LL;
}

/// @brief Copy and retain shared region physical frames starting at `pageOffset`.
/// @param objectId Shared region object identifier.
/// @param pageOffset Starting page index within the region.
/// @param copiedPages Scratch buffer receiving retained physical addresses.
/// @param outAvailPages Output number of retained frames.
/// @return Zero on success, or negative kernel errno.
int64_t copyAndRetainSharedRegion(
    uint64_t objectId, uint64_t pageOffset, uint64_t* copiedPages, size_t& outAvailPages) noexcept
{
    KernelState& st = kernelState();
    outAvailPages   = 0U;
    size_t retained = 0U;
    victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
    const victorios::mm::SharedRegion<>* region = st.sharedRegions.find(objectId);
    if (region == nullptr) {
        return victorios::abi::kErrBadCap;
    }
    if (pageOffset > region->pageCount) {
        return victorios::abi::kErrInvalidArg;
    }
    const size_t availPages = region->pageCount - static_cast<size_t>(pageOffset);
    for (size_t i = 0U; i < availPages; ++i) {
        const uint64_t phys = region->pages[static_cast<size_t>(pageOffset) + i];
        if (!st.activePageBackend->retainFrame(phys)) {
            for (size_t r = 0U; r < retained; ++r) {
                (void)st.activePageBackend->freeFrame(copiedPages[r]);
            }
            return victorios::abi::kErrNoMem;
        }
        copiedPages[retained++] = phys;
    }
    outAvailPages = retained;
    return 0LL;
}

/// @brief Shared-frame mapping context passed into `mapSharedPagesAndAccount`.
struct SharedMapContext {
    /// @brief Calling Ring-3 thread receiving the mapping.
    victorios::sched::ThreadControlBlock* cur;
    /// @brief Validated mapping size, offset, rights, and protection request.
    victorios::mm::VmMapSharedRequest req;
    /// @brief Retained physical frame pointers copied from the shared object.
    uint64_t* copiedPages;
    /// @brief Number of retained entries in `copiedPages`.
    size_t availPages;
    /// @brief True when the capability grants write access.
    bool capWritable;
};

/// @brief Reserve, map, account, and locally flush a shared-frame Ring-3 mapping.
/// @param ctx Bundled thread, request, and retained page list.
/// @param virtBase Requested or hint virtual base address.
/// @return Mapped virtual base on success, or negative kernel errno.
int64_t mapSharedPagesAndAccount(const SharedMapContext& ctx, uint64_t virtBase) noexcept
{
    KernelState& st             = kernelState();
    const uint64_t alignedBytes = ctx.req.alignedBytes;
    const int64_t reserveErr    = reserveUserMappingRange(ctx.cur, alignedBytes, virtBase);
    if (reserveErr != 0LL) {
        return reserveErr;
    }
    if (ctx.req.protBits == 0ULL) {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(ctx.cur->pml4Physical));
        broadcastTlbShootdownRange(ctx.cur->pml4Physical, virtBase, ctx.req.pageCount);
        return static_cast<int64_t>(virtBase);
    }
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    bool mapped = false;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(ctx.cur->pml4Physical));
        const victorios::mm::SharedPhysArraySpec arraySpec { virtBase, ctx.copiedPages,
            static_cast<uint64_t>(ctx.availPages), ctx.req.pageCount, (ctx.req.protBits & 2ULL) != 0ULL,
            (ctx.req.protBits & 4ULL) != 0ULL, ctx.capWritable };
        mapped = userSpace.mapSharedPhysArray(ctx.cur->pml4Physical, arraySpec,
            [&](uint64_t pageVirt) noexcept { broadcastTlbShootdownRange(ctx.cur->pml4Physical, pageVirt, 1ULL); });
    }
    if (!mapped) {
        return victorios::abi::kErrNoMem;
    }
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        if (ctx.cur->signalTableIdx < kMaxSignalTables) {
            st.processMappedBytes[ctx.cur->signalTableIdx] += alignedBytes;
        }
    }
    for (uint64_t off = 0ULL; off < alignedBytes; off += victorios::mm::kPageSize4K) {
        asm volatile("invlpg (%0)" : : "r"(virtBase + off) : "memory");
    }
    return static_cast<int64_t>(virtBase);
}

/// @brief Handle `SyscallNumber::VmMapShared` for the current Ring-3 thread.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @return Mapped virtual base on success, or negative kernel errno.
[[gnu::noinline]] int64_t handleVmMapShared(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (cur->rootCNode == nullptr) || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    victorios::mm::VmMapSharedRequest req { };
    const int64_t parseErr = victorios::mm::parseVmMapSharedArgs(frame->arg2, frame->arg3, req);
    if (parseErr != 0LL) {
        return parseErr;
    }
    int64_t capErr                        = victorios::abi::kErrBadCap;
    const victorios::ipc::Capability* cap = victorios::ipc::resolveCapability(
        cur->rootCNode, frame->arg1, victorios::ipc::CapabilityKind::MemoryFrame, req.neededRights, capErr);
    if (cap == nullptr) {
        return capErr;
    }

    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    const uint32_t cpuIdx = currentCpuId();
    uint64_t* const copiedPages
        = kernelBss().sharedCapScratchFrames[cpuIdx < victorios::smp::kMaxSmpCpus ? cpuIdx : 0U];
    size_t availPages     = 0U;
    const int64_t copyErr = copyAndRetainSharedRegion(cap->objectId, req.pageOffset, copiedPages, availPages);
    if (copyErr != 0LL) {
        return copyErr;
    }
    victorios::types::ScopeExit releaseRefs([&]() noexcept {
        for (size_t r = 0U; r < availPages; ++r) {
            (void)st.activePageBackend->freeFrame(copiedPages[r]);
        }
    });

    const SharedMapContext mapCtx { cur, req, copiedPages, availPages, cap->hasRights(victorios::ipc::kRightWrite) };
    return mapSharedPagesAndAccount(mapCtx, frame->arg0);
}

/// @brief Copy a `SharedFrame` descriptor from `objectTable` by `objectId`.
/// @param objectId Target shared frame identifier.
/// @param outFrame Output frame descriptor copy.
/// @return True when the frame was found.
bool lookupSharedFrameCopy(uint64_t objectId, victorios::ipc::SharedFrame& outFrame) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
    const victorios::ipc::SharedFrame* shared = st.objectTable.findFrame(objectId);
    if (shared == nullptr) {
        return false;
    }
    outFrame = *shared;
    return true;
}

/// @brief Handle `SyscallNumber::MapFrame` for the current Ring-3 thread.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleMapFrame(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || (cur->rootCNode == nullptr) || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    const bool writable = (frame->arg2 != 0ULL);
    const uint32_t needed
        = writable ? (victorios::ipc::kRightRead | victorios::ipc::kRightWrite) : victorios::ipc::kRightRead;
    int64_t capErr                        = victorios::abi::kErrBadCap;
    const victorios::ipc::Capability* cap = victorios::ipc::resolveCapability(
        cur->rootCNode, frame->arg0, victorios::ipc::CapabilityKind::MemoryFrame, needed, capErr);
    if (cap == nullptr) {
        return capErr;
    }
    victorios::ipc::SharedFrame sharedCopy { };
    if (!lookupSharedFrameCopy(cap->objectId, sharedCopy)) {
        return victorios::abi::kErrBadCap;
    }
    if (victorios::mm::isProtectedVdsoAddress(frame->arg1)) {
        return victorios::abi::kErrPermission;
    }
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    const victorios::mm::SharedRegionSpec spec { frame->arg1, sharedCopy.physicalAddress, sharedCopy.sizeBytes,
        writable, sharedCopy.cacheDisable };
    if (!userSpace.mapSharedRegion(cur->pml4Physical, spec)) {
        return victorios::abi::kErrInvalidArg;
    }
    const uint64_t endOff
        = (sharedCopy.sizeBytes + victorios::mm::kPageSize4K - 1ULL) & ~(victorios::mm::kPageSize4K - 1ULL);
    for (uint64_t off = 0ULL; off < endOff; off += victorios::mm::kPageSize4K) {
        asm volatile("invlpg (%0)" : : "r"(frame->arg1 + off) : "memory");
    }
    return 0LL;
}

/// @brief Handle `SyscallNumber::UnmapFrame` for the current Ring-3 thread.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleUnmapFrame(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    if (victorios::mm::isProtectedVdsoAddress(frame->arg0)) {
        return victorios::abi::kErrPermission;
    }
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    if (!userSpace.unmapSharedFrame(cur->pml4Physical, frame->arg0)) {
        return victorios::abi::kErrInvalidArg;
    }
    broadcastTlbShootdownRange(cur->pml4Physical, frame->arg0, 1ULL);
    return 0LL;
}

/// @brief Handle `SyscallNumber::VmMap` for anonymous user mappings.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @return Mapped virtual base on success, or negative kernel errno.
int64_t handleVmMap(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    if (!victorios::sys::isValidVmMapRequest(frame->arg1, frame->arg2, victorios::abi::kMaxExecImageBytes * 16ULL)) {
        return victorios::abi::kErrInvalidArg;
    }
    const bool writable   = (frame->arg2 & 2ULL) != 0ULL;
    const bool executable = (frame->arg2 & 4ULL) != 0ULL;
    const uint64_t alignedBytes
        = (frame->arg1 + victorios::mm::kPageSize4K - 1ULL) & ~(victorios::mm::kPageSize4K - 1ULL);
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
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    uint64_t unmappedPages = 0ULL;
    bool ok                = false;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        ok = userSpace.unmapAnonymousRegionRange(
            cur->pml4Physical, frame->arg0, frame->arg1,
            [&](uint64_t vaStart, uint64_t pages) noexcept {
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

/// @brief Handle `SyscallNumber::VmSetFileVma` recording a file-backed VMA entry.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleVmSetFileVma(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (cur == nullptr) {
        return victorios::abi::kErrBadCap;
    }
    return victorios::mm::registerFileBackedVma(*cur, frame->arg0, frame->arg1, frame->arg2);
}

/// @brief Handle `SyscallNumber::SetMlockFuture` toggling `MCL_FUTURE` for the caller process.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleSetMlockFuture(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser || (cur->signalTableIdx >= kMaxSignalTables)) {
        return victorios::abi::kErrInvalidArg;
    }
    victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
    kernelState().processMlockFuture[cur->signalTableIdx] = frame->arg0 != 0ULL;
    return 0LL;
}

/// @brief Handle `SyscallNumber::MemInfo` writing total and free memory byte counts to Ring 3.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleMemInfo(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrInvalidArg;
    }
    if (frame->arg0 == 0ULL) {
        return 0LL;
    }
    if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg0, 2U * sizeof(uint64_t))) {
        return victorios::abi::kErrFault;
    }
    const uint64_t out[2] {
        static_cast<uint64_t>(st.activePageBackend->allocator->totalFrames()) * victorios::mm::kPageSize4K,
        static_cast<uint64_t>(st.activePageBackend->allocator->freeFrames()) * victorios::mm::kPageSize4K,
    };
    return copyToUser(frame->arg0, out, sizeof(out)) ? 0LL : victorios::abi::kErrFault;
}

/// @brief Verify one user virtual page `pageVirt` is mapped writable, resolving `CoW` or stack growth.
/// @param pml4Phys Physical root `PML4` address.
/// @param pageVirt 4 kB-aligned Ring-3 virtual page address.
/// @return True when `pageVirt` is present and writable.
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
    if ((framePhys == 0ULL)
        || !mapper.mapPage4K(pml4Phys, pageVirt, framePhys,
            victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute)) {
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
    const uint64_t phys = st.activePageBackend->allocateZeroedFrame();
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    if ((phys != 0ULL)
        && mapper.mapPage4K(cur->pml4Physical, pageVirt, phys,
            victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute)) {
        asm volatile("invlpg (%0)" : : "r"(pageVirt) : "memory");
        return true;
    }
    return false;
}

/// @brief Deliver `SIGSEGV` or `SIGBUS` for an unresolved Ring-3 page fault.
/// @param cur Active user thread.
/// @param frame Saved interrupt frame.
/// @param cr2 Faulting virtual address.
void deliverUserPageFaultSignal(
    victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame, uint64_t cr2) noexcept
{
    KernelState& st                            = kernelState();
    const victorios::mm::PageFaultSignal pfSig = victorios::mm::classifyUserPageFault(*cur, cr2, frame->errorCode);
    victorios::sys::PendingSigInfo faultInfo { };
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

} // namespace

/// @brief Map the permanent read-only `vDSO` clock page into `userPml4Phys`.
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
bool loadUserU32(uint64_t uAddr, uint32_t& outVal) noexcept
{
    if (!victorios::abi::isCanonicalUserAddress(uAddr)
        || (sizeof(uint32_t) > (victorios::mm::kUserCanonicalLimit - uAddr))) {
        return false;
    }
    return userLoadU32Asm(addrToConstPtr<uint32_t>(uAddr), &outVal, static_cast<uint64_t>(g_smapEnabled)) != 0ULL;
}

/// @brief Queue a user `PML4` for deferred reclamation (caller holds `signalLock`).
void enqueueDestroyPml4Unlocked(uint64_t pml4) noexcept
{
    KernelState& st = kernelState();
    if ((pml4 == 0ULL) || (pml4 == st.kernelPml4Phys)) {
        return;
    }
    invalidatePcidCache(pml4);
    for (size_t i = 0U; i < kMaxPendingDestroyPml4s; ++i) {
        if (st.pendingDestroyPml4s[i] == pml4) {
            return;
        }
    }
    for (size_t i = 0U; i < kMaxPendingDestroyPml4s; ++i) {
        if (st.pendingDestroyPml4s[i] == 0ULL) {
            st.pendingDestroyPml4s[i] = pml4;
            __atomic_fetch_add(&st.reclaimEpoch, 1ULL, __ATOMIC_RELEASE);
            return;
        }
    }
}

/// @brief Queue a user `PML4` for deferred reclamation under `signalLock`.
void enqueueDestroyPml4(uint64_t pml4) noexcept
{
    victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
    enqueueDestroyPml4Unlocked(pml4);
}

/// @brief Reclaim deferred user address spaces no longer referenced by any active thread.
void reclaimPendingAddressSpaces() noexcept
{
    KernelState& st      = kernelState();
    const uint64_t epoch = __atomic_load_n(&st.reclaimEpoch, __ATOMIC_ACQUIRE);
    if (epoch == __atomic_load_n(&st.reclaimedEpoch, __ATOMIC_ACQUIRE)) {
        return;
    }
    uint64_t activeCr3 = 0ULL;
    asm volatile("mov %%cr3, %0" : "=r"(activeCr3));
    const uint64_t pureActiveCr3 = activeCr3 & ~0xFFFULL & ~(1ULL << 63U);
    uint64_t toDestroy[kMaxPendingDestroyPml4s] { };
    size_t destroyCount = 0U;
    bool stillPending   = false;
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const victorios::sched::ThreadControlBlock* cur = st.scheduler.currentThreadForCpu(currentCpuId());
        reclaimExitedThreadSlotsUnlocked(cur);
        reclaimUnusedClientSlotsUnlocked();
        collectReclaimablePml4sUnlocked(pureActiveCr3, toDestroy, destroyCount, stillPending);
        reclaimUnusedSignalTablesUnlocked();
        if (!stillPending) {
            __atomic_store_n(&st.reclaimedEpoch, epoch, __ATOMIC_RELEASE);
        }
    }
    if (st.activePageBackend == nullptr) {
        return;
    }
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    for (size_t i = 0U; i < destroyCount; ++i) {
        (void)userSpace.destroyUserSpace(toDestroy[i]);
    }
}

/// @brief Verify that `[addr, addr + size)` is user-mapped (and optionally writable) in `pml4Phys`.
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

namespace {

/// @brief Dispatch secondary memory-limit and info syscalls.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when handled.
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
    case victorios::abi::SyscallNumber::QueryVirtPhys:
        outRet = victorios::abi::kErrPermission;
        return true;
    default:
        return false;
    }
}

} // namespace

/// @brief Dispatch virtual memory, frame mapping, and resource-limit syscalls.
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

/// @brief Resolve a `#PF` exception including `userCopy` fixups, `CoW`, and stack demand paging.
bool handlePageFaultInterrupt(victorios::arch::x86_64::InterruptFrame* frame) noexcept
{
    if (tryFixupUserCopyFault(frame)) {
        return true;
    }
    uint64_t cr2 = 0ULL;
    asm volatile("mov %%cr2, %0" : "=r"(cr2));
    if (((frame->cs & 3ULL) == 3ULL) || ((frame->rflags & (1ULL << 9U)) != 0ULL)) {
        asm volatile("sti" : : : "memory");
    }
    victorios::sched::ThreadControlBlock* cur = kernelState().scheduler.currentThreadForCpu(currentCpuId());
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
