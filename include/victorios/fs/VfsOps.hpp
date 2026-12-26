#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/TarArchive.hpp"
#include "victorios/fs/VfsPath.hpp"
#include "victorios/fs/VfsTypes.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Virtual File System (`VFS`) Tape Archive (`TAR`) import and mutation layer.
namespace victorios::fs {

/// @brief Non-polymorphic base implementing `VFS` file creation, links, and `TAR` import.
/// @satisfies VICTORIOS-SRV-VFS-001-14
class VfsOpsBase : public VfsPathBase {
public:
    /// @brief Create a new directory entry or named First-In-First-Out (`FIFO`) node.
    /// @param rawPath Normalised or raw POSIX path of the new node.
    /// @param kind Target node classification (`Directory` or `Fifo`).
    /// @param mode Unix permission mode bits (`0777`).
    /// @param creds Caller credentials used for parent write and search checks.
    /// @return Zero on success, or negative errno on duplicate, missing parent, or full table.
    int64_t createTypedNode(victorios::types::StringView rawPath, NodeKind kind, uint32_t mode,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        char resolved[kMaxVfsPathLen] {};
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
        char resolved[kMaxVfsPathLen] {};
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
        char resolved[kMaxVfsPathLen] {};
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
        char resolved[kMaxVfsPathLen] {};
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
        char oldRes[kMaxVfsPathLen] {};
        size_t oldLen  = 0U;
        int32_t oldIdx = -1;
        ResolvedPathOut oldOut { oldRes, sizeof(oldRes), oldLen, oldIdx };
        const int64_t oldErr = resolvePathWithSymlinks(oldPath, false, oldOut);
        if (oldErr != 0LL)
            return oldErr;

        char newRes[kMaxVfsPathLen] {};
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
        char oldRes[kMaxVfsPathLen] {};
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

        char newRes[kMaxVfsPathLen] {};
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

protected:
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

    /// @brief Classify a TAR entry into its VFS `NodeKind`.
    /// @param entry Source TAR entry descriptor.
    /// @return Matching `NodeKind` enumeration value.
    static constexpr NodeKind tarNodeKind(const TarEntryView& entry) noexcept
    {
        if (entry.isDirectory)
            return NodeKind::Directory;
        return entry.isSymlink ? NodeKind::Symlink : NodeKind::File;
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

        char raw[kMaxVfsPathLen] {};
        raw[0] = '/';
        for (size_t i = 0U; i < entry.name.size(); ++i)
            raw[1U + i] = entry.name[i];

        char norm[kMaxVfsPathLen] {};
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

    /// @brief Auto-create intermediate parent directories when mounting flat TAR entries.
    /// @param normPath Normalised canonical path of the TAR entry.
    void ensureParentDirs(victorios::types::StringView normPath) noexcept
    {
        for (size_t i = 1U; i < normPath.size(); ++i) {
            if (normPath[i] == '/') {
                const victorios::types::StringView prefix(normPath.data(), i);
                if (findNodeIndex(prefix) < 0)
                    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - static bootstrap VFS node creation
                    (void)createNodeRaw(prefix, NodeKind::Directory, false, 0x1EDU);
            }
        }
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
            char updated[kMaxVfsPathLen] {};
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
};

} // namespace victorios::fs
