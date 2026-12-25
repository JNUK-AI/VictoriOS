#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/VfsCore.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::fs {

/// @brief Concept defining raw 512-byte sector storage required by `Ext2Fs`.
template <typename T>
concept BlockDevice = requires(T& dev, uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst,
    victorios::types::Span<const uint8_t> src) {
    { dev.readSectors(lba, count, dst) } -> victorios::types::SameAs<bool>;
    { dev.writeSectors(lba, count, src) } -> victorios::types::SameAs<bool>;
    { dev.flush() } -> victorios::types::SameAs<bool>;
    { dev.sectorCount() } -> victorios::types::SameAs<uint64_t>;
    { dev.isInitialized() } -> victorios::types::SameAs<bool>;
};

/// @brief Bounded direct-mapped write-back 512-byte sector cache wrapping a `BlockDevice`.
/// @tparam Dev Underlying sector block device satisfying `BlockDevice`.
/// @tparam kSlots Power-of-two cache slot count.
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
    struct Slot {
        /// @brief Cached logical sector index.
        uint64_t lba { 0ULL };
        /// @brief True when `data` holds valid sector contents.
        bool valid { false };
        /// @brief True when `data` holds unwritten modifications.
        bool dirty { false };
        /// @brief Cached 512-byte sector payload.
        uint8_t data[kSectorBytes] { };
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
        uint8_t raBuf[kReadAheadSectors * kSectorBytes] { };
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
    Slot m_slots[kSlots] { };
};

/// @brief Standard `ext2` superblock magic signature at offset `0x38`.
inline constexpr uint16_t kExt2Magic = 0xEF53U;

/// @brief Root directory inode number inside `ext2` volumes.
inline constexpr uint32_t kExt2RootInode = 2U;

/// @brief Maximum supported `ext2` filesystem block size in bytes (`4 kB`).
inline constexpr uint32_t kExt2MaxBlockSize = 4096U;

/// @brief Maximum open `ext2` inode handle count inside `VFS` adapters.
inline constexpr size_t kExt2MaxSymlinkHops = 8U;

/// @brief Maximum inline fast-symlink byte length stored in `i_block[0..14]`.
inline constexpr size_t kExt2FastSymlinkMax = 60U;

/// @brief Number of direct block pointers stored in one `ext2` inode.
inline constexpr uint32_t kExt2DirectBlocks = 12U;

/// @brief Single indirect block slot index inside `ext2` inode `i_block`.
inline constexpr uint32_t kExt2IndirectSlot = 12U;

/// @brief Deletion timestamp written to unlinked inodes outside valid inode range.
inline constexpr uint32_t kExt2DeletedTime = 0x693D0000U;

/// @brief Superblock clean-volume state flag (`EXT2_VALID_FS`).
inline constexpr uint16_t kExt2StateValid = 1U;

/// @brief Incompatible feature bit recording directory entry `file_type` (`EXT2_FEATURE_INCOMPAT_FILETYPE`).
inline constexpr uint32_t kExt2IncompatFileType = 0x0002U;

/// @brief Inode mode mask extracting POSIX file type bits (`S_IFMT`).
inline constexpr uint16_t kExt2ModeTypeMask = 0xF000U;

/// @brief Inode mode value for regular files (`S_IFREG`).
inline constexpr uint16_t kExt2ModeReg = 0x8000U;

/// @brief Inode mode value for directories (`S_IFDIR`).
inline constexpr uint16_t kExt2ModeDir = 0x4000U;

/// @brief Inode mode value for symbolic links (`S_IFLNK`).
inline constexpr uint16_t kExt2ModeLnk = 0xA000U;

/// @brief Directory entry `file_type` code for regular files (`EXT2_FT_REG_FILE`).
inline constexpr uint8_t kExt2FtRegFile = 1U;

/// @brief Directory entry `file_type` code for directories (`EXT2_FT_DIR`).
inline constexpr uint8_t kExt2FtDir = 2U;

/// @brief Directory entry `file_type` code for symbolic links (`EXT2_FT_SYMLINK`).
inline constexpr uint8_t kExt2FtSymlink = 7U;

/// @brief Decoded `ext2` superblock fields relevant to volume mounting and accounting.
struct Ext2Superblock {
    /// @brief Total inode count across all block groups.
    uint32_t inodesCount { 0U };
    /// @brief Total block count across the filesystem.
    uint32_t blocksCount { 0U };
    /// @brief Unallocated free block count reported in superblock.
    uint32_t freeBlocksCount { 0U };
    /// @brief Unallocated free inode count reported in superblock.
    uint32_t freeInodesCount { 0U };
    /// @brief Block index holding the superblock (`1` for 1 kB blocks, `0` otherwise).
    uint32_t firstDataBlock { 0U };
    /// @brief Filesystem block size in bytes (`1024`, `2048`, or `4096`).
    uint32_t blockSize { 1024U };
    /// @brief Blocks managed by one block group.
    uint32_t blocksPerGroup { 0U };
    /// @brief Inodes managed by one block group.
    uint32_t inodesPerGroup { 0U };
    /// @brief Revision level (`0` original or `1` dynamic).
    uint32_t revLevel { 0U };
    /// @brief First non-reserved inode number.
    uint32_t firstIno { 11U };
    /// @brief Byte size of one on-disk inode structure.
    uint16_t inodeSize { 128U };
    /// @brief Incompatible feature bitmask.
    uint32_t featureIncompat { 0U };
    /// @brief Superblock magic (`0xEF53`).
    uint16_t magic { 0U };
};

