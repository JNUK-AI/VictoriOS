#include "KernelDeclarations.hpp"

/// @brief Frame reclamation, shared-memory capabilities, and address-space teardown.
namespace victorios::kernel {

/// @brief Reclaim exited dynamic `ProcSpawn` thread slots.
/// @param cur Active thread running on the current CPU.
/// @satisfies VICTORIOS-CORE-002-03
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
            if (st.scheduler.removeExitedThread(st.spawnedThreads[i].tid)
                || (st.scheduler.findThread(st.spawnedThreads[i].tid) == nullptr)) {
                st.spawnedThreads[i].state = victorios::sched::ThreadState::Unused;
                st.spawnedSlotUsed[i]      = false;
            }
        }
    }
}

/// @brief Reclaim exited dynamic `ProcSpawn` and orphaned `ForkProcess` thread slots.
/// @param cur Active thread running on the current CPU.
/// @satisfies VICTORIOS-CORE-002-03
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
            if (st.scheduler.removeExitedThread(st.forkThreads[i].tid)
                || (st.scheduler.findThread(st.forkThreads[i].tid) == nullptr)) {
                st.forkThreads[i].state          = victorios::sched::ThreadState::Unused;
                st.forkThreads[i].clientSlot     = 0U;
                st.forkThreads[i].signalTableIdx = static_cast<uint32_t>(kMaxSignalTables);
                st.forkSlotUsed[i]               = false;
            }
        }
    }
}

/// @brief Return true when a live thread or pending fork slot references `slot`.
/// @param st Active global kernel state.
/// @param slot Client IPC pool slot index to check.
/// @return True when `slot` must remain reserved.
/// @satisfies VICTORIOS-MM-002-07
static bool isClientSlotReferencedUnlocked(const KernelState& st, uint32_t slot) noexcept
{
    const size_t tcount = st.scheduler.threadCount();
    for (size_t t = 0U; t < tcount; ++t) {
        const victorios::sched::ThreadControlBlock* thr = st.scheduler.threadAt(t);
        if ((thr != nullptr) && thr->isUser && (thr->state != victorios::sched::ThreadState::Unused)
            && (thr->state != victorios::sched::ThreadState::Exited) && (thr->clientSlot == slot)) {
            return true;
        }
    }
    for (size_t f = 0U; f < kMaxForkThreads; ++f) {
        if (st.forkSlotUsed[f] && (st.forkThreads[f].state == victorios::sched::ThreadState::Unused)
            && (st.forkThreads[f].clientSlot == slot)) {
            return true;
        }
    }
    return false;
}

