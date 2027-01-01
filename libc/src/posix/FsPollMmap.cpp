#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../ipc/IpcClient.hpp"
#include "victorios/libc/SignalOps.hpp"
#include "victorios/libc/StdlibOps.hpp"
#include "victorios/libc/StringOps.hpp"
#include "victorios/libc/TimeAndPath.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/sys/Credentials.hpp"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#pragma GCC visibility push(hidden)
/// @brief Internal filesystem helpers shared across POSIX filesystem units.
namespace victorios::libc::fs_internal {

/// @brief Wire layout matching `Ext2StatFs` returned by `PosixOp::StatFs`.
struct Ext2StatFsWire {
    /// @brief Filesystem block size in bytes.
    uint32_t blockSize;
    /// @brief Reserved alignment padding.
    uint32_t pad;
    /// @brief Total blocks on volume.
    uint64_t totalBlocks;
    /// @brief Unallocated free blocks on volume.
    uint64_t freeBlocks;
    /// @brief Total inode slots on volume.
    uint64_t totalInodes;
    /// @brief Unallocated free inodes on volume.
    uint64_t freeInodes;
};

/// @brief Resolve a directory-relative path against a directory descriptor.
int resolveDirFdPath(int dirfd, const char* relPath, char* outBuf, size_t outCap, bool requireDir = true) noexcept;
/// @brief Populate a stat structure from an IPC reply message.
void fillStatFromReply(const victorios::ipc::IpcMessage& rep, struct stat* statbuf) noexcept;
/// @brief Populate a statvfs structure from a wire record.
void fillStatvfsFromWire(const Ext2StatFsWire& wire, struct statvfs* out) noexcept;
/// @brief Fill a trailing template suffix with random filename characters.
bool fillTempTemplate(char* tmpl) noexcept;

} // namespace victorios::libc::fs_internal
#pragma GCC visibility pop

using namespace victorios::libc::fs_internal;

/// @brief Maximum tracked shared-file mapping records (`MAP_SHARED`).
/// @satisfies VICTORIOS-CORE-002-06
constexpr size_t kMaxSharedMapRegions = 64U;

/// @brief Active shared-file mapping record. @satisfies VICTORIOS-CORE-002-06
struct SharedMapRegion {
    /// @brief Base virtual address of the mapping.
    uint64_t addr { 0ULL };
    /// @brief Byte length of the mapping.
    uint64_t length { 0ULL };
    /// @brief Backing file descriptor.
    int fd { -1 };
    /// @brief Byte offset of the mapping inside the file.
    off_t offset { 0 };
    /// @brief Slot allocation flag.
    bool used { false };
};

/// @brief File-backed shared mapping registry for `msync` write-back.
static SharedMapRegion g_sharedMaps[kMaxSharedMapRegions] {};

/// @brief Active entry count inside `g_sharedMaps`.
static size_t g_sharedMapCount { 0U };

/// @brief Maximum tracked `mmap` regions for `mlock` range validation.
/// @satisfies VICTORIOS-CORE-002-06
constexpr size_t kMaxMapRegistry = 512U;

/// @brief Record of one `mmap` region used by `mlock` and `munlock` checks. @satisfies VICTORIOS-CORE-002-06
struct MapRegistryEntry {
    /// @brief Base virtual address of the mapping.
    uint64_t addr { 0ULL };
    /// @brief Byte length of the mapping.
    uint64_t length { 0ULL };
    /// @brief Slot allocation flag.
    bool used { false };
    /// @brief True when the range is locked by `mlock` or `mlockall`.
    bool locked { false };
};

/// @brief Process-local registry of active `mmap` regions.
static MapRegistryEntry g_mapRegistry[kMaxMapRegistry] {};

/// @brief Active entry count inside `g_mapRegistry`.
static size_t g_mapRegistryCount { 0U };

/// @brief Bytes currently locked with `mlock` or `mlockall`.
static uint64_t g_lockedBytes { 0ULL };

/// @brief Thread ID owning the `g_mapRegistry` futex lock, or zero when unlocked.
static uint32_t g_mapLockOwner { 0U };

/// @brief Count of threads waiting on `g_mapLockOwner`.
static uint32_t g_mapLockWaiters { 0U };

