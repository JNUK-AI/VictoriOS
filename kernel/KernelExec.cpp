#include "KernelInternal.hpp"

namespace victorios::kernel {

namespace {

/// @brief Copy a null-terminated array of canonical Ring-3 strings into kernel storage.
/// @param arrayAddr Ring-3 pointer to `const char* const*` array.
/// @param storage Destination 2D character storage.
/// @param views Output string views referencing `storage`.
/// @param maxCount Maximum entry count fitting inside `storage`.
/// @param outCount Output number of copied strings.
/// @return True when `arrayAddr` is null or copied cleanly.
bool copyUserStringArray(uint64_t arrayAddr, char storage[][kMaxExecStrLen], victorios::types::StringView* views,
    size_t maxCount, size_t& outCount) noexcept
{
    outCount = 0U;
    if (arrayAddr == 0ULL) {
        return true;
    }
    if (!victorios::abi::isCanonicalUserAddress(arrayAddr)) {
        return false;
    }
    for (size_t i = 0U; i < maxCount; ++i) {
        const uint64_t ptrAddr = arrayAddr + static_cast<uint64_t>(i) * sizeof(uint64_t);
        uint64_t strAddr       = 0ULL;
        if (!copyFromUserObj(strAddr, ptrAddr)) {
            return false;
        }
        if (strAddr == 0ULL) {
            return true;
        }
        size_t len = 0U;
        if (!copyUserCString(strAddr, storage[i], kMaxExecStrLen, len)) {
            return false;
        }
        views[i] = victorios::types::StringView(storage[i], len);
        ++outCount;
    }
    return true;
}

/// @brief Arm or clear `pendingSecureExec` `SHA-256` verification for a target thread.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleArmSecureExec(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!isPosixServerThread(cur)) {
        return victorios::abi::kErrPerm;
    }
    uint8_t digest[victorios::sys::kSha256DigestBytes] { };
    if ((frame->arg3 != 0ULL) && !copyFromUser(digest, frame->arg2, sizeof(digest))) {
        return victorios::abi::kErrFault;
    }
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    victorios::sched::ThreadControlBlock* target = st.scheduler.findThread(frame->arg0);
    if ((target == nullptr) || !target->isUser || (target->state == victorios::sched::ThreadState::Exited)) {
        return victorios::abi::kErrSrch;
    }
    victorios::elf::armSecureExecState(*target, frame->arg3 != 0ULL, digest);
    return 0LL;
}

/// @brief Handle privileged `ExecImage` control subcommands (`arg1 >= UINT64_MAX - 2`).
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param outRet Output return value when handled.
/// @return True when `frame->arg1` selected a control subcommand.
bool handleExecControlCommand(const victorios::sched::ThreadControlBlock* cur,
    const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    if (frame->arg1 == UINT64_MAX) {
        outRet = handleArmSecureExec(cur, frame);
        return true;
    }
    if (frame->arg1 == UINT64_MAX - 1ULL) {
        if (!isPosixServerThread(cur)) {
            outRet = victorios::abi::kErrPerm;
            return true;
        }
        victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
        victorios::sched::ThreadControlBlock* target = kernelState().scheduler.findThread(frame->arg0);
        if ((target == nullptr) || !target->isUser) {
            outRet = victorios::abi::kErrSrch;
            return true;
        }
        const bool verified  = target->execVerified;
        target->execVerified = false;
        outRet               = verified ? 1LL : 0LL;
        return true;
    }
    if (frame->arg1 == UINT64_MAX - 2ULL) {
        char pathBuf[256] { };
        size_t pathLen = 0U;
        if (!copyUserCString(frame->arg0, pathBuf, sizeof(pathBuf), pathLen)) {
            outRet = victorios::abi::kErrFault;
            return true;
        }
        victorios::types::Span<const uint8_t> elfSpan { };
        outRet = (resolveTarElfSpan(victorios::types::StringView(pathBuf, pathLen), elfSpan)
                     && (elfSpan.size() == frame->arg2))
            ? 0LL
            : victorios::abi::kErrNoEnt;
        return true;
    }
    return false;
}

