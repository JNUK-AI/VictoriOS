#pragma once

#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/abi/Vdso.hpp"
#include "victorios/fs/Pipe.hpp"
#include "victorios/fs/VfsCore.hpp"
#include "victorios/hal/CmosRtc.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/net/NetStack.hpp"
#include "victorios/net/ScmRightsOps.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/sys/FileLockTable.hpp"
#include "victorios/sys/PosixMqTable.hpp"
#include "victorios/sys/ProcFs.hpp"
#include "victorios/sys/ProcessTable.hpp"
#include "victorios/sys/Pty.hpp"
#include "victorios/sys/ServerLock.hpp"
#include "victorios/sys/SysvIpc.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Maximum dynamic pooled client shared buffers mapped inside `posix.elf`.
inline constexpr size_t kMaxPosixClientSlots = 128U;
/// @brief Maximum anonymous pipes hosted directly inside `posix.elf`.
inline constexpr size_t kMaxPosixLocalPipes = 32U;
/// @brief Backend identifier base distinguishing local anonymous pipes from `vfs.elf` FIFOs.
inline constexpr int32_t kLocalPipeIdBase = 0x10000;
/// @brief Maximum in-process `AF_UNIX` `SOCK_STREAM` socketpairs hosted inside `posix.elf`.
inline constexpr size_t kMaxLocalUnixPairs = 16U;
/// @brief Backend identifier base distinguishing local `AF_UNIX` socketpairs from `net.elf` sockets.
inline constexpr int32_t kLocalUnixSockIdBase = 0x20000;
/// @brief Maximum named shared memory objects tracked by `posix.elf`.
inline constexpr size_t kMaxShmObjects = 16U;
/// @brief Maximum 4 kB pages backing one shared memory object (`256 MB`).
inline constexpr size_t kMaxShmPages = 65536U;
/// @brief Maximum physical-frame entries reported through the IPC buffer data page (`256 MB`).
inline constexpr uint64_t kMaxSharedInfoPages = 65536ULL;
/// @brief Base `CNode` slot for owner capabilities backing POSIX shared memory objects.
inline constexpr uint32_t kShmCapSlotBase = 140U;
/// @brief Base `CNode` slot for owner capabilities backing System V shared memory segments.
inline constexpr uint32_t kSysvShmCapSlotBase = 156U;
/// @brief Base `CNode` slot for owner capabilities backing cached file mappings.
inline constexpr uint32_t kFileMmapCapSlotBase = 164U;
/// @brief Base `CNode` slot for owner capabilities backing named POSIX semaphores.
inline constexpr uint32_t kPosixSemCapSlotBase = 172U;
/// @brief Scratch `CNode` slot used to mint attenuated reply capabilities.
inline constexpr uint32_t kPosixScratchCapSlot = 188U;
/// @brief Client `CNode` slot that receives transient shared memory capabilities on reply.
inline constexpr uint32_t kClientSharedMapRecvSlot = 3U;
/// @brief `CNode` slot holding the shared read-only futex poll wake-epoch page.
inline constexpr uint32_t kPollEpochCapSlot = 138U;
/// @brief Maximum byte length of a shared memory object name including null terminator.
inline constexpr size_t kMaxShmNameLen = 64U;
/// @brief Maximum cached file-backed shared mappings.
inline constexpr size_t kMaxFileMmapCache = 8U;
/// @brief Per-worker `VFS` endpoint capability slots inside `posix.elf`.
inline constexpr uint32_t kWorkerVfsEpSlots[victorios::ipc::kMaxServerWorkers] = { 2U, 192U, 193U, 194U };
/// @brief Per-worker `net` endpoint capability slots inside `posix.elf`.
inline constexpr uint32_t kWorkerNetEpSlots[victorios::ipc::kMaxServerWorkers] = { 5U, 198U, 199U, 200U };

/// @brief Bidirectional in-process `AF_UNIX` `SOCK_STREAM` socketpair backed by two `PipeBuffer` rings. @satisfies
/// VICTORIOS-SRV-POSIX-001-09
struct LocalUnixPair {
    /// @brief Stream ring carrying bytes from endpoint `0` to endpoint `1`.
    victorios::fs::PipeBuffer aToB {};
    /// @brief Stream ring carrying bytes from endpoint `1` to endpoint `0`.
    victorios::fs::PipeBuffer bToA {};
    /// @brief Open descriptor reference counts per endpoint (`0` and `1`).
    uint32_t refs[2] {};
    /// @brief True after `SHUT_RD` or `SHUT_RDWR` on the corresponding endpoint.
    bool shutRd[2] {};
    /// @brief True after `SHUT_WR` or `SHUT_RDWR` on the corresponding endpoint.
    bool shutWr[2] {};
    /// @brief Configured `SO_RCVTIMEO` timeout in milliseconds per endpoint.
    int32_t rcvTimeoutMs[2] {};
    /// @brief True while this socketpair slot is active.
    bool active { false };

    /// @brief Reset both ring buffers and endpoint metadata to unused state.
    void reset() noexcept
    {
        aToB.reset();
        bToA.reset();
        refs[0]         = 0U;
        refs[1]         = 0U;
        shutRd[0]       = false;
        shutRd[1]       = false;
        shutWr[0]       = false;
        shutWr[1]       = false;
        rcvTimeoutMs[0] = 0;
        rcvTimeoutMs[1] = 0;
        active          = false;
    }

