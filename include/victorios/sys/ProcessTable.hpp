#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/sys/FdTable.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Maximum null-terminated current working directory length in bytes.
inline constexpr size_t kMaxCwdLen = 128U;

/// @brief Maximum null-terminated executable short name length in bytes.
inline constexpr size_t kMaxCommLen = 32U;

/// @brief Sentinel marking a `ProcessEntry` with no bound client `IPC` pool slot.
inline constexpr uint32_t kUnboundClientSlot = 0xFFFFFFFFU;

/// @brief Maximum concurrent POSIX message queue handles tracked per process.
inline constexpr size_t kProcessMaxMqs = 16U;

/// @brief Maximum concurrent named POSIX semaphore handles tracked per process.
inline constexpr size_t kProcessMaxSems = 16U;

/// @brief Maximum concurrent POSIX process records tracked by ProcessTable.
inline constexpr size_t kMaxProcesses = 128U;

/// @brief Number of POSIX resource limit (`RLIMIT_*`) slots tracked per process.
inline constexpr size_t kMaxRlimitSlots = 16U;

/// @brief Resource limit index for open file descriptors (`RLIMIT_NOFILE`).
inline constexpr size_t kRlimitNoFile = 7U;

/// @brief Resource limit index for child processes (`RLIMIT_NPROC`).
inline constexpr size_t kRlimitNProc = 6U;

/// @brief Sentinel representing an unlimited resource limit (`RLIM_INFINITY`).
inline constexpr uint64_t kRlimInfinity = ~0ULL;

/// @brief POSIX interrupt signal number (SIGINT).
inline constexpr uint32_t kSigInt = 2U;

/// @brief POSIX uncatchable kill signal number (SIGKILL).
inline constexpr uint32_t kSigKill = 9U;

/// @brief POSIX termination signal number (SIGTERM).
inline constexpr uint32_t kSigTerm = 15U;

/// @brief POSIX child exit notification signal number (SIGCHLD).
inline constexpr uint32_t kSigChld = 17U;

/// @brief POSIX continue signal number (SIGCONT).
inline constexpr uint32_t kSigCont = 18U;

/// @brief POSIX stop signal number (SIGSTOP).
inline constexpr uint32_t kSigStop = 19U;

/// @brief POSIX terminal stop signal number (SIGTSTP).
inline constexpr uint32_t kSigTstp = 20U;

/// @brief `waitpid` option bit returning immediately when no child changed state (`WNOHANG`).
inline constexpr uint32_t kWaitNoHang = 1U;

/// @brief `waitpid` option bit reporting stopped children (`WUNTRACED`).
inline constexpr uint32_t kWaitUntraced = 2U;

/// @brief `waitpid` option bit reporting continued children (`WCONTINUED`).
inline constexpr uint32_t kWaitContinued = 8U;

/// @brief Process stop-state value: running or not stopped.
inline constexpr uint8_t kStopRunning = 0U;

/// @brief Process stop-state value: stopped by `SIGSTOP` or `SIGTSTP`.
inline constexpr uint8_t kStopStopped = 1U;

/// @brief Execution lifecycle state of a POSIX process table entry.
/// @satisfies VICTORIOS-SRV-POSIX-001-05
enum class ProcessState : uint8_t {
    /// @brief Free slot containing no process record.
    Unused = 0U,
    /// @brief Actively executing POSIX process.
    Running = 1U,
    /// @brief Exited process awaiting waitpid reaping by its parent.
    Zombie = 2U,
    /// @brief Reaped child slot available for reuse.
    Reaped = 3U
};

