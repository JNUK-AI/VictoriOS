#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::fs {

/// @brief Base handle index separating open Iron Duke nodes from in-memory, `ext2`, and external mounts.
/// @satisfies VICTORIOS-IRONDUKE-003-01
inline constexpr int32_t kIronDukeHandleBase = 0x30000;

/// @brief Maximum concurrent open file, directory, or control handles routed to `ironduke.elf`.
/// @satisfies VICTORIOS-IRONDUKE-003-01
inline constexpr size_t kMaxIronDukeHandles = 64U;

/// @brief Active Iron Duke mount delegation mode configured inside `vfs.elf`.
/// @satisfies VICTORIOS-IRONDUKE-003-01
enum class IronDukeMountMode : uint8_t {
    /// @brief Iron Duke bridge disabled or server module absent.
    Disabled = 0U,
    /// @brief Secondary mount serving `/mnt/ironduke` alongside `ext2` and ramdisk.
    Secondary = 1U,
    /// @brief Verified rootfs handoff serving `/` while keeping `/dev` and `/proc` virtual.
    Rootfs = 2U,
};

/// @brief Open file, directory, or control descriptor routed to `ironduke.elf`.
/// @satisfies VICTORIOS-IRONDUKE-003-01
struct IronDukeOpenHandle {
    /// @brief Active slot allocation flag.
    bool used { false };
    /// @brief True once `ironduke.elf` disconnected or faulted.
    bool disconnected { false };
    /// @brief True when this descriptor targets `/dev/ironduke`.
    bool isControlDevice { false };
    /// @brief Backing Iron Duke inode or synthetic control identifier.
    uint64_t inode { 0ULL };
    /// @brief Reference count across `dup` and `fork`.
    uint32_t refCount { 0U };
    /// @brief Entry kind (`1` file, `2` directory, `4` symlink).
    uint32_t kind { 1U };
    /// @brief Null-terminated canonical path cached for `GetPath`.
    char path[256] {};
};

/// @brief Fixed `32 B` credential header prefix matching `ironduke::ipc::IpcCredentialsTail`.
/// @satisfies VICTORIOS-IRONDUKE-003-01
struct IronDukeCredsHeader {
    /// @brief Maximum byte width of one `IronDukeOp` control payload (`7848 B`).
    static constexpr size_t kMaxCtlPayloadBytes = 7848U;
    /// @brief Effective caller user identifier.
    uint32_t uid { 0U };
    /// @brief Effective caller group identifier.
    uint32_t gid { 0U };
    /// @brief Caller process identifier.
    uint32_t pid { 0U };
    /// @brief Caller thread identifier.
    uint32_t tid { 0U };
    /// @brief Wire `IronDukeOp` opcode (`0x701..0x7FF`).
    uint64_t opcode { 0ULL };
    /// @brief Active byte length inside the `7848 B` payload region.
    uint32_t payloadLength { 0U };
    /// @brief Request flags (`0` reserved baseline).
    uint32_t flags { 0U };

    /// @brief Serialise this credential header into `32` little-endian wire bytes.
    /// @param out Destination `32 B` output array.
    constexpr void packLe(uint8_t (&out)[32]) const noexcept
    {
        writeLe32(out, 0U, uid);
        writeLe32(out, 4U, gid);
        writeLe32(out, 8U, pid);
        writeLe32(out, 12U, tid);
        writeLe64(out, 16U, opcode);
        writeLe32(out, 24U, payloadLength);
        writeLe32(out, 28U, flags);
    }

private:
    /// @brief Write a little-endian `32`-bit integer into `out` at byte `offset`.
    /// @param out Destination `32 B` output array.
    /// @param offset Starting byte offset.
    /// @param value Source `32`-bit value.
    static constexpr void writeLe32(uint8_t (&out)[32], size_t offset, uint32_t value) noexcept
    {
        for (size_t b = 0U; b < 4U; ++b) {
            out[offset + b] = static_cast<uint8_t>((value >> (b * 8U)) & 0xFFU);
        }
    }

    /// @brief Write a little-endian `64`-bit integer into `out` at byte `offset`.
    /// @param out Destination `32 B` output array.
    /// @param offset Starting byte offset.
    /// @param value Source `64`-bit value.
    static constexpr void writeLe64(uint8_t (&out)[32], size_t offset, uint64_t value) noexcept
    {
        for (size_t b = 0U; b < 8U; ++b) {
            out[offset + b] = static_cast<uint8_t>((value >> (b * 8U)) & 0xFFULL);
        }
    }
};

