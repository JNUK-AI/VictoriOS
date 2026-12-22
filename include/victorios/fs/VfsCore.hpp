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

/// @brief Maximum byte length of a normalized Virtual File System (VFS) path including null terminator.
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

/// @brief Open flag authorizing creation of a missing regular file.
inline constexpr uint32_t kOpenCreate = 0x40U;

/// @brief Open flag failing with `EEXIST` when combined with `kOpenCreate` on an existing path.
inline constexpr uint32_t kOpenExcl = 0x80U;

/// @brief Open flag truncating an existing writable file to zero bytes.
inline constexpr uint32_t kOpenTrunc = 0x200U;

/// @brief Open flag appending writes to the current end of file.
inline constexpr uint32_t kOpenAppend = 0x400U;

/// @brief Open flag requesting non-blocking pipe or device access.
inline constexpr uint32_t kOpenNonBlock = 0x800U;

/// @brief Open flag authorizing opening a directory handle for reading entries.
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
    /// @brief Hardware Complementary Metal-Oxide-Semiconductor (`CMOS`) Real-Time Clock (`RTC`) device (`/dev/rtc`, `/dev/rtc0`).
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
    /// @brief Symbolic link redirecting lookups to another normalized path.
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
    uint32_t mode { 0644U };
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

/// @brief Fixed-capacity Virtual File System tree with TAR mounting and POSIX pipes.
class VfsCore {
public:
    /// @brief Construct an uninitialized VfsCore instance.
    constexpr VfsCore() noexcept = default;

    /// @brief Normalize rawPath by collapsing slashes and resolving "." and ".." segments.
    /// @param rawPath Input absolute or relative POSIX path string.
    /// @param outBuf Destination character buffer receiving the canonical null-terminated path.
    /// @param outCap Byte capacity of outBuf (must be >= 2).
    /// @param outLen Output length of the normalized path excluding null byte.
    /// @return True when rawPath normalized cleanly within outCap.
    static bool normalizePath(victorios::types::StringView rawPath, char* outBuf, size_t outCap,
        size_t& outLen) noexcept
    {
        if (rawPath.empty() || outBuf == nullptr || outCap < 2U)
            return false;

        size_t pos = 0U;
        outBuf[0] = '/';
        size_t cursor = 1U;

        while (pos < rawPath.size()) {
            while (pos < rawPath.size() && rawPath[pos] == '/')
                ++pos;
            if (pos >= rawPath.size())
                break;

            const size_t segStart = pos;
            while (pos < rawPath.size() && rawPath[pos] != '/')
                ++pos;
            const size_t segLen = pos - segStart;

            if (segLen == 1U && rawPath[segStart] == '.')
                continue;
            if (segLen == 2U && rawPath[segStart] == '.' && rawPath[segStart + 1U] == '.') {
                if (cursor > 1U) {
                    --cursor;
                    while (cursor > 1U && outBuf[cursor - 1U] != '/')
                        --cursor;
                    if (cursor > 1U)
                        --cursor;
                }
                continue;
            }

            const size_t needed = (cursor == 1U ? 0U : 1U) + segLen;
            if (cursor + needed >= outCap)
                return false;

            if (cursor > 1U)
                outBuf[cursor++] = '/';
            for (size_t i = 0U; i < segLen; ++i)
                outBuf[cursor++] = rawPath[segStart + i];
        }

        if (cursor == 0U)
            cursor = 1U;
        outBuf[cursor] = '\0';
        outLen = cursor;
        return true;
    }

    /// @brief Resolve rawPath relative to cwd into a canonical null-terminated path.
    /// @param cwd Current working directory starting with '/'.
    /// @param rawPath Input absolute or relative POSIX path.
    /// @param outBuf Destination character buffer.
    /// @param outCap Byte capacity of outBuf.
    /// @param outLen Output length of the normalized path excluding null byte.
    /// @return True when resolution succeeded within outCap.
    static bool resolvePath(victorios::types::StringView cwd, victorios::types::StringView rawPath,
        char* outBuf, size_t outCap, size_t& outLen) noexcept
    {
        if (rawPath.empty())
            return false;
        if (rawPath[0] == '/')
            return normalizePath(rawPath, outBuf, outCap, outLen);

        char joined[kMaxVfsPathLen] { };
        size_t pos = 0U;
        if (cwd.empty() || cwd[0] != '/') {
            joined[pos++] = '/';
        } else {
            if (cwd.size() >= sizeof(joined))
                return false;
            for (size_t i = 0U; i < cwd.size(); ++i)
                joined[pos++] = cwd[i];
        }
        if (pos > 0U && joined[pos - 1U] != '/') {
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

    /// @brief Initialize root directories and `/dev/console`, `/dev/null`, and `/dev/zero` devices.
    void initialize() noexcept
    {
        for (size_t i = 0U; i < kMaxVfsNodes; ++i)
            clearNode(m_nodes[i]);
        for (size_t i = 0U; i < kMaxVfsPipes; ++i)
            m_pipes[i].reset();
        m_chrootDir[0] = '/';
        m_chrootDir[1] = '\0';
        m_chrootLen = 1U;

        (void)createNodeRaw("/", NodeKind::Directory, false, 0755U);
        (void)createNodeRaw("/dev", NodeKind::Directory, false, 0755U);
        const int32_t conIdx = createNodeRaw("/dev/console", NodeKind::CharDevice, false, 0666U);
        if (conIdx >= 0)
            m_nodes[static_cast<size_t>(conIdx)].deviceKind = DeviceKind::Console;
        const int32_t nullIdx = createNodeRaw("/dev/null", NodeKind::CharDevice, false, 0666U);
        if (nullIdx >= 0)
            m_nodes[static_cast<size_t>(nullIdx)].deviceKind = DeviceKind::Null;
        const int32_t zeroIdx = createNodeRaw("/dev/zero", NodeKind::CharDevice, false, 0666U);
        if (zeroIdx >= 0)
            m_nodes[static_cast<size_t>(zeroIdx)].deviceKind = DeviceKind::Zero;
        const int32_t rtc0Idx = createNodeRaw("/dev/rtc0", NodeKind::CharDevice, false, 0644U);
        if (rtc0Idx >= 0)
            m_nodes[static_cast<size_t>(rtc0Idx)].deviceKind = DeviceKind::Rtc;
        const int32_t rtcIdx = createNodeRaw("/dev/rtc", NodeKind::CharDevice, false, 0644U);
        if (rtcIdx >= 0)
            m_nodes[static_cast<size_t>(rtcIdx)].deviceKind = DeviceKind::Rtc;
        const int32_t ptmxIdx = createNodeRaw("/dev/ptmx", NodeKind::CharDevice, false, 0666U);
        if (ptmxIdx >= 0)
            m_nodes[static_cast<size_t>(ptmxIdx)].deviceKind = DeviceKind::Ptmx;
        (void)createNodeRaw("/dev/pts", NodeKind::Directory, false, 0755U);
        (void)createNodeRaw("/etc", NodeKind::Directory, false, 0755U);
        (void)createNodeRaw("/bin", NodeKind::Directory, false, 0755U);
        (void)createNodeRaw("/tmp", NodeKind::Directory, false, 0777U | victorios::sys::kModeSticky);
        (void)createNodeRaw("/root", NodeKind::Directory, false, 0755U);
        (void)createNodeRaw("/proc", NodeKind::Directory, false, 0555U);
        (void)createNodeRaw("/usr", NodeKind::Directory, false, 0755U);
        (void)createNodeRaw("/usr/lib", NodeKind::Directory, false, 0755U);
        (void)createNodeRaw("/usr/lib/locale", NodeKind::Directory, false, 0755U);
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
            m_chrootLen = 1U;
            return;
        }
        for (size_t i = 0U; i <= normLen; ++i)
            m_chrootDir[i] = norm[i];
        m_chrootLen = normLen;
    }

    /// @brief Check whether a normalized path lies inside the active `chroot` jail.
    /// @param path Normalized absolute path.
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
        return path.size() == m_chrootLen || path[m_chrootLen] == '/';
    }