/// @brief Process descriptor holding Process Identifier (PID), parent PID, signals, and open file descriptors.
/// @satisfies VICTORIOS-SRV-POSIX-001-05
struct ProcessEntry {
    /// @brief Positive unique POSIX process identifier.
    int32_t pid { 0 };
    /// @brief Process identifier of the parent process.
    int32_t ppid { 0 };
    /// @brief Current execution or zombie state.
    ProcessState state { ProcessState::Unused };
    /// @brief Signed exit code or signal exit status captured on termination.
    int32_t exitStatus { 0 };
    /// @brief Count of Ring-3 CPU timer ticks consumed before process exit.
    uint64_t exitUserTicks { 0ULL };
    /// @brief Count of Ring-0 CPU timer ticks consumed before process exit.
    uint64_t exitSysTicks { 0ULL };
    /// @brief Bitmask of pending unconsumed POSIX signals.
    uint32_t pendingSignals { 0U };
    /// @brief Bitmask of signals currently masked by the process.
    uint32_t blockedSignals { 0U };
    /// @brief Kernel thread identifier bound to this process when created via fork.
    uint64_t kernelTid { 0ULL };
    /// @brief Client communication pool slot index `[0..31]` owned by this process.
    uint32_t clientSlot { 0U };
    /// @brief One-time token authenticating a forked child's first `RegisterTid` bind.
    uint64_t forkBindToken { 0ULL };
    /// @brief Per-process open reference count for each named POSIX message queue slot.
    uint32_t mqOpenRefs[kProcessMaxMqs] {};
    /// @brief Per-process observed generation identifier for each message queue slot.
    uint64_t mqOpenGen[kProcessMaxMqs] {};
    /// @brief Per-process granted access mask (`kAccessRead` / `kAccessWrite`) per message queue slot.
    uint8_t mqAccessMask[kProcessMaxMqs] {};
    /// @brief Per-process open reference count for each named POSIX semaphore slot.
    uint32_t semOpenRefs[kProcessMaxSems] {};
    /// @brief Per-process observed generation identifier for each semaphore slot.
    uint64_t semOpenGen[kProcessMaxSems] {};
    /// @brief True when a verified `setuid` elevation awaits kernel confirmation.
    bool pendingSetUidValid { false };
    /// @brief Target effective and saved `UID` awaiting kernel confirmation.
    uint32_t pendingSetUid { 0U };
    /// @brief True when a verified `setgid` elevation awaits kernel confirmation.
    bool pendingSetGidValid { false };
    /// @brief Target effective and saved `GID` awaiting kernel confirmation.
    uint32_t pendingSetGid { 0U };
    /// @brief Nice scheduling priority in `[-20, 19]`.
    int32_t niceValue { 0 };
    /// @brief POSIX scheduler policy (`SCHED_OTHER = 0`).
    int32_t schedPolicy { 0 };
    /// @brief POSIX scheduler priority parameter.
    int32_t schedPriority { 0 };
    /// @brief File creation permission mask (`umask`).
    uint32_t umask { 0x12U };
    /// @brief Soft resource limits indexed by `RLIMIT_*`.
    uint64_t rlimCur[kMaxRlimitSlots] {};
    /// @brief Hard resource limits indexed by `RLIMIT_*`.
    uint64_t rlimMax[kMaxRlimitSlots] {};
    /// @brief Current working directory string initialised to "/".
    char cwd[kMaxCwdLen] {};
    /// @brief Per-process POSIX credentials inherited from the parent on `fork()`.
    ProcessCredentials creds { ProcessCredentials::root() };
    /// @brief Per-process `chroot` root directory path initialised to "/".
    char rootDir[kMaxCwdLen] { '/', '\0' };
    /// @brief Non-zero when `SIGCHLD` has `SA_NOCLDWAIT` set for auto-reaping children.
    bool noCldWait { false };
    /// @brief Process group identifier inherited on `fork()`.
    int32_t pgid { 0 };
    /// @brief Session identifier inherited on `fork()`.
    int32_t sid { 0 };
    /// @brief Controlling pseudo-terminal slot identifier, or `-1` when detached.
    int32_t cttyPtyId { -1 };
    /// @brief True after the process executed a new ELF image (`execve`).
    bool hasExeced { false };
    /// @brief Stop state: `kStopRunning` or `kStopStopped`.
    uint8_t stopState { kStopRunning };
    /// @brief Signal number that stopped the process.
    uint32_t stopSignal { 0U };
    /// @brief True when the stop event was already reported through `WUNTRACED`.
    bool stopReported { false };
    /// @brief True when a `SIGCONT` continuation is pending `WCONTINUED` reporting.
    bool continuedPending { false };
    /// @brief Accumulated user CPU ticks of reaped children.
    uint64_t childUserTicks { 0ULL };
    /// @brief Accumulated system CPU ticks of reaped children.
    uint64_t childSysTicks { 0ULL };
    /// @brief Short executable name reported in `/proc/<pid>/stat`.
    char comm[kMaxCommLen] { 's', 'h', '\0' };
    /// @brief Per-process open file descriptor table.
    FdTable fds {};

