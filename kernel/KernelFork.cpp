#include "KernelDeclarations.hpp"

/// @brief Kernel process fork cloning and Ring-3 thread spawn orchestration.
namespace victorios::kernel {

/// @brief Reserve one client IPC pool slot and one fork thread slot under `signalLock`.
/// @param outSlot Output client pool slot index.
/// @param outForkIdx Output fork thread table index.
/// @return True when both slots were reserved cleanly.
/// @satisfies VICTORIOS-ELF-001-15
bool reserveForkSlots(uint32_t& outSlot, size_t& outForkIdx) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
    outSlot    = 0U;
    outForkIdx = kMaxForkThreads;
    for (uint32_t s = 1U; s < static_cast<uint32_t>(kMaxClientPoolSlots); ++s) {
        if (!st.clientSlotInUse[s] && (st.clientPoolFrames[s] != 0ULL)) {
            outSlot               = s;
            st.clientSlotInUse[s] = true;
            break;
        }
    }
    if (outSlot == 0U) {
        return false;
    }
    for (size_t i = 0U; i < kMaxForkThreads; ++i) {
        if (!st.forkSlotUsed[i]) {
            st.forkSlotUsed[i]               = true;
            st.forkThreads[i]                = victorios::sched::ThreadControlBlock {};
            st.forkThreads[i].clientSlot     = outSlot;
            st.forkThreads[i].signalTableIdx = static_cast<uint32_t>(kMaxSignalTables);
            outForkIdx                       = i;
            return true;
        }
    }
    st.clientSlotInUse[outSlot] = false;
    return false;
}

/// @brief Assign initial CPU affinity for a forked or spawned user thread.
/// @return Target logical CPU index.
/// @satisfies VICTORIOS-ELF-001-15
uint32_t chooseUserThreadAffinity() noexcept
{
    KernelState& st         = kernelState();
    const bool apSched      = (__atomic_load_n(&st.apSchedulingEnabled, __ATOMIC_ACQUIRE) != 0U);
    const uint32_t online   = __atomic_load_n(&st.onlineCpuCount, __ATOMIC_ACQUIRE);
    const size_t cpu0Count  = (apSched && (online > 1U)) ? st.scheduler.cpuQueueCount(0U) : 0U;
    const uint32_t curCpu   = (apSched && (online > 1U)) ? currentCpuId() : 0U;
    const uint32_t rrTicket = (apSched && (online > 1U) && !((cpu0Count == 0U) && (curCpu == 0U)))
        ? __atomic_fetch_add(&st.nextUserCpuRr, 1U, __ATOMIC_RELAXED)
        : 0U;
    return victorios::elf::selectUserThreadAffinityCpu(apSched, online, cpu0Count, curCpu, rrTicket);
}

/// @brief Clone parent signal table and resource limits into `child` under `signalLock`.
/// @param cur Parent thread.
/// @param child Child thread being initialised.
/// @return True when a signal table slot was allocated and cloned cleanly.
/// @satisfies VICTORIOS-ELF-001-15
bool inheritForkSignalAndLimits(
    const victorios::sched::ThreadControlBlock* cur, victorios::sched::ThreadControlBlock& child) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
    child.signalTableIdx = allocateSignalTableUnlocked();
    if (child.signalTableIdx >= kMaxSignalTables) {
        return false;
    }
    if (cur->signalTableIdx < kMaxSignalTables) {
        st.signalTables[child.signalTableIdx] = st.signalTables[cur->signalTableIdx];
        for (size_t w = 0U; w < victorios::sys::kItimerCount; ++w) {
            st.signalTables[child.signalTableIdx].setItimer(victorios::sys::ProcessSignalTable::ItimerSpec { w });
        }
        st.signalTables[child.signalTableIdx].clearPending();
        st.processNextMmapAddr[child.signalTableIdx]     = st.processNextMmapAddr[cur->signalTableIdx];
        st.processRlimitAs[child.signalTableIdx]         = st.processRlimitAs[cur->signalTableIdx];
        st.processRlimitAsMax[child.signalTableIdx]      = st.processRlimitAsMax[cur->signalTableIdx];
        st.processRlimitMemlock[child.signalTableIdx]    = st.processRlimitMemlock[cur->signalTableIdx];
        st.processRlimitMemlockMax[child.signalTableIdx] = st.processRlimitMemlockMax[cur->signalTableIdx];
        st.processMappedBytes[child.signalTableIdx]      = st.processMappedBytes[cur->signalTableIdx];
        st.processMlockFuture[child.signalTableIdx]      = st.processMlockFuture[cur->signalTableIdx];
        child.nextMmapAddr                               = st.processNextMmapAddr[child.signalTableIdx];
    }
    return true;
}

