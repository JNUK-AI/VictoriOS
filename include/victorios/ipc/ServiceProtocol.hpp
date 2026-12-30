#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::ipc {

/// @brief Fixed Ring-3 virtual address mapping the client-to-POSIX shared frame.
inline constexpr uint64_t kClientPosixBufAddr = 0x0000700000000000ULL;

/// @brief Fixed Ring-3 virtual address mapping the POSIX-to-Virtual File System (VFS) shared frame.
inline constexpr uint64_t kPosixVfsBufAddr = 0x0000700000002000ULL;

/// @brief Fixed Ring-3 virtual address mapping the VFS-to-driver shared frame.
inline constexpr uint64_t kVfsDrvBufAddr = 0x0000700000004000ULL;

/// @brief Fixed Ring-3 virtual address mapping the read-only Tape Archive (TAR) ramdisk frame inside drv.elf.
inline constexpr uint64_t kDrvRamdiskAddr = 0x0000700000010000ULL;

/// @brief Fixed Ring-3 virtual address mapping the read-only framebuffer metadata page inside `drv.elf`.
/// @satisfies VICTORIOS-VTY-002-01
inline constexpr uint64_t kDrvFbInfoAddr = 0x000070000000C000ULL;

/// @brief Fixed Ring-3 virtual address mapping the uncached linear framebuffer aperture inside `drv.elf`.
/// @satisfies VICTORIOS-VTY-002-01
inline constexpr uint64_t kDrvFramebufferAddr = 0x0000700004000000ULL;

/// @brief Fixed Ring-3 virtual address mapping the POSIX-to-network shared frame.
inline constexpr uint64_t kPosixNetBufAddr = 0x0000700000006000ULL;

/// @brief Fixed Ring-3 virtual address mapping the `e1000` `MMIO` aperture inside `net.elf`.
inline constexpr uint64_t kNetMmioAddr = 0x0000700000100000ULL;

/// @brief Fixed Ring-3 virtual address mapping the `e1000` `DMA` buffer pool inside `net.elf`.
inline constexpr uint64_t kNetDmaAddr = 0x0000700000200000ULL;

/// @brief Fixed Ring-3 virtual address mapping the VFS-to-block shared frame.
inline constexpr uint64_t kVfsBlkBufAddr = 0x0000700000008000ULL;

/// @brief Fixed Ring-3 virtual address mapping the `AHCI` `MMIO` aperture inside `blk.elf`.
inline constexpr uint64_t kBlkMmioAddr = 0x0000700000300000ULL;

/// @brief Fixed Ring-3 virtual address mapping the `AHCI` `DMA` pool inside `blk.elf`.
inline constexpr uint64_t kBlkDmaAddr = 0x0000700000400000ULL;

/// @brief Virtual base inside `posix.elf` mapping per-process client SharedIpcBuffer pool slots.
inline constexpr uint64_t kPosixClientPoolBase = 0x0000700001000000ULL;

/// @brief Maximum concurrent worker threads spawned inside `posix.elf` and `vfs.elf`.
inline constexpr size_t kMaxServerWorkers = 4U;

/// @brief Virtual base for secondary worker `posix -> vfs` `SharedIpcBuffer` mappings.
inline constexpr uint64_t kPosixVfsWorkerBufBase = 0x0000700002000000ULL;

/// @brief Virtual base for secondary worker `posix -> net` `SharedIpcBuffer` mappings.
inline constexpr uint64_t kPosixNetWorkerBufBase = 0x0000700002010000ULL;

/// @brief Capability badge base identifying `posix.elf` workers `1..3` calling `vfs.elf`.
inline constexpr uint64_t kVfsWorkerBadgeBase = 0x10ULL;

/// @brief Capability badge base identifying `posix.elf` workers `1..3` calling `net.elf`.
inline constexpr uint64_t kNetWorkerBadgeBase = 0x20ULL;

/// @brief Byte capacity of the path slot inside one 8 kB SharedIpcBuffer region.
inline constexpr size_t kIpcPathMax = 256U;

/// @brief Byte capacity of the bulk payload slot inside one 8 kB SharedIpcBuffer region.
inline constexpr size_t kIpcDataMax = 7936U;

/// @brief Shared 8 kB Ring-3 transfer layout used across client, POSIX, VFS, and driver servers.
/// @satisfies VICTORIOS-CORE-001-02
struct SharedIpcBuffer {
    /// @brief Null-terminated path or control string transferred by offset-zero RPCs.
    char path[kIpcPathMax] {};
    /// @brief Bulk byte payload transferred between servers.
    uint8_t data[kIpcDataMax] {};
};

static_assert(sizeof(SharedIpcBuffer) == 8192U, "SharedIpcBuffer must fill exactly two 4 KiB pages");