/// @brief Outputs of preparing a fresh `ExecImage` address space and System V stack.
struct PreparedExecImage {
    /// @brief New user `PML4` physical address.
    uint64_t newPml4 { 0ULL };
    /// @brief Entry instruction pointer (main executable or dynamic linker).
    uint64_t entryPoint { 0ULL };
    /// @brief Next monotonic mmap cursor above loaded images.
    uint64_t loadCursor { 0ULL };
    /// @brief Initial Ring-3 stack pointer.
    uint64_t initialRsp { 0ULL };
    /// @brief Dynamic linker load bias (`0` for static executables).
    uint64_t interpBias { 0ULL };
    /// @brief Main ELF metadata for `auxv`.
    victorios::mm::ElfLoadInfo elfInfo { };
};

/// @brief Map an 8-page randomised user stack and return the top page physical frame.
/// @param pageBackend Active physical page backend.
/// @param pml4 Target user `PML4` physical address.
/// @param stackTop Randomised exclusive stack top virtual address.
/// @param outTopPhys Output physical frame of the highest stack page.
/// @return True when all stack pages mapped cleanly.
bool mapExecUserStack(KernelPageBackend& pageBackend, uint64_t pml4, uint64_t stackTop, uint64_t& outTopPhys) noexcept
{
    constexpr size_t kExecStackPages = 8U;
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(pageBackend);
    const uint64_t stackFlags = victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute;
    outTopPhys                = 0ULL;
    for (size_t i = 0U; i < kExecStackPages; ++i) {
        const uint64_t pageVirt  = stackTop - static_cast<uint64_t>(kExecStackPages - i) * victorios::mm::kPageSize4K;
        const uint64_t framePhys = pageBackend.allocateZeroedFrame();
        if ((framePhys == 0ULL) || !mapper.mapPage4K(pml4, pageVirt, framePhys, stackFlags)) {
            return false;
        }
        if (i + 1U == kExecStackPages) {
            outTopPhys = framePhys;
        }
    }
    return true;
}

/// @brief Load the `PT_INTERP` dynamic linker image when `interpSpan` is non-empty.
/// @param userSpace Target `UserAddressSpace` helper.
/// @param newPml4 New user `PML4` physical address.
/// @param interpSpan Null-terminated interpreter path slice from main ELF.
/// @param loadCursor In/out mmap cursor updated past the interpreter.
/// @param outInterpInfo Output interpreter ELF load info.
/// @return Zero on success, or negative kernel errno.
int64_t loadExecInterpreter(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, uint64_t newPml4,
    victorios::types::Span<const uint8_t> interpSpan, uint64_t& loadCursor,
    victorios::mm::ElfLoadInfo& outInterpInfo) noexcept
{
    if (interpSpan.empty()) {
        return 0LL;
    }
    const size_t pathLen = interpSpan.size() - 1U;
    if (pathLen >= 256U) {
        return victorios::abi::kErrNoEnt;
    }
    const char* pathData = static_cast<const char*>(static_cast<const void*>(interpSpan.data()));
    victorios::types::Span<const uint8_t> interpElf { };
    if (!resolveTarElfSpan(victorios::types::StringView(pathData, pathLen), interpElf)) {
        return victorios::abi::kErrNoEnt;
    }
    uint16_t interpType = victorios::elf::kObjectTypeExec;
    if (victorios::elf::Elf64Parser::readObjectType(interpElf, interpType) != victorios::elf::ParseError::Ok) {
        return victorios::abi::kErrNoExec;
    }
    KernelState& st           = kernelState();
    const uint64_t interpBias = (interpType == victorios::elf::kObjectTypeDyn) ? loadCursor : 0ULL;
    const victorios::mm::ElfLoadOptions opts { interpBias, &kernelBss().ramdiskElfRoCache, st.zeroPagePhys };
    if (!userSpace.loadElf64WithInfo(newPml4, interpElf, outInterpInfo, opts)) {
        return victorios::abi::kErrNoExec;
    }
    if (interpBias != 0ULL) {
        loadCursor = loadCursor + outInterpInfo.spanSize;
    }
    return 0LL;
}

/// @brief Verify `pendingSecureExec` `SHA-256` digest on `cur` and clear pending state.
/// @param cur Active thread.
/// @param needSecureDigest True when digest was computed.
/// @param actualDigest Computed `SHA-256` digest of the ELF image.
/// @return True when `AT_SECURE` must be set to 1.
bool consumeSecureExecDigest(victorios::sched::ThreadControlBlock* cur, bool needSecureDigest,
    const victorios::sys::Sha256Digest& actualDigest) noexcept
{
    victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
    return victorios::elf::consumeSecureExecState(*cur, needSecureDigest, actualDigest);
}

