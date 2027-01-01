#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/VfsPath.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief On-disk `ext2` layout records, codec helpers, and shared filesystem state.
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
/// @satisfies VICTORIOS-SRV-VFS-001-08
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
/// @satisfies VICTORIOS-SRV-VFS-001-08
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
/// @satisfies VICTORIOS-SRV-VFS-001-08
struct Ext2Inode {
    /// @brief File type and permission bits.
    uint16_t mode { 0U };
    /// @brief Owner user identifier (`i_uid` low 16 bits plus `l_i_uid_high`).
    uint32_t uid { 0U };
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
    /// @brief Owner group identifier (`i_gid` low 16 bits plus `l_i_gid_high`).
    uint32_t gid { 0U };
    /// @brief Hard link reference count.
    uint16_t linksCount { 0U };
    /// @brief Count of allocated 512-byte sectors including indirect pointer blocks.
    uint32_t blocks { 0U };
    /// @brief Twelve direct block pointers plus indirect slots.
    uint32_t blockPtr[15] {};
};

/// @brief Decoded `ext2` directory entry header (`8` bytes on disk before name bytes).
/// @satisfies VICTORIOS-SRV-VFS-001-08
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
/// @satisfies VICTORIOS-SRV-VFS-001-08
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

/// @brief Shared mutable state and codec helpers base class for `Ext2Fs`.
/// @tparam Dev Underlying sector block device satisfying `BlockDevice`.
/// @satisfies VICTORIOS-SRV-VFS-001-08
template <BlockDevice Dev> class Ext2StateBase {
public:
    /// @brief Construct an unmounted `Ext2StateBase` instance.
    constexpr Ext2StateBase() noexcept = default;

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
        char norm[kMaxVfsPathLen] {};
        size_t normLen = 0U;
        if (rootDir.empty() || !VfsPathBase::normalizePath(rootDir, norm, sizeof(norm), normLen)) {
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

protected:
    /// @brief Parent directory inode and trailing segment extracted by `splitParent()`.
    /// @satisfies VICTORIOS-SRV-VFS-001-08
    struct SplitPath {
        /// @brief Resolved parent directory inode number.
        uint32_t parentIno { 0U };
        /// @brief Null-terminated trailing filename segment.
        char base[kMaxVfsPathLen] {};
        /// @brief Byte length of `base` excluding null terminator.
        size_t baseLen { 0U };
    };

    /// @brief Serialisation parameters for writing one `ext2` directory entry.
    /// @satisfies VICTORIOS-SRV-VFS-001-08
    struct DirEntryWrite {
        /// @brief Target inode number referenced by the entry.
        uint32_t childIno { 0U };
        /// @brief Allocated record length in bytes.
        uint16_t recLen { 0U };
        /// @brief Entry filename slice.
        victorios::types::StringView name {};
        /// @brief Encoded `EXT2_FT_*` file type byte.
        uint8_t ft { 0U };
    };

    /// @brief Byte span of one path segment inside a normalised path buffer.
    /// @satisfies VICTORIOS-SRV-VFS-001-08
    struct PathSegmentPos {
        /// @brief Inclusive start index of the segment.
        size_t start { 0U };
        /// @brief Exclusive end index of the segment.
        size_t end { 0U };
    };

    /// @brief Source inode metadata passed to `prepareRenameTarget()`.
    /// @satisfies VICTORIOS-SRV-VFS-001-08
    struct RenameSource {
        /// @brief Source inode number.
        uint32_t ino { 0U };
        /// @brief Source `ext2` file-type mode bits (`kExt2ModeTypeMask`).
        uint16_t type { 0U };
    };

    /// @brief Recursive symlink resolution options passed to `expandAndResolveSymlink()`.
    /// @satisfies VICTORIOS-SRV-VFS-001-22
    struct ResolveOpts {
        /// @brief True to dereference a trailing symbolic link.
        bool followLast { true };
        /// @brief Current symlink recursion depth.
        size_t depth { 0U };
        /// @brief Optional caller credentials enforced for directory search checks.
        const victorios::sys::ProcessCredentials* creds { nullptr };
    };

    /// @brief Maximum simultaneously tracked open `ext2` inodes for deferred unlink.
    static constexpr size_t kMaxOpenInodes = 64U;

    /// @brief Reference-count record for an open `ext2` inode.
    /// @satisfies VICTORIOS-SRV-VFS-001-22
    struct OpenInodeRef {
        /// @brief One-based inode index, or zero when slot is unused.
        uint32_t inode { 0U };
        /// @brief Count of open handles referencing `inode`.
        uint32_t refs { 0U };
        /// @brief True once link count reached zero while still open.
        bool unlinked { false };
    };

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

    /// @brief Non-owning pointer to the attached `BlockDevice`.
    Dev* m_dev { nullptr };
    /// @brief Cached decoded `ext2` superblock fields.
    Ext2Superblock m_sb {};
    /// @brief Total block group count inside the mounted volume.
    uint32_t m_groupCount { 0U };
    /// @brief Number of 512-byte sectors per `ext2` filesystem block.
    uint32_t m_sectorsPerBlock { 2U };
    /// @brief True after successful `mount()`.
    bool m_mounted { false };
    /// @brief Open inode reference table deferring unlink reclamation until last close.
    OpenInodeRef m_openInodes[kMaxOpenInodes] {};
    /// @brief Active mount-relative `chroot` directory prefix confining symlink resolution.
    char m_chrootDir[kMaxVfsPathLen] { '/', '\0' };
    /// @brief Byte length of `m_chrootDir` excluding null terminator.
    size_t m_chrootLen { 1U };
};

} // namespace victorios::fs