/// @brief Extended file ownership, device, link count, and timestamp payload for stat calls.
/// @satisfies VICTORIOS-CORE-001-02
struct StatExtMeta {
    /// @brief Owner user identifier (`uid`).
    uint32_t uid { 0U };
    /// @brief Owner group identifier (`gid`).
    uint32_t gid { 0U };
    /// @brief Device identifier (`st_dev`) of the owning mount.
    uint32_t dev { 0U };
    /// @brief Directory entry count (`st_nlink`) of the backing inode.
    uint32_t nlink { 0U };
    /// @brief Device number (`st_rdev`) for character and block devices.
    uint64_t rdev { 0ULL };
    /// @brief Last access timestamp in seconds since the `POSIX` epoch.
    int64_t atimeSec { 0LL };
    /// @brief Last modification timestamp in seconds since the `POSIX` epoch.
    int64_t mtimeSec { 0LL };
    /// @brief Last status change timestamp in seconds since the `POSIX` epoch.
    int64_t ctimeSec { 0LL };
};

static_assert(sizeof(StatExtMeta) == 48U, "StatExtMeta must stay fixed at 48 bytes inside data");

/// @brief Freestanding mirror of `struct flock` for advisory lock transfer.
/// @satisfies VICTORIOS-CORE-001-02
struct FlockWire {
    /// @brief Lock type (`F_RDLCK`, `F_WRLCK`, `F_UNLCK`).
    int16_t l_type { 0 };
    /// @brief Offset reference (`SEEK_SET`, `SEEK_CUR`, `SEEK_END`).
    int16_t l_whence { 0 };
    /// @brief Starting byte offset.
    int64_t l_start { 0LL };
    /// @brief Locked byte length (`0` for through end of file).
    int64_t l_len { 0LL };
    /// @brief Process `PID` holding a conflicting lock.
    int32_t l_pid { 0 };
    /// @brief Alignment padding matching the `libc` `struct flock` layout.
    int32_t pad { 0 };
};

static_assert(sizeof(FlockWire) == 32U, "FlockWire must match struct flock layout");

/// @brief Advisory record lock request transferred in `SharedIpcBuffer::data` for `PosixOp::FcntlLock`.
/// @satisfies VICTORIOS-CORE-001-02
struct FcntlLockWire {
    /// @brief Device identifier (`st_dev`) of the target file.
    uint64_t dev { 0ULL };
    /// @brief Inode number (`st_ino`) of the target file.
    uint64_t ino { 0ULL };
    /// @brief Command (`F_GETLK`, `F_SETLK`, or `F_SETLKW`).
    int64_t cmd { 0LL };
    /// @brief Current file offset of the descriptor for `SEEK_CUR`.
    uint64_t fdOffset { 0ULL };
    /// @brief Current file size for `SEEK_END`.
    uint64_t fileSize { 0ULL };
    /// @brief Lock descriptor; `l_pid` returns the conflicting owner on `F_GETLK`.
    FlockWire fl {};
};

static_assert(sizeof(FcntlLockWire) == 72U, "FcntlLockWire must be 72 bytes");

/// @brief Timestamp update payload transferred in `SharedIpcBuffer::data` for `utimensat` and `futimens`.
/// @satisfies VICTORIOS-CORE-001-02
struct UtimensPayload {
    /// @brief Target access timestamp in seconds.
    int64_t atimeSec { 0LL };
    /// @brief Target modification timestamp in seconds.
    int64_t mtimeSec { 0LL };
    /// @brief Status change timestamp applied when updating either time.
    int64_t ctimeSec { 0LL };
};

static_assert(sizeof(UtimensPayload) == 24U, "UtimensPayload must be 24 bytes");

/// @brief Caller credentials packed into the tail of `SharedIpcBuffer::data` on `VfsOp` requests.
/// @satisfies VICTORIOS-CORE-001-02
struct VfsCallerCreds {
    /// @brief Real user identifier of the calling process.
    uint32_t uid { 0U };
    /// @brief Effective user identifier of the calling process.
    uint32_t euid { 0U };
    /// @brief Real group identifier of the calling process.
    uint32_t gid { 0U };
    /// @brief Effective group identifier of the calling process.
    uint32_t egid { 0U };
    /// @brief Count of valid entries in `groups`.
    uint32_t ngroups { 0U };
    /// @brief Supplementary group identifiers of the calling process.
    uint32_t groups[victorios::abi::kMaxSuppGroups] {};
};

/// @brief Reserved byte size of the `VfsCallerCreds` area at the tail of `SharedIpcBuffer::data`.
inline constexpr size_t kVfsCallerCredsBytes = 88U;

static_assert(sizeof(VfsCallerCreds) <= kVfsCallerCredsBytes, "VfsCallerCreds must fit the reserved tail area");

/// @brief Maximum bulk payload bytes in `SharedIpcBuffer::data` with the credentials tail reserved.
inline constexpr size_t kIpcPayloadMax = kIpcDataMax - kVfsCallerCredsBytes;

/// @brief Non-blocking deferred Remote Procedure Call (`RPC`) retry status returned while waiting on a Ring-3
/// provider.
inline constexpr int64_t kDeferredRpcWaitStatus = -512LL;