/// @brief Resolve the ELF64 payload span for `ExecImage` from ramdisk or Ring-3 buffer.
/// @param frame Saved syscall register frame.
/// @param outSpan Output ELF64 byte span.
/// @param outFromRamdisk Output true when resolved from `ramdiskTarSpan`.
/// @return Zero on success, or negative kernel errno.
int64_t resolveExecPayload(const victorios::abi::SyscallFrame* frame, victorios::types::Span<const uint8_t>& outSpan,
    bool& outFromRamdisk) noexcept
{
    KernelBssStorage& bss = kernelBss();
    outFromRamdisk        = (frame->arg1 == 0ULL);
    if (outFromRamdisk) {
        char pathBuf[256] { };
        size_t pathLen = 0U;
        if (!copyUserCString(frame->arg0, pathBuf, sizeof(pathBuf), pathLen)) {
            return victorios::abi::kErrFault;
        }
        return resolveTarElfSpan(victorios::types::StringView(pathBuf, pathLen), outSpan) ? 0LL
                                                                                          : victorios::abi::kErrNoEnt;
    }
    if (!victorios::abi::isValidUserRange(frame->arg0, frame->arg1, victorios::abi::kMaxExecImageBytes)
        || !copyFromUser(bss.execElfBuf, frame->arg0, static_cast<size_t>(frame->arg1))) {
        return victorios::abi::kErrFault;
    }
    outSpan = victorios::types::Span<const uint8_t>(bss.execElfBuf, static_cast<size_t>(frame->arg1));
    return 0LL;
}

/// @brief Load main ELF and optional dynamic linker into `out.newPml4`.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param elfSpan Main ELF64 byte span.
/// @param mainFromRamdisk True when loaded from immutable ramdisk tar.
/// @param out In/out prepared image metadata.
/// @return Zero on success, or negative kernel errno.
int64_t loadExecImages(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    victorios::types::Span<const uint8_t> elfSpan, bool mainFromRamdisk, PreparedExecImage& out) noexcept
{
    KernelState& st     = kernelState();
    uint16_t objectType = victorios::elf::kObjectTypeExec;
    victorios::types::Span<const uint8_t> interpSpan { };
    if ((victorios::elf::Elf64Parser::readObjectType(elfSpan, objectType) != victorios::elf::ParseError::Ok)
        || (victorios::elf::Elf64Parser::extractInterpSpan(elfSpan, interpSpan) != victorios::elf::ParseError::Ok)) {
        return victorios::abi::kErrNoExec;
    }
    out.loadCursor          = randomizeMmapBase();
    const uint64_t mainBias = (objectType == victorios::elf::kObjectTypeDyn) ? out.loadCursor : 0ULL;
    const victorios::mm::ElfLoadOptions mainOpts { mainBias, mainFromRamdisk ? &kernelBss().ramdiskElfRoCache : nullptr,
        st.zeroPagePhys };
    if (!userSpace.loadElf64WithInfo(out.newPml4, elfSpan, out.elfInfo, mainOpts)) {
        return victorios::abi::kErrNoExec;
    }
    if (mainBias != 0ULL) {
        out.loadCursor = victorios::elf::computeExecLoadCursor(mainBias, out.elfInfo.spanSize, kernelRandomU64());
    }
    out.entryPoint = out.elfInfo.entryAddress;
    if (!interpSpan.empty()) {
        victorios::mm::ElfLoadInfo interpInfo { };
        const int64_t interpErr = loadExecInterpreter(userSpace, out.newPml4, interpSpan, out.loadCursor, interpInfo);
        if (interpErr != 0LL) {
            return interpErr;
        }
        out.entryPoint = interpInfo.entryAddress;
        out.interpBias = interpInfo.loadBias;
    }
    return 0LL;
}