/// @brief Reentrant recursion depth held by `g_mapLockOwner`.
static uint32_t g_mapLockDepth { 0U };

/// @brief Reentrant `TID`-keyed futex guard serialising `g_mapRegistry`, `g_sharedMaps`, and `g_lockedBytes`.
/// @satisfies VICTORIOS-CORE-002-06
class MapRegistryLockGuard {
public:
    /// @brief Acquire the `g_mapRegistry` lock for the calling thread.
    MapRegistryLockGuard() noexcept
    {
        const uint32_t myTid = victorios::libc::detail::fastSelfTid();
        for (;;) {
            if (__atomic_load_n(&g_mapLockOwner, __ATOMIC_RELAXED) == myTid) {
                g_mapLockDepth = g_mapLockDepth + 1U;
                return;
            }
            uint32_t expected = 0U;
            if (__atomic_compare_exchange_n(
                    &g_mapLockOwner, &expected, myTid, false, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) {
                g_mapLockDepth = 1U;
                return;
            }
            __atomic_fetch_add(&g_mapLockWaiters, 1U, __ATOMIC_SEQ_CST);
            (void)victorios::libc::detail::syscallTransport().syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
                __builtin_bit_cast(uint64_t, &g_mapLockOwner), static_cast<uint64_t>(expected), ~0ULL);
            __atomic_fetch_sub(&g_mapLockWaiters, 1U, __ATOMIC_SEQ_CST);
        }
    }

    /// @brief Release one recursion level of the `g_mapRegistry` lock.
    ~MapRegistryLockGuard() noexcept
    {
        if (g_mapLockDepth == 0U)
            return;
        g_mapLockDepth = g_mapLockDepth - 1U;
        if (g_mapLockDepth == 0U) {
            __atomic_store_n(&g_mapLockOwner, 0U, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&g_mapLockWaiters, __ATOMIC_SEQ_CST) > 0U) {
                (void)victorios::libc::detail::syscallTransport().syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake),
                    __builtin_bit_cast(uint64_t, &g_mapLockOwner), 1ULL, 0ULL);
            }
        }
    }

    /// @brief Deleted copy constructor preventing lock duplication.
    MapRegistryLockGuard(const MapRegistryLockGuard&) = delete;

    /// @brief Deleted copy assignment preventing lock duplication.
    MapRegistryLockGuard& operator=(const MapRegistryLockGuard&) = delete;
};

/// @brief Record a file-backed `MAP_SHARED` region for later `msync`. @satisfies VICTORIOS-CORE-002-06
static void trackSharedMap(uint64_t addr, uint64_t length, int fd, off_t offset) noexcept
{
    MapRegistryLockGuard guard;
    if (g_sharedMapCount < kMaxSharedMapRegions) {
        g_sharedMaps[g_sharedMapCount] = SharedMapRegion { addr, length, fd, offset, true };
        __atomic_store_n(&g_sharedMapCount, g_sharedMapCount + 1U, __ATOMIC_RELEASE);
    }
}
/// @brief Drop any tracked shared mapping covering `addr`. @satisfies VICTORIOS-CORE-002-06
static void untrackSharedMap(uint64_t addr) noexcept
{
    if (__atomic_load_n(&g_sharedMapCount, __ATOMIC_ACQUIRE) == 0U)
        return;
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < g_sharedMapCount;) {
        if (g_sharedMaps[i].used && g_sharedMaps[i].addr == addr) {
            const size_t last  = g_sharedMapCount - 1U;
            g_sharedMaps[i]    = g_sharedMaps[last];
            g_sharedMaps[last] = SharedMapRegion {};
            __atomic_store_n(&g_sharedMapCount, last, __ATOMIC_RELEASE);
        } else {
            ++i;
        }
    }
}
/// @brief Copy a tracked shared mapping covering `addr` into `outRegion`. @satisfies VICTORIOS-CORE-002-06
static bool findSharedMap(uint64_t addr, SharedMapRegion& outRegion) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < g_sharedMapCount; ++i) {
        if (g_sharedMaps[i].used && addr >= g_sharedMaps[i].addr
            && addr < g_sharedMaps[i].addr + g_sharedMaps[i].length) {
            outRegion = g_sharedMaps[i];
            return true;
        }
    }
    return false;
}

