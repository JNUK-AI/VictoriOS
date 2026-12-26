#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/Ext2Alloc.hpp"
#include "victorios/fs/Ext2Cache.hpp"
#include "victorios/fs/Ext2Dir.hpp"
#include "victorios/fs/Ext2Types.hpp"
#include "victorios/fs/VfsPath.hpp"
#include "victorios/fs/VfsTypes.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding read-write `ext2` filesystem driver over `BlockDevice`.
namespace victorios::fs {

/// @brief Freestanding read-write `ext2` filesystem driver parameterised over `BlockDevice`.
/// @tparam Dev Underlying sector block device satisfying `BlockDevice`.
/// @satisfies VICTORIOS-SRV-VFS-001-02
template <BlockDevice Dev> class Ext2Fs final : public Ext2DirBase<Dev> {
public:
    using Ext2AllocBase<Dev>::chmodInode;
    using Ext2AllocBase<Dev>::chownInode;
    using Ext2StateBase<Dev>::isMounted;
    using Ext2StorageBase<Dev>::mount;
    using Ext2AllocBase<Dev>::statInode;
    using Ext2AllocBase<Dev>::truncateInode;
    using Ext2AllocBase<Dev>::utimensInode;

private:
    using typename Ext2StateBase<Dev>::RenameSource;
    using typename Ext2StateBase<Dev>::SplitPath;
    using Ext2DirBase<Dev>::addDirEntry;
    using Ext2AllocBase<Dev>::allocateInode;
    using Ext2StorageBase<Dev>::blockCountForSize;
    using Ext2StorageBase<Dev>::checkDirModifyPerm;
    using Ext2StorageBase<Dev>::checkOpenInodeAccess;
    using Ext2StateBase<Dev>::copyNameTruncated;
    using Ext2DirBase<Dev>::createDirInode;
    using Ext2AllocBase<Dev>::decrementAndMaybeDestroyInode;
    using Ext2DirBase<Dev>::findDirEntry;
    using Ext2AllocBase<Dev>::freeBlock;
    using Ext2DirBase<Dev>::freeDirectoryInode;
    using Ext2AllocBase<Dev>::freeInode;
    using Ext2AllocBase<Dev>::getInodeBlock;
    using Ext2DirBase<Dev>::isAncestorInode;
    using Ext2DirBase<Dev>::isDirEmpty;
    using Ext2StateBase<Dev>::isDotName;
    using Ext2StateBase<Dev>::modeToFileType;
    using Ext2StorageBase<Dev>::readBlock;
    using Ext2StorageBase<Dev>::readInodeRaw;
    using Ext2AllocBase<Dev>::readSymlinkTarget;
    using Ext2DirBase<Dev>::removeDirEntry;
    using Ext2DirBase<Dev>::resolvePath;
    using Ext2DirBase<Dev>::scanDirBlockForIndex;
    using Ext2DirBase<Dev>::splitParent;
    using Ext2DirBase<Dev>::updateDotDotParent;
    using Ext2StorageBase<Dev>::validateOpenInodeType;
    using Ext2StorageBase<Dev>::writeInodeRaw;
    using Ext2AllocBase<Dev>::writeSymlinkData;

public:
    /// @brief Construct an unmounted `Ext2Fs` instance.
    constexpr Ext2Fs() noexcept = default;

    /// @brief Query metadata for `path`, following a trailing symbolic link.
    /// @param path Mount-relative path starting with `/`.
    /// @param outStat Destination `VfsStat` record.
    /// @param creds Caller credentials used for directory search permission checks.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t stat(victorios::types::StringView path, VfsStat& outStat,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        uint32_t ino     = 0U;
        const int64_t rc = resolvePath(path, true, ino, 0U, &creds);
        if (rc < 0LL)
            return rc;
        return statInode(ino, outStat);
    }