/// @brief Build the System V stack, IPC buffer, and vDSO mappings inside `out.newPml4`.
/// @param cur Active thread invoking `ExecImage`.
/// @param argvSpan Copied `argv` string views.
/// @param envpSpan Copied `envp` string views.
/// @param isSecureExec True when `AT_SECURE` must be set to 1.
/// @param out In/out prepared image metadata.
/// @return True when all stack and shared mappings succeeded.
bool finalizeExecStackAndRegions(const victorios::sched::ThreadControlBlock* cur,
    victorios::types::Span<const victorios::types::StringView> argvSpan,
    victorios::types::Span<const victorios::types::StringView> envpSpan, bool isSecureExec,
    PreparedExecImage& out) noexcept
{
    KernelState& st            = kernelState();
    const uint64_t stackTop    = randomizeUserStackTop();
    uint64_t topStackFramePhys = 0ULL;
    if (!mapExecUserStack(*st.activePageBackend, out.newPml4, stackTop, topStackFramePhys)) {
        return false;
    }
    uint8_t* topVirt = static_cast<uint8_t*>(st.activePageBackend->physToVirt(topStackFramePhys));
    victorios::elf::AuxEntry auxv[victorios::elf::kMaxExecAuxEntries] { };
    const size_t auxvCount = victorios::elf::buildExecAuxVector(out.elfInfo, out.interpBias, isSecureExec, auxv);
    uint8_t atRandom[16] { };
    (void)kernelRandomBytes(atRandom, sizeof(atRandom));
    const bool stackOk = (topVirt != nullptr)
        && victorios::elf::UserStackBuilder::build(
            victorios::elf::UserStackRequest {
                .stackBuf     = victorios::types::Span<uint8_t>(topVirt, victorios::mm::kPageSize4K),
                .stackTopVirt = stackTop,
                .argv         = argvSpan,
                .envp         = envpSpan,
                .auxv         = victorios::types::Span<const victorios::elf::AuxEntry>(auxv, auxvCount),
                .randomBytes  = victorios::types::Span<const uint8_t>(atRandom, sizeof(atRandom)),
            },
            out.initialRsp);
    victorios::mm::zeroizeBytes(atRandom, sizeof(atRandom));
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    const victorios::mm::SharedRegionSpec ipcSpec { victorios::ipc::kClientPosixBufAddr, cur->ipcFramePhys,
        sizeof(victorios::ipc::SharedIpcBuffer), true, false };
    return stackOk && ((cur->ipcFramePhys == 0ULL) || userSpace.mapSharedRegion(out.newPml4, ipcSpec))
        && mapVdsoIntoUserSpace(userSpace, out.newPml4);
}

/// @brief Optionally compute the `SHA-256` digest of `elfSpan` when `cur->pendingSecureExec` is armed.
/// @param cur Active caller thread.
/// @param elfSpan ELF64 image span.
/// @param outDigest Output `SHA-256` digest.
/// @return True when `pendingSecureExec` was armed and `outDigest` was computed.
bool maybeComputeExecDigest(const victorios::sched::ThreadControlBlock* cur,
    victorios::types::Span<const uint8_t> elfSpan, victorios::sys::Sha256Digest& outDigest) noexcept
{
    bool needDigest = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
        needDigest = cur->pendingSecureExec;
    }
    if (needDigest) {
        victorios::sys::Sha256::compute(elfSpan.data(), elfSpan.size(), outDigest);
    }
    return needDigest;
}

/// @brief Construct the new `ExecImage` address space under `execLock`.
/// @param cur Active thread invoking `ExecImage`.
/// @param frame Saved syscall register frame.
/// @param out Output prepared address space and entry state.
/// @return Zero on success, or negative kernel errno.
int64_t prepareExecAddressSpace(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    PreparedExecImage& out) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard execGuard(st.execLock);
    victorios::types::Span<const uint8_t> elfSpan { };
    bool mainFromRamdisk = false;
    const int64_t payErr = resolveExecPayload(frame, elfSpan, mainFromRamdisk);
    if (payErr != 0LL) {
        return payErr;
    }
    static char argvBuf[kMaxExecArgs][kMaxExecStrLen];
    static char envpBuf[kMaxExecArgs][kMaxExecStrLen];
    victorios::types::StringView argvViews[kMaxExecArgs] { };
    victorios::types::StringView envpViews[kMaxExecArgs] { };
    size_t argc = 0U;
    size_t envc = 0U;
    if (!copyUserStringArray(frame->arg2, argvBuf, argvViews, kMaxExecArgs, argc)
        || !copyUserStringArray(frame->arg3, envpBuf, envpViews, kMaxExecArgs, envc)) {
        return victorios::abi::kErrFault;
    }
    victorios::sys::Sha256Digest actualDigest { };
    const bool needSecureDigest = maybeComputeExecDigest(cur, elfSpan, actualDigest);
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    out.newPml4 = userSpace.create(st.kernelPml4Phys);
    if (out.newPml4 == 0ULL) {
        return victorios::abi::kErrNoMem;
    }
    const int64_t loadErr = loadExecImages(userSpace, elfSpan, mainFromRamdisk, out);
    if (loadErr != 0LL) {
        (void)userSpace.destroyUserSpace(out.newPml4);
        return loadErr;
    }
    const bool isSecureExec = consumeSecureExecDigest(cur, needSecureDigest, actualDigest);
    if (!finalizeExecStackAndRegions(cur, victorios::types::Span<const victorios::types::StringView>(argvViews, argc),
            victorios::types::Span<const victorios::types::StringView>(envpViews, envc), isSecureExec, out)) {
        (void)userSpace.destroyUserSpace(out.newPml4);
        return victorios::abi::kErrNoMem;
    }
    return 0LL;
}

