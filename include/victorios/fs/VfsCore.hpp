#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/Pipe.hpp"
#include "victorios/fs/TarArchive.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::fs {

/// @brief Maximum concurrent files, directories, and device nodes inside VfsCore.
inline constexpr size_t kMaxVfsNodes = 512U;

/// @brief Maximum byte length of a normalised Virtual File System (VFS) path including null terminator.
inline constexpr size_t kMaxVfsPathLen = 256U;

/// @brief Maximum byte capacity stored per inline regular file in VfsCore.
inline constexpr size_t kMaxInlineFileBytes = 4096U;

/// @brief Maximum concurrent POSIX pipe buffers managed by VfsCore.
inline constexpr size_t kMaxVfsPipes = 32U;

/// @brief Open flag selecting read-only file access.
inline constexpr uint32_t kOpenReadOnly = 0U;

/// @brief Open flag selecting write-only file access.
inline constexpr uint32_t kOpenWriteOnly = 1U;

/// @brief Open flag selecting read-write file access.
inline constexpr uint32_t kOpenReadWrite = 2U;

/// @brief Open flag authorising creation of a missing regular file.
inline constexpr uint32_t kOpenCreate = 0x40U;

/// @brief Open flag failing with `EEXIST` when combined with `kOpenCreate` on an existing path.
inline constexpr uint32_t kOpenExcl = 0x80U;

/// @brief Open flag truncating an existing writable file to zero bytes.
inline constexpr uint32_t kOpenTrunc = 0x200U;

/// @brief Open flag appending writes to the current end of file.
inline constexpr uint32_t kOpenAppend = 0x400U;

/// @brief Open flag requesting non-blocking pipe or device access.
inline constexpr uint32_t kOpenNonBlock = 0x800U;

/// @brief Open flag authorising opening a directory handle for reading entries.
inline constexpr uint32_t kOpenDirectory = 0x10000U;

/// @brief Classification of special character device nodes inside VfsCore.
enum class DeviceKind : uint8_t {
    /// @brief Regular file, directory, or symlink without special device semantics.
    None = 0U,
    /// @brief Serial terminal console device (`/dev/console`).
    Console = 1U,
    /// @brief Bit-bucket sink returning End-Of-File (EOF) on read (`/dev/null`).
    Null = 2U,
    /// @brief Zero-byte stream device (`/dev/zero`).
    Zero = 3U,
    /// @brief Hardware Complementary Metal-Oxide-Semiconductor (`CMOS`) Real-Time Clock (`RTC`) device (`/dev/rtc`,
    /// `/dev/rtc0`).
    Rtc = 4U,
    /// @brief Pseudo-Terminal (`PTY`) master multiplexor device (`/dev/ptmx`).
    Ptmx = 5U
};

/// @brief Classification of entries managed inside VfsCore.
enum class NodeKind : uint8_t {
    /// @brief Free node slot containing no path or data.
    Unused = 0U,
    /// @brief Regular in-memory or Tape Archive (TAR)-backed byte file.
    File = 1U,
    /// @brief Virtual directory containing child paths.
    Directory = 2U,
    /// @brief Character device node such as /dev/console.
    CharDevice = 3U,
    /// @brief Symbolic link redirecting lookups to another normalised path.
    Symlink = 4U,
    /// @brief Named First-In-First-Out (FIFO) pipe node.
    Fifo = 5U
};

/// @brief Device identifier reported for the ramdisk `VfsCore` mount.
inline constexpr uint32_t kVfsRamdiskDev = 1U;

/// @brief Device identifier reported for the `ext2` mount at `/mnt`.
inline constexpr uint32_t kExt2Dev = 2U;

/// @brief Metadata summary returned by VfsCore::stat.
struct VfsStat {
    /// @brief Node classification kind.
    NodeKind kind { NodeKind::Unused };
    /// @brief Character device sub-kind when kind equals `NodeKind::CharDevice`.
    DeviceKind deviceKind { DeviceKind::None };
    /// @brief Unix permission and special mode bits (`07777`).
    uint32_t mode { 0x1A4U };
    /// @brief Owner user identifier (`uid`).
    uint32_t uid { 0U };
    /// @brief Owner group identifier (`gid`).
    uint32_t gid { 0U };
    /// @brief Last access timestamp in seconds since the `POSIX` epoch.
    int64_t atimeSec { 0LL };
    /// @brief Last modification timestamp in seconds since the `POSIX` epoch.
    int64_t mtimeSec { 0LL };
    /// @brief Last status change timestamp in seconds since the `POSIX` epoch.
    int64_t ctimeSec { 0LL };
    /// @brief Current byte length for regular files.
    uint64_t sizeBytes { 0ULL };
    /// @brief One-based inode identifier shared by all hard links of one file.
    uint32_t inode { 0U };
    /// @brief Device identifier (`st_dev`) of the owning mount.
    uint32_t dev { kVfsRamdiskDev };
    /// @brief Count of directory entries referencing the backing inode (`st_nlink`).
    uint32_t nlink { 1U };
};

/// @brief Timestamp update parameters for `utimens()` and `futimens()` operations.
struct UtimensSpec {
    /// @brief New access timestamp in seconds since the `POSIX` epoch.
    int64_t atimeSec { 0LL };
    /// @brief True to write `atimeSec`, or false to preserve access time.
    bool updateAtime { false };
    /// @brief New modification timestamp in seconds since the `POSIX` epoch.
    int64_t mtimeSec { 0LL };
    /// @brief True to write `mtimeSec`, or false to preserve modification time.
    bool updateMtime { false };
    /// @brief Status change timestamp applied when updating either time.
    int64_t ctimeSec { 0LL };
};

/// @brief Fixed-capacity Virtual File System tree with TAR mounting and POSIX pipes.
class VfsCore {
public:
    /// @brief Construct an uninitialized VfsCore instance.
    constexpr VfsCore() noexcept = default;

    /// @brief Normalise rawPath by collapsing slashes and resolving "." and ".." segments.
    /// @param rawPath Input absolute or relative POSIX path string.
    /// @param outBuf Destination character buffer receiving the canonical null-terminated path.
    /// @param outCap Byte capacity of outBuf (must be >= 2).
    /// @param outLen Output length of the normalised path excluding null byte.
    /// @return True when rawPath normalised cleanly within outCap.
    static bool normalizePath(
        victorios::types::StringView rawPath, char* outBuf, size_t outCap, size_t& outLen) noexcept
    {
        if (rawPath.empty() || (outBuf == nullptr) || (outCap < 2U))
            return false;

        size_t pos    = 0U;
        outBuf[0]     = '/';
        size_t cursor = 1U;
        victorios::types::StringView seg { };
        while (nextPathSegment(rawPath, pos, seg)) {
            if (viewsEqual(seg, "."))
                continue;
            if (viewsEqual(seg, "..")) {
                popPathSegment(outBuf, cursor);
                continue;
            }
            if (!appendPathSegment(outBuf, outCap, cursor, seg))
                return false;
        }

        outBuf[cursor] = '\0';
        outLen         = cursor;
        return true;
    }

    /// @brief Resolve rawPath relative to cwd into a canonical null-terminated path.
    /// @param cwd Current working directory starting with '/'.
    /// @param rawPath Input absolute or relative POSIX path.
    /// @param outBuf Destination character buffer.
    /// @param outCap Byte capacity of outBuf.
    /// @param outLen Output length of the normalised path excluding null byte.
    /// @return True when resolution succeeded within outCap.
    static bool resolvePath(victorios::types::StringView cwd, victorios::types::StringView rawPath, char* outBuf,
        size_t outCap, size_t& outLen) noexcept
    {
        if (rawPath.empty())
            return false;
        if (rawPath[0] == '/')
            return normalizePath(rawPath, outBuf, outCap, outLen);

        char joined[kMaxVfsPathLen] { };
        size_t pos = 0U;
        if (cwd.empty() || (cwd[0] != '/')) {
            joined[pos++] = '/';
        } else {
            if (cwd.size() >= sizeof(joined))
                return false;
            for (size_t i = 0U; i < cwd.size(); ++i)
                joined[pos++] = cwd[i];
        }
        if ((pos > 0U) && (joined[pos - 1U] != '/')) {
            if (pos + 1U >= sizeof(joined))
                return false;
            joined[pos++] = '/';
        }
        if (pos + rawPath.size() >= sizeof(joined))
            return false;
        for (size_t i = 0U; i < rawPath.size(); ++i)
            joined[pos++] = rawPath[i];

        return normalizePath(victorios::types::StringView(joined, pos), outBuf, outCap, outLen);
    }

    /// @brief Initialise root directories and `/dev/console`, `/dev/null`, and `/dev/zero` devices.
    void initialize() noexcept
    {
        for (size_t i = 0U; i < kMaxVfsNodes; ++i)
            clearNode(m_nodes[i]);
        for (size_t i = 0U; i < kMaxVfsPipes; ++i)
            m_pipes[i].reset();
        m_chrootDir[0] = '/';
        m_chrootDir[1] = '\0';
        m_chrootLen    = 1U;

        (void)createNodeRaw("/", NodeKind::Directory, false, 0x1EDU);
        (void)createNodeRaw("/dev", NodeKind::Directory, false, 0x1EDU);
        const int32_t conIdx = createNodeRaw("/dev/console", NodeKind::CharDevice, false, 0x1B6U);
        if (conIdx >= 0)
            m_nodes[static_cast<size_t>(conIdx)].deviceKind = DeviceKind::Console;
        const int32_t nullIdx = createNodeRaw("/dev/null", NodeKind::CharDevice, false, 0x1B6U);
        if (nullIdx >= 0)
            m_nodes[static_cast<size_t>(nullIdx)].deviceKind = DeviceKind::Null;
        const int32_t zeroIdx = createNodeRaw("/dev/zero", NodeKind::CharDevice, false, 0x1B6U);
        if (zeroIdx >= 0)
            m_nodes[static_cast<size_t>(zeroIdx)].deviceKind = DeviceKind::Zero;
        const int32_t rtc0Idx = createNodeRaw("/dev/rtc0", NodeKind::CharDevice, false, 0x1A4U);
        if (rtc0Idx >= 0)
            m_nodes[static_cast<size_t>(rtc0Idx)].deviceKind = DeviceKind::Rtc;
        const int32_t rtcIdx = createNodeRaw("/dev/rtc", NodeKind::CharDevice, false, 0x1A4U);
        if (rtcIdx >= 0)
            m_nodes[static_cast<size_t>(rtcIdx)].deviceKind = DeviceKind::Rtc;
        const int32_t ptmxIdx = createNodeRaw("/dev/ptmx", NodeKind::CharDevice, false, 0x1B6U);
        if (ptmxIdx >= 0)
            m_nodes[static_cast<size_t>(ptmxIdx)].deviceKind = DeviceKind::Ptmx;
        (void)createNodeRaw("/dev/pts", NodeKind::Directory, false, 0x1EDU);
        (void)createNodeRaw("/etc", NodeKind::Directory, false, 0x1EDU);
        (void)createNodeRaw("/bin", NodeKind::Directory, false, 0x1EDU);
        (void)createNodeRaw("/tmp", NodeKind::Directory, false, 0x1FFU | victorios::sys::kModeSticky);
        (void)createNodeRaw("/root", NodeKind::Directory, false, 0x1EDU);
        (void)createNodeRaw("/proc", NodeKind::Directory, false, 0x16DU);
        (void)createNodeRaw("/usr", NodeKind::Directory, false, 0x1EDU);
        (void)createNodeRaw("/usr/lib", NodeKind::Directory, false, 0x1EDU);
        (void)createNodeRaw("/usr/lib/locale", NodeKind::Directory, false, 0x1EDU);
    }

    /// @brief Configure the active `chroot` root directory confining symlink expansion.
    /// @param rootDir Absolute jail root path; empty or invalid input resets to `"/"`.
    void setChrootDir(victorios::types::StringView rootDir) noexcept
    {
        char norm[kMaxVfsPathLen] { };
        size_t normLen = 0U;
        if (rootDir.empty() || !normalizePath(rootDir, norm, sizeof(norm), normLen)) {
            m_chrootDir[0] = '/';
            m_chrootDir[1] = '\0';
            m_chrootLen    = 1U;
            return;
        }
        for (size_t i = 0U; i <= normLen; ++i)
            m_chrootDir[i] = norm[i];
        m_chrootLen = normLen;
    }