/// @brief Operation labels handled by the Ring-3 device driver server (drv.elf).
/// @satisfies VICTORIOS-CORE-001-02
enum class DriverOp : uint64_t {
    /// @brief Write byte payload bytes from SharedIpcBuffer::data to the serial console.
    ConsoleWrite = 0x101ULL,
    /// @brief Query total byte size of the preloaded ramdisk image.
    RamdiskSize = 0x102ULL,
    /// @brief Read bytes from the preloaded ramdisk into SharedIpcBuffer::data.
    RamdiskRead = 0x103ULL,
    /// @brief Read non-blocking keyboard/serial input bytes into SharedIpcBuffer::data.
    ConsoleRead = 0x104ULL,
    /// @brief Read Complementary Metal-Oxide-Semiconductor (`CMOS`) Real-Time Clock (`RTC`) snapshot into
    /// SharedIpcBuffer::data.
    RtcRead = 0x105ULL,
    /// @brief Write CMOS `RTC` registers from an RtcDateTime payload in SharedIpcBuffer::data.
    RtcWrite = 0x106ULL,
    /// @brief Poll merged serial and `PS/2` keyboard input readiness (`1` ready, `0` idle).
    /// @satisfies VICTORIOS-VTY-002-01
    ConsolePoll = 0x107ULL,
    /// @brief Switch console input line mode (`1` canonical, `0` raw).
    /// @satisfies VICTORIOS-VTY-002-01
    ConsoleSetMode = 0x108ULL,
    /// @brief Query active console window size packed as `(rows << 16) | cols`.
    /// @satisfies VICTORIOS-VTY-002-01
    ConsoleGetWinsize = 0x109ULL,
    /// @brief Query validated linear framebuffer geometry and presence metadata.
    /// @satisfies VICTORIOS-CORE-001-02
    FbGetInfo = 0x10AULL,
    /// @brief Switch framebuffer ownership between text terminal and graphics mode.
    FbSetMode = 0x10BULL,
    /// @brief Delegate a non-grantable framebuffer `MemoryFrame` capability handle.
    FbGetMapCap = 0x10CULL,
    /// @brief Release exclusive graphics ownership and restore `VT100` blits.
    FbRelease = 0x10DULL,
    /// @brief Read queued 16-byte raw keyboard and `PS/2` mouse input events.
    /// @satisfies VICTORIOS-CORE-001-02
    InputRead = 0x10EULL,
    /// @brief Query readiness of raw keyboard and mouse input event queue.
    InputPoll = 0x10FULL,
    /// @brief Stop the device driver server loop cleanly.
    Shutdown = 0x1FFULL
};

