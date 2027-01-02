#include "KernelDeclarations.hpp"
#include "victorios/elf/UserElfLoader.hpp"

namespace victorios::kernel {

/// @brief Copy a null-terminated array of canonical Ring-3 strings into kernel storage.
/// @param arrayAddr Ring-3 pointer to `const char* const*` array.
/// @param storage Destination 2D character storage.
/// @param views Output string views referencing `storage`.
/// @param maxCount Maximum entry count fitting inside `storage`.
/// @param outCount Output number of copied strings.
/// @return True when `arrayAddr` is null or copied cleanly.
/// @satisfies VICTORIOS-ELF-001-13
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
/// @satisfies VICTORIOS-ELF-001-13
int64_t handleArmSecureExec(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!isPosixServerThread(cur)) {
        return victorios::abi::kErrPerm;
    }
    uint8_t digest[victorios::sys::kSha256DigestBytes] {};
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
/// @satisfies VICTORIOS-ELF-001-13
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
        char pathBuf[256] {};
        size_t pathLen = 0U;
        if (!copyUserCString(frame->arg0, pathBuf, sizeof(pathBuf), pathLen)) {
            outRet = victorios::abi::kErrFault;
            return true;
        }
        victorios::types::Span<const uint8_t> elfSpan {};
        outRet = (resolveTarElfSpan(victorios::types::StringView(pathBuf, pathLen), elfSpan)
                     && (elfSpan.size() == frame->arg2))
            ? 0LL
            : victorios::abi::kErrNoEnt;
        return true;
    }
    return false;
}

/// @brief Outputs of preparing a fresh `ExecImage` address space and System V stack.
/// @satisfies VICTORIOS-ELF-001-13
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
    victorios::mm::ElfLoadInfo elfInfo {};
    /// @brief Resolved executable path used for per-program `EDAC` policy lookup.
    char execPath[256] {};
    /// @brief Byte length of `execPath` excluding the null terminator.
    size_t execPathLen { 0U };
};