    /// @brief Check whether a normalised path lies inside the active `chroot` jail.
    /// @param path Normalised absolute path.
    /// @return True when no jail is active or `path` is within `m_chrootDir`.
    bool isPathWithinChroot(victorios::types::StringView path) const noexcept
    {
        if (m_chrootLen <= 1U)
            return true;
        if (path.size() < m_chrootLen)
            return false;
        for (size_t i = 0U; i < m_chrootLen; ++i) {
            if (path[i] != m_chrootDir[i])
                return false;
        }
        return (path.size() == m_chrootLen) || (path[m_chrootLen] == '/');
    }

    /// @brief Compare two StringView slices for exact byte equality.
    /// @param a First string slice.
    /// @param b Second string slice.
    /// @return True when length and bytes match.
    static constexpr bool viewsEqual(victorios::types::StringView a, victorios::types::StringView b) noexcept
    {
        if (a.size() != b.size())
            return false;
        for (size_t i = 0U; i < a.size(); ++i) {
            if (a[i] != b[i])
                return false;
        }
        return true;
    }

    /// @brief Return true when a Tape Archive (TAR) file holds a mutable system account database.
    /// @param path Normalised absolute file path inside the Virtual File System (VFS).
    /// @return True for `/etc/passwd`, `/etc/group`, `/etc/shells`, `/etc/shadow`, and `/etc/gshadow`.
    static constexpr bool isWritableSystemDb(victorios::types::StringView path) noexcept
    {
        return viewsEqual(path, "/etc/passwd") || viewsEqual(path, "/etc/group") || viewsEqual(path, "/etc/shells")
            || viewsEqual(path, "/etc/shadow") || viewsEqual(path, "/etc/gshadow");
    }

    /// @brief Populate read-only nodes from an in-memory Uniform Standard Tape Archive (USTAR) image.
    /// @param archive Full TAR image byte span.
    /// @return Count of files and directories imported into VfsCore.
    size_t mountTarArchive(victorios::types::Span<const uint8_t> archive) noexcept
    {
        size_t imported = 0U;
        (void)TarArchive::forEachEntry(archive, [&](const TarEntryView& entry) {
            if (importTarEntry(entry))
                ++imported;
        });
        return imported;
    }

    /// @brief Open an existing path or create a new writable regular file when kOpenCreate is set.
    /// @param rawPath Input POSIX path to open.
    /// @param flags Access mode and creation bits.
    /// @param outNodeIdx Output VFS node index on success.
    /// @param mode Unix permission mode bits applied when creating a new file.
    /// @param creds Caller credentials used for `DAC` checks.
    /// @return Zero on success, or a negative errno code.
    int64_t open(victorios::types::StringView rawPath, uint32_t flags, int32_t& outNodeIdx, uint32_t mode = 0x1A4U,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t existing   = -1;
        ResolvedPathOut out { resolved, sizeof(resolved), resolvedLen, existing };
        const int64_t resErr = resolvePathWithSymlinks(rawPath, true, out);
        if ((resErr == victorios::abi::kErrLoop) || (resErr == victorios::abi::kErrInvalidArg))
            return resErr;

        const victorios::types::StringView pathView(resolved, resolvedLen);
        if (existing >= 0)
            return openExistingNode(existing, pathView, flags, outNodeIdx, creds);

        if ((flags & kOpenCreate) == 0U)
            return resErr == victorios::abi::kErrNotDir ? victorios::abi::kErrNotDir : victorios::abi::kErrNoEnt;

        const int64_t parentErr = checkParentCreate(pathView, creds);
        if (parentErr != 0LL)
            return parentErr;

        const int32_t created = createNodeRaw(pathView, NodeKind::File, false, mode & 0xFFFU);
        if (created < 0)
            return victorios::abi::kErrNoMem;

        m_nodes[static_cast<size_t>(created)].uid          = creds.euid;
        m_nodes[static_cast<size_t>(created)].gid          = creds.egid;
        m_nodes[static_cast<size_t>(created)].openRefCount = 1U;
        m_nodes[static_cast<size_t>(created)].dataOpenRefs = 1U;
        outNodeIdx                                         = created;
        return 0LL;
    }