/// @brief Record a new mapping in the registry (forward declaration).
static void trackMapping(uint64_t addr, uint64_t length) noexcept;

/// @brief Drop a mapping from the registry (forward declaration).
static void untrackMapping(uint64_t addr) noexcept;

namespace victorios::libc::detail {

/// @brief Reset the `mmap` registry lock after `fork` in the child process. @satisfies VICTORIOS-CORE-002-06
void resetMapRegistryLock() noexcept
{
    g_mapLockDepth = 0U;
    __atomic_store_n(&g_mapLockWaiters, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&g_mapLockOwner, 0U, __ATOMIC_RELEASE);
}

/// @brief Record a raw `VmMap` region in the process mapping registry for `mlock` checks. @satisfies
/// VICTORIOS-CORE-002-06
void noteLibcMapping(uint64_t addr, uint64_t len) noexcept
{
    trackMapping(addr, (len + 4095ULL) & ~4095ULL);
}

/// @brief Remove a raw `VmMap` region from the process mapping registry on unmap. @satisfies POSIX-2024-FD-001-08
void unnoteLibcMapping(uint64_t addr) noexcept
{
    untrackMapping(addr);
}

} // namespace victorios::libc::detail

/// @brief Record a new mapping in the registry. @satisfies POSIX-2024-FD-001-08
static void trackMapping(uint64_t addr, uint64_t length) noexcept
{
    MapRegistryLockGuard guard;
    if (g_mapRegistryCount < kMaxMapRegistry)
        g_mapRegistry[g_mapRegistryCount++] = MapRegistryEntry { addr, length, true, false };
}
/// @brief Drop the registry entry covering `addr`. @satisfies POSIX-2024-FD-001-08
static void untrackMapping(uint64_t addr) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < g_mapRegistryCount;) {
        if (g_mapRegistry[i].used && g_mapRegistry[i].addr == addr) {
            g_mapRegistry[i]                  = g_mapRegistry[--g_mapRegistryCount];
            g_mapRegistry[g_mapRegistryCount] = MapRegistryEntry {};
        } else {
            ++i;
        }
    }
}
/// @brief Check that `[addr, addr + len)` lies inside one mapped region. @satisfies POSIX-2024-FD-001-08
static bool isRangeMapped(uint64_t addr, uint64_t len) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < g_mapRegistryCount; ++i) {
        if (g_mapRegistry[i].used && addr >= g_mapRegistry[i].addr
            && addr + len <= g_mapRegistry[i].addr + g_mapRegistry[i].length)
            return true;
    }
    return false;
}
/// @brief Check whether `[addr, addr + len)` overlaps a locked range. @satisfies POSIX-2024-FD-001-08
static bool isRangeLocked(uint64_t addr, uint64_t len) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < g_mapRegistryCount; ++i) {
        if (g_mapRegistry[i].used && g_mapRegistry[i].locked && addr < g_mapRegistry[i].addr + g_mapRegistry[i].length
            && addr + len > g_mapRegistry[i].addr)
            return true;
    }
    return false;
}
/// @brief Mark the registry entry covering `addr` as locked. @satisfies POSIX-2024-FD-001-08
static void markLocked(uint64_t addr) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < g_mapRegistryCount; ++i) {
        if (g_mapRegistry[i].used && addr >= g_mapRegistry[i].addr
            && addr < g_mapRegistry[i].addr + g_mapRegistry[i].length) {
            g_mapRegistry[i].locked = true;
            return;
        }
    }
}

/// @brief Enforce `RLIMIT_MEMLOCK` for a lock request of `len` bytes. @satisfies POSIX-2024-FD-001-08
static int checkMemlockLimit(uint64_t len) noexcept
{
    struct rlimit rlim {};
    if (getrlimit(RLIMIT_MEMLOCK, &rlim) != 0)
        return 0;
    if (rlim.rlim_cur == RLIM_INFINITY)
        return 0;
    if (g_lockedBytes + len <= static_cast<uint64_t>(rlim.rlim_cur))
        return 0;
    return geteuid() == 0U ? ENOMEM : EPERM;
}