/// @brief Map an 8-page randomised user stack and return the top page physical frame.
/// @param pageBackend Active physical page backend.
/// @param pml4 Target user `PML4` physical address.
/// @param stackTop Randomised exclusive stack top virtual address.
/// @param outTopPhys Output physical frame of the highest stack page.
/// @return True when all stack pages mapped cleanly.
/// @satisfies VICTORIOS-ELF-001-13
bool mapExecUserStack(KernelPageBackend& pageBackend, uint64_t pml4, uint64_t stackTop, uint64_t& outTopPhys) noexcept
{
    constexpr size_t kExecStackPages = 8U;
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(pageBackend);
    const uint64_t stackFlags = victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute;
    outTopPhys                = 0ULL;
    for (size_t i = 0U; i < kExecStackPages; ++i) {
        const uint64_t pageVirt  = stackTop - static_cast<uint64_t>(kExecStackPages - i) * victorios::mm::kPageSize4K;
        const uint64_t framePhys = pageBackend.allocateZeroedFrame();
        if (framePhys == 0ULL) {
            return false;
        }
        if (!mapper.mapPage4K(pml4, pageVirt, framePhys, stackFlags)) {
            (void)pageBackend.freeFrame(framePhys);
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
/// @satisfies VICTORIOS-ELF-001-13
int64_t loadExecInterpreter(const victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, uint64_t newPml4,
    victorios::types::Span<const uint8_t> interpSpan, uint64_t& loadCursor,
    victorios::mm::ElfLoadInfo& outInterpInfo) noexcept
{
    (void)userSpace;
    if (interpSpan.empty()) {
        return 0LL;
    }
    const size_t pathLen = interpSpan.size() - 1U;
    if (pathLen >= 256U) {
        return victorios::abi::kErrNoEnt;
    }
    const char* pathData = static_cast<const char*>(static_cast<const void*>(interpSpan.data()));
    victorios::types::Span<const uint8_t> interpElf {};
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
    const victorios::elf::UserElfLoader<KernelPageBackend> elfLoader(*st.activePageBackend);
    if (!elfLoader.loadElf64WithInfo(newPml4, interpElf, outInterpInfo, opts)) {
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
/// @satisfies VICTORIOS-ELF-001-13
bool consumeSecureExecDigest(victorios::sched::ThreadControlBlock* cur, bool needSecureDigest,
    const victorios::sys::Sha256Digest& actualDigest) noexcept
{
    victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
    return victorios::elf::consumeSecureExecState(*cur, needSecureDigest, actualDigest);
}

/// @brief Copy a bounded executable path string into `out`.
/// @param dst Destination path buffer.
/// @param cap Capacity of `dst` in bytes.
/// @param src Source path view.
/// @param outLen Receives copied byte length excluding null terminator.
/// @satisfies VICTORIOS-ELF-001-13
static void storeExecPath(char* dst, size_t cap, victorios::types::StringView src, size_t& outLen) noexcept
{
    size_t n = 0U;
    while ((n < src.size()) && ((n + 1U) < cap)) {
        dst[n] = src[n];
        ++n;
    }
    dst[n] = '\0';
    outLen = n;
}

/// @brief Resolve the ELF64 payload span for `ExecImage` from ramdisk or Ring-3 buffer.
/// @param frame Saved syscall register frame.
/// @param outSpan Output ELF64 byte span.
/// @param outFromRamdisk Output true when resolved from `ramdiskTarSpan`.
/// @param out Prepared image descriptor receiving ramdisk path when applicable.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-ELF-001-13
int64_t resolveExecPayload(const victorios::abi::SyscallFrame* frame, victorios::types::Span<const uint8_t>& outSpan,
    bool& outFromRamdisk, PreparedExecImage& out) noexcept
{
    KernelBssStorage& bss = kernelBss();
    outFromRamdisk        = (frame->arg1 == 0ULL);
    if (outFromRamdisk) {
        char pathBuf[256] {};
        size_t pathLen = 0U;
        if (!copyUserCString(frame->arg0, pathBuf, sizeof(pathBuf), pathLen)) {
            return victorios::abi::kErrFault;
        }
        storeExecPath(
            out.execPath, sizeof(out.execPath), victorios::types::StringView(pathBuf, pathLen), out.execPathLen);
        return resolveTarElfSpan(victorios::types::StringView(pathBuf, pathLen), outSpan) ? 0LL
                                                                                          : victorios::abi::kErrNoEnt;
    }
    KernelState& st       = kernelState();
    uint8_t* const dstPtr = (st.execStagingPtr != nullptr) ? st.execStagingPtr : bss.execElfBuf;
    const uint64_t dstCap = (st.execStagingCap >= victorios::abi::kFallbackExecImageBytes)
        ? st.execStagingCap
        : victorios::abi::kFallbackExecImageBytes;
    if (!victorios::abi::isValidUserRange(frame->arg0, frame->arg1, victorios::abi::kMaxExecImageBytes)) {
        return victorios::abi::kErrFault;
    }
    if (frame->arg1 > dstCap) {
        return victorios::abi::kErrNoMem;
    }
    if (!copyFromUser(dstPtr, frame->arg0, static_cast<size_t>(frame->arg1))) {
        return victorios::abi::kErrFault;
    }
    outSpan = victorios::types::Span<const uint8_t>(dstPtr, static_cast<size_t>(frame->arg1));
    return 0LL;
}

/// @brief Load main ELF and optional dynamic linker into `out.newPml4`.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param elfSpan Main ELF64 byte span.
/// @param mainFromRamdisk True when loaded from immutable ramdisk tar.
/// @param out In/out prepared image metadata.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-ELF-001-13
int64_t loadExecImages(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    victorios::types::Span<const uint8_t> elfSpan, bool mainFromRamdisk, PreparedExecImage& out) noexcept
{
    KernelState& st     = kernelState();
    uint16_t objectType = victorios::elf::kObjectTypeExec;
    victorios::types::Span<const uint8_t> interpSpan {};
    if ((victorios::elf::Elf64Parser::readObjectType(elfSpan, objectType) != victorios::elf::ParseError::Ok)
        || (victorios::elf::Elf64Parser::extractInterpSpan(elfSpan, interpSpan) != victorios::elf::ParseError::Ok)) {
        return victorios::abi::kErrNoExec;
    }
    out.loadCursor          = randomizeMmapBase();
    const uint64_t mainBias = (objectType == victorios::elf::kObjectTypeDyn) ? out.loadCursor : 0ULL;
    const victorios::mm::ElfLoadOptions mainOpts { mainBias, mainFromRamdisk ? &kernelBss().ramdiskElfRoCache : nullptr,
        st.zeroPagePhys };
    const victorios::elf::UserElfLoader<KernelPageBackend> elfLoader(*st.activePageBackend);
    if (!elfLoader.loadElf64WithInfo(out.newPml4, elfSpan, out.elfInfo, mainOpts)) {
        return victorios::abi::kErrNoExec;
    }
    if (mainBias != 0ULL) {
        out.loadCursor = victorios::elf::computeExecLoadCursor(mainBias, out.elfInfo.spanSize, kernelRandomU64());
    }
    out.entryPoint = out.elfInfo.entryAddress;
    if (!interpSpan.empty()) {
        victorios::mm::ElfLoadInfo interpInfo {};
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
/// @satisfies VICTORIOS-ELF-001-18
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
    victorios::elf::AuxEntry auxv[victorios::elf::kMaxExecAuxEntries] {};
    const size_t auxvCount = victorios::elf::buildExecAuxVector(out.elfInfo, out.interpBias, isSecureExec, auxv);
    uint8_t atRandom[16] {};
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort entropy fill on fallback path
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
/// @satisfies VICTORIOS-ELF-001-17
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
/// @satisfies VICTORIOS-ELF-001-17
int64_t prepareExecAddressSpace(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    PreparedExecImage& out) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard execGuard(st.execLock);
    victorios::types::Span<const uint8_t> elfSpan {};
    bool mainFromRamdisk = false;
    const int64_t payErr = resolveExecPayload(frame, elfSpan, mainFromRamdisk, out);
    if (payErr != 0LL) {
        return payErr;
    }
    static char argvBuf[kMaxExecArgs][kMaxExecStrLen];
    static char envpBuf[kMaxExecArgs][kMaxExecStrLen];
    victorios::types::ScopeExit wipeExecStrings([]() noexcept {
        victorios::mm::zeroizeBytes(argvBuf, sizeof(argvBuf));
        victorios::mm::zeroizeBytes(envpBuf, sizeof(envpBuf));
    });
    victorios::types::StringView argvViews[kMaxExecArgs] {};
    victorios::types::StringView envpViews[kMaxExecArgs] {};
    size_t argc = 0U;
    size_t envc = 0U;
    if (!copyUserStringArray(frame->arg2, argvBuf, argvViews, kMaxExecArgs, argc)
        || !copyUserStringArray(frame->arg3, envpBuf, envpViews, kMaxExecArgs, envc)) {
        return victorios::abi::kErrFault;
    }
    if ((out.execPathLen == 0U) && (argc > 0U)) {
        storeExecPath(out.execPath, sizeof(out.execPath), argvViews[0], out.execPathLen);
    }
    victorios::sys::Sha256Digest actualDigest {};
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
/// @satisfies VICTORIOS-ELF-001-17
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
            discardFpuOwnerIfMatching(&st.spawnedThreads[j]);
            (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.spawnedThreads[j]);
            if (st.scheduler.removeExitedThread(st.spawnedThreads[j].tid)
                || (st.scheduler.findThread(st.spawnedThreads[j].tid) == nullptr)) {
                st.spawnedThreads[j].state = victorios::sched::ThreadState::Unused;
                st.spawnedSlotUsed[j]      = false;
            }
        }
    }
}

/// @brief Stop sibling threads sharing `cur`'s thread group or `oldPml4` during `ExecImage`.
/// @param cur Surviving thread performing `ExecImage`.
/// @param oldPml4 Previous `PML4` physical address.
/// @return True when at least one sibling thread was terminated.
/// @satisfies VICTORIOS-ELF-001-17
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
/// @satisfies VICTORIOS-ELF-001-17
bool commitExecState(
    victorios::sched::ThreadControlBlock* cur, const PreparedExecImage& prepared, uint64_t oldPml4) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
    victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    if (cur->state == victorios::sched::ThreadState::Exited) {
        return false;
    }
    const bool killedSibling = terminateExecSiblingsUnlocked(cur, oldPml4);
    cur->pml4Physical        = prepared.newPml4;
    cur->tgid                = cur->tid;
    cur->isSpawnedWorker     = false;
    cur->userEntry           = prepared.entryPoint;
    cur->userStackTop        = prepared.initialRsp;
    cur->fsBase              = 0ULL;
    cur->nextMmapAddr        = prepared.loadCursor;
    __atomic_store_n(&cur->hasFxState, false, __ATOMIC_RELEASE);
    cur->altStackBase  = 0ULL;
    cur->altStackSize  = 0ULL;
    cur->altStackDepth = 0U;
    cur->altStackFlags = victorios::sys::kAltStackDisable;
    for (size_t i = 0U; i < (sizeof(cur->vmas) / sizeof(cur->vmas[0])); ++i) {
        cur->vmas[i] = victorios::sched::ThreadControlBlock::VmaEntry {};
    }
    if (cur->signalTableIdx < kMaxSignalTables) {
        st.signalTables[cur->signalTableIdx].resetForExec();
        st.processNextMmapAddr[cur->signalTableIdx] = prepared.loadCursor;
        st.processMappedBytes[cur->signalTableIdx]  = 0ULL;
        st.processMlockFuture[cur->signalTableIdx]  = false;
    }
    if ((oldPml4 != 0ULL) && (oldPml4 != st.kernelPml4Phys)) {
        enqueueDestroyPml4Unlocked(oldPml4);
    }
    return killedSibling;
}

/// @brief Reset hardware `FPU`/`SSE` state on the executing CPU for `cur` after `ExecImage`.
/// @param cur Active thread entering the new executable.
/// @satisfies VICTORIOS-ELF-001-17
void resetFpuForExec(victorios::sched::ThreadControlBlock* cur) noexcept
{
    KernelState& st                             = kernelState();
    const uint32_t cpuId                        = currentCpuId();
    victorios::sched::ThreadControlBlock* owner = __atomic_load_n(&st.cpuFpuOwner[cpuId], __ATOMIC_ACQUIRE);
    clearCr0Ts();
    if ((owner != nullptr) && (owner != cur) && owner->isUser) {
        asm volatile("fxsave64 %0" : "=m"(owner->fxState) : : "memory");
        __atomic_store_n(&owner->hasFxState, true, __ATOMIC_RELEASE);
        __atomic_store_n(&owner->fpuOwnerCpu, static_cast<signed char>(-1), __ATOMIC_RELEASE);
    }
    victorios::mm::zeroizeFxState(cur->fxState);
    asm volatile("fxrstor64 %0" : : "m"(cur->fxState) : "memory");
    __atomic_store_n(&cur->fpuOwnerCpu, static_cast<int8_t>(cpuId), __ATOMIC_RELEASE);
    __atomic_store_n(&st.cpuFpuOwner[cpuId], cur, __ATOMIC_RELEASE);
}

/// @brief Choose a randomised position-independent executable (`PIE`) load bias for `ET_DYN` images, or zero for
/// @satisfies VICTORIOS-ELF-001-17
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
/// @satisfies VICTORIOS-ELF-001-17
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
    victorios::mm::ElfLoadInfo info {};
    const victorios::elf::UserElfLoader<KernelPageBackend> elfLoader(*kernelState().activePageBackend);
    if ((userPml4 == 0ULL) || !computeInitialImageLoadBias(elfSpan, loadBias)
        || !elfLoader.loadElf64WithInfo(userPml4, elfSpan, info, victorios::mm::ElfLoadOptions { loadBias })
        || !userSpace.mapUserStack(userPml4, victorios::mm::kUserStackTop, 8U)
        || !mapVdsoIntoUserSpace(userSpace, userPml4)) {
        return false;
    }
    thread                = victorios::sched::ThreadControlBlock {};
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
/// @satisfies VICTORIOS-ELF-001-17
bool resolveTarElfSpan(victorios::types::StringView rawPath, victorios::types::Span<const uint8_t>& outSpan) noexcept
{
    return victorios::elf::resolveTarElfImage(kernelState().ramdiskTarSpan, rawPath, outSpan);
}

/// @brief Check whether `cur` is the privileged `drv.elf` server thread.
/// @satisfies VICTORIOS-ELF-001-17
bool isDrvServerThread(const victorios::sched::ThreadControlBlock* cur) noexcept
{
    if ((cur == nullptr) || !cur->isProtectedServer) {
        return false;
    }
    KernelState& st = kernelState();
    if (cur == &st.m5Threads[0]) {
        return !isDrvStandbyActive();
    }
    if (!isDrvStandbyActive()) {
        return cur == &st.m6Threads[0];
    }
    const uint8_t activeSlot = activeDrvSlot();
    if (cur != &drvThreadForSlot(activeSlot)) {
        return false;
    }
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    return (st.drvFailover.phase() != victorios::sys::FailoverPhase::RevokingPrimary)
        && (st.drvFailover.activeSlot() == activeSlot);
}

/// @brief Return true when `cur` matches the leader thread or a sibling thread inside `leader`'s space.
/// @param cur Candidate thread control block.
/// @param leader Primary thread control block for a replica slot.
/// @return True when `cur` belongs to `leader`'s process.
/// @satisfies VICTORIOS-ELF-001-18
static bool isThreadInProcess(
    const victorios::sched::ThreadControlBlock* cur, const victorios::sched::ThreadControlBlock& leader) noexcept
{
    if (cur == &leader) {
        return true;
    }
    return (leader.tid != victorios::sched::kInvalidTid) && (cur->tgid == leader.tid)
        && (cur->pml4Physical == leader.pml4Physical) && (cur->pml4Physical != 0ULL);
}

/// @brief Return true when voted `posix.elf` replica `slot` holds active server authority for `curPml4`.
/// @param slot Replica slot index (`0` or `1`).
/// @param curPml4 Calling thread `PML4` physical address.
/// @return True when `slot` is active, or executing an active standby round.
/// @satisfies VICTORIOS-ELF-001-18
static bool isActiveVotedPosixSlot(uint8_t slot, uint64_t curPml4) noexcept
{
    KernelState& st                         = kernelState();
    VotedPosixStorage& p                    = kernelBss().votedPosix;
    victorios::sys::PosixReplicaState state = victorios::sys::PosixReplicaState::Unused;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        state = p.proxy.stateOf(slot);
    }
    if ((state == victorios::sys::PosixReplicaState::Unused)
        || (state == victorios::sys::PosixReplicaState::Quarantined)) {
        return false;
    }
    if ((state == victorios::sys::PosixReplicaState::HotStandby)
        && (__atomic_load_n(&p.startupReady, __ATOMIC_ACQUIRE) != 0U)) {
        return (__atomic_load_n(&p.roundActive, __ATOMIC_ACQUIRE) != 0U)
            && (__atomic_load_n(&p.activeSlotPml4, __ATOMIC_ACQUIRE) == curPml4);
    }
    return true;
}

/// @brief Check whether `cur` is the privileged `posix.elf` server thread.
/// @satisfies VICTORIOS-ELF-001-18
bool isPosixServerThread(const victorios::sched::ThreadControlBlock* cur) noexcept
{
    if ((cur == nullptr) || !cur->isProtectedServer) {
        return false;
    }
    KernelState& st = kernelState();
    if (cur == &st.m5Threads[4]) {
        return !isVotedPosixActive();
    }
    const bool isSlot0 = isThreadInProcess(cur, st.m6Threads[4]);
    if (!isVotedPosixActive()) {
        return isSlot0;
    }
    const bool isSlot1 = isThreadInProcess(cur, kernelBss().votedPosix.thread);
    if (!isSlot0 && !isSlot1) {
        return false;
    }
    const uint8_t slot = isSlot0 ? static_cast<uint8_t>(0U) : static_cast<uint8_t>(1U);
    return isActiveVotedPosixSlot(slot, cur->pml4Physical);
}

/// @brief Verify hardened `execve` policy and destroy the staged space on failure or exit.
/// @param cur Active caller thread.
/// @param st Kernel global state reference.
/// @param prepared Staged address space descriptor.
/// @return Zero to continue committing, or negative kernel errno.
/// @satisfies VICTORIOS-ELF-001-18
static int64_t checkPreparedExecAllowed(
    const victorios::sched::ThreadControlBlock* cur, KernelState& st, const PreparedExecImage& prepared) noexcept
{
    const int64_t secErr = enforceSecureExec(cur, cur->execVerified);
    if ((secErr != 0LL) || (cur->state == victorios::sched::ThreadState::Exited)) {
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
        (void)userSpace.destroyUserSpace(prepared.newPml4);
        return (secErr != 0LL) ? secErr : victorios::abi::kErrIntr;
    }
    return 0LL;
}

/// @brief Destroy the staged address space and switch away when `cur` exited during `execve`.
/// @param cur Exited calling thread.
/// @param st Global kernel state.
/// @param newPml4 Staged `PML4` physical address to destroy.
/// @satisfies VICTORIOS-ELF-001-18
[[noreturn]] static void abortExitedExecThread(
    victorios::sched::ThreadControlBlock* cur, KernelState& st, uint64_t newPml4) noexcept
{
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*st.activePageBackend);
    (void)userSpace.destroyUserSpace(newPml4);
    asm volatile("cli" : : : "memory");
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        next = st.scheduler.scheduleNextForCpu(currentCpuId());
    }
    switchToThread(cur, next);
    haltForever();
}