    /// @brief Initialise default POSIX resource limits on a process entry.
    constexpr void initDefaultLimits() noexcept
    {
        for (size_t i = 0U; i < kMaxRlimitSlots; ++i) {
            rlimCur[i] = victorios::abi::kDefaultRlimitAs;
            rlimMax[i] = kRlimInfinity;
        }
        rlimCur[kRlimitNoFile] = static_cast<uint64_t>(kMaxFds);
        rlimMax[kRlimitNoFile] = static_cast<uint64_t>(kMaxFds);
    }
};

/// @brief Maximum allocatable POSIX process identifier fitting inside 24-bit `/proc` handles.
inline constexpr int32_t kMaxProcessPid = 0xFFFFFE;

/// @brief Fixed-capacity POSIX process hierarchy, wait, and signal table.
/// @satisfies VICTORIOS-SRV-POSIX-001-05
class ProcessTable final {
public:
    /// @brief Construct an uninitialized ProcessTable.
    constexpr ProcessTable() noexcept = default;

    /// @brief Destroy the process table.
    ~ProcessTable() noexcept = default;

    /// @brief Disallow copy construction because client slot pointers reference internal storage.
    ProcessTable(const ProcessTable&) = delete;

    /// @brief Disallow copy assignment because client slot pointers reference internal storage.
    ProcessTable& operator=(const ProcessTable&) = delete;

    /// @brief Disallow move construction because client slot pointers reference internal storage.
    ProcessTable(ProcessTable&&) = delete;

    /// @brief Disallow move assignment because client slot pointers reference internal storage.
    ProcessTable& operator=(ProcessTable&&) = delete;

    /// @brief Reset the table and create initial Process Identifier (PID) 1 with standard IO.
    /// @return Root process identifier 1.
    int32_t createInitProcess() noexcept
    {
        for (size_t i = 0U; i < kMaxProcesses; ++i) {
            m_procs[i]        = ProcessEntry {};
            m_byClientSlot[i] = nullptr;
        }

        m_procs[0].pid        = 1;
        m_procs[0].ppid       = 0;
        m_procs[0].state      = ProcessState::Running;
        m_procs[0].clientSlot = 0U;
        m_byClientSlot[0]     = &m_procs[0];
        m_procs[0].umask      = 0x12U;
        m_procs[0].initDefaultLimits();
        m_procs[0].cwd[0]     = '/';
        m_procs[0].cwd[1]     = '\0';
        m_procs[0].creds      = ProcessCredentials::root();
        m_procs[0].rootDir[0] = '/';
        m_procs[0].rootDir[1] = '\0';
        m_procs[0].pgid       = 1;
        m_procs[0].sid        = 1;
        m_procs[0].comm[0]    = 'i';
        m_procs[0].comm[1]    = 'n';
        m_procs[0].comm[2]    = 'i';
        m_procs[0].comm[3]    = 't';
        m_procs[0].comm[4]    = '\0';
        m_procs[0].fds.initializeStdio();
        m_nextPid = 2;
        return 1;
    }

    /// @brief Find the active process entry associated with a badged Inter-Process Communication (`IPC`) slot in
    /// `O(1)`.
    /// @param slot Client communication pool slot index `[0..kMaxProcesses-1]`.
    /// @return Pointer to active Running ProcessEntry, or nullptr when unbound.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    ProcessEntry* findByClientSlot(uint32_t slot) noexcept
    {
        if (slot >= kMaxProcesses)
            return nullptr;
        ProcessEntry* entry = m_byClientSlot[slot];
        if ((entry != nullptr) && (entry->state == ProcessState::Running) && (entry->clientSlot == slot)) {
            return entry;
        }
        return nullptr;
    }

    /// @brief Bind or unbind the `IPC` client slot for `pid`, maintaining the `O(1)` lookup table.
    /// @param pid Active Running process identifier.
    /// @param slot New slot index below `kMaxProcesses`, or `kUnboundClientSlot`.
    /// @return True when updated cleanly, or false on invalid process or slot.
    bool setClientSlot(int32_t pid, uint32_t slot) noexcept
    {
        ProcessEntry* proc = findProcess(pid);
        if ((proc == nullptr) || (proc->state != ProcessState::Running))
            return false;
        if ((slot != kUnboundClientSlot) && (slot >= kMaxProcesses))
            return false;
        const uint32_t oldSlot = proc->clientSlot;
        if ((oldSlot < kMaxProcesses) && (m_byClientSlot[oldSlot] == proc))
            m_byClientSlot[oldSlot] = nullptr;
        proc->clientSlot = slot;
        if (slot < kMaxProcesses)
            m_byClientSlot[slot] = proc;
        return true;
    }

