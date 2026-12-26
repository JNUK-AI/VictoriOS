#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/Ext2Cache.hpp"
#include "victorios/fs/Ext2Types.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief `ext2` block, inode, bitmap, and indirect-block allocation layer.
namespace victorios::fs {

/// @brief Non-polymorphic base implementing `ext2` allocation, extents, and inode I/O.
/// @tparam Dev Underlying sector block device satisfying `BlockDevice`.
/// @satisfies VICTORIOS-SRV-VFS-001-10
template <BlockDevice Dev> class Ext2AllocBase : public Ext2StorageBase<Dev> {
public:
    using Ext2StateBase<Dev>::isMounted;

protected:
    using typename Ext2StateBase<Dev>::OpenInodeRef;
    using Ext2StorageBase<Dev>::blockCountForSize;
    using Ext2StorageBase<Dev>::canChangeInodeOwner;
    using Ext2StateBase<Dev>::fillVfsStat;
    using Ext2StateBase<Dev>::kMaxOpenInodes;
    using Ext2StorageBase<Dev>::loadRegularInode;
    using Ext2StateBase<Dev>::m_groupCount;
    using Ext2StateBase<Dev>::m_openInodes;
    using Ext2StateBase<Dev>::m_sb;
    using Ext2StateBase<Dev>::m_sectorsPerBlock;
    using Ext2StorageBase<Dev>::readBlock;
    using Ext2StorageBase<Dev>::readGroupDesc;
    using Ext2StorageBase<Dev>::readInodeRaw;
    using Ext2StateBase<Dev>::readLe32;
    using Ext2StorageBase<Dev>::writeBlock;
    using Ext2StorageBase<Dev>::writeGroupDesc;
    using Ext2StorageBase<Dev>::writeInodeRaw;
    using Ext2StateBase<Dev>::writeLe32;
    using Ext2StorageBase<Dev>::writeSuperblock;

public:
    /// @brief Retain an open reference on `inodeNum` to defer unlink reclamation.
    /// @param inodeNum One-based inode index to retain.
    /// @return True when the reference was recorded, or false when the table is full.
    bool retainInode(uint32_t inodeNum) noexcept
    {
        if (inodeNum == 0U)
            return false;
        size_t freeIdx = kMaxOpenInodes;
        for (size_t i = 0U; i < kMaxOpenInodes; ++i) {
            if (m_openInodes[i].inode == inodeNum) {
                ++m_openInodes[i].refs;
                return true;
            }
            if ((m_openInodes[i].inode == 0U) && (freeIdx == kMaxOpenInodes))
                freeIdx = i;
        }
        if (freeIdx == kMaxOpenInodes)
            return false;
        m_openInodes[freeIdx] = OpenInodeRef { inodeNum, 1U, false };
        return true;
    }

    /// @brief Release one open reference on `inodeNum` and reclaim unlinked storage at zero refs.
    /// @param inodeNum One-based inode index to release.
    void releaseInode(uint32_t inodeNum) noexcept
    {
        if (inodeNum == 0U)
            return;
        for (size_t i = 0U; i < kMaxOpenInodes; ++i) {
            if (m_openInodes[i].inode != inodeNum)
                continue;
            if (m_openInodes[i].refs > 1U) {
                --m_openInodes[i].refs;
                return;
            }
            const bool destroy = m_openInodes[i].unlinked;
            m_openInodes[i]    = OpenInodeRef {};
            if (destroy && isMounted())
                destroyUnlinkedInode(inodeNum);
            return;
        }
    }

    /// @brief Populate `outStat` from an explicit `ext2` inode number.
    /// @param inodeNum One-based inode index.
    /// @param outStat Destination `VfsStat` record.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t statInode(uint32_t inodeNum, VfsStat& outStat) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        Ext2Inode inode {};
        if (!readInodeRaw(inodeNum, inode))
            return victorios::abi::kErrBadCap;
        fillVfsStat(inodeNum, inode, outStat);
        return 0LL;
    }