/// @brief Execute `SyscallNumber::ExecImage` replacing the current process image.
/// @satisfies VICTORIOS-ELF-001-18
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
    PreparedExecImage prepared {};
    const int64_t prepErr = prepareExecAddressSpace(cur, frame, prepared);
    if (prepErr != 0LL) {
        return prepErr;
    }
    const uint64_t oldPml4 = cur->pml4Physical;
    const int64_t allowErr = checkPreparedExecAllowed(cur, st, prepared);
    if (allowErr != 0LL) {
        return allowErr;
    }
    const bool killedSibling = commitExecState(cur, prepared, oldPml4);
    if (cur->state == victorios::sched::ThreadState::Exited) {
        abortExitedExecThread(cur, st, prepared.newPml4);
    }
    resetFpuForExec(cur);
    cur->edacStepCount     = 0U;
    cur->edacStepUserHadTf = false;
    if (killedSibling) {
        kickAllAps();
    }
    writeFsBaseIfNeeded(0ULL);
    switchAddressSpaceIfNeeded(prepared.newPml4, cur->pcid);
    if ((oldPml4 != 0ULL) && (oldPml4 != st.kernelPml4Phys)) {
        broadcastTlbShootdownRange(oldPml4, 0ULL, 0ULL);
    }
    edacRegisterUserPages(prepared.newPml4,
        cur->isProtectedServer ? victorios::mm::EdacDomain::Servers : victorios::mm::EdacDomain::Userspace,
        victorios::types::StringView(prepared.execPath, prepared.execPathLen));
    reclaimPendingAddressSpaces();
    victorios::elf::resetExecReturnFrame(*frame, prepared.entryPoint, prepared.initialRsp);
    return 0LL;
}

} // namespace victorios::kernel
