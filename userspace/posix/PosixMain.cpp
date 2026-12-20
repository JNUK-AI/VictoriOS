#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/VfsCore.hpp"
#include "victorios/hal/CmosRtc.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/sys/FileLockTable.hpp"
#include "victorios/sys/PosixMqTable.hpp"
#include "victorios/sys/ProcFs.hpp"
#include "victorios/sys/ProcessTable.hpp"
#include "victorios/sys/Pty.hpp"
#include "victorios/sys/SysvIpc.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Maximum dynamic pooled client shared buffers mapped inside posix.elf.
inline constexpr size_t kMaxPosixClientSlots = 128U;

/// @brief Global POSIX process and file descriptor tables stored in static server memory.
static victorios::sys::ProcessTable g_procs;

/// @brief Global System V Inter-Process Communication (IPC) table managed by `posix.elf`.
static victorios::sys::SysvIpcTable g_sysv;

/// @brief Global advisory record lock table keyed by (device, inode, process).
static victorios::sys::FileLockTable g_fileLocks;

/// @brief Global named POSIX message queue registry managed by `posix.elf`.
static victorios::sys::PosixMqTable g_posixMqs;

/// @brief Global named POSIX semaphore registry managed by `posix.elf`.
static victorios::sys::PosixSemTable g_posixSems;

/// @brief Global Pseudo-Terminal (`PTY`) pair table managed by `posix.elf`.
static victorios::sys::PtyTable g_ptys;

/// @brief Terminal attributes tracked for the primary serial console (`/dev/console`).
static victorios::sys::PtyTermios g_consoleTermios = victorios::sys::PtyTermios::defaults();

/// @brief Window geometry tracked for the primary serial console (`/dev/console`).
static victorios::sys::PtyWinsize g_consoleWinsize { 24U, 80U, 0U, 0U };

/// @brief Check whether a `StringView` path matches a static null-terminated literal.
/// @param a Normalized path slice.
/// @param b Null-terminated literal path to compare.
/// @return True when both paths contain identical bytes.
static bool isExactPath(victorios::types::StringView a, const char* b) noexcept
{
    size_t bLen = 0U;
    while (b[bLen] != '\0')
        ++bLen;
    if (a.size() != bLen)
        return false;
    for (size_t i = 0U; i < bLen; ++i) {
        if (a[i] != b[i])
            return false;
    }
    return true;
}

/// @brief Check whether the sender can signal the target process.
/// @param sender Credentials of the calling process.
/// @param target Target process entry.
/// @return True when `kill()` permission rules allow the signal.
static bool canSignal(const victorios::sys::ProcessCredentials& sender,
    const victorios::sys::ProcessEntry& target) noexcept
{
    return sender.euid == victorios::sys::kRootUid || sender.euid == target.creds.euid
        || sender.euid == target.creds.uid || sender.uid == target.creds.euid
        || sender.uid == target.creds.uid;
}

/// @brief Deliver a terminal job-control or window signal to the foreground process group.
/// @param fgPgid Target foreground process group identifier, or zero when unassigned.
/// @param sig Signal number (`SIGINT`, `SIGQUIT`, `SIGTSTP`, or `SIGWINCH`).
static void deliverPtySignal(int32_t fgPgid, uint32_t sig) noexcept
{
    if (fgPgid <= 0 || sig == 0U || sig > 31U)
        return;
    for (size_t idx = 0U; idx < victorios::sys::kMaxProcesses; ++idx) {
        victorios::sys::ProcessEntry* target = g_procs.entryAt(idx);
        if (target == nullptr || target->state != victorios::sys::ProcessState::Running)
            continue;
        if (target->pgid == fgPgid) {
            if (target->kernelTid != 0ULL)
                (void)victorios::user::sysKillTid(target->kernelTid, sig);
            (void)g_procs.sendSignal(target->pid, sig);
        }
    }
}

/// @brief Cached Virtual File System (VFS) node index for /dev/console output forwarding.
static int32_t g_consoleNode = -1;

/// @brief System hostname reported by `gethostname` and updated by `sethostname`.
static char g_hostname[64] { 'v', 'i', 'c', 't', 'o', 'r', 'i', 'o', 's', '\0' };

/// @brief Maximum named shared memory objects tracked by `posix.elf`.
inline constexpr size_t kMaxShmObjects = 16U;

/// @brief Maximum 4 KiB pages backing one shared memory object.
inline constexpr size_t kMaxShmPages = 1024U;

/// @brief Maximum physical-frame entries reported through the IPC buffer data page.
inline constexpr uint64_t kMaxSharedInfoPages = 256ULL;

/// @brief Maximum byte length of a shared memory object name including null terminator.
inline constexpr size_t kMaxShmNameLen = 64U;

/// @brief Named shared memory object backed by frames mapped inside `posix.elf`.
struct ShmObject {
    /// @brief Slot allocation flag.
    bool used { false };
    /// @brief True after `shm_unlink` removed the name.
    bool unlinked { false };
    /// @brief Count of open descriptors referencing this object.
    uint32_t refs { 0U };
    /// @brief Virtual address of the backing mapping inside `posix.elf`.
    uint64_t virtBacking { 0ULL };
    /// @brief Physical base of the shared backing frames.
    uint64_t physBase { 0ULL };
    /// @brief Current logical byte size of the object set by `ftruncate`.
    uint64_t sizeBytes { 0ULL };
    /// @brief Permission bits supplied at creation time.
    uint32_t mode { 0U };
    /// @brief Owner user identifier at creation, used for discretionary access control.
    uint32_t uid { 0U };
    /// @brief Owner group identifier at creation, used for discretionary access control.
    uint32_t gid { 0U };
    /// @brief Null-terminated object name.
    char name[kMaxShmNameLen] { };
};

/// @brief Named shared memory object table managed by `posix.elf`.
static ShmObject g_shm[kMaxShmObjects] { };

/// @brief Cached shared backing for one regular-file mapping.
struct FileMmapCache {
    /// @brief Slot allocation flag.
    bool used { false };
    /// @brief Owning process identifier.
    int32_t pid { 0 };
    /// @brief VFS node index of the backing file.
    int32_t nodeIdx { -1 };
    /// @brief Virtual address of the backing mapping inside `posix.elf`.
    uint64_t virtBacking { 0ULL };
    /// @brief Allocated backing byte size.
    uint64_t allocBytes { 0ULL };
    /// @brief File byte size copied into the backing.
    uint64_t fileBytes { 0ULL };
    /// @brief Per-page physical frames of the backing.
    uint64_t physPages[kMaxSharedInfoPages] { };
};

/// @brief Maximum cached file-backed shared mappings.
inline constexpr size_t kMaxFileMmapCache = 8U;

/// @brief Cache of file-backed shared mappings managed by `posix.elf`.
static FileMmapCache g_fileMmapCache[kMaxFileMmapCache] { };

/// @brief Find a cached file mapping for a process and VFS node.
/// @param pid Owning process identifier.
/// @param nodeIdx VFS node index of the file.
/// @return Cache slot index, or `-1` when absent.
static int32_t findFileMmapCache(int32_t pid, int32_t nodeIdx) noexcept
{
    for (size_t i = 0U; i < kMaxFileMmapCache; ++i) {
        if (g_fileMmapCache[i].used && g_fileMmapCache[i].pid == pid
            && g_fileMmapCache[i].nodeIdx == nodeIdx)
            return static_cast<int32_t>(i);
    }
    return -1;
}

/// @brief Drop cached file mappings owned by a process or VFS node.
/// @param pid Owning process identifier, or `-1` to match any.
/// @param nodeIdx VFS node index, or `-1` to match any.
static void dropFileMmapCache(int32_t pid, int32_t nodeIdx) noexcept
{
    for (size_t i = 0U; i < kMaxFileMmapCache; ++i) {
        auto& slot = g_fileMmapCache[i];
        if (!slot.used)
            continue;
        if ((pid < 0 || slot.pid == pid) && (nodeIdx < 0 || slot.nodeIdx == nodeIdx)) {
            if (slot.virtBacking != 0ULL)
                (void)victorios::user::sysVmUnmap(slot.virtBacking, slot.allocBytes);
            slot = FileMmapCache { };
        }
    }
}

/// @brief Find a shared memory object slot by name.
/// @param name Null-terminated object name.
/// @param len Byte length of `name` excluding null terminator.
/// @return Slot index, or `-1` when absent.
static int32_t findShmByName(const char* name, size_t len) noexcept
{
    for (size_t i = 0U; i < kMaxShmObjects; ++i) {
        if (!g_shm[i].used || g_shm[i].unlinked)
            continue;
        size_t cur = 0U;
        while (cur < kMaxShmNameLen && g_shm[i].name[cur] != '\0')
            ++cur;
        if (cur == len) {
            bool same = true;
            for (size_t k = 0U; k < len; ++k) {
                if (g_shm[i].name[k] != name[k]) {
                    same = false;
                    break;
                }
            }
            if (same)
                return static_cast<int32_t>(i);
        }
    }
    return -1;
}

/// @brief Release the backing frames of a shared memory object slot.
/// @param slot Shared memory object slot index.
static void freeShmBacking(size_t slot) noexcept
{
    if (g_shm[slot].virtBacking != 0ULL && g_shm[slot].sizeBytes != 0ULL) {
        const uint64_t backBytes = (g_shm[slot].sizeBytes + 4095ULL) & ~4095ULL;
        (void)victorios::user::sysVmUnmap(g_shm[slot].virtBacking, backBytes);
    }
    g_shm[slot].virtBacking = 0ULL;
    g_shm[slot].physBase = 0ULL;
    g_shm[slot].sizeBytes = 0ULL;
}

/// @brief Mapped per-slot client Inter-Process Communication (`IPC`) buffers inside posix.elf.
static victorios::ipc::SharedIpcBuffer* g_clientPoolBufs[kMaxPosixClientSlots] { };

/// @brief Copy bytes between Ring-3 shared communication buffers.
/// @param dst Destination byte buffer.
/// @param src Source byte buffer.
/// @param count Number of bytes to copy.
static void copySpan(uint8_t* dst, const uint8_t* src, size_t count) noexcept
{
    for (size_t i = 0U; i < count; ++i)
        dst[i] = src[i];
}

/// @brief Zero extended stat metadata bytes inside `clientBuf->data` for synthetic descriptors.
/// @param clientBuf Caller `SharedIpcBuffer`, or `nullptr` when unavailable.
static void clearStatExtMeta(victorios::ipc::SharedIpcBuffer* clientBuf) noexcept
{
    if (clientBuf == nullptr)
        return;
    for (size_t i = 0U; i < sizeof(victorios::ipc::StatExtMeta); ++i)
        clientBuf->data[i] = 0U;
}

/// @brief Format a `/proc` directory path for `ProcDir` descriptor handles.
/// @param kind Parsed `/proc` directory kind (`RootDir`, `PidDir`, or `PidFdDir`).
/// @param pid Process identifier associated with the handle.
/// @param out Destination character buffer.
/// @param cap Byte capacity of `out`.
/// @return Path byte length excluding trailing null terminator.
static size_t formatProcDirPath(victorios::sys::ProcPathKind kind, int32_t pid, char* out,
    size_t cap) noexcept
{
    using namespace victorios::sys;
    size_t pos = 0U;
    ProcFs::appendText(out, cap, pos, "/proc");
    if (kind == ProcPathKind::PidDir || kind == ProcPathKind::PidFdDir) {
        ProcFs::appendText(out, cap, pos, "/");
        ProcFs::appendI64(out, cap, pos, pid);
        if (kind == ProcPathKind::PidFdDir)
            ProcFs::appendText(out, cap, pos, "/fd");
    }
    return pos;
}

/// @brief Compute length of a bounded null-terminated C string.
/// @param str Null-terminated character buffer.
/// @param cap Maximum byte capacity to inspect.
/// @return Character count excluding trailing null byte.
static size_t boundedLength(const char* str, size_t cap) noexcept
{
    size_t len = 0U;
    while (len < cap && str[len] != '\0')
        ++len;
    return len;
}

/// @brief Resolve /dev/console node index from vfs.elf once on first console write.
/// @param vfsBuf Shared POSIX-to-VFS buffer mapped at kPosixVfsBufAddr.
/// @return Non-negative console node index, or negative errno on failure.
static int32_t ensureConsoleNode(victorios::ipc::SharedIpcBuffer* vfsBuf) noexcept
{
    if (g_consoleNode >= 0)
        return g_consoleNode;

    const size_t pathLen = victorios::ipc::copyPathToBuffer(*vfsBuf, "/dev/console");
    victorios::ipc::IpcMessage req { };
    victorios::ipc::IpcMessage rep { };
    req.label = static_cast<uint64_t>(victorios::ipc::VfsOp::Open);
    req.regs[0] = static_cast<uint64_t>(pathLen);
    req.regs[1] = 1ULL;
    if (victorios::user::sysIpcCall(2U, &req, &rep) != 0LL)
        return -1;
    if (static_cast<int64_t>(rep.regs[0]) != 0LL)
        return -1;
    g_consoleNode = static_cast<int32_t>(rep.regs[1]);
    return g_consoleNode;
}

/// @brief Return current POSIX epoch seconds from kernel `WallClock` or Local Advanced Programmable Interrupt Controller (`LAPIC`) ticks.
/// @return Current Coordinated Universal Time (`UTC`) POSIX epoch seconds.
static int64_t currentEpochSeconds() noexcept
{
    int64_t sec = 0LL;
    int64_t nsec = 0LL;
    if (victorios::user::sysGetWallClock(sec, nsec) == 0LL && sec >= 0LL)
        return sec;
    const int64_t ticks = victorios::user::sysGetTicks();
    return 1700000000LL + (ticks > 0LL ? (ticks / 100LL) : 0LL);
}

/// @brief Check whether a parsed virtual `/proc` path resolves to a valid target.
/// @param kind Virtual `/proc` target kind.
/// @param pid Parsed Process Identifier (`PID`), or zero for global files.
/// @param fd Parsed file descriptor number for `PidFdEntry`, or `-1`.
/// @return True when the target exists in the process table or as a global entry.
static bool isProcTargetValid(
    victorios::sys::ProcPathKind kind, int32_t pid, int32_t fd = -1) noexcept
{
    using namespace victorios::sys;
    if (kind == ProcPathKind::None)
        return false;
    if (kind >= ProcPathKind::PidDir) {
        const ProcessEntry* entry = g_procs.findProcess(pid);
        if (entry == nullptr
            || (entry->state != ProcessState::Running && entry->state != ProcessState::Zombie)) {
            return false;
        }
        if (kind == ProcPathKind::PidFdEntry)
            return entry->fds.getConst(fd) != nullptr;
        return true;
    }
    return true;
}

/// @brief Render one `/proc` virtual file into `out` from live kernel and process counters.
/// @param kind Target `/proc` file classification.
/// @param pid Parsed Process Identifier (`PID`) for per-process entries.
/// @param out Destination character buffer.
/// @param cap Byte capacity of `out`.
/// @return Byte count written excluding trailing null byte.
static size_t renderProcFile(
    victorios::sys::ProcPathKind kind, int32_t pid, char* out, size_t cap) noexcept
{
    using namespace victorios::sys;

    const int64_t rawTicks = victorios::user::sysGetTicks();
    const uint64_t totalTicks = rawTicks > 0LL ? static_cast<uint64_t>(rawTicks) : 0ULL;
    size_t activeProcs = 0U;
    int32_t lastPid = 1;
    uint64_t totalUserTicks = 0ULL;
    uint64_t totalSysTicks = 0ULL;
    for (size_t i = 0U; i < kMaxProcesses; ++i) {
        const ProcessEntry* entry = g_procs.entryAt(i);
        if (entry == nullptr || entry->state == ProcessState::Unused)
            continue;
        totalUserTicks += entry->exitUserTicks;
        totalSysTicks += entry->exitSysTicks;
        if (entry->state == ProcessState::Running || entry->state == ProcessState::Zombie) {
            ++activeProcs;
            if (entry->pid > lastPid)
                lastPid = entry->pid;
        }
    }

    switch (kind) {
    case ProcPathKind::Stat:
        return ProcFs::renderStat(totalTicks, totalUserTicks, totalSysTicks, out, cap);
    case ProcPathKind::MemInfo:
        return ProcFs::renderMemInfo(activeProcs, out, cap);
    case ProcPathKind::LoadAvg:
        return ProcFs::renderLoadAvg(activeProcs, lastPid, out, cap);
    case ProcPathKind::Uptime:
        return ProcFs::renderUptime(totalTicks, out, cap);
    case ProcPathKind::PidStat:
    case ProcPathKind::PidStatus:
    case ProcPathKind::PidCmdline: {
        const ProcessEntry* target = g_procs.findProcess(pid);
        if (target == nullptr || target->state == ProcessState::Unused)
            return 0U;
        if (kind == ProcPathKind::PidStat)
            return ProcFs::renderPidStat(*target, target->exitUserTicks, target->exitSysTicks, out, cap);
        if (kind == ProcPathKind::PidStatus) {
            uint64_t sigIgn = 0ULL;
            if (target->kernelTid != 0ULL)
                (void)victorios::user::sysQuerySigIgn(target->kernelTid, sigIgn);
            return ProcFs::renderPidStatus(*target, out, cap, sigIgn);
        }
        return ProcFs::renderPidCmdline(*target, out, cap);
    }
    default:
        return 0U;
    }
}

/// @brief Populate an Inter-Process Communication (`IPC`) metadata reply for a `/proc` path.
/// @param kind Parsed `/proc` target classification.
/// @param pid Parsed Process Identifier (`PID`) for per-process entries.
/// @param fd Parsed file descriptor number for `PidFdEntry`, or `-1`.
/// @param followLinks True for `stat`, or false for `lstat` symlink inspection.
/// @param rep Destination IPC reply message.
static void fillProcStatReply(victorios::sys::ProcPathKind kind, int32_t pid, int32_t fd,
    bool followLinks, victorios::ipc::IpcMessage& rep) noexcept
{
    using namespace victorios::abi;
    using namespace victorios::fs;
    using namespace victorios::sys;

    if (!isProcTargetValid(kind, pid, fd)) {
        rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
        return;
    }
    if (kind == ProcPathKind::RootDir || kind == ProcPathKind::PidDir
        || kind == ProcPathKind::PidFdDir
        || (kind == ProcPathKind::SelfLink && followLinks)) {
        rep.regs[0] = 0ULL;
        rep.regs[1] = static_cast<uint64_t>(NodeKind::Directory) | (0555ULL << 16U);
        rep.regs[2] = 0ULL;
        if (kind == ProcPathKind::RootDir)
            rep.regs[3] = 9000ULL;
        else if (kind == ProcPathKind::PidFdDir)
            rep.regs[3] = 15000ULL + static_cast<uint64_t>(pid);
        else
            rep.regs[3] = 10000ULL + static_cast<uint64_t>(pid);
        return;
    }
    if (kind == ProcPathKind::SelfLink) {
        rep.regs[0] = 0ULL;
        rep.regs[1] = static_cast<uint64_t>(NodeKind::Symlink) | (0777ULL << 16U);
        rep.regs[2] = 4ULL;
        rep.regs[3] = 9005ULL;
        return;
    }
    if (kind == ProcPathKind::PidFdEntry) {
        if (!followLinks) {
            rep.regs[0] = 0ULL;
            rep.regs[1] = static_cast<uint64_t>(NodeKind::Symlink) | (0777ULL << 16U);
            rep.regs[2] = 16ULL;
            rep.regs[3] = 20000ULL + static_cast<uint64_t>(fd);
            return;
        }
        const ProcessEntry* target = g_procs.findProcess(pid);
        const FdEntry* entry = target != nullptr ? target->fds.getConst(fd) : nullptr;
        if (entry == nullptr) {
            rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
            return;
        }
        if (entry->kind == FdKind::Console) {
            rep.regs[0] = 0ULL;
            rep.regs[1] = static_cast<uint64_t>(NodeKind::CharDevice)
                | (static_cast<uint64_t>(DeviceKind::Console) << 8U)
                | (0666ULL << 16U);
            rep.regs[2] = 0ULL;
            rep.regs[3] = 2ULL;
            return;
        }
        if (entry->kind == FdKind::PipeRead || entry->kind == FdKind::PipeWrite) {
            rep.regs[0] = 0ULL;
            rep.regs[1] = static_cast<uint64_t>(NodeKind::Fifo) | (0600ULL << 16U);
            rep.regs[2] = 0ULL;
            rep.regs[3] = static_cast<uint64_t>(100 + entry->backendId);
            return;
        }
        if (entry->kind == FdKind::Directory) {
            rep.regs[0] = 0ULL;
            rep.regs[1] = static_cast<uint64_t>(NodeKind::Directory) | (0755ULL << 16U);
            rep.regs[2] = 0ULL;
            rep.regs[3] = static_cast<uint64_t>(entry->backendId + 1);
            return;
        }
        rep.regs[0] = 0ULL;
        rep.regs[1] = static_cast<uint64_t>(NodeKind::File) | (0644ULL << 16U);
        rep.regs[2] = 0ULL;
        rep.regs[3] = 20000ULL + static_cast<uint64_t>(fd);
        return;
    }
    if (kind == ProcPathKind::PidCwd) {
        const ProcessEntry* target = g_procs.findProcess(pid);
        if (target == nullptr) {
            rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
            return;
        }
        rep.regs[0] = 0ULL;
        rep.regs[1] = static_cast<uint64_t>(NodeKind::Symlink) | (0777ULL << 16U);
        rep.regs[2] = static_cast<uint64_t>(boundedLength(target->cwd, kMaxCwdLen));
        rep.regs[3] = 11000ULL + static_cast<uint64_t>(kind) + static_cast<uint64_t>(pid) * 16ULL;
        return;
    }
    char tmp[512] { };
    const size_t fileLen = renderProcFile(kind, pid, tmp, sizeof(tmp));
    rep.regs[0] = 0ULL;
    rep.regs[1] = static_cast<uint64_t>(NodeKind::File) | (0444ULL << 16U);
    rep.regs[2] = static_cast<uint64_t>(fileLen);
    rep.regs[3] = 11000ULL + static_cast<uint64_t>(kind) + static_cast<uint64_t>(pid) * 16ULL;
}