/// @brief Bundled arguments for `mmap` internal helper decomposition. @satisfies POSIX-2024-FD-001-08
struct MmapRequest {
    /// @brief Caller address hint.
    void* addr;
    /// @brief Requested mapping byte length.
    size_t length;
    /// @brief POSIX protection flags (`PROT_*`).
    int prot;
    /// @brief POSIX mapping flags (`MAP_*`).
    int flags;
    /// @brief Backing file descriptor, or `-1`.
    int fd;
    /// @brief Page-aligned byte offset inside `fd`.
    off_t offset;
    /// @brief True when mapping is anonymous (or `/dev/zero`).
    bool isAnon;
};

/// @brief Capability-backed shared mapping geometry returned by `posix.elf`. @satisfies POSIX-2024-FD-001-08
struct SharedBackingInfo {
    /// @brief Number of pages in the backing object.
    uint64_t pageCount { 0ULL };
    /// @brief Total backing byte capacity.
    uint64_t backingBytes { 0ULL };
    /// @brief Logical file byte length.
    uint64_t fileSizeBytes { 0ULL };
    /// @brief True when a capability was transferred into slot 3.
    bool hasCap { false };
};

/// @brief Check descriptor open access mode against requested `mmap` protection. @satisfies POSIX-2024-FD-001-08
static bool checkMmapFileAccess(int fd, int prot, int flags) noexcept
{
    const int fl      = fcntl(fd, F_GETFL);
    const int accmode = fl >= 0 ? (fl & O_ACCMODE) : O_RDWR;
    if ((prot & PROT_WRITE) != 0 && (flags & MAP_SHARED) != 0 && accmode == O_RDONLY) {
        errno = EACCES;
        return false;
    }
    if ((prot & PROT_READ) != 0 && accmode == O_WRONLY) {
        errno = EACCES;
        return false;
    }
    return true;
}

/// @brief Validate file descriptor type and access permissions for a file-backed `mmap`. @satisfies
/// POSIX-2024-FD-001-18
static bool validateMmapFileFd(MmapRequest& req) noexcept
{
    struct stat st {};
    if (fstat(req.fd, &st) != 0)
        return false;
    if (!S_ISREG(st.st_mode) && !S_TYPEISSHM(&st)) {
        struct stat zst {};
        if (S_ISCHR(st.st_mode) && stat("/dev/zero", &zst) == 0 && st.st_rdev == zst.st_rdev) {
            req.isAnon = true;
            req.fd     = -1;
            req.offset = 0;
            return true;
        }
        if (S_ISCHR(st.st_mode) && (req.flags & MAP_SHARED) != 0)
            return checkMmapFileAccess(req.fd, req.prot, req.flags);
        errno = ENODEV;
        return false;
    }
    return checkMmapFileAccess(req.fd, req.prot, req.flags);
}

/// @brief Query `posix.elf` for shared capability backing of `req.fd`. @satisfies POSIX-2024-FD-001-18
static bool querySharedMapBacking(const MmapRequest& req, SharedBackingInfo& out) noexcept
{
    struct stat sharedSt {};
    const bool isShmFd = fstat(req.fd, &sharedSt) == 0 && S_TYPEISSHM(&sharedSt);
    victorios::ipc::IpcMessage rep {};
    if (isShmFd) {
        const int64_t infoRc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::ShmInfo, static_cast<uint64_t>(static_cast<int64_t>(req.fd)), 0ULL, 0ULL, rep);
        if (infoRc != 0LL || rep.regs[2] == 0ULL || rep.regs[1] == 0ULL)
            return false;
        out = { rep.regs[1], rep.regs[2], rep.regs[2], rep.transferCapSlot != victorios::ipc::kInvalidCapSlot };
        return true;
    }
    const int64_t frc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::FileMmap,
        static_cast<uint64_t>(static_cast<int64_t>(req.fd)), static_cast<uint64_t>(req.offset),
        static_cast<uint64_t>(req.length), rep);
    if (frc != 0LL || rep.regs[2] == 0ULL || rep.regs[1] == 0ULL)
        return false;
    (void)futimens(req.fd, nullptr);
    out = { rep.regs[1], rep.regs[2], rep.regs[3], rep.transferCapSlot != victorios::ipc::kInvalidCapSlot };
    return true;
}

/// @brief Revoke temporary shared-mapping receive capability slot when present. @satisfies POSIX-2024-FD-001-18
static void revokeSharedRecvCap(bool hasCap, uint64_t slot) noexcept
{
    if (!hasCap)
        return;
    (void)victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::CapRevoke), slot, 0ULL, 0ULL);
}

