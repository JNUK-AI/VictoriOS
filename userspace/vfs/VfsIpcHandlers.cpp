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

/// @brief Tracked dynamic writable file buffer slot mapped in `vfs.elf`. @satisfies VICTORIOS-SRV-VFS-001-15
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
/// @brief Invoke `drv.elf` fast `IPC` with one `kErrPipe` failover retry.
int64_t callDriverIpcWithFailoverRetry(const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept;
/// @brief `BlockDevice` adapter forwarding 512-byte sector I/O over `blk.elf` `IPC` (`slot 5`). @satisfies
/// VICTORIOS-SRV-VFS-001-15
class IpcBlockDevice {
public:
    /// @brief Construct an uninitialised `IpcBlockDevice` handle.
    constexpr IpcBlockDevice() noexcept = default;
    /// @brief Query `blk.elf` and bind `buf` for sector transfers.
    /// @param buf Mapped transfer buffer shared with `blk.elf`.
    /// @return True when initialised cleanly.
    bool initialize(victorios::ipc::SharedIpcBuffer* const buf) noexcept;
    /// @brief Read sectors from `blk.elf`.
    /// @param lba Starting logical sector index.
    /// @param count Sector count.
    /// @param dst Destination span.
    /// @return True on success.
    bool readSectors(uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst) const noexcept;
    /// @brief Write sectors to `blk.elf`.
    /// @param lba Starting logical sector index.
    /// @param count Sector count.
    /// @param src Source span.
    /// @return True on success.
    bool writeSectors(uint64_t lba, uint32_t count, victorios::types::Span<const uint8_t> src) noexcept;
    /// @brief Flush volatile caches on `blk.elf`.
    /// @return True on success.
    bool flush() const noexcept;
    /// @brief Return total block capacity in 512-byte sectors.
    /// @return Sector count.
    uint64_t sectorCount() const noexcept;
    /// @brief Return whether `blk.elf` reported a live disk.
    /// @return True after successful initialisation.
    bool isInitialized() const noexcept;

private:
    /// @brief Shared transfer page pointer.
    victorios::ipc::SharedIpcBuffer* m_buf { nullptr };
    /// @brief Total 512-byte sectors exposed by `blk.elf`.
    uint64_t m_sectorCount { 0ULL };
    /// @brief Initialisation state flag.
    bool m_initialized { false };
};

/// @brief Open file or directory descriptor tracking one `ext2` inode inside `vfs.elf`. @satisfies
/// VICTORIOS-SRV-VFS-001-15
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

/// @brief Encapsulated process-wide state for the Virtual File System (VFS) server. @satisfies VICTORIOS-SRV-VFS-001-15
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

/// @brief Per-request context passed into modular `vfs.elf` opcode handlers. @satisfies VICTORIOS-SRV-VFS-001-15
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

/// @brief Match a canonical path against the `/mnt` `ext2` mount. @satisfies VICTORIOS-SRV-VFS-001-15
bool matchExt2Mount(victorios::types::StringView fullPath, victorios::types::StringView& relOut) noexcept;
/// @brief Look up an open `ext2` handle by virtual node index. @satisfies VICTORIOS-SRV-VFS-001-15
Ext2OpenHandle* getExt2Handle(int32_t nodeIdx) noexcept;
/// @brief Read a bounded path slice from a shared IPC buffer. @satisfies VICTORIOS-SRV-VFS-001-15
victorios::types::StringView readDataPathFromBuffer(const victorios::ipc::SharedIpcBuffer& buf, size_t len) noexcept;
/// @brief Read current wall-clock time in seconds. @satisfies VICTORIOS-SRV-VFS-001-15
int64_t vfsNowSec() noexcept;
/// @brief Copy raw bytes between buffers. @satisfies VICTORIOS-SRV-VFS-001-15
void copyBytes(uint8_t* dst, const uint8_t* src, size_t count) noexcept;
/// @brief Clamp payload length to `kIpcPayloadMax`. @satisfies VICTORIOS-VTY-004-04
size_t clampPayloadBytes(uint64_t raw) noexcept;
/// @brief Populate extended stat metadata and IPC reply registers. @satisfies VICTORIOS-VTY-004-04
void fillStatReply(VfsReqCtx& ctx, const victorios::fs::VfsStat& st, int64_t rc) noexcept;
/// @brief Reclaim mapped dynamic buffers for unlinked closed nodes. @satisfies VICTORIOS-VTY-004-04
void reclaimClosedDynBuffers() noexcept;
/// @brief Make sure dynamic buffer backing covers `[0, end)`. @satisfies VICTORIOS-VTY-004-02
void ensureDynBuffer(VfsServerState& state, int32_t idx, uint64_t end) noexcept;

/// @brief Update `atime` and `mtime` on an in-memory VFS node to the current wall-clock second.
/// @param state Process-wide VFS server state.
/// @param nodeIdx Target in-memory VFS node index. @satisfies VICTORIOS-VTY-004-02
void touchVfsNodeNow(VfsServerState& state, int32_t nodeIdx) noexcept
{
    const int64_t now = vfsNowSec();
    const victorios::fs::UtimensSpec nowSpec {
        .atimeSec = now, .updateAtime = true, .mtimeSec = now, .updateMtime = true, .ctimeSec = now
    };
    (void)state.vfs.futimens(nodeIdx, nowSpec);
}

/// @brief Handle `VfsOp::Read` for `ext2`, `/dev/rtc`, and in-memory VFS files.
/// @param ctx Active VFS request context. @satisfies VICTORIOS-VTY-004-02
void handleVfsRead(VfsReqCtx& ctx) noexcept
{
    const int32_t nodeIdx   = static_cast<int32_t>(ctx.req.regs[0]);
    const size_t maxBytes   = clampPayloadBytes(ctx.req.regs[2]);
    Ext2OpenHandle* const h = getExt2Handle(nodeIdx);
    if (h != nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(ctx.state.ext2.readInode(
            h->inode, ctx.req.regs[1], victorios::types::Span<uint8_t>(ctx.posixBuf->data, maxBytes)));
        return;
    }
    if (ctx.state.vfs.nodeDeviceKind(nodeIdx) == victorios::fs::DeviceKind::Rtc) {
        victorios::ipc::IpcMessage dReq {};
        victorios::ipc::IpcMessage dRep {};
        dReq.label = static_cast<uint64_t>(victorios::ipc::DriverOp::RtcRead);
        if ((callDriverIpcWithFailoverRetry(dReq, dRep) != 0LL) || (static_cast<int64_t>(dRep.regs[0]) != 0LL)) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
            return;
        }
        victorios::hal::RtcDateTime dt {};
        __builtin_memcpy(&dt, ctx.state.drvBuf->data, sizeof(dt));
        char iso[victorios::hal::kRtcIso8601Length + 1U] {};
        const size_t totalLen = victorios::hal::formatIso8601(dt, iso, sizeof(iso));
        const uint64_t offset = ctx.req.regs[1];
        if (offset >= totalLen) {
            ctx.rep.regs[0] = 0ULL;
            return;
        }
        const size_t avail  = totalLen - static_cast<size_t>(offset);
        const size_t toCopy = avail < maxBytes ? avail : maxBytes;
        __builtin_memcpy(ctx.posixBuf->data, iso + offset, toCopy);
        ctx.rep.regs[0] = static_cast<uint64_t>(toCopy);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(
        ctx.state.vfs.read(nodeIdx, ctx.req.regs[1], victorios::types::Span<uint8_t>(ctx.posixBuf->data, maxBytes)));
}

/// @brief Handle `VfsOp::Write` for `ext2`, console output, and dynamic in-memory files.
/// @param ctx Active VFS request context. @satisfies VICTORIOS-VTY-004-02
void handleVfsWrite(VfsReqCtx& ctx) noexcept
{
    const int32_t nodeIdx   = static_cast<int32_t>(ctx.req.regs[0]);
    const size_t len        = clampPayloadBytes(ctx.req.regs[2]);
    Ext2OpenHandle* const h = getExt2Handle(nodeIdx);
    if (h != nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(ctx.state.ext2.writeInode(
            h->inode, ctx.req.regs[1], victorios::types::Span<const uint8_t>(ctx.posixBuf->data, len), ctx.creds));
        return;
    }
    if (ctx.state.vfs.isConsoleNode(nodeIdx)) {
        copyBytes(ctx.state.drvBuf->data, ctx.posixBuf->data, len);
        victorios::ipc::IpcMessage dReq {};
        victorios::ipc::IpcMessage dRep {};
        dReq.label           = static_cast<uint64_t>(victorios::ipc::DriverOp::ConsoleWrite);
        dReq.regs[0]         = static_cast<uint64_t>(len);
        const int64_t callRc = callDriverIpcWithFailoverRetry(dReq, dRep);
        ctx.rep.regs[0]      = callRc == 0LL ? dRep.regs[0] : static_cast<uint64_t>(callRc);
        return;
    }
    ensureDynBuffer(ctx.state, nodeIdx, ctx.req.regs[1] + len);
    int64_t rc = ctx.state.vfs.write(
        nodeIdx, ctx.req.regs[1], victorios::types::Span<const uint8_t>(ctx.posixBuf->data, len), ctx.creds);
    if (rc == victorios::abi::kErrNoMem) {
        ensureDynBuffer(ctx.state, nodeIdx, ctx.req.regs[1] + len);
        rc = ctx.state.vfs.write(
            nodeIdx, ctx.req.regs[1], victorios::types::Span<const uint8_t>(ctx.posixBuf->data, len), ctx.creds);
    }
    if (rc > 0LL)
        touchVfsNodeNow(ctx.state, nodeIdx);
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Handle `VfsOp::Close`, `VfsOp::AddRef`, `VfsOp::GetPath`, `VfsOp::Fchmod`, and `VfsOp::Fchown`.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @return True when handled. @satisfies VICTORIOS-SRV-VFS-001-25
bool handleVfsNodeRefOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    const int32_t nodeIdx = static_cast<int32_t>(ctx.req.regs[0]);
    if (op == victorios::ipc::VfsOp::Close) {
        Ext2OpenHandle* const h = getExt2Handle(nodeIdx);
        if (h != nullptr) {
            if (h->refCount > 1U) {
                --h->refCount;
            } else {
                const uint32_t ino = h->inode;
                h->used            = false;
                h->inode           = 0U;
                h->refCount        = 0U;
                ctx.state.ext2.releaseInode(ino);
            }
            ctx.rep.regs[0] = 0ULL;
            return true;
        }
        ctx.rep.regs[0] = static_cast<uint64_t>(ctx.state.vfs.closeNode(nodeIdx));
        reclaimClosedDynBuffers();
        return true;
    }
    if (op == victorios::ipc::VfsOp::AddRef) {
        Ext2OpenHandle* const h = getExt2Handle(nodeIdx);
        if (h != nullptr) {
            ++h->refCount;
            ctx.rep.regs[0] = 0ULL;
            return true;
        }
        ctx.rep.regs[0] = static_cast<uint64_t>(ctx.state.vfs.addOpenRef(nodeIdx));
        return true;
    }
    if (op == victorios::ipc::VfsOp::GetPath) {
        Ext2OpenHandle* const h = getExt2Handle(nodeIdx);
        if (h != nullptr) {
            size_t len = 0U;
            while ((len + 1U < victorios::ipc::kIpcPathMax) && (h->path[len] != '\0')) {
                ctx.posixBuf->path[len] = h->path[len];
                ++len;
            }
            ctx.posixBuf->path[len] = '\0';
            ctx.rep.regs[0]         = static_cast<uint64_t>(len);
            return true;
        }
        ctx.rep.regs[0]
            = static_cast<uint64_t>(ctx.state.vfs.nodePath(nodeIdx, ctx.posixBuf->path, victorios::ipc::kIpcPathMax));
        return true;
    }
    return false;
}

/// @brief Handle `Stat`, `Lstat`, and `Fstat` under the exclusive write lock.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @return True when handled. @satisfies VICTORIOS-SRV-VFS-001-25
bool handleVfsStatOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    if ((op == victorios::ipc::VfsOp::Stat) || (op == victorios::ipc::VfsOp::Lstat)) {
        const victorios::types::StringView path
            = victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[0]));
        victorios::types::StringView extRel;
        victorios::fs::VfsStat st {};
        const bool isExt = ctx.state.ext2Mounted && matchExt2Mount(path, extRel);
        const int64_t rc = (op == victorios::ipc::VfsOp::Stat)
            ? (isExt ? ctx.state.ext2.stat(extRel, st, ctx.creds) : ctx.state.vfs.stat(path, st, ctx.creds))
            : (isExt ? ctx.state.ext2.lstat(extRel, st, ctx.creds) : ctx.state.vfs.lstat(path, st, ctx.creds));
        fillStatReply(ctx, st, rc);
        return true;
    }
    if (op == victorios::ipc::VfsOp::Fstat) {
        const int32_t nodeIdx = static_cast<int32_t>(ctx.req.regs[0]);
        victorios::fs::VfsStat st {};
        Ext2OpenHandle* const h = getExt2Handle(nodeIdx);
        fillStatReply(
            ctx, st, (h != nullptr) ? ctx.state.ext2.statInode(h->inode, st) : ctx.state.vfs.statNode(nodeIdx, st));
        return true;
    }
    return false;
}

