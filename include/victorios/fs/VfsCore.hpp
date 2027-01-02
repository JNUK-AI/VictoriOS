#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/Pipe.hpp"
#include "victorios/fs/TarArchive.hpp"
#include "victorios/fs/VfsOps.hpp"
#include "victorios/fs/VfsPath.hpp"
#include "victorios/fs/VfsTypes.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Virtual File System (`VFS`) tree with Tape Archive (`TAR`) mounting and POSIX pipes.
namespace victorios::fs {

/// @brief Fixed-capacity `VFS` tree composing path, mutation, and pipe layers.
/// @satisfies VICTORIOS-SRV-VFS-001-05
class VfsCore final : public VfsOpsBase {
public:
    /// @brief Construct an uninitialised `VfsCore` instance.
    constexpr VfsCore() noexcept = default;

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
        initBootstrapDirs();
    }

    /// @brief Static bootstrap directory entry.
    /// @satisfies VICTORIOS-SRV-VFS-001-05
    struct BootstrapDir {
        /// @brief Absolute directory path.
        const char* path;
        /// @brief Permission mode bits.
        uint32_t mode;
    };
    /// @brief Static bootstrap device entry.
    /// @satisfies VICTORIOS-SRV-VFS-001-05
    struct BootstrapDev {
        /// @brief Absolute device node path.
        const char* path;
        /// @brief Permission mode bits.
        uint32_t mode;
        /// @brief Device dispatch kind.
        DeviceKind kind;
    };

    /// @brief Create fixed root directories and standard character device nodes.
    void initBootstrapDirs() noexcept
    {
        static constexpr BootstrapDir kDirs[] = {
            { "/", 0x1EDU },
            { "/dev", 0x1EDU },
            { "/dev/pts", 0x1EDU },
            { "/etc", 0x1EDU },
            { "/bin", 0x1EDU },
            { "/lib", 0x1EDU },
            { "/tmp", 0x1FFU | victorios::sys::kModeSticky },
            { "/root", 0x1EDU },
            { "/proc", 0x16DU },
            { "/usr", 0x1EDU },
            { "/usr/bin", 0x1EDU },
            { "/usr/lib", 0x1EDU },
            { "/usr/lib/locale", 0x1EDU },
            { "/usr/local", 0x1EDU },
            { "/usr/local/bin", 0x1EDU },
            { "/usr/local/lib", 0x1EDU },
        };
        static constexpr BootstrapDev kDevs[] = {
            { "/dev/console", 0x1B6U, DeviceKind::Console },
            { "/dev/null", 0x1B6U, DeviceKind::Null },
            { "/dev/zero", 0x1B6U, DeviceKind::Zero },
            { "/dev/rtc0", 0x1A4U, DeviceKind::Rtc },
            { "/dev/rtc", 0x1A4U, DeviceKind::Rtc },
            { "/dev/ptmx", 0x1B6U, DeviceKind::Ptmx },
            { "/dev/fb0", 0x1B0U, DeviceKind::Framebuffer },
            { "/dev/input0", 0x1B0U, DeviceKind::Input },
            { "/dev/audio0", 0x1B0U, DeviceKind::Audio },
            { "/dev/gpu0", 0x1B0U, DeviceKind::Gpu },
            { "/dev/gpu1", 0x1B0U, DeviceKind::Gpu },
            { "/dev/gpu2", 0x1B0U, DeviceKind::Gpu },
            { "/dev/gpu3", 0x1B0U, DeviceKind::Gpu },
            { "/dev/ellesmere0", 0x1B0U, DeviceKind::Gpu },
        };
        for (size_t i = 0U; i < (sizeof(kDirs) / sizeof(kDirs[0])); ++i) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - static bootstrap VFS node creation
            (void)createNodeRaw(kDirs[i].path, NodeKind::Directory, false, kDirs[i].mode);
        }
        for (size_t i = 0U; i < (sizeof(kDevs) / sizeof(kDevs[0])); ++i) {
            const int32_t idx = createNodeRaw(kDevs[i].path, NodeKind::CharDevice, false, kDevs[i].mode);
            if (idx >= 0)
                m_nodes[static_cast<size_t>(idx)].deviceKind = kDevs[i].kind;
        }
    }

    /// @brief Populate read-only nodes from an in-memory Uniform Standard Tape Archive (USTAR) image.
    /// @param archive Full TAR image byte span.
    /// @return Count of files and directories imported into VfsCore.
    size_t mountTarArchive(victorios::types::Span<const uint8_t> archive) noexcept
    {
        size_t imported = 0U;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - callback return count unused by caller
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
        char resolved[kMaxVfsPathLen] {};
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
        char resolved[kMaxVfsPathLen] {};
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
        char resolved[kMaxVfsPathLen] {};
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
        char resolved[kMaxVfsPathLen] {};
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
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)statNode(static_cast<int32_t>(i), outStat);
            return static_cast<int64_t>(copyChildName(m_nodes[i].path + baseStart, baseLen, outName, outCap));
        }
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
        char resolved[kMaxVfsPathLen] {};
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
        char resolved[kMaxVfsPathLen] {};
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
        char resolved[kMaxVfsPathLen] {};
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
};

} // namespace victorios::fs