/// @brief Forward close or duplicate reference updates to vfs.elf or local socket pool.
/// @param entry File descriptor entry being modified.
/// @param increment True to add one reference, or false to release one reference.
static void updateVfsPipeRef(const victorios::sys::FdEntry& entry, bool increment) noexcept
{
    using namespace victorios::ipc;
    using namespace victorios::sys;

    if (entry.kind == FdKind::PipeRead || entry.kind == FdKind::PipeWrite) {
        IpcMessage vReq { };
        IpcMessage vRep { };
        vReq.label = static_cast<uint64_t>(increment ? VfsOp::PipeRef : VfsOp::PipeClose);
        vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        vReq.regs[1] = (entry.kind == FdKind::PipeWrite) ? 1ULL : 0ULL;
        (void)victorios::user::sysIpcCall(2U, &vReq, &vRep);
        return;
    }
    if (entry.kind == FdKind::VfsFile || entry.kind == FdKind::Directory
        || entry.kind == FdKind::Rtc) {
        IpcMessage vReq { };
        IpcMessage vRep { };
        vReq.label = static_cast<uint64_t>(increment ? VfsOp::AddRef : VfsOp::Close);
        vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        (void)victorios::user::sysIpcCall(2U, &vReq, &vRep);
        return;
    }
    if (entry.kind == FdKind::Socket) {
        IpcMessage nReq { };
        IpcMessage nRep { };
        nReq.label = static_cast<uint64_t>(increment ? NetOp::AddRef : NetOp::Close);
        nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        (void)victorios::user::sysIpcCall(5U, &nReq, &nRep);
        return;
    }
    if (entry.kind == FdKind::PtyMaster) {
        if (increment)
            g_ptys.addRef(entry.backendId, true);
        else
            g_ptys.closeMaster(entry.backendId);
        return;
    }
    if (entry.kind == FdKind::PtySlave) {
        if (increment)
            g_ptys.addRef(entry.backendId, false);
        else
            g_ptys.closeSlave(entry.backendId);
        return;
    }
    if (entry.kind == FdKind::Shm) {
        const size_t slot = static_cast<size_t>(entry.backendId);
        if (slot < kMaxShmObjects && g_shm[slot].used) {
            if (increment)
                ++g_shm[slot].refs;
            else if (g_shm[slot].refs > 0U) {
                --g_shm[slot].refs;
                if (g_shm[slot].refs == 0U && g_shm[slot].unlinked) {
                    freeShmBacking(slot);
                    g_shm[slot] = ShmObject { };
                }
            }
        }
    }
}

/// @brief Map a resolved real-namespace path into the caller's `chroot` root when active.
/// @param proc Active calling ProcessEntry, or nullptr for unbadged global paths.
/// @param inBuf Buffer holding the resolved normalized path.
/// @param inLen Byte length of the resolved path excluding null terminator.
/// @param outBuf Destination buffer receiving the chroot-mapped path.
/// @param outCap Byte capacity of outBuf.
/// @param outLen Output length written to outBuf excluding null terminator.
/// @return True when the mapped path fits outBuf.
static bool applyChrootRoot(const victorios::sys::ProcessEntry* proc, const char* inBuf, size_t inLen,
    char* outBuf, size_t outCap, size_t& outLen) noexcept
{
    const char* rootRaw = proc != nullptr ? proc->rootDir : "/";
    const size_t rootLen = boundedLength(rootRaw, victorios::sys::kMaxCwdLen);
    const bool jailed = rootLen > 1U;
    bool inside = false;
    if (jailed && inLen >= rootLen) {
        inside = true;
        for (size_t i = 0U; i < rootLen; ++i) {
            if (inBuf[i] != rootRaw[i]) {
                inside = false;
                break;
            }
        }
        if (inside && inLen > rootLen && inBuf[rootLen] != '/')
            inside = false;
    }
    if (!jailed || inside) {
        if (inLen + 1U > outCap)
            return false;
        for (size_t i = 0U; i < inLen; ++i)
            outBuf[i] = inBuf[i];
        outBuf[inLen] = '\0';
        outLen = inLen;
        return true;
    }
    if (rootLen + inLen + 1U > outCap)
        return false;
    for (size_t i = 0U; i < rootLen; ++i)
        outBuf[i] = rootRaw[i];
    for (size_t i = 0U; i < inLen; ++i)
        outBuf[rootLen + i] = inBuf[i];
    outBuf[rootLen + inLen] = '\0';
    outLen = rootLen + inLen;
    return true;
}

/// @brief Resolve a pair of client paths into `vfsBuf->path` and `vfsBuf->data`.
/// @param proc Active calling ProcessEntry.
/// @param clientBuf Caller SharedIpcBuffer holding primary path in `path` and secondary in `data`.
/// @param len1 Byte length of first path.
/// @param len2 Byte length of second path.
/// @param vfsBuf Target POSIX-to-VFS buffer.
/// @param outLen1 Output normalized length written to `vfsBuf->path`.
/// @param outLen2 Output normalized length written to `vfsBuf->data`.
/// @return True when both paths resolved cleanly.
static bool resolveDualPathsToVfs(const victorios::sys::ProcessEntry* proc,
    const victorios::ipc::SharedIpcBuffer* clientBuf, size_t len1, size_t len2,
    victorios::ipc::SharedIpcBuffer* vfsBuf, size_t& outLen1, size_t& outLen2) noexcept
{
    const char* cwdRaw = proc != nullptr ? proc->cwd : "/";
    size_t cwdLen = 0U;
    while (cwdLen < victorios::sys::kMaxCwdLen && cwdRaw[cwdLen] != '\0')
        ++cwdLen;
    const victorios::types::StringView cwd(cwdRaw, cwdLen);
    const victorios::types::StringView p1 = victorios::ipc::readPathFromBuffer(*clientBuf, len1);
    const size_t limit2 = len2 < (victorios::ipc::kIpcPathMax - 1U)
        ? len2
        : (victorios::ipc::kIpcPathMax - 1U);
    size_t actual2 = 0U;
    while (actual2 < limit2 && clientBuf->data[actual2] != '\0')
        ++actual2;
    const victorios::types::StringView p2(reinterpret_cast<const char*>(clientBuf->data), actual2);
    char resolved1[victorios::fs::kMaxVfsPathLen] { };
    size_t resolvedLen1 = 0U;
    if (!victorios::fs::VfsCore::resolvePath(cwd, p1, resolved1, sizeof(resolved1), resolvedLen1))
        return false;
    if (!applyChrootRoot(proc, resolved1, resolvedLen1, vfsBuf->path, victorios::ipc::kIpcPathMax, outLen1))
        return false;
    char resolved2[victorios::fs::kMaxVfsPathLen] { };
    size_t resolvedLen2 = 0U;
    if (!victorios::fs::VfsCore::resolvePath(cwd, p2, resolved2, sizeof(resolved2), resolvedLen2))
        return false;
    return applyChrootRoot(proc, resolved2, resolvedLen2, reinterpret_cast<char*>(vfsBuf->data),
        victorios::ipc::kIpcPathMax, outLen2);
}

/// @brief Adjust VFS pipe reference counts for every pipe descriptor inside table.
/// @param table Process FdTable cloned on fork or torn down on exit.
/// @param increment True when cloning references, or false when releasing on process exit.
static void updateTablePipeRefs(victorios::sys::FdTable& table, bool increment) noexcept
{
    for (int32_t fd = 0; fd < static_cast<int32_t>(victorios::sys::kMaxFds); ++fd) {
        const victorios::sys::FdEntry* entry = table.getConst(fd);
        if (entry != nullptr) {
            updateVfsPipeRef(*entry, increment);
            if (!increment)
                (void)table.close(fd);
        }
    }
}

/// @brief Release close-on-exec descriptors in table while notifying vfs.elf for pipes.
/// @param table Active process FdTable after an exec transition.
static void closeCloexecWithNotify(victorios::sys::FdTable& table) noexcept
{
    for (int32_t fd = 0; fd < static_cast<int32_t>(victorios::sys::kMaxFds); ++fd) {
        const victorios::sys::FdEntry* entry = table.getConst(fd);
        if (entry != nullptr && entry->cloexec) {
            const victorios::sys::FdEntry copy = *entry;
            (void)table.close(fd);
            updateVfsPipeRef(copy, false);
        }
    }
}

/// @brief Resolve active ProcessEntry and client IPC buffer from sender badge and Process Identifier (`PID`).
/// @param req Incoming IPC request carrying sender badge and optional explicit `PID`.
/// @param defaultBuf Legacy Milestone 5 (`M5`) shared client buffer mapped at kClientPosixBufAddr.
/// @param outBuf Output pointer receiving the caller's mapped SharedIpcBuffer.
/// @param outIsM6 Output flag set true when sender carries a Milestone 6 badged slot.
/// @return Matching ProcessEntry pointer, or nullptr when absent.
static victorios::sys::ProcessEntry* resolveCallerProcess(const victorios::ipc::IpcMessage& req,
    victorios::ipc::SharedIpcBuffer* defaultBuf, victorios::ipc::SharedIpcBuffer*& outBuf,
    bool& outIsM6) noexcept
{
    if (req.badge >= 0x100ULL && req.badge < 0x100ULL + kMaxPosixClientSlots) {
        const uint32_t slot = static_cast<uint32_t>(req.badge - 0x100ULL);
        outBuf = g_clientPoolBufs[slot] != nullptr ? g_clientPoolBufs[slot] : defaultBuf;
        outIsM6 = true;
        const int32_t explicitPid = static_cast<int32_t>(req.regs[0]);
        return explicitPid > 0 ? g_procs.findProcess(explicitPid) : g_procs.findByClientSlot(slot);
    }
    outBuf = defaultBuf;
    outIsM6 = false;
    return g_procs.findProcess(static_cast<int32_t>(req.regs[0]));
}

/// @brief Resolve client path relative to proc working directory into vfsBuf->path.
/// @param proc Active calling ProcessEntry, or nullptr for unbadged global paths.
/// @param clientBuf Caller SharedIpcBuffer holding raw path.
/// @param rawLen Bounded path byte length passed in IPC register.
/// @param vfsBuf Target POSIX-to-VFS buffer receiving the resolved canonical path.
/// @return Byte length written to vfsBuf->path, or zero when normalization fails.
static size_t resolveClientPathToVfs(const victorios::sys::ProcessEntry* proc,
    const victorios::ipc::SharedIpcBuffer* clientBuf, size_t rawLen,
    victorios::ipc::SharedIpcBuffer* vfsBuf) noexcept
{
    const victorios::types::StringView raw = victorios::ipc::readPathFromBuffer(*clientBuf, rawLen);
    const char* cwdRaw = proc != nullptr ? proc->cwd : "/";
    const victorios::types::StringView cwd(cwdRaw, boundedLength(cwdRaw, victorios::sys::kMaxCwdLen));
    char resolved[victorios::fs::kMaxVfsPathLen] { };
    size_t resolvedLen = 0U;
    if (!victorios::fs::VfsCore::resolvePath(cwd, raw, resolved, sizeof(resolved), resolvedLen))
        return 0U;
    size_t outLen = 0U;
    if (!applyChrootRoot(proc, resolved, resolvedLen, vfsBuf->path, victorios::ipc::kIpcPathMax, outLen))
        return 0U;
    return outLen;
}

