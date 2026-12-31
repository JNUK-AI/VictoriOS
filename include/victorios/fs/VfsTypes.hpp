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
/// @satisfies VICTORIOS-SRV-VFS-001-12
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
    Ptmx = 5U,
    /// @brief Linear framebuffer scanout handoff device (`/dev/fb0`).
    Framebuffer = 6U,
    /// @brief Raw keyboard and `PS/2` mouse event stream device (`/dev/input0`).
    Input = 7U,
    /// @brief `HDA` `PCM` audio stream character device (`/dev/audio0`).
    Audio = 8U,
    /// @brief `GPU` compute and scanout character device (`/dev/gpu*`, `/dev/ellesmere0`).
    Gpu = 9U
};

/// @brief Classification of entries managed inside VfsCore.
/// @satisfies VICTORIOS-SRV-VFS-001-12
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
/// @satisfies VICTORIOS-SRV-VFS-001-12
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
/// @satisfies VICTORIOS-SRV-VFS-001-12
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

/// @brief Internal storage entry representing one VFS file, directory, or device.
/// @satisfies VICTORIOS-SRV-VFS-001-12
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
    char path[kMaxVfsPathLen] {};
    /// @brief Target path used when kind equals NodeKind::Symlink.
    char targetPath[kMaxVfsPathLen] {};
    /// @brief Non-null pointer into external read-only TAR image data when present.
    const uint8_t* externalData { nullptr };
    /// @brief Optional dynamically mapped writable backing buffer for files > 4 kB.
    uint8_t* dynData { nullptr };
    /// @brief Byte capacity of dynData when non-null.
    size_t dynCapacity { 0U };
    /// @brief Inline regular file byte payload.
    uint8_t data[kMaxInlineFileBytes] {};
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

/// @brief Output descriptor populated by `resolvePathWithSymlinks()`.
/// @satisfies VICTORIOS-SRV-VFS-001-12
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

/// @brief Shared storage and node helpers base class for `VfsCore`.
/// @satisfies VICTORIOS-SRV-VFS-001-12
class VfsStateBase {
public:
    /// @brief Construct an uninitialised `VfsStateBase` instance.
    constexpr VfsStateBase() noexcept = default;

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

protected:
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

    /// @brief Fixed array of VFS directory, file, and character device entries.
    VfsNode m_nodes[kMaxVfsNodes] {};
    /// @brief Fixed pool of circular POSIX pipe buffers.
    PipeBuffer m_pipes[kMaxVfsPipes] {};
    /// @brief Active `chroot` directory prefix confining symlink resolution.
    char m_chrootDir[kMaxVfsPathLen] { '/', '\0' };
    /// @brief Byte length of `m_chrootDir` excluding null terminator.
    size_t m_chrootLen { 1U };
};

} // namespace victorios::fs