/// @brief Snapshot parent FPU state and copy it into `child`.
/// @param cur Parent thread.
/// @param child Child thread receiving copied FPU state.
/// @satisfies VICTORIOS-ELF-001-15
void cloneParentFpuState(
    victorios::sched::ThreadControlBlock* cur, victorios::sched::ThreadControlBlock& child) noexcept
{
    KernelState& st      = kernelState();
    const uint32_t cpuId = currentCpuId();
    if (__atomic_load_n(&st.cpuFpuOwner[cpuId], __ATOMIC_ACQUIRE) == cur) {
        clearCr0Ts();
        asm volatile("fxsave64 %0" : "=m"(cur->fxState) : : "memory");
        __atomic_store_n(&cur->hasFxState, true, __ATOMIC_RELEASE);
    } else if (!__atomic_load_n(&cur->hasFxState, __ATOMIC_ACQUIRE)) {
        victorios::mm::zeroizeFxState(cur->fxState);
        __atomic_store_n(&cur->hasFxState, true, __ATOMIC_RELEASE);
    }
    // else: intentionally unhandled
    __builtin_memcpy(child.fxState, cur->fxState, sizeof(child.fxState));
    __atomic_store_n(&child.hasFxState, true, __ATOMIC_RELEASE);
}

/// @brief Populate the forked child TCB, clone FPU state, and prepare its kernel stack.
/// @param cur Parent thread.
/// @param frame Saved parent syscall frame.
/// @param forkIdx Reserved fork slot index.
/// @param slot Reserved client IPC pool slot index.
/// @param childPml4 Cloned child `PML4` physical address.
/// @satisfies VICTORIOS-ELF-001-15
void populateForkChildTcb(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    size_t forkIdx, uint32_t slot, uint64_t childPml4) noexcept
{
    KernelState& st               = kernelState();
    KernelBssStorage& bss         = kernelBss();
    const uint64_t stackTop       = bss.forkKernelStacks[forkIdx].top();
    const uint64_t childFrameAddr = (stackTop - sizeof(victorios::abi::SyscallFrame)) & ~0xFULL;

    *addrToPtr<victorios::abi::SyscallFrame>(childFrameAddr) = *frame;

    victorios::sched::ThreadControlBlock& child = st.forkThreads[forkIdx];
    child.tid                                   = __atomic_fetch_add(&st.nextUserTid, 1ULL, __ATOMIC_RELAXED);
    child.tgid                                  = child.tid;
    child.isUser                                = true;
    child.pml4Physical                          = childPml4;
    child.rootCNode                             = &bss.forkCNodes[forkIdx];
    child.parentTid                             = cur->tid;
    child.ipcFramePhys                          = st.clientPoolFrames[slot];
    child.clientSlot                            = slot;
    child.fsBase                                = cur->fsBase;
    child.nextMmapAddr                          = cur->nextMmapAddr;
    child.sigMask                               = cur->sigMask;
    child.schedPolicy                           = cur->schedPolicy;
    child.schedPriority                         = cur->schedPriority;
    for (size_t i = 0U; i < 64U; ++i) {
        child.vmas[i] = cur->vmas[i];
    }
    child.altStackBase  = cur->altStackBase;
    child.altStackSize  = cur->altStackSize;
    child.altStackFlags = cur->altStackFlags;
    inheritPledgeOnFork(cur, child);
    if (!inheritForkSignalAndLimits(cur, child)) {
        child.savedRsp = 0ULL;
        return;
    }
    child.forkFrameAddr  = childFrameAddr;
    child.kernelStackTop = stackTop;
    child.pcid           = victorios::elf::computeForkChildPcid(child.clientSlot);
    cloneParentFpuState(cur, child);
    child.savedRsp = victorios::sched::prepareKernelThreadStack(
        childFrameAddr, funcToAddr(&kernelThreadTrampoline), funcToAddr(&forkChildEntry), ptrToAddr(&child));
    child.affinityCpu = chooseUserThreadAffinity();
}

