#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/Ext2Fs.hpp"
#include "victorios/fs/VfsCore.hpp"
#include "victorios/hal/CmosRtc.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Fallback static ramdisk buffer for compact boot images up to 4 KiB.
static uint8_t g_ramdiskFallback[4096] { };

/// @brief Virtual File System (VFS) state tree and pipe pool residing in static storage.
static victorios::fs::VfsCore g_vfs;

/// @brief Maximum dynamic backing buffer size allocated per large writable VFS file (64 MiB).
inline constexpr size_t kMaxDynamicVfsFileBytes = 64U * 1024U * 1024U;

/// @brief Tracked dynamic writable file buffer slot mapped in `vfs.elf`.
struct DynBufferSlot {
    /// @brief Mapped virtual base pointer returned by `sysVmMap`.
    uint8_t* ptr { nullptr };
    /// @brief Mapped byte capacity of `ptr`.
    size_t cap { 0U };
};

/// @brief Maximum byte count per `SharedIpcBuffer` sector call to `blk.elf` (`7 * 512`).
inline constexpr uint32_t kIpcBlkMaxSectors = 7U;

/// @brief Byte size of one hardware disk sector.
inline constexpr size_t kIpcBlkSectorBytes = 512U;

/// @brief Base VFS handle index distinguishing open `ext2` inodes from `VfsCore` nodes.
inline constexpr int32_t kExt2HandleBase = 0x10000;

/// @brief Maximum concurrent open `ext2` file or directory handles in `vfs.elf`.
inline constexpr size_t kMaxExt2Handles = 64U;

/// @brief `BlockDevice` adapter forwarding 512-byte sector I/O over `blk.elf` `IPC` (`slot 5`).
class IpcBlockDevice {
public:
    /// @brief Construct an uninitialized `IpcBlockDevice` handle.
    constexpr IpcBlockDevice() noexcept = default;

    /// @brief Query `blk.elf` via `BlkOp::Info` and bind `buf` for sector transfers.
    /// @param buf Mapped `kVfsBlkBufAddr` transfer buffer shared with `blk.elf`.
    /// @return True when an initialized disk with non-zero sector count responded.
    bool initialize(victorios::ipc::SharedIpcBuffer* buf) noexcept
    {
        using namespace victorios::ipc;
        using namespace victorios::user;
        m_buf = buf;
        m_sectorCount = 0ULL;
        m_initialized = false;
        if (m_buf == nullptr)
            return false;
        IpcMessage req { };
        IpcMessage rep { };
        req.label = static_cast<uint64_t>(BlkOp::Info);
        if (sysIpcCall(5U, &req, &rep) != 0LL || static_cast<int64_t>(rep.regs[0]) != 0LL
            || rep.regs[1] == 0ULL) {
            return false;
        }
        m_sectorCount = rep.regs[1];
        m_initialized = true;
        return true;
    }

    /// @brief Read `count` 512-byte sectors starting at `lba` into `dst`.
    /// @param lba Zero-based starting logical sector index.
    /// @param count Sector count to read.
    /// @param dst Destination byte span.
    /// @return True when all chunked `BlkOp::ReadSectors` calls succeeded.
    bool readSectors(uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst) noexcept
    {
        using namespace victorios::ipc;
        using namespace victorios::user;
        if (!m_initialized || m_buf == nullptr)
            return false;
        if (count == 0U)
            return true;
        if (dst.size() < static_cast<size_t>(count) * kIpcBlkSectorBytes)
            return false;

        uint32_t done = 0U;
        while (done < count) {
            const uint32_t chunk = (count - done) < kIpcBlkMaxSectors
                ? (count - done)
                : kIpcBlkMaxSectors;
            IpcMessage req { };
            IpcMessage rep { };
            req.label = static_cast<uint64_t>(BlkOp::ReadSectors);
            req.regs[0] = lba + done;
            req.regs[1] = static_cast<uint64_t>(chunk);
            if (sysIpcCall(5U, &req, &rep) != 0LL
                || static_cast<int64_t>(rep.regs[0]) != static_cast<int64_t>(chunk)) {
                return false;
            }
            const size_t bytes = static_cast<size_t>(chunk) * kIpcBlkSectorBytes;
            const size_t dstOff = static_cast<size_t>(done) * kIpcBlkSectorBytes;
            for (size_t i = 0U; i < bytes; ++i)
                dst[dstOff + i] = m_buf->data[i];
            done += chunk;
        }
        return true;
    }

    /// @brief Write `count` 512-byte sectors from `src` starting at `lba`.
    /// @param lba Zero-based starting logical sector index.
    /// @param count Sector count to write.
    /// @param src Source byte span.
    /// @return True when all chunked `BlkOp::WriteSectors` calls succeeded.
    bool writeSectors(uint64_t lba, uint32_t count,
        victorios::types::Span<const uint8_t> src) noexcept
    {
        using namespace victorios::ipc;
        using namespace victorios::user;
        if (!m_initialized || m_buf == nullptr)
            return false;
        if (count == 0U)
            return true;
        if (src.size() < static_cast<size_t>(count) * kIpcBlkSectorBytes)
            return false;

        uint32_t done = 0U;
        while (done < count) {
            const uint32_t chunk = (count - done) < kIpcBlkMaxSectors
                ? (count - done)
                : kIpcBlkMaxSectors;
            const size_t bytes = static_cast<size_t>(chunk) * kIpcBlkSectorBytes;
            const size_t srcOff = static_cast<size_t>(done) * kIpcBlkSectorBytes;
            for (size_t i = 0U; i < bytes; ++i)
                m_buf->data[i] = src[srcOff + i];
            IpcMessage req { };
            IpcMessage rep { };
            req.label = static_cast<uint64_t>(BlkOp::WriteSectors);
            req.regs[0] = lba + done;
            req.regs[1] = static_cast<uint64_t>(chunk);
            if (sysIpcCall(5U, &req, &rep) != 0LL
                || static_cast<int64_t>(rep.regs[0]) != static_cast<int64_t>(chunk)) {
                return false;
            }
            done += chunk;
        }
        return true;
    }

    /// @brief Flush volatile disk caches on `blk.elf`.
    /// @return True when `BlkOp::Flush` succeeded.
    bool flush() noexcept
    {
        using namespace victorios::ipc;
        using namespace victorios::user;
        if (!m_initialized)
            return false;
        IpcMessage req { };
        IpcMessage rep { };
        req.label = static_cast<uint64_t>(BlkOp::Flush);
        return sysIpcCall(5U, &req, &rep) == 0LL && static_cast<int64_t>(rep.regs[0]) == 0LL;
    }

    /// @brief Return total block capacity in 512-byte sectors.
    /// @return Sector count, or zero when uninitialized.
    uint64_t sectorCount() const noexcept { return m_sectorCount; }

    /// @brief Return whether `blk.elf` reported a live disk.
    /// @return True after successful `initialize()`.
    bool isInitialized() const noexcept { return m_initialized; }

private:
    /// @brief Shared `kVfsBlkBufAddr` transfer page pointer.
    victorios::ipc::SharedIpcBuffer* m_buf { nullptr };
    /// @brief Total 512-byte sectors exposed by `blk.elf`.
    uint64_t m_sectorCount { 0ULL };
    /// @brief Initialization state flag.
    bool m_initialized { false };
};

static_assert(victorios::fs::BlockDevice<IpcBlockDevice>);

