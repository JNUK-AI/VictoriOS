#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/Ext2Types.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Write-back `ext2` sector cache and low-level superblock, group, and inode storage.
namespace victorios::fs {

/// @brief Bounded direct-mapped write-back 512-byte sector cache wrapping a `BlockDevice`.
/// @tparam Dev Underlying sector block device satisfying `BlockDevice`.
/// @tparam kSlots Power-of-two cache slot count.
/// @satisfies VICTORIOS-SRV-VFS-001-09
template <BlockDevice Dev, size_t kSlots = 256U> class CachedBlockDevice {
    static_assert(
        (kSlots > 0U) && ((kSlots & (kSlots - 1U)) == 0U), "CachedBlockDevice slot count must be a power of two");

public:
    /// @brief Byte size of one cached disk sector.
    static constexpr size_t kSectorBytes = 512U;

    /// @brief Construct an unattached `CachedBlockDevice` with empty slots.
    constexpr CachedBlockDevice() noexcept = default;

    /// @brief Attach an initialised underlying block device and clear all cache slots.
    /// @param dev Reference to the backing `BlockDevice`.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores or mutates non-const dev handle
    void attach(Dev& dev) noexcept
    {
        reset();
        m_dev = &dev;
    }

    /// @brief Clear all cached sector metadata and detach the backing device.
    void reset() noexcept
    {
        for (size_t i = 0U; i < kSlots; ++i) {
            m_slots[i].lba   = 0ULL;
            m_slots[i].valid = false;
            m_slots[i].dirty = false;
        }
        m_dev = nullptr;
    }

    /// @brief Read `count` 512-byte sectors starting at `lba` through the cache.
    /// @param lba Zero-based starting logical sector index.
    /// @param count Sector count to read.
    /// @param dst Destination byte span.
    /// @return True when all sectors were served cleanly, or false on I/O error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool readSectors(uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst) noexcept
    {
        if (!isInitialized())
            return false;
        if (count == 0U)
            return true;
        if ((dst.data() == nullptr) || (dst.size() < static_cast<size_t>(count) * kSectorBytes))
            return false;
        if (lba > UINT64_MAX - static_cast<uint64_t>(count))
            return false;

        const uint64_t devSectors = m_dev->sectorCount();
        for (uint32_t i = 0U; i < count; ++i) {
            const uint64_t curLba = lba + static_cast<uint64_t>(i);
            Slot& slot            = m_slots[static_cast<size_t>(curLba) & (kSlots - 1U)];
            if ((!slot.valid || (slot.lba != curLba)) && !populateSlot(curLba, devSectors, slot))
                return false;
            __builtin_memcpy(dst.data() + static_cast<size_t>(i) * kSectorBytes, slot.data, kSectorBytes);
        }
        return true;
    }

    /// @brief Write `count` 512-byte sectors starting at `lba` into the write-back cache.
    /// @param lba Zero-based starting logical sector index.
    /// @param count Sector count to write.
    /// @param src Source byte span.
    /// @return True when all sectors were buffered cleanly, or false on eviction I/O error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool writeSectors(uint64_t lba, uint32_t count, victorios::types::Span<const uint8_t> src) noexcept
    {
        if (!isInitialized())
            return false;
        if (count == 0U)
            return true;
        if ((src.data() == nullptr) || (src.size() < static_cast<size_t>(count) * kSectorBytes))
            return false;
        if (lba > UINT64_MAX - static_cast<uint64_t>(count))
            return false;

        for (uint32_t i = 0U; i < count; ++i) {
            const uint64_t curLba = lba + static_cast<uint64_t>(i);
            Slot& slot            = m_slots[static_cast<size_t>(curLba) & (kSlots - 1U)];
            if (slot.valid && slot.dirty && (slot.lba != curLba)) {
                if (!flushSlot(slot))
                    return false;
            }
            __builtin_memcpy(slot.data, src.data() + static_cast<size_t>(i) * kSectorBytes, kSectorBytes);
            slot.lba   = curLba;
            slot.valid = true;
            slot.dirty = true;
        }
        return true;
    }

    /// @brief Write back all dirty cached sectors and flush the backing device.
    /// @return True when every dirty sector and backing flush succeeded.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool flush() noexcept
    {
        if (!isInitialized())
            return false;
        for (size_t i = 0U; i < kSlots; ++i) {
            if (!flushSlot(m_slots[i]))
                return false;
        }
        return m_dev->flush();
    }

    /// @brief Return total block capacity in 512-byte sectors.
    /// @return Sector count from the backing device, or zero when detached.
    uint64_t sectorCount() const noexcept
    {
        return m_dev != nullptr ? m_dev->sectorCount() : 0ULL;
    }

    /// @brief Return whether the backing block device is attached and initialised.
    /// @return True when ready for sector requests.
    bool isInitialized() const noexcept
    {
        return (m_dev != nullptr) && m_dev->isInitialized();
    }

private:
    /// @brief One direct-mapped cache line storing a single 512-byte sector.
    /// @satisfies VICTORIOS-SRV-VFS-001-09
    struct Slot {
        /// @brief Cached logical sector index.
        uint64_t lba { 0ULL };
        /// @brief True when `data` holds valid sector contents.
        bool valid { false };
        /// @brief True when `data` holds unwritten modifications.
        bool dirty { false };
        /// @brief Cached 512-byte sector payload.
        uint8_t data[kSectorBytes] {};
    };

    /// @brief Flush dirty cache slots conflicting with a read-ahead window.
    /// @param baseLba First sector index of the read-ahead window.
    /// @param fetchCount Sector count in the read-ahead window.
    /// @return True when all conflicting dirty slots flushed cleanly.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool flushReadAheadConflicts(uint64_t baseLba, uint32_t fetchCount) noexcept
    {
        for (uint32_t k = 0U; k < fetchCount; ++k) {
            Slot& raSlot = m_slots[static_cast<size_t>(baseLba + k) & (kSlots - 1U)];
            if (raSlot.valid && raSlot.dirty && (raSlot.lba != baseLba + k) && !flushSlot(raSlot))
                return false;
        }
        return true;
    }

    /// @brief Load a multi-sector read-ahead window into non-dirty cache slots.
    /// @param baseLba First sector index of the read-ahead window.
    /// @param fetchCount Sector count to fetch.
    /// @param missSlot Cache slot for the originally requested sector.
    /// @return True when the backing read succeeded.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool fillReadAhead(uint64_t baseLba, uint32_t fetchCount, Slot& missSlot) noexcept
    {
        constexpr uint64_t kReadAheadSectors = kSlots < 8U ? static_cast<uint64_t>(kSlots) : 8ULL;
        if (!flushReadAheadConflicts(baseLba, fetchCount))
            return false;
        uint8_t raBuf[kReadAheadSectors * kSectorBytes] {};
        if (!m_dev->readSectors(baseLba, fetchCount,
                victorios::types::Span<uint8_t>(raBuf, static_cast<size_t>(fetchCount) * kSectorBytes))) {
            missSlot.valid = false;
            missSlot.dirty = false;
            return false;
        }
        for (uint32_t k = 0U; k < fetchCount; ++k) {
            const uint64_t raLba = baseLba + static_cast<uint64_t>(k);
            Slot& raSlot         = m_slots[static_cast<size_t>(raLba) & (kSlots - 1U)];
            if (raSlot.valid && raSlot.dirty && (raSlot.lba == raLba))
                continue;
            __builtin_memcpy(raSlot.data, raBuf + static_cast<size_t>(k) * kSectorBytes, kSectorBytes);
            raSlot.lba   = raLba;
            raSlot.valid = true;
            raSlot.dirty = false;
        }
        return true;
    }

    /// @brief Populate a cache miss using aligned read-ahead or a single-sector read.
    /// @param curLba Missing logical sector index.
    /// @param devSectors Total sectors reported by the backing device.
    /// @param slot Direct-mapped cache slot for `curLba`.
    /// @return True when `slot` holds `curLba` on return.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool populateSlot(uint64_t curLba, uint64_t devSectors, Slot& slot) noexcept
    {
        constexpr uint64_t kReadAheadSectors = kSlots < 8U ? static_cast<uint64_t>(kSlots) : 8ULL;
        const uint64_t baseLba               = curLba & ~(kReadAheadSectors - 1ULL);
        uint32_t fetchCount                  = static_cast<uint32_t>(kReadAheadSectors);
        if ((baseLba < devSectors) && (devSectors - baseLba < kReadAheadSectors))
            fetchCount = static_cast<uint32_t>(devSectors - baseLba);
        if ((baseLba <= curLba) && (curLba < baseLba + static_cast<uint64_t>(fetchCount)) && (fetchCount > 1U))
            return fillReadAhead(baseLba, fetchCount, slot);
        if (!flushSlot(slot))
            return false;
        if (!m_dev->readSectors(curLba, 1U, victorios::types::Span<uint8_t>(slot.data, kSectorBytes))) {
            slot.valid = false;
            slot.dirty = false;
            return false;
        }
        slot.lba   = curLba;
        slot.valid = true;
        slot.dirty = false;
        return true;
    }

    /// @brief Flush a single dirty slot to the backing device.
    /// @param slot Target cache slot.
    /// @return True when clean or flushed successfully, or false on write error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool flushSlot(Slot& slot) noexcept
    {
        if (!slot.valid || !slot.dirty)
            return true;
        if (!m_dev->writeSectors(slot.lba, 1U, victorios::types::Span<const uint8_t>(slot.data, kSectorBytes))) {
            return false;
        }
        slot.dirty = false;
        return true;
    }

    /// @brief Attached underlying `BlockDevice`, or `nullptr`.
    Dev* m_dev { nullptr };
    /// @brief Fixed array of direct-mapped 512-byte sector slots.
    Slot m_slots[kSlots] {};
};

/// @brief Non-polymorphic base implementing `ext2` block, superblock, group, and raw inode I/O.
/// @tparam Dev Underlying sector block device satisfying `BlockDevice`.
/// @satisfies VICTORIOS-SRV-VFS-001-09
template <BlockDevice Dev> class Ext2StorageBase : public Ext2StateBase<Dev> {
public:
    using Ext2StateBase<Dev>::isMounted;

protected:
    using typename Ext2StateBase<Dev>::OpenInodeRef;
    using Ext2StateBase<Dev>::kMaxOpenInodes;
    using Ext2StateBase<Dev>::m_dev;
    using Ext2StateBase<Dev>::m_groupCount;
    using Ext2StateBase<Dev>::m_mounted;
    using Ext2StateBase<Dev>::m_openInodes;
    using Ext2StateBase<Dev>::m_sb;
    using Ext2StateBase<Dev>::m_sectorsPerBlock;
    using Ext2StateBase<Dev>::readLe16;
    using Ext2StateBase<Dev>::readLe32;
    using Ext2StateBase<Dev>::writeLe16;
    using Ext2StateBase<Dev>::writeLe32;

public:
    /// @brief Validate and mount an `ext2` volume from `dev`.
    /// @param dev Initialised `BlockDevice` backing the filesystem image.
    /// @return True when a valid `ext2` superblock and group table mounted cleanly.
    bool mount(Dev& dev) noexcept
    {
        unmount();
        if (!dev.isInitialized() || (dev.sectorCount() < 4ULL))
            return false;

        m_dev = &dev;
        if (!readSuperblock()) {
            m_dev = nullptr;
            return false;
        }
        m_mounted = true;
        return true;
    }

    /// @brief Detach the active `BlockDevice` without modifying disk blocks.
    void unmount() noexcept
    {
        m_dev             = nullptr;
        m_sb              = Ext2Superblock {};
        m_groupCount      = 0U;
        m_sectorsPerBlock = 2U;
        m_mounted         = false;
        for (size_t i = 0U; i < kMaxOpenInodes; ++i)
            m_openInodes[i] = OpenInodeRef {};
    }

    /// @brief Flush superblock metadata and device caches to persistent storage.
    /// @return True when the volume is unmounted or all blocks flushed cleanly.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool sync() noexcept
    {
        if (!isMounted())
            return false;
        if (!writeSuperblock())
            return false;
        return m_dev->flush();
    }

protected:
    /// @brief Compute logical block count covering `byteSize`.
    /// @param byteSize File size in bytes.
    /// @return Ceiling count of filesystem blocks.
    uint32_t blockCountForSize(uint32_t byteSize) const noexcept
    {
        if (byteSize == 0U)
            return 0U;
        return static_cast<uint32_t>((static_cast<uint64_t>(byteSize) + m_sb.blockSize - 1ULL) / m_sb.blockSize);
    }

    /// @brief Read one filesystem block `blockNum` into `dst` (`m_sb.blockSize` bytes).
    /// @param blockNum Zero-based filesystem block index.
    /// @param dst Destination buffer holding at least `m_sb.blockSize` bytes.
    /// @return True when all underlying sectors read cleanly.
    bool readBlock(uint32_t blockNum, uint8_t* dst) const noexcept
    {
        if ((m_dev == nullptr) || (blockNum >= m_sb.blocksCount))
            return false;
        const uint64_t lba = static_cast<uint64_t>(blockNum) * m_sectorsPerBlock;
        return m_dev->readSectors(lba, m_sectorsPerBlock, victorios::types::Span<uint8_t>(dst, m_sb.blockSize));
    }

    /// @brief Write one filesystem block `blockNum` from `src` (`m_sb.blockSize` bytes).
    /// @param blockNum Zero-based filesystem block index.
    /// @param src Source buffer holding `m_sb.blockSize` bytes.
    /// @return True when all underlying sectors wrote cleanly.
    bool writeBlock(uint32_t blockNum, const uint8_t* src) const noexcept
    {
        if ((m_dev == nullptr) || (blockNum >= m_sb.blocksCount))
            return false;
        const uint64_t lba = static_cast<uint64_t>(blockNum) * m_sectorsPerBlock;
        return m_dev->writeSectors(lba, m_sectorsPerBlock, victorios::types::Span<const uint8_t>(src, m_sb.blockSize));
    }

    /// @brief Validate superblock geometry, block size, and inode size invariants.
    /// @return True when every geometry invariant holds.
    bool validateSuperblockGeometry() const noexcept
    {
        if ((m_sb.inodesCount < kExt2RootInode) || (m_sb.blocksCount < 4U) || (m_sb.blocksPerGroup == 0U)
            || (m_sb.inodesPerGroup == 0U) || (m_sb.inodesPerGroup > m_sb.inodesCount))
            return false;
        if ((m_sb.firstDataBlock >= m_sb.blocksCount) || (m_sb.inodeSize < 128U) || (m_sb.inodeSize > m_sb.blockSize)
            || ((m_sb.inodeSize & (m_sb.inodeSize - 1U)) != 0U))
            return false;
        return static_cast<uint64_t>(m_sb.blocksCount) * m_sectorsPerBlock <= m_dev->sectorCount();
    }

    /// @brief Parse and validate the `ext2` superblock from sectors `2..3`.
    /// @return True when magic, block size, and geometry pass validation.
    bool readSuperblock() noexcept
    {
        uint8_t sbRaw[1024] {};
        if (!m_dev->readSectors(2ULL, 2U, victorios::types::Span<uint8_t>(sbRaw, sizeof(sbRaw))))
            return false;

        m_sb.magic            = readLe16(sbRaw, 0x38U);
        const uint32_t logBlk = readLe32(sbRaw, 0x18U);
        if ((m_sb.magic != kExt2Magic) || (logBlk > 2U))
            return false;

        m_sb.blockSize       = 1024U << logBlk;
        m_sectorsPerBlock    = m_sb.blockSize / 512U;
        m_sb.inodesCount     = readLe32(sbRaw, 0x00U);
        m_sb.blocksCount     = readLe32(sbRaw, 0x04U);
        m_sb.freeBlocksCount = readLe32(sbRaw, 0x0CU);
        m_sb.freeInodesCount = readLe32(sbRaw, 0x10U);
        m_sb.firstDataBlock  = readLe32(sbRaw, 0x14U);
        m_sb.blocksPerGroup  = readLe32(sbRaw, 0x20U);
        m_sb.inodesPerGroup  = readLe32(sbRaw, 0x28U);
        m_sb.revLevel        = readLe32(sbRaw, 0x4CU);
        m_sb.firstIno        = m_sb.revLevel >= 1U ? readLe32(sbRaw, 0x54U) : 11U;
        m_sb.inodeSize       = static_cast<unsigned short>(m_sb.revLevel >= 1U ? readLe16(sbRaw, 0x58U) : 128U);
        m_sb.featureIncompat = m_sb.revLevel >= 1U ? readLe32(sbRaw, 0x60U) : 0U;

        if (!validateSuperblockGeometry())
            return false;

        m_groupCount = (m_sb.blocksCount - m_sb.firstDataBlock + m_sb.blocksPerGroup - 1U) / m_sb.blocksPerGroup;
        if (m_groupCount == 0U)
            return false;

        Ext2GroupDesc gd0 {};
        return readGroupDesc(0U, gd0);
    }

    /// @brief Flush mutated superblock counters (`freeBlocksCount`, `freeInodesCount`, `state`) to sectors `2..3`.
    /// @return True when sectors `2..3` wrote cleanly.
    bool writeSuperblock() const noexcept
    {
        if (m_dev == nullptr)
            return false;
        uint8_t sbRaw[1024] {};
        if (!m_dev->readSectors(2ULL, 2U, victorios::types::Span<uint8_t>(sbRaw, sizeof(sbRaw))))
            return false;
        writeLe32(sbRaw, 0x0CU, m_sb.freeBlocksCount);
        writeLe32(sbRaw, 0x10U, m_sb.freeInodesCount);
        writeLe16(sbRaw, 0x3AU, kExt2StateValid);
        return m_dev->writeSectors(2ULL, 2U, victorios::types::Span<const uint8_t>(sbRaw, sizeof(sbRaw)));
    }

    /// @brief Compute block index and byte offset of block group descriptor `groupIdx`.
    /// @param groupIdx Zero-based block group index.
    /// @param outBlk Output block number holding the descriptor.
    /// @param outOff Output byte offset inside `outBlk`.
    /// @return True when `groupIdx < m_groupCount`.
    bool groupDescLocation(uint32_t groupIdx, uint32_t& outBlk, size_t& outOff) const noexcept
    {
        if (groupIdx >= m_groupCount)
            return false;
        const uint32_t bgdtStart = m_sb.firstDataBlock + 1U;
        const size_t byteOff     = static_cast<size_t>(groupIdx) * 32U;
        outBlk                   = bgdtStart + static_cast<uint32_t>(byteOff / m_sb.blockSize);
        outOff                   = byteOff % m_sb.blockSize;
        return true;
    }

    /// @brief Read block group descriptor `groupIdx` from the `BGDT`.
    /// @param groupIdx Zero-based group index.
    /// @param out Decoded `Ext2GroupDesc`.
    /// @return True when read cleanly.
    bool readGroupDesc(uint32_t groupIdx, Ext2GroupDesc& out) const noexcept
    {
        uint32_t blk = 0U;
        size_t off   = 0U;
        if (!groupDescLocation(groupIdx, blk, off))
            return false;
        uint8_t buf[kExt2MaxBlockSize] {};
        if (!readBlock(blk, buf))
            return false;
        out.blockBitmap     = readLe32(buf, off + 0x00U);
        out.inodeBitmap     = readLe32(buf, off + 0x04U);
        out.inodeTable      = readLe32(buf, off + 0x08U);
        out.freeBlocksCount = readLe16(buf, off + 0x0CU);
        out.freeInodesCount = readLe16(buf, off + 0x0EU);
        out.usedDirsCount   = readLe16(buf, off + 0x10U);
        return true;
    }

    /// @brief Write block group descriptor `gd` back to the `BGDT`.
    /// @param groupIdx Zero-based group index.
    /// @param gd Descriptor values to write.
    /// @return True when written cleanly.
    bool writeGroupDesc(uint32_t groupIdx, const Ext2GroupDesc& gd) const noexcept
    {
        uint32_t blk = 0U;
        size_t off   = 0U;
        if (!groupDescLocation(groupIdx, blk, off))
            return false;
        uint8_t buf[kExt2MaxBlockSize] {};
        if (!readBlock(blk, buf))
            return false;
        writeLe32(buf, off + 0x00U, gd.blockBitmap);
        writeLe32(buf, off + 0x04U, gd.inodeBitmap);
        writeLe32(buf, off + 0x08U, gd.inodeTable);
        writeLe16(buf, off + 0x0CU, gd.freeBlocksCount);
        writeLe16(buf, off + 0x0EU, gd.freeInodesCount);
        writeLe16(buf, off + 0x10U, gd.usedDirsCount);
        return writeBlock(blk, buf);
    }

    /// @brief Locate the disk block and byte offset holding `inodeNum`.
    /// @param inodeNum One-based inode index (`1..m_sb.inodesCount`).
    /// @param outBlk Output disk block number.
    /// @param outOff Output byte offset inside `outBlk`.
    /// @return True when `inodeNum` is within range.
    bool inodeLocation(uint32_t inodeNum, uint32_t& outBlk, size_t& outOff) const noexcept
    {
        if ((inodeNum == 0U) || (inodeNum > m_sb.inodesCount))
            return false;
        const uint32_t zeroBased = inodeNum - 1U;
        const uint32_t group     = zeroBased / m_sb.inodesPerGroup;
        const uint32_t index     = zeroBased % m_sb.inodesPerGroup;
        Ext2GroupDesc gd {};
        if (!readGroupDesc(group, gd))
            return false;
        const uint64_t byteOff = static_cast<uint64_t>(index) * m_sb.inodeSize;
        outBlk                 = gd.inodeTable + static_cast<uint32_t>(byteOff / m_sb.blockSize);
        outOff                 = static_cast<size_t>(byteOff % m_sb.blockSize);
        return (outBlk < m_sb.blocksCount) && (outOff + 128U <= m_sb.blockSize);
    }

    /// @brief Read on-disk inode `inodeNum` into `out`.
    /// @param inodeNum One-based inode index.
    /// @param out Decoded `Ext2Inode`.
    /// @return True when read cleanly.
    bool readInodeRaw(uint32_t inodeNum, Ext2Inode& out) const noexcept
    {
        uint32_t blk = 0U;
        size_t off   = 0U;
        if (!inodeLocation(inodeNum, blk, off))
            return false;
        uint8_t buf[kExt2MaxBlockSize] {};
        if (!readBlock(blk, buf))
            return false;
        out.mode = readLe16(buf, off + 0x00U);
        out.uid  = static_cast<uint32_t>(readLe16(buf, off + 0x02U))
            | (static_cast<uint32_t>(readLe16(buf, off + 0x78U)) << 16U);
        out.size  = readLe32(buf, off + 0x04U);
        out.atime = readLe32(buf, off + 0x08U);
        out.ctime = readLe32(buf, off + 0x0CU);
        out.mtime = readLe32(buf, off + 0x10U);
        out.dtime = readLe32(buf, off + 0x14U);
        out.gid   = static_cast<uint32_t>(readLe16(buf, off + 0x18U))
            | (static_cast<uint32_t>(readLe16(buf, off + 0x7AU)) << 16U);
        out.linksCount = readLe16(buf, off + 0x1AU);
        out.blocks     = readLe32(buf, off + 0x1CU);
        for (size_t i = 0U; i < 15U; ++i)
            out.blockPtr[i] = readLe32(buf, off + 0x28U + i * 4U);
        return true;
    }

    /// @brief Write `in` to on-disk inode `inodeNum`.
    /// @param inodeNum One-based inode index.
    /// @param in Inode fields to serialise.
    /// @return True when written cleanly.
    bool writeInodeRaw(uint32_t inodeNum, const Ext2Inode& in) const noexcept
    {
        uint32_t blk = 0U;
        size_t off   = 0U;
        if (!inodeLocation(inodeNum, blk, off))
            return false;
        uint8_t buf[kExt2MaxBlockSize] {};
        if (!readBlock(blk, buf))
            return false;
        writeLe16(buf, off + 0x00U, in.mode);
        writeLe16(buf, off + 0x02U, static_cast<uint16_t>(in.uid & 0xFFFFU));
        writeLe32(buf, off + 0x04U, in.size);
        writeLe32(buf, off + 0x08U, in.atime);
        writeLe32(buf, off + 0x0CU, in.ctime);
        writeLe32(buf, off + 0x10U, in.mtime);
        writeLe32(buf, off + 0x14U, in.dtime);
        writeLe16(buf, off + 0x18U, static_cast<uint16_t>(in.gid & 0xFFFFU));
        writeLe16(buf, off + 0x1AU, in.linksCount);
        writeLe32(buf, off + 0x1CU, in.blocks);
        writeLe16(buf, off + 0x78U, static_cast<uint16_t>((in.uid >> 16U) & 0xFFFFU));
        writeLe16(buf, off + 0x7AU, static_cast<uint16_t>((in.gid >> 16U) & 0xFFFFU));
        for (size_t i = 0U; i < 15U; ++i)
            writeLe32(buf, off + 0x28U + i * 4U, in.blockPtr[i]);
        return writeBlock(blk, buf);
    }

    /// @brief Check whether caller credentials permit modifying entries inside `parent`.
    /// @param parent Parent directory inode.
    /// @param creds Caller credentials.
    /// @return True when write and search permissions are granted.
    static bool checkDirModifyPerm(const Ext2Inode& parent, const victorios::sys::ProcessCredentials& creds) noexcept
    {
        return victorios::sys::checkFileAccess(creds, static_cast<uint32_t>(parent.mode & 0xFFFU), parent.uid,
            parent.gid, victorios::sys::kAccessWrite | victorios::sys::kAccessExec);
    }

    /// @brief Verify `DAC` access permissions for opening `inode` with `openFlags`.
    /// @param inode Target regular file or directory inode.
    /// @param openFlags POSIX open bitmask.
    /// @param creds Caller credentials.
    /// @return True when access is permitted.
    static bool checkOpenInodeAccess(
        const Ext2Inode& inode, uint32_t openFlags, const victorios::sys::ProcessCredentials& creds) noexcept
    {
        const uint32_t accessMode = openFlags & 3U;
        const bool wantsWrite
            = (accessMode == kOpenWriteOnly) || (accessMode == kOpenReadWrite) || ((openFlags & kOpenTrunc) != 0U);
        uint32_t need = 0U;
        if (accessMode != kOpenWriteOnly)
            need |= victorios::sys::kAccessRead;
        if (wantsWrite)
            need |= victorios::sys::kAccessWrite;
        return victorios::sys::checkFileAccess(
            creds, static_cast<uint32_t>(inode.mode & 0xFFFU), inode.uid, inode.gid, need);
    }

    /// @brief Load and verify that `inodeNum` refers to a regular file inode.
    /// @param inodeNum One-based target inode number.
    /// @param outInode Output loaded `Ext2Inode`.
    /// @return Zero on success, or negative errno.
    int64_t loadRegularInode(uint32_t inodeNum, Ext2Inode& outInode) const noexcept
    {
        if (!readInodeRaw(inodeNum, outInode))
            return victorios::abi::kErrBadCap;
        const uint16_t type = static_cast<unsigned short>(
            static_cast<unsigned int>(outInode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask));
        if (type == kExt2ModeDir)
            return victorios::abi::kErrIsDir;
        if (type != kExt2ModeReg)
            return victorios::abi::kErrInvalidArg;
        return 0LL;
    }

    /// @brief Validate inode type compatibility against `openFlags`.
    /// @param type File type mode bits (`kExt2ModeTypeMask`).
    /// @param openFlags POSIX open bitmask.
    /// @return Zero when compatible, or negative errno.
    static int64_t validateOpenInodeType(uint16_t type, uint32_t openFlags) noexcept
    {
        if ((type != kExt2ModeReg) && (type != kExt2ModeDir))
            return victorios::abi::kErrInvalidArg;
        if (((openFlags & kOpenDirectory) != 0U) && (type != kExt2ModeDir))
            return victorios::abi::kErrNotDir;
        const uint32_t accessMode = openFlags & 3U;
        if ((type == kExt2ModeDir) && ((accessMode == kOpenWriteOnly) || (accessMode == kOpenReadWrite)))
            return victorios::abi::kErrIsDir;
        return 0LL;
    }

    /// @brief Check whether caller credentials permit updating `uid` and `gid` on `inode`.
    /// @param inode Target `ext2` inode.
    /// @param uid Requested user identifier, or `0xFFFFFFFFU` to preserve.
    /// @param gid Requested group identifier, or `0xFFFFFFFFU` to preserve.
    /// @param creds Caller credentials.
    /// @return True when ownership change is permitted.
    static bool canChangeInodeOwner(
        const Ext2Inode& inode, uint32_t uid, uint32_t gid, const victorios::sys::ProcessCredentials& creds) noexcept
    {
        if ((uid != 0xFFFFFFFFU) && !creds.isRoot())
            return false;
        if ((gid != 0xFFFFFFFFU) && !creds.isRoot() && ((creds.euid != inode.uid) || !creds.inGroup(gid)))
            return false;
        return true;
    }
};

} // namespace victorios::fs