    /// @brief Initialise this slot as a fresh connected stream socketpair.
    void open() noexcept
    {
        aToB.openPair();
        bToA.openPair();
        refs[0]         = 1U;
        refs[1]         = 1U;
        shutRd[0]       = false;
        shutRd[1]       = false;
        shutWr[0]       = false;
        shutWr[1]       = false;
        rcvTimeoutMs[0] = 0;
        rcvTimeoutMs[1] = 0;
        active          = true;
    }
};

/// @brief Named shared memory object backed by frames mapped inside `posix.elf`. @satisfies VICTORIOS-SRV-POSIX-001-09
struct ShmObject {
    /// @brief Slot allocation flag.
    bool used { false };
    /// @brief True after `shm_unlink` removed the name.
    bool unlinked { false };
    /// @brief Count of open descriptors referencing this object.
    uint32_t refs { 0U };
    /// @brief Virtual address of the backing mapping inside `posix.elf`.
    uint64_t virtBacking { 0ULL };
    /// @brief Allocated backing byte size inside `posix.elf`.
    uint64_t allocBytes { 0ULL };
    /// @brief Owner `CNode` slot holding the shared `MemoryFrame` capability.
    uint32_t capSlot { victorios::ipc::kInvalidCapSlot };
    /// @brief Current logical byte size of the object set by `ftruncate`.
    uint64_t sizeBytes { 0ULL };
    /// @brief Permission bits supplied at creation time.
    uint32_t mode { 0U };
    /// @brief Owner user identifier at creation for discretionary access control.
    uint32_t uid { 0U };
    /// @brief Owner group identifier at creation for discretionary access control.
    uint32_t gid { 0U };
    /// @brief Null-terminated object name.
    char name[kMaxShmNameLen] {};
};

/// @brief Cached shared backing for one regular-file mapping. @satisfies VICTORIOS-SRV-POSIX-001-09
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
    /// @brief Owner `CNode` slot holding the shared `MemoryFrame` capability.
    uint32_t capSlot { victorios::ipc::kInvalidCapSlot };
    /// @brief Number of file-backed pages captured inside `capSlot`.
    uint64_t reportPages { 0ULL };
};

/// @brief Encapsulated mutable state for the multi-worker `posix.elf` server. @satisfies VICTORIOS-SRV-POSIX-001-09
struct PosixServerState {
    /// @brief Local anonymous pipe ring buffers avoiding `vfs.elf` IPC hops.
    victorios::fs::PipeBuffer localPipes[kMaxPosixLocalPipes] {};
    /// @brief Per-pipe `S3` spinlocks protecting concurrent local pipe reads and writes.
    victorios::sys::UserSpinMutex<victorios::user::ServerFutexPolicy> localPipeLocks[kMaxPosixLocalPipes] {};
    /// @brief Pool of in-process `AF_UNIX` `SOCK_STREAM` socketpairs bypassing `net.elf`.
    LocalUnixPair localUnixPairs[kMaxLocalUnixPairs] {};
    /// @brief Per-pair `S3` spinlocks protecting concurrent local `AF_UNIX` socketpair reads and writes.
    victorios::sys::UserSpinMutex<victorios::user::ServerFutexPolicy> localUnixLocks[kMaxLocalUnixPairs] {};
    /// @brief Global POSIX process and file descriptor tables.
    victorios::sys::ProcessTable procs {};
    /// @brief Global System V IPC table managed by `posix.elf`.
    victorios::sys::SysvIpcTable sysv {};
    /// @brief Global advisory record lock table keyed by device, inode, and process.
    victorios::sys::FileLockTable fileLocks {};
    /// @brief Global named POSIX message queue registry.
    victorios::sys::PosixMqTable posixMqs {};
    /// @brief Global named POSIX semaphore registry.
    victorios::sys::PosixSemTable posixSems {};
    /// @brief Global Pseudo-Terminal (`PTY`) pair table.
    victorios::sys::PtyTable ptys {};
    /// @brief Terminal attributes tracked for `/dev/console`.
    victorios::sys::PtyTermios consoleTermios {};
    /// @brief Window geometry tracked for `/dev/console`.
    victorios::sys::PtyWinsize consoleWinsize { 24U, 80U, 0U, 0U };
    /// @brief True once userspace explicitly overrides `consoleWinsize` via `TIOCSWINSZ`.
    bool consoleWinsizeOverridden { false };
    /// @brief Cached VFS node index for `/dev/console` output forwarding.
    int32_t consoleNode { -1 };
    /// @brief System hostname reported by `gethostname` and updated by `sethostname`.
    char hostname[64] { 'v', 'i', 'c', 't', 'o', 'r', 'i', 'o', 's', '\0' };
    /// @brief Global reader-writer lock synchronising multi-worker `posix.elf`.
    victorios::sys::UserRwLock<victorios::user::ServerFutexPolicy> procsLock {};
    /// @brief Active VFS endpoint slot owned by the worker holding `procsLock` exclusively.
    uint32_t activeVfsEp { 2U };
    /// @brief Active net endpoint slot owned by the worker holding `procsLock` exclusively.
    uint32_t activeNetEp { 5U };
    /// @brief Active scratch capability slot owned by the worker holding `procsLock` exclusively.
    uint32_t activeScratchCap { kPosixScratchCapSlot };
    /// @brief Per-worker mapped `posix -> vfs` shared IPC buffer pointers.
    victorios::ipc::SharedIpcBuffer* workerVfsBufs[victorios::ipc::kMaxServerWorkers] {};
    /// @brief Per-worker mapped `posix -> net` shared IPC buffer pointers.
    victorios::ipc::SharedIpcBuffer* workerNetBufs[victorios::ipc::kMaxServerWorkers] {};
    /// @brief Named shared memory object table.
    ShmObject shm[kMaxShmObjects] {};
    /// @brief Cache of file-backed shared mappings.
    FileMmapCache fileMmapCache[kMaxFileMmapCache] {};
    /// @brief Mapped per-slot client IPC buffers inside `posix.elf`.
    victorios::ipc::SharedIpcBuffer* clientPoolBufs[kMaxPosixClientSlots] {};
    /// @brief Cached `chroot` root path currently configured inside `vfs.elf`.
    char activeVfsChroot[victorios::sys::kMaxCwdLen] { '/', '\0' };
    /// @brief True when `activeVfsChroot` equals `"/"`.
    bool vfsChrootIsRoot { true };
    /// @brief True after any process calls `chroot()` successfully.
    bool vfsChrootEverUsed { false };
    /// @brief Per-worker cached caller credentials last written into each worker `vfsBuf`.
    victorios::ipc::VfsCallerCreds lastVfsCreds[victorios::ipc::kMaxServerWorkers] {};
    /// @brief Per-worker flags showing whether `lastVfsCreds` matches `vfsBuf`.
    bool hasLastVfsCreds[victorios::ipc::kMaxServerWorkers] {};
    /// @brief Default mapped `clientBuf` pointer shared across all `posix.elf` workers.
    victorios::ipc::SharedIpcBuffer* defaultClientBuf { nullptr };
    /// @brief Writable 4-byte futex wake-epoch counter shared read-only with clients.
    uint32_t* pollWakeWord { nullptr };
    /// @brief Flag set non-zero while at least one client prepares to sleep in `poll()`.
    uint32_t pollWaitersArmed { 0U };
    /// @brief Bounded first-in, first-out queue holding in-flight `AF_UNIX` `SCM_RIGHTS` descriptor bundles.
    victorios::net::ScmRightsQueue scmQueue {};
    /// @brief Process identifier that first acquired `/dev/fb0`, or zero when free.
    int32_t fbGraphicsOwnerPid { 0 };
    /// @brief Open descriptor reference count across all active `/dev/fb0` descriptors.
    uint32_t fbOpenRefs { 0U };
};

