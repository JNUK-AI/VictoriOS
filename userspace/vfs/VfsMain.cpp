#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/abi/Vdso.hpp"
#include "victorios/fs/Ext2Fs.hpp"
#include "victorios/fs/VfsCore.hpp"
#include "victorios/hal/CmosRtc.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/sys/ServerLock.hpp"
#include <stddef.h>
#include <stdint.h>

/// @brief Maximum dynamic backing buffer size allocated per large writable VFS file (64 MB).
inline constexpr size_t kMaxDynamicVfsFileBytes = 64U * 1024U * 1024U;

/// @brief Tracked dynamic writable file buffer slot mapped in `vfs.elf`.
struct DynBufferSlot {
    /// @brief Mapped virtual base pointer returned by `sysVmMap`.
    uint8_t* ptr { nullptr };
    /// @brief Mapped byte capacity of `ptr`.
    size_t cap { 0U };
};

/// @brief Maximum byte count per `SharedIpcBuffer` sector call to `blk.elf`.
inline constexpr uint32_t kIpcBlkMaxSectors = static_cast<uint32_t>(victorios::ipc::kIpcDataMax / 512U);

/// @brief Byte size of one hardware disk sector.
inline constexpr size_t kIpcBlkSectorBytes = 512U;

/// @brief Base VFS handle index distinguishing open `ext2` inodes from `VfsCore` nodes.
inline constexpr int32_t kExt2HandleBase = 0x10000;

/// @brief Maximum concurrent open `ext2` file or directory handles in `vfs.elf`.
inline constexpr size_t kMaxExt2Handles = 64U;

/// @brief `BlockDevice` adapter forwarding 512-byte sector I/O over `blk.elf` `IPC` (`slot 5`).
class IpcBlockDevice {
public:
    /// @brief Construct an uninitialised `IpcBlockDevice` handle.
    constexpr IpcBlockDevice() noexcept = default;
    /// @brief Query `blk.elf` via `BlkOp::Info` and bind `buf` for sector transfers.
    /// @param buf Mapped `kVfsBlkBufAddr` transfer buffer shared with `blk.elf`.
    /// @return True when an initialised disk responded.
    bool initialize(victorios::ipc::SharedIpcBuffer* const buf) noexcept;
    /// @brief Read `count` 512-byte sectors starting at `lba` into `dst`.
    /// @param lba Zero-based starting logical sector index.
    /// @param count Sector count to read.
    /// @param dst Destination byte span.
    /// @return True when all chunked calls succeeded.
    bool readSectors(uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst) const noexcept;
    /// @brief Write `count` 512-byte sectors from `src` starting at `lba`.
    /// @param lba Zero-based starting logical sector index.
    /// @param count Sector count to write.
    /// @param src Source byte span.
    /// @return True when all chunked calls succeeded.
    bool writeSectors(uint64_t lba, uint32_t count, victorios::types::Span<const uint8_t> src) noexcept;
    /// @brief Flush volatile disk caches on `blk.elf`.
    /// @return True when `BlkOp::Flush` succeeded.
    bool flush() const noexcept;
    /// @brief Return total block capacity in 512-byte sectors.
    /// @return Sector count, or zero when uninitialised.
    uint64_t sectorCount() const noexcept;
    /// @brief Return whether `blk.elf` reported a live disk.
    /// @return True after successful `initialize()`.
    bool isInitialized() const noexcept;

private:
    /// @brief Shared `kVfsBlkBufAddr` transfer page pointer.
    victorios::ipc::SharedIpcBuffer* m_buf { nullptr };
    /// @brief Total 512-byte sectors exposed by `blk.elf`.
    uint64_t m_sectorCount { 0ULL };
    /// @brief Initialisation state flag.
    bool m_initialized { false };
};
static_assert(victorios::fs::BlockDevice<IpcBlockDevice>);