/// @brief Reclaim unreferenced client IPC pool slots and zero their backing frames.
/// @param st Active global kernel state (caller holds `st.signalLock`).
/// @satisfies VICTORIOS-CORE-002-03
void reclaimUnusedClientSlotsUnlocked(KernelState& st) noexcept VICTORIOS_REQUIRES(st.signalLock)
{
    if (st.activePageBackend == nullptr) {
        return;
    }
    for (uint32_t s = 1U; s < static_cast<uint32_t>(kMaxClientPoolSlots); ++s) {
        if (st.clientSlotInUse[s] && !isClientSlotReferencedUnlocked(st, s)) {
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
/// @satisfies VICTORIOS-CORE-002-03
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
        const bool aliveOrRunning = (thr != nullptr) && (thr->state != victorios::sched::ThreadState::Unused)
            && ((thr->state != victorios::sched::ThreadState::Exited)
                || (__atomic_load_n(&thr->onCpu, __ATOMIC_ACQUIRE) != 0U));
        if (aliveOrRunning && (thr->pml4Physical == pml4)) {
            return true;
        }
    }
    return false;
}

/// @brief Return true when any exited thread is still running on a CPU stack.
/// @return True when deferred reclamation must keep `reclaimedEpoch` unchanged.
/// @satisfies VICTORIOS-CORE-002-03
bool hasExitedThreadOnCpuUnlocked() noexcept
{
    KernelState& st    = kernelState();
    const size_t count = st.scheduler.threadCount();
    for (size_t t = 0U; t < count; ++t) {
        const victorios::sched::ThreadControlBlock* thr = st.scheduler.threadAt(t);
        if ((thr != nullptr) && (thr->state == victorios::sched::ThreadState::Exited)
            && (__atomic_load_n(&thr->onCpu, __ATOMIC_ACQUIRE) != 0U)) {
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
/// @satisfies VICTORIOS-CORE-002-03
void collectReclaimablePml4sUnlocked(
    uint64_t pureActiveCr3, uint64_t* toDestroy, size_t& destroyCount, bool& stillPending) noexcept
{
    KernelState& st = kernelState();
    if (st.activePageBackend == nullptr) {
        return;
    }
    const size_t count = st.scheduler.threadCount();
    if (hasExitedThreadOnCpuUnlocked()) {
        stillPending = true;
    }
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

/// @brief Return true when a live thread or pending fork slot references signal table `idx`.
/// @param st Active global kernel state.
/// @param idx Signal table slot index to check.
/// @return True when `idx` must remain reserved.
/// @satisfies VICTORIOS-MM-002-07
static bool isSignalTableReferencedUnlocked(const KernelState& st, uint32_t idx) noexcept
{
    const size_t count = st.scheduler.threadCount();
    for (size_t t = 0U; t < count; ++t) {
        const victorios::sched::ThreadControlBlock* thr = st.scheduler.threadAt(t);
        if ((thr != nullptr) && thr->isUser && (thr->state != victorios::sched::ThreadState::Unused)
            && (thr->state != victorios::sched::ThreadState::Exited) && (thr->signalTableIdx == idx)) {
            return true;
        }
    }
    for (size_t f = 0U; f < kMaxForkThreads; ++f) {
        if (st.forkSlotUsed[f] && (st.forkThreads[f].state == victorios::sched::ThreadState::Unused)
            && (st.forkThreads[f].signalTableIdx == idx)) {
            return true;
        }
    }
    return false;
}

/// @brief Release signal table slots no longer referenced by any live user thread.
/// @satisfies VICTORIOS-CORE-002-03
void reclaimUnusedSignalTablesUnlocked() noexcept
{
    KernelState& st = kernelState();
    for (uint32_t s = 0U; s < static_cast<uint32_t>(kMaxSignalTables); ++s) {
        if (st.signalTableUsed[s] && !isSignalTableReferencedUnlocked(st, s)) {
            st.signalTableUsed[s] = false;
        }
    }
}

/// @brief Reserve an aligned virtual mapping range under `signalLock`.
/// @satisfies VICTORIOS-MM-002-05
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

/// @brief Validate one source page translation for `VmCreateSharedCap`.
/// @param mapper Page table mapper bound to the active backend.
/// @param pml4Phys Source address-space `PML4` physical address.
/// @param pageVirt Page-aligned virtual address to validate.
/// @param outWritable Output flag reporting whether the page is writable.
/// @return Zero when eligible, or negative kernel errno.
/// @satisfies VICTORIOS-MM-002-05
int64_t validateSharedCapSourcePage(const victorios::mm::PageTableMapper<KernelPageBackend>& mapper, uint64_t pml4Phys,
    uint64_t pageVirt, bool& outWritable) noexcept
{
    uint64_t phys  = 0ULL;
    uint64_t flags = 0ULL;
    if (!mapper.translate(pml4Phys, pageVirt, phys, flags) || ((flags & victorios::mm::kFlagPresent) == 0ULL)
        || ((flags & victorios::mm::kFlagUser) == 0ULL) || ((flags & victorios::mm::kFlagCow) != 0ULL)) {
        return victorios::abi::kErrFault;
    }
    if ((flags & victorios::mm::kFlagShared) != 0ULL) {
        return victorios::abi::kErrPermission;
    }
    outWritable = (flags & victorios::mm::kFlagWritable) != 0ULL;
    if (outWritable && ((flags & victorios::mm::kFlagNoExecute) == 0ULL)) {
        return victorios::abi::kErrPermission;
    }
    return 0LL;
}

/// @brief Retain physical frames from `virtBase` for `VmCreateSharedCap`.
/// @param cur Active Ring-3 thread owning the source mapping.
/// @param virtBase Starting page-aligned virtual address.
/// @param pageCount Number of 4 kB pages to retain.
/// @param frames Scratch buffer receiving retained physical addresses.
/// @param outWritable Output flag true when all validated pages are writable `NX`.
/// @return Zero on success, or negative kernel errno after rollback.
/// @satisfies VICTORIOS-MM-002-05
int64_t retainSharedCapPages(const victorios::sched::ThreadControlBlock* cur, uint64_t virtBase, uint64_t pageCount,
    uint64_t* frames, bool& outWritable) noexcept
{
    KernelState& st = kernelState();
    size_t retained = 0U;
    outWritable     = false;
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
    bool firstWritable = false;
    for (size_t i = 0U; i < static_cast<size_t>(pageCount); ++i) {
        const uint64_t pageVirt = virtBase + (static_cast<uint64_t>(i) * victorios::mm::kPageSize4K);
        bool pageWritable       = false;
        const int64_t err       = validateSharedCapSourcePage(mapper, cur->pml4Physical, pageVirt, pageWritable);
        if (err != 0LL) {
            return err;
        }
        if (i == 0U) {
            firstWritable = pageWritable;
        } else if (pageWritable != firstWritable) {
            return victorios::abi::kErrPermission;
        } else {
            // Consistent writability across pages.
        }
    }
    for (size_t i = 0U; i < static_cast<size_t>(pageCount); ++i) {
        uint64_t phys           = 0ULL;
        uint64_t flags          = 0ULL;
        const uint64_t pageVirt = virtBase + (static_cast<uint64_t>(i) * victorios::mm::kPageSize4K);
        if (!mapper.translate(cur->pml4Physical, pageVirt, phys, flags) || !st.activePageBackend->retainFrame(phys)) {
            for (size_t r = 0U; r < retained; ++r) {
                (void)st.activePageBackend->freeFrame(frames[r]);
            }
            return victorios::abi::kErrNoMem;
        }
        (void)mapper.updateLeaf4KFlags(cur->pml4Physical, pageVirt, phys, flags | victorios::mm::kFlagShared);
        frames[retained++] = phys;
    }
    outWritable = firstWritable;
    return 0LL;
}

/// @brief Register retained frames as a shared region and insert its capability into `dstCapSlot`.
/// @param cur Active Ring-3 thread receiving the new capability.
/// @param frames Retained physical frame addresses.
/// @param pageCount Number of retained frames.
/// @param isWritable True for writable `NX` mappings, false for read-only executable-capable mappings.
/// @param dstCapSlot Destination capability slot index.
/// @return Zero on success, or negative kernel errno after cleanup.
/// @satisfies VICTORIOS-MM-002-05
int64_t insertCreatedSharedCap(victorios::sched::ThreadControlBlock* cur, const uint64_t* frames, uint64_t pageCount,
    bool isWritable, uint32_t dstCapSlot) noexcept
{
    KernelState& st   = kernelState();
    uint64_t objectId = 0ULL;
    bool created      = false;
    {
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        created = st.sharedRegions.createFromPages(frames, static_cast<size_t>(pageCount), objectId, !isWritable);
    }
    if (!created) {
        for (size_t r = 0U; r < static_cast<size_t>(pageCount); ++r) {
            (void)st.activePageBackend->freeFrame(frames[r]);
        }
        return victorios::abi::kErrNoMem;
    }
    const uint32_t capRights
        = isWritable ? victorios::ipc::kRightAll : (victorios::ipc::kRightRead | victorios::ipc::kRightGrant);
    const victorios::ipc::Capability cap {
        .kind     = victorios::ipc::CapabilityKind::MemoryFrame,
        .rights   = victorios::ipc::CapabilityRights { capRights },
        .objectId = objectId,
        .badge    = 0ULL,
    };
    bool inserted = false;
    {
        victorios::smp::ScopedLockGuard cnodeGuard(st.cnodeLock);
        inserted = victorios::ipc::asCNode(cur->rootCNode)->insert(dstCapSlot, cap);
    }
    if (!inserted) {
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        (void)st.sharedRegions.destroy(objectId, *st.activePageBackend);
        return victorios::abi::kErrInvalidArg;
    }
    return 0LL;
}

/// @brief Return the active per-CPU shared-region scratch frame buffer.
/// @param scratchIdx Logical CPU index modulo `kMaxSmpCpus`.
/// @return Pointer to pool-backed or static fallback scratch array.
/// @satisfies VICTORIOS-MM-002-05
uint64_t* activeSharedScratch(uint32_t scratchIdx) noexcept
{
    uint64_t* const dynamicBuf = kernelState().sharedScratchPtrs[scratchIdx];
    return dynamicBuf != nullptr ? dynamicBuf : kernelBss().sharedCapScratchFrames[scratchIdx];
}

/// @brief Reserve boot frame-pointer pools for `256 MB` shared regions with `4 MB` static fallback.
/// @satisfies VICTORIOS-CORE-002-03
void initSharedRegionPool(victorios::mm::PhysicalAllocator& pmm, KernelPageBackend& pageBackend) noexcept
{
    KernelState& st = kernelState();
    for (size_t c = 0U; c < victorios::smp::kMaxSmpCpus; ++c) {
        st.sharedScratchPtrs[c] = kernelBss().sharedCapScratchFrames[c];
    }
    const uint64_t freeBytes    = static_cast<uint64_t>(pmm.freeFrames()) * victorios::mm::kPageSize4K;
    const size_t targetMaxPages = victorios::mm::selectSharedRegionMaxPages(freeBytes);
    if (targetMaxPages <= victorios::mm::kFallbackSharedRegionPages) {
        return;
    }
    constexpr size_t kPoolEntries    = victorios::mm::kDefaultSharedRegionPoolPages;
    constexpr size_t kScratchEntries = victorios::smp::kMaxSmpCpus * victorios::mm::kMaxSharedRegionPages;
    constexpr size_t kTotalBytes     = (kPoolEntries + kScratchEntries) * sizeof(uint64_t);
    constexpr size_t kTotalFrames    = (kTotalBytes + victorios::mm::kPageSize4K - 1U) / victorios::mm::kPageSize4K;
    const uint64_t phys              = pmm.allocateContiguousFrames(kTotalFrames);
    if (phys == 0ULL) {
        return;
    }
    void* const virt = pageBackend.physToVirt(phys);
    if (virt == nullptr) {
        for (size_t i = 0U; i < kTotalFrames; ++i) {
            (void)pageBackend.freeFrame(phys + (static_cast<uint64_t>(i) * victorios::mm::kPageSize4K));
        }
        return;
    }
    memset(virt, 0, kTotalBytes);
    uint64_t* const base = static_cast<uint64_t*>(virt);
    if (!st.sharedRegions.attachPool(base, kPoolEntries, targetMaxPages)) {
        for (size_t i = 0U; i < kTotalFrames; ++i) {
            (void)pageBackend.freeFrame(phys + (static_cast<uint64_t>(i) * victorios::mm::kPageSize4K));
        }
        return;
    }
    uint64_t* const scratchBase = base + kPoolEntries;
    for (size_t c = 0U; c < victorios::smp::kMaxSmpCpus; ++c) {
        st.sharedScratchPtrs[c] = scratchBase + (c * victorios::mm::kMaxSharedRegionPages);
    }
}

/// @brief Handle `SyscallNumber::VmCreateSharedCap` for the current Ring-3 thread.
/// @satisfies VICTORIOS-CORE-002-03
[[gnu::noinline]] int64_t handleVmCreateSharedCap(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (cur->rootCNode == nullptr) || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    const uint64_t virtBase  = frame->arg0;
    const uint64_t pageCount = frame->arg1;
    {
        victorios::smp::ScopedLockGuard cnodeGuard(st.cnodeLock);
        const int64_t argErr
            = victorios::mm::validateVmCreateSharedCapArgsWithLimit(victorios::ipc::asCNode(cur->rootCNode), virtBase,
                pageCount, frame->arg2, static_cast<uint64_t>(st.sharedRegions.maxRegionPages()));
        if (argErr != 0LL) {
            return argErr;
        }
    }
    const uint32_t scratchIdx = currentCpuId() % static_cast<uint32_t>(victorios::smp::kMaxSmpCpus);
    victorios::smp::ScopedLockGuard scratchGuard(st.sharedScratchLocks[scratchIdx]);
    uint64_t* frames        = activeSharedScratch(scratchIdx);
    bool isWritable         = false;
    const int64_t retainErr = retainSharedCapPages(cur, virtBase, pageCount, frames, isWritable);
    if (retainErr != 0LL) {
        return retainErr;
    }
    return insertCreatedSharedCap(cur, frames, pageCount, isWritable, static_cast<uint32_t>(frame->arg2));
}

/// @brief Copy and retain shared region physical frames starting at `pageOffset`.
/// @param objectId Shared region object identifier.
/// @param pageOffset Starting page index within the region.
/// @param copiedPages Scratch buffer receiving retained physical addresses.
/// @param outAvailPages Output number of retained frames.
/// @param outAllowExec Output flag true when read-only mappings permit execute access.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-MM-002-05
int64_t copyAndRetainSharedRegion(
    uint64_t objectId, uint64_t pageOffset, uint64_t* copiedPages, size_t& outAvailPages, bool& outAllowExec) noexcept
{
    KernelState& st = kernelState();
    outAvailPages   = 0U;
    outAllowExec    = false;
    size_t retained = 0U;
    victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
    const victorios::mm::SharedRegion<>* region = st.sharedRegions.find(objectId);
    if (region == nullptr) {
        return victorios::abi::kErrBadCap;
    }
    if (pageOffset > region->pageCount) {
        return victorios::abi::kErrInvalidArg;
    }
    outAllowExec            = region->allowExec;
    const size_t availPages = region->pageCount - static_cast<size_t>(pageOffset);
    if (availPages > st.sharedRegions.maxRegionPages()) {
        return victorios::abi::kErrInvalidArg;
    }
    for (size_t i = 0U; i < availPages; ++i) {
        const uint64_t phys = st.sharedRegions.pageAt(*region, static_cast<size_t>(pageOffset) + i);
        if ((phys == 0ULL) || !st.activePageBackend->retainFrame(phys)) {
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
/// @satisfies VICTORIOS-MM-002-05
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
/// @satisfies VICTORIOS-MM-002-05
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
/// @satisfies VICTORIOS-CORE-002-03
[[gnu::noinline]] int64_t handleVmMapShared(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (cur->rootCNode == nullptr) || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    victorios::mm::VmMapSharedRequest req {};
    const int64_t parseErr = victorios::mm::parseVmMapSharedArgs(frame->arg2, frame->arg3, req);
    if (parseErr != 0LL) {
        return parseErr;
    }
    victorios::ipc::Capability cap {};
    const int64_t capErr = resolveCapabilityCopy(victorios::ipc::asCNode(cur->rootCNode), frame->arg1,
        victorios::ipc::CapabilityKind::MemoryFrame, req.neededRights, cap);
    if (capErr != 0LL) {
        return capErr;
    }

    const uint32_t scratchIdx = currentCpuId() % static_cast<uint32_t>(victorios::smp::kMaxSmpCpus);
    victorios::smp::ScopedLockGuard scratchGuard(st.sharedScratchLocks[scratchIdx]);
    uint64_t* const copiedPages = activeSharedScratch(scratchIdx);
    size_t availPages           = 0U;
    bool allowExec              = false;

    const int64_t copyErr = copyAndRetainSharedRegion(cap.objectId, req.pageOffset, copiedPages, availPages, allowExec);
    if (copyErr != 0LL) {
        return copyErr;
    }
    victorios::types::ScopeExit releaseRefs([&]() noexcept {
        for (size_t r = 0U; r < availPages; ++r) {
            (void)st.activePageBackend->freeFrame(copiedPages[r]);
        }
    });
    if (((req.protBits & 4ULL) != 0ULL) && !allowExec) {
        return victorios::abi::kErrPermission;
    }

    const SharedMapContext mapCtx { cur, req, copiedPages, availPages, cap.hasRights(victorios::ipc::kRightWrite) };
    return mapSharedPagesAndAccount(mapCtx, frame->arg0);
}

/// @brief Copy a `SharedFrame` descriptor from `objectTable` by `objectId`.
/// @param objectId Target shared frame identifier.
/// @param outFrame Output frame descriptor copy.
/// @return True when the frame was found.
/// @satisfies VICTORIOS-MM-002-05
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

/// @brief Map a shared frame capability into the caller address space.
/// @satisfies VICTORIOS-MM-002-05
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
    victorios::ipc::Capability cap {};
    const int64_t capErr = resolveCapabilityCopy(
        victorios::ipc::asCNode(cur->rootCNode), frame->arg0, victorios::ipc::CapabilityKind::MemoryFrame, needed, cap);
    if (capErr != 0LL) {
        return capErr;
    }
    victorios::ipc::SharedFrame sharedCopy {};
    if (!lookupSharedFrameCopy(cap.objectId, sharedCopy)) {
        return victorios::abi::kErrBadCap;
    }
    if (victorios::mm::overlapsProtectedVdso(frame->arg1, sharedCopy.sizeBytes)) {
        return victorios::abi::kErrPermission;
    }
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    const victorios::mm::SharedRegionSpec spec { frame->arg1, sharedCopy.physicalAddress, sharedCopy.sizeBytes,
        writable, sharedCopy.cacheDisable };
    bool mapped = false;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        mapped = userSpace.mapSharedRegion(cur->pml4Physical, spec);
    }
    if (!mapped) {
        return victorios::abi::kErrInvalidArg;
    }
    const uint64_t endOff
        = (sharedCopy.sizeBytes + victorios::mm::kPageSize4K - 1ULL) & ~(victorios::mm::kPageSize4K - 1ULL);
    const uint64_t pages = endOff / victorios::mm::kPageSize4K;
    broadcastTlbShootdownRange(cur->pml4Physical, frame->arg1, pages > 0ULL ? pages : 1ULL);
    return 0LL;
}

/// @brief Unmap a previously mapped frame capability.
/// @satisfies VICTORIOS-MM-002-07
int64_t handleUnmapFrame(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    if (victorios::mm::overlapsProtectedVdso(frame->arg0, victorios::mm::kPageSize4K)) {
        return victorios::abi::kErrPermission;
    }
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    bool unmapped = false;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        unmapped = userSpace.unmapSharedFrame(cur->pml4Physical, frame->arg0);
    }
    if (!unmapped) {
        return victorios::abi::kErrInvalidArg;
    }
    broadcastTlbShootdownRange(cur->pml4Physical, frame->arg0, 1ULL);
    return 0LL;
}

/// @brief Associate a user virtual address range with file-backed metadata.
/// @satisfies VICTORIOS-MM-002-07
int64_t handleVmSetFileVma(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (cur == nullptr) {
        return victorios::abi::kErrBadCap;
    }
    return victorios::mm::registerFileBackedVma(*cur, frame->arg0, frame->arg1, frame->arg2);
}

/// @brief Toggle `mlockall(MCL_FUTURE)` on the calling thread group.
/// @satisfies VICTORIOS-MM-002-07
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

/// @brief Return physical memory usage statistics.
/// @satisfies VICTORIOS-MM-002-07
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

/// @brief Queue a user `PML4` for deferred reclamation (caller holds `signalLock`).
/// @satisfies VICTORIOS-MM-002-07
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
/// @satisfies VICTORIOS-MM-002-07
void enqueueDestroyPml4(uint64_t pml4) noexcept
{
    victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
    enqueueDestroyPml4Unlocked(pml4);
}

/// @brief Reclaim deferred user address spaces no longer referenced by any active thread.
/// @satisfies VICTORIOS-MM-002-07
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
    uint64_t toDestroy[kMaxPendingDestroyPml4s] {};
    size_t destroyCount = 0U;
    bool stillPending   = false;
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const victorios::sched::ThreadControlBlock* cur = st.scheduler.currentThreadForCpu(currentCpuId());
        reclaimExitedThreadSlotsUnlocked(cur);
        reclaimUnusedClientSlotsUnlocked(st);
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
        edacUnregisterAddressSpace(toDestroy[i]);
        (void)userSpace.destroyUserSpace(toDestroy[i]);
    }
    edacDrainPendingMigrations();
}

} // namespace victorios::kernel