/// @brief Handle `StatFs`, `Sync`, `Rtc`, `SetChroot`, and `Shutdown` requests.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
void handleVfsSystemOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept;

/// @brief Forward `ConsolePoll`, `ConsoleSetMode`, and `ConsoleGetWinsize` to `drv.elf`.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @return True when `op` was handled as a console control request.
/// @satisfies VICTORIOS-VTY-004-02
static bool handleVfsConsoleControl(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    uint64_t drvOp = 0ULL;
    if (op == victorios::ipc::VfsOp::ConsolePoll)
        drvOp = static_cast<uint64_t>(victorios::ipc::DriverOp::ConsolePoll);
    else if (op == victorios::ipc::VfsOp::ConsoleSetMode)
        drvOp = static_cast<uint64_t>(victorios::ipc::DriverOp::ConsoleSetMode);
    else if (op == victorios::ipc::VfsOp::ConsoleGetWinsize)
        drvOp = static_cast<uint64_t>(victorios::ipc::DriverOp::ConsoleGetWinsize);
    else
        return false;

    victorios::ipc::IpcMessage dReq {}, dRep {};
    dReq.label   = drvOp;
    dReq.regs[0] = ctx.req.regs[0];
    if (callDriverIpcWithFailoverRetry(dReq, dRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return true;
    }
    ctx.rep.regs[0] = dRep.regs[0];
    return true;
}

/// @brief Handle `ReadDir`, `Readlink`, `ConsoleRead`, and console controls under the exclusive write lock.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @return True when handled.
/// @satisfies VICTORIOS-VTY-004-02
bool handleVfsQueryOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    if (handleVfsStatOps(ctx, op) || handleVfsConsoleControl(ctx, op))
        return true;
    if (op == victorios::ipc::VfsOp::ReadDir) {
        const int32_t dirNodeIdx = static_cast<int32_t>(ctx.req.regs[0]);
        const size_t entryIndex  = static_cast<size_t>(ctx.req.regs[1]);
        victorios::fs::VfsStat st {};
        Ext2OpenHandle* const h = getExt2Handle(dirNodeIdx);
        const int64_t rc        = (h != nullptr)
            ? ctx.state.ext2.readDir(h->inode, entryIndex, ctx.posixBuf->path, victorios::ipc::kIpcPathMax, st)
            : ctx.state.vfs.readDirEntry(dirNodeIdx, entryIndex, ctx.posixBuf->path, victorios::ipc::kIpcPathMax, st);
        ctx.rep.regs[0]         = static_cast<uint64_t>(rc);
        ctx.rep.regs[1]         = static_cast<uint64_t>(st.kind);
        ctx.rep.regs[2]         = static_cast<uint64_t>(st.inode);
        return true;
    }
    if (op == victorios::ipc::VfsOp::Readlink) {
        const victorios::types::StringView path
            = victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[0]));
        victorios::types::StringView extRel;
        const size_t cap = clampPayloadBytes(ctx.req.regs[1]);
        char* const dst  = static_cast<char*>(static_cast<void*>(ctx.posixBuf->data));
        ctx.rep.regs[0]  = static_cast<uint64_t>((ctx.state.ext2Mounted && matchExt2Mount(path, extRel))
                ? ctx.state.ext2.readlink(extRel, dst, cap, ctx.creds)
                : ctx.state.vfs.readlink(path, dst, cap, ctx.creds));
        return true;
    }
    if (op == victorios::ipc::VfsOp::ConsoleRead) {
        victorios::ipc::IpcMessage dReq {};
        victorios::ipc::IpcMessage dRep {};
        dReq.label   = static_cast<uint64_t>(victorios::ipc::DriverOp::ConsoleRead);
        dReq.regs[0] = static_cast<uint64_t>(clampPayloadBytes(ctx.req.regs[0]));
        if (callDriverIpcWithFailoverRetry(dReq, dRep) != 0LL) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
            return true;
        }
        const int64_t got = static_cast<int64_t>(dRep.regs[0]);
        if (got > 0LL)
            copyBytes(ctx.posixBuf->data, ctx.state.drvBuf->data, static_cast<size_t>(got));
        ctx.rep.regs[0] = static_cast<uint64_t>(got);
        return true;
    }
    return false;
}