    /// @brief Compare two StringView slices for exact byte equality.
    /// @param a First string slice.
    /// @param b Second string slice.
    /// @return True when length and bytes match.
    static constexpr bool viewsEqual(
        victorios::types::StringView a, victorios::types::StringView b) noexcept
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
    /// @param path Normalized absolute file path inside the Virtual File System (VFS).
    /// @return True for `/etc/passwd`, `/etc/group`, `/etc/shells`, `/etc/shadow`, and `/etc/gshadow`.
    static constexpr bool isWritableSystemDb(victorios::types::StringView path) noexcept
    {
        return viewsEqual(path, "/etc/passwd") || viewsEqual(path, "/etc/group")
            || viewsEqual(path, "/etc/shells") || viewsEqual(path, "/etc/shadow")
            || viewsEqual(path, "/etc/gshadow");
    }

    /// @brief Populate read-only nodes from an in-memory Uniform Standard Tape Archive (USTAR) image.
    /// @param archive Full TAR image byte span.
    /// @return Count of files and directories imported into VfsCore.
    size_t mountTarArchive(victorios::types::Span<const uint8_t> archive) noexcept
    {
        size_t imported = 0U;
        (void)TarArchive::forEachEntry(archive, [&](const TarEntryView& entry) {
            if (entry.name.empty() || entry.name.size() + 2U > kMaxVfsPathLen)
                return;

            char raw[kMaxVfsPathLen] { };
            raw[0] = '/';
            for (size_t i = 0U; i < entry.name.size(); ++i)
                raw[1U + i] = entry.name[i];

            char norm[kMaxVfsPathLen] { };
            size_t normLen = 0U;
            if (!normalizePath(victorios::types::StringView(raw, 1U + entry.name.size()), norm,
                    sizeof(norm), normLen))
                return;

            const victorios::types::StringView normView(norm, normLen);
            ensureParentDirs(normView);
            if (findNodeIndex(normView) >= 0) {
                ++imported;
                return;
            }

            const NodeKind kind = entry.isDirectory
                ? NodeKind::Directory
                : (entry.isSymlink ? NodeKind::Symlink : NodeKind::File);
            const bool inlineWritable = !entry.isDirectory && !entry.isSymlink
                && entry.data.size() <= kMaxInlineFileBytes && isWritableSystemDb(normView);
            const bool readOnly = !entry.isDirectory && !inlineWritable;
            const uint32_t mode = entry.isSymlink ? 0777U : (entry.mode & 07777U);
            const int32_t idx = createNodeRaw(normView, kind, readOnly, mode);
            if (idx < 0)
                return;

            VfsNode& node = m_nodes[static_cast<size_t>(idx)];
            if (entry.isSymlink && !entry.linkTarget.empty()) {
                const size_t copyLen = entry.linkTarget.size() < (kMaxVfsPathLen - 1U)
                    ? entry.linkTarget.size()
                    : (kMaxVfsPathLen - 1U);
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
                node.sizeBytes = entry.data.size();
            }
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
    int64_t open(victorios::types::StringView rawPath, uint32_t flags, int32_t& outNodeIdx,
        uint32_t mode = 0644U,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t existing = -1;
        const int64_t resErr = resolvePathWithSymlinks(
            rawPath, true, resolved, sizeof(resolved), resolvedLen, existing);
        if (resErr == victorios::abi::kErrLoop || resErr == victorios::abi::kErrInvalidArg)
            return resErr;

        if (existing >= 0) {
            if ((flags & (kOpenCreate | kOpenExcl)) == (kOpenCreate | kOpenExcl))
                return victorios::abi::kErrExist;
            const int64_t searchErr = checkSearchPerm(
                victorios::types::StringView(resolved, resolvedLen), creds);
            if (searchErr != 0LL)
                return searchErr;
            VfsNode& node = m_nodes[static_cast<size_t>(existing)];
            const int32_t own = ownerIndexOf(existing);
            VfsNode& owner = m_nodes[static_cast<size_t>(own)];
            if (node.kind == NodeKind::Directory && (flags & kOpenDirectory) == 0U)
                return victorios::abi::kErrIsDir;
            if (node.kind != NodeKind::Directory && (flags & kOpenDirectory) != 0U)
                return victorios::abi::kErrNotDir;
            const uint32_t acc = flags & 3U;
            const bool wantsWrite = (acc == kOpenWriteOnly) || (acc == kOpenReadWrite)
                || ((flags & kOpenTrunc) != 0U);
            if (owner.readOnly && wantsWrite)
                return victorios::abi::kErrPermission;
            uint32_t need = 0U;
            if (acc != kOpenWriteOnly)
                need |= victorios::sys::kAccessRead;
            if (wantsWrite)
                need |= victorios::sys::kAccessWrite;
            if (!victorios::sys::checkFileAccess(creds, owner.mode, owner.uid, owner.gid, need))
                return victorios::abi::kErrPermission;
            if (owner.kind == NodeKind::File && (flags & kOpenTrunc) != 0U) {
                owner.sizeBytes = 0U;
                if (!creds.isRoot())
                    owner.mode &= ~(victorios::sys::kModeSetUid | victorios::sys::kModeSetGid);
            }
            ++node.openRefCount;
            ++owner.dataOpenRefs;
            outNodeIdx = existing;
            return 0LL;
        }

        if ((flags & kOpenCreate) == 0U)
            return resErr == victorios::abi::kErrNotDir ? victorios::abi::kErrNotDir : victorios::abi::kErrNoEnt;

        const victorios::types::StringView pathView(resolved, resolvedLen);
        const int64_t parentErr = checkParentCreate(pathView, creds);
        if (parentErr != 0LL)
            return parentErr;

        const int32_t created = createNodeRaw(pathView, NodeKind::File, false, mode & 07777U);
        if (created < 0)
            return victorios::abi::kErrNoMem;

        m_nodes[static_cast<size_t>(created)].uid = creds.euid;
        m_nodes[static_cast<size_t>(created)].gid = creds.egid;
        m_nodes[static_cast<size_t>(created)].openRefCount = 1U;
        m_nodes[static_cast<size_t>(created)].dataOpenRefs = 1U;
        outNodeIdx = created;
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
        int32_t idx = -1;
        const int64_t err = resolvePathWithSymlinks(
            rawPath, followFinal, resolved, sizeof(resolved), resolvedLen, idx);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(
            victorios::types::StringView(resolved, resolvedLen), creds);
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
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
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
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
            return victorios::abi::kErrBadCap;
        VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        if (node.openRefCount > 0U)
            --node.openRefCount;
        const int32_t own = ownerIndexOf(nodeIdx);
        if (own >= 0 && m_nodes[static_cast<size_t>(own)].dataOpenRefs > 0U)
            --m_nodes[static_cast<size_t>(own)].dataOpenRefs;
        if (node.unlinked && node.openRefCount == 0U) {
            if (own == nodeIdx) {
                VfsNode& owner = m_nodes[static_cast<size_t>(own)];
                if (owner.nlink == 0U && owner.dataOpenRefs == 0U)
                    clearNode(owner);
            } else {
                clearNode(node);
                VfsNode& owner = m_nodes[static_cast<size_t>(own)];
                if (owner.kind != NodeKind::Unused && owner.nlink == 0U
                    && owner.dataOpenRefs == 0U)
                    clearNode(owner);
            }
        }
        return 0LL;
    }

    /// @brief Attach an external dynamically mapped writable buffer to a regular file node.
    /// @param nodeIdx Open writable File VFS node index.
    /// @param buffer Pointer to writable byte storage of size capacityBytes.
    /// @param capacityBytes Byte capacity of buffer.
    /// @return True when attached and prior inline bytes were copied cleanly.
    bool attachDynamicBuffer(int32_t nodeIdx, uint8_t* buffer, size_t capacityBytes) noexcept
    {
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes
            || buffer == nullptr || capacityBytes == 0U)
            return false;
        VfsNode& node = m_nodes[static_cast<size_t>(ownerIndexOf(nodeIdx))];
        if (node.kind != NodeKind::File || node.readOnly)
            return false;
        const uint8_t* src = node.dynData != nullptr ? node.dynData : node.data;
        const size_t copyBytes = node.sizeBytes < capacityBytes ? node.sizeBytes : capacityBytes;
        for (size_t i = 0U; i < copyBytes; ++i)
            buffer[i] = src[i];
        node.dynData = buffer;
        node.dynCapacity = capacityBytes;
        return true;
    }

    /// @brief Return the DeviceKind of an open VFS node index.
    /// @param nodeIdx Open VFS node index.
    /// @return DeviceKind value, or `DeviceKind::None` when out of bounds.
    constexpr DeviceKind nodeDeviceKind(int32_t nodeIdx) const noexcept
    {
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
            return DeviceKind::None;
        return m_nodes[static_cast<size_t>(nodeIdx)].deviceKind;
    }

    /// @brief Check whether a node slot has transitioned to Unused.
    /// @param nodeIdx VFS node index to inspect.
    /// @return True when out of bounds or Unused.
    constexpr bool isNodeUnused(int32_t nodeIdx) const noexcept
    {
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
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
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
            return victorios::abi::kErrBadCap;
        const VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        if (node.kind == NodeKind::Directory)
            return victorios::abi::kErrIsDir;
        if (node.kind == NodeKind::CharDevice) {
            if (node.deviceKind == DeviceKind::Null)
                return 0LL;
            if (node.deviceKind == DeviceKind::Zero) {
                for (size_t i = 0U; i < dst.size(); ++i)
                    dst[i] = 0U;
                return static_cast<int64_t>(dst.size());
            }
            return 0LL;
        }
        const VfsNode& data = m_nodes[static_cast<size_t>(ownerIndexOf(nodeIdx))];
        if (offset >= data.sizeBytes || dst.empty())
            return 0LL;

        const uint8_t* srcPtr = (data.externalData != nullptr)
            ? data.externalData
            : ((data.dynData != nullptr) ? data.dynData : data.data);
        const size_t avail = data.sizeBytes - static_cast<size_t>(offset);
        const size_t toRead = dst.size() < avail ? dst.size() : avail;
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
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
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

        const size_t capacity = data.dynData != nullptr ? data.dynCapacity : kMaxInlineFileBytes;
        if (offset >= capacity)
            return victorios::abi::kErrNoMem;

        uint8_t* dstPtr = data.dynData != nullptr ? data.dynData : data.data;
        const size_t cap = capacity - static_cast<size_t>(offset);
        const size_t toWrite = src.size() < cap ? src.size() : cap;
        for (size_t i = 0U; i < toWrite; ++i)
            dstPtr[static_cast<size_t>(offset) + i] = src[i];
        const size_t newEnd = static_cast<size_t>(offset) + toWrite;
        if (newEnd > data.sizeBytes)
            data.sizeBytes = newEnd;
        if (toWrite > 0U && node.kind == NodeKind::File && !creds.isRoot())
            data.mode &= ~(victorios::sys::kModeSetUid | victorios::sys::kModeSetGid);
        return static_cast<int64_t>(toWrite);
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
        int32_t idx = -1;
        const int64_t err = resolvePathWithSymlinks(
            rawPath, true, resolved, sizeof(resolved), resolvedLen, idx);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(
            victorios::types::StringView(resolved, resolvedLen), creds);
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
        int32_t idx = -1;
        const int64_t err = resolvePathWithSymlinks(
            rawPath, false, resolved, sizeof(resolved), resolvedLen, idx);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(
            victorios::types::StringView(resolved, resolvedLen), creds);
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
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
            return victorios::abi::kErrBadCap;
        const VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        const int32_t own = ownerIndexOf(nodeIdx);
        const VfsNode& owner = m_nodes[static_cast<size_t>(own)];

        outStat = VfsStat {
            .kind = node.kind,
            .deviceKind = node.deviceKind,
            .mode = owner.mode,
            .uid = owner.uid,
            .gid = owner.gid,
            .atimeSec = owner.atimeSec,
            .mtimeSec = owner.mtimeSec,
            .ctimeSec = owner.ctimeSec,
            .sizeBytes = owner.sizeBytes,
            .inode = static_cast<uint32_t>(own + 1),
            .dev = kVfsRamdiskDev,
            .nlink = owner.nlink,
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
        if (outBuf == nullptr || outCap == 0U)
            return victorios::abi::kErrInvalidArg;
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
            return victorios::abi::kErrBadCap;
        const VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused || node.unlinked)
            return victorios::abi::kErrBadCap;
        size_t len = 0U;
        while (len < kMaxVfsPathLen && node.path[len] != '\0')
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
    int64_t readDirEntry(int32_t dirNodeIdx, size_t entryIndex, char* outName, size_t outCap,
        VfsStat& outStat) const noexcept
    {
        if (dirNodeIdx < 0 || static_cast<size_t>(dirNodeIdx) >= kMaxVfsNodes
            || outName == nullptr || outCap == 0U)
            return victorios::abi::kErrBadCap;

        const VfsNode& dir = m_nodes[static_cast<size_t>(dirNodeIdx)];
        if (dir.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        if (dir.kind != NodeKind::Directory)
            return victorios::abi::kErrNotDir;

        size_t dirLen = 0U;
        while (dirLen < kMaxVfsPathLen && dir.path[dirLen] != '\0')
            ++dirLen;
        const bool isRoot = (dirLen == 1U && dir.path[0] == '/');

        size_t matched = 0U;
        for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
            if (m_nodes[i].kind == NodeKind::Unused || i == static_cast<size_t>(dirNodeIdx))
                continue;
            const char* p = m_nodes[i].path;
            size_t plen = 0U;
            while (plen < kMaxVfsPathLen && p[plen] != '\0')
                ++plen;

            size_t baseStart = 0U;
            if (isRoot) {
                if (plen < 2U || p[0] != '/')
                    continue;
                baseStart = 1U;
            } else {
                if (plen <= dirLen + 1U || p[dirLen] != '/')
                    continue;
                bool prefixMatch = true;
                for (size_t k = 0U; k < dirLen; ++k) {
                    if (p[k] != dir.path[k]) {
                        prefixMatch = false;
                        break;
                    }
                }
                if (!prefixMatch)
                    continue;
                baseStart = dirLen + 1U;
            }

            bool hasSubSlash = false;
            for (size_t k = baseStart; k < plen; ++k) {
                if (p[k] == '/') {
                    hasSubSlash = true;
                    break;
                }
            }
            if (hasSubSlash)
                continue;

            if (matched++ == entryIndex) {
                const size_t baseLen = plen - baseStart;
                const size_t copyLen = baseLen < (outCap - 1U) ? baseLen : (outCap - 1U);
                for (size_t c = 0U; c < copyLen; ++c)
                    outName[c] = p[baseStart + c];
                outName[copyLen] = '\0';
                const VfsNode& childOwner = m_nodes[static_cast<size_t>(ownerIndexOf(
                    static_cast<int32_t>(i)))];
                outStat = VfsStat {
                    .kind = m_nodes[i].kind,
                    .deviceKind = m_nodes[i].deviceKind,
                    .mode = childOwner.mode,
                    .uid = childOwner.uid,
                    .gid = childOwner.gid,
                    .atimeSec = childOwner.atimeSec,
                    .mtimeSec = childOwner.mtimeSec,
                    .ctimeSec = childOwner.ctimeSec,
                    .sizeBytes = childOwner.sizeBytes,
                    .inode = static_cast<uint32_t>(ownerIndexOf(static_cast<int32_t>(i)) + 1),
                    .dev = kVfsRamdiskDev,
                    .nlink = childOwner.nlink,
                };
                return static_cast<int64_t>(copyLen);
            }
        }
        return 0LL;
    }

    /// @brief Create a new directory entry or named First-In-First-Out (`FIFO`) node.
    /// @param rawPath Normalized or raw POSIX path of the new node.
    /// @param kind Target node classification (`Directory` or `Fifo`).
    /// @param mode Unix permission mode bits (`0777`).
    /// @param creds Caller credentials used for parent write and search checks.
    /// @return Zero on success, or negative errno on duplicate, missing parent, or full table.
    int64_t createTypedNode(victorios::types::StringView rawPath, NodeKind kind, uint32_t mode,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t existing = -1;
        const int64_t err = resolvePathWithSymlinks(
            rawPath, false, resolved, sizeof(resolved), resolvedLen, existing);
        if (err == victorios::abi::kErrLoop || err == victorios::abi::kErrInvalidArg
            || err == victorios::abi::kErrNotDir)
            return err;
        if (existing >= 0)
            return victorios::abi::kErrExist;

        const victorios::types::StringView pathView(resolved, resolvedLen);
        const int64_t parentErr = checkParentCreate(pathView, creds);
        if (parentErr != 0LL)
            return parentErr;

        const int32_t idx = createNodeRaw(pathView, kind, false, mode & 07777U);
        if (idx < 0)
            return victorios::abi::kErrNoMem;
        m_nodes[static_cast<size_t>(idx)].uid = creds.euid;
        m_nodes[static_cast<size_t>(idx)].gid = creds.egid;
        return 0LL;
    }

    /// @brief Create a new directory entry beneath an existing parent directory.
    /// @param rawPath Normalized or raw POSIX path of the new directory.
    /// @param creds Caller credentials used for parent write and search checks.
    /// @return Zero on success, or negative errno on duplicate, missing parent, or full table.
    int64_t mkdir(victorios::types::StringView rawPath,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        return createTypedNode(rawPath, NodeKind::Directory, 0755U, creds);
    }

    /// @brief Create a named First-In-First-Out (`FIFO`) pipe node beneath an existing directory.
    /// @param rawPath Normalized or raw POSIX path of the new FIFO node.
    /// @param mode Unix permission mode bits (`07777`).
    /// @param creds Caller credentials used for parent write and search checks.
    /// @return Zero on success, or negative errno on duplicate, missing parent, or full table.
    int64_t mkfifo(victorios::types::StringView rawPath, uint32_t mode = 0666U,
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
        int32_t idx = -1;
        const int64_t err = resolvePathWithSymlinks(
            rawPath, false, resolved, sizeof(resolved), resolvedLen, idx);
        if (err != 0LL)
            return err;
        const victorios::types::StringView pathView(resolved, resolvedLen);
        const int64_t parentErr = checkParentRemove(pathView, creds);
        if (parentErr != 0LL)
            return parentErr;
        const VfsNode& owner = m_nodes[static_cast<size_t>(ownerIndexOf(idx))];
        VfsNode& node = m_nodes[static_cast<size_t>(idx)];
        if (node.kind == NodeKind::Directory)
            return victorios::abi::kErrIsDir;
        if (owner.readOnly || node.kind == NodeKind::CharDevice)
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
        int32_t idx = -1;
        const int64_t err = resolvePathWithSymlinks(
            rawPath, false, resolved, sizeof(resolved), resolvedLen, idx);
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
        if (target.empty() || target.size() >= kMaxVfsPathLen)
            return victorios::abi::kErrInvalidArg;
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t existing = -1;
        const int64_t err = resolvePathWithSymlinks(
            linkPath, false, resolved, sizeof(resolved), resolvedLen, existing);
        if (err == victorios::abi::kErrLoop || err == victorios::abi::kErrInvalidArg
            || err == victorios::abi::kErrNotDir)
            return err;
        if (existing >= 0)
            return victorios::abi::kErrExist;

        const victorios::types::StringView pathView(resolved, resolvedLen);
        const int64_t parentErr = checkParentCreate(pathView, creds);
        if (parentErr != 0LL)
            return parentErr;

        const int32_t idx = createNodeRaw(pathView, NodeKind::Symlink, false, 0777U);
        if (idx < 0)
            return victorios::abi::kErrNoMem;
        VfsNode& node = m_nodes[static_cast<size_t>(idx)];
        node.uid = creds.euid;
        node.gid = creds.egid;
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
        if (outBuf == nullptr || outCap == 0U)
            return victorios::abi::kErrInvalidArg;
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t idx = -1;
        const int64_t err = resolvePathWithSymlinks(
            rawPath, false, resolved, sizeof(resolved), resolvedLen, idx);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(
            victorios::types::StringView(resolved, resolvedLen), creds);
        if (searchErr != 0LL)
            return searchErr;
        const VfsNode& node = m_nodes[static_cast<size_t>(idx)];
        if (node.kind != NodeKind::Symlink)
            return victorios::abi::kErrInvalidArg;
        size_t len = 0U;
        while (len < kMaxVfsPathLen && node.targetPath[len] != '\0')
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
        size_t oldLen = 0U;
        int32_t oldIdx = -1;
        const int64_t oldErr = resolvePathWithSymlinks(
            oldPath, false, oldRes, sizeof(oldRes), oldLen, oldIdx);
        if (oldErr != 0LL)
            return oldErr;

        char newRes[kMaxVfsPathLen] { };
        size_t newLen = 0U;
        int32_t newIdx = -1;
        const int64_t newErr = resolvePathWithSymlinks(
            newPath, false, newRes, sizeof(newRes), newLen, newIdx);
        if (newErr == victorios::abi::kErrLoop || newErr == victorios::abi::kErrInvalidArg
            || newErr == victorios::abi::kErrNotDir)
            return newErr;

        if (oldIdx == newIdx)
            return 0LL;

        const victorios::types::StringView oldView(oldRes, oldLen);
        const int64_t oldParentErr = checkParentRemove(oldView, creds);
        if (oldParentErr != 0LL)
            return oldParentErr;

        VfsNode& oldNode = m_nodes[static_cast<size_t>(oldIdx)];
        if (oldNode.readOnly || oldNode.kind == NodeKind::CharDevice || oldLen <= 1U)
            return victorios::abi::kErrPermission;
        const int64_t oldStickyErr = checkStickyRemove(oldView, oldNode, creds);
        if (oldStickyErr != 0LL)
            return oldStickyErr;

        const victorios::types::StringView newView(newRes, newLen);
        if (victorios::sys::isStrictDescendantPath(newView, oldView))
            return victorios::abi::kErrInvalidArg;
        const int64_t parentErr = checkParentCreate(newView, creds);
        if (parentErr != 0LL)
            return parentErr;

        if (oldNode.kind == NodeKind::Directory) {
            for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
                if (m_nodes[i].kind == NodeKind::Unused || i == static_cast<size_t>(oldIdx))
                    continue;
                size_t plen = 0U;
                while (plen < kMaxVfsPathLen && m_nodes[i].path[plen] != '\0')
                    ++plen;
                const victorios::types::StringView childView(m_nodes[i].path, plen);
                if (victorios::sys::isStrictDescendantPath(childView, oldView)
                    && newLen + (plen - oldLen) >= kMaxVfsPathLen) {
                    return victorios::abi::kErrNameTooLong;
                }
            }
        }

        if (newIdx >= 0) {
            VfsNode& target = m_nodes[static_cast<size_t>(newIdx)];
            const VfsNode& targetOwner = m_nodes[static_cast<size_t>(ownerIndexOf(newIdx))];
            if (targetOwner.readOnly || target.kind == NodeKind::CharDevice)
                return victorios::abi::kErrPermission;
            const int64_t newStickyErr = checkStickyRemove(newView, targetOwner, creds);
            if (newStickyErr != 0LL)
                return newStickyErr;
            if (oldNode.kind == NodeKind::Directory && target.kind != NodeKind::Directory)
                return victorios::abi::kErrNotDir;
            if (oldNode.kind != NodeKind::Directory && target.kind == NodeKind::Directory)
                return victorios::abi::kErrIsDir;
            if (target.kind == NodeKind::Directory && directoryHasChildren(newView))
                return victorios::abi::kErrNotEmpty;
            if (newIdx != oldIdx)
                removeEntry(newIdx);
        }

        const bool movedDir = (oldNode.kind == NodeKind::Directory);
        for (size_t i = 0U; i < newLen; ++i)
            oldNode.path[i] = newRes[i];
        oldNode.path[newLen] = '\0';

        if (movedDir) {
            for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
                if (m_nodes[i].kind == NodeKind::Unused || i == static_cast<size_t>(oldIdx))
                    continue;
                size_t plen = 0U;
                while (plen < kMaxVfsPathLen && m_nodes[i].path[plen] != '\0')
                    ++plen;
                const victorios::types::StringView childView(m_nodes[i].path, plen);
                if (!victorios::sys::isStrictDescendantPath(childView, oldView))
                    continue;
                char updated[kMaxVfsPathLen] { };
                const size_t suffixLen = plen - oldLen;
                for (size_t k = 0U; k < newLen; ++k)
                    updated[k] = newRes[k];
                for (size_t k = 0U; k < suffixLen; ++k)
                    updated[newLen + k] = m_nodes[i].path[oldLen + k];
                updated[newLen + suffixLen] = '\0';
                for (size_t k = 0U; k <= newLen + suffixLen; ++k)
                    m_nodes[i].path[k] = updated[k];
            }
        }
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
        size_t oldLen = 0U;
        int32_t oldIdx = -1;
        const int64_t oldErr = resolvePathWithSymlinks(
            oldPath, true, oldRes, sizeof(oldRes), oldLen, oldIdx);
        if (oldErr != 0LL)
            return oldErr;
        const int64_t oldSearchErr = checkSearchPerm(
            victorios::types::StringView(oldRes, oldLen), creds);
        if (oldSearchErr != 0LL)
            return oldSearchErr;
        const int32_t srcOwn = ownerIndexOf(oldIdx);
        const VfsNode& src = m_nodes[static_cast<size_t>(srcOwn)];
        if (src.kind == NodeKind::Directory)
            return victorios::abi::kErrPermission;

        char newRes[kMaxVfsPathLen] { };
        size_t newLen = 0U;
        int32_t newIdx = -1;
        const int64_t newErr = resolvePathWithSymlinks(
            newPath, false, newRes, sizeof(newRes), newLen, newIdx);
        if (newErr == victorios::abi::kErrLoop || newErr == victorios::abi::kErrInvalidArg
            || newErr == victorios::abi::kErrNotDir)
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
        VfsNode& dst = m_nodes[static_cast<size_t>(dstIdx)];
        dst.ownerIdx = srcOwn;
        dst.uid = src.uid;
        dst.gid = src.gid;
        dst.atimeSec = src.atimeSec;
        dst.mtimeSec = src.mtimeSec;
        dst.ctimeSec = src.ctimeSec;
        ++m_nodes[static_cast<size_t>(srcOwn)].nlink;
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
        int32_t idx = -1;
        const int64_t err = resolvePathWithSymlinks(
            rawPath, true, resolved, sizeof(resolved), resolvedLen, idx);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(
            victorios::types::StringView(resolved, resolvedLen), creds);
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
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
            return victorios::abi::kErrBadCap;
        VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        VfsNode& owner = m_nodes[static_cast<size_t>(ownerIndexOf(nodeIdx))];
        if (!creds.isRoot() && creds.euid != owner.uid)
            return victorios::abi::kErrPerm;
        uint32_t newMode = mode & 07777U;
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
    int64_t chown(victorios::types::StringView rawPath, uint32_t uid, uint32_t gid,
        bool followFinal = true,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t idx = -1;
        const int64_t err = resolvePathWithSymlinks(
            rawPath, followFinal, resolved, sizeof(resolved), resolvedLen, idx);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(
            victorios::types::StringView(resolved, resolvedLen), creds);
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
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
            return victorios::abi::kErrBadCap;
        VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        VfsNode& owner = m_nodes[static_cast<size_t>(ownerIndexOf(nodeIdx))];
        if (uid != victorios::sys::kNoId && !creds.isRoot())
            return victorios::abi::kErrPerm;
        if (gid != victorios::sys::kNoId && !creds.isRoot()
            && (creds.euid != owner.uid || !creds.inGroup(gid)))
            return victorios::abi::kErrPerm;
        if (uid != victorios::sys::kNoId)
            owner.uid = uid;
        if (gid != victorios::sys::kNoId)
            owner.gid = gid;
        if ((uid != victorios::sys::kNoId || gid != victorios::sys::kNoId)
            && owner.kind == NodeKind::File) {
            owner.mode &= ~(victorios::sys::kModeSetUid | victorios::sys::kModeSetGid);
        }
        return 0LL;
    }

    /// @brief Update access and modification timestamps on a path.
    /// @param rawPath Target file, symlink, or directory path.
    /// @param atimeSec New access timestamp in seconds.
    /// @param creds Caller credentials; owner, root, or write access is required.
    /// @param updateAtime True to write `atimeSec`, or false to omit access time.
    /// @param mtimeSec New modification timestamp in seconds.
    /// @param updateMtime True to write `mtimeSec`, or false to omit modification time.
    /// @param ctimeSec Status change timestamp applied when updating either time.
    /// @param followFinal True to follow a trailing symbolic link, or false for `AT_SYMLINK_NOFOLLOW`.
    /// @return Zero on success, or negative errno on missing or invalid path.
    int64_t utimens(victorios::types::StringView rawPath, int64_t atimeSec, bool updateAtime,
        int64_t mtimeSec, bool updateMtime, int64_t ctimeSec, bool followFinal = true,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char resolved[kMaxVfsPathLen] { };
        size_t resolvedLen = 0U;
        int32_t idx = -1;
        const int64_t err = resolvePathWithSymlinks(
            rawPath, followFinal, resolved, sizeof(resolved), resolvedLen, idx);
        if (err != 0LL)
            return err;
        const int64_t searchErr = checkSearchPerm(
            victorios::types::StringView(resolved, resolvedLen), creds);
        if (searchErr != 0LL)
            return searchErr;
        return futimens(idx, atimeSec, updateAtime, mtimeSec, updateMtime, ctimeSec, creds);
    }

    /// @brief Update access and modification timestamps directly on an open `VFS` node.
    /// @param nodeIdx Open `VFS` node index.
    /// @param atimeSec New access timestamp in seconds.
    /// @param updateAtime True to write `atimeSec`, or false to omit access time.
    /// @param mtimeSec New modification timestamp in seconds.
    /// @param updateMtime True to write `mtimeSec`, or false to omit modification time.
    /// @param ctimeSec Status change timestamp applied when updating either time.
    /// @param creds Caller credentials; owner, root, or write access is required.
    /// @return Zero on success, `kErrPerm` when denied, or `kErrBadCap` on an invalid node index.
    int64_t futimens(int32_t nodeIdx, int64_t atimeSec, bool updateAtime, int64_t mtimeSec,
        bool updateMtime, int64_t ctimeSec,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
            return victorios::abi::kErrBadCap;
        VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind == NodeKind::Unused)
            return victorios::abi::kErrBadCap;
        VfsNode& owner = m_nodes[static_cast<size_t>(ownerIndexOf(nodeIdx))];
        if (!creds.isRoot() && creds.euid != owner.uid
            && !victorios::sys::checkFileAccess(
                creds, owner.mode, owner.uid, owner.gid, victorios::sys::kAccessWrite))
            return victorios::abi::kErrPermission;
        if (updateAtime)
            owner.atimeSec = atimeSec;
        if (updateMtime)
            owner.mtimeSec = mtimeSec;
        if (updateAtime || updateMtime)
            owner.ctimeSec = ctimeSec;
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
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
            return victorios::abi::kErrBadCap;
        VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.kind != NodeKind::File)
            return node.kind == NodeKind::Directory ? victorios::abi::kErrIsDir : victorios::abi::kErrBadCap;
        VfsNode& owner = m_nodes[static_cast<size_t>(ownerIndexOf(nodeIdx))];
        if (owner.readOnly)
            return victorios::abi::kErrPermission;
        if (!victorios::sys::checkFileAccess(
                creds, owner.mode, owner.uid, owner.gid, victorios::sys::kAccessWrite))
            return victorios::abi::kErrPermission;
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
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
            return false;
        return m_nodes[static_cast<size_t>(nodeIdx)].kind == NodeKind::CharDevice
            && m_nodes[static_cast<size_t>(nodeIdx)].deviceKind == DeviceKind::Console;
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
        if (pipeIdx < 0 || static_cast<size_t>(pipeIdx) >= kMaxVfsPipes)
            return victorios::abi::kErrBadCap;
        return m_pipes[static_cast<size_t>(pipeIdx)].read(dst);
    }