/// @brief Return the singleton `PosixServerState` instance.
/// @return Mutable reference to the server state. @satisfies VICTORIOS-SRV-POSIX-001-09
PosixServerState& posixState() noexcept;

/// @brief Per-request context passed to POSIX operation handlers. @satisfies VICTORIOS-SRV-POSIX-001-09
struct RequestContext {
    /// @brief Incoming IPC request message.
    const victorios::ipc::IpcMessage& req;
    /// @brief Outgoing IPC reply message.
    victorios::ipc::IpcMessage& rep;
    /// @brief Caller process entry, or null for unbound registration.
    victorios::sys::ProcessEntry* proc;
    /// @brief Shared IPC buffer mapped for the caller client.
    victorios::ipc::SharedIpcBuffer* clientBuf;
    /// @brief Worker-private shared IPC buffer for `vfs.elf`.
    victorios::ipc::SharedIpcBuffer* vfsBuf;
    /// @brief Worker-private shared IPC buffer for `net.elf`.
    victorios::ipc::SharedIpcBuffer* netBuf;
    /// @brief Logical worker index.
    uint32_t workerId;
    /// @brief True when the caller uses the pooled-client protocol.
    bool isM6Caller;
};

/// @brief Function pointer signature for a single POSIX request handler.
using PosixOpHandler = void (*)(RequestContext&) noexcept;
/// @brief Mapping entry pairing one `PosixOp` opcode with its handler function. @satisfies VICTORIOS-SRV-POSIX-001-09
struct PosixOpRoute {
    /// @brief Target POSIX operation opcode.
    victorios::ipc::PosixOp op;
    /// @brief Handler invoked when `op` matches.
    PosixOpHandler handler;
};
/// @brief Dispatch `op` across a fixed-size route table.
/// @param op Incoming POSIX operation opcode.
/// @param ctx Active request context.
/// @param routes Pointer to route array.
/// @param count Number of entries in `routes`.
/// @return True when a matching route handled the request. @satisfies VICTORIOS-SRV-POSIX-001-09
inline bool dispatchOpTable(
    victorios::ipc::PosixOp op, RequestContext& ctx, const PosixOpRoute* routes, size_t count) noexcept
{
    for (size_t i = 0U; i < count; ++i) {
        if (routes[i].op == op) {
            routes[i].handler(ctx);
            return true;
        }
    }
    return false;
}
/// @brief Copy bytes between Ring-3 shared communication buffers.
/// @param dst Destination byte buffer.
/// @param src Source byte buffer.
/// @param count Number of bytes to copy. @satisfies VICTORIOS-SRV-POSIX-001-09
inline void copySpan(uint8_t* dst, const uint8_t* src, size_t count) noexcept
{
    if (count > 0U)
        __builtin_memcpy(dst, src, count);
}
/// @brief Copy raw bytes from a trivially copyable object into a byte buffer.
/// @tparam T Source object type.
/// @param dst Destination byte buffer.
/// @param value Source object reference. @satisfies VICTORIOS-SRV-POSIX-001-09
template <typename T> inline void copyFromObject(void* dst, const T& value) noexcept
{
    __builtin_memcpy(dst, &value, sizeof(T));
}
/// @brief Copy raw bytes from a byte buffer into a trivially copyable object.
/// @tparam T Destination object type.
/// @param value Destination object reference.
/// @param src Source byte buffer. @satisfies VICTORIOS-SRV-POSIX-001-33
template <typename T> inline void copyToObject(T& value, const void* src) noexcept
{
    __builtin_memcpy(&value, src, sizeof(T));
}
/// @brief Convert a mutable byte pointer to a mutable character pointer.
/// @param ptr Source byte pointer.
/// @return Character pointer aliasing the same address. @satisfies VICTORIOS-SRV-POSIX-001-33
inline char* asCharPtr(uint8_t* ptr) noexcept
{
    return static_cast<char*>(static_cast<void*>(ptr));
}
/// @brief Convert a constant byte pointer to a constant character pointer.
/// @param ptr Source constant byte pointer.
/// @return Constant character pointer aliasing the same address. @satisfies VICTORIOS-SRV-POSIX-001-33
inline const char* asConstCharPtr(const uint8_t* ptr) noexcept
{
    return static_cast<const char*>(static_cast<const void*>(ptr));
}
/// @brief Convert a mutable character pointer to a mutable byte pointer.
/// @param ptr Source character pointer.
/// @return Byte pointer aliasing the same address. @satisfies VICTORIOS-SRV-POSIX-001-33
inline uint8_t* asBytePtr(char* ptr) noexcept
{
    return static_cast<uint8_t*>(static_cast<void*>(ptr));
}
/// @brief Convert a constant character pointer to a constant byte pointer.
/// @param ptr Source constant character pointer.
/// @return Constant byte pointer aliasing the same address. @satisfies VICTORIOS-SRV-POSIX-001-33
inline const uint8_t* asConstBytePtr(const char* ptr) noexcept
{
    return static_cast<const uint8_t*>(static_cast<const void*>(ptr));
}
/// @brief Return the local `AF_UNIX` socketpair and endpoint index matching `backendId`.
/// @param backendId File descriptor backend identifier.
/// @param outEnd Output endpoint index (`0` or `1`).
/// @return Pointer to active `LocalUnixPair`, or `nullptr` for `net.elf` sockets. @satisfies VICTORIOS-SRV-POSIX-001-33
LocalUnixPair* getLocalUnixPair(int32_t backendId, size_t& outEnd) noexcept;
/// @brief Read from one endpoint of a local `AF_UNIX` socketpair.
/// @param pair Active local socketpair.
/// @param end Reading endpoint index (`0` or `1`).
/// @param dst Destination byte buffer.
/// @param maxBytes Maximum bytes to read.
/// @param peek True when `MSG_PEEK` leaves bytes queued.
/// @return Bytes read, `0` on EOF, or `kErrAgain` when empty and peer stays open. @satisfies VICTORIOS-SRV-POSIX-001-33
int64_t localUnixRead(LocalUnixPair& pair, size_t end, uint8_t* dst, size_t maxBytes, bool peek) noexcept;
/// @brief Write to one endpoint of a local `AF_UNIX` socketpair.
/// @param pair Active local socketpair.
/// @param end Writing endpoint index (`0` or `1`).
/// @param src Source byte buffer.
/// @param len Byte count to write.
/// @return Bytes written, `kErrPipe` when closed, or `kErrAgain` when full. @satisfies VICTORIOS-SRV-POSIX-001-33
int64_t localUnixWrite(LocalUnixPair& pair, size_t end, const uint8_t* src, size_t len) noexcept;
/// @brief Return the local anonymous pipe slot matching `backendId`, or `nullptr`.
/// @param backendId File descriptor backend identifier.
/// @return Pointer to local `PipeBuffer`, or `nullptr` for `vfs.elf` pipes. @satisfies VICTORIOS-SRV-POSIX-001-33
victorios::fs::PipeBuffer* getLocalPipe(int32_t backendId) noexcept;
/// @brief Check whether a `StringView` path matches a static null-terminated literal.
/// @param a Normalised path slice.
/// @param b Null-terminated literal path to compare.
/// @return True when both paths contain identical bytes. @satisfies VICTORIOS-SRV-POSIX-001-33
bool isExactPath(victorios::types::StringView a, const char* b) noexcept;
/// @brief Check whether the sender can signal the target process.
/// @param sender Credentials of the calling process.
/// @param target Target process entry.
/// @return True when `kill()` user-ID permission rules allow the signal. @satisfies VICTORIOS-SRV-POSIX-001-34
bool canSignal(const victorios::sys::ProcessCredentials& sender, const victorios::sys::ProcessEntry& target) noexcept;