/// @brief Handle `Mkdir` and `Mkfifo` filesystem entry creation requests.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @param path Resolved path argument. @satisfies VICTORIOS-SRV-VFS-001-17
static void handleVfsCreateEntry(VfsReqCtx& ctx, victorios::ipc::VfsOp op, victorios::types::StringView path) noexcept
{
    victorios::types::StringView extRel;
    const bool isExt = ctx.state.ext2Mounted && matchExt2Mount(path, extRel);
    if (op == victorios::ipc::VfsOp::Mkdir) {
        const int64_t extRc = extRel.size() == 1U ? victorios::abi::kErrExist : ctx.state.ext2.mkdir(extRel, ctx.creds);
        ctx.rep.regs[0]     = static_cast<uint64_t>(isExt ? extRc : ctx.state.vfs.mkdir(path, ctx.creds));
        return;
    }
    const uint32_t mode = static_cast<uint32_t>(ctx.req.regs[1]);
    ctx.rep.regs[0]
        = static_cast<uint64_t>(isExt ? victorios::abi::kErrPerm : ctx.state.vfs.mkfifo(path, mode, ctx.creds));
}

/// @brief Handle `Unlink` and `Rmdir` filesystem entry removal requests.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @param path Resolved path argument. @satisfies VICTORIOS-SRV-VFS-001-23
static void handleVfsRemoveEntry(VfsReqCtx& ctx, victorios::ipc::VfsOp op, victorios::types::StringView path) noexcept
{
    victorios::types::StringView extRel;
    const bool isExt = ctx.state.ext2Mounted && matchExt2Mount(path, extRel);
    if (op == victorios::ipc::VfsOp::Unlink) {
        const int64_t extRc = extRel.size() == 1U ? victorios::abi::kErrBusy : ctx.state.ext2.unlink(extRel, ctx.creds);
        ctx.rep.regs[0]     = static_cast<uint64_t>(isExt ? extRc : ctx.state.vfs.unlink(path, ctx.creds));
        if (!isExt)
            reclaimClosedDynBuffers();
        return;
    }
    const int64_t extRc = extRel.size() == 1U ? victorios::abi::kErrBusy : ctx.state.ext2.rmdir(extRel, ctx.creds);
    ctx.rep.regs[0]     = static_cast<uint64_t>(isExt ? extRc : ctx.state.vfs.rmdir(path, ctx.creds));
}

