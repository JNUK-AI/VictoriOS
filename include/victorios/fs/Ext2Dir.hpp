#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/Ext2Alloc.hpp"
#include "victorios/fs/Ext2Cache.hpp"
#include "victorios/fs/Ext2Types.hpp"
#include "victorios/fs/VfsPath.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief `ext2` directory entry and symlink path-resolution layer.
namespace victorios::fs {

/// @brief Non-polymorphic base implementing `ext2` directory and pathname operations.
/// @tparam Dev Underlying sector block device satisfying `BlockDevice`.
/// @satisfies VICTORIOS-SRV-VFS-001-11
template <BlockDevice Dev> class Ext2DirBase : public Ext2AllocBase<Dev> {
public:
    using Ext2StateBase<Dev>::isMounted;
    using Ext2StateBase<Dev>::isPathWithinChroot;

protected:
    using typename Ext2StateBase<Dev>::DirEntryWrite;
    using typename Ext2StateBase<Dev>::PathSegmentPos;
    using typename Ext2StateBase<Dev>::ResolveOpts;
    using typename Ext2StateBase<Dev>::SplitPath;
    using Ext2AllocBase<Dev>::allocateBlock;
    using Ext2AllocBase<Dev>::allocateInode;
    using Ext2StorageBase<Dev>::blockCountForSize;
    using Ext2StateBase<Dev>::decodeDirEntry;
    using Ext2StateBase<Dev>::dirEntryAlignedSize;
    using Ext2AllocBase<Dev>::ensureInodeBlock;
    using Ext2AllocBase<Dev>::freeBlock;
    using Ext2AllocBase<Dev>::freeIndirectRange;
    using Ext2AllocBase<Dev>::freeInode;
    using Ext2AllocBase<Dev>::getInodeBlock;
    using Ext2StateBase<Dev>::isDotName;
    using Ext2StateBase<Dev>::m_chrootDir;
    using Ext2StateBase<Dev>::m_chrootLen;
    using Ext2StateBase<Dev>::m_sb;
    using Ext2StateBase<Dev>::m_sectorsPerBlock;
    using Ext2StateBase<Dev>::nextSegmentEnd;
    using Ext2StorageBase<Dev>::readBlock;
    using Ext2StorageBase<Dev>::readInodeRaw;
    using Ext2StateBase<Dev>::readLe16;
    using Ext2AllocBase<Dev>::readSymlinkTarget;
    using Ext2StorageBase<Dev>::writeBlock;
    using Ext2StorageBase<Dev>::writeInodeRaw;
    using Ext2StateBase<Dev>::writeLe16;
    using Ext2StateBase<Dev>::writeLe32;

    /// @brief Write `.` and `..` entries into a newly allocated directory block.
    /// @param dirDataBlk Physical block number for the directory.
    /// @param newDirIno Inode number of the new directory.
    /// @param parentIno Parent directory inode number.
    /// @return True when written cleanly to disk.
    bool initEmptyDirBlock(uint32_t dirDataBlk, uint32_t newDirIno, uint32_t parentIno) const noexcept
    {
        uint8_t dirBuf[kExt2MaxBlockSize] {};
        writeLe32(dirBuf, 0U, newDirIno);
        writeLe16(dirBuf, 4U, 12U);
        dirBuf[6] = 1U;
        dirBuf[7] = kExt2FtDir;
        dirBuf[8] = static_cast<unsigned char>('.');

        writeLe32(dirBuf, 12U, parentIno);
        writeLe16(dirBuf, 16U, static_cast<uint16_t>(m_sb.blockSize - 12U));
        dirBuf[18] = 2U;
        dirBuf[19] = kExt2FtDir;
        dirBuf[20] = static_cast<unsigned char>('.');
        dirBuf[21] = static_cast<unsigned char>('.');
        return writeBlock(dirDataBlk, dirBuf);
    }

    /// @brief Allocate, initialise, and link a new subdirectory inode inside `parentIno`.
    /// @param parentIno Parent directory inode number.
    /// @param base New directory name slice.
    /// @param creds Caller credentials.
    /// @return Zero on success, or negative errno.
    int64_t createDirInode(
        uint32_t parentIno, victorios::types::StringView base, const victorios::sys::ProcessCredentials& creds) noexcept
    {
        uint32_t newDirIno = 0U;
        if (!allocateInode(true, newDirIno))
            return victorios::abi::kErrNoSpc;

        uint32_t dirDataBlk = 0U;
        if (!allocateBlock(dirDataBlk)) {
            freeInode(newDirIno, true);
            return victorios::abi::kErrNoSpc;
        }
        if (!initEmptyDirBlock(dirDataBlk, newDirIno, parentIno)) {
            freeBlock(dirDataBlk);
            freeInode(newDirIno, true);
            return victorios::abi::kErrIo;
        }

        Ext2Inode dirInode {};
        dirInode.mode        = static_cast<uint16_t>(kExt2ModeDir | 0x1EDU);
        dirInode.uid         = static_cast<uint16_t>(creds.euid & 0xFFFFU);
        dirInode.gid         = static_cast<uint16_t>(creds.egid & 0xFFFFU);
        dirInode.size        = m_sb.blockSize;
        dirInode.linksCount  = 2U;
        dirInode.blocks      = m_sectorsPerBlock;
        dirInode.blockPtr[0] = dirDataBlk;
        if (!writeInodeRaw(newDirIno, dirInode)
            || !addDirEntry(parentIno, newDirIno, base.data(), base.size(), kExt2FtDir)) {
            freeBlock(dirDataBlk);
            freeInode(newDirIno, true);
            return victorios::abi::kErrNoSpc;
        }

        Ext2Inode parent {};
        if (readInodeRaw(parentIno, parent)) {
            ++parent.linksCount;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)writeInodeRaw(parentIno, parent);
        }
        return 0LL;
    }