/// @brief Clone parent address space via `CoW` and map the child IPC buffer, vDSO, and CNode.
/// @param cur Parent thread.
/// @param forkIdx Reserved fork slot index.
/// @param slot Reserved client IPC pool slot index.
/// @return Cloned child `PML4` physical address, or zero on failure.
/// @satisfies VICTORIOS-ELF-001-15
uint64_t setupForkChildAddressSpace(
    const victorios::sched::ThreadControlBlock* cur, size_t forkIdx, uint32_t slot) noexcept
{
    KernelState& st = kernelState();
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    uint64_t childPml4 = 0ULL;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        childPml4 = edacPrepareAddressSpaceForForkLocked(cur->pml4Physical)
            ? userSpace.cloneUserSpaceCow(cur->pml4Physical, st.kernelPml4Phys, victorios::ipc::kClientPosixBufAddr)
            : 0ULL;
        if (childPml4 != 0ULL) {
            if (__atomic_load_n(&st.onlineCpuCount, __ATOMIC_ACQUIRE) > 1U) {
                broadcastTlbShootdownRange(cur->pml4Physical, 0ULL, 0ULL);
            } else {
                loadCr3AndTrack(cur->pml4Physical, cur->pcid, true);
            }
        }
    }
    if (childPml4 == 0ULL) {
        return 0ULL;
    }
    __atomic_fetch_add(&st.cowForkCount, 1ULL, __ATOMIC_RELAXED);
    const victorios::mm::SharedRegionSpec ipcSpec { victorios::ipc::kClientPosixBufAddr, st.clientPoolFrames[slot],
        sizeof(victorios::ipc::SharedIpcBuffer), true, false };
    const victorios::ipc::Capability epCap { victorios::ipc::CapabilityKind::Endpoint,
        victorios::ipc::CapabilityRights { victorios::ipc::kRightWrite }, st.posixEpIdGlobal,
        0x100ULL + static_cast<uint64_t>(slot) };
    const victorios::ipc::Capability memCap { victorios::ipc::CapabilityKind::MemoryFrame,
        victorios::ipc::CapabilityRights { victorios::ipc::kRightRead | victorios::ipc::kRightWrite },
        st.clientPoolFrameIds[slot], 0ULL };
    KernelBssStorage& bss   = kernelBss();
    bss.forkCNodes[forkIdx] = victorios::ipc::CNode {};
    if (!userSpace.mapSharedRegion(childPml4, ipcSpec) || !mapVdsoIntoUserSpace(userSpace, childPml4)
        || !bss.forkCNodes[forkIdx].insert(1U, epCap) || !bss.forkCNodes[forkIdx].insert(2U, memCap)) {
        (void)userSpace.destroyUserSpace(childPml4);
        return 0ULL;
    }
    return childPml4;
}

/// @brief Populate a dynamic `ProcSpawn` thread control block in `spawnedThreads[idx]`.
/// @param cur Parent thread.
/// @param frame Saved syscall register frame.
/// @param idx Reserved spawned thread slot index.
/// @satisfies VICTORIOS-ELF-001-15
void populateSpawnedChildTcb(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, size_t idx) noexcept
{
    KernelState& st                             = kernelState();
    victorios::sched::ThreadControlBlock& child = st.spawnedThreads[idx];
    child                                       = victorios::sched::ThreadControlBlock {};
    child.tid                                   = __atomic_fetch_add(&st.nextUserTid, 1ULL, __ATOMIC_RELAXED);
    child.tgid                                  = cur->tgid != victorios::sched::kInvalidTid ? cur->tgid : cur->tid;
    child.isUser                                = true;
    child.isSpawnedWorker                       = true;
    child.pml4Physical                          = cur->pml4Physical;
    child.rootCNode                             = cur->rootCNode;
    child.ipcFramePhys                          = cur->ipcFramePhys;
    child.clientSlot                            = cur->clientSlot;
    child.fsBase                                = frame->arg2;
    child.sigMask                               = cur->sigMask;
    child.signalTableIdx                        = cur->signalTableIdx;
    for (size_t i = 0U; i < 64U; ++i) {
        child.vmas[i] = cur->vmas[i];
    }
    child.schedPolicy       = cur->schedPolicy;
    child.schedPriority     = cur->schedPriority;
    child.edacStepCount     = 0U;
    child.edacStepUserHadTf = false;
    inheritPledgeOnFork(cur, child);
    child.altStackFlags  = victorios::sys::kAltStackDisable;
    child.userEntry      = frame->arg0;
    child.userStackTop   = frame->arg1;
    child.kernelStackTop = kernelBss().spawnedKernelStacks[idx].top();
    child.savedRsp       = victorios::sched::prepareKernelThreadStack(
        child.kernelStackTop, funcToAddr(&kernelThreadTrampoline), funcToAddr(&userThreadEntry), ptrToAddr(&child));
    const uint32_t online = __atomic_load_n(&st.onlineCpuCount, __ATOMIC_ACQUIRE);
    child.pcid            = cur->pcid;
    if (cur->isProtectedServer && !cur->pinToBsp) {
        child.isProtectedServer = true;
        child.pinToBsp          = false;
        child.affinityCpu       = online > 0U ? (static_cast<uint32_t>(frame->arg3) % online) : 0U;
    } else {
        child.affinityCpu = chooseUserThreadAffinity();
    }
}

