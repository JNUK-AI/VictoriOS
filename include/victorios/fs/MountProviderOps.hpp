#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::fs {

/// @brief Maximum concurrent external Ring-3 `VFS` mount providers.
/// @satisfies VICTORIOS-CORE-004-01
inline constexpr size_t kMaxExternalMounts = 8U;

/// @brief Byte capacity of each `MAP_SHARED` mount-provider transfer window (`64 kB`).
/// @satisfies VICTORIOS-CORE-004-01
inline constexpr size_t kMountTransferBytes = 65536U;

/// @brief Page count of each `64 kB` mount-provider transfer window (`16` pages).
/// @satisfies VICTORIOS-CORE-004-01
inline constexpr size_t kMountTransferPages = 16U;

/// @brief Maximum byte length of a mount prefix or relative path including null terminator.
/// @satisfies VICTORIOS-CORE-004-01
inline constexpr size_t kMaxMountPathLen = 256U;

/// @brief Base handle index separating open external mount handles from in-memory and `ext2` nodes.
/// @satisfies VICTORIOS-CORE-004-01
inline constexpr int32_t kExtMountHandleBase = 0x20000;

/// @brief Maximum concurrent open file or directory handles across external mount providers.
/// @satisfies VICTORIOS-CORE-004-01
inline constexpr size_t kMaxExtMountHandles = 64U;

/// @brief Deferred status returned by `posix.elf` while waiting on a Ring-3 mount provider.
/// @satisfies VICTORIOS-CORE-004-01
inline constexpr int64_t kPosixDeferredMountWait = -512LL;

/// @brief Deferred status returned by `vfs.elf` to hand an external request to `posix.elf`.
/// @satisfies VICTORIOS-CORE-004-01
inline constexpr int64_t kVfsDeferredMountWait = -513LL;

/// @brief Magic tag marking a completed provider reply envelope inside `SharedIpcBuffer::data`.
/// @satisfies VICTORIOS-CORE-004-01
inline constexpr uint64_t kMountCompletedMagic = 0x564D4E5452455031ULL;

/// @brief Provider operation tags exchanged across `/dev` external mount descriptors.
/// @satisfies VICTORIOS-CORE-004-10
enum class MountWireOp : uint32_t {
    /// @brief Unused sentinel operation code.
    None = 0U,
    /// @brief Query metadata for a mount-relative path.
    Stat = 1U,
    /// @brief Open or create a mount-relative file or directory.
    Open = 2U,
    /// @brief Close an open provider handle.
    Close = 3U,
    /// @brief Read bytes into the `64 kB` shared transfer window.
    Read = 4U,
    /// @brief Write bytes from the `64 kB` shared transfer window.
    Write = 5U,
    /// @brief Read one directory entry at index `offset`.
    ReadDir = 6U,
    /// @brief Create a directory under the mount prefix.
    Mkdir = 7U,
    /// @brief Remove a regular file or symbolic link.
    Unlink = 8U,
    /// @brief Remove an empty directory.
    Rmdir = 9U,
    /// @brief Resize an open regular file handle.
    Truncate = 10U,
    /// @brief Read the target string of a symbolic link.
    Readlink = 11U
};

/// @brief Fixed `320 B` request record delivered to Ring-3 mount-provider daemons.
/// @satisfies VICTORIOS-CORE-004-10
struct MountWireReq {
    /// @brief Monotonic request identifier echoed in `MountWireRep::reqId`.
    uint64_t reqId { 0ULL };
    /// @brief Operation selector matching `MountWireOp`.
    uint32_t op { 0U };
    /// @brief Open or operation flags.
    uint32_t flags { 0U };
    /// @brief Unix permission mode bits for creation requests.
    uint32_t mode { 0U };
    /// @brief Effective user identifier of the requesting client.
    uint32_t uid { 0U };
    /// @brief Effective group identifier of the requesting client.
    uint32_t gid { 0U };
    /// @brief Byte length of the null-terminated `relPath` string.
    uint32_t pathLen { 0U };
    /// @brief Provider-assigned open handle identifier.
    uint64_t handle { 0ULL };
    /// @brief Byte offset or directory entry index.
    uint64_t offset { 0ULL };
    /// @brief Requested transfer byte length or truncate target size.
    uint64_t length { 0ULL };
    /// @brief Null-terminated path relative to the mount prefix.
    char relPath[kMaxMountPathLen] {};
    /// @brief Reserved alignment padding kept zero.
    uint8_t reserved[8] {};
};