    /// @brief Reclaim blocks, mark deleted, and decrement parent link count for a removed directory.
    /// @param targetIno Removed directory inode number.
    /// @param target Loaded directory inode updated in place.
    /// @param parentIno Parent directory inode number.
    void freeDirectoryInode(uint32_t targetIno, Ext2Inode& target, uint32_t parentIno) noexcept
    {
        const uint32_t oldBlocks = m_sectorsPerBlock > 0U ? (target.blocks / m_sectorsPerBlock) : 0U;
        if (oldBlocks > kExt2DirectBlocks)
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)freeIndirectRange(target, kExt2DirectBlocks, oldBlocks);
        for (uint32_t i = 0U; i < kExt2DirectBlocks; ++i) {
            if (target.blockPtr[i] != 0U) {
                freeBlock(target.blockPtr[i]);
                target.blockPtr[i] = 0U;
            }
        }
        target.linksCount = 0U;
        target.size       = 0U;
        target.blocks     = 0U;
        target.dtime      = kExt2DeletedTime;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
        (void)writeInodeRaw(targetIno, target);
        freeInode(targetIno, true);

        Ext2Inode parent {};
        if (readInodeRaw(parentIno, parent) && (parent.linksCount > 0U)) {
            --parent.linksCount;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)writeInodeRaw(parentIno, parent);
        }
    }

    /// @brief Check whether `ancestorIno` lies along the parent chain of `startIno`.
    /// @param ancestorIno Candidate ancestor directory inode.
    /// @param startIno Starting directory inode.
    /// @return True when `ancestorIno` equals or dominates `startIno`.
    bool isAncestorInode(uint32_t ancestorIno, uint32_t startIno) const noexcept
    {
        uint32_t walkIno = startIno;
        for (size_t step = 0U; step < kMaxVfsNodes; ++step) {
            if (walkIno == ancestorIno)
                return true;
            if (walkIno == kExt2RootInode)
                return false;
            uint32_t parentIno = 0U;
            if (!findDirEntry(walkIno, "..", 2U, parentIno) || (parentIno == walkIno))
                return false;
            walkIno = parentIno;
        }
        return false;
    }

    /// @brief Scan one directory block for the `entryIndex`-th non-dot child entry.
    /// @param blkBuf Loaded directory block buffer.
    /// @param entryIndex Zero-based target index among non-dot children.
    /// @param seen Running count of non-dot children seen so far.
    /// @param outInode Output child inode number on match.
    /// @param outName Output child name slice inside `blkBuf` on match.
    /// @return True when the requested entry was found in `blkBuf`.
    bool scanDirBlockForIndex(const uint8_t* blkBuf, size_t entryIndex, size_t& seen, uint32_t& outInode,
        victorios::types::StringView& outName) const noexcept
    {
        size_t off = 0U;
        while (off + 8U <= m_sb.blockSize) {
            Ext2DirEntry de {};
            decodeDirEntry(blkBuf + off, de);
            if ((de.recLen < 8U) || (off + de.recLen > m_sb.blockSize))
                break;
            if ((de.inode != 0U) && (de.nameLen > 0U) && (off + 8U + de.nameLen <= m_sb.blockSize)) {
                const auto* ename = static_cast<const char*>(static_cast<const void*>(blkBuf + off + 8U));
                if (!isDotName(ename, de.nameLen)) {
                    if (seen == entryIndex) {
                        outInode = de.inode;
                        outName  = victorios::types::StringView(ename, de.nameLen);
                        return true;
                    }
                    ++seen;
                }
            }
            off += de.recLen;
        }
        return false;
    }

    /// @brief Check whether a decoded directory entry matches `name` byte-for-byte.
    /// @param blkBuf Directory block buffer.
    /// @param off Byte offset of the directory entry inside `blkBuf`.
    /// @param de Decoded directory entry header.
    /// @param name Target filename slice.
    /// @return True when active and identical to `name`.
    bool dirEntryMatchesName(
        const uint8_t* blkBuf, size_t off, const Ext2DirEntry& de, victorios::types::StringView name) const noexcept
    {
        if ((de.inode == 0U) || (de.nameLen != name.size()) || (off + 8U + de.nameLen > m_sb.blockSize))
            return false;
        for (size_t i = 0U; i < name.size(); ++i) {
            if (static_cast<char>(blkBuf[off + 8U + i]) != name[i])
                return false;
        }
        return true;
    }

    /// @brief Search one loaded directory block for `name`.
    /// @param blkBuf Directory block buffer.
    /// @param name Target filename slice.
    /// @param outChildInode Output matching inode number.
    /// @return True when found inside `blkBuf`.
    bool findDirEntryInBlock(
        const uint8_t* blkBuf, victorios::types::StringView name, uint32_t& outChildInode) const noexcept
    {
        size_t off = 0U;
        while (off + 8U <= m_sb.blockSize) {
            Ext2DirEntry de {};
            decodeDirEntry(blkBuf + off, de);
            if ((de.recLen < 8U) || (off + de.recLen > m_sb.blockSize))
                break;
            if (dirEntryMatchesName(blkBuf, off, de, name)) {
                outChildInode = de.inode;
                return true;
            }
            off += de.recLen;
        }
        return false;
    }

    /// @brief Find `name[0..nameLen)` inside directory `dirIno`.
    /// @param dirIno One-based directory inode.
    /// @param name Entry name bytes.
    /// @param nameLen Byte length of `name`.
    /// @param outChildInode Output matching inode number.
    /// @return True when an active matching entry exists.
    bool findDirEntry(uint32_t dirIno, const char* name, size_t nameLen, uint32_t& outChildInode) const noexcept
    {
        Ext2Inode dir {};
        if (!readInodeRaw(dirIno, dir)
            || ((static_cast<unsigned int>(dir.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir))
            return false;

        const uint32_t numBlocks = blockCountForSize(dir.size);
        const victorios::types::StringView nameView(name, nameLen);
        uint8_t blkBuf[kExt2MaxBlockSize] {};
        for (uint32_t lb = 0U; lb < numBlocks; ++lb) {
            uint32_t physBlk = 0U;
            if (!getInodeBlock(dir, lb, physBlk) || (physBlk == 0U))
                continue;
            if (!readBlock(physBlk, blkBuf))
                return false;
            if (findDirEntryInBlock(blkBuf, nameView, outChildInode))
                return true;
        }
        return false;
    }

    /// @brief Serialise a directory entry record into `blkBuf` at `off`.
    /// @param blkBuf Target directory block buffer.
    /// @param off Byte offset inside `blkBuf`.
    /// @param w Entry inode, record length, name, and file type.
    static void writeDirEntryAt(uint8_t* blkBuf, size_t off, const DirEntryWrite& w) noexcept
    {
        writeLe32(blkBuf, off + 0U, w.childIno);
        writeLe16(blkBuf, off + 4U, w.recLen);
        blkBuf[off + 6U] = static_cast<uint8_t>(w.name.size());
        blkBuf[off + 7U] = w.ft;
        for (size_t i = 0U; i < w.name.size(); ++i)
            blkBuf[off + 8U + i] = static_cast<uint8_t>(w.name[i]);
    }

    /// @brief Try to insert `w` into free slack space inside `blkBuf` and flush to `physBlk`.
    /// @param blkBuf Loaded directory block buffer.
    /// @param physBlk Physical disk block number of `blkBuf`.
    /// @param w Entry payload with `recLen` set to the required aligned size.
    /// @return True when inserted and written cleanly.
    bool tryInsertDirEntryInBlock(uint8_t* blkBuf, uint32_t physBlk, const DirEntryWrite& w) const noexcept
    {
        size_t off = 0U;
        while (off + 8U <= m_sb.blockSize) {
            Ext2DirEntry de {};
            decodeDirEntry(blkBuf + off, de);
            if ((de.recLen < 8U) || (off + de.recLen > m_sb.blockSize))
                break;
            if ((de.inode == 0U) && (de.recLen >= w.recLen)) {
                DirEntryWrite fit = w;
                fit.recLen        = de.recLen;
                writeDirEntryAt(blkBuf, off, fit);
                return writeBlock(physBlk, blkBuf);
            }
            const uint16_t actual = dirEntryAlignedSize(de.nameLen);
            if ((de.inode != 0U) && (de.recLen >= actual + w.recLen)) {
                writeLe16(blkBuf, off + 4U, actual);
                DirEntryWrite split = w;
                split.recLen        = static_cast<uint16_t>(de.recLen - actual);
                writeDirEntryAt(blkBuf, off + actual, split);
                return writeBlock(physBlk, blkBuf);
            }
            off += de.recLen;
        }
        return false;
    }

    /// @brief Allocate a new directory block, write `entry` into it, and update `dir.size`.
    /// @param dirIno Target directory inode number.
    /// @param dir Loaded directory inode updated in place.
    /// @param numBlocks Current logical block count of `dir`.
    /// @param entry Entry metadata to write at offset zero.
    /// @return True when allocated, written, and persisted cleanly.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool appendDirEntryBlock(uint32_t dirIno, Ext2Inode& dir, uint32_t numBlocks, const DirEntryWrite& entry) noexcept
    {
        uint32_t physBlk = 0U;
        if (ensureInodeBlock(dir, numBlocks, physBlk) < 0LL)
            return false;
        uint8_t blkBuf[kExt2MaxBlockSize] {};
        DirEntryWrite fullBlockEntry = entry;
        fullBlockEntry.recLen        = static_cast<uint16_t>(m_sb.blockSize);
        writeDirEntryAt(blkBuf, 0U, fullBlockEntry);
        if (!writeBlock(physBlk, blkBuf))
            return false;
        dir.size = (numBlocks + 1U) * m_sb.blockSize;
        return writeInodeRaw(dirIno, dir);
    }

    /// @brief Insert a directory entry into `dirIno` and grow the directory when full.
    /// @param dirIno Target directory inode number.
    /// @param childIno Inode number referenced by the new entry.
    /// @param name Entry name bytes.
    /// @param nameLen Byte length of `name`.
    /// @param fileType Directory entry `EXT2_FT_*` type byte.
    /// @return True when inserted and written to disk.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool addDirEntry(uint32_t dirIno, uint32_t childIno, const char* name, size_t nameLen, uint8_t fileType) noexcept
    {
        if ((nameLen == 0U) || (nameLen > 255U))
            return false;
        Ext2Inode dir {};
        if (!readInodeRaw(dirIno, dir)
            || ((static_cast<unsigned int>(dir.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir))
            return false;

        const DirEntryWrite entry {
            .childIno = childIno,
            .recLen   = dirEntryAlignedSize(nameLen),
            .name     = victorios::types::StringView(name, nameLen),
            .ft       = (m_sb.featureIncompat & kExt2IncompatFileType) != 0U ? fileType : static_cast<uint8_t>(0U),
        };
        const uint32_t numBlocks = blockCountForSize(dir.size);
        uint8_t blkBuf[kExt2MaxBlockSize] {};
        for (uint32_t lb = 0U; lb < numBlocks; ++lb) {
            uint32_t physBlk = 0U;
            if (!getInodeBlock(dir, lb, physBlk) || (physBlk == 0U))
                continue;
            if (!readBlock(physBlk, blkBuf))
                return false;
            if (tryInsertDirEntryInBlock(blkBuf, physBlk, entry))
                return true;
        }
        return appendDirEntryBlock(dirIno, dir, numBlocks, entry);
    }

    /// @brief Unlink matching entry `name` from a loaded directory block in place.
    /// @param blkBuf Directory block buffer updated on match.
    /// @param name Target filename slice.
    /// @return True when `name` was found and removed in `blkBuf`.
    bool removeDirEntryInBlock(uint8_t* blkBuf, victorios::types::StringView name) const noexcept
    {
        size_t off     = 0U;
        size_t prevOff = 0U;
        bool hasPrev   = false;
        while (off + 8U <= m_sb.blockSize) {
            Ext2DirEntry de {};
            decodeDirEntry(blkBuf + off, de);
            if ((de.recLen < 8U) || (off + de.recLen > m_sb.blockSize))
                break;
            if (dirEntryMatchesName(blkBuf, off, de, name)) {
                if (hasPrev) {
                    const uint16_t prevLen = readLe16(blkBuf, prevOff + 4U);
                    writeLe16(blkBuf, prevOff + 4U, static_cast<uint16_t>(prevLen + de.recLen));
                } else {
                    writeLe32(blkBuf, off + 0U, 0U);
                    blkBuf[off + 6U] = 0U;
                    blkBuf[off + 7U] = 0U;
                }
                return true;
            }
            prevOff = off;
            hasPrev = true;
            off += de.recLen;
        }
        return false;
    }

    /// @brief Remove matching directory entry `name[0..nameLen)` from `dirIno`.
    /// @param dirIno Parent directory inode number.
    /// @param name Entry name bytes.
    /// @param nameLen Byte length of `name`.
    /// @return True when removed cleanly.
    bool removeDirEntry(uint32_t dirIno, const char* name, size_t nameLen) const noexcept
    {
        Ext2Inode dir {};
        if (!readInodeRaw(dirIno, dir)
            || ((static_cast<unsigned int>(dir.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir))
            return false;

        const uint32_t numBlocks = blockCountForSize(dir.size);
        const victorios::types::StringView nameView(name, nameLen);
        uint8_t blkBuf[kExt2MaxBlockSize] {};
        for (uint32_t lb = 0U; lb < numBlocks; ++lb) {
            uint32_t physBlk = 0U;
            if (!getInodeBlock(dir, lb, physBlk) || (physBlk == 0U))
                continue;
            if (!readBlock(physBlk, blkBuf))
                return false;
            if (removeDirEntryInBlock(blkBuf, nameView))
                return writeBlock(physBlk, blkBuf);
        }
        return false;
    }

    /// @brief Check whether one directory block contains only `.` and `..` entries.
    /// @param blkBuf Loaded directory block buffer.
    /// @return True when no non-dot active entries exist in `blkBuf`.
    bool isDirBlockEmpty(const uint8_t* blkBuf) const noexcept
    {
        size_t off = 0U;
        while (off + 8U <= m_sb.blockSize) {
            Ext2DirEntry de {};
            decodeDirEntry(blkBuf + off, de);
            if ((de.recLen < 8U) || (off + de.recLen > m_sb.blockSize))
                break;
            if ((de.inode != 0U) && (de.nameLen > 0U) && (off + 8U + de.nameLen <= m_sb.blockSize)) {
                const auto* ename = static_cast<const char*>(static_cast<const void*>(blkBuf + off + 8U));
                if (!isDotName(ename, de.nameLen))
                    return false;
            }
            off += de.recLen;
        }
        return true;
    }

    /// @brief Check whether directory `dirIno` contains only `.` and `..`.
    /// @param dirIno Directory inode number.
    /// @return True when no non-dot child entries exist.
    bool isDirEmpty(uint32_t dirIno) const noexcept
    {
        Ext2Inode dir {};
        if (!readInodeRaw(dirIno, dir)
            || ((static_cast<unsigned int>(dir.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir))
            return false;

        const uint32_t numBlocks = blockCountForSize(dir.size);
        uint8_t blkBuf[kExt2MaxBlockSize] {};
        for (uint32_t lb = 0U; lb < numBlocks; ++lb) {
            uint32_t physBlk = 0U;
            if (!getInodeBlock(dir, lb, physBlk) || (physBlk == 0U))
                continue;
            if (!readBlock(physBlk, blkBuf))
                return false;
            if (!isDirBlockEmpty(blkBuf))
                return false;
        }
        return true;
    }

    /// @brief Update the `..` parent link inside moved directory `dirIno`.
    /// @param dirIno Moved directory inode number.
    /// @param newParentIno New parent directory inode number.
    /// @return True when updated cleanly.
    bool updateDotDotParent(uint32_t dirIno, uint32_t newParentIno) const noexcept
    {
        Ext2Inode dir {};
        if (!readInodeRaw(dirIno, dir)
            || ((static_cast<unsigned int>(dir.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir))
            return false;
        const uint32_t physBlk = dir.blockPtr[0];
        if (physBlk == 0U)
            return false;
        uint8_t blkBuf[kExt2MaxBlockSize] {};
        if (!readBlock(physBlk, blkBuf))
            return false;
        size_t off = 0U;
        while (off + 8U <= m_sb.blockSize) {
            Ext2DirEntry de {};
            decodeDirEntry(blkBuf + off, de);
            if ((de.recLen < 8U) || (off + de.recLen > m_sb.blockSize))
                break;
            if ((de.inode != 0U) && (de.nameLen == 2U) && (blkBuf[off + 8U] == '.') && (blkBuf[off + 9U] == '.')) {
                writeLe32(blkBuf, off + 0U, newParentIno);
                return writeBlock(physBlk, blkBuf);
            }
            off += de.recLen;
        }
        return false;
    }

    /// @brief Expand a symlink target confined to the active `chroot` jail into `combined`.
    /// @param parentDir Normalised parent directory containing the symlink.
    /// @param symTarget Raw symlink target string.
    /// @param combined Destination buffer of size `kMaxVfsPathLen * 2U`.
    /// @param clen Output length written into `combined`.
    /// @return Zero on success, or negative errno.
    int64_t buildChrootSymlinkPath(victorios::types::StringView parentDir, victorios::types::StringView symTarget,
        char* combined, size_t& clen) const noexcept
    {
        if (!isPathWithinChroot(parentDir))
            return victorios::abi::kErrNoEnt;
        char relNorm[kMaxVfsPathLen] {};
        size_t relNormLen = 0U;
        if (symTarget[0] == '/') {
            if (!VfsPathBase::normalizePath(symTarget, relNorm, sizeof(relNorm), relNormLen))
                return victorios::abi::kErrInvalidArg;
        } else {
            const char* relPtr  = (parentDir.size() == m_chrootLen) ? "/" : (parentDir.data() + m_chrootLen);
            const size_t relLen = (parentDir.size() == m_chrootLen) ? 1U : (parentDir.size() - m_chrootLen);
            if (!VfsPathBase::resolvePath(
                    victorios::types::StringView(relPtr, relLen), symTarget, relNorm, sizeof(relNorm), relNormLen))
                return victorios::abi::kErrNameTooLong;
        }
        for (size_t k = 0U; k < m_chrootLen; ++k)
            combined[clen++] = m_chrootDir[k];
        const size_t copyOff = ((relNormLen == 1U) && (relNorm[0] == '/')) ? 1U : 0U;
        for (size_t k = copyOff; k < relNormLen; ++k)
            combined[clen++] = relNorm[k];
        return 0LL;
    }

    /// @brief Build the combined path after expanding symlink `next` at segment `seg`.
    /// @param normView Current normalised path string.
    /// @param seg Start and end indices of the symlink segment inside `normView`.
    /// @param next Loaded symlink inode.
    /// @param combined Destination buffer of size `kMaxVfsPathLen * 2U`.
    /// @param clen Output length written into `combined`.
    /// @return Zero on success, or negative errno.
    int64_t buildSymlinkCombinedPath(victorios::types::StringView normView, PathSegmentPos seg, const Ext2Inode& next,
        char* combined, size_t& clen) const noexcept
    {
        char target[kMaxVfsPathLen] {};
        const size_t tlen = readSymlinkTarget(next, target, sizeof(target));
        if (tlen == 0U)
            return victorios::abi::kErrNoEnt;
        clen = 0U;
        if (m_chrootLen > 1U) {
            const size_t parentLen = (seg.start <= 1U) ? 1U : (seg.start - 1U);
            const int64_t err      = buildChrootSymlinkPath(victorios::types::StringView(normView.data(), parentLen),
                victorios::types::StringView(target, tlen), combined, clen);
            if (err < 0LL)
                return err;
        } else {
            if (target[0] != '/') {
                for (size_t i = 0U; i < seg.start; ++i)
                    combined[clen++] = normView[i];
            }
            for (size_t i = 0U; i < tlen; ++i)
                combined[clen++] = target[i];
        }
        if (seg.end < normView.size()) {
            if (clen + (normView.size() - seg.end) >= kMaxVfsPathLen * 2U)
                return victorios::abi::kErrNameTooLong;
            for (size_t i = seg.end; i < normView.size(); ++i)
                combined[clen++] = normView[i];
        }
        combined[clen] = '\0';
        return 0LL;
    }

    /// @brief Traverse one directory component from `curIno` with search permission checks.
    /// @param curIno Current directory inode number.
    /// @param seg Component name slice.
    /// @param creds Optional caller credentials enforced for `+x` search permission.
    /// @param nextIno Output child inode number.
    /// @return Zero on success, or negative errno.
    int64_t stepResolveComponent(uint32_t curIno, victorios::types::StringView seg,
        const victorios::sys::ProcessCredentials* creds, uint32_t& nextIno) const noexcept
    {
        Ext2Inode cur {};
        if (!readInodeRaw(curIno, cur))
            return victorios::abi::kErrIo;
        if ((static_cast<unsigned int>(cur.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir)
            return victorios::abi::kErrNotDir;
        if ((creds != nullptr) && !creds->isRoot()
            && !victorios::sys::checkFileAccess(
                *creds, static_cast<uint32_t>(cur.mode & 0xFFFU), cur.uid, cur.gid, victorios::sys::kAccessExec))
            return victorios::abi::kErrPermission;
        return findDirEntry(curIno, seg.data(), seg.size(), nextIno) ? 0LL : victorios::abi::kErrNoEnt;
    }

    /// @brief Expand symlink `next` at `seg` and recurse into `resolvePath()`.
    /// @param normView Current normalised path string.
    /// @param seg Start and end indices of the symlink segment inside `normView`.
    /// @param next Loaded symlink inode.
    /// @param opts Recursion depth, follow flag, and caller credentials.
    /// @param outInode Output resolved inode number.
    /// @return Zero on success, or negative errno.
    int64_t expandAndResolveSymlink(victorios::types::StringView normView, PathSegmentPos seg, const Ext2Inode& next,
        ResolveOpts opts, uint32_t& outInode) const noexcept
    {
        char combined[kMaxVfsPathLen * 2U] {};
        size_t clen          = 0U;
        const int64_t symErr = buildSymlinkCombinedPath(normView, seg, next, combined, clen);
        if (symErr < 0LL)
            return symErr;
        return resolvePath(
            victorios::types::StringView(combined, clen), opts.followLast, outInode, opts.depth + 1U, opts.creds);
    }

    /// @brief Resolve `rawPath` to an `ext2` inode number with symlink expansion.
    /// @param rawPath Mount-relative path starting with `/`.
    /// @param followLast True to dereference a symbolic link at the final segment.
    /// @param outInode Output resolved inode number.
    /// @param depth Current recursion depth guarding against loops.
    /// @param creds Optional caller credentials enforced for directory search (`+x`) checks.
    /// @return Zero on success, or negative errno.
    int64_t resolvePath(victorios::types::StringView rawPath, bool followLast, uint32_t& outInode, size_t depth = 0U,
        const victorios::sys::ProcessCredentials* creds = nullptr) const noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        if (depth > kExt2MaxSymlinkHops)
            return victorios::abi::kErrLoop;

        char norm[kMaxVfsPathLen] {};
        size_t normLen = 0U;
        if (!VfsPathBase::normalizePath(rawPath, norm, sizeof(norm), normLen))
            return victorios::abi::kErrInvalidArg;
        const victorios::types::StringView normView(norm, normLen);
        if (!isPathWithinChroot(normView))
            return victorios::abi::kErrNoEnt;

        uint32_t curIno = kExt2RootInode;
        size_t pos      = 1U;
        while (pos < normLen) {
            const size_t segEnd = nextSegmentEnd(normView, pos);
            uint32_t nextIno    = 0U;
            const int64_t stepErr
                = stepResolveComponent(curIno, victorios::types::StringView(norm + pos, segEnd - pos), creds, nextIno);
            if (stepErr < 0LL)
                return stepErr;
            Ext2Inode next {};
            if (!readInodeRaw(nextIno, next))
                return victorios::abi::kErrIo;
            if (((static_cast<unsigned int>(next.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) == kExt2ModeLnk)
                && ((segEnd < normLen) || followLast)) {
                return expandAndResolveSymlink(
                    normView, PathSegmentPos { pos, segEnd }, next, ResolveOpts { followLast, depth, creds }, outInode);
            }
            curIno = nextIno;
            pos    = segEnd + 1U;
        }
        outInode = curIno;
        return 0LL;
    }

    /// @brief Resolve parent directory inode and trailing segment name for `rawPath`.
    /// @param rawPath Mount-relative path starting with `/`.
    /// @param out Output split parent inode and trailing basename.
    /// @param creds Optional caller credentials enforced for directory search (`+x`) checks.
    /// @return Zero on success, or negative errno.
    int64_t splitParent(victorios::types::StringView rawPath, SplitPath& out,
        const victorios::sys::ProcessCredentials* creds = nullptr) const noexcept
    {
        char norm[kMaxVfsPathLen] {};
        size_t normLen = 0U;
        if (!VfsPathBase::normalizePath(rawPath, norm, sizeof(norm), normLen))
            return victorios::abi::kErrInvalidArg;
        if ((normLen == 1U) && (norm[0] == '/')) {
            out.parentIno = kExt2RootInode;
            out.baseLen   = 0U;
            out.base[0]   = '\0';
            return 0LL;
        }

        size_t lastSlash = 0U;
        for (size_t i = normLen; i > 0U; --i) {
            if (norm[i - 1U] == '/') {
                lastSlash = i - 1U;
                break;
            }
        }
        const size_t baseLen = normLen - (lastSlash + 1U);
        if (baseLen >= sizeof(out.base))
            return victorios::abi::kErrNameTooLong;
        for (size_t i = 0U; i < baseLen; ++i)
            out.base[i] = norm[lastSlash + 1U + i];
        out.base[baseLen] = '\0';
        out.baseLen       = baseLen;

        const victorios::types::StringView parentView
            = lastSlash == 0U ? victorios::types::StringView("/", 1U) : victorios::types::StringView(norm, lastSlash);
        return resolvePath(parentView, true, out.parentIno, 0U, creds);
    }

public:
};

} // namespace victorios::fs