/// @brief Ring-3 entry point for the POSIX personality server (posix.elf).
extern "C" [[noreturn]] void posixServerEntry()
{
    using namespace victorios::abi;
    using namespace victorios::fs;
    using namespace victorios::ipc;
    using namespace victorios::sys;
    using namespace victorios::user;

    if (sysMapFrame(3U, kClientPosixBufAddr, true) != 0LL
        || sysMapFrame(4U, kPosixVfsBufAddr, true) != 0LL
        || sysMapFrame(6U, kPosixNetBufAddr, true) != 0LL) {
        sysExit(1LL);
    }

    auto* defaultBuf = reinterpret_cast<SharedIpcBuffer*>(static_cast<uintptr_t>(kClientPosixBufAddr));
    auto* vfsBuf = reinterpret_cast<SharedIpcBuffer*>(static_cast<uintptr_t>(kPosixVfsBufAddr));
    auto* netBuf = reinterpret_cast<SharedIpcBuffer*>(static_cast<uintptr_t>(kPosixNetBufAddr));
    for (size_t s = 0U; s < kMaxPosixClientSlots; ++s) {
        const uint64_t addr = kPosixClientPoolBase + static_cast<uint64_t>(s) * 4096ULL;
        if (sysMapFrame(static_cast<uint32_t>(10U + s), addr, true) == 0LL)
            g_clientPoolBufs[s] = reinterpret_cast<SharedIpcBuffer*>(static_cast<uintptr_t>(addr));
    }

    (void)g_procs.createInitProcess();
    g_sysv.reset();

    for (;;) {
        IpcMessage req { };
        if (sysIpcReceive(1U, &req) != 0LL)
            sysExit(2LL);

        IpcMessage rep { };
        rep.label = req.label;

        SharedIpcBuffer* clientBuf = defaultBuf;
        bool isM6Caller = false;
        ProcessEntry* proc = resolveCallerProcess(req, defaultBuf, clientBuf, isM6Caller);
        writeCallerCreds(*vfsBuf, proc != nullptr ? proc->creds : victorios::sys::kRootCreds);

        switch (static_cast<PosixOp>(req.label)) {
        case PosixOp::Open: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            if (proc->fds.openCount() >= proc->rlimCur[kRlimitNoFile]) {
                rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                break;
            }
            const size_t copied = resolveClientPathToVfs(
                proc, clientBuf, static_cast<size_t>(req.regs[1]), vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const uint32_t openFlags = static_cast<uint32_t>(req.regs[2]);
            int32_t procPid = 0;
            int32_t procFd = -1;
            const ProcPathKind procKind = ProcFs::parsePathWithCaller(
                victorios::types::StringView(vfsBuf->path, copied), proc->pid, procPid, procFd);
            if (procKind != ProcPathKind::None) {
                if (!isProcTargetValid(procKind, procPid, procFd)) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                    break;
                }
                if (procKind == ProcPathKind::PidFdEntry) {
                    const ProcessEntry* target = g_procs.findProcess(procPid);
                    const FdEntry* src = target != nullptr ? target->fds.getConst(procFd) : nullptr;
                    if (src == nullptr) {
                        rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                        break;
                    }
                    FdEntry copy = *src;
                    copy.cloexec = false;
                    if (copy.kind == FdKind::VfsFile) {
                        copy.offset = 0ULL;
                        copy.flags = openFlags;
                        if ((openFlags & kOpenTrunc) != 0U) {
                            IpcMessage tReq { };
                            IpcMessage tRep { };
                            tReq.label = static_cast<uint64_t>(VfsOp::Truncate);
                            tReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(copy.backendId));
                            tReq.regs[1] = 0ULL;
                            (void)sysIpcCall(2U, &tReq, &tRep);
                        }
                    }
                    const int32_t newFd = proc->fds.allocate(copy);
                    if (newFd < 0) {
                        rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                        break;
                    }
                    updateVfsPipeRef(copy, true);
                    rep.regs[0] = static_cast<uint64_t>(newFd);
                    break;
                }
                const ProcPathKind effectiveKind = (procKind == ProcPathKind::SelfLink)
                    ? ProcPathKind::PidDir
                    : procKind;
                const bool isDir = (effectiveKind == ProcPathKind::RootDir
                    || effectiveKind == ProcPathKind::PidDir
                    || effectiveKind == ProcPathKind::PidFdDir);
                if (!isDir && (openFlags & kOpenDirectory) != 0U) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNotDir);
                    break;
                }
                if (!isDir && (openFlags & 3U) != kOpenReadOnly) {
                    rep.regs[0] = static_cast<uint64_t>(kErrPermission);
                    break;
                }
                const FdKind fdKind = isDir ? FdKind::ProcDir : FdKind::ProcFile;
                const int32_t handle = ProcFs::packHandle(effectiveKind, procPid);
                const int32_t fd = proc->fds.allocate(FdEntry { fdKind, handle, 0ULL, openFlags, false });
                rep.regs[0] = fd >= 0 ? static_cast<uint64_t>(fd) : static_cast<uint64_t>(kErrMFile);
                break;
            }
            const victorios::types::StringView normPath(vfsBuf->path, copied);
            if (isExactPath(normPath, "/dev/ptmx")) {
                int32_t ptyId = -1;
                const int64_t pRc = g_ptys.openMaster(ptyId);
                if (pRc != 0LL) {
                    rep.regs[0] = static_cast<uint64_t>(pRc);
                    break;
                }
                const int32_t fd = proc->fds.allocate(
                    FdEntry { FdKind::PtyMaster, ptyId, 0ULL, openFlags, false });
                if (fd < 0) {
                    g_ptys.closeMaster(ptyId);
                    rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                    break;
                }
                rep.regs[0] = static_cast<uint64_t>(fd);
                break;
            }
            int32_t slavePtyId = -1;
            if (PtyTable::parsePtsPath(normPath, slavePtyId)) {
                const int64_t pRc = g_ptys.openSlave(slavePtyId);
                if (pRc != 0LL) {
                    rep.regs[0] = static_cast<uint64_t>(pRc);
                    break;
                }
                const int32_t fd = proc->fds.allocate(
                    FdEntry { FdKind::PtySlave, slavePtyId, 0ULL, openFlags, false });
                if (fd < 0) {
                    g_ptys.closeSlave(slavePtyId);
                    rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                    break;
                }
                rep.regs[0] = static_cast<uint64_t>(fd);
                break;
            }
            const uint32_t createMode = (req.regs[3] != 0ULL ? static_cast<uint32_t>(req.regs[3]) : 0644U)
                & ~proc->umask & 0777U;
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Open);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            vReq.regs[1] = static_cast<uint64_t>(openFlags);
            vReq.regs[2] = static_cast<uint64_t>(createMode);
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            int64_t openRc = static_cast<int64_t>(vRep.regs[0]);
            if (openRc == kErrIsDir && (openFlags & 3U) == kOpenReadOnly
                && (openFlags & (kOpenCreate | kOpenTrunc)) == 0U) {
                vReq.regs[1] = static_cast<uint64_t>(openFlags | kOpenDirectory);
                if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                    rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                    break;
                }
                openRc = static_cast<int64_t>(vRep.regs[0]);
            }
            if (openRc != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(openRc);
                break;
            }
            const int32_t nodeIdx = static_cast<int32_t>(vRep.regs[1]);
            const NodeKind nodeKind = static_cast<NodeKind>(vRep.regs[2] & 0xFFULL);
            const DeviceKind devKind = static_cast<DeviceKind>((vRep.regs[2] >> 8U) & 0xFFULL);
            FdKind kind = FdKind::VfsFile;
            if (devKind == DeviceKind::Console)
                kind = FdKind::Console;
            else if (devKind == DeviceKind::Rtc)
                kind = FdKind::Rtc;
            else if (nodeKind == NodeKind::Directory)
                kind = FdKind::Directory;
            // DAC check: when opening an existing file (not creating), verify
            // the process credentials grant the requested access mode.
            if ((openFlags & kOpenCreate) == 0U && kind == FdKind::VfsFile
                && !proc->creds.isRoot()) {
                IpcMessage stReq { };
                IpcMessage stRep { };
                stReq.label = static_cast<uint64_t>(VfsOp::Stat);
                stReq.regs[0] = static_cast<uint64_t>(copied);
                if (sysIpcCall(2U, &stReq, &stRep) == 0LL && static_cast<int64_t>(stRep.regs[0]) == 0LL) {
                    const uint32_t fmode = static_cast<uint32_t>(stRep.regs[1]) & 07777U;
                    const uint32_t fuid = static_cast<uint32_t>(stRep.regs[2] & 0xFFFFFFFFULL);
                    const uint32_t fgid = static_cast<uint32_t>((stRep.regs[2] >> 32U) & 0xFFFFFFFFULL);
                    const uint32_t accessMask = (openFlags & 3U) == 3U
                        ? victorios::sys::kAccessRead | victorios::sys::kAccessWrite
                        : ((openFlags & 3U) == 2U ? victorios::sys::kAccessWrite
                                                  : victorios::sys::kAccessRead);
                    if (!victorios::sys::checkFileAccess(proc->creds, fmode, fuid, fgid, accessMask)) {
                        IpcMessage cReq { };
                        IpcMessage cRep { };
                        cReq.label = static_cast<uint64_t>(VfsOp::Close);
                        cReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(nodeIdx));
                        (void)sysIpcCall(2U, &cReq, &cRep);
                        rep.regs[0] = static_cast<uint64_t>(kErrPermission);
                        break;
                    }
                }
            }
            const int32_t fd = proc->fds.allocate(
                FdEntry { kind, nodeIdx, 0ULL, openFlags, false });
            if (fd < 0) {
                IpcMessage cReq { };
                IpcMessage cRep { };
                cReq.label = static_cast<uint64_t>(VfsOp::Close);
                cReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(nodeIdx));
                (void)sysIpcCall(2U, &cReq, &cRep);
                rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                break;
            }
            rep.regs[0] = static_cast<uint64_t>(fd);
            break;
        }
        case PosixOp::Read: {
            FdEntry* entry = proc != nullptr ? proc->fds.get(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if ((entry->kind == FdKind::VfsFile || entry->kind == FdKind::Rtc)
                && ((entry->flags & 3U) == kOpenWriteOnly)) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind == FdKind::Directory || entry->kind == FdKind::ProcDir) {
                rep.regs[0] = static_cast<uint64_t>(kErrIsDir);
                break;
            }
            if (entry->kind == FdKind::Shm) {
                const size_t slot = static_cast<size_t>(entry->backendId);
                if ((entry->flags & 3U) == 1U || slot >= kMaxShmObjects || !g_shm[slot].used
                    || g_shm[slot].virtBacking == 0ULL) {
                    rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                    break;
                }
                const size_t maxBytes0 = req.regs[2] < kIpcDataMax
                    ? static_cast<size_t>(req.regs[2])
                    : kIpcDataMax;
                const uint64_t avail = entry->offset < g_shm[slot].sizeBytes
                    ? g_shm[slot].sizeBytes - entry->offset
                    : 0ULL;
                const size_t n = maxBytes0 < avail ? maxBytes0 : static_cast<size_t>(avail);
                if (n > 0U) {
                    const auto* src = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(
                        g_shm[slot].virtBacking + entry->offset));
                    copySpan(clientBuf->data, src, n);
                    entry->offset += n;
                }
                rep.regs[0] = static_cast<uint64_t>(n);
                break;
            }
            const size_t maxBytes = req.regs[2] < kIpcDataMax
                ? static_cast<size_t>(req.regs[2])
                : kIpcDataMax;
            if (entry->kind == FdKind::Socket) {
                IpcMessage nReq { };
                IpcMessage nRep { };
                nReq.label = static_cast<uint64_t>(NetOp::RecvFrom);
                nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
                nReq.regs[1] = static_cast<uint64_t>(maxBytes);
                nReq.regs[2] = 0ULL;
                if (sysIpcCall(5U, &nReq, &nRep) != 0LL) {
                    rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                    break;
                }
                const int64_t got = static_cast<int64_t>(nRep.regs[0]);
                if (got > 0LL)
                    copySpan(clientBuf->data, netBuf->data, static_cast<size_t>(got));
                rep.regs[0] = static_cast<uint64_t>(got);
                break;
            }
            if (entry->kind == FdKind::ProcFile) {
                ProcPathKind procKind = ProcPathKind::None;
                int32_t procPid = 0;
                ProcFs::unpackHandle(entry->backendId, procKind, procPid);
                char tmp[512] { };
                const size_t totalLen = renderProcFile(procKind, procPid, tmp, sizeof(tmp));
                if (entry->offset >= totalLen) {
                    rep.regs[0] = 0ULL;
                    break;
                }
                const size_t rem = totalLen - static_cast<size_t>(entry->offset);
                const size_t toCopy = rem < maxBytes ? rem : maxBytes;
                copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(tmp + entry->offset), toCopy);
                entry->offset += static_cast<uint64_t>(toCopy);
                rep.regs[0] = static_cast<uint64_t>(toCopy);
                break;
            }
            if (entry->kind == FdKind::PtyMaster || entry->kind == FdKind::PtySlave) {
                const victorios::types::Span<uint8_t> dst(clientBuf->data, maxBytes);
                const int64_t rc = (entry->kind == FdKind::PtyMaster)
                    ? g_ptys.readMaster(entry->backendId, dst)
                    : g_ptys.readSlave(entry->backendId, dst);
                if (rc == kErrAgain)
                    rep.regs[1] = (entry->flags & kOpenNonBlock) != 0U ? 1ULL : 2ULL;
                rep.regs[0] = static_cast<uint64_t>(rc);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            if (entry->kind == FdKind::VfsFile || entry->kind == FdKind::Rtc) {
                vReq.label = static_cast<uint64_t>(VfsOp::Read);
                vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
                vReq.regs[1] = entry->offset;
                vReq.regs[2] = static_cast<uint64_t>(maxBytes);
            } else if (entry->kind == FdKind::PipeRead) {
                vReq.label = static_cast<uint64_t>(VfsOp::PipeRead);
                vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
                vReq.regs[1] = static_cast<uint64_t>(maxBytes);
            } else if (entry->kind == FdKind::Console) {
                vReq.label = static_cast<uint64_t>(VfsOp::ConsoleRead);
                vReq.regs[0] = static_cast<uint64_t>(maxBytes);
            } else {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            int64_t readRc = static_cast<int64_t>(vRep.regs[0]);
            if (entry->kind == FdKind::PipeRead && isM6Caller && readRc == 0LL && vRep.regs[1] != 0ULL) {
                readRc = kErrAgain;
                if ((entry->flags & kOpenNonBlock) != 0U)
                    rep.regs[1] = 1ULL;
            }
            if (readRc > 0LL) {
                copySpan(clientBuf->data, vfsBuf->data, static_cast<size_t>(readRc));
                if (entry->kind == FdKind::VfsFile || entry->kind == FdKind::Rtc)
                    entry->offset += static_cast<uint64_t>(readRc);
            }
            rep.regs[0] = static_cast<uint64_t>(readRc);
            break;
        }
        case PosixOp::Write: {
            FdEntry* entry = proc != nullptr ? proc->fds.get(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind == FdKind::VfsFile && (entry->flags & 3U) == kOpenReadOnly) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind == FdKind::Shm && (entry->flags & 3U) == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            const size_t len = req.regs[2] < kIpcDataMax
                ? static_cast<size_t>(req.regs[2])
                : kIpcDataMax;
            const size_t vfsLen = len < kIpcPayloadMax ? len : kIpcPayloadMax;
            if (entry->kind == FdKind::Socket) {
                copySpan(netBuf->data, clientBuf->data, len);
                IpcMessage nReq { };
                IpcMessage nRep { };
                nReq.label = static_cast<uint64_t>(NetOp::SendTo);
                nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
                nReq.regs[1] = static_cast<uint64_t>(len);
                nReq.regs[2] = 0ULL;
                rep.regs[0] = sysIpcCall(5U, &nReq, &nRep) == 0LL
                    ? nRep.regs[0]
                    : static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            if (entry->kind == FdKind::PtyMaster) {
                uint32_t sig = 0U;
                const int64_t rc = g_ptys.writeMaster(entry->backendId,
                    victorios::types::Span<const uint8_t>(clientBuf->data, len), sig);
                if (sig != 0U)
                    deliverPtySignal(g_ptys.fgPgid(entry->backendId), sig);
                rep.regs[0] = static_cast<uint64_t>(rc);
                break;
            }
            if (entry->kind == FdKind::PtySlave) {
                rep.regs[0] = static_cast<uint64_t>(g_ptys.writeSlave(entry->backendId,
                    victorios::types::Span<const uint8_t>(clientBuf->data, len)));
                break;
            }
            if (entry->kind == FdKind::Shm) {
                const size_t slot = static_cast<size_t>(entry->backendId);
                if (slot >= kMaxShmObjects || !g_shm[slot].used || g_shm[slot].virtBacking == 0ULL) {
                    rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                    break;
                }
                const uint64_t avail = entry->offset < g_shm[slot].sizeBytes
                    ? g_shm[slot].sizeBytes - entry->offset
                    : 0ULL;
                const size_t n = len < avail ? len : static_cast<size_t>(avail);
                if (n > 0U) {
                    auto* dst = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(
                        g_shm[slot].virtBacking + entry->offset));
                    copySpan(dst, clientBuf->data, n);
                    entry->offset += n;
                }
                rep.regs[0] = static_cast<uint64_t>(n);
                break;
            }
            if (entry->kind == FdKind::VfsFile && (entry->flags & kOpenAppend) != 0U) {
                IpcMessage sReq { };
                IpcMessage sRep { };
                sReq.label = static_cast<uint64_t>(VfsOp::Fstat);
                sReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
                if (sysIpcCall(2U, &sReq, &sRep) == 0LL && static_cast<int64_t>(sRep.regs[0]) == 0LL)
                    entry->offset = sRep.regs[2];
            }
            copySpan(vfsBuf->data, clientBuf->data, vfsLen);

            IpcMessage vReq { };
            IpcMessage vRep { };
            if (entry->kind == FdKind::Console) {
                const int32_t conNode = ensureConsoleNode(vfsBuf);
                if (conNode < 0) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                    break;
                }
                copySpan(vfsBuf->data, clientBuf->data, vfsLen);
                vReq.label = static_cast<uint64_t>(VfsOp::Write);
                vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(conNode));
                vReq.regs[1] = 0ULL;
                vReq.regs[2] = static_cast<uint64_t>(vfsLen);
            } else if (entry->kind == FdKind::VfsFile) {
                vReq.label = static_cast<uint64_t>(VfsOp::Write);
                vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
                vReq.regs[1] = entry->offset;
                vReq.regs[2] = static_cast<uint64_t>(vfsLen);
            } else if (entry->kind == FdKind::PipeWrite) {
                vReq.label = static_cast<uint64_t>(VfsOp::PipeWrite);
                vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
                vReq.regs[1] = static_cast<uint64_t>(vfsLen);
            } else {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const int64_t writeRc = static_cast<int64_t>(vRep.regs[0]);
            if (writeRc > 0LL && entry->kind == FdKind::VfsFile)
                entry->offset += static_cast<uint64_t>(writeRc);
            rep.regs[0] = static_cast<uint64_t>(writeRc);
            break;
        }
        case PosixOp::Close: {
            const int32_t fd = static_cast<int32_t>(req.regs[1]);
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(fd) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            const FdEntry copy = *entry;
            if (proc != nullptr
                && (copy.kind == FdKind::VfsFile || copy.kind == FdKind::Directory)) {
                IpcMessage sReq { };
                IpcMessage sRep { };
                sReq.label = static_cast<uint64_t>(VfsOp::Fstat);
                sReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(copy.backendId));
                if (sysIpcCall(2U, &sReq, &sRep) == 0LL
                    && static_cast<int64_t>(sRep.regs[0]) == 0LL) {
                    StatExtMeta meta { };
                    copySpan(reinterpret_cast<uint8_t*>(&meta), vfsBuf->data, sizeof(meta));
                    const uint64_t dev = meta.dev != 0U ? static_cast<uint64_t>(meta.dev) : 1ULL;
                    const uint64_t ino = sRep.regs[3];
                    g_fileLocks.releaseFile(dev, ino, proc->pid);
                }
            }
            if (copy.kind == FdKind::VfsFile)
                dropFileMmapCache(-1, copy.backendId);
            (void)proc->fds.close(fd);
            updateVfsPipeRef(copy, false);
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::Stat: {
            const size_t lenIdx = isM6Caller ? 1U : 0U;
            const size_t copied = resolveClientPathToVfs(
                proc, clientBuf, static_cast<size_t>(req.regs[lenIdx]), vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            int32_t procPid = 0;
            int32_t procFd = -1;
            const ProcPathKind procKind = ProcFs::parsePathWithCaller(
                victorios::types::StringView(vfsBuf->path, copied), proc != nullptr ? proc->pid : 1,
                procPid, procFd);
            if (procKind != ProcPathKind::None) {
                fillProcStatReply(procKind, procPid, procFd, true, rep);
                clearStatExtMeta(clientBuf);
                break;
            }
            int32_t ptsStatId = -1;
            if (PtyTable::parsePtsPath(victorios::types::StringView(vfsBuf->path, copied), ptsStatId)) {
                if (!g_ptys.isActive(ptsStatId)) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                    break;
                }
                clearStatExtMeta(clientBuf);
                rep.regs[0] = 0ULL;
                rep.regs[1] = static_cast<uint64_t>(NodeKind::CharDevice) | (0620ULL << 16U);
                rep.regs[2] = 0ULL;
                rep.regs[3] = static_cast<uint64_t>(400 + ptsStatId);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Stat);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            if (static_cast<int64_t>(vRep.regs[0]) == 0LL && clientBuf != nullptr)
                copySpan(clientBuf->data, vfsBuf->data, sizeof(StatExtMeta));
            rep.regs[0] = vRep.regs[0];
            rep.regs[1] = vRep.regs[1];
            rep.regs[2] = vRep.regs[2];
            rep.regs[3] = vRep.regs[3];
            break;
        }
        case PosixOp::Pipe: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            if (proc->fds.openCount() + 2U > proc->rlimCur[kRlimitNoFile]) {
                rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::PipeCreate);
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL || static_cast<int64_t>(vRep.regs[0]) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoMem);
                break;
            }
            const int32_t pipeIdx = static_cast<int32_t>(vRep.regs[1]);
            const int32_t rfd = proc->fds.allocate(FdEntry { FdKind::PipeRead, pipeIdx, 0ULL, 0U, false });
            const int32_t wfd = proc->fds.allocate(FdEntry { FdKind::PipeWrite, pipeIdx, 0ULL, 1U, false });
            if (rfd < 0 || wfd < 0) {
                if (rfd >= 0)
                    (void)proc->fds.close(rfd);
                if (wfd >= 0)
                    (void)proc->fds.close(wfd);
                rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                break;
            }
            rep.regs[0] = 0ULL;
            rep.regs[1] = static_cast<uint64_t>(rfd);
            rep.regs[2] = static_cast<uint64_t>(wfd);
            break;
        }
        case PosixOp::Dup2: {
            const int32_t oldFd = static_cast<int32_t>(req.regs[1]);
            const int32_t newFd = static_cast<int32_t>(req.regs[2]);
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (newFd < 0 || static_cast<uint64_t>(newFd) >= proc->rlimCur[kRlimitNoFile]) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            const FdEntry* replaced = (oldFd != newFd) ? proc->fds.getConst(newFd) : nullptr;
            const FdEntry oldReplacedCopy = replaced != nullptr ? *replaced : FdEntry { };
            const int32_t rc = proc->fds.dup2(oldFd, newFd);
            if (rc >= 0 && oldFd != newFd) {
                if (oldReplacedCopy.kind != FdKind::Closed)
                    updateVfsPipeRef(oldReplacedCopy, false);
                const FdEntry* duplicated = proc->fds.getConst(rc);
                if (duplicated != nullptr)
                    updateVfsPipeRef(*duplicated, true);
            }
            rep.regs[0] = rc >= 0 ? static_cast<uint64_t>(rc) : static_cast<uint64_t>(kErrBadCap);
            break;
        }
        case PosixOp::Dup: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            const int32_t oldFd = static_cast<int32_t>(req.regs[1]);
            const int32_t minFd = static_cast<int32_t>(req.regs[2]);
            if (proc->fds.getConst(oldFd) == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (minFd < 0 || static_cast<uint64_t>(minFd) >= proc->rlimCur[kRlimitNoFile]) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            if (proc->fds.openCount() >= proc->rlimCur[kRlimitNoFile]) {
                rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                break;
            }
            const int32_t rc = proc->fds.dupFrom(oldFd, minFd);
            if (rc >= 0) {
                if (static_cast<uint64_t>(rc) >= proc->rlimCur[kRlimitNoFile]) {
                    (void)proc->fds.close(rc);
                    rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                    break;
                }
                const FdEntry* duplicated = proc->fds.getConst(rc);
                if (duplicated != nullptr)
                    updateVfsPipeRef(*duplicated, true);
            }
            rep.regs[0] = rc >= 0 ? static_cast<uint64_t>(rc) : static_cast<uint64_t>(kErrMFile);
            break;
        }
        case PosixOp::Fcntl: {
            FdEntry* entry = proc != nullptr ? proc->fds.get(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            const uint64_t cmd = req.regs[2];
            if (cmd == 1ULL) {
                rep.regs[0] = entry->cloexec ? 1ULL : 0ULL;
            } else if (cmd == 2ULL) {
                entry->cloexec = (req.regs[3] != 0ULL);
                rep.regs[0] = 0ULL;
            } else if (cmd == 3ULL) {
                rep.regs[0] = static_cast<uint64_t>(entry->flags);
            } else if (cmd == 4ULL) {
                const uint32_t mod = static_cast<uint32_t>(req.regs[3])
                    & (victorios::fs::kOpenAppend | victorios::fs::kOpenNonBlock);
                entry->flags = (entry->flags & 3U) | mod;
                rep.regs[0] = 0ULL;
            } else {
                rep.regs[0] = 0ULL;
            }
            break;
        }
        case PosixOp::FcntlLock: {
            const int32_t fd = static_cast<int32_t>(req.regs[1]);
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(fd) : nullptr;
            if (entry == nullptr || (entry->kind != FdKind::VfsFile && entry->kind != FdKind::Directory)) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (proc == nullptr || clientBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            FcntlLockWire wire { };
            copySpan(reinterpret_cast<uint8_t*>(&wire), clientBuf->data, sizeof(wire));
            int64_t start = wire.fl.l_start;
            if (wire.fl.l_whence == 1) {
                start += static_cast<int64_t>(entry->offset);
            } else if (wire.fl.l_whence == 2) {
                IpcMessage sReq { };
                IpcMessage sRep { };
                sReq.label = static_cast<uint64_t>(VfsOp::Fstat);
                sReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
                if (sysIpcCall(2U, &sReq, &sRep) != 0LL
                    || static_cast<int64_t>(sRep.regs[0]) != 0LL) {
                    rep.regs[0] = static_cast<uint64_t>(kErrIo);
                    break;
                }
                start += static_cast<int64_t>(sRep.regs[2]);
            }
            if (start < 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            if (wire.cmd == 5LL) {
                victorios::sys::FileLock found { };
                const int64_t rc = g_fileLocks.getLock(wire.dev, wire.ino, proc->pid,
                    wire.fl.l_type, start, wire.fl.l_len, found);
                wire.fl.l_type = found.used ? found.type : static_cast<int16_t>(victorios::sys::FileLockType::Unlock);
                wire.fl.l_pid = found.used ? found.pid : 0;
                copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(&wire), sizeof(wire));
                rep.regs[0] = static_cast<uint64_t>(rc);
            } else if (wire.cmd == 6LL || wire.cmd == 7LL) {
                victorios::sys::FileLock conflict { };
                const int64_t rc = g_fileLocks.setLock(wire.dev, wire.ino, proc->pid,
                    wire.fl.l_type, start, wire.fl.l_len, wire.cmd == 7LL, conflict);
                if (rc != 0LL && conflict.used) {
                    wire.fl.l_type = conflict.type;
                    wire.fl.l_pid = conflict.pid;
                    copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(&wire), sizeof(wire));
                }
                rep.regs[0] = static_cast<uint64_t>(rc);
            } else {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
            }
            break;
        }
        case PosixOp::Fsync: {
            const int32_t fd = static_cast<int32_t>(req.regs[1]);
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(fd) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind == FdKind::VfsFile || entry->kind == FdKind::Directory
                || entry->kind == FdKind::Shm) {
                IpcMessage vReq { };
                IpcMessage vRep { };
                vReq.label = static_cast<uint64_t>(VfsOp::Sync);
                rep.regs[0] = sysIpcCall(2U, &vReq, &vRep) == 0LL
                    ? vRep.regs[0]
                    : static_cast<uint64_t>(kErrIo);
            } else {
                rep.regs[0] = 0ULL;
            }
            break;
        }
        case PosixOp::MqOpen: {
            const bool create = (req.regs[2] & 0x40ULL) != 0ULL;
            const bool excl = (req.regs[2] & 0x80ULL) != 0ULL;
            const uint32_t mode = static_cast<uint32_t>(req.regs[3]);
            victorios::sys::PosixMqAttr attr { };
            if (create && clientBuf != nullptr)
                copySpan(reinterpret_cast<uint8_t*>(&attr), clientBuf->data, sizeof(attr));
            const int64_t rc = g_posixMqs.mqOpen(
                clientBuf != nullptr ? clientBuf->path : nullptr,
                create, excl, mode, create ? &attr : nullptr);
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = rc >= 0LL ? static_cast<uint64_t>(rc) : 0ULL;
            break;
        }
        case PosixOp::MqClose: {
            rep.regs[0] = static_cast<uint64_t>(
                g_posixMqs.mqClose(static_cast<int32_t>(req.regs[1])));
            break;
        }
        case PosixOp::MqUnlink: {
            rep.regs[0] = static_cast<uint64_t>(
                g_posixMqs.mqUnlink(clientBuf != nullptr ? clientBuf->path : nullptr));
            break;
        }
        case PosixOp::MqSend: {
            const int32_t id = static_cast<int32_t>(req.regs[1]);
            const uint32_t prio = static_cast<uint32_t>(req.regs[2]);
            const size_t len = static_cast<size_t>(req.regs[3]);
            const size_t bounded = len < victorios::sys::kMaxPosixMqMsgBytes
                ? len
                : victorios::sys::kMaxPosixMqMsgBytes;
            const int64_t rc = g_posixMqs.mqSend(id, prio, clientBuf->data, bounded);
            rep.regs[0] = static_cast<uint64_t>(rc);
            // A send to an empty queue with a registered mq_notify arms a
            // one-shot signal delivery to the registering process.
            if (rc == 0LL) {
                int32_t notifyPid = 0;
                int32_t notifySig = 0;
                if (g_posixMqs.takeNotify(id, notifyPid, notifySig) && notifySig > 0
                    && notifySig < 32) {
                    ProcessEntry* target = g_procs.findProcess(notifyPid);
                    if (target != nullptr && target->state == ProcessState::Running) {
                        if (target->kernelTid != 0ULL)
                            (void)sysKillTid(target->kernelTid, static_cast<uint32_t>(notifySig));
                        (void)g_procs.sendSignal(notifyPid, static_cast<uint32_t>(notifySig));
                    }
                }
            }
            break;
        }
        case PosixOp::MqRecv: {
            const int32_t id = static_cast<int32_t>(req.regs[1]);
            const size_t cap = static_cast<size_t>(req.regs[2]);
            const size_t bounded = cap < victorios::ipc::kIpcPayloadMax
                ? cap
                : victorios::ipc::kIpcPayloadMax;
            size_t outLen = 0U;
            uint32_t outPrio = 0U;
            const int64_t rc = g_posixMqs.mqRecv(
                id, clientBuf->data, bounded, outLen, outPrio);
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = static_cast<uint64_t>(outLen);
            rep.regs[2] = static_cast<uint64_t>(outPrio);
            break;
        }
        case PosixOp::MqGetAttr: {
            victorios::sys::PosixMqAttr attr { };
            const int64_t rc = g_posixMqs.mqGetAttr(static_cast<int32_t>(req.regs[1]), attr);
            if (rc == 0LL && clientBuf != nullptr)
                copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(&attr), sizeof(attr));
            rep.regs[0] = static_cast<uint64_t>(rc);
            break;
        }
        case PosixOp::MqSetAttr: {
            victorios::sys::PosixMqAttr attr { };
            copySpan(reinterpret_cast<uint8_t*>(&attr), clientBuf->data, sizeof(attr));
            rep.regs[0] = static_cast<uint64_t>(
                g_posixMqs.mqSetAttr(static_cast<int32_t>(req.regs[1]), attr.flags));
            break;
        }
        case PosixOp::MqNotify: {
            const int32_t callerPid = proc != nullptr ? proc->pid : 0;
            rep.regs[0] = static_cast<uint64_t>(g_posixMqs.mqNotify(
                static_cast<int32_t>(req.regs[1]), callerPid,
                static_cast<int32_t>(req.regs[2]), req.regs[3] != 0ULL));
            break;
        }
        case PosixOp::MqWaiter: {
            rep.regs[0] = static_cast<uint64_t>(g_posixMqs.mqWaiter(
                static_cast<int32_t>(req.regs[1]), static_cast<int64_t>(req.regs[2])));
            break;
        }
        case PosixOp::SemOpen: {
            const bool create = (req.regs[2] & 0x40ULL) != 0ULL;
            const bool excl = (req.regs[2] & 0x80ULL) != 0ULL;
            const uint32_t mode = static_cast<uint32_t>(req.regs[3] & 0xFFFFULL);
            const uint32_t value = static_cast<uint32_t>(req.regs[3] >> 16U);
            // Named semaphores are always accessed read-write; a reopen of an
            // existing object must pass a read-write DAC check against its mode.
            const int64_t rc = g_posixSems.semOpen(
                clientBuf != nullptr ? clientBuf->path : nullptr, create, excl, mode, value,
                proc != nullptr ? &proc->creds : nullptr, victorios::sys::kSemOpenAccessMask);
            // Allocate the shared backing page on first use so clients can
            // wait on a futex word shared across processes.
            if (rc >= 0LL && g_posixSems.semBacking(static_cast<int32_t>(rc)) == 0ULL) {
                int32_t curValue = 0;
                (void)g_posixSems.semGetValue(static_cast<int32_t>(rc), curValue);
                const int64_t mapped = victorios::user::sysVmMap(0ULL, 4096ULL, 3ULL);
                if (mapped > 0LL) {
                    auto* page = reinterpret_cast<int32_t*>(static_cast<uintptr_t>(mapped));
                    page[0] = curValue;
                    page[1] = 0;
                    (void)g_posixSems.semAttachBacking(
                        static_cast<int32_t>(rc), static_cast<uint64_t>(mapped), curValue);
                }
            }
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = rc >= 0LL ? static_cast<uint64_t>(rc) : 0ULL;
            break;
        }
        case PosixOp::SemInfo: {
            const int32_t id = static_cast<int32_t>(req.regs[1]);
            const uint64_t backing = g_posixSems.semBacking(id);
            if (backing == 0ULL) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            int32_t curValue = 0;
            (void)g_posixSems.semGetValue(id, curValue);
            if (clientBuf != nullptr) {
                const int64_t phys = victorios::user::sysQueryVirtPhys(backing);
                *reinterpret_cast<uint64_t*>(clientBuf->data) = phys > 0LL ? static_cast<uint64_t>(phys) : 0ULL;
            }
            rep.regs[0] = 0ULL;
            rep.regs[1] = 1ULL;
            rep.regs[2] = static_cast<uint64_t>(static_cast<int64_t>(curValue));
            break;
        }
        case PosixOp::SemClose: {
            rep.regs[0] = static_cast<uint64_t>(
                g_posixSems.semClose(static_cast<int32_t>(req.regs[1])));
            break;
        }
        case PosixOp::SemUnlink: {
            rep.regs[0] = static_cast<uint64_t>(g_posixSems.semUnlink(
                clientBuf != nullptr ? clientBuf->path : nullptr,
                proc != nullptr ? &proc->creds : nullptr));
            break;
        }
        case PosixOp::PosixSemCtl: {
            const int32_t id = static_cast<int32_t>(req.regs[1]);
            const int64_t cmd = static_cast<int64_t>(req.regs[2]);
            if (cmd == 1LL) {
                const bool nonblock = req.regs[3] != 0ULL;
                rep.regs[0] = static_cast<uint64_t>(
                    g_posixSems.semWait(id, 0LL, nonblock));
            } else if (cmd == 2LL) {
                rep.regs[0] = static_cast<uint64_t>(g_posixSems.semPost(id));
                // Wake clients blocked on the shared futex word.
                const uint64_t backing = g_posixSems.semBacking(id);
                if (backing != 0ULL) {
                    (void)victorios::user::rawSyscall3(
                        static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake),
                        backing, 1ULL, 0ULL);
                }
            } else if (cmd == 3LL) {
                int32_t value = 0;
                const int64_t rc = g_posixSems.semGetValue(id, value);
                rep.regs[0] = static_cast<uint64_t>(rc);
                rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(value));
            } else {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
            }
            break;
        }
        case PosixOp::Fork: {
            const int32_t parentPid = isM6Caller && proc != nullptr
                ? proc->pid
                : static_cast<int32_t>(req.regs[0]);
            // Enforce `RLIMIT_NPROC`: count live processes of the caller's real uid.
            if (proc != nullptr) {
                const uint64_t nprocLimit = proc->rlimCur[victorios::sys::kRlimitNProc];
                if (nprocLimit != victorios::sys::kRlimInfinity) {
                    uint64_t live = 0ULL;
                    for (size_t idx = 0U; idx < victorios::sys::kMaxProcesses; ++idx) {
                        const victorios::sys::ProcessEntry* e = g_procs.entryAt(idx);
                        if (e != nullptr && e->state != victorios::sys::ProcessState::Unused
                            && e->creds.uid == proc->creds.uid)
                            ++live;
                    }
                    if (live >= nprocLimit) {
                        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrAgain);
                        break;
                    }
                }
            }
            const uint32_t childSlot = isM6Caller ? g_procs.allocateFreeClientSlot() : 0U;
            if (isM6Caller && childSlot == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrAgain);
                break;
            }
            const int32_t childPid = g_procs.forkProcess(parentPid);
            if (childPid <= 0) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoMem);
                break;
            }
            ProcessEntry* childProc = g_procs.findProcess(childPid);
            if (childProc != nullptr) {
                childProc->clientSlot = childSlot;
                updateTablePipeRefs(childProc->fds, true);
            }
            rep.regs[0] = static_cast<uint64_t>(childPid);
            rep.regs[1] = static_cast<uint64_t>(childSlot);
            break;
        }
        case PosixOp::WaitPid: {
            const int32_t parentPid = isM6Caller && proc != nullptr
                ? proc->pid
                : static_cast<int32_t>(req.regs[0]);
            const int32_t target = static_cast<int32_t>(req.regs[1]);
            const uint32_t waitOptions = static_cast<uint32_t>(req.regs[2]);
            for (size_t idx = 0U; idx < victorios::sys::kMaxProcesses; ++idx) {
                ProcessEntry* child = g_procs.entryAt(idx);
                if (child == nullptr || child->state != ProcessState::Running
                    || child->ppid != parentPid || child->kernelTid == 0ULL)
                    continue;
                const int64_t q = sysQueryTidExit(child->kernelTid);
                if (q > 0LL) {
                    if (isM6Caller)
                        updateTablePipeRefs(child->fds, false);
                    (void)g_procs.markExited(child->pid, static_cast<int32_t>(q - 1LL));
                } else if (q < 0LL) {
                    int32_t fatalSig = 6;
                    for (uint32_t bit = 1U; bit < 32U; ++bit) {
                        if (bit == kSigChld || bit == 18U || bit == 23U || bit == 28U)
                            continue;
                        if ((child->pendingSignals & (1U << bit)) != 0U) {
                            fatalSig = static_cast<int32_t>(bit);
                            break;
                        }
                    }
                    if (isM6Caller)
                        updateTablePipeRefs(child->fds, false);
                    (void)g_procs.markExited(child->pid, 128 + fatalSig);
                }
            }
            int32_t status = 0;
            const int32_t rc = g_procs.waitChild(parentPid, target, status, waitOptions);
            rep.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(rc));
            rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(status));
            rep.regs[2] = 0ULL;
            rep.regs[3] = 0ULL;
            if (rc > 0) {
                for (size_t idx = 0U; idx < victorios::sys::kMaxProcesses; ++idx) {
                    const ProcessEntry* done = g_procs.entryAt(idx);
                    if (done != nullptr && done->pid == rc) {
                        rep.regs[2] = done->exitUserTicks;
                        rep.regs[3] = done->exitSysTicks;
                        break;
                    }
                }
            }
            break;
        }
        case PosixOp::Kill: {
            int32_t targetPid = static_cast<int32_t>(isM6Caller ? req.regs[1] : req.regs[0]);
            const uint32_t sig = static_cast<uint32_t>(isM6Caller ? req.regs[2] : req.regs[1]);
            if (sig > 64U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            if (targetPid > 0) {
                ProcessEntry* targetProc = g_procs.findProcess(targetPid);
                if (targetProc == nullptr || targetProc->state != ProcessState::Running) {
                    rep.regs[0] = static_cast<uint64_t>(kErrSrch);
                    break;
                }
                if (proc != nullptr && !canSignal(proc->creds, *targetProc)) {
                    rep.regs[0] = static_cast<uint64_t>(kErrPerm);
                    break;
                }
                if (sig == 0U) {
                    rep.regs[0] = 0ULL;
                    break;
                }
                if (targetProc->kernelTid != 0ULL)
                    (void)sysKillTid(targetProc->kernelTid, sig);
                rep.regs[0] = sig < 32U
                    ? static_cast<uint64_t>(g_procs.sendSignal(targetPid, sig))
                    : 0ULL;
                // Stop/continue signals trigger SIGCHLD to the parent with proper si_code.
                if (sig == 19U || sig == 20U || sig == 21U || sig == 22U || sig == 18U) {
                    ProcessEntry* parent = g_procs.findProcess(targetProc->ppid);
                    if (parent != nullptr && parent->state == ProcessState::Running
                        && parent->kernelTid != 0ULL) {
                        const int32_t cldCode = (sig == 18U) ? 6 : 5;
                        (void)sysSigQueue(parent->kernelTid, kSigChld, cldCode,
                            static_cast<uint32_t>(targetPid));
                    }
                }
                break;
            }
            // Process-group and broadcast selectors: 0 is caller's group, -1 is all, < -1 is a group.
            const int32_t groupSel = targetPid == 0 && proc != nullptr
                ? proc->pgid
                : (targetPid == -1 ? -1 : -targetPid);
            bool found = false;
            bool denied = false;
            for (size_t idx = 0U; idx < kMaxProcesses; ++idx) {
                ProcessEntry* target = g_procs.entryAt(idx);
                if (target == nullptr || target->state != ProcessState::Running)
                    continue;
                if (groupSel != -1 && target->pgid != groupSel)
                    continue;
                if (proc != nullptr && !canSignal(proc->creds, *target)) {
                    denied = true;
                    continue;
                }
                found = true;
                if (sig == 0U)
                    continue;
                // Never stop or continue the broadcaster itself: tools such as
                // killall5 send SIGSTOP to all processes and must keep running
                // to send the matching SIGCONT.
                if ((sig == 18U || sig == 19U || sig == 20U || sig == 21U || sig == 22U)
                    && proc != nullptr && target->kernelTid != 0ULL
                    && target->kernelTid == proc->kernelTid)
                    continue;
                if (target->kernelTid != 0ULL)
                    (void)sysKillTid(target->kernelTid, sig);
                if (sig < 32U)
                    (void)g_procs.sendSignal(target->pid, sig);
            }
            if (!found) {
                rep.regs[0] = static_cast<uint64_t>(kErrSrch);
                break;
            }
            rep.regs[0] = denied ? static_cast<uint64_t>(kErrPerm) : 0ULL;
            break;
        }
        case PosixOp::SigQueueVal: {
            // sigqueue() by pid: resolve the target process and enforce the
            // same permission rules as kill() before queueing the signal.
            const int32_t targetPid = static_cast<int32_t>(req.regs[1]);
            const uint32_t sig = static_cast<uint32_t>(req.regs[2]);
            const uint64_t value = req.regs[3];
            ProcessEntry* targetProc = targetPid == 0 && proc != nullptr
                ? proc
                : g_procs.findProcess(targetPid);
            if (targetProc == nullptr || targetProc->state != ProcessState::Running) {
                rep.regs[0] = static_cast<uint64_t>(kErrSrch);
                break;
            }
            if (proc != nullptr && !canSignal(proc->creds, *targetProc)) {
                rep.regs[0] = static_cast<uint64_t>(kErrPerm);
                break;
            }
            if (targetProc->kernelTid == 0ULL) {
                rep.regs[0] = static_cast<uint64_t>(kErrSrch);
                break;
            }
            if (sig == 0U) {
                rep.regs[0] = 0ULL; // existence check only
                break;
            }
            const int32_t callerPid = proc != nullptr ? proc->pid : 0;
            // si_code SI_QUEUE (-1) with the sender pid and queued payload.
            rep.regs[0] = static_cast<uint64_t>(sysSigQueueVal(targetProc->kernelTid, sig,
                -1, static_cast<uint32_t>(callerPid), value));
            break;
        }
        case PosixOp::SetNoCldWait: {
            if (proc != nullptr)
                proc->noCldWait = (req.regs[1] != 0ULL);
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::ExitProc: {
            ProcessEntry* target = (isM6Caller && proc != nullptr && req.regs[0] == 0ULL)
                ? proc
                : g_procs.findProcess(static_cast<int32_t>(req.regs[0]));
            if (target == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            if (isM6Caller)
                updateTablePipeRefs(target->fds, false);
            g_fileLocks.releaseProcess(target->pid);
            dropFileMmapCache(target->pid, -1);
            target->exitUserTicks = req.regs[2];
            target->exitSysTicks = req.regs[3];
            const bool ok = g_procs.markExited(target->pid, static_cast<int32_t>(req.regs[1]));
            rep.regs[0] = ok ? 0ULL : static_cast<uint64_t>(kErrNoEnt);
            break;
        }
        case PosixOp::GetPid: {
            rep.regs[0] = proc != nullptr ? static_cast<uint64_t>(proc->pid) : static_cast<uint64_t>(kErrNoEnt);
            break;
        }
        case PosixOp::GetPpid: {
            rep.regs[0] = proc != nullptr ? static_cast<uint64_t>(proc->ppid) : static_cast<uint64_t>(kErrNoEnt);
            break;
        }
        case PosixOp::ExecNotify: {
            if (proc != nullptr) {
                closeCloexecWithNotify(proc->fds);
                proc->hasExeced = true;
                proc->noCldWait = false;
                if (req.regs[2] != 0ULL)
                    proc->kernelTid = req.regs[2];
                const size_t pathLen = static_cast<size_t>(req.regs[1]);
                if (pathLen > 0U) {
                    const victorios::types::StringView execPath = readPathFromBuffer(*clientBuf, pathLen);
                    g_procs.setComm(proc->pid, execPath.data(), execPath.size());
                    const size_t execResolved = resolveClientPathToVfs(proc, clientBuf, pathLen, vfsBuf);
                    if (execResolved != 0U) {
                        IpcMessage sReq { };
                        IpcMessage sRep { };
                        sReq.label = static_cast<uint64_t>(VfsOp::Stat);
                        sReq.regs[0] = static_cast<uint64_t>(execResolved);
                        if (sysIpcCall(2U, &sReq, &sRep) == 0LL
                            && static_cast<int64_t>(sRep.regs[0]) == 0LL) {
                            const uint32_t fileMode = static_cast<uint32_t>(
                                (sRep.regs[1] >> 16U) & 07777ULL);
                            StatExtMeta meta { };
                            copySpan(reinterpret_cast<uint8_t*>(&meta), vfsBuf->data, sizeof(meta));
                            if ((fileMode & victorios::sys::kModeSetUid) != 0U) {
                                proc->creds.uid = meta.uid;
                                proc->creds.euid = meta.uid;
                                proc->creds.suid = meta.uid;
                            }
                            if ((fileMode & victorios::sys::kModeSetGid) != 0U) {
                                proc->creds.gid = meta.gid;
                                proc->creds.egid = meta.gid;
                                proc->creds.sgid = meta.gid;
                            }
                        }
                    }
                }
            }
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::ReportReaped: {
            const uint64_t reapedTid = req.regs[1];
            const int32_t exitStatus = static_cast<int32_t>(static_cast<int64_t>(req.regs[2]));
            for (size_t idx = 0U; idx < victorios::sys::kMaxProcesses; ++idx) {
                ProcessEntry* target = g_procs.entryAt(idx);
                if (target != nullptr && target->state == ProcessState::Running
                    && target->kernelTid == reapedTid) {
                    if (isM6Caller)
                        updateTablePipeRefs(target->fds, false);
                    (void)g_procs.markExited(target->pid, exitStatus);
                    break;
                }
            }
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::PollFd: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind == FdKind::Console) {
                rep.regs[0] = 0ULL;
                rep.regs[1] = 0x100ULL;
                break;
            }
            if (entry->kind == FdKind::PipeRead || entry->kind == FdKind::PipeWrite) {
                IpcMessage vReq { };
                IpcMessage vRep { };
                vReq.label = static_cast<uint64_t>(VfsOp::PipePoll);
                vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
                vReq.regs[1] = (entry->kind == FdKind::PipeWrite) ? 1ULL : 0ULL;
                if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                    rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                    break;
                }
                rep.regs[0] = vRep.regs[0];
                rep.regs[1] = vRep.regs[1];
                break;
            }
            if (entry->kind == FdKind::Socket) {
                IpcMessage nReq { };
                IpcMessage nRep { };
                nReq.label = static_cast<uint64_t>(NetOp::PollFd);
                nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
                if (sysIpcCall(5U, &nReq, &nRep) != 0LL) {
                    rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                    break;
                }
                rep.regs[0] = nRep.regs[0];
                rep.regs[1] = nRep.regs[1];
                break;
            }
            if (entry->kind == FdKind::PtyMaster || entry->kind == FdKind::PtySlave) {
                uint32_t events = 0U;
                const int64_t rc = (entry->kind == FdKind::PtyMaster)
                    ? g_ptys.pollMaster(entry->backendId, events)
                    : g_ptys.pollSlave(entry->backendId, events);
                rep.regs[0] = static_cast<uint64_t>(rc);
                rep.regs[1] = static_cast<uint64_t>(events);
                break;
            }
            rep.regs[0] = 0ULL;
            rep.regs[1] = 0x05ULL;
            break;
        }
        case PosixOp::Fstat: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind == FdKind::ProcDir || entry->kind == FdKind::ProcFile) {
                ProcPathKind procKind = ProcPathKind::None;
                int32_t procPid = 0;
                ProcFs::unpackHandle(entry->backendId, procKind, procPid);
                fillProcStatReply(procKind, procPid, -1, true, rep);
                clearStatExtMeta(clientBuf);
                break;
            }
            if (entry->kind == FdKind::Console) {
                clearStatExtMeta(clientBuf);
                rep.regs[0] = 0ULL;
                rep.regs[1] = static_cast<uint64_t>(NodeKind::CharDevice)
                    | (static_cast<uint64_t>(DeviceKind::Console) << 8U)
                    | (0666ULL << 16U);
                rep.regs[2] = 0ULL;
                rep.regs[3] = 2ULL;
                break;
            }
            if (entry->kind == FdKind::PipeRead || entry->kind == FdKind::PipeWrite) {
                clearStatExtMeta(clientBuf);
                rep.regs[0] = 0ULL;
                rep.regs[1] = 5ULL | (0600ULL << 16U);
                rep.regs[2] = 0ULL;
                rep.regs[3] = static_cast<uint64_t>(100 + entry->backendId);
                break;
            }
            if (entry->kind == FdKind::Socket) {
                clearStatExtMeta(clientBuf);
                rep.regs[0] = 0ULL;
                rep.regs[1] = 6ULL | (0777ULL << 16U);
                rep.regs[2] = 0ULL;
                rep.regs[3] = static_cast<uint64_t>(300 + entry->backendId);
                break;
            }
            if (entry->kind == FdKind::PtyMaster || entry->kind == FdKind::PtySlave) {
                clearStatExtMeta(clientBuf);
                rep.regs[0] = 0ULL;
                rep.regs[1] = static_cast<uint64_t>(NodeKind::CharDevice) | (0620ULL << 16U);
                rep.regs[2] = 0ULL;
                rep.regs[3] = static_cast<uint64_t>(400 + entry->backendId);
                break;
            }
            if (entry->kind == FdKind::Shm) {
                const size_t slot = static_cast<size_t>(entry->backendId);
                if (slot >= kMaxShmObjects || !g_shm[slot].used) {
                    rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                    break;
                }
                clearStatExtMeta(clientBuf);
                rep.regs[0] = 0ULL;
                rep.regs[1] = 7ULL | (static_cast<uint64_t>(g_shm[slot].mode != 0U ? g_shm[slot].mode : 0600U) << 16U);
                rep.regs[2] = g_shm[slot].sizeBytes;
                rep.regs[3] = static_cast<uint64_t>(1000 + slot);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Fstat);
            vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (static_cast<int64_t>(vRep.regs[0]) == 0LL && clientBuf != nullptr)
                copySpan(clientBuf->data, vfsBuf->data, sizeof(StatExtMeta));
            rep.regs[0] = vRep.regs[0];
            rep.regs[1] = vRep.regs[1];
            rep.regs[2] = vRep.regs[2];
            rep.regs[3] = vRep.regs[3];
            break;
        }
        case PosixOp::Lseek: {
            FdEntry* entry = proc != nullptr ? proc->fds.get(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            uint64_t fileSize = 0ULL;
            if (entry->kind == FdKind::ProcFile) {
                ProcPathKind procKind = ProcPathKind::None;
                int32_t procPid = 0;
                ProcFs::unpackHandle(entry->backendId, procKind, procPid);
                char tmp[512] { };
                fileSize = static_cast<uint64_t>(renderProcFile(procKind, procPid, tmp, sizeof(tmp)));
            } else if (entry->kind == FdKind::VfsFile) {
                IpcMessage vReq { };
                IpcMessage vRep { };
                vReq.label = static_cast<uint64_t>(VfsOp::Fstat);
                vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
                if (sysIpcCall(2U, &vReq, &vRep) == 0LL && static_cast<int64_t>(vRep.regs[0]) == 0LL)
                    fileSize = vRep.regs[2];
            }
            const int64_t nextOff = proc->fds.seek(static_cast<int32_t>(req.regs[1]),
                static_cast<int64_t>(req.regs[2]), static_cast<int32_t>(req.regs[3]), fileSize);
            rep.regs[0] = static_cast<uint64_t>(nextOff);
            break;
        }
        case PosixOp::GetDents: {
            FdEntry* entry = proc != nullptr ? proc->fds.get(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind == FdKind::ProcDir) {
                ProcPathKind procKind = ProcPathKind::None;
                int32_t procPid = 0;
                ProcFs::unpackHandle(entry->backendId, procKind, procPid);
                char nameBuf[kIpcPathMax] { };
                bool isDir = false;
                uint64_t ino = 0ULL;
                int64_t nameLen = 0LL;
                NodeKind dentKind = NodeKind::File;
                if (procKind == ProcPathKind::RootDir) {
                    nameLen = ProcFs::listRootEntry(
                        g_procs, static_cast<size_t>(entry->offset), nameBuf, sizeof(nameBuf), isDir, ino);
                    dentKind = isDir ? NodeKind::Directory : NodeKind::File;
                } else if (procKind == ProcPathKind::PidDir) {
                    nameLen = ProcFs::listPidEntry(
                        procPid, static_cast<size_t>(entry->offset), nameBuf, sizeof(nameBuf), ino);
                    if (nameLen == 2LL && nameBuf[0] == 'f' && nameBuf[1] == 'd')
                        dentKind = NodeKind::Directory;
                    else if (nameLen == 3LL && nameBuf[0] == 'c' && nameBuf[1] == 'w' && nameBuf[2] == 'd')
                        dentKind = NodeKind::Symlink;
                } else if (procKind == ProcPathKind::PidFdDir) {
                    const ProcessEntry* target = g_procs.findProcess(procPid);
                    if (target != nullptr) {
                        nameLen = ProcFs::listPidFdEntry(
                            target->fds, static_cast<size_t>(entry->offset), nameBuf, sizeof(nameBuf), ino);
                    }
                    dentKind = NodeKind::Symlink;
                }
                if (nameLen > 0LL) {
                    ++entry->offset;
                    const size_t copyLen = static_cast<size_t>(nameLen) < kIpcPathMax
                        ? static_cast<size_t>(nameLen)
                        : (kIpcPathMax - 1U);
                    for (size_t c = 0U; c < copyLen; ++c)
                        clientBuf->path[c] = nameBuf[c];
                    clientBuf->path[copyLen] = '\0';
                }
                rep.regs[0] = static_cast<uint64_t>(nameLen);
                rep.regs[1] = static_cast<uint64_t>(dentKind);
                rep.regs[2] = ino;
                break;
            }
            if (entry->kind != FdKind::Directory) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotDir);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::ReadDir);
            vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            vReq.regs[1] = entry->offset;
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const int64_t nameLen = static_cast<int64_t>(vRep.regs[0]);
            if (nameLen > 0LL) {
                ++entry->offset;
                const size_t copyLen = static_cast<size_t>(nameLen) < kIpcPathMax
                    ? static_cast<size_t>(nameLen)
                    : (kIpcPathMax - 1U);
                for (size_t c = 0U; c < copyLen; ++c)
                    clientBuf->path[c] = vfsBuf->path[c];
                clientBuf->path[copyLen] = '\0';
            }
            rep.regs[0] = static_cast<uint64_t>(nameLen);
            rep.regs[1] = vRep.regs[1];
            rep.regs[2] = vRep.regs[2];
            break;
        }
        case PosixOp::Mkdir: {
            const size_t copied = resolveClientPathToVfs(
                proc, clientBuf, static_cast<size_t>(req.regs[1]), vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Mkdir);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            rep.regs[0] = vRep.regs[0];
            break;
        }
        case PosixOp::Mkfifo: {
            const size_t copied = resolveClientPathToVfs(
                proc, clientBuf, static_cast<size_t>(req.regs[1]), vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const uint32_t umaskBits = proc != nullptr ? proc->umask : 0022U;
            const uint32_t mode = static_cast<uint32_t>(req.regs[2]) & ~umaskBits & 0777U;
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Mkfifo);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            vReq.regs[1] = static_cast<uint64_t>(mode);
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            rep.regs[0] = vRep.regs[0];
            break;
        }
        case PosixOp::Unlink: {
            const size_t copied = resolveClientPathToVfs(
                proc, clientBuf, static_cast<size_t>(req.regs[1]), vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Unlink);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            rep.regs[0] = vRep.regs[0];
            break;
        }
        case PosixOp::GetCwd: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            const size_t len = boundedLength(proc->cwd, kMaxCwdLen);
            const size_t rootLen = boundedLength(proc->rootDir, kMaxCwdLen);
            size_t viewOff = 0U;
            if (rootLen > 1U && len >= rootLen) {
                bool inside = true;
                for (size_t i = 0U; i < rootLen; ++i) {
                    if (proc->cwd[i] != proc->rootDir[i]) {
                        inside = false;
                        break;
                    }
                }
                if (inside && (len == rootLen || proc->cwd[rootLen] == '/'))
                    viewOff = len == rootLen ? len : rootLen;
            }
            if (viewOff == len) {
                const size_t copied = copyPathToBuffer(*clientBuf, victorios::types::StringView("/", 1U));
                rep.regs[0] = static_cast<uint64_t>(copied);
            } else {
                const size_t copied = copyPathToBuffer(
                    *clientBuf, victorios::types::StringView(proc->cwd + viewOff, len - viewOff));
                rep.regs[0] = static_cast<uint64_t>(copied);
            }
            break;
        }
        case PosixOp::Chdir: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            const size_t copied = resolveClientPathToVfs(
                proc, clientBuf, static_cast<size_t>(req.regs[1]), vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            int32_t chdirPid = 0;
            int32_t chdirFd = -1;
            const ProcPathKind chdirKind = ProcFs::parsePathWithCaller(
                victorios::types::StringView(vfsBuf->path, copied), proc->pid, chdirPid, chdirFd);
            if (chdirKind != ProcPathKind::None) {
                if (!isProcTargetValid(chdirKind, chdirPid, chdirFd)) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                    break;
                }
                if (chdirKind == ProcPathKind::PidCwd) {
                    const ProcessEntry* target = g_procs.findProcess(chdirPid);
                    if (target == nullptr || target->state == ProcessState::Unused) {
                        rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                        break;
                    }
                    const size_t tLen = boundedLength(target->cwd, kMaxCwdLen);
                    rep.regs[0] = g_procs.setCwd(proc->pid, target->cwd, tLen)
                        ? 0ULL
                        : static_cast<uint64_t>(kErrNameTooLong);
                    break;
                }
                if (chdirKind == ProcPathKind::SelfLink) {
                    char selfBuf[32] { };
                    size_t selfLen = 0U;
                    ProcFs::appendText(selfBuf, sizeof(selfBuf), selfLen, "/proc/");
                    ProcFs::appendI64(selfBuf, sizeof(selfBuf), selfLen, chdirPid);
                    rep.regs[0] = g_procs.setCwd(proc->pid, selfBuf, selfLen)
                        ? 0ULL
                        : static_cast<uint64_t>(kErrNameTooLong);
                    break;
                }
                if (chdirKind != ProcPathKind::RootDir && chdirKind != ProcPathKind::PidDir
                    && chdirKind != ProcPathKind::PidFdDir) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNotDir);
                    break;
                }
                rep.regs[0] = g_procs.setCwd(proc->pid, vfsBuf->path, copied)
                    ? 0ULL
                    : static_cast<uint64_t>(kErrNameTooLong);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Stat);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL || static_cast<int64_t>(vRep.regs[0]) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            if (static_cast<NodeKind>(vRep.regs[1] & 0xFFULL) != NodeKind::Directory) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotDir);
                break;
            }
            rep.regs[0] = g_procs.setCwd(proc->pid, vfsBuf->path, copied)
                ? 0ULL
                : static_cast<uint64_t>(kErrNameTooLong);
            break;
        }
        case PosixOp::Fchdir: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            const FdEntry* entry = proc->fds.getConst(static_cast<int32_t>(req.regs[1]));
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind == FdKind::ProcDir) {
                ProcPathKind procKind = ProcPathKind::None;
                int32_t procPid = 0;
                ProcFs::unpackHandle(entry->backendId, procKind, procPid);
                char procPath[32] { };
                const size_t pPos = formatProcDirPath(procKind, procPid, procPath, sizeof(procPath));
                rep.regs[0] = g_procs.setCwd(proc->pid, procPath, pPos)
                    ? 0ULL
                    : static_cast<uint64_t>(kErrNameTooLong);
                break;
            }
            if (entry->kind != FdKind::Directory) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotDir);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::GetPath);
            vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const int64_t pathLen = static_cast<int64_t>(vRep.regs[0]);
            if (pathLen <= 0LL) {
                rep.regs[0] = static_cast<uint64_t>(pathLen < 0LL ? pathLen : kErrNoEnt);
                break;
            }
            rep.regs[0] = g_procs.setCwd(proc->pid, vfsBuf->path, static_cast<size_t>(pathLen))
                ? 0ULL
                : static_cast<uint64_t>(kErrNameTooLong);
            break;
        }
        case PosixOp::Lstat: {
            const size_t copied = resolveClientPathToVfs(
                proc, clientBuf, static_cast<size_t>(req.regs[1]), vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            int32_t procPid = 0;
            int32_t procFd = -1;
            const ProcPathKind procKind = ProcFs::parsePathWithCaller(
                victorios::types::StringView(vfsBuf->path, copied), proc != nullptr ? proc->pid : 1,
                procPid, procFd);
            if (procKind != ProcPathKind::None) {
                fillProcStatReply(procKind, procPid, procFd, false, rep);
                clearStatExtMeta(clientBuf);
                break;
            }
            int32_t ptsLstatId = -1;
            if (PtyTable::parsePtsPath(victorios::types::StringView(vfsBuf->path, copied), ptsLstatId)) {
                if (!g_ptys.isActive(ptsLstatId)) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                    break;
                }
                clearStatExtMeta(clientBuf);
                rep.regs[0] = 0ULL;
                rep.regs[1] = static_cast<uint64_t>(NodeKind::CharDevice) | (0620ULL << 16U);
                rep.regs[2] = 0ULL;
                rep.regs[3] = static_cast<uint64_t>(400 + ptsLstatId);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Lstat);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            if (static_cast<int64_t>(vRep.regs[0]) == 0LL && clientBuf != nullptr)
                copySpan(clientBuf->data, vfsBuf->data, sizeof(StatExtMeta));
            rep.regs[0] = vRep.regs[0];
            rep.regs[1] = vRep.regs[1];
            rep.regs[2] = vRep.regs[2];
            rep.regs[3] = vRep.regs[3];
            break;
        }
        case PosixOp::Symlink: {
            const victorios::types::StringView target = readPathFromBuffer(
                *clientBuf, static_cast<size_t>(req.regs[1]));
            const size_t tLen = copyPathToBuffer(*vfsBuf, target);
            const char* cwdRaw = proc != nullptr ? proc->cwd : "/";
            const victorios::types::StringView cwd(cwdRaw, boundedLength(cwdRaw, kMaxCwdLen));
            const size_t limit2 = static_cast<size_t>(req.regs[2]) < (kIpcPathMax - 1U)
                ? static_cast<size_t>(req.regs[2])
                : (kIpcPathMax - 1U);
            size_t actual2 = 0U;
            while (actual2 < limit2 && clientBuf->data[actual2] != '\0')
                ++actual2;
            size_t lLen = 0U;
            if (!VfsCore::resolvePath(cwd,
                    victorios::types::StringView(reinterpret_cast<const char*>(clientBuf->data), actual2),
                    reinterpret_cast<char*>(vfsBuf->data), kIpcPathMax, lLen)) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Symlink);
            vReq.regs[0] = static_cast<uint64_t>(tLen);
            vReq.regs[1] = static_cast<uint64_t>(lLen);
            rep.regs[0] = sysIpcCall(2U, &vReq, &vRep) == 0LL
                ? vRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::Readlink: {
            const size_t copied = resolveClientPathToVfs(
                proc, clientBuf, static_cast<size_t>(req.regs[1]), vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            int32_t procPid = 0;
            int32_t procFd = -1;
            const ProcPathKind procKind = ProcFs::parsePathWithCaller(
                victorios::types::StringView(vfsBuf->path, copied), proc != nullptr ? proc->pid : 1,
                procPid, procFd);
            if (procKind == ProcPathKind::SelfLink) {
                char pidBuf[24] { };
                size_t pidLen = 0U;
                ProcFs::appendI64(pidBuf, sizeof(pidBuf), pidLen, procPid);
                const size_t maxOut = req.regs[2] < kIpcDataMax
                    ? static_cast<size_t>(req.regs[2])
                    : kIpcDataMax;
                const size_t outLen = pidLen < maxOut ? pidLen : maxOut;
                copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(pidBuf), outLen);
                rep.regs[0] = static_cast<uint64_t>(outLen);
                break;
            }
            if (procKind == ProcPathKind::PidFdEntry) {
                const ProcessEntry* target = g_procs.findProcess(procPid);
                const FdEntry* entry = target != nullptr ? target->fds.getConst(procFd) : nullptr;
                if (entry == nullptr) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                    break;
                }
                char targetBuf[kIpcPathMax] { };
                size_t targetLen = 0U;
                if (entry->kind == FdKind::Console) {
                    ProcFs::appendText(targetBuf, sizeof(targetBuf), targetLen, "/dev/console");
                } else if (entry->kind == FdKind::PtyMaster) {
                    ProcFs::appendText(targetBuf, sizeof(targetBuf), targetLen, "/dev/ptmx");
                } else if (entry->kind == FdKind::PtySlave) {
                    targetLen = PtyTable::formatPtsPath(entry->backendId, targetBuf, sizeof(targetBuf));
                } else if (entry->kind == FdKind::PipeRead || entry->kind == FdKind::PipeWrite) {
                    ProcFs::appendText(targetBuf, sizeof(targetBuf), targetLen, "pipe:[");
                    ProcFs::appendI64(targetBuf, sizeof(targetBuf), targetLen, entry->backendId);
                    ProcFs::appendText(targetBuf, sizeof(targetBuf), targetLen, "]");
                } else if (entry->kind == FdKind::VfsFile || entry->kind == FdKind::Directory
                    || entry->kind == FdKind::Rtc) {
                    IpcMessage pReq { };
                    IpcMessage pRep { };
                    pReq.label = static_cast<uint64_t>(VfsOp::GetPath);
                    pReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
                    if (sysIpcCall(2U, &pReq, &pRep) == 0LL && static_cast<int64_t>(pRep.regs[0]) > 0LL) {
                        const size_t pLen = static_cast<size_t>(pRep.regs[0]) < sizeof(targetBuf)
                            ? static_cast<size_t>(pRep.regs[0])
                            : (sizeof(targetBuf) - 1U);
                        copySpan(reinterpret_cast<uint8_t*>(targetBuf),
                            reinterpret_cast<const uint8_t*>(vfsBuf->path), pLen);
                        targetLen = pLen;
                    } else {
                        ProcFs::appendText(targetBuf, sizeof(targetBuf), targetLen, "/");
                    }
                } else {
                    ProcFs::appendText(targetBuf, sizeof(targetBuf), targetLen, "/proc/self");
                }
                const size_t maxOut = req.regs[2] < kIpcDataMax
                    ? static_cast<size_t>(req.regs[2])
                    : kIpcDataMax;
                const size_t outLen = targetLen < maxOut ? targetLen : maxOut;
                copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(targetBuf), outLen);
                rep.regs[0] = static_cast<uint64_t>(outLen);
                break;
            }
            if (procKind == ProcPathKind::PidCwd) {
                const ProcessEntry* target = g_procs.findProcess(procPid);
                if (target == nullptr || target->state == ProcessState::Unused) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                    break;
                }
                const size_t cwdLen = boundedLength(target->cwd, kMaxCwdLen);
                const size_t maxOut = req.regs[2] < kIpcDataMax
                    ? static_cast<size_t>(req.regs[2])
                    : kIpcDataMax;
                const size_t outLen = cwdLen < maxOut ? cwdLen : maxOut;
                copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(target->cwd), outLen);
                rep.regs[0] = static_cast<uint64_t>(outLen);
                break;
            }
            if (procKind != ProcPathKind::None) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Readlink);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            vReq.regs[1] = req.regs[2];
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const int64_t rc = static_cast<int64_t>(vRep.regs[0]);
            if (rc > 0LL)
                copySpan(clientBuf->data, vfsBuf->data, static_cast<size_t>(rc));
            rep.regs[0] = vRep.regs[0];
            break;
        }
        case PosixOp::Rename:
        case PosixOp::Link: {
            size_t l1 = 0U;
            size_t l2 = 0U;
            if (!resolveDualPathsToVfs(proc, clientBuf, static_cast<size_t>(req.regs[1]),
                    static_cast<size_t>(req.regs[2]), vfsBuf, l1, l2)) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(
                static_cast<PosixOp>(req.label) == PosixOp::Rename ? VfsOp::Rename : VfsOp::Link);
            vReq.regs[0] = static_cast<uint64_t>(l1);
            vReq.regs[1] = static_cast<uint64_t>(l2);
            rep.regs[0] = sysIpcCall(2U, &vReq, &vRep) == 0LL
                ? vRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::Rmdir: {
            const size_t copied = resolveClientPathToVfs(
                proc, clientBuf, static_cast<size_t>(req.regs[1]), vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Rmdir);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            rep.regs[0] = sysIpcCall(2U, &vReq, &vRep) == 0LL
                ? vRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::Chmod: {
            const size_t copied = resolveClientPathToVfs(
                proc, clientBuf, static_cast<size_t>(req.regs[1]), vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Chmod);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            vReq.regs[1] = req.regs[2];
            rep.regs[0] = sysIpcCall(2U, &vReq, &vRep) == 0LL
                ? vRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::Fchmod: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::VfsFile && entry->kind != FdKind::Directory) {
                rep.regs[0] = 0ULL;
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Fchmod);
            vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            vReq.regs[1] = req.regs[2];
            rep.regs[0] = sysIpcCall(2U, &vReq, &vRep) == 0LL
                ? vRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::Truncate: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind == FdKind::Shm) {
                const size_t slot = static_cast<size_t>(entry->backendId);
                const uint64_t newLen = req.regs[2];
                if (slot >= kMaxShmObjects || !g_shm[slot].used) {
                    rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                    break;
                }
                // ftruncate on a read-only shared memory descriptor fails.
                if ((entry->flags & 3U) == 0U) {
                    rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                    break;
                }
                const uint64_t pages = (newLen + 4095ULL) / 4096ULL;
                if (pages > kMaxShmPages) {
                    rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                    break;
                }
                if (g_shm[slot].physBase == 0ULL && pages > 0U) {
                    const int64_t mapped = sysVmMap(0ULL, pages * 4096ULL, 3ULL);
                    if (mapped <= 0LL) {
                        rep.regs[0] = static_cast<uint64_t>(kErrNoMem);
                        break;
                    }
                    const int64_t phys = sysQueryVirtPhys(static_cast<uint64_t>(mapped));
                    if (phys <= 0LL) {
                        (void)sysVmUnmap(static_cast<uint64_t>(mapped), pages * 4096ULL);
                        rep.regs[0] = static_cast<uint64_t>(kErrFault);
                        break;
                    }
                    g_shm[slot].virtBacking = static_cast<uint64_t>(mapped);
                    g_shm[slot].physBase = static_cast<uint64_t>(phys);
                }
                g_shm[slot].sizeBytes = newLen;
                rep.regs[0] = 0ULL;
                break;
            }
            if (entry->kind != FdKind::VfsFile) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Truncate);
            vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            vReq.regs[1] = req.regs[2];
            rep.regs[0] = sysIpcCall(2U, &vReq, &vRep) == 0LL
                ? vRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::Umask: {
            if (proc == nullptr) {
                rep.regs[0] = 0022ULL;
                break;
            }
            const uint32_t old = proc->umask;
            if (req.regs[2] != 0ULL)
                proc->umask = static_cast<uint32_t>(req.regs[1]) & 0777U;
            rep.regs[0] = static_cast<uint64_t>(old);
            break;
        }
        case PosixOp::GetRlimit: {
            const size_t resIdx = static_cast<size_t>(req.regs[1]);
            if (proc == nullptr || resIdx >= kMaxRlimitSlots) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            rep.regs[0] = 0ULL;
            rep.regs[1] = proc->rlimCur[resIdx];
            rep.regs[2] = proc->rlimMax[resIdx];
            break;
        }
        case PosixOp::SetRlimit: {
            const size_t resIdx = static_cast<size_t>(req.regs[1]);
            if (proc == nullptr || resIdx >= kMaxRlimitSlots) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            if (req.regs[2] > req.regs[3]) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            proc->rlimCur[resIdx] = req.regs[2];
            proc->rlimMax[resIdx] = req.regs[3];
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::GetPriority: {
            const int32_t who = static_cast<int32_t>(req.regs[2]);
            ProcessEntry* target = (who == 0) ? proc : g_procs.findProcess(who);
            if (target == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrSrch);
                break;
            }
            rep.regs[0] = 0ULL;
            rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(target->niceValue));
            break;
        }
        case PosixOp::SetPriority: {
            const int32_t who = static_cast<int32_t>(req.regs[2]);
            ProcessEntry* target = (who == 0) ? proc : g_procs.findProcess(who);
            if (target == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrSrch);
                break;
            }
            int32_t val = static_cast<int32_t>(static_cast<int64_t>(req.regs[3]));
            if (val < -20)
                val = -20;
            if (val > 19)
                val = 19;
            target->niceValue = val;
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::GetScheduler: {
            const int32_t pidArg = static_cast<int32_t>(req.regs[1]);
            ProcessEntry* target = (pidArg == 0) ? proc : g_procs.findProcess(pidArg);
            if (target == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrSrch);
                break;
            }
            rep.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(target->schedPolicy));
            break;
        }
        case PosixOp::SetScheduler: {
            const int32_t pidArg = static_cast<int32_t>(req.regs[1]);
            ProcessEntry* target = (pidArg == 0) ? proc : g_procs.findProcess(pidArg);
            if (target == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrSrch);
                break;
            }
            const int32_t policy = static_cast<int32_t>(req.regs[2]);
            const int32_t prio = static_cast<int32_t>(static_cast<int64_t>(req.regs[3]));
            if (prio < 0 || prio > 99) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            // POSIX: non-root callers get EPERM for SCHED_FIFO/SCHED_RR (policy 1 or 2).
            if ((policy == 1 || policy == 2) && proc != nullptr
                && proc->creds.euid != victorios::sys::kRootUid) {
                rep.regs[0] = static_cast<uint64_t>(kErrPerm);
                break;
            }
            target->schedPolicy = policy;
            target->schedPriority = prio;
            if (target->kernelTid != 0ULL) {
                (void)victorios::user::rawSyscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::SchedSetPolicy),
                    target->kernelTid, static_cast<uint64_t>(policy),
                    static_cast<uint64_t>(prio));
            }
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::GetParam: {
            const int32_t pidArg = static_cast<int32_t>(req.regs[1]);
            ProcessEntry* target = (pidArg == 0) ? proc : g_procs.findProcess(pidArg);
            if (target == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrSrch);
                break;
            }
            rep.regs[0] = 0ULL;
            rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(target->schedPriority));
            break;
        }
        case PosixOp::SetParam: {
            const int32_t pidArg = static_cast<int32_t>(req.regs[1]);
            ProcessEntry* target = (pidArg == 0) ? proc : g_procs.findProcess(pidArg);
            if (target == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrSrch);
                break;
            }
            const int32_t prio = static_cast<int32_t>(static_cast<int64_t>(req.regs[2]));
            if (prio < 0 || prio > 99) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            // POSIX: non-root callers get EPERM when the current policy is RT.
            if ((target->schedPolicy == 1 || target->schedPolicy == 2) && proc != nullptr
                && proc->creds.euid != victorios::sys::kRootUid) {
                rep.regs[0] = static_cast<uint64_t>(kErrPerm);
                break;
            }
            target->schedPriority = prio;
            if (target->kernelTid != 0ULL) {
                (void)victorios::user::rawSyscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::SchedSetPolicy),
                    target->kernelTid, static_cast<uint64_t>(target->schedPolicy),
                    static_cast<uint64_t>(prio));
            }
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::RegisterTid: {
            if (proc != nullptr) {
                if (req.regs[2] != 0ULL) {
                    ProcessEntry* target = g_procs.findProcess(static_cast<int32_t>(req.regs[2]));
                    if (target != nullptr && (target == proc || target->ppid == proc->pid))
                        target->kernelTid = req.regs[1];
                } else {
                    proc->kernelTid = req.regs[1];
                }
            }
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::Isatty: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            const bool isTty = (entry->kind == FdKind::Console
                || entry->kind == FdKind::PtyMaster
                || entry->kind == FdKind::PtySlave);
            rep.regs[0] = isTty ? 0ULL : static_cast<uint64_t>(kErrNotTty);
            break;
        }
        case PosixOp::MsgGet: {
            rep.regs[0] = static_cast<uint64_t>(g_sysv.msgget(
                static_cast<int32_t>(req.regs[1]), static_cast<int32_t>(req.regs[2]),
                currentEpochSeconds()));
            break;
        }
        case PosixOp::MsgCtl: {
            SysvMsgQueue q { };
            q.mode = static_cast<uint32_t>(req.regs[3] & 0777ULL);
            q.qbytes = req.regs[3] >> 16U;
            const int64_t rc = g_sysv.msgctl(static_cast<int32_t>(req.regs[1]),
                static_cast<int32_t>(req.regs[2]), q, currentEpochSeconds());
            rep.regs[0] = static_cast<uint64_t>(rc);
            if (rc == 0LL && static_cast<int32_t>(req.regs[2]) == kIpcStat) {
                rep.regs[1] = static_cast<uint64_t>(q.mode)
                    | (static_cast<uint64_t>(q.qnum) << 16U)
                    | (static_cast<uint64_t>(q.cbytes) << 32U);
                rep.regs[2] = (static_cast<uint64_t>(static_cast<uint32_t>(q.lspid)))
                    | (static_cast<uint64_t>(static_cast<uint32_t>(q.lrpid)) << 32U);
                rep.regs[3] = static_cast<uint64_t>(q.stime);
                *reinterpret_cast<int64_t*>(clientBuf->data) = q.rtime;
                *reinterpret_cast<int64_t*>(clientBuf->data + 8U) = q.ctime;
                *reinterpret_cast<uint64_t*>(clientBuf->data + 16U) = q.qbytes;
            }
            break;
        }
        case PosixOp::MsgSnd: {
            const int32_t callerPid = proc != nullptr ? proc->pid : 1;
            const int64_t mtype = static_cast<int64_t>(req.regs[2]);
            const size_t len = static_cast<size_t>(req.regs[3]);
            rep.regs[0] = static_cast<uint64_t>(g_sysv.msgsnd(
                static_cast<int32_t>(req.regs[1]), mtype, clientBuf->data, len, callerPid,
                currentEpochSeconds()));
            break;
        }
        case PosixOp::MsgRcv: {
            const int32_t callerPid = proc != nullptr ? proc->pid : 1;
            int64_t outType = 0LL;
            const int64_t rc = g_sysv.msgrcv(static_cast<int32_t>(req.regs[1]),
                static_cast<int64_t>(req.regs[2]), outType, clientBuf->data,
                static_cast<size_t>(req.regs[3]), callerPid, currentEpochSeconds());
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = static_cast<uint64_t>(outType);
            break;
        }
        case PosixOp::SemGet: {
            rep.regs[0] = static_cast<uint64_t>(g_sysv.semget(
                static_cast<int32_t>(req.regs[1]), static_cast<int32_t>(req.regs[2]),
                static_cast<int32_t>(req.regs[3]), currentEpochSeconds()));
            break;
        }
        case PosixOp::SemOp: {
            const int32_t callerPid = proc != nullptr ? proc->pid : 1;
            const uint16_t semNum = static_cast<uint16_t>(req.regs[2] & 0xFFFFULL);
            const int16_t op = static_cast<int16_t>((req.regs[2] >> 16U) & 0xFFFFULL);
            const int16_t flg = static_cast<int16_t>(req.regs[3] & 0xFFFFULL);
            rep.regs[0] = static_cast<uint64_t>(g_sysv.semop(
                static_cast<int32_t>(req.regs[1]), semNum, op, flg, callerPid,
                currentEpochSeconds()));
            break;
        }
        case PosixOp::SemCtl: {
            const int32_t callerPid = proc != nullptr ? proc->pid : 1;
            const int32_t semid = static_cast<int32_t>(req.regs[1] & 0xFFFFFFFFULL);
            const int32_t semNum = static_cast<int32_t>(req.regs[1] >> 32U);
            const int32_t cmd = static_cast<int32_t>(req.regs[2]);
            const int32_t argVal = static_cast<int32_t>(static_cast<int64_t>(req.regs[3]));
            SysvSemSet semInfo { };
            const int64_t rc = g_sysv.semctl(
                semid, semNum, cmd, argVal, semInfo, callerPid, currentEpochSeconds());
            rep.regs[0] = static_cast<uint64_t>(rc);
            if (rc >= 0LL && cmd == kIpcStat) {
                rep.regs[1] = static_cast<uint64_t>(semInfo.mode)
                    | (static_cast<uint64_t>(semInfo.nsems) << 16U);
                rep.regs[2] = static_cast<uint64_t>(semInfo.otime);
                rep.regs[3] = static_cast<uint64_t>(semInfo.ctime);
            }
            break;
        }
        case PosixOp::ShmGet: {
            const int32_t callerPid = proc != nullptr ? proc->pid : 1;
            const int64_t shmid = g_sysv.shmget(
                static_cast<int32_t>(req.regs[1]), req.regs[2],
                static_cast<int32_t>(req.regs[3]), callerPid, currentEpochSeconds());
            if (shmid >= 0LL) {
                // New segments get a real shared backing store so that
                // `shmat` mappings in different processes see the same memory.
                auto* seg = g_sysv.shmAt(static_cast<int32_t>(shmid));
                if (seg != nullptr && seg->physBase == 0ULL && seg->sizeBytes > 0ULL) {
                    const uint64_t pages = (seg->sizeBytes + 4095ULL) / 4096ULL;
                    if (pages > kMaxShmPages) {
                        SysvShmSeg dummy { };
                        (void)g_sysv.shmctl(static_cast<int32_t>(shmid), kIpcRmid, 0U,
                            dummy, callerPid, currentEpochSeconds());
                        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoMem);
                        break;
                    }
                    const int64_t mapped = victorios::user::sysVmMap(0ULL, pages * 4096ULL, 3ULL);
                    const int64_t phys = mapped > 0LL
                        ? victorios::user::sysQueryVirtPhys(static_cast<uint64_t>(mapped))
                        : -1LL;
                    if (mapped <= 0LL || phys <= 0LL) {
                        if (mapped > 0LL)
                            (void)victorios::user::sysVmUnmap(static_cast<uint64_t>(mapped), pages * 4096ULL);
                        SysvShmSeg dummy { };
                        (void)g_sysv.shmctl(static_cast<int32_t>(shmid), kIpcRmid, 0U,
                            dummy, callerPid, currentEpochSeconds());
                        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoMem);
                        break;
                    }
                    seg->virtBacking = static_cast<uint64_t>(mapped);
                    seg->physBase = static_cast<uint64_t>(phys);
                }
            }
            rep.regs[0] = static_cast<uint64_t>(shmid);
            break;
        }
        case PosixOp::ShmCtl: {
            const int32_t callerPid = proc != nullptr ? proc->pid : 1;
            SysvShmSeg seg { };
            const int32_t cmd = static_cast<int32_t>(req.regs[2]);
            if (cmd == kIpcRmid) {
                // Release the shared backing store before the segment is reset.
                auto* oldSeg = g_sysv.shmAt(static_cast<int32_t>(req.regs[1]));
                if (oldSeg != nullptr && oldSeg->virtBacking != 0ULL) {
                    const uint64_t pages = (oldSeg->sizeBytes + 4095ULL) / 4096ULL;
                    (void)victorios::user::sysVmUnmap(oldSeg->virtBacking, pages * 4096ULL);
                }
            }
            const int64_t rc = g_sysv.shmctl(static_cast<int32_t>(req.regs[1]),
                cmd, static_cast<uint32_t>(req.regs[3]), seg, callerPid, currentEpochSeconds());
            rep.regs[0] = static_cast<uint64_t>(rc);
            if (rc == 0LL && (cmd == kIpcStat || cmd == kShmAttach)) {
                rep.regs[1] = static_cast<uint64_t>(seg.mode)
                    | (static_cast<uint64_t>(seg.nattch) << 16U);
                rep.regs[2] = seg.sizeBytes;
                rep.regs[3] = (static_cast<uint64_t>(static_cast<uint32_t>(seg.cpid)))
                    | (static_cast<uint64_t>(static_cast<uint32_t>(seg.lpid)) << 32U);
                if (clientBuf != nullptr) {
                    *reinterpret_cast<int64_t*>(clientBuf->data) = seg.atime;
                    *reinterpret_cast<int64_t*>(clientBuf->data + 8U) = seg.dtime;
                    *reinterpret_cast<int64_t*>(clientBuf->data + 16U) = seg.ctime;
                    // Per-page physical frames of the shared backing for `shmat`.
                    auto* segPtr = g_sysv.shmAt(static_cast<int32_t>(req.regs[1]));
                    const uint64_t segPages = seg.sizeBytes > 0ULL
                        ? (seg.sizeBytes + 4095ULL) / 4096ULL
                        : 0ULL;
                    const uint64_t outPages = segPages < kMaxSharedInfoPages
                        ? segPages
                        : kMaxSharedInfoPages;
                    auto* physArr = reinterpret_cast<uint64_t*>(clientBuf->data + 24U);
                    for (uint64_t i = 0ULL; i < kMaxSharedInfoPages; ++i)
                        physArr[i] = 0ULL;
                    for (uint64_t i = 0ULL; i < outPages; ++i) {
                        const uint64_t vaddr = segPtr != nullptr && segPtr->virtBacking != 0ULL
                            ? segPtr->virtBacking + i * 4096ULL
                            : 0ULL;
                        const int64_t p = vaddr != 0ULL
                            ? victorios::user::sysQueryVirtPhys(vaddr)
                            : -1LL;
                        physArr[i] = p > 0LL ? static_cast<uint64_t>(p) : 0ULL;
                    }
                }
            }
            break;
        }
        case PosixOp::Socket: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            if (proc->fds.openCount() >= proc->rlimCur[kRlimitNoFile]) {
                rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                break;
            }
            const uint32_t rawType = static_cast<uint32_t>(req.regs[2]);
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::Socket);
            nReq.regs[0] = req.regs[1];
            nReq.regs[1] = static_cast<uint64_t>(rawType & 0xFFU);
            nReq.regs[2] = req.regs[3];
            if (sysIpcCall(5U, &nReq, &nRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const int64_t sockId = static_cast<int64_t>(nRep.regs[0]);
            if (sockId < 0LL) {
                rep.regs[0] = static_cast<uint64_t>(sockId);
                break;
            }
            const bool nonBlock = (rawType & 0x800U) != 0U;
            const bool cloexec = (rawType & 0x80000U) != 0U;
            const int32_t fd = proc->fds.allocate(FdEntry { FdKind::Socket,
                static_cast<int32_t>(sockId), 0ULL, nonBlock ? kOpenNonBlock : 0U, cloexec });
            if (fd < 0) {
                IpcMessage cReq { };
                IpcMessage cRep { };
                cReq.label = static_cast<uint64_t>(NetOp::Close);
                cReq.regs[0] = static_cast<uint64_t>(sockId);
                (void)sysIpcCall(5U, &cReq, &cRep);
                rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                break;
            }
            rep.regs[0] = static_cast<uint64_t>(fd);
            break;
        }
        case PosixOp::Bind: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::Socket) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotSock);
                break;
            }
            copySpan(reinterpret_cast<uint8_t*>(netBuf->path),
                reinterpret_cast<const uint8_t*>(clientBuf->path), kIpcPathMax);
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::Bind);
            nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            if (sysIpcCall(5U, &nReq, &nRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            rep.regs[0] = nRep.regs[0];
            if (static_cast<int64_t>(nRep.regs[0]) == 0LL) {
                copySpan(reinterpret_cast<uint8_t*>(clientBuf->path),
                    reinterpret_cast<const uint8_t*>(netBuf->path), kIpcPathMax);
            }
            break;
        }
        case PosixOp::Listen: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::Socket) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotSock);
                break;
            }
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::Listen);
            nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            rep.regs[0] = sysIpcCall(5U, &nReq, &nRep) == 0LL
                ? nRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::Accept: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            const FdEntry* entry = proc->fds.getConst(static_cast<int32_t>(req.regs[1]));
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::Socket) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotSock);
                break;
            }
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::Accept);
            nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            if (sysIpcCall(5U, &nReq, &nRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const int64_t newSockId = static_cast<int64_t>(nRep.regs[0]);
            if (newSockId < 0LL) {
                rep.regs[0] = static_cast<uint64_t>(newSockId);
                break;
            }
            const uint32_t flags = static_cast<uint32_t>(req.regs[2]);
            const bool nonBlock = (flags & 0x800U) != 0U;
            const bool cloexec = (flags & 0x80000U) != 0U;
            const int32_t fd = proc->fds.allocate(FdEntry { FdKind::Socket,
                static_cast<int32_t>(newSockId), 0ULL, nonBlock ? kOpenNonBlock : 0U, cloexec });
            if (fd < 0) {
                IpcMessage cReq { };
                IpcMessage cRep { };
                cReq.label = static_cast<uint64_t>(NetOp::Close);
                cReq.regs[0] = static_cast<uint64_t>(newSockId);
                (void)sysIpcCall(5U, &cReq, &cRep);
                rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                break;
            }
            copySpan(reinterpret_cast<uint8_t*>(clientBuf->path),
                reinterpret_cast<const uint8_t*>(netBuf->path), kIpcPathMax);
            rep.regs[0] = static_cast<uint64_t>(fd);
            break;
        }
        case PosixOp::Connect: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::Socket) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotSock);
                break;
            }
            copySpan(reinterpret_cast<uint8_t*>(netBuf->path),
                reinterpret_cast<const uint8_t*>(clientBuf->path), kIpcPathMax);
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::Connect);
            nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            rep.regs[0] = sysIpcCall(5U, &nReq, &nRep) == 0LL
                ? nRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::SockSend: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::Socket) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotSock);
                break;
            }
            const size_t len = req.regs[2] < kIpcDataMax
                ? static_cast<size_t>(req.regs[2])
                : kIpcDataMax;
            if (req.regs[3] != 0ULL) {
                copySpan(reinterpret_cast<uint8_t*>(netBuf->path),
                    reinterpret_cast<const uint8_t*>(clientBuf->path), kIpcPathMax);
            }
            copySpan(netBuf->data, clientBuf->data, len);
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::SendTo);
            nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            nReq.regs[1] = static_cast<uint64_t>(len);
            nReq.regs[2] = req.regs[3];
            rep.regs[0] = sysIpcCall(5U, &nReq, &nRep) == 0LL
                ? nRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::SockRecv: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::Socket) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotSock);
                break;
            }
            const size_t maxBytes = req.regs[2] < kIpcDataMax
                ? static_cast<size_t>(req.regs[2])
                : kIpcDataMax;
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::RecvFrom);
            nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            nReq.regs[1] = static_cast<uint64_t>(maxBytes);
            nReq.regs[2] = req.regs[3];
            if (sysIpcCall(5U, &nReq, &nRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const int64_t got = static_cast<int64_t>(nRep.regs[0]);
            if (got >= 0LL) {
                copySpan(reinterpret_cast<uint8_t*>(clientBuf->path),
                    reinterpret_cast<const uint8_t*>(netBuf->path), kIpcPathMax);
                if (got > 0LL)
                    copySpan(clientBuf->data, netBuf->data, static_cast<size_t>(got));
            }
            rep.regs[0] = static_cast<uint64_t>(got);
            break;
        }
        case PosixOp::SockShutdown: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::Socket) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotSock);
                break;
            }
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::Shutdown);
            nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            nReq.regs[1] = req.regs[2];
            rep.regs[0] = sysIpcCall(5U, &nReq, &nRep) == 0LL
                ? nRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::SockName: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::Socket) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotSock);
                break;
            }
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::SockName);
            nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            if (sysIpcCall(5U, &nReq, &nRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            rep.regs[0] = nRep.regs[0];
            if (static_cast<int64_t>(nRep.regs[0]) == 0LL) {
                copySpan(reinterpret_cast<uint8_t*>(clientBuf->path),
                    reinterpret_cast<const uint8_t*>(netBuf->path), kIpcPathMax);
            }
            break;
        }
        case PosixOp::PeerName: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::Socket) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotSock);
                break;
            }
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::PeerName);
            nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            if (sysIpcCall(5U, &nReq, &nRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            rep.regs[0] = nRep.regs[0];
            if (static_cast<int64_t>(nRep.regs[0]) == 0LL) {
                copySpan(reinterpret_cast<uint8_t*>(clientBuf->path),
                    reinterpret_cast<const uint8_t*>(netBuf->path), kIpcPathMax);
            }
            break;
        }
        case PosixOp::GetSockOpt: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::Socket) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotSock);
                break;
            }
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::GetSockOpt);
            nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            nReq.regs[1] = req.regs[2];
            nReq.regs[2] = req.regs[3];
            if (sysIpcCall(5U, &nReq, &nRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            rep.regs[0] = nRep.regs[0];
            rep.regs[1] = nRep.regs[1];
            break;
        }
        case PosixOp::SetSockOpt: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::Socket) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotSock);
                break;
            }
            int32_t optVal = 0;
            copySpan(reinterpret_cast<uint8_t*>(&optVal), clientBuf->data, sizeof(optVal));
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::SetSockOpt);
            nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            nReq.regs[1] = req.regs[2];
            nReq.regs[2] = req.regs[3];
            nReq.regs[3] = static_cast<uint64_t>(static_cast<int64_t>(optVal));
            rep.regs[0] = sysIpcCall(5U, &nReq, &nRep) == 0LL
                ? nRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::SocketPair: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            if (proc->fds.openCount() + 2U > proc->rlimCur[kRlimitNoFile]) {
                rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                break;
            }
            const uint32_t rawType = static_cast<uint32_t>(req.regs[2]);
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::SocketPair);
            nReq.regs[0] = req.regs[1];
            nReq.regs[1] = static_cast<uint64_t>(rawType & 0xFFU);
            if (sysIpcCall(5U, &nReq, &nRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            if (static_cast<int64_t>(nRep.regs[0]) < 0LL) {
                rep.regs[0] = nRep.regs[0];
                break;
            }
            const int32_t sA = static_cast<int32_t>(static_cast<int64_t>(nRep.regs[1]));
            const int32_t sB = static_cast<int32_t>(static_cast<int64_t>(nRep.regs[2]));
            const bool nonBlock = (rawType & 0x800U) != 0U;
            const bool cloexec = (rawType & 0x80000U) != 0U;
            const int32_t fdA = proc->fds.allocate(FdEntry { FdKind::Socket,
                sA, 0ULL, nonBlock ? kOpenNonBlock : 0U, cloexec });
            const int32_t fdB = fdA >= 0
                ? proc->fds.allocate(FdEntry { FdKind::Socket,
                      sB, 0ULL, nonBlock ? kOpenNonBlock : 0U, cloexec })
                : -1;
            if (fdA < 0 || fdB < 0) {
                if (fdA >= 0)
                    (void)proc->fds.close(fdA);
                IpcMessage cReq { };
                IpcMessage cRep { };
                cReq.label = static_cast<uint64_t>(NetOp::Close);
                cReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(sA));
                (void)sysIpcCall(5U, &cReq, &cRep);
                cReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(sB));
                (void)sysIpcCall(5U, &cReq, &cRep);
                rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                break;
            }
            rep.regs[0] = 0ULL;
            rep.regs[1] = static_cast<uint64_t>(fdA);
            rep.regs[2] = static_cast<uint64_t>(fdB);
            break;
        }
        case PosixOp::Sync: {
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Sync);
            rep.regs[0] = sysIpcCall(2U, &vReq, &vRep) == 0LL
                ? vRep.regs[0]
                : static_cast<uint64_t>(kErrIo);
            break;
        }
        case PosixOp::StatFs: {
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::StatFs);
            const bool byPath = (req.regs[1] != 0ULL);
            if (byPath) {
                const size_t copied = resolveClientPathToVfs(
                    proc, clientBuf, static_cast<size_t>(req.regs[2]), vfsBuf);
                if (copied == 0U) {
                    rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                    break;
                }
                vReq.regs[0] = 1ULL;
                vReq.regs[1] = static_cast<uint64_t>(copied);
                vReq.regs[2] = static_cast<uint64_t>(-1LL);
            } else {
                const FdEntry* entry = proc != nullptr
                    ? proc->fds.getConst(static_cast<int32_t>(req.regs[3]))
                    : nullptr;
                if (entry == nullptr) {
                    rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                    break;
                }
                vReq.regs[0] = 0ULL;
                vReq.regs[1] = 0ULL;
                vReq.regs[2] = entry->kind == FdKind::VfsFile || entry->kind == FdKind::Directory
                    ? static_cast<uint64_t>(static_cast<int64_t>(entry->backendId))
                    : static_cast<uint64_t>(-1LL);
            }
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrIo);
                break;
            }
            if (static_cast<int64_t>(vRep.regs[0]) == 0LL)
                copySpan(clientBuf->data, vfsBuf->data, 40U);
            rep.regs[0] = vRep.regs[0];
            break;
        }
        case PosixOp::RtcTime: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind != FdKind::Rtc) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotTty);
                break;
            }
            const bool isWrite = (req.regs[2] != 0ULL);
            IpcMessage vReq { };
            IpcMessage vRep { };
            if (!isWrite) {
                vReq.label = static_cast<uint64_t>(VfsOp::RtcRead);
                if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                    rep.regs[0] = static_cast<uint64_t>(kErrIo);
                    break;
                }
                if (static_cast<int64_t>(vRep.regs[0]) == 0LL)
                    copySpan(clientBuf->data, vfsBuf->data, sizeof(victorios::hal::RtcDateTime));
                rep.regs[0] = vRep.regs[0];
                rep.regs[1] = vRep.regs[1];
                break;
            }
            if ((entry->flags & 3U) == kOpenReadOnly) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            copySpan(vfsBuf->data, clientBuf->data, sizeof(victorios::hal::RtcDateTime));
            vReq.label = static_cast<uint64_t>(VfsOp::RtcWrite);
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrIo);
                break;
            }
            rep.regs[0] = vRep.regs[0];
            break;
        }
        case PosixOp::PtyCtl: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            const PtyCtlOp ctl = static_cast<PtyCtlOp>(req.regs[2]);
            const bool isPty = (entry->kind == FdKind::PtyMaster || entry->kind == FdKind::PtySlave);
            const bool isTty = (entry->kind == FdKind::Console || isPty);
            if (!isTty) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotTty);
                break;
            }
            switch (ctl) {
            case PtyCtlOp::Ptsname: {
                if (entry->kind != FdKind::PtyMaster || !g_ptys.isActive(entry->backendId)) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNotTty);
                    break;
                }
                char pBuf[32] { };
                const size_t pLen = PtyTable::formatPtsPath(entry->backendId, pBuf, sizeof(pBuf));
                if (pLen == 0U) {
                    rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                    break;
                }
                copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(pBuf), pLen + 1U);
                rep.regs[0] = 0ULL;
                rep.regs[1] = static_cast<uint64_t>(pLen);
                break;
            }
            case PtyCtlOp::Unlockpt: {
                if (entry->kind != FdKind::PtyMaster) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNotTty);
                    break;
                }
                rep.regs[0] = static_cast<uint64_t>(g_ptys.unlock(entry->backendId));
                break;
            }
            case PtyCtlOp::GetPtn: {
                if (entry->kind != FdKind::PtyMaster || !g_ptys.isActive(entry->backendId)) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNotTty);
                    break;
                }
                rep.regs[0] = 0ULL;
                rep.regs[1] = static_cast<uint64_t>(static_cast<uint32_t>(entry->backendId));
                break;
            }
            case PtyCtlOp::Tcgetattr: {
                PtyTermios t { };
                int64_t rc = 0LL;
                if (entry->kind == FdKind::Console)
                    t = g_consoleTermios;
                else
                    rc = g_ptys.getTermios(entry->backendId, t);
                if (rc == 0LL)
                    copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(&t), sizeof(t));
                rep.regs[0] = static_cast<uint64_t>(rc);
                break;
            }
            case PtyCtlOp::Tcsetattr: {
                PtyTermios t { };
                auto* dst = reinterpret_cast<uint8_t*>(&t);
                for (size_t i = 0U; i < sizeof(t); ++i)
                    dst[i] = clientBuf->data[i];
                if (entry->kind == FdKind::Console) {
                    g_consoleTermios = t;
                    rep.regs[0] = 0ULL;
                    rep.regs[1] = 1ULL;
                    break;
                }
                const bool flushIn = (req.regs[3] != 0ULL);
                rep.regs[0] = static_cast<uint64_t>(g_ptys.setTermios(entry->backendId, t, flushIn));
                rep.regs[1] = 0ULL;
                break;
            }
            case PtyCtlOp::Tcgetwinsize: {
                PtyWinsize ws { };
                int64_t rc = 0LL;
                if (entry->kind == FdKind::Console)
                    ws = g_consoleWinsize;
                else
                    rc = g_ptys.getWinsize(entry->backendId, ws);
                if (rc == 0LL)
                    copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(&ws), sizeof(ws));
                rep.regs[0] = static_cast<uint64_t>(rc);
                break;
            }
            case PtyCtlOp::Tcsetwinsize: {
                PtyWinsize ws { };
                auto* dst = reinterpret_cast<uint8_t*>(&ws);
                for (size_t i = 0U; i < sizeof(ws); ++i)
                    dst[i] = clientBuf->data[i];
                if (entry->kind == FdKind::Console) {
                    g_consoleWinsize = ws;
                    rep.regs[0] = 0ULL;
                    break;
                }
                const int64_t rc = g_ptys.setWinsize(entry->backendId, ws);
                if (rc == 0LL)
                    deliverPtySignal(g_ptys.fgPgid(entry->backendId), 28U);
                rep.regs[0] = static_cast<uint64_t>(rc);
                break;
            }
            case PtyCtlOp::Tiocsctty: {
                if (entry->kind == FdKind::Console) {
                    rep.regs[0] = 0ULL;
                    break;
                }
                const int32_t callerPid = proc != nullptr ? proc->pid : 1;
                rep.regs[0] = static_cast<uint64_t>(
                    g_ptys.setControllingSession(entry->backendId, callerPid, callerPid));
                if (proc != nullptr && static_cast<int64_t>(rep.regs[0]) == 0LL)
                    proc->cttyPtyId = entry->backendId;
                break;
            }
            case PtyCtlOp::Tcgetpgrp: {
                if (entry->kind == FdKind::Console) {
                    rep.regs[0] = 0ULL;
                    rep.regs[1] = static_cast<uint64_t>(proc != nullptr ? proc->pid : 1);
                    break;
                }
                const int32_t pgrp = g_ptys.fgPgid(entry->backendId);
                rep.regs[0] = 0ULL;
                rep.regs[1] = static_cast<uint64_t>(pgrp > 0 ? pgrp : (proc != nullptr ? proc->pid : 1));
                break;
            }
            case PtyCtlOp::Tcsetpgrp: {
                if (entry->kind == FdKind::Console) {
                    rep.regs[0] = 0ULL;
                    break;
                }
                const int32_t pgrp = static_cast<int32_t>(static_cast<int64_t>(req.regs[3]));
                rep.regs[0] = static_cast<uint64_t>(g_ptys.setFgPgid(entry->backendId, pgrp));
                break;
            }
            case PtyCtlOp::Ttyname: {
                char nBuf[32] { };
                size_t nLen = 0U;
                if (entry->kind == FdKind::Console) {
                    constexpr char kCon[] = "/dev/console";
                    nLen = sizeof(kCon) - 1U;
                    for (size_t i = 0U; i <= nLen; ++i)
                        nBuf[i] = kCon[i];
                } else if (entry->kind == FdKind::PtyMaster) {
                    constexpr char kPtmx[] = "/dev/ptmx";
                    nLen = sizeof(kPtmx) - 1U;
                    for (size_t i = 0U; i <= nLen; ++i)
                        nBuf[i] = kPtmx[i];
                } else {
                    nLen = PtyTable::formatPtsPath(entry->backendId, nBuf, sizeof(nBuf));
                }
                if (nLen == 0U) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNotTty);
                    break;
                }
                copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(nBuf), nLen + 1U);
                rep.regs[0] = 0ULL;
                rep.regs[1] = static_cast<uint64_t>(nLen);
                break;
            }
            default: {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            }
            break;
        }
        case PosixOp::GetFdPath: {
            if (proc == nullptr || clientBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            const FdEntry* entry = proc->fds.getConst(static_cast<int32_t>(req.regs[1]));
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            const bool requireDir = (req.regs[2] != 0ULL);
            if (entry->kind == FdKind::ProcDir) {
                ProcPathKind procKind = ProcPathKind::None;
                int32_t procPid = 0;
                ProcFs::unpackHandle(entry->backendId, procKind, procPid);
                const size_t pPos = formatProcDirPath(procKind, procPid, clientBuf->path, kIpcPathMax);
                rep.regs[0] = static_cast<uint64_t>(pPos);
                break;
            }
            if (entry->kind != FdKind::Directory
                && (requireDir || (entry->kind != FdKind::VfsFile && entry->kind != FdKind::Rtc))) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotDir);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::GetPath);
            vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const int64_t pathLen = static_cast<int64_t>(vRep.regs[0]);
            if (pathLen <= 0LL) {
                rep.regs[0] = static_cast<uint64_t>(pathLen < 0LL ? pathLen : kErrNoEnt);
                break;
            }
            const size_t copyLen = static_cast<size_t>(pathLen) < (kIpcPathMax - 1U)
                ? static_cast<size_t>(pathLen)
                : (kIpcPathMax - 1U);
            copySpan(reinterpret_cast<uint8_t*>(clientBuf->path),
                reinterpret_cast<const uint8_t*>(vfsBuf->path), copyLen);
            clientBuf->path[copyLen] = '\0';
            rep.regs[0] = static_cast<uint64_t>(copyLen);
            break;
        }
        case PosixOp::Chown: {
            const size_t copied = resolveClientPathToVfs(
                proc, clientBuf, static_cast<size_t>(req.regs[1]), vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            int32_t procPid = 0;
            int32_t procFd = -1;
            const ProcPathKind procKind = ProcFs::parsePathWithCaller(
                victorios::types::StringView(vfsBuf->path, copied), proc != nullptr ? proc->pid : 1,
                procPid, procFd);
            if (procKind != ProcPathKind::None) {
                rep.regs[0] = isProcTargetValid(procKind, procPid, procFd)
                    ? static_cast<uint64_t>(kErrPerm)
                    : static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            int32_t ptsId = -1;
            if (PtyTable::parsePtsPath(victorios::types::StringView(vfsBuf->path, copied), ptsId)) {
                rep.regs[0] = g_ptys.isActive(ptsId) ? 0ULL : static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Chown);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            vReq.regs[1] = static_cast<uint64_t>(static_cast<uint32_t>(req.regs[2] >> 32U));
            vReq.regs[2] = static_cast<uint64_t>(static_cast<uint32_t>(req.regs[2] & 0xFFFFFFFFULL));
            vReq.regs[3] = req.regs[3];
            rep.regs[0] = sysIpcCall(2U, &vReq, &vRep) == 0LL
                ? vRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::Fchown: {
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind == FdKind::ProcDir || entry->kind == FdKind::ProcFile) {
                rep.regs[0] = static_cast<uint64_t>(kErrPerm);
                break;
            }
            if (entry->kind != FdKind::VfsFile && entry->kind != FdKind::Directory) {
                rep.regs[0] = 0ULL;
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Fchown);
            vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            vReq.regs[1] = static_cast<uint64_t>(static_cast<uint32_t>(req.regs[2] >> 32U));
            vReq.regs[2] = static_cast<uint64_t>(static_cast<uint32_t>(req.regs[2] & 0xFFFFFFFFULL));
            rep.regs[0] = sysIpcCall(2U, &vReq, &vRep) == 0LL
                ? vRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::Utimens: {
            if (clientBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const size_t copied = resolveClientPathToVfs(
                proc, clientBuf, static_cast<size_t>(req.regs[1]), vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            int32_t procPid = 0;
            int32_t procFd = -1;
            const ProcPathKind procKind = ProcFs::parsePathWithCaller(
                victorios::types::StringView(vfsBuf->path, copied), proc != nullptr ? proc->pid : 1,
                procPid, procFd);
            if (procKind != ProcPathKind::None) {
                rep.regs[0] = isProcTargetValid(procKind, procPid, procFd)
                    ? static_cast<uint64_t>(kErrPerm)
                    : static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            int32_t ptsId = -1;
            if (PtyTable::parsePtsPath(victorios::types::StringView(vfsBuf->path, copied), ptsId)) {
                rep.regs[0] = g_ptys.isActive(ptsId) ? 0ULL : static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            copySpan(vfsBuf->data, clientBuf->data, sizeof(UtimensPayload));
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Utimens);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            vReq.regs[1] = req.regs[2];
            rep.regs[0] = sysIpcCall(2U, &vReq, &vRep) == 0LL
                ? vRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::Futimens: {
            if (clientBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const FdEntry* entry = proc != nullptr ? proc->fds.getConst(static_cast<int32_t>(req.regs[1])) : nullptr;
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            if (entry->kind == FdKind::ProcDir || entry->kind == FdKind::ProcFile) {
                rep.regs[0] = static_cast<uint64_t>(kErrPerm);
                break;
            }
            if (entry->kind != FdKind::VfsFile && entry->kind != FdKind::Directory) {
                rep.regs[0] = 0ULL;
                break;
            }
            copySpan(vfsBuf->data, clientBuf->data, sizeof(UtimensPayload));
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Futimens);
            vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            vReq.regs[1] = req.regs[2];
            rep.regs[0] = sysIpcCall(2U, &vReq, &vRep) == 0LL
                ? vRep.regs[0]
                : static_cast<uint64_t>(kErrInvalidArg);
            break;
        }
        case PosixOp::GetCreds: {
            if (proc == nullptr || clientBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(&proc->creds),
                sizeof(ProcessCredentials));
            rep.regs[0] = 0ULL;
            rep.regs[1] = static_cast<uint64_t>(sizeof(ProcessCredentials));
            break;
        }
        case PosixOp::SetCreds: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            const size_t argBase = isM6Caller ? 1U : 0U;
            const auto change = static_cast<CredChange>(req.regs[argBase]);
            const uint32_t a = static_cast<uint32_t>(req.regs[argBase + 1U]);
            const uint32_t b = static_cast<uint32_t>(req.regs[argBase + 2U]);
            rep.regs[0] = static_cast<uint64_t>(applyCredChange(proc->creds, change, a, b));
            break;
        }
        case PosixOp::GetGroups: {
            if (proc == nullptr || clientBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            const uint32_t count = proc->creds.ngroups < kMaxGroups ? proc->creds.ngroups : kMaxGroups;
            copySpan(clientBuf->data, reinterpret_cast<const uint8_t*>(proc->creds.groups),
                static_cast<size_t>(count) * sizeof(uint32_t));
            rep.regs[0] = static_cast<uint64_t>(count);
            break;
        }
        case PosixOp::SetGroups: {
            if (proc == nullptr || clientBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            if (!proc->creds.isRoot()) {
                rep.regs[0] = static_cast<uint64_t>(kErrPerm);
                break;
            }
            const uint32_t count = static_cast<uint32_t>(
                isM6Caller ? req.regs[1] : req.regs[0]);
            if (count > kMaxGroups) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            copySpan(reinterpret_cast<uint8_t*>(proc->creds.groups), clientBuf->data,
                static_cast<size_t>(count) * sizeof(uint32_t));
            proc->creds.ngroups = count;
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::Chroot: {
            if (proc == nullptr || clientBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            if (!proc->creds.isRoot()) {
                rep.regs[0] = static_cast<uint64_t>(kErrPerm);
                break;
            }
            const size_t pathLenArg = static_cast<size_t>(
                isM6Caller ? req.regs[1] : req.regs[0]);
            const size_t copied = resolveClientPathToVfs(proc, clientBuf, pathLenArg, vfsBuf);
            if (copied == 0U) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Stat);
            vReq.regs[0] = static_cast<uint64_t>(copied);
            if (sysIpcCall(2U, &vReq, &vRep) != 0LL || static_cast<int64_t>(vRep.regs[0]) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            if (static_cast<NodeKind>(vRep.regs[1] & 0xFFULL) != NodeKind::Directory) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotDir);
                break;
            }
            if (!g_procs.setRootDir(proc->pid, vfsBuf->path, copied)
                || !g_procs.setCwd(proc->pid, vfsBuf->path, copied)) {
                rep.regs[0] = static_cast<uint64_t>(kErrNameTooLong);
                break;
            }
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::GetHostname: {
            if (clientBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const size_t len = boundedLength(g_hostname, sizeof(g_hostname));
            const size_t copied = copyPathToBuffer(
                *clientBuf, victorios::types::StringView(g_hostname, len));
            rep.regs[0] = static_cast<uint64_t>(copied);
            break;
        }
        case PosixOp::SetHostname: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            if (!proc->creds.isRoot()) {
                rep.regs[0] = static_cast<uint64_t>(kErrPerm);
                break;
            }
            if (clientBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const size_t len = static_cast<size_t>(isM6Caller ? req.regs[1] : req.regs[0]);
            if (len == 0U || len >= sizeof(g_hostname)) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const victorios::types::StringView name = readPathFromBuffer(*clientBuf, len);
            for (size_t i = 0U; i < name.size(); ++i)
                g_hostname[i] = name[i];
            g_hostname[name.size()] = '\0';
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::SetPgid: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            const int32_t pid = static_cast<int32_t>(
                isM6Caller ? req.regs[1] : req.regs[0]);
            const int32_t pgid = static_cast<int32_t>(
                isM6Caller ? req.regs[2] : req.regs[1]);
            rep.regs[0] = static_cast<uint64_t>(g_procs.setPgid(pid, pgid, proc->pid));
            break;
        }
        case PosixOp::GetPgid: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            const int32_t pid = static_cast<int32_t>(
                isM6Caller ? req.regs[1] : req.regs[0]);
            rep.regs[0] = static_cast<uint64_t>(g_procs.getPgidOf(pid, proc->pid));
            break;
        }
        case PosixOp::SetSid: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            rep.regs[0] = static_cast<uint64_t>(g_procs.setSid(proc->pid));
            break;
        }
        case PosixOp::GetSid: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            const int32_t pid = static_cast<int32_t>(
                isM6Caller ? req.regs[1] : req.regs[0]);
            rep.regs[0] = static_cast<uint64_t>(g_procs.getSidOf(pid, proc->pid));
            break;
        }
        case PosixOp::Tcgetsid: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            const FdEntry* entry = proc->fds.getConst(static_cast<int32_t>(req.regs[1]));
            if (entry == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            int32_t ptyId = -1;
            if (entry->kind == FdKind::Console)
                ptyId = -2;
            else if (entry->kind == FdKind::PtyMaster || entry->kind == FdKind::PtySlave)
                ptyId = entry->backendId;
            if (ptyId < 0) {
                rep.regs[0] = static_cast<uint64_t>(kErrNotTty);
                break;
            }
            rep.regs[0] = static_cast<uint64_t>(g_procs.sidForPty(ptyId));
            break;
        }
        case PosixOp::GetRusage: {
            if (proc == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            const int32_t who = static_cast<int32_t>(static_cast<int64_t>(req.regs[1]));
            if (who == -1) {
                rep.regs[0] = 0ULL;
                rep.regs[1] = proc->childUserTicks;
                rep.regs[2] = proc->childSysTicks;
            } else {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
            }
            break;
        }
        case PosixOp::ShmOpen: {
            if (proc == nullptr || clientBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            const size_t nameLen = static_cast<size_t>(isM6Caller ? req.regs[1] : req.regs[0]);
            const uint64_t oflag = isM6Caller ? req.regs[2] : req.regs[1];
            const uint32_t mode = static_cast<uint32_t>(isM6Caller ? req.regs[3] : req.regs[2]);
            // POSIX: shm_open always marks the new descriptor FD_CLOEXEC.
            const bool cloexec = true;
            const victorios::types::StringView name = readPathFromBuffer(*clientBuf, nameLen);
            if (name.empty() || name[0] != '/' || name.size() >= kMaxShmNameLen) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            int32_t slot = findShmByName(name.data(), name.size());
            if (slot >= 0) {
                if ((oflag & 0x40ULL) != 0ULL && (oflag & 0x80ULL) != 0ULL) {
                    rep.regs[0] = static_cast<uint64_t>(kErrExist);
                    break;
                }
                // DAC: reopening an existing object needs the access the oflag
                // requests (O_RDWR needs read+write, O_TRUNC needs write).
                const ShmObject& existing = g_shm[static_cast<size_t>(slot)];
                if (!victorios::sys::checkFileAccess(proc->creds, existing.mode,
                        existing.uid, existing.gid,
                        victorios::sys::shmOpenAccessMask(oflag))) {
                    rep.regs[0] = static_cast<uint64_t>(kErrPermission);
                    break;
                }
                ++g_shm[static_cast<size_t>(slot)].refs;
                if ((oflag & 0x200ULL) != 0ULL)
                    g_shm[static_cast<size_t>(slot)].sizeBytes = 0ULL;
                const int32_t fd = proc->fds.allocate(FdEntry {
                    FdKind::Shm, slot, 0ULL, static_cast<uint32_t>(oflag), cloexec });
                if (fd < 0) {
                    --g_shm[static_cast<size_t>(slot)].refs;
                    rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                    break;
                }
                rep.regs[0] = static_cast<uint64_t>(fd);
                break;
            }
            if ((oflag & 0x40ULL) == 0ULL) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            int32_t freeSlot = -1;
            for (size_t i = 0U; i < kMaxShmObjects; ++i) {
                if (!g_shm[i].used) {
                    freeSlot = static_cast<int32_t>(i);
                    break;
                }
            }
            if (freeSlot < 0) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoMem);
                break;
            }
            ShmObject& obj = g_shm[static_cast<size_t>(freeSlot)];
            obj = ShmObject { };
            obj.used = true;
            obj.refs = 1U;
            obj.mode = mode & 0777U & ~(proc != nullptr ? proc->umask : 0022U);
            obj.uid = proc->creds.euid;
            obj.gid = proc->creds.egid;
            for (size_t i = 0U; i < name.size(); ++i)
                obj.name[i] = name[i];
            obj.name[name.size()] = '\0';
            const int32_t fd = proc->fds.allocate(FdEntry {
                FdKind::Shm, freeSlot, 0ULL, static_cast<uint32_t>(oflag), cloexec });
            if (fd < 0) {
                obj = ShmObject { };
                rep.regs[0] = static_cast<uint64_t>(kErrMFile);
                break;
            }
            rep.regs[0] = static_cast<uint64_t>(fd);
            break;
        }
        case PosixOp::ShmUnlink: {
            if (clientBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const size_t nameLen = static_cast<size_t>(isM6Caller ? req.regs[1] : req.regs[0]);
            const victorios::types::StringView name = readPathFromBuffer(*clientBuf, nameLen);
            const int32_t slot = findShmByName(name.data(), name.size());
            if (slot < 0) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                break;
            }
            // DAC: unlinking a name needs write access on the object.
            if (proc != nullptr) {
                const ShmObject& obj = g_shm[static_cast<size_t>(slot)];
                if (!victorios::sys::checkFileAccess(proc->creds, obj.mode, obj.uid, obj.gid,
                        victorios::sys::kAccessWrite)) {
                    rep.regs[0] = static_cast<uint64_t>(kErrPermission);
                    break;
                }
            }
            g_shm[static_cast<size_t>(slot)].unlinked = true;
            if (g_shm[static_cast<size_t>(slot)].refs == 0U) {
                freeShmBacking(static_cast<size_t>(slot));
                g_shm[static_cast<size_t>(slot)] = ShmObject { };
            }
            rep.regs[0] = 0ULL;
            break;
        }
        case PosixOp::ShmInfo: {
            const FdEntry* entry = proc != nullptr
                ? proc->fds.getConst(static_cast<int32_t>(req.regs[1]))
                : nullptr;
            if (entry == nullptr || entry->kind != FdKind::Shm) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            const size_t slot = static_cast<size_t>(entry->backendId);
            if (slot >= kMaxShmObjects || !g_shm[slot].used) {
                rep.regs[0] = static_cast<uint64_t>(kErrBadCap);
                break;
            }
            rep.regs[0] = 0ULL;
            // Report the per-page physical frames of the shared backing so the
            // caller can map them without assuming physical contiguity.
            const uint64_t shmPages = (g_shm[slot].sizeBytes + 4095ULL) / 4096ULL;
            const uint64_t outPages = shmPages < kMaxSharedInfoPages ? shmPages : 0ULL;
            if (outPages != 0ULL && clientBuf != nullptr && g_shm[slot].virtBacking != 0ULL) {
                auto* physArr = reinterpret_cast<uint64_t*>(clientBuf->data);
                for (uint64_t i = 0ULL; i < kMaxSharedInfoPages; ++i)
                    physArr[i] = 0ULL;
                for (uint64_t i = 0ULL; i < outPages; ++i) {
                    const int64_t p = victorios::user::sysQueryVirtPhys(
                        g_shm[slot].virtBacking + i * 4096ULL);
                    physArr[i] = p > 0LL ? static_cast<uint64_t>(p) : 0ULL;
                }
            }
            rep.regs[1] = outPages;
            rep.regs[2] = g_shm[slot].sizeBytes;
            break;
        }
        case PosixOp::FileMmap: {
            // Allocate shared backing frames for a regular file so a
            // MAP_SHARED mapping is backed by real pages shared across fork.
            const FdEntry* entry = proc != nullptr
                ? proc->fds.getConst(static_cast<int32_t>(req.regs[1]))
                : nullptr;
            if (entry == nullptr || entry->kind != FdKind::VfsFile || vfsBuf == nullptr) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                break;
            }
            constexpr uint64_t kMaxFileMmapBytes = 1024ULL * 1024ULL;
            const uint64_t mapLen = req.regs[3] != 0ULL
                ? static_cast<uint64_t>(req.regs[3])
                : 4096ULL;
            const int32_t pid = proc != nullptr ? proc->pid : 1;
            const int32_t nodeIdx = entry->backendId;
            // Reuse a cached backing for repeat mappings of the same file.
            int32_t cacheIdx = findFileMmapCache(pid, nodeIdx);
            if (cacheIdx < 0) {
                const uint64_t wantBytes = (static_cast<uint64_t>(req.regs[2]) + mapLen
                                                   < kMaxFileMmapBytes
                                               && static_cast<uint64_t>(req.regs[2]) + mapLen != 0ULL)
                    ? static_cast<uint64_t>(req.regs[2]) + mapLen
                    : kMaxFileMmapBytes;
                const uint64_t allocBytes = (wantBytes + 4095ULL) & ~4095ULL;
                uint64_t copied = 0ULL;
                const int64_t mapped = sysVmMap(0ULL, allocBytes, 3ULL);
                if (mapped <= 0LL) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNoMem);
                    break;
                }
                auto* dst = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(mapped));
                while (copied < allocBytes) {
                    IpcMessage vReq { };
                    IpcMessage vRep { };
                    vReq.label = static_cast<uint64_t>(VfsOp::Read);
                    vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(nodeIdx));
                    vReq.regs[1] = copied;
                    vReq.regs[2] = allocBytes - copied;
                    if (sysIpcCall(2U, &vReq, &vRep) != 0LL) {
                        rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
                        break;
                    }
                    const int64_t n = static_cast<int64_t>(vRep.regs[0]);
                    if (n < 0LL) {
                        rep.regs[0] = static_cast<uint64_t>(n);
                        break;
                    }
                    if (n == 0LL)
                        break;
                    copySpan(dst + copied, vfsBuf->data, static_cast<size_t>(n));
                    copied += static_cast<uint64_t>(n);
                }
                if (copied == 0ULL) {
                    (void)sysVmUnmap(static_cast<uint64_t>(mapped), allocBytes);
                    rep.regs[0] = 0ULL;
                    rep.regs[1] = 0ULL;
                    rep.regs[2] = 0ULL;
                    rep.regs[3] = 0ULL;
                    break;
                }
                for (size_t i = 0U; i < kMaxFileMmapCache; ++i) {
                    if (!g_fileMmapCache[i].used) {
                        cacheIdx = static_cast<int32_t>(i);
                        break;
                    }
                }
                if (cacheIdx < 0) {
                    (void)sysVmUnmap(static_cast<uint64_t>(mapped), allocBytes);
                    rep.regs[0] = static_cast<uint64_t>(kErrNoMem);
                    break;
                }
                auto& slot = g_fileMmapCache[static_cast<size_t>(cacheIdx)];
                slot.used = true;
                slot.pid = pid;
                slot.nodeIdx = nodeIdx;
                slot.virtBacking = static_cast<uint64_t>(mapped);
                slot.allocBytes = allocBytes;
                slot.fileBytes = copied;
                const uint64_t backPages = allocBytes / 4096ULL;
                const uint64_t filePages = (copied + 4095ULL) / 4096ULL;
                const uint64_t reportPages = filePages < backPages ? filePages : backPages;
                for (uint64_t i = 0ULL; i < kMaxSharedInfoPages; ++i)
                    slot.physPages[i] = 0ULL;
                for (uint64_t i = 0ULL; i < reportPages; ++i) {
                    const int64_t p = victorios::user::sysQueryVirtPhys(
                        static_cast<uint64_t>(mapped) + i * 4096ULL);
                    slot.physPages[i] = p > 0LL ? static_cast<uint64_t>(p) : 0ULL;
                }
            }
            const auto& cache = g_fileMmapCache[static_cast<size_t>(cacheIdx)];
            // Report the per-page physical frames of the backing so the caller
            // maps real frames instead of assuming physical contiguity.
            uint64_t reportPages = 0ULL;
            for (uint64_t i = 0ULL; i < kMaxSharedInfoPages; ++i)
                if (cache.physPages[i] != 0ULL)
                    ++reportPages;
            if (clientBuf != nullptr) {
                auto* physArr = reinterpret_cast<uint64_t*>(clientBuf->data);
                for (uint64_t i = 0ULL; i < kMaxSharedInfoPages; ++i)
                    physArr[i] = cache.physPages[i];
            }
            rep.regs[0] = 0ULL;
            rep.regs[1] = reportPages;
            rep.regs[2] = cache.allocBytes;
            rep.regs[3] = cache.fileBytes;
            break;
        }
        case PosixOp::Shutdown: {
            IpcMessage vReq { };
            IpcMessage vRep { };
            vReq.label = static_cast<uint64_t>(VfsOp::Shutdown);
            (void)sysIpcCall(2U, &vReq, &vRep);
            IpcMessage nReq { };
            IpcMessage nRep { };
            nReq.label = static_cast<uint64_t>(NetOp::ServerShutdown);
            (void)sysIpcCall(5U, &nReq, &nRep);
            rep.regs[0] = 0ULL;
            (void)sysIpcReply(&rep);
            sysExit(0LL);
        }
        default: {
            rep.regs[0] = static_cast<uint64_t>(kErrNoSys);
            break;
        }
        }

        if (sysIpcReply(&rep) != 0LL)
            sysExit(3LL);
    }
}