/// @brief Reclaim exited dynamic `ProcSpawn` sibling slots matching `leaderTid`.
/// @param cur Surviving thread.
/// @param leaderTid Thread-group leader identifier.
void reclaimExecSpawnedSiblingsUnlocked(const victorios::sched::ThreadControlBlock* cur, uint64_t leaderTid) noexcept
{
    KernelState& st = kernelState();
    for (size_t j = 0U; j < kMaxSpawnedUserThreads; ++j) {
        if (!st.spawnedSlotUsed[j] || (&st.spawnedThreads[j] == cur)
            || (st.spawnedThreads[j].state != victorios::sched::ThreadState::Exited)
            || (__atomic_load_n(&st.spawnedThreads[j].onCpu, __ATOMIC_ACQUIRE) != 0U)) {
            continue;
        }
        const uint64_t sLeader = st.spawnedThreads[j].tgid != victorios::sched::kInvalidTid ? st.spawnedThreads[j].tgid
                                                                                            : st.spawnedThreads[j].tid;
        if (sLeader == leaderTid) {
            (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.spawnedThreads[j]);
            (void)st.scheduler.removeExitedThread(st.spawnedThreads[j].tid);
            st.spawnedSlotUsed[j] = false;
        }
    }
}

/// @brief Stop sibling threads sharing `cur`'s thread group or `oldPml4` during `ExecImage`.
/// @param cur Surviving thread performing `ExecImage`.
/// @param oldPml4 Previous `PML4` physical address.
/// @return True when at least one sibling thread was terminated.
bool terminateExecSiblingsUnlocked(const victorios::sched::ThreadControlBlock* cur, uint64_t oldPml4) noexcept
{
    KernelState& st          = kernelState();
    bool killedSibling       = false;
    const uint64_t leaderTid = cur->tgid != victorios::sched::kInvalidTid ? cur->tgid : cur->tid;
    const size_t count       = st.scheduler.threadCount();
    for (size_t i = 0U; i < count; ++i) {
        victorios::sched::ThreadControlBlock* t = st.scheduler.threadAt(i);
        if ((t == nullptr) || (t == cur) || !t->isUser || (t->state == victorios::sched::ThreadState::Unused)) {
            continue;
        }
        const uint64_t tLeader = t->tgid != victorios::sched::kInvalidTid ? t->tgid : t->tid;
        if ((tLeader == leaderTid) || ((oldPml4 != 0ULL) && (t->pml4Physical == oldPml4))) {
            t->exitCode          = 0LL;
            t->state             = victorios::sched::ThreadState::Exited;
            t->futexKey          = 0ULL;
            t->waitingIrq        = false;
            t->waitingSigWait    = false;
            t->sleepDeadlineTick = 0ULL;
            t->pml4Physical      = 0ULL;
            (void)st.objectTable.unlinkThreadFromAllEndpoints(t);
            killedSibling = true;
        }
    }
    reclaimExecSpawnedSiblingsUnlocked(cur, leaderTid);
    return killedSibling;
}