/// @brief Compute available byte span for a capability-backed shared mapping at `offset`. @satisfies
/// POSIX-2024-FD-001-18
static uint64_t computeSharedAvailBytes(const SharedBackingInfo& back, off_t offset, uint64_t& filePages) noexcept
{
    filePages                = (back.fileSizeBytes + 4095ULL) & ~4095ULL;
    const uint64_t offU      = static_cast<uint64_t>(offset);
    const uint64_t fileAvail = filePages > offU ? filePages - offU : 0ULL;
    const uint64_t backAvail = back.backingBytes > offU ? back.backingBytes - offU : 0ULL;
    return fileAvail < backAvail ? fileAvail : backAvail;
}

/// @brief Map a delegated `/dev/fb0` linear framebuffer aperture into Ring 3. @satisfies POSIX-2024-FD-001-18
static void* tryMapFramebufferCap(const MmapRequest& req, bool& handled) noexcept
{
    constexpr uint64_t kClientSharedMapRecvSlot = 3ULL;
    handled                                     = true;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::FbGetMapCap,
        static_cast<uint64_t>(static_cast<int64_t>(req.fd)), static_cast<uint64_t>(req.length),
        static_cast<uint64_t>(req.offset), rep);
    if (rc != 0LL || rep.transferCapSlot == victorios::ipc::kInvalidCapSlot) {
        errno = rc < 0LL ? victorios::libc::toErrno(rc) : ENODEV;
        return MAP_FAILED;
    }
    auto& transport         = victorios::libc::detail::syscallTransport();
    const uint64_t writable = (req.prot & PROT_WRITE) != 0 ? 1ULL : 0ULL;
    const int64_t mapRc     = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::MapFrame),
        kClientSharedMapRecvSlot, victorios::ipc::kDrvFramebufferAddr, writable);
    revokeSharedRecvCap(true, kClientSharedMapRecvSlot);
    if (mapRc != 0LL) {
        errno = victorios::libc::toErrno(mapRc);
        return MAP_FAILED;
    }
    const uint64_t alignedLen = (static_cast<uint64_t>(req.length) + 4095ULL) & ~4095ULL;
    trackMapping(victorios::ipc::kDrvFramebufferAddr, alignedLen);
    return __builtin_bit_cast(void*, static_cast<uintptr_t>(victorios::ipc::kDrvFramebufferAddr));
}

/// @brief Map a capability-backed `MAP_SHARED` file, framebuffer, or shared memory region. @satisfies
/// POSIX-2024-FD-001-18
static void* tryMapSharedCapability(const MmapRequest& req, bool& handled) noexcept
{
    handled = false;
    struct stat st {};
    if (fstat(req.fd, &st) == 0 && S_ISCHR(st.st_mode))
        return tryMapFramebufferCap(req, handled);
    victorios::libc::detail::IpcLockGuard lock;
    constexpr uint64_t kClientSharedMapRecvSlot = 3ULL;
    SharedBackingInfo back {};
    if (!querySharedMapBacking(req, back))
        return MAP_FAILED;
    handled = true;

    uint64_t filePages = 0ULL;
    if (computeSharedAvailBytes(back, req.offset, filePages) == 0ULL) {
        revokeSharedRecvCap(back.hasCap, kClientSharedMapRecvSlot);
        errno = EINVAL;
        return MAP_FAILED;
    }

    auto& transport = victorios::libc::detail::syscallTransport();
    const uint64_t protBits
        = ((req.prot & PROT_READ) != 0 ? 1ULL : 0ULL) | ((req.prot & PROT_WRITE) != 0 ? 2ULL : 0ULL);
    const uint64_t mapLen = (static_cast<uint64_t>(req.length) + 4095ULL) & ~4095ULL;
    const uint64_t fixedAddr
        = (req.flags & MAP_FIXED) != 0 && req.addr != nullptr ? __builtin_bit_cast(uint64_t, req.addr) : 0ULL;
    if (fixedAddr != 0ULL) {
        (void)transport.syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap), fixedAddr, mapLen, 0ULL);
    }
    const uint64_t pageOffset = static_cast<uint64_t>(req.offset) / 4096ULL;
    const int64_t shared      = transport.syscall4(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMapShared),
        fixedAddr, kClientSharedMapRecvSlot, mapLen, protBits | (pageOffset << 32U));
    revokeSharedRecvCap(back.hasCap, kClientSharedMapRecvSlot);
    if (shared < 0LL) {
        errno = victorios::libc::toErrno(shared);
        return MAP_FAILED;
    }
    if (mapLen > filePages) {
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmSetFileVma),
            static_cast<uint64_t>(shared), mapLen, back.fileSizeBytes);
    }
    trackSharedMap(static_cast<uint64_t>(shared), mapLen, req.fd, req.offset);
    trackMapping(static_cast<uint64_t>(shared), mapLen);
    return __builtin_bit_cast(void*, static_cast<uintptr_t>(shared));
}