/// @brief Operation labels handled by the Virtual File System (VFS) server (vfs.elf).
/// @satisfies VICTORIOS-CORE-001-02
enum class VfsOp : uint64_t {
    /// @brief Open or create a path and return a VFS node index.
    Open = 0x201ULL,
    /// @brief Read bytes from an open VFS node at a given offset.
    Read = 0x202ULL,
    /// @brief Write bytes to an open VFS node or console device.
    Write = 0x203ULL,
    /// @brief Release a VFS open reference cleanly.
    Close = 0x204ULL,
    /// @brief Query file kind and byte size for a normalised path.
    Stat = 0x205ULL,
    /// @brief Create an empty directory node at a normalised path.
    Mkdir = 0x206ULL,
    /// @brief Remove a regular file or empty writable entry.
    Unlink = 0x207ULL,
    /// @brief Allocate a bounded circular POSIX pipe inside the VFS server.
    PipeCreate = 0x208ULL,
    /// @brief Read queued bytes from a pipe identifier.
    PipeRead = 0x209ULL,
    /// @brief Write payload bytes into a pipe identifier.
    PipeWrite = 0x20AULL,
    /// @brief Close a read or write pipe handle reference.
    PipeClose = 0x20BULL,
    /// @brief Query metadata directly for an open VFS node index.
    Fstat = 0x20CULL,
    /// @brief Read one direct child directory entry at a cursor index.
    ReadDir = 0x20DULL,
    /// @brief Read available ASCII bytes from the console driver into SharedIpcBuffer::data.
    ConsoleRead = 0x20EULL,
    /// @brief Increment reader or writer reference count on an active pipe (`dup`/`fork`).
    PipeRef = 0x20FULL,
    /// @brief Increment open reference count on a VFS file or directory node.
    AddRef = 0x210ULL,
    /// @brief Query metadata for a path without following a trailing symlink.
    Lstat = 0x211ULL,
    /// @brief Create a symbolic link node pointing to a target path string.
    Symlink = 0x212ULL,
    /// @brief Read raw target path stored in a symbolic link node.
    Readlink = 0x213ULL,
    /// @brief Rename or move a writable file, symlink, or directory.
    Rename = 0x214ULL,
    /// @brief Remove an empty writable directory.
    Rmdir = 0x215ULL,
    /// @brief Update Unix permission mode bits on a path.
    Chmod = 0x216ULL,
    /// @brief Update Unix permission mode bits on an open VFS node.
    Fchmod = 0x217ULL,
    /// @brief Resize an open writable file to a specified byte length.
    Truncate = 0x218ULL,
    /// @brief Create a regular file hard link copy.
    Link = 0x219ULL,
    /// @brief Create a named First-In-First-Out (FIFO) pipe node.
    Mkfifo = 0x21AULL,
    /// @brief Copy the canonical path of an open VFS node index.
    GetPath = 0x21BULL,
    /// @brief Query POSIX `poll` readiness bitmask for an active pipe slot.
    PipePoll = 0x21CULL,
    /// @brief Flush mounted block-backed filesystem state and device caches.
    Sync = 0x21DULL,
    /// @brief Query filesystem block and inode statistics into `SharedIpcBuffer::data`.
    StatFs = 0x21EULL,
    /// @brief Read hardware RTC date and time via `drv.elf` into `SharedIpcBuffer::data`.
    RtcRead = 0x21FULL,
    /// @brief Write hardware RTC date and time from `SharedIpcBuffer::data` via `drv.elf`.
    RtcWrite = 0x220ULL,
    /// @brief Update owner `uid` and `gid` on a normalised path.
    Chown = 0x221ULL,
    /// @brief Update owner `uid` and `gid` on an open `VFS` node index.
    Fchown = 0x222ULL,
    /// @brief Update access and modification timestamps on a normalised path.
    Utimens = 0x223ULL,
    /// @brief Update access and modification timestamps on an open `VFS` node index.
    Futimens = 0x224ULL,
    /// @brief Set the active `chroot` directory confining symlink expansion inside `vfs.elf`.
    SetChroot = 0x225ULL,
    /// @brief Query merged console input readiness from `drv.elf`.
    /// @satisfies VICTORIOS-VTY-002-01
    ConsolePoll = 0x226ULL,
    /// @brief Forward console canonical or raw mode switch to `drv.elf`.
    /// @satisfies VICTORIOS-VTY-002-01
    ConsoleSetMode = 0x227ULL,
    /// @brief Query active console window dimensions from `drv.elf`.
    /// @satisfies VICTORIOS-VTY-002-01
    ConsoleGetWinsize = 0x228ULL,
    /// @brief Forward framebuffer geometry query to `drv.elf`.
    /// @satisfies VICTORIOS-CORE-001-02
    FbGetInfo = 0x229ULL,
    /// @brief Forward framebuffer mode switch request to `drv.elf`.
    FbSetMode = 0x22AULL,
    /// @brief Forward framebuffer capability handoff request to `drv.elf`.
    FbGetMapCap = 0x22BULL,
    /// @brief Forward framebuffer release notification to `drv.elf`.
    FbRelease = 0x22CULL,
    /// @brief Forward raw input-event read request to `drv.elf`.
    InputRead = 0x22DULL,
    /// @brief Forward raw input-event poll request to `drv.elf`.
    InputPoll = 0x22EULL,
    /// @brief Register an external Ring-3 filesystem mount prefix.
    /// @satisfies VICTORIOS-CORE-001-02
    MountRegister = 0x22FULL,
    /// @brief Unregister an external Ring-3 filesystem mount prefix.
    MountUnregister = 0x230ULL,
    /// @brief Forward shutdown to blk.elf and drv.elf and stop the VFS server cleanly.
    Shutdown = 0x2FFULL
};