/// @brief Commit the prepared `ExecImage` state onto `cur` under `signalLock` + `ipcLock` + `schedLock`.
/// @param cur Active caller thread.
/// @param prepared Prepared address space and entry points.
/// @param oldPml4 Previous `PML4` physical address.
/// @return True when sibling threads were terminated.
bool commitExecState(
    victorios::sched::ThreadControlBlock* cur, const PreparedExecImage& prepared, uint64_t oldPml4) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
    victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    const bool killedSibling = terminateExecSiblingsUnlocked(cur, oldPml4);
    cur->pml4Physical        = prepared.newPml4;
    cur->tgid                = cur->tid;
    cur->isSpawnedWorker     = false;
    cur->userEntry           = prepared.entryPoint;
    cur->userStackTop        = prepared.initialRsp;
    cur->fsBase              = 0ULL;
    cur->nextMmapAddr        = prepared.loadCursor;
    cur->hasFxState          = false;
    cur->altStackBase        = 0ULL;
    cur->altStackSize        = 0ULL;
    cur->altStackFlags       = victorios::sys::kAltStackDisable;
    if (cur->signalTableIdx < kMaxSignalTables) {
        st.signalTables[cur->signalTableIdx].resetForExec();
        st.processNextMmapAddr[cur->signalTableIdx] = prepared.loadCursor;
    }
    if ((oldPml4 != 0ULL) && (oldPml4 != st.kernelPml4Phys)) {
        enqueueDestroyPml4Unlocked(oldPml4);
    }
    return killedSibling;
}

/// @brief Reset hardware `FPU`/`SSE` state on the executing CPU for `cur` after `ExecImage`.
/// @param cur Active thread entering the new executable.
void resetFpuForExec(victorios::sched::ThreadControlBlock* cur) noexcept
{
    KernelState& st                             = kernelState();
    const uint32_t cpuId                        = currentCpuId();
    victorios::sched::ThreadControlBlock* owner = __atomic_load_n(&st.cpuFpuOwner[cpuId], __ATOMIC_ACQUIRE);
    clearCr0Ts();
    if ((owner != nullptr) && (owner != cur) && owner->isUser) {
        asm volatile("fxsave64 %0" : "=m"(owner->fxState));
        owner->hasFxState  = true;
        owner->fpuOwnerCpu = static_cast<signed char>(-1);
    }
    victorios::mm::zeroizeFxState(cur->fxState);
    asm volatile("fxrstor64 %0" : : "m"(cur->fxState));
    cur->fpuOwnerCpu = static_cast<int8_t>(cpuId);
    __atomic_store_n(&st.cpuFpuOwner[cpuId], cur, __ATOMIC_RELEASE);
}

/// @brief Reserve one client IPC pool slot and one fork thread slot under `signalLock`.
/// @param outSlot Output client pool slot index.
/// @param outForkIdx Output fork thread table index.
/// @return True when both slots were reserved cleanly.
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
            st.forkSlotUsed[i] = true;
            outForkIdx         = i;
            return true;
        }
    }
    st.clientSlotInUse[outSlot] = false;
    return false;
}

/// @brief Assign initial CPU affinity for a forked or spawned user thread.
/// @return Target logical CPU index.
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
void inheritForkSignalAndLimits(
    const victorios::sched::ThreadControlBlock* cur, victorios::sched::ThreadControlBlock& child) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
    child.signalTableIdx = allocateSignalTableUnlocked();
    if ((cur->signalTableIdx < kMaxSignalTables) && (child.signalTableIdx < kMaxSignalTables)) {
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
}

/// @brief Snapshot parent FPU state and copy it into `child`.
/// @param cur Parent thread.
/// @param child Child thread receiving copied FPU state.
void cloneParentFpuState(
    victorios::sched::ThreadControlBlock* cur, victorios::sched::ThreadControlBlock& child) noexcept
{
    KernelState& st      = kernelState();
    const uint32_t cpuId = currentCpuId();
    if (__atomic_load_n(&st.cpuFpuOwner[cpuId], __ATOMIC_ACQUIRE) == cur) {
        clearCr0Ts();
        asm volatile("fxsave64 %0" : "=m"(cur->fxState));
        cur->hasFxState = true;
    } else if (!cur->hasFxState) {
        victorios::mm::zeroizeFxState(cur->fxState);
        cur->hasFxState = true;
    }
    // else: intentionally unhandled
    __builtin_memcpy(child.fxState, cur->fxState, sizeof(child.fxState));
    child.hasFxState = true;
}