/// @brief Check whether `senderProc` can send `sig` to `target`.
/// @param senderProc Calling process entry, or `nullptr` for unbadged boot tests.
/// @param target Target process entry.
/// @param sig POSIX signal number (`0` for existence check).
/// @return True when signal delivery is authorised. @satisfies VICTORIOS-SRV-POSIX-001-34
bool canSendSignal(
    const victorios::sys::ProcessEntry* senderProc, const victorios::sys::ProcessEntry& target, uint32_t sig) noexcept;

/// @brief Deliver a terminal job-control or window signal to the foreground group.
/// @param ptyId Source pseudo-terminal slot identifier.
/// @param fgPgid Target foreground process group identifier, or zero.
/// @param sig Signal number to deliver. @satisfies VICTORIOS-SRV-POSIX-001-34
void deliverPtySignal(int32_t ptyId, int32_t fgPgid, uint32_t sig) noexcept;

/// @brief Attach an attenuated shared memory capability to an IPC reply message.
/// @param rep Outgoing IPC reply populated with transfer and receive capability slots.
/// @param ownerCapSlot Owner capability slot inside `posix.elf`.
/// @param writable True to retain write rights; false for read-only delegation.
/// @return True when the attenuated scratch capability minted cleanly. @satisfies VICTORIOS-SRV-POSIX-001-34
bool attachReplySharedCap(victorios::ipc::IpcMessage& rep, uint32_t ownerCapSlot, bool writable) noexcept;