/// @brief Handle two-path `Rename` and `Link` requests.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode. @satisfies VICTORIOS-SRV-VFS-001-16
static void handleVfsTwoPathOp(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    const victorios::types::StringView oldPath
        = victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[0]));
    const victorios::types::StringView newPath
        = readDataPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[1]));
    victorios::types::StringView extOld;
    victorios::types::StringView extNew;
    const bool oldExt = ctx.state.ext2Mounted && matchExt2Mount(oldPath, extOld);
    const bool newExt = ctx.state.ext2Mounted && matchExt2Mount(newPath, extNew);
    if (oldExt != newExt) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrXDev);
        return;
    }
    if (op == victorios::ipc::VfsOp::Rename) {
        ctx.rep.regs[0] = static_cast<uint64_t>(oldExt ? ctx.state.ext2.rename(extOld, extNew, ctx.creds)
                                                       : ctx.state.vfs.rename(oldPath, newPath, ctx.creds));
        if (!oldExt)
            reclaimClosedDynBuffers();
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(
        oldExt ? ctx.state.ext2.link(extOld, extNew, ctx.creds) : ctx.state.vfs.link(oldPath, newPath, ctx.creds));
}

/// @brief Handle `Mkdir`, `Mkfifo`, `Unlink`, `Rmdir`, `Symlink`, `Rename`, and `Link`.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @return True when handled. @satisfies VICTORIOS-SRV-VFS-001-16
bool handleVfsNamespaceOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    if ((op == victorios::ipc::VfsOp::Mkdir) || (op == victorios::ipc::VfsOp::Mkfifo)) {
        handleVfsCreateEntry(
            ctx, op, victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[0])));
        return true;
    }
    if ((op == victorios::ipc::VfsOp::Unlink) || (op == victorios::ipc::VfsOp::Rmdir)) {
        handleVfsRemoveEntry(
            ctx, op, victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[0])));
        return true;
    }
    if (op == victorios::ipc::VfsOp::Symlink) {
        const victorios::types::StringView target
            = victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[0]));
        const victorios::types::StringView linkPath
            = readDataPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[1]));
        victorios::types::StringView extRel;
        const bool isExt = ctx.state.ext2Mounted && matchExt2Mount(linkPath, extRel);
        const int64_t extRc
            = extRel.size() == 1U ? victorios::abi::kErrExist : ctx.state.ext2.symlink(target, extRel, ctx.creds);
        ctx.rep.regs[0] = static_cast<uint64_t>(isExt ? extRc : ctx.state.vfs.symlink(target, linkPath, ctx.creds));
        return true;
    }
    if ((op == victorios::ipc::VfsOp::Rename) || (op == victorios::ipc::VfsOp::Link)) {
        handleVfsTwoPathOp(ctx, op);
        return true;
    }
    return false;
}