/// @brief Open file or directory descriptor tracking one `ext2` inode inside `vfs.elf`.
struct Ext2OpenHandle {
    /// @brief Active allocation flag.
    bool used { false };
    /// @brief Backing one-based `ext2` inode number.
    uint32_t inode { 0U };
    /// @brief Open handle reference count across `dup` and `fork`.
    uint32_t refCount { 0U };
    /// @brief Canonical mount-prefixed POSIX path (`/mnt/...`).
    char path[victorios::fs::kMaxVfsPathLen] { };
};

/// @brief Global `IpcBlockDevice` instance talking to `blk.elf`.
static IpcBlockDevice g_blkDev;

/// @brief Global mounted `ext2` filesystem instance at `/mnt`.
static victorios::fs::Ext2Fs<IpcBlockDevice> g_ext2;

/// @brief True when `g_ext2` mounted cleanly on `/mnt`.
static bool g_ext2Mounted = false;

/// @brief Pool of open `ext2` file and directory handles indexed by `nodeIdx - kExt2HandleBase`.
static Ext2OpenHandle g_ext2Handles[kMaxExt2Handles] { };

/// @brief Global normalized path helper matching `/mnt` and `/mnt/*` mount paths.
/// @param fullPath Normalized canonical path starting with `/`.
/// @param relOut Output slice relative to the `ext2` mount root (`/` or `/...`).
/// @return True when `fullPath` targets the `/mnt` mount point.
static bool matchExt2Mount(victorios::types::StringView fullPath,
    victorios::types::StringView& relOut) noexcept
{
    if (fullPath.size() == 4U && fullPath[0] == '/' && fullPath[1] == 'm'
        && fullPath[2] == 'n' && fullPath[3] == 't') {
        relOut = victorios::types::StringView("/", 1U);
        return true;
    }
    if (fullPath.size() >= 5U && fullPath[0] == '/' && fullPath[1] == 'm'
        && fullPath[2] == 'n' && fullPath[3] == 't' && fullPath[4] == '/') {
        relOut = victorios::types::StringView(fullPath.data() + 4U, fullPath.size() - 4U);
        return true;
    }
    return false;
}

/// @brief Extract the parent path of a normalized ext2-relative path (`/a/b` to `/a`).
/// @param rel Normalized ext2-relative path starting with '/'.
/// @param out Destination buffer receiving the parent path.
/// @param cap Byte capacity of out.
/// @param outLen Output parent path length excluding null terminator.
/// @return True when a parent component was extracted.
static bool ext2ParentOf(victorios::types::StringView rel, char* out, size_t cap, size_t& outLen) noexcept
{
    if (rel.size() <= 1U || out == nullptr || cap < 2U)
        return false;
    size_t lastSlash = rel.size() - 1U;
    while (lastSlash > 0U && rel[lastSlash] != '/')
        --lastSlash;
    const size_t parentLen = (lastSlash == 0U) ? 1U : lastSlash;
    if (parentLen + 1U > cap)
        return false;
    for (size_t i = 0U; i < parentLen; ++i)
        out[i] = rel[i];
    out[parentLen] = '\0';
    outLen = parentLen;
    return true;
}

/// @brief `DAC`-check an ext2 target path for an access mask using caller credentials.
/// @param extRel Normalized ext2-relative path.
/// @param follow True to follow a trailing symbolic link.
/// @param creds Caller credentials.
/// @param mask Access mask of `kAccessRead`, `kAccessWrite`, `kAccessExec`.
/// @param outStat Optional output receiving the target metadata.
/// @return Zero when permitted, kErrNoEnt when missing, or kErrPermission when denied.
static int64_t ext2CheckTarget(victorios::types::StringView extRel, bool follow,
    const victorios::sys::ProcessCredentials& creds, uint32_t mask,
    victorios::fs::VfsStat* outStat) noexcept
{
    victorios::fs::VfsStat st { };
    const int64_t rc = follow ? g_ext2.stat(extRel, st) : g_ext2.lstat(extRel, st);
    if (rc != 0LL)
        return rc;
    if (!victorios::sys::checkFileAccess(creds, st.mode, st.uid, st.gid, mask))
        return victorios::abi::kErrPermission;
    if (outStat != nullptr)
        *outStat = st;
    return 0LL;
}

/// @brief `DAC`-check write and search permission on the parent directory of an ext2 path.
/// @param extRel Normalized ext2-relative path of the created or removed node.
/// @param creds Caller credentials.
/// @param child Optional metadata of the child node for sticky-bit checks.
/// @return Zero when permitted, or negative errno.
static int64_t ext2CheckParentWrite(victorios::types::StringView extRel,
    const victorios::sys::ProcessCredentials& creds, const victorios::fs::VfsStat* child) noexcept
{
    char parentBuf[victorios::fs::kMaxVfsPathLen] { };
    size_t parentLen = 0U;
    if (!ext2ParentOf(extRel, parentBuf, sizeof(parentBuf), parentLen))
        return victorios::abi::kErrNoEnt;
    victorios::fs::VfsStat pst { };
    const int64_t rc = g_ext2.stat(victorios::types::StringView(parentBuf, parentLen), pst);
    if (rc != 0LL)
        return rc;
    if (pst.kind != victorios::fs::NodeKind::Directory)
        return victorios::abi::kErrNotDir;
    if (!victorios::sys::checkFileAccess(creds, pst.mode, pst.uid, pst.gid,
            victorios::sys::kAccessWrite | victorios::sys::kAccessExec))
        return victorios::abi::kErrPermission;
    if (child != nullptr
        && !victorios::sys::canRemoveInDir(creds, pst.mode, pst.uid, child->uid))
        return victorios::abi::kErrPermission;
    return 0LL;
}

/// @brief `DAC`-check owner-or-root privilege on an ext2 inode metadata record.
/// @param st Metadata of the target inode.
/// @param creds Caller credentials.
/// @return Zero when permitted, or kErrPerm when denied.
static int64_t ext2CheckOwner(const victorios::fs::VfsStat& st,
    const victorios::sys::ProcessCredentials& creds) noexcept
{
    if (creds.isRoot() || creds.euid == st.uid)
        return 0LL;
    return victorios::abi::kErrPerm;
}

/// @brief Look up an active `Ext2OpenHandle` for `nodeIdx`.
/// @param nodeIdx Handle identifier expected to be `>= kExt2HandleBase`.
/// @return Pointer to active handle, or `nullptr` when invalid.
static Ext2OpenHandle* getExt2Handle(int32_t nodeIdx) noexcept
{
    if (nodeIdx < kExt2HandleBase)
        return nullptr;
    const size_t idx = static_cast<size_t>(nodeIdx - kExt2HandleBase);
    if (idx >= kMaxExt2Handles || !g_ext2Handles[idx].used)
        return nullptr;
    return &g_ext2Handles[idx];
}