/// @brief Call `blk.elf` (`slot 5`), retrying up to three times when failover returns `kErrPipe`.
/// @satisfies VICTORIOS-SRV-VFS-001-21
static int64_t callBlkIpcRetry(const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    int64_t rc = victorios::abi::kErrPipe;
    for (uint8_t attempt = 0U; attempt < 3U; ++attempt) {
        rep = victorios::ipc::IpcMessage {};
        rc  = victorios::user::sysIpcCallFast(5U, &req, &rep);
        if (rc != victorios::abi::kErrPipe)
            return rc;
    }
    return rc;
}
/// @brief Query `blk.elf` via `BlkOp::Info` and bind `buf` for sector transfers.
bool IpcBlockDevice::initialize(victorios::ipc::SharedIpcBuffer* const buf) noexcept
{
    m_buf         = buf;
    m_sectorCount = 0ULL;
    m_initialized = false;
    if (m_buf == nullptr)
        return false;
    victorios::ipc::IpcMessage req {}, rep {};
    req.label = static_cast<uint64_t>(victorios::ipc::BlkOp::Info);
    if ((callBlkIpcRetry(req, rep) != 0LL) || (static_cast<int64_t>(rep.regs[0]) != 0LL) || (rep.regs[1] == 0ULL))
        return false;
    m_sectorCount = rep.regs[1];
    m_initialized = true;
    return true;
}
/// @brief Read `count` 512-byte sectors starting at `lba` into `dst`.
bool IpcBlockDevice::readSectors(uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst) const noexcept
{
    if (!m_initialized || (m_buf == nullptr))
        return false;
    if (count == 0U)
        return true;
    if (dst.size() < static_cast<size_t>(count) * kIpcBlkSectorBytes)
        return false;
    for (uint32_t done = 0U; done < count;) {
        const uint32_t chunk = (count - done) < kIpcBlkMaxSectors ? (count - done) : kIpcBlkMaxSectors;
        victorios::ipc::IpcMessage req {}, rep {};
        req.label   = static_cast<uint64_t>(victorios::ipc::BlkOp::ReadSectors);
        req.regs[0] = lba + done;
        req.regs[1] = static_cast<uint64_t>(chunk);
        if ((callBlkIpcRetry(req, rep) != 0LL) || (static_cast<int64_t>(rep.regs[0]) != static_cast<int64_t>(chunk)))
            return false;
        const size_t bytes = static_cast<size_t>(chunk) * kIpcBlkSectorBytes;
        __builtin_memcpy(dst.data() + (static_cast<size_t>(done) * kIpcBlkSectorBytes), m_buf->data, bytes);
        done += chunk;
    }
    return true;
}
/// @brief Write `count` 512-byte sectors from `src` starting at `lba`.
bool IpcBlockDevice::writeSectors(uint64_t lba, uint32_t count, victorios::types::Span<const uint8_t> src) noexcept
{
    if (!m_initialized || (m_buf == nullptr))
        return false;
    if (count == 0U)
        return true;
    if (src.size() < static_cast<size_t>(count) * kIpcBlkSectorBytes)
        return false;
    for (uint32_t done = 0U; done < count;) {
        const uint32_t chunk = (count - done) < kIpcBlkMaxSectors ? (count - done) : kIpcBlkMaxSectors;
        const size_t bytes   = static_cast<size_t>(chunk) * kIpcBlkSectorBytes;
        __builtin_memcpy(m_buf->data, src.data() + (static_cast<size_t>(done) * kIpcBlkSectorBytes), bytes);
        victorios::ipc::IpcMessage req {}, rep {};
        req.label   = static_cast<uint64_t>(victorios::ipc::BlkOp::WriteSectors);
        req.regs[0] = lba + done;
        req.regs[1] = static_cast<uint64_t>(chunk);
        if ((callBlkIpcRetry(req, rep) != 0LL) || (static_cast<int64_t>(rep.regs[0]) != static_cast<int64_t>(chunk)))
            return false;
        done += chunk;
    }
    return true;
}
/// @brief Return true when at least one external Ring-3 mount is active. @satisfies VICTORIOS-SRV-VFS-001-21
bool hasActiveExternalMounts() noexcept;
/// @brief Dispatch external mount registration, handle ops, and path ops. @satisfies VICTORIOS-SRV-VFS-001-21
bool dispatchExternalMountOp(victorios::ipc::VfsOp op, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep, victorios::ipc::SharedIpcBuffer* posixBuf) noexcept;
/// @brief Flush volatile disk caches on `blk.elf`.
bool IpcBlockDevice::flush() const noexcept
{
    if (!m_initialized)
        return false;
    victorios::ipc::IpcMessage req {}, rep {};
    req.label = static_cast<uint64_t>(victorios::ipc::BlkOp::Flush);
    return (callBlkIpcRetry(req, rep) == 0LL) && (static_cast<int64_t>(rep.regs[0]) == 0LL);
}
/// @brief Return total block capacity in 512-byte sectors.
uint64_t IpcBlockDevice::sectorCount() const noexcept
{
    return m_sectorCount;
}
/// @brief Return whether `blk.elf` reported a live disk.
bool IpcBlockDevice::isInitialized() const noexcept
{
    return m_initialized;
}

/// @brief Open file or directory descriptor tracking one `ext2` inode inside `vfs.elf`.
struct Ext2OpenHandle {
    /// @brief Active allocation flag.
    bool used { false };
    /// @brief Backing one-based `ext2` inode number.
    uint32_t inode { 0U };
    /// @brief Open handle reference count across `dup` and `fork`.
    uint32_t refCount { 0U };
    /// @brief Canonical mount-prefixed POSIX path (`/mnt/...`).
    char path[victorios::fs::kMaxVfsPathLen] {};
};

/// @brief Encapsulated process-wide state for the Virtual File System (VFS) server.
struct VfsServerState {
    /// @brief Fallback static ramdisk buffer for compact boot images up to 4 kB.
    uint8_t ramdiskFallback[4096] {};
    /// @brief VFS state tree and pipe pool residing in static storage.
    victorios::fs::VfsCore vfs {};
    /// @brief Block device adapter communicating with `blk.elf`.
    IpcBlockDevice blkDev {};
    /// @brief Bounded write-back sector cache layered in front of `blkDev`.
    victorios::fs::CachedBlockDevice<IpcBlockDevice, 256U> cachedBlkDev {};
    /// @brief Mounted `ext2` filesystem instance at `/mnt`.
    victorios::fs::Ext2Fs<victorios::fs::CachedBlockDevice<IpcBlockDevice, 256U>> ext2 {};
    /// @brief True when `ext2` mounted cleanly on `/mnt`.
    bool ext2Mounted { false };
    /// @brief Pool of open `ext2` file and directory handles indexed by `nodeIdx - kExt2HandleBase`.
    Ext2OpenHandle ext2Handles[kMaxExt2Handles] {};
    /// @brief Per-node dynamic buffer registry enabling cleanup when unlinked files close.
    DynBufferSlot dynBuffers[victorios::fs::kMaxVfsNodes] {};
    /// @brief Reader-writer lock (`S2_Vfs`) synchronising multi-worker `vfs.elf`.
    victorios::sys::UserRwLock<victorios::user::ServerFutexPolicy> vfsLock {};
    /// @brief Per-worker mapped `posix -> vfs` `SharedIpcBuffer` pointers indexed by worker badge.
    victorios::ipc::SharedIpcBuffer* workerPosixBufs[victorios::ipc::kMaxServerWorkers] {};
    /// @brief Mapped `vfs -> drv` `SharedIpcBuffer` shared under exclusive write lock.
    victorios::ipc::SharedIpcBuffer* drvBuf { nullptr };
};