/// @brief Handle `Truncate` on both `ext2` and in-memory VFS nodes.
/// @param ctx Active VFS request context. @satisfies VICTORIOS-SRV-VFS-001-16
static void handleVfsTruncate(VfsReqCtx& ctx) noexcept
{
    const int32_t nodeIdx   = static_cast<int32_t>(ctx.req.regs[0]);
    Ext2OpenHandle* const h = getExt2Handle(nodeIdx);
    if (h != nullptr) {
        victorios::fs::VfsStat st {};
        const int64_t statRc = ctx.state.ext2.statInode(h->inode, st);
        const bool writable
            = victorios::sys::checkFileAccess(ctx.creds, st.mode, st.uid, st.gid, victorios::sys::kAccessWrite);
        const int64_t dacRc = statRc != 0LL ? statRc : (writable ? 0LL : victorios::abi::kErrPermission);
        ctx.rep.regs[0]     = static_cast<uint64_t>(
            dacRc != 0LL ? dacRc : ctx.state.ext2.truncateInode(h->inode, ctx.req.regs[1], ctx.creds));
        return;
    }
    int64_t rc = ctx.state.vfs.truncateNode(nodeIdx, ctx.req.regs[1], ctx.creds);
    if ((rc == victorios::abi::kErrNoMem) && (nodeIdx >= 0)
        && (static_cast<size_t>(nodeIdx) < victorios::fs::kMaxVfsNodes) && (ctx.req.regs[1] <= kMaxDynamicVfsFileBytes)
        && (ctx.state.dynBuffers[static_cast<size_t>(nodeIdx)].ptr == nullptr)) {
        const int64_t mapped = victorios::user::sysVmMap(0ULL, kMaxDynamicVfsFileBytes, 3ULL);
        if (mapped > 0LL) {
            uint8_t* const dynPtr = __builtin_bit_cast(uint8_t*, static_cast<uint64_t>(mapped));
            if (ctx.state.vfs.attachDynamicBuffer(nodeIdx, dynPtr, kMaxDynamicVfsFileBytes)) {
                ctx.state.dynBuffers[static_cast<size_t>(nodeIdx)] = DynBufferSlot { dynPtr, kMaxDynamicVfsFileBytes };
                rc = ctx.state.vfs.truncateNode(nodeIdx, ctx.req.regs[1], ctx.creds);
            } else {
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                (void)victorios::user::sysVmUnmap(static_cast<uint64_t>(mapped), kMaxDynamicVfsFileBytes);
            }
        }
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Build a `UtimensSpec` from the IPC shared payload and flag bits.
/// @param ctx Active VFS request context.
/// @param flags Bitmask carrying `updateAtime` (bit 0) and `updateMtime` (bit 1).
/// @return Populated `UtimensSpec`. @satisfies VICTORIOS-SRV-VFS-001-16
static victorios::fs::UtimensSpec readUtimensSpec(const VfsReqCtx& ctx, uint64_t flags) noexcept
{
    victorios::ipc::UtimensPayload payload {};
    __builtin_memcpy(&payload, ctx.posixBuf->data, sizeof(payload));
    return victorios::fs::UtimensSpec {
        .atimeSec    = payload.atimeSec,
        .updateAtime = (flags & 1ULL) != 0ULL,
        .mtimeSec    = payload.mtimeSec,
        .updateMtime = (flags & 2ULL) != 0ULL,
        .ctimeSec    = payload.ctimeSec,
    };
}

/// @brief Handle `Chmod`, `Fchmod`, `Chown`, and `Fchown`.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @return True when handled. @satisfies VICTORIOS-SRV-VFS-001-16
static bool handleVfsPermOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    victorios::types::StringView extRel;
    if (op == victorios::ipc::VfsOp::Chmod) {
        const victorios::types::StringView path
            = victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[0]));
        const uint32_t mode = static_cast<uint32_t>(ctx.req.regs[1]);
        ctx.rep.regs[0]     = static_cast<uint64_t>((ctx.state.ext2Mounted && matchExt2Mount(path, extRel))
                ? ctx.state.ext2.chmod(extRel, mode, ctx.creds)
                : ctx.state.vfs.chmod(path, mode, ctx.creds));
        return true;
    }
    if (op == victorios::ipc::VfsOp::Fchmod) {
        const int32_t nodeIdx   = static_cast<int32_t>(ctx.req.regs[0]);
        const uint32_t mode     = static_cast<uint32_t>(ctx.req.regs[1]);
        Ext2OpenHandle* const h = getExt2Handle(nodeIdx);

        ctx.rep.regs[0] = static_cast<uint64_t>((h != nullptr) ? ctx.state.ext2.chmodInode(h->inode, mode, ctx.creds)
                                                               : ctx.state.vfs.fchmod(nodeIdx, mode, ctx.creds));
        return true;
    }
    if (op == victorios::ipc::VfsOp::Chown) {
        const victorios::types::StringView path
            = victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[0]));
        const uint32_t uid     = static_cast<uint32_t>(ctx.req.regs[1]);
        const uint32_t gid     = static_cast<uint32_t>(ctx.req.regs[2]);
        const bool followFinal = (ctx.req.regs[3] != 0ULL);
        ctx.rep.regs[0]        = static_cast<uint64_t>((ctx.state.ext2Mounted && matchExt2Mount(path, extRel))
                ? ctx.state.ext2.chown(extRel, uid, gid, followFinal, ctx.creds)
                : ctx.state.vfs.chown(path, uid, gid, followFinal, ctx.creds));
        return true;
    }
    if (op == victorios::ipc::VfsOp::Fchown) {
        const int32_t nodeIdx   = static_cast<int32_t>(ctx.req.regs[0]);
        const uint32_t uid      = static_cast<uint32_t>(ctx.req.regs[1]);
        const uint32_t gid      = static_cast<uint32_t>(ctx.req.regs[2]);
        Ext2OpenHandle* const h = getExt2Handle(nodeIdx);
        ctx.rep.regs[0]
            = static_cast<uint64_t>((h != nullptr) ? ctx.state.ext2.chownInode(h->inode, uid, gid, ctx.creds)
                                                   : ctx.state.vfs.fchown(nodeIdx, uid, gid, ctx.creds));
        return true;
    }
    return false;
}