    /// @brief Reserve the lowest free client communication pool slot in `[1..kMaxProcesses-1]`.
    /// @return Available slot index in `[1..kMaxProcesses-1]`, or zero when all dynamic slots are busy.
    uint32_t allocateFreeClientSlot() const noexcept
    {
        for (uint32_t slot = 1U; slot < static_cast<uint32_t>(kMaxProcesses); ++slot) {
            const ProcessEntry* entry = m_byClientSlot[slot];
            if ((entry == nullptr) || (entry->state != ProcessState::Running) || (entry->clientSlot != slot)) {
                return slot;
            }
        }
        return 0U;
    }

    /// @brief Copy cwd string into a ProcessEntry working directory buffer.
    /// @param pid Active Running process identifier.
    /// @param path Null-terminated normalised directory path.
    /// @param len Byte length of path excluding null terminator.
    /// @return True when stored cleanly, or false on invalid process or overflow.
    bool setCwd(int32_t pid, const char* path, size_t len) noexcept
    {
        ProcessEntry* proc = findProcess(pid);
        if ((proc == nullptr) || (path == nullptr) || (len == 0U) || (len >= kMaxCwdLen))
            return false;
        for (size_t i = 0U; i < len; ++i)
            proc->cwd[i] = path[i];
        proc->cwd[len] = '\0';
        return true;
    }

    /// @brief Copy a `chroot` root directory string into a ProcessEntry buffer.
    /// @param pid Active Running process identifier.
    /// @param path Null-terminated normalised root directory path.
    /// @param len Byte length of path excluding null terminator.
    /// @return True when stored cleanly, or false on invalid process or overflow.
    bool setRootDir(int32_t pid, const char* path, size_t len) noexcept
    {
        ProcessEntry* proc = findProcess(pid);
        if ((proc == nullptr) || (path == nullptr) || (len == 0U) || (len >= kMaxCwdLen))
            return false;
        for (size_t i = 0U; i < len; ++i)
            proc->rootDir[i] = path[i];
        proc->rootDir[len] = '\0';
        return true;
    }

    /// @brief Copy executable basename into a ProcessEntry short command name buffer.
    /// @param pid Active Running process identifier.
    /// @param path Null-terminated executable path or command name.
    /// @param len Byte length of `path` excluding null terminator.
    /// @return True when stored on a valid running entry.
    bool setComm(int32_t pid, const char* path, size_t len) noexcept
    {
        ProcessEntry* proc = findProcess(pid);
        if ((proc == nullptr) || (path == nullptr) || (len == 0U))
            return false;
        size_t start = len;
        while ((start > 0U) && (path[start - 1U] != '/'))
            --start;
        size_t count = len - start;
        if (count == 0U)
            return false;
        if (count >= kMaxCommLen)
            count = kMaxCommLen - 1U;
        for (size_t i = 0U; i < count; ++i)
            proc->comm[i] = path[start + i];
        proc->comm[count] = '\0';
        return true;
    }