/// @brief Return the process-wide VFS server state singleton.
/// @return Reference to the static VfsServerState instance. @satisfies VICTORIOS-SRV-VFS-001-21
static VfsServerState& vfsState() noexcept
{
    static VfsServerState state {};
    return state;
}

/// @brief Global normalised path helper matching `/mnt` and `/mnt/*` mount paths.
/// @param fullPath Normalised canonical path starting with `/`.
/// @param relOut Output slice relative to the `ext2` mount root (`/` or `/...`).
/// @return True when `fullPath` targets the `/mnt` mount point. @satisfies VICTORIOS-SRV-VFS-001-26
bool matchExt2Mount(victorios::types::StringView fullPath, victorios::types::StringView& relOut) noexcept
{
    if ((fullPath.size() == 4U) && (fullPath[0] == '/') && (fullPath[1] == 'm') && (fullPath[2] == 'n')
        && (fullPath[3] == 't')) {
        relOut = victorios::types::StringView("/", 1U);
        return true;
    }
    if ((fullPath.size() >= 5U) && (fullPath[0] == '/') && (fullPath[1] == 'm') && (fullPath[2] == 'n')
        && (fullPath[3] == 't') && (fullPath[4] == '/')) {
        relOut = victorios::types::StringView(fullPath.data() + 4U, fullPath.size() - 4U);
        return true;
    }
    return false;
}

/// @brief Look up an active `Ext2OpenHandle` for `nodeIdx`.
/// @param nodeIdx Handle identifier expected to be `>= kExt2HandleBase`.
/// @return Pointer to active handle, or `nullptr` when invalid. @satisfies VICTORIOS-SRV-VFS-001-01
Ext2OpenHandle* getExt2Handle(int32_t nodeIdx) noexcept
{
    if (nodeIdx < kExt2HandleBase)
        return nullptr;
    const size_t idx      = static_cast<size_t>(nodeIdx - kExt2HandleBase);
    VfsServerState& state = vfsState();
    if ((idx >= kMaxExt2Handles) || !state.ext2Handles[idx].used)
        return nullptr;
    return &state.ext2Handles[idx];
}

/// @brief Allocate an open `ext2` handle slot storing `inode` and `fullPath`.
/// @param inode One-based `ext2` inode number.
/// @param fullPath Canonical `/mnt...` POSIX path.
/// @return Handle index `>= kExt2HandleBase`, or negative errno when full. @satisfies VICTORIOS-SRV-VFS-001-01
int32_t allocExt2Handle(uint32_t inode, victorios::types::StringView fullPath) noexcept
{
    VfsServerState& state = vfsState();
    for (size_t i = 0U; i < kMaxExt2Handles; ++i) {
        if (!state.ext2Handles[i].used) {
            state.ext2Handles[i].used     = true;
            state.ext2Handles[i].inode    = inode;
            state.ext2Handles[i].refCount = 1U;
            const size_t len              = fullPath.size() < (victorios::fs::kMaxVfsPathLen - 1U)
                ? fullPath.size()
                : (victorios::fs::kMaxVfsPathLen - 1U);
            for (size_t k = 0U; k < len; ++k)
                state.ext2Handles[i].path[k] = fullPath[k];
            state.ext2Handles[i].path[len] = '\0';
            return kExt2HandleBase + static_cast<int32_t>(i);
        }
    }
    return static_cast<int32_t>(victorios::abi::kErrMFile);
}

/// @brief Read a secondary path string from `SharedIpcBuffer::data` bounded by `len`.
/// @param buf Source shared transfer buffer.
/// @param len Byte length passed by caller in message register.
/// @return Bounded StringView slice inside `buf.data`. @satisfies VICTORIOS-SRV-VFS-001-01
victorios::types::StringView readDataPathFromBuffer(const victorios::ipc::SharedIpcBuffer& buf, size_t len) noexcept
{
    const size_t limit = len < (victorios::ipc::kIpcPathMax - 1U) ? len : (victorios::ipc::kIpcPathMax - 1U);
    size_t actual      = 0U;
    while ((actual < limit) && (buf.data[actual] != '\0'))
        ++actual;
    return victorios::types::StringView(static_cast<const char*>(static_cast<const void*>(buf.data)), actual);
}

/// @brief Pack VfsStat `kind`, `deviceKind`, and `mode` into one 64-bit Inter-Process Communication (IPC) reply word.
/// @param st Source VfsStat descriptor.
/// @return Packed 64-bit metadata word (`kind | (deviceKind << 8) | (mode << 16)`). @satisfies VICTORIOS-SRV-VFS-001-01
uint64_t packStatMeta(const victorios::fs::VfsStat& st) noexcept
{
    return static_cast<uint64_t>(st.kind) | (static_cast<uint64_t>(st.deviceKind) << 8U)
        | (static_cast<uint64_t>(st.mode) << 16U);
}