    /// @brief Query metadata for `path` without following a trailing symbolic link.
    /// @param path Mount-relative path starting with `/`.
    /// @param outStat Destination `VfsStat` record.
    /// @param creds Caller credentials used for directory search permission checks.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t lstat(victorios::types::StringView path, VfsStat& outStat,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        uint32_t ino     = 0U;
        const int64_t rc = resolvePath(path, false, ino, 0U, &creds);
        if (rc < 0LL)
            return rc;
        return statInode(ino, outStat);
    }

    /// @brief Open or create a file or directory on the mounted `ext2` volume.
    /// @param path Mount-relative normalised path starting with `/`.
    /// @param openFlags POSIX open bitmask (`O_CREAT`, `O_EXCL`, `O_TRUNC`, `O_DIRECTORY`).
    /// @param mode Unix permission bits used when creating new files.
    /// @param outInode Output variable receiving the opened inode number.
    /// @param creds Caller credentials used for `DAC` and creation ownership.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t openPath(victorios::types::StringView path, uint32_t openFlags, uint32_t mode, uint32_t& outInode,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;

        uint32_t existing    = 0U;
        const int64_t lookRc = resolvePath(path, true, existing, 0U, &creds);
        if (lookRc == 0LL)
            return openExistingInode(existing, openFlags, outInode, creds);
        if ((lookRc != victorios::abi::kErrNoEnt) || ((openFlags & kOpenCreate) == 0U))
            return lookRc;

        SplitPath sp {};
        const int64_t prc = splitParent(path, sp, &creds);
        if (prc < 0LL)
            return prc;
        if ((sp.baseLen == 0U) || isDotName(sp.base, sp.baseLen))
            return victorios::abi::kErrInvalidArg;

        Ext2Inode parentInode {};
        if (!readInodeRaw(sp.parentIno, parentInode))
            return victorios::abi::kErrIo;
        if ((static_cast<unsigned int>(parentInode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask))
            != kExt2ModeDir)
            return victorios::abi::kErrNotDir;

        uint32_t childIno = 0U;
        if (findDirEntry(sp.parentIno, sp.base, sp.baseLen, childIno))
            return openExistingChildEntry(childIno, openFlags, outInode);

        if (!checkDirModifyPerm(parentInode, creds))
            return victorios::abi::kErrPermission;

        return createRegularInode(
            sp.parentIno, victorios::types::StringView(sp.base, sp.baseLen), mode, outInode, creds);
    }

    /// @brief Create a new directory at `path`.
    /// @param path Mount-relative normalised directory path.
    /// @param creds Caller credentials used for `DAC` and directory ownership.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t mkdir(victorios::types::StringView path,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        SplitPath sp {};
        const int64_t prc = splitParent(path, sp, &creds);
        if (prc < 0LL)
            return prc;
        if ((sp.baseLen == 0U) || isDotName(sp.base, sp.baseLen))
            return victorios::abi::kErrExist;

        Ext2Inode parent {};
        if (!readInodeRaw(sp.parentIno, parent))
            return victorios::abi::kErrIo;
        if ((static_cast<unsigned int>(parent.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir)
            return victorios::abi::kErrNotDir;
        if (!checkDirModifyPerm(parent, creds))
            return victorios::abi::kErrPermission;

        uint32_t existing = 0U;
        if (findDirEntry(sp.parentIno, sp.base, sp.baseLen, existing))
            return victorios::abi::kErrExist;

        return createDirInode(sp.parentIno, victorios::types::StringView(sp.base, sp.baseLen), creds);
    }

    /// @brief Remove a non-directory entry at `path` and free unreferenced inode storage.
    /// @param path Mount-relative target path.
    /// @param creds Caller credentials used for parent write and sticky-bit checks.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t unlink(victorios::types::StringView path,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        SplitPath sp {};
        const int64_t prc = splitParent(path, sp, &creds);
        if (prc < 0LL)
            return prc;
        if ((sp.baseLen == 0U) || isDotName(sp.base, sp.baseLen))
            return victorios::abi::kErrIsDir;

        Ext2Inode parent {};
        if (!readInodeRaw(sp.parentIno, parent))
            return victorios::abi::kErrIo;
        if (!checkDirModifyPerm(parent, creds))
            return victorios::abi::kErrPermission;

        uint32_t targetIno = 0U;
        if (!findDirEntry(sp.parentIno, sp.base, sp.baseLen, targetIno))
            return victorios::abi::kErrNoEnt;

        Ext2Inode target {};
        if (!readInodeRaw(targetIno, target))
            return victorios::abi::kErrIo;
        if ((static_cast<unsigned int>(target.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) == kExt2ModeDir)
            return victorios::abi::kErrIsDir;
        if (!victorios::sys::canRemoveInDir(
                creds, static_cast<uint32_t>(parent.mode & 0xFFFU), parent.uid, target.uid)) {
            return victorios::abi::kErrPermission;
        }

        if (!removeDirEntry(sp.parentIno, sp.base, sp.baseLen))
            return victorios::abi::kErrIo;

        return decrementAndMaybeDestroyInode(targetIno);
    }

    /// @brief Remove an empty directory at `path`.
    /// @param path Mount-relative target directory path.
    /// @param creds Caller credentials used for parent write and sticky-bit checks.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t rmdir(victorios::types::StringView path,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        if ((path.size() == 1U) && (path[0] == '/'))
            return victorios::abi::kErrBusy;

        SplitPath sp {};
        Ext2Inode parentCheck {};
        const int64_t prc = resolveWritableParent(path, sp, parentCheck, creds);
        if (prc < 0LL)
            return prc;

        uint32_t targetIno = 0U;
        if (!findDirEntry(sp.parentIno, sp.base, sp.baseLen, targetIno))
            return victorios::abi::kErrNoEnt;

        Ext2Inode target {};
        if (!readInodeRaw(targetIno, target))
            return victorios::abi::kErrIo;
        if ((static_cast<unsigned int>(target.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir)
            return victorios::abi::kErrNotDir;
        if (!victorios::sys::canRemoveInDir(
                creds, static_cast<uint32_t>(parentCheck.mode & 0xFFFU), parentCheck.uid, target.uid)) {
            return victorios::abi::kErrPermission;
        }
        if (!isDirEmpty(targetIno))
            return victorios::abi::kErrNotEmpty;
        if (!removeDirEntry(sp.parentIno, sp.base, sp.baseLen))
            return victorios::abi::kErrIo;

        freeDirectoryInode(targetIno, target, sp.parentIno);
        return 0LL;
    }

    /// @brief Rename or move a file, symlink, or directory within the `ext2` volume.
    /// @param oldPath Existing mount-relative source path.
    /// @param newPath Destination mount-relative path.
    /// @param creds Caller credentials used for parent write and sticky-bit checks.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t rename(victorios::types::StringView oldPath, victorios::types::StringView newPath,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;

        SplitPath oldSp {};
        SplitPath newSp {};
        const int64_t splitErr = splitRenameEndpoints(oldPath, newPath, oldSp, newSp, creds);
        if (splitErr < 0LL)
            return splitErr;

        uint32_t oldIno = 0U;
        Ext2Inode oldNode {};
        const int64_t srcErr = validateRenameSourceInode(oldSp, newSp, creds, oldIno, oldNode);
        if (srcErr < 0LL)
            return srcErr;

        const uint16_t oldType = static_cast<unsigned short>(
            static_cast<unsigned int>(oldNode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask));
        bool sameInode = false;
        const RenameSource srcInfo { .ino = oldIno, .type = oldType };

        const int64_t dstErr = prepareRenameTarget(srcInfo, newPath, newSp, creds, sameInode);
        if (dstErr < 0LL)
            return dstErr;
        if (sameInode)
            return 0LL;

        if (!addDirEntry(newSp.parentIno, oldIno, newSp.base, newSp.baseLen, modeToFileType(oldNode.mode)))
            return victorios::abi::kErrNoSpc;
        if (!removeDirEntry(oldSp.parentIno, oldSp.base, oldSp.baseLen))
            return victorios::abi::kErrIo;
        if ((oldType == kExt2ModeDir) && (oldSp.parentIno != newSp.parentIno))
            reparentMovedDir(oldIno, oldSp.parentIno, newSp.parentIno);
        return 0LL;
    }

    /// @brief Create a hard link `newPath` referencing existing `oldPath`.
    /// @param oldPath Existing non-directory mount-relative path.
    /// @param newPath Destination mount-relative link path.
    /// @param creds Caller credentials used for traversal and parent write checks.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t link(victorios::types::StringView oldPath, victorios::types::StringView newPath,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;

        uint32_t oldIno   = 0U;
        const int64_t lrc = resolvePath(oldPath, false, oldIno, 0U, &creds);
        if (lrc < 0LL)
            return lrc;

        Ext2Inode target {};
        if (!readInodeRaw(oldIno, target))
            return victorios::abi::kErrIo;
        if ((static_cast<unsigned int>(target.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) == kExt2ModeDir)
            return victorios::abi::kErrPerm;

        SplitPath sp {};
        Ext2Inode parentNode {};
        const int64_t prc = resolveWritableParent(newPath, sp, parentNode, creds);
        if (prc < 0LL)
            return prc;

        uint32_t existing = 0U;
        if (findDirEntry(sp.parentIno, sp.base, sp.baseLen, existing))
            return victorios::abi::kErrExist;

        if (!addDirEntry(sp.parentIno, oldIno, sp.base, sp.baseLen, modeToFileType(target.mode)))
            return victorios::abi::kErrNoSpc;
        ++target.linksCount;
        return writeInodeRaw(oldIno, target) ? 0LL : victorios::abi::kErrIo;
    }

    /// @brief Create a symbolic link at `linkPath` pointing to `target`.
    /// @param target Raw link target string stored inside the symlink.
    /// @param linkPath Mount-relative path for the new symlink.
    /// @param creds Caller credentials used for `DAC` and symlink ownership.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t symlink(victorios::types::StringView target, victorios::types::StringView linkPath,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        if (target.empty() || (target.size() >= kMaxVfsPathLen))
            return victorios::abi::kErrInvalidArg;

        SplitPath sp {};
        Ext2Inode parentNode {};
        const int64_t prc = resolveWritableParent(linkPath, sp, parentNode, creds);
        if (prc < 0LL)
            return prc;

        uint32_t existing = 0U;
        if (findDirEntry(sp.parentIno, sp.base, sp.baseLen, existing))
            return victorios::abi::kErrExist;

        uint32_t symIno = 0U;
        if (!allocateInode(false, symIno))
            return victorios::abi::kErrNoSpc;

        Ext2Inode sym {};
        sym.mode       = static_cast<uint16_t>(kExt2ModeLnk | 0x1FFU);
        sym.uid        = static_cast<uint16_t>(creds.euid & 0xFFFFU);
        sym.gid        = static_cast<uint16_t>(creds.egid & 0xFFFFU);
        sym.size       = static_cast<uint32_t>(target.size());
        sym.linksCount = 1U;

        const int64_t dataErr = writeSymlinkData(sym, target);
        if (dataErr < 0LL) {
            freeInode(symIno, false);
            return dataErr;
        }
        if (!writeInodeRaw(symIno, sym) || !addDirEntry(sp.parentIno, symIno, sp.base, sp.baseLen, kExt2FtSymlink)) {
            if ((sym.blocks > 0U) && (sym.blockPtr[0] != 0U))
                freeBlock(sym.blockPtr[0]);
            freeInode(symIno, false);
            return victorios::abi::kErrNoSpc;
        }
        return 0LL;
    }

    /// @brief Read the stored target string of a symbolic link at `path`.
    /// @param path Mount-relative symbolic link path.
    /// @param outBuf Destination character buffer.
    /// @param outCap Maximum capacity of `outBuf`.
    /// @param creds Caller credentials used for directory search permission checks.
    /// @return Target length in bytes on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t readlink(victorios::types::StringView path, char* outBuf, size_t outCap,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        if ((outBuf == nullptr) && (outCap > 0U))
            return victorios::abi::kErrFault;

        uint32_t ino      = 0U;
        const int64_t lrc = resolvePath(path, false, ino, 0U, &creds);
        if (lrc < 0LL)
            return lrc;

        Ext2Inode inode {};
        if (!readInodeRaw(ino, inode))
            return victorios::abi::kErrIo;
        if ((static_cast<unsigned int>(inode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeLnk)
            return victorios::abi::kErrInvalidArg;

        char target[kMaxVfsPathLen] {};
        const size_t tlen    = readSymlinkTarget(inode, target, sizeof(target));
        const size_t copyLen = tlen < outCap ? tlen : outCap;
        for (size_t i = 0U; i < copyLen; ++i)
            outBuf[i] = target[i];
        return static_cast<int64_t>(copyLen);
    }

    /// @brief Update Unix permission bits for `path`.
    /// @param path Mount-relative target path.
    /// @param mode New permission bits (`07777`).
    /// @param creds Caller credentials; owner or root is required.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t chmod(victorios::types::StringView path, uint32_t mode,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        uint32_t ino     = 0U;
        const int64_t rc = resolvePath(path, true, ino, 0U, &creds);
        if (rc < 0LL)
            return rc;
        return chmodInode(ino, mode, creds);
    }

    /// @brief Update owner `uid` and `gid` for `path`.
    /// @param path Mount-relative target path.
    /// @param uid New owner user identifier, or `0xFFFFFFFFU` to preserve the current owner.
    /// @param gid New owner group identifier, or `0xFFFFFFFFU` to preserve the current group.
    /// @param followFinal True to follow a trailing symbolic link, or false for `lchown`.
    /// @param creds Caller credentials; changing `uid` requires root.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t chown(victorios::types::StringView path, uint32_t uid, uint32_t gid, bool followFinal = true,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        uint32_t ino     = 0U;
        const int64_t rc = resolvePath(path, followFinal, ino, 0U, &creds);
        if (rc < 0LL)
            return rc;
        return chownInode(ino, uid, gid, creds);
    }

    /// @brief Update access and modification timestamps for `path`.
    /// @param path Mount-relative target path.
    /// @param spec Timestamp values and update flags.
    /// @param followFinal True to follow a trailing symbolic link, or false for `AT_SYMLINK_NOFOLLOW`.
    /// @param creds Caller credentials; owner, root, or write access is required.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t utimens(victorios::types::StringView path, const UtimensSpec& spec, bool followFinal = true,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        uint32_t ino     = 0U;
        const int64_t rc = resolvePath(path, followFinal, ino, 0U, &creds);
        if (rc < 0LL)
            return rc;
        return utimensInode(ino, spec, creds);
    }

    /// @brief Read one direct child entry from directory `dirInode` (skipping `.` and `..`).
    /// @param dirInode One-based directory inode.
    /// @param entryIndex Zero-based index among non-dot children.
    /// @param outName Destination buffer receiving the null-terminated child name.
    /// @param nameCap Capacity of `outName`.
    /// @param outStat Destination `VfsStat` populated for the matched child.
    /// @return Positive copied name length when found, zero at end of directory, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t readDir(uint32_t dirInode, size_t entryIndex, char* outName, size_t nameCap, VfsStat& outStat) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        if ((outName == nullptr) || (nameCap == 0U))
            return victorios::abi::kErrInvalidArg;

        Ext2Inode dir {};
        if (!readInodeRaw(dirInode, dir))
            return victorios::abi::kErrBadCap;
        if ((static_cast<unsigned int>(dir.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir)
            return victorios::abi::kErrNotDir;

        const uint32_t numBlocks = blockCountForSize(dir.size);
        uint8_t blkBuf[kExt2MaxBlockSize] {};
        size_t seen = 0U;
        for (uint32_t lb = 0U; lb < numBlocks; ++lb) {
            uint32_t physBlk = 0U;
            if (!getInodeBlock(dir, lb, physBlk) || (physBlk == 0U))
                continue;
            if (!readBlock(physBlk, blkBuf))
                return victorios::abi::kErrIo;
            uint32_t childIno = 0U;
            victorios::types::StringView childName {};
            if (scanDirBlockForIndex(blkBuf, entryIndex, seen, childIno, childName)) {
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                (void)statInode(childIno, outStat);
                return static_cast<int64_t>(copyNameTruncated(childName, outName, nameCap));
            }
        }
        return 0LL;
    }

private:
    /// @brief Split `path`, reject dot names, load its parent inode, and verify write access.
    /// @param path Mount-relative target path.
    /// @param outSp Output split parent inode and trailing basename.
    /// @param outParent Output loaded parent directory inode.
    /// @param creds Caller credentials.
    /// @return Zero on success, or negative errno.
    int64_t resolveWritableParent(victorios::types::StringView path, SplitPath& outSp, Ext2Inode& outParent,
        const victorios::sys::ProcessCredentials& creds) const noexcept
    {
        const int64_t prc = splitParent(path, outSp, &creds);
        if (prc < 0LL)
            return prc;
        if ((outSp.baseLen == 0U) || isDotName(outSp.base, outSp.baseLen))
            return victorios::abi::kErrInvalidArg;
        if (!readInodeRaw(outSp.parentIno, outParent))
            return victorios::abi::kErrIo;
        return checkDirModifyPerm(outParent, creds) ? 0LL : victorios::abi::kErrPermission;
    }

    /// @brief Validate source and destination parents, source entry, sticky bit, and ancestry for `rename()`.
    /// @param oldSp Split source parent and basename.
    /// @param newSp Split destination parent and basename.
    /// @param creds Caller credentials.
    /// @param outOldIno Output source inode number.
    /// @param outOldNode Output loaded source inode.
    /// @return Zero on success, or negative errno.
    int64_t validateRenameSourceInode(const SplitPath& oldSp, const SplitPath& newSp,
        const victorios::sys::ProcessCredentials& creds, uint32_t& outOldIno, Ext2Inode& outOldNode) const noexcept
    {
        Ext2Inode oldParentNode {};
        Ext2Inode newParentNode {};
        if (!readInodeRaw(oldSp.parentIno, oldParentNode) || !readInodeRaw(newSp.parentIno, newParentNode))
            return victorios::abi::kErrIo;
        if (!checkDirModifyPerm(oldParentNode, creds) || !checkDirModifyPerm(newParentNode, creds))
            return victorios::abi::kErrPermission;
        if (!findDirEntry(oldSp.parentIno, oldSp.base, oldSp.baseLen, outOldIno))
            return victorios::abi::kErrNoEnt;
        if (!readInodeRaw(outOldIno, outOldNode))
            return victorios::abi::kErrIo;
        if (!victorios::sys::canRemoveInDir(
                creds, static_cast<uint32_t>(oldParentNode.mode & 0xFFFU), oldParentNode.uid, outOldNode.uid))
            return victorios::abi::kErrPermission;
        if (((static_cast<unsigned int>(outOldNode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask))
                == kExt2ModeDir)
            && isAncestorInode(outOldIno, newSp.parentIno))
            return victorios::abi::kErrInvalidArg;
        return 0LL;
    }

    /// @brief Complete `openPath()` when the target inode already exists.
    /// @param existing Resolved existing inode number.
    /// @param openFlags POSIX open bitmask.
    /// @param outInode Output inode number on success.
    /// @param creds Caller credentials.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t openExistingInode(uint32_t existing, uint32_t openFlags, uint32_t& outInode,
        const victorios::sys::ProcessCredentials& creds) noexcept
    {
        if (((openFlags & kOpenCreate) != 0U) && ((openFlags & kOpenExcl) != 0U))
            return victorios::abi::kErrExist;
        Ext2Inode inode {};
        if (!readInodeRaw(existing, inode))
            return victorios::abi::kErrIo;
        const uint16_t type = static_cast<unsigned short>(
            static_cast<unsigned int>(inode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask));
        const int64_t typeErr = validateOpenInodeType(type, openFlags);
        if (typeErr < 0LL)
            return typeErr;
        if (!checkOpenInodeAccess(inode, openFlags, creds))
            return victorios::abi::kErrPermission;
        if (((openFlags & kOpenTrunc) != 0U) && (type == kExt2ModeReg)) {
            const int64_t trc = truncateInode(existing, 0ULL, creds);
            if (trc < 0LL)
                return trc;
        }
        outInode = existing;
        return 0LL;
    }

    /// @brief Handle an existing directory entry discovered during `openPath()` creation.
    /// @param childIno Existing child inode number.
    /// @param openFlags POSIX open bitmask.
    /// @param outInode Output inode number on success.
    /// @return Zero on success, or negative errno.
    int64_t openExistingChildEntry(uint32_t childIno, uint32_t openFlags, uint32_t& outInode) const noexcept
    {
        if ((openFlags & kOpenExcl) != 0U)
            return victorios::abi::kErrExist;
        Ext2Inode child {};
        if (!readInodeRaw(childIno, child))
            return victorios::abi::kErrIo;
        const uint16_t childType = static_cast<unsigned short>(
            static_cast<unsigned int>(child.mode) & static_cast<unsigned int>(kExt2ModeTypeMask));
        if (childType == kExt2ModeLnk)
            return victorios::abi::kErrNoEnt;
        if (childType == kExt2ModeDir)
            return victorios::abi::kErrIsDir;
        if (childType != kExt2ModeReg)
            return victorios::abi::kErrInvalidArg;
        outInode = childIno;
        return 0LL;
    }

    /// @brief Allocate, initialise, and link a new regular file inode in `parentIno`.
    /// @param parentIno Parent directory inode number.
    /// @param base New entry filename slice.
    /// @param mode Unix permission mode bits.
    /// @param outInode Output newly allocated inode number.
    /// @param creds Caller credentials.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t createRegularInode(uint32_t parentIno, victorios::types::StringView base, uint32_t mode, uint32_t& outInode,
        const victorios::sys::ProcessCredentials& creds) noexcept
    {
        uint32_t childIno = 0U;
        if (!allocateInode(false, childIno))
            return victorios::abi::kErrNoSpc;

        Ext2Inode created {};
        uint32_t createMode = mode & 0xFFFU;
        if (!creds.isRoot())
            createMode &= ~(victorios::sys::kModeSetUid | victorios::sys::kModeSetGid);
        created.mode       = static_cast<uint16_t>(kExt2ModeReg | (createMode & 0xFFFU));
        created.uid        = static_cast<uint16_t>(creds.euid & 0xFFFFU);
        created.gid        = static_cast<uint16_t>(creds.egid & 0xFFFFU);
        created.linksCount = 1U;
        if (!writeInodeRaw(childIno, created)) {
            freeInode(childIno, false);
            return victorios::abi::kErrIo;
        }
        if (!addDirEntry(parentIno, childIno, base.data(), base.size(), kExt2FtRegFile)) {
            freeInode(childIno, false);
            return victorios::abi::kErrNoSpc;
        }
        outInode = childIno;
        return 0LL;
    }

    /// @brief Split and validate both source and destination paths for `rename()`.
    /// @param oldPath Mount-relative source path.
    /// @param newPath Mount-relative destination path.
    /// @param oldSp Output split source path.
    /// @param newSp Output split destination path.
    /// @param creds Caller credentials.
    /// @return Zero on success, or negative errno.
    int64_t splitRenameEndpoints(victorios::types::StringView oldPath, victorios::types::StringView newPath,
        SplitPath& oldSp, SplitPath& newSp, const victorios::sys::ProcessCredentials& creds) const noexcept
    {
        const int64_t orc = splitParent(oldPath, oldSp, &creds);
        if (orc < 0LL)
            return orc;
        const int64_t nrc = splitParent(newPath, newSp, &creds);
        if (nrc < 0LL)
            return nrc;
        if ((oldSp.baseLen == 0U) || (newSp.baseLen == 0U) || isDotName(oldSp.base, oldSp.baseLen)
            || isDotName(newSp.base, newSp.baseLen))
            return victorios::abi::kErrInvalidArg;
        return 0LL;
    }

    /// @brief Validate and remove an existing destination entry before `rename()` links the source.
    /// @param src Source inode number and file type.
    /// @param newPath Mount-relative destination path.
    /// @param dst Split destination parent and basename.
    /// @param creds Caller credentials.
    /// @param outSameInode Set to true when destination already names `src.ino`.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t prepareRenameTarget(const RenameSource& src, victorios::types::StringView newPath, const SplitPath& dst,
        const victorios::sys::ProcessCredentials& creds, bool& outSameInode) noexcept
    {
        outSameInode    = false;
        uint32_t dstIno = 0U;
        if (!findDirEntry(dst.parentIno, dst.base, dst.baseLen, dstIno))
            return 0LL;
        if (dstIno == src.ino) {
            outSameInode = true;
            return 0LL;
        }
        Ext2Inode dstParent {};
        Ext2Inode dstNode {};
        if (!readInodeRaw(dst.parentIno, dstParent) || !readInodeRaw(dstIno, dstNode))
            return victorios::abi::kErrIo;
        if (!victorios::sys::canRemoveInDir(
                creds, static_cast<uint32_t>(dstParent.mode & 0xFFFU), dstParent.uid, dstNode.uid))
            return victorios::abi::kErrPermission;
        if ((static_cast<unsigned int>(dstNode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) == kExt2ModeDir) {
            if (src.type != kExt2ModeDir)
                return victorios::abi::kErrIsDir;
            if (!isDirEmpty(dstIno))
                return victorios::abi::kErrNotEmpty;
            return rmdir(newPath, creds);
        }
        if (src.type == kExt2ModeDir)
            return victorios::abi::kErrNotDir;
        return unlink(newPath, creds);
    }

    /// @brief Update `..` and parent link counts when moving a directory across parents.
    /// @param oldIno Moved directory inode number.
    /// @param oldParent Previous parent directory inode.
    /// @param newParent New parent directory inode.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void reparentMovedDir(uint32_t oldIno, uint32_t oldParent, uint32_t newParent) noexcept
    {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
        (void)updateDotDotParent(oldIno, newParent);
        Ext2Inode op {};
        if (readInodeRaw(oldParent, op) && (op.linksCount > 0U)) {
            --op.linksCount;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)writeInodeRaw(oldParent, op);
        }
        Ext2Inode np {};
        if (readInodeRaw(newParent, np)) {
            ++np.linksCount;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)writeInodeRaw(newParent, np);
        }
    }
};

} // namespace victorios::fs