    /// @brief Write bytes into an active VFS pipe buffer.
    /// @param pipeIdx Pipe slot index returned by createPipe().
    /// @param src Source byte slice.
    /// @return Bytes written, kErrPipe without readers, or kErrBadCap when invalid.
    int64_t pipeWrite(int32_t pipeIdx, victorios::types::Span<const uint8_t> src) noexcept
    {
        if (pipeIdx < 0 || static_cast<size_t>(pipeIdx) >= kMaxVfsPipes)
            return victorios::abi::kErrBadCap;
        return m_pipes[static_cast<size_t>(pipeIdx)].write(src);
    }

    /// @brief Close one reader reference on a VFS pipe buffer.
    /// @param pipeIdx Pipe slot index returned by createPipe().
    /// @return Zero on success, or kErrBadCap when pipeIdx is invalid or inactive.
    int64_t pipeCloseReader(int32_t pipeIdx) noexcept
    {
        if (pipeIdx < 0 || static_cast<size_t>(pipeIdx) >= kMaxVfsPipes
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
        if (pipeIdx < 0 || static_cast<size_t>(pipeIdx) >= kMaxVfsPipes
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
        if (pipeIdx < 0 || static_cast<size_t>(pipeIdx) >= kMaxVfsPipes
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
        if (pipeIdx < 0 || static_cast<size_t>(pipeIdx) >= kMaxVfsPipes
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
        if (pipeIdx < 0 || static_cast<size_t>(pipeIdx) >= kMaxVfsPipes)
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
        uint32_t mode { 0644U };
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
        /// @brief Optional dynamically mapped writable backing buffer for files > 4 KiB.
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

    /// @brief Zero-initialize a single VfsNode slot in place without stack temporaries.
    /// @param node Destination VfsNode slot to reset.
    static void clearNode(VfsNode& node) noexcept
    {
        node.kind = NodeKind::Unused;
        node.deviceKind = DeviceKind::None;
        node.mode = 0644U;
        node.uid = 0U;
        node.gid = 0U;
        node.atimeSec = 0LL;
        node.mtimeSec = 0LL;
        node.ctimeSec = 0LL;
        node.openRefCount = 0U;
        node.externalData = nullptr;
        node.dynData = nullptr;
        node.dynCapacity = 0U;
        node.sizeBytes = 0U;
        node.readOnly = false;
        node.unlinked = false;
        node.ownerIdx = -1;
        node.nlink = 1U;
        node.dataOpenRefs = 0U;
        node.path[0] = '\0';
        node.targetPath[0] = '\0';
    }

    /// @brief Resolve a node index to the index of the data-owning node for hard links.
    /// @param nodeIdx Any active VFS node index.
    /// @return Owner node index, or nodeIdx itself when the node owns its data.
    int32_t ownerIndexOf(int32_t nodeIdx) const noexcept
    {
        if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= kMaxVfsNodes)
            return -1;
        const VfsNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
        if (node.ownerIdx >= 0 && static_cast<size_t>(node.ownerIdx) < kMaxVfsNodes)
            return node.ownerIdx;
        return nodeIdx;
    }

    /// @brief Detach one directory entry from its backing inode and reclaim dead storage.
    /// @param idx Entry node index to remove; permission checks must run before this call.
    void removeEntry(int32_t idx) noexcept
    {
        VfsNode& node = m_nodes[static_cast<size_t>(idx)];
        const int32_t own = ownerIndexOf(idx);
        VfsNode& owner = m_nodes[static_cast<size_t>(own)];
        if (owner.nlink > 0U)
            --owner.nlink;
        if (node.openRefCount > 0U) {
            node.unlinked = true;
            node.path[0] = '\0';
        } else if (own == idx) {
            if (owner.nlink == 0U && owner.dataOpenRefs == 0U)
                clearNode(node);
            else {
                node.unlinked = true;
                node.path[0] = '\0';
            }
        } else {
            clearNode(node);
            if (owner.kind != NodeKind::Unused && owner.nlink == 0U && owner.dataOpenRefs == 0U
                && owner.unlinked)
                clearNode(owner);
        }
    }

    /// @brief Resolve rawPath across parent and optionally final symbolic link components.
    /// @param rawPath Input POSIX path string.
    /// @param followFinal True to follow a trailing symbolic link, or false for `lstat`/`unlink`.
    /// @param outResolved Output canonical normalized path after symlink expansion.
    /// @param outCap Byte capacity of outResolved.
    /// @param outLen Output length of outResolved excluding null terminator.
    /// @param outIdx Output resolved VFS node index, or `-1` when absent.
    /// @return Zero when `outIdx >= 0`, `kErrNoEnt` when absent, or `kErrInvalidArg`/`kErrLoop`/`kErrNotDir`.
    int64_t resolvePathWithSymlinks(victorios::types::StringView rawPath, bool followFinal,
        char* outResolved, size_t outCap, size_t& outLen, int32_t& outIdx) const noexcept
    {
        outIdx = -1;
        outLen = 0U;
        if (outResolved == nullptr || outCap < 2U)
            return victorios::abi::kErrInvalidArg;
        if (!normalizePath(rawPath, outResolved, outCap, outLen))
            return victorios::abi::kErrInvalidArg;

        char cur[kMaxVfsPathLen] { };
        size_t curLen = outLen;
        for (size_t i = 0U; i <= curLen; ++i)
            cur[i] = outResolved[i];

        for (size_t hop = 0U; hop < 8U; ++hop) {
            bool expanded = false;
            for (size_t pos = 1U; pos <= curLen; ++pos) {
                if (pos < curLen && cur[pos] != '/')
                    continue;
                const bool isFinal = (pos == curLen);
                const victorios::types::StringView prefix(cur, pos);
                const int32_t pIdx = findNodeIndex(prefix);
                if (pIdx < 0)
                    continue;
                const VfsNode& pNode = m_nodes[static_cast<size_t>(pIdx)];
                if (!isFinal && pNode.kind != NodeKind::Directory && pNode.kind != NodeKind::Symlink)
                    return victorios::abi::kErrNotDir;
                if (pNode.kind == NodeKind::Symlink && (!isFinal || followFinal)) {
                    size_t symLen = 0U;
                    while (symLen < kMaxVfsPathLen && pNode.targetPath[symLen] != '\0')
                        ++symLen;
                    if (symLen == 0U)
                        return victorios::abi::kErrNoEnt;

                    size_t slash = pos - 1U;
                    while (slash > 0U && cur[slash] != '/')
                        --slash;
                    const victorios::types::StringView parentDir(cur, slash == 0U ? 1U : slash);

                    char base[kMaxVfsPathLen] { };
                    size_t baseLen = 0U;
                    const victorios::types::StringView symTarget(pNode.targetPath, symLen);
                    if (m_chrootLen > 1U) {
                        if (!isPathWithinChroot(parentDir)) {
                            outResolved[0] = '\0';
                            outLen = 0U;
                            outIdx = -1;
                            return victorios::abi::kErrNoEnt;
                        }
                        char relNorm[kMaxVfsPathLen] { };
                        size_t relNormLen = 0U;
                        if (symTarget[0] == '/') {
                            if (!normalizePath(symTarget, relNorm, sizeof(relNorm), relNormLen))
                                return victorios::abi::kErrInvalidArg;
                        } else {
                            const char* relPtr = (parentDir.size() == m_chrootLen)
                                ? "/"
                                : (parentDir.data() + m_chrootLen);
                            const size_t relLen = (parentDir.size() == m_chrootLen)
                                ? 1U
                                : (parentDir.size() - m_chrootLen);
                            if (!resolvePath(victorios::types::StringView(relPtr, relLen),
                                    symTarget, relNorm, sizeof(relNorm), relNormLen))
                                return victorios::abi::kErrNameTooLong;
                        }
                        if (m_chrootLen + relNormLen >= sizeof(base))
                            return victorios::abi::kErrNameTooLong;
                        for (size_t k = 0U; k < m_chrootLen; ++k)
                            base[k] = m_chrootDir[k];
                        const size_t copyOff = (relNormLen == 1U && relNorm[0] == '/') ? 1U : 0U;
                        for (size_t k = copyOff; k < relNormLen; ++k)
                            base[m_chrootLen + k - copyOff] = relNorm[k];
                        baseLen = m_chrootLen + (relNormLen - copyOff);
                        base[baseLen] = '\0';
                    } else if (!resolvePath(parentDir, symTarget, base, sizeof(base), baseLen)) {
                        return victorios::abi::kErrNameTooLong;
                    }

                    const size_t suffixLen = curLen - pos;
                    if (baseLen + suffixLen >= sizeof(base))
                        return victorios::abi::kErrNameTooLong;
                    for (size_t s = 0U; s < suffixLen; ++s)
                        base[baseLen + s] = cur[pos + s];
                    if (!normalizePath(victorios::types::StringView(base, baseLen + suffixLen), cur,
                            sizeof(cur), curLen))
                        return victorios::abi::kErrInvalidArg;
                    expanded = true;
                    break;
                }
            }
            if (!expanded) {
                const victorios::types::StringView finalView(cur, curLen);
                if (!isPathWithinChroot(finalView)) {
                    outResolved[0] = '\0';
                    outLen = 0U;
                    outIdx = -1;
                    return victorios::abi::kErrNoEnt;
                }
                for (size_t i = 0U; i <= curLen; ++i)
                    outResolved[i] = cur[i];
                outLen = curLen;
                outIdx = findNodeIndex(finalView);
                return outIdx >= 0 ? 0LL : victorios::abi::kErrNoEnt;
            }
        }
        return victorios::abi::kErrLoop;
    }

    /// @brief Check whether directory `dirPath` contains any direct or nested child nodes.
    /// @param dirPath Normalized canonical directory path.
    /// @return True when at least one child path begins with `dirPath/`.
    bool directoryHasChildren(victorios::types::StringView dirPath) const noexcept
    {
        for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
            if (m_nodes[i].kind == NodeKind::Unused)
                continue;
            const char* p = m_nodes[i].path;
            size_t plen = 0U;
            while (plen < kMaxVfsPathLen && p[plen] != '\0')
                ++plen;
            if (plen <= dirPath.size() + 1U || p[dirPath.size()] != '/')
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

    /// @brief Compare a normalized VFS path against a node path buffer.
    /// @param nodePath Null-terminated path inside VfsNode.
    /// @param want Target StringView to compare.
    /// @return True when paths match identically.
    static bool pathEquals(const char* nodePath, victorios::types::StringView want) noexcept
    {
        size_t len = 0U;
        while (len < kMaxVfsPathLen && nodePath[len] != '\0')
            ++len;
        if (len != want.size())
            return false;
        for (size_t i = 0U; i < len; ++i) {
            if (nodePath[i] != want[i])
                return false;
        }
        return true;
    }

    /// @brief Search m_nodes for an active entry matching exact normalized path.
    /// @param normPath Canonical normalized path.
    /// @return Node index on hit, or -1 when missing.
    int32_t findNodeIndex(victorios::types::StringView normPath) const noexcept
    {
        for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
            if (m_nodes[i].kind != NodeKind::Unused && pathEquals(m_nodes[i].path, normPath))
                return static_cast<int32_t>(i);
        }
        return -1;
    }

    /// @brief Allocate a VFS node slot directly for a normalized canonical path.
    /// @param normPath Normalized canonical absolute path.
    /// @param kind Node classification.
    /// @param readOnly Write-protection flag.
    /// @param mode Unix permission mode bits (`0777`).
    /// @return Allocated node index, or -1 when full.
    int32_t createNodeRaw(victorios::types::StringView normPath, NodeKind kind, bool readOnly,
        uint32_t mode = 0644U) noexcept
    {
        if (normPath.empty() || normPath.size() >= kMaxVfsPathLen)
            return -1;
        for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
            if (m_nodes[i].kind == NodeKind::Unused) {
                clearNode(m_nodes[i]);
                m_nodes[i].kind = kind;
                m_nodes[i].mode = mode & 07777U;
                m_nodes[i].sizeBytes = 0U;
                m_nodes[i].readOnly = readOnly;
                for (size_t c = 0U; c < normPath.size(); ++c)
                    m_nodes[i].path[c] = normPath[c];
                m_nodes[i].path[normPath.size()] = '\0';
                return static_cast<int32_t>(i);
            }
        }
        return -1;
    }

    /// @brief Verify search (execute) permission on every existing parent directory of normPath.
    /// @param normPath Normalized canonical absolute path.
    /// @param creds Caller credentials used for the `DAC` check.
    /// @return Zero when search is permitted, or `kErrPermission` when denied.
    int64_t checkSearchPerm(victorios::types::StringView normPath,
        const victorios::sys::ProcessCredentials& creds) const noexcept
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
            if (!victorios::sys::checkFileAccess(
                    creds, pNode.mode, pNode.uid, pNode.gid, victorios::sys::kAccessExec))
                return victorios::abi::kErrPermission;
        }
        return 0LL;
    }

    /// @brief Extract the immediate parent directory path of a normalized absolute path.
    /// @param normPath Normalized canonical absolute path with length >= 2.
    /// @param outBuf Destination buffer receiving the parent path.
    /// @param outCap Byte capacity of outBuf.
    /// @param outLen Output parent path length excluding null terminator.
    /// @return True when a parent component was extracted into outBuf.
    static bool parentPathOf(victorios::types::StringView normPath, char* outBuf, size_t outCap,
        size_t& outLen) noexcept
    {
        if (normPath.size() <= 1U || outBuf == nullptr || outCap < 2U)
            return false;
        size_t lastSlash = normPath.size() - 1U;
        while (lastSlash > 0U && normPath[lastSlash] != '/')
            --lastSlash;
        const size_t parentLen = (lastSlash == 0U) ? 1U : lastSlash;
        if (parentLen + 1U > outCap)
            return false;
        for (size_t i = 0U; i < parentLen; ++i)
            outBuf[i] = normPath[i];
        outBuf[parentLen] = '\0';
        outLen = parentLen;
        return true;
    }

    /// @brief Verify write and search permission on the parent directory for node creation.
    /// @param normPath Normalized canonical absolute path of the new node.
    /// @param creds Caller credentials used for the `DAC` check.
    /// @return Zero when creation is permitted, or negative errno.
    int64_t checkParentCreate(victorios::types::StringView normPath,
        const victorios::sys::ProcessCredentials& creds) const noexcept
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
        if (!victorios::sys::checkFileAccess(creds, parent.mode, parent.uid, parent.gid,
                victorios::sys::kAccessWrite | victorios::sys::kAccessExec))
            return victorios::abi::kErrPermission;
        return 0LL;
    }