/// @brief Handle `Chmod`, `Fchmod`, `Chown`, `Fchown`, `Utimens`, `Futimens`, and `Truncate`.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @return True when handled. @satisfies VICTORIOS-SRV-VFS-001-16
bool handleVfsMetadataOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    if (op == victorios::ipc::VfsOp::Truncate) {
        handleVfsTruncate(ctx);
        return true;
    }
    if (handleVfsPermOps(ctx, op))
        return true;
    if (op == victorios::ipc::VfsOp::Utimens) {
        const victorios::types::StringView path
            = victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[0]));
        const uint64_t flags                  = ctx.req.regs[1];
        const victorios::fs::UtimensSpec spec = readUtimensSpec(ctx, flags);
        victorios::types::StringView extRel;
        ctx.rep.regs[0] = static_cast<uint64_t>((ctx.state.ext2Mounted && matchExt2Mount(path, extRel))
                ? ctx.state.ext2.utimens(extRel, spec, (flags & 4ULL) != 0ULL, ctx.creds)
                : ctx.state.vfs.utimens(path, spec, (flags & 4ULL) != 0ULL, ctx.creds));
        return true;
    }
    if (op == victorios::ipc::VfsOp::Futimens) {
        const int32_t nodeIdx                 = static_cast<int32_t>(ctx.req.regs[0]);
        const victorios::fs::UtimensSpec spec = readUtimensSpec(ctx, ctx.req.regs[1]);
        Ext2OpenHandle* const h               = getExt2Handle(nodeIdx);

        ctx.rep.regs[0] = static_cast<uint64_t>((h != nullptr) ? ctx.state.ext2.utimensInode(h->inode, spec, ctx.creds)
                                                               : ctx.state.vfs.futimens(nodeIdx, spec, ctx.creds));
        return true;
    }
    return false;
}