/// @brief Translate POSIX `PROT_*` flags to kernel W^X protection bits. @satisfies POSIX-2024-FD-001-18
static uint64_t computeKernelProt(int prot) noexcept
{
    uint64_t k = 0ULL;
    if ((prot & PROT_READ) != 0)
        k |= 1ULL;
    if ((prot & PROT_WRITE) != 0)
        k |= 2ULL;
    if ((prot & PROT_EXEC) != 0)
        k |= 4ULL;
    if ((k & 2ULL) != 0ULL && (k & 4ULL) != 0ULL)
        k &= ~4ULL;
    return k;
}

/// @brief Clamp file-backed mapping length to pages covering the file size. @satisfies POSIX-2024-FD-001-18
static uint64_t computeFileMapLen(int fd, off_t offset, size_t length) noexcept
{
    uint64_t mapLen = static_cast<uint64_t>(length);
    struct stat mapSt {};
    if (fstat(fd, &mapSt) == 0 && mapSt.st_size > 0) {
        const uint64_t filePages     = (static_cast<uint64_t>(mapSt.st_size) + 4095ULL) & ~4095ULL;
        const uint64_t offU          = static_cast<uint64_t>(offset);
        const uint64_t fileMappedLen = filePages > offU ? filePages - offU : 0ULL;
        if (fileMappedLen < mapLen)
            mapLen = fileMappedLen;
    }
    return mapLen;
}