    /// @brief Read up to `dst.size()` bytes from `inodeNum` starting at `offset`.
    /// @param inodeNum One-based target regular file inode.
    /// @param offset Byte offset within the file.
    /// @param dst Destination byte buffer.
    /// @return Bytes copied, zero at `EOF`, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t readInode(uint32_t inodeNum, uint64_t offset, victorios::types::Span<uint8_t> dst) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        Ext2Inode inode {};
        if (!readInodeRaw(inodeNum, inode))
            return victorios::abi::kErrBadCap;
        if ((static_cast<unsigned int>(inode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) == kExt2ModeDir)
            return victorios::abi::kErrIsDir;
        if ((static_cast<unsigned int>(inode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeReg)
            return victorios::abi::kErrInvalidArg;
        if ((offset >= inode.size) || dst.empty())
            return 0LL;
        if (dst.data() == nullptr)
            return victorios::abi::kErrFault;

        const uint64_t avail = static_cast<uint64_t>(inode.size) - offset;
        const size_t want    = dst.size() < avail ? dst.size() : static_cast<size_t>(avail);
        size_t copied        = 0U;
        while (copied < want) {
            const uint64_t curPos = offset + copied;
            const size_t blkOff   = static_cast<size_t>(curPos % m_sb.blockSize);
            const size_t chunk
                = (want - copied) < (m_sb.blockSize - blkOff) ? (want - copied) : (m_sb.blockSize - blkOff);
            if (!readInodeChunk(inode, curPos, dst.data() + copied, chunk))
                return victorios::abi::kErrIo;
            copied += chunk;
        }
        return static_cast<int64_t>(copied);
    }

    /// @brief Write payload bytes into regular file `inodeNum` at `offset`.
    /// @param inodeNum One-based target regular file inode.
    /// @param offset Starting byte offset.
    /// @param src Payload bytes to write.
    /// @param creds Caller credentials used to clear `setuid`/`setgid` bits on non-root writes.
    /// @return Bytes written on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t writeInode(uint32_t inodeNum, uint64_t offset, victorios::types::Span<const uint8_t> src,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        if ((src.size() > 0U) && (src.data() == nullptr))
            return victorios::abi::kErrFault;
        Ext2Inode inode {};
        const int64_t valErr = loadRegularInode(inodeNum, inode);
        if (valErr < 0LL)
            return valErr;
        if (src.empty())
            return 0LL;
        if (!validateWriteBounds(offset, src.size()))
            return victorios::abi::kErrNoSpc;

        size_t written = 0U;
        while (written < src.size()) {
            const uint64_t curPos = offset + written;
            const size_t chunk    = blockChunkLen(curPos, src.size() - written);
            const int64_t wrc     = writeInodeChunk(inode, curPos, src.data() + written, chunk);
            if (wrc < 0LL) {
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                (void)writeInodeRaw(inodeNum, inode);
                return wrc;
            }
            written += chunk;
        }

        const uint64_t endOffset = offset + src.size();
        if (endOffset > inode.size)
            inode.size = static_cast<uint32_t>(endOffset);
        if (!creds.isRoot())
            inode.mode &= static_cast<unsigned int>(
                static_cast<uint16_t>(~(victorios::sys::kModeSetUid | victorios::sys::kModeSetGid)));
        return writeInodeRaw(inodeNum, inode) ? static_cast<int64_t>(written) : victorios::abi::kErrIo;
    }

    /// @brief Resize regular file `inodeNum` to `newSize` bytes, freeing excess blocks.
    /// @param inodeNum One-based target regular file inode.
    /// @param newSize Target byte length.
    /// @param creds Caller credentials used to clear `setuid`/`setgid` bits on non-root updates.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t truncateInode(uint32_t inodeNum, uint64_t newSize,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        Ext2Inode inode {};
        if (!readInodeRaw(inodeNum, inode))
            return victorios::abi::kErrBadCap;
        const uint16_t type = static_cast<unsigned short>(
            static_cast<unsigned int>(inode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask));
        if (type == kExt2ModeDir)
            return victorios::abi::kErrIsDir;
        if (type != kExt2ModeReg)
            return victorios::abi::kErrInvalidArg;
        if (!validateWriteBounds(newSize, 0U))
            return victorios::abi::kErrNoSpc;

        const uint32_t oldBlocks = blockCountForSize(inode.size);
        const uint32_t newBlocks = blockCountForSize(static_cast<uint32_t>(newSize));
        if ((newBlocks < oldBlocks) && !freeInodeBlockRange(inode, newBlocks, oldBlocks))
            return victorios::abi::kErrIo;

        inode.size = static_cast<uint32_t>(newSize);
        if (!creds.isRoot())
            inode.mode &= static_cast<unsigned int>(
                static_cast<uint16_t>(~(victorios::sys::kModeSetUid | victorios::sys::kModeSetGid)));
        return writeInodeRaw(inodeNum, inode) ? 0LL : victorios::abi::kErrIo;
    }