/// @brief Find a cached file mapping for a process and VFS node.
/// @param pid Owning process identifier.
/// @param nodeIdx VFS node index of the file.
/// @return Cache slot index, or `-1` when absent. @satisfies VICTORIOS-SRV-POSIX-001-34
int32_t findFileMmapCache(int32_t pid, int32_t nodeIdx) noexcept;

/// @brief Drop cached file mappings owned by a process or VFS node.
/// @param pid Owning process identifier, or `-1` to match any.
/// @param nodeIdx VFS node index, or `-1` to match any. @satisfies VICTORIOS-SRV-POSIX-001-34
void dropFileMmapCache(int32_t pid, int32_t nodeIdx) noexcept;

/// @brief Find a shared memory object slot by name.
/// @param name Object name buffer.
/// @param len Byte length of `name` excluding null terminator.
/// @return Slot index, or `-1` when absent. @satisfies VICTORIOS-SRV-POSIX-001-34
int32_t findShmByName(const char* name, size_t len) noexcept;

/// @brief Release the backing frames of a shared memory object slot.
/// @param slot Shared memory object slot index. @satisfies VICTORIOS-SRV-POSIX-001-34
void freeShmBacking(size_t slot) noexcept;

/// @brief Zero extended stat metadata bytes inside `clientBuf->data`.
/// @param clientBuf Caller `SharedIpcBuffer`, or `nullptr`. @satisfies VICTORIOS-SRV-POSIX-001-34
void clearStatExtMeta(victorios::ipc::SharedIpcBuffer* clientBuf) noexcept;

/// @brief Compute length of a bounded null-terminated C string.
/// @param str Null-terminated character buffer.
/// @param cap Maximum byte capacity to inspect.
/// @return Character count excluding trailing null byte. @satisfies VICTORIOS-SRV-POSIX-001-34
size_t boundedLength(const char* str, size_t cap) noexcept;

/// @brief Resolve `/dev/console` node index from `vfs.elf` on first console write.
/// @param vfsBuf Shared POSIX-to-VFS buffer.
/// @return Non-negative console node index, or `-1` on failure. @satisfies VICTORIOS-SRV-POSIX-001-35
int32_t ensureConsoleNode(victorios::ipc::SharedIpcBuffer* vfsBuf) noexcept;

/// @brief Return current Coordinated Universal Time (`UTC`) POSIX epoch seconds from kernel wall clock or ticks.
/// @return Current POSIX epoch seconds. @satisfies VICTORIOS-SRV-POSIX-001-35
int64_t currentEpochSeconds() noexcept;

/// @brief Forward close or duplicate reference updates to backend tables and servers.
/// @param entry File descriptor entry being modified.
/// @param increment True to add one reference, or false to release one reference. @satisfies VICTORIOS-SRV-POSIX-001-35
void updateVfsPipeRef(const victorios::sys::FdEntry& entry, bool increment) noexcept;

/// @brief Map a resolved real-namespace path into the caller's `chroot` root when active.
/// @param proc Active calling process entry, or `nullptr`.
/// @param inPath Resolved normalised path slice.
/// @param outBuf Destination buffer receiving the mapped path.
/// @param outCap Byte capacity of `outBuf`.
/// @param outLen Output length written to `outBuf`.
/// @return True when the mapped path fits `outBuf`. @satisfies VICTORIOS-SRV-POSIX-001-35
bool applyChrootRoot(const victorios::sys::ProcessEntry* proc, victorios::types::StringView inPath, char* outBuf,
    size_t outCap, size_t& outLen) noexcept;

/// @brief Resolve a pair of client paths into `vfsBuf->path` and `vfsBuf->data`.
/// @param ctx Active request context.
/// @param len1 Byte length of first path.
/// @param len2 Byte length of second path.
/// @param outLen1 Output normalised length written to `vfsBuf->path`.
/// @param outLen2 Output normalised length written to `vfsBuf->data`.
/// @return True when both paths resolved cleanly. @satisfies VICTORIOS-SRV-POSIX-001-35
bool resolveDualPathsToVfs(
    const RequestContext& ctx, size_t len1, size_t len2, size_t& outLen1, size_t& outLen2) noexcept;

/// @brief Adjust backend reference counts for every descriptor inside `table`.
/// @param table Process `FdTable` cloned on fork or torn down on exit.
/// @param increment True when cloning references, or false when releasing on exit. @satisfies
/// VICTORIOS-SRV-POSIX-001-35
void updateTablePipeRefs(victorios::sys::FdTable& table, bool increment) noexcept;

/// @brief Release close-on-exec descriptors in `table` while notifying backends.
/// @param table Active process `FdTable` after an exec transition. @satisfies VICTORIOS-SRV-POSIX-001-35
void closeCloexecWithNotify(victorios::sys::FdTable& table) noexcept;

/// @brief Write caller credentials into `vfsBuf` when they differ from the worker cache.
/// @param workerId Logical worker index.
/// @param vfsBuf Shared POSIX-to-VFS buffer owned by `workerId`.
/// @param creds Active caller process credentials. @satisfies VICTORIOS-SRV-POSIX-001-35
void syncVfsCallerCreds(uint32_t workerId, victorios::ipc::SharedIpcBuffer& vfsBuf,
    const victorios::sys::ProcessCredentials& creds) noexcept;