/// @brief Populate the forked child TCB, clone FPU state, and prepare its kernel stack.
/// @param cur Parent thread.
/// @param frame Saved parent syscall frame.
/// @param forkIdx Reserved fork slot index.
/// @param slot Reserved client IPC pool slot index.
/// @param childPml4 Cloned child `PML4` physical address.
void populateForkChildTcb(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    size_t forkIdx, uint32_t slot, uint64_t childPml4) noexcept
{
    KernelState& st               = kernelState();
    KernelBssStorage& bss         = kernelBss();
    const uint64_t stackTop       = bss.forkKernelStacks[forkIdx].top();
    const uint64_t childFrameAddr = (stackTop - sizeof(victorios::abi::SyscallFrame)) & ~0xFULL;

    *addrToPtr<victorios::abi::SyscallFrame>(childFrameAddr) = *frame;

    victorios::sched::ThreadControlBlock& child = st.forkThreads[forkIdx];
    child                                       = victorios::sched::ThreadControlBlock { };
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
    inheritForkSignalAndLimits(cur, child);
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
uint64_t setupForkChildAddressSpace(
    const victorios::sched::ThreadControlBlock* cur, size_t forkIdx, uint32_t slot) noexcept
{
    KernelState& st = kernelState();
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    uint64_t childPml4 = 0ULL;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        childPml4
            = userSpace.cloneUserSpaceCow(cur->pml4Physical, st.kernelPml4Phys, victorios::ipc::kClientPosixBufAddr);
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
    bss.forkCNodes[forkIdx] = victorios::ipc::CNode { };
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
void populateSpawnedChildTcb(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, size_t idx) noexcept
{
    KernelState& st                             = kernelState();
    victorios::sched::ThreadControlBlock& child = st.spawnedThreads[idx];
    child                                       = victorios::sched::ThreadControlBlock { };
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
    child.schedPolicy    = cur->schedPolicy;
    child.schedPriority  = cur->schedPriority;
    child.altStackFlags  = victorios::sys::kAltStackDisable;
    child.userEntry      = frame->arg0;
    child.userStackTop   = frame->arg1;
    child.kernelStackTop = kernelBss().spawnedKernelStacks[idx].top();
    child.savedRsp       = victorios::sched::prepareKernelThreadStack(
        child.kernelStackTop, funcToAddr(&kernelThreadTrampoline), funcToAddr(&userThreadEntry), ptrToAddr(&child));
    const uint32_t online = __atomic_load_n(&st.onlineCpuCount, __ATOMIC_ACQUIRE);
    if (cur->isProtectedServer && !cur->pinToBsp) {
        child.isProtectedServer = true;
        child.pinToBsp          = false;
        child.pcid              = cur->pcid;
        child.affinityCpu       = online > 0U ? (static_cast<uint32_t>(frame->arg3) % online) : 0U;
    } else {
        child.affinityCpu = chooseUserThreadAffinity();
    }
}

} // namespace

/// @brief Choose a randomised position-independent executable (`PIE`) load bias for `ET_DYN` images, or zero for
bool computeInitialImageLoadBias(victorios::types::Span<const uint8_t> elfSpan, uint64_t& outBias) noexcept
{
    uint16_t objectType = victorios::elf::kObjectTypeExec;
    if (victorios::elf::Elf64Parser::readObjectType(elfSpan, objectType) != victorios::elf::ParseError::Ok) {
        outBias = 0ULL;
        return false;
    }
    outBias = (objectType == victorios::elf::kObjectTypeDyn) ? randomizeMmapBase() : 0ULL;
    return true;
}

/// @brief Prepare a ThreadControlBlock for an ELF64 module loaded into a fresh Ring-3 space.
bool initUserModuleThread(victorios::sched::ThreadControlBlock& thread,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, const UserModuleInitSpec& spec) noexcept
{
    if ((spec.mod == nullptr) || (spec.cnode == nullptr) || (spec.kernelStackTop == 0ULL)) {
        return false;
    }
    const uint64_t userPml4 = userSpace.create(spec.kernelPml4);
    const victorios::types::Span<const uint8_t> elfSpan(
        addrToConstPtr<uint8_t>(spec.mod->virtualAddress), static_cast<size_t>(spec.mod->sizeBytes));
    uint64_t loadBias = 0ULL;
    victorios::mm::ElfLoadInfo info { };
    if ((userPml4 == 0ULL) || !computeInitialImageLoadBias(elfSpan, loadBias)
        || !userSpace.loadElf64WithInfo(userPml4, elfSpan, info, victorios::mm::ElfLoadOptions { loadBias })
        || !userSpace.mapUserStack(userPml4, victorios::mm::kUserStackTop, 8U)
        || !mapVdsoIntoUserSpace(userSpace, userPml4)) {
        return false;
    }
    thread                = victorios::sched::ThreadControlBlock { };
    thread.tid            = spec.tid;
    thread.tgid           = spec.tid;
    thread.isUser         = true;
    thread.pml4Physical   = userPml4;
    thread.userEntry      = info.entryAddress;
    thread.userStackTop   = victorios::mm::kUserStackTop - 8ULL;
    thread.nextMmapAddr   = loadBias != 0ULL ? (loadBias + info.spanSize + 16ULL * victorios::mm::kPageSize4K) : 0ULL;
    thread.rootCNode      = spec.cnode;
    thread.kernelStackTop = spec.kernelStackTop;
    thread.savedRsp       = victorios::sched::prepareKernelThreadStack(
        thread.kernelStackTop, funcToAddr(&kernelThreadTrampoline), funcToAddr(&userThreadEntry), ptrToAddr(&thread));
    return thread.savedRsp != 0ULL;
}

/// @brief Resolve a ramdisk path to its embedded ELF64 byte span inside `ramdiskTarSpan`.
bool resolveTarElfSpan(victorios::types::StringView rawPath, victorios::types::Span<const uint8_t>& outSpan) noexcept
{
    return victorios::elf::resolveTarElfImage(kernelState().ramdiskTarSpan, rawPath, outSpan);
}

/// @brief Check whether `cur` is the privileged `drv.elf` server thread.
bool isDrvServerThread(const victorios::sched::ThreadControlBlock* cur) noexcept
{
    KernelState& st = kernelState();
    return (cur == &st.m6Threads[0]) || (cur == &st.m5Threads[0]);
}

/// @brief Check whether `cur` is the privileged `posix.elf` server thread.
bool isPosixServerThread(const victorios::sched::ThreadControlBlock* cur) noexcept
{
    if ((cur == nullptr) || !cur->isProtectedServer) {
        return false;
    }
    KernelState& st = kernelState();
    if ((cur == &st.m6Threads[4]) || (cur == &st.m5Threads[4])) {
        return true;
    }
    const uint64_t m6Tid = st.m6Threads[4].tid;
    return (m6Tid != victorios::sched::kInvalidTid) && (cur->tgid == m6Tid)
        && (cur->pml4Physical == st.m6Threads[4].pml4Physical);
}

/// @brief Execute `SyscallNumber::ExecImage` replacing the current process image.
int64_t handleExecImage(victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrBadCap;
    }
    int64_t ctrlRet = 0LL;
    if (handleExecControlCommand(cur, frame, ctrlRet)) {
        return ctrlRet;
    }
    PreparedExecImage prepared { };
    const int64_t prepErr = prepareExecAddressSpace(cur, frame, prepared);
    if (prepErr != 0LL) {
        return prepErr;
    }
    const uint64_t oldPml4   = cur->pml4Physical;
    const bool killedSibling = commitExecState(cur, prepared, oldPml4);
    resetFpuForExec(cur);
    if (killedSibling) {
        kickAllAps();
    }
    writeFsBaseIfNeeded(0ULL);
    switchAddressSpaceIfNeeded(prepared.newPml4, cur->pcid);
    if ((oldPml4 != 0ULL) && (oldPml4 != st.kernelPml4Phys)) {
        broadcastTlbShootdownRange(oldPml4, 0ULL, 0ULL);
    }
    reclaimPendingAddressSpaces();
    victorios::elf::resetExecReturnFrame(*frame, prepared.entryPoint, prepared.initialRsp);
    return 0LL;
}

/// @brief Execute `SyscallNumber::ForkProcess` cloning the current user process via `CoW`.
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
            st.forkSlotUsed[forkIdx] = false;
            st.clientSlotInUse[slot] = false;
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
    bool added = false;
    if (st.forkThreads[forkIdx].savedRsp != 0ULL) {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        added = st.scheduler.addThread(&st.forkThreads[forkIdx]);
    }
    if (!added) {
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
        (void)userSpace.destroyUserSpace(childPml4);
        return victorios::abi::kErrNoMem;
    }
    committed = true;
    kickIdleCpuForThread(&st.forkThreads[forkIdx]);
    return static_cast<int64_t>(st.forkThreads[forkIdx].tid);
}

/// @brief Execute `SyscallNumber::ProcSpawn` creating a new Ring-3 child thread.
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
                st.spawnedSlotUsed[i] = true;
                idx                   = i;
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