static_assert(sizeof(MountWireReq) == 320U, "MountWireReq must be exactly 320 bytes");

/// @brief Fixed `304 B` reply record written back by Ring-3 mount-provider daemons.
/// @satisfies VICTORIOS-CORE-004-10
struct MountWireRep {
    /// @brief Matching request identifier from `MountWireReq::reqId`.
    uint64_t reqId { 0ULL };
    /// @brief Non-negative result value or negative kernel errno.
    int64_t status { 0LL };
    /// @brief Provider-assigned open handle identifier returned by `Open`.
    uint64_t handle { 0ULL };
    /// @brief File size in bytes for metadata replies.
    uint64_t sizeBytes { 0ULL };
    /// @brief Inode identifier for metadata and directory replies.
    uint64_t inode { 0ULL };
    /// @brief Entry kind (`1` file, `2` directory, `4` symlink).
    uint32_t kind { 0U };
    /// @brief Unix permission mode bits (`07777`).
    uint32_t mode { 0U };
    /// @brief Null-terminated directory entry name or symbolic-link target.
    char name[kMaxMountPathLen] {};
};

static_assert(sizeof(MountWireRep) == 304U, "MountWireRep must be exactly 304 bytes");

/// @brief Envelope carrying a completed provider reply back into `vfs.elf`.
/// @satisfies VICTORIOS-CORE-004-10
struct MountCompletedEnvelope {
    /// @brief Sentinel equal to `kMountCompletedMagic` when populated.
    uint64_t magic { 0ULL };
    /// @brief Completed reply record from the Ring-3 provider daemon.
    MountWireRep rep {};
};

static_assert(sizeof(MountCompletedEnvelope) == 312U, "MountCompletedEnvelope must be 312 bytes");

/// @brief Check whether `fullPath` matches `mountPrefix` on a clean path-component boundary.
/// @param fullPath Normalised absolute path starting with `'/'`.
/// @param mountPrefix Normalised mount prefix without trailing `'/'`.
/// @param outRelPath Receives `"/"` or the stripped suffix starting with `'/'`.
/// @return True when `fullPath` lies inside `mountPrefix`.
/// @satisfies VICTORIOS-CORE-004-10
constexpr bool matchPrefix(victorios::types::StringView fullPath, victorios::types::StringView mountPrefix,
    victorios::types::StringView& outRelPath) noexcept
{
    if (mountPrefix.empty() || (mountPrefix[0] != '/') || (fullPath.size() < mountPrefix.size()))
        return false;
    for (size_t i = 0U; i < mountPrefix.size(); ++i) {
        if (fullPath[i] != mountPrefix[i])
            return false;
    }
    if (fullPath.size() == mountPrefix.size()) {
        outRelPath = victorios::types::StringView("/", 1U);
        return true;
    }
    if (fullPath[mountPrefix.size()] != '/')
        return false;
    outRelPath
        = victorios::types::StringView(fullPath.data() + mountPrefix.size(), fullPath.size() - mountPrefix.size());
    return true;
}

/// @brief Reject protected system mount roots (`/`, `/dev`, and `/proc`).
/// @param path Normalised absolute path candidate.
/// @return True when mounting or unmounting `path` is forbidden.
/// @satisfies VICTORIOS-CORE-004-10
constexpr bool isProtectedMountPath(victorios::types::StringView path) noexcept
{
    if (path.empty() || ((path.size() == 1U) && (path[0] == '/')))
        return true;
    victorios::types::StringView unused {};
    return matchPrefix(path, victorios::types::StringView("/dev", 4U), unused)
        || matchPrefix(path, victorios::types::StringView("/proc", 5U), unused);
}

/// @brief Return true when a path segment between slashes equals `"."` or `".."`.
/// @param seg Segment slice without `'/'`.
/// @return True for dot-traversal segments.
/// @satisfies VICTORIOS-CORE-004-10
constexpr bool isDotSegment(victorios::types::StringView seg) noexcept
{
    return ((seg.size() == 1U) && (seg[0] == '.')) || ((seg.size() == 2U) && (seg[0] == '.') && (seg[1] == '.'));
}