    /// @brief Clone parentPid's file descriptors into a new Running child process record.
    /// @param parentPid Active Running parent process identifier.
    /// @return Allocated child PID on success, or -1 on invalid parent or full table.
    int32_t forkProcess(int32_t parentPid) noexcept
    {
        const ProcessEntry* parent = findProcess(parentPid);
        if ((parent == nullptr) || (parent->state != ProcessState::Running))
            return -1;

        for (size_t i = 0U; i < kMaxProcesses; ++i) {
            if ((m_procs[i].state != ProcessState::Unused) && (m_procs[i].state != ProcessState::Reaped))
                continue;
            const int32_t allocatedPid = allocateNextPid();
            if (allocatedPid <= 0)
                return -1;
            if ((m_procs[i].clientSlot < kMaxProcesses) && (m_byClientSlot[m_procs[i].clientSlot] == &m_procs[i]))
                m_byClientSlot[m_procs[i].clientSlot] = nullptr;
            ProcessEntry& child = m_procs[i];
            child               = ProcessEntry {};
            child.pid           = allocatedPid;
            child.ppid          = parentPid;
            child.state         = ProcessState::Running;
            copyForkedParentState(child, *parent);
            return child.pid;
        }
        return -1;
    }

private:
    /// @brief Copy inherited process state from `parent` into a newly forked `child`.
    /// @param child Newly allocated child process record.
    /// @param parent Active parent process record.
    static void copyForkedParentState(ProcessEntry& child, const ProcessEntry& parent) noexcept
    {
        child.niceValue     = parent.niceValue;
        child.schedPolicy   = parent.schedPolicy;
        child.schedPriority = parent.schedPriority;
        child.umask         = parent.umask;
        for (size_t r = 0U; r < kMaxRlimitSlots; ++r) {
            child.rlimCur[r] = parent.rlimCur[r];
            child.rlimMax[r] = parent.rlimMax[r];
        }
        child.fds.cloneFrom(parent.fds);
        for (size_t c = 0U; c < kMaxCwdLen; ++c) {
            child.cwd[c]     = parent.cwd[c];
            child.rootDir[c] = parent.rootDir[c];
        }
        child.creds         = parent.creds;
        child.clientSlot    = kUnboundClientSlot;
        child.forkBindToken = 0ULL;
        for (size_t m = 0U; m < kProcessMaxMqs; ++m) {
            child.mqOpenRefs[m]   = parent.mqOpenRefs[m];
            child.mqOpenGen[m]    = parent.mqOpenGen[m];
            child.mqAccessMask[m] = parent.mqAccessMask[m];
        }
        for (size_t s = 0U; s < kProcessMaxSems; ++s) {
            child.semOpenRefs[s] = parent.semOpenRefs[s];
            child.semOpenGen[s]  = parent.semOpenGen[s];
        }
        child.pendingSetUidValid = false;
        child.pendingSetGidValid = false;
        child.pgid               = parent.pgid;
        child.sid                = parent.sid;
        child.cttyPtyId          = parent.cttyPtyId;
        for (size_t c = 0U; c < kMaxCommLen; ++c)
            child.comm[c] = parent.comm[c];
    }

public:
    /// @brief Return mutable pointer to process slot `idx`, or nullptr when out of bounds.
    /// @param idx Slot index in `[0, kMaxProcesses)`.
    /// @return Pointer to ProcessEntry at `idx`, or nullptr when out of range.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    constexpr ProcessEntry* entryAt(size_t idx) noexcept
    {
        return idx < kMaxProcesses ? &m_procs[idx] : nullptr;
    }

    /// @brief Return read-only pointer to process slot `idx`, or nullptr when out of bounds.
    /// @param idx Slot index in `[0, kMaxProcesses)`.
    /// @return Constant pointer to ProcessEntry at `idx`, or nullptr when out of range.
    constexpr const ProcessEntry* entryAt(size_t idx) const noexcept
    {
        return idx < kMaxProcesses ? &m_procs[idx] : nullptr;
    }

    /// @brief Look up an active Running or Zombie process entry by PID.
    /// @param pid Positive process identifier.
    /// @return Pointer to matching ProcessEntry, or nullptr when absent or reaped.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    ProcessEntry* findProcess(int32_t pid) noexcept
    {
        if (pid <= 0)
            return nullptr;
        for (size_t i = 0U; i < kMaxProcesses; ++i) {
            if (((m_procs[i].state == ProcessState::Running) || (m_procs[i].state == ProcessState::Zombie))
                && (m_procs[i].pid == pid)) {
                return &m_procs[i];
            }
        }
        return nullptr;
    }

    /// @brief Transition a Running process to Zombie and notify its parent with kSigChld.
    /// @param pid Exiting process identifier.
    /// @param status Exit status stored for waitChild().
    /// @return True when a Running process exited cleanly.
    bool markExited(int32_t pid, int32_t status) noexcept
    {
        ProcessEntry* proc = findProcess(pid);
        if ((proc == nullptr) || (proc->state != ProcessState::Running))
            return false;

        const uint32_t oldSlot = proc->clientSlot;
        if ((oldSlot < kMaxProcesses) && (m_byClientSlot[oldSlot] == proc))
            m_byClientSlot[oldSlot] = nullptr;
        proc->exitStatus = status;
        proc->state      = ProcessState::Zombie;
        if (proc->ppid > 0) {
            ProcessEntry* parent = findProcess(proc->ppid);
            if ((parent != nullptr) && (parent->state == ProcessState::Running)) {
                parent->pendingSignals |= (1U << kSigChld);
                if (parent->noCldWait)
                    *proc = ProcessEntry {};
            }
        }
        return true;
    }