/// @brief Populate a newly mapped file-backed region by reading bytes from `req.fd`. @satisfies POSIX-2024-FD-001-18
static bool populateFileMapping(const MmapRequest& req, uint64_t mapped, uint64_t mapLen, uint64_t kernelProt) noexcept
{
    auto& transport      = victorios::libc::detail::syscallTransport();
    const off_t savedOff = lseek(req.fd, 0, SEEK_CUR);
    if (savedOff < 0 || lseek(req.fd, req.offset, SEEK_SET) < 0) {
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap), mapped,
            static_cast<uint64_t>(req.length), 0ULL);
        errno = EINVAL;
        return false;
    }
    auto* dst    = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(mapped));
    size_t total = 0U;
    while (total < mapLen) {
        const ssize_t got = read(req.fd, dst + total, mapLen - total);
        if (got <= 0)
            break;
        total += static_cast<size_t>(got);
    }
    (void)lseek(req.fd, savedOff, SEEK_SET);
    struct stat vmaSt {};
    (void)fstat(req.fd, &vmaSt);
    if (vmaSt.st_size > 0) {
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmSetFileVma), mapped,
            static_cast<uint64_t>(req.length), static_cast<uint64_t>(vmaSt.st_size));
    }
    if ((req.flags & MAP_SHARED) != 0)
        trackSharedMap(mapped, static_cast<uint64_t>(req.length), req.fd, req.offset);
    const int64_t protRc = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmProtect), mapped,
        static_cast<uint64_t>(req.length), kernelProt);
    if (protRc < 0LL) {
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap), mapped,
            static_cast<uint64_t>(req.length), 0ULL);
        errno = victorios::libc::toErrno(protRc);
        return false;
    }
    return true;
}
/// @brief Validate top-level `mmap` arguments and file descriptor backing. @satisfies POSIX-2024-FD-001-18
static bool validateMmapRequest(MmapRequest& req, uint64_t& hintAddr) noexcept
{
    constexpr uint64_t kPageSize = 4096ULL;
    if (req.length == 0U || (!req.isAnon && (static_cast<uint64_t>(req.offset) % kPageSize) != 0ULL)) {
        errno = EINVAL;
        return false;
    }
    if (!req.isAnon && req.fd < 0) {
        errno = EBADF;
        return false;
    }
    if (!req.isAnon && !validateMmapFileFd(req))
        return false;
    hintAddr = (req.flags & MAP_FIXED) != 0 ? __builtin_bit_cast(uint64_t, req.addr) : 0ULL;
    if ((req.flags & MAP_FIXED) != 0 && (hintAddr == 0ULL || (hintAddr % kPageSize) != 0ULL)) {
        errno = EINVAL;
        return false;
    }
    return true;
}
/// @brief Map anonymous, file-backed, or shared memory object pages into the caller address space. @satisfies
/// POSIX-2024-FD-001-19
extern "C" void* mmap(void* addr, size_t length, int prot, int flags, int fd, off_t offset)
{
    MmapRequest req { addr, length, prot, flags, fd, offset, (flags & MAP_ANONYMOUS) != 0 };
    uint64_t hintAddr = 0ULL;
    if (!validateMmapRequest(req, hintAddr))
        return MAP_FAILED;
    if (!req.isAnon && (flags & MAP_SHARED) != 0) {
        bool handled    = false;
        void* sharedPtr = tryMapSharedCapability(req, handled);
        if (handled)
            return sharedPtr;
    }

    const uint64_t kernelProt    = computeKernelProt(prot);
    const uint64_t effectiveProt = req.isAnon ? kernelProt : 3ULL;
    const uint64_t mapLen = req.isAnon ? static_cast<uint64_t>(length) : computeFileMapLen(req.fd, req.offset, length);
    const int64_t mapped  = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMap), hintAddr, mapLen, effectiveProt);
    if (mapped < 0LL) {
        errno = victorios::libc::toErrno(mapped);
        return MAP_FAILED;
    }
    if (!req.isAnon && !populateFileMapping(req, static_cast<uint64_t>(mapped), mapLen, kernelProt))
        return MAP_FAILED;
    trackMapping(static_cast<uint64_t>(mapped), (static_cast<uint64_t>(length) + 4095ULL) & ~4095ULL);
    return __builtin_bit_cast(void*, static_cast<uintptr_t>(mapped));
}