/// @brief Operation labels handled by the POSIX personality server (posix.elf).
/// @satisfies VICTORIOS-CORE-001-02
enum class PosixOp : uint64_t {
    /// @brief Open or create a path inside the calling process file descriptor table.
    Open = 0x301ULL,
    /// @brief Read bytes through a file descriptor into SharedIpcBuffer::data.
    Read = 0x302ULL,
    /// @brief Write bytes from SharedIpcBuffer::data through a file descriptor.
    Write = 0x303ULL,
    /// @brief Close an open file descriptor slot.
    Close = 0x304ULL,
    /// @brief Query metadata for a normalised path via vfs.elf.
    Stat = 0x305ULL,
    /// @brief Create a paired pipe read/write file descriptor pair.
    Pipe = 0x306ULL,
    /// @brief Duplicate an open file descriptor onto a target descriptor number.
    Dup2 = 0x307ULL,
    /// @brief Clone parent file descriptors and spawn a child POSIX process entry.
    Fork = 0x308ULL,
    /// @brief Reap an exited child process status for a parent process.
    WaitPid = 0x309ULL,
    /// @brief Deliver a POSIX signal such as `SIGKILL` to a process identifier.
    Kill = 0x30AULL,
    /// @brief Mark a POSIX process exited and store its exit status.
    ExitProc = 0x30BULL,
    /// @brief Query the numeric process identifier bound to a process record.
    GetPid = 0x30CULL,
    /// @brief Query metadata for an open file descriptor slot.
    Fstat = 0x30DULL,
    /// @brief Adjust byte offset on an open seekable file descriptor.
    Lseek = 0x30EULL,
    /// @brief Read next directory entry name and metadata from a directory descriptor.
    GetDents = 0x30FULL,
    /// @brief Create a new directory beneath the process working directory.
    Mkdir = 0x310ULL,
    /// @brief Remove a writable file beneath the process working directory.
    Unlink = 0x311ULL,
    /// @brief Copy the active process working directory into SharedIpcBuffer::path.
    GetCwd = 0x312ULL,
    /// @brief Change the active process working directory to a valid Directory path.
    Chdir = 0x313ULL,
    /// @brief Duplicate a descriptor onto the lowest slot greater than or equal to target.
    Dup = 0x314ULL,
    /// @brief Inspect or update descriptor flags such as close-on-exec.
    Fcntl = 0x315ULL,
    /// @brief Close close-on-exec descriptors after a process executes a new ELF image.
    ExecNotify = 0x316ULL,
    /// @brief Query the parent process identifier bound to the calling process record.
    GetPpid = 0x317ULL,
    /// @brief Query metadata without following a trailing symlink.
    Lstat = 0x318ULL,
    /// @brief Create a symbolic link entry.
    Symlink = 0x319ULL,
    /// @brief Read raw symbolic link target path.
    Readlink = 0x31AULL,
    /// @brief Rename or move a path.
    Rename = 0x31BULL,
    /// @brief Remove an empty directory.
    Rmdir = 0x31CULL,
    /// @brief Update mode bits for a path.
    Chmod = 0x31DULL,
    /// @brief Update mode bits for an open descriptor.
    Fchmod = 0x31EULL,
    /// @brief Truncate a file or descriptor to a specified length.
    Truncate = 0x31FULL,
    /// @brief Create a file link between two paths.
    Link = 0x320ULL,
    /// @brief Update and return the calling process creation umask.
    Umask = 0x321ULL,
    /// @brief Query resource limits for the calling process.
    GetRlimit = 0x322ULL,
    /// @brief Update resource limits for the calling process.
    SetRlimit = 0x323ULL,
    /// @brief Query nice scheduling priority.
    GetPriority = 0x324ULL,
    /// @brief Update nice scheduling priority.
    SetPriority = 0x325ULL,
    /// @brief Query POSIX scheduling policy for a process.
    GetScheduler = 0x326ULL,
    /// @brief Update POSIX scheduling policy and parameters.
    SetScheduler = 0x327ULL,
    /// @brief Query POSIX scheduling parameters for a process.
    GetParam = 0x328ULL,
    /// @brief Update POSIX scheduling parameters for a process.
    SetParam = 0x329ULL,
    /// @brief Bind the calling kernel thread identifier to a forked process record.
    RegisterTid = 0x32AULL,
    /// @brief Query whether an open descriptor refers to the console terminal.
    Isatty = 0x32BULL,
    /// @brief Create a named First-In-First-Out (FIFO) pipe node beneath the working directory.
    Mkfifo = 0x32CULL,
    /// @brief Change the active process working directory to an open directory descriptor.
    Fchdir = 0x32DULL,
    /// @brief Query POSIX `poll` readiness bitmask for one open file descriptor.
    PollFd = 0x32EULL,
    /// @brief Report an exited child's kernel thread identifier and exit code to update `ProcessTable`.
    ReportReaped = 0x32FULL,
    /// @brief Create or open a System V message queue.
    MsgGet = 0x330ULL,
    /// @brief Inspect or control a System V message queue.
    MsgCtl = 0x331ULL,
    /// @brief Send a message into a System V message queue.
    MsgSnd = 0x332ULL,
    /// @brief Receive a message from a System V message queue.
    MsgRcv = 0x333ULL,
    /// @brief Create or open a System V semaphore set.
    SemGet = 0x334ULL,
    /// @brief Perform atomic operations on a System V semaphore set.
    SemOp = 0x335ULL,
    /// @brief Inspect or control a System V semaphore set.
    SemCtl = 0x336ULL,
    /// @brief Create or open a System V shared memory identifier.
    ShmGet = 0x337ULL,
    /// @brief Inspect or control a System V shared memory identifier.
    ShmCtl = 0x338ULL,
    /// @brief Allocate a loopback stream or datagram socket descriptor.
    Socket = 0x340ULL,
    /// @brief Bind a socket descriptor to a local loopback port or path.
    Bind = 0x341ULL,
    /// @brief Mark a bound stream socket as passive listening.
    Listen = 0x342ULL,
    /// @brief Accept an incoming loopback stream connection onto a new descriptor.
    Accept = 0x343ULL,
    /// @brief Connect a loopback socket to a peer port or path.
    Connect = 0x344ULL,
    /// @brief Send payload bytes over a loopback socket descriptor.
    SockSend = 0x345ULL,
    /// @brief Receive payload bytes from a loopback socket descriptor.
    SockRecv = 0x346ULL,
    /// @brief Shut down read or write halves of a loopback socket.
    SockShutdown = 0x347ULL,
    /// @brief Query local bound endpoint address of a socket descriptor.
    SockName = 0x348ULL,
    /// @brief Query connected peer endpoint address of a socket descriptor.
    PeerName = 0x349ULL,
    /// @brief Query an integer socket option value.
    GetSockOpt = 0x34AULL,
    /// @brief Update an integer socket option value.
    SetSockOpt = 0x34BULL,
    /// @brief Create a pre-connected bidirectional socket descriptor pair.
    SocketPair = 0x34CULL,
    /// @brief Flush dirty persistent filesystem buffers and disk write caches.
    Sync = 0x34DULL,
    /// @brief Query filesystem block and inode statistics for a path or file descriptor.
    StatFs = 0x34EULL,
    /// @brief Read or write hardware RTC date and time for an open `/dev/rtc` descriptor.
    RtcTime = 0x34FULL,
    /// @brief Manage Pseudo-Terminal (`PTY`) unlock, path query, attributes, winsize, and job control.
    PtyCtl = 0x350ULL,
    /// @brief Copy the canonical path of an open directory or file descriptor into `SharedIpcBuffer::path`.
    GetFdPath = 0x351ULL,
    /// @brief Update owner `uid` and `gid` on a path.
    Chown = 0x352ULL,
    /// @brief Update owner `uid` and `gid` on an open descriptor.
    Fchown = 0x353ULL,
    /// @brief Update access and modification timestamps on a path.
    Utimens = 0x354ULL,
    /// @brief Update access and modification timestamps on an open descriptor.
    Futimens = 0x355ULL,
    /// @brief Query the full credential set of the calling process into SharedIpcBuffer::data.
    GetCreds = 0x356ULL,
    /// @brief Apply a `setuid`-family identifier transition to the calling process.
    SetCreds = 0x357ULL,
    /// @brief Query supplementary group identifiers into SharedIpcBuffer::data.
    GetGroups = 0x358ULL,
    /// @brief Replace supplementary group identifiers from SharedIpcBuffer::data.
    SetGroups = 0x359ULL,
    /// @brief Change the calling process `chroot` root directory.
    Chroot = 0x35AULL,
    /// @brief Query the system hostname into SharedIpcBuffer::path.
    GetHostname = 0x35BULL,
    /// @brief Update the system hostname from SharedIpcBuffer::path.
    SetHostname = 0x35CULL,
    /// @brief Set the process group identifier of a process in the caller session.
    SetPgid = 0x35DULL,
    /// @brief Query the process group identifier of a process.
    GetPgid = 0x35EULL,
    /// @brief Create a new session for the calling process.
    SetSid = 0x35FULL,
    /// @brief Query the session identifier of a process.
    GetSid = 0x360ULL,
    /// @brief Query the session identifier controlling the terminal of a descriptor.
    Tcgetsid = 0x361ULL,
    /// @brief Query resource usage counters (`RUSAGE_SELF` or `RUSAGE_CHILDREN`).
    GetRusage = 0x362ULL,
    /// @brief Create or open a named shared memory object and return a descriptor.
    ShmOpen = 0x363ULL,
    /// @brief Remove a named shared memory object from the namespace.
    ShmUnlink = 0x364ULL,
    /// @brief Query the backing physical base and byte size of a shared memory descriptor.
    ShmInfo = 0x365ULL,
    /// @brief Resize a shared memory object to the requested byte length.
    ShmResize = 0x366ULL,
    /// @brief Query or set an advisory record lock on a file (`F_GETLK`/`F_SETLK`/`F_SETLKW`).
    FcntlLock = 0x367ULL,
    /// @brief Validate a descriptor and flush its filesystem state (`fsync`/`fdatasync`).
    Fsync = 0x368ULL,
    /// @brief Create or open a named POSIX message queue and return a queue index.
    MqOpen = 0x369ULL,
    /// @brief Close one reference on a named POSIX message queue.
    MqClose = 0x36AULL,
    /// @brief Remove a named POSIX message queue from the namespace.
    MqUnlink = 0x36BULL,
    /// @brief Send a prioritised message to a named POSIX message queue.
    MqSend = 0x36CULL,
    /// @brief Receive the highest-priority message from a named POSIX message queue.
    MqRecv = 0x36DULL,
    /// @brief Query attributes of a named POSIX message queue.
    MqGetAttr = 0x36EULL,
    /// @brief Update flags of a named POSIX message queue.
    MqSetAttr = 0x36FULL,
    /// @brief Create or open a named POSIX semaphore and return a semaphore index.
    SemOpen = 0x370ULL,
    /// @brief Close one reference on a named POSIX semaphore.
    SemClose = 0x371ULL,
    /// @brief Remove a named POSIX semaphore from the namespace.
    SemUnlink = 0x372ULL,
    /// @brief Wait, post, or query a named POSIX semaphore.
    PosixSemCtl = 0x373ULL,
    /// @brief Register or clear `mq_notify` asynchronous notification on a queue.
    MqNotify = 0x374ULL,
    /// @brief Adjust the count of processes blocked in `mq_receive` on a queue.
    MqWaiter = 0x375ULL,
    /// @brief Queue a signal with payload (`sigqueue`) to a process by pid.
    SigQueueVal = 0x376ULL,
    /// @brief Allocate shared backing frames for a regular file and return physical base and size (`mmap`
    /// `MAP_SHARED`).
    FileMmap = 0x377ULL,
    /// @brief Report the shared backing physical frame of a named POSIX semaphore (`sem_open`).
    SemInfo = 0x378ULL,
    /// @brief Update the per-process `SA_NOCLDWAIT` flag for `SIGCHLD` auto-reaping.
    SetNoCldWait = 0x379ULL,
    /// @brief Set kernel `CLOCK_REALTIME` seconds and nanoseconds for privileged callers.
    SetWallClock = 0x37AULL,
    /// @brief Read bytes from a seekable descriptor at an explicit offset without mutating offset.
    Pread = 0x37BULL,
    /// @brief Write bytes to a seekable descriptor at an explicit offset without mutating offset.
    Pwrite = 0x37CULL,
    /// @brief Evaluate up to 64 `poll()` descriptors in one batched request.
    /// @satisfies VICTORIOS-CORE-001-02
    PollBatch = 0x37DULL,
    /// @brief Map the read-only shared futex poll wake-epoch page.
    /// @satisfies VICTORIOS-CORE-001-02
    PollEpochMap = 0x37EULL,
    /// @brief Transmit payload and `SCM_RIGHTS` control descriptors on a local Unix socket.
    /// @satisfies VICTORIOS-CORE-001-02
    SockSendMsg = 0x37FULL,
    /// @brief Receive payload and `SCM_RIGHTS` control descriptors from a local Unix socket.
    SockRecvMsg = 0x380ULL,
    /// @brief Execute framebuffer geometry or mode control `ioctl` on `/dev/fb0`.
    FbIoctl = 0x381ULL,
    /// @brief Request a delegated framebuffer capability for `MAP_SHARED` mapping.
    FbGetMapCap = 0x382ULL,
    /// @brief Register a Ring-3 filesystem mount provider and return its descriptor.
    /// @satisfies VICTORIOS-CORE-001-02
    MountProvider = 0x383ULL,
    /// @brief Unmount an active external Ring-3 filesystem mount prefix.
    Umount = 0x384ULL,
    /// @brief Forward shutdown through vfs.elf and stop the POSIX server cleanly.
    Shutdown = 0x3FFULL
};