    /// @brief Query the process group identifier of `pid` (`0` selects the caller).
    /// @param pid Target process identifier, or `0` for the caller resolved by callerPid.
    /// @param callerPid Calling process identifier used when `pid == 0`.
    /// @return Process group identifier, or kErrSrch when the target is missing.
    int64_t getPgidOf(int32_t pid, int32_t callerPid) noexcept
    {
        const int32_t target     = pid == 0 ? callerPid : pid;
        const ProcessEntry* proc = findProcess(target);
        if (proc == nullptr)
            return victorios::abi::kErrSrch;
        return static_cast<int64_t>(proc->pgid);
    }

    /// @brief Set the process group identifier of `pid` following `POSIX` validation rules.
    /// @param pid Target process identifier (`0` selects the caller).
    /// @param pgid New process group identifier (`0` selects `pid` itself).
    /// @param callerPid Calling process identifier used for `pid == 0` and permission checks.
    /// @return Zero on success, kErrSrch, kErrPerm, or kErrPermission (after `execve`).
    int64_t setPgid(int32_t pid, int32_t pgid, int32_t callerPid) noexcept
    {
        const int32_t target = pid == 0 ? callerPid : pid;
        ProcessEntry* proc   = findProcess(target);
        if ((proc == nullptr) || (proc->state != ProcessState::Running))
            return victorios::abi::kErrSrch;
        const int64_t permErr = validateSetPgidPermission(*proc, target, callerPid);
        if (permErr != 0LL)
            return permErr;
        const int32_t newPgid = pgid == 0 ? proc->pid : pgid;
        if (newPgid <= 0)
            return victorios::abi::kErrInvalidArg;
        if (newPgid != proc->pid) {
            const ProcessEntry* groupLeader = findProcess(newPgid);
            if ((groupLeader == nullptr) || (groupLeader->sid != proc->sid))
                return victorios::abi::kErrPerm;
        }
        proc->pgid = newPgid;
        return 0LL;
    }

private:
    /// @brief Validate session and post-`execve` permission rules for `setPgid`.
    /// @param proc Target process entry.
    /// @param target Resolved target process identifier.
    /// @param callerPid Calling process identifier.
    /// @return Zero when permitted, or `kErrPerm`/`kErrPermission`.
    int64_t validateSetPgidPermission(const ProcessEntry& proc, int32_t target, int32_t callerPid) noexcept
    {
        const ProcessEntry* caller = findProcess(callerPid);
        if ((caller == nullptr) || (caller->sid != proc.sid))
            return victorios::abi::kErrPerm;
        if (proc.sid == proc.pid)
            return victorios::abi::kErrPerm;
        // EACCES applies only when moving an exec'd child, never the caller itself.
        if (proc.hasExeced && (target != callerPid))
            return victorios::abi::kErrPermission;
        return 0LL;
    }

public:
    /// @brief Create a new session for the calling process and detach its terminal.
    /// @param callerPid Calling process identifier.
    /// @return New session identifier (the caller PID), or kErrPerm when already a leader.
    int64_t setSid(int32_t callerPid) noexcept
    {
        ProcessEntry* proc = findProcess(callerPid);
        if ((proc == nullptr) || (proc->state != ProcessState::Running))
            return victorios::abi::kErrSrch;
        // EPERM when the caller is already a process group or session leader.
        if ((proc->sid == callerPid) || (proc->pgid == callerPid))
            return victorios::abi::kErrPerm;
        proc->sid       = callerPid;
        proc->pgid      = callerPid;
        proc->cttyPtyId = -1;
        return static_cast<int64_t>(callerPid);
    }

    /// @brief Query the session identifier whose controlling terminal is `ptyId`.
    /// @param ptyId Pseudo-terminal slot identifier.
    /// @return Session identifier, or kErrNoEnt when no session controls `ptyId`.
    int64_t sidForPty(int32_t ptyId) const noexcept
    {
        for (size_t i = 0U; i < kMaxProcesses; ++i) {
            if (((m_procs[i].state == ProcessState::Running) || (m_procs[i].state == ProcessState::Zombie))
                && (m_procs[i].cttyPtyId == ptyId))
                return static_cast<int64_t>(m_procs[i].sid);
        }
        return victorios::abi::kErrNoEnt;
    }