/// @brief Handle pipe lifecycle and I/O `VfsOp` requests.
/// @param ctx Active VFS request context.
/// @param op Incoming VFS opcode.
/// @return True when handled. @satisfies VICTORIOS-SRV-VFS-001-17
bool handleVfsPipeOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    const int32_t pipeIdx = static_cast<int32_t>(ctx.req.regs[0]);
    if (op == victorios::ipc::VfsOp::PipeCreate) {
        int32_t newPipeIdx = -1;
        ctx.rep.regs[0]    = static_cast<uint64_t>(ctx.state.vfs.createPipe(newPipeIdx));
        ctx.rep.regs[1]    = static_cast<uint64_t>(static_cast<int64_t>(newPipeIdx));
        return true;
    }
    if (op == victorios::ipc::VfsOp::PipeRead) {
        ctx.rep.regs[0] = static_cast<uint64_t>(ctx.state.vfs.pipeRead(
            pipeIdx, victorios::types::Span<uint8_t>(ctx.posixBuf->data, clampPayloadBytes(ctx.req.regs[1]))));
        ctx.rep.regs[1] = ctx.state.vfs.pipeHasWriters(pipeIdx) ? 1ULL : 0ULL;
        return true;
    }
    if (op == victorios::ipc::VfsOp::PipeWrite) {
        ctx.rep.regs[0] = static_cast<uint64_t>(ctx.state.vfs.pipeWrite(
            pipeIdx, victorios::types::Span<const uint8_t>(ctx.posixBuf->data, clampPayloadBytes(ctx.req.regs[1]))));
        return true;
    }
    if (op == victorios::ipc::VfsOp::PipeRef) {
        ctx.rep.regs[0] = static_cast<uint64_t>(ctx.state.vfs.pipeAddRef(pipeIdx, ctx.req.regs[1] != 0ULL));
        return true;
    }
    if (op == victorios::ipc::VfsOp::PipeClose) {
        ctx.rep.regs[0] = static_cast<uint64_t>(
            ctx.req.regs[1] != 0ULL ? ctx.state.vfs.pipeCloseWriter(pipeIdx) : ctx.state.vfs.pipeCloseReader(pipeIdx));
        return true;
    }
    if (op == victorios::ipc::VfsOp::PipePoll) {
        uint32_t events = 0U;
        ctx.rep.regs[0] = static_cast<uint64_t>(ctx.state.vfs.pipePoll(pipeIdx, ctx.req.regs[1] != 0ULL, events));
        ctx.rep.regs[1] = static_cast<uint64_t>(events);
        return true;
    }
    return false;
}