/// @brief Decoded `ext2` block group descriptor record (`32` bytes on disk).
struct Ext2GroupDesc {
    /// @brief Starting block index of the group's block allocation bitmap.
    uint32_t blockBitmap { 0U };
    /// @brief Starting block index of the group's inode allocation bitmap.
    uint32_t inodeBitmap { 0U };
    /// @brief Starting block index of the group's inode table.
    uint32_t inodeTable { 0U };
    /// @brief Free blocks remaining in this group.
    uint16_t freeBlocksCount { 0U };
    /// @brief Free inodes remaining in this group.
    uint16_t freeInodesCount { 0U };
    /// @brief Directory inode count allocated inside this group.
    uint16_t usedDirsCount { 0U };
};

/// @brief Decoded `ext2` inode record containing mode, size, link count, and pointers.
struct Ext2Inode {
    /// @brief File type and permission bits.
    uint16_t mode { 0U };
    /// @brief Owner user identifier.
    uint16_t uid { 0U };
    /// @brief Lower 32 bits of byte length.
    uint32_t size { 0U };
    /// @brief Last access timestamp (`i_atime`) in seconds.
    uint32_t atime { 0U };
    /// @brief Creation or status change timestamp (`i_ctime`) in seconds.
    uint32_t ctime { 0U };
    /// @brief Last modification timestamp (`i_mtime`) in seconds.
    uint32_t mtime { 0U };
    /// @brief Deletion timestamp (non-zero on unlinked inodes).
    uint32_t dtime { 0U };
    /// @brief Owner group identifier.
    uint16_t gid { 0U };
    /// @brief Hard link reference count.
    uint16_t linksCount { 0U };
    /// @brief Count of allocated 512-byte sectors including indirect pointer blocks.
    uint32_t blocks { 0U };
    /// @brief Twelve direct block pointers plus indirect slots.
    uint32_t blockPtr[15] { };
};

/// @brief Decoded `ext2` directory entry header (`8` bytes on disk before name bytes).
struct Ext2DirEntry {
    /// @brief Referenced inode number, or zero for unused slack space.
    uint32_t inode { 0U };
    /// @brief Total byte distance to the next entry inside the directory block.
    uint16_t recLen { 0U };
    /// @brief Length of the entry name in bytes (`[0..255]`).
    uint8_t nameLen { 0U };
    /// @brief File type tag (`EXT2_FT_*`).
    uint8_t fileType { 0U };
};

/// @brief Filesystem capacity statistics returned by `Ext2Fs::statFs`.
struct Ext2StatFs {
    /// @brief Filesystem block size in bytes.
    uint32_t blockSize { 0U };
    /// @brief Total data and metadata blocks in the mounted volume.
    uint64_t totalBlocks { 0ULL };
    /// @brief Unallocated free blocks reported by the volume.
    uint64_t freeBlocks { 0ULL };
    /// @brief Total inode slots in the mounted volume.
    uint64_t totalInodes { 0ULL };
    /// @brief Unallocated free inodes reported by the volume.
    uint64_t freeInodes { 0ULL };
};