/// @brief Fixed-capacity handle registry mapping `VFS` node indices to Iron Duke descriptors.
/// @satisfies VICTORIOS-IRONDUKE-003-01
class IronDukeHandleTable {
public:
    /// @brief Construct an empty handle table.
    constexpr IronDukeHandleTable() noexcept = default;

    /// @brief Clear every allocated Iron Duke handle slot.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates handle table storage
    constexpr void reset() noexcept
    {
        for (size_t i = 0U; i < kMaxIronDukeHandles; ++i) {
            if (m_handles[i].used) {
                clearSlot(m_handles[i]);
            }
        }
    }

    /// @brief Allocate a new handle slot and return its `VFS` node index.
    /// @param inode Backing Iron Duke inode identifier.
    /// @param kind Node kind code (`1` file, `2` directory, `4` symlink).
    /// @param isControl True when representing `/dev/ironduke`.
    /// @param path Canonical POSIX path string cached for `GetPath`.
    /// @return Node index `>= kIronDukeHandleBase`, or `kErrMFile` when full.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates handle table storage
    constexpr int32_t allocate(
        uint64_t inode, uint32_t kind, bool isControl, victorios::types::StringView path) noexcept
    {
        for (size_t i = 0U; i < kMaxIronDukeHandles; ++i) {
            if (m_handles[i].used) {
                continue;
            }
            IronDukeOpenHandle& slot = m_handles[i];
            slot.used                = true;
            slot.disconnected        = false;
            slot.isControlDevice     = isControl;
            slot.inode               = inode;
            slot.refCount            = 1U;
            slot.kind                = (kind != 0U) ? kind : 1U;
            const size_t n           = (path.size() < 255U) ? path.size() : 255U;
            for (size_t k = 0U; k < n; ++k) {
                slot.path[k] = path[k];
            }
            slot.path[n] = '\0';
            return kIronDukeHandleBase + static_cast<int32_t>(i);
        }
        return static_cast<int32_t>(victorios::abi::kErrMFile);
    }

    /// @brief Look up an active Iron Duke handle from `nodeIdx`.
    /// @param nodeIdx `VFS` node index expected to be `>= kIronDukeHandleBase`.
    /// @return Active handle pointer, or `nullptr` when invalid or unused.
    constexpr IronDukeOpenHandle* lookup(int32_t nodeIdx) noexcept
    {
        if (nodeIdx < kIronDukeHandleBase) {
            return nullptr;
        }
        const size_t idx = static_cast<size_t>(nodeIdx - kIronDukeHandleBase);
        if ((idx >= kMaxIronDukeHandles) || !m_handles[idx].used) {
            return nullptr;
        }
        return &m_handles[idx];
    }

    /// @brief Increment the reference count on an active handle slot.
    /// @param nodeIdx `VFS` node index to retain.
    /// @return Zero on success, or `kErrBadF` when invalid.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates handle table storage
    constexpr int64_t addRef(int32_t nodeIdx) noexcept
    {
        IronDukeOpenHandle* const slot = lookup(nodeIdx);
        if (slot == nullptr) {
            return victorios::abi::kErrBadCap;
        }
        if (slot->refCount == UINT32_MAX) {
            return victorios::abi::kErrInvalidArg;
        }
        ++slot->refCount;
        return 0LL;
    }

    /// @brief Decrement reference count and free the slot once zero.
    /// @param nodeIdx `VFS` node index to release.
    /// @param outFreed Receives true when the final reference closed.
    /// @return Zero on success, or `kErrBadF` when invalid.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates handle table storage
    constexpr int64_t release(int32_t nodeIdx, bool& outFreed) noexcept
    {
        outFreed                       = false;
        IronDukeOpenHandle* const slot = lookup(nodeIdx);
        if (slot == nullptr) {
            return victorios::abi::kErrBadCap;
        }
        if (slot->refCount > 1U) {
            --slot->refCount;
            return 0LL;
        }
        clearSlot(*slot);
        outFreed = true;
        return 0LL;
    }

    /// @brief Mark every active handle disconnected after a server fault or exit.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates handle table storage
    constexpr void markAllDisconnected() noexcept
    {
        for (size_t i = 0U; i < kMaxIronDukeHandles; ++i) {
            if (m_handles[i].used) {
                m_handles[i].disconnected = true;
            }
        }
    }