/// @brief Return current POSIX epoch seconds from the kernel `WallClock` syscall.
/// @return Seconds since the epoch, or zero when the clock is unavailable. @satisfies VICTORIOS-SRV-VFS-001-01
int64_t vfsNowSec() noexcept
{
    int64_t sec  = 0LL;
    int64_t nsec = 0LL;
    if ((victorios::user::sysGetWallClock(sec, nsec) == 0LL) && (sec >= 0LL))
        return sec;
    return 0LL;
}

/// @brief Serialise extended ownership and timestamp metadata from `st` into `buf.data`.
/// @param buf Target `SharedIpcBuffer` transfer page.
/// @param st Source `VfsStat` metadata descriptor. @satisfies VICTORIOS-SRV-VFS-001-01
void writeStatExtMeta(victorios::ipc::SharedIpcBuffer& buf, const victorios::fs::VfsStat& st) noexcept
{
    victorios::ipc::StatExtMeta meta {
        .uid      = st.uid,
        .gid      = st.gid,
        .dev      = st.dev,
        .nlink    = st.nlink,
        .atimeSec = st.atimeSec,
        .mtimeSec = st.mtimeSec,
        .ctimeSec = st.ctimeSec,
    };
    __builtin_memcpy(buf.data, &meta, sizeof(meta));
}

/// @brief Release any dynamic file buffer whose VFS node transitioned to `Unused`. @satisfies VICTORIOS-SRV-VFS-001-26
void reclaimClosedDynBuffers() noexcept
{
    VfsServerState& state = vfsState();
    for (size_t i = 0U; i < victorios::fs::kMaxVfsNodes; ++i) {
        if (state.dynBuffers[i].ptr == nullptr)
            continue;
        const int32_t owner = state.vfs.dataOwnerOf(static_cast<int32_t>(i));
        if (state.vfs.isNodeUnused(owner)) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
            (void)victorios::user::sysVmUnmap(
                __builtin_bit_cast(uint64_t, state.dynBuffers[i].ptr), state.dynBuffers[i].cap);
            state.dynBuffers[i].ptr = nullptr;
            state.dynBuffers[i].cap = 0U;
        }
    }
}

/// @brief Copy count bytes from src byte array into dst byte array.
/// @param dst Destination byte buffer.
/// @param src Source byte buffer.
/// @param count Number of bytes to copy. @satisfies VICTORIOS-SRV-VFS-001-26
void copyBytes(uint8_t* dst, const uint8_t* src, size_t count) noexcept
{
    if (count > 0U)
        __builtin_memcpy(dst, src, count);
}

/// @brief Load and mount the ramdisk image from the driver server endpoint.
/// @param drvBuf Shared VFS-to-driver transfer buffer mapped at kVfsDrvBufAddr.
/// @return True when ramdisk blocks mounted cleanly inside the VFS core. @satisfies VICTORIOS-SRV-VFS-001-21
static bool fetchAndMountRamdisk(const victorios::ipc::SharedIpcBuffer* drvBuf) noexcept
{
    VfsServerState& state = vfsState();
    victorios::ipc::IpcMessage req {}, rep {};
    req.label = static_cast<uint64_t>(victorios::ipc::DriverOp::RamdiskSize);
    if ((victorios::user::sysIpcCallFast(2U, &req, &rep) != 0LL) || (rep.regs[0] == 0ULL))
        return false;
    const size_t total = static_cast<size_t>(rep.regs[0]);
    uint8_t* target    = state.ramdiskFallback;
    if (total > sizeof(state.ramdiskFallback)) {
        const int64_t mapped = victorios::user::sysVmMap(0ULL, total, 3ULL);
        if (mapped <= 0LL)
            return false;
        target = __builtin_bit_cast(uint8_t*, static_cast<uint64_t>(mapped));
    }

    size_t offset = 0U;
    while (offset < total) {
        const size_t chunk
            = (total - offset) < victorios::ipc::kIpcPayloadMax ? (total - offset) : victorios::ipc::kIpcPayloadMax;
        req         = victorios::ipc::IpcMessage {};
        rep         = victorios::ipc::IpcMessage {};
        req.label   = static_cast<uint64_t>(victorios::ipc::DriverOp::RamdiskRead);
        req.regs[0] = static_cast<uint64_t>(offset);
        req.regs[1] = static_cast<uint64_t>(chunk);
        if ((victorios::user::sysIpcCallFast(2U, &req, &rep) != 0LL) || (rep.regs[0] == 0ULL))
            return false;
        const size_t got = static_cast<size_t>(rep.regs[0]);
        copyBytes(target + offset, drvBuf->data, got);
        offset += got;
    }

    return state.vfs.mountTarArchive(victorios::types::Span<const uint8_t>(target, total)) > 0U;
}

/// @brief Per-request context passed into modular `vfs.elf` opcode handlers.
struct VfsReqCtx {
    /// @brief Process-wide VFS server state.
    VfsServerState& state;
    /// @brief Shared IPC transfer buffer for the calling POSIX worker.
    victorios::ipc::SharedIpcBuffer* posixBuf;
    /// @brief Incoming IPC request message.
    const victorios::ipc::IpcMessage& req;
    /// @brief Outgoing IPC reply message populated by the handler.
    victorios::ipc::IpcMessage& rep;
    /// @brief Authenticated credentials read from `posixBuf`.
    victorios::sys::ProcessCredentials creds;
};