/// @brief Add a populated forked child thread to the scheduler or destroy its address space on failure.
/// @param child Populated child thread control block.
/// @param childPml4 Newly allocated child `PML4` physical address.
/// @return `0` on success, `kErrAgain` on signal table exhaustion, or `kErrNoMem` on scheduler failure.
/// @satisfies VICTORIOS-ELF-001-15
static int64_t commitForkChildThread(victorios::sched::ThreadControlBlock& child, uint64_t childPml4) noexcept
{
    KernelState& st = kernelState();
    bool added      = false;
    if ((child.signalTableIdx < kMaxSignalTables) && (child.savedRsp != 0ULL)) {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        added = st.scheduler.addThread(&child);
    }
    if (!added) {
        const bool sigExhausted = (child.signalTableIdx >= kMaxSignalTables);
        if (!sigExhausted) {
            victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
            st.signalTableUsed[child.signalTableIdx] = false;
            child.signalTableIdx                     = static_cast<uint32_t>(kMaxSignalTables);
        }
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
        (void)userSpace.destroyUserSpace(childPml4);
        return sigExhausted ? victorios::abi::kErrAgain : victorios::abi::kErrNoMem;
    }
    return 0LL;
}

/// @brief Execute `SyscallNumber::ForkProcess` cloning the current user process via `CoW`.
/// @satisfies VICTORIOS-ELF-001-15
int64_t handleForkProcess(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (st.activePageBackend == nullptr) || (st.posixEpIdGlobal == 0ULL)) {
        return victorios::abi::kErrBadCap;
    }
    reclaimPendingAddressSpaces();
    uint32_t slot  = 0U;
    size_t forkIdx = kMaxForkThreads;
    if (!reserveForkSlots(slot, forkIdx)) {
        return victorios::abi::kErrAgain;
    }
    bool committed = false;
    victorios::types::ScopeExit slotCleanup([&]() noexcept {
        if (!committed) {
            victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
            st.forkThreads[forkIdx].clientSlot     = 0U;
            st.forkThreads[forkIdx].signalTableIdx = static_cast<uint32_t>(kMaxSignalTables);
            st.forkSlotUsed[forkIdx]               = false;
            st.clientSlotInUse[slot]               = false;
        }
    });
    st.activePageBackend->zeroizeIpcBuffer(st.clientPoolFrames[slot]);
    if ((frame->arg0 != 0ULL) && !copyToUserObj(frame->arg0, slot)) {
        return victorios::abi::kErrFault;
    }
    const uint64_t childPml4 = setupForkChildAddressSpace(cur, forkIdx, slot);
    if (childPml4 == 0ULL) {
        return victorios::abi::kErrNoMem;
    }
    populateForkChildTcb(cur, frame, forkIdx, slot, childPml4);
    const int64_t commitRc = commitForkChildThread(st.forkThreads[forkIdx], childPml4);
    if (commitRc != 0LL) {
        return commitRc;
    }
    committed = true;
    kickIdleCpuForThread(&st.forkThreads[forkIdx]);
    return static_cast<int64_t>(st.forkThreads[forkIdx].tid);
}

/// @brief Execute `SyscallNumber::ProcSpawn` creating a new Ring-3 child thread.
/// @satisfies VICTORIOS-ELF-001-15
int64_t handleProcSpawn(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr)
        || !victorios::elf::validateProcSpawnArgs(cur->isUser, frame->arg0, frame->arg1, frame->arg2)) {
        return victorios::abi::kErrFault;
    }
    reclaimPendingAddressSpaces();
    KernelState& st = kernelState();
    size_t idx      = kMaxSpawnedUserThreads;
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        for (size_t i = 0U; i < kMaxSpawnedUserThreads; ++i) {
            if (!st.spawnedSlotUsed[i]) {
                st.spawnedSlotUsed[i]      = true;
                st.spawnedThreads[i].state = victorios::sched::ThreadState::Unused;
                idx                        = i;
                break;
            }
        }
    }
    if (idx == kMaxSpawnedUserThreads) {
        return victorios::abi::kErrNoMem;
    }
    populateSpawnedChildTcb(cur, frame, idx);
    bool added = false;
    if (st.spawnedThreads[idx].savedRsp != 0ULL) {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        added = st.scheduler.addThread(&st.spawnedThreads[idx]);
    }
    if (!added) {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        st.spawnedSlotUsed[idx] = false;
        return victorios::abi::kErrNoMem;
    }
    kickIdleCpuForThread(&st.spawnedThreads[idx]);
    return static_cast<int64_t>(st.spawnedThreads[idx].tid);
}

} // namespace victorios::kernel