/// @brief Allocate an open `ext2` handle slot storing `inode` and `fullPath`.
/// @param inode One-based `ext2` inode number.
/// @param fullPath Canonical `/mnt...` POSIX path.
/// @return Handle index `>= kExt2HandleBase`, or negative errno when full.
static int32_t allocExt2Handle(uint32_t inode, victorios::types::StringView fullPath) noexcept
{
    for (size_t i = 0U; i < kMaxExt2Handles; ++i) {
        if (!g_ext2Handles[i].used) {
            g_ext2Handles[i].used = true;
            g_ext2Handles[i].inode = inode;
            g_ext2Handles[i].refCount = 1U;
            const size_t len = fullPath.size() < (victorios::fs::kMaxVfsPathLen - 1U)
                ? fullPath.size()
                : (victorios::fs::kMaxVfsPathLen - 1U);
            for (size_t k = 0U; k < len; ++k)
                g_ext2Handles[i].path[k] = fullPath[k];
            g_ext2Handles[i].path[len] = '\0';
            return kExt2HandleBase + static_cast<int32_t>(i);
        }
    }
    return static_cast<int32_t>(victorios::abi::kErrMFile);
}

/// @brief Per-node dynamic buffer registry enabling cleanup when unlinked files close.
static DynBufferSlot g_dynBuffers[victorios::fs::kMaxVfsNodes] { };

/// @brief Read a secondary path string from `SharedIpcBuffer::data` bounded by `len`.
/// @param buf Source shared transfer buffer.
/// @param len Byte length passed by caller in message register.
/// @return Bounded StringView slice inside `buf.data`.
static victorios::types::StringView readDataPathFromBuffer(const victorios::ipc::SharedIpcBuffer& buf,
    size_t len) noexcept
{
    const size_t limit = len < (victorios::ipc::kIpcPathMax - 1U)
        ? len
        : (victorios::ipc::kIpcPathMax - 1U);
    size_t actual = 0U;
    while (actual < limit && buf.data[actual] != '\0')
        ++actual;
    return victorios::types::StringView(reinterpret_cast<const char*>(buf.data), actual);
}

/// @brief Pack VfsStat `kind`, `deviceKind`, and `mode` into one 64-bit Inter-Process Communication (IPC) reply word.
/// @param st Source VfsStat descriptor.
/// @return Packed 64-bit metadata word (`kind | (deviceKind << 8) | (mode << 16)`).
static uint64_t packStatMeta(const victorios::fs::VfsStat& st) noexcept
{
    return static_cast<uint64_t>(st.kind)
        | (static_cast<uint64_t>(st.deviceKind) << 8U)
        | (static_cast<uint64_t>(st.mode) << 16U);
}

/// @brief Return current POSIX epoch seconds from the kernel `WallClock` syscall.
/// @return Seconds since the epoch, or zero when the clock is unavailable.
static int64_t vfsNowSec() noexcept
{
    int64_t sec = 0LL;
    int64_t nsec = 0LL;
    if (victorios::user::sysGetWallClock(sec, nsec) == 0LL && sec >= 0LL)
        return sec;
    return 0LL;
}

/// @brief Serialize extended ownership and timestamp metadata from `st` into `buf.data`.
/// @param buf Target `SharedIpcBuffer` transfer page.
/// @param st Source `VfsStat` metadata descriptor.
static void writeStatExtMeta(victorios::ipc::SharedIpcBuffer& buf,
    const victorios::fs::VfsStat& st) noexcept
{
    victorios::ipc::StatExtMeta meta {
        .uid = st.uid,
        .gid = st.gid,
        .dev = st.dev,
        .nlink = st.nlink,
        .atimeSec = st.atimeSec,
        .mtimeSec = st.mtimeSec,
        .ctimeSec = st.ctimeSec,
    };
    const auto* src = reinterpret_cast<const uint8_t*>(&meta);
    for (size_t i = 0U; i < sizeof(meta); ++i)
        buf.data[i] = src[i];
}

/// @brief Release any dynamic file buffer whose VFS node transitioned to `Unused`.
static void reclaimClosedDynBuffers() noexcept
{
    for (size_t i = 0U; i < victorios::fs::kMaxVfsNodes; ++i) {
        if (g_dynBuffers[i].ptr == nullptr)
            continue;
        const int32_t owner = g_vfs.dataOwnerOf(static_cast<int32_t>(i));
        if (g_vfs.isNodeUnused(owner)) {
            (void)victorios::user::sysVmUnmap(
                reinterpret_cast<uint64_t>(g_dynBuffers[i].ptr), g_dynBuffers[i].cap);
            g_dynBuffers[i].ptr = nullptr;
            g_dynBuffers[i].cap = 0U;
        }
    }
}

/// @brief Copy count bytes from src byte array into dst byte array.
/// @param dst Destination byte buffer.
/// @param src Source byte buffer.
/// @param count Number of bytes to copy.
static void copyBytes(uint8_t* dst, const uint8_t* src, size_t count) noexcept
{
    for (size_t i = 0U; i < count; ++i)
        dst[i] = src[i];
}

/// @brief Load and mount the ramdisk image from the driver server endpoint.
/// @param drvBuf Shared VFS-to-driver transfer buffer mapped at kVfsDrvBufAddr.
/// @return True when ramdisk blocks mounted cleanly inside g_vfs.
static bool fetchAndMountRamdisk(const victorios::ipc::SharedIpcBuffer* drvBuf) noexcept
{
    using namespace victorios::ipc;
    using namespace victorios::user;

    IpcMessage req { };
    IpcMessage rep { };
    req.label = static_cast<uint64_t>(DriverOp::RamdiskSize);
    if (sysIpcCall(2U, &req, &rep) != 0LL || rep.regs[0] == 0ULL)
        return false;

    const size_t total = static_cast<size_t>(rep.regs[0]);
    uint8_t* target = g_ramdiskFallback;
    if (total > sizeof(g_ramdiskFallback)) {
        const int64_t mapped = sysVmMap(0ULL, total, 3ULL);
        if (mapped <= 0LL)
            return false;
        target = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(mapped));
    }

    size_t offset = 0U;
    while (offset < total) {
        const size_t chunk = (total - offset) < kIpcPayloadMax ? (total - offset) : kIpcPayloadMax;
        req = IpcMessage { };
        rep = IpcMessage { };
        req.label = static_cast<uint64_t>(DriverOp::RamdiskRead);
        req.regs[0] = static_cast<uint64_t>(offset);
        req.regs[1] = static_cast<uint64_t>(chunk);
        if (sysIpcCall(2U, &req, &rep) != 0LL || rep.regs[0] == 0ULL)
            return false;
        const size_t got = static_cast<size_t>(rep.regs[0]);
        copyBytes(target + offset, drvBuf->data, got);
        offset += got;
    }

    return g_vfs.mountTarArchive(victorios::types::Span<const uint8_t>(target, total)) > 0U;
}