/// @brief Compute the next dynamic VFS buffer capacity covering `end`, clamped to `kMaxDynamicVfsFileBytes`.
/// @param currentCap Existing mapped buffer capacity in bytes.
/// @param end Desired minimum byte capacity.
/// @return Page-aligned target capacity. @satisfies VICTORIOS-SRV-VFS-001-21
static uint64_t computeDynBufferSize(uint64_t currentCap, uint64_t end) noexcept
{
    uint64_t want = (end + 4095ULL) & ~4095ULL;
    if (currentCap > want)
        want = currentCap;
    if (const uint64_t doubled = currentCap * 2ULL; doubled > want)
        want = doubled;
    return want > kMaxDynamicVfsFileBytes ? kMaxDynamicVfsFileBytes : want;
}

/// @brief Attaches a dynamic backing buffer of at least `end` bytes to `idx`.
/// @param state Process-wide VFS server state holding dynamic buffer slots.
/// @param idx In-memory VFS node index.
/// @param end Desired minimum byte capacity. @satisfies VICTORIOS-SRV-VFS-001-24
void ensureDynBuffer(VfsServerState& state, int32_t idx, uint64_t end) noexcept
{
    if ((idx < 0) || (static_cast<size_t>(idx) >= victorios::fs::kMaxVfsNodes)
        || (end <= victorios::fs::kMaxInlineFileBytes) || (end > kMaxDynamicVfsFileBytes)) {
        return;
    }
    DynBufferSlot& slot = state.dynBuffers[static_cast<size_t>(idx)];
    if ((slot.ptr != nullptr) && (slot.cap >= end))
        return;
    const uint64_t want  = computeDynBufferSize(slot.cap, end);
    const int64_t mapped = victorios::user::sysVmMap(0ULL, want, 3ULL);
    if (mapped <= 0LL)
        return;
    uint8_t* const dynPtr    = __builtin_bit_cast(uint8_t*, static_cast<uint64_t>(mapped));
    const bool attached      = state.vfs.attachDynamicBuffer(idx, dynPtr, want);
    const uint64_t unmapAddr = attached ? __builtin_bit_cast(uint64_t, slot.ptr) : static_cast<uint64_t>(mapped);
    const uint64_t unmapSize = attached ? slot.cap : want;
    if (attached)
        slot = DynBufferSlot { dynPtr, static_cast<size_t>(want) };
    if (unmapAddr != 0ULL) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysVmUnmap(unmapAddr, unmapSize);
    }
}

/// @brief Populate a `VfsStat` reply payload for `Stat`, `Lstat`, or `Fstat`.
/// @param ctx Active VFS request context.
/// @param st Output stat record.
/// @param rc Return code from the underlying filesystem query. @satisfies VICTORIOS-SRV-VFS-001-18
void fillStatReply(VfsReqCtx& ctx, const victorios::fs::VfsStat& st, int64_t rc) noexcept
{
    if (rc == 0LL)
        writeStatExtMeta(*ctx.posixBuf, st);
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
    ctx.rep.regs[1] = packStatMeta(st);
    ctx.rep.regs[2] = st.sizeBytes;
    ctx.rep.regs[3] = static_cast<uint64_t>(st.inode);
}

/// @brief Clamp an IPC payload byte count to `kIpcPayloadMax`.
/// @param raw Caller-requested transfer byte count.
/// @return Clamped byte count. @satisfies VICTORIOS-SRV-VFS-001-18
size_t clampPayloadBytes(uint64_t raw) noexcept
{
    return raw < victorios::ipc::kIpcPayloadMax ? static_cast<size_t>(raw) : victorios::ipc::kIpcPayloadMax;
}

/// @brief Handle path-based read-only in-memory `Stat`, `Lstat`, and `Readlink` under a shared read lock.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @return True when handled without escalating to the write lock. @satisfies VICTORIOS-SRV-VFS-001-18
static bool tryReadPathFastPath(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    if (hasActiveExternalMounts())
        return false;
    const victorios::types::StringView path
        = victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[0]));
    victorios::types::StringView extRel;
    if (ctx.state.ext2Mounted && matchExt2Mount(path, extRel))
        return false;
    if (op == victorios::ipc::VfsOp::Readlink) {
        ctx.rep.regs[0] = static_cast<uint64_t>(ctx.state.vfs.readlink(path,
            static_cast<char*>(static_cast<void*>(ctx.posixBuf->data)), clampPayloadBytes(ctx.req.regs[1]), ctx.creds));
        return true;
    }
    victorios::fs::VfsStat st {};
    const int64_t rc = (op == victorios::ipc::VfsOp::Stat) ? ctx.state.vfs.stat(path, st, ctx.creds)
                                                           : ctx.state.vfs.lstat(path, st, ctx.creds);
    fillStatReply(ctx, st, rc);
    return true;
}

/// @brief Handle node-based read-only in-memory `Fstat`, `ReadDir`, and `Read` under a shared read lock.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @return True when handled without escalating to the write lock. @satisfies VICTORIOS-SRV-VFS-001-18
static bool tryReadNodeFastPath(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    if (hasActiveExternalMounts())
        return false;
    const int32_t nodeIdx = static_cast<int32_t>(ctx.req.regs[0]);
    if (getExt2Handle(nodeIdx) != nullptr)
        return false;
    if (op == victorios::ipc::VfsOp::Fstat) {
        victorios::fs::VfsStat st {};
        fillStatReply(ctx, st, ctx.state.vfs.statNode(nodeIdx, st));
        return true;
    }
    if (op == victorios::ipc::VfsOp::ReadDir) {
        victorios::fs::VfsStat st {};
        ctx.rep.regs[0] = static_cast<uint64_t>(ctx.state.vfs.readDirEntry(
            nodeIdx, static_cast<size_t>(ctx.req.regs[1]), ctx.posixBuf->path, victorios::ipc::kIpcPathMax, st));
        ctx.rep.regs[1] = static_cast<uint64_t>(st.kind);
        ctx.rep.regs[2] = static_cast<uint64_t>(st.inode);
        return true;
    }
    if (ctx.state.vfs.nodeDeviceKind(nodeIdx) == victorios::fs::DeviceKind::Rtc)
        return false;
    ctx.rep.regs[0] = static_cast<uint64_t>(ctx.state.vfs.read(nodeIdx, ctx.req.regs[1],
        victorios::types::Span<uint8_t>(ctx.posixBuf->data, clampPayloadBytes(ctx.req.regs[2]))));
    return true;
}