    /// @brief Verify write and search permission on the parent directory for node removal.
    /// @param normPath Normalized canonical absolute path of the removed node.
    /// @param creds Caller credentials used for the `DAC` check.
    /// @return Zero when removal is permitted, or negative errno.
    int64_t checkParentRemove(victorios::types::StringView normPath,
        const victorios::sys::ProcessCredentials& creds) const noexcept
    {
        return checkParentCreate(normPath, creds);
    }

    /// @brief Apply the sticky-bit removal rule against the parent of normPath.
    /// @param normPath Normalized canonical absolute path of the removed node.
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
    /// @param normPath Normalized canonical absolute path with length >= 2.
    /// @return Zero if parent is a valid Directory, or negative errno.
    int64_t validateParentDirectory(victorios::types::StringView normPath) const noexcept
    {
        if (normPath.size() <= 1U)
            return victorios::abi::kErrExist;
        size_t lastSlash = normPath.size() - 1U;
        while (lastSlash > 0U && normPath[lastSlash] != '/')
            --lastSlash;
        const size_t parentLen = (lastSlash == 0U) ? 1U : lastSlash;
        const int32_t parentIdx = findNodeIndex(victorios::types::StringView(normPath.data(), parentLen));
        if (parentIdx < 0)
            return victorios::abi::kErrNoEnt;
        if (m_nodes[static_cast<size_t>(parentIdx)].kind != NodeKind::Directory)
            return victorios::abi::kErrNotDir;
        return 0LL;
    }

    /// @brief Auto-create intermediate parent directories when mounting flat TAR entries.
    /// @param normPath Normalized canonical path of the TAR entry.
    void ensureParentDirs(victorios::types::StringView normPath) noexcept
    {
        for (size_t i = 1U; i < normPath.size(); ++i) {
            if (normPath[i] == '/') {
                const victorios::types::StringView prefix(normPath.data(), i);
                if (findNodeIndex(prefix) < 0)
                    (void)createNodeRaw(prefix, NodeKind::Directory, false, 0755U);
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