/// @brief Freestanding read-write `ext2` filesystem driver parameterized over `BlockDevice`.
/// @tparam Dev Underlying sector block device satisfying `BlockDevice`.
template <BlockDevice Dev> class Ext2Fs {
public:
    /// @brief Construct an unmounted `Ext2Fs` instance.
    constexpr Ext2Fs() noexcept = default;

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
        m_sb              = Ext2Superblock { };
        m_groupCount      = 0U;
        m_sectorsPerBlock = 2U;
        m_mounted         = false;
        for (size_t i = 0U; i < kMaxOpenInodes; ++i)
            m_openInodes[i] = OpenInodeRef { };
    }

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
            m_openInodes[i]    = OpenInodeRef { };
            if (destroy && isMounted())
                destroyUnlinkedInode(inodeNum);
            return;
        }
    }

    /// @brief Return whether an `ext2` volume is currently mounted.
    /// @return True after successful `mount()`.
    bool isMounted() const noexcept
    {
        return m_mounted && (m_dev != nullptr);
    }

    /// @brief Configure the mount-relative `chroot` root directory confining symlink expansion.
    /// @param rootDir Mount-relative jail root path; empty or invalid input resets to `"/"`.
    void setChrootDir(victorios::types::StringView rootDir) noexcept
    {
        char norm[kMaxVfsPathLen] { };
        size_t normLen = 0U;
        if (rootDir.empty() || !VfsCore::normalizePath(rootDir, norm, sizeof(norm), normLen)) {
            m_chrootDir[0] = '/';
            m_chrootDir[1] = '\0';
            m_chrootLen    = 1U;
            return;
        }
        for (size_t i = 0U; i <= normLen; ++i)
            m_chrootDir[i] = norm[i];
        m_chrootLen = normLen;
    }

    /// @brief Check whether a normalised mount-relative path stays inside `m_chrootDir`.
    /// @param normPath Normalised mount-relative path.
    /// @return True when unchrooted or `normPath` lies inside `m_chrootDir`.
    bool isPathWithinChroot(victorios::types::StringView normPath) const noexcept
    {
        return victorios::sys::isPathWithinRoot(normPath, victorios::types::StringView(m_chrootDir, m_chrootLen));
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

    /// @brief Query volume block and inode statistics.
    /// @param out Destination structure receiving volume metrics.
    /// @return Zero on success, or negative errno when unmounted.
    int64_t statFs(Ext2StatFs& out) const noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrNoDev;
        out.blockSize   = m_sb.blockSize;
        out.totalBlocks = m_sb.blocksCount;
        out.freeBlocks  = m_sb.freeBlocksCount;
        out.totalInodes = m_sb.inodesCount;
        out.freeInodes  = m_sb.freeInodesCount;
        return 0LL;
    }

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

    /// @brief Populate `outStat` from an explicit `ext2` inode number.
    /// @param inodeNum One-based inode index.
    /// @param outStat Destination `VfsStat` record.
    /// @return Zero on success, or negative errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t statInode(uint32_t inodeNum, VfsStat& outStat) noexcept
    {
        if (!isMounted())
            return victorios::abi::kErrIo;
        Ext2Inode inode { };
        if (!readInodeRaw(inodeNum, inode))
            return victorios::abi::kErrBadCap;
        fillVfsStat(inodeNum, inode, outStat);
        return 0LL;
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

        SplitPath sp { };
        const int64_t prc = splitParent(path, sp, &creds);
        if (prc < 0LL)
            return prc;
        if ((sp.baseLen == 0U) || isDotName(sp.base, sp.baseLen))
            return victorios::abi::kErrInvalidArg;

        Ext2Inode parentInode { };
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
        Ext2Inode inode { };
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
        Ext2Inode inode { };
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
        Ext2Inode inode { };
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
        SplitPath sp { };
        const int64_t prc = splitParent(path, sp, &creds);
        if (prc < 0LL)
            return prc;
        if ((sp.baseLen == 0U) || isDotName(sp.base, sp.baseLen))
            return victorios::abi::kErrExist;

        Ext2Inode parent { };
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
        SplitPath sp { };
        const int64_t prc = splitParent(path, sp, &creds);
        if (prc < 0LL)
            return prc;
        if ((sp.baseLen == 0U) || isDotName(sp.base, sp.baseLen))
            return victorios::abi::kErrIsDir;

        Ext2Inode parent { };
        if (!readInodeRaw(sp.parentIno, parent))
            return victorios::abi::kErrIo;
        if (!checkDirModifyPerm(parent, creds))
            return victorios::abi::kErrPermission;

        uint32_t targetIno = 0U;
        if (!findDirEntry(sp.parentIno, sp.base, sp.baseLen, targetIno))
            return victorios::abi::kErrNoEnt;

        Ext2Inode target { };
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

        SplitPath sp { };
        Ext2Inode parentCheck { };
        const int64_t prc = resolveWritableParent(path, sp, parentCheck, creds);
        if (prc < 0LL)
            return prc;

        uint32_t targetIno = 0U;
        if (!findDirEntry(sp.parentIno, sp.base, sp.baseLen, targetIno))
            return victorios::abi::kErrNoEnt;

        Ext2Inode target { };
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

        SplitPath oldSp { };
        SplitPath newSp { };
        const int64_t splitErr = splitRenameEndpoints(oldPath, newPath, oldSp, newSp, creds);
        if (splitErr < 0LL)
            return splitErr;

        uint32_t oldIno = 0U;
        Ext2Inode oldNode { };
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

        Ext2Inode target { };
        if (!readInodeRaw(oldIno, target))
            return victorios::abi::kErrIo;
        if ((static_cast<unsigned int>(target.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) == kExt2ModeDir)
            return victorios::abi::kErrPerm;

        SplitPath sp { };
        Ext2Inode parentNode { };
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

        SplitPath sp { };
        Ext2Inode parentNode { };
        const int64_t prc = resolveWritableParent(linkPath, sp, parentNode, creds);
        if (prc < 0LL)
            return prc;

        uint32_t existing = 0U;
        if (findDirEntry(sp.parentIno, sp.base, sp.baseLen, existing))
            return victorios::abi::kErrExist;

        uint32_t symIno = 0U;
        if (!allocateInode(false, symIno))
            return victorios::abi::kErrNoSpc;

        Ext2Inode sym { };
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

        Ext2Inode inode { };
        if (!readInodeRaw(ino, inode))
            return victorios::abi::kErrIo;
        if ((static_cast<unsigned int>(inode.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeLnk)
            return victorios::abi::kErrInvalidArg;

        char target[kMaxVfsPathLen] { };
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
        Ext2Inode inode { };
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
        Ext2Inode inode { };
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
        Ext2Inode inode { };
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

        Ext2Inode dir { };
        if (!readInodeRaw(dirInode, dir))
            return victorios::abi::kErrBadCap;
        if ((static_cast<unsigned int>(dir.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir)
            return victorios::abi::kErrNotDir;

        const uint32_t numBlocks = blockCountForSize(dir.size);
        uint8_t blkBuf[kExt2MaxBlockSize] { };
        size_t seen = 0U;
        for (uint32_t lb = 0U; lb < numBlocks; ++lb) {
            uint32_t physBlk = 0U;
            if (!getInodeBlock(dir, lb, physBlk) || (physBlk == 0U))
                continue;
            if (!readBlock(physBlk, blkBuf))
                return victorios::abi::kErrIo;
            uint32_t childIno = 0U;
            victorios::types::StringView childName { };
            if (scanDirBlockForIndex(blkBuf, entryIndex, seen, childIno, childName)) {
                (void)statInode(childIno, outStat);
                return static_cast<int64_t>(copyNameTruncated(childName, outName, nameCap));
            }
        }
        return 0LL;
    }

private:
    /// @brief Decode an unsigned little-endian 16-bit integer from raw bytes.
    /// @param buf Source byte buffer.
    /// @param off Byte offset inside `buf`.
    /// @return Decoded 16-bit integer.
    static uint16_t readLe16(const uint8_t* buf, size_t off) noexcept
    {
        return static_cast<unsigned short>(static_cast<unsigned int>(static_cast<uint16_t>(buf[off]))
            | static_cast<uint16_t>(static_cast<unsigned int>(static_cast<uint16_t>(buf[off + 1U])) << 8U));
    }

    /// @brief Decode an unsigned little-endian 32-bit integer from raw bytes.
    /// @param buf Source byte buffer.
    /// @param off Byte offset inside `buf`.
    /// @return Decoded 32-bit integer.
    static uint32_t readLe32(const uint8_t* buf, size_t off) noexcept
    {
        return static_cast<uint32_t>(buf[off]) | (static_cast<uint32_t>(buf[off + 1U]) << 8U)
            | (static_cast<uint32_t>(buf[off + 2U]) << 16U) | (static_cast<uint32_t>(buf[off + 3U]) << 24U);
    }

    /// @brief Encode an unsigned little-endian 16-bit integer into raw bytes.
    /// @param buf Destination byte buffer.
    /// @param off Byte offset inside `buf`.
    /// @param val Value to encode.
    static void writeLe16(uint8_t* buf, size_t off, uint16_t val) noexcept
    {
        buf[off]      = static_cast<uint8_t>(val & 0xFFU);
        buf[off + 1U] = static_cast<uint8_t>((static_cast<unsigned int>(val) >> 8U) & 0xFFU);
    }

    /// @brief Encode an unsigned little-endian 32-bit integer into raw bytes.
    /// @param buf Destination byte buffer.
    /// @param off Byte offset inside `buf`.
    /// @param val Value to encode.
    static void writeLe32(uint8_t* buf, size_t off, uint32_t val) noexcept
    {
        buf[off]      = static_cast<uint8_t>(val & 0xFFU);
        buf[off + 1U] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
        buf[off + 2U] = static_cast<uint8_t>((val >> 16U) & 0xFFU);
        buf[off + 3U] = static_cast<uint8_t>((val >> 24U) & 0xFFU);
    }

    /// @brief Return whether `name[0..len)` equals `.` or `..`.
    /// @param name Entry name bytes.
    /// @param len Byte length of `name`.
    /// @return True when equal to `.` or `..`.
    static bool isDotName(const char* name, size_t len) noexcept
    {
        return ((len == 1U) && (name[0] == '.')) || ((len == 2U) && (name[0] == '.') && (name[1] == '.'));
    }

    /// @brief Map an `ext2` inode `i_mode` value to directory entry `file_type`.
    /// @param mode `ext2` inode mode word.
    /// @return `EXT2_FT_*` byte value.
    static uint8_t modeToFileType(uint16_t mode) noexcept
    {
        const uint16_t t = static_cast<unsigned short>(
            static_cast<unsigned int>(mode) & static_cast<unsigned int>(kExt2ModeTypeMask));
        if (t == kExt2ModeDir)
            return kExt2FtDir;
        if (t == kExt2ModeLnk)
            return kExt2FtSymlink;
        return kExt2FtRegFile;
    }

    /// @brief Decode one directory entry header from raw bytes.
    /// @param raw Pointer to entry start inside a directory block.
    /// @param out Decoded `Ext2DirEntry`.
    static void decodeDirEntry(const uint8_t* raw, Ext2DirEntry& out) noexcept
    {
        out.inode    = readLe32(raw, 0U);
        out.recLen   = readLe16(raw, 4U);
        out.nameLen  = raw[6];
        out.fileType = raw[7];
    }

    /// @brief Return aligned byte length required to store a directory entry with `nameLen`.
    /// @param nameLen Entry name length in bytes.
    /// @return Four-byte aligned byte count.
    static uint16_t dirEntryAlignedSize(size_t nameLen) noexcept
    {
        return static_cast<uint16_t>((8U + nameLen + 3U) & ~size_t(3U));
    }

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
        uint8_t sbRaw[1024] { };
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

        Ext2GroupDesc gd0 { };
        return readGroupDesc(0U, gd0);
    }

    /// @brief Flush mutated superblock counters (`freeBlocksCount`, `freeInodesCount`, `state`) to sectors `2..3`.
    /// @return True when sectors `2..3` wrote cleanly.
    bool writeSuperblock() const noexcept
    {
        if (m_dev == nullptr)
            return false;
        uint8_t sbRaw[1024] { };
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
        uint8_t buf[kExt2MaxBlockSize] { };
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
        uint8_t buf[kExt2MaxBlockSize] { };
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
        Ext2GroupDesc gd { };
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
        uint8_t buf[kExt2MaxBlockSize] { };
        if (!readBlock(blk, buf))
            return false;
        out.mode       = readLe16(buf, off + 0x00U);
        out.uid        = readLe16(buf, off + 0x02U);
        out.size       = readLe32(buf, off + 0x04U);
        out.atime      = readLe32(buf, off + 0x08U);
        out.ctime      = readLe32(buf, off + 0x0CU);
        out.mtime      = readLe32(buf, off + 0x10U);
        out.dtime      = readLe32(buf, off + 0x14U);
        out.gid        = readLe16(buf, off + 0x18U);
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
        uint8_t buf[kExt2MaxBlockSize] { };
        if (!readBlock(blk, buf))
            return false;
        writeLe16(buf, off + 0x00U, in.mode);
        writeLe16(buf, off + 0x02U, in.uid);
        writeLe32(buf, off + 0x04U, in.size);
        writeLe32(buf, off + 0x08U, in.atime);
        writeLe32(buf, off + 0x0CU, in.ctime);
        writeLe32(buf, off + 0x10U, in.mtime);
        writeLe32(buf, off + 0x14U, in.dtime);
        writeLe16(buf, off + 0x18U, in.gid);
        writeLe16(buf, off + 0x1AU, in.linksCount);
        writeLe32(buf, off + 0x1CU, in.blocks);
        for (size_t i = 0U; i < 15U; ++i)
            writeLe32(buf, off + 0x28U + i * 4U, in.blockPtr[i]);
        return writeBlock(blk, buf);
    }

    /// @brief Translate an `Ext2Inode` into generic `VfsStat`.
    /// @param inodeNum One-based inode index.
    /// @param in Decoded `ext2` inode.
    /// @param outStat Destination `VfsStat`.
    static void fillVfsStat(uint32_t inodeNum, const Ext2Inode& in, VfsStat& outStat) noexcept
    {
        const uint16_t type = static_cast<unsigned short>(
            static_cast<unsigned int>(in.mode) & static_cast<unsigned int>(kExt2ModeTypeMask));
        if (type == kExt2ModeDir)
            outStat.kind = NodeKind::Directory;
        else if (type == kExt2ModeLnk)
            outStat.kind = NodeKind::Symlink;
        else
            outStat.kind = NodeKind::File;
        outStat.deviceKind = DeviceKind::None;
        outStat.mode       = static_cast<uint32_t>(in.mode & 0xFFFU);
        outStat.uid        = in.uid;
        outStat.gid        = in.gid;
        outStat.atimeSec   = static_cast<int64_t>(in.atime);
        outStat.mtimeSec   = static_cast<int64_t>(in.mtime);
        outStat.ctimeSec   = static_cast<int64_t>(in.ctime);
        outStat.sizeBytes  = in.size;
        outStat.inode      = inodeNum;
        outStat.dev        = kExt2Dev;
        outStat.nlink      = in.linksCount > 0U ? static_cast<uint32_t>(in.linksCount) : 1U;
    }

    /// @brief Allocate one free data block and zero its contents on disk.
    /// @param outBlockNum Output allocated block index.
    /// @return True when a free block was allocated and zeroed.
    bool allocateBlock(uint32_t& outBlockNum) noexcept
    {
        if (m_sb.freeBlocksCount == 0U)
            return false;
        uint8_t bmp[kExt2MaxBlockSize] { };
        uint8_t zeros[kExt2MaxBlockSize] { };

        for (uint32_t g = 0U; g < m_groupCount; ++g) {
            Ext2GroupDesc gd { };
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
                    (void)writeGroupDesc(g, gd);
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
        Ext2GroupDesc gd { };
        uint8_t bmp[kExt2MaxBlockSize] { };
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
            (void)writeGroupDesc(g, gd);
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
        uint8_t bmp[kExt2MaxBlockSize] { };

        for (uint32_t g = 0U; g < m_groupCount; ++g) {
            Ext2GroupDesc gd { };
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
                    (void)writeGroupDesc(g, gd);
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
        Ext2GroupDesc gd { };
        uint8_t bmp[kExt2MaxBlockSize] { };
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
            (void)writeGroupDesc(g, gd);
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
        uint8_t buf[kExt2MaxBlockSize] { };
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

        uint8_t indBuf[kExt2MaxBlockSize] { };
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
        Ext2Inode target { };
        if (!readInodeRaw(inodeNum, target))
            return;
        const uint16_t type = static_cast<unsigned short>(
            static_cast<unsigned int>(target.mode) & static_cast<unsigned int>(kExt2ModeTypeMask));
        if (type == kExt2ModeReg)
            (void)truncateInode(inodeNum, 0ULL);
        else if ((type == kExt2ModeLnk) && (target.blocks > 0U) && (target.blockPtr[0] != 0U))
            freeBlock(target.blockPtr[0]);
        (void)readInodeRaw(inodeNum, target);
        target.linksCount = 0U;
        target.size       = 0U;
        target.blocks     = 0U;
        target.dtime      = kExt2DeletedTime;
        for (size_t i = 0U; i < 15U; ++i)
            target.blockPtr[i] = 0U;
        (void)writeInodeRaw(inodeNum, target);
        freeInode(inodeNum, false);
    }

    /// @brief Decrement hard link count and free or defer reclamation at zero links.
    /// @param inodeNum One-based target inode number.
    /// @return Zero on success, or negative errno.
    int64_t decrementAndMaybeDestroyInode(uint32_t inodeNum) noexcept
    {
        Ext2Inode target { };
        // else: intentionally unhandled
        if (!readInodeRaw(inodeNum, target))
            return victorios::abi::kErrIo;
        if (target.linksCount > 1U) {
            --target.linksCount;
            return writeInodeRaw(inodeNum, target) ? 0LL : victorios::abi::kErrIo;
        }
        target.linksCount = 0U;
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

    /// @brief Parent directory inode and trailing segment extracted by `splitParent()`.
    struct SplitPath {
        /// @brief Resolved parent directory inode number.
        uint32_t parentIno { 0U };
        /// @brief Null-terminated trailing filename segment.
        char base[kMaxVfsPathLen] { };
        /// @brief Byte length of `base` excluding null terminator.
        size_t baseLen { 0U };
    };

    /// @brief Serialisation parameters for writing one `ext2` directory entry.
    struct DirEntryWrite {
        /// @brief Target inode number referenced by the entry.
        uint32_t childIno { 0U };
        /// @brief Allocated record length in bytes.
        uint16_t recLen { 0U };
        /// @brief Entry filename slice.
        victorios::types::StringView name { };
        /// @brief Encoded `EXT2_FT_*` file type byte.
        uint8_t ft { 0U };
    };

    /// @brief Byte span of one path segment inside a normalised path buffer.
    struct PathSegmentPos {
        /// @brief Inclusive start index of the segment.
        size_t start { 0U };
        /// @brief Exclusive end index of the segment.
        size_t end { 0U };
    };

    /// @brief Source inode metadata passed to `prepareRenameTarget()`.
    struct RenameSource {
        /// @brief Source inode number.
        uint32_t ino { 0U };
        /// @brief Source `ext2` file-type mode bits (`kExt2ModeTypeMask`).
        uint16_t type { 0U };
    };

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
        Ext2Inode oldParentNode { };
        Ext2Inode newParentNode { };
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

    /// @brief Copy a filename slice into a bounded null-terminated buffer.
    /// @param src Source filename slice.
    /// @param dst Destination character buffer.
    /// @param dstCap Byte capacity of `dst`.
    /// @return Copied byte count excluding null terminator.
    static size_t copyNameTruncated(victorios::types::StringView src, char* dst, size_t dstCap) noexcept
    {
        const size_t copyLen = src.size() < (dstCap - 1U) ? src.size() : (dstCap - 1U);
        for (size_t i = 0U; i < copyLen; ++i)
            dst[i] = src[i];
        dst[copyLen] = '\0';
        return copyLen;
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
        Ext2Inode inode { };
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
        Ext2Inode child { };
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

        Ext2Inode created { };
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
        uint8_t blkBuf[kExt2MaxBlockSize] { };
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
        return (endOffset + m_sb.blockSize - 1ULL) / m_sb.blockSize <= maxLogicalBlocks;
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
        uint8_t blkBuf[kExt2MaxBlockSize] { };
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
        uint8_t indBuf[kExt2MaxBlockSize] { };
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

    /// @brief Write `.` and `..` entries into a newly allocated directory block.
    /// @param dirDataBlk Physical block number for the directory.
    /// @param newDirIno Inode number of the new directory.
    /// @param parentIno Parent directory inode number.
    /// @return True when written cleanly to disk.
    bool initEmptyDirBlock(uint32_t dirDataBlk, uint32_t newDirIno, uint32_t parentIno) const noexcept
    {
        uint8_t dirBuf[kExt2MaxBlockSize] { };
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

        Ext2Inode dirInode { };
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

        Ext2Inode parent { };
        if (readInodeRaw(parentIno, parent)) {
            ++parent.linksCount;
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
        (void)writeInodeRaw(targetIno, target);
        freeInode(targetIno, true);

        Ext2Inode parent { };
        if (readInodeRaw(parentIno, parent) && (parent.linksCount > 0U)) {
            --parent.linksCount;
            (void)writeInodeRaw(parentIno, parent);
        }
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
        Ext2Inode dstParent { };
        Ext2Inode dstNode { };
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
        (void)updateDotDotParent(oldIno, newParent);
        Ext2Inode op { };
        if (readInodeRaw(oldParent, op) && (op.linksCount > 0U)) {
            --op.linksCount;
            (void)writeInodeRaw(oldParent, op);
        }
        Ext2Inode np { };
        if (readInodeRaw(newParent, np)) {
            ++np.linksCount;
            (void)writeInodeRaw(newParent, np);
        }
    }

    /// @brief Store symbolic link target bytes inline or in an allocated data block.
    /// @param sym Target symlink inode updated in place.
    /// @param target Raw symlink target string.
    /// @return Zero on success, or negative errno.
    int64_t writeSymlinkData(Ext2Inode& sym, victorios::types::StringView target) noexcept
    {
        if (target.size() <= kExt2FastSymlinkMax) {
            uint8_t raw[kExt2FastSymlinkMax] { };
            for (size_t i = 0U; i < target.size(); ++i)
                raw[i] = static_cast<uint8_t>(target[i]);
            for (size_t i = 0U; i < 15U; ++i)
                sym.blockPtr[i] = readLe32(raw, i * 4U);
            return 0LL;
        }
        uint32_t blk = 0U;
        if (!allocateBlock(blk))
            return victorios::abi::kErrNoSpc;
        uint8_t blkBuf[kExt2MaxBlockSize] { };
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
            Ext2DirEntry de { };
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
            Ext2DirEntry de { };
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
        Ext2Inode dir { };
        if (!readInodeRaw(dirIno, dir)
            || ((static_cast<unsigned int>(dir.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir))
            return false;

        const uint32_t numBlocks = blockCountForSize(dir.size);
        const victorios::types::StringView nameView(name, nameLen);
        uint8_t blkBuf[kExt2MaxBlockSize] { };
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
            Ext2DirEntry de { };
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
        uint8_t blkBuf[kExt2MaxBlockSize] { };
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
        Ext2Inode dir { };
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
        uint8_t blkBuf[kExt2MaxBlockSize] { };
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
            Ext2DirEntry de { };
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
        Ext2Inode dir { };
        if (!readInodeRaw(dirIno, dir)
            || ((static_cast<unsigned int>(dir.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir))
            return false;

        const uint32_t numBlocks = blockCountForSize(dir.size);
        const victorios::types::StringView nameView(name, nameLen);
        uint8_t blkBuf[kExt2MaxBlockSize] { };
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
            Ext2DirEntry de { };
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
        Ext2Inode dir { };
        if (!readInodeRaw(dirIno, dir)
            || ((static_cast<unsigned int>(dir.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir))
            return false;

        const uint32_t numBlocks = blockCountForSize(dir.size);
        uint8_t blkBuf[kExt2MaxBlockSize] { };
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
        Ext2Inode dir { };
        if (!readInodeRaw(dirIno, dir)
            || ((static_cast<unsigned int>(dir.mode) & static_cast<unsigned int>(kExt2ModeTypeMask)) != kExt2ModeDir))
            return false;
        const uint32_t physBlk = dir.blockPtr[0];
        if (physBlk == 0U)
            return false;
        uint8_t blkBuf[kExt2MaxBlockSize] { };
        if (!readBlock(physBlk, blkBuf))
            return false;
        size_t off = 0U;
        while (off + 8U <= m_sb.blockSize) {
            Ext2DirEntry de { };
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
            uint8_t raw[kExt2FastSymlinkMax] { };
            for (size_t i = 0U; i < 15U; ++i)
                writeLe32(raw, i * 4U, sym.blockPtr[i]);
            for (size_t i = 0U; i < tlen; ++i)
                outBuf[i] = static_cast<char>(raw[i]);
            outBuf[tlen] = '\0';
            return tlen;
        }
        uint8_t blkBuf[kExt2MaxBlockSize] { };
        if ((sym.blockPtr[0] != 0U) && readBlock(sym.blockPtr[0], blkBuf)) {
            for (size_t i = 0U; i < tlen; ++i)
                outBuf[i] = static_cast<char>(blkBuf[i]);
            outBuf[tlen] = '\0';
            return tlen;
        }
        outBuf[0] = '\0';
        return 0U;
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
        char relNorm[kMaxVfsPathLen] { };
        size_t relNormLen = 0U;
        if (symTarget[0] == '/') {
            if (!VfsCore::normalizePath(symTarget, relNorm, sizeof(relNorm), relNormLen))
                return victorios::abi::kErrInvalidArg;
        } else {
            const char* relPtr  = (parentDir.size() == m_chrootLen) ? "/" : (parentDir.data() + m_chrootLen);
            const size_t relLen = (parentDir.size() == m_chrootLen) ? 1U : (parentDir.size() - m_chrootLen);
            if (!VfsCore::resolvePath(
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
        char target[kMaxVfsPathLen] { };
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
        Ext2Inode cur { };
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

    /// @brief Recursive symlink resolution options passed to `expandAndResolveSymlink()`.
    struct ResolveOpts {
        /// @brief True to dereference a trailing symbolic link.
        bool followLast { true };
        /// @brief Current symlink recursion depth.
        size_t depth { 0U };
        /// @brief Optional caller credentials enforced for directory search checks.
        const victorios::sys::ProcessCredentials* creds { nullptr };
    };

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
        char combined[kMaxVfsPathLen * 2U] { };
        size_t clen          = 0U;
        const int64_t symErr = buildSymlinkCombinedPath(normView, seg, next, combined, clen);
        if (symErr < 0LL)
            return symErr;
        return resolvePath(
            victorios::types::StringView(combined, clen), opts.followLast, outInode, opts.depth + 1U, opts.creds);
    }

    /// @brief Find the exclusive end index of the path segment starting at `pos`.
    /// @param normView Normalised canonical path.
    /// @param pos Inclusive segment start index.
    /// @return Exclusive end index at the next `/` or end of `normView`.
    static size_t nextSegmentEnd(victorios::types::StringView normView, size_t pos) noexcept
    {
        size_t segEnd = pos;
        while ((segEnd < normView.size()) && (normView[segEnd] != '/'))
            ++segEnd;
        return segEnd;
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

        char norm[kMaxVfsPathLen] { };
        size_t normLen = 0U;
        if (!VfsCore::normalizePath(rawPath, norm, sizeof(norm), normLen))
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
            Ext2Inode next { };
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
        char norm[kMaxVfsPathLen] { };
        size_t normLen = 0U;
        if (!VfsCore::normalizePath(rawPath, norm, sizeof(norm), normLen))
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

    /// @brief Maximum simultaneously tracked open `ext2` inodes for deferred unlink.
    static constexpr size_t kMaxOpenInodes = 64U;

    /// @brief Reference-count record for an open `ext2` inode.
    struct OpenInodeRef {
        /// @brief One-based inode index, or zero when slot is unused.
        uint32_t inode { 0U };
        /// @brief Count of open handles referencing `inode`.
        uint32_t refs { 0U };
        /// @brief True once link count reached zero while still open.
        bool unlinked { false };
    };

    /// @brief Non-owning pointer to the attached `BlockDevice`.
    Dev* m_dev { nullptr };
    /// @brief Cached decoded `ext2` superblock fields.
    Ext2Superblock m_sb { };
    /// @brief Total block group count inside the mounted volume.
    uint32_t m_groupCount { 0U };
    /// @brief Number of 512-byte sectors per `ext2` filesystem block.
    uint32_t m_sectorsPerBlock { 2U };
    /// @brief True after successful `mount()`.
    bool m_mounted { false };
    /// @brief Open inode reference table deferring unlink reclamation until last close.
    OpenInodeRef m_openInodes[kMaxOpenInodes] { };
    /// @brief Active mount-relative `chroot` directory prefix confining symlink resolution.
    char m_chrootDir[kMaxVfsPathLen] { '/', '\0' };
    /// @brief Byte length of `m_chrootDir` excluding null terminator.
    size_t m_chrootLen { 1U };
};

} // namespace victorios::fs