/// @brief Return true when `op` is eligible for the shared read-lock fast path.
/// @param op Incoming VFS opcode.
/// @return True for `Stat`, `Lstat`, `Fstat`, `ReadDir`, `Readlink`, and `Read`. @satisfies VICTORIOS-SRV-VFS-001-18
static bool isFastPathReadOp(victorios::ipc::VfsOp op) noexcept
{
    return (op == victorios::ipc::VfsOp::Stat) || (op == victorios::ipc::VfsOp::Lstat)
        || (op == victorios::ipc::VfsOp::Fstat) || (op == victorios::ipc::VfsOp::ReadDir)
        || (op == victorios::ipc::VfsOp::Readlink) || (op == victorios::ipc::VfsOp::Read);
}

/// @brief Handle read-only in-memory `VfsOp` requests under a shared read lock.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @return True when handled without escalating to the exclusive write lock. @satisfies VICTORIOS-SRV-VFS-001-19
static bool tryHandleVfsReadFastPath(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    if (!isFastPathReadOp(op))
        return false;
    victorios::sys::ScopedReadLock<victorios::user::ServerFutexPolicy> readGuard(ctx.state.vfsLock);
    const bool isPathOp = ((op == victorios::ipc::VfsOp::Stat) || (op == victorios::ipc::VfsOp::Lstat)
        || (op == victorios::ipc::VfsOp::Readlink));
    return isPathOp ? tryReadPathFastPath(ctx, op) : tryReadNodeFastPath(ctx, op);
}

/// @brief Update node timestamps to current wall-clock time. @satisfies VICTORIOS-SRV-VFS-001-19
void touchVfsNodeNow(VfsServerState& state, int32_t nodeIdx) noexcept;
/// @brief Handle `VfsOp::Open` for both `ext2` and in-memory VFS paths.
/// @param ctx Active VFS request context. @satisfies VICTORIOS-SRV-VFS-001-19
static void handleVfsOpen(VfsReqCtx& ctx) noexcept
{
    const victorios::types::StringView path
        = victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[0]));
    const uint32_t mode = ctx.req.regs[2] != 0ULL ? static_cast<uint32_t>(ctx.req.regs[2]) : 0x1A4U;
    victorios::types::StringView extRel;
    if (ctx.state.ext2Mounted && matchExt2Mount(path, extRel)) {
        uint32_t extInode = 0U;
        const int64_t orc
            = ctx.state.ext2.openPath(extRel, static_cast<uint32_t>(ctx.req.regs[1]), mode, extInode, ctx.creds);
        if (orc < 0LL) {
            ctx.rep.regs[0] = static_cast<uint64_t>(orc);
            ctx.rep.regs[1] = static_cast<uint64_t>(-1LL);
            return;
        }
        if (!ctx.state.ext2.retainInode(extInode)) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
            ctx.rep.regs[1] = static_cast<uint64_t>(-1LL);
            return;
        }
        const int32_t handle = allocExt2Handle(extInode, path);
        if (handle < 0) {
            ctx.state.ext2.releaseInode(extInode);
            ctx.rep.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(handle));
            ctx.rep.regs[1] = static_cast<uint64_t>(-1LL);
            return;
        }
        victorios::fs::VfsStat st {};
        (void)ctx.state.ext2.statInode(extInode, st);
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(handle));
        ctx.rep.regs[2] = packStatMeta(st);
        return;
    }
    int32_t nodeIdx  = -1;
    const int64_t rc = ctx.state.vfs.open(path, static_cast<uint32_t>(ctx.req.regs[1]), nodeIdx, mode, ctx.creds);
    ctx.rep.regs[0]  = static_cast<uint64_t>(rc);
    ctx.rep.regs[1]  = static_cast<uint64_t>(static_cast<int64_t>(nodeIdx));
    if (rc == 0LL) {
        touchVfsNodeNow(ctx.state, nodeIdx);
        victorios::fs::VfsStat st {};
        (void)ctx.state.vfs.statNode(nodeIdx, st);
        ctx.rep.regs[2] = packStatMeta(st);
    }
}