/// @brief Operation labels handled by the Ring-3 network stack server (`net.elf`).
/// @satisfies VICTORIOS-CORE-001-02
enum class NetOp : uint64_t {
    /// @brief Allocate a new stream or datagram socket slot.
    Socket = 0x401ULL,
    /// @brief Bind a socket slot to a `NetEndpointAddr` stored in `SharedIpcBuffer::path`.
    Bind = 0x402ULL,
    /// @brief Transition a bound stream socket into passive listening mode.
    Listen = 0x403ULL,
    /// @brief Accept a pending stream connection onto a new socket slot.
    Accept = 0x404ULL,
    /// @brief Connect a socket slot to a local or remote `NetEndpointAddr`.
    Connect = 0x405ULL,
    /// @brief Transmit payload bytes from `SharedIpcBuffer::data` with optional target address.
    SendTo = 0x406ULL,
    /// @brief Receive payload bytes into `SharedIpcBuffer::data` and sender address into `path`.
    RecvFrom = 0x407ULL,
    /// @brief Shut down read, write, or both halves of a socket slot.
    Shutdown = 0x408ULL,
    /// @brief Release one descriptor reference and close the socket when zero.
    Close = 0x409ULL,
    /// @brief Increment the descriptor reference count on `dup` or `fork`.
    AddRef = 0x40AULL,
    /// @brief Poll socket readiness and advance `NIC` receive processing.
    PollFd = 0x40BULL,
    /// @brief Query local bound `NetEndpointAddr` into `SharedIpcBuffer::path`.
    SockName = 0x40CULL,
    /// @brief Query connected peer `NetEndpointAddr` into `SharedIpcBuffer::path`.
    PeerName = 0x40DULL,
    /// @brief Query an integer socket option on a socket slot.
    GetSockOpt = 0x40EULL,
    /// @brief Update an integer socket option on a socket slot.
    SetSockOpt = 0x40FULL,
    /// @brief Allocate a connected bidirectional socket pair.
    SocketPair = 0x410ULL,
    /// @brief Query hardware `NIC` initialisation and link status.
    NicStatus = 0x411ULL,
    /// @brief Stop the network server loop cleanly.
    ServerShutdown = 0x4FFULL
};