    /// @brief Check `access()`-style permissions on a path for the given credentials.
    /// @param rawPath Input POSIX path string.
    /// @param creds Caller credentials used for the check.
    /// @param accessMask Bitmask of `kAccessRead`, `kAccessWrite`, and `kAccessExec`.
    /// @param followFinal True to follow a trailing symbolic link, or false for `lstat` semantics.
    /// @return Zero when permitted, or negative errno (`kErrNoEnt`, `kErrPermission`).
    int64_t access(victorios::types::StringView rawPath, const victorios::sys::ProcessCredentials& creds,
        uint32_t accessMask, bool followFinal = true) const noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t idx        = -1;
        ResolvedPathOut out { resolved, sizeof(resolved), resolvedLen, idx };
        const int64_t err = resolvePathWithSymlinks(rawPath, followFinal, out);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(victorios::types::StringView(resolved, resolvedLen), creds);
        if (searchErr != 0LL)
            return searchErr;
        const VfsNode& owner = m_nodes[static_cast<size_t>(ownerIndexOf(idx))];
        if (!victorios::sys::checkFileAccess(creds, owner.mode, owner.uid, owner.gid, accessMask))
            return victorios::abi::kErrPermission;
        return 0LL;
    }

    /// @brief Increment open descriptor reference count on an active VFS node.
    /// @param nodeIdx Open VFS node index.
    /// @return Zero on success, or kErrBadCap when nodeIdx is invalid or unused.
    int64_t addOpenRef(int32_t nodeIdx) noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return victorios::abi::kErrBadCap;
        VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        ++node.openRefCount;
        const int32_t own = ownerIndexOf(nodeIdx);
        if (own >= 0)
            ++m_nodes[static_cast<size_t>(own)].dataOpenRefs;
        return 0LL;
    }

    /// @brief Release one open descriptor reference and reclaim unlinked nodes at zero refs.
    /// @param nodeIdx Open VFS node index.
    /// @return Zero on success, or kErrBadCap when nodeIdx is invalid or unused.
    int64_t closeNode(int32_t nodeIdx) noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return victorios::abi::kErrBadCap;
        VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        if (node.openRefCount > 0U)
            --node.openRefCount;
        const int32_t own = ownerIndexOf(nodeIdx);
        if ((own >= 0) && (m_nodes[static_cast<size_t>(own)].dataOpenRefs > 0U))
            --m_nodes[static_cast<size_t>(own)].dataOpenRefs;
        if (node.unlinked && (node.openRefCount == 0U))
            reclaimUnlinkedNode(nodeIdx, own);
        return 0LL;
    }

    /// @brief Attach an external dynamically mapped writable buffer to a regular file node.
    /// @param nodeIdx Open writable File VFS node index.
    /// @param buffer Pointer to writable byte storage of size capacityBytes.
    /// @param capacityBytes Byte capacity of buffer.
    /// @return True when attached and prior inline bytes were copied cleanly.
    bool attachDynamicBuffer(int32_t nodeIdx, uint8_t* buffer, size_t capacityBytes) noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes) || (buffer == nullptr)
            || (capacityBytes == 0U))
            return false;
        VfsNode& node = m_nodes[static_cast<size_t>(ownerIndexOf(nodeIdx))];
        if ((node.kind != NodeKind::File) || node.readOnly)
            return false;
        const uint8_t* src     = node.dynData != nullptr ? node.dynData : node.data;
        const size_t copyBytes = node.sizeBytes < capacityBytes ? node.sizeBytes : capacityBytes;
        for (size_t i = 0U; i < copyBytes; ++i)
            buffer[i] = src[i];
        node.dynData     = buffer;
        node.dynCapacity = capacityBytes;
        return true;
    }

    /// @brief Return the DeviceKind of an open VFS node index.
    /// @param nodeIdx Open VFS node index.
    /// @return DeviceKind value, or `DeviceKind::None` when out of bounds.
    constexpr DeviceKind nodeDeviceKind(int32_t nodeIdx) const noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return DeviceKind::None;
        return m_nodes[static_cast<size_t>(nodeIdx)].deviceKind;
    }

    /// @brief Check whether a node slot has transitioned to Unused.
    /// @param nodeIdx VFS node index to inspect.
    /// @return True when out of bounds or Unused.
    constexpr bool isNodeUnused(int32_t nodeIdx) const noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return true;
        return m_nodes[static_cast<size_t>(nodeIdx)].kind == NodeKind::Unused;
    }

    /// @brief Public wrapper resolving a node index to its data-owning node index.
    /// @param nodeIdx Any active VFS node index.
    /// @return Owner node index, or -1 when nodeIdx is out of bounds.
    int32_t dataOwnerOf(int32_t nodeIdx) const noexcept
    {
        return ownerIndexOf(nodeIdx);
    }

    /// @brief Read up to dst.size() bytes from an open VFS node starting at offset.
    /// @param nodeIdx Open VFS node index returned by open().
    /// @param offset Byte offset inside the file.
    /// @param dst Destination byte slice.
    /// @return Byte count copied, or negative errno on invalid handle or directory.
    int64_t read(int32_t nodeIdx, uint64_t offset, victorios::types::Span<uint8_t> dst) const noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return victorios::abi::kErrBadCap;
        const VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        if (node.kind == NodeKind::Directory)
            return victorios::abi::kErrIsDir;
        if (node.kind == NodeKind::CharDevice)
            return readCharDevice(node.deviceKind, dst);

        const VfsNode& data = m_nodes[static_cast<size_t>(ownerIndexOf(nodeIdx))];
        if ((offset >= data.sizeBytes) || dst.empty())
            return 0LL;

        const uint8_t* srcPtr = (data.externalData != nullptr) ? data.externalData
                                                               : ((data.dynData != nullptr) ? data.dynData : data.data);
        const size_t avail    = data.sizeBytes - static_cast<size_t>(offset);
        const size_t toRead   = dst.size() < avail ? dst.size() : avail;
        for (size_t i = 0U; i < toRead; ++i)
            dst[i] = srcPtr[static_cast<size_t>(offset) + i];
        return static_cast<int64_t>(toRead);
    }

    /// @brief Write bytes into a writable regular file or CharDevice node starting at offset.
    /// @param nodeIdx Open VFS node index returned by open().
    /// @param offset Byte offset inside a regular file.
    /// @param src Source payload bytes.
    /// @param creds Caller credentials used to clear `setuid`/`setgid` bits on non-root writes.
    /// @return Positive byte count written, or negative errno on read-only, directory, or full file.
    int64_t write(int32_t nodeIdx, uint64_t offset, victorios::types::Span<const uint8_t> src,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return victorios::abi::kErrBadCap;
        VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        if (node.kind == NodeKind::Directory)
            return victorios::abi::kErrIsDir;
        VfsNode& data = m_nodes[static_cast<size_t>(ownerIndexOf(nodeIdx))];
        if (data.readOnly)
            return victorios::abi::kErrPermission;
        if (node.kind == NodeKind::CharDevice)
            return static_cast<int64_t>(src.size());
        return writeRegularFile(data, offset, src, creds);
    }

    /// @brief Query file kind, mode, byte length, and inode identifier for a path (following symlinks).
    /// @param rawPath Input POSIX path string.
    /// @param outStat Output VfsStat metadata structure.
    /// @param creds Caller credentials enforced for directory search (`+x`) checks.
    /// @return Zero on success, or negative errno on invalid or missing path.
    int64_t stat(victorios::types::StringView rawPath, VfsStat& outStat,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) const noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t idx        = -1;
        ResolvedPathOut out { resolved, sizeof(resolved), resolvedLen, idx };
        const int64_t err = resolvePathWithSymlinks(rawPath, true, out);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(victorios::types::StringView(resolved, resolvedLen), creds);
        if (searchErr != 0LL)
            return searchErr;
        return statNode(idx, outStat);
    }

    /// @brief Query metadata for a path without following a final symbolic link (`lstat`).
    /// @param rawPath Input POSIX path string.
    /// @param outStat Output VfsStat metadata structure.
    /// @param creds Caller credentials enforced for directory search (`+x`) checks.
    /// @return Zero on success, or negative errno on invalid or missing path.
    int64_t lstat(victorios::types::StringView rawPath, VfsStat& outStat,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) const noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t idx        = -1;
        ResolvedPathOut out { resolved, sizeof(resolved), resolvedLen, idx };
        const int64_t err = resolvePathWithSymlinks(rawPath, false, out);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(victorios::types::StringView(resolved, resolvedLen), creds);
        if (searchErr != 0LL)
            return searchErr;
        return statNode(idx, outStat);
    }

    /// @brief Query metadata directly for an open VFS node index (`fstat`).
    /// @param nodeIdx Open VFS node index returned by open().
    /// @param outStat Output VfsStat metadata structure.
    /// @return Zero on success, or kErrBadCap when nodeIdx is invalid or unused.
    int64_t statNode(int32_t nodeIdx, VfsStat& outStat) const noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return victorios::abi::kErrBadCap;
        const VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        const int32_t own    = ownerIndexOf(nodeIdx);
        const VfsNode& owner = m_nodes[static_cast<size_t>(own)];

        outStat = VfsStat {
            .kind       = node.kind,
            .deviceKind = node.deviceKind,
            .mode       = owner.mode,
            .uid        = owner.uid,
            .gid        = owner.gid,
            .atimeSec   = owner.atimeSec,
            .mtimeSec   = owner.mtimeSec,
            .ctimeSec   = owner.ctimeSec,
            .sizeBytes  = owner.sizeBytes,
            .inode      = static_cast<uint32_t>(own + 1),
            .dev        = kVfsRamdiskDev,
            .nlink      = owner.nlink,
        };
        return 0LL;
    }

    /// @brief Copy the canonical path of an active node into `outBuf`.
    /// @param nodeIdx Valid Virtual File System (`VFS`) node index.
    /// @param outBuf Destination character buffer.
    /// @param outCap Byte capacity of `outBuf`.
    /// @return Path byte length excluding null terminator, or negative errno on error.
    int64_t nodePath(int32_t nodeIdx, char* outBuf, size_t outCap) const noexcept
    {
        if ((outBuf == nullptr) || (outCap == 0U))
            return victorios::abi::kErrInvalidArg;
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return victorios::abi::kErrBadCap;
        const VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if ((node.kind == NodeKind::Unused) || node.unlinked)
            return victorios::abi::kErrBadCap;
        size_t len = 0U;
        while ((len < kMaxVfsPathLen) && (node.path[len] != '\0'))
            ++len;
        if (len + 1U > outCap)
            return victorios::abi::kErrRange;
        for (size_t i = 0U; i < len; ++i)
            outBuf[i] = node.path[i];
        outBuf[len] = '\0';
        return static_cast<int64_t>(len);
    }

    /// @brief Read one direct child directory entry at entryIndex beneath dirNodeIdx.
    /// @param dirNodeIdx Open Directory VFS node index.
    /// @param entryIndex Zero-based index of the direct child entry.
    /// @param outName Destination buffer receiving the base child filename.
    /// @param outCap Byte capacity of outName.
    /// @param outStat Output metadata for the child entry.
    /// @return Positive name length on hit, zero at end of directory, or negative errno.
    int64_t readDirEntry(
        int32_t dirNodeIdx, size_t entryIndex, char* outName, size_t outCap, VfsStat& outStat) const noexcept
    {
        if ((dirNodeIdx < 0) || (static_cast<size_t>(dirNodeIdx) >= kMaxVfsNodes) || (outName == nullptr)
            || (outCap == 0U))
            return victorios::abi::kErrBadCap;

        const VfsNode& dir = m_nodes[static_cast<size_t>(dirNodeIdx)];
        if (dir.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        if (dir.kind != NodeKind::Directory)
            return victorios::abi::kErrNotDir;

        const victorios::types::StringView dirView(dir.path, cStringLen(dir.path));
        size_t matched = 0U;
        for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
            if ((m_nodes[i].kind == NodeKind::Unused) || (i == static_cast<size_t>(dirNodeIdx)))
                continue;
            size_t baseStart = 0U;
            size_t baseLen   = 0U;
            if (!matchDirectChild(m_nodes[i].path, dirView, baseStart, baseLen) || (matched++ != entryIndex))
                continue;
            (void)statNode(static_cast<int32_t>(i), outStat);
            return static_cast<int64_t>(copyChildName(m_nodes[i].path + baseStart, baseLen, outName, outCap));
        }
        return 0LL;
    }

    /// @brief Create a new directory entry or named First-In-First-Out (`FIFO`) node.
    /// @param rawPath Normalised or raw POSIX path of the new node.
    /// @param kind Target node classification (`Directory` or `Fifo`).
    /// @param mode Unix permission mode bits (`0777`).
    /// @param creds Caller credentials used for parent write and search checks.
    /// @return Zero on success, or negative errno on duplicate, missing parent, or full table.
    int64_t createTypedNode(victorios::types::StringView rawPath, NodeKind kind, uint32_t mode,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t existing   = -1;
        ResolvedPathOut out { resolved, sizeof(resolved), resolvedLen, existing };
        const int64_t err = resolvePathWithSymlinks(rawPath, false, out);
        if ((err == victorios::abi::kErrLoop) || (err == victorios::abi::kErrInvalidArg)
            || (err == victorios::abi::kErrNotDir))
            return err;
        if (existing >= 0)
            return victorios::abi::kErrExist;

        const victorios::types::StringView pathView(resolved, resolvedLen);
        const int64_t parentErr = checkParentCreate(pathView, creds);
        if (parentErr != 0LL)
            return parentErr;

        const int32_t idx = createNodeRaw(pathView, kind, false, mode & 0xFFFU);
        if (idx < 0)
            return victorios::abi::kErrNoMem;
        m_nodes[static_cast<size_t>(idx)].uid = creds.euid;
        m_nodes[static_cast<size_t>(idx)].gid = creds.egid;
        return 0LL;
    }

    /// @brief Create a new directory entry beneath an existing parent directory.
    /// @param rawPath Normalised or raw POSIX path of the new directory.
    /// @param creds Caller credentials used for parent write and search checks.
    /// @return Zero on success, or negative errno on duplicate, missing parent, or full table.
    int64_t mkdir(victorios::types::StringView rawPath,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        return createTypedNode(rawPath, NodeKind::Directory, 0x1EDU, creds);
    }

    /// @brief Create a named First-In-First-Out (`FIFO`) pipe node beneath an existing directory.
    /// @param rawPath Normalised or raw POSIX path of the new FIFO node.
    /// @param mode Unix permission mode bits (`07777`).
    /// @param creds Caller credentials used for parent write and search checks.
    /// @return Zero on success, or negative errno on duplicate, missing parent, or full table.
    int64_t mkfifo(victorios::types::StringView rawPath, uint32_t mode = 0x1B6U,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        return createTypedNode(rawPath, NodeKind::Fifo, mode, creds);
    }

    /// @brief Remove a non-read-only regular file or symbolic link node.
    /// @param rawPath Path of the file or symlink to remove.
    /// @param creds Caller credentials used for parent and sticky-bit checks.
    /// @return Zero on success, or negative errno on missing, read-only, or directory target.
    int64_t unlink(victorios::types::StringView rawPath,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t idx        = -1;
        ResolvedPathOut out { resolved, sizeof(resolved), resolvedLen, idx };
        const int64_t err = resolvePathWithSymlinks(rawPath, false, out);
        if (err != 0LL)
            return err;
        const victorios::types::StringView pathView(resolved, resolvedLen);
        const int64_t parentErr = checkParentRemove(pathView, creds);
        if (parentErr != 0LL)
            return parentErr;
        const VfsNode& owner = m_nodes[static_cast<size_t>(ownerIndexOf(idx))];
        VfsNode& node        = m_nodes[static_cast<size_t>(idx)];
        if (node.kind == NodeKind::Directory)
            return victorios::abi::kErrIsDir;
        if (owner.readOnly || (node.kind == NodeKind::CharDevice))
            return victorios::abi::kErrPermission;
        const int64_t stickyErr = checkStickyRemove(pathView, owner, creds);
        if (stickyErr != 0LL)
            return stickyErr;

        removeEntry(idx);
        return 0LL;
    }

    /// @brief Remove an empty writable directory node.
    /// @param rawPath Path of the directory to remove.
    /// @param creds Caller credentials used for parent and sticky-bit checks.
    /// @return Zero on success, or negative errno on missing, non-directory, or non-empty target.
    int64_t rmdir(victorios::types::StringView rawPath,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t idx        = -1;
        ResolvedPathOut out { resolved, sizeof(resolved), resolvedLen, idx };
        const int64_t err = resolvePathWithSymlinks(rawPath, false, out);
        if (err != 0LL)
            return err;
        const victorios::types::StringView pathView(resolved, resolvedLen);
        const int64_t parentErr = checkParentRemove(pathView, creds);
        if (parentErr != 0LL)
            return parentErr;
        VfsNode& node = m_nodes[static_cast<size_t>(idx)];
        if (node.kind != NodeKind::Directory)
            return victorios::abi::kErrNotDir;
        if (resolvedLen <= 1U)
            return victorios::abi::kErrBusy;
        if (directoryHasChildren(pathView))
            return victorios::abi::kErrNotEmpty;
        const int64_t stickyErr = checkStickyRemove(pathView, node, creds);
        if (stickyErr != 0LL)
            return stickyErr;

        clearNode(node);
        return 0LL;
    }

    /// @brief Create a symbolic link at linkPath pointing to raw target string.
    /// @param target Raw link target string returned by readlink().
    /// @param creds Caller credentials used for parent write and search checks.
    /// @param linkPath Canonical path where the symlink entry is created.
    /// @return Zero on success, or negative errno on duplicate, missing parent, or full table.
    int64_t symlink(victorios::types::StringView target, victorios::types::StringView linkPath,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (target.empty() || (target.size() >= kMaxVfsPathLen))
            return victorios::abi::kErrInvalidArg;
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t existing   = -1;
        ResolvedPathOut out { resolved, sizeof(resolved), resolvedLen, existing };
        const int64_t err = resolvePathWithSymlinks(linkPath, false, out);
        if ((err == victorios::abi::kErrLoop) || (err == victorios::abi::kErrInvalidArg)
            || (err == victorios::abi::kErrNotDir))
            return err;
        if (existing >= 0)
            return victorios::abi::kErrExist;

        const victorios::types::StringView pathView(resolved, resolvedLen);
        const int64_t parentErr = checkParentCreate(pathView, creds);
        if (parentErr != 0LL)
            return parentErr;

        const int32_t idx = createNodeRaw(pathView, NodeKind::Symlink, false, 0x1FFU);
        if (idx < 0)
            return victorios::abi::kErrNoMem;
        VfsNode& node = m_nodes[static_cast<size_t>(idx)];
        node.uid      = creds.euid;
        node.gid      = creds.egid;
        for (size_t i = 0U; i < target.size(); ++i)
            node.targetPath[i] = target[i];
        node.targetPath[target.size()] = '\0';
        return 0LL;
    }

    /// @brief Read the raw target path stored inside a symbolic link node.
    /// @param rawPath Path of the symbolic link entry.
    /// @param outBuf Destination character buffer.
    /// @param outCap Byte capacity of outBuf.
    /// @param creds Caller credentials enforced for directory search (`+x`) checks.
    /// @return Copied byte count excluding null terminator, or negative errno.
    int64_t readlink(victorios::types::StringView rawPath, char* outBuf, size_t outCap,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) const noexcept
    {
        if ((outBuf == nullptr) || (outCap == 0U))
            return victorios::abi::kErrInvalidArg;
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t idx        = -1;
        ResolvedPathOut out { resolved, sizeof(resolved), resolvedLen, idx };
        const int64_t err = resolvePathWithSymlinks(rawPath, false, out);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(victorios::types::StringView(resolved, resolvedLen), creds);
        if (searchErr != 0LL)
            return searchErr;
        const VfsNode& node = m_nodes[static_cast<size_t>(idx)];
        if (node.kind != NodeKind::Symlink)
            return victorios::abi::kErrInvalidArg;
        size_t len = 0U;
        while ((len < kMaxVfsPathLen) && (node.targetPath[len] != '\0'))
            ++len;
        const size_t copyLen = len < outCap ? len : outCap;
        for (size_t i = 0U; i < copyLen; ++i)
            outBuf[i] = node.targetPath[i];
        if (copyLen < outCap)
            outBuf[copyLen] = '\0';
        return static_cast<int64_t>(copyLen);
    }

    /// @brief Rename or move a writable file, symlink, or directory within VfsCore.
    /// @param oldPath Existing source path.
    /// @param newPath Destination path.
    /// @param creds Caller credentials used for parent and sticky-bit checks.
    /// @return Zero on success, or negative errno on error.
    int64_t rename(victorios::types::StringView oldPath, victorios::types::StringView newPath,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char oldRes[kMaxVfsPathLen] { };
        size_t oldLen  = 0U;
        int32_t oldIdx = -1;
        ResolvedPathOut oldOut { oldRes, sizeof(oldRes), oldLen, oldIdx };
        const int64_t oldErr = resolvePathWithSymlinks(oldPath, false, oldOut);
        if (oldErr != 0LL)
            return oldErr;

        char newRes[kMaxVfsPathLen] { };
        size_t newLen  = 0U;
        int32_t newIdx = -1;
        ResolvedPathOut newOut { newRes, sizeof(newRes), newLen, newIdx };
        const int64_t newErr = resolvePathWithSymlinks(newPath, false, newOut);
        if ((newErr == victorios::abi::kErrLoop) || (newErr == victorios::abi::kErrInvalidArg)
            || (newErr == victorios::abi::kErrNotDir))
            return newErr;
        if (oldIdx == newIdx)
            return 0LL;

        const victorios::types::StringView oldView(oldRes, oldLen);
        const victorios::types::StringView newView(newRes, newLen);
        const int64_t srcErr = validateRenameSource(oldIdx, oldView, newView, creds);
        if (srcErr != 0LL)
            return srcErr;
        const int64_t dstErr = replaceRenameTarget(oldIdx, newIdx, newView, creds);
        if (dstErr != 0LL)
            return dstErr;

        VfsNode& oldNode    = m_nodes[static_cast<size_t>(oldIdx)];
        const bool movedDir = (oldNode.kind == NodeKind::Directory);
        for (size_t i = 0U; i < newLen; ++i)
            oldNode.path[i] = newRes[i];
        oldNode.path[newLen] = '\0';
        if (movedDir)
            rewriteMovedDescendants(oldIdx, oldView, newView);
        return 0LL;
    }

    /// @brief Create a hard link at newPath sharing the backing inode of existing oldPath.
    /// @param oldPath Existing regular file path.
    /// @param newPath New destination file path.
    /// @param creds Caller credentials used for parent write and search checks.
    /// @return Zero on success, or negative errno on error.
    int64_t link(victorios::types::StringView oldPath, victorios::types::StringView newPath,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char oldRes[kMaxVfsPathLen] { };
        size_t oldLen  = 0U;
        int32_t oldIdx = -1;
        ResolvedPathOut oldOut { oldRes, sizeof(oldRes), oldLen, oldIdx };
        const int64_t oldErr = resolvePathWithSymlinks(oldPath, true, oldOut);
        if (oldErr != 0LL)
            return oldErr;
        const int64_t oldSearchErr = checkSearchPerm(victorios::types::StringView(oldRes, oldLen), creds);
        if (oldSearchErr != 0LL)
            return oldSearchErr;
        const int32_t srcOwn = ownerIndexOf(oldIdx);
        const VfsNode& src   = m_nodes[static_cast<size_t>(srcOwn)];
        if (src.kind == NodeKind::Directory)
            return victorios::abi::kErrPermission;

        char newRes[kMaxVfsPathLen] { };
        size_t newLen  = 0U;
        int32_t newIdx = -1;
        ResolvedPathOut newOut { newRes, sizeof(newRes), newLen, newIdx };
        const int64_t newErr = resolvePathWithSymlinks(newPath, false, newOut);
        if ((newErr == victorios::abi::kErrLoop) || (newErr == victorios::abi::kErrInvalidArg)
            || (newErr == victorios::abi::kErrNotDir))
            return newErr;
        if (newIdx >= 0)
            return victorios::abi::kErrExist;

        const victorios::types::StringView newView(newRes, newLen);
        const int64_t parentErr = checkParentCreate(newView, creds);
        if (parentErr != 0LL)
            return parentErr;

        const int32_t dstIdx = createNodeRaw(newView, src.kind, src.readOnly, src.mode);
        if (dstIdx < 0)
            return victorios::abi::kErrNoMem;
        attachHardLinkNode(m_nodes[static_cast<size_t>(dstIdx)], src, srcOwn);
        return 0LL;
    }

    /// @brief Update Unix permission mode bits on a path.
    /// @param rawPath Target file or directory path.
    /// @param creds Caller credentials; only the owner or root can change modes.
    /// @param mode New permission bits (`0777`).
    /// @return Zero on success, or negative errno on missing or invalid path.
    int64_t chmod(victorios::types::StringView rawPath, uint32_t mode,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t idx        = -1;
        ResolvedPathOut out { resolved, sizeof(resolved), resolvedLen, idx };
        const int64_t err = resolvePathWithSymlinks(rawPath, true, out);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(victorios::types::StringView(resolved, resolvedLen), creds);
        if (searchErr != 0LL)
            return searchErr;
        return fchmod(idx, mode, creds);
    }

    /// @brief Update Unix permission mode bits directly on an open VFS node.
    /// @param nodeIdx Open VFS node index.
    /// @param mode New permission bits (`07777`).
    /// @param creds Caller credentials; only the owner or root can change modes.
    /// @return Zero on success, `kErrPerm` when denied, or kErrBadCap on invalid node index.
    int64_t fchmod(int32_t nodeIdx, uint32_t mode,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return victorios::abi::kErrBadCap;
        VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        VfsNode& owner = m_nodes[static_cast<size_t>(ownerIndexOf(nodeIdx))];
        if (!creds.isRoot() && (creds.euid != owner.uid))
            return victorios::abi::kErrPerm;
        uint32_t newMode = mode & 0xFFFU;
        if (!creds.isRoot())
            newMode &= ~victorios::sys::kModeSetUid & ~victorios::sys::kModeSetGid;
        owner.mode = newMode;
        return 0LL;
    }

    /// @brief Update owner `uid` and `gid` on a path.
    /// @param rawPath Target file, symlink, or directory path.
    /// @param uid New owner user identifier, or `0xFFFFFFFFU` to preserve the current owner.
    /// @param creds Caller credentials; changing `uid` requires root.
    /// @param gid New owner group identifier, or `0xFFFFFFFFU` to preserve the current group.
    /// @param followFinal True to follow a trailing symbolic link, or false for `lchown`.
    /// @return Zero on success, or negative errno on missing or invalid path.
    int64_t chown(victorios::types::StringView rawPath, uint32_t uid, uint32_t gid, bool followFinal = true,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t idx        = -1;
        ResolvedPathOut out { resolved, sizeof(resolved), resolvedLen, idx };
        const int64_t err = resolvePathWithSymlinks(rawPath, followFinal, out);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(victorios::types::StringView(resolved, resolvedLen), creds);
        if (searchErr != 0LL)
            return searchErr;
        return fchown(idx, uid, gid, creds);
    }

    /// @brief Update owner `uid` and `gid` directly on an open `VFS` node.
    /// @param nodeIdx Open `VFS` node index.
    /// @param uid New owner user identifier, or `0xFFFFFFFFU` to preserve the current owner.
    /// @param gid New owner group identifier, or `0xFFFFFFFFU` to preserve the current group.
    /// @param creds Caller credentials; changing `uid` requires root.
    /// @return Zero on success, `kErrPerm` when denied, or `kErrBadCap` on an invalid node index.
    int64_t fchown(int32_t nodeIdx, uint32_t uid, uint32_t gid,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return victorios::abi::kErrBadCap;
        VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        VfsNode& owner = m_nodes[static_cast<size_t>(ownerIndexOf(nodeIdx))];
        if (!canChangeOwnership(owner, uid, gid, creds))
            return victorios::abi::kErrPerm;
        if (uid != victorios::sys::kNoId)
            owner.uid = uid;
        if (gid != victorios::sys::kNoId)
            owner.gid = gid;
        if (((uid != victorios::sys::kNoId) || (gid != victorios::sys::kNoId)) && (owner.kind == NodeKind::File))
            owner.mode &= ~(victorios::sys::kModeSetUid | victorios::sys::kModeSetGid);
        return 0LL;
    }

    /// @brief Update access and modification timestamps on a path.
    /// @param rawPath Target file, symlink, or directory path.
    /// @param spec Timestamp values and update flags.
    /// @param followFinal True to follow a trailing symbolic link, or false for `AT_SYMLINK_NOFOLLOW`.
    /// @param creds Caller credentials; owner, root, or write access is required.
    /// @return Zero on success, or negative errno on missing or invalid path.
    int64_t utimens(victorios::types::StringView rawPath, const UtimensSpec& spec, bool followFinal = true,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t idx        = -1;
        ResolvedPathOut out { resolved, sizeof(resolved), resolvedLen, idx };
        const int64_t err = resolvePathWithSymlinks(rawPath, followFinal, out);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(victorios::types::StringView(resolved, resolvedLen), creds);
        if (searchErr != 0LL)
            return searchErr;
        return futimens(idx, spec, creds);
    }

    /// @brief Update access and modification timestamps directly on an open `VFS` node.
    /// @param nodeIdx Open `VFS` node index.
    /// @param spec Timestamp values and update flags.
    /// @param creds Caller credentials; owner, root, or write access is required.
    /// @return Zero on success, `kErrPerm` when denied, or `kErrBadCap` on an invalid node index.
    int64_t futimens(int32_t nodeIdx, const UtimensSpec& spec,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return victorios::abi::kErrBadCap;
        VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        VfsNode& owner = m_nodes[static_cast<size_t>(ownerIndexOf(nodeIdx))];
        if (!creds.isRoot() && (creds.euid != owner.uid)
            && !victorios::sys::checkFileAccess(creds, owner.mode, owner.uid, owner.gid, victorios::sys::kAccessWrite))
            return victorios::abi::kErrPermission;
        if (spec.updateAtime)
            owner.atimeSec = spec.atimeSec;
        if (spec.updateMtime)
            owner.mtimeSec = spec.mtimeSec;
        if (spec.updateAtime || spec.updateMtime)
            owner.ctimeSec = spec.ctimeSec;
        return 0LL;
    }

    /// @brief Shrink or zero-extend a writable regular file to `newSize` bytes.
    /// @param nodeIdx Open writable File VFS node index.
    /// @param newSize Target byte length.
    /// @param creds Caller credentials used for the write-permission check.
    /// @return Zero on success, or negative errno on error or capacity overflow.
    int64_t truncateNode(int32_t nodeIdx, uint64_t newSize,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        int32_t own       = -1;
        const int64_t err = validateTruncateTarget(nodeIdx, creds, own);
        if (err != 0LL)
            return err;
        VfsNode& owner        = m_nodes[static_cast<size_t>(own)];
        const size_t capacity = owner.dynData != nullptr ? owner.dynCapacity : kMaxInlineFileBytes;
        if (newSize > capacity)
            return victorios::abi::kErrNoMem;
        uint8_t* ptr = owner.dynData != nullptr ? owner.dynData : owner.data;
        if (newSize > owner.sizeBytes) {
            for (size_t i = owner.sizeBytes; i < static_cast<size_t>(newSize); ++i)
                ptr[i] = 0U;
        }
        owner.sizeBytes = static_cast<size_t>(newSize);
        if (!creds.isRoot())
            owner.mode &= ~(victorios::sys::kModeSetUid | victorios::sys::kModeSetGid);
        return 0LL;
    }

    /// @brief Check whether nodeIdx refers to the virtual /dev/console character device.
    /// @param nodeIdx VFS node index returned by open().
    /// @return True when nodeIdx refers to the `/dev/console` CharDevice node.
    constexpr bool isConsoleNode(int32_t nodeIdx) const noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return false;
        return (m_nodes[static_cast<size_t>(nodeIdx)].kind == NodeKind::CharDevice)
            && (m_nodes[static_cast<size_t>(nodeIdx)].deviceKind == DeviceKind::Console);
    }

    /// @brief Allocate an active PipeBuffer slot inside VfsCore.
    /// @param outPipeIdx Output pipe slot index on success.
    /// @return Zero on success, or kErrNoMem when kMaxVfsPipes slots are occupied.
    int64_t createPipe(int32_t& outPipeIdx) noexcept
    {
        for (size_t i = 0U; i < kMaxVfsPipes; ++i) {
            if (!m_pipes[i].isActive()) {
                m_pipes[i].openPair();
                outPipeIdx = static_cast<int32_t>(i);
                return 0LL;
            }
        }
        return victorios::abi::kErrNoMem;
    }

    /// @brief Read queued bytes from an active VFS pipe buffer.
    /// @param pipeIdx Pipe slot index returned by createPipe().
    /// @param dst Destination byte buffer.
    /// @return Bytes read, zero when empty, or kErrBadCap when invalid.
    int64_t pipeRead(int32_t pipeIdx, victorios::types::Span<uint8_t> dst) noexcept
    {
        if ((pipeIdx < 0) || (static_cast<size_t>(pipeIdx) >= kMaxVfsPipes))
            return victorios::abi::kErrBadCap;
        return m_pipes[static_cast<size_t>(pipeIdx)].read(dst);
    }

    /// @brief Write bytes into an active VFS pipe buffer.
    /// @param pipeIdx Pipe slot index returned by createPipe().
    /// @param src Source byte slice.
    /// @return Bytes written, kErrPipe without readers, or kErrBadCap when invalid.
    int64_t pipeWrite(int32_t pipeIdx, victorios::types::Span<const uint8_t> src) noexcept
    {
        if ((pipeIdx < 0) || (static_cast<size_t>(pipeIdx) >= kMaxVfsPipes))
            return victorios::abi::kErrBadCap;
        return m_pipes[static_cast<size_t>(pipeIdx)].write(src);
    }

    /// @brief Close one reader reference on a VFS pipe buffer.
    /// @param pipeIdx Pipe slot index returned by createPipe().
    /// @return Zero on success, or kErrBadCap when pipeIdx is invalid or inactive.
    int64_t pipeCloseReader(int32_t pipeIdx) noexcept
    {
        if ((pipeIdx < 0) || (static_cast<size_t>(pipeIdx) >= kMaxVfsPipes)
            || !m_pipes[static_cast<size_t>(pipeIdx)].isActive())
            return victorios::abi::kErrBadCap;
        m_pipes[static_cast<size_t>(pipeIdx)].closeReader();
        return 0LL;
    }

    /// @brief Close one writer reference on a VFS pipe buffer.
    /// @param pipeIdx Pipe slot index returned by createPipe().
    /// @return Zero on success, or kErrBadCap when pipeIdx is invalid or inactive.
    int64_t pipeCloseWriter(int32_t pipeIdx) noexcept
    {
        if ((pipeIdx < 0) || (static_cast<size_t>(pipeIdx) >= kMaxVfsPipes)
            || !m_pipes[static_cast<size_t>(pipeIdx)].isActive())
            return victorios::abi::kErrBadCap;
        m_pipes[static_cast<size_t>(pipeIdx)].closeWriter();
        return 0LL;
    }

    /// @brief Increment reader or writer reference count on an active pipe.
    /// @param pipeIdx Pipe slot index returned by createPipe().
    /// @param isWriter True to add a writer reference, or false for a reader.
    /// @return Zero on success, or kErrBadCap when invalid or inactive.
    int64_t pipeAddRef(int32_t pipeIdx, bool isWriter) noexcept
    {
        if ((pipeIdx < 0) || (static_cast<size_t>(pipeIdx) >= kMaxVfsPipes)
            || !m_pipes[static_cast<size_t>(pipeIdx)].isActive())
            return victorios::abi::kErrBadCap;
        if (isWriter)
            m_pipes[static_cast<size_t>(pipeIdx)].addWriter();
        else
            m_pipes[static_cast<size_t>(pipeIdx)].addReader();
        return 0LL;
    }

    /// @brief Check whether at least one write end remains open on pipeIdx.
    /// @param pipeIdx Pipe slot index returned by createPipe().
    /// @return True when active and writerCount is non-zero.
    bool pipeHasWriters(int32_t pipeIdx) const noexcept
    {
        if ((pipeIdx < 0) || (static_cast<size_t>(pipeIdx) >= kMaxVfsPipes)
            || !m_pipes[static_cast<size_t>(pipeIdx)].isActive())
            return false;
        return m_pipes[static_cast<size_t>(pipeIdx)].writerCount() > 0U;
    }

    /// @brief Query POSIX `poll` readiness bitmask for one open pipe handle.
    /// @param pipeIdx Pipe slot index returned by createPipe().
    /// @param isWrite True for write end readiness, or false for read end readiness.
    /// @param outEvents Output readiness bits (`0x01=POLLIN`, `0x04=POLLOUT`, `0x08=POLLERR`, `0x10=POLLHUP`).
    /// @return Zero on success, or kErrBadCap when pipeIdx is invalid or inactive.
    int64_t pipePoll(int32_t pipeIdx, bool isWrite, uint32_t& outEvents) const noexcept
    {
        outEvents = 0U;
        if ((pipeIdx < 0) || (static_cast<size_t>(pipeIdx) >= kMaxVfsPipes))
            return victorios::abi::kErrBadCap;
        const PipeBuffer& pipe = m_pipes[static_cast<size_t>(pipeIdx)];
        if (!pipe.isActive())
            return victorios::abi::kErrBadCap;

        if (!isWrite) {
            if (pipe.available() > 0U)
                outEvents |= 0x01U;
            if (pipe.writerCount() == 0U)
                outEvents |= 0x10U;
        } else {
            if (pipe.readerCount() == 0U)
                outEvents |= 0x08U;
            else if (pipe.available() < kPipeCapacity)
                outEvents |= 0x04U;
        }
        return 0LL;
    }