/// @brief Handle `VfsOp::Read`. @satisfies VICTORIOS-SRV-VFS-001-19
void handleVfsRead(VfsReqCtx& ctx) noexcept;
/// @brief Handle `VfsOp::Write`. @satisfies VICTORIOS-SRV-VFS-001-19
void handleVfsWrite(VfsReqCtx& ctx) noexcept;
/// @brief Handle open/close/stat/ref operations. @satisfies VICTORIOS-SRV-VFS-001-19
bool handleVfsNodeRefOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept;
/// @brief Handle stat operations. @satisfies VICTORIOS-SRV-VFS-001-19
bool handleVfsStatOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept;
/// @brief Handle `ReadDir`, `ReadLink`, and `Access` queries.
bool handleVfsQueryOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept;
/// @brief Handle `Mkdir`, `Mkfifo`, `Unlink`, `Rmdir`, `Symlink`, `Rename`, and `Link`. @satisfies
/// VICTORIOS-SRV-VFS-001-19
bool handleVfsNamespaceOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept;
/// @brief Handle `Chmod`, `Chown`, `Utimens`, and `Truncate` requests. @satisfies VICTORIOS-SRV-VFS-001-19
bool handleVfsMetadataOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept;
/// @brief Handle pipe lifecycle and I/O requests. @satisfies VICTORIOS-SRV-VFS-001-19
bool handleVfsPipeOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept;
/// @brief Forward framebuffer requests to `drv.elf`. @satisfies VICTORIOS-SRV-VFS-001-20
bool forwardFbOpToDriver(victorios::ipc::VfsOp op, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep, victorios::ipc::SharedIpcBuffer* posixBuf,
    victorios::ipc::SharedIpcBuffer* drvBuf) noexcept;
/// @brief Forward input requests to `drv.elf`. @satisfies VICTORIOS-SRV-VFS-001-20
bool forwardInputOpToDriver(victorios::ipc::VfsOp op, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep, victorios::ipc::SharedIpcBuffer* posixBuf,
    victorios::ipc::SharedIpcBuffer* drvBuf) noexcept;
/// @brief Handle `StatFs`, `Sync`, `Rtc`, `SetChroot`, and `Shutdown` requests. @satisfies VICTORIOS-SRV-VFS-001-20
void handleVfsSystemOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept;

/// @brief Dispatch one VFS IPC request under the exclusive write lock. @satisfies VICTORIOS-SRV-VFS-001-20
static void dispatchVfsWriteLocked(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    victorios::sys::ScopedWriteLock<victorios::user::ServerFutexPolicy> writeGuard(ctx.state.vfsLock);
    if (dispatchExternalMountOp(op, ctx.req, ctx.rep, ctx.posixBuf))
        return;
    if (op == victorios::ipc::VfsOp::Open) {
        handleVfsOpen(ctx);
        return;
    }
    if (op == victorios::ipc::VfsOp::Read) {
        handleVfsRead(ctx);
        return;
    }
    if (op == victorios::ipc::VfsOp::Write) {
        handleVfsWrite(ctx);
        return;
    }
    if (forwardFbOpToDriver(op, ctx.req, ctx.rep, ctx.posixBuf, ctx.state.drvBuf)
        || forwardInputOpToDriver(op, ctx.req, ctx.rep, ctx.posixBuf, ctx.state.drvBuf) || handleVfsNodeRefOps(ctx, op)
        || handleVfsQueryOps(ctx, op) || handleVfsNamespaceOps(ctx, op) || handleVfsMetadataOps(ctx, op)
        || handleVfsPipeOps(ctx, op)) {
        return;
    }
    handleVfsSystemOps(ctx, op);
}

/// @brief Execute the `vfs.elf` IPC request loop for one worker thread. @satisfies VICTORIOS-SRV-VFS-001-20
[[noreturn]] static void vfsWorkerLoop() noexcept
{
    VfsServerState& state = vfsState();
    bool hasPendingReply  = false;
    victorios::ipc::IpcMessage pendingRep {};
    for (;;) {
        victorios::ipc::IpcMessage req {};
        int64_t ipcRc = 0LL;
        if (hasPendingReply && (pendingRep.transferCapSlot != victorios::ipc::kInvalidCapSlot)) {
            if (victorios::user::sysIpcReply(&pendingRep) != 0LL)
                victorios::user::sysExit(3LL);
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
            (void)victorios::user::sysCapRevoke(pendingRep.transferCapSlot);
            ipcRc = victorios::user::sysIpcReceive(1U, &req);
        } else {
            ipcRc = hasPendingReply ? victorios::user::sysIpcReplyRecvFast(1U, &pendingRep, &req)
                                    : victorios::user::sysIpcReceive(1U, &req);
        }
        if (ipcRc != 0LL)
            victorios::user::sysExit(3LL);
        victorios::ipc::IpcMessage rep {};
        rep.label     = req.label;
        size_t bufIdx = 0U;
        if ((req.badge > victorios::ipc::kVfsWorkerBadgeBase)
            && (req.badge < victorios::ipc::kVfsWorkerBadgeBase + victorios::ipc::kMaxServerWorkers)) {
            bufIdx = static_cast<size_t>(req.badge - victorios::ipc::kVfsWorkerBadgeBase);
        }
        victorios::ipc::SharedIpcBuffer* const posixBuf = state.workerPosixBufs[bufIdx];
        const victorios::ipc::VfsOp op                  = static_cast<victorios::ipc::VfsOp>(req.label);
        VfsReqCtx ctx { state, posixBuf, req, rep, victorios::sys::readCallerCreds(*posixBuf) };
        if (!tryHandleVfsReadFastPath(ctx, op))
            dispatchVfsWriteLocked(ctx, op);
        pendingRep      = rep;
        hasPendingReply = true;
    }
}

/// @brief Entry trampoline for `vfs.elf` worker thread `1`. @satisfies VICTORIOS-SRV-VFS-001-20
[[noreturn]] static void vfsWorkerEntry1() noexcept
{
    vfsWorkerLoop();
}

/// @brief Entry trampoline for `vfs.elf` worker thread `2`. @satisfies VICTORIOS-SRV-VFS-001-20
[[noreturn]] static void vfsWorkerEntry2() noexcept
{
    vfsWorkerLoop();
}