/// @brief Validate that `path` is a normalised mount prefix without trailing slash or dot segments.
/// @param path Candidate mount prefix string.
/// @return True when `path` is safe to register as an external mount root.
/// @satisfies VICTORIOS-CORE-004-10
constexpr bool isNormalizedMountPrefix(victorios::types::StringView path) noexcept
{
    if ((path.size() < 2U) || (path.size() >= kMaxMountPathLen) || (path[0] != '/'))
        return false;
    if (path[path.size() - 1U] == '/')
        return false;
    size_t segStart = 1U;
    for (size_t i = 1U; i <= path.size(); ++i) {
        if ((i == path.size()) || (path[i] == '/')) {
            const size_t segLen = i - segStart;
            if (segLen == 0U)
                return false;
            if (isDotSegment(victorios::types::StringView(path.data() + segStart, segLen)))
                return false;
            segStart = i + 1U;
        }
    }
    return true;
}

/// @brief Single registered external Ring-3 mount entry.
/// @satisfies VICTORIOS-CORE-004-10
struct ExternalMountEntry {
    /// @brief True while this mount entry actively intercepts paths.
    bool active { false };
    /// @brief Owning provider process identifier checked for self-recursion.
    int32_t ownerPid { 0 };
    /// @brief Mount option flags supplied at registration (`MNT_*`).
    uint32_t flags { 0U };
    /// @brief Byte length of `prefix` excluding null terminator.
    size_t prefixLen { 0U };
    /// @brief Null-terminated normalised mount prefix.
    char prefix[kMaxMountPathLen] {};
};

/// @brief Fixed-capacity registry of up to `8` external Ring-3 `VFS` mount providers.
/// @satisfies VICTORIOS-CORE-004-10
class ExternalMountTable {
public:
    /// @brief Construct an empty mount-provider table.
    constexpr ExternalMountTable() noexcept = default;

    /// @brief Clear every registered external mount slot.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates table storage
    constexpr void reset() noexcept
    {
        for (size_t i = 0U; i < kMaxExternalMounts; ++i)
            m_entries[i] = ExternalMountEntry {};
    }

    /// @brief Return the number of currently active external mounts.
    /// @return Active count in `[0, kMaxExternalMounts]`.
    constexpr size_t activeCount() const noexcept
    {
        size_t n = 0U;
        for (size_t i = 0U; i < kMaxExternalMounts; ++i) {
            if (m_entries[i].active)
                ++n;
        }
        return n;
    }

    /// @brief Return true when at least one external mount is registered.
    /// @return Non-empty flag.
    constexpr bool hasActiveMounts() const noexcept
    {
        return activeCount() > 0U;
    }

    /// @brief Register a normalised external mount prefix under `mountId`.
    /// @param mountId Caller-assigned mount slot identifier in `[0, kMaxExternalMounts)`.
    /// @param prefix Normalised mount root string.
    /// @param ownerPid Positive owning daemon process identifier.
    /// @param flags Mount option flags (`MNT_*`).
    /// @return Zero on success, or negative kernel errno.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates table storage
    constexpr int64_t registerMount(
        uint32_t mountId, victorios::types::StringView prefix, int32_t ownerPid, uint32_t flags) noexcept
    {
        if (ownerPid <= 0)
            return victorios::abi::kErrInvalidArg;
        if (isProtectedMountPath(prefix))
            return victorios::abi::kErrBusy;
        if (!isNormalizedMountPrefix(prefix))
            return victorios::abi::kErrInvalidArg;
        if (mountId >= kMaxExternalMounts)
            return victorios::abi::kErrNoMem;
        if (m_entries[mountId].active || (findExactPrefix(prefix) < kMaxExternalMounts))
            return victorios::abi::kErrBusy;

        ExternalMountEntry& slot = m_entries[mountId];
        slot.active              = true;
        slot.ownerPid            = ownerPid;
        slot.flags               = flags;
        slot.prefixLen           = prefix.size();
        for (size_t i = 0U; i < prefix.size(); ++i)
            slot.prefix[i] = prefix[i];
        slot.prefix[prefix.size()] = '\0';
        return 0LL;
    }

    /// @brief Unregister an active mount matching `prefix` exactly.
    /// @param prefix Normalised mount root string.
    /// @param outMountId Receives the cleared slot identifier on success.
    /// @return Zero on success, `kErrBusy` for protected paths, or `kErrNoEnt`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates table storage
    constexpr int64_t unregisterByPrefix(victorios::types::StringView prefix, uint32_t& outMountId) noexcept
    {
        if (isProtectedMountPath(prefix))
            return victorios::abi::kErrBusy;
        const size_t idx = findExactPrefix(prefix);
        if (idx >= kMaxExternalMounts)
            return victorios::abi::kErrNoEnt;
        m_entries[idx] = ExternalMountEntry {};
        outMountId     = static_cast<uint32_t>(idx);
        return 0LL;
    }