/// @brief Synchronise `vfs.elf` symlink confinement root with `proc->rootDir`.
/// @param vfsBuf Shared POSIX-to-VFS buffer.
/// @param proc Active calling process entry. @satisfies VICTORIOS-SRV-POSIX-001-35
void syncVfsChroot(victorios::ipc::SharedIpcBuffer* vfsBuf, const victorios::sys::ProcessEntry* proc) noexcept;

/// @brief Check whether a real-namespace path lies strictly inside `proc->rootDir`.
/// @param proc Active calling process entry.
/// @param path Normalised real-namespace path.
/// @param pathLen Byte length excluding trailing null terminator.
/// @return True when unchrooted or `path` lies inside `proc->rootDir`. @satisfies VICTORIOS-SRV-POSIX-001-35
bool isPathInsideRootDir(const victorios::sys::ProcessEntry* proc, const char* path, size_t pathLen) noexcept;

/// @brief Copy a `NetEndpointAddr` into an IPC path buffer and zero trailing bytes.
/// @param dst Destination `SharedIpcBuffer::path` array.
/// @param src Source `NetEndpointAddr` bytes. @satisfies VICTORIOS-SRV-POSIX-001-36
void copyNetEndpointToBuf(char (&dst)[victorios::ipc::kIpcPathMax], const void* src) noexcept;

/// @brief Copy a `NetEndpointAddr` from `clientBuf` to `netBuf`, confining `AF_UNIX` paths.
/// @param proc Active calling process entry.
/// @param clientBuf Source client IPC buffer.
/// @param netBuf Destination POSIX-to-net IPC buffer.
/// @return True when address copied and confined cleanly. @satisfies VICTORIOS-SRV-POSIX-001-36
bool copyConfinedSocketAddr(const victorios::sys::ProcessEntry* proc, const victorios::ipc::SharedIpcBuffer* clientBuf,
    victorios::ipc::SharedIpcBuffer* netBuf) noexcept;

/// @brief Check VFS parent directory DAC permissions for an `AF_UNIX` socket address.
/// @param proc Active calling process entry.
/// @param vfsBuf Shared POSIX-to-VFS buffer carrying caller credentials.
/// @param addr Confined socket endpoint address.
/// @param requireWrite True for `bind()`, false for `connect()` or `sendto()`.
/// @return Zero when permitted or non-`AF_UNIX`, or negative errno on failure. @satisfies VICTORIOS-SRV-POSIX-001-36
int64_t checkAfUnixParentAccess(const victorios::sys::ProcessEntry* proc, victorios::ipc::SharedIpcBuffer* vfsBuf,
    const victorios::net::NetEndpointAddr& addr, bool requireWrite) noexcept;

/// @brief Check whether `proc` holds a live generation-matched reference to queue `id`.
/// @param proc Calling process entry.
/// @param id Message queue slot index.
/// @return True when `id` is open in `proc` and matches the active generation. @satisfies VICTORIOS-SRV-POSIX-001-36
bool hasValidMqRef(const victorios::sys::ProcessEntry& proc, int32_t id) noexcept;

/// @brief Check whether `proc` holds a live generation-matched reference to semaphore `id`.
/// @param proc Calling process entry.
/// @param id Semaphore slot index.
/// @return True when `id` is open in `proc` and matches the active generation. @satisfies VICTORIOS-SRV-POSIX-001-36
bool hasValidSemRef(const victorios::sys::ProcessEntry& proc, int32_t id) noexcept;

/// @brief Release all POSIX message queue and semaphore handles owned by `proc`.
/// @param proc Exiting or exec'ing process entry. @satisfies VICTORIOS-SRV-POSIX-001-36
void releaseProcIpcHandles(victorios::sys::ProcessEntry& proc) noexcept;

/// @brief Tear down all descriptors, IPC handles, locks, and mmap caches for `target`.
/// @param target Exiting process entry.
/// @param releaseBackendRefs True to decrement backend descriptor and IPC references. @satisfies
/// VICTORIOS-SRV-POSIX-001-36
void teardownProcessResources(victorios::sys::ProcessEntry& target, bool releaseBackendRefs) noexcept;

/// @brief Generate a non-zero 64-bit entropy token authenticating a forked child bind.
/// @return Non-zero token value, or zero when kernel entropy failed. @satisfies VICTORIOS-SRV-POSIX-001-36
uint64_t nextForkBindToken() noexcept;

/// @brief Resolve active `ProcessEntry` and client IPC buffer from sender badge.
/// @param req Incoming IPC request carrying sender badge.
/// @param outBuf Output pointer receiving the caller's mapped buffer.
/// @param outIsM6 Output flag set true for badged pooled-client callers.
/// @return Matching `ProcessEntry` pointer, or `nullptr` when absent. @satisfies VICTORIOS-SRV-POSIX-001-36
victorios::sys::ProcessEntry* resolveCallerProcess(
    const victorios::ipc::IpcMessage& req, victorios::ipc::SharedIpcBuffer*& outBuf, bool& outIsM6) noexcept;

/// @brief Resolve client path relative to `proc` working directory into `vfsBuf->path`.
/// @param proc Active calling process entry, or `nullptr`.
/// @param clientBuf Caller `SharedIpcBuffer` holding raw path.
/// @param rawLen Bounded path byte length passed in IPC register.
/// @param vfsBuf Target POSIX-to-VFS buffer receiving the resolved canonical path.
/// @return Byte length written to `vfsBuf->path`, or zero when normalisation fails. @satisfies
/// VICTORIOS-SRV-POSIX-001-36
size_t resolveClientPathToVfs(const victorios::sys::ProcessEntry* proc,
    const victorios::ipc::SharedIpcBuffer* clientBuf, size_t rawLen, victorios::ipc::SharedIpcBuffer* vfsBuf) noexcept;