/// @brief Ring-3 entry point for the Virtual File System server (vfs.elf).
extern "C" [[noreturn]] void vfsServerEntry()
{
    using namespace victorios::abi;
    using namespace victorios::fs;
    using namespace victorios::ipc;
    using namespace victorios::user;

    if (sysMapFrame(3U, kPosixVfsBufAddr, true) != 0LL
        || sysMapFrame(4U, kVfsDrvBufAddr, true) != 0LL) {
        sysExit(1LL);
    }

    auto* posixBuf = reinterpret_cast<SharedIpcBuffer*>(static_cast<uintptr_t>(kPosixVfsBufAddr));
    auto* drvBuf = reinterpret_cast<SharedIpcBuffer*>(static_cast<uintptr_t>(kVfsDrvBufAddr));

    g_vfs.initialize();
    if (!fetchAndMountRamdisk(drvBuf))
        sysExit(2LL);
    (void)g_vfs.mkdir(victorios::types::StringView("/mnt", 4U));

    g_ext2Mounted = false;
    if (sysMapFrame(6U, kVfsBlkBufAddr, true) == 0LL) {
        auto* blkBuf = reinterpret_cast<SharedIpcBuffer*>(static_cast<uintptr_t>(kVfsBlkBufAddr));
        if (g_blkDev.initialize(blkBuf) && g_ext2.mount(g_blkDev)) {
            g_ext2Mounted = true;
            static const char kMountOk[] = "[VICTORIOS] VFS ext2 /mnt: OK\n";
            (void)sysWriteDebug(kMountOk, sizeof(kMountOk) - 1U);
        }
    }

    for (;;) {
        IpcMessage req { };
        if (sysIpcReceive(1U, &req) != 0LL)
            sysExit(3LL);

        IpcMessage rep { };
        rep.label = req.label;

        const victorios::sys::ProcessCredentials callerCreds = readCallerCreds(*posixBuf);

        switch (static_cast<VfsOp>(req.label)) {
        case VfsOp::Open: {
            const victorios::types::StringView path = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            victorios::types::StringView extRel;
            if (g_ext2Mounted && matchExt2Mount(path, extRel)) {
                uint32_t extInode = 0U;
                const uint32_t mode = req.regs[2] != 0ULL ? static_cast<uint32_t>(req.regs[2]) : 0644U;
                const uint32_t acc = static_cast<uint32_t>(req.regs[1]) & 3U;
                const bool wantsWrite = acc != 0U || (req.regs[1] & 0x200ULL) != 0ULL;
                uint32_t mask = 0U;
                if (acc != 1U)
                    mask |= victorios::sys::kAccessRead;
                if (wantsWrite)
                    mask |= victorios::sys::kAccessWrite;
                const int64_t dacRc = ext2CheckTarget(extRel, true, callerCreds, mask, nullptr);
                if (dacRc == kErrNoEnt && (req.regs[1] & 0x40ULL) != 0ULL) {
                    const int64_t parentRc = ext2CheckParentWrite(extRel, callerCreds, nullptr);
                    if (parentRc != 0LL) {
                        rep.regs[0] = static_cast<uint64_t>(parentRc);
                        rep.regs[1] = static_cast<uint64_t>(-1LL);
                        break;
                    }
                } else if (dacRc != 0LL && dacRc != kErrNoEnt) {
                    rep.regs[0] = static_cast<uint64_t>(dacRc);
                    rep.regs[1] = static_cast<uint64_t>(-1LL);
                    break;
                } else if (dacRc == kErrNoEnt) {
                    rep.regs[0] = static_cast<uint64_t>(kErrNoEnt);
                    rep.regs[1] = static_cast<uint64_t>(-1LL);
                    break;
                }
                const int64_t orc = g_ext2.openPath(
                    extRel, static_cast<uint32_t>(req.regs[1]), mode, extInode);
                if (orc < 0LL) {
                    rep.regs[0] = static_cast<uint64_t>(orc);
                    rep.regs[1] = static_cast<uint64_t>(-1LL);
                    break;
                }
                const int32_t handle = allocExt2Handle(extInode, path);
                if (handle < 0) {
                    rep.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(handle));
                    rep.regs[1] = static_cast<uint64_t>(-1LL);
                    break;
                }
                VfsStat st { };
                (void)g_ext2.statInode(extInode, st);
                rep.regs[0] = 0ULL;
                rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(handle));
                rep.regs[2] = packStatMeta(st);
                break;
            }
            int32_t nodeIdx = -1;
            const uint32_t mode = req.regs[2] != 0ULL ? static_cast<uint32_t>(req.regs[2]) : 0644U;
            const int64_t rc = g_vfs.open(
                path, static_cast<uint32_t>(req.regs[1]), nodeIdx, mode, callerCreds);
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(nodeIdx));
            if (rc == 0LL) {
                const int64_t now = vfsNowSec();
                (void)g_vfs.futimens(nodeIdx, now, true, now, true, now);
                VfsStat st { };
                (void)g_vfs.statNode(nodeIdx, st);
                rep.regs[2] = packStatMeta(st);
            }
            break;
        }
        case VfsOp::Read: {
            const int32_t nodeIdx = static_cast<int32_t>(req.regs[0]);
            const size_t maxBytes = req.regs[2] < kIpcPayloadMax
                ? static_cast<size_t>(req.regs[2])
                : kIpcPayloadMax;
            if (Ext2OpenHandle* h = getExt2Handle(nodeIdx)) {
                rep.regs[0] = static_cast<uint64_t>(g_ext2.readInode(
                    h->inode, req.regs[1], victorios::types::Span<uint8_t>(posixBuf->data, maxBytes)));
                break;
            }
            if (g_vfs.nodeDeviceKind(nodeIdx) == DeviceKind::Rtc) {
                IpcMessage dReq { };
                IpcMessage dRep { };
                dReq.label = static_cast<uint64_t>(DriverOp::RtcRead);
                if (sysIpcCall(2U, &dReq, &dRep) != 0LL || static_cast<int64_t>(dRep.regs[0]) != 0LL) {
                    rep.regs[0] = static_cast<uint64_t>(kErrIo);
                    break;
                }
                victorios::hal::RtcDateTime dt { };
                auto* dst = reinterpret_cast<uint8_t*>(&dt);
                for (size_t i = 0U; i < sizeof(dt); ++i)
                    dst[i] = drvBuf->data[i];
                char iso[victorios::hal::kRtcIso8601Length + 1U] { };
                const size_t totalLen = victorios::hal::formatIso8601(dt, iso, sizeof(iso));
                const uint64_t offset = req.regs[1];
                if (offset >= totalLen) {
                    rep.regs[0] = 0ULL;
                    break;
                }
                const size_t avail = totalLen - static_cast<size_t>(offset);
                const size_t toCopy = avail < maxBytes ? avail : maxBytes;
                copyBytes(posixBuf->data, reinterpret_cast<const uint8_t*>(iso + offset), toCopy);
                rep.regs[0] = static_cast<uint64_t>(toCopy);
                break;
            }
            const int64_t rc = g_vfs.read(nodeIdx, req.regs[1],
                victorios::types::Span<uint8_t>(posixBuf->data, maxBytes));
            rep.regs[0] = static_cast<uint64_t>(rc);
            break;
        }
        case VfsOp::Write: {
            const int32_t nodeIdx = static_cast<int32_t>(req.regs[0]);
            const size_t len = req.regs[2] < kIpcPayloadMax
                ? static_cast<size_t>(req.regs[2])
                : kIpcPayloadMax;
            if (Ext2OpenHandle* h = getExt2Handle(nodeIdx)) {
                rep.regs[0] = static_cast<uint64_t>(g_ext2.writeInode(
                    h->inode, req.regs[1], victorios::types::Span<const uint8_t>(posixBuf->data, len)));
                break;
            }
            if (g_vfs.isConsoleNode(nodeIdx)) {
                copyBytes(drvBuf->data, posixBuf->data, len);
                IpcMessage dReq { };
                IpcMessage dRep { };
                dReq.label = static_cast<uint64_t>(DriverOp::ConsoleWrite);
                dReq.regs[0] = static_cast<uint64_t>(len);
                const int64_t callRc = sysIpcCall(2U, &dReq, &dRep);
                rep.regs[0] = callRc == 0LL ? dRep.regs[0] : static_cast<uint64_t>(callRc);
            } else {
                // Attach the dynamic file buffer before the write when the
                // write would extend past the inline capacity, so large writes
                // are not silently truncated to a short count.
                auto ensureDyn = [&](int32_t idx, uint64_t end) {
                    if (idx < 0 || static_cast<size_t>(idx) >= kMaxVfsNodes
                        || end <= victorios::fs::kMaxInlineFileBytes
                        || end > kMaxDynamicVfsFileBytes)
                        return;
                    auto& slot = g_dynBuffers[static_cast<size_t>(idx)];
                    if (slot.ptr != nullptr && slot.cap >= end)
                        return;
                    // Grow geometrically to amortize remapping of large files.
                    uint64_t want = (end + 4095ULL) & ~4095ULL;
                    if (slot.ptr != nullptr && slot.cap > want)
                        want = slot.cap;
                    const uint64_t doubled = slot.cap * 2ULL;
                    if (doubled > want)
                        want = doubled;
                    if (want > kMaxDynamicVfsFileBytes)
                        want = kMaxDynamicVfsFileBytes;
                    const int64_t mapped = sysVmMap(0ULL, want, 3ULL);
                    if (mapped <= 0LL)
                        return;
                    auto* dynPtr = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(mapped));
                    if (g_vfs.attachDynamicBuffer(idx, dynPtr, want)) {
                        if (slot.ptr != nullptr)
                            (void)sysVmUnmap(reinterpret_cast<uint64_t>(slot.ptr), slot.cap);
                        slot = DynBufferSlot { dynPtr, static_cast<size_t>(want) };
                    } else {
                        (void)sysVmUnmap(static_cast<uint64_t>(mapped), want);
                    }
                };
                ensureDyn(nodeIdx, req.regs[1] + len);
                int64_t rc = g_vfs.write(nodeIdx, req.regs[1],
                    victorios::types::Span<const uint8_t>(posixBuf->data, len));
                if (rc == kErrNoMem) {
                    ensureDyn(nodeIdx, req.regs[1] + len);
                    rc = g_vfs.write(nodeIdx, req.regs[1],
                        victorios::types::Span<const uint8_t>(posixBuf->data, len));
                }
                if (rc > 0LL) {
                    const int64_t now = vfsNowSec();
                    (void)g_vfs.futimens(nodeIdx, now, true, now, true, now);
                }
                rep.regs[0] = static_cast<uint64_t>(rc);
            }
            break;
        }
        case VfsOp::Close: {
            const int32_t nodeIdx = static_cast<int32_t>(req.regs[0]);
            if (Ext2OpenHandle* h = getExt2Handle(nodeIdx)) {
                if (h->refCount > 1U) {
                    --h->refCount;
                } else {
                    h->used = false;
                    h->inode = 0U;
                    h->refCount = 0U;
                }
                rep.regs[0] = 0ULL;
                break;
            }
            rep.regs[0] = static_cast<uint64_t>(g_vfs.closeNode(nodeIdx));
            reclaimClosedDynBuffers();
            break;
        }
        case VfsOp::AddRef: {
            const int32_t nodeIdx = static_cast<int32_t>(req.regs[0]);
            if (Ext2OpenHandle* h = getExt2Handle(nodeIdx)) {
                ++h->refCount;
                rep.regs[0] = 0ULL;
                break;
            }
            rep.regs[0] = static_cast<uint64_t>(g_vfs.addOpenRef(nodeIdx));
            break;
        }
        case VfsOp::Stat: {
            const victorios::types::StringView path = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            VfsStat st { };
            victorios::types::StringView extRel;
            const int64_t rc = (g_ext2Mounted && matchExt2Mount(path, extRel))
                ? g_ext2.stat(extRel, st)
                : g_vfs.stat(path, st);
            if (rc == 0LL)
                writeStatExtMeta(*posixBuf, st);
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = packStatMeta(st);
            rep.regs[2] = st.sizeBytes;
            rep.regs[3] = static_cast<uint64_t>(st.inode);
            break;
        }
        case VfsOp::Lstat: {
            const victorios::types::StringView path = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            VfsStat st { };
            victorios::types::StringView extRel;
            const int64_t rc = (g_ext2Mounted && matchExt2Mount(path, extRel))
                ? g_ext2.lstat(extRel, st)
                : g_vfs.lstat(path, st);
            if (rc == 0LL)
                writeStatExtMeta(*posixBuf, st);
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = packStatMeta(st);
            rep.regs[2] = st.sizeBytes;
            rep.regs[3] = static_cast<uint64_t>(st.inode);
            break;
        }
        case VfsOp::Fstat: {
            const int32_t nodeIdx = static_cast<int32_t>(req.regs[0]);
            VfsStat st { };
            const int64_t rc = [nodeIdx, &st]() -> int64_t {
                if (Ext2OpenHandle* h = getExt2Handle(nodeIdx))
                    return g_ext2.statInode(h->inode, st);
                return g_vfs.statNode(nodeIdx, st);
            }();
            if (rc == 0LL)
                writeStatExtMeta(*posixBuf, st);
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = packStatMeta(st);
            rep.regs[2] = st.sizeBytes;
            rep.regs[3] = static_cast<uint64_t>(st.inode);
            break;
        }
        case VfsOp::ReadDir: {
            const int32_t dirNodeIdx = static_cast<int32_t>(req.regs[0]);
            const size_t entryIndex = static_cast<size_t>(req.regs[1]);
            VfsStat st { };
            const int64_t rc = [dirNodeIdx, entryIndex, posixBuf, &st]() -> int64_t {
                if (Ext2OpenHandle* h = getExt2Handle(dirNodeIdx))
                    return g_ext2.readDir(h->inode, entryIndex, posixBuf->path, kIpcPathMax, st);
                return g_vfs.readDirEntry(dirNodeIdx, entryIndex, posixBuf->path, kIpcPathMax, st);
            }();
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = static_cast<uint64_t>(st.kind);
            rep.regs[2] = static_cast<uint64_t>(st.inode);
            break;
        }
        case VfsOp::ConsoleRead: {
            const size_t maxBytes = req.regs[0] < kIpcPayloadMax
                ? static_cast<size_t>(req.regs[0])
                : kIpcPayloadMax;
            IpcMessage dReq { };
            IpcMessage dRep { };
            dReq.label = static_cast<uint64_t>(DriverOp::ConsoleRead);
            dReq.regs[0] = static_cast<uint64_t>(maxBytes);
            if (sysIpcCall(2U, &dReq, &dRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrIo);
                break;
            }
            const int64_t got = static_cast<int64_t>(dRep.regs[0]);
            if (got > 0LL)
                copyBytes(posixBuf->data, drvBuf->data, static_cast<size_t>(got));
            rep.regs[0] = static_cast<uint64_t>(got);
            break;
        }
        case VfsOp::Mkdir: {
            const victorios::types::StringView path = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            victorios::types::StringView extRel;
            if (g_ext2Mounted && matchExt2Mount(path, extRel)) {
                if (extRel.size() == 1U) {
                    rep.regs[0] = static_cast<uint64_t>(kErrExist);
                } else {
                    const int64_t dacRc = ext2CheckParentWrite(extRel, callerCreds, nullptr);
                    rep.regs[0] = static_cast<uint64_t>(
                        dacRc != 0LL ? dacRc : g_ext2.mkdir(extRel));
                }
            } else {
                rep.regs[0] = static_cast<uint64_t>(g_vfs.mkdir(path, callerCreds));
            }
            break;
        }
        case VfsOp::Mkfifo: {
            const victorios::types::StringView path = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            victorios::types::StringView extRel;
            if (g_ext2Mounted && matchExt2Mount(path, extRel)) {
                rep.regs[0] = static_cast<uint64_t>(kErrPerm);
            } else {
                rep.regs[0] = static_cast<uint64_t>(
                    g_vfs.mkfifo(path, static_cast<uint32_t>(req.regs[1]), callerCreds));
            }
            break;
        }
        case VfsOp::GetPath: {
            const int32_t nodeIdx = static_cast<int32_t>(req.regs[0]);
            if (Ext2OpenHandle* h = getExt2Handle(nodeIdx)) {
                size_t len = 0U;
                while (len + 1U < kIpcPathMax && h->path[len] != '\0') {
                    posixBuf->path[len] = h->path[len];
                    ++len;
                }
                posixBuf->path[len] = '\0';
                rep.regs[0] = static_cast<uint64_t>(len);
                break;
            }
            const int64_t rc = g_vfs.nodePath(nodeIdx, posixBuf->path, kIpcPathMax);
            rep.regs[0] = static_cast<uint64_t>(rc);
            break;
        }
        case VfsOp::Unlink: {
            const victorios::types::StringView path = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            victorios::types::StringView extRel;
            if (g_ext2Mounted && matchExt2Mount(path, extRel)) {
                if (extRel.size() == 1U) {
                    rep.regs[0] = static_cast<uint64_t>(kErrBusy);
                } else {
                    VfsStat child { };
                    const int64_t statRc = g_ext2.lstat(extRel, child);
                    const int64_t dacRc = statRc != 0LL
                        ? statRc
                        : ext2CheckParentWrite(extRel, callerCreds, &child);
                    rep.regs[0] = static_cast<uint64_t>(
                        dacRc != 0LL ? dacRc : g_ext2.unlink(extRel));
                }
            } else {
                rep.regs[0] = static_cast<uint64_t>(g_vfs.unlink(path, callerCreds));
                reclaimClosedDynBuffers();
            }
            break;
        }
        case VfsOp::Symlink: {
            const victorios::types::StringView target = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            const victorios::types::StringView linkPath = readDataPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[1]));
            victorios::types::StringView extRel;
            if (g_ext2Mounted && matchExt2Mount(linkPath, extRel)) {
                if (extRel.size() == 1U) {
                    rep.regs[0] = static_cast<uint64_t>(kErrExist);
                } else {
                    const int64_t dacRc = ext2CheckParentWrite(extRel, callerCreds, nullptr);
                    rep.regs[0] = static_cast<uint64_t>(
                        dacRc != 0LL ? dacRc : g_ext2.symlink(target, extRel));
                }
            } else {
                rep.regs[0] = static_cast<uint64_t>(g_vfs.symlink(target, linkPath, callerCreds));
            }
            break;
        }
        case VfsOp::Readlink: {
            const victorios::types::StringView path = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            const size_t cap = req.regs[1] < kIpcPayloadMax
                ? static_cast<size_t>(req.regs[1])
                : kIpcPayloadMax;
            victorios::types::StringView extRel;
            if (g_ext2Mounted && matchExt2Mount(path, extRel)) {
                rep.regs[0] = static_cast<uint64_t>(
                    g_ext2.readlink(extRel, reinterpret_cast<char*>(posixBuf->data), cap));
            } else {
                rep.regs[0] = static_cast<uint64_t>(
                    g_vfs.readlink(path, reinterpret_cast<char*>(posixBuf->data), cap));
            }
            break;
        }
        case VfsOp::Rename: {
            const victorios::types::StringView oldPath = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            const victorios::types::StringView newPath = readDataPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[1]));
            victorios::types::StringView extOld;
            victorios::types::StringView extNew;
            const bool oldExt = g_ext2Mounted && matchExt2Mount(oldPath, extOld);
            const bool newExt = g_ext2Mounted && matchExt2Mount(newPath, extNew);
            if (oldExt != newExt) {
                rep.regs[0] = static_cast<uint64_t>(kErrXDev);
            } else if (oldExt) {
                VfsStat oldChild { };
                VfsStat newChild { };
                const int64_t oldStatRc = g_ext2.lstat(extOld, oldChild);
                const bool newExists = g_ext2.lstat(extNew, newChild) == 0LL;
                int64_t dacRc = oldStatRc != 0LL ? oldStatRc
                                                 : ext2CheckParentWrite(extOld, callerCreds, &oldChild);
                if (dacRc == 0LL) {
                    dacRc = ext2CheckParentWrite(
                        extNew, callerCreds, newExists ? &newChild : nullptr);
                }
                rep.regs[0] = static_cast<uint64_t>(
                    dacRc != 0LL ? dacRc : g_ext2.rename(extOld, extNew));
            } else {
                rep.regs[0] = static_cast<uint64_t>(g_vfs.rename(oldPath, newPath, callerCreds));
                reclaimClosedDynBuffers();
            }
            break;
        }
        case VfsOp::Rmdir: {
            const victorios::types::StringView path = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            victorios::types::StringView extRel;
            if (g_ext2Mounted && matchExt2Mount(path, extRel)) {
                if (extRel.size() == 1U) {
                    rep.regs[0] = static_cast<uint64_t>(kErrBusy);
                } else {
                    VfsStat child { };
                    const int64_t statRc = g_ext2.lstat(extRel, child);
                    const int64_t dacRc = statRc != 0LL
                        ? statRc
                        : ext2CheckParentWrite(extRel, callerCreds, &child);
                    rep.regs[0] = static_cast<uint64_t>(
                        dacRc != 0LL ? dacRc : g_ext2.rmdir(extRel));
                }
            } else {
                rep.regs[0] = static_cast<uint64_t>(g_vfs.rmdir(path, callerCreds));
            }
            break;
        }
        case VfsOp::Chmod: {
            const victorios::types::StringView path = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            victorios::types::StringView extRel;
            if (g_ext2Mounted && matchExt2Mount(path, extRel)) {
                VfsStat st { };
                const int64_t statRc = g_ext2.stat(extRel, st);
                const int64_t dacRc = statRc != 0LL ? statRc : ext2CheckOwner(st, callerCreds);
                rep.regs[0] = static_cast<uint64_t>(dacRc != 0LL
                        ? dacRc
                        : g_ext2.chmod(extRel, static_cast<uint32_t>(req.regs[1])));
            } else {
                rep.regs[0] = static_cast<uint64_t>(
                    g_vfs.chmod(path, static_cast<uint32_t>(req.regs[1]), callerCreds));
            }
            break;
        }
        case VfsOp::Fchmod: {
            const int32_t nodeIdx = static_cast<int32_t>(req.regs[0]);
            if (Ext2OpenHandle* h = getExt2Handle(nodeIdx)) {
                VfsStat st { };
                const int64_t statRc = g_ext2.statInode(h->inode, st);
                const int64_t dacRc = statRc != 0LL ? statRc : ext2CheckOwner(st, callerCreds);
                rep.regs[0] = static_cast<uint64_t>(dacRc != 0LL
                        ? dacRc
                        : g_ext2.chmodInode(h->inode, static_cast<uint32_t>(req.regs[1])));
                break;
            }
            rep.regs[0] = static_cast<uint64_t>(
                g_vfs.fchmod(nodeIdx, static_cast<uint32_t>(req.regs[1]), callerCreds));
            break;
        }
        case VfsOp::Truncate: {
            const int32_t nodeIdx = static_cast<int32_t>(req.regs[0]);
            if (Ext2OpenHandle* h = getExt2Handle(nodeIdx)) {
                VfsStat st { };
                const int64_t statRc = g_ext2.statInode(h->inode, st);
                const int64_t dacRc = statRc != 0LL
                    ? statRc
                    : (victorios::sys::checkFileAccess(callerCreds, st.mode, st.uid, st.gid,
                           victorios::sys::kAccessWrite)
                              ? 0LL
                              : kErrPermission);
                rep.regs[0] = static_cast<uint64_t>(dacRc != 0LL
                        ? dacRc
                        : g_ext2.truncateInode(h->inode, req.regs[1]));
                break;
            }
            int64_t rc = g_vfs.truncateNode(nodeIdx, req.regs[1], callerCreds);
            if (rc == kErrNoMem && nodeIdx >= 0
                && static_cast<size_t>(nodeIdx) < kMaxVfsNodes
                && req.regs[1] <= kMaxDynamicVfsFileBytes
                && g_dynBuffers[static_cast<size_t>(nodeIdx)].ptr == nullptr) {
                const int64_t mapped = sysVmMap(0ULL, kMaxDynamicVfsFileBytes, 3ULL);
                if (mapped > 0LL) {
                    auto* dynPtr = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(mapped));
                    if (g_vfs.attachDynamicBuffer(nodeIdx, dynPtr, kMaxDynamicVfsFileBytes)) {
                        g_dynBuffers[static_cast<size_t>(nodeIdx)] = DynBufferSlot {
                            dynPtr, kMaxDynamicVfsFileBytes
                        };
                        rc = g_vfs.truncateNode(nodeIdx, req.regs[1], callerCreds);
                    } else {
                        (void)sysVmUnmap(static_cast<uint64_t>(mapped), kMaxDynamicVfsFileBytes);
                    }
                }
            }
            rep.regs[0] = static_cast<uint64_t>(rc);
            break;
        }
        case VfsOp::Link: {
            const victorios::types::StringView oldPath = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            const victorios::types::StringView newPath = readDataPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[1]));
            victorios::types::StringView extOld;
            victorios::types::StringView extNew;
            const bool oldExt = g_ext2Mounted && matchExt2Mount(oldPath, extOld);
            const bool newExt = g_ext2Mounted && matchExt2Mount(newPath, extNew);
            if (oldExt != newExt)
                rep.regs[0] = static_cast<uint64_t>(kErrXDev);
            else if (oldExt) {
                const int64_t dacRc = ext2CheckParentWrite(extNew, callerCreds, nullptr);
                rep.regs[0] = static_cast<uint64_t>(
                    dacRc != 0LL ? dacRc : g_ext2.link(extOld, extNew));
            } else {
                rep.regs[0] = static_cast<uint64_t>(g_vfs.link(oldPath, newPath, callerCreds));
            }
            break;
        }
        case VfsOp::PipeCreate: {
            int32_t pipeIdx = -1;
            const int64_t rc = g_vfs.createPipe(pipeIdx);
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(pipeIdx));
            break;
        }
        case VfsOp::PipeRead: {
            const int32_t pipeIdx = static_cast<int32_t>(req.regs[0]);
            const size_t maxBytes = req.regs[1] < kIpcPayloadMax
                ? static_cast<size_t>(req.regs[1])
                : kIpcPayloadMax;
            rep.regs[0] = static_cast<uint64_t>(
                g_vfs.pipeRead(pipeIdx, victorios::types::Span<uint8_t>(posixBuf->data, maxBytes)));
            rep.regs[1] = g_vfs.pipeHasWriters(pipeIdx) ? 1ULL : 0ULL;
            break;
        }
        case VfsOp::PipeRef: {
            const int32_t pipeIdx = static_cast<int32_t>(req.regs[0]);
            const bool isWriteEnd = (req.regs[1] != 0ULL);
            rep.regs[0] = static_cast<uint64_t>(g_vfs.pipeAddRef(pipeIdx, isWriteEnd));
            break;
        }
        case VfsOp::PipeWrite: {
            const int32_t pipeIdx = static_cast<int32_t>(req.regs[0]);
            const size_t len = req.regs[1] < kIpcPayloadMax
                ? static_cast<size_t>(req.regs[1])
                : kIpcPayloadMax;
            rep.regs[0] = static_cast<uint64_t>(
                g_vfs.pipeWrite(pipeIdx, victorios::types::Span<const uint8_t>(posixBuf->data, len)));
            break;
        }
        case VfsOp::PipeClose: {
            const int32_t pipeIdx = static_cast<int32_t>(req.regs[0]);
            const bool isWriteEnd = (req.regs[1] != 0ULL);
            rep.regs[0] = static_cast<uint64_t>(
                isWriteEnd ? g_vfs.pipeCloseWriter(pipeIdx) : g_vfs.pipeCloseReader(pipeIdx));
            break;
        }
        case VfsOp::PipePoll: {
            const int32_t pipeIdx = static_cast<int32_t>(req.regs[0]);
            const bool isWriteEnd = (req.regs[1] != 0ULL);
            uint32_t events = 0U;
            const int64_t rc = g_vfs.pipePoll(pipeIdx, isWriteEnd, events);
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = static_cast<uint64_t>(events);
            break;
        }
        case VfsOp::Sync: {
            if (g_ext2Mounted)
                rep.regs[0] = g_ext2.sync() ? 0ULL : static_cast<uint64_t>(kErrIo);
            else
                rep.regs[0] = 0ULL;
            break;
        }
        case VfsOp::StatFs: {
            const bool byPath = (req.regs[0] != 0ULL);
            bool useExt2 = false;
            if (g_ext2Mounted) {
                if (byPath) {
                    const victorios::types::StringView p = readPathFromBuffer(
                        *posixBuf, static_cast<size_t>(req.regs[1]));
                    victorios::types::StringView extRel;
                    useExt2 = matchExt2Mount(p, extRel);
                } else {
                    useExt2 = (getExt2Handle(static_cast<int32_t>(req.regs[2])) != nullptr);
                }
            }
            Ext2StatFs sfs { };
            int64_t rc = 0LL;
            if (useExt2) {
                rc = g_ext2.statFs(sfs);
            } else {
                if (byPath) {
                    const victorios::types::StringView p = readPathFromBuffer(
                        *posixBuf, static_cast<size_t>(req.regs[1]));
                    VfsStat st { };
                    rc = g_vfs.stat(p, st);
                } else if (static_cast<int32_t>(req.regs[2]) >= 0) {
                    VfsStat st { };
                    rc = g_vfs.statNode(static_cast<int32_t>(req.regs[2]), st);
                }
                sfs.blockSize = 4096U;
                sfs.totalBlocks = 512ULL;
                sfs.freeBlocks = 256ULL;
                sfs.totalInodes = kMaxVfsNodes;
                sfs.freeInodes = 256ULL;
            }
            if (rc == 0LL) {
                const auto* src = reinterpret_cast<const uint8_t*>(&sfs);
                copyBytes(posixBuf->data, src, sizeof(sfs));
            }
            rep.regs[0] = static_cast<uint64_t>(rc);
            break;
        }
        case VfsOp::RtcRead: {
            IpcMessage dReq { };
            IpcMessage dRep { };
            dReq.label = static_cast<uint64_t>(DriverOp::RtcRead);
            if (sysIpcCall(2U, &dReq, &dRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrIo);
                break;
            }
            if (static_cast<int64_t>(dRep.regs[0]) == 0LL)
                copyBytes(posixBuf->data, drvBuf->data, sizeof(victorios::hal::RtcDateTime));
            rep.regs[0] = dRep.regs[0];
            rep.regs[1] = dRep.regs[1];
            break;
        }
        case VfsOp::RtcWrite: {
            copyBytes(drvBuf->data, posixBuf->data, sizeof(victorios::hal::RtcDateTime));
            IpcMessage dReq { };
            IpcMessage dRep { };
            dReq.label = static_cast<uint64_t>(DriverOp::RtcWrite);
            if (sysIpcCall(2U, &dReq, &dRep) != 0LL) {
                rep.regs[0] = static_cast<uint64_t>(kErrIo);
                break;
            }
            rep.regs[0] = dRep.regs[0];
            break;
        }
        case VfsOp::Chown: {
            const victorios::types::StringView path = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            const uint32_t uid = static_cast<uint32_t>(req.regs[1]);
            const uint32_t gid = static_cast<uint32_t>(req.regs[2]);
            const bool followFinal = (req.regs[3] != 0ULL);
            victorios::types::StringView extRel;
            if (g_ext2Mounted && matchExt2Mount(path, extRel)) {
                VfsStat st { };
                const int64_t statRc = followFinal ? g_ext2.stat(extRel, st) : g_ext2.lstat(extRel, st);
                int64_t dacRc = statRc;
                if (dacRc == 0LL) {
                    if (uid != victorios::sys::kNoId && !callerCreds.isRoot())
                        dacRc = kErrPerm;
                    else if (gid != victorios::sys::kNoId && !callerCreds.isRoot()
                        && (callerCreds.euid != st.uid || !callerCreds.inGroup(gid)))
                        dacRc = kErrPerm;
                }
                rep.regs[0] = static_cast<uint64_t>(dacRc != 0LL
                        ? dacRc
                        : g_ext2.chown(extRel, uid, gid, followFinal));
            } else {
                rep.regs[0] = static_cast<uint64_t>(
                    g_vfs.chown(path, uid, gid, followFinal, callerCreds));
            }
            break;
        }
        case VfsOp::Fchown: {
            const int32_t nodeIdx = static_cast<int32_t>(req.regs[0]);
            const uint32_t uid = static_cast<uint32_t>(req.regs[1]);
            const uint32_t gid = static_cast<uint32_t>(req.regs[2]);
            if (Ext2OpenHandle* h = getExt2Handle(nodeIdx)) {
                VfsStat st { };
                const int64_t statRc = g_ext2.statInode(h->inode, st);
                int64_t dacRc = statRc;
                if (dacRc == 0LL) {
                    if (uid != victorios::sys::kNoId && !callerCreds.isRoot())
                        dacRc = kErrPerm;
                    else if (gid != victorios::sys::kNoId && !callerCreds.isRoot()
                        && (callerCreds.euid != st.uid || !callerCreds.inGroup(gid)))
                        dacRc = kErrPerm;
                }
                rep.regs[0] = static_cast<uint64_t>(dacRc != 0LL
                        ? dacRc
                        : g_ext2.chownInode(h->inode, uid, gid));
                break;
            }
            rep.regs[0] = static_cast<uint64_t>(g_vfs.fchown(nodeIdx, uid, gid, callerCreds));
            break;
        }
        case VfsOp::Utimens: {
            const victorios::types::StringView path = readPathFromBuffer(*posixBuf,
                static_cast<size_t>(req.regs[0]));
            const uint64_t flags = req.regs[1];
            const bool updateAtime = (flags & 1ULL) != 0ULL;
            const bool updateMtime = (flags & 2ULL) != 0ULL;
            const bool followFinal = (flags & 4ULL) != 0ULL;
            UtimensPayload payload { };
            copyBytes(reinterpret_cast<uint8_t*>(&payload), posixBuf->data, sizeof(payload));
            victorios::types::StringView extRel;
            if (g_ext2Mounted && matchExt2Mount(path, extRel)) {
                VfsStat st { };
                const int64_t statRc = followFinal ? g_ext2.stat(extRel, st) : g_ext2.lstat(extRel, st);
                const int64_t dacRc = statRc != 0LL
                    ? statRc
                    : (callerCreds.isRoot() || callerCreds.euid == st.uid
                                  || victorios::sys::checkFileAccess(callerCreds, st.mode, st.uid, st.gid,
                                      victorios::sys::kAccessWrite)
                              ? 0LL
                              : kErrPermission);
                rep.regs[0] = static_cast<uint64_t>(dacRc != 0LL
                        ? dacRc
                        : g_ext2.utimens(extRel, payload.atimeSec, updateAtime, payload.mtimeSec,
                              updateMtime, payload.ctimeSec, followFinal));
            } else {
                rep.regs[0] = static_cast<uint64_t>(g_vfs.utimens(path, payload.atimeSec,
                    updateAtime, payload.mtimeSec, updateMtime, payload.ctimeSec, followFinal,
                    callerCreds));
            }
            break;
        }
        case VfsOp::Futimens: {
            const int32_t nodeIdx = static_cast<int32_t>(req.regs[0]);
            const uint64_t flags = req.regs[1];
            const bool updateAtime = (flags & 1ULL) != 0ULL;
            const bool updateMtime = (flags & 2ULL) != 0ULL;
            UtimensPayload payload { };
            copyBytes(reinterpret_cast<uint8_t*>(&payload), posixBuf->data, sizeof(payload));
            if (Ext2OpenHandle* h = getExt2Handle(nodeIdx)) {
                VfsStat st { };
                const int64_t statRc = g_ext2.statInode(h->inode, st);
                const int64_t dacRc = statRc != 0LL
                    ? statRc
                    : (callerCreds.isRoot() || callerCreds.euid == st.uid
                                  || victorios::sys::checkFileAccess(callerCreds, st.mode, st.uid, st.gid,
                                      victorios::sys::kAccessWrite)
                              ? 0LL
                              : kErrPermission);
                rep.regs[0] = static_cast<uint64_t>(dacRc != 0LL
                        ? dacRc
                        : g_ext2.utimensInode(h->inode, payload.atimeSec, updateAtime,
                              payload.mtimeSec, updateMtime, payload.ctimeSec));
                break;
            }
            rep.regs[0] = static_cast<uint64_t>(g_vfs.futimens(nodeIdx, payload.atimeSec,
                updateAtime, payload.mtimeSec, updateMtime, payload.ctimeSec, callerCreds));
            break;
        }
        case VfsOp::Shutdown: {
            if (g_ext2Mounted)
                (void)g_ext2.sync();
            IpcMessage bReq { };
            IpcMessage bRep { };
            bReq.label = static_cast<uint64_t>(BlkOp::Shutdown);
            (void)sysIpcCall(5U, &bReq, &bRep);
            IpcMessage dReq { };
            IpcMessage dRep { };
            dReq.label = static_cast<uint64_t>(DriverOp::Shutdown);
            (void)sysIpcCall(2U, &dReq, &dRep);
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
            sysExit(4LL);
    }
}