/// @brief Operation labels handled by the Ring-3 `AHCI` block storage server (`blk.elf`).
/// @satisfies VICTORIOS-IPC-001-05
enum class BlkOp : uint64_t {
    /// @brief Query initialised block device presence and total 512-byte sector count.
    Info = 0x501ULL,
    /// @brief Read sectors from a starting Logical Block Address (`LBA`) into `SharedIpcBuffer::data`.
    ReadSectors = 0x502ULL,
    /// @brief Write sectors from `SharedIpcBuffer::data` to a starting `LBA`.
    WriteSectors = 0x503ULL,
    /// @brief Flush volatile disk write caches cleanly.
    Flush = 0x504ULL,
    /// @brief Flush disk caches and stop the block server loop cleanly.
    Shutdown = 0x5FFULL
};

/// @brief Read-only metadata record describing one discovered `NVIDIA` `GK107GL` `GPU`.
/// @satisfies VICTORIOS-SRV-DRV-001-10
struct Gk107glPlatformSlot {
    /// @brief `PCI` bus number.
    uint8_t bus { 0U };
    /// @brief `PCI` device slot `[0..31]`.
    uint8_t device { 0U };
    /// @brief `PCI` function index `[0..7]`.
    uint8_t function { 0U };
    /// @brief Legacy `IRQ` line from configuration space.
    uint8_t irqLine { 0U };
    /// @brief `PCI` device identifier (`0x0FF2`, `0x0FFA`, or `0x0FFE`).
    uint16_t deviceId { 0U };
    /// @brief `PCI` subsystem device identifier.
    uint16_t subsysDeviceId { 0U };
    /// @brief Decoded 64-bit physical `BAR1` `VRAM` base address.
    uint64_t bar1VramPhys { 0ULL };
    /// @brief Decoded 64-bit physical `BAR3` instance base address.
    uint64_t bar3InstPhys { 0ULL };
};