/// @brief Format a `/proc` directory path for `ProcDir` descriptor handles.
/// @param kind Parsed `/proc` directory kind.
/// @param pid Process identifier associated with the handle.
/// @param out Destination character buffer.
/// @param cap Byte capacity of `out`.
/// @return Path byte length excluding trailing null terminator. @satisfies VICTORIOS-SRV-POSIX-001-37
size_t formatProcDirPath(victorios::sys::ProcPathKind kind, int32_t pid, char* out, size_t cap) noexcept;

/// @brief Check whether a parsed virtual `/proc` path resolves to a valid target.
/// @param kind Virtual `/proc` target kind.
/// @param pid Parsed process identifier, or zero for global files.
/// @param fd Parsed file descriptor number for `PidFdEntry`, or `-1`.
/// @return True when the target exists. @satisfies VICTORIOS-SRV-POSIX-001-37
bool isProcTargetValid(victorios::sys::ProcPathKind kind, int32_t pid, int32_t fd = -1) noexcept;

/// @brief Render one `/proc` virtual file into `out` from live counters.
/// @param kind Target `/proc` file classification.
/// @param pid Parsed process identifier for per-process entries.
/// @param out Destination character buffer.
/// @param cap Byte capacity of `out`.
/// @return Byte count written excluding trailing null byte. @satisfies VICTORIOS-SRV-POSIX-001-37
size_t renderProcFile(victorios::sys::ProcPathKind kind, int32_t pid, char* out, size_t cap) noexcept;

/// @brief Populate an IPC metadata reply for a `/proc` path.
/// @param kind Parsed `/proc` target classification.
/// @param pid Parsed process identifier for per-process entries.
/// @param fd Parsed file descriptor number for `PidFdEntry`, or `-1`.
/// @param followLinks True for `stat`, or false for `lstat`.
/// @param rep Destination IPC reply message. @satisfies VICTORIOS-SRV-POSIX-001-37
void fillProcStatReply(victorios::sys::ProcPathKind kind, int32_t pid, int32_t fd, bool followLinks,
    victorios::ipc::IpcMessage& rep) noexcept;

/// @brief Dispatch file descriptor operations including `Open`, `Read`, `Write`, `Close`, and `Stat`.
/// @param op Incoming POSIX operation opcode.
/// @param ctx Active request context.
/// @return True when handled by this subsystem. @satisfies VICTORIOS-SRV-POSIX-001-37
bool dispatchFdOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept;

/// @brief Dispatch filesystem namespace operations including `Mkdir`, `Unlink`, `Rename`, and `Chmod`.
/// @param op Incoming POSIX operation opcode.
/// @param ctx Active request context.
/// @return True when handled by this subsystem. @satisfies VICTORIOS-SRV-POSIX-001-37
bool dispatchFsOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept;

/// @brief Dispatch process, signal, scheduling, and credential operations.
/// @param op Incoming POSIX operation opcode.
/// @param ctx Active request context.
/// @return True when handled by this subsystem. @satisfies VICTORIOS-SRV-POSIX-001-37
bool dispatchProcOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept;

/// @brief Dispatch pipe, polling, and pseudo-terminal operations.
/// @param op Incoming POSIX operation opcode.
/// @param ctx Active request context.
/// @return True when handled by this subsystem. @satisfies VICTORIOS-SRV-POSIX-001-37
bool dispatchPipePtyOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept;

/// @brief Dispatch socket and loopback networking operations.
/// @param op Incoming POSIX operation opcode.
/// @param ctx Active request context.
/// @return True when handled by this subsystem. @satisfies VICTORIOS-SRV-POSIX-001-37
bool dispatchNetOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept;

/// @brief Dispatch POSIX message queue, semaphore, and System V IPC operations.
/// @param op Incoming POSIX operation opcode.
/// @param ctx Active request context.
/// @return True when handled by this subsystem. @satisfies VICTORIOS-SRV-POSIX-001-37
bool dispatchIpcOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept;

/// @brief Dispatch shared memory, file mmap, clock, and shutdown operations.
/// @param op Incoming POSIX operation opcode.
/// @param ctx Active request context.
/// @return True when handled by this subsystem. @satisfies VICTORIOS-SRV-POSIX-001-38
bool dispatchProcFsMiscOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept;