    /// @brief Update Unix permission bits directly for `inodeNum`.
    /// @param inodeNum One-based target inode.
    /// @param mode New permission bits (`07777`).
    /// @param creds Caller credentials; owner or root is required.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t chmodInode(uint32_t inodeNum, uint32_t mode,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        Ext2Inode inode {};
        if (!readInodeRaw(inodeNum, inode))
            return victorios::abi::kErrBadCap;
        if (!creds.isRoot() && (creds.euid != inode.uid))
            return victorios::abi::kErrPerm;
        uint32_t newMode = mode & 0xFFFU;
        if (!creds.isRoot())
            newMode &= ~(victorios::sys::kModeSetUid | victorios::sys::kModeSetGid);
        inode.mode = static_cast<uint16_t>(
            (static_cast<unsigned int>(inode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) | newMode);
        return writeInodeRaw(inodeNum, inode) ? 0LL : victorios::abi::kErrIo;
    }

    /// @brief Update owner `uid` and `gid` directly for `inodeNum`.
    /// @param inodeNum One-based target inode.
    /// @param uid New owner user identifier, or `0xFFFFFFFFU` to preserve the current owner.
    /// @param gid New owner group identifier, or `0xFFFFFFFFU` to preserve the current group.
    /// @param creds Caller credentials; changing `uid` requires root.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t chownInode(uint32_t inodeNum, uint32_t uid, uint32_t gid,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        Ext2Inode inode {};
        if (!readInodeRaw(inodeNum, inode))
            return victorios::abi::kErrBadCap;
        if (!canChangeInodeOwner(inode, uid, gid, creds))
            return victorios::abi::kErrPerm;
        if (uid != 0xFFFFFFFFU)
            inode.uid = static_cast<uint16_t>(uid & 0xFFFFU);
        if (gid != 0xFFFFFFFFU)
            inode.gid = static_cast<uint16_t>(gid & 0xFFFFU);
        if (((uid != 0xFFFFFFFFU) || (gid != 0xFFFFFFFFU))
            && ((static_cast<unsigned int>(inode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) == kExt2ModeReg))
            inode.mode &= static_cast<unsigned int>(
                static_cast<uint16_t>(~(victorios::sys::kModeSetUid | victorios::sys::kModeSetGid)));
        return writeInodeRaw(inodeNum, inode) ? 0LL : victorios::abi::kErrIo;
    }

    /// @brief Update access and modification timestamps directly for `inodeNum`.
    /// @param inodeNum One-based target inode.
    /// @param spec Timestamp values and update flags.
    /// @param creds Caller credentials; owner, root, or write access is required.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t utimensInode(uint32_t inodeNum, const UtimensSpec& spec,
        const victorios::sys::ProcessCredentials& creds = victorios::sys::kRootCreds) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        Ext2Inode inode {};
        if (!readInodeRaw(inodeNum, inode))
            return victorios::abi::kErrBadCap;
        if (!creds.isRoot() && (creds.euid != inode.uid)
            && !victorios::sys::checkFileAccess(creds, static_cast<uint32_t>(inode.mode & 0xFFFU), inode.uid, inode.gid,
                victorios::sys::kAccessWrite)) {
            return victorios::abi::kErrPermission;
        }
        if (spec.updateAtime)
            inode.atime = static_cast<uint32_t>(static_cast<unsigned long long>(spec.atimeSec) & 0xFFFFFFFFLLU);
        if (spec.updateMtime)
            inode.mtime = static_cast<uint32_t>(static_cast<unsigned long long>(spec.mtimeSec) & 0xFFFFFFFFLLU);
        if (spec.updateAtime || spec.updateMtime)
            inode.ctime = static_cast<uint32_t>(static_cast<unsigned long long>(spec.ctimeSec) & 0xFFFFFFFFLLU);
        return writeInodeRaw(inodeNum, inode) ? 0LL : victorios::abi::kErrIo;
    }