static_assert(sizeof(Gk107glPlatformSlot) == 24U, "Gk107glPlatformSlot must be 24 bytes");

/// @brief Read-only metadata record describing one discovered `AMD` Ellesmere `GPU`.
/// @satisfies VICTORIOS-SRV-DRV-001-10
struct EllesmerePlatformSlot {
    /// @brief `PCI` bus number.
    uint8_t bus { 0U };
    /// @brief `PCI` device slot `[0..31]`.
    uint8_t device { 0U };
    /// @brief `PCI` function index `[0..7]`.
    uint8_t function { 0U };
    /// @brief Legacy `IRQ` line from configuration space.
    uint8_t irqLine { 0U };
    /// @brief `PCI` device identifier (`0x67DF`, `0x67EF`, or `0x6FDF`).
    uint16_t deviceId { 0U };
    /// @brief `PCI` subsystem device identifier.
    uint16_t subsysDeviceId { 0U };
    /// @brief Decoded 64-bit physical `BAR0` `VRAM` base address.
    uint64_t bar0VramPhys { 0ULL };
    /// @brief Decoded 64-bit physical `BAR2` doorbell base address.
    uint64_t bar2DoorbellPhys { 0ULL };
};

static_assert(sizeof(EllesmerePlatformSlot) == 24U, "EllesmerePlatformSlot must be 24 bytes");

/// @brief Read-only metadata page passing discovered platform device parameters to `drv.elf`.
/// @satisfies VICTORIOS-SRV-DRV-001-10
struct PlatformDeviceInfo {
    /// @brief Decoded 32-byte-aligned `SMBus` `I/O` port base address from `BAR4`.
    uint16_t i801IoBase { 0U };
    /// @brief Non-zero when hardware `SPD_WD` protects `DIMM` `SPD` writes.
    uint8_t i801SpdWriteDisabled { 0U };
    /// @brief Bitmask of discovered controllers (`0`: `i801`, `1`: `xHCI`, `2`: `EHCI`, `3`: `HDA`, `4`: `GK107GL`,
    /// `5`: `Ellesmere`).
    uint8_t presentMask { 0U };
    /// @brief Page-relative byte offset of `EHCI` `BAR0` inside its mapped `4 kB` frame.
    uint32_t ehciBarOffset { 0U };
    /// @brief Byte size allocated for the `xHCI` `DMA` and scratchpad pool.
    uint32_t xhciDmaBytes { 0U };
    /// @brief Number of populated entries in `gk107gl` (`0..4`).
    uint8_t gk107glCount { 0U };
    /// @brief Reserved alignment padding.
    uint8_t gk107glReserved[3] {};
    /// @brief Discovered `NVIDIA` `GK107GL` `GPU` aperture records.
    Gk107glPlatformSlot gk107gl[4] {};
    /// @brief Discovered `AMD` Ellesmere `GPU` aperture record.
    EllesmerePlatformSlot ellesmere {};
};

static_assert(sizeof(PlatformDeviceInfo) == 136U, "PlatformDeviceInfo must be 136 bytes");

/// @brief Copy a path string safely into SharedIpcBuffer::path with null termination.
/// @param buf Target 4 kB shared communication buffer.
/// @param path Input path string slice.
/// @return Number of path bytes copied excluding the trailing null byte.
/// @satisfies VICTORIOS-IPC-001-05
inline size_t copyPathToBuffer(SharedIpcBuffer& buf, victorios::types::StringView path) noexcept
{
    const size_t limit = kIpcPathMax - 1U;
    const size_t count = path.size() < limit ? path.size() : limit;
    for (size_t i = 0U; i < count; ++i)
        buf.path[i] = path[i];
    buf.path[count] = '\0';
    return count;
}

/// @brief Extract a bounded path StringView from SharedIpcBuffer::path.
/// @param buf Source 4 kB shared communication buffer.
/// @param maxLen Maximum path byte length supplied by the caller message register.
/// @return Safe StringView bounded by kIpcPathMax - 1 and null termination.
/// @satisfies VICTORIOS-IPC-001-05
inline victorios::types::StringView readPathFromBuffer(const SharedIpcBuffer& buf, size_t maxLen) noexcept
{
    const size_t limit = maxLen < (kIpcPathMax - 1U) ? maxLen : (kIpcPathMax - 1U);
    size_t actual      = 0U;
    while ((actual < limit) && (buf.path[actual] != '\0'))
        ++actual;
    return victorios::types::StringView(buf.path, actual);
}

} // namespace victorios::ipc