/// @brief Close a VFS node handle via `vfs.elf`.
/// @param nodeIdx VFS node index to close. @satisfies VICTORIOS-SRV-POSIX-001-38
void closeVfsNode(int32_t nodeIdx) noexcept;
/// @brief Read from a socket descriptor into `ctx.clientBuf`.
/// @param ctx Active request context.
/// @param entry Descriptor table entry.
/// @param maxBytes Maximum bytes to read. @satisfies VICTORIOS-SRV-POSIX-001-38
void readSocketFd(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t maxBytes) noexcept;
/// @brief Read from a VFS file or pipe descriptor.
/// @param ctx Active request context.
/// @param entry Descriptor table entry.
/// @param maxBytes Maximum bytes to read. @satisfies VICTORIOS-SRV-POSIX-001-38
void readVfsOrPipeFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t maxBytes) noexcept;
/// @brief Read from a synthetic `/proc` file descriptor.
/// @param ctx Active request context.
/// @param entry Descriptor table entry.
/// @param maxBytes Maximum bytes to read. @satisfies VICTORIOS-SRV-POSIX-001-38
void readProcFileFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t maxBytes) noexcept;
/// @brief Read from a pseudo-terminal master or slave descriptor.
/// @param ctx Active request context.
/// @param entry Descriptor table entry.
/// @param maxBytes Maximum bytes to read. @satisfies VICTORIOS-SRV-POSIX-001-38
void readPtyFd(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t maxBytes) noexcept;
/// @brief Handle POSIX `close`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-38
void handleClose(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `dup2`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-38
void handleDup2(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `dup`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-38
void handleDup(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `fcntl`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-38
void handleFcntl(RequestContext& ctx) noexcept;
/// @brief Handle POSIX advisory file-lock `fcntl`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-39
void handleFcntlLock(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `fsync`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-39
void handleFsync(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `fstat`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-39
void handleFstat(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `lseek`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-39
void handleLseek(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `isatty`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-39
void handleIsatty(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `pread`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-39
void handlePread(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `pwrite`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-39
void handlePwrite(RequestContext& ctx) noexcept;
/// @brief Handle `GetFdPath` lookup.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-39
void handleGetFdPath(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `stat`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-39
void handleStat(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `lstat`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-39
void handleLstat(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `ftruncate`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-40
void handleTruncate(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `chmod`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-40
void handleChmod(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `fchmod`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-40
void handleFchmod(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `sync`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-40
void handleSync(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `statvfs`/`statfs`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-40
void handleStatFs(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `chown`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-40
void handleChown(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `fchown`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-40
void handleFchown(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `utimensat`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-40
void handleUtimens(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `futimens`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-40
void handleFutimens(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `chroot`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-40
void handleChroot(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `waitpid`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-41
void handleWaitPid(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `kill`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-41
void handleKill(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `sigqueue`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-41
void handleSigQueueVal(RequestContext& ctx) noexcept;
/// @brief Handle `SA_NOCLDWAIT` update.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-41
void handleSetNoCldWait(RequestContext& ctx) noexcept;
/// @brief Handle process exit notification.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-41
void handleExitProc(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `getpid`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-41
void handleGetPid(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `getppid`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-41
void handleGetPpid(RequestContext& ctx) noexcept;
/// @brief Handle kernel-reported child reap status.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-41
void handleReportReaped(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `setpgid`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-41
void handleSetPgid(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `getpgid`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-41
void handleGetPgid(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `setsid`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-42
void handleSetSid(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `getsid`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-42
void handleGetSid(RequestContext& ctx) noexcept;
/// @brief Handle POSIX `getrusage`.
/// @param ctx Active request context. @satisfies VICTORIOS-SRV-POSIX-001-42
void handleGetRusage(RequestContext& ctx) noexcept;
/// @brief Poll running children for kernel-reported exit transitions.
/// @param parentPid Parent process identifier.
/// @param releaseBackendRefs True to release backend descriptor references. @satisfies VICTORIOS-SRV-POSIX-001-42
void pollRunningChildrenExit(int32_t parentPid, bool releaseBackendRefs) noexcept;
/// @brief Return true when a descriptor entry permits reading.
/// @param entry Descriptor table entry pointer.
/// @return True when readable. @satisfies VICTORIOS-SRV-POSIX-001-42
bool isReadableFdEntry(const victorios::sys::FdEntry* entry) noexcept;
/// @brief Initialise the shared futex wake-epoch page for batched sleeping `poll()`.
void initPollWakeEpoch() noexcept;
/// @brief Advance the poll wake-epoch and wake sleeping futex waiters when armed.
void notifyPollWaiters() noexcept;
/// @brief Evaluate wire `pollKind` readiness for one open descriptor entry.
/// @param ctx Active request context.
/// @param entry Open descriptor entry.
/// @param outExternal Set true when external hardware or server polling is required.
/// @param outRc Output status code (`0` or negative kernel errno).
/// @return Wire readiness encoding matching `translateWirePollEvents`. @satisfies VICTORIOS-SRV-POSIX-001-42
uint64_t evaluateFdPollKind(
    RequestContext& ctx, const victorios::sys::FdEntry& entry, bool& outExternal, int64_t& outRc) noexcept;
/// @brief Handle `PosixOp::PollEpochMap`.
/// @param ctx Active request context.
void handlePollEpochMap(RequestContext& ctx) noexcept;
/// @brief Handle `PosixOp::PollBatch`.
/// @param ctx Active request context.
void handlePollBatch(RequestContext& ctx) noexcept;
/// @brief Return true when a queued `SCM_RIGHTS` bundle awaits `backendId`.
/// @param backendId Receiving `AF_UNIX` socket backend identifier.
/// @return True when at least one bundle is pending. @satisfies VICTORIOS-SRV-POSIX-001-42
bool hasPendingUnixScmRights(int32_t backendId) noexcept;
/// @brief Pop and release every queued `SCM_RIGHTS` bundle targeting `backendId`.
/// @param backendId Closing `AF_UNIX` socket backend identifier.
void drainUnixScmQueue(int32_t backendId) noexcept;
/// @brief Handle `PosixOp::SockSendMsg` with optional `AF_UNIX` `SCM_RIGHTS` control payload.
/// @param ctx Active request context.
void handleSockSendMsg(RequestContext& ctx) noexcept;
/// @brief Handle `PosixOp::SockRecvMsg` with optional `AF_UNIX` `SCM_RIGHTS` control payload.
/// @param ctx Active request context.
void handleSockRecvMsg(RequestContext& ctx) noexcept;