/// @brief Handle `VfsOp::StatFs` for `ext2` or the in-memory root filesystem.
/// @param ctx Active VFS request context. @satisfies VICTORIOS-SRV-VFS-001-17
static void handleVfsStatFs(VfsReqCtx& ctx) noexcept
{
    const bool byPath = (ctx.req.regs[0] != 0ULL);
    bool useExt2      = false;
    if (ctx.state.ext2Mounted) {
        if (byPath) {
            const victorios::types::StringView p
                = victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[1]));
            victorios::types::StringView extRel;
            useExt2 = matchExt2Mount(p, extRel);
        } else {
            useExt2 = (getExt2Handle(static_cast<int32_t>(ctx.req.regs[2])) != nullptr);
        }
    }
    victorios::fs::Ext2StatFs sfs {};
    int64_t rc = 0LL;
    if (useExt2) {
        rc = ctx.state.ext2.statFs(sfs);
    } else {
        victorios::fs::VfsStat st {};
        if (byPath) {
            rc = ctx.state.vfs.stat(
                victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[1])), st);
        } else if (static_cast<int32_t>(ctx.req.regs[2]) >= 0) {
            rc = ctx.state.vfs.statNode(static_cast<int32_t>(ctx.req.regs[2]), st);
        }
        // else: intentionally unhandled
        sfs.blockSize   = 4096U;
        sfs.totalBlocks = 512ULL;
        sfs.freeBlocks  = 256ULL;
        sfs.totalInodes = victorios::fs::kMaxVfsNodes;
        sfs.freeInodes  = 256ULL;
    }
    if (rc == 0LL)
        __builtin_memcpy(ctx.posixBuf->data, &sfs, sizeof(sfs));
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Forward `RtcRead` or `RtcWrite` to `drv.elf`.
/// @param ctx Active VFS request context.
/// @param isWrite True for `RtcWrite`, false for `RtcRead`. @satisfies VICTORIOS-SRV-VFS-001-17
static void handleVfsRtcOp(VfsReqCtx& ctx, bool isWrite) noexcept
{
    if (isWrite && !ctx.creds.isRoot()) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    if (isWrite)
        copyBytes(ctx.state.drvBuf->data, ctx.posixBuf->data, sizeof(victorios::hal::RtcDateTime));
    victorios::ipc::IpcMessage dReq {}, dRep {};
    dReq.label
        = static_cast<uint64_t>(isWrite ? victorios::ipc::DriverOp::RtcWrite : victorios::ipc::DriverOp::RtcRead);
    if (callDriverIpcWithFailoverRetry(dReq, dRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return;
    }
    if (!isWrite && (static_cast<int64_t>(dRep.regs[0]) == 0LL))
        copyBytes(ctx.posixBuf->data, ctx.state.drvBuf->data, sizeof(victorios::hal::RtcDateTime));
    ctx.rep.regs[0] = dRep.regs[0];
    if (!isWrite)
        ctx.rep.regs[1] = dRep.regs[1];
}

/// @brief Sync `ext2`, notify `blk.elf` and `drv.elf`, reply, and exit.
/// @param ctx Active VFS request context. @satisfies VICTORIOS-SRV-VFS-001-17
[[noreturn]] static void handleVfsShutdown(VfsReqCtx& ctx) noexcept
{
    if (ctx.state.ext2Mounted)
        (void)ctx.state.ext2.sync();
    victorios::ipc::IpcMessage bReq {}, bRep {};
    bReq.label = static_cast<uint64_t>(victorios::ipc::BlkOp::Shutdown);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)victorios::user::sysIpcCallFast(5U, &bReq, &bRep);
    victorios::ipc::IpcMessage dReq {}, dRep {};
    dReq.label = static_cast<uint64_t>(victorios::ipc::DriverOp::Shutdown);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)victorios::user::sysIpcCallFast(2U, &dReq, &dRep);
    ctx.rep.regs[0] = 0ULL;
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
    (void)victorios::user::sysIpcReply(&ctx.rep);
    victorios::user::sysExit(0LL);
}

/// @brief Handle `Sync`, `StatFs`, `RtcRead`, `RtcWrite`, `SetChroot`, and `Shutdown`.
/// @satisfies VICTORIOS-SRV-VFS-001-17
void handleVfsSystemOps(VfsReqCtx& ctx, victorios::ipc::VfsOp op) noexcept
{
    if (op == victorios::ipc::VfsOp::Sync) {
        ctx.rep.regs[0] = ctx.state.ext2Mounted
            ? (ctx.state.ext2.sync() ? 0ULL : static_cast<uint64_t>(victorios::abi::kErrIo))
            : 0ULL;
        return;
    }
    if (op == victorios::ipc::VfsOp::StatFs) {
        handleVfsStatFs(ctx);
        return;
    }
    if ((op == victorios::ipc::VfsOp::RtcRead) || (op == victorios::ipc::VfsOp::RtcWrite)) {
        handleVfsRtcOp(ctx, op == victorios::ipc::VfsOp::RtcWrite);
        return;
    }
    if (op == victorios::ipc::VfsOp::SetChroot) {
        const victorios::types::StringView rootPath
            = victorios::ipc::readPathFromBuffer(*ctx.posixBuf, static_cast<size_t>(ctx.req.regs[0]));
        ctx.state.vfs.setChrootDir(rootPath);
        victorios::types::StringView extChroot;
        ctx.state.ext2.setChrootDir(matchExt2Mount(rootPath, extChroot) ? extChroot : "/");
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    if (op == victorios::ipc::VfsOp::Shutdown)
        handleVfsShutdown(ctx);
    ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoSys);
}