/// @brief Unmap `length` bytes starting at `addr`. @satisfies POSIX-2024-FD-001-19
extern "C" int munmap(void* addr, size_t length)
{
    const uint64_t addrVal = __builtin_bit_cast(uint64_t, addr);
    if (addr == nullptr || length == 0U || (addrVal % 4096ULL) != 0ULL) {
        errno = EINVAL;
        return -1;
    }
    untrackSharedMap(addrVal);
    untrackMapping(addrVal);
    if (addrVal >= victorios::mm::kUserIpcBufferBase && addrVal < victorios::mm::kUserVdsoPageAddr) {
        auto& transport        = victorios::libc::detail::syscallTransport();
        const uint64_t spanLen = (static_cast<uint64_t>(length) + 4095ULL) & ~4095ULL;
        for (uint64_t off = 0ULL; off < spanLen; off += 4096ULL) {
            (void)transport.syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::UnmapFrame), addrVal + off, 0ULL, 0ULL);
        }
        return 0;
    }
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap), addrVal, static_cast<uint64_t>(length), 0ULL);
    if (rc < 0LL) {
        if (rc == victorios::abi::kErrInvalidArg)
            return 0;
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Lock pages into memory (no swap exists, so only accounting is enforced). @satisfies POSIX-2024-FD-001-19
extern "C" int mlock(const void* addr, size_t len)
{
    if (addr == nullptr || len == 0U) {
        errno = EINVAL;
        return -1;
    }
    // Locking rounds the range down to page boundaries.
    const uint64_t raw  = __builtin_bit_cast(uint64_t, addr);
    const uint64_t base = raw & ~4095ULL;
    const uint64_t span = (raw - base) + len;
    MapRegistryLockGuard guard;
    const int limitErr = checkMemlockLimit(span);
    if (limitErr != 0) {
        errno = limitErr;
        return -1;
    }
    if (!isRangeMapped(base, span)) {
        errno = ENOMEM;
        return -1;
    }
    g_lockedBytes += span;
    markLocked(base);
    return 0;
}

/// @brief Unlock pages previously locked with `mlock`. @satisfies POSIX-2024-FD-001-19
extern "C" int munlock(const void* addr, size_t len)
{
    if (addr == nullptr || len == 0U) {
        errno = EINVAL;
        return -1;
    }
    const uint64_t raw  = __builtin_bit_cast(uint64_t, addr);
    const uint64_t base = raw & ~4095ULL;
    const uint64_t span = (raw - base) + len;
    MapRegistryLockGuard guard;
    if (!isRangeMapped(base, span)) {
        errno = ENOMEM;
        return -1;
    }
    if (g_lockedBytes >= span)
        g_lockedBytes -= span;
    else
        g_lockedBytes = 0ULL;
    for (size_t i = 0U; i < g_mapRegistryCount; ++i) {
        if (g_mapRegistry[i].used && base >= g_mapRegistry[i].addr
            && base < g_mapRegistry[i].addr + g_mapRegistry[i].length)
            g_mapRegistry[i].locked = false;
    }
    return 0;
}

/// @brief Lock all current and future mappings (no swap exists, so only accounting is enforced). @satisfies
/// POSIX-2024-FD-001-19
extern "C" int mlockall(int flags)
{
    if (flags == 0 || (flags & ~(MCL_CURRENT | MCL_FUTURE | MCL_ONFAULT)) != 0) {
        errno = EINVAL;
        return -1;
    }
    if ((flags & MCL_CURRENT) != 0U) {
        MapRegistryLockGuard guard;
        uint64_t mapped = 0ULL;
        for (size_t i = 0U; i < g_mapRegistryCount; ++i) {
            if (g_mapRegistry[i].used)
                mapped += g_mapRegistry[i].length;
        }
        // The stack and executable are always mapped, so at least one page counts.
        if (mapped < 4096ULL)
            mapped = 4096ULL;
        const int limitErr = checkMemlockLimit(mapped);
        if (limitErr != 0) {
            errno = limitErr;
            return -1;
        }
        g_lockedBytes += mapped;
        for (size_t i = 0U; i < g_mapRegistryCount; ++i) {
            if (g_mapRegistry[i].used)
                g_mapRegistry[i].locked = true;
        }
    }
    if ((flags & MCL_FUTURE) != 0U) {
        (void)victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::SetMlockFuture), 1ULL, 0ULL, 0ULL);
    }
    return 0;
}

/// @brief Unlock all locked mappings. @satisfies POSIX-2024-FD-001-19
extern "C" int munlockall(void)
{
    {
        MapRegistryLockGuard guard;
        g_lockedBytes = 0ULL;
        for (size_t i = 0U; i < g_mapRegistryCount; ++i)
            g_mapRegistry[i].locked = false;
    }
    (void)victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SetMlockFuture), 0ULL, 0ULL, 0ULL);
    return 0;
}

/// @brief Update protection bits on mapped pages starting at `addr`. @satisfies POSIX-2024-FD-001-19
extern "C" int mprotect(void* addr, size_t length, int prot)
{
    if (addr == nullptr || length == 0U) {
        errno = EINVAL;
        return -1;
    }
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmProtect), __builtin_bit_cast(uint64_t, addr),
        static_cast<uint64_t>(length), static_cast<uint64_t>(prot));
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Synchronise a shared mapping region with its backing object. @satisfies POSIX-2024-FD-001-19
extern "C" int msync(void* addr, size_t length, int flags)
{
    if (addr == nullptr || length == 0U) {
        errno = EINVAL;
        return -1;
    }
    const uint64_t addrVal = __builtin_bit_cast(uint64_t, addr);
    if (isRangeLocked(addrVal, length)) {
        errno = EBUSY;
        return -1;
    }
    SharedMapRegion region {};
    if (!findSharedMap(addrVal, region)) {
        // Private or anonymous mappings have no shared backing to flush.
        return 0;
    }
    if ((flags & MS_SYNC) != 0) {
        const uint64_t base = addrVal - region.addr;
        const ssize_t wrote = pwrite(region.fd, addr, length, region.offset + static_cast<off_t>(base));
        if (wrote < 0)
            return -1;
    }
    return 0;
}