    /// @brief Query the session identifier of `pid` (`0` selects the caller).
    /// @param pid Target process identifier, or `0` for the caller resolved by callerPid.
    /// @param callerPid Calling process identifier used when `pid == 0`.
    /// @return Session identifier, or kErrSrch when the target is missing.
    int64_t getSidOf(int32_t pid, int32_t callerPid) noexcept
    {
        const int32_t target     = pid == 0 ? callerPid : pid;
        const ProcessEntry* proc = findProcess(target);
        if (proc == nullptr)
            return victorios::abi::kErrSrch;
        return static_cast<int64_t>(proc->sid);
    }

    /// @brief Reap an exited Zombie child matching parentPid and the waitpid selector.
    /// @param parentPid Calling parent process identifier.
    /// @param targetPid Selector: `-1` any child, `0` caller's process group, `< -1` that group, or a PID.
    /// @param options Wait option bits (`kWaitUntraced`, `kWaitContinued`).
    /// @param outStatus Output variable receiving the exit, stop, or continue status word.
    /// @return Reaped or reported child PID, zero when a matching child still runs, or kErrChild.
    int32_t waitChild(int32_t parentPid, int32_t targetPid, int32_t& outStatus, uint32_t options = 0U) noexcept
    {
        ProcessEntry* parent     = findProcess(parentPid);
        const int32_t parentPgid = parent != nullptr ? parent->pgid : 0;
        bool hasMatchingChild    = false;
        for (size_t i = 0U; i < kMaxProcesses; ++i) {
            ProcessEntry& entry = m_procs[i];
            if ((entry.ppid != parentPid) || !matchesWaitSelector(entry, targetPid, parentPgid))
                continue;
            if (tryReportWaitEvent(entry, parent, options, outStatus))
                return entry.pid;
            if (entry.state == ProcessState::Running)
                hasMatchingChild = true;
        }
        return hasMatchingChild ? 0 : static_cast<int32_t>(victorios::abi::kErrChild);
    }

private:
    /// @brief Check whether `entry` matches the `waitpid` target selector.
    /// @param entry Candidate child process entry.
    /// @param targetPid Wait selector (`-1`, `0`, `< -1`, or explicit PID).
    /// @param parentPgid Process group identifier of the calling parent.
    /// @return True when the child matches the selector.
    static constexpr bool matchesWaitSelector(const ProcessEntry& entry, int32_t targetPid, int32_t parentPgid) noexcept
    {
        return (targetPid == -1) || (entry.pid == targetPid) || ((targetPid == 0) && (entry.pgid == parentPgid))
            || ((targetPid < -1) && (entry.pgid == -targetPid));
    }

    /// @brief Report stop, continue, or zombie exit status for one matching child.
    /// @param entry Matching child process entry.
    /// @param parent Calling parent process entry, or nullptr.
    /// @param options Wait option bits (`kWaitUntraced`, `kWaitContinued`).
    /// @param outStatus Output status word populated on report.
    /// @return True when an event was reported or reaped.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores or mutates non-const parent handle
    static bool tryReportWaitEvent(
        ProcessEntry& entry, ProcessEntry* parent, uint32_t options, int32_t& outStatus) noexcept
    {
        if ((entry.state == ProcessState::Running) && (entry.stopState == kStopStopped) && !entry.stopReported
            && ((options & kWaitUntraced) != 0U)) {
            outStatus          = static_cast<int32_t>(0x80000000U | (entry.stopSignal << 8U) | 0x7FU);
            entry.stopReported = true;
            return true;
        }
        if ((entry.state == ProcessState::Running) && entry.continuedPending && ((options & kWaitContinued) != 0U)) {
            outStatus              = static_cast<int32_t>(0x80000000U | 0xFFFFU);
            entry.continuedPending = false;
            return true;
        }
        if (entry.state == ProcessState::Zombie) {
            outStatus   = entry.exitStatus;
            entry.state = ProcessState::Reaped;
            if (parent != nullptr) {
                parent->childUserTicks += entry.exitUserTicks;
                parent->childSysTicks += entry.exitSysTicks;
            }
            return true;
        }
        return false;
    }

public:
    /// @brief Deliver signal sig to targetPid, killing immediately on kSigKill.
    /// @param targetPid Running destination process identifier.
    /// @param sig POSIX signal number in [1, 31].
    /// @return Zero on success, kErrInvalidArg on bad signal, or kErrNoEnt on missing target.
    int64_t sendSignal(int32_t targetPid, uint32_t sig) noexcept
    {
        if ((sig == 0U) || (sig >= 32U))
            return victorios::abi::kErrInvalidArg;
        ProcessEntry* proc = findProcess(targetPid);
        if ((proc == nullptr) || (proc->state != ProcessState::Running))
            return victorios::abi::kErrNoEnt;

        if (sig == kSigKill) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort signal or scheduler notification
            (void)markExited(targetPid, 128 + static_cast<int32_t>(kSigKill));
            return 0LL;
        }