private:
    /// @brief Internal storage entry representing one VFS file, directory, or device.
    struct VfsNode {
        /// @brief Entry kind.
        NodeKind kind { NodeKind::Unused };
        /// @brief Special character device classification.
        DeviceKind deviceKind { DeviceKind::None };
        /// @brief Unix permission and special mode bits (`07777`).
        uint32_t mode { 0x1A4U };
        /// @brief Owner user identifier (`uid`).
        uint32_t uid { 0U };
        /// @brief Owner group identifier (`gid`).
        uint32_t gid { 0U };
        /// @brief Last access timestamp in seconds since the `POSIX` epoch.
        int64_t atimeSec { 0LL };
        /// @brief Last modification timestamp in seconds since the `POSIX` epoch.
        int64_t mtimeSec { 0LL };
        /// @brief Last status change timestamp in seconds since the `POSIX` epoch.
        int64_t ctimeSec { 0LL };
        /// @brief Active open descriptor reference count keeping unlinked nodes alive.
        uint32_t openRefCount { 0U };
        /// @brief Canonical absolute path string.
        char path[kMaxVfsPathLen] { };
        /// @brief Target path used when kind equals NodeKind::Symlink.
        char targetPath[kMaxVfsPathLen] { };
        /// @brief Non-null pointer into external read-only TAR image data when present.
        const uint8_t* externalData { nullptr };
        /// @brief Optional dynamically mapped writable backing buffer for files > 4 kB.
        uint8_t* dynData { nullptr };
        /// @brief Byte capacity of dynData when non-null.
        size_t dynCapacity { 0U };
        /// @brief Inline regular file byte payload.
        uint8_t data[kMaxInlineFileBytes] { };
        /// @brief Logical byte length of the file payload.
        size_t sizeBytes { 0U };
        /// @brief True when write and unlink operations are denied.
        bool readOnly { false };
        /// @brief True when unlinked while open descriptors still reference this node.
        bool unlinked { false };
        /// @brief Index of the data-owning node for hard links, or -1 when this node owns its data.
        int32_t ownerIdx { -1 };
        /// @brief Count of directory entries referencing the backing inode (stored on the owner).
        uint32_t nlink { 1U };
        /// @brief Count of open descriptors referencing the backing inode (stored on the owner).
        uint32_t dataOpenRefs { 0U };
    };

    /// @brief Zero-initialise a single VfsNode slot in place without stack temporaries.
    /// @param node Destination VfsNode slot to reset.
    static void clearNode(VfsNode& node) noexcept
    {
        node.kind          = NodeKind::Unused;
        node.deviceKind    = DeviceKind::None;
        node.mode          = 0x1A4U;
        node.uid           = 0U;
        node.gid           = 0U;
        node.atimeSec      = 0LL;
        node.mtimeSec      = 0LL;
        node.ctimeSec      = 0LL;
        node.openRefCount  = 0U;
        node.externalData  = nullptr;
        node.dynData       = nullptr;
        node.dynCapacity   = 0U;
        node.sizeBytes     = 0U;
        node.readOnly      = false;
        node.unlinked      = false;
        node.ownerIdx      = -1;
        node.nlink         = 1U;
        node.dataOpenRefs  = 0U;
        node.path[0]       = '\0';
        node.targetPath[0] = '\0';
    }

    /// @brief Resolve a node index to the index of the data-owning node for hard links.
    /// @param nodeIdx Any active VFS node index.
    /// @return Owner node index, or nodeIdx itself when the node owns its data.
    int32_t ownerIndexOf(int32_t nodeIdx) const noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return -1;
        const VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if ((node.ownerIdx >= 0) && (static_cast<size_t>(node.ownerIdx) < kMaxVfsNodes))
            return node.ownerIdx;
        return nodeIdx;
    }

    /// @brief Detach one directory entry from its backing inode and reclaim dead storage.
    /// @param idx Entry node index to remove; permission checks must run before this call.
    void removeEntry(int32_t idx) noexcept
    {
        VfsNode& node     = m_nodes[static_cast<size_t>(idx)];
        const int32_t own = ownerIndexOf(idx);
        VfsNode& owner    = m_nodes[static_cast<size_t>(own)];
        if (owner.nlink > 0U)
            --owner.nlink;
        if (node.openRefCount > 0U) {
            node.unlinked = true;
            node.path[0]  = '\0';
        } else if (own == idx) {
            if ((owner.nlink == 0U) && (owner.dataOpenRefs == 0U))
                clearNode(node);
            else {
                node.unlinked = true;
                node.path[0]  = '\0';
            }
        } else {
            clearNode(node);
            if ((owner.kind != NodeKind::Unused) && (owner.nlink == 0U) && (owner.dataOpenRefs == 0U) && owner.unlinked)
                clearNode(owner);
        }
    }

    /// @brief Output descriptor populated by `resolvePathWithSymlinks()`.
    struct ResolvedPathOut {
        /// @brief Destination buffer receiving the canonical null-terminated path.
        char* buf { nullptr };
        /// @brief Byte capacity of `buf`.
        size_t cap { 0U };
        /// @brief Reference receiving the resolved path length excluding null terminator.
        size_t& len;
        /// @brief Reference receiving the resolved node index, or `-1` when absent.
        int32_t& idx;
    };

    /// @brief Measure the bounded null-terminated length of a VFS path buffer.
    /// @param str Null-terminated character buffer bounded by `kMaxVfsPathLen`.
    /// @return Character count excluding the null byte.
    static size_t cStringLen(const char* str) noexcept
    {
        size_t len = 0U;
        while ((len < kMaxVfsPathLen) && (str[len] != '\0'))
            ++len;
        return len;
    }

    /// @brief Extract the next slash-delimited segment from `rawPath` starting at `pos`.
    /// @param rawPath Input POSIX path string.
    /// @param pos Cursor advanced past the extracted segment.
    /// @param outSeg Output non-empty segment slice.
    /// @return True when a segment was extracted, or false at end of path.
    static bool nextPathSegment(
        victorios::types::StringView rawPath, size_t& pos, victorios::types::StringView& outSeg) noexcept
    {
        while ((pos < rawPath.size()) && (rawPath[pos] == '/'))
            ++pos;
        if (pos >= rawPath.size())
            return false;
        const size_t segStart = pos;
        while ((pos < rawPath.size()) && (rawPath[pos] != '/'))
            ++pos;
        outSeg = victorios::types::StringView(rawPath.data() + segStart, pos - segStart);
        return true;
    }

    /// @brief Copy a child filename into `outName` with null termination.
    /// @param src Pointer to the start of the child basename.
    /// @param baseLen Byte length of the child basename.
    /// @param outName Destination character buffer.
    /// @param outCap Byte capacity of `outName`.
    /// @return Copied byte count excluding null terminator.
    static size_t copyChildName(const char* src, size_t baseLen, char* outName, size_t outCap) noexcept
    {
        const size_t copyLen = baseLen < (outCap - 1U) ? baseLen : (outCap - 1U);
        for (size_t c = 0U; c < copyLen; ++c)
            outName[c] = src[c];
        outName[copyLen] = '\0';
        return copyLen;
    }

    /// @brief Classify a TAR entry into its VFS `NodeKind`.
    /// @param entry Source TAR entry descriptor.
    /// @return Matching `NodeKind` enumeration value.
    static constexpr NodeKind tarNodeKind(const TarEntryView& entry) noexcept
    {
        if (entry.isDirectory)
            return NodeKind::Directory;
        return entry.isSymlink ? NodeKind::Symlink : NodeKind::File;
    }

    /// @brief Remove the trailing path segment from a normalised path buffer.
    /// @param buf Path buffer being normalised.
    /// @param cursor Current write cursor inside `buf`.
    static void popPathSegment(const char* buf, size_t& cursor) noexcept
    {
        if (cursor <= 1U)
            return;
        --cursor;
        while ((cursor > 1U) && (buf[cursor - 1U] != '/'))
            --cursor;
        if (cursor > 1U)
            --cursor;
    }

    /// @brief Append one path segment to a normalised path buffer with bounds checking.
    /// @param outBuf Destination path buffer.
    /// @param outCap Byte capacity of `outBuf`.
    /// @param cursor Current write cursor inside `outBuf`.
    /// @param seg Non-empty segment slice without slashes.
    /// @return True when `seg` fits within `outCap`.
    static bool appendPathSegment(
        char* outBuf, size_t outCap, size_t& cursor, victorios::types::StringView seg) noexcept
    {
        const size_t needed = (cursor == 1U ? 0U : 1U) + seg.size();
        if (cursor + needed >= outCap)
            return false;
        if (cursor > 1U)
            outBuf[cursor++] = '/';
        for (size_t i = 0U; i < seg.size(); ++i)
            outBuf[cursor++] = seg[i];
        return true;
    }

    /// @brief Populate the payload or symlink target of a newly created TAR node.
    /// @param node Newly allocated VFS node.
    /// @param entry Source TAR entry descriptor.
    /// @param inlineWritable True when the file copies into mutable inline storage.
    static void populateTarNode(VfsNode& node, const TarEntryView& entry, bool inlineWritable) noexcept
    {
        if (entry.isSymlink && !entry.linkTarget.empty()) {
            const size_t copyLen
                = entry.linkTarget.size() < (kMaxVfsPathLen - 1U) ? entry.linkTarget.size() : (kMaxVfsPathLen - 1U);
            for (size_t c = 0U; c < copyLen; ++c)
                node.targetPath[c] = entry.linkTarget[c];
            node.targetPath[copyLen] = '\0';
        } else if (inlineWritable) {
            node.externalData = nullptr;
            for (size_t c = 0U; c < entry.data.size(); ++c)
                node.data[c] = entry.data[c];
            node.sizeBytes = entry.data.size();
        } else if (!entry.isDirectory) {
            node.externalData = entry.data.data();
            node.sizeBytes    = entry.data.size();
        }
        // else: intentionally unhandled
    }

    /// @brief Import one TAR entry into the VFS node table.
    /// @param entry Validated TAR entry descriptor.
    /// @return True when the entry was imported or already present.
    bool importTarEntry(const TarEntryView& entry) noexcept
    {
        if (entry.name.empty() || (entry.name.size() + 2U > kMaxVfsPathLen))
            return false;

        char raw[kMaxVfsPathLen] { };
        raw[0] = '/';
        for (size_t i = 0U; i < entry.name.size(); ++i)
            raw[1U + i] = entry.name[i];

        char norm[kMaxVfsPathLen] { };
        size_t normLen = 0U;
        if (!normalizePath(victorios::types::StringView(raw, 1U + entry.name.size()), norm, sizeof(norm), normLen))
            return false;

        const victorios::types::StringView normView(norm, normLen);
        ensureParentDirs(normView);
        if (findNodeIndex(normView) >= 0)
            return true;

        const NodeKind kind = tarNodeKind(entry);
        const bool inlineWritable
            = (kind == NodeKind::File) && (entry.data.size() <= kMaxInlineFileBytes) && isWritableSystemDb(normView);
        const bool readOnly = !entry.isDirectory && !inlineWritable;
        const uint32_t mode = entry.isSymlink ? 0x1FFU : (entry.mode & 0xFFFU);
        const int32_t idx   = createNodeRaw(normView, kind, readOnly, mode);
        if (idx < 0)
            return false;

        populateTarNode(m_nodes[static_cast<size_t>(idx)], entry, inlineWritable);
        return true;
    }

    /// @brief Verify read-only status and `DAC` permissions for opening an existing node.
    /// @param owner Backing data-owning VFS node.
    /// @param flags POSIX open access and truncation flags.
    /// @param creds Caller credentials.
    /// @return Zero when permitted, or `kErrPermission`.
    static int64_t checkOpenAccess(
        const VfsNode& owner, uint32_t flags, const victorios::sys::ProcessCredentials& creds) noexcept
    {
        const uint32_t acc    = flags & 3U;
        const bool wantsWrite = (acc == kOpenWriteOnly) || (acc == kOpenReadWrite) || ((flags & kOpenTrunc) != 0U);
        if (owner.readOnly && wantsWrite)
            return victorios::abi::kErrPermission;
        uint32_t need = 0U;
        if (acc != kOpenWriteOnly)
            need |= victorios::sys::kAccessRead;
        if (wantsWrite)
            need |= victorios::sys::kAccessWrite;
        if (!victorios::sys::checkFileAccess(creds, owner.mode, owner.uid, owner.gid, need))
            return victorios::abi::kErrPermission;
        return 0LL;
    }

    /// @brief Complete `open()` on an already existing VFS node after symlink resolution.
    /// @param existing Resolved node index.
    /// @param resolvedPath Canonical resolved path for search-permission checks.
    /// @param flags POSIX open access and creation flags.
    /// @param outNodeIdx Output VFS node index on success.
    /// @param creds Caller credentials.
    /// @return Zero on success, or negative errno.
    int64_t openExistingNode(int32_t existing, victorios::types::StringView resolvedPath, uint32_t flags,
        int32_t& outNodeIdx, const victorios::sys::ProcessCredentials& creds) noexcept
    {
        if ((flags & (kOpenCreate | kOpenExcl)) == (kOpenCreate | kOpenExcl))
            return victorios::abi::kErrExist;
        const int64_t searchErr = checkSearchPerm(resolvedPath, creds);
        if (searchErr != 0LL)
            return searchErr;
        VfsNode& node  = m_nodes[static_cast<size_t>(existing)];
        VfsNode& owner = m_nodes[static_cast<size_t>(ownerIndexOf(existing))];
        if ((node.kind == NodeKind::Directory) && ((flags & kOpenDirectory) == 0U))
            return victorios::abi::kErrIsDir;
        if ((node.kind != NodeKind::Directory) && ((flags & kOpenDirectory) != 0U))
            return victorios::abi::kErrNotDir;
        const int64_t accErr = checkOpenAccess(owner, flags, creds);
        if (accErr != 0LL)
            return accErr;
        if ((owner.kind == NodeKind::File) && ((flags & kOpenTrunc) != 0U)) {
            owner.sizeBytes = 0U;
            if (!creds.isRoot())
                owner.mode &= ~(victorios::sys::kModeSetUid | victorios::sys::kModeSetGid);
        }
        ++node.openRefCount;
        ++owner.dataOpenRefs;
        outNodeIdx = existing;
        return 0LL;
    }

    /// @brief Reclaim an unlinked node and its backing owner once open references reach zero.
    /// @param nodeIdx Closed unlinked node index.
    /// @param own Backing data-owning node index.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void reclaimUnlinkedNode(int32_t nodeIdx, int32_t own) noexcept
    {
        VfsNode& node  = m_nodes[static_cast<size_t>(nodeIdx)];
        VfsNode& owner = m_nodes[static_cast<size_t>(own)];
        if (own == nodeIdx) {
            if ((owner.nlink == 0U) && (owner.dataOpenRefs == 0U))
                clearNode(owner);
            return;
        }
        clearNode(node);
        if ((owner.kind != NodeKind::Unused) && (owner.nlink == 0U) && (owner.dataOpenRefs == 0U))
            clearNode(owner);
    }

    /// @brief Read bytes from a built-in virtual character device.
    /// @param devKind Virtual character device classification.
    /// @param dst Destination byte slice.
    /// @return Byte count produced.
    static int64_t readCharDevice(DeviceKind devKind, victorios::types::Span<uint8_t> dst) noexcept
    {
        if (devKind != DeviceKind::Zero)
            return 0LL;
        for (size_t i = 0U; i < dst.size(); ++i)
            dst[i] = 0U;
        return static_cast<int64_t>(dst.size());
    }

    /// @brief Write bytes into a writable regular file's inline or dynamic buffer.
    /// @param data Backing data-owning regular file node.
    /// @param offset Byte offset inside the file.
    /// @param src Source payload bytes.
    /// @param creds Caller credentials used to clear `setuid`/`setgid` bits.
    /// @return Positive byte count written, or `kErrNoMem` when out of capacity.
    static int64_t writeRegularFile(VfsNode& data, uint64_t offset, victorios::types::Span<const uint8_t> src,
        const victorios::sys::ProcessCredentials& creds) noexcept
    {
        const size_t capacity = data.dynData != nullptr ? data.dynCapacity : kMaxInlineFileBytes;
        if (offset >= capacity)
            return victorios::abi::kErrNoMem;

        uint8_t* dstPtr      = data.dynData != nullptr ? data.dynData : data.data;
        const size_t cap     = capacity - static_cast<size_t>(offset);
        const size_t toWrite = src.size() < cap ? src.size() : cap;
        for (size_t i = 0U; i < toWrite; ++i)
            dstPtr[static_cast<size_t>(offset) + i] = src[i];
        const size_t newEnd = static_cast<size_t>(offset) + toWrite;
        if (newEnd > data.sizeBytes)
            data.sizeBytes = newEnd;
        if ((toWrite > 0U) && !creds.isRoot())
            data.mode &= ~(victorios::sys::kModeSetUid | victorios::sys::kModeSetGid);
        return static_cast<int64_t>(toWrite);
    }

    /// @brief Check whether `childPath` begins with `dirView` followed by a slash.
    /// @param childPath Null-terminated candidate path.
    /// @param plen Precomputed length of `childPath`.
    /// @param dirView Canonical parent directory path.
    /// @param outBaseStart Output starting index of the basename inside `childPath`.
    /// @return True when `childPath` resides beneath `dirView`.
    static bool matchParentPrefix(
        const char* childPath, size_t plen, victorios::types::StringView dirView, size_t& outBaseStart) noexcept
    {
        if ((dirView.size() == 1U) && (dirView[0] == '/')) {
            outBaseStart = 1U;
            return (plen >= 2U) && (childPath[0] == '/');
        }
        if ((plen <= dirView.size() + 1U) || (childPath[dirView.size()] != '/'))
            return false;
        for (size_t k = 0U; k < dirView.size(); ++k) {
            if (childPath[k] != dirView[k])
                return false;
        }
        outBaseStart = dirView.size() + 1U;
        return true;
    }

    /// @brief Check whether `childPath` is a direct child of `dirView` and return its basename slice.
    /// @param childPath Null-terminated canonical path of a candidate node.
    /// @param dirView Canonical path of the parent directory.
    /// @param outBaseStart Output starting index of the basename inside `childPath`.
    /// @param outBaseLen Output byte length of the basename.
    /// @return True when `childPath` is an immediate child of `dirView`.
    static bool matchDirectChild(
        const char* childPath, victorios::types::StringView dirView, size_t& outBaseStart, size_t& outBaseLen) noexcept
    {
        const size_t plen = cStringLen(childPath);
        if (!matchParentPrefix(childPath, plen, dirView, outBaseStart))
            return false;
        for (size_t k = outBaseStart; k < plen; ++k) {
            if (childPath[k] == '/')
                return false;
        }
        outBaseLen = plen - outBaseStart;
        return true;
    }

    /// @brief Validate source permissions, ancestry, and descendant path lengths before `rename()`.
    /// @param oldIdx Source VFS node index.
    /// @param oldView Canonical source path.
    /// @param newView Canonical destination path.
    /// @param creds Caller credentials.
    /// @return Zero when valid, or negative errno.
    int64_t validateRenameSource(int32_t oldIdx, victorios::types::StringView oldView,
        victorios::types::StringView newView, const victorios::sys::ProcessCredentials& creds) const noexcept
    {
        const int64_t oldParentErr = checkParentRemove(oldView, creds);
        if (oldParentErr != 0LL)
            return oldParentErr;

        const VfsNode& oldNode = m_nodes[static_cast<size_t>(oldIdx)];
        if (oldNode.readOnly || (oldNode.kind == NodeKind::CharDevice) || (oldView.size() <= 1U))
            return victorios::abi::kErrPermission;
        const int64_t oldStickyErr = checkStickyRemove(oldView, oldNode, creds);
        if (oldStickyErr != 0LL)
            return oldStickyErr;
        if (victorios::sys::isStrictDescendantPath(newView, oldView))
            return victorios::abi::kErrInvalidArg;
        const int64_t parentErr = checkParentCreate(newView, creds);
        if (parentErr != 0LL)
            return parentErr;
        return oldNode.kind == NodeKind::Directory ? checkDirRenameLengths(oldIdx, oldView, newView.size()) : 0LL;
    }

    /// @brief Verify that moving directory `oldView` to length `newLen` keeps all descendants within bounds.
    /// @param oldIdx Source directory node index.
    /// @param oldView Canonical source directory path.
    /// @param newLen Byte length of the destination directory path.
    /// @return Zero when all descendants fit, or `kErrNameTooLong`.
    int64_t checkDirRenameLengths(int32_t oldIdx, victorios::types::StringView oldView, size_t newLen) const noexcept
    {
        for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
            if ((m_nodes[i].kind == NodeKind::Unused) || (i == static_cast<size_t>(oldIdx)))
                continue;
            size_t plen = 0U;
            while ((plen < kMaxVfsPathLen) && (m_nodes[i].path[plen] != '\0'))
                ++plen;
            const victorios::types::StringView childView(m_nodes[i].path, plen);
            if (victorios::sys::isStrictDescendantPath(childView, oldView)
                && (newLen + (plen - oldView.size()) >= kMaxVfsPathLen))
                return victorios::abi::kErrNameTooLong;
        }
        return 0LL;
    }

    /// @brief Validate and remove an existing destination entry overwritten by `rename()`.
    /// @param oldIdx Source VFS node index.
    /// @param newIdx Existing destination node index, or `-1` when absent.
    /// @param newView Canonical destination path.
    /// @param creds Caller credentials.
    /// @return Zero when ready to move, or negative errno.
    int64_t replaceRenameTarget(int32_t oldIdx, int32_t newIdx, victorios::types::StringView newView,
        const victorios::sys::ProcessCredentials& creds) noexcept
    {
        if (newIdx < 0)
            return 0LL;
        const VfsNode& oldNode     = m_nodes[static_cast<size_t>(oldIdx)];
        const VfsNode& target      = m_nodes[static_cast<size_t>(newIdx)];
        const VfsNode& targetOwner = m_nodes[static_cast<size_t>(ownerIndexOf(newIdx))];
        if (targetOwner.readOnly || (target.kind == NodeKind::CharDevice))
            return victorios::abi::kErrPermission;
        const int64_t newStickyErr = checkStickyRemove(newView, targetOwner, creds);
        if (newStickyErr != 0LL)
            return newStickyErr;
        if ((oldNode.kind == NodeKind::Directory) && (target.kind != NodeKind::Directory))
            return victorios::abi::kErrNotDir;
        if ((oldNode.kind != NodeKind::Directory) && (target.kind == NodeKind::Directory))
            return victorios::abi::kErrIsDir;
        if ((target.kind == NodeKind::Directory) && directoryHasChildren(newView))
            return victorios::abi::kErrNotEmpty;
        if (newIdx != oldIdx)
            removeEntry(newIdx);
        return 0LL;
    }

    /// @brief Rewrite stored canonical paths for every descendant under a renamed directory.
    /// @param oldIdx Renamed directory node index.
    /// @param oldView Previous canonical directory path.
    /// @param newView New canonical directory path.
    void rewriteMovedDescendants(
        int32_t oldIdx, victorios::types::StringView oldView, victorios::types::StringView newView) noexcept
    {
        for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
            if ((m_nodes[i].kind == NodeKind::Unused) || (i == static_cast<size_t>(oldIdx)))
                continue;
            size_t plen = 0U;
            while ((plen < kMaxVfsPathLen) && (m_nodes[i].path[plen] != '\0'))
                ++plen;
            const victorios::types::StringView childView(m_nodes[i].path, plen);
            if (!victorios::sys::isStrictDescendantPath(childView, oldView))
                continue;
            char updated[kMaxVfsPathLen] { };
            const size_t suffixLen = plen - oldView.size();
            for (size_t k = 0U; k < newView.size(); ++k)
                updated[k] = newView[k];
            for (size_t k = 0U; k < suffixLen; ++k)
                updated[newView.size() + k] = m_nodes[i].path[oldView.size() + k];
            updated[newView.size() + suffixLen] = '\0';
            for (size_t k = 0U; k <= newView.size() + suffixLen; ++k)
                m_nodes[i].path[k] = updated[k];
        }
    }

    /// @brief Link a newly created directory entry to an existing backing inode.
    /// @param dst Newly allocated hard-link entry node.
    /// @param src Backing data-owning node.
    /// @param srcOwn Index of `src` in `m_nodes`.
    void attachHardLinkNode(VfsNode& dst, const VfsNode& src, int32_t srcOwn) noexcept
    {
        dst.ownerIdx = srcOwn;
        dst.uid      = src.uid;
        dst.gid      = src.gid;
        dst.atimeSec = src.atimeSec;
        dst.mtimeSec = src.mtimeSec;
        dst.ctimeSec = src.ctimeSec;
        ++m_nodes[static_cast<size_t>(srcOwn)].nlink;
    }

    /// @brief Check whether caller credentials permit updating `uid` and `gid` on `owner`.
    /// @param owner Backing data-owning VFS node.
    /// @param uid Requested user identifier, or `kNoId` to keep unchanged.
    /// @param gid Requested group identifier, or `kNoId` to keep unchanged.
    /// @param creds Caller credentials.
    /// @return True when ownership modification is permitted.
    static bool canChangeOwnership(
        const VfsNode& owner, uint32_t uid, uint32_t gid, const victorios::sys::ProcessCredentials& creds) noexcept
    {
        if ((uid != victorios::sys::kNoId) && !creds.isRoot())
            return false;
        if ((gid != victorios::sys::kNoId) && !creds.isRoot() && ((creds.euid != owner.uid) || !creds.inGroup(gid)))
            return false;
        return true;
    }

    /// @brief Validate that `nodeIdx` refers to a writable regular file for `truncateNode()`.
    /// @param nodeIdx Open VFS node index.
    /// @param creds Caller credentials.
    /// @param outOwnerIdx Output backing owner node index on success.
    /// @return Zero when valid, or negative errno.
    int64_t validateTruncateTarget(
        int32_t nodeIdx, const victorios::sys::ProcessCredentials& creds, int32_t& outOwnerIdx) const noexcept
    {
        if ((nodeIdx < 0) || (static_cast<size_t>(nodeIdx) >= kMaxVfsNodes))
            return victorios::abi::kErrBadCap;
        const VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind != NodeKind::File)
            return node.kind == NodeKind::Directory ? victorios::abi::kErrIsDir : victorios::abi::kErrBadCap;
        outOwnerIdx          = ownerIndexOf(nodeIdx);
        const VfsNode& owner = m_nodes[static_cast<size_t>(outOwnerIdx)];
        if (owner.readOnly)
            return victorios::abi::kErrPermission;
        if (!victorios::sys::checkFileAccess(creds, owner.mode, owner.uid, owner.gid, victorios::sys::kAccessWrite))
            return victorios::abi::kErrPermission;
        return 0LL;
    }

    /// @brief Expand a symbolic link target inside an active `chroot` jail.
    /// @param parentDir Normalised parent directory containing the symlink.
    /// @param symTarget Raw symlink target string.
    /// @param base Destination buffer for the expanded base path.
    /// @param baseCap Byte capacity of `base`.
    /// @param baseLen Output length of `base`.
    /// @return Zero on success, or negative errno.
    int64_t expandChrootSymlink(victorios::types::StringView parentDir, victorios::types::StringView symTarget,
        char* base, size_t baseCap, size_t& baseLen) const noexcept
    {
        if (!isPathWithinChroot(parentDir))
            return victorios::abi::kErrNoEnt;
        char relNorm[kMaxVfsPathLen] { };
        size_t relNormLen = 0U;
        if (symTarget[0] == '/') {
            if (!normalizePath(symTarget, relNorm, sizeof(relNorm), relNormLen))
                return victorios::abi::kErrInvalidArg;
        } else {
            const char* relPtr  = (parentDir.size() == m_chrootLen) ? "/" : (parentDir.data() + m_chrootLen);
            const size_t relLen = (parentDir.size() == m_chrootLen) ? 1U : (parentDir.size() - m_chrootLen);
            if (!resolvePath(
                    victorios::types::StringView(relPtr, relLen), symTarget, relNorm, sizeof(relNorm), relNormLen))
                return victorios::abi::kErrNameTooLong;
        }
        if (m_chrootLen + relNormLen >= baseCap)
            return victorios::abi::kErrNameTooLong;
        for (size_t k = 0U; k < m_chrootLen; ++k)
            base[k] = m_chrootDir[k];
        const size_t copyOff = ((relNormLen == 1U) && (relNorm[0] == '/')) ? 1U : 0U;
        for (size_t k = copyOff; k < relNormLen; ++k)
            base[m_chrootLen + k - copyOff] = relNorm[k];
        baseLen       = m_chrootLen + (relNormLen - copyOff);
        base[baseLen] = '\0';
        return 0LL;
    }

    /// @brief Return the parent directory slice of prefix `cur[0..pos)`.
    /// @param cur Active path buffer.
    /// @param pos End index of the component prefix inside `cur`.
    /// @return Parent directory `StringView` (`"/"` for top-level entries).
    static victorios::types::StringView parentDirSlice(const char* cur, size_t pos) noexcept
    {
        size_t slash = pos - 1U;
        while ((slash > 0U) && (cur[slash] != '/'))
            --slash;
        return victorios::types::StringView(cur, slash == 0U ? 1U : slash);
    }

    /// @brief Substitute one symbolic link prefix at `pos` inside `cur` and re-normalise.
    /// @param cur Active path buffer updated in place.
    /// @param curLen Active path length updated in place.
    /// @param pos End index of the symlink prefix inside `cur`.
    /// @param pNode Symlink VFS node providing `targetPath`.
    /// @return Zero on success, or negative errno.
    int64_t expandSymlinkAt(char* cur, size_t& curLen, size_t pos, const VfsNode& pNode) const noexcept
    {
        const size_t symLen = cStringLen(pNode.targetPath);
        if (symLen == 0U)
            return victorios::abi::kErrNoEnt;

        const victorios::types::StringView parentDir = parentDirSlice(cur, pos);
        const victorios::types::StringView symTarget(pNode.targetPath, symLen);

        char base[kMaxVfsPathLen] { };
        size_t baseLen = 0U;
        if (m_chrootLen > 1U) {
            const int64_t chrootErr = expandChrootSymlink(parentDir, symTarget, base, sizeof(base), baseLen);
            if (chrootErr != 0LL)
                return chrootErr;
        } else if (!resolvePath(parentDir, symTarget, base, sizeof(base), baseLen)) {
            return victorios::abi::kErrNameTooLong;
        }
        // else: intentionally unhandled

        const size_t suffixLen = curLen - pos;
        if (baseLen + suffixLen >= sizeof(base))
            return victorios::abi::kErrNameTooLong;
        for (size_t s = 0U; s < suffixLen; ++s)
            base[baseLen + s] = cur[pos + s];
        return normalizePath(victorios::types::StringView(base, baseLen + suffixLen), cur, kMaxVfsPathLen, curLen)
            ? 0LL
            : victorios::abi::kErrInvalidArg;
    }

    /// @brief Scan `cur` once for non-directory intermediates or a symlink to expand.
    /// @param cur Active path buffer updated when a symlink expands.
    /// @param curLen Active path length updated when a symlink expands.
    /// @param followFinal True to expand a trailing symbolic link.
    /// @param outExpanded Output flag set to true when one symlink was expanded.
    /// @return Zero on success, or negative errno on error.
    int64_t stepSymlinkResolution(char* cur, size_t& curLen, bool followFinal, bool& outExpanded) const noexcept
    {
        outExpanded = false;
        for (size_t pos = 1U; pos <= curLen; ++pos) {
            if ((pos < curLen) && (cur[pos] != '/'))
                continue;
            const bool isFinal = (pos == curLen);
            const int32_t pIdx = findNodeIndex(victorios::types::StringView(cur, pos));
            if (pIdx < 0)
                continue;
            const VfsNode& pNode = m_nodes[static_cast<size_t>(pIdx)];
            if (!isFinal && (pNode.kind != NodeKind::Directory) && (pNode.kind != NodeKind::Symlink))
                return victorios::abi::kErrNotDir;
            if ((pNode.kind == NodeKind::Symlink) && (!isFinal || followFinal)) {
                outExpanded = true;
                return expandSymlinkAt(cur, curLen, pos, pNode);
            }
        }
        return 0LL;
    }

    /// @brief Resolve rawPath across parent and optionally final symbolic link components.
    /// @param rawPath Input POSIX path string.
    /// @param followFinal True to follow a trailing symbolic link, or false for `lstat`/`unlink`.
    /// @param out Output buffer, length, and resolved node index descriptor.
    /// @return Zero when `out.idx >= 0`, `kErrNoEnt` when absent, or `kErrInvalidArg`/`kErrLoop`/`kErrNotDir`.
    int64_t resolvePathWithSymlinks(
        victorios::types::StringView rawPath, bool followFinal, ResolvedPathOut& out) const noexcept
    {
        out.idx = -1;
        out.len = 0U;
        if ((out.buf == nullptr) || (out.cap < 2U))
            return victorios::abi::kErrInvalidArg;
        if (!normalizePath(rawPath, out.buf, out.cap, out.len))
            return victorios::abi::kErrInvalidArg;

        char cur[kMaxVfsPathLen] { };
        size_t curLen = out.len;
        for (size_t i = 0U; i <= curLen; ++i)
            cur[i] = out.buf[i];

        for (size_t hop = 0U; hop < 8U; ++hop) {
            bool expanded         = false;
            const int64_t stepErr = stepSymlinkResolution(cur, curLen, followFinal, expanded);
            if (stepErr != 0LL) {
                if (stepErr == victorios::abi::kErrNoEnt) {
                    out.buf[0] = '\0';
                    out.len    = 0U;
                }
                return stepErr;
            }
            if (!expanded) {
                const victorios::types::StringView finalView(cur, curLen);
                if (!isPathWithinChroot(finalView)) {
                    out.buf[0] = '\0';
                    out.len    = 0U;
                    return victorios::abi::kErrNoEnt;
                }
                for (size_t i = 0U; i <= curLen; ++i)
                    out.buf[i] = cur[i];
                out.len = curLen;
                out.idx = findNodeIndex(finalView);
                return out.idx >= 0 ? 0LL : victorios::abi::kErrNoEnt;
            }
        }
        return victorios::abi::kErrLoop;
    }

    /// @brief Check whether directory `dirPath` contains any direct or nested child nodes.
    /// @param dirPath Normalised canonical directory path.
    /// @return True when at least one child path begins with `dirPath/`.
    bool directoryHasChildren(victorios::types::StringView dirPath) const noexcept
    {
        for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
            if (m_nodes[i].kind == NodeKind::Unused)
                continue;
            const char* p = m_nodes[i].path;
            size_t plen   = 0U;
            while ((plen < kMaxVfsPathLen) && (p[plen] != '\0'))
                ++plen;
            if ((plen <= dirPath.size() + 1U) || (p[dirPath.size()] != '/'))
                continue;
            bool match = true;
            for (size_t k = 0U; k < dirPath.size(); ++k) {
                if (p[k] != dirPath[k]) {
                    match = false;
                    break;
                }
            }
            if (match)
                return true;
        }
        return false;
    }

    /// @brief Compare a normalised VFS path against a node path buffer.
    /// @param nodePath Null-terminated path inside VfsNode.
    /// @param want Target StringView to compare.
    /// @return True when paths match identically.
    static bool pathEquals(const char* nodePath, victorios::types::StringView want) noexcept
    {
        size_t len = 0U;
        while ((len < kMaxVfsPathLen) && (nodePath[len] != '\0'))
            ++len;
        if (len != want.size())
            return false;
        for (size_t i = 0U; i < len; ++i) {
            if (nodePath[i] != want[i])
                return false;
        }
        return true;
    }

    /// @brief Search m_nodes for an active entry matching exact normalised path.
    /// @param normPath Canonical normalised path.
    /// @return Node index on hit, or -1 when missing.
    int32_t findNodeIndex(victorios::types::StringView normPath) const noexcept
    {
        for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
            if ((m_nodes[i].kind != NodeKind::Unused) && pathEquals(m_nodes[i].path, normPath))
                return static_cast<int32_t>(i);
        }
        return -1;
    }

    /// @brief Allocate a VFS node slot directly for a normalised canonical path.
    /// @param normPath Normalised canonical absolute path.
    /// @param kind Node classification.
    /// @param readOnly Write-protection flag.
    /// @param mode Unix permission mode bits (`0777`).
    /// @return Allocated node index, or -1 when full.
    int32_t createNodeRaw(
        victorios::types::StringView normPath, NodeKind kind, bool readOnly, uint32_t mode = 0x1A4U) noexcept
    {
        if (normPath.empty() || (normPath.size() >= kMaxVfsPathLen))
            return -1;
        for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
            if (m_nodes[i].kind == NodeKind::Unused) {
                clearNode(m_nodes[i]);
                m_nodes[i].kind      = kind;
                m_nodes[i].mode      = mode & 0xFFFU;
                m_nodes[i].sizeBytes = 0U;
                m_nodes[i].readOnly  = readOnly;
                for (size_t c = 0U; c < normPath.size(); ++c)
                    m_nodes[i].path[c] = normPath[c];
                m_nodes[i].path[normPath.size()] = '\0';
                return static_cast<int32_t>(i);
            }
        }
        return -1;
    }

    /// @brief Verify search (execute) permission on every existing parent directory of normPath.
    /// @param normPath Normalised canonical absolute path.
    /// @param creds Caller credentials used for the `DAC` check.
    /// @return Zero when search is permitted, or `kErrPermission` when denied.
    int64_t checkSearchPerm(
        victorios::types::StringView normPath, const victorios::sys::ProcessCredentials& creds) const noexcept
    {
        if (creds.isRoot())
            return 0LL;
        for (size_t pos = 1U; pos < normPath.size(); ++pos) {
            if (normPath[pos] != '/')
                continue;
            const int32_t pIdx = findNodeIndex(victorios::types::StringView(normPath.data(), pos));
            if (pIdx < 0)
                return victorios::abi::kErrNoEnt;
            const VfsNode& pNode = m_nodes[static_cast<size_t>(pIdx)];
            if (pNode.kind != NodeKind::Directory)
                return victorios::abi::kErrNotDir;
            if (!victorios::sys::checkFileAccess(creds, pNode.mode, pNode.uid, pNode.gid, victorios::sys::kAccessExec))
                return victorios::abi::kErrPermission;
        }
        return 0LL;
    }

    /// @brief Extract the immediate parent directory path of a normalised absolute path.
    /// @param normPath Normalised canonical absolute path with length >= 2.
    /// @param outBuf Destination buffer receiving the parent path.
    /// @param outCap Byte capacity of outBuf.
    /// @param outLen Output parent path length excluding null terminator.
    /// @return True when a parent component was extracted into outBuf.
    static bool parentPathOf(
        victorios::types::StringView normPath, char* outBuf, size_t outCap, size_t& outLen) noexcept
    {
        if ((normPath.size() <= 1U) || (outBuf == nullptr) || (outCap < 2U))
            return false;
        size_t lastSlash = normPath.size() - 1U;
        while ((lastSlash > 0U) && (normPath[lastSlash] != '/'))
            --lastSlash;
        const size_t parentLen = (lastSlash == 0U) ? 1U : lastSlash;
        if (parentLen + 1U > outCap)
            return false;
        for (size_t i = 0U; i < parentLen; ++i)
            outBuf[i] = normPath[i];
        outBuf[parentLen] = '\0';
        outLen            = parentLen;
        return true;
    }

    /// @brief Verify write and search permission on the parent directory for node creation.
    /// @param normPath Normalised canonical absolute path of the new node.
    /// @param creds Caller credentials used for the `DAC` check.
    /// @return Zero when creation is permitted, or negative errno.
    int64_t checkParentCreate(
        victorios::types::StringView normPath, const victorios::sys::ProcessCredentials& creds) const noexcept
    {
        if (normPath.empty() || !isPathWithinChroot(normPath))
            return victorios::abi::kErrNoEnt;
        const int64_t searchErr = checkSearchPerm(normPath, creds);
        if (searchErr != 0LL)
            return searchErr;
        char parentBuf[kMaxVfsPathLen] { };
        size_t parentLen = 0U;
        if (!parentPathOf(normPath, parentBuf, sizeof(parentBuf), parentLen))
            return victorios::abi::kErrExist;
        const int32_t parentIdx = findNodeIndex(victorios::types::StringView(parentBuf, parentLen));
        if (parentIdx < 0)
            return victorios::abi::kErrNoEnt;
        const VfsNode& parent = m_nodes[static_cast<size_t>(parentIdx)];
        if (parent.kind != NodeKind::Directory)
            return victorios::abi::kErrNotDir;
        if (!victorios::sys::checkFileAccess(
                creds, parent.mode, parent.uid, parent.gid, victorios::sys::kAccessWrite | victorios::sys::kAccessExec))
            return victorios::abi::kErrPermission;
        return 0LL;
    }

    /// @brief Verify write and search permission on the parent directory for node removal.
    /// @param normPath Normalised canonical absolute path of the removed node.
    /// @param creds Caller credentials used for the `DAC` check.
    /// @return Zero when removal is permitted, or negative errno.
    int64_t checkParentRemove(
        victorios::types::StringView normPath, const victorios::sys::ProcessCredentials& creds) const noexcept
    {
        return checkParentCreate(normPath, creds);
    }

    /// @brief Apply the sticky-bit removal rule against the parent of normPath.
    /// @param normPath Normalised canonical absolute path of the removed node.
    /// @param child Node being removed.
    /// @param creds Caller credentials used for the `DAC` check.
    /// @return Zero when removal is permitted, or `kErrPermission` when denied.
    int64_t checkStickyRemove(victorios::types::StringView normPath, const VfsNode& child,
        const victorios::sys::ProcessCredentials& creds) const noexcept
    {
        char parentBuf[kMaxVfsPathLen] { };
        size_t parentLen = 0U;
        if (!parentPathOf(normPath, parentBuf, sizeof(parentBuf), parentLen))
            return 0LL;
        const int32_t parentIdx = findNodeIndex(victorios::types::StringView(parentBuf, parentLen));
        if (parentIdx < 0)
            return 0LL;
        const VfsNode& parent = m_nodes[static_cast<size_t>(parentIdx)];
        if (!victorios::sys::canRemoveInDir(creds, parent.mode, parent.uid, child.uid))
            return victorios::abi::kErrPermission;
        return 0LL;
    }

    /// @brief Verify that the immediate parent directory of normPath exists as a Directory.
    /// @param normPath Normalised canonical absolute path with length >= 2.
    /// @return Zero if parent is a valid Directory, or negative errno.
    int64_t validateParentDirectory(victorios::types::StringView normPath) const noexcept
    {
        if (normPath.size() <= 1U)
            return victorios::abi::kErrExist;
        size_t lastSlash = normPath.size() - 1U;
        while ((lastSlash > 0U) && (normPath[lastSlash] != '/'))
            --lastSlash;
        const size_t parentLen  = (lastSlash == 0U) ? 1U : lastSlash;
        const int32_t parentIdx = findNodeIndex(victorios::types::StringView(normPath.data(), parentLen));
        if (parentIdx < 0)
            return victorios::abi::kErrNoEnt;
        if (m_nodes[static_cast<size_t>(parentIdx)].kind != NodeKind::Directory)
            return victorios::abi::kErrNotDir;
        return 0LL;
    }

    /// @brief Auto-create intermediate parent directories when mounting flat TAR entries.
    /// @param normPath Normalised canonical path of the TAR entry.
    void ensureParentDirs(victorios::types::StringView normPath) noexcept
    {
        for (size_t i = 1U; i < normPath.size(); ++i) {
            if (normPath[i] == '/') {
                const victorios::types::StringView prefix(normPath.data(), i);
                if (findNodeIndex(prefix) < 0)
                    (void)createNodeRaw(prefix, NodeKind::Directory, false, 0x1EDU);
            }
        }
    }

    /// @brief Fixed array of VFS directory, file, and character device entries.
    VfsNode m_nodes[kMaxVfsNodes] { };
    /// @brief Fixed pool of circular POSIX pipe buffers.
    PipeBuffer m_pipes[kMaxVfsPipes] { };
    /// @brief Active `chroot` directory prefix confining symlink resolution.
    char m_chrootDir[kMaxVfsPathLen] { '/', '\0' };
    /// @brief Byte length of `m_chrootDir` excluding null terminator.
    size_t m_chrootLen { 1U };
};

} // namespace victorios::fs