/// @brief Entry trampoline for `vfs.elf` worker thread `3`. @satisfies VICTORIOS-SRV-VFS-001-20
[[noreturn]] static void vfsWorkerEntry3() noexcept
{
    vfsWorkerLoop();
}

/// @brief Map shared IPC buffers for POSIX workers and the driver server.
/// @param state Process-wide VFS server state receiving mapped buffer pointers. @satisfies VICTORIOS-SRV-VFS-001-20
static void mapVfsIpcBuffers(VfsServerState& state) noexcept
{
    if ((victorios::user::sysMapFrame(3U, victorios::ipc::kPosixVfsBufAddr, true) != 0LL)
        || (victorios::user::sysMapFrame(4U, victorios::ipc::kVfsDrvBufAddr, true) != 0LL)) {
        victorios::user::sysExit(1LL);
    }

    victorios::ipc::SharedIpcBuffer* const defaultPosixBuf
        = __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, victorios::ipc::kPosixVfsBufAddr);
    for (size_t w = 0U; w < victorios::ipc::kMaxServerWorkers; ++w)
        state.workerPosixBufs[w] = defaultPosixBuf;
    for (size_t w = 0U; w < victorios::ipc::kMaxServerWorkers - 1U; ++w) {
        const uint64_t addr = victorios::ipc::kPosixVfsWorkerBufBase
            + static_cast<uint64_t>(w) * sizeof(victorios::ipc::SharedIpcBuffer);
        if (victorios::user::sysMapFrame(static_cast<uint32_t>(7U + w), addr, true) == 0LL)
            state.workerPosixBufs[w + 1U] = __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, addr);
    }
    state.drvBuf = __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, victorios::ipc::kVfsDrvBufAddr);
}

/// @brief Mount the optional `ext2` filesystem at `/mnt` when `blk.elf` exposes a disk.
/// @param state Process-wide VFS server state holding block and `ext2` objects. @satisfies VICTORIOS-SRV-VFS-001-20
static void mountExt2Filesystem(VfsServerState& state) noexcept
{
    state.ext2Mounted = false;
    if (victorios::user::sysMapFrame(6U, victorios::ipc::kVfsBlkBufAddr, true) != 0LL)
        return;
    victorios::ipc::SharedIpcBuffer* const blkBuf
        = __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, victorios::ipc::kVfsBlkBufAddr);
    if (!state.blkDev.initialize(blkBuf))
        return;
    state.cachedBlkDev.attach(state.blkDev);
    if (state.ext2.mount(state.cachedBlkDev)) {
        state.ext2Mounted            = true;
        static const char kMountOk[] = "[VICTORIOS] VFS ext2 /mnt: OK\n";
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)victorios::user::sysWriteDebug(kMountOk, sizeof(kMountOk) - 1U);
    }
}
/// @brief Spawn pinned VFS worker threads for additional online CPUs.
/// @param state Process-wide VFS server state providing per-worker buffer slots. @satisfies VICTORIOS-SRV-VFS-001-21
static void spawnVfsWorkers(const VfsServerState& state) noexcept
{
    uint32_t onlineCpus = 1U;
    victorios::abi::VdsoSnapshot vdsoSnap {};
    const volatile victorios::abi::VdsoClockData* const vdso
        = __builtin_bit_cast(const volatile victorios::abi::VdsoClockData*, victorios::mm::kUserVdsoPageAddr);
    if (victorios::abi::readVdsoSnapshot(vdso, vdsoSnap) && (vdsoSnap.onlineCpus > 1U))
        onlineCpus = vdsoSnap.onlineCpus;
    const uint32_t maxWorkers  = static_cast<uint32_t>(victorios::ipc::kMaxServerWorkers);
    const uint32_t workerCount = onlineCpus > maxWorkers ? maxWorkers : onlineCpus;
    const uint64_t entries[victorios::ipc::kMaxServerWorkers - 1U] = {
        __builtin_bit_cast(uint64_t, &vfsWorkerEntry1),
        __builtin_bit_cast(uint64_t, &vfsWorkerEntry2),
        __builtin_bit_cast(uint64_t, &vfsWorkerEntry3),
    };
    constexpr uint64_t kVfsWorkerStackBytes = 65536ULL;
    for (uint32_t w = 1U; w < workerCount; ++w) {
        if (state.workerPosixBufs[w] != state.workerPosixBufs[0]) {
            const int64_t stackBase = victorios::user::sysVmMap(0ULL, kVfsWorkerStackBytes, 3ULL);
            if (stackBase > 0LL) {
                const uint64_t stackTop = static_cast<uint64_t>(stackBase) + kVfsWorkerStackBytes - 8ULL;
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
                (void)victorios::user::sysProcSpawnPinned(entries[w - 1U], stackTop, 0ULL, w);
            }
        }
    }
}

/// @brief Ring-3 entry point for the Virtual File System server (`vfs.elf`). @satisfies VICTORIOS-SRV-VFS-001-21
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void vfsServerEntry()
{
    victorios::user::initServerStackGuard();
    VfsServerState& state = vfsState();
    mapVfsIpcBuffers(state);
    state.vfs.initialize();
    if (!fetchAndMountRamdisk(state.drvBuf))
        victorios::user::sysExit(2LL);
    (void)state.vfs.mkdir(victorios::types::StringView("/mnt", 4U));
    mountExt2Filesystem(state);
    spawnVfsWorkers(state);
    vfsWorkerLoop();
}