protected:
    /// @brief Allocate one free data block and zero its contents on disk.
    /// @param outBlockNum Output allocated block index.
    /// @return True when a free block was allocated and zeroed.
    bool allocateBlock(uint32_t& outBlockNum) noexcept
    {
        if (m_sb.freeBlocksCount == 0U)
            return false;
        uint8_t bmp[kExt2MaxBlockSize] {};
        uint8_t zeros[kExt2MaxBlockSize] {};

        for (uint32_t g = 0U; g < m_groupCount; ++g) {
            Ext2GroupDesc gd {};
            if (!readGroupDesc(g, gd) || (gd.freeBlocksCount == 0U))
                continue;
            if (!readBlock(gd.blockBitmap, bmp))
                return false;

            const uint32_t groupStart = m_sb.firstDataBlock + g * m_sb.blocksPerGroup;
            const uint32_t remaining  = m_sb.blocksCount - groupStart;
            const uint32_t limit      = remaining < m_sb.blocksPerGroup ? remaining : m_sb.blocksPerGroup;

            for (uint32_t bit = 0U; bit < limit; ++bit) {
                const uint8_t mask = static_cast<uint8_t>(1U << (bit & 7U));
                if ((static_cast<unsigned int>(bmp[bit >> 3U]) & static_cast<unsigned int>(mask)) == 0U) {
                    bmp[bit >> 3U] |= static_cast<unsigned int>(mask);
                    const uint32_t blk = groupStart + bit;
                    if (!writeBlock(gd.blockBitmap, bmp) || !writeBlock(blk, zeros))
                        return false;
                    --gd.freeBlocksCount;
                    --m_sb.freeBlocksCount;
                    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                    (void)writeGroupDesc(g, gd);
                    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                    (void)writeSuperblock();
                    outBlockNum = blk;
                    return true;
                }
            }
        }
        return false;
    }

    /// @brief Mark disk block `blockNum` free inside its group bitmap and counters.
    /// @param blockNum Block index to release.
    void freeBlock(uint32_t blockNum) noexcept
    {
        if ((blockNum < m_sb.firstDataBlock) || (blockNum >= m_sb.blocksCount))
            return;
        const uint32_t rel = blockNum - m_sb.firstDataBlock;
        const uint32_t g   = rel / m_sb.blocksPerGroup;
        const uint32_t bit = rel % m_sb.blocksPerGroup;
        Ext2GroupDesc gd {};
        uint8_t bmp[kExt2MaxBlockSize] {};
        if (!readGroupDesc(g, gd) || !readBlock(gd.blockBitmap, bmp))
            return;
        const uint8_t mask = static_cast<uint8_t>(1U << (bit & 7U));
        if ((static_cast<unsigned int>(bmp[bit >> 3U]) & static_cast<unsigned int>(mask)) == 0U)
            return;
        bmp[bit >> 3U] = static_cast<uint8_t>(static_cast<unsigned int>(bmp[bit >> 3U])
            & static_cast<unsigned int>(static_cast<uint8_t>(~static_cast<unsigned int>(mask))));
        if (writeBlock(gd.blockBitmap, bmp)) {
            ++gd.freeBlocksCount;
            ++m_sb.freeBlocksCount;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)writeGroupDesc(g, gd);
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)writeSuperblock();
        }
    }

    /// @brief Allocate one free inode slot, updating group and superblock counters.
    /// @param isDir True when allocating an inode for a directory.
    /// @param outInode Output one-based inode number.
    /// @return True when an inode was allocated.
    bool allocateInode(bool isDir, uint32_t& outInode) noexcept
    {
        if (m_sb.freeInodesCount == 0U)
            return false;
        uint8_t bmp[kExt2MaxBlockSize] {};

        for (uint32_t g = 0U; g < m_groupCount; ++g) {
            Ext2GroupDesc gd {};
            if (!readGroupDesc(g, gd) || (gd.freeInodesCount == 0U))
                continue;
            if (!readBlock(gd.inodeBitmap, bmp))
                return false;

            const uint32_t remaining = m_sb.inodesCount - g * m_sb.inodesPerGroup;
            const uint32_t limit     = remaining < m_sb.inodesPerGroup ? remaining : m_sb.inodesPerGroup;
            for (uint32_t bit = 0U; bit < limit; ++bit) {
                const uint32_t ino = g * m_sb.inodesPerGroup + bit + 1U;
                if (ino < m_sb.firstIno)
                    continue;
                const uint8_t mask = static_cast<uint8_t>(1U << (bit & 7U));
                if ((static_cast<unsigned int>(bmp[bit >> 3U]) & static_cast<unsigned int>(mask)) == 0U) {
                    bmp[bit >> 3U] |= static_cast<unsigned int>(mask);
                    if (!writeBlock(gd.inodeBitmap, bmp))
                        return false;
                    --gd.freeInodesCount;
                    if (isDir)
                        ++gd.usedDirsCount;
                    --m_sb.freeInodesCount;
                    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                    (void)writeGroupDesc(g, gd);
                    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                    (void)writeSuperblock();
                    outInode = ino;
                    return true;
                }
            }
        }
        return false;
    }

    /// @brief Mark inode `inodeNum` free inside its group bitmap and counters.
    /// @param inodeNum One-based inode index to release.
    /// @param wasDir True when `inodeNum` was counted under `usedDirsCount`.
    void freeInode(uint32_t inodeNum, bool wasDir) noexcept
    {
        if ((inodeNum == 0U) || (inodeNum > m_sb.inodesCount))
            return;
        const uint32_t zeroBased = inodeNum - 1U;
        const uint32_t g         = zeroBased / m_sb.inodesPerGroup;
        const uint32_t bit       = zeroBased % m_sb.inodesPerGroup;
        Ext2GroupDesc gd {};
        uint8_t bmp[kExt2MaxBlockSize] {};
        if (!readGroupDesc(g, gd) || !readBlock(gd.inodeBitmap, bmp))
            return;
        const uint8_t mask = static_cast<uint8_t>(1U << (bit & 7U));
        if ((static_cast<unsigned int>(bmp[bit >> 3U]) & static_cast<unsigned int>(mask)) == 0U)
            return;
        bmp[bit >> 3U] = static_cast<uint8_t>(static_cast<unsigned int>(bmp[bit >> 3U])
            & static_cast<unsigned int>(static_cast<uint8_t>(~static_cast<unsigned int>(mask))));
        if (writeBlock(gd.inodeBitmap, bmp)) {
            ++gd.freeInodesCount;
            if (wasDir && (gd.usedDirsCount > 0U))
                --gd.usedDirsCount;
            ++m_sb.freeInodesCount;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)writeGroupDesc(g, gd);
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)writeSuperblock();
        }
    }

    /// @brief Resolve logical file block `logicalBlk` inside `inode` (zero when sparse).
    /// @param inode Source `Ext2Inode`.
    /// @param logicalBlk Zero-based logical block index.
    /// @param outPhysBlk Output physical block index, or zero when unmapped.
    /// @return True when lookup succeeded cleanly.
    bool getInodeBlock(const Ext2Inode& inode, uint32_t logicalBlk, uint32_t& outPhysBlk) const noexcept
    {
        if (logicalBlk < kExt2DirectBlocks) {
            outPhysBlk = inode.blockPtr[logicalBlk];
            return true;
        }
        const uint32_t indIdx       = logicalBlk - kExt2DirectBlocks;
        const uint32_t ptrsPerBlock = m_sb.blockSize / 4U;
        if (indIdx >= ptrsPerBlock)
            return false;
        const uint32_t indBlk = inode.blockPtr[kExt2IndirectSlot];
        if (indBlk == 0U) {
            outPhysBlk = 0U;
            return true;
        }
        uint8_t buf[kExt2MaxBlockSize] {};
        if (!readBlock(indBlk, buf))
            return false;
        outPhysBlk = readLe32(buf, static_cast<size_t>(indIdx) * 4U);
        return true;
    }

    /// @brief Assign or allocate a physical disk block for logical block `logicalBlk` in `inode`.
    /// @param inode Mutable `Ext2Inode` updated in memory when allocating.
    /// @param logicalBlk Zero-based logical block index.
    /// @param outPhysBlk Output allocated physical block number.
    /// @return Zero on success, or negative errno.
    int64_t ensureInodeBlock(Ext2Inode& inode, uint32_t logicalBlk, uint32_t& outPhysBlk) noexcept
    {
        if (logicalBlk < kExt2DirectBlocks) {
            if (inode.blockPtr[logicalBlk] == 0U) {
                uint32_t nb = 0U;
                if (!allocateBlock(nb))
                    return victorios::abi::kErrNoSpc;
                inode.blockPtr[logicalBlk] = nb;
                inode.blocks += m_sectorsPerBlock;
            }
            outPhysBlk = inode.blockPtr[logicalBlk];
            return 0LL;
        }

        const uint32_t indIdx       = logicalBlk - kExt2DirectBlocks;
        const uint32_t ptrsPerBlock = m_sb.blockSize / 4U;
        if (indIdx >= ptrsPerBlock)
            return victorios::abi::kErrNoSpc;

        if (inode.blockPtr[kExt2IndirectSlot] == 0U) {
            uint32_t ib = 0U;
            if (!allocateBlock(ib))
                return victorios::abi::kErrNoSpc;
            inode.blockPtr[kExt2IndirectSlot] = ib;
            inode.blocks += m_sectorsPerBlock;
        }

        uint8_t indBuf[kExt2MaxBlockSize] {};
        if (!readBlock(inode.blockPtr[kExt2IndirectSlot], indBuf))
            return victorios::abi::kErrIo;
        uint32_t phys = readLe32(indBuf, static_cast<size_t>(indIdx) * 4U);
        if (phys == 0U) {
            if (!allocateBlock(phys))
                return victorios::abi::kErrNoSpc;
            writeLe32(indBuf, static_cast<size_t>(indIdx) * 4U, phys);
            if (!writeBlock(inode.blockPtr[kExt2IndirectSlot], indBuf))
                return victorios::abi::kErrIo;
            inode.blocks += m_sectorsPerBlock;
        }
        outPhysBlk = phys;
        return 0LL;
    }

    /// @brief Reclaim all disk blocks and metadata belonging to unlinked `inodeNum`.
    /// @param inodeNum One-based inode index with zero links and zero open references.
    void destroyUnlinkedInode(uint32_t inodeNum) noexcept
    {
        Ext2Inode target {};
        if (!readInodeRaw(inodeNum, target))
            return;
        const uint16_t type = static_cast<unsigned short>(
            static_cast<unsigned int>(target.mode) & static_cast<unsigned int>(kExt2ModeTypeMask));
        if (type == kExt2ModeReg)
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)truncateInode(inodeNum, 0ULL);
        else if ((type == kExt2ModeLnk) && (target.blocks > 0U) && (target.blockPtr[0] != 0U))
            freeBlock(target.blockPtr[0]);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
        (void)readInodeRaw(inodeNum, target);
        target.linksCount = 0U;
        target.size       = 0U;
        target.blocks     = 0U;
        target.dtime      = kExt2DeletedTime;
        for (size_t i = 0U; i < 15U; ++i)
            target.blockPtr[i] = 0U;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
        (void)writeInodeRaw(inodeNum, target);
        freeInode(inodeNum, false);
    }

    /// @brief Decrement hard link count and free or defer reclamation at zero links.
    /// @param inodeNum One-based target inode number.
    /// @return Zero on success, or negative errno.
    int64_t decrementAndMaybeDestroyInode(uint32_t inodeNum) noexcept
    {
        Ext2Inode target {};
        // else: intentionally unhandled
        if (!readInodeRaw(inodeNum, target))
            return victorios::abi::kErrIo;
        if (target.linksCount > 1U) {
            --target.linksCount;
            return writeInodeRaw(inodeNum, target) ? 0LL : victorios::abi::kErrIo;
        }
        target.linksCount = 0U;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
        (void)writeInodeRaw(inodeNum, target);
        for (size_t i = 0U; i < kMaxOpenInodes; ++i) {
            if ((m_openInodes[i].inode == inodeNum) && (m_openInodes[i].refs > 0U)) {
                m_openInodes[i].unlinked = true;
                return 0LL;
            }
        }
        destroyUnlinkedInode(inodeNum);
        return 0LL;
    }

    /// @brief Read one block-bounded chunk from `inode` at `curPos` into `dst`.
    /// @param inode Source regular file inode.
    /// @param curPos Byte offset within `inode`.
    /// @param dst Destination buffer for `chunk` bytes.
    /// @param chunk Byte count within the current logical block.
    /// @return True on success, or false on I/O error.
    bool readInodeChunk(const Ext2Inode& inode, uint64_t curPos, uint8_t* dst, size_t chunk) const noexcept
    {
        const uint32_t logicalBlk = static_cast<uint32_t>(curPos / m_sb.blockSize);
        const size_t blkOff       = static_cast<size_t>(curPos % m_sb.blockSize);
        uint32_t physBlk          = 0U;
        if (!getInodeBlock(inode, logicalBlk, physBlk))
            return false;
        if (physBlk == 0U) {
            for (size_t i = 0U; i < chunk; ++i)
                dst[i] = 0U;
            return true;
        }
        uint8_t blkBuf[kExt2MaxBlockSize] {};
        if (!readBlock(physBlk, blkBuf))
            return false;
        for (size_t i = 0U; i < chunk; ++i)
            dst[i] = blkBuf[blkOff + i];
        return true;
    }

    /// @brief Compute the byte count remaining in the current filesystem block at `curPos`.
    /// @param curPos Current byte offset inside an inode.
    /// @param remaining Total bytes still to transfer.
    /// @return Clamped byte count within the current block.
    size_t blockChunkLen(uint64_t curPos, size_t remaining) const noexcept
    {
        const size_t blkAvail = m_sb.blockSize - static_cast<size_t>(curPos % m_sb.blockSize);
        return remaining < blkAvail ? remaining : blkAvail;
    }

    /// @brief Check whether `offset + len` stays within 32-bit `ext2` direct and indirect limits.
    /// @param offset Starting byte offset.
    /// @param len Byte length to write or zero for truncate checks.
    /// @return True when within addressable block limits.
    bool validateWriteBounds(uint64_t offset, size_t len) const noexcept
    {
        const uint64_t ptrsPerBlock     = m_sb.blockSize / 4U;
        const uint64_t maxLogicalBlocks = kExt2DirectBlocks + ptrsPerBlock;
        if ((offset > 0xFFFFFFFFULL) || (len > 0xFFFFFFFFULL - offset))
            return false;
        const uint64_t endOffset = offset + len;
        if (endOffset > 0xFFFFFFFFULL)
            return false;
        return ((endOffset / m_sb.blockSize) + ((endOffset % m_sb.blockSize) != 0ULL ? 1ULL : 0ULL))
            <= maxLogicalBlocks;
    }

    /// @brief Write one block-bounded chunk into `inode` at `curPos`.
    /// @param inode Target regular file inode updated when allocating blocks.
    /// @param curPos Byte offset within `inode`.
    /// @param src Source payload bytes.
    /// @param chunk Byte count within the current logical block.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t writeInodeChunk(Ext2Inode& inode, uint64_t curPos, const uint8_t* src, size_t chunk) noexcept
    {
        const uint32_t logicalBlk = static_cast<uint32_t>(curPos / m_sb.blockSize);
        const size_t blkOff       = static_cast<size_t>(curPos % m_sb.blockSize);
        uint32_t physBlk          = 0U;
        const int64_t brc         = ensureInodeBlock(inode, logicalBlk, physBlk);
        if (brc < 0LL)
            return brc;
        uint8_t blkBuf[kExt2MaxBlockSize] {};
        if (((blkOff != 0U) || (chunk < m_sb.blockSize)) && !readBlock(physBlk, blkBuf))
            return victorios::abi::kErrIo;
        for (size_t i = 0U; i < chunk; ++i)
            blkBuf[blkOff + i] = src[i];
        return writeBlock(physBlk, blkBuf) ? 0LL : victorios::abi::kErrIo;
    }

    /// @brief Free indirect data blocks in `[newBlocks, oldBlocks)` and release the indirect block when empty.
    /// @param inode Target regular file inode.
    /// @param newBlocks New logical block count.
    /// @param oldBlocks Previous logical block count.
    /// @return True on success, or false on I/O error.
    bool freeIndirectRange(Ext2Inode& inode, uint32_t newBlocks, uint32_t oldBlocks) noexcept
    {
        const uint32_t indBlock = inode.blockPtr[kExt2IndirectSlot];
        if ((indBlock == 0U) || (oldBlocks <= kExt2DirectBlocks))
            return true;
        uint8_t indBuf[kExt2MaxBlockSize] {};
        if (!readBlock(indBlock, indBuf))
            return false;
        const uint32_t ptrsPerBlock = m_sb.blockSize / 4U;
        const uint32_t startLb      = newBlocks > kExt2DirectBlocks ? newBlocks : kExt2DirectBlocks;
        for (uint32_t lb = startLb; lb < oldBlocks; ++lb) {
            const uint32_t idx = lb - kExt2DirectBlocks;
            if (idx >= ptrsPerBlock)
                break;
            const uint32_t dataBlk = readLe32(indBuf, idx * 4U);
            if (dataBlk != 0U) {
                freeBlock(dataBlk);
                writeLe32(indBuf, idx * 4U, 0U);
                if (inode.blocks >= m_sectorsPerBlock)
                    inode.blocks -= m_sectorsPerBlock;
            }
        }
        if (newBlocks <= kExt2DirectBlocks) {
            freeBlock(indBlock);
            inode.blockPtr[kExt2IndirectSlot] = 0U;
            if (inode.blocks >= m_sectorsPerBlock)
                inode.blocks -= m_sectorsPerBlock;
        } else {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)writeBlock(indBlock, indBuf);
        }
        return true;
    }

    /// @brief Free direct and indirect data blocks in `[newBlocks, oldBlocks)`.
    /// @param inode Target regular file inode.
    /// @param newBlocks New logical block count.
    /// @param oldBlocks Previous logical block count.
    /// @return True on success, or false on I/O error.
    bool freeInodeBlockRange(Ext2Inode& inode, uint32_t newBlocks, uint32_t oldBlocks) noexcept
    {
        const uint32_t directEnd = oldBlocks < kExt2DirectBlocks ? oldBlocks : kExt2DirectBlocks;
        for (uint32_t lb = newBlocks; lb < directEnd; ++lb) {
            if (inode.blockPtr[lb] != 0U) {
                freeBlock(inode.blockPtr[lb]);
                inode.blockPtr[lb] = 0U;
                if (inode.blocks >= m_sectorsPerBlock)
                    inode.blocks -= m_sectorsPerBlock;
            }
        }
        return freeIndirectRange(inode, newBlocks, oldBlocks);
    }

    /// @brief Store symbolic link target bytes inline or in an allocated data block.
    /// @param sym Target symlink inode updated in place.
    /// @param target Raw symlink target string.
    /// @return Zero on success, or negative errno.
    int64_t writeSymlinkData(Ext2Inode& sym, victorios::types::StringView target) noexcept
    {
        if (target.size() <= kExt2FastSymlinkMax) {
            uint8_t raw[kExt2FastSymlinkMax] {};
            for (size_t i = 0U; i < target.size(); ++i)
                raw[i] = static_cast<uint8_t>(target[i]);
            for (size_t i = 0U; i < 15U; ++i)
                sym.blockPtr[i] = readLe32(raw, i * 4U);
            return 0LL;
        }
        uint32_t blk = 0U;
        if (!allocateBlock(blk))
            return victorios::abi::kErrNoSpc;
        uint8_t blkBuf[kExt2MaxBlockSize] {};
        for (size_t i = 0U; i < target.size(); ++i)
            blkBuf[i] = static_cast<uint8_t>(target[i]);
        if (!writeBlock(blk, blkBuf)) {
            freeBlock(blk);
            return victorios::abi::kErrIo;
        }
        sym.blocks      = m_sectorsPerBlock;
        sym.blockPtr[0] = blk;
        return 0LL;
    }

    /// @brief Read symlink target bytes from either fast inline storage or data block `0`.
    /// @param sym Symlink `Ext2Inode`.
    /// @param outBuf Destination character buffer.
    /// @param outCap Capacity of `outBuf` (including space for null byte).
    /// @return Target length in bytes copied before null terminator.
    size_t readSymlinkTarget(const Ext2Inode& sym, char* outBuf, size_t outCap) const noexcept
    {
        if ((outBuf == nullptr) || (outCap == 0U))
            return 0U;
        const size_t tlen = sym.size < (outCap - 1U) ? sym.size : (outCap - 1U);
        if ((sym.size <= kExt2FastSymlinkMax) && (sym.blocks == 0U)) {
            uint8_t raw[kExt2FastSymlinkMax] {};
            for (size_t i = 0U; i < 15U; ++i)
                writeLe32(raw, i * 4U, sym.blockPtr[i]);
            for (size_t i = 0U; i < tlen; ++i)
                outBuf[i] = static_cast<char>(raw[i]);
            outBuf[tlen] = '\0';
            return tlen;
        }
        uint8_t blkBuf[kExt2MaxBlockSize] {};
        if ((sym.blocks > 0U) && (sym.blockPtr[0] != 0U) && readBlock(sym.blockPtr[0], blkBuf)) {
            for (size_t i = 0U; i < tlen; ++i)
                outBuf[i] = static_cast<char>(blkBuf[i]);
            outBuf[tlen] = '\0';
            return tlen;
        }
        outBuf[0] = '\0';
        return 0U;
    }
};

} // namespace victorios::fs