        if (sig == kSigCont) {
            if (proc->stopState == kStopStopped)
                proc->continuedPending = true;
            proc->stopState    = kStopRunning;
            proc->stopReported = false;
            notifyParentSigchld(proc);
        } else if ((sig == kSigStop) || (sig == kSigTstp)) {
            proc->stopState    = kStopStopped;
            proc->stopSignal   = sig;
            proc->stopReported = false;
            notifyParentSigchld(proc);
        }
        // else: intentionally unhandled
        proc->pendingSignals |= (1U << sig);
        return 0LL;
    }

    /// @brief Send child-changed signal to the parent of `proc`.
    /// @param proc Child process entry that changed state.
    void notifyParentSigchld(ProcessEntry* proc) noexcept
    {
        if ((proc == nullptr) || (proc->ppid <= 0))
            return;
        ProcessEntry* parent = findProcess(proc->ppid);
        if ((parent != nullptr) && (parent->state == ProcessState::Running))
            parent->pendingSignals |= (1U << kSigChld);
    }

    /// @brief Dequeue the lowest unblocked pending signal for pid.
    /// @param pid Process identifier to inspect.
    /// @return Signal number in [1, 31], or zero when none is unblocked and pending.
    uint32_t takePendingSignal(int32_t pid) noexcept
    {
        ProcessEntry* proc = findProcess(pid);
        if (proc == nullptr)
            return 0U;
        const uint32_t deliverable = proc->pendingSignals & ~proc->blockedSignals;
        if (deliverable == 0U)
            return 0U;
        for (uint32_t sig = 1U; sig < 32U; ++sig) {
            const uint32_t bit = 1U << sig;
            if ((deliverable & bit) != 0U) {
                proc->pendingSignals &= ~bit;
                return sig;
            }
        }
        return 0U;
    }

    /// @brief Return count of active Running and Zombie process records.
    /// @return Active process count.
    size_t activeCount() const noexcept
    {
        size_t count = 0U;
        for (size_t i = 0U; i < kMaxProcesses; ++i) {
            if ((m_procs[i].state == ProcessState::Running) || (m_procs[i].state == ProcessState::Zombie)) {
                ++count;
            }
        }
        return count;
    }

private:
    /// @brief Allocate the next unused process identifier inside `[2, kMaxProcessPid]`.
    /// @return Unused positive PID, or `-1` when no PID is free within bounded probes.
    int32_t allocateNextPid() noexcept
    {
        for (size_t attempt = 0U; attempt <= kMaxProcesses; ++attempt) {
            if ((m_nextPid < 2) || (m_nextPid > kMaxProcessPid))
                m_nextPid = 2;
            const int32_t candidate = m_nextPid;
            m_nextPid               = (m_nextPid >= kMaxProcessPid) ? 2 : (m_nextPid + 1);
            bool inUse              = false;
            for (size_t j = 0U; j < kMaxProcesses; ++j) {
                if ((m_procs[j].state != ProcessState::Unused) && (m_procs[j].state != ProcessState::Reaped)
                    && (m_procs[j].pid == candidate)) {
                    inUse = true;
                    break;
                }
            }
            if (!inUse)
                return candidate;
        }
        return -1;
    }

    /// @brief Fixed array of POSIX process slots.
    ProcessEntry m_procs[kMaxProcesses] {};
    /// @brief Direct `O(1)` lookup table mapping client `IPC` pool slots to active entries.
    ProcessEntry* m_byClientSlot[kMaxProcesses] {};
    /// @brief Next monotonic process identifier cursor wrapping within `[2, kMaxProcessPid]`.
    int32_t m_nextPid { 1 };
};

} // namespace victorios::sys