    /// @brief Unregister the external mount bound to `mountId`.
    /// @param mountId Mount slot identifier in `[0, kMaxExternalMounts)`.
    /// @return Zero on success, or `kErrNoEnt` when unused.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates table storage
    constexpr int64_t unregisterById(uint32_t mountId) noexcept
    {
        if ((mountId >= kMaxExternalMounts) || !m_entries[mountId].active)
            return victorios::abi::kErrNoEnt;
        m_entries[mountId] = ExternalMountEntry {};
        return 0LL;
    }

    /// @brief Match `fullPath` against the longest active external mount prefix.
    /// @param fullPath Normalised absolute path starting with `'/'`.
    /// @param callerPid Process identifier of the requester checked for recursion.
    /// @param outMountId Receives matched slot index when return value is `0`.
    /// @param outRelPath Receives stripped relative path starting with `'/'`.
    /// @return `0` on match, `1` when unmatched, or `kErrDeadlk` on self-recursion.
    constexpr int64_t resolvePath(victorios::types::StringView fullPath, int32_t callerPid, uint32_t& outMountId,
        victorios::types::StringView& outRelPath) const noexcept
    {
        size_t bestIdx = kMaxExternalMounts;
        size_t bestLen = 0U;
        victorios::types::StringView bestRel {};
        for (size_t i = 0U; i < kMaxExternalMounts; ++i) {
            if (!m_entries[i].active)
                continue;
            const victorios::types::StringView pfx(m_entries[i].prefix, m_entries[i].prefixLen);
            victorios::types::StringView rel {};
            if (matchPrefix(fullPath, pfx, rel) && (m_entries[i].prefixLen > bestLen)) {
                bestIdx = i;
                bestLen = m_entries[i].prefixLen;
                bestRel = rel;
            }
        }
        if (bestIdx >= kMaxExternalMounts)
            return 1LL;
        if ((callerPid > 0) && (callerPid == m_entries[bestIdx].ownerPid))
            return victorios::abi::kErrDeadlk;
        outMountId = static_cast<uint32_t>(bestIdx);
        outRelPath = bestRel;
        return 0LL;
    }

    /// @brief Reject handle operations issued by the owning provider daemon itself.
    /// @param mountId External mount slot identifier.
    /// @param callerPid Process identifier of the requester.
    /// @return Zero when permitted, `kErrNotConn` when unmounted, or `kErrDeadlk` on self-recursion.
    constexpr int64_t checkOwnerRecursion(uint32_t mountId, int32_t callerPid) const noexcept
    {
        if ((mountId >= kMaxExternalMounts) || !m_entries[mountId].active)
            return victorios::abi::kErrNotConn;
        if ((callerPid > 0) && (callerPid == m_entries[mountId].ownerPid))
            return victorios::abi::kErrDeadlk;
        return 0LL;
    }

    /// @brief Look up an active mount entry by slot identifier.
    /// @param mountId External mount slot identifier.
    /// @return Pointer to active entry, or `nullptr` when unused.
    constexpr const ExternalMountEntry* findById(uint32_t mountId) const noexcept
    {
        if ((mountId >= kMaxExternalMounts) || !m_entries[mountId].active)
            return nullptr;
        return &m_entries[mountId];
    }

private:
    /// @brief Locate an active entry whose prefix matches `prefix` byte-for-byte.
    /// @param prefix Candidate mount root string.
    /// @return Slot index in `[0, kMaxExternalMounts)`, or `kMaxExternalMounts` when absent.
    constexpr size_t findExactPrefix(victorios::types::StringView prefix) const noexcept
    {
        for (size_t i = 0U; i < kMaxExternalMounts; ++i) {
            if (!m_entries[i].active || (m_entries[i].prefixLen != prefix.size()))
                continue;
            bool match = true;
            for (size_t k = 0U; k < prefix.size(); ++k) {
                if (m_entries[i].prefix[k] != prefix[k]) {
                    match = false;
                    break;
                }
            }
            if (match)
                return i;
        }
        return kMaxExternalMounts;
    }

    /// @brief Fixed array holding up to `8` external mount registrations.
    ExternalMountEntry m_entries[kMaxExternalMounts] {};
};

} // namespace victorios::fs