    /// @brief Return the number of currently active Iron Duke handle slots.
    /// @return Active count in `[0, kMaxIronDukeHandles]`.
    constexpr size_t activeCount() const noexcept
    {
        size_t count = 0U;
        for (size_t i = 0U; i < kMaxIronDukeHandles; ++i) {
            if (m_handles[i].used) {
                ++count;
            }
        }
        return count;
    }

private:
    /// @brief Zero every field of a handle slot without implicit struct assignment.
    /// @param slot Handle slot to clear before reuse or release.
    static constexpr void clearSlot(IronDukeOpenHandle& slot) noexcept
    {
        slot.used            = false;
        slot.disconnected    = false;
        slot.isControlDevice = false;
        slot.inode           = 0ULL;
        slot.refCount        = 0U;
        slot.kind            = 1U;
        for (size_t k = 0U; k < 256U; ++k) {
            slot.path[k] = '\0';
        }
    }

    /// @brief Fixed handle slot storage.
    IronDukeOpenHandle m_handles[kMaxIronDukeHandles] {};
};

/// @brief Return true when `fullPath` matches `prefix` on a path-component boundary.
/// @param fullPath Normalised absolute path starting with `/`.
/// @param prefix Null-terminated prefix literal without trailing slash.
/// @param len Byte length of `prefix`.
/// @return True when `fullPath` equals `prefix` or begins with `prefix` followed by `/`.
/// @satisfies VICTORIOS-IRONDUKE-003-01
constexpr bool isIronDukePathPrefix(victorios::types::StringView fullPath, const char* prefix, size_t len) noexcept
{
    if (fullPath.size() < len) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        if (fullPath[i] != prefix[i]) {
            return false;
        }
    }
    return (fullPath.size() == len) || (fullPath[len] == '/');
}

/// @brief Match `fullPath` against the active Iron Duke mount mode while excluding `/dev` and `/proc`.
/// @param fullPath Normalised absolute path starting with `/`.
/// @param mode Active Iron Duke mount delegation mode.
/// @param outRelPath Receives the mount-relative suffix on match.
/// @return True when `fullPath` routes to `ironduke.elf`.
/// @satisfies VICTORIOS-IRONDUKE-003-01
constexpr bool matchIronDukeMount(
    victorios::types::StringView fullPath, IronDukeMountMode mode, victorios::types::StringView& outRelPath) noexcept
{
    if ((mode == IronDukeMountMode::Disabled) || fullPath.empty() || (fullPath[0] != '/')) {
        return false;
    }
    if (isIronDukePathPrefix(fullPath, "/dev", 4U) || isIronDukePathPrefix(fullPath, "/proc", 5U)) {
        return false;
    }
    if (mode == IronDukeMountMode::Rootfs) {
        outRelPath = fullPath;
        return true;
    }
    if (!isIronDukePathPrefix(fullPath, "/mnt/ironduke", 13U)) {
        return false;
    }
    if (fullPath.size() == 13U) {
        outRelPath = victorios::types::StringView("/", 1U);
    } else {
        outRelPath = victorios::types::StringView(fullPath.data() + 13U, fullPath.size() - 13U);
    }
    return true;
}

/// @brief Validate an `IronDukeOp` opcode (`0x701..0x70F` or `0x7FF`) and control payload bound.
/// @param rawOp Candidate `64`-bit `IronDukeOp` opcode.
/// @param payloadLen Active byte count in the `SharedIpcFrame` payload area.
/// @return True when both opcode and payload size lie within bounds.
/// @satisfies VICTORIOS-IRONDUKE-003-01
constexpr bool isValidIronDukeCtlOp(uint64_t rawOp, size_t payloadLen) noexcept
{
    if (payloadLen > IronDukeCredsHeader::kMaxCtlPayloadBytes) {
        return false;
    }
    return ((rawOp >= 0x701ULL) && (rawOp <= 0x70FULL)) || (rawOp == 0x7FFULL);
}

/// @brief Translate an `ironduke::ipc::DispatchStatus` code into a negative kernel errno.
/// @param dispatchStatus Status byte matching `ironduke::ipc::DispatchStatus`.
/// @return Zero for `Ok`, or a negative `victorios::abi` errno constant.
/// @satisfies VICTORIOS-IRONDUKE-003-01
constexpr int64_t translateIronDukeDispatchError(uint8_t dispatchStatus) noexcept
{
    switch (dispatchStatus) {
    case 0U:
        return 0LL;
    case 1U:
        return victorios::abi::kErrInvalidArg;
    case 2U:
        return victorios::abi::kErrIo;
    case 3U:
        return victorios::abi::kErrBusy;
    case 4U:
        return victorios::abi::kErrNoDev;
    default:
        return victorios::abi::kErrIo;
    }
}

} // namespace victorios::fs
